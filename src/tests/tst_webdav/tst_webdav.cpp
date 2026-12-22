#include "fakecloud.h"
#include "network/activitylog.h"
#include "network/httpsession.h"
#include "network/loginflow.h"
#include "network/webdavclient.h"
#include <QTimeZone>
#include <QTemporaryDir>
#include <QTest>

// Tests of the Nextcloud WebDAV client against a simulated Nextcloud: only
// operations Nextcloud itself offers are used, and the creation date goes
// along with every upload.
class TestWebDav : public QObject
{
    Q_OBJECT
private slots:
    // A PROPFIND answer is read with all properties Pear Photos needs.
    void parsesMultistatus();
    // Behind a proxy (web version: https://host/pearphotos/nextcloud -> the Nextcloud) the server
    // names its own paths; they are understood all the same (also with Nextcloud in a sub folder).
    void parsesMultistatusBehindProxy();
    // The poll address of the login flow is moved to the proxy when the server names another host.
    void rebasesLoginPoll();
    // The activity log: requests in readable form (path inside the files of the user, no server, no
    // query), running entries until they end, with result and duration.
    void logsActivity();
    // The user id of a login (e.g. by e-mail address) is asked for.
    void fetchesUserId();
    // Listing a folder and all sub-folders; hidden folders are skipped.
    void listsRecursively();
    // Upload: X-OC-MTime and X-OC-CTime carry the creation date, a checksum goes along, the creation time is set.
    void uploadsWithDates();
    // Missing folders are created one by one.
    void makesDirectories();
    // Moving never overwrites; favorites and deleting work.
    void movesFavoritesAndDeletes();
    // Paths with spaces and umlauts are encoded.
    void encodesPaths();
    // Reads a piece of a file (HTTP range request).
    void readsRanges();

private:
    // A client for the simulated server.
    static std::unique_ptr<WebDavClient> client(HttpSession &http, FakeCloud &cloud);
};

// A client for the simulated server.
std::unique_ptr<WebDavClient> TestWebDav::client(HttpSession &http, FakeCloud &cloud)
{
    return std::make_unique<WebDavClient>(http, cloud.url(), QStringLiteral("peter"), QStringLiteral("peter"),
                                          QStringLiteral("secret"));
}

// Multistatus.
void TestWebDav::parsesMultistatus()
{
    const QByteArray xml = R"(<?xml version="1.0"?>
<d:multistatus xmlns:d="DAV:" xmlns:s="http://sabredav.org/ns" xmlns:oc="http://owncloud.org/ns" xmlns:nc="http://nextcloud.org/ns">
 <d:response><d:href>/nc/remote.php/dav/files/peter/Photos/</d:href>
  <d:propstat><d:prop><d:resourcetype><d:collection/></d:resourcetype></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat>
 </d:response>
 <d:response><d:href>/nc/remote.php/dav/files/peter/Photos/Urlaub%202024/IMG%20%C3%A4.JPG</d:href>
  <d:propstat><d:prop><d:resourcetype/><d:getcontentlength>12345</d:getcontentlength>
   <d:getlastmodified>Fri, 14 Jul 2023 08:20:30 GMT</d:getlastmodified><d:getetag>"abc"</d:getetag>
   <oc:fileid>42</oc:fileid><oc:favorite>1</oc:favorite><nc:creation_time>1689322830</nc:creation_time>
   <nc:metadata-photos-original_date_time>1689322000</nc:metadata-photos-original_date_time>
   <nc:metadata-photos-size>{"width":4032,"height":3024}</nc:metadata-photos-size>
   <nc:metadata-photos-ifd0>{"Make":"Apple","Model":"iPhone 12"}</nc:metadata-photos-ifd0>
   <oc:checksums><oc:checksum>SHA1:deadbeef MD5:00</oc:checksum></oc:checksums>
   <d:getcontenttype>image/jpeg</d:getcontenttype></d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat>
  <d:propstat><d:prop><nc:trashbin-filename/></d:prop><d:status>HTTP/1.1 404 Not Found</d:status></d:propstat>
 </d:response>
</d:multistatus>)";
    const QList<DavEntry> entries = WebDavClient::parseMultistatus(xml, QStringLiteral("/nc/remote.php/dav/files/peter"));
    QCOMPARE(entries.size(), 2);
    QVERIFY(entries.at(0).isDirectory);
    QCOMPARE(entries.at(0).path, QStringLiteral("/Photos"));
    const DavEntry file = entries.at(1);
    QVERIFY(!file.isDirectory);
    QCOMPARE(file.path, QString::fromUtf8("/Photos/Urlaub 2024/IMG ä.JPG"));
    QCOMPARE(file.name(), QString::fromUtf8("IMG ä.JPG"));
    QCOMPARE(file.size, qint64(12345));
    QCOMPARE(file.etag, QStringLiteral("abc"));
    QCOMPARE(file.fileId, QStringLiteral("42"));
    QVERIFY(file.favorite);
    QCOMPARE(file.creationTime, qint64(1689322830));
    QCOMPARE(file.checksums, QStringLiteral("SHA1:deadbeef MD5:00"));
    QCOMPARE(file.width, 4032); // photo metadata of Nextcloud 28+
    QCOMPARE(file.height, 3024);
    QCOMPARE(file.camera, QStringLiteral("Apple"));
    QCOMPARE(file.modified.toSecsSinceEpoch(), qint64(1689322830));
    // the EXIF date of the server wins over creation and modification time
    QCOMPARE(file.bestDate().toSecsSinceEpoch(), qint64(1689322000));
    DavEntry noDates;
    noDates.modified = QDateTime::fromSecsSinceEpoch(5, QTimeZone::utc());
    QCOMPARE(noDates.bestDate().toSecsSinceEpoch(), qint64(5));
}

// User id.
void TestWebDav::fetchesUserId()
{
    FakeCloud cloud;
    HttpSession http;
    WebDavClient dav(http, cloud.url(), QString(), QStringLiteral("peter@example.org"), QStringLiteral("secret"));
    QString userId;
    QVERIFY(dav.fetchUserId(userId));
    QCOMPARE(userId, QStringLiteral("peter"));
    const FakeServer::Request request = cloud.server.requests().last();
    QCOMPARE(request.headers.value("ocs-apirequest"), QByteArray("true"));
    QCOMPARE(request.headers.value("authorization"), "Basic " + QByteArray("peter@example.org:secret").toBase64());
}

// Recursive listing.
void TestWebDav::listsRecursively()
{
    FakeCloud cloud;
    cloud.addFile(QStringLiteral("/Photos/a.jpg"), "a");
    cloud.addFile(QStringLiteral("/Photos/2024/05/b.jpg"), "bb");
    cloud.addFile(QStringLiteral("/Photos/.hidden/c.jpg"), "c");
    cloud.addFile(QStringLiteral("/Other/d.jpg"), "d");
    HttpSession http;
    auto dav = client(http, cloud);
    QList<DavEntry> files;
    QVERIFY(dav->listRecursive(QStringLiteral("/Photos"), files));
    QStringList paths;
    for (const DavEntry &entry : files)
        paths.append(entry.path);
    paths.sort();
    QCOMPARE(paths, QStringList({QStringLiteral("/Photos/2024/05/b.jpg"), QStringLiteral("/Photos/a.jpg")}));
    QList<DavEntry> missing;
    QVERIFY(!dav->list(QStringLiteral("/Nope"), missing));
    QCOMPARE(dav->lastStatus(), 404);
}

// Upload with dates.
void TestWebDav::uploadsWithDates()
{
    FakeCloud cloud;
    cloud.addDirectory(QStringLiteral("/Photos/2023/07"));
    QTemporaryDir dir;
    QFile local(dir.filePath(QStringLiteral("x.jpg")));
    QVERIFY(local.open(QIODevice::WriteOnly));
    local.write("JPEGDATA");
    local.close();
    HttpSession http;
    auto dav = client(http, cloud);
    const QDateTime created = QDateTime::fromSecsSinceEpoch(1689322830, QTimeZone::utc());
    QVERIFY(dav->upload(local.fileName(), QStringLiteral("/Photos/2023/07/x.jpg"), created));
    const FakeServer::Request put = cloud.server.requests("PUT").first();
    QCOMPARE(put.headers.value("x-oc-mtime"), QByteArray("1689322830"));
    QCOMPARE(put.headers.value("x-oc-ctime"), QByteArray("1689322830"));
    QCOMPARE(put.headers.value("oc-checksum"),
             "SHA1:" + QCryptographicHash::hash("JPEGDATA", QCryptographicHash::Sha1).toHex());
    QCOMPARE(put.body, QByteArray("JPEGDATA"));
    QVERIFY(cloud.server.requests("PROPPATCH").first().body.contains("<nc:creation_time>1689322830</nc:creation_time>"));
    QCOMPARE(cloud.files.value(QStringLiteral("/Photos/2023/07/x.jpg")).ctime, qint64(1689322830));
    DavEntry entry;
    bool exists = false;
    QVERIFY(dav->stat(QStringLiteral("/Photos/2023/07/x.jpg"), entry, exists));
    QVERIFY(exists);
    QCOMPARE(entry.size, qint64(8));
    QVERIFY(dav->stat(QStringLiteral("/Photos/none.jpg"), entry, exists));
    QVERIFY(!exists);
}

// Directories.
void TestWebDav::makesDirectories()
{
    FakeCloud cloud;
    cloud.addDirectory(QStringLiteral("/Photos"));
    HttpSession http;
    auto dav = client(http, cloud);
    QVERIFY(dav->makeDirectories(QStringLiteral("/Photos/2024/05")));
    QVERIFY(cloud.directories.contains(QStringLiteral("/Photos/2024")));
    QVERIFY(cloud.directories.contains(QStringLiteral("/Photos/2024/05")));
    QCOMPARE(cloud.server.requests("MKCOL").size(), 2); // /Photos existed already
}

// Move, favorite, delete.
void TestWebDav::movesFavoritesAndDeletes()
{
    FakeCloud cloud;
    cloud.addFile(QStringLiteral("/Photos/a.jpg"), "a");
    cloud.addFile(QStringLiteral("/Photos/2024/b.jpg"), "b");
    HttpSession http;
    auto dav = client(http, cloud);
    QVERIFY(!dav->move(QStringLiteral("/Photos/a.jpg"), QStringLiteral("/Photos/2024/b.jpg"))); // never overwrites
    QCOMPARE(cloud.server.requests("MOVE").first().headers.value("overwrite"), QByteArray("F"));
    QVERIFY(dav->move(QStringLiteral("/Photos/a.jpg"), QStringLiteral("/Photos/2024/a.jpg")));
    QVERIFY(cloud.files.contains(QStringLiteral("/Photos/2024/a.jpg")));
    QVERIFY(dav->setFavorite(QStringLiteral("/Photos/2024/a.jpg"), true));
    QVERIFY(cloud.files.value(QStringLiteral("/Photos/2024/a.jpg")).favorite);
    QVERIFY(dav->remove(QStringLiteral("/Photos/2024/a.jpg")));
    QVERIFY(!cloud.files.contains(QStringLiteral("/Photos/2024/a.jpg")));
    QList<DavEntry> trash;
    QVERIFY(dav->listTrash(trash));
    QCOMPARE(trash.size(), 1);
    QCOMPARE(trash.first().trashFileName, QStringLiteral("a.jpg"));
    QCOMPARE(trash.first().trashOriginalPath, QStringLiteral("Photos/2024/a.jpg"));
    QTemporaryDir dir;
    QVERIFY(dav->download(QStringLiteral("/Photos/2024/b.jpg"), dir.filePath(QStringLiteral("b.jpg"))));
    QFile downloaded(dir.filePath(QStringLiteral("b.jpg")));
    QVERIFY(downloaded.open(QIODevice::ReadOnly));
    QCOMPARE(downloaded.readAll(), QByteArray("b"));
    QVERIFY(!dav->download(QStringLiteral("/Photos/none.jpg"), dir.filePath(QStringLiteral("n.jpg"))));
    QVERIFY(!QFile::exists(dir.filePath(QStringLiteral("n.jpg"))));
}

// Encoding.
void TestWebDav::encodesPaths()
{
    QCOMPARE(WebDavClient::encodePath(QString::fromUtf8("/Fotos/Urlaub 2024/ä#1.jpg")),
             QStringLiteral("/Fotos/Urlaub%202024/%C3%A4%231.jpg"));
    QCOMPARE(WebDavClient::encodePath(QStringLiteral("/")), QString());
}

// Range requests.
void TestWebDav::readsRanges()
{
    FakeCloud cloud;
    cloud.addFile(QStringLiteral("/Photos/v.mp4"), "0123456789");
    HttpSession http;
    auto dav = client(http, cloud);
    QByteArray data;
    QVERIFY(dav->readRange(QStringLiteral("/Photos/v.mp4"), 3, 4, data));
    QCOMPARE(data, QByteArray("3456"));
    QCOMPARE(cloud.server.requests("GET").last().headers.value("range"), QByteArray("bytes=3-6"));
    QVERIFY(!dav->readRange(QStringLiteral("/Photos/none.mp4"), 0, 4, data));
}

// Answers of a Nextcloud behind a proxy.
void TestWebDav::parsesMultistatusBehindProxy()
{
    const QString prefix = QStringLiteral("/pearphotos/nextcloud/remote.php/dav/files/anna");
    const QByteArray xml = R"(<?xml version="1.0"?>
<d:multistatus xmlns:d="DAV:">
 <d:response><d:href>/remote.php/dav/files/anna/Photos/</d:href>
  <d:propstat><d:prop><d:resourcetype><d:collection/></d:resourcetype></d:prop></d:propstat></d:response>
 <d:response><d:href>/remote.php/dav/files/anna/Photos/IMG%201.JPG</d:href>
  <d:propstat><d:prop><d:getcontentlength>12</d:getcontentlength></d:prop></d:propstat></d:response>
 <d:response><d:href>/cloud/remote.php/dav/files/anna/Photos/2024/x.mov</d:href>
  <d:propstat><d:prop><d:getcontentlength>5</d:getcontentlength></d:prop></d:propstat></d:response>
 <d:response><d:href>/pearphotos/nextcloud/remote.php/dav/files/anna/Photos/direct.jpg</d:href>
  <d:propstat><d:prop><d:getcontentlength>7</d:getcontentlength></d:prop></d:propstat></d:response>
</d:multistatus>)";
    const QList<DavEntry> entries = WebDavClient::parseMultistatus(xml, prefix);
    QCOMPARE(entries.size(), 4);
    QCOMPARE(entries.at(0).path, QStringLiteral("/Photos"));
    QVERIFY(entries.at(0).isDirectory);
    QCOMPARE(entries.at(1).path, QStringLiteral("/Photos/IMG 1.JPG"));
    QCOMPARE(entries.at(2).path, QStringLiteral("/Photos/2024/x.mov"));
    QCOMPARE(entries.at(3).path, QStringLiteral("/Photos/direct.jpg"));
    // another user with a similar name is not taken for this one
    const QByteArray other = R"(<?xml version="1.0"?>
<d:multistatus xmlns:d="DAV:"><d:response><d:href>/remote.php/dav/files/annabel/a.jpg</d:href>
<d:propstat><d:prop/></d:propstat></d:response></d:multistatus>)";
    QVERIFY(WebDavClient::parseMultistatus(other, prefix).value(0).path != QStringLiteral("/a.jpg"));
}

// Poll address of the login flow.
void TestWebDav::rebasesLoginPoll()
{
    const QString proxy = QStringLiteral("https://photos.example.org/pearphotos/nextcloud");
    QCOMPARE(LoginFlow::rebased(QStringLiteral("https://cloud.example.org/login/v2/poll"), proxy),
             proxy + QStringLiteral("/login/v2/poll"));
    QCOMPARE(LoginFlow::rebased(QStringLiteral("https://cloud.example.org/nc/index.php/login/v2/poll"), proxy),
             proxy + QStringLiteral("/index.php/login/v2/poll"));
    // the same host (desktop): unchanged
    QCOMPARE(LoginFlow::rebased(QStringLiteral("https://cloud.example.org/login/v2/poll"),
                                QStringLiteral("https://cloud.example.org")),
             QStringLiteral("https://cloud.example.org/login/v2/poll"));
    QCOMPARE(LoginFlow::rebased(QString(), proxy), QString());
}

// Activity log.
void TestWebDav::logsActivity()
{
    ActivityLog::clear();
    QCOMPARE(ActivityLog::describe("PROPFIND", QStringLiteral("/pearphotos/nextcloud/remote.php/dav/files/anna/Peter%20Fairphone/2024")),
             QStringLiteral("PROPFIND /Peter Fairphone/2024"));
    QCOMPARE(ActivityLog::describe("GET", QStringLiteral("/nextcloud/index.php/core/preview")),
             QStringLiteral("GET /core/preview"));
    const int id = ActivityLog::begin(QStringLiteral("PROPFIND /Photos"));
    QCOMPARE(ActivityLog::entries().size(), 1);
    QVERIFY(ActivityLog::entries().first().running);
    ActivityLog::end(id, QStringLiteral("207 · 3 KB"));
    QVERIFY(!ActivityLog::entries().first().running);
    QCOMPARE(ActivityLog::entries().first().result, QStringLiteral("207 · 3 KB"));
    QVERIFY(ActivityLog::entries().first().durationMs >= 0);
    ActivityLog::note(QStringLiteral("step"));
    QCOMPARE(ActivityLog::entries().size(), 2);
    for (int i = 0; i < 1000; ++i)
        ActivityLog::note(QStringLiteral("x"));
    QVERIFY(ActivityLog::entries().size() <= 400); // only the latest
    const int pending = ActivityLog::begin(QStringLiteral("GET /big.mov"));
    for (int i = 0; i < 1000; ++i)
        ActivityLog::note(QStringLiteral("y"));
    bool kept = false; // a running request is never dropped
    for (const ActivityLog::Entry &entry : ActivityLog::entries())
        kept = kept || entry.id == pending;
    QVERIFY(kept);
    // real requests are logged by HttpSession
    ActivityLog::clear();
    HttpSession session;
    session.send("GET", QUrl(QStringLiteral("http://127.0.0.1:9/remote.php/dav/files/anna/x.jpg")), {}, QByteArray(), 3000);
    QCOMPARE(ActivityLog::entries().size(), 1);
    QCOMPARE(ActivityLog::entries().first().what, QStringLiteral("GET /x.jpg"));
    QVERIFY(!ActivityLog::entries().first().running);
    QVERIFY(!ActivityLog::entries().first().result.isEmpty()); // the error
}

QTEST_GUILESS_MAIN(TestWebDav)
#include "tst_webdav.moc"
