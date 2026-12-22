#include "mediadecoder.h"
#include "exif.h"
#include "heifrepair.h"
#include <QBuffer>
#include <QColorSpace>
#include <QCoreApplication>
#include <QFile>
#include <QImageReader>
#include <QImageWriter>
#ifdef PEARPHOTOS_HEIF
#include <libheif/heif.h>
#endif
#include <memory>
#include <mutex>

namespace {

#ifdef PEARPHOTOS_HEIF
// Frees a libheif context.
struct ContextDeleter {
    // Frees the object with heif_context_free().
    void operator()(heif_context *context) const { heif_context_free(context); }
};

// Releases a libheif image handle.
struct HandleDeleter {
    // Frees the object with heif_image_handle_release().
    void operator()(heif_image_handle *handle) const { heif_image_handle_release(handle); }
};

// Releases a decoded libheif image.
struct ImageDeleter {
    // Frees the object with heif_image_release().
    void operator()(heif_image *image) const { heif_image_release(image); }
};

// Frees an nclx colour description.
struct NclxDeleter {
    // Frees the object with heif_nclx_color_profile_free().
    void operator()(heif_color_profile_nclx *profile) const { heif_nclx_color_profile_free(profile); }
};

using HeifContext = std::unique_ptr<heif_context, ContextDeleter>;
using HeifHandle = std::unique_ptr<heif_image_handle, HandleDeleter>;
using HeifImage = std::unique_ptr<heif_image, ImageDeleter>;
using HeifNclx = std::unique_ptr<heif_color_profile_nclx, NclxDeleter>;

std::once_flag g_heifInit;

// Initialises libheif (loads its codec plugins) once per process.
void initHeif()
{
    heif_init(nullptr);
}

// An open HEIF file with its primary image.
struct HeifFile
{
    QByteArray repaired; // the repaired copy the context reads from (declared first: freed last)
    HeifContext context;
    HeifHandle primary;
};

// Reads a HEIF file that libheif rejects because of a broken reference of a depth map or alpha
// channel (e.g. iPhone portrait photos with an HDR gain map): from a copy in memory in which the
// broken references (if that is not enough: all of them) are neutralised. The file stays as it
// is. Returns the result of the repaired reading, or failure if nothing could be repaired.
heif_error readRepaired(const QString &path, HeifFile &file, heif_error failure)
{
    QFile source(path);
    if (!source.open(QIODevice::ReadOnly))
        return failure;
    const QByteArray original = source.readAll();
    for (const bool all : {false, true}) {
        QByteArray copy = original;
        if (HeifRepair::dropAuxiliaryReferences(copy, all) == 0)
            continue;
        HeifContext context(heif_context_alloc());
        const heif_error result =
            heif_context_read_from_memory_without_copy(context.get(), copy.constData(), size_t(copy.size()), nullptr);
        if (result.code == heif_error_Ok) {
            file.repaired = copy; // keeps the data alive as long as the context
            file.context = std::move(context);
            return result;
        }
    }
    return failure;
}

// Opens a HEIF file; false (with error) on failure.
bool openHeif(const QString &path, HeifFile &file, QString &error)
{
    std::call_once(g_heifInit, initHeif);
    file.context.reset(heif_context_alloc());
    const QByteArray name = QFile::encodeName(path);
    heif_error result = heif_context_read_from_file(file.context.get(), name.constData(), nullptr);
    if (result.code != heif_error_Ok && result.subcode == heif_suberror_Nonexisting_item_referenced)
        result = readRepaired(path, file, result);
    if (result.code != heif_error_Ok) {
        error = QCoreApplication::translate("MediaDecoder", "The HEIC file cannot be read: %1").arg(QString::fromUtf8(result.message));
        return false;
    }
    heif_image_handle *handle = nullptr;
    result = heif_context_get_primary_image_handle(file.context.get(), &handle);
    file.primary.reset(handle);
    if (result.code != heif_error_Ok) {
        error = QCoreApplication::translate("MediaDecoder", "The HEIC file contains no picture.");
        return false;
    }
    return true;
}

// Frees libheif decoding options.
struct OptionsDeleter
{
    // Calls heif_decoding_options_free().
    void operator()(heif_decoding_options *options) const { heif_decoding_options_free(options); }
};
using HeifOptions = std::unique_ptr<heif_decoding_options, OptionsDeleter>;

// Decodes an image handle (with its rotation and mirroring applied) into a QImage: RGB888
// (alpha: false; e.g. for JPEG, so that no conversion of the full picture is needed) or
// RGBA8888. Pictures with more than 8 bits per channel (HDR, "HEIF Max") become 8 bit.
QImage decodeHandle(heif_image_handle *handle, QString &error, bool alpha = true)
{
    const HeifOptions options(heif_decoding_options_alloc());
    if (options)
        options->convert_hdr_to_8bit = 1; // otherwise 10 bit pictures come as 16 bit per channel
    heif_image *decoded = nullptr;
    const heif_error result =
        heif_decode_image(handle, &decoded, heif_colorspace_RGB,
                          alpha ? heif_chroma_interleaved_RGBA : heif_chroma_interleaved_RGB, options.get());
    HeifImage image(decoded);
    if (result.code != heif_error_Ok || !image) {
        error = QCoreApplication::translate("MediaDecoder", "The HEIC picture cannot be decoded: %1").arg(QString::fromUtf8(result.message));
        return QImage();
    }
    int stride = 0;
    const uint8_t *data = heif_image_get_plane_readonly(image.get(), heif_channel_interleaved, &stride);
    const int width = heif_image_get_width(image.get(), heif_channel_interleaved);
    const int height = heif_image_get_height(image.get(), heif_channel_interleaved);
    const int bits = heif_image_get_bits_per_pixel(image.get(), heif_channel_interleaved);
    const int bytesPerPixel = alpha ? 4 : 3;
    if (!data || width <= 0 || height <= 0 || bits != bytesPerPixel * 8 || stride < width * bytesPerPixel) {
        error = QCoreApplication::translate("MediaDecoder", "The HEIC picture is empty.");
        return QImage();
    }
    const QImage view(data, width, height, stride, alpha ? QImage::Format_RGBA8888 : QImage::Format_RGB888);
    QImage copy = view.copy(); // a deep copy: the libheif picture is freed when this function ends
    if (copy.isNull())
        error = QCoreApplication::translate("MediaDecoder", "Not enough memory for the picture (%1 x %2).")
                    .arg(width)
                    .arg(height);
    return copy;
}

// The colour space of a HEIF image (ICC profile or nclx description); invalid if unknown.
QColorSpace colorSpaceOf(heif_image_handle *handle)
{
    const heif_color_profile_type type = heif_image_handle_get_color_profile_type(handle);
    if (type == heif_color_profile_type_prof || type == heif_color_profile_type_rICC) {
        QByteArray icc(qsizetype(heif_image_handle_get_raw_color_profile_size(handle)), 0);
        if (!icc.isEmpty() && heif_image_handle_get_raw_color_profile(handle, icc.data()).code == heif_error_Ok)
            return QColorSpace::fromIccProfile(icc);
    }
    heif_color_profile_nclx *nclx = nullptr;
    if (heif_image_handle_get_nclx_color_profile(handle, &nclx).code == heif_error_Ok) {
        const HeifNclx profile(nclx);
        if (profile && profile->color_primaries == heif_color_primaries_SMPTE_EG_432_1)
            return QColorSpace(QColorSpace::DisplayP3);
    }
    return QColorSpace(QColorSpace::SRgb);
}

// The EXIF block of a HEIF image handle (TIFF data), empty if none.
QByteArray heifExif(heif_image_handle *handle)
{
    heif_item_id id = 0;
    if (heif_image_handle_get_list_of_metadata_block_IDs(handle, "Exif", &id, 1) < 1)
        return QByteArray();
    QByteArray block(qsizetype(heif_image_handle_get_metadata_size(handle, id)), 0);
    if (block.isEmpty() || heif_image_handle_get_metadata(handle, id, block.data()).code != heif_error_Ok)
        return QByteArray();
    return Exif::tiffFromHeifBlock(block);
}

// The smallest embedded thumbnail that is at least minSide pixels large (empty handle if none).
HeifHandle thumbnailOf(heif_image_handle *handle, int minSide)
{
    const int count = heif_image_handle_get_number_of_thumbnails(handle);
    if (count <= 0)
        return HeifHandle();
    QList<heif_item_id> ids(count, 0);
    heif_image_handle_get_list_of_thumbnail_IDs(handle, ids.data(), count);
    HeifHandle best;
    for (heif_item_id id : ids) {
        heif_image_handle *thumbnail = nullptr;
        if (heif_image_handle_get_thumbnail(handle, id, &thumbnail).code != heif_error_Ok)
            continue;
        HeifHandle candidate(thumbnail);
        const int side = qMax(heif_image_handle_get_width(thumbnail), heif_image_handle_get_height(thumbnail));
        if (side >= minSide
            && (!best || side < qMax(heif_image_handle_get_width(best.get()), heif_image_handle_get_height(best.get()))))
            best = std::move(candidate);
    }
    return best;
}

#endif // PEARPHOTOS_HEIF

#ifndef PEARPHOTOS_HEIF
// Why a HEIC picture is not decoded (no libheif in this build, e.g. in the browser).
QString heifUnavailable()
{
    return QCoreApplication::translate("MediaDecoder", "HEIC pictures cannot be decoded here.");
}
#endif

// Scales an image down so that no side is longer than maxSide.
QImage limit(const QImage &image, int maxSide)
{
    if (maxSide <= 0 || image.isNull() || qMax(image.width(), image.height()) <= maxSide)
        return image;
    return image.scaled(maxSide, maxSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

} // namespace

// Whether HEIC pictures can be decoded here.
bool MediaDecoder::canDecodeHeif()
{
#ifdef PEARPHOTOS_HEIF
    return true;
#else
    return false;
#endif
}

// Whether the file is a HEIF/HEIC image.
bool MediaDecoder::isHeif(const QString &path)
{
    QFile file(path);
    if (file.open(QIODevice::ReadOnly)) {
        const QByteArray head = file.read(16);
        if (head.mid(4, 4) == "ftyp") {
            const QByteArray brand = head.mid(8, 4);
            return brand == "heic" || brand == "heix" || brand == "mif1" || brand == "msf1" || brand == "heim"
                || brand == "heis" || brand == "hevc";
        }
        return false;
    }
    const QString lower = path.toLower();
    return lower.endsWith(QLatin1String(".heic")) || lower.endsWith(QLatin1String(".heif"));
}

// Loads a photo.
QImage MediaDecoder::load(const QString &path, int maxSide, QString *error)
{
    QString message;
    QImage image;
    if (isHeif(path)) {
#ifdef PEARPHOTOS_HEIF
        HeifFile file;
        if (openHeif(path, file, message)) {
            HeifHandle thumbnail = maxSide > 0 ? thumbnailOf(file.primary.get(), maxSide) : HeifHandle();
            image = decodeHandle(thumbnail ? thumbnail.get() : file.primary.get(), message);
            if (!image.isNull())
                image.setColorSpace(colorSpaceOf(file.primary.get()));
        }
#else
        message = heifUnavailable();
#endif
    } else {
        QImageReader reader(path);
        reader.setAutoTransform(true);
        const QSize size = reader.size();
        if (maxSide > 0 && size.isValid() && qMax(size.width(), size.height()) > maxSide * 2)
            reader.setScaledSize(size.scaled(maxSide * 2, maxSide * 2, Qt::KeepAspectRatio));
        image = reader.read();
        if (image.isNull())
            message = reader.errorString();
    }
    if (image.isNull() && error)
        *error = message;
    return limit(image, maxSide);
}

// Converts a HEIC file into a JPEG file.
bool MediaDecoder::heicToJpeg(const QString &inputPath, const QString &outputPath, QString &error, int quality)
{
#ifndef PEARPHOTOS_HEIF
    Q_UNUSED(inputPath)
    Q_UNUSED(outputPath)
    Q_UNUSED(quality)
    error = heifUnavailable();
    return false;
#else
    HeifFile file;
    if (!openHeif(inputPath, file, error))
        return false;
    QImage image = decodeHandle(file.primary.get(), error, false); // RGB at once: no conversion of the full picture
    if (image.isNull())
        return false;
    image.setColorSpace(colorSpaceOf(file.primary.get()));

    QBuffer buffer;
    if (!buffer.open(QIODevice::WriteOnly)) {
        error = QCoreApplication::translate("MediaDecoder", "The JPEG file cannot be written: %1").arg(buffer.errorString());
        return false;
    }
    QImageWriter writer(&buffer, "jpg");
    writer.setQuality(quality);
    writer.setOptimizedWrite(true);
    if (!writer.write(image)) {
        error = QCoreApplication::translate("MediaDecoder", "The JPEG file cannot be written: %1").arg(writer.errorString());
        return false;
    }
    QByteArray jpeg = buffer.data();
    QByteArray exif = heifExif(file.primary.get());
    if (!exif.isEmpty()) {
        Exif::setOrientation(exif, 1); // libheif has already turned the pixels
        jpeg = Exif::insertIntoJpeg(jpeg, exif);
    }
    QFile out(outputPath);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(jpeg) != jpeg.size()) {
        error = QCoreApplication::translate("MediaDecoder", "The file %1 cannot be written.").arg(outputPath);
        out.remove();
        return false;
    }
    return true;
#endif
}

// The EXIF block of a JPEG or HEIC file.
QByteArray MediaDecoder::exifOf(const QString &path)
{
    if (isHeif(path)) {
#ifdef PEARPHOTOS_HEIF
        HeifFile file;
        QString error;
        return openHeif(path, file, error) ? heifExif(file.primary.get()) : QByteArray();
#else
        return QByteArray();
#endif
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return QByteArray();
    return Exif::tiffFromJpeg(file.read(256 * 1024));
}

// The date a photo was taken according to its EXIF block.
QDateTime MediaDecoder::dateTaken(const QString &path)
{
    return Exif::dateTaken(exifOf(path));
}
