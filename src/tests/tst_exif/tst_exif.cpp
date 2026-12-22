#include "media/exif.h"
#include "gpsblock.h"
#include <QTimeZone>
#include <QBuffer>
#include <QFile>
#include <QImage>
#include <QTest>

#ifndef PROJECT_ROOT
#error "PROJECT_ROOT must be defined by the .pro file"
#endif

// Tests of the EXIF helpers (date taken, orientation, copying the block into a JPEG).
class TestExif : public QObject
{
    Q_OBJECT
private slots:
    // The GPS position of a photo: north/east and south/west, none without GPS data or with zeros.
    void readsLocation();
    // New dates are written into an existing block (same size) and as a new block into a JPEG without one.
    void changesDates();
    // The camera maker ("Apple" for the iPhone sample, "Fairphone" for the phone sample).
    void readsMake();
    // The date of the sample photo (taken 14 July 2023, 10:20:30 at UTC+2).
    void readsDateWithOffset();
    // The orientation can be read and reset.
    void readsAndSetsOrientation();
    // A block inserted into another JPEG can be read back; the JPEG stays valid.
    void insertsIntoJpeg();
    // HEIF metadata blocks start with an offset (and sometimes "Exif\0\0").
    void readsHeifBlock();
    // Broken data gives nothing instead of crashing.
    void survivesGarbage();

private:
    // The EXIF block of the sample JPEG.
    static QByteArray sampleTiff();
};

// The EXIF block of the sample JPEG.
QByteArray TestExif::sampleTiff()
{
    QFile file(QStringLiteral(PROJECT_ROOT "/src/tests/data/sample.jpg"));
    if (!file.open(QIODevice::ReadOnly))
        return QByteArray();
    return Exif::tiffFromJpeg(file.readAll());
}

// Camera maker.
void TestExif::readsMake()
{
    QCOMPARE(Exif::make(sampleTiff()), QStringLiteral("Apple"));
    QFile phone(QStringLiteral(PROJECT_ROOT "/src/tests/data/phone.jpg"));
    QVERIFY(phone.open(QIODevice::ReadOnly));
    QCOMPARE(Exif::make(Exif::tiffFromJpeg(phone.readAll())), QStringLiteral("Fairphone"));
    QVERIFY(Exif::make(QByteArray()).isEmpty());
}

// Date.
void TestExif::readsDateWithOffset()
{
    const QByteArray tiff = sampleTiff();
    QVERIFY(!tiff.isEmpty());
    const QDateTime date = Exif::dateTaken(tiff);
    QVERIFY(date.isValid());
    QCOMPARE(date.toSecsSinceEpoch(), qint64(1689322830));
    QCOMPARE(date.offsetFromUtc(), 0);
}

// Orientation.
void TestExif::readsAndSetsOrientation()
{
    QByteArray tiff = sampleTiff();
    QCOMPARE(Exif::orientation(tiff), 6);
    QVERIFY(Exif::setOrientation(tiff, 1));
    QCOMPARE(Exif::orientation(tiff), 1);
    QCOMPARE(Exif::dateTaken(tiff).toSecsSinceEpoch(), qint64(1689322830)); // nothing else changed
}

// Insert into a JPEG.
void TestExif::insertsIntoJpeg()
{
    QImage image(32, 16, QImage::Format_RGB32);
    image.fill(Qt::red);
    QByteArray jpeg;
    QBuffer buffer(&jpeg);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(image.save(&buffer, "JPG"));
    QVERIFY(Exif::tiffFromJpeg(jpeg).isEmpty());
    const QByteArray withExif = Exif::insertIntoJpeg(jpeg, sampleTiff());
    QCOMPARE(Exif::tiffFromJpeg(withExif), sampleTiff());
    // inserting again replaces the block instead of adding a second one
    const QByteArray twice = Exif::insertIntoJpeg(withExif, sampleTiff());
    QCOMPARE(twice.size(), withExif.size());
    QImage decoded;
    QVERIFY(decoded.loadFromData(withExif, "JPG"));
    QCOMPARE(decoded.width(), 32);
    // nothing to insert: unchanged
    QCOMPARE(Exif::insertIntoJpeg(jpeg, QByteArray()), jpeg);
}

// HEIF block.
void TestExif::readsHeifBlock()
{
    const QByteArray tiff = sampleTiff();
    QByteArray withPrefix("\0\0\0\x06" "Exif\0\0", 10);
    withPrefix += tiff;
    QCOMPARE(Exif::tiffFromHeifBlock(withPrefix), tiff);
    QByteArray plain("\0\0\0\0", 4);
    plain += tiff;
    QCOMPARE(Exif::tiffFromHeifBlock(plain), tiff);
}

// Garbage.
void TestExif::survivesGarbage()
{
    QVERIFY(!Exif::dateTaken(QByteArray("MM\0*\0\0\0\x08\xff\xff", 10)).isValid());
    QCOMPARE(Exif::orientation(QByteArray("nonsense")), 0);
    QVERIFY(Exif::tiffFromJpeg(QByteArray("\xFF\xD8\xFF\xE1\x00", 5)).isEmpty());
    QVERIFY(Exif::tiffFromHeifBlock(QByteArray("\xFF\xFF\xFF\xFF", 4)).isEmpty());
}

// Changing dates.
void TestExif::changesDates()
{
    const QDateTime when = QDateTime::fromSecsSinceEpoch(1104577200, QTimeZone::utc()); // 2005-01-01 11:00 UTC
    QByteArray tiff = sampleTiff();
    const qsizetype size = tiff.size();
    QVERIFY(Exif::setDates(tiff, when));
    QCOMPARE(tiff.size(), size);
    QCOMPARE(Exif::dateTaken(tiff), when);
    QCOMPARE(Exif::make(tiff), QStringLiteral("Apple")); // the rest stays
    QCOMPARE(Exif::orientation(tiff), 6);
    const QByteArray block = Exif::dateBlock(when);
    QCOMPARE(Exif::dateTaken(block), when);
    QImage image(8, 8, QImage::Format_RGB32);
    image.fill(Qt::red);
    QByteArray jpeg;
    QBuffer buffer(&jpeg);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(image.save(&buffer, "JPEG"));
    QVERIFY(Exif::tiffFromJpeg(jpeg).isEmpty());
    const QByteArray dated = Exif::insertIntoJpeg(jpeg, block);
    QCOMPARE(Exif::dateTaken(Exif::tiffFromJpeg(dated)), when);
    QVERIFY(!QImage::fromData(dated).isNull());
    QByteArray empty;
    QVERIFY(!Exif::setDates(empty, when));
}

// GPS position.
void TestExif::readsLocation()
{
    const GeoPoint frankfurt = Exif::location(gpsBlock(50.1109, 8.6821));
    QVERIFY(frankfurt.valid);
    QVERIFY(qAbs(frankfurt.latitude - 50.1109) < 1e-6);
    QVERIFY(qAbs(frankfurt.longitude - 8.6821) < 1e-6);
    const GeoPoint sydney = Exif::location(gpsBlock(-33.8568, 151.2153));
    QVERIFY(sydney.valid);
    QVERIFY(qAbs(sydney.latitude + 33.8568) < 1e-6);
    QVERIFY(qAbs(sydney.longitude - 151.2153) < 1e-6);
    const GeoPoint newYork = Exif::location(gpsBlock(40.7128, -74.0060));
    QVERIFY(newYork.longitude < 0);
    QVERIFY(!Exif::location(gpsBlock(0, 0)).valid); // no fix
    QVERIFY(!Exif::location(Exif::dateBlock(QDateTime::currentDateTimeUtc())).valid);
    QVERIFY(!Exif::location(QByteArray("garbage")).valid);
    // in a JPEG
    QByteArray jpeg;
    QBuffer buffer(&jpeg);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QImage image(40, 30, QImage::Format_RGB32);
    image.fill(Qt::red);
    QVERIFY(image.save(&buffer, "JPEG"));
    const QByteArray tagged = Exif::insertIntoJpeg(jpeg, gpsBlock(50.1109, 8.6821));
    QVERIFY(Exif::location(Exif::tiffFromJpeg(tagged)).valid);
}

QTEST_GUILESS_MAIN(TestExif)
#include "tst_exif.moc"
