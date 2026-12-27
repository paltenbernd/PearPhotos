// SPDX-License-Identifier: GPL-3.0-or-later
// The user interface of the web version (CONFIG+=web_ui on the desktop; the real browser
// version is the same code built for WebAssembly).
#include "libraryview.h"
#include "mainwindow.h"
#include "settings/appsettings.h"
#include "storage/librarystore.h"
#include "web/webplatform.h"
#include <QLineEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>
#include <memory>

class TestWebUi : public QObject
{
    Q_OBJECT
private slots:
    // The proxy address and a data folder of its own.
    void initTestCase();
    void init();
    void cleanup();
    // This is the web version.
    void isWeb();
    // The settings offer only Nextcloud, always the one behind the proxy (no server field).
    void settingsOfferOnlyNextcloud();
    // Nothing can be moved (no iCloud): no button for it.
    void offersNoMoving();
    // Accounts of an older address of the page are pointed to the proxy next to the page.
    void adoptsProxyAddress();
    // Touch: taps deselect, "Select" and "Deselect All" are offered in "All Photos".
    void offersTouchSelection();

private:
    std::unique_ptr<QTemporaryDir> m_dir;
};

namespace {

// The address of the Nextcloud behind the proxy in these tests.
const char kProxy[] = "https://photos.example.org/pearphotos/nextcloud";

// The visible push button with this text (null if none).
QPushButton *buttonWithText(QWidget &parent, const QString &text)
{
    const QList<QPushButton *> buttons = parent.findChildren<QPushButton *>();
    for (QPushButton *button : buttons) {
        if (button->text() == text)
            return button;
    }
    return nullptr;
}

} // namespace

// The proxy address.
void TestWebUi::initTestCase()
{
    qputenv("PEARPHOTOS_NEXTCLOUD_URL", kProxy);
}

// A data folder of its own.
void TestWebUi::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    AppSettings::setFilePathForTesting(m_dir->filePath(QStringLiteral("settings.conf")));
}

// Removes the data folder.
void TestWebUi::cleanup()
{
    m_dir.reset();
}

// Web version.
void TestWebUi::isWeb()
{
    QVERIFY(WebPlatform::isWeb());
    QCOMPARE(WebPlatform::nextcloudUrl(), QString::fromLatin1(kProxy));
    QVERIFY(!WebPlatform::persistentDirectory().isEmpty());
    QVERIFY(WebPlatform::temporaryDirectory() != WebPlatform::persistentDirectory());
}

// Settings.
void TestWebUi::settingsOfferOnlyNextcloud()
{
    MainWindow window(m_dir->path(), false);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(window.isSettingsShown()); // no account yet
    SettingsPage &settings = window.settings();
    QPushButton *local = buttonWithText(settings, QStringLiteral("Add Local Nextcloud Folder ..."));
    QPushButton *icloud = buttonWithText(settings, QStringLiteral("Add iCloud Account ..."));
    QVERIFY(local && icloud);
    QVERIFY(!local->isVisibleTo(&settings));
    QVERIFY(!icloud->isVisibleTo(&settings));
    QPushButton *nextcloud = buttonWithText(settings, QStringLiteral("Add Nextcloud (Online) ..."));
    QVERIFY(nextcloud);
    QVERIFY(nextcloud->isVisibleTo(&settings));
    nextcloud->click();
    QLineEdit *server = nullptr;
    const QList<QLineEdit *> edits = settings.findChildren<QLineEdit *>();
    for (QLineEdit *edit : edits) {
        if (edit->placeholderText() == QStringLiteral("https://cloud.example.org"))
            server = edit;
    }
    QVERIFY(server);
    QCOMPARE(server->text(), QString::fromLatin1(kProxy));
    QVERIFY(!server->isVisibleTo(&settings));
}

// No moving.
void TestWebUi::offersNoMoving()
{
    {
        LibraryStore store(m_dir->filePath(QStringLiteral("library.db")));
        Account account;
        account.id = QStringLiteral("n1");
        account.name = QStringLiteral("Nextcloud");
        account.serverUrl = QString::fromLatin1(kProxy);
        account.loginName = QStringLiteral("anna");
        account.folders = {PhotoFolder{QStringLiteral("/Photos")}};
        store.saveAccount(account);
    }
    MainWindow window(m_dir->path(), false);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    window.library().setMode(LibraryView::Mode::All);
    const QList<QToolButton *> buttons = window.library().findChildren<QToolButton *>();
    bool found = false;
    for (QToolButton *button : buttons) {
        if (button->toolTip().startsWith(QStringLiteral("Move to Nextcloud"))
            || button->toolTip().startsWith(QStringLiteral("Only media in iCloud"))) {
            found = true;
            QVERIFY(!button->isVisibleTo(&window.library()));
        }
    }
    QVERIFY(found);
}

// Address of the proxy.
void TestWebUi::adoptsProxyAddress()
{
    {
        LibraryStore store(m_dir->filePath(QStringLiteral("library.db")));
        Account account;
        account.id = QStringLiteral("n1");
        account.name = QStringLiteral("Nextcloud");
        account.serverUrl = QStringLiteral("https://old.example.org/photos/nextcloud");
        account.loginName = QStringLiteral("anna");
        store.saveAccount(account);
    }
    MainWindow window(m_dir->path(), false);
    QCOMPARE(window.store().account(QStringLiteral("n1")).serverUrl, QString::fromLatin1(kProxy));
}

QTEST_MAIN(TestWebUi)
// Touch selection.
void TestWebUi::offersTouchSelection()
{
    MainWindow window(m_dir->path(), false);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    LibraryView &library = window.library();
    library.setMode(LibraryView::Mode::All);
    QVERIFY(library.gridView().touchSelection());
    QVERIFY(library.selectButton().isVisibleTo(&library));
    QVERIFY(!library.deselectButton().isVisibleTo(&library)); // nothing selected
    library.selectButton().setChecked(true);
    QVERIFY(library.gridView().isSelectMode());
    library.setMode(LibraryView::Mode::Years);
    QVERIFY(!library.selectButton().isVisibleTo(&library));
    QVERIFY(!library.gridView().isSelectMode());
}

#include "tst_webui.moc"
