#include "mediaitem.h"
#include <QStringList>

namespace {

// The lower-case extension of a file name ("" if none).
QString extensionOf(const QString &fileName)
{
    const int dot = fileName.lastIndexOf(QLatin1Char('.'));
    return dot < 0 ? QString() : fileName.mid(dot + 1).toLower();
}

} // namespace

// Whether the item is a video.
bool MediaItem::isVideo() const
{
    return kind == Kind::Video;
}

// The identity used for caches.
QString MediaItem::cacheKey() const
{
    return accountId + QLatin1Char('|') + key + QLatin1Char('|') + etag + QLatin1Char('|')
        + (deleted ? QStringLiteral("d") : QString());
}

// Whether the file name has a photo extension.
bool MediaItem::isPhotoFileName(const QString &fileName)
{
    static const QStringList photos = {QStringLiteral("jpg"),  QStringLiteral("jpeg"), QStringLiteral("png"),
                                       QStringLiteral("heic"), QStringLiteral("heif"), QStringLiteral("gif"),
                                       QStringLiteral("webp"), QStringLiteral("tif"),  QStringLiteral("tiff"),
                                       QStringLiteral("bmp"),  QStringLiteral("dng")};
    return photos.contains(extensionOf(fileName));
}

// Whether the file name has a video extension.
bool MediaItem::isVideoFileName(const QString &fileName)
{
    static const QStringList videos = {QStringLiteral("mov"), QStringLiteral("mp4"), QStringLiteral("m4v"),
                                       QStringLiteral("3gp"), QStringLiteral("avi"), QStringLiteral("mkv"),
                                       QStringLiteral("webm")};
    return videos.contains(extensionOf(fileName));
}

// Whether the file name is a photo or a video.
bool MediaItem::isMediaFileName(const QString &fileName)
{
    return isPhotoFileName(fileName) || isVideoFileName(fileName);
}
