#include "media/mp4duration.h"
#include "media/redate.h"
#include "media/similarity.h"
#include "media/videotools.h"
#include <QDataStream>
#include <QTimeZone>
#include <QFileInfo>
#include <QImage>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

// Tests of the video helpers (ffprobe / ffmpeg). The real conversion is
// tested with a short HEVC clip in a QuickTime container like the iPhone makes.
class TestVideoTools : public QObject
{
    Q_OBJECT
private slots:
    // The QuickTime creation date (as iPhones write it) and the header times are changed in place.
    void patchesMovieDates();
    // The ffprobe answer is read (codecs, brand, date, size).
    void parsesProbe();
    // The location of a video (ISO 6709, as phones write it), also from the probe of ffprobe.
    void parsesLocation();
    // Only H.264 in MP4 is left alone.
    void decidesConversion();
    // H.264 is copied, HEVC re-encoded; the date is written into the file.
    void buildsArguments();
    // A HEVC .mov becomes an H.264 .mp4 with the same recording date; a still picture can be taken.
    void convertsRealClip();
    // The length of an MP4/MOV from the movie header ("moov/mvhd"), wherever it lies.
    void readsMp4Duration();

private:
    // Makes a test clip with ffmpeg (false if that is not possible).
    static bool makeClip(const QString &path, const QString &codec);
};

// Probe answer.
void TestVideoTools::parsesProbe()
{
    const QByteArray json = R"({"streams":[{"codec_type":"video","codec_name":"hevc","width":1920,"height":1080},
        {"codec_type":"audio","codec_name":"aac"},{"codec_type":"video","codec_name":"mjpeg","disposition":{"attached_pic":1}}],
        "format":{"format_name":"mov,mp4,m4a,3gp,3g2,mj2","duration":"12.5","tags":{"major_brand":"qt  ",
        "creation_time":"2023-07-14T08:20:30.000000Z","com.apple.quicktime.creationdate":"2023-07-14T10:20:30+0200"}}})";
    const VideoInfo info = VideoTools::parseProbe(json);
    QCOMPARE(info.videoCodec, QStringLiteral("hevc"));
    QCOMPARE(info.audioCodec, QStringLiteral("aac"));
    QCOMPARE(info.width, 1920);
    QCOMPARE(info.majorBrand.trimmed(), QStringLiteral("qt"));
    QCOMPARE(info.duration, 12.5);
    QCOMPARE(info.creationTime.toSecsSinceEpoch(), qint64(1689322830));
    const VideoInfo empty = VideoTools::parseProbe(R"({"format":{"tags":{"creation_time":"1970-01-01T00:00:00Z"}}})");
    QVERIFY(!empty.creationTime.isValid());
}

// Location.
void TestVideoTools::parsesLocation()
{
    const GeoPoint frankfurt = VideoTools::parseIso6709(QStringLiteral("+50.1109+008.6821+112.000/"));
    QVERIFY(frankfurt.valid);
    QCOMPARE(frankfurt.latitude, 50.1109);
    QCOMPARE(frankfurt.longitude, 8.6821);
    const GeoPoint sydney = VideoTools::parseIso6709(QStringLiteral("-33.8568+151.2153/"));
    QVERIFY(sydney.valid);
    QCOMPARE(sydney.latitude, -33.8568);
    QVERIFY(!VideoTools::parseIso6709(QString()).valid);
    QVERIFY(!VideoTools::parseIso6709(QStringLiteral("somewhere")).valid);
    QVERIFY(!VideoTools::parseIso6709(QStringLiteral("+95.0+008.0/")).valid);
    const VideoInfo info = VideoTools::parseProbe(
        R"({"format":{"duration":"3.0","tags":{"major_brand":"qt  ",)"
        R"("com.apple.quicktime.location.ISO6709":"+50.1109+008.6821+112.000/"}},)"
        R"("streams":[{"codec_type":"video","codec_name":"hevc","width":1920,"height":1080}]})");
    QVERIFY(info.location.valid);
    QCOMPARE(info.location.latitude, 50.1109);
    QVERIFY(!VideoTools::parseProbe(R"({"format":{"duration":"3.0"},"streams":[]})").location.valid);
}

// Conversion decision.
void TestVideoTools::decidesConversion()
{
    VideoInfo info;
    info.videoCodec = QStringLiteral("h264");
    info.audioCodec = QStringLiteral("aac");
    info.majorBrand = QStringLiteral("isom");
    QVERIFY(!VideoTools::needsConversion(info, QStringLiteral("a.mp4")));
    QVERIFY(VideoTools::needsConversion(info, QStringLiteral("a.mov")));
    info.majorBrand = QStringLiteral("qt  ");
    QVERIFY(VideoTools::needsConversion(info, QStringLiteral("a.mp4")));
    info.majorBrand = QStringLiteral("mp42");
    info.videoCodec = QStringLiteral("hevc");
    QVERIFY(VideoTools::needsConversion(info, QStringLiteral("a.mp4")));
}

// Arguments.
void TestVideoTools::buildsArguments()
{
    VideoInfo info;
    info.videoCodec = QStringLiteral("h264");
    info.audioCodec = QStringLiteral("aac");
    const QDateTime date = QDateTime::fromSecsSinceEpoch(1689322830, QTimeZone::utc());
    QStringList arguments = VideoTools::conversionArguments(QStringLiteral("in.mov"), QStringLiteral("out.mp4"), info, date);
    QVERIFY(arguments.join(QLatin1Char(' ')).contains(QStringLiteral("-c:v copy")));
    QVERIFY(arguments.join(QLatin1Char(' ')).contains(QStringLiteral("-c:a copy")));
    QVERIFY(arguments.contains(QStringLiteral("creation_time=2023-07-14T08:20:30.000Z")));
    QVERIFY(arguments.contains(QStringLiteral("-map_metadata")));
    QCOMPARE(arguments.last(), QStringLiteral("out.mp4"));
    info.videoCodec = QStringLiteral("hevc");
    info.audioCodec = QStringLiteral("pcm_s16le");
    arguments = VideoTools::conversionArguments(QStringLiteral("in.mov"), QStringLiteral("out.mp4"), info, date);
    QVERIFY(arguments.join(QLatin1Char(' ')).contains(QStringLiteral("-c:v libx264")));
    QVERIFY(arguments.join(QLatin1Char(' ')).contains(QStringLiteral("-c:a aac")));
}

// Makes a test clip with ffmpeg.
bool TestVideoTools::makeClip(const QString &path, const QString &codec)
{
    QProcess process;
    process.start(QStringLiteral("ffmpeg"),
                  {QStringLiteral("-y"), QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-f"),
                   QStringLiteral("lavfi"), QStringLiteral("-i"), QStringLiteral("testsrc=size=160x120:rate=10"),
                   QStringLiteral("-f"), QStringLiteral("lavfi"), QStringLiteral("-i"),
                   QStringLiteral("sine=frequency=440:sample_rate=44100"), QStringLiteral("-t"), QStringLiteral("1"),
                   QStringLiteral("-c:v"), codec, QStringLiteral("-c:a"), QStringLiteral("aac"),
                   QStringLiteral("-metadata"), QStringLiteral("creation_time=2023-07-14T08:20:30Z"),
                   QStringLiteral("-f"), QStringLiteral("mov"), path});
    return process.waitForFinished(60000) && process.exitCode() == 0 && QFileInfo::exists(path);
}

// Real conversion.
void TestVideoTools::convertsRealClip()
{
    if (!VideoTools::isAvailable())
        QSKIP("ffmpeg is not installed");
    QTemporaryDir dir;
    const QString clip = dir.filePath(QStringLiteral("IMG_0001.MOV"));
    if (!makeClip(clip, QStringLiteral("libx265")) && !makeClip(clip, QStringLiteral("mpeg4")))
        QSKIP("ffmpeg cannot make a test clip");
    VideoInfo before;
    QString error;
    QVERIFY2(VideoTools::probe(clip, before, error), qPrintable(error));
    {
        FileByteSource source(clip); // movie header at the end, as cameras write it
        QVERIFY(before.duration > 0);
        QVERIFY(qAbs(Mp4Duration::read(source) - before.duration) < 0.1);
    }
    QVERIFY(VideoTools::needsConversion(before, QStringLiteral("IMG_0001.MOV")));
    const QString out = dir.filePath(QStringLiteral("IMG_0001.MP4"));
    QVERIFY2(VideoTools::convertToMp4(clip, out, QDateTime(), error), qPrintable(error));
    VideoInfo after;
    QVERIFY2(VideoTools::probe(out, after, error), qPrintable(error));
    QCOMPARE(after.videoCodec, QStringLiteral("h264"));
    QCOMPARE(after.audioCodec, QStringLiteral("aac"));
    QVERIFY(!VideoTools::needsConversion(after, QStringLiteral("IMG_0001.MP4")));
    QCOMPARE(after.creationTime.toSecsSinceEpoch(), qint64(1689322830));
    {
        // "Change Date and Time": the movie header gets the new date, the video stays playable
        const QDateTime when = QDateTime::fromSecsSinceEpoch(1104577200, QTimeZone::utc());
        const QString copy = dir.filePath(QStringLiteral("redated.mp4"));
        QVERIFY(QFile::copy(out, copy));
        bool inFile = false;
        QVERIFY2(Redate::video(copy, when, inFile, error), qPrintable(error));
        QVERIFY(inFile);
        VideoInfo redated;
        QVERIFY2(VideoTools::probe(copy, redated, error), qPrintable(error));
        QCOMPARE(redated.creationTime, when);
        QVERIFY(qAbs(redated.duration - after.duration) < 0.05);
        QCOMPARE(QFileInfo(copy).size(), QFileInfo(out).size());
    }
    {
        FileByteSource source(out); // movie header at the start (+faststart)
        QVERIFY(qAbs(Mp4Duration::read(source) - after.duration) < 0.1);
    }
    // "Compare Selected": the original and its MP4 are the same video (pictures at 20/50/80 %)
    VideoFingerprint fingerprints[2];
    const QString files[2] = {clip, out};
    const double lengths[2] = {before.duration, after.duration};
    for (int k = 0; k < 2; ++k) {
        fingerprints[k].duration = lengths[k];
        for (const double position : Similarity::kFramePositions) {
            const QString frame = dir.filePath(QStringLiteral("frame%1.jpg").arg(k));
            QFile::remove(frame);
            QVERIFY2(VideoTools::extractFrame(files[k], frame, 256, error, lengths[k] * position), qPrintable(error));
            fingerprints[k].frames.append(Similarity::fingerprint(QImage(frame)));
        }
    }
    QVERIFY(Similarity::sameVideo(fingerprints[0], fingerprints[1]));
    const QString frame = dir.filePath(QStringLiteral("frame.jpg"));
    QVERIFY2(VideoTools::extractFrame(out, frame, 64, error), qPrintable(error));
    const QImage image(frame);
    QVERIFY(!image.isNull());
    QVERIFY(image.width() <= 64);
}

// A box: size, type, content.
static QByteArray box(const char *type, const QByteArray &content)
{
    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream << quint32(8 + content.size());
    data.append(type, 4);
    return data + content;
}

// A movie header of version 0 or 1.
static QByteArray movieHeader(int version, quint32 timescale, quint64 duration)
{
    QByteArray content;
    QDataStream stream(&content, QIODevice::WriteOnly);
    stream << quint8(version) << quint8(0) << quint16(0); // version, flags
    if (version == 0)
        stream << quint32(0) << quint32(0) << timescale << quint32(duration);
    else
        stream << quint64(0) << quint64(0) << timescale << duration;
    content.append(QByteArray(80, '\0')); // rate, volume, matrix, ...
    return box("mvhd", content);
}

// MP4 duration.
void TestVideoTools::readsMp4Duration()
{
    QTemporaryDir dir;
    // ftyp, a big mdat with a 64-bit size, then moov (with another box before mvhd)
    QByteArray mdat;
    {
        QDataStream stream(&mdat, QIODevice::WriteOnly);
        stream << quint32(1);
        mdat.append("mdat", 4);
        stream.device()->seek(8);
        stream << quint64(16 + 1000);
        mdat.append(QByteArray(1000, 'x'));
    }
    const QByteArray file = box("ftyp", QByteArray("isom\0\0\0\0isom", 12)) + mdat
        + box("moov", box("udta", QByteArray(20, 'u')) + movieHeader(0, 600, 7500)) + box("free", QByteArray(4, 'f'));
    const QString path = dir.filePath(QStringLiteral("v.mp4"));
    QFile out(path);
    QVERIFY(out.open(QIODevice::WriteOnly));
    out.write(file);
    out.close();
    FileByteSource source(path);
    QCOMPARE(Mp4Duration::read(source), 12.5);
    QCOMPARE(Mp4Duration::parseMovieHeader(movieHeader(1, 1000, 90061000).mid(8)), 90061.0);
    // no MP4: no length
    const QString text = dir.filePath(QStringLiteral("t.mp4"));
    QFile other(text);
    QVERIFY(other.open(QIODevice::WriteOnly));
    other.write("\x01\x02 this is no video at all");
    other.close();
    FileByteSource none(text);
    QCOMPARE(Mp4Duration::read(none), 0.0);
}

// QuickTime dates.
void TestVideoTools::patchesMovieDates()
{
    QByteArray keys("....com.apple.quicktime.creationdate....2023-07-14T10:20:30+0200....");
    QByteArray moov = box("moov", movieHeader(0, 600, 7500) + box("meta", keys));
    const qsizetype size = moov.size();
    const QDateTime when = QDateTime::fromSecsSinceEpoch(1104577200, QTimeZone::utc());
    QVERIFY(Redate::patchMovie(moov, when));
    QCOMPARE(moov.size(), size);
    QVERIFY(!moov.contains("2023-07-14T10:20:30+0200"));
    const QDateTime local = when.toLocalTime();
    QVERIFY(moov.contains(local.toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss")).toLatin1()));
    QCOMPARE(Mp4Duration::parseMovieHeader(moov.mid(16)), 12.5); // length unchanged
    // creation time (seconds since 1904) in the movie header
    const auto *bytes = reinterpret_cast<const uchar *>(moov.constData() + 16 + 4);
    QCOMPARE(qint64(qFromBigEndian<quint32>(bytes)) - 2082844800LL, qint64(1104577200));
    QByteArray other = box("free", QByteArray(8, 'x'));
    QVERIFY(!Redate::patchMovie(other, when));
}

QTEST_GUILESS_MAIN(TestVideoTools)
#include "tst_videotools.moc"
