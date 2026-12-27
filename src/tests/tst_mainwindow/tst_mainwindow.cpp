#include "fakecloud.h"
#include "gridmodels.h"
#include "mainwindow.h"
#include "theme.h"
#include "viewerpage.h"
#include "gpsblock.h"
#include "network/activitylog.h"
#include "media/exif.h"
#include "propertiesdialog.h"
#include "slideshow.h"
#include "sync/medialoader.h"
#include "settings/appsettings.h"
#include "sync/accountconnections.h"
#include <QTimeZone>
#include <QApplication>
#include <QFile>
#include <QHash>
#include <QLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPointer>
#include <QProcess>
#include <cstdio>
#ifdef Q_OS_UNIX
#include <fcntl.h>
#include <unistd.h>
#endif
#include <QPushButton>
#include <QScrollBar>
#include <QShortcut>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QMediaPlayer>
#include <QMenu>
#include <algorithm>
#include <QMessageBox>
#include <QTest>
#include <QVideoWidget>

// Tests of the window: sidebar, the three views, the viewer, display size,
// settings page and that there is only ever one window.
class TestMainWindow : public QObject
{
    Q_OBJECT
private slots:
    // Building the window and showing photos does not start the multimedia backend
    // (it probes the graphics hardware, e.g. "Failed to open VDPAU backend").
    void startsWithoutMultimediaBackend();
    // Each test gets its own data folder and settings file.
    void init();
    // The video area that paints frames itself (VideoFrameView) turns and mirrors them as the
    // video says.
    void turnsVideoFrames();
    // It shows the frames of a played video, also after it was hidden and shown again
    // and for a second video.
    void playsVideoInFrameView();
    // Without a multimedia plugin (as in a Mac bundle without it) playing a video reports
    // an error instead of Qt stopping the app.
    void reportsMissingMultimediaBackend();
    // "Properties": name, date, size, dimensions, type and the place from the GPS data of the file
    // with a link to OpenStreetMap; a photo without GPS data says so.
    void showsProperties();
    // The slide show by hand: full screen from the selected medium, → and ← in its direction (also
    // with the buttons ‹ ›, which disappear with the pointer; no pause button by hand), shortcuts of
    // the window off (Delete must not delete), Esc back to the grid as it was at the start.
    void runsSlideshowByHand();
    // Backwards from the shown medium of the viewer; Esc returns to the viewer at that medium.
    void runsSlideshowBackwardsFromViewer();
    // Automatic: goes on by itself (also over media that cannot be loaded), Space or the pause
    // button pauses, the buttons ‹ › go back and on at once, and it ends after the last medium,
    // with the grid as it was at the start.
    void runsSlideshowAutomatically();
    // After the slide show the long, scrolled grid stands exactly where it stood at the start
    // (same topmost medium at the same height, same selection), although the window left full
    // screen and many media were shown; the view (e.g. months) is not changed.
    void slideshowReturnsToStartPosition();
    // Questions and dialogs never wait (open() instead of exec(), as the browser needs it): the call
    // returns at once and the answer does the work - delete (No: nothing, Yes: deleted), change the
    // date (all media moved by the same amount), slide show.
    void dialogsDoNotBlock();
    // A click on the status line shows what is going on (activity log), without blocking.
    void statusLineShowsActivity();
    // Touch screens (web version): a tap on a selected medium deselects it, a double tap opens;
    // in select mode ("Select") every tap adds a medium or removes it, "Deselect All" empties it.
    void touchSelection();
    // Pressing and holding a medium opens its context menu; a short or moving press does not.
    void longPressOpensContextMenu();
    void cleanup();
    // Without accounts the settings page is shown (inside the window).
    void startsWithSettingsWithoutAccounts();
    // Sidebar entries with counts; selecting a folder shows its items.
    void showsSidebarAndFilters();
    // Years, Months, All Photos; a tile leads to the next level.
    void switchesViews();
    // Viewer: open, arrow keys, Esc back to the grid with the item selected.
    void opensViewer();
    // Display size: Ctrl++ / Ctrl+- in 10 % steps between -50 % and +100 %, remembered.
    void zooms();
    // Viewer and settings are pages of the one window: no second window.
    void neverOpensASecondWindow();
    // The multimedia backend (player and video widget) is only created when a video is played, so
    // starting the window and browsing photos do not probe the graphics hardware (VDPAU etc.).
    void createsVideoPlayerOnlyWhenNeeded();
    // The iCloud form always shows the code field with a "Request Code" button.
    void showsICloudCodeRequest();
    // A thumbnail request the loader dropped (too many waiting) is asked again when the tile is shown.
    void asksDroppedThumbnailsAgain();
    // A thumbnail that could not be made is tried again after "Refresh".
    void retriesFailedThumbnails();
    // "Move to Nextcloud" is only offered for media in iCloud; Nextcloud media are never moved.
    void movesOnlyICloudMedia();
    // The date above the grid follows the selection, also when it moves within a row
    // (left/right), and shows the earliest to the latest selected item.
    void showsDateOfSelection();
    // No widget lies twice in a layout (then the layout keeps a dangling entry after the widget is
    // destroyed and crashes when it is destroyed itself: so it happened on macOS).
    void placesEveryWidgetOnce();
    // Nextcloud online: the form says that the photo folder is chosen after connecting; without one,
    // the account list says that it is missing.
    void addsNextcloudWithFolder();

private:
    // Fills the index with one Nextcloud account (server not reachable) and n photos.
    void fill(int count);

    std::unique_ptr<QTemporaryDir> m_dir;
};

// Own data folder and settings.
void TestMainWindow::init()
{
    m_dir = std::make_unique<QTemporaryDir>();
    AppSettings::setFilePathForTesting(m_dir->filePath(QStringLiteral("settings.conf")));
}

// Removes the data folder.
void TestMainWindow::cleanup()
{
    m_dir.reset();
}

// Fills the index.
void TestMainWindow::fill(int count)
{
    LibraryStore store(m_dir->filePath(QStringLiteral("library.db")));
    Account account;
    account.id = QStringLiteral("n1");
    account.name = QStringLiteral("Nextcloud");
    account.serverUrl = QStringLiteral("http://127.0.0.1:9");
    account.loginName = QStringLiteral("peter");
    account.folders = {PhotoFolder{QStringLiteral("/Photos")}, PhotoFolder{QStringLiteral("/Family")}};
    store.saveAccount(account);
    QList<MediaItem> items;
    for (int i = 0; i < count; ++i) {
        MediaItem item;
        item.key = QStringLiteral("/Photos/%1.jpg").arg(i);
        item.folder = i % 4 == 0 ? QStringLiteral("/Family") : QStringLiteral("/Photos");
        item.fileName = QStringLiteral("%1.jpg").arg(i);
        item.created = QDateTime(QDate(2022 + i % 3, 1 + i % 12, 1 + i % 27), QTime(12, 0), QTimeZone::utc());
        item.favorite = i % 5 == 0;
        item.kind = i % 7 == 0 ? MediaItem::Kind::Video : MediaItem::Kind::Photo;
        items.append(item);
    }
    store.syncMedia(QStringLiteral("n1"), items);
    // a local Nextcloud folder (no account data)
    Account local;
    local.id = QStringLiteral("l1");
    local.type = Account::Type::LocalFolder;
    local.name = QStringLiteral("Lokal");
    local.folders = {PhotoFolder{m_dir->filePath(QStringLiteral("local"))}};
    local.position = 1;
    store.saveAccount(local);
}

// No multimedia backend until a video is played.
void TestMainWindow::startsWithoutMultimediaBackend()
{
    QFile maps(QStringLiteral("/proc/self/maps"));
    if (!maps.open(QIODevice::ReadOnly))
        QSKIP("/proc/self/maps is not available");
    maps.close();
    QTemporaryDir dir;
    AppSettings::setFilePathForTesting(dir.filePath(QStringLiteral("settings.conf")));
    {
        MainWindow window(dir.path(), false);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        window.onShowSettings();
        window.onBackFromSettings();
        QTest::qWait(200);
    }
    QVERIFY(maps.open(QIODevice::ReadOnly));
    QVERIFY2(!maps.readAll().contains("plugins/multimedia/"), "the multimedia backend was loaded without a video");
}

// Settings first.
void TestMainWindow::startsWithSettingsWithoutAccounts()
{
    MainWindow window(m_dir->path(), false);
    QVERIFY(window.isSettingsShown());
    window.onBackFromSettings();
    QVERIFY(!window.isSettingsShown());
    QCOMPARE(window.library().gridModel().rowCount(), 0);
}

// Sidebar and filters.
void TestMainWindow::showsSidebarAndFilters()
{
    fill(40);
    MainWindow window(m_dir->path(), false);
    QVERIFY(!window.isSettingsShown());
    QCOMPARE(window.library().gridModel().rowCount(), 40);
    QStringList titles;
    for (int row = 0; row < window.sidebar().list().model()->rowCount(); ++row)
        titles.append(window.sidebar().list().model()->index(row, 0).data().toString());
    QVERIFY(titles.contains(QStringLiteral("Library")));
    QVERIFY(titles.contains(QStringLiteral("Recently Deleted")));
    QVERIFY(titles.contains(QStringLiteral("Nextcloud")));
    QVERIFY(titles.contains(QStringLiteral("Family")));
    QVERIFY(titles.contains(QStringLiteral("Local Nextcloud Folders")));
    QVERIFY(titles.contains(QStringLiteral("Lokal")));

    MediaFilter favorites;
    favorites.scope = MediaFilter::Scope::Favorites;
    window.sidebar().select(favorites);
    QCOMPARE(window.library().gridModel().rowCount(), 8);
    MediaFilter family;
    family.scope = MediaFilter::Scope::Folder;
    family.accountId = QStringLiteral("n1");
    family.folder = QStringLiteral("/Family");
    window.sidebar().select(family);
    QCOMPARE(window.library().gridModel().rowCount(), 10);
    QCOMPARE(AppSettings::lastSelection(), family.toString());
    // items are sorted oldest first
    const QList<MediaItem> &items = window.library().gridModel().items();
    for (int i = 1; i < items.size(); ++i)
        QVERIFY(items.at(i - 1).created <= items.at(i).created);
}

// Views.
void TestMainWindow::switchesViews()
{
    fill(30);
    MainWindow window(m_dir->path(), false);
    LibraryView &library = window.library();
    library.setMode(LibraryView::Mode::Years);
    QCOMPARE(library.cardsModel().rowCount(), 3);
    QCOMPARE(library.cardsModel().cardAt(0).title, QStringLiteral("2022"));
    QCOMPARE(library.cardsModel().cardAt(0).count, 10);
    QMetaObject::invokeMethod(&library.cardView(), "clicked", Q_ARG(QModelIndex, library.cardsModel().index(1)));
    QCOMPARE(library.mode(), LibraryView::Mode::Months);
    QVERIFY(library.cardsModel().rowCount() > 3);
    QMetaObject::invokeMethod(&library.cardView(), "clicked", Q_ARG(QModelIndex, library.cardsModel().index(0)));
    QCOMPARE(library.mode(), LibraryView::Mode::All);
}

// Viewer.
void TestMainWindow::opensViewer()
{
    fill(10);
    MainWindow window(m_dir->path(), false);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    const qint64 first = window.library().gridModel().itemAt(3).id;
    QMetaObject::invokeMethod(&window.library(), "openRequested", Q_ARG(qint64, first));
    QVERIFY(window.isViewerShown());
    QCOMPARE(window.viewer().currentId(), first);
    QTest::keyClick(&window.viewer(), Qt::Key_Right);
    QCOMPARE(window.viewer().currentId(), window.library().gridModel().itemAt(4).id);
    QTest::keyClick(&window.viewer(), Qt::Key_Left);
    QTest::keyClick(&window.viewer(), Qt::Key_Left);
    QCOMPARE(window.viewer().currentId(), window.library().gridModel().itemAt(2).id);
    QTest::keyClick(&window.viewer(), Qt::Key_Escape);
    QVERIFY(!window.isViewerShown());
    QCOMPARE(window.library().selectedIds(), QList<qint64>({window.library().gridModel().itemAt(2).id}));
}

// Display size.
void TestMainWindow::zooms()
{
    fill(5);
    const qreal base = QApplication::font().pointSizeF();
    {
        MainWindow window(m_dir->path(), false);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTest::keyClick(&window, Qt::Key_Plus, Qt::ControlModifier);
        QCOMPARE(window.zoomLevel(), 1);
        QVERIFY(qAbs(QApplication::font().pointSizeF() - base * 1.1) < 0.01);
        for (int i = 0; i < 20; ++i)
            window.zoomIn();
        QCOMPARE(window.zoomLevel(), 10);
        for (int i = 0; i < 30; ++i)
            window.zoomOut();
        QCOMPARE(window.zoomLevel(), -5);
        window.zoomIn();
    }
    QCOMPARE(AppSettings::zoomLevel(), -4);
    MainWindow again(m_dir->path(), false);
    QCOMPARE(again.zoomLevel(), -4); // remembered
    again.zoomReset();
    QCOMPARE(again.zoomLevel(), 0);
    QVERIFY(qAbs(QApplication::font().pointSizeF() - base) < 0.01);
}

// One window.
void TestMainWindow::neverOpensASecondWindow()
{
    fill(5);
    MainWindow window(m_dir->path(), false);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QMetaObject::invokeMethod(&window.library(), "openRequested", Q_ARG(qint64, window.library().gridModel().itemAt(0).id));
    window.onShowSettings();
    QTest::qWait(50);
    int visibleWindows = 0;
    const QWidgetList widgets = QApplication::topLevelWidgets();
    for (const QWidget *widget : widgets) {
        if (widget->isVisible() && widget->isWindow())
            ++visibleWindows;
    }
    QCOMPARE(visibleWindows, 1);
    QVERIFY(window.isSettingsShown());
}

// Video player on demand.
void TestMainWindow::createsVideoPlayerOnlyWhenNeeded()
{
    fill(5);
    MainWindow window(m_dir->path(), false);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QMetaObject::invokeMethod(&window.library(), "openRequested", Q_ARG(qint64, window.library().gridModel().itemAt(0).id));
    QVERIFY(window.isViewerShown());
    QVERIFY(window.findChildren<QVideoWidget *>().isEmpty());
    QVERIFY(window.findChildren<QMediaPlayer *>().isEmpty());
    QTest::keyClick(&window.viewer(), Qt::Key_Right); // browsing photos does not create it either
    QTest::keyClick(&window.viewer(), Qt::Key_Escape);
    QVERIFY(window.findChildren<QVideoWidget *>().isEmpty());
    QVERIFY(window.findChildren<QMediaPlayer *>().isEmpty());
}

// Finds the visible push button with the given text.
static QPointer<QPushButton> visibleButton(const QWidget &parent, const QString &text)
{
    const QList<QPushButton *> buttons = parent.findChildren<QPushButton *>();
    for (QPushButton *button : buttons) {
        if (button->text() == text && button->isVisible())
            return button;
    }
    return nullptr;
}

// iCloud code request.
void TestMainWindow::showsICloudCodeRequest()
{
    MainWindow window(m_dir->path(), false);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(window.isSettingsShown());
    const QPointer<QPushButton> add = visibleButton(window.settings(), QStringLiteral("Add iCloud Account ..."));
    QVERIFY(add);
    QTest::mouseClick(add.data(), Qt::LeftButton);
    const QPointer<QPushButton> request = visibleButton(window.settings(), QStringLiteral("Request Code"));
    QVERIFY(request);
    QPointer<QLineEdit> code;
    const QList<QLineEdit *> edits = window.settings().findChildren<QLineEdit *>();
    for (QLineEdit *edit : edits) {
        if (edit->placeholderText() == QStringLiteral("123456"))
            code = edit;
    }
    QVERIFY(code && code->isVisible() && code->isEnabled());
    QTest::mouseClick(request.data(), Qt::LeftButton); // no Apple ID yet: asks for it, no network access
    bool asked = false;
    const QList<QLabel *> labels = window.settings().findChildren<QLabel *>();
    for (const QLabel *label : labels)
        asked = asked || label->text().contains(QLatin1String("Apple ID and password"));
    QVERIFY(asked);
}

// Dropped thumbnail requests.
void TestMainWindow::asksDroppedThumbnailsAgain()
{
    ThumbnailLoader loader(m_dir->filePath(QStringLiteral("library.db")), m_dir->filePath(QStringLiteral("cache")),
                           false, m_dir->path());
    ThumbnailCache cache;
    connect(&cache, &ThumbnailCache::requested, &loader, &ThumbnailLoader::request);
    connect(&loader, &ThumbnailLoader::dropped, &cache, &ThumbnailCache::forget);
    QSignalSpy requested(&cache, &ThumbnailCache::requested);
    QSignalSpy dropped(&loader, &ThumbnailLoader::dropped);
    MediaItem first;
    first.id = 1;
    first.key = QStringLiteral("/Photos/1.jpg");
    QVERIFY(cache.pixmap(first).isNull());
    QCOMPARE(requested.size(), 1);
    QVERIFY(cache.pixmap(first).isNull());
    QCOMPARE(requested.size(), 1); // still waiting: not asked twice
    for (int i = 2; i <= 700; ++i) { // scrolling fast through many photos (no event loop: nothing is made)
        MediaItem item;
        item.id = i;
        item.key = QStringLiteral("/Photos/%1.jpg").arg(i);
        cache.pixmap(item);
    }
    QVERIFY(!dropped.isEmpty());
    QCOMPARE(dropped.first().first().toLongLong(), qint64(1));
    const qsizetype before = requested.size();
    QVERIFY(cache.pixmap(first).isNull()); // shown again: asked again (it stayed empty before)
    QCOMPARE(requested.size(), before + 1);
}

// Failed thumbnails.
void TestMainWindow::retriesFailedThumbnails()
{
    ThumbnailCache cache;
    QSignalSpy requested(&cache, &ThumbnailCache::requested);
    QSignalSpy invalidated(&cache, &ThumbnailCache::invalidated);
    MediaItem item;
    item.id = 7;
    item.key = QStringLiteral("/Photos/7.jpg");
    cache.pixmap(item);
    cache.store(item.id, QImage()); // e.g. no network
    QVERIFY(cache.failed(item.id));
    cache.pixmap(item);
    QCOMPARE(requested.size(), 1);
    cache.retryFailed();
    QCOMPARE(invalidated.size(), 1);
    QVERIFY(!cache.failed(item.id));
    cache.pixmap(item);
    QCOMPARE(requested.size(), 2);
    QImage image(4, 4, QImage::Format_RGB32);
    image.fill(Qt::red);
    cache.store(item.id, image);
    QVERIFY(!cache.pixmap(item).isNull());
}

// Only iCloud media are moved.
void TestMainWindow::movesOnlyICloudMedia()
{
    fill(5);
    qint64 icloudId = 0;
    {
        LibraryStore store(m_dir->filePath(QStringLiteral("library.db")));
        Account icloud;
        icloud.id = QStringLiteral("i1");
        icloud.type = Account::Type::ICloud;
        icloud.name = QStringLiteral("iCloud");
        icloud.position = 2;
        store.saveAccount(icloud);
        MediaItem item;
        item.accountId = QStringLiteral("i1");
        item.key = QStringLiteral("A1");
        item.fileName = QStringLiteral("IMG_0001.HEIC");
        item.created = QDateTime(QDate(2021, 5, 1), QTime(12, 0), QTimeZone::utc());
        icloudId = store.insertItem(item);
    }
    MainWindow window(m_dir->path(), false);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QSignalSpy moves(&window, &MainWindow::moveRequested);
    QList<qint64> nextcloudIds;
    const int rows = window.library().gridModel().rowCount();
    QCOMPARE(rows, 6);
    for (int row = 0; row < rows; ++row) {
        const qint64 id = window.library().gridModel().itemAt(row).id;
        if (id != icloudId)
            nextcloudIds.append(id);
    }
    window.library().selectIds(nextcloudIds);
    QVERIFY(window.library().movableSelectedIds().isEmpty());
    QVERIFY(QMetaObject::invokeMethod(&window, "onMove", Q_ARG(QList<qint64>, nextcloudIds),
                                      Q_ARG(QString, QStringLiteral("n1")),
                                      Q_ARG(QString, QStringLiteral("/Family")))); // e.g. dragged onto a folder
    QCOMPARE(moves.size(), 0);
    window.library().selectIds(nextcloudIds + QList<qint64>{icloudId});
    QCOMPARE(window.library().movableSelectedIds(), QList<qint64>({icloudId}));
}

// The date of the selection.
void TestMainWindow::showsDateOfSelection()
{
    fill(5);
    MainWindow window(m_dir->path(), false);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    LibraryView &library = window.library();
    library.setMode(LibraryView::Mode::All);
    const MediaGridModel &model = library.gridModel();
    QCOMPARE(model.rowCount(), 5);
    const QString first = Theme::longDate(model.itemAt(0).created.toLocalTime().date());
    const QString second = Theme::longDate(model.itemAt(1).created.toLocalTime().date());
    const QString third = Theme::longDate(model.itemAt(2).created.toLocalTime().date());
    const QString last = Theme::longDate(model.itemAt(4).created.toLocalTime().date());
    // nothing selected: what is visible, from the first to the LAST item (all five fit)
    library.selectIds({});
    QVERIFY2(library.subtitleText().startsWith(first), qPrintable(library.subtitleText()));
    QVERIFY2(library.subtitleText().endsWith(last), qPrintable(library.subtitleText()));
    // one item, then its neighbour on the right (same row): the date follows
    library.selectIds({model.itemAt(0).id});
    QVERIFY2(library.subtitleText().startsWith(first), qPrintable(library.subtitleText()));
    QVERIFY(library.subtitleText().contains(QStringLiteral("1 selected")));
    library.gridView().setFocus();
    library.gridView().setCurrentIndex(model.index(0, 0));
    QTest::keyClick(&library.gridView(), Qt::Key_Right);
    QVERIFY2(library.subtitleText().startsWith(second), qPrintable(library.subtitleText()));
    // two items: from the earliest to the latest
    library.selectIds({model.itemAt(2).id, model.itemAt(0).id});
    QVERIFY2(library.subtitleText().startsWith(first + QStringLiteral(" – ") + third),
             qPrintable(library.subtitleText()));
    QVERIFY(library.subtitleText().contains(QStringLiteral("2 selected")));
}

// Counts how often each widget lies in a layout and its sub-layouts.
static void countWidgets(const QLayout &layout, QHash<const QWidget *, int> &counts)
{
    for (int i = 0; i < layout.count(); ++i) {
        QLayoutItem *item = layout.itemAt(i); // owned by the layout
        if (item->widget())
            counts[item->widget()] += 1;
        else if (item->layout())
            countWidgets(*item->layout(), counts);
    }
}

// Every widget once.
void TestMainWindow::placesEveryWidgetOnce()
{
    MainWindow window(m_dir->path(), false);
    QHash<const QWidget *, int> counts;
    const QList<QLayout *> layouts = window.findChildren<QLayout *>();
    for (const QLayout *layout : layouts) {
        if (!layout->parent() || !qobject_cast<const QLayout *>(layout->parent())) // top layouts; sub-layouts via them
            countWidgets(*layout, counts);
    }
    QVERIFY(!counts.isEmpty());
    for (auto it = counts.constBegin(); it != counts.constEnd(); ++it)
        QVERIFY2(it.value() == 1, qPrintable(QStringLiteral("%1 \"%2\" lies %3 times in layouts")
                                                 .arg(QString::fromLatin1(it.key()->metaObject()->className()),
                                                      it.key()->objectName())
                                                 .arg(it.value())));
}

// Sets the text of the line edit with the given placeholder.
static void fillIn(const QWidget &parent, const QString &placeholder, const QString &text)
{
    const QList<QLineEdit *> edits = parent.findChildren<QLineEdit *>();
    for (QLineEdit *edit : edits) {
        if (edit->placeholderText() == placeholder)
            edit->setText(text);
    }
}

// Nextcloud: the folder is the next step.
void TestMainWindow::addsNextcloudWithFolder()
{
    FakeCloud cloud;
    cloud.addDirectory(QStringLiteral("/Photos/2024"));
    MainWindow window(m_dir->path(), false);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QTest::mouseClick(visibleButton(window.settings(), QStringLiteral("Add Nextcloud (Online) ...")).data(),
                      Qt::LeftButton);
    bool hinted = false;
    const QList<QLabel *> labels = window.settings().findChildren<QLabel *>();
    for (const QLabel *label : labels)
        hinted = hinted || (label->isVisible() && label->text().startsWith(QLatin1String("Next step:")));
    QVERIFY(hinted); // the form says that the folder comes next
    fillIn(window.settings(), QStringLiteral("https://cloud.example.org"), cloud.url());
    const QList<QLineEdit *> edits = window.settings().findChildren<QLineEdit *>();
    QList<QLineEdit *> visible;
    for (QLineEdit *edit : edits) {
        if (edit->isVisible() && edit->placeholderText().isEmpty())
            visible.append(edit);
    }
    QCOMPARE(visible.size(), 2); // user name and app password
    visible.at(0)->setText(QStringLiteral("peter"));
    visible.at(1)->setText(QStringLiteral("secret"));
    QTest::mouseClick(visibleButton(window.settings(), QStringLiteral("Connect")).data(), Qt::LeftButton);
    // the folder picker follows; cancelled, the account list says that a folder is missing
    const QPointer<QPushButton> cancel = visibleButton(window.settings(), QStringLiteral("Cancel"));
    QVERIFY(cancel);
    QTest::mouseClick(cancel.data(), Qt::LeftButton);
    LibraryStore store(m_dir->filePath(QStringLiteral("library.db")));
    QCOMPARE(store.accounts().size(), 1);
    QVERIFY(store.accounts().first().folders.isEmpty());
    bool listed = false;
    const QList<QListView *> lists = window.settings().findChildren<QListView *>();
    for (const QListView *list : lists) {
        for (int row = 0; list->model() && row < list->model()->rowCount(); ++row)
            listed = listed
                || list->model()->index(row, 0).data().toString().contains(QStringLiteral("No photo folder chosen yet"));
    }
    QVERIFY(listed);
}

QTEST_MAIN(TestMainWindow)
// Turning frames.
void TestMainWindow::turnsVideoFrames()
{
    QImage image(4, 2, QImage::Format_RGB32);
    image.fill(Qt::black);
    image.setPixel(0, 0, qRgb(255, 0, 0)); // red top left
    QCOMPARE(VideoFrameView::displayed(image, 0, false), image);
    const QImage turned = VideoFrameView::displayed(image, 90, false); // clockwise: red top right
    QCOMPARE(turned.size(), QSize(2, 4));
    QCOMPARE(turned.pixel(1, 0), qRgb(255, 0, 0));
    const QImage upsideDown = VideoFrameView::displayed(image, 180, false);
    QCOMPARE(upsideDown.pixel(3, 1), qRgb(255, 0, 0));
    const QImage mirrored = VideoFrameView::displayed(image, 0, true);
    QCOMPARE(mirrored.pixel(3, 0), qRgb(255, 0, 0));
    const QImage both = VideoFrameView::displayed(image, 90, true); // turned, then mirrored: top left
    QCOMPARE(both.pixel(0, 0), qRgb(255, 0, 0));
}

// Keeps the test output clean while a video plays: FFmpeg and the graphics drivers write to
// stderr (stream info, "Failed to open VDPAU backend", hardware decoding attempts) and Qt
// Multimedia logs warnings about the test machine (no sound server, no GPU). Both are
// silenced while the object lives; failures of the test itself are still reported.
class QuietMultimedia
{
public:
    // Sends stderr to /dev/null and drops debug, info and warning messages.
    QuietMultimedia()
    {
        std::fflush(stderr);
#ifdef Q_OS_UNIX
        m_savedStderr = dup(STDERR_FILENO);
        const int null = open("/dev/null", O_WRONLY);
        if (null >= 0) {
            dup2(null, STDERR_FILENO);
            close(null);
        }
#endif
        s_previous = qInstallMessageHandler(&QuietMultimedia::handle);
    }

    // Restores stderr and the message handler.
    ~QuietMultimedia()
    {
        qInstallMessageHandler(s_previous);
        std::fflush(stderr);
#ifdef Q_OS_UNIX
        if (m_savedStderr >= 0) {
            dup2(m_savedStderr, STDERR_FILENO);
            close(m_savedStderr);
        }
#endif
    }

    QuietMultimedia(const QuietMultimedia &) = delete;
    QuietMultimedia &operator=(const QuietMultimedia &) = delete;

private:
    // Passes on only critical and fatal messages.
    static void handle(QtMsgType type, const QMessageLogContext &context, const QString &message)
    {
        if ((type == QtCriticalMsg || type == QtFatalMsg) && s_previous)
            s_previous(type, context, message);
    }

    int m_savedStderr = -1;
    static inline QtMessageHandler s_previous = nullptr;
};

// Playing in the frame view.
void TestMainWindow::playsVideoInFrameView()
{
#ifdef Q_OS_MACOS
    QSKIP("the frame view is not used on macOS (Qt 6.4 crashes copying frames for it)");
#endif
    const QString clip = m_dir->filePath(QStringLiteral("clip.mp4"));
    QProcess ffmpeg;
    ffmpeg.start(QStringLiteral("ffmpeg"),
                 {QStringLiteral("-y"), QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-f"),
                  QStringLiteral("lavfi"), QStringLiteral("-i"), QStringLiteral("testsrc=size=160x90:rate=10"),
                  QStringLiteral("-t"), QStringLiteral("2"), QStringLiteral("-c:v"), QStringLiteral("mpeg4"), clip});
    if (!ffmpeg.waitForFinished(60000) || ffmpeg.exitCode() != 0)
        QSKIP("ffmpeg is not available");
    qputenv("PEARPHOTOS_VIDEO_FRAMES", "1");
    QVERIFY(VideoPanel::paintsFramesItself());
    const QuietMultimedia quiet; // outlives the panel, so also its decoder threads are quiet
    VideoPanel panel;
    panel.resize(320, 240);
    panel.show();
    QVERIFY(QTest::qWaitForWindowExposed(&panel));
    QSignalSpy failed(&panel, &VideoPanel::failed);
    panel.play(clip);
    QTRY_VERIFY_WITH_TIMEOUT(!panel.shownFrame().isNull() || !failed.isEmpty(), 10000);
    if (!failed.isEmpty())
        QSKIP(qPrintable(QStringLiteral("no multimedia backend: ") + failed.first().at(0).toString()));
    QCOMPARE(panel.shownFrame().size(), QSize(160, 90));
    QVERIFY(panel.findChildren<QVideoWidget *>().isEmpty());
    QVERIFY(panel.grab().toImage().pixel(160, 120) != qRgb(0, 0, 0)); // painted, not just black
    // hidden and shown again (browsing to a photo and back), then the next video
    panel.stop();
    QVERIFY(panel.shownFrame().isNull());
    panel.hide();
    panel.show();
    QVERIFY(QTest::qWaitForWindowExposed(&panel));
    panel.play(clip);
    QTRY_VERIFY_WITH_TIMEOUT(!panel.shownFrame().isNull(), 10000);
    panel.stop();
    qunsetenv("PEARPHOTOS_VIDEO_FRAMES");
}

// No multimedia plugin.
void TestMainWindow::reportsMissingMultimediaBackend()
{
    QVERIFY(VideoPanel::backendAvailable()); // the test machine has one
    const QStringList paths = QCoreApplication::libraryPaths();
    QCoreApplication::setLibraryPaths({m_dir->path()});
    QVERIFY(!VideoPanel::backendAvailable());
    VideoPanel panel;
    QSignalSpy failed(&panel, &VideoPanel::failed);
    panel.play(m_dir->filePath(QStringLiteral("clip.mp4")));
    QCoreApplication::setLibraryPaths(paths);
    QCOMPARE(failed.size(), 1);
    QVERIFY(failed.first().at(0).toString().contains(QStringLiteral("multimedia")));
    QVERIFY(panel.findChildren<QVideoWidget *>().isEmpty()); // no player was made
}


// A local photo for the properties: a JPEG of 2000 × 1500 pixels with GPS data (or without);
// returns its id, or -1 if the file cannot be written.
static qint64 addLocalPhoto(const QString &dataDirectory, const QString &folder, const QString &name, bool withGps)
{
    QImage image(2000, 1500, QImage::Format_RGB32);
    image.fill(QColor(30, 120, 200));
    QByteArray jpeg;
    QBuffer buffer(&jpeg);
    if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "JPEG", 80))
        return -1;
    if (withGps)
        jpeg = Exif::insertIntoJpeg(jpeg, gpsBlock(50.1109, 8.6821));
    QFile file(folder + QLatin1Char('/') + name);
    if (!file.open(QIODevice::WriteOnly) || file.write(jpeg) != jpeg.size())
        return -1;
    file.close();
    LibraryStore store(dataDirectory + QStringLiteral("/library.db"));
    MediaItem item;
    item.accountId = QStringLiteral("l1");
    item.key = file.fileName();
    item.localPath = item.key;
    item.folder = folder;
    item.fileName = name;
    item.size = jpeg.size();
    item.etag = QString::number(jpeg.size());
    item.created = QDateTime(QDate(2025, 7, 14), QTime(10, 30), QTimeZone::utc());
    return store.insertItem(item);
}

// Properties.
void TestMainWindow::showsProperties()
{
    const QString folder = m_dir->filePath(QStringLiteral("Fotos"));
    QDir().mkpath(folder);
    {
        LibraryStore store(m_dir->filePath(QStringLiteral("library.db")));
        Account local;
        local.id = QStringLiteral("l1");
        local.type = Account::Type::LocalFolder;
        local.name = QStringLiteral("Lokal");
        local.folders = {PhotoFolder{folder}};
        store.saveAccount(local);
    }
    const qint64 withGps = addLocalPhoto(m_dir->path(), folder, QStringLiteral("IMG_0001.JPG"), true);
    const qint64 without = addLocalPhoto(m_dir->path(), folder, QStringLiteral("IMG_0002.JPG"), false);
    QVERIFY(withGps > 0);
    QVERIFY(without > 0);
    MainWindow window(m_dir->path(), false);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    window.showProperties(withGps);
    QVERIFY(window.isPropertiesShown());
    PropertiesDialog &dialog = window.properties();
    QCOMPARE(dialog.text(QStringLiteral("name")), QStringLiteral("IMG_0001.JPG"));
    QVERIFY2(dialog.text(QStringLiteral("size")).contains(QStringLiteral("bytes")),
             qPrintable(dialog.text(QStringLiteral("size"))));
    QCOMPARE(dialog.text(QStringLiteral("dimensions")), QStringLiteral("2000 × 1500 (3.0 MP)"));
    QVERIFY2(dialog.text(QStringLiteral("type")).contains(QStringLiteral("JPEG")),
             qPrintable(dialog.text(QStringLiteral("type"))));
    QVERIFY(dialog.text(QStringLiteral("taken")).contains(QStringLiteral("2025")));
    QTRY_VERIFY_WITH_TIMEOUT(dialog.text(QStringLiteral("place")).contains(QStringLiteral("50.11090° N, 8.68210° E")),
                             10000);
    QVERIFY(dialog.text(QStringLiteral("place")).contains(
        QStringLiteral("https://www.openstreetmap.org/?mlat=50.110900&amp;mlon=8.682100")));
    dialog.reject();
    window.showProperties(without);
    QTRY_VERIFY_WITH_TIMEOUT(window.properties().text(QStringLiteral("place")).contains(QStringLiteral("not stored")),
                             10000);
}

// Slide show by hand.
void TestMainWindow::runsSlideshowByHand()
{
    fill(5);
    MainWindow window(m_dir->path(), false);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    LibraryView &library = window.library();
    library.setMode(LibraryView::Mode::All);
    const MediaGridModel &model = library.gridModel();
    QCOMPARE(model.rowCount(), 5);
    library.selectIds({model.itemAt(1).id});
    SlideshowOptions options;
    options.automatic = false;
    window.startSlideshow(options);
    QVERIFY(window.isSlideshowShown());
    QVERIFY(window.windowState() & Qt::WindowFullScreen);
    SlideshowPage &show = window.slideshow();
    QCOMPARE(show.currentId(), model.itemAt(1).id);
    for (const QShortcut *shortcut : window.findChildren<QShortcut *>())
        QVERIFY(!shortcut->isEnabled());
    QTest::keyClick(&show, Qt::Key_Right);
    QCOMPARE(show.currentId(), model.itemAt(2).id);
    QTest::keyClick(&show, Qt::Key_Left);
    QTest::keyClick(&show, Qt::Key_Left);
    QCOMPARE(show.currentId(), model.itemAt(0).id);
    QTest::keyClick(&show, Qt::Key_Left); // at the start: stays
    QCOMPARE(show.currentId(), model.itemAt(0).id);
    QVERIFY(window.isSlideshowShown());
    QTest::keyClick(&show, Qt::Key_Space); // by hand: Space goes on as well
    QCOMPARE(show.currentId(), model.itemAt(1).id);
    QVERIFY(!show.isTimerRunning()); // by hand: no time runs
    QVERIFY(show.areControlsShown());
    QVERIFY(show.nextButton().isVisible());
    QVERIFY(show.previousButton().isVisible());
    QVERIFY(!show.pauseButton().isVisible()); // nothing to pause by hand
    QTest::mouseClick(&show.nextButton(), Qt::LeftButton);
    QCOMPARE(show.currentId(), model.itemAt(2).id);
    QTest::mouseClick(&show.previousButton(), Qt::LeftButton);
    QCOMPARE(show.currentId(), model.itemAt(1).id);
    QTRY_VERIFY_WITH_TIMEOUT(!show.areControlsShown(), 5000); // gone with the pointer
    QVERIFY(!show.nextButton().isVisible());
    QTest::mouseMove(&show, QPoint(50, 50));
    QTest::mouseMove(&show, QPoint(60, 60));
    QTRY_VERIFY(show.areControlsShown());
    QTest::keyClick(&show, Qt::Key_Escape);
    QVERIFY(!window.isSlideshowShown());
    QVERIFY(!(window.windowState() & Qt::WindowFullScreen));
    QVERIFY(!window.isViewerShown());
    QCOMPARE(library.selectedIds(), QList<qint64>({model.itemAt(1).id}));
    for (const QShortcut *shortcut : window.findChildren<QShortcut *>())
        QVERIFY(shortcut->isEnabled());
}

// Slide show backwards from the viewer.
void TestMainWindow::runsSlideshowBackwardsFromViewer()
{
    fill(5);
    MainWindow window(m_dir->path(), false);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    LibraryView &library = window.library();
    library.setMode(LibraryView::Mode::All);
    const MediaGridModel &model = library.gridModel();
    library.selectIds({model.itemAt(3).id});
    library.gridView().setCurrentIndex(model.index(3, 0));
    QTest::keyClick(&library.gridView(), Qt::Key_Return);
    QVERIFY(window.isViewerShown());
    QCOMPARE(window.viewer().currentId(), model.itemAt(3).id);
    SlideshowOptions options;
    options.automatic = false;
    options.backward = true;
    window.startSlideshow(options);
    SlideshowPage &show = window.slideshow();
    QCOMPARE(show.currentId(), model.itemAt(3).id);
    QTest::keyClick(&show, Qt::Key_Right); // on = towards older media
    QCOMPARE(show.currentId(), model.itemAt(2).id);
    QTest::keyClick(&show, Qt::Key_Escape);
    QVERIFY(window.isViewerShown());
    QCOMPARE(window.viewer().currentId(), model.itemAt(3).id); // where the show was started
}

// Automatic slide show.
void TestMainWindow::runsSlideshowAutomatically()
{
    fill(5); // on a server that cannot be reached: each medium fails to load, the show goes on
    MainWindow window(m_dir->path(), false);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    LibraryView &library = window.library();
    library.setMode(LibraryView::Mode::All);
    const MediaGridModel &model = library.gridModel();
    library.selectIds({model.itemAt(0).id});
    SlideshowOptions options;
    options.intervalMs = 150;
    window.startSlideshow(options);
    SlideshowPage &show = window.slideshow();
    QTRY_VERIFY_WITH_TIMEOUT(show.currentId() == model.itemAt(1).id, 10000);
    QTest::keyClick(&show, Qt::Key_Space);
    QVERIFY(show.isPaused());
    const qint64 paused = show.currentId();
    QTest::qWait(600);
    QCOMPARE(show.currentId(), paused); // paused: stays
    // the buttons: impatient viewers go on or back at once, the pause button goes on
    QTest::mouseMove(&show, QPoint(50, 50));
    QTest::mouseMove(&show, QPoint(60, 60));
    QTRY_VERIFY(show.pauseButton().isVisible());
    const int row = model.rowOf(paused);
    QTest::mouseClick(&show.previousButton(), Qt::LeftButton);
    QCOMPARE(show.currentId(), model.itemAt(qMax(0, row - 1)).id);
    QTest::mouseClick(&show.nextButton(), Qt::LeftButton);
    QCOMPARE(show.currentId(), model.itemAt(row).id);
    QVERIFY(!show.isTimerRunning());
    QVERIFY(show.isPaused()); // the buttons do not end the pause
    QTest::mouseClick(&show.pauseButton(), Qt::LeftButton);
    QVERIFY(!show.isPaused());
    QTRY_VERIFY_WITH_TIMEOUT(!window.isSlideshowShown(), 15000); // after the last medium
    QVERIFY(!(window.windowState() & Qt::WindowFullScreen));
    QCOMPARE(library.selectedIds(), QList<qint64>({model.itemAt(0).id})); // as at the start
}

// Back to the start position.
void TestMainWindow::slideshowReturnsToStartPosition()
{
    fill(400);
    MainWindow window(m_dir->path(), false);
    window.resize(900, 600);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    LibraryView &library = window.library();
    library.setMode(LibraryView::Mode::All);
    const MediaGridModel &model = library.gridModel();
    QCOMPARE(model.rowCount(), 400);
    GridView &grid = library.gridView();
    QTRY_VERIFY(grid.verticalScrollBar()->maximum() > 0);
    grid.verticalScrollBar()->setValue(grid.verticalScrollBar()->maximum() / 2 + 37);
    const QList<qint64> selection = {model.itemAt(150).id, model.itemAt(151).id};
    library.selectIds(selection);
    const QModelIndex top = grid.indexAt(QPoint(grid.viewport()->width() / 3, 30));
    QVERIFY(top.isValid());
    const int topY = grid.visualRect(top).top();
    const int value = grid.verticalScrollBar()->value();
    SlideshowOptions options;
    options.automatic = false;
    window.startSlideshow(options);
    SlideshowPage &show = window.slideshow();
    QCOMPARE(show.currentId(), selection.first());
    for (int i = 0; i < 60; ++i)
        QTest::keyClick(&show, Qt::Key_Right);
    QCOMPARE(show.currentId(), model.itemAt(210).id);
    QTest::keyClick(&show, Qt::Key_Escape);
    QVERIFY(!window.isSlideshowShown());
    QTRY_COMPARE(grid.indexAt(QPoint(grid.viewport()->width() / 3, 30)), top);
    QCOMPARE(grid.visualRect(top).top(), topY);
    QCOMPARE(grid.verticalScrollBar()->value(), value);
    QCOMPARE(library.selectedIds(), selection);
    QCOMPARE(library.mode(), LibraryView::Mode::All);
}

// Questions and dialogs without waiting.
void TestMainWindow::dialogsDoNotBlock()
{
    fill(5);
    MainWindow window(m_dir->path(), false);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    LibraryView &library = window.library();
    library.setMode(LibraryView::Mode::All);
    const MediaGridModel &model = library.gridModel();
    const QList<qint64> ids = {model.itemAt(0).id, model.itemAt(1).id};
    QSignalSpy deletes(&window, &MainWindow::deleteRequested);

    // delete: the question appears, nothing is deleted before the answer
    QVERIFY(QMetaObject::invokeMethod(&window, "onDelete", Q_ARG(QList<qint64>, ids)));
    QVERIFY(window.hasQuestion());
    QTRY_VERIFY(window.question().isVisible());
    QCOMPARE(deletes.count(), 0);
    window.question().button(QMessageBox::No)->click();
    QCOMPARE(deletes.count(), 0);
    QVERIFY(QMetaObject::invokeMethod(&window, "onDelete", Q_ARG(QList<qint64>, ids)));
    window.question().button(QMessageBox::Yes)->click();
    QCOMPARE(deletes.count(), 1);
    QCOMPARE(deletes.first().first().value<QList<qint64>>(), ids);
    window.question().button(QMessageBox::Yes)->click(); // answered once: nothing more
    QCOMPARE(deletes.count(), 1);

    // change the date: the earliest gets the new date, the other one moves by the same amount
    QSignalSpy dates(&window, &MainWindow::changeDatesRequested);
    QVERIFY(QMetaObject::invokeMethod(&window, "onRedate", Q_ARG(QList<qint64>, ids)));
    QVERIFY(window.hasRedateDialog());
    QTRY_VERIFY(window.redateDialog().isVisible());
    const MediaItem first = model.itemAt(0);
    const MediaItem second = model.itemAt(1);
    const MediaItem earliest = first.created <= second.created ? first : second;
    window.redateDialog().setDateTime(earliest.created.addSecs(3600));
    QCOMPARE(dates.count(), 0);
    window.redateDialog().accept();
    QCOMPARE(dates.count(), 1);
    const QList<qint64> changed = dates.first().at(0).value<QList<qint64>>();
    const QList<qint64> seconds = dates.first().at(1).value<QList<qint64>>();
    QCOMPARE(changed.size(), 2);
    for (int i = 0; i < changed.size(); ++i) {
        const MediaItem item = changed.at(i) == first.id ? first : second;
        QCOMPARE(seconds.at(i), item.created.toSecsSinceEpoch() + 3600);
    }

    // slide show: the dialog first, the show after "Start"
    QVERIFY(QMetaObject::invokeMethod(&window, "onSlideshowRequested"));
    QVERIFY(window.hasSlideshowDialog());
    QVERIFY(!window.isSlideshowShown());
    window.slideshowDialog().accept();
    QVERIFY(window.isSlideshowShown());
    QTest::keyClick(&window.slideshow(), Qt::Key_Escape);
    QVERIFY(!window.isSlideshowShown());
}

// Activity log from the status line.
void TestMainWindow::statusLineShowsActivity()
{
    ActivityLog::clear();
    ActivityLog::note(QStringLiteral("PROPFIND /Peter Fairphone"));
    MainWindow window(m_dir->path(), false);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QLabel *status = nullptr;
    const QList<QLabel *> labels = window.findChildren<QLabel *>();
    for (QLabel *label : labels) {
        if (label->cursor().shape() == Qt::PointingHandCursor && label->wordWrap())
            status = label;
    }
    QVERIFY(status);
    QVERIFY(!window.hasActivity());
    QTest::mouseClick(status, Qt::LeftButton);
    QVERIFY(window.hasActivity());
    QTRY_VERIFY(window.activity().isVisible());
    QVERIFY(window.activity().text().contains(QStringLiteral("PROPFIND /Peter Fairphone")));
    const int id = ActivityLog::begin(QStringLiteral("GET /big.mov"));
    QTRY_VERIFY(window.activity().text().contains(QStringLiteral("GET /big.mov  ...")));
    ActivityLog::end(id, QStringLiteral("200"));
    QTRY_VERIFY(window.activity().text().contains(QStringLiteral("GET /big.mov  -> 200")));
}

// The middle of the tile of row in the grid.
static QPoint tileCenter(const GridView &grid, const MediaGridModel &model, int row)
{
    return grid.visualRect(model.index(row, 0)).center();
}

// Taps.
void TestMainWindow::touchSelection()
{
    fill(6);
    MainWindow window(m_dir->path(), false);
    window.resize(900, 600);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    LibraryView &library = window.library();
    library.setMode(LibraryView::Mode::All);
    const MediaGridModel &model = library.gridModel();
    GridView &grid = library.gridView();
    grid.setTouchSelection(true);
    QSignalSpy opened(&library, &LibraryView::openRequested);

    // tap: select, tap again: deselect, tap another one: only that one
    QTest::mouseClick(grid.viewport(), Qt::LeftButton, {}, tileCenter(grid, model, 0));
    QCOMPARE(library.selectedIds(), QList<qint64>({model.itemAt(0).id}));
    QTest::mouseClick(grid.viewport(), Qt::LeftButton, {}, tileCenter(grid, model, 0));
    QVERIFY(library.selectedIds().isEmpty());
    QTest::mouseClick(grid.viewport(), Qt::LeftButton, {}, tileCenter(grid, model, 1));
    QTest::mouseClick(grid.viewport(), Qt::LeftButton, {}, tileCenter(grid, model, 2));
    QCOMPARE(library.selectedIds(), QList<qint64>({model.itemAt(2).id}));

    // a double tap opens, also a selected medium
    QTest::mouseDClick(grid.viewport(), Qt::LeftButton, {}, tileCenter(grid, model, 2));
    QCOMPARE(opened.count(), 1);
    QCOMPARE(opened.takeFirst().at(0).toLongLong(), model.itemAt(2).id);

    // select mode: taps add and remove, nothing is opened
    library.selectIds({model.itemAt(2).id});
    library.selectButton().setChecked(true);
    QVERIFY(grid.isSelectMode());
    QCOMPARE(library.selectButton().text(), QStringLiteral("Done"));
    QTest::mouseClick(grid.viewport(), Qt::LeftButton, {}, tileCenter(grid, model, 3));
    QTest::mouseClick(grid.viewport(), Qt::LeftButton, {}, tileCenter(grid, model, 5));
    QCOMPARE(library.selectedIds().size(), 3);
    QTest::mouseClick(grid.viewport(), Qt::LeftButton, {}, tileCenter(grid, model, 2));
    QList<qint64> selected = library.selectedIds();
    std::sort(selected.begin(), selected.end());
    QList<qint64> expected = {model.itemAt(3).id, model.itemAt(5).id};
    std::sort(expected.begin(), expected.end());
    QCOMPARE(selected, expected);
    QTest::mouseDClick(grid.viewport(), Qt::LeftButton, {}, tileCenter(grid, model, 4));
    QCOMPARE(opened.count(), 0);
    // a tap that moves is no tap
    QTest::mousePress(grid.viewport(), Qt::LeftButton, {}, tileCenter(grid, model, 1));
    QTest::mouseMove(grid.viewport(), tileCenter(grid, model, 1) + QPoint(40, 0));
    QTest::mouseRelease(grid.viewport(), Qt::LeftButton, {}, tileCenter(grid, model, 1));
    QCOMPARE(library.selectedIds().size(), 2);

    // deselect all, done
    library.deselectButton().click();
    QVERIFY(library.selectedIds().isEmpty());
    library.selectButton().setChecked(false);
    QVERIFY(!grid.isSelectMode());
    QCOMPARE(library.selectButton().text(), QStringLiteral("Select"));
    QVERIFY(!library.selectButton().isVisibleTo(&library)); // only in the web version
}

// Pressing and holding.
void TestMainWindow::longPressOpensContextMenu()
{
    fill(4);
    MainWindow window(m_dir->path(), false);
    window.resize(900, 600);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    LibraryView &library = window.library();
    library.setMode(LibraryView::Mode::All);
    const MediaGridModel &model = library.gridModel();
    GridView &grid = library.gridView();
    const QPoint at = grid.visualRect(model.index(1, 0)).center();

    // short: no menu
    QTest::mouseClick(grid.viewport(), Qt::LeftButton, {}, at);
    QTest::qWait(LongPress::kDelayMs + 200);
    QVERIFY(!QApplication::activePopupWidget());

    // moving: no menu
    QTest::mousePress(grid.viewport(), Qt::LeftButton, {}, at);
    QTest::mouseMove(grid.viewport(), at + QPoint(0, 3 * LongPress::kSlop));
    QTest::qWait(LongPress::kDelayMs + 200);
    QVERIFY(!QApplication::activePopupWidget());
    QTest::mouseRelease(grid.viewport(), Qt::LeftButton, {}, at + QPoint(0, 3 * LongPress::kSlop));
    library.selectIds({});

    // held: the context menu of the medium
    QTest::mousePress(grid.viewport(), Qt::LeftButton, {}, at);
    QTRY_VERIFY_WITH_TIMEOUT(QApplication::activePopupWidget(), 3000);
    QMenu *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
    QVERIFY(menu);
    QVERIFY(!menu->actions().isEmpty());
    QCOMPARE(menu->actions().first()->text(), QStringLiteral("Open"));
    QCOMPARE(library.selectedIds(), QList<qint64>({model.itemAt(1).id}));
    menu->close();
    QTest::mouseRelease(grid.viewport(), Qt::LeftButton, {}, at);
    QCOMPARE(library.selectedIds(), QList<qint64>({model.itemAt(1).id})); // lifting did nothing more
}

#include "tst_mainwindow.moc"
