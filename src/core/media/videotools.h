#ifndef VIDEOTOOLS_H
#define VIDEOTOOLS_H

#include "geopoint.h"
#include <QDateTime>
#include <QString>
#include <QStringList>

// What ffprobe tells about a video file.
struct VideoInfo
{
    QString formatName;     // e.g. "mov,mp4,m4a,3gp,3g2,mj2"
    QString majorBrand;     // e.g. "qt  " (QuickTime) or "isom"/"mp42" (MP4)
    QString videoCodec;     // e.g. "hevc", "h264"
    QString audioCodec;     // e.g. "aac" ("" if no sound)
    QDateTime creationTime; // the recording date stored in the file (UTC), invalid if none
    double duration = 0;    // seconds
    int width = 0;
    int height = 0;
    GeoPoint location;      // where it was recorded (QuickTime/MP4 location tag), invalid if none
};

// Video helpers built on the ffmpeg and ffprobe programs: reading the
// recording date, converting to MP4 (H.264/AAC) with the recording date
// kept, and taking a still picture for the thumbnail.
namespace VideoTools {

// A location written as in ISO 6709 ("+50.1109+008.6821+112.000/"), as videos of phones store it;
// invalid if the text is none.
GeoPoint parseIso6709(const QString &text);

// Whether ffmpeg and ffprobe are installed.
bool isAvailable();

// Reads the properties of a video file.
bool probe(const QString &path, VideoInfo &info, QString &error);

// Parses the JSON output of "ffprobe -show_format -show_streams".
VideoInfo parseProbe(const QByteArray &json);

// Whether the video must be converted to become an MP4 with H.264 video.
bool needsConversion(const VideoInfo &info, const QString &fileName);

// Converts a video into an MP4 file with H.264 video and AAC sound. H.264
// video is copied without re-encoding. The recording date (created) is
// written into the file as creation_time.
bool convertToMp4(const QString &inputPath, const QString &outputPath, const QDateTime &created, QString &error);

// Writes a JPEG still picture of the video at atSeconds, at most maxSide pixels large.
bool extractFrame(const QString &inputPath, const QString &outputJpeg, int maxSide, QString &error,
                  double atSeconds = 0.5);

// The ffmpeg arguments convertToMp4() uses (for tests).
QStringList conversionArguments(const QString &inputPath, const QString &outputPath, const VideoInfo &info,
                                const QDateTime &created);

} // namespace VideoTools

#endif // VIDEOTOOLS_H
