#include "transfer/transferplan.h"
#include <QTimeZone>
#include <QTest>

// Tests of the rules where and under which name files end up in Nextcloud.
class TestTransferPlan : public QObject
{
    Q_OBJECT
private slots:
    // HEIC becomes JPEG, videos MP4, everything else stays.
    void choosesConversion();
    // The new extension keeps the case of the old one.
    void convertsNames_data();
    void convertsNames();
    // Year/month folder in the local time zone (tests run in Europe/Berlin).
    void datesFolders();
    // Taken names get " (1)", " (2)", ... case-insensitively.
    void makesNamesUnique();
    // Unsafe characters are replaced.
    void makesNamesSafe();
    // Favorites are the files in root/Favorites (any capitals, also in sub-folders of it); media from
    // iCloud go to root/Apple/YYYY/MM.
    void findsFavoritesFolder();
    // After a date change, files in YYYY/MM and Apple/YYYY/MM belong in the new year and month.
    void findsFolderForNewDate();
};

// Conversion.
void TestTransferPlan::choosesConversion()
{
    using C = TransferPlan::Conversion;
    QCOMPARE(TransferPlan::conversionFor(QStringLiteral("IMG_1.HEIC")), C::HeicToJpeg);
    QCOMPARE(TransferPlan::conversionFor(QStringLiteral("x.heif")), C::HeicToJpeg);
    QCOMPARE(TransferPlan::conversionFor(QStringLiteral("noext"), QStringLiteral("public.heic")), C::HeicToJpeg);
    QCOMPARE(TransferPlan::conversionFor(QStringLiteral("clip.MOV")), C::VideoToMp4);
    QCOMPARE(TransferPlan::conversionFor(QStringLiteral("x"), QStringLiteral("com.apple.quicktime-movie")), C::VideoToMp4);
    QCOMPARE(TransferPlan::conversionFor(QStringLiteral("a.mp4")), C::VideoToMp4); // checked again with ffprobe
    QCOMPARE(TransferPlan::conversionFor(QStringLiteral("a.JPG")), C::None);
    QCOMPARE(TransferPlan::conversionFor(QStringLiteral("shot.png"), QStringLiteral("public.png")), C::None);
}

// Name table.
void TestTransferPlan::convertsNames_data()
{
    QTest::addColumn<QString>("input");
    QTest::addColumn<int>("conversion");
    QTest::addColumn<QString>("expected");
    QTest::newRow("heic upper") << "IMG_0001.HEIC" << int(TransferPlan::Conversion::HeicToJpeg) << "IMG_0001.JPG";
    QTest::newRow("heic lower") << "photo.heic" << int(TransferPlan::Conversion::HeicToJpeg) << "photo.jpg";
    QTest::newRow("mov") << "IMG_0002.MOV" << int(TransferPlan::Conversion::VideoToMp4) << "IMG_0002.MP4";
    QTest::newRow("dots") << "my.trip.mov" << int(TransferPlan::Conversion::VideoToMp4) << "my.trip.mp4";
    QTest::newRow("none") << "a.png" << int(TransferPlan::Conversion::None) << "a.png";
    QTest::newRow("noext") << "IMG" << int(TransferPlan::Conversion::HeicToJpeg) << "IMG.JPG";
}

// Names.
void TestTransferPlan::convertsNames()
{
    QFETCH(QString, input);
    QFETCH(int, conversion);
    QFETCH(QString, expected);
    QCOMPARE(TransferPlan::convertedName(input, TransferPlan::Conversion(conversion)), expected);
}

// Dated folders.
void TestTransferPlan::datesFolders()
{
    // 31 Dec 2023 23:30 UTC is already 1 Jan 2024 in Berlin
    const QDateTime newYear(QDate(2023, 12, 31), QTime(23, 30), QTimeZone::utc());
    QCOMPARE(TransferPlan::datedFolder(QStringLiteral("/Photos"), newYear), QStringLiteral("/Photos/2024/01"));
    const QDateTime summer(QDate(2023, 7, 14), QTime(8, 20), QTimeZone::utc());
    QCOMPARE(TransferPlan::datedFolder(QStringLiteral("/Photos/"), summer), QStringLiteral("/Photos/2023/07"));
    QCOMPARE(TransferPlan::datedFolder(QStringLiteral("/"), summer), QStringLiteral("/2023/07"));
    QCOMPARE(TransferPlan::joinPath(QStringLiteral("/Photos/2023/07"), QStringLiteral("a.jpg")),
             QStringLiteral("/Photos/2023/07/a.jpg"));
}

// Unique names.
void TestTransferPlan::makesNamesUnique()
{
    QCOMPARE(TransferPlan::uniqueName(QStringLiteral("a.jpg"), {}), QStringLiteral("a.jpg"));
    QCOMPARE(TransferPlan::uniqueName(QStringLiteral("A.JPG"), {QStringLiteral("a.jpg")}), QStringLiteral("A (1).JPG"));
    QCOMPARE(TransferPlan::uniqueName(QStringLiteral("a.jpg"), {QStringLiteral("a.jpg"), QStringLiteral("a (1).jpg")}),
             QStringLiteral("a (2).jpg"));
    QCOMPARE(TransferPlan::uniqueName(QStringLiteral("README"), {QStringLiteral("readme")}), QStringLiteral("README (1)"));
}

// Safe names.
void TestTransferPlan::makesNamesSafe()
{
    QCOMPARE(TransferPlan::safeFileName(QStringLiteral("a/b\\c.jpg")), QStringLiteral("a_b_c.jpg"));
    QCOMPARE(TransferPlan::safeFileName(QStringLiteral("..")), QStringLiteral("photo"));
    QCOMPARE(TransferPlan::safeFileName(QStringLiteral(" x.jpg ")), QStringLiteral("x.jpg"));
}

// Folder for a new date.
void TestTransferPlan::findsFolderForNewDate()
{
    const QDateTime when = QDateTime(QDate(2005, 1, 15), QTime(12, 0), QTimeZone::utc());
    const QString root = QStringLiteral("/Photos");
    QCOMPARE(TransferPlan::redatedFolder(root, QStringLiteral("/Photos/Apple/2023/07/a.jpg"), when),
             QStringLiteral("/Photos/Apple/2005/01"));
    QCOMPARE(TransferPlan::redatedFolder(root, QStringLiteral("/Photos/apple/2023/07/a.jpg"), when),
             QStringLiteral("/Photos/apple/2005/01")); // the existing spelling
    QCOMPARE(TransferPlan::redatedFolder(root, QStringLiteral("/Photos/2023/07/a.jpg"), when),
             QStringLiteral("/Photos/2005/01"));
    QCOMPARE(TransferPlan::redatedFolder(QStringLiteral("/home/p/Nextcloud/Fotos"),
                                         QStringLiteral("/home/p/Nextcloud/Fotos/2023/07/a.jpg"), when),
             QStringLiteral("/home/p/Nextcloud/Fotos/2005/01"));
    QVERIFY(TransferPlan::redatedFolder(root, QStringLiteral("/Photos/2005/01/a.jpg"), when).isEmpty()); // right
    QVERIFY(TransferPlan::redatedFolder(root, QStringLiteral("/Photos/Favorites/a.jpg"), when).isEmpty());
    QVERIFY(TransferPlan::redatedFolder(root, QStringLiteral("/Photos/Camera/a.jpg"), when).isEmpty());
    QVERIFY(TransferPlan::redatedFolder(root, QStringLiteral("/Photos/Trips/2023/07/a.jpg"), when).isEmpty());
    QVERIFY(TransferPlan::redatedFolder(root, QStringLiteral("/Photos/a.jpg"), when).isEmpty());
    QVERIFY(TransferPlan::redatedFolder(root, QStringLiteral("/Photos/2023/13/a.jpg"), when).isEmpty());
    QVERIFY(TransferPlan::redatedFolder(root, QStringLiteral("/Other/2023/07/a.jpg"), when).isEmpty());
}

// Favorites folder.
void TestTransferPlan::findsFavoritesFolder()
{
    const QDateTime july = QDateTime(QDate(2023, 7, 14), QTime(12, 0), QTimeZone::utc());
    QCOMPARE(TransferPlan::targetFolder(QStringLiteral("/Photos"), july, true, false), QStringLiteral("/Photos/Favorites"));
    QCOMPARE(TransferPlan::targetFolder(QStringLiteral("/Photos"), july, true, true), QStringLiteral("/Photos/Favorites"));
    QCOMPARE(TransferPlan::targetFolder(QStringLiteral("/Photos"), july, false, true),
             QStringLiteral("/Photos/Apple/2023/07"));
    QCOMPARE(TransferPlan::targetFolder(QStringLiteral("/Photos"), july, false, false), QStringLiteral("/Photos/2023/07"));
    QVERIFY(TransferPlan::isInFavoritesFolder(QStringLiteral("/Photos/favorites/a.jpg"), QStringLiteral("/Photos")));
    QVERIFY(TransferPlan::isInFavoritesFolder(QStringLiteral("/Photos/Favorites/a.jpg"), QStringLiteral("/Photos/")));
    QVERIFY(TransferPlan::isInFavoritesFolder(QStringLiteral("/Photos/favorites/Trip/a.jpg"), QStringLiteral("/Photos")));
    QVERIFY(TransferPlan::isInFavoritesFolder(QStringLiteral("/favorites/a.jpg"), QStringLiteral("/")));
    QVERIFY(!TransferPlan::isInFavoritesFolder(QStringLiteral("/Photos/2023/favorites/a.jpg"), QStringLiteral("/Photos")));
    QVERIFY(!TransferPlan::isInFavoritesFolder(QStringLiteral("/Photos/favorites"), QStringLiteral("/Photos")));
    QVERIFY(!TransferPlan::isInFavoritesFolder(QStringLiteral("/Photosfavorites/a.jpg"), QStringLiteral("/Photos")));
    QVERIFY(!TransferPlan::isInFavoritesFolder(QStringLiteral("/Other/favorites/a.jpg"), QStringLiteral("/Photos")));
}

QTEST_GUILESS_MAIN(TestTransferPlan)
#include "tst_transferplan.moc"
