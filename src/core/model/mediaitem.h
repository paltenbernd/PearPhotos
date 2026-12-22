#ifndef MEDIAITEM_H
#define MEDIAITEM_H

#include <QDateTime>
#include <QString>

// One photo or video of an account, as Pear Photos keeps it in its index.
// The file itself stays where it is (iCloud, Nextcloud, the local copy of
// the Nextcloud desktop client); only small thumbnails are cached.
struct MediaItem
{
    enum class Kind { Photo = 0, Video = 1 };

    qint64 id = 0;            // row id in the index (stable while the item exists)
    QString accountId;
    QString key;              // Nextcloud: remote path; local folder: absolute file path; iCloud: asset record name
    QString folder;           // Nextcloud/local folder: the configured folder the item lies in; iCloud: empty
    QString fileName;         // e.g. "IMG_1234.HEIC"
    Kind kind = Kind::Photo;
    QDateTime created;        // when the photo was taken / the video recorded (UTC)
    qint64 size = 0;          // bytes of the original
    int width = 0;
    int height = 0;
    double duration = 0;      // seconds (videos)
    bool favorite = false;
    bool deleted = false;     // in "Recently Deleted" (Nextcloud trash bin / iCloud)
    QDateTime deletedAt;      // when it was deleted (if known)
    QString etag;             // Nextcloud ETag / iCloud asset record change tag / local: size and modification time
    QString fileId;           // Nextcloud file id (previews, trash bin)
    QString masterName;       // iCloud: the CPLMaster record (the original file)
    QString masterChangeTag;  // iCloud: change tag of the master record
    QString originalType;     // iCloud UTI ("public.heic") or Nextcloud MIME type
    QString originalUrl;      // iCloud: download URL of the original (expires after a while)
    QString renderUrl;        // iCloud: download URL of the edited version (JPEG), if the photo was edited
    QString thumbUrl;         // iCloud: download URL of the small JPEG thumbnail
    QString trashPath;        // Nextcloud: original path of an item in the trash bin
    QString localPath;        // local folder: the file on this computer (equal to key); empty otherwise
    bool fromApple = false;   // Nextcloud/local folder: Pear Photos brought the file over from iCloud
    QString previousKey;      // Nextcloud/local folder: where Pear Photos took the file from when it became a favorite

    // Whether the item is a video.
    bool isVideo() const;

    // The identity used for caches: account, key and version.
    QString cacheKey() const;

    // Whether the file name has a photo extension Pear Photos shows.
    static bool isPhotoFileName(const QString &fileName);

    // Whether the file name has a video extension Pear Photos shows.
    static bool isVideoFileName(const QString &fileName);

    // Whether the file name is a photo or a video.
    static bool isMediaFileName(const QString &fileName);
};

#endif // MEDIAITEM_H
