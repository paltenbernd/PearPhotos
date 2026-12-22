#include "webdavclient.h"
#include "model/account.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QTimeZone>
#include <QMimeDatabase>
#include <QUrlQuery>
#include <QXmlStreamReader>

namespace {

const char kDav[] = "DAV:";
const char kOc[] = "http://owncloud.org/ns";
const char kNc[] = "http://nextcloud.org/ns";

// The properties Pear Photos asks for.
const char kPropfindBody[] =
    "<?xml version=\"1.0\"?>\n"
    "<d:propfind xmlns:d=\"DAV:\" xmlns:oc=\"http://owncloud.org/ns\" xmlns:nc=\"http://nextcloud.org/ns\"><d:prop>"
    "<d:resourcetype/><d:getcontentlength/><d:getlastmodified/><d:getetag/><d:getcontenttype/>"
    "<oc:fileid/><oc:favorite/><oc:size/><oc:checksums/><nc:creation_time/><nc:metadata-photos-original_date_time/>"
    "<nc:metadata-photos-size/><nc:metadata-photos-ifd0/>"
    "<nc:trashbin-filename/><nc:trashbin-original-location/><nc:trashbin-deletion-time/>"
    "</d:prop></d:propfind>";

// The headers of every WebDAV request.
QHash<QByteArray, QByteArray> davHeaders(const QByteArray &depth = QByteArray())
{
    QHash<QByteArray, QByteArray> headers;
    headers.insert("Content-Type", "application/xml; charset=utf-8");
    if (!depth.isEmpty())
        headers.insert("Depth", depth);
    return headers;
}

// An HTTP date ("Fri, 14 Jul 2023 08:20:30 GMT", always UTC); Qt's RFC 2822
// parser does not accept the zone name "GMT" in every version.
QDateTime parseHttpDate(const QString &value)
{
    QDateTime date = QDateTime::fromString(value, Qt::RFC2822Date);
    if (date.isValid())
        return date.toUTC();
    QString text = value.trimmed();
    if (text.endsWith(QLatin1String(" GMT")) || text.endsWith(QLatin1String(" UTC")))
        text.chop(4);
    date = QLocale::c().toDateTime(text, QStringLiteral("ddd, dd MMM yyyy HH:mm:ss"));
    if (!date.isValid())
        date = QLocale::c().toDateTime(text, QStringLiteral("ddd, d MMM yyyy HH:mm:ss"));
    if (!date.isValid())
        return QDateTime();
    date.setTimeZone(QTimeZone::utc());
    return date;
}

// Stores the text of one property element into entry.
void applyProperty(DavEntry &entry, const QString &ns, const QString &name, const QString &value)
{
    if (value.isEmpty())
        return;
    if (ns == QLatin1String(kDav)) {
        if (name == QLatin1String("getcontentlength"))
            entry.size = value.toLongLong();
        else if (name == QLatin1String("getlastmodified"))
            entry.modified = parseHttpDate(value);
        else if (name == QLatin1String("getetag"))
            entry.etag = QString(value).remove(QLatin1Char('"'));
        else if (name == QLatin1String("getcontenttype"))
            entry.contentType = value;
    } else if (ns == QLatin1String(kOc)) {
        if (name == QLatin1String("fileid"))
            entry.fileId = value;
        else if (name == QLatin1String("favorite"))
            entry.favorite = value.toInt() != 0;
        else if (name == QLatin1String("size") && entry.size == 0)
            entry.size = value.toLongLong();
        else if (name == QLatin1String("checksum"))
            entry.checksums = value;
    } else if (ns == QLatin1String(kNc)) {
        if (name == QLatin1String("creation_time"))
            entry.creationTime = value.toLongLong();
        else if (name == QLatin1String("metadata-photos-original_date_time"))
            entry.originalDateTime = value.toLongLong();
        else if (name == QLatin1String("metadata-photos-size")) { // {"width":4032,"height":3024}
            const QJsonObject size = QJsonDocument::fromJson(value.toUtf8()).object();
            entry.width = size.value(QStringLiteral("width")).toInt();
            entry.height = size.value(QStringLiteral("height")).toInt();
        } else if (name == QLatin1String("metadata-photos-ifd0")) { // {"Make":"Apple","Model":...}
            entry.camera = QJsonDocument::fromJson(value.toUtf8()).object().value(QStringLiteral("Make")).toString();
        }
        else if (name == QLatin1String("trashbin-filename"))
            entry.trashFileName = value;
        else if (name == QLatin1String("trashbin-original-location"))
            entry.trashOriginalPath = value;
        else if (name == QLatin1String("trashbin-deletion-time"))
            entry.trashDeletionTime = value.toLongLong();
    }
}

} // namespace

// The name part of the path.
QString DavEntry::name() const
{
    return path.section(QLatin1Char('/'), -1);
}

// The best known date the photo was taken.
QDateTime DavEntry::bestDate() const
{
    if (originalDateTime > 0)
        return QDateTime::fromSecsSinceEpoch(originalDateTime, QTimeZone::utc());
    if (creationTime > 0)
        return QDateTime::fromSecsSinceEpoch(creationTime, QTimeZone::utc());
    return modified;
}

// Uses http with basic authentication.
WebDavClient::WebDavClient(HttpSession &http, const QString &serverUrl, const QString &userId, const QString &loginName,
                           const QString &password)
    : m_http(http)
    , m_server(serverUrl)
    , m_userId(userId.isEmpty() ? loginName : userId)
{
    while (m_server.endsWith(QLatin1Char('/')))
        m_server.chop(1);
    if (!m_server.contains(QLatin1String("://")))
        m_server.prepend(QStringLiteral("https://"));
    m_http.setBasicAuth(loginName, password);
}

// Encodes a remote path for a URL.
QString WebDavClient::encodePath(const QString &path)
{
    const QStringList parts = Account::normalizePath(path).split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QString result;
    for (const QString &part : parts)
        result += QLatin1Char('/') + QString::fromLatin1(QUrl::toPercentEncoding(part));
    return result;
}

// The URL of a remote path in the user's files.
QUrl WebDavClient::fileUrl(const QString &path) const
{
    return QUrl(m_server + QStringLiteral("/remote.php/dav/files/")
                + QString::fromLatin1(QUrl::toPercentEncoding(m_userId)) + encodePath(path));
}

// Remembers the error of a response.
bool WebDavClient::fail(const HttpResponse &response, const QString &what)
{
    m_status = response.status;
    if (response.status == 0)
        m_error = response.errorString;
    else if (response.status == 401)
        m_error = tr("Nextcloud did not accept the login (HTTP 401). Please add the account again.");
    else if (response.status == 404)
        m_error = tr("%1: not found on the server.").arg(what);
    else if (response.status == 507)
        m_error = tr("%1: the Nextcloud storage is full.").arg(what);
    else
        m_error = tr("%1: Nextcloud answered with HTTP %2.").arg(what).arg(response.status);
    return false;
}

// The user id of the login.
bool WebDavClient::fetchUserId(QString &userId)
{
    QHash<QByteArray, QByteArray> headers;
    headers.insert("OCS-APIRequest", "true");
    headers.insert("Accept", "application/json");
    const HttpResponse response =
        m_http.send("GET", QUrl(m_server + QStringLiteral("/ocs/v2.php/cloud/user?format=json")), headers);
    if (!response.isSuccess())
        return fail(response, tr("User information"));
    userId = response.json().object().value(QStringLiteral("ocs")).toObject().value(QStringLiteral("data")).toObject()
                 .value(QStringLiteral("id")).toString();
    if (userId.isEmpty()) {
        m_error = tr("This does not look like a Nextcloud server.");
        return false;
    }
    m_userId = userId;
    return true;
}

// Parses a PROPFIND answer.
QList<DavEntry> WebDavClient::parseMultistatus(const QByteArray &xml, const QString &hrefPrefix)
{
    QList<DavEntry> entries;
    QXmlStreamReader reader(xml);
    DavEntry current;
    bool inResponse = false;
    bool inProp = false;
    QString prefix = QUrl::fromPercentEncoding(hrefPrefix.toUtf8());
    while (prefix.endsWith(QLatin1Char('/')))
        prefix.chop(1);
    // Behind a proxy (web version: https://host/pearphotos/nextcloud -> the Nextcloud) the server
    // names its own paths (/remote.php/dav/files/... or /nextcloud/remote.php/...): these are
    // recognised by the part from "/remote.php/" on.
    const qsizetype davStart = prefix.indexOf(QLatin1String("/remote.php/"));
    const QString davPart = davStart >= 0 ? prefix.mid(davStart) : QString();
    while (!reader.atEnd()) {
        reader.readNext();
        if (reader.isStartElement()) {
            const QString ns = reader.namespaceUri().toString();
            const QString name = reader.name().toString();
            if (ns == QLatin1String(kDav) && name == QLatin1String("response")) {
                current = DavEntry();
                inResponse = true;
            } else if (inResponse && ns == QLatin1String(kDav) && name == QLatin1String("href")) {
                current.href = QUrl::fromPercentEncoding(reader.readElementText().trimmed().toUtf8());
                QString path = current.href;
                if (path.startsWith(QLatin1String("http"))) // absolute URL: keep only the path
                    path = QUrl(path).path();
                if (!prefix.isEmpty() && path.startsWith(prefix)) {
                    path = path.mid(prefix.size());
                } else if (!davPart.isEmpty()) {
                    const qsizetype at = path.indexOf(davPart + QLatin1Char('/'));
                    if (at >= 0 || path.endsWith(davPart))
                        path = at >= 0 ? path.mid(at + davPart.size()) : QString();
                }
                current.isDirectory = path.endsWith(QLatin1Char('/'));
                current.path = Account::normalizePath(path);
            } else if (inResponse && ns == QLatin1String(kDav) && name == QLatin1String("prop")) {
                inProp = true;
            } else if (inProp && ns == QLatin1String(kDav) && name == QLatin1String("resourcetype")) {
                while (!(reader.isEndElement() && reader.name() == QLatin1String("resourcetype")) && !reader.atEnd()) {
                    reader.readNext();
                    if (reader.isStartElement() && reader.name() == QLatin1String("collection"))
                        current.isDirectory = true;
                }
            } else if (inProp && ns == QLatin1String(kOc) && name == QLatin1String("checksums")) {
                while (!(reader.isEndElement() && reader.name() == QLatin1String("checksums")) && !reader.atEnd()) {
                    reader.readNext();
                    if (reader.isStartElement() && reader.name() == QLatin1String("checksum"))
                        applyProperty(current, QLatin1String(kOc), QStringLiteral("checksum"), reader.readElementText().trimmed());
                }
            } else if (inProp) {
                applyProperty(current, ns, name, reader.readElementText(QXmlStreamReader::SkipChildElements).trimmed());
            }
        } else if (reader.isEndElement()) {
            const QString name = reader.name().toString();
            if (name == QLatin1String("prop"))
                inProp = false;
            else if (name == QLatin1String("response") && inResponse) {
                entries.append(current);
                inResponse = false;
            }
        }
    }
    return entries;
}

// Sends a PROPFIND and parses the answer.
bool WebDavClient::propfind(const QUrl &url, const QByteArray &depth, const QString &hrefPrefix,
                            QList<DavEntry> &entries)
{
    const HttpResponse response = m_http.send("PROPFIND", url, davHeaders(depth), kPropfindBody);
    if (response.status != 207)
        return fail(response, tr("Listing"));
    entries = parseMultistatus(response.body, hrefPrefix);
    return true;
}

// The entries of a folder (depth 1, without the folder itself).
bool WebDavClient::list(const QString &path, QList<DavEntry> &entries)
{
    QList<DavEntry> all;
    if (!propfind(fileUrl(path), "1", fileUrl(QStringLiteral("/")).path(), all))
        return false;
    const QString self = Account::normalizePath(path);
    entries.clear();
    for (const DavEntry &entry : all) {
        if (entry.path != self)
            entries.append(entry);
    }
    return true;
}

// All files below a folder.
bool WebDavClient::listRecursive(const QString &path, QList<DavEntry> &files)
{
    QStringList queue{Account::normalizePath(path)};
    while (!queue.isEmpty()) {
        const QString folder = queue.takeFirst();
        QList<DavEntry> entries;
        if (!list(folder, entries))
            return false;
        for (const DavEntry &entry : entries) {
            if (entry.isDirectory) {
                if (!entry.name().startsWith(QLatin1Char('.')))
                    queue.append(entry.path);
            } else {
                files.append(entry);
            }
        }
    }
    return true;
}

// Information about one file or folder.
bool WebDavClient::stat(const QString &path, DavEntry &entry, bool &exists)
{
    exists = false;
    const HttpResponse response = m_http.send("PROPFIND", fileUrl(path), davHeaders("0"), kPropfindBody);
    if (response.status == 404)
        return true;
    if (response.status != 207)
        return fail(response, tr("Checking %1").arg(path));
    const QList<DavEntry> entries = parseMultistatus(response.body, fileUrl(QStringLiteral("/")).path());
    if (entries.isEmpty())
        return true;
    entry = entries.first();
    exists = true;
    return true;
}

// Creates a folder and all missing parents.
bool WebDavClient::makeDirectories(const QString &path)
{
    const QStringList parts = Account::normalizePath(path).split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QString current;
    for (const QString &part : parts) {
        current += QLatin1Char('/') + part;
        if (m_knownDirectories.contains(current)) // seen before: one request less per level and file
            continue;
        DavEntry entry;
        bool exists = false;
        if (!stat(current, entry, exists))
            return false;
        if (!exists) {
            const HttpResponse response = m_http.send("MKCOL", fileUrl(current));
            if (!response.isSuccess() && response.status != 405)
                return fail(response, tr("Creating folder %1").arg(current));
        }
        m_knownDirectories.insert(current);
    }
    return true;
}

// Forgets which folders are known to exist.
void WebDavClient::forgetDirectories()
{
    m_knownDirectories.clear();
}

// Uploads a local file with the creation date as modification and creation time.
bool WebDavClient::upload(const QString &localFile, const QString &remotePath, const QDateTime &created,
                          bool onlyIfNew)
{
    QFile file(localFile);
    if (!file.open(QIODevice::ReadOnly)) {
        m_error = tr("The file %1 cannot be read.").arg(localFile);
        return false;
    }
    QCryptographicHash sha1(QCryptographicHash::Sha1);
    sha1.addData(&file);
    file.close();
    const QByteArray seconds = QByteArray::number(created.toSecsSinceEpoch());
    QHash<QByteArray, QByteArray> headers;
    headers.insert("Content-Type", QMimeDatabase().mimeTypeForFile(localFile).name().toUtf8());
    headers.insert("X-OC-MTime", seconds);
    headers.insert("X-OC-CTime", seconds);
    headers.insert("OC-Checksum", "SHA1:" + sha1.result().toHex());
    if (onlyIfNew)
        headers.insert("If-None-Match", "*");
    const HttpResponse response = m_http.sendFile("PUT", fileUrl(remotePath), headers, localFile);
    if (!response.isSuccess()) {
        if (response.status == 409) // the folder is gone (removed by someone else)
            m_knownDirectories.clear();
        return fail(response, tr("Uploading %1").arg(remotePath.section(QLatin1Char('/'), -1)));
    }
    // older servers ignore X-OC-CTime: set the creation time explicitly as well
    setCreationTime(remotePath, created);
    return true;
}

// Sends a PROPPATCH with the given properties.
bool WebDavClient::proppatch(const QString &remotePath, const QByteArray &props)
{
    const QByteArray body = "<?xml version=\"1.0\"?>\n<d:propertyupdate xmlns:d=\"DAV:\" xmlns:oc=\"http://owncloud.org/ns\" "
                            "xmlns:nc=\"http://nextcloud.org/ns\"><d:set><d:prop>" + props
                          + "</d:prop></d:set></d:propertyupdate>";
    const HttpResponse response = m_http.send("PROPPATCH", fileUrl(remotePath), davHeaders(), body);
    if (response.status != 207 || response.body.contains("403 Forbidden") || response.body.contains("409 Conflict"))
        return fail(response, tr("Changing properties of %1").arg(remotePath.section(QLatin1Char('/'), -1)));
    return true;
}

// Sets the modification time of a file on the server.
bool WebDavClient::setModifiedTime(const QString &remotePath, const QDateTime &modified)
{
    return proppatch(remotePath, "<d:lastmodified>" + QByteArray::number(modified.toSecsSinceEpoch())
                                     + "</d:lastmodified>");
}

// Stores the creation time of a file on the server.
bool WebDavClient::setCreationTime(const QString &remotePath, const QDateTime &created)
{
    return proppatch(remotePath, "<nc:creation_time>" + QByteArray::number(created.toSecsSinceEpoch())
                                     + "</nc:creation_time>");
}

// Marks a file as favorite or not.
bool WebDavClient::setFavorite(const QString &remotePath, bool favorite)
{
    return proppatch(remotePath, favorite ? QByteArray("<oc:favorite>1</oc:favorite>")
                                          : QByteArray("<oc:favorite>0</oc:favorite>"));
}

// Downloads a file into localFile.
bool WebDavClient::download(const QString &remotePath, const QString &localFile)
{
    const HttpResponse response = m_http.download(fileUrl(remotePath), QHash<QByteArray, QByteArray>(), localFile);
    if (!response.isSuccess())
        return fail(response, tr("Downloading %1").arg(remotePath.section(QLatin1Char('/'), -1)));
    return true;
}

// Reads a piece of a file.
bool WebDavClient::readRange(const QString &remotePath, qint64 offset, qint64 length, QByteArray &data)
{
    QHash<QByteArray, QByteArray> headers;
    headers.insert("Range", QByteArray("bytes=") + QByteArray::number(offset) + '-'
                                + QByteArray::number(offset + length - 1));
    const HttpResponse response = m_http.send("GET", fileUrl(remotePath), headers);
    if (!response.isSuccess())
        return fail(response, tr("Reading %1").arg(remotePath.section(QLatin1Char('/'), -1)));
    // 206: just the piece; 200: the server sent the whole file
    data = response.status == 206 ? response.body.left(length) : response.body.mid(offset, length);
    return !data.isEmpty();
}

// Moves a file on the server.
bool WebDavClient::move(const QString &fromPath, const QString &toPath)
{
    QHash<QByteArray, QByteArray> headers;
    headers.insert("Destination", fileUrl(toPath).toString(QUrl::FullyEncoded).toUtf8());
    headers.insert("Overwrite", "F");
    const HttpResponse response = m_http.send("MOVE", fileUrl(fromPath), headers);
    if (response.status == 409) // the target folder is gone (removed by someone else)
        m_knownDirectories.clear();
    if (!response.isSuccess())
        return fail(response, tr("Moving %1").arg(fromPath.section(QLatin1Char('/'), -1)));
    return true;
}

// Deletes a file (into the trash bin).
bool WebDavClient::remove(const QString &remotePath)
{
    const HttpResponse response = m_http.send("DELETE", fileUrl(remotePath));
    if (!response.isSuccess() && response.status != 404)
        return fail(response, tr("Deleting %1").arg(remotePath.section(QLatin1Char('/'), -1)));
    return true;
}

// The entries of the trash bin.
bool WebDavClient::listTrash(QList<DavEntry> &entries)
{
    const QUrl url(m_server + QStringLiteral("/remote.php/dav/trashbin/")
                   + QString::fromLatin1(QUrl::toPercentEncoding(m_userId)) + QStringLiteral("/trash"));
    QList<DavEntry> all;
    if (!propfind(url, "1", url.path(), all))
        return false;
    entries.clear();
    for (const DavEntry &entry : all) {
        if (entry.path != QLatin1String("/"))
            entries.append(entry);
    }
    return true;
}

// Restores an entry of the trash bin.
bool WebDavClient::restore(const DavEntry &trashEntry)
{
    const QString base = m_server + QStringLiteral("/remote.php/dav/trashbin/")
        + QString::fromLatin1(QUrl::toPercentEncoding(m_userId));
    QHash<QByteArray, QByteArray> headers;
    headers.insert("Destination", (base + QStringLiteral("/restore/")
                                   + QString::fromLatin1(QUrl::toPercentEncoding(trashEntry.name()))).toUtf8());
    const HttpResponse response = m_http.send("MOVE", QUrl(base + QStringLiteral("/trash") + encodePath(trashEntry.path)), headers);
    if (!response.isSuccess())
        return fail(response, tr("Restoring %1").arg(trashEntry.trashFileName));
    return true;
}

// A preview image of a file.
bool WebDavClient::preview(const QString &fileId, int size, bool inTrash, QByteArray &image)
{
    QUrl url(m_server + (inTrash ? QStringLiteral("/index.php/apps/files_trashbin/preview")
                                 : QStringLiteral("/index.php/core/preview")));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("fileId"), fileId);
    query.addQueryItem(QStringLiteral("x"), QString::number(size));
    query.addQueryItem(QStringLiteral("y"), QString::number(size));
    query.addQueryItem(QStringLiteral("a"), QStringLiteral("1"));
    query.addQueryItem(QStringLiteral("forceIcon"), QStringLiteral("0"));
    url.setQuery(query);
    const HttpResponse response = m_http.send("GET", url, QHash<QByteArray, QByteArray>(), QByteArray(), 30000);
    if (!response.isSuccess() || !response.header("content-type").startsWith("image/"))
        return fail(response, tr("Preview"));
    image = response.body;
    return true;
}

// The reason of the last failure.
QString WebDavClient::errorString() const
{
    return m_error;
}

// The HTTP status of the last failure.
int WebDavClient::lastStatus() const
{
    return m_status;
}
