#include "model/account.h"
#include "model/duplicates.h"
#include "model/duplicatescan.h"
#include "model/mediaitem.h"
#include "storage/librarystore.h"
#include <QHash>
#include <QImage>
#include <QTest>
#include <QTimeZone>
#include <QtMath>

// Tests of the small data types: accounts with folders, media items and view filters.
class TestModel : public QObject
{
    Q_OBJECT
private slots:
    // Remote paths are normalised.
    void normalizesPaths_data();
    void normalizesPaths();
    // Whether a path lies in a folder; the deepest configured folder wins.
    void findsFolders();
    // Photo and video file names.
    void recognizesMediaFiles();
    // Filters survive their text form.
    void filterRoundTrip();
    // The cache key changes with the version of the file.
    void cacheKeyFollowsVersion();
    // Duplicates: neighbours in time with the same size, the same name (also HEIC/JPEG and " (1)")
    // or the same video length; bursts and other photos of the same second are no duplicates.
    void findsDuplicates();
    // The copy kept when merging: most pixels, then Nextcloud, then the largest file, then without " (1)".
    void keepsBestCopy();
    // Step 2: photos are only duplicates if their pictures are the same; "Bild (1)" and "Bild (2)"
    // with the same (wrong) date are not; photos without a fingerprint yet are reported.
    void verifiesDuplicatesByPicture();
    // "Search for More Duplicates": windows of 50 moving on by 10 up to the end; only windows with
    // a medium not examined yet are examined (around a new medium: its 50 neighbours on each side).
    void walksWindows();
    // Only media of the same kind (videos of about the same length) are worth loading and comparing.
    void choosesPairsWorthComparing();
    // Pairs found by the search join the groups of the neighbour check; the best copy stays first.
    void combinesGroupsAndPairs();
    // Video fingerprints survive their byte form; damaged bytes give none.
    void storesVideoFingerprints();
    // The loose check of previews lets through the same picture in another size, a picture
    // turned by 90 degrees and missing fingerprints, but not a different picture.
    void filtersCandidatesByPreview();
    // Metadata tell photos apart only by what a copy keeps, and only when both are known.
    void tellsPhotosApartByMetadata();
    // A medium stays examined while file and date stay; a new date (other neighbours) or a new
    // version counts as new; marks of earlier versions of Pear Photos (cache key only) still count.
    void marksExaminedMedia();
};

// Path table.
void TestModel::normalizesPaths_data()
{
    QTest::addColumn<QString>("input");
    QTest::addColumn<QString>("expected");
    QTest::newRow("plain") << "Photos" << "/Photos";
    QTest::newRow("trailing") << "/Photos/" << "/Photos";
    QTest::newRow("double") << "//Photos//2024/" << "/Photos/2024";
    QTest::newRow("root") << "/" << "/";
    QTest::newRow("empty") << "" << "/";
    QTest::newRow("backslash") << "Photos\\2024" << "/Photos/2024";
}

// Paths.
void TestModel::normalizesPaths()
{
    QFETCH(QString, input);
    QFETCH(QString, expected);
    QCOMPARE(Account::normalizePath(input), expected);
}

// Folders.
void TestModel::findsFolders()
{
    QVERIFY(Account::isInside(QStringLiteral("/Photos/a.jpg"), QStringLiteral("/Photos")));
    QVERIFY(Account::isInside(QStringLiteral("/Photos"), QStringLiteral("/Photos/")));
    QVERIFY(!Account::isInside(QStringLiteral("/Photos2/a.jpg"), QStringLiteral("/Photos")));
    QVERIFY(Account::isInside(QStringLiteral("/anything"), QStringLiteral("/")));
    Account account;
    account.folders = {PhotoFolder{QStringLiteral("/Photos")},
                       PhotoFolder{QStringLiteral("/Photos/Family")}};
    QCOMPARE(account.folderFor(QStringLiteral("/Photos/Family/x.jpg")).remotePath, QStringLiteral("/Photos/Family"));
    QCOMPARE(account.folderFor(QStringLiteral("/Photos/2024/x.jpg")).remotePath, QStringLiteral("/Photos"));
    QVERIFY(account.folderFor(QStringLiteral("/Documents/x.jpg")).remotePath.isEmpty());
    QCOMPARE((PhotoFolder{QStringLiteral("/Photos/Family")}).displayName(), QStringLiteral("Family"));
    QCOMPARE((PhotoFolder{QStringLiteral("/")}).displayName(), QStringLiteral("/"));
    QCOMPARE(Account::typeFromString(Account::typeToString(Account::Type::ICloud)), Account::Type::ICloud);
    QCOMPARE(Account::typeFromString(QStringLiteral("unknown")), Account::Type::Nextcloud);
    QCOMPARE(Account::typeFromString(Account::typeToString(Account::Type::LocalFolder)), Account::Type::LocalFolder);
    Account local;
    local.type = Account::Type::LocalFolder;
    local.folders = {PhotoFolder{QStringLiteral("/home/peter/Nextcloud/")}};
    QVERIFY(local.isLocal());
    QVERIFY(!local.isOnlineNextcloud());
    QVERIFY(!local.isICloud());
    QCOMPARE(local.localRoot(), QStringLiteral("/home/peter/Nextcloud"));
    QVERIFY(account.localRoot().isEmpty()); // an online account has no local folder
}

// Media files.
void TestModel::recognizesMediaFiles()
{
    QVERIFY(MediaItem::isPhotoFileName(QStringLiteral("IMG_1.HEIC")));
    QVERIFY(MediaItem::isPhotoFileName(QStringLiteral("a.jpeg")));
    QVERIFY(MediaItem::isVideoFileName(QStringLiteral("clip.MOV")));
    QVERIFY(MediaItem::isVideoFileName(QStringLiteral("clip.mp4")));
    QVERIFY(!MediaItem::isMediaFileName(QStringLiteral("notes.txt")));
    QVERIFY(!MediaItem::isMediaFileName(QStringLiteral("README")));
}

// Filters.
void TestModel::filterRoundTrip()
{
    MediaFilter folder;
    folder.scope = MediaFilter::Scope::Folder;
    folder.accountId = QStringLiteral("acc");
    folder.folder = QStringLiteral("/Photos/With:Colon");
    QVERIFY(MediaFilter::fromString(folder.toString()) == folder);
    MediaFilter account;
    account.scope = MediaFilter::Scope::Account;
    account.accountId = QStringLiteral("x");
    QVERIFY(MediaFilter::fromString(account.toString()) == account);
    for (MediaFilter::Scope scope : {MediaFilter::Scope::Library, MediaFilter::Scope::Favorites,
                                     MediaFilter::Scope::Videos, MediaFilter::Scope::RecentlyDeleted,
                                     MediaFilter::Scope::Duplicates}) {
        MediaFilter filter;
        filter.scope = scope;
        QVERIFY(MediaFilter::fromString(filter.toString()) == filter);
    }
    QVERIFY(MediaFilter::fromString(QStringLiteral("garbage")) == MediaFilter());
}

// Cache key.
void TestModel::cacheKeyFollowsVersion()
{
    MediaItem item;
    item.accountId = QStringLiteral("a");
    item.key = QStringLiteral("/p.jpg");
    item.etag = QStringLiteral("1");
    const QString before = item.cacheKey();
    item.etag = QStringLiteral("2");
    QVERIFY(item.cacheKey() != before);
}

// A photo for the duplicate tests.
static MediaItem shot(qint64 id, const QString &account, const QString &name, qint64 secs, qint64 size)
{
    MediaItem item;
    item.id = id;
    item.accountId = account;
    item.fileName = name;
    item.created = QDateTime::fromSecsSinceEpoch(1689322830 + secs, QTimeZone::utc());
    item.size = size;
    return item;
}

// Duplicates.
void TestModel::findsDuplicates()
{
    QCOMPARE(Duplicates::baseName(QStringLiteral("IMG_0001 (2).JPG")), QStringLiteral("img_0001 (2)"));
    QCOMPARE(Duplicates::baseName(QStringLiteral("IMG_0001.HEIC")), QStringLiteral("img_0001"));
    const QList<MediaItem> items = {
        shot(1, QStringLiteral("i1"), QStringLiteral("IMG_0001.HEIC"), 0, 2000000),     // iCloud original
        shot(2, QStringLiteral("n1"), QStringLiteral("IMG_0001.JPG"), 1, 3100000),      // its JPEG in Nextcloud
        shot(3, QStringLiteral("n1"), QStringLiteral("IMG_0002.JPG"), 1, 2900000),      // burst: other photo
        shot(4, QStringLiteral("n1"), QStringLiteral("20230714_102031.jpg"), 1, 2900000), // same bytes, other name
        shot(5, QStringLiteral("n1"), QStringLiteral("IMG_0001 (1).JPG"), 60, 3100000), // same name, a minute later
        shot(6, QStringLiteral("n1"), QStringLiteral("IMG_0009.JPG"), 120, 1000),
        shot(7, QStringLiteral("n1"), QStringLiteral("IMG_0009 (1).JPG"), 120, 1000),
        shot(8, QStringLiteral("n1"), QStringLiteral("IMG_0009 (2).JPG"), 122, 1000),
    };
    const QList<QList<MediaItem>> groups = Duplicates::groups(items);
    QCOMPARE(groups.size(), 3);
    QSet<qint64> first;
    for (const MediaItem &item : groups.at(0))
        first.insert(item.id);
    QCOMPARE(first, QSet<qint64>({1, 2}));
    QCOMPARE(groups.at(1).size(), 2); // 3 and 4
    QCOMPARE(groups.at(2).size(), 3); // 6, 7 and 8
    QCOMPARE(Duplicates::items(items).size(), 7); // all but 5
    // photo and video are never the same; videos of the same length are
    MediaItem video = shot(9, QStringLiteral("n1"), QStringLiteral("VID_1.mp4"), 0, 5);
    video.kind = MediaItem::Kind::Video;
    video.duration = 12.3;
    QVERIFY(!Duplicates::same(items.at(0), video));
    MediaItem copy = shot(10, QStringLiteral("n1"), QStringLiteral("clip.mp4"), 1, 6);
    copy.kind = MediaItem::Kind::Video;
    copy.duration = 12.4;
    QVERIFY(Duplicates::same(video, copy));
    QVERIFY(Duplicates::groups({}).isEmpty());
}

// Best copy.
void TestModel::keepsBestCopy()
{
    const QSet<QString> icloud = {QStringLiteral("i1")};
    MediaItem original = shot(1, QStringLiteral("i1"), QStringLiteral("IMG_0001.HEIC"), 0, 2000000);
    MediaItem copy = shot(2, QStringLiteral("n1"), QStringLiteral("IMG_0001.JPG"), 0, 3100000);
    QCOMPARE(Duplicates::groups({original, copy}, icloud).first().first().id, qint64(2)); // keep Nextcloud
    original.width = 4032;
    original.height = 3024;
    copy.width = 1920;
    copy.height = 1440;
    QCOMPARE(Duplicates::groups({original, copy}, icloud).first().first().id, qint64(1)); // more pixels win
    const MediaItem numbered = shot(3, QStringLiteral("n1"), QStringLiteral("IMG_0009 (1).JPG"), 0, 1000);
    const MediaItem plain = shot(4, QStringLiteral("n1"), QStringLiteral("IMG_0009.JPG"), 0, 1000);
    QCOMPARE(Duplicates::groups({numbered, plain}, icloud).first().first().id, qint64(4));
}

// Fingerprints by item id, for the test.
class TestFingerprints : public Duplicates::FingerprintLookup
{
public:
    QHash<qint64, ImageFingerprint> prints;

    // The fingerprint of an item.
    State find(const MediaItem &item, ImageFingerprint &fingerprint) const override
    {
        if (!prints.contains(item.id))
            return State::Missing;
        fingerprint = prints.value(item.id);
        return fingerprint.valid ? State::Valid : State::Invalid;
    }
};

// A picture: a smooth pattern that depends on variant (and not on the resolution).
static QImage picture(int variant, int width = 400, int height = 300)
{
    QImage image(width, height, QImage::Format_RGB32);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const double u = double(x) / width;
            const double v = double(y) / height;
            const double wave = qSin(u * (5 + 3 * variant)) * 60 + qCos(v * (4 + 2 * variant) + u * 3 * variant) * 60;
            const int value = qBound(0, int(127 + wave), 255);
            image.setPixel(x, y, qRgb(value, 128, 255 - value));
        }
    }
    return image;
}

// Step 2.
void TestModel::verifiesDuplicatesByPicture()
{
    const QList<MediaItem> items = {
        shot(1, QStringLiteral("n1"), QStringLiteral("Bild.jpg"), 0, 2000),      // same name, other pictures,
        shot(2, QStringLiteral("n1"), QStringLiteral("Bild.JPG"), 0, 3000),      // copied at the same time
        shot(3, QStringLiteral("n1"), QStringLiteral("Bild (1).jpg"), 0, 4000),  // not even a candidate
        shot(4, QStringLiteral("i1"), QStringLiteral("IMG_0001.HEIC"), 9, 2000000),
        shot(5, QStringLiteral("n1"), QStringLiteral("IMG_0001.JPG"), 10, 900000), // smaller copy of 4
        shot(6, QStringLiteral("n1"), QStringLiteral("IMG_0002.JPG"), 30, 5000),
        shot(7, QStringLiteral("n1"), QStringLiteral("IMG_0002 (1).JPG"), 30, 5000), // no fingerprint yet
    };
    TestFingerprints lookup;
    lookup.prints.insert(1, Similarity::fingerprint(picture(0)));
    lookup.prints.insert(2, Similarity::fingerprint(picture(1)));
    lookup.prints.insert(3, Similarity::fingerprint(picture(2)));
    lookup.prints.insert(4, Similarity::fingerprint(picture(2, 4032, 3024)));
    lookup.prints.insert(5, Similarity::fingerprint(picture(2, 1024, 768)));
    lookup.prints.insert(6, Similarity::fingerprint(picture(0)));
    QCOMPARE(Duplicates::groups(items).size(), 3); // candidates: 1+2, 4+5, 6+7
    QList<MediaItem> missing;
    const QList<QList<MediaItem>> groups =
        Duplicates::verifiedGroups(items, {QStringLiteral("i1")}, lookup, &missing);
    QCOMPARE(groups.size(), 1);
    QCOMPARE(groups.first().size(), 2);
    QCOMPARE(groups.first().first().id, qint64(5)); // sizes in pixels unknown: the Nextcloud copy is kept
    QCOMPARE(missing.size(), 1);
    QCOMPARE(missing.first().id, qint64(7));
    lookup.prints.insert(7, Similarity::fingerprint(picture(0, 200, 150)));
    QCOMPARE(Duplicates::verifiedItems(items, lookup).size(), 4); // now also 6 and 7
}

// Windows of the search for more duplicates.
void TestModel::walksWindows()
{
    QVERIFY(DuplicateScan::windowStarts(0).isEmpty());
    QVERIFY(DuplicateScan::windowStarts(1).isEmpty());
    QCOMPARE(DuplicateScan::windowStarts(2), QList<int>({0}));
    QCOMPARE(DuplicateScan::windowStarts(50), QList<int>({0}));
    QCOMPARE(DuplicateScan::windowStarts(51), QList<int>({0, 10}));     // 1-50, 11-51
    QCOMPARE(DuplicateScan::windowStarts(75), QList<int>({0, 10, 20, 30})); // ... 31-75
    QCOMPARE(DuplicateScan::windowEnd(30, 75), 75);
    QCOMPARE(DuplicateScan::windowEnd(10, 75), 60);
    // nothing examined: every window; everything examined: none
    QList<bool> examined(120, false);
    QCOMPARE(DuplicateScan::pendingWindows(examined), DuplicateScan::windowStarts(120));
    examined.fill(true);
    QVERIFY(DuplicateScan::pendingWindows(examined).isEmpty());
    // a new medium at index 75: only the windows holding it (media 31-100, i.e. its neighbours)
    examined[75] = false;
    QCOMPARE(DuplicateScan::pendingWindows(examined), QList<int>({30, 40, 50, 60, 70}));
    // a new oldest medium: only the first window
    examined.fill(true);
    examined[0] = false;
    QCOMPARE(DuplicateScan::pendingWindows(examined), QList<int>({0}));
}

// Pairs worth comparing.
void TestModel::choosesPairsWorthComparing()
{
    MediaItem photo = shot(1, QStringLiteral("n1"), QStringLiteral("a.jpg"), 0, 1000);
    MediaItem other = shot(2, QStringLiteral("n1"), QStringLiteral("b.jpg"), 9999, 5000);
    MediaItem video = shot(3, QStringLiteral("n1"), QStringLiteral("c.mp4"), 0, 1000);
    video.kind = MediaItem::Kind::Video;
    video.duration = 10;
    MediaItem sameLength = video;
    sameLength.id = 4;
    sameLength.duration = 10.6;
    MediaItem longer = video;
    longer.id = 5;
    longer.duration = 30;
    MediaItem unknown = video;
    unknown.id = 6;
    unknown.duration = 0;
    QVERIFY(DuplicateScan::worthComparing(photo, other));       // any two photos
    QVERIFY(!DuplicateScan::worthComparing(photo, photo));      // not with itself
    QVERIFY(!DuplicateScan::worthComparing(photo, video));      // photo and video never
    QVERIFY(DuplicateScan::worthComparing(video, sameLength));
    QVERIFY(!DuplicateScan::worthComparing(video, longer));     // other length: not loaded at all
    QVERIFY(DuplicateScan::worthComparing(video, unknown));     // length not known yet
}

// Groups and pairs together.
void TestModel::combinesGroupsAndPairs()
{
    const MediaItem a = shot(1, QStringLiteral("n1"), QStringLiteral("a.jpg"), 100, 1000);
    const MediaItem b = shot(2, QStringLiteral("n1"), QStringLiteral("b.jpg"), 101, 3000);
    const MediaItem c = shot(3, QStringLiteral("n1"), QStringLiteral("c.jpg"), 90000, 2000);
    const MediaItem d = shot(4, QStringLiteral("n1"), QStringLiteral("d.jpg"), 10, 500);
    const MediaItem e = shot(5, QStringLiteral("n1"), QStringLiteral("e.jpg"), 50000, 800);
    const QList<QList<MediaItem>> groups =
        Duplicates::combined({{b, a}}, {{c, a}, {d, e}}, QSet<QString>());
    QCOMPARE(groups.size(), 2);
    QCOMPARE(groups.at(0).size(), 2); // d+e first: d is the oldest item of all
    QCOMPARE(groups.at(0).first().id, qint64(5)); // the larger file
    QCOMPARE(groups.at(1).size(), 3); // a, b and c are one photo
    QCOMPARE(groups.at(1).first().id, qint64(2));
    QVERIFY(Duplicates::combined({}, {}, QSet<QString>()).isEmpty());
}

// Video fingerprints as bytes.
void TestModel::storesVideoFingerprints()
{
    VideoFingerprint video;
    video.duration = 12.5;
    video.frames = {Similarity::fingerprint(picture(0)), Similarity::fingerprint(picture(1)),
                    Similarity::fingerprint(picture(2))};
    const VideoFingerprint back = Similarity::videoFromBytes(Similarity::toBytes(video));
    QCOMPARE(back.duration, 12.5);
    QCOMPARE(back.frames.size(), 3);
    QVERIFY(Similarity::sameVideo(video, back));
    QVERIFY(Similarity::videoFromBytes(QByteArray("broken")).frames.isEmpty());
    QVERIFY(Similarity::videoFromBytes(Similarity::toBytes(video).left(40)).frames.isEmpty());
}

// Candidates by preview.
void TestModel::filtersCandidatesByPreview()
{
    const ImageFingerprint original = Similarity::fingerprint(picture(0));
    const ImageFingerprint smaller = Similarity::fingerprint(picture(0).scaled(120, 90));
    const ImageFingerprint other = Similarity::fingerprint(picture(1));
    const ImageFingerprint turned = Similarity::fingerprint(picture(0).transformed(QTransform().rotate(90)));
    QVERIFY(Similarity::mightBeSame(original, smaller));
    QVERIFY(!Similarity::mightBeSame(original, other));
    QVERIFY(Similarity::mightBeSame(original, turned));
    QVERIFY(Similarity::mightBeSame(original, ImageFingerprint()));
    QVERIFY(Similarity::mightBeSame(ImageFingerprint(), other));
}

// Metadata.
void TestModel::tellsPhotosApartByMetadata()
{
    PhotoMeta a;
    a.taken = 1689322830;
    a.width = 4032;
    a.height = 3024;
    a.camera = QStringLiteral("Apple");
    PhotoMeta copy = a; // smaller, turned, same time
    copy.width = 1200;
    copy.height = 1600;
    QVERIFY(!DuplicateScan::differentByMetadata(a, copy));
    PhotoMeta shifted = a; // read with another time zone
    shifted.taken += 2 * 3600 + 1;
    QVERIFY(!DuplicateScan::differentByMetadata(a, shifted));
    PhotoMeta later = a; // the next photo, a minute later
    later.taken += 60;
    QVERIFY(DuplicateScan::differentByMetadata(a, later));
    PhotoMeta other = a; // another camera
    other.camera = QStringLiteral("Fairphone");
    QVERIFY(DuplicateScan::differentByMetadata(a, other));
    PhotoMeta panorama = a; // other proportions
    panorama.width = 8000;
    panorama.height = 2000;
    QVERIFY(DuplicateScan::differentByMetadata(a, panorama));
    PhotoMeta stripped; // sent by a messenger: no EXIF data, size unknown
    QVERIFY(!DuplicateScan::differentByMetadata(a, stripped));
    stripped.width = 1600; // only the size known: same proportions
    stripped.height = 1200;
    QVERIFY(!DuplicateScan::differentByMetadata(a, stripped));
}

// Examined marks.
void TestModel::marksExaminedMedia()
{
    MediaItem item = shot(1, QStringLiteral("n1"), QStringLiteral("a.jpg"), 100, 1000);
    QSet<QString> marks = {DuplicateScan::examinedMark(item)};
    QVERIFY(DuplicateScan::isExamined(marks, item));
    MediaItem redated = item;
    redated.created = redated.created.addSecs(3600 * 24 * 300);
    QVERIFY(!DuplicateScan::isExamined(marks, redated));
    MediaItem changed = item;
    changed.etag = QStringLiteral("other");
    QVERIFY(!DuplicateScan::isExamined(marks, changed));
    QVERIFY(DuplicateScan::isExamined({item.cacheKey()}, redated)); // mark of an earlier version
}

QTEST_GUILESS_MAIN(TestModel)
#include "tst_model.moc"
