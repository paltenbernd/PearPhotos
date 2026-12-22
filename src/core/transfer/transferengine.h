#ifndef TRANSFERENGINE_H
#define TRANSFERENGINE_H

#include "media/similarity.h"
#include "model/account.h"
#include "model/mediaitem.h"
#include "storage/credentialstore.h"
#include "storage/librarystore.h"
#include "sync/accountconnections.h"
#include "transfer/transferplan.h"
#include <QDateTime>
#include <QHash>
#include <QList>
#include <QObject>
#include <QTimer>
#include <QSet>
#include <QStringList>
#include <atomic>
#include <memory>
#include <utility>

// Carries out everything that changes files, one item after the other, in
// a thread of its own: moving photos and videos into a Nextcloud folder - an
// online one (WebDAV) or a local folder synced by the Nextcloud desktop
// client - importing files from the disk, exporting, deleting, restoring and
// marking favorites.
//
// Rules (see README):
// - The creation date is kept: in the file (EXIF / creation_time) and as file
//   modification time; online also as creation time on the server
//   (X-OC-CTime and nc:creation_time).
// - HEIC becomes JPEG (EXIF copied), videos become MP4 with H.264.
// - Target folder: <folder>/<year>/<month>; identical files are skipped,
//   other files with the same name get " (1)", " (2)", ...
// - The source is deleted only after the copy has been checked (size on the
//   server, or the written local file). Deleting means "Recently Deleted"
//   (iCloud), the Nextcloud trash bin (online) or the desktop trash (local
//   folder), so nothing is lost at once.
class TransferEngine : public QObject
{
    Q_OBJECT
public:
    // Works on the index at databasePath; workDirectory holds temporary files.
    TransferEngine(const QString &databasePath, const QString &workDirectory, bool useKeyring,
                   const QString &credentialDirectory, QObject *parent = nullptr);

    // Frees the connections.
    ~TransferEngine() override;

    // Asks the running job to stop after the current item (any thread).
    void requestCancel();

public slots:
    // Moves items into a Nextcloud folder (online or local).
    void moveToNextcloud(const QList<qint64> &itemIds, const QString &accountId, const QString &folder);

    // Copies files from the disk into a Nextcloud folder.
    void importFiles(const QStringList &files, const QString &accountId, const QString &folder);

    // Saves items into a folder on the disk.
    void exportItems(const QList<qint64> &itemIds, const QString &directory);

    // Moves items to "Recently Deleted".
    void deleteItems(const QList<qint64> &itemIds);

    // Brings items back from "Recently Deleted".
    void restoreItems(const QList<qint64> &itemIds);

    // Marks items as favorite or not.
    void setFavorite(const QList<qint64> &itemIds, bool favorite);

    // Compares the items pairwise and exactly ("Compare Selected"); the result comes with compared().
    void compareItems(const QList<qint64> &itemIds);

    // "Search for More Duplicates (slow)": compares the Nextcloud media exactly, in date order,
    // in windows of 50 moving on by 10 (see DuplicateScan); what was examined is remembered.
    // The pairs found appear under "Duplicates". Other requests go first; the search goes on afterwards.
    void searchDuplicates();

    // The pairs the last search for more duplicates looked at, each counted once (for tests).
    int scanComparisons() const;

    // Where the thumbnails of the grid are cached (ThumbnailLoader): the search for more duplicates
    // uses them instead of loading the originals.
    void setThumbnailDirectory(const QString &directory);

    // Takes back the last change (move from iCloud, import, delete, favorite, date); see undoChanged().
    void undo();

    // Changes date and time of Nextcloud items ("Change Date and Time"): item i gets
    // seconds[i] (seconds since 1970, UTC), inside the file and on the server.
    void changeDates(const QList<qint64> &itemIds, const QList<qint64> &seconds);

    // Closes the database and the connections (called in the thread before it ends).
    void releaseResources();

signals:
    // An export into directory is done (the web version then offers the files as downloads).
    void exportFinished(const QString &directory);
    // What undo() would take back (empty: nothing).
    void undoChanged(const QString &description);
    // A job began (text describes it).
    void started(const QString &text);
    // Progress of the running job.
    void progress(int done, int total, const QString &text);
    // The job ended; errors lists the items that failed.
    void finished(const QString &summary, const QStringList &errors);
    // The index changed (items added, removed or changed).
    void libraryChanged();
    // The result of compareItems(): for each of ids the number of its group of equal items
    // (-1: no other item is equal); errors lists the items that could not be compared.
    void compared(const QList<qint64> &ids, const QList<int> &groups, const QStringList &errors);

private:
    // One request; requests that arrive while another one runs (the network
    // waits run a local event loop) are queued and carried out afterwards.
    struct Job
    {
        enum class Kind { Move, Import, Export, Delete, Restore, Favorite, Compare, Redate, Undo, Scan };
        Kind kind = Kind::Move;
        QList<qint64> ids;
        QStringList files;
        QString accountId;
        QString folder;    // Move/Import: Nextcloud folder; Export: local folder
        bool flag = false; // Favorite: on/off; Scan: goes on after other requests
        QList<qint64> times; // Redate: the new date of each item (seconds since 1970)
    };

    // Queues a job and, unless a job is running already, carries out all queued jobs.
    void enqueue(const Job &job);

    // Carries out one job.
    void execute(const Job &job);

    // The work of the public slots.
    void runMove(const QList<qint64> &itemIds, const QString &accountId, const QString &folder);
    void runImport(const QStringList &files, const QString &accountId, const QString &folder);
    void runExport(const QList<qint64> &itemIds, const QString &directory);
    void runDelete(const QList<qint64> &itemIds);
    void runRestore(const QList<qint64> &itemIds);
    void runFavorite(const QList<qint64> &itemIds, bool favorite);
    void runCompare(const QList<qint64> &itemIds);
    void runRedate(const QList<qint64> &itemIds, const QList<qint64> &seconds);
    void runScan(bool continued);

    // The entries of a Nextcloud folder, listed once per job (a missing folder is empty); false on errors.
    bool listDirectory(const Account &account, const QString &directory, QList<DavEntry> &entries, QString &error);

    // Forgets the listed entries of a folder (it changed in a way Pear Photos does not know).
    void forgetListing(const Account &account, const QString &directory);

    // Adds an entry Pear Photos wrote to the listed entries of its folder.
    void addToListing(const Account &account, const QString &directory, const DavEntry &entry);

    // How the search for more duplicates goes on after a step.
    enum class ScanStep { Go, Yield, Stop };

    // One step of the search: other requests waiting (Yield: the search goes on after them),
    // stopped by the user (Stop) or on (Go).
    ScanStep scanStep(int window, int windows, const QString &text);

    // The loose fingerprint of a photo (Similarity::mightBeSame()) from what is on this computer
    // only: stored already (of the thumbnail or of the original), the thumbnail cache of the grid
    // or the file of a local folder; false if it would take the network.
    bool previewPrint(const MediaItem &item, ImageFingerprint &print);

    // Whether two media might be a pair: of the same kind (videos of about the same length) and,
    // for photos, not told apart by their metadata (DuplicateScan::differentByMetadata()).
    static bool mightBePair(const MediaItem &a, const MediaItem &b, const QHash<qint64, PhotoMeta> &metas);

    // What is known of a photo without loading it: stored (from the metadata of the Nextcloud server
    // or read before), otherwise read from the first kilobytes of a JPEG file (online: one range request).
    PhotoMeta photoMeta(const MediaItem &item);

    // Notes that a medium could not be loaded for the search: tried again next time, but after
    // kScanAttempts failed searches skipped (until the file changes), so that its windows are done.
    void noteScanFailure(const MediaItem &item, const QString &error);

    // Failed searches after which a medium is skipped.
    static constexpr int kScanAttempts = 2;

    // Files in a row that cannot be loaded after which the search stops (the server is not reachable).
    static constexpr int kScanUnreachable = 5;

    // Whether the search has to stop because the server cannot be reached (then it is ended).
    bool scanUnreachable();

    // How much of a JPEG file is read for its metadata.
    static constexpr qint64 kMetaHeadBytes = 128 * 1024;

    // Reads the length of a video from its movie header (online with a few range requests).
    void learnDuration(MediaItem &item);

    // Ends the search for more duplicates (stopped: by the user) and reports what it found.
    void finishScan(bool stopped);

    // The exact fingerprint of a photo or video (only the one of its kind is set).
    struct ExactPrint
    {
        ImageFingerprint photo;
        VideoFingerprint video;
    };

    // The exact fingerprint of an item: stored in the index, else made from the original and stored.
    bool exactPrint(const MediaItem &item, ExactPrint &print, QString &error);

    // Changes date and time of one Nextcloud item.
    bool redateOne(const MediaItem &item, const QDateTime &when, QString &error);

    // Moves a file whose date changed from YYYY/MM (or Apple/YYYY/MM) into the folder of its new
    // year and month; files elsewhere stay. Empty folders left behind are not deleted.
    bool moveToNewDate(const MediaItem &item, const Account &account, QString &error);

    // The fingerprint of a photo (from the original, any resolution).
    bool photoFingerprint(const MediaItem &item, ImageFingerprint &fingerprint, QString &error);

    // The fingerprint of a video (length and three pictures; the video is loaded completely).
    bool videoFingerprint(const MediaItem &item, VideoFingerprint &fingerprint, QString &error);

    // The result of writing one file into a target folder.
    enum class WriteResult { Written, AlreadyThere, Failed };

    // Opens the database and the connections on first use (in the worker thread).
    void ensureOpen();

    // Moves one item; false with error on failure.
    bool moveOne(const MediaItem &item, const Account &target, const QString &folder, QString &error);

    // A sub-folder of root by name; an existing one with other capitals is used instead of a second one.
    QString existingChild(const Account &account, const QString &root, const QString &name);

    // The folder an item goes to in root: Favorites, Apple/YYYY/MM (from iCloud) or YYYY/MM.
    QString targetDirectory(const Account &account, const QString &root, const QDateTime &created, bool favorite,
                            bool fromApple);

    // Where an item goes when it is no longer a favorite: back to where Pear Photos took it from;
    // else Apple/YYYY/MM for Apple media (item.fromApple is set if the photo turns out to be from an
    // iPhone); else the top of the photo folder.
    QString unfavoriteDirectory(const Account &account, const QString &root, MediaItem &item);

    // Whether a photo was taken with an Apple device (camera maker in the EXIF block).
    bool isApplePhoto(const MediaItem &item, const Account &account);

    // Moves an item within one Nextcloud account on the server into directory (never overwriting);
    // item carries the new state (favorite, origin), which is stored.
    bool moveOnServer(const MediaItem &item, const Account &account, const QString &folder, const QString &directory,
                      QString &error);

    // Moves an item within one local folder into directory (renaming on the disk); the new state is stored.
    bool moveLocally(const MediaItem &item, const QString &directory, QString &error);

    // Copies one file from the disk into Nextcloud.
    bool importOne(const QString &file, const Account &target, const QString &folder, QString &error);

    // Saves one item into a folder on the disk.
    bool exportOne(const MediaItem &item, const QString &directory, QString &error);

    // Gets the file of an item onto the disk (the local copy or a download); path and name are set.
    bool obtainOriginal(MediaItem &item, const Account &account, const QString &tempDirectory, QString &path,
                        QString &name, QString &error);

    // Converts a file for Nextcloud if needed (HEIC -> JPEG, video -> MP4); outPath and outName are set.
    bool prepareFile(const QString &path, const QString &name, const QString &typeHint, const QDateTime &created,
                     const QString &tempDirectory, QString &outPath, QString &outName, QString &error);

    // Writes a prepared file into the target (dated sub-folder, unique name):
    // into a local folder or over the network. key is set to the new item's key.
    // Favorites go into the favorites folder instead.
    // Media from iCloud go into Apple/YYYY/MM.
    WriteResult writeToTarget(const QString &file, const QString &name, const QDateTime &created, bool favorite,
                              bool fromApple, const Account &target, const QString &folder, QString &key,
                              QString &error);

    // Writes into a local folder.
    WriteResult writeLocal(const QString &file, const QString &name, const QDateTime &created, bool favorite,
                           bool fromApple, const Account &target, QString &key, QString &error);

    // Uploads into an online Nextcloud folder.
    WriteResult writeOnline(const QString &file, const QString &name, const QDateTime &created, bool favorite,
                            bool fromApple, const Account &target, const QString &folder, QString &key,
                            QString &error);

    // Whether a local file has the same content as a file on the server.
    bool sameContent(const QString &localFile, const DavEntry &remote, const Account &account,
                     const QString &tempDirectory);

    // Deletes the source of a finished move (iCloud: Recently Deleted; Nextcloud: trash bin).
    bool deleteSource(MediaItem &item, QString &error);

    // Adds the item that was written to the index (entry: what the server reports; empty for local folders).
    void indexNewItem(const Account &target, const QString &folder, const QString &key, const QDateTime &created,
                      bool favorite, bool fromApple, const DavEntry &entry);

    // The index entry of a file in a local folder (etag = size and modification time).
    static QString localEtag(const QString &file);

    // A new empty temporary folder.
    QString makeTempDirectory();

    // Sets the modification time of a file.
    static void setFileTime(const QString &file, const QDateTime &time);

    // Reports progress and returns false if the job should stop.
    bool step(int done, int total, const QString &text);

    QString m_databasePath;
    QString m_workDirectory;
    std::atomic<bool> m_cancel{false};
    QList<Job> m_jobs;
    bool m_running = false;

    // A change that can be taken back.
    struct UndoStep
    {
        enum class Kind { Move, Import, Delete, Favorite, Redate };
        Kind kind = Kind::Move;
        QString description;          // e.g. "Move 3 items to Nextcloud"
        QList<qint64> createdIds;     // Move/Import: the copies written (deleted again)
        QList<qint64> sourceIds;      // Move: the iCloud originals (restored again)
        QList<MediaItem> items;       // Delete: the items as they were; Favorite/Redate: before the change
        QStringList trashPaths;       // Delete: where a local file went in the desktop trash (else empty)
        bool favorite = false;        // Favorite: the state that was set
    };

    // Remembers a change for undo() (nothing while undoing; at most 20 steps).
    void record(const UndoStep &step);

    // Carries out an undo job.
    void runUndo();

    // Brings back a deleted item (iCloud: Recently Deleted; local: the desktop trash; online:
    // the Nextcloud trash bin).
    bool undeleteOne(const MediaItem &item, const QString &trashPath, QString &error);

    // Restores an item in "Recently Deleted" / the trash bin, by its index entry.
    bool restoreOne(MediaItem item, QString &error);

    // Marks one item as favorite or not.
    bool favoriteOne(const MediaItem &item, bool favorite, QString &error);

    QList<UndoStep> m_undo;
    bool m_undoing = false;
    qint64 m_lastWrittenId = 0;   // the index entry made by the last indexNewItem()
    QString m_lastTrashPath;      // where the last local file deleted went in the desktop trash
    QString m_thumbnailDirectory;
    // folders of Nextcloud listed in the current job ("account\npath"): one request per folder, not per file
    QHash<QString, QList<DavEntry>> m_listings;
    bool m_scanQueued = false;     // the search for more duplicates runs or waits
    int m_scanFound = 0;           // pairs it found so far
    QStringList m_scanErrors;      // media it could not load
    QSet<QString> m_scanFailed;    // their cache keys (not tried again in the same search)
    QSet<QString> m_scanGivenUp;   // media that failed kScanAttempts times: skipped, their windows done
    bool m_loadFailed = false;     // the last exactPrint() failed loading the file (network), not reading it
    int m_scanUnreachable = 0;     // files in a row that could not be loaded (server not reachable?)
    bool m_scanSaveFailed = false; // the examined media could not be stored (reported once)
    int m_scanTotal = 0;           // Nextcloud media of the search
    QSet<std::pair<qint64, qint64>> m_scanCompared; // pairs decided in this search (windows overlap)
    int m_scanComparisons = 0;     // pairs looked at in this search
    bool m_sessionExpired = false; // the last iCloud request failed because the session expired
    std::unique_ptr<CredentialStore> m_credentials;
    std::unique_ptr<LibraryStore> m_store;
    std::unique_ptr<AccountConnections> m_connections;
    bool m_useKeyring;
    QString m_credentialDirectory;
    QTimer m_sleepTimer; // browser: lets the thread sleep while idle (WebPlatform::keepThreadAsleep)
};

#endif // TRANSFERENGINE_H
