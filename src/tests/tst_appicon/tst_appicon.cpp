#include <QColor>
#include <QFile>
#include <QImage>
#include <QTest>

#ifndef PROJECT_ROOT
#error "PROJECT_ROOT must be defined by the .pro file"
#endif

// Tests of the application icon and the files that tell the desktop and
// Discover about Pear Photos.
class TestAppIcon : public QObject
{
    Q_OBJECT
private slots:
    // Every size exists, is square and has the expected size.
    void allSizesExist_data();
    void allSizesExist();
    // The chosen design (variant C): green band with a white pear, a colourful blossom on white.
    void showsBandPearAndBlossom();
    // The desktop entry uses an absolute icon path that the package installs; one window only.
    void desktopEntryIsComplete();
    // The AppStream MetaInfo names the desktop file, the license and the author.
    void metaInfoIsComplete();
    // The packaging script puts the .deb into build/ and installs the MetaInfo for Discover.
    void packagingScriptIsComplete();
};

// Size table.
void TestAppIcon::allSizesExist_data()
{
    QTest::addColumn<int>("size");
    for (int size : {16, 22, 24, 32, 48, 64, 128, 256, 512})
        QTest::newRow(qPrintable(QString::number(size))) << size;
}

// Sizes.
void TestAppIcon::allSizesExist()
{
    QFETCH(int, size);
    const QImage image(QStringLiteral(PROJECT_ROOT "/resources/icons/pearphotos-%1.png").arg(size));
    QVERIFY(!image.isNull());
    QCOMPARE(image.width(), size);
    QCOMPARE(image.height(), size);
    QVERIFY(QFile::exists(QStringLiteral(PROJECT_ROOT "/resources/icons/pearphotos.svg")));
}

// Design.
void TestAppIcon::showsBandPearAndBlossom()
{
    const QImage image(QStringLiteral(PROJECT_ROOT "/resources/icons/pearphotos-512.png"));
    QCOMPARE(image.pixelColor(60, 120).name(), QStringLiteral("#4cb944")); // the band in pear green
    QVERIFY(image.pixelColor(256, 100).lightness() > 240);                 // the white pear in the band
    QCOMPARE(image.pixelColor(60, 450).name(), QStringLiteral("#ffffff")); // white background
    const QColor top = image.pixelColor(256, 240);                         // the orange petal on top
    QVERIFY(top.red() > 200 && top.blue() < 120);
    const QColor left = image.pixelColor(200, 400);                        // a violet petal
    QVERIFY(left.blue() > left.green());
    QVERIFY(image.pixelColor(256, 320).lightness() > 240);                 // the white centre of the blossom
}

// Desktop entry.
void TestAppIcon::desktopEntryIsComplete()
{
    QFile desktop(QStringLiteral(PROJECT_ROOT "/packaging/de.hda.pearphotos.desktop"));
    QVERIFY(desktop.open(QIODevice::ReadOnly));
    const QString text = QString::fromUtf8(desktop.readAll());
    QVERIFY(text.contains(QStringLiteral("\nIcon=/usr/share/icons/hicolor/256x256/apps/pearphotos.png\n")));
    QVERIFY(text.contains(QStringLiteral("\nExec=/usr/bin/pearphotos")));
    QVERIFY(text.contains(QStringLiteral("\nName=Pear Photos\n")));
    QVERIFY(text.contains(QStringLiteral("\nSingleMainWindow=true")));
    QVERIFY(text.contains(QStringLiteral("Graphics")));
}

// MetaInfo.
void TestAppIcon::metaInfoIsComplete()
{
    QFile file(QStringLiteral(PROJECT_ROOT "/packaging/de.hda.pearphotos.metainfo.xml"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QString text = QString::fromUtf8(file.readAll());
    QVERIFY(text.contains(QStringLiteral("<id>de.hda.pearphotos</id>")));
    QVERIFY(text.contains(QStringLiteral("<launchable type=\"desktop-id\">de.hda.pearphotos.desktop</launchable>")));
    QVERIFY(text.contains(QStringLiteral("<project_license>GPL-3.0-or-later</project_license>")));
    QVERIFY(text.contains(QStringLiteral("Peter Altenbernd")));
    QVERIFY(text.contains(QStringLiteral("<binary>pearphotos</binary>")));
}

// Packaging script.
void TestAppIcon::packagingScriptIsComplete()
{
    QFile file(QStringLiteral(PROJECT_ROOT "/packaging/build-deb.sh"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QString text = QString::fromUtf8(file.readAll());
    QVERIFY(text.contains(QStringLiteral("/usr/share/metainfo/de.hda.pearphotos.metainfo.xml")));
    QVERIFY(text.contains(QStringLiteral("BUILD_DIR=\"$PROJECT_ROOT/build\"")));
    QVERIFY(text.startsWith(QStringLiteral("#!/bin/")));
#ifdef Q_OS_LINUX // the DEB is built on Linux only (a copy synced to a Mac may lose the executable bit)
    QVERIFY(file.permissions() & QFile::ExeOwner);
#endif
    QFile dmg(QStringLiteral(PROJECT_ROOT "/packaging/build-dmg.sh"));
    QVERIFY(dmg.open(QIODevice::ReadOnly));
    QVERIFY(dmg.readLine().startsWith("#!/bin/bash"));
    QFile control(QStringLiteral(PROJECT_ROOT "/packaging/debian/control"));
    QVERIFY(control.open(QIODevice::ReadOnly));
    const QString controlText = QString::fromUtf8(control.readAll());
    QVERIFY(controlText.contains(QStringLiteral("Maintainer: Peter Altenbernd <peter.altenbernd@h-da.de>")));
    QVERIFY(controlText.contains(QStringLiteral("ffmpeg")));
    QVERIFY(controlText.contains(QStringLiteral("libheif-plugin-libde265")));
}

QTEST_GUILESS_MAIN(TestAppIcon)
#include "tst_appicon.moc"
