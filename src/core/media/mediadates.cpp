#include "mediadates.h"
#include "mediadecoder.h"
#include "model/mediaitem.h"
#include "videotools.h"
#include <QFileInfo>

// The date a photo or video on the disk was taken.
QDateTime MediaDates::creationDateOf(const QString &path)
{
    if (MediaItem::isPhotoFileName(path) || MediaDecoder::isHeif(path)) {
        const QDateTime taken = MediaDecoder::dateTaken(path);
        if (taken.isValid())
            return taken;
    } else if (MediaItem::isVideoFileName(path) && VideoTools::isAvailable()) {
        VideoInfo info;
        QString error;
        if (VideoTools::probe(path, info, error) && info.creationTime.isValid())
            return info.creationTime;
    }
    const QFileInfo info(path);
    const QDateTime birth = info.birthTime();
    const QDateTime modified = info.lastModified();
    if (birth.isValid() && birth < modified)
        return birth.toUTC();
    return modified.toUTC();
}
