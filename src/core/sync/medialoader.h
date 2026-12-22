#ifndef MEDIALOADER_H
#define MEDIALOADER_H

#include "model/mediaitem.h"
#include "storage/credentialstore.h"
#include "storage/librarystore.h"
#include "sync/accountconnections.h"
#include <QImage>
#include <QList>
#include <QObject>
#include <QTimer>
#include <QSet>
#include <memory>

// Shared part of the two loaders below: the index, the connections and the cache folder.
class LoaderBase : public QObject
{
    Q_OBJECT
public:
    // Works on the index at databasePath and the cache folder cacheDirectory.
    LoaderBase(const QString &databasePath, const QString &cacheDirectory, bool useKeyring,
               const QString &credentialDirectory, QObject *parent = nullptr);

    // Frees the connections.
    ~LoaderBase() override;

    // Removes the oldest files of a cache folder until it is smaller than maxBytes.
    static void pruneDirectory(const QString &directory, qint64 maxBytes);

public slots:
    // Closes the database and the connections (called in the thread before it ends).
    void releaseResources();

protected:
    // Opens the database and the connections on first use (in the worker thread).
    void ensureOpen();

    QString m_databasePath;
    QString m_cacheDirectory;
    bool m_useKeyring;
    QString m_credentialDirectory;
    QTimer m_sleepTimer; // browser: lets the thread sleep while idle (WebPlatform::keepThreadAsleep)
    std::unique_ptr<CredentialStore> m_credentials;
    std::unique_ptr<LibraryStore> m_store;
    std::unique_ptr<AccountConnections> m_connections;
};

// Makes the thumbnails of the grid, in a thread of its own. The newest
// request is served first (that is what is visible). Thumbnails come from
// the file in a local folder, the Nextcloud preview service or the small
// JPEG iCloud keeps, and are cached as small JPEG files (at most
// 300 MB in ~/.cache/pearphotos/thumbnails).
class ThumbnailLoader : public LoaderBase
{
    Q_OBJECT
public:
    // Edge length of the cached thumbnails.
    static const int kSize = 512;

    // Works on the index at databasePath and the cache folder cacheDirectory.
    ThumbnailLoader(const QString &databasePath, const QString &cacheDirectory, bool useKeyring,
                    const QString &credentialDirectory, QObject *parent = nullptr);

    // The cache file of an item's thumbnail.
    static QString cacheFile(const QString &cacheDirectory, const MediaItem &item);

public slots:
    // Asks for the thumbnail of an item.
    void request(qint64 itemId);

    // Makes the fingerprints of photos that might be duplicates (after the thumbnails asked for;
    // each photo once per run); fingerprintsReady() follows.
    void fingerprint(const QList<qint64> &itemIds);

    // Forgets all waiting requests (e.g. the view changed).
    void clearQueue();

signals:
    // The length of a video became known (Nextcloud lists none).
    void durationFound(qint64 itemId, double seconds);
    // The fingerprints asked for are made (the duplicates can be shown again).
    void fingerprintsReady();
    // A thumbnail is ready (null image: none could be made).
    void thumbnailReady(qint64 itemId, const QImage &image);
    // A waiting request was dropped (queue too long or cleared); it has to be asked again.
    void dropped(qint64 itemId);

private slots:
    // Makes the thumbnail of the newest request.
    void processNext();

private:
    // Finds out the length of a video in Nextcloud or iCloud (MP4/MOV header; only a few bytes are read,
    // online through range requests; renewed iCloud download URLs end up in item).
    double videoDuration(MediaItem &item);

    // The thumbnail of an item: from the cache, otherwise made and put into the cache.
    QImage thumbnail(MediaItem &item);

    // Makes the next fingerprint asked for.
    void makeNextFingerprint();

    // Makes a thumbnail of an item (not from the cache).
    QImage produce(MediaItem &item);

    QList<qint64> m_queue;
    QSet<qint64> m_queued;
    bool m_scheduled = false;
    bool m_busy = false; // a thumbnail is being made (the network wait runs a local event loop)
    bool m_pruned = false;
    QSet<qint64> m_durationTried; // videos whose length was looked for (once per run)
    QList<qint64> m_fingerprintQueue;
    QSet<qint64> m_fingerprintTried; // photos whose fingerprint was made or tried (once per run)
};

// Loads the full photo or the video file for the viewer, in a thread of its
// own. Only the newest request counts. Files of a local folder are read
// directly; online files are downloaded into a cache (at most 2 GB in ~/.cache/pearphotos/originals).
class OriginalLoader : public LoaderBase
{
    Q_OBJECT
public:
    // Works on the index at databasePath and the cache folder cacheDirectory.
    OriginalLoader(const QString &databasePath, const QString &cacheDirectory, bool useKeyring,
                   const QString &credentialDirectory, QObject *parent = nullptr);

public slots:
    // Asks for the photo or video of an item.
    void open(qint64 itemId);

    // Asks where an item was taken (EXIF GPS data of a photo, location tag of a video): read
    // from the original, loaded into the cache if needed (not for very large online videos).
    void locate(qint64 itemId);
public:
    // The folder of the thumbnails (shown when the original cannot be loaded; default: the folder
    // "thumbnails" next to the cache folder). Call before the loader runs in its thread.
    void setThumbnailDirectory(const QString &directory);

signals:
    // The photo is ready.
    void imageReady(qint64 itemId, const QImage &image);
    // The video file is ready to be played.
    void videoReady(qint64 itemId, const QString &path);
    // Loading failed.
    void failed(qint64 itemId, const QString &error);
    // Where an item was taken (found: false if the file has no location; error: why it is not known).
    void located(qint64 itemId, bool found, double latitude, double longitude, const QString &error);

private slots:
    // Loads the newest request.
    void processNext();

private:
    // A file on the disk with the content of the item (local copy or cached download).
    bool localFile(MediaItem &item, QString &path, QString &error);

    // Loads one item and reports the result.
    void load(qint64 id);

    // Finds out where an item was taken and reports it.
    void locateNow(qint64 id);
    // Whether a file name is that of a HEIC/HEIF picture.
    static bool isHeifName(const QString &fileName);
    // The preview of a Nextcloud item made by the server (null image with error if there is none).
    QImage serverPreview(const MediaItem &item, int side, QString &error);

    // Online videos larger than this are not loaded only to find out where they were taken.
    static constexpr qint64 kMaxVideoToLocate = 300 * 1024 * 1024;

    QString m_thumbnailDirectory;
    qint64 m_wanted = 0;
    bool m_openPending = false;  // open() asked for m_wanted
    qint64 m_locateWanted = 0;   // locate() asked for this item
    bool m_scheduled = false;
    bool m_busy = false; // an item is being loaded (the network wait runs a local event loop)
};

#endif // MEDIALOADER_H
