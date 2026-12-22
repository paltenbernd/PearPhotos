#ifndef WEBDAVCLIENT_H
#define WEBDAVCLIENT_H

#include "httpsession.h"
#include "media/mp4duration.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QList>
#include <QSet>
#include <QString>

// One file or folder of a WebDAV listing (Nextcloud).
struct DavEntry
{
    QString path;               // remote path relative to the user's files ("/Photos/a.jpg"); trash: entry name
    QString href;               // the decoded href path as the server sent it
    bool isDirectory = false;
    qint64 size = 0;
    QDateTime modified;         // getlastmodified (UTC)
    qint64 creationTime = 0;    // nc:creation_time (seconds; 0 = unknown)
    qint64 originalDateTime = 0;// nc:metadata-photos-original_date_time (seconds; 0 = unknown)
    int width = 0;              // nc:metadata-photos-size (0 = unknown; Nextcloud 28 or newer)
    int height = 0;
    QString camera;             // Make of nc:metadata-photos-ifd0 (empty = unknown)
    QString etag;
    QString fileId;
    QString contentType;
    QString checksums;          // oc:checksums, e.g. "SHA1:ab12..."
    bool favorite = false;
    QString trashFileName;      // nc:trashbin-filename
    QString trashOriginalPath;  // nc:trashbin-original-location (relative, without leading '/')
    qint64 trashDeletionTime = 0; // nc:trashbin-deletion-time (seconds)

    // The name part of the path.
    QString name() const;

    // The best known date the photo was taken: EXIF date of the server, creation time, modification time.
    QDateTime bestDate() const;
};

// Talks to the files of one Nextcloud user via WebDAV
// (/remote.php/dav/files/<user>) and the trash bin. Every change is one
// that Nextcloud itself offers (upload, move, delete into the trash bin,
// favorite, creation time), so the Nextcloud apps understand everything.
class WebDavClient
{
    Q_DECLARE_TR_FUNCTIONS(WebDavClient)

public:
    // Uses http (which gets basic authentication with loginName and password).
    WebDavClient(HttpSession &http, const QString &serverUrl, const QString &userId, const QString &loginName,
                 const QString &password);

    // The user id of the login (OCS API), e.g. for logins by e-mail address.
    bool fetchUserId(QString &userId);

    // The entries of a folder (depth 1, without the folder itself).
    bool list(const QString &path, QList<DavEntry> &entries);

    // All files below a folder (sub-folders included; hidden folders starting with '.' are skipped).
    bool listRecursive(const QString &path, QList<DavEntry> &files);

    // Information about one file or folder; exists=false if it is not there.
    bool stat(const QString &path, DavEntry &entry, bool &exists);

    // Creates a folder and all missing parents.
    bool makeDirectories(const QString &path);

    // Uploads a local file. The modification and creation time on the
    // server become created (X-OC-MTime, X-OC-CTime, then nc:creation_time).
    // onlyIfNew: the server refuses (HTTP 412) when the file exists already ("If-None-Match: *"),
    // so nothing is overwritten that came after the folder was listed.
    bool upload(const QString &localFile, const QString &remotePath, const QDateTime &created,
                bool onlyIfNew = false);

    // Forgets which folders are known to exist (makeDirectories() asks the server again).
    void forgetDirectories();

    // Sets the modification time of a file on the server.
    bool setModifiedTime(const QString &remotePath, const QDateTime &modified);

    // Stores the creation time of a file on the server (nc:creation_time).
    bool setCreationTime(const QString &remotePath, const QDateTime &created);

    // Marks a file as favorite or not (oc:favorite).
    bool setFavorite(const QString &remotePath, bool favorite);

    // Downloads a file into localFile.
    bool download(const QString &remotePath, const QString &localFile);

    // Reads length bytes of a file starting at offset (HTTP range request).
    bool readRange(const QString &remotePath, qint64 offset, qint64 length, QByteArray &data);

    // Moves a file on the server (fails if the target exists).
    bool move(const QString &fromPath, const QString &toPath);

    // Deletes a file (Nextcloud moves it into the trash bin).
    bool remove(const QString &remotePath);

    // The entries of the trash bin.
    bool listTrash(QList<DavEntry> &entries);

    // Restores an entry of the trash bin to its original place.
    bool restore(const DavEntry &trashEntry);

    // A preview image (JPEG/PNG) of a file, at most size x size pixels.
    bool preview(const QString &fileId, int size, bool inTrash, QByteArray &image);

    // The reason of the last failure (translated) and its HTTP status.
    QString errorString() const;
    int lastStatus() const;

    // Parses a PROPFIND answer. hrefPrefix (the URL path of the folder root)
    // is removed from the hrefs to get remote paths.
    static QList<DavEntry> parseMultistatus(const QByteArray &xml, const QString &hrefPrefix);

    // Encodes a remote path for a URL (every segment percent-encoded).
    static QString encodePath(const QString &path);

private:
    // The URL of a remote path in the user's files.
    QUrl fileUrl(const QString &path) const;

    // Sends a PROPFIND and parses the answer.
    bool propfind(const QUrl &url, const QByteArray &depth, const QString &hrefPrefix, QList<DavEntry> &entries);

    // Sends a PROPPATCH with the given properties XML ("<d:set><d:prop>...").
    bool proppatch(const QString &remotePath, const QByteArray &props);

    // Remembers the error of a response (returns false).
    bool fail(const HttpResponse &response, const QString &what);

    HttpSession &m_http;
    QString m_server;
    QString m_userId;
    QString m_error;
    int m_status = 0;
    QSet<QString> m_knownDirectories; // folders seen or made by makeDirectories(): not asked again
};

// A file on the Nextcloud server, read with range requests (e.g. the header of a video).
class WebDavByteSource : public ByteSource
{
public:
    // Reads remotePath (size bytes) through dav.
    WebDavByteSource(WebDavClient &dav, const QString &remotePath, qint64 size)
        : m_dav(dav)
        , m_path(remotePath)
        , m_size(size)
    {
    }

    // The size of the file.
    qint64 size() const override { return m_size; }

    // Reads a piece of the file.
    bool read(qint64 offset, qint64 length, QByteArray &data) override
    {
        return m_dav.readRange(m_path, offset, length, data);
    }

private:
    WebDavClient &m_dav;
    QString m_path;
    qint64 m_size;
};

#endif // WEBDAVCLIENT_H
