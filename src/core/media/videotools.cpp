#include "videotools.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtCore/qtcore-config.h>
#if QT_CONFIG(process)
#include <QProcess>
#endif
#include <QRegularExpression>
#include <QStandardPaths>
#include <QThread>

namespace {

// Where a program is (the PATH, then the Homebrew folders and the program folder).
QString findProgram(const QString &program)
{
    const QString found = QStandardPaths::findExecutable(program);
    if (!found.isEmpty())
        return found;
    // programs started from the Dock or Qt Creator on macOS do not get the Homebrew PATH
    return QStandardPaths::findExecutable(program, {QStringLiteral("/opt/homebrew/bin"), QStringLiteral("/usr/local/bin"),
                                                    QCoreApplication::applicationDirPath()});
}

// Runs a program and waits for it (stopping it when the thread is asked to end).
bool run(const QString &program, const QStringList &arguments, QByteArray &output, QString &error, int timeoutMs)
{
    const QString executable = findProgram(program);
    if (executable.isEmpty()) {
        error = QCoreApplication::translate("VideoTools", "The program %1 is not installed (package ffmpeg).").arg(program);
        return false;
    }
#if !QT_CONFIG(process) // in the browser: no programs (and no ffmpeg) at all
    Q_UNUSED(arguments)
    Q_UNUSED(output)
    Q_UNUSED(timeoutMs)
    error = QCoreApplication::translate("VideoTools", "The program %1 is not installed (package ffmpeg).").arg(program);
    return false;
#else
    QProcess process;
    process.setProcessChannelMode(QProcess::SeparateChannels);
    process.start(executable, arguments);
    if (!process.waitForStarted(10000)) {
        error = QCoreApplication::translate("VideoTools", "%1 could not be started.").arg(program);
        return false;
    }
    int waited = 0;
    while (!process.waitForFinished(250)) {
        waited += 250;
        if (QThread::currentThread()->isInterruptionRequested() || waited > timeoutMs) {
            process.kill();
            process.waitForFinished(2000);
            error = QCoreApplication::translate("VideoTools", "%1 was stopped.").arg(program);
            return false;
        }
    }
    output = process.readAllStandardOutput();
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        const QByteArray log = process.readAllStandardError().trimmed();
        error = QCoreApplication::translate("VideoTools", "%1 failed: %2").arg(program, QString::fromUtf8(log.right(300)));
        return false;
    }
    return true;
#endif
}

} // namespace

// Whether ffmpeg and ffprobe are installed.
bool VideoTools::isAvailable()
{
#if !QT_CONFIG(process)
    return false;
#else
    return !findProgram(QStringLiteral("ffmpeg")).isEmpty() && !findProgram(QStringLiteral("ffprobe")).isEmpty();
#endif
}

// Parses the JSON output of ffprobe.
VideoInfo VideoTools::parseProbe(const QByteArray &json)
{
    VideoInfo info;
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    const QJsonObject format = root.value(QStringLiteral("format")).toObject();
    info.formatName = format.value(QStringLiteral("format_name")).toString();
    info.duration = format.value(QStringLiteral("duration")).toString().toDouble();
    const QJsonObject tags = format.value(QStringLiteral("tags")).toObject();
    info.majorBrand = tags.value(QStringLiteral("major_brand")).toString();
    QString created = tags.value(QStringLiteral("com.apple.quicktime.creationdate")).toString();
    if (created.isEmpty())
        created = tags.value(QStringLiteral("creation_time")).toString();
    info.creationTime = QDateTime::fromString(created, Qt::ISODateWithMs);
    if (!info.creationTime.isValid())
        info.creationTime = QDateTime::fromString(created, Qt::ISODate);
    if (info.creationTime.isValid()) {
        info.creationTime = info.creationTime.toUTC();
        if (info.creationTime.toSecsSinceEpoch() <= 0) // "1970-01-01" or "1904-01-01" = no date
            info.creationTime = QDateTime();
    }
    QString location = tags.value(QStringLiteral("com.apple.quicktime.location.ISO6709")).toString();
    if (location.isEmpty())
        location = tags.value(QStringLiteral("location")).toString();
    if (location.isEmpty())
        location = tags.value(QStringLiteral("location-eng")).toString();
    info.location = parseIso6709(location);
    const QJsonArray streams = root.value(QStringLiteral("streams")).toArray();
    for (const QJsonValue &value : streams) {
        const QJsonObject stream = value.toObject();
        const QString type = stream.value(QStringLiteral("codec_type")).toString();
        if (type == QLatin1String("video") && info.videoCodec.isEmpty()
            && stream.value(QStringLiteral("disposition")).toObject().value(QStringLiteral("attached_pic")).toInt() == 0) {
            info.videoCodec = stream.value(QStringLiteral("codec_name")).toString();
            info.width = stream.value(QStringLiteral("width")).toInt();
            info.height = stream.value(QStringLiteral("height")).toInt();
        } else if (type == QLatin1String("audio") && info.audioCodec.isEmpty()) {
            info.audioCodec = stream.value(QStringLiteral("codec_name")).toString();
        }
    }
    return info;
}

// A location written as in ISO 6709.
GeoPoint VideoTools::parseIso6709(const QString &text)
{
    GeoPoint point;
    static const QRegularExpression pattern(QStringLiteral("^\\s*([+-]\\d+(?:\\.\\d+)?)([+-]\\d+(?:\\.\\d+)?)"));
    const QRegularExpressionMatch match = pattern.match(text);
    if (!match.hasMatch())
        return point;
    const double latitude = match.captured(1).toDouble();
    const double longitude = match.captured(2).toDouble();
    if (qAbs(latitude) > 90 || qAbs(longitude) > 180 || (latitude == 0 && longitude == 0))
        return point;
    point.valid = true;
    point.latitude = latitude;
    point.longitude = longitude;
    return point;
}

// Reads the properties of a video file.
bool VideoTools::probe(const QString &path, VideoInfo &info, QString &error)
{
    QByteArray output;
    if (!run(QStringLiteral("ffprobe"),
             {QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-print_format"), QStringLiteral("json"),
              QStringLiteral("-show_format"), QStringLiteral("-show_streams"), path},
             output, error, 60000))
        return false;
    info = parseProbe(output);
    if (info.videoCodec.isEmpty()) {
        error = QCoreApplication::translate("VideoTools", "The file contains no video.");
        return false;
    }
    return true;
}

// Whether the video must be converted.
bool VideoTools::needsConversion(const VideoInfo &info, const QString &fileName)
{
    const bool mp4Name = fileName.toLower().endsWith(QLatin1String(".mp4"));
    const bool mp4Brand = !info.majorBrand.trimmed().isEmpty() && info.majorBrand.trimmed() != QLatin1String("qt");
    const bool audioOk = info.audioCodec.isEmpty() || info.audioCodec == QLatin1String("aac")
        || info.audioCodec == QLatin1String("mp3");
    return !(mp4Name && mp4Brand && info.videoCodec == QLatin1String("h264") && audioOk);
}

// The ffmpeg arguments for the conversion.
QStringList VideoTools::conversionArguments(const QString &inputPath, const QString &outputPath, const VideoInfo &info,
                                            const QDateTime &created)
{
    QStringList arguments = {QStringLiteral("-y"), QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-i"),
                             inputPath, QStringLiteral("-map"), QStringLiteral("0:v:0"), QStringLiteral("-map"),
                             QStringLiteral("0:a:0?"), QStringLiteral("-map_metadata"), QStringLiteral("0")};
    if (info.videoCodec == QLatin1String("h264"))
        arguments << QStringLiteral("-c:v") << QStringLiteral("copy");
    else
        arguments << QStringLiteral("-c:v") << QStringLiteral("libx264") << QStringLiteral("-preset")
                  << QStringLiteral("medium") << QStringLiteral("-crf") << QStringLiteral("20")
                  << QStringLiteral("-pix_fmt") << QStringLiteral("yuv420p");
    if (info.audioCodec == QLatin1String("aac"))
        arguments << QStringLiteral("-c:a") << QStringLiteral("copy");
    else
        arguments << QStringLiteral("-c:a") << QStringLiteral("aac") << QStringLiteral("-b:a") << QStringLiteral("192k");
    if (created.isValid())
        arguments << QStringLiteral("-metadata")
                  << QStringLiteral("creation_time=") + created.toUTC().toString(Qt::ISODateWithMs);
    arguments << QStringLiteral("-movflags") << QStringLiteral("+faststart") << QStringLiteral("-f")
              << QStringLiteral("mp4") << outputPath;
    return arguments;
}

// Converts a video into an MP4 file with H.264 video and AAC sound.
bool VideoTools::convertToMp4(const QString &inputPath, const QString &outputPath, const QDateTime &created,
                              QString &error)
{
    VideoInfo info;
    if (!probe(inputPath, info, error))
        return false;
    const QDateTime date = created.isValid() ? created : info.creationTime;
    QByteArray output;
    // one hour per conversion at most (long 4K videos take a while)
    if (!run(QStringLiteral("ffmpeg"), conversionArguments(inputPath, outputPath, info, date), output, error, 3600000)) {
        QFile::remove(outputPath);
        return false;
    }
    return true;
}

// Writes a JPEG still picture of the video.
bool VideoTools::extractFrame(const QString &inputPath, const QString &outputJpeg, int maxSide, QString &error,
                              double atSeconds)
{
    const QString scale = QStringLiteral("scale=w=%1:h=%1:force_original_aspect_ratio=decrease").arg(maxSide);
    QByteArray output;
    const QStringList arguments = {QStringLiteral("-y"), QStringLiteral("-v"), QStringLiteral("error"),
                                   QStringLiteral("-ss"), QString::number(atSeconds, 'f', 3), QStringLiteral("-i"),
                                   inputPath,
                                   QStringLiteral("-frames:v"), QStringLiteral("1"), QStringLiteral("-vf"), scale,
                                   QStringLiteral("-q:v"), QStringLiteral("4"), outputJpeg};
    if (run(QStringLiteral("ffmpeg"), arguments, output, error, 60000) && QFile::exists(outputJpeg))
        return true;
    // very short clips: take the first frame instead
    QStringList fromStart = arguments;
    fromStart.removeAt(4);
    fromStart.removeAt(3);
    return run(QStringLiteral("ffmpeg"), fromStart, output, error, 60000) && QFile::exists(outputJpeg);
}
