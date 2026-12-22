#include "media/exif.h"
#include "media/heifrepair.h"
#include "media/mediadecoder.h"
#include "media/redate.h"
#include "media/similarity.h"
#include <QBuffer>
#include <QCryptographicHash>
#include <QColorSpace>
#include <QFile>
#include <QFileInfo>
#include <QPainter>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <QTimeZone>
#include <QTransform>
#include <memory>
#include <vector>

#ifndef PROJECT_ROOT
#error "PROJECT_ROOT must be defined by the .pro file"
#endif

// Tests of reading photos and of the HEIC -> JPEG conversion. The sample
// HEIC (made from sample.jpg) is 64x48 pixels, stored turned by 90 degrees,
// and was taken on 14 July 2023 at 10:20:30 (UTC+2).
class TestMediaDecoder : public QObject
{
    Q_OBJECT
private slots:
    // A HEIC with 10 bits per channel (HDR, "HEIF Max") becomes a JPEG with the right colours
    // (left half red, right half blue), also as thumbnail.
    void convertsTenBitHeic();
    // A large HEIC (4000 x 3000) is converted in three threads at once (as transfers, thumbnails
    // and duplicate checks do it), without a crash and with the right size and colours.
    void convertsLargeHeicInSeveralThreads();
    // "Change Date and Time" inside a HEIC (EXIF block patched in place; the picture still decodes).
    void changesHeicDate();
    // Fingerprints: the same picture in other sizes and compression is the same; others are not.
    void comparesPictures();
    // Videos: same length and the same three pictures.
    void comparesVideos();
    // Points: photo 1, video 8 + 1 per 100 MB.
    void countsComparePoints();
    // HEIC is recognised by its content.
    void recognizesHeif();
    // Photos come out upright (the rotation is applied).
    void loadsUpright();
    // Thumbnails are scaled down.
    void scalesDown();
    // The conversion keeps the date and the camera, resets the orientation and the pixels stay upright.
    void convertsHeicToJpeg();
    // The date is read from JPEG and HEIC.
    void readsDateTaken();
    // A missing file fails cleanly.
    void failsCleanly();
    // A HEIC whose depth map refers to a picture libheif does not know ("tmap", the HDR gain map of
    // newer iPhones) or to none at all is read anyway (libheif: "Non-existing depth image
    // referenced"): picture, date, conversion. The file itself stays unchanged.
    void readsHeicWithBrokenDepthReference();
    // The repair only touches broken "auxl" references, with the length of the data unchanged.
    void repairsOnlyBrokenReferences();

private:
    // A path of a test file.
    static QString data(const char *name);
};

// A path of a test file.
QString TestMediaDecoder::data(const char *name)
{
    return QStringLiteral(PROJECT_ROOT "/src/tests/data/") + QString::fromLatin1(name);
}

// HEIF.
void TestMediaDecoder::recognizesHeif()
{
    QVERIFY(MediaDecoder::isHeif(data("sample.heic")));
    QVERIFY(!MediaDecoder::isHeif(data("sample.jpg")));
    QTemporaryDir dir;
    const QString renamed = dir.filePath(QStringLiteral("photo.jpg"));
    QVERIFY(QFile::copy(data("sample.heic"), renamed));
    QVERIFY(MediaDecoder::isHeif(renamed)); // by content, not by name
}

// Upright.
void TestMediaDecoder::loadsUpright()
{
    QString error;
    const QImage heic = MediaDecoder::load(data("sample.heic"), 0, &error);
    QVERIFY2(!heic.isNull(), qPrintable(error));
    QCOMPARE(heic.width(), 48);
    QCOMPARE(heic.height(), 64);
    const QImage jpeg = MediaDecoder::load(data("sample.jpg"));
    QCOMPARE(jpeg.width(), 48); // EXIF orientation 6 applied
    QCOMPARE(jpeg.height(), 64);
}

// Scaled.
void TestMediaDecoder::scalesDown()
{
    const QImage small = MediaDecoder::load(data("sample.heic"), 32);
    QVERIFY(!small.isNull());
    QVERIFY(qMax(small.width(), small.height()) <= 32);
    QVERIFY(small.height() > small.width());
}

// HEIC -> JPEG.
void TestMediaDecoder::convertsHeicToJpeg()
{
    QTemporaryDir dir;
    const QString out = dir.filePath(QStringLiteral("IMG.JPG"));
    QString error;
    QVERIFY2(MediaDecoder::heicToJpeg(data("sample.heic"), out, error), qPrintable(error));
    QFile file(out);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray jpeg = file.readAll();
    QVERIFY(jpeg.startsWith("\xFF\xD8"));
    const QByteArray tiff = Exif::tiffFromJpeg(jpeg);
    QVERIFY(!tiff.isEmpty());
    QCOMPARE(Exif::dateTaken(tiff).toSecsSinceEpoch(), qint64(1689322830));
    QCOMPARE(Exif::orientation(tiff), 1);
    QVERIFY(tiff.contains("iPhone 13"));
    const QImage image(out);
    QCOMPARE(image.width(), 48);
    QCOMPARE(image.height(), 64);
    QVERIFY(!MediaDecoder::isHeif(out));
}

// Date.
void TestMediaDecoder::readsDateTaken()
{
    QCOMPARE(MediaDecoder::dateTaken(data("sample.jpg")).toSecsSinceEpoch(), qint64(1689322830));
    QCOMPARE(MediaDecoder::dateTaken(data("sample.heic")).toSecsSinceEpoch(), qint64(1689322830));
}

// Errors.
void TestMediaDecoder::failsCleanly()
{
    QString error;
    QVERIFY(MediaDecoder::load(QStringLiteral("/nonexistent.jpg"), 0, &error).isNull());
    QTemporaryDir dir;
    QVERIFY(!MediaDecoder::heicToJpeg(data("sample.jpg"), dir.filePath(QStringLiteral("x.jpg")), error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!MediaDecoder::dateTaken(QStringLiteral("/nonexistent.jpg")).isValid());
}

// A picture with some shapes (seed changes them).
static QImage scene(int seed)
{
    QImage image(1200, 800, QImage::Format_RGB32);
    image.fill(QColor(30 + seed * 20, 90, 160));
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    for (int i = 0; i < 12; ++i) {
        const int x = (i * 97 + seed * 131) % 1100;
        const int y = (i * 53 + seed * 71) % 700;
        painter.setBrush(QColor((i * 40 + seed * 60) % 255, (i * 90) % 255, (i * 20 + 100) % 255));
        painter.drawEllipse(QRect(x, y, 80 + i * 10, 60 + i * 8));
    }
    return image;
}

// Re-encodes a picture as JPEG with the given quality.
static QImage jpeg(const QImage &image, int quality)
{
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "JPEG", quality);
    return QImage::fromData(data, "JPEG");
}

// Picture fingerprints.
void TestMediaDecoder::comparesPictures()
{
    const QImage a = scene(1);
    const ImageFingerprint full = Similarity::fingerprint(a);
    const ImageFingerprint small = Similarity::fingerprint(jpeg(a.scaled(300, 200, Qt::KeepAspectRatio,
                                                                          Qt::SmoothTransformation), 35));
    const ImageFingerprint tiny = Similarity::fingerprint(a.scaled(96, 64));
    QVERIFY(full.valid);
    QVERIFY(Similarity::sameImage(full, small));
    QVERIFY(Similarity::sameImage(full, tiny));
    QVERIFY(!Similarity::sameImage(full, Similarity::fingerprint(scene(2))));
    QVERIFY(!Similarity::sameImage(full, Similarity::fingerprint(a.transformed(QTransform::fromScale(-1, 1)))));
    QVERIFY(!Similarity::sameImage(full, Similarity::fingerprint(a.copy(0, 0, 600, 800)))); // other aspect
    QVERIFY(!Similarity::fingerprint(QImage()).valid);
    // the colour space of a picture (e.g. Display P3 of an iPhone HEIC) does not change the fingerprint
    QImage p3 = a;
    p3.setColorSpace(QColorSpace(QColorSpace::DisplayP3));
    const ImageFingerprint withSpace = Similarity::fingerprint(p3);
    QCOMPARE(withSpace.hash, full.hash);
    QVERIFY(Similarity::correlation(withSpace, full) > 0.999);
    QCOMPARE(Similarity::distance(0, ~quint64(0)), 64);
}

// Video fingerprints.
void TestMediaDecoder::comparesVideos()
{
    VideoFingerprint a;
    a.duration = 30.0;
    for (int seed = 1; seed <= 3; ++seed)
        a.frames.append(Similarity::fingerprint(scene(seed)));
    VideoFingerprint b = a; // e.g. converted to MP4: slightly other length, smaller pictures
    b.duration = 30.4;
    b.frames.clear();
    for (int seed = 1; seed <= 3; ++seed)
        b.frames.append(Similarity::fingerprint(jpeg(scene(seed).scaled(400, 266), 50)));
    QVERIFY(Similarity::sameVideo(a, b));
    VideoFingerprint longer = b;
    longer.duration = 45;
    QVERIFY(!Similarity::sameVideo(a, longer));
    VideoFingerprint other = b;
    other.frames[1] = Similarity::fingerprint(scene(7));
    QVERIFY(!Similarity::sameVideo(a, other));
}

// Compare points.
void TestMediaDecoder::countsComparePoints()
{
    MediaItem photo;
    MediaItem video;
    video.kind = MediaItem::Kind::Video;
    video.size = 250LL * 1024 * 1024;
    QCOMPARE(Similarity::cost(photo), 1);
    QCOMPARE(Similarity::cost(video), 10);
    QCOMPARE(Similarity::cost(QList<MediaItem>({photo, photo, video})), 12);
}

// HEIC date.
void TestMediaDecoder::changesHeicDate()
{
    QTemporaryDir dir;
    const QString copy = dir.filePath(QStringLiteral("x.heic"));
    QVERIFY(QFile::copy(QStringLiteral(PROJECT_ROOT "/src/tests/data/sample.heic"), copy));
    QFile::setPermissions(copy, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    const qint64 size = QFileInfo(copy).size();
    const QDateTime when = QDateTime::fromSecsSinceEpoch(1104577200, QTimeZone::utc());
    bool inFile = false;
    QString error;
    QVERIFY2(Redate::photo(copy, when, inFile, error), qPrintable(error));
    QVERIFY(inFile);
    QCOMPARE(MediaDecoder::dateTaken(copy), when);
    QCOMPARE(QFileInfo(copy).size(), size);
    QVERIFY(!MediaDecoder::load(copy, 64).isNull());
}

// Whether a colour is close to the expected one.
static bool near(QRgb color, int red, int green, int blue)
{
    return qAbs(qRed(color) - red) < 40 && qAbs(qGreen(color) - green) < 40 && qAbs(qBlue(color) - blue) < 40;
}

// 10 bit HEIC.
void TestMediaDecoder::convertsTenBitHeic()
{
    QTemporaryDir dir;
    const QString heic = QStringLiteral(PROJECT_ROOT "/src/tests/data/tenbit.heic");
    const QString jpeg = dir.filePath(QStringLiteral("tenbit.jpg"));
    QString error;
    QVERIFY2(MediaDecoder::heicToJpeg(heic, jpeg, error), qPrintable(error));
    const QImage converted(jpeg);
    QCOMPARE(converted.size(), QSize(64, 48));
    QVERIFY(near(converted.pixel(8, 24), 255, 0, 0));
    QVERIFY(near(converted.pixel(56, 24), 0, 0, 255));
    const QImage shown = MediaDecoder::load(heic, 512, &error);
    QCOMPARE(shown.size(), QSize(64, 48));
    QVERIFY(near(shown.pixel(8, 24), 255, 0, 0));
    QVERIFY(near(shown.pixel(56, 24), 0, 0, 255));
}

// Converts one HEIC into a JPEG in its own thread.
class ConversionThread : public QThread
{
public:
    // Converts input into output.
    ConversionThread(const QString &input, const QString &output)
        : m_input(input)
        , m_output(output)
    {
    }

    bool ok = false;
    QString error;

protected:
    // Does the conversion.
    void run() override { ok = MediaDecoder::heicToJpeg(m_input, m_output, error); }

private:
    QString m_input;
    QString m_output;
};

// Large HEIC in several threads.
void TestMediaDecoder::convertsLargeHeicInSeveralThreads()
{
    QTemporaryDir dir;
    const QString heic = QStringLiteral(PROJECT_ROOT "/src/tests/data/large.heic");
    std::vector<std::unique_ptr<ConversionThread>> threads;
    for (int i = 0; i < 3; ++i)
        threads.push_back(std::make_unique<ConversionThread>(heic, dir.filePath(QStringLiteral("large%1.jpg").arg(i))));
    for (const std::unique_ptr<ConversionThread> &thread : threads)
        thread->start();
    for (const std::unique_ptr<ConversionThread> &thread : threads)
        QVERIFY(thread->wait(120000));
    for (int i = 0; i < 3; ++i) {
        QVERIFY2(threads.at(size_t(i))->ok, qPrintable(threads.at(size_t(i))->error));
        const QImage converted(dir.filePath(QStringLiteral("large%1.jpg").arg(i)));
        QCOMPARE(converted.size(), QSize(4000, 3000));
        QVERIFY(near(converted.pixel(2000, 5), 0xd0, 0x40, 0x20));    // top: the gradient starts red
        QVERIFY(near(converted.pixel(2000, 2994), 0x20, 0x40, 0xd0)); // bottom: it ends blue
    }
}

// HEIC with a broken depth map reference.
void TestMediaDecoder::readsHeicWithBrokenDepthReference()
{
    const QStringList names = {QStringLiteral("brokendepth.heic"), QStringLiteral("missingdepth.heic")};
    for (const QString &name : names) {
        const QString path = data(name.toLatin1().constData());
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray before = QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256);
        file.close();
        QString error;
        const QImage image = MediaDecoder::load(path, 0, &error);
        QVERIFY2(!image.isNull(), qPrintable(name + QStringLiteral(": ") + error));
        QCOMPARE(image.width(), 48);
        QCOMPARE(image.height(), 64);
        QCOMPARE(MediaDecoder::dateTaken(path).toSecsSinceEpoch(), qint64(1689322830));
        QTemporaryDir dir;
        const QString jpeg = dir.filePath(QStringLiteral("x.jpg"));
        QVERIFY2(MediaDecoder::heicToJpeg(path, jpeg, error), qPrintable(error));
        QCOMPARE(QImage(jpeg).size(), QSize(48, 64));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256), before);
    }
}

// Only broken references are repaired.
void TestMediaDecoder::repairsOnlyBrokenReferences()
{
    QFile broken(data("brokendepth.heic"));
    QVERIFY(broken.open(QIODevice::ReadOnly));
    QByteArray bytes = broken.readAll();
    const qsizetype size = bytes.size();
    QCOMPARE(HeifRepair::dropAuxiliaryReferences(bytes, false), 1);
    QCOMPARE(bytes.size(), size);
    QVERIFY(!bytes.contains("auxl"));
    QVERIFY(bytes.contains("cdsc")); // the EXIF reference stays
    QCOMPARE(HeifRepair::dropAuxiliaryReferences(bytes, false), 0);
    QFile sample(data("sample.heic"));
    QVERIFY(sample.open(QIODevice::ReadOnly));
    const QByteArray original = sample.readAll();
    QByteArray copy = original;
    QCOMPARE(HeifRepair::dropAuxiliaryReferences(copy, true), 0);
    QCOMPARE(copy, original);
    QByteArray garbage("\0\0\0\x10metaxxxxxxxxxxxxxxxx");
    QCOMPARE(HeifRepair::dropAuxiliaryReferences(garbage, true), 0);
    QByteArray empty;
    QCOMPARE(HeifRepair::dropAuxiliaryReferences(empty, true), 0);
}

QTEST_GUILESS_MAIN(TestMediaDecoder)
#include "tst_mediadecoder.moc"
