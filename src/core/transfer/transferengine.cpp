#include "transferengine.h"
#include "web/webplatform.h"
#include "model/duplicatescan.h"
#include <QImageReader>
#include <QBuffer>
#include "sync/medialoader.h"
#include "media/exif.h"
#include "media/mediadates.h"
#include "media/mediadecoder.h"
#include "media/redate.h"
#include "media/videotools.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QThread>
#include <QTimeZone>
#include <QUuid>
#include <vector>

namespace {

// Removes a temporary folder when it goes out of scope.
struct TempDirectory
{
    QString path;

    // Deletes the folder with its content.
    ~TempDirectory()
    {
        if (!path.isEmpty())
            QDir(path).removeRecursively();
    }
};

// The SHA-1 checksum of a file as hex text (empty if it cannot be read).
QByteArray sha1Of(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return QByteArray();
    QCryptographicHash hash(QCryptographicHash::Sha1);
    hash.addData(&file);
    return hash.result().toHex();
}

// The SHA-1 checksum in a Nextcloud checksum list ("SHA1:ab12 MD5:..."), empty if none.
QByteArray sha1FromChecksums(const QString &checksums)
{
    const QStringList parts = checksums.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        if (part.startsWith(QLatin1String("SHA1:"), Qt::CaseInsensitive))
            return part.mid(5).toLower().toLatin1();
    }
    return QByteArray();
}

// Whether two local files have the same content.
bool sameFiles(const QString &a, const QString &b)
{
    return QFileInfo(a).size() == QFileInfo(b).size() && sha1Of(a) == sha1Of(b);
}

// The lower-case names of the files in a local folder.
QSet<QString> localNames(const QString &directory)
{
    QSet<QString> names;
    const QStringList files = QDir(directory).entryList(QDir::Files | QDir::Hidden | QDir::System);
    for (const QString &file : files)
        names.insert(file.toLower());
    return names;
}

} // namespace

// Works on the index at databasePath.
TransferEngine::TransferEngine(const QString &databasePath, const QString &workDirectory, bool useKeyring,
                               const QString &credentialDirectory, QObject *parent)
    : QObject(parent)
    , m_databasePath(databasePath)
    , m_workDirectory(workDirectory)
    , m_useKeyring(useKeyring)
    , m_credentialDirectory(credentialDirectory)
{
    WebPlatform::keepThreadAsleep(m_sleepTimer, *this); // browser: see there
}

// Frees the connections.
TransferEngine::~TransferEngine() = default;

// Opens the database and the connections on first use.
void TransferEngine::ensureOpen()
{
    if (m_store)
        return;
    m_credentials = std::make_unique<CredentialStore>(m_useKeyring, m_credentialDirectory);
    m_store = std::make_unique<LibraryStore>(m_databasePath);
    m_connections = std::make_unique<AccountConnections>(*m_credentials);
    QDir(m_workDirectory).removeRecursively(); // leftovers of an interrupted run
    QDir().mkpath(m_workDirectory);
}

// Closes the database and the connections.
void TransferEngine::releaseResources()
{
    m_connections.reset();
    m_store.reset();
    m_credentials.reset();
}

// Asks the running job to stop after the current item.
void TransferEngine::requestCancel()
{
    m_cancel = true;
}

// Reports progress and returns false if the job should stop.
bool TransferEngine::step(int done, int total, const QString &text)
{
    emit progress(done, total, text);
    return !m_cancel && !QThread::currentThread()->isInterruptionRequested();
}

// A new empty temporary folder.
QString TransferEngine::makeTempDirectory()
{
    const QString path = m_workDirectory + QLatin1Char('/') + QUuid::createUuid().toString(QUuid::WithoutBraces);
    QDir().mkpath(path);
    return path;
}

// Sets the modification time of a file.
void TransferEngine::setFileTime(const QString &file, const QDateTime &time)
{
    if (!time.isValid())
        return;
    QFile handle(file);
    if (handle.open(QIODevice::ReadWrite)) {
        handle.setFileTime(time, QFileDevice::FileModificationTime);
        handle.setFileTime(time, QFileDevice::FileAccessTime);
    }
}

// Queues a job and carries out all queued jobs unless a job is running already.
void TransferEngine::enqueue(const Job &job)
{
    m_jobs.append(job);
    if (m_running)
        return; // called from the event loop of a running job: it is done afterwards
    m_running = true;
    while (!m_jobs.isEmpty() && !QThread::currentThread()->isInterruptionRequested())
        execute(m_jobs.takeFirst());
    m_jobs.clear();
    m_running = false;
}

// Carries out one job.
void TransferEngine::execute(const Job &job)
{
    m_listings.clear(); // others may have changed the folders since the last job
    switch (job.kind) {
    case Job::Kind::Move: runMove(job.ids, job.accountId, job.folder); break;
    case Job::Kind::Import: runImport(job.files, job.accountId, job.folder); break;
    case Job::Kind::Export: runExport(job.ids, job.folder); break;
    case Job::Kind::Delete: runDelete(job.ids); break;
    case Job::Kind::Restore: runRestore(job.ids); break;
    case Job::Kind::Favorite: runFavorite(job.ids, job.flag); break;
    case Job::Kind::Compare: runCompare(job.ids); break;
    case Job::Kind::Redate: runRedate(job.ids, job.times); break;
    case Job::Kind::Undo: runUndo(); break;
    case Job::Kind::Scan: runScan(job.flag); break;
    }
}

// Compares items pairwise and exactly.
void TransferEngine::compareItems(const QList<qint64> &itemIds)
{
    Job job;
    job.kind = Job::Kind::Compare;
    job.ids = itemIds;
    enqueue(job);
}

// The pairs the last search looked at.
int TransferEngine::scanComparisons() const
{
    return m_scanComparisons;
}

// Where the thumbnails of the grid are cached.
void TransferEngine::setThumbnailDirectory(const QString &directory)
{
    m_thumbnailDirectory = directory;
}

// Searches the Nextcloud media for more duplicates.
void TransferEngine::searchDuplicates()
{
    if (m_scanQueued)
        return; // runs or waits already
    m_scanQueued = true;
    Job job;
    job.kind = Job::Kind::Scan;
    enqueue(job);
}

// Takes back the last change.
void TransferEngine::undo()
{
    Job job;
    job.kind = Job::Kind::Undo;
    enqueue(job);
}

// Remembers a change for undo().
void TransferEngine::record(const UndoStep &step)
{
    if (m_undoing)
        return;
    m_undo.append(step);
    while (m_undo.size() > 20)
        m_undo.removeFirst();
    emit undoChanged(step.description);
}

// Carries out an undo job: the inverse of the last change.
void TransferEngine::runUndo()
{
    ensureOpen();
    if (m_undo.isEmpty())
        return;
    const UndoStep step = m_undo.takeLast();
    m_undoing = true;
    m_cancel = false;
    emit started(tr("Undo: %1 ...").arg(step.description));
    QStringList errors;
    QString error;
    switch (step.kind) {
    case UndoStep::Kind::Move:
    case UndoStep::Kind::Import:
        for (const qint64 id : step.createdIds) { // the copies go to the trash bin again
            MediaItem copy = m_store->item(id);
            if (copy.id != 0 && !deleteSource(copy, error))
                errors.append(copy.fileName + QStringLiteral(": ") + error);
        }
        for (const qint64 id : step.sourceIds) { // the iCloud originals come back
            const MediaItem original = m_store->item(id);
            if (original.id != 0 && original.deleted && !restoreOne(original, error))
                errors.append(original.fileName + QStringLiteral(": ") + error);
        }
        break;
    case UndoStep::Kind::Delete:
        for (int i = 0; i < step.items.size(); ++i) {
            if (!undeleteOne(step.items.at(i), step.trashPaths.value(i), error))
                errors.append(step.items.at(i).fileName + QStringLiteral(": ") + error);
        }
        break;
    case UndoStep::Kind::Favorite:
        for (const MediaItem &before : step.items) {
            const MediaItem now = m_store->item(before.id);
            if (now.id != 0 && now.favorite == step.favorite && !favoriteOne(now, !step.favorite, error))
                errors.append(now.fileName + QStringLiteral(": ") + error);
        }
        break;
    case UndoStep::Kind::Redate:
        for (const MediaItem &before : step.items) {
            const MediaItem now = m_store->item(before.id);
            if (now.id != 0 && !redateOne(now, before.created, error))
                errors.append(now.fileName + QStringLiteral(": ") + error);
        }
        break;
    }
    m_undoing = false;
    emit libraryChanged();
    emit progress(1, 1, QString());
    emit finished(tr("Undone: %1").arg(step.description), errors);
    emit undoChanged(m_undo.isEmpty() ? QString() : m_undo.last().description);
}

// Brings back a deleted item.
bool TransferEngine::undeleteOne(const MediaItem &item, const QString &trashPath, QString &error)
{
    const Account account = m_store->account(item.accountId);
    if (account.id.isEmpty()) {
        error = tr("The account of the item no longer exists.");
        return false;
    }
    if (account.isICloud()) // the entry is still there, marked as deleted
        return restoreOne(m_store->item(item.id), error);
    if (account.isLocal()) {
        if (trashPath.isEmpty() || !QFileInfo::exists(trashPath)) {
            error = tr("The file is no longer in the trash.");
            return false;
        }
        if (QFileInfo::exists(item.key) || !QDir().mkpath(QFileInfo(item.key).absolutePath())
            || !QFile::rename(trashPath, item.key)) {
            error = tr("The file cannot be put back to %1.").arg(item.key);
            return false;
        }
        // the desktop trash describes each file in info/<name>.trashinfo
        const QFileInfo trashed(trashPath);
        QFile::remove(trashed.absolutePath() + QStringLiteral("/../info/") + trashed.fileName()
                      + QStringLiteral(".trashinfo"));
        MediaItem back = item;
        back.id = 0;
        back.etag = localEtag(item.key);
        m_store->insertItem(back);
        return true;
    }
    // online: the newest entry in the trash bin that came from this place
    WebDavClient &dav = m_connections->dav(account);
    QList<DavEntry> trash;
    if (!dav.listTrash(trash)) {
        error = dav.errorString();
        return false;
    }
    int newest = -1;
    for (int i = 0; i < trash.size(); ++i) {
        const DavEntry &entry = trash.at(i);
        if (Account::normalizePath(entry.trashOriginalPath) == Account::normalizePath(item.key)
            && (newest < 0 || entry.trashDeletionTime > trash.at(newest).trashDeletionTime))
            newest = i;
    }
    if (newest < 0) {
        error = tr("The file is no longer in the Nextcloud trash bin.");
        return false;
    }
    if (!dav.restore(trash.at(newest))) {
        error = dav.errorString();
        return false;
    }
    MediaItem back = item;
    back.id = 0;
    m_store->insertItem(back); // the next refresh brings the current etag
    return true;
}

// Changes date and time of Nextcloud items.
void TransferEngine::changeDates(const QList<qint64> &itemIds, const QList<qint64> &seconds)
{
    Job job;
    job.kind = Job::Kind::Redate;
    job.ids = itemIds;
    job.times = seconds;
    enqueue(job);
}

// Moves items into a Nextcloud folder.
void TransferEngine::moveToNextcloud(const QList<qint64> &itemIds, const QString &accountId, const QString &folder)
{
    Job job;
    job.kind = Job::Kind::Move;
    job.ids = itemIds;
    job.accountId = accountId;
    job.folder = folder;
    enqueue(job);
}

// Copies files from the disk into a Nextcloud folder.
void TransferEngine::importFiles(const QStringList &files, const QString &accountId, const QString &folder)
{
    Job job;
    job.kind = Job::Kind::Import;
    job.files = files;
    job.accountId = accountId;
    job.folder = folder;
    enqueue(job);
}

// Saves items into a folder on the disk.
void TransferEngine::exportItems(const QList<qint64> &itemIds, const QString &directory)
{
    Job job;
    job.kind = Job::Kind::Export;
    job.ids = itemIds;
    job.folder = directory;
    enqueue(job);
}

// Moves items to "Recently Deleted".
void TransferEngine::deleteItems(const QList<qint64> &itemIds)
{
    Job job;
    job.kind = Job::Kind::Delete;
    job.ids = itemIds;
    enqueue(job);
}

// Brings items back from "Recently Deleted".
void TransferEngine::restoreItems(const QList<qint64> &itemIds)
{
    Job job;
    job.kind = Job::Kind::Restore;
    job.ids = itemIds;
    enqueue(job);
}

// Marks items as favorite or not.
void TransferEngine::setFavorite(const QList<qint64> &itemIds, bool favorite)
{
    Job job;
    job.kind = Job::Kind::Favorite;
    job.ids = itemIds;
    job.flag = favorite;
    enqueue(job);
}

// Carries out a move job.
void TransferEngine::runMove(const QList<qint64> &itemIds, const QString &accountId, const QString &folder)
{
    ensureOpen();
    m_cancel = false;
    const Account target = m_store->account(accountId);
    if (target.id.isEmpty() || target.isICloud()) {
        emit finished(tr("Nothing was moved."), {tr("The target is no Nextcloud folder.")});
        return;
    }
    emit started(tr("Moving %n item(s) to %1 ...", nullptr, int(itemIds.size())).arg(PhotoFolder{folder}.displayName()));
    QStringList errors;
    int moved = 0;
    UndoStep undo;
    undo.kind = UndoStep::Kind::Move;
    for (int i = 0; i < itemIds.size(); ++i) {
        const MediaItem item = m_store->item(itemIds.at(i));
        if (!step(i, int(itemIds.size()), item.fileName))
            break;
        if (item.id == 0)
            continue;
        QString error;
        m_sessionExpired = false;
        m_lastWrittenId = 0;
        bool ok = moveOne(m_store->item(item.id), target, folder, error);
        if (!ok && m_sessionExpired && !m_cancel) {
            // iCloud wanted a new sign-in: once more with the renewed session (a copy already
            // written is recognized as identical and not written twice)
            error.clear();
            ok = moveOne(m_store->item(item.id), target, folder, error);
        }
        if (ok) {
            ++moved;
            if (m_lastWrittenId != 0) // a copy that was not there before (an identical one stays)
                undo.createdIds.append(m_lastWrittenId);
            if (m_store->item(item.id).deleted) // the original went to "Recently Deleted"
                undo.sourceIds.append(item.id);
        } else {
            errors.append(item.fileName + QStringLiteral(": ") + error);
        }
        emit libraryChanged();
    }
    emit progress(int(itemIds.size()), int(itemIds.size()), QString());
    if (!undo.createdIds.isEmpty() || !undo.sourceIds.isEmpty()) {
        undo.description = tr("Move %n item(s) to Nextcloud", nullptr, moved);
        record(undo);
    }
    emit finished(tr("%n item(s) moved.", nullptr, moved), errors);
}

// Moves one item.
bool TransferEngine::moveOne(const MediaItem &item, const Account &target, const QString &folder, QString &error)
{
    if (item.deleted) {
        error = tr("Items in \"Recently Deleted\" cannot be moved. Restore them first.");
        return false;
    }
    const Account source = m_store->account(item.accountId);
    if (source.id.isEmpty()) {
        error = tr("The account of the item no longer exists.");
        return false;
    }
    if (source.id == target.id && !target.isICloud()) { // within one Nextcloud: just moved
        const QString root = target.isLocal() ? target.localRoot() : folder;
        const QString directory = targetDirectory(target, root, item.created, item.favorite, item.fromApple);
        return target.isLocal() ? moveLocally(item, directory, error)
                                : moveOnServer(item, target, folder, directory, error);
    }

    TempDirectory temp{makeTempDirectory()};
    MediaItem current = item;
    QString path;
    QString name;
    if (!obtainOriginal(current, source, temp.path, path, name, error))
        return false;
    QString preparedPath;
    QString preparedName;
    if (!prepareFile(path, name, current.originalType, current.created, temp.path, preparedPath, preparedName, error))
        return false;
    QString key;
    const bool fromApple = source.isICloud() || current.fromApple;
    if (writeToTarget(preparedPath, preparedName, current.created, current.favorite, fromApple, target, folder, key,
                      error) == WriteResult::Failed)
        return false;
    // the copy is checked: only now the original goes to "Recently Deleted" / the trash
    if (!deleteSource(current, error)) {
        error = tr("Copied, but the original could not be deleted: %1").arg(error);
        return false;
    }
    return true;
}

// A sub-folder of root by name; an existing one with other capitals (e.g. "favorites") is used
// instead of making a second one.
QString TransferEngine::existingChild(const Account &account, const QString &root, const QString &name)
{
    QStringList names;
    if (account.isLocal()) {
        names = QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    } else {
        QList<DavEntry> entries;
        QString error;
        if (listDirectory(account, root, entries, error)) {
            for (const DavEntry &entry : std::as_const(entries)) {
                if (entry.isDirectory)
                    names.append(entry.name());
            }
        }
    }
    for (const QString &existing : names) {
        if (existing.compare(name, Qt::CaseInsensitive) == 0)
            return TransferPlan::joinPath(root, existing);
    }
    return TransferPlan::joinPath(root, name);
}

// The folder an item goes to in root: Favorites, Apple/YYYY/MM or YYYY/MM.
QString TransferEngine::targetDirectory(const Account &account, const QString &root, const QDateTime &created,
                                        bool favorite, bool fromApple)
{
    if (favorite)
        return existingChild(account, root, TransferPlan::favoritesFolderName());
    if (fromApple)
        return TransferPlan::datedFolder(existingChild(account, root, TransferPlan::appleFolderName()), created);
    return TransferPlan::datedFolder(root, created);
}

// Where an item goes when it is no longer a favorite.
QString TransferEngine::unfavoriteDirectory(const Account &account, const QString &root, MediaItem &item)
{
    // 1. back to where Pear Photos took it from
    if (!item.previousKey.isEmpty() && Account::isInside(item.previousKey, root)
        && !TransferPlan::isInFavoritesFolder(item.previousKey, root))
        return Account::normalizePath(item.previousKey.section(QLatin1Char('/'), 0, -2));
    // 2. from Apple (known from the transfer, or an iPhone photo): Apple/YYYY/MM
    if (!item.fromApple)
        item.fromApple = isApplePhoto(item, account);
    if (item.fromApple)
        return targetDirectory(account, root, item.created, false, true);
    // 3. anything else (e.g. from the phone): the top of the photo folder, where the phone sorts it again
    return Account::normalizePath(root);
}

// Whether a photo was taken with an Apple device (camera maker in the EXIF block).
bool TransferEngine::isApplePhoto(const MediaItem &item, const Account &account)
{
    if (item.isVideo())
        return false;
    QString path = item.localPath;
    TempDirectory temp{makeTempDirectory()};
    if (path.isEmpty() || !QFileInfo(path).isFile()) {
        if (account.isLocal() || item.size > 40LL * 1024 * 1024)
            return false;
        path = temp.path + QStringLiteral("/photo");
        if (!m_connections->dav(account).download(item.key, path))
            return false;
    }
    return Exif::make(MediaDecoder::exifOf(path)).compare(QLatin1String("Apple"), Qt::CaseInsensitive) == 0;
}

// Moves an item within one Nextcloud account on the server; item carries the new favorite state.
bool TransferEngine::moveOnServer(const MediaItem &item, const Account &account, const QString &folder,
                                  const QString &directory, QString &error)
{
    WebDavClient &dav = m_connections->dav(account);
    if (item.key.section(QLatin1Char('/'), 0, -2) == directory) { // already there
        m_store->updateItem(item);
        return true;
    }
    QString name;
    QString target;
    for (int attempt = 0;; ++attempt) {
        QList<DavEntry> entries;
        if (!listDirectory(account, directory, entries, error))
            return false;
        QSet<QString> taken;
        for (const DavEntry &entry : std::as_const(entries))
            taken.insert(entry.name().toLower());
        name = TransferPlan::uniqueName(item.fileName, taken);
        target = TransferPlan::joinPath(directory, name);
        if (!dav.makeDirectories(directory)) {
            error = dav.errorString();
            return false;
        }
        if (dav.move(item.key, target)) // never overwrites (Overwrite: F)
            break;
        if (attempt == 0 && (dav.lastStatus() == 412 || dav.lastStatus() == 409)) {
            forgetListing(account, directory); // written or removed meanwhile: list again
            continue;
        }
        error = dav.errorString();
        return false;
    }
    dav.setCreationTime(target, item.created);
    DavEntry written;
    written.path = target;
    written.size = item.size;
    addToListing(account, directory, written);
    forgetListing(account, item.key.section(QLatin1Char('/'), 0, -2));
    MediaItem moved = item;
    moved.key = target;
    moved.fileName = name;
    moved.folder = Account::normalizePath(folder);
    moved.localPath.clear(); // the desktop client moves its copy at its next sync
    m_store->updateItem(moved);
    return true;
}

// Moves an item within one local folder (renaming on the disk); item carries the new favorite state.
bool TransferEngine::moveLocally(const MediaItem &item, const QString &directory, QString &error)
{
    if (QFileInfo(item.key).absolutePath() == directory) { // already there
        m_store->updateItem(item);
        return true;
    }
    if (!QFileInfo(item.key).isFile()) {
        error = tr("The file %1 no longer exists.").arg(item.key);
        return false;
    }
    const QString name = TransferPlan::uniqueName(item.fileName, localNames(directory));
    const QString target = directory + QLatin1Char('/') + name;
    if (!QDir().mkpath(directory) || !QFile::rename(item.key, target)) {
        error = tr("The file cannot be moved to %1.").arg(directory);
        return false;
    }
    MediaItem moved = item;
    moved.key = target;
    moved.localPath = target;
    moved.fileName = name;
    m_store->updateItem(moved);
    return true;
}

// Gets the file of an item onto the disk.
bool TransferEngine::obtainOriginal(MediaItem &item, const Account &account, const QString &tempDirectory,
                                    QString &path, QString &name, QString &error)
{
    if (account.isICloud()) {
        if (!m_connections->ensureICloud(account, error))
            return false;
        ICloudPhotos &photos = m_connections->photos(account);
        const bool edited = !item.renderUrl.isEmpty();
        name = edited ? TransferPlan::convertedName(item.fileName, TransferPlan::Conversion::HeicToJpeg) : item.fileName;
        path = tempDirectory + QLatin1Char('/') + TransferPlan::safeFileName(name);
        const QString tagBefore = item.etag + item.originalUrl;
        if (!photos.download(item, edited ? item.renderUrl : item.originalUrl, path)) {
            error = photos.errorString();
            if (photos.sessionExpired()) {
                m_sessionExpired = true;
                m_connections->invalidate(account.id);
            }
            return false;
        }
        if (tagBefore != item.etag + item.originalUrl)
            m_store->updateItem(item); // fresh URLs / change tags
        return true;
    }
    name = item.fileName;
    if (account.isLocal()) {
        path = item.key;
        if (QFileInfo(path).isFile())
            return true;
        error = tr("The file %1 no longer exists.").arg(path);
        return false;
    }
    if (item.deleted) {
        error = tr("Items in the Nextcloud trash bin cannot be copied. Restore them first.");
        return false;
    }
    path = tempDirectory + QLatin1Char('/') + TransferPlan::safeFileName(name);
    WebDavClient &dav = m_connections->dav(account);
    if (!dav.download(item.key, path)) {
        error = dav.errorString();
        return false;
    }
    return true;
}

// Converts a file for Nextcloud if needed.
bool TransferEngine::prepareFile(const QString &path, const QString &name, const QString &typeHint,
                                 const QDateTime &created, const QString &tempDirectory, QString &outPath,
                                 QString &outName, QString &error)
{
    outPath = path;
    outName = name;
    const TransferPlan::Conversion conversion = TransferPlan::conversionFor(name, typeHint);
    const QString convertedDirectory = tempDirectory + QStringLiteral("/converted");
#ifdef Q_OS_WASM
    // In the browser there is neither libheif nor ffmpeg: files are uploaded as they are
    // (HEIC and every video format can be kept by the Nextcloud; nothing is lost).
    Q_UNUSED(conversion)
    Q_UNUSED(convertedDirectory)
    Q_UNUSED(created)
    return true;
#endif
    if (conversion == TransferPlan::Conversion::HeicToJpeg && MediaDecoder::isHeif(path)) {
        QDir().mkpath(convertedDirectory);
        outName = TransferPlan::convertedName(name, conversion);
        outPath = convertedDirectory + QLatin1Char('/') + TransferPlan::safeFileName(outName);
        return MediaDecoder::heicToJpeg(path, outPath, error);
    }
    if (conversion == TransferPlan::Conversion::VideoToMp4) {
        if (!VideoTools::isAvailable()) {
            error = tr("Videos are converted to MP4 with ffmpeg, which is not installed.");
            return false;
        }
        VideoInfo info;
        if (!VideoTools::probe(path, info, error))
            return false;
        if (!VideoTools::needsConversion(info, name))
            return true;
        QDir().mkpath(convertedDirectory);
        outName = TransferPlan::convertedName(name, conversion);
        outPath = convertedDirectory + QLatin1Char('/') + TransferPlan::safeFileName(outName);
        emit progress(-1, -1, tr("Converting %1 to MP4 ...").arg(name));
        return VideoTools::convertToMp4(path, outPath, created, error);
    }
    return true;
}

// Whether a local file has the same content as a file on the server.
bool TransferEngine::sameContent(const QString &localFile, const DavEntry &remote, const Account &account,
                                 const QString &tempDirectory)
{
    if (QFileInfo(localFile).size() != remote.size)
        return false;
    const QByteArray localSum = sha1Of(localFile);
    const QByteArray remoteSum = sha1FromChecksums(remote.checksums);
    if (!remoteSum.isEmpty())
        return remoteSum == localSum;
    const QString downloaded = tempDirectory + QStringLiteral("/compare-") + QUuid::createUuid().toString(QUuid::Id128);
    if (!m_connections->dav(account).download(remote.path, downloaded))
        return false;
    const bool same = sha1Of(downloaded) == localSum;
    QFile::remove(downloaded);
    return same;
}

// Writes a prepared file into the target.
TransferEngine::WriteResult TransferEngine::writeToTarget(const QString &file, const QString &name,
                                                          const QDateTime &created, bool favorite, bool fromApple,
                                                          const Account &target, const QString &folder, QString &key,
                                                          QString &error)
{
    if (target.isLocal())
        return writeLocal(file, name, created, favorite, fromApple, target, key, error);
    return writeOnline(file, name, created, favorite, fromApple, target, folder, key, error);
}

// Writes into a local folder: dated sub-folder, file time = creation date.
TransferEngine::WriteResult TransferEngine::writeLocal(const QString &file, const QString &name,
                                                       const QDateTime &created, bool favorite, bool fromApple,
                                                       const Account &target, QString &key, QString &error)
{
    const QString root = target.localRoot();
    if (!QFileInfo(root).isDir()) {
        error = tr("The local folder %1 does not exist.").arg(root);
        return WriteResult::Failed;
    }
    const QString directory = targetDirectory(target, root, created, favorite, fromApple);
    const QSet<QString> taken = localNames(directory);
    QString finalName = TransferPlan::safeFileName(name);
    if (taken.contains(finalName.toLower())) {
        const QString twin = directory + QLatin1Char('/') + finalName;
        if (QFileInfo(twin).isFile() && sameFiles(file, twin)) {
            key = twin;
            return WriteResult::AlreadyThere;
        }
        finalName = TransferPlan::uniqueName(finalName, taken);
    }
    key = directory + QLatin1Char('/') + finalName;
    if (!QDir().mkpath(directory) || !QFile::copy(file, key)) {
        error = tr("The file cannot be written into the local folder %1.").arg(directory);
        return WriteResult::Failed;
    }
    QFile::setPermissions(key, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther);
    setFileTime(key, created);
    if (QFileInfo(key).size() != QFileInfo(file).size()) {
        QFile::remove(key);
        error = tr("The file %1 was not written completely.").arg(finalName);
        return WriteResult::Failed;
    }
    indexNewItem(target, root, key, created, favorite, fromApple, DavEntry());
    return WriteResult::Written;
}

// Uploads into an online Nextcloud folder and checks the result on the server.
TransferEngine::WriteResult TransferEngine::writeOnline(const QString &file, const QString &name,
                                                        const QDateTime &created, bool favorite, bool fromApple,
                                                        const Account &target, const QString &folder, QString &key,
                                                        QString &error)
{
    TempDirectory temp{makeTempDirectory()};
    WebDavClient &dav = m_connections->dav(target);
    const QString directory = targetDirectory(target, folder, created, favorite, fromApple);
    for (int attempt = 0; attempt < 2; ++attempt) {
        QList<DavEntry> entries;
        if (!listDirectory(target, directory, entries, error))
            return WriteResult::Failed;
        QSet<QString> taken;
        for (const DavEntry &entry : std::as_const(entries))
            taken.insert(entry.name().toLower());
        QString finalName = TransferPlan::safeFileName(name);
        if (taken.contains(finalName.toLower())) {
            for (const DavEntry &entry : std::as_const(entries)) {
                if (entry.name().compare(finalName, Qt::CaseInsensitive) == 0
                    && sameContent(file, entry, target, temp.path)) {
                    key = entry.path;
                    dav.setCreationTime(key, created);
                    return WriteResult::AlreadyThere;
                }
            }
            finalName = TransferPlan::uniqueName(finalName, taken);
        }
        key = TransferPlan::joinPath(directory, finalName);
        if (!dav.makeDirectories(directory)) {
            error = dav.errorString();
            return WriteResult::Failed;
        }
        // only if new: the listing may be older than a file someone else wrote meanwhile
        if (!dav.upload(file, key, created, true)) {
            if (attempt == 0 && (dav.lastStatus() == 412 || dav.lastStatus() == 409)) {
                forgetListing(target, directory); // written or removed meanwhile: list again
                continue;
            }
            error = dav.errorString();
            return WriteResult::Failed;
        }
        DavEntry entry;
        bool exists = false;
        if (!dav.stat(key, entry, exists) || !exists || entry.size != QFileInfo(file).size()) {
            error = tr("The upload of %1 could not be confirmed by the server.").arg(finalName);
            return WriteResult::Failed;
        }
        addToListing(target, directory, entry);
        indexNewItem(target, folder, key, created, favorite, fromApple, entry);
        return WriteResult::Written;
    }
    error = dav.errorString();
    return WriteResult::Failed;
}

// The entries of a Nextcloud folder, listed once per job.
bool TransferEngine::listDirectory(const Account &account, const QString &directory, QList<DavEntry> &entries,
                                   QString &error)
{
    const QString cacheKey = account.id + QLatin1Char('\n') + Account::normalizePath(directory);
    const auto cached = m_listings.constFind(cacheKey);
    if (cached != m_listings.constEnd()) {
        entries = cached.value();
        return true;
    }
    WebDavClient &dav = m_connections->dav(account);
    entries.clear();
    if (!dav.list(directory, entries)) {
        if (dav.lastStatus() != 404) {
            error = dav.errorString();
            return false;
        }
        entries.clear(); // not there yet: empty
    }
    m_listings.insert(cacheKey, entries);
    return true;
}

// Forgets the listed entries of a folder.
void TransferEngine::forgetListing(const Account &account, const QString &directory)
{
    m_listings.remove(account.id + QLatin1Char('\n') + Account::normalizePath(directory));
}

// Adds an entry Pear Photos wrote to the listed entries of its folder.
void TransferEngine::addToListing(const Account &account, const QString &directory, const DavEntry &entry)
{
    const QString cacheKey = account.id + QLatin1Char('\n') + Account::normalizePath(directory);
    if (m_listings.contains(cacheKey))
        m_listings[cacheKey].append(entry);
}

// The index entry of a file in a local folder.
QString TransferEngine::localEtag(const QString &file)
{
    const QFileInfo info(file);
    return QString::number(info.size()) + QLatin1Char('-') + QString::number(info.lastModified().toMSecsSinceEpoch());
}

// Adds the item that was written to the index.
void TransferEngine::indexNewItem(const Account &target, const QString &folder, const QString &key,
                                  const QDateTime &created, bool favorite, bool fromApple, const DavEntry &entry)
{
    MediaItem item;
    item.accountId = target.id;
    item.key = key;
    item.folder = Account::normalizePath(folder);
    item.fileName = key.section(QLatin1Char('/'), -1);
    item.kind = MediaItem::isVideoFileName(item.fileName) ? MediaItem::Kind::Video : MediaItem::Kind::Photo;
    item.created = created;
    item.favorite = favorite;
    item.fromApple = fromApple;
    if (target.isLocal()) {
        item.size = QFileInfo(key).size();
        item.etag = localEtag(key);
        item.localPath = key;
    } else {
        item.size = entry.size;
        item.etag = entry.etag;
        item.fileId = entry.fileId;
        item.originalType = entry.contentType;
    }
    m_lastWrittenId = m_store->insertItem(item);
}

// Deletes the source of a finished move.
bool TransferEngine::deleteSource(MediaItem &item, QString &error)
{
    const Account account = m_store->account(item.accountId);
    if (account.id.isEmpty())
        return true;
    if (account.isICloud()) {
        if (!m_connections->ensureICloud(account, error))
            return false;
        ICloudPhotos &photos = m_connections->photos(account);
        if (!photos.setDeleted(item, true)) {
            error = photos.errorString();
            if (photos.sessionExpired()) {
                m_sessionExpired = true;
                m_connections->invalidate(account.id);
            }
            return false;
        }
        const MediaItem stale = m_store->itemByKey(item.accountId, item.key, true);
        if (stale.id != 0)
            m_store->removeItem(stale.id);
        item.deleted = true;
        item.deletedAt = QDateTime::currentDateTimeUtc();
        m_store->updateItem(item);
        return true;
    }
    if (account.isLocal()) {
        // into the trash of the desktop; the desktop client then deletes it on the server (Nextcloud trash bin)
        if (QFileInfo::exists(item.key) && !QFile::moveToTrash(item.key, &m_lastTrashPath)) {
            error = tr("The file could not be moved to the trash.");
            return false;
        }
        m_store->removeItem(item.id);
        return true;
    }
    WebDavClient &dav = m_connections->dav(account);
    if (!dav.remove(item.key)) {
        error = dav.errorString();
        return false;
    }
    m_store->removeItem(item.id);
    return true;
}

// Carries out an import job.
void TransferEngine::runImport(const QStringList &files, const QString &accountId, const QString &folder)
{
    ensureOpen();
    m_cancel = false;
    const Account target = m_store->account(accountId);
    if (target.id.isEmpty() || target.isICloud()) {
        emit finished(tr("Nothing was imported."), {tr("The target is no Nextcloud folder.")});
        return;
    }
    QStringList media;
    for (const QString &file : files) {
        const QFileInfo info(file);
        if (info.isDir()) {
            QDirIterator it(file, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString found = it.next();
                if (MediaItem::isMediaFileName(found))
                    media.append(found);
            }
        } else if (MediaItem::isMediaFileName(file) || MediaDecoder::isHeif(file)) {
            media.append(file);
        }
    }
    media.sort();
    emit started(tr("Importing %n item(s) ...", nullptr, int(media.size())));
    QStringList errors;
    int imported = 0;
    UndoStep undo;
    undo.kind = UndoStep::Kind::Import;
    for (int i = 0; i < media.size(); ++i) {
        if (!step(i, int(media.size()), QFileInfo(media.at(i)).fileName()))
            break;
        QString error;
        m_lastWrittenId = 0;
        if (importOne(media.at(i), target, folder, error)) {
            ++imported;
            if (m_lastWrittenId != 0)
                undo.createdIds.append(m_lastWrittenId);
        } else
            errors.append(QFileInfo(media.at(i)).fileName() + QStringLiteral(": ") + error);
        emit libraryChanged();
    }
    if (media.isEmpty())
        errors.append(tr("No photos or videos were found."));
    emit progress(int(media.size()), int(media.size()), QString());
    if (!undo.createdIds.isEmpty()) {
        undo.description = tr("Import %n item(s)", nullptr, int(undo.createdIds.size()));
        record(undo);
    }
    emit finished(tr("%n item(s) imported.", nullptr, imported), errors);
}

// Copies one file from the disk into Nextcloud.
bool TransferEngine::importOne(const QString &file, const Account &target, const QString &folder, QString &error)
{
    TempDirectory temp{makeTempDirectory()};
    const QDateTime created = MediaDates::creationDateOf(file);
    QString uploadPath;
    QString uploadName;
    if (!prepareFile(file, QFileInfo(file).fileName(), QString(), created, temp.path, uploadPath, uploadName, error))
        return false;
    QString key;
    return writeToTarget(uploadPath, uploadName, created, false, false, target, folder, key, error) != WriteResult::Failed;
}

// Carries out an export job.
void TransferEngine::runExport(const QList<qint64> &itemIds, const QString &directory)
{
    ensureOpen();
    m_cancel = false;
    emit started(tr("Exporting %n item(s) ...", nullptr, int(itemIds.size())));
    QStringList errors;
    int exported = 0;
    for (int i = 0; i < itemIds.size(); ++i) {
        const MediaItem item = m_store->item(itemIds.at(i));
        if (!step(i, int(itemIds.size()), item.fileName))
            break;
        if (item.id == 0)
            continue;
        QString error;
        if (exportOne(item, directory, error))
            ++exported;
        else
            errors.append(item.fileName + QStringLiteral(": ") + error);
    }
    emit progress(int(itemIds.size()), int(itemIds.size()), QString());
    emit exportFinished(directory);
    emit finished(tr("%n item(s) exported.", nullptr, exported), errors);
}

// Carries out a comparison: fingerprints of all items, then every pair of the same kind.
void TransferEngine::runCompare(const QList<qint64> &itemIds)
{
    ensureOpen();
    m_cancel = false;
    const int total = int(itemIds.size());
    emit started(tr("Comparing %n item(s) ...", nullptr, total));
    QStringList errors;
    QList<MediaItem> items;
    QList<ImageFingerprint> photos;  // per item (videos: invalid)
    QList<VideoFingerprint> videos;  // per item (photos: empty)
    for (int i = 0; i < total; ++i) {
        const MediaItem item = m_store->item(itemIds.at(i));
        if (!step(i, total, item.fileName)) {
            emit progress(total, total, QString());
            emit finished(tr("Comparison cancelled."), errors);
            return;
        }
        if (item.id == 0)
            continue;
        QString error;
        ExactPrint print;
        if (!exactPrint(item, print, error)) {
            errors.append(item.fileName + QStringLiteral(": ") + error);
            continue;
        }
        items.append(item);
        photos.append(print.photo);
        videos.append(print.video);
    }
    // every pair; equal ones end up in one group (union-find)
    const int count = int(items.size());
    std::vector<int> parent(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i)
        parent[static_cast<size_t>(i)] = i;
    for (int i = 0; i < count; ++i) {
        for (int j = i + 1; j < count; ++j) {
            if (items.at(i).isVideo() != items.at(j).isVideo())
                continue;
            const bool equal = items.at(i).isVideo() ? Similarity::sameVideo(videos.at(i), videos.at(j))
                                                     : Similarity::sameImage(photos.at(i), photos.at(j));
            if (!equal)
                continue;
            int a = i;
            while (parent[static_cast<size_t>(a)] != a)
                a = parent[static_cast<size_t>(a)];
            int b = j;
            while (parent[static_cast<size_t>(b)] != b)
                b = parent[static_cast<size_t>(b)];
            parent[static_cast<size_t>(qMax(a, b))] = qMin(a, b);
        }
    }
    QList<qint64> ids;
    QList<int> groups;
    QHash<int, int> members; // root -> number of items
    QList<int> roots;
    for (int i = 0; i < count; ++i) {
        int root = i;
        while (parent[static_cast<size_t>(root)] != root)
            root = parent[static_cast<size_t>(root)];
        roots.append(root);
        members[root] += 1;
    }
    int copies = 0;
    for (int i = 0; i < count; ++i) {
        ids.append(items.at(i).id);
        const bool grouped = members.value(roots.at(i)) > 1;
        groups.append(grouped ? roots.at(i) : -1);
        if (grouped && roots.at(i) != i)
            ++copies;
    }
    emit progress(total, total, QString());
    emit compared(ids, groups, errors);
    emit finished(copies == 0 ? tr("No duplicates among %n item(s).", nullptr, count)
                              : tr("%n duplicate(s) found.", nullptr, copies),
                  errors);
}

// Compares the Nextcloud media in windows (see DuplicateScan): first what is cheap (previews of
// the photos, lengths of the videos), then the originals of only the pairs that might be equal.
void TransferEngine::runScan(bool continued)
{
    ensureOpen();
    m_cancel = false;
    if (!continued) {
        m_scanFound = 0;
        m_scanErrors.clear();
        m_scanFailed.clear();
        m_scanCompared.clear();
        m_scanComparisons = 0;
        m_scanSaveFailed = false;
    }
    m_scanUnreachable = 0;
    m_scanGivenUp = m_store->givenUpKeys(kScanAttempts);
    QList<MediaItem> items = m_store->nextcloudMedia(); // oldest first
    const int count = int(items.size());
    m_scanTotal = count;
    QSet<QString> keys; // the versions of the media and their marks (see DuplicateScan::examinedMark())
    for (const MediaItem &item : std::as_const(items)) {
        keys.insert(item.cacheKey());
        keys.insert(DuplicateScan::examinedMark(item));
    }
    if (!continued)
        m_store->pruneDuplicateSearch(keys);
    const QSet<QString> examinedKeys = m_store->examinedKeys();
    QList<bool> examined;
    for (const MediaItem &item : std::as_const(items))
        examined.append(DuplicateScan::isExamined(examinedKeys, item));
    const QList<int> windows = DuplicateScan::pendingWindows(examined);
    const int total = int(windows.size());
    emit started(tr("Searching for more duplicates ..."));
    QHash<qint64, PhotoMeta> metas;           // what is known of the photos without loading them
    QHash<qint64, ImageFingerprint> previews; // loose fingerprints of the photos (invalid: none)
    QHash<qint64, ExactPrint> prints;         // exact fingerprints of the media of candidate pairs
    for (int w = 0; w < total; ++w) {
        const int start = windows.at(w);
        const int end = DuplicateScan::windowEnd(start, count);
        const QString range = tr("Media %1-%2 of %3: %4").arg(start + 1).arg(end).arg(count);
        // 1. what is known without loading the media: metadata of the photos, lengths of the videos
        for (int i = start; i < end; ++i) {
            const ScanStep next = scanStep(w, total, range.arg(items.at(i).fileName));
            if (next != ScanStep::Go) {
                if (next == ScanStep::Stop)
                    finishScan(true);
                return;
            }
            const MediaItem &item = items.at(i);
            if (item.isVideo()) {
                if (item.duration <= 0)
                    learnDuration(items[i]);
            } else if (!metas.contains(item.id)) {
                metas.insert(item.id, photoMeta(item));
            }
        }
        // 2. what is cheap to compare, only for media with a suspected partner in the window
        for (int i = start; i < end; ++i) {
            const MediaItem &item = items.at(i);
            bool partner = false;
            for (int j = start; j < end && !partner; ++j)
                partner = mightBePair(item, items.at(j), metas);
            if (!partner || item.isVideo() || previews.contains(item.id))
                continue;
            const ScanStep next = scanStep(w, total, range.arg(item.fileName));
            if (next != ScanStep::Go) {
                if (next == ScanStep::Stop)
                    finishScan(true);
                return;
            }
            ImageFingerprint preview;
            if (!previewPrint(item, preview) && !prints.contains(item.id) && !m_scanFailed.contains(item.cacheKey())
                && !m_scanGivenUp.contains(item.cacheKey())) {
                // nothing on this computer: the original once (previews of the server are made on demand
                // and often take longer)
                ExactPrint print;
                QString error;
                if (exactPrint(item, print, error)) {
                    m_scanUnreachable = 0;
                    prints.insert(item.id, print);
                    preview = print.photo;
                } else {
                    noteScanFailure(item, error);
                    if (scanUnreachable())
                        return;
                }
            } else if (!preview.valid && prints.contains(item.id)) {
                preview = prints.value(item.id).photo;
            }
            previews.insert(item.id, preview);
        }
        // 3. the pairs that might be equal; only their originals are loaded
        QList<std::pair<int, int>> candidates;
        QList<int> needed;
        for (int i = start; i < end; ++i) {
            for (int j = i + 1; j < end; ++j) {
                const MediaItem &a = items.at(i);
                const MediaItem &b = items.at(j);
                const std::pair<qint64, qint64> ids = std::make_pair(qMin(a.id, b.id), qMax(a.id, b.id));
                if (m_scanCompared.contains(ids)) // decided in an earlier, overlapping window
                    continue;
                if (!mightBePair(a, b, metas)
                    || (!a.isVideo() && !Similarity::mightBeSame(previews.value(a.id), previews.value(b.id)))) {
                    m_scanCompared.insert(ids); // cannot be equal: decided
                    ++m_scanComparisons;
                    continue;
                }
                candidates.append(std::make_pair(i, j));
                if (!needed.contains(i))
                    needed.append(i);
                if (!needed.contains(j))
                    needed.append(j);
            }
        }
        std::sort(needed.begin(), needed.end());
        for (const int i : std::as_const(needed)) {
            const MediaItem &item = items.at(i);
            const ScanStep next = scanStep(w, total, range.arg(item.fileName));
            if (next != ScanStep::Go) {
                if (next == ScanStep::Stop)
                    finishScan(true);
                return;
            }
            if (prints.contains(item.id) || m_scanFailed.contains(item.cacheKey())
                || m_scanGivenUp.contains(item.cacheKey()))
                continue;
            ExactPrint print;
            QString error;
            if (exactPrint(item, print, error)) {
                m_scanUnreachable = 0;
                prints.insert(item.id, print);
            } else {
                noteScanFailure(item, error);
                if (scanUnreachable())
                    return;
            }
        }
        // 4. the exact comparison
        bool changed = false;
        for (const std::pair<int, int> &pair : std::as_const(candidates)) {
            const MediaItem &a = items.at(pair.first);
            const MediaItem &b = items.at(pair.second);
            if (!prints.contains(a.id) || !prints.contains(b.id))
                continue; // not loaded: not decided (tried again next time)
            m_scanCompared.insert(std::make_pair(qMin(a.id, b.id), qMax(a.id, b.id)));
            ++m_scanComparisons;
            const ExactPrint &printA = prints[a.id];
            const ExactPrint &printB = prints[b.id];
            const bool equal = a.isVideo() ? Similarity::sameVideo(printA.video, printB.video)
                                           : Similarity::sameImage(printA.photo, printB.photo);
            if (equal && m_store->addDuplicatePair(a.cacheKey(), b.cacheKey())) {
                ++m_scanFound;
                changed = true;
            }
        }
        // the window is examined, except for media that could not be loaded (tried again next time)
        QStringList done;
        for (int i = start; i < end; ++i) {
            if (!m_scanFailed.contains(items.at(i).cacheKey()))
                done.append(DuplicateScan::examinedMark(items.at(i)));
        }
        if (!m_store->markExamined(done) && !m_scanSaveFailed) {
            m_scanSaveFailed = true;
            m_scanErrors.append(tr("The progress of the search could not be stored in the index (the database "
                                   "was busy); these media are examined again next time."));
        }
        if (changed)
            emit libraryChanged();
        // forget what the next window does not need
        const int next = w + 1 < total ? windows.at(w + 1) : count;
        for (int i = start; i < qMin(next, end); ++i) {
            prints.remove(items.at(i).id);
            previews.remove(items.at(i).id);
            metas.remove(items.at(i).id);
        }
    }
    finishScan(false);
}

// One step of the search for more duplicates.
TransferEngine::ScanStep TransferEngine::scanStep(int window, int windows, const QString &text)
{
    QCoreApplication::processEvents(); // requests that arrived meanwhile are queued
    if (!m_jobs.isEmpty()) {
        // other requests first; the search goes on afterwards with what is not examined yet
        Job next;
        next.kind = Job::Kind::Scan;
        next.flag = true;
        m_jobs.append(next);
        return ScanStep::Yield;
    }
    return step(window, windows, text) ? ScanStep::Go : ScanStep::Stop;
}

// Whether two media might be a pair: of the same kind (videos of about the same length) and,
// for photos, not told apart by their metadata.
bool TransferEngine::mightBePair(const MediaItem &a, const MediaItem &b, const QHash<qint64, PhotoMeta> &metas)
{
    if (!DuplicateScan::worthComparing(a, b))
        return false;
    // videos are compared by frames that ffmpeg takes out (none in the browser): without it they are left out
    static const bool videosComparable = VideoTools::isAvailable();
    if (a.isVideo() && !videosComparable)
        return false;
    return a.isVideo() || !DuplicateScan::differentByMetadata(metas.value(a.id), metas.value(b.id));
}

// What is known of a photo without loading it: stored (from the server's metadata or read before),
// otherwise read from the first kilobytes of a JPEG file.
PhotoMeta TransferEngine::photoMeta(const MediaItem &item)
{
    bool known = false;
    PhotoMeta meta = m_store->photoMeta(item.cacheKey(), known);
    if (known)
        return meta;
    const QString lower = item.fileName.toLower();
    if (lower.endsWith(QLatin1String(".jpg")) || lower.endsWith(QLatin1String(".jpeg"))) {
        QByteArray head; // the EXIF block and the frame header lie at the start
        const qint64 length = item.size > 0 ? qMin<qint64>(item.size, kMetaHeadBytes) : kMetaHeadBytes;
        const Account account = m_store->account(item.accountId);
        if (!item.localPath.isEmpty() && QFileInfo(item.localPath).isFile()) {
            QFile file(item.localPath);
            if (file.open(QIODevice::ReadOnly))
                head = file.read(length);
        } else if (account.isOnlineNextcloud()) {
            if (!m_connections->dav(account).readRange(item.key, 0, length, head))
                return meta; // not reachable: nothing known, asked again next time
        }
        if (head.startsWith("\xFF\xD8")) {
            const QByteArray tiff = Exif::tiffFromJpeg(head);
            const QDateTime taken = Exif::dateTaken(tiff);
            if (taken.isValid())
                meta.taken = taken.toSecsSinceEpoch();
            meta.camera = Exif::make(tiff);
            QBuffer buffer(&head);
            QImageReader reader(&buffer, "jpeg");
            const QSize size = reader.size();
            if (size.isValid()) {
                meta.width = size.width();
                meta.height = size.height();
            }
        }
    }
    m_store->savePhotoMeta(item.cacheKey(), meta); // also when nothing was found: not read again
    return meta;
}

// The loose fingerprint of a photo from what is on this computer.
bool TransferEngine::previewPrint(const MediaItem &item, ImageFingerprint &print)
{
    bool known = false;
    print = m_store->fingerprint(item.cacheKey(), known); // made of the thumbnail already (duplicates)
    if (known && print.valid)
        return true;
    const QByteArray exact = m_store->exactFingerprint(item.cacheKey()); // of the original (earlier search)
    if (!exact.isEmpty()) {
        print = Similarity::fromBytes(exact);
        if (print.valid)
            return true;
    }
    QImage image;
    if (!m_thumbnailDirectory.isEmpty()) {
        const QString cached = ThumbnailLoader::cacheFile(m_thumbnailDirectory, item); // shown in the grid
        if (QFileInfo::exists(cached))
            image = QImage(cached);
    }
    if (image.isNull() && !item.localPath.isEmpty() && QFileInfo(item.localPath).isFile())
        image = MediaDecoder::load(item.localPath, ThumbnailLoader::kSize);
    if (image.isNull())
        return false; // only over the network
    print = Similarity::fingerprint(image);
    if (print.valid)
        m_store->saveFingerprint(item.cacheKey(), print);
    return print.valid;
}

// Reads the length of a video from its movie header.
void TransferEngine::learnDuration(MediaItem &item)
{
    const Account account = m_store->account(item.accountId);
    double seconds = 0;
    if (!item.localPath.isEmpty() && QFileInfo(item.localPath).isFile()) {
        FileByteSource file(item.localPath);
        seconds = Mp4Duration::read(file);
    } else if (account.isOnlineNextcloud() && item.size > 0) {
        WebDavByteSource remote(m_connections->dav(account), item.key, item.size);
        seconds = Mp4Duration::read(remote);
    }
    if (seconds <= 0)
        return;
    item.duration = seconds;
    MediaItem current = m_store->item(item.id);
    if (current.id == 0)
        return;
    current.duration = seconds;
    m_store->updateItem(current);
}

// Notes that a medium could not be loaded for the search.
void TransferEngine::noteScanFailure(const MediaItem &item, const QString &error)
{
    const QString key = item.cacheKey();
    if (m_loadFailed) { // not loaded (server not reachable, file gone): tried again next time, not counted
        ++m_scanUnreachable;
        m_scanFailed.insert(key);
        m_scanErrors.append(item.fileName + QStringLiteral(": ") + error);
        return;
    }
    m_scanUnreachable = 0;
    if (m_store->recordScanFailure(key) >= kScanAttempts) {
        m_scanGivenUp.insert(key);
        m_scanErrors.append(item.fileName + QStringLiteral(": ") + error + QLatin1Char(' ')
                            + tr("(skipped by the search from now on, until the file changes)"));
    } else {
        m_scanFailed.insert(key);
        m_scanErrors.append(item.fileName + QStringLiteral(": ") + error);
    }
}

// Whether the search has to stop because the server cannot be reached.
bool TransferEngine::scanUnreachable()
{
    if (m_scanUnreachable < kScanUnreachable)
        return false;
    m_scanErrors.append(tr("%n files in a row could not be loaded: the server seems not to be reachable. The "
                           "search stops and goes on there next time.", nullptr, m_scanUnreachable));
    finishScan(true);
    return true;
}

// Ends the search for more duplicates.
void TransferEngine::finishScan(bool stopped)
{
    m_scanQueued = false;
    emit progress(1, 1, QString());
    emit libraryChanged();
    QString summary;
    if (stopped)
        summary = tr("Search for duplicates stopped, %n more pair(s) found. Next time it goes on where it stopped.",
                     nullptr, m_scanFound);
    else if (m_scanFound == 0)
        summary = tr("Search for duplicates finished: no more duplicates found.");
    else
        summary = tr("Search for duplicates finished: %n more pair(s) found, see \"Duplicates\".", nullptr,
                     m_scanFound);
    int examined = 0;
    const QSet<QString> marks = m_store->examinedKeys();
    const QList<MediaItem> items = m_store->nextcloudMedia();
    for (const MediaItem &item : items)
        examined += DuplicateScan::isExamined(marks, item) ? 1 : 0;
    m_scanTotal = int(items.size());
    summary += QLatin1Char(' ') + tr("%1 of %2 media are examined.").arg(examined).arg(m_scanTotal);
    emit finished(summary, m_scanErrors);
}

// The exact fingerprint of an item.
bool TransferEngine::exactPrint(const MediaItem &item, ExactPrint &print, QString &error)
{
    m_loadFailed = false;
    const QString key = item.cacheKey();
    const QByteArray stored = m_store->exactFingerprint(key);
    if (!stored.isEmpty()) {
        if (item.isVideo()) {
            print.video = Similarity::videoFromBytes(stored);
            if (!print.video.frames.isEmpty())
                return true;
        } else {
            print.photo = Similarity::fromBytes(stored);
            if (print.photo.valid)
                return true;
        }
    }
    const bool ok =
        item.isVideo() ? videoFingerprint(item, print.video, error) : photoFingerprint(item, print.photo, error);
    if (ok && (!item.isVideo() || !print.video.frames.isEmpty()))
        m_store->saveExactFingerprint(key, item.isVideo() ? Similarity::toBytes(print.video)
                                                          : Similarity::toBytes(print.photo));
    return ok;
}

// The fingerprint of a photo.
bool TransferEngine::photoFingerprint(const MediaItem &item, ImageFingerprint &fingerprint, QString &error)
{
    const Account account = m_store->account(item.accountId);
    TempDirectory temp{makeTempDirectory()};
    MediaItem current = item;
    QString path;
    QString name;
    if (!obtainOriginal(current, account, temp.path, path, name, error)) {
        m_loadFailed = true; // the network or the server, not the file: no reason to give up on it
        return false;
    }
    const QImage image = MediaDecoder::load(path, 512, &error); // turned upright, any format (also HEIC)
    fingerprint = Similarity::fingerprint(image);
    if (!fingerprint.valid && error.isEmpty())
        error = tr("The picture cannot be read.");
    return fingerprint.valid;
}

// The fingerprint of a video.
bool TransferEngine::videoFingerprint(const MediaItem &item, VideoFingerprint &fingerprint, QString &error)
{
    const Account account = m_store->account(item.accountId);
    TempDirectory temp{makeTempDirectory()};
    MediaItem current = item;
    QString path;
    QString name;
    if (!obtainOriginal(current, account, temp.path, path, name, error)) {
        m_loadFailed = true; // the network or the server, not the file: no reason to give up on it
        return false;
    }
    VideoInfo info;
    if (!VideoTools::probe(path, info, error))
        return false;
    fingerprint.duration = info.duration;
    for (const double position : Similarity::kFramePositions) {
        const QString frame = temp.path + QStringLiteral("/frame.jpg");
        QFile::remove(frame);
        if (!VideoTools::extractFrame(path, frame, 256, error, info.duration * position))
            return false;
        fingerprint.frames.append(Similarity::fingerprint(MediaDecoder::load(frame)));
    }
    return fingerprint.duration > 0;
}

// Saves one item into a folder on the disk.
bool TransferEngine::exportOne(const MediaItem &item, const QString &directory, QString &error)
{
    const Account account = m_store->account(item.accountId);
    TempDirectory temp{makeTempDirectory()};
    MediaItem current = item;
    QString path;
    QString name;
    if (!obtainOriginal(current, account, temp.path, path, name, error))
        return false;
    QString outPath;
    QString outName;
    if (!prepareFile(path, name, current.originalType, current.created, temp.path, outPath, outName, error))
        return false;
    QDir().mkpath(directory);
    const QString finalName = TransferPlan::uniqueName(TransferPlan::safeFileName(outName), localNames(directory));
    const QString target = directory + QLatin1Char('/') + finalName;
    if (!QFile::copy(outPath, target)) {
        error = tr("The file cannot be written into %1.").arg(directory);
        return false;
    }
    QFile::setPermissions(target, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther);
    setFileTime(target, current.created);
    return true;
}

// Carries out a delete job.
void TransferEngine::runDelete(const QList<qint64> &itemIds)
{
    ensureOpen();
    m_cancel = false;
    emit started(tr("Deleting %n item(s) ...", nullptr, int(itemIds.size())));
    QStringList errors;
    int deleted = 0;
    UndoStep undo;
    undo.kind = UndoStep::Kind::Delete;
    for (int i = 0; i < itemIds.size(); ++i) {
        MediaItem item = m_store->item(itemIds.at(i));
        if (!step(i, int(itemIds.size()), item.fileName))
            break;
        if (item.id == 0 || item.deleted)
            continue;
        QString error;
        const MediaItem before = item;
        m_lastTrashPath.clear();
        if (deleteSource(item, error)) {
            ++deleted;
            undo.items.append(before);
            undo.trashPaths.append(m_lastTrashPath);
        }
        if (!error.isEmpty())
            errors.append(item.fileName + QStringLiteral(": ") + error);
        emit libraryChanged();
    }
    emit progress(int(itemIds.size()), int(itemIds.size()), QString());
    if (deleted > 0) {
        undo.description = tr("Delete %n item(s)", nullptr, deleted);
        record(undo);
    }
    emit finished(tr("%n item(s) moved to Recently Deleted.", nullptr, deleted), errors);
}

// Carries out a restore job.
void TransferEngine::runRestore(const QList<qint64> &itemIds)
{
    ensureOpen();
    m_cancel = false;
    emit started(tr("Restoring %n item(s) ...", nullptr, int(itemIds.size())));
    QStringList errors;
    int restored = 0;
    for (int i = 0; i < itemIds.size(); ++i) {
        MediaItem item = m_store->item(itemIds.at(i));
        if (!step(i, int(itemIds.size()), item.fileName))
            break;
        if (item.id == 0 || !item.deleted)
            continue;
        QString error;
        if (restoreOne(item, error))
            ++restored;
        if (!error.isEmpty())
            errors.append(item.fileName + QStringLiteral(": ") + error);
        emit libraryChanged();
    }
    emit progress(int(itemIds.size()), int(itemIds.size()), QString());
    emit finished(tr("%n item(s) restored.", nullptr, restored), errors);
}

// Restores an item in "Recently Deleted" / the trash bin.
bool TransferEngine::restoreOne(MediaItem item, QString &error)
{
    const Account account = m_store->account(item.accountId);
    if (account.isICloud()) {
        if (!m_connections->ensureICloud(account, error))
            return false;
        ICloudPhotos &photos = m_connections->photos(account);
        if (!photos.setDeleted(item, false)) {
            error = photos.errorString();
            return false;
        }
        const MediaItem stale = m_store->itemByKey(item.accountId, item.key, false);
        if (stale.id != 0)
            m_store->removeItem(stale.id);
        item.deleted = false;
        item.deletedAt = QDateTime();
        m_store->updateItem(item);
        return true;
    }
    WebDavClient &dav = m_connections->dav(account);
    DavEntry entry;
    entry.path = item.key;
    entry.trashFileName = item.fileName;
    if (!dav.restore(entry)) {
        error = dav.errorString();
        return false;
    }
    m_store->removeItem(item.id); // the next refresh shows it in its folder again
    return true;
}

// Carries out a date change.
void TransferEngine::runRedate(const QList<qint64> &itemIds, const QList<qint64> &seconds)
{
    ensureOpen();
    m_cancel = false;
    const int total = int(qMin(itemIds.size(), seconds.size()));
    emit started(tr("Changing the date of %n item(s) ...", nullptr, total));
    QStringList errors;
    int changed = 0;
    UndoStep undo;
    undo.kind = UndoStep::Kind::Redate;
    for (int i = 0; i < total; ++i) {
        const MediaItem item = m_store->item(itemIds.at(i));
        if (!step(i, total, item.fileName))
            break;
        if (item.id == 0)
            continue;
        QString error;
        if (redateOne(item, QDateTime::fromSecsSinceEpoch(seconds.at(i), QTimeZone::utc()), error)) {
            ++changed;
            undo.items.append(item);
        } else
            errors.append(item.fileName + QStringLiteral(": ") + error);
        emit libraryChanged();
    }
    emit progress(total, total, QString());
    if (changed > 0) {
        undo.description = tr("Change the date of %n item(s)", nullptr, changed);
        record(undo);
    }
    emit finished(tr("Date changed for %n item(s).", nullptr, changed), errors);
}

// Changes date and time of one Nextcloud item.
bool TransferEngine::redateOne(const MediaItem &item, const QDateTime &when, QString &error)
{
    const Account account = m_store->account(item.accountId);
    if (account.isICloud() || account.id.isEmpty()) {
        error = tr("Only media in Nextcloud can get another date.");
        return false;
    }
    if (item.deleted) {
        error = tr("Items in the trash bin cannot be changed. Restore them first.");
        return false;
    }
    TempDirectory temp{makeTempDirectory()};
    MediaItem current = item;
    QString path;
    QString name;
    if (!obtainOriginal(current, account, temp.path, path, name, error)) // local folder: the file itself
        return false;
    bool inFile = false;
    const bool ok = item.isVideo() ? Redate::video(path, when, inFile, error) : Redate::photo(path, when, inFile, error);
    if (!ok)
        return false;
    MediaItem changed = m_store->item(item.id);
    changed.created = when;
    if (account.isLocal()) {
        // the file time as well (apps without a date in the file use it); the desktop client syncs both
        QFile file(path);
        if (!file.open(QIODevice::ReadWrite) || !file.setFileTime(when, QFileDevice::FileModificationTime)) {
            error = tr("The file time of %1 cannot be changed.").arg(path);
            return false;
        }
        file.close();
        changed.etag = localEtag(path);
        changed.size = QFileInfo(path).size();
        m_store->updateItem(changed);
        return moveToNewDate(changed, account, error);
    }
    WebDavClient &dav = m_connections->dav(account);
    if (inFile) {
        if (!dav.upload(path, item.key, when)) { // replaces the file (Nextcloud keeps the old version)
            error = dav.errorString();
            return false;
        }
    } else {
        dav.setModifiedTime(item.key, when); // not every server allows it: the creation time is enough
        if (!dav.setCreationTime(item.key, when)) {
            error = dav.errorString();
            return false;
        }
    }
    DavEntry entry;
    bool exists = false;
    if (dav.stat(item.key, entry, exists) && exists) {
        changed.etag = entry.etag;
        changed.size = entry.size;
    }
    m_store->updateItem(changed);
    return moveToNewDate(changed, account, error);
}

// Moves a file whose date changed into the folder of its new year and month.
bool TransferEngine::moveToNewDate(const MediaItem &item, const Account &account, QString &error)
{
    const QString root = account.isLocal() ? account.localRoot() : item.folder;
    const QString directory = TransferPlan::redatedFolder(root, item.key, item.created);
    if (directory.isEmpty())
        return true; // not sorted by date (e.g. Favorites) or already right
    return account.isLocal() ? moveLocally(item, directory, error)
                             : moveOnServer(item, account, item.folder, directory, error);
}

// Carries out a favorite job.
void TransferEngine::runFavorite(const QList<qint64> &itemIds, bool favorite)
{
    ensureOpen();
    QStringList errors;
    UndoStep undo;
    undo.kind = UndoStep::Kind::Favorite;
    undo.favorite = favorite;
    for (const qint64 id : itemIds) {
        const MediaItem item = m_store->item(id);
        if (item.id == 0 || item.deleted || item.favorite == favorite)
            continue;
        QString error;
        if (favoriteOne(item, favorite, error))
            undo.items.append(item);
        else
            errors.append(item.fileName + QStringLiteral(": ") + error);
    }
    emit libraryChanged();
    if (!undo.items.isEmpty()) {
        undo.description = favorite ? tr("Mark %n item(s) as favorite", nullptr, int(undo.items.size()))
                                    : tr("Remove %n favorite(s)", nullptr, int(undo.items.size()));
        record(undo);
    }
    if (!errors.isEmpty())
        emit finished(QString(), errors);
}

// Marks one item as favorite or not.
bool TransferEngine::favoriteOne(const MediaItem &item, bool favorite, QString &error)
{
    const Account account = m_store->account(item.accountId);
    if (account.isICloud()) {
        if (!m_connections->ensureICloud(account, error))
            return false;
        ICloudPhotos &photos = m_connections->photos(account);
        MediaItem changed = item; // gets the new change tag of the record
        if (!photos.setFavorite(changed, favorite)) {
            error = photos.errorString();
            return false;
        }
        changed.favorite = favorite;
        m_store->updateItem(changed);
        return true;
    }
    // Nextcloud: a favorite is a file in the folder "Favorites" (as gallery apps on the phone see it)
    const QString root = account.isLocal() ? account.localRoot() : item.folder;
    MediaItem changed = item;
    changed.favorite = favorite;
    QString directory;
    if (favorite) {
        changed.previousKey = item.key; // to bring it back there later
        directory = targetDirectory(account, root, item.created, true, item.fromApple);
    } else {
        directory = unfavoriteDirectory(account, root, changed);
        changed.previousKey.clear();
    }
    return account.isLocal() ? moveLocally(changed, directory, error)
                             : moveOnServer(changed, account, root, directory, error);
}
