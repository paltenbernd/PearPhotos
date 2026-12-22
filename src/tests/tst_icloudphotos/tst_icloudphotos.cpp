#include "fakecloud.h"
#include "icloud/icloudphotos.h"
#include <QTemporaryDir>
#include <QTest>

// Tests of the iCloud photo library client against a simulated CloudKit:
// reading, paging, the two fields Pear Photos changes and downloads.
class TestICloudPhotos : public QObject
{
    Q_OBJECT
private slots:
    // An asset and its master become one item.
    void mapsRecords();
    // All pages are read (the fake answers one item per page).
    void fetchesAllPages();
    // "Delete" sets isDeleted=1 on the asset (Recently Deleted); a conflict is retried with the new change tag.
    void deletesWithConflictRetry();
    // Favorites.
    void setsFavorite();
    // Downloads replace ${f}; an expired URL is renewed.
    void downloadsAndRenewsUrls();

private:
    // Two assets: a HEIC photo and a video.
    static void fill(FakeCloud &cloud);
};

// Two assets.
void TestICloudPhotos::fill(FakeCloud &cloud)
{
    FakeCloud::Asset photo;
    photo.name = QStringLiteral("A1");
    photo.master = QStringLiteral("M1");
    photo.fileName = QStringLiteral("IMG_0001.HEIC");
    photo.dateMs = 1689322830000;
    photo.data = "HEICDATA";
    cloud.assets.append(photo);
    FakeCloud::Asset video;
    video.name = QStringLiteral("A2");
    video.master = QStringLiteral("M2");
    video.fileName = QStringLiteral("IMG_0002.MOV");
    video.type = QStringLiteral("com.apple.quicktime-movie");
    video.dateMs = 1689400000000;
    video.favorite = true;
    video.data = "MOVDATA";
    cloud.assets.append(video);
    FakeCloud::Asset gone;
    gone.name = QStringLiteral("A3");
    gone.master = QStringLiteral("M3");
    gone.fileName = QStringLiteral("IMG_0003.JPG");
    gone.deleted = true;
    cloud.assets.append(gone);
}

// Record mapping.
void TestICloudPhotos::mapsRecords()
{
    QJsonObject assetJson{{QStringLiteral("recordName"), QStringLiteral("A")}, {QStringLiteral("recordType"), QStringLiteral("CPLAsset")},
                          {QStringLiteral("recordChangeTag"), QStringLiteral("t1")},
                          {QStringLiteral("fields"), QJsonObject{
                               {QStringLiteral("assetDate"), QJsonObject{{QStringLiteral("value"), 1689322830000.0}}},
                               {QStringLiteral("isFavorite"), QJsonObject{{QStringLiteral("value"), 1}}},
                               {QStringLiteral("adjustmentType"), QJsonObject{{QStringLiteral("value"), QStringLiteral("com.apple.photo")}}},
                               {QStringLiteral("resJPEGFullRes"), QJsonObject{{QStringLiteral("value"), QJsonObject{{QStringLiteral("downloadURL"), QStringLiteral("https://x/edited")}}}}}}}};
    QJsonObject masterJson{{QStringLiteral("recordName"), QStringLiteral("M")}, {QStringLiteral("recordType"), QStringLiteral("CPLMaster")},
                           {QStringLiteral("fields"), QJsonObject{
                                {QStringLiteral("filenameEnc"), QJsonObject{{QStringLiteral("value"), QString::fromLatin1(QByteArray("IMG_9.HEIC").toBase64())}, {QStringLiteral("type"), QStringLiteral("ENCRYPTED_BYTES")}}},
                                {QStringLiteral("itemType"), QJsonObject{{QStringLiteral("value"), QStringLiteral("public.heic")}}},
                                {QStringLiteral("resOriginalWidth"), QJsonObject{{QStringLiteral("value"), 4032}}},
                                {QStringLiteral("resOriginalHeight"), QJsonObject{{QStringLiteral("value"), 3024}}},
                                {QStringLiteral("resOriginalRes"), QJsonObject{{QStringLiteral("value"), QJsonObject{{QStringLiteral("downloadURL"), QStringLiteral("https://x/orig")}, {QStringLiteral("size"), 2000000}}}}}}}};
    const MediaItem item = ICloudPhotos::itemFromRecords(CloudRecord::fromJson(assetJson), CloudRecord::fromJson(masterJson), false);
    QCOMPARE(item.key, QStringLiteral("A"));
    QCOMPARE(item.masterName, QStringLiteral("M"));
    QCOMPARE(item.etag, QStringLiteral("t1"));
    QCOMPARE(item.fileName, QStringLiteral("IMG_9.HEIC"));
    QCOMPARE(item.created.toSecsSinceEpoch(), qint64(1689322830));
    QVERIFY(item.favorite);
    QVERIFY(!item.isVideo());
    QCOMPARE(item.width, 4032);
    QCOMPARE(item.size, qint64(2000000));
    QCOMPARE(item.originalUrl, QStringLiteral("https://x/orig"));
    QCOMPARE(item.renderUrl, QStringLiteral("https://x/edited")); // edited: the rendering is what the user sees
}

// Paging.
void TestICloudPhotos::fetchesAllPages()
{
    FakeCloud cloud;
    fill(cloud);
    HttpSession http;
    ICloudSession session;
    session.dsid = QStringLiteral("1");
    ICloudAuth auth(http, session);
    ICloudPhotos photos(http, auth, cloud.url());
    bool ready = false;
    QVERIFY(photos.checkIndexing(ready));
    QVERIFY(ready);
    QList<MediaItem> items;
    QVERIFY2(photos.fetchAll(false, items), qPrintable(photos.errorString()));
    QCOMPARE(items.size(), 2);
    QCOMPARE(items.at(0).fileName, QStringLiteral("IMG_0001.HEIC"));
    QVERIFY(items.at(1).isVideo());
    QVERIFY(items.at(1).favorite);
    QList<MediaItem> deleted;
    QVERIFY(photos.fetchAll(true, deleted));
    QCOMPARE(deleted.size(), 1);
    QVERIFY(deleted.first().deleted);
    // the startRank grows by the number of assets of each page
    QList<int> ranks;
    for (const FakeServer::Request &request : cloud.server.requests("POST")) {
        const QJsonObject query = QJsonDocument::fromJson(request.body).object().value(QStringLiteral("query")).toObject();
        if (query.value(QStringLiteral("recordType")).toString().contains(QLatin1String("WithoutHiddenOrDeleted")))
            ranks.append(int(query.value(QStringLiteral("filterBy")).toArray().first().toObject()
                                 .value(QStringLiteral("fieldValue")).toObject().value(QStringLiteral("value")).toDouble()));
    }
    QCOMPARE(ranks, QList<int>({0, 1, 2}));
    QVERIFY(cloud.server.requests().first().path.contains("dsid=1"));
}

// Delete with conflict.
void TestICloudPhotos::deletesWithConflictRetry()
{
    FakeCloud cloud;
    fill(cloud);
    HttpSession http;
    ICloudSession session;
    session.dsid = QStringLiteral("1");
    ICloudAuth auth(http, session);
    ICloudPhotos photos(http, auth, cloud.url());
    QList<MediaItem> items;
    QVERIFY(photos.fetchAll(false, items));
    MediaItem item = items.first();
    cloud.assets[0].tag = QStringLiteral("changed-on-iphone");
    QVERIFY2(photos.setDeleted(item, true), qPrintable(photos.errorString()));
    QVERIFY(cloud.assets.at(0).deleted);
    QCOMPARE(item.etag, cloud.assets.at(0).tag);
    int modifyCount = 0;
    for (const FakeServer::Request &request : cloud.server.requests("POST")) {
        if (!request.path.contains("/records/modify"))
            continue;
        ++modifyCount;
        const QJsonObject record = QJsonDocument::fromJson(request.body).object().value(QStringLiteral("operations"))
                                       .toArray().first().toObject().value(QStringLiteral("record")).toObject();
        QCOMPARE(record.value(QStringLiteral("recordType")).toString(), QStringLiteral("CPLAsset"));
        QCOMPARE(record.value(QStringLiteral("fields")).toObject().value(QStringLiteral("isDeleted")).toObject()
                     .value(QStringLiteral("value")).toInt(), 1);
    }
    QCOMPARE(modifyCount, 2); // conflict, then success with the new tag
    QVERIFY(photos.setDeleted(item, false));
    QVERIFY(!cloud.assets.at(0).deleted);
}

// Favorite.
void TestICloudPhotos::setsFavorite()
{
    FakeCloud cloud;
    fill(cloud);
    HttpSession http;
    ICloudSession session;
    ICloudAuth auth(http, session);
    ICloudPhotos photos(http, auth, cloud.url());
    QList<MediaItem> items;
    QVERIFY(photos.fetchAll(false, items));
    QVERIFY(photos.setFavorite(items[0], true));
    QVERIFY(cloud.assets.at(0).favorite);
    QVERIFY(!cloud.assets.at(0).deleted);
}

// Downloads.
void TestICloudPhotos::downloadsAndRenewsUrls()
{
    FakeCloud cloud;
    fill(cloud);
    HttpSession http;
    ICloudSession session;
    ICloudAuth auth(http, session);
    ICloudPhotos photos(http, auth, cloud.url());
    QList<MediaItem> items;
    QVERIFY(photos.fetchAll(false, items));
    QTemporaryDir dir;
    MediaItem item = items.first();
    QVERIFY(photos.download(item, item.originalUrl, dir.filePath(QStringLiteral("a"))));
    QFile file(dir.filePath(QStringLiteral("a")));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("HEICDATA"));
    QVERIFY(cloud.server.requests().last().path.endsWith("/IMG_0001.HEIC"));
    // an expired URL (404) is renewed with a lookup
    item.originalUrl = cloud.url() + QStringLiteral("/expired/${f}");
    QVERIFY2(photos.download(item, item.originalUrl, dir.filePath(QStringLiteral("b"))), qPrintable(photos.errorString()));
    QVERIFY(item.originalUrl.contains(QLatin1String("/download/A1/")));
}

QTEST_GUILESS_MAIN(TestICloudPhotos)
#include "tst_icloudphotos.moc"
