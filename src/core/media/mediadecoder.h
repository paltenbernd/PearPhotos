#ifndef MEDIADECODER_H
#define MEDIADECODER_H

#include <QByteArray>
#include <QDateTime>
#include <QImage>
#include <QString>

// Reads photos for display and converts HEIC (the iPhone format) to JPEG.
// HEIC is decoded with libheif, everything else with Qt's image readers.
// The orientation stored in the file is always applied, so pictures come
// out upright.
namespace MediaDecoder {

// Whether the file is a HEIF/HEIC image (by its content, else by its name).
bool isHeif(const QString &path);

// Whether HEIC pictures can be decoded here (not in the browser: no libheif there; the
// Nextcloud then provides previews).
bool canDecodeHeif();

// Loads a photo; maxSide > 0 scales it down so that no side is longer
// (faster for thumbnails). Returns a null image on failure.
QImage load(const QString &path, int maxSide = 0, QString *error = nullptr);

// Converts a HEIC file into a JPEG file of the given quality. The EXIF
// block (date taken, camera, location) and the colour profile are copied;
// the orientation tag is reset because the pixels are already turned.
bool heicToJpeg(const QString &inputPath, const QString &outputPath, QString &error, int quality = 92);

// The EXIF block (TIFF data) of a JPEG or HEIC file, empty if none.
QByteArray exifOf(const QString &path);

// The date a photo was taken according to its EXIF block (invalid if unknown).
QDateTime dateTaken(const QString &path);

} // namespace MediaDecoder

#endif // MEDIADECODER_H
