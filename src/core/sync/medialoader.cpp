#include "medialoader.h"
#include "web/webplatform.h"
#include "media/exif.h"
#include "media/mediadecoder.h"
#include "media/mp4duration.h"
#include "media/similarity.h"
#include "media/videotools.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImageWriter>
#include <QTimer>
#include <QUuid>
#include <algorithm>

namespace {

#ifdef Q_OS_WASM
// in the browser: the thumbnails are kept in its IndexedDB, the originals in the memory of the tab
const qint64 kThumbnailCacheBytes = 150LL * 1024 * 1024;
const qint64 kOriginalCacheBytes = 400LL * 1024 * 1024;
#else
const qint64 kThumbnailCacheBytes = 300LL * 1024 * 1024;
const qint64 kOriginalCacheBytes = 2048LL * 1024 * 1024;
#endif
// Edge length of the preview that stands in for a HEIC picture where it cannot be decoded.
const int kHeifPreviewSide = 2048;
const int kMaxQueue = 600;
const int kViewerMaxSide = 4096;

// A file of a cache folder with its size and time (for pruning).
struct CachedFile
{
    QString path;
    qint64 size = 0;
    QDateTime used;
};

// Orders cache files from the oldest to the newest use.
bool usedEarlier(const CachedFile &a, const CachedFile &b)
{
    return a.used < b.used;
}

// The hash of a text as hex (cache file names).
QString hashOf(const QString &text)
{
    return QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha1).toHex());
}

// The lower-case extension of a file name with dot ("" if none).
QString dottedExtension(const QString &name)
{
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    return dot < 0 ? QString() : name.mid(dot).toLower();
}

} // namespace

// Works on the index at databasePath and the cache folder cacheDirectory.
LoaderBase::LoaderBase(const QString &databasePath, const QString &cacheDirectory, bool useKeyring,
                       const QString &credentialDirectory, QObject *parent)
    : QObject(parent)
    , m_databasePath(databasePath)
    , m_cacheDirectory(cacheDirectory)
    , m_useKeyring(useKeyring)
    , m_credentialDirectory(credentialDirectory)
{
    WebPlatform::keepThreadAsleep(m_sleepTimer, *this); // browser: see there
}

// Frees the connections.
LoaderBase::~LoaderBase() = default;

// Opens the database and the connections on first use.
void LoaderBase::ensureOpen()
{
    if (m_store)
        return;
    QDir().mkpath(m_cacheDirectory);
    m_credentials = std::make_unique<CredentialStore>(m_useKeyring, m_credentialDirectory);
    m_store = std::make_unique<LibraryStore>(m_databasePath);
    m_connections = std::make_unique<AccountConnections>(*m_credentials);
}

// Closes the database and the connections.
void LoaderBase::releaseResources()
{
    m_connections.reset();
    m_store.reset();
    m_credentials.reset();
}

// Removes the oldest files of a cache folder until it is smaller than maxBytes.
void LoaderBase::pruneDirectory(const QString &directory, qint64 maxBytes)
{
    QList<CachedFile> files;
    qint64 total = 0;
    QDirIterator it(directory, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const QFileInfo info = it.fileInfo();
        CachedFile file;
        file.path = info.filePath();
        file.size = info.size();
        file.used = qMax(info.lastModified(), info.lastRead());
        total += file.size;
        files.append(file);
    }
    if (total <= maxBytes)
        return;
    std::sort(files.begin(), files.end(), usedEarlier);
    for (const CachedFile &file : files) {
        if (total <= maxBytes * 8 / 10) // prune to 80 % so this does not run on every new file
            break;
        if (QFile::remove(file.path))
            total -= file.size;
    }
}

// Works on the index at databasePath and the cache folder cacheDirectory.
ThumbnailLoader::ThumbnailLoader(const QString &databasePath, const QString &cacheDirectory, bool useKeyring,
                                 const QString &credentialDirectory, QObject *parent)
    : LoaderBase(databasePath, cacheDirectory, useKeyring, credentialDirectory, parent)
{
}

// The cache file of an item's thumbnail.
QString ThumbnailLoader::cacheFile(const QString &cacheDirectory, const MediaItem &item)
{
    const QString hash = hashOf(item.cacheKey());
    return cacheDirectory + QLatin1Char('/') + hash.left(2) + QLatin1Char('/') + hash + QStringLiteral(".jpg");
}

// Asks for the thumbnail of an item.
void ThumbnailLoader::request(qint64 itemId)
{
    if (m_queued.contains(itemId)) {
        m_queue.removeOne(itemId); // asked again: it is visible now, so it moves to the front
    } else {
        m_queued.insert(itemId);
    }
    m_queue.append(itemId);
    while (m_queue.size() > kMaxQueue) {
        const qint64 oldest = m_queue.takeFirst(); // asked longest ago: most likely scrolled away
        m_queued.remove(oldest);
        emit dropped(oldest);
    }
    if (!m_scheduled) {
        m_scheduled = true;
        QTimer::singleShot(0, this, &ThumbnailLoader::processNext);
    }
}

// Forgets all waiting requests.
void ThumbnailLoader::clearQueue()
{
    const QList<qint64> waiting = m_queue;
    m_queue.clear();
    m_queued.clear();
    for (const qint64 id : waiting)
        emit dropped(id);
}

// Makes the thumbnail of the newest request.
void ThumbnailLoader::processNext()
{
    m_scheduled = false;
    if ((m_queue.isEmpty() && m_fingerprintQueue.isEmpty()) || m_busy)
        return; // nothing to do, or called from the event loop of a running download
    m_busy = true;
    ensureOpen();
    if (!m_pruned) {
        pruneDirectory(m_cacheDirectory, kThumbnailCacheBytes);
        m_pruned = true;
    }
    if (m_queue.isEmpty()) { // thumbnails the user waits for come first
        makeNextFingerprint();
        m_busy = false;
        if (!m_fingerprintQueue.isEmpty() || !m_queue.isEmpty()) {
            m_scheduled = true;
            QTimer::singleShot(0, this, &ThumbnailLoader::processNext);
        }
        return;
    }
    const qint64 id = m_queue.takeLast();
    m_queued.remove(id);
    MediaItem item = m_store->item(id);
    QImage image;
    if (item.id != 0)
        image = thumbnail(item);
    emit thumbnailReady(id, image);
    if (item.id != 0 && item.isVideo() && item.duration <= 0 && !item.deleted && !m_durationTried.contains(id)) {
        m_durationTried.insert(id);
        const QString urlBefore = item.originalUrl;
        const double seconds = videoDuration(item);
        if (seconds > 0 || item.originalUrl != urlBefore) {
            MediaItem current = m_store->item(id);
            if (seconds > 0)
                current.duration = seconds;
            if (item.originalUrl != urlBefore) { // renewed download URLs
                current.originalUrl = item.originalUrl;
                current.renderUrl = item.renderUrl;
                current.thumbUrl = item.thumbUrl;
                current.etag = item.etag;
                current.masterChangeTag = item.masterChangeTag;
            }
            m_store->updateItem(current);
            if (seconds > 0)
                emit durationFound(id, seconds);
        }
    }
    m_busy = false;
    if ((!m_queue.isEmpty() || !m_fingerprintQueue.isEmpty()) && !m_scheduled) {
        m_scheduled = true;
        QTimer::singleShot(0, this, &ThumbnailLoader::processNext);
    }
}

// The thumbnail of an item, from the cache or made.
QImage ThumbnailLoader::thumbnail(MediaItem &item)
{
    const QString cached = cacheFile(m_cacheDirectory, item);
    if (QFileInfo::exists(cached))
        return QImage(cached);
    const QImage image = produce(item);
    if (!image.isNull()) {
        QDir().mkpath(QFileInfo(cached).absolutePath());
        QImageWriter writer(cached, "jpg");
        writer.setQuality(85);
        writer.write(image.convertToFormat(QImage::Format_RGB888));
    }
    return image;
}

// Makes the fingerprints of photos that might be duplicates.
void ThumbnailLoader::fingerprint(const QList<qint64> &itemIds)
{
    bool added = false;
    for (const qint64 id : itemIds) {
        if (m_fingerprintTried.contains(id))
            continue;
        m_fingerprintTried.insert(id);
        m_fingerprintQueue.append(id);
        added = true;
    }
    if (added && !m_scheduled) {
        m_scheduled = true;
        QTimer::singleShot(0, this, &ThumbnailLoader::processNext);
    }
}

// Makes the next fingerprint asked for.
void ThumbnailLoader::makeNextFingerprint()
{
    MediaItem item = m_store->item(m_fingerprintQueue.takeFirst());
    if (item.id != 0 && !item.isVideo()) {
        const QImage image = thumbnail(item); // 512 pixels: plenty for the fingerprint
        if (!image.isNull())
            m_store->saveFingerprint(item.cacheKey(), Similarity::fingerprint(image));
        // no image (e.g. offline): nothing stored, tried again in the next run
    }
    if (m_fingerprintQueue.isEmpty())
        emit fingerprintsReady();
}


// The original of an iCloud video, read through range requests.
class ICloudByteSource : public ByteSource
{
public:
    // Reads the original of item through photos (renewed download URLs end up in item).
    ICloudByteSource(ICloudPhotos &photos, MediaItem &item)
        : m_photos(photos)
        , m_item(item)
    {
    }

    // The size of the file.
    qint64 size() const override { return m_item.size; }

    // Reads a piece of the file.
    bool read(qint64 offset, qint64 length, QByteArray &data) override
    {
        return m_photos.readOriginal(m_item, offset, length, data);
    }

private:
    ICloudPhotos &m_photos;
    MediaItem &m_item;
};

// Finds out the length of a video from its movie header.
double ThumbnailLoader::videoDuration(MediaItem &item)
{
    if (!item.localPath.isEmpty() && QFileInfo(item.localPath).isFile()) {
        FileByteSource file(item.localPath);
        return Mp4Duration::read(file);
    }
    const Account account = m_store->account(item.accountId);
    if (account.id.isEmpty() || item.size <= 0)
        return 0;
    if (account.isICloud()) {
        QString error;
        if (!m_connections->ensureICloud(account, error))
            return 0;
        ICloudPhotos &photos = m_connections->photos(account);
        ICloudByteSource original(photos, item);
        return Mp4Duration::read(original);
    }
    if (!account.isOnlineNextcloud())
        return 0;
    WebDavByteSource remote(m_connections->dav(account), item.key, item.size);
    return Mp4Duration::read(remote);
}

// Makes a thumbnail of an item.
QImage ThumbnailLoader::produce(MediaItem &item)
{
    const Account account = m_store->account(item.accountId);
    if (account.id.isEmpty())
        return QImage();
    const QString temp = m_cacheDirectory + QStringLiteral("/tmp-") + QUuid::createUuid().toString(QUuid::Id128);
    QImage image;
    if (account.isICloud()) {
        QString error;
        if (m_connections->ensureICloud(account, error)) {
            ICloudPhotos &photos = m_connections->photos(account);
            const QStringList urlsBefore = {item.thumbUrl, item.renderUrl, item.originalUrl};
            if (!item.thumbUrl.isEmpty() && photos.download(item, item.thumbUrl, temp))
                image = MediaDecoder::load(temp, kSize);
            if (image.isNull() && !item.isVideo() && item.size < 40LL * 1024 * 1024) {
                // no usable thumbnail from Apple: the (edited) photo itself, as on Nextcloud
                const QString url = item.renderUrl.isEmpty() ? item.originalUrl : item.renderUrl;
                if (!url.isEmpty() && photos.download(item, url, temp))
                    image = MediaDecoder::load(temp, kSize);
            }
            if (urlsBefore != QStringList{item.thumbUrl, item.renderUrl, item.originalUrl}) // renewed download URLs
                m_store->updateItem(item);
        }
        QFile::remove(temp);
        return image;
    }
    if (!item.localPath.isEmpty() && QFileInfo(item.localPath).isFile()) {
        if (item.isVideo()) {
            QString error;
            const QString frame = temp + QStringLiteral(".jpg");
            if (VideoTools::isAvailable() && VideoTools::extractFrame(item.localPath, frame, kSize, error))
                image = QImage(frame);
            QFile::remove(frame);
        } else {
            image = MediaDecoder::load(item.localPath, kSize);
        }
        if (!image.isNull())
            return image;
    }
    if (account.isLocal())
        return image; // a local folder is never read over the network
    WebDavClient &dav = m_connections->dav(account);
    QByteArray data;
    if (!item.fileId.isEmpty() && dav.preview(item.fileId, kSize, item.deleted, data)) {
        image.loadFromData(data);
        if (!image.isNull())
            return image;
    }
    // no preview on the server (e.g. HEIC without the preview app): photos up to 40 MB are fetched whole
    if (!item.deleted && !item.isVideo() && item.size < 40LL * 1024 * 1024 && dav.download(item.key, temp)) {
        image = MediaDecoder::load(temp, kSize);
        QFile::remove(temp);
    }
    return image;
}

// Works on the index at databasePath and the cache folder cacheDirectory.
OriginalLoader::OriginalLoader(const QString &databasePath, const QString &cacheDirectory, bool useKeyring,
                               const QString &credentialDirectory, QObject *parent)
    : LoaderBase(databasePath, cacheDirectory, useKeyring, credentialDirectory, parent)
{
    m_thumbnailDirectory = QFileInfo(cacheDirectory).absolutePath() + QStringLiteral("/thumbnails");
}

// The folder of the thumbnails.
void OriginalLoader::setThumbnailDirectory(const QString &directory)
{
    m_thumbnailDirectory = directory;
}

// Asks for the photo or video of an item.
void OriginalLoader::open(qint64 itemId)
{
    m_wanted = itemId;
    m_openPending = true;
    if (!m_scheduled) {
        m_scheduled = true;
        QTimer::singleShot(0, this, &OriginalLoader::processNext);
    }
}

// A file on the disk with the content of the item.
bool OriginalLoader::localFile(MediaItem &item, QString &path, QString &error)
{
    if (!item.localPath.isEmpty() && QFileInfo(item.localPath).isFile()) {
        path = item.localPath;
        return true;
    }
    const Account account = m_store->account(item.accountId);
    if (account.id.isEmpty()) {
        error = QCoreApplication::translate("OriginalLoader", "The account no longer exists.");
        return false;
    }
    if (account.isLocal()) {
        error = QCoreApplication::translate("OriginalLoader", "The file %1 no longer exists.").arg(item.key);
        return false;
    }
    const bool edited = account.isICloud() && !item.renderUrl.isEmpty();
    path = m_cacheDirectory + QLatin1Char('/') + hashOf(item.cacheKey())
        + (edited ? QStringLiteral(".jpg") : dottedExtension(item.fileName));
    if (QFileInfo::exists(path)) {
        QFile used(path); // opening counts as use for the pruning
        if (used.open(QIODevice::ReadOnly))
            used.close();
        return true;
    }
    pruneDirectory(m_cacheDirectory, kOriginalCacheBytes);
    const QString partial = path + QStringLiteral(".part");
    bool ok = false;
    if (account.isICloud()) {
        if (m_connections->ensureICloud(account, error)) {
            ICloudPhotos &photos = m_connections->photos(account);
            ok = photos.download(item, edited ? item.renderUrl : item.originalUrl, partial);
            if (!ok)
                error = photos.errorString();
            m_store->updateItem(item);
        }
    } else if (item.deleted) {
        error = QCoreApplication::translate("OriginalLoader",
                                            "Items in the Nextcloud trash bin can only be shown as a preview.");
    } else {
        WebDavClient &dav = m_connections->dav(account);
        ok = dav.download(item.key, partial);
        if (!ok)
            error = dav.errorString();
    }
    if (!ok) {
        QFile::remove(partial);
        return false;
    }
    QFile::remove(path);
    return QFile::rename(partial, path);
}

// Loads the newest request.
void OriginalLoader::processNext()
{
    m_scheduled = false;
    if (m_busy)
        return; // called from the event loop of a running download: done afterwards
    m_busy = true;
    ensureOpen();
    if (m_openPending) {
        m_openPending = false;
        load(m_wanted);
    }
    if (m_locateWanted != 0) {
        const qint64 id = m_locateWanted;
        m_locateWanted = 0;
        locateNow(id);
    }
    m_busy = false;
    if ((m_openPending || m_locateWanted != 0) && !m_scheduled) { // asked for meanwhile
        m_scheduled = true;
        QTimer::singleShot(0, this, &OriginalLoader::processNext);
    }
}

// Asks where an item was taken.
void OriginalLoader::locate(qint64 itemId)
{
    m_locateWanted = itemId;
    if (!m_scheduled) {
        m_scheduled = true;
        QTimer::singleShot(0, this, &OriginalLoader::processNext);
    }
}

// Finds out where an item was taken.
void OriginalLoader::locateNow(qint64 id)
{
    MediaItem item = m_store->item(id);
    if (item.id == 0) {
        emit located(id, false, 0, 0, QCoreApplication::translate("OriginalLoader", "The item no longer exists."));
        return;
    }
    const bool local = !item.localPath.isEmpty() && QFileInfo(item.localPath).isFile();
    if (item.isVideo() && !local && item.size > kMaxVideoToLocate) {
        emit located(id, false, 0, 0,
                     QCoreApplication::translate("OriginalLoader",
                                                 "not determined: the video is only online and very large"));
        return;
    }
    QString path;
    QString error;
    if (!localFile(item, path, error)) {
        emit located(id, false, 0, 0, error);
        return;
    }
    GeoPoint point;
    if (!item.isVideo() && MediaDecoder::isHeif(path) && !MediaDecoder::canDecodeHeif()) {
        emit located(id, false, 0, 0, QCoreApplication::translate("MediaDecoder", "HEIC pictures cannot be decoded here."));
        return;
    }
    if (item.isVideo()) {
        VideoInfo info;
        if (!VideoTools::probe(path, info, error)) {
            emit located(id, false, 0, 0, error);
            return;
        }
        point = info.location;
    } else {
        point = Exif::location(MediaDecoder::exifOf(path));
    }
    emit located(id, point.valid, point.latitude, point.longitude, QString());
}

// Whether a file name is that of a HEIC/HEIF picture.
bool OriginalLoader::isHeifName(const QString &fileName)
{
    const QString lower = fileName.toLower();
    return lower.endsWith(QLatin1String(".heic")) || lower.endsWith(QLatin1String(".heif"));
}

// The preview of a Nextcloud item made by the server (null image with error if there is none).
QImage OriginalLoader::serverPreview(const MediaItem &item, int side, QString &error)
{
    const Account account = m_store->account(item.accountId);
    QByteArray data;
    if (account.type == Account::Type::Nextcloud && !item.fileId.isEmpty()) {
        WebDavClient &dav = m_connections->dav(account);
        if (dav.preview(item.fileId, side, item.deleted, data)) {
            const QImage image = QImage::fromData(data);
            if (!image.isNull())
                return image;
        }
        error = dav.errorString();
    }
    if (error.isEmpty())
        error = QCoreApplication::translate("MediaDecoder", "HEIC pictures cannot be decoded here.");
    return QImage();
}

// Loads one item and reports the result.
void OriginalLoader::load(qint64 id)
{
    MediaItem item = m_store->item(id);
    if (item.id == 0) {
        emit failed(id, QCoreApplication::translate("OriginalLoader", "The item no longer exists."));
        return;
    }
    QString path;
    QString error;
    if (!item.isVideo() && !MediaDecoder::canDecodeHeif() && isHeifName(item.fileName)) {
        // no libheif (browser): the Nextcloud makes a large preview
        const QImage preview = serverPreview(item, kHeifPreviewSide, error);
        if (m_wanted != id)
            return;
        if (preview.isNull())
            emit failed(id, error);
        else
            emit imageReady(id, preview);
        return;
    }
    if (!localFile(item, path, error)) {
        // trash bin items and offline: at least the preview
        const QString thumbnail = ThumbnailLoader::cacheFile(m_thumbnailDirectory, item);
        if (!item.isVideo() && QFileInfo::exists(thumbnail))
            emit imageReady(id, QImage(thumbnail));
        else
            emit failed(id, error);
        return;
    }
    if (m_wanted != id)
        return; // the user has moved on meanwhile
    if (item.isVideo()) {
        emit videoReady(id, path);
        return;
    }
    const QImage image = MediaDecoder::load(path, kViewerMaxSide, &error);
    if (image.isNull())
        emit failed(id, error);
    else
        emit imageReady(id, image);
}
