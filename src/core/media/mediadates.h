#ifndef MEDIADATES_H
#define MEDIADATES_H

#include <QDateTime>
#include <QString>

// The date a photo or video on the disk was taken.
namespace MediaDates {

// EXIF date of photos, recording date of videos (ffprobe), else the file
// times (the older of creation and modification time), always as UTC.
QDateTime creationDateOf(const QString &path);

} // namespace MediaDates

#endif // MEDIADATES_H
