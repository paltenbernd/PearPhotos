#include "mainwindow.h"
#include "web/webplatform.h"
#include <QScrollBar>
#include "model/duplicates.h"
#include "model/duplicatescan.h"
#include "sync/accountconnections.h"
#include "settings/appsettings.h"
#include "theme.h"
#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QCursor>
#include <QDateTimeEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QImageReader>
#include <QPushButton>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <cmath>

namespace {

// The keys of a shortcut, each once (the same key twice counts as ambiguous).
QList<QKeySequence> uniqueKeys(const QList<QKeySequence> &keys)
{
    QList<QKeySequence> result;
    for (const QKeySequence &key : keys) {
        if (!key.isEmpty() && !result.contains(key))
            result.append(key);
    }
    return result;
}

// The application font size before any zooming (remembered on first use,
// since the zoom changes the application font itself).
qreal baseFontPointSize()
{
    const char key[] = "pearphotosBaseFontPointSize";
    if (!qApp->property(key).isValid())
        qApp->setProperty(key, QApplication::font().pointSizeF());
    return qApp->property(key).toReal();
}

// The folder for the index (data) or the caches.
QString folderFor(const QString &dataDirectory, QStandardPaths::StandardLocation location, const QString &sub)
{
    if (!dataDirectory.isEmpty())
        return dataDirectory + QLatin1Char('/') + sub;
    return QStandardPaths::writableLocation(location) + QStringLiteral("/pearphotos/") + sub;
}

// Starts a worker in its thread; its connections are closed in that thread when it ends.
void startWorker(QThread &thread, QObject &worker)
{
    worker.moveToThread(&thread);
    thread.start();
}

// Ends the event loop of a thread and waits for it.
void stopThread(QThread &thread)
{
    thread.quit();
    thread.wait();
}

} // namespace

// Builds the window.
MainWindow::MainWindow(const QString &dataDirectory, bool useKeyring, QWidget *parent)
    : QWidget(parent)
    , m_dataDirectory(dataDirectory)
    , m_useKeyring(useKeyring)
    , m_baseFontPointSize(baseFontPointSize())
    , m_credentials(std::make_unique<CredentialStore>(useKeyring, dataDirectory))
    , m_store(std::make_unique<LibraryStore>(dataDirectory.isEmpty() ? LibraryStore::defaultPath()
                                                                     : dataDirectory + QStringLiteral("/library.db")))
    , m_thumbnails(std::make_unique<ThumbnailCache>())
    , m_scanThread(std::make_unique<QThread>())
    , m_transferThread(std::make_unique<QThread>())
    , m_thumbnailThread(std::make_unique<QThread>())
    , m_originalThread(std::make_unique<QThread>())
    , m_reloadTimer(std::make_unique<QTimer>())
    , m_refreshTimer(std::make_unique<QTimer>())
    , m_layout(std::make_unique<QHBoxLayout>())
    , m_stack(std::make_unique<QStackedWidget>())
    , m_splitter(std::make_unique<QSplitter>(Qt::Horizontal))
    , m_sidebar(std::make_unique<Sidebar>())
    , m_content(std::make_unique<QStackedWidget>())
    , m_library(std::make_unique<LibraryView>(*m_thumbnails))
    , m_viewer(std::make_unique<ViewerPage>())
    , m_settings(std::make_unique<SettingsPage>(*m_store, *m_credentials))
    , m_slideshow(std::make_unique<SlideshowPage>())
    , m_refreshShortcut(std::make_unique<QShortcut>(QKeySequence(Qt::Key_F5), this))
    , m_refreshShortcut2(std::make_unique<QShortcut>(QKeySequence(Qt::CTRL | Qt::Key_R), this))
    , m_zoomInShortcut(std::make_unique<QShortcut>(QKeySequence::ZoomIn, this))
    , m_zoomOutShortcut(std::make_unique<QShortcut>(QKeySequence::ZoomOut, this))
    , m_zoomResetShortcut(std::make_unique<QShortcut>(QKeySequence(Qt::CTRL | Qt::Key_0), this))
    , m_deleteShortcut(std::make_unique<QShortcut>(QKeySequence(Qt::Key_Delete), this))
    , m_favoriteShortcut(std::make_unique<QShortcut>(QKeySequence(Qt::Key_Period), this))
    , m_importShortcut(std::make_unique<QShortcut>(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_I), this))
    , m_exportShortcut(std::make_unique<QShortcut>(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_E), this))
    , m_undoShortcut(std::make_unique<QShortcut>(QKeySequence::Undo, this))
{
    setWindowTitle(QStringLiteral("Pear Photos"));
    setWindowIcon(QIcon(QStringLiteral(":/icons/pearphotos.svg")));
    setMinimumSize(760, 480);

    // the workers (each in a thread of its own)
    const QString database = dataDirectory.isEmpty() ? LibraryStore::defaultPath()
                                                     : dataDirectory + QStringLiteral("/library.db");
    const QString cache = folderFor(dataDirectory, QStandardPaths::GenericCacheLocation, QString());
    // web version: the thumbnails are kept by the browser, originals and transfers only live in the tab
    const QString volatileCache = WebPlatform::isWeb() ? WebPlatform::temporaryDirectory() + QLatin1Char('/') : cache;
    m_scanner = std::make_unique<LibraryScanner>(database, useKeyring, dataDirectory);
    m_transfers =
        std::make_unique<TransferEngine>(database, volatileCache + QStringLiteral("work"), useKeyring, dataDirectory);
    m_transfers->setThumbnailDirectory(cache + QStringLiteral("thumbnails"));
    m_thumbnailLoader = std::make_unique<ThumbnailLoader>(database, cache + QStringLiteral("thumbnails"), useKeyring,
                                                          dataDirectory);
    m_originalLoader = std::make_unique<OriginalLoader>(database, volatileCache + QStringLiteral("originals"),
                                                        useKeyring, dataDirectory);
    m_originalLoader->setThumbnailDirectory(cache + QStringLiteral("thumbnails"));
    connect(m_scanThread.get(), &QThread::finished, m_scanner.get(), &LibraryScanner::releaseResources,
            Qt::DirectConnection);
    connect(m_transferThread.get(), &QThread::finished, m_transfers.get(), &TransferEngine::releaseResources,
            Qt::DirectConnection);
    connect(m_thumbnailThread.get(), &QThread::finished, m_thumbnailLoader.get(), &LoaderBase::releaseResources,
            Qt::DirectConnection);
    connect(m_originalThread.get(), &QThread::finished, m_originalLoader.get(), &LoaderBase::releaseResources,
            Qt::DirectConnection);
    startWorker(*m_scanThread, *m_scanner);
    startWorker(*m_transferThread, *m_transfers);
    startWorker(*m_thumbnailThread, *m_thumbnailLoader);
    startWorker(*m_originalThread, *m_originalLoader);

    connect(this, &MainWindow::refreshRequested, m_scanner.get(), &LibraryScanner::refresh);
    connect(m_scanner.get(), &LibraryScanner::started, this, &MainWindow::onScanStarted);
    connect(m_scanner.get(), &LibraryScanner::accountStarted, this, &MainWindow::onScanAccount);
    connect(m_scanner.get(), &LibraryScanner::accountProgress, this, &MainWindow::onScanProgress);
    connect(m_sidebar.get(), &Sidebar::statusClicked, this, &MainWindow::showActivity);
    connect(m_scanner.get(), &LibraryScanner::finished, this, &MainWindow::onScanFinished);
    connect(m_scanner.get(), &LibraryScanner::libraryChanged, this, &MainWindow::scheduleReload);

    connect(this, &MainWindow::moveRequested, m_transfers.get(), &TransferEngine::moveToNextcloud);
    connect(this, &MainWindow::importRequested, m_transfers.get(), &TransferEngine::importFiles);
    connect(this, &MainWindow::exportRequested, m_transfers.get(), &TransferEngine::exportItems);
    connect(this, &MainWindow::compareRequested, m_transfers.get(), &TransferEngine::compareItems);
    connect(this, &MainWindow::undoRequested, m_transfers.get(), &TransferEngine::undo);
    connect(this, &MainWindow::duplicateSearchRequested, m_transfers.get(), &TransferEngine::searchDuplicates);
    connect(m_transfers.get(), &TransferEngine::undoChanged, m_sidebar.get(), &Sidebar::setUndo);
    connect(this, &MainWindow::changeDatesRequested, m_transfers.get(), &TransferEngine::changeDates);
    connect(m_transfers.get(), &TransferEngine::compared, this, &MainWindow::onCompared);
    connect(this, &MainWindow::deleteRequested, m_transfers.get(), &TransferEngine::deleteItems);
    connect(this, &MainWindow::restoreRequested, m_transfers.get(), &TransferEngine::restoreItems);
    connect(this, &MainWindow::favoriteRequested, m_transfers.get(), &TransferEngine::setFavorite);
    connect(m_transfers.get(), &TransferEngine::started, this, &MainWindow::onTransferStarted);
    connect(m_transfers.get(), &TransferEngine::progress, this, &MainWindow::onTransferProgress);
    connect(m_transfers.get(), &TransferEngine::finished, this, &MainWindow::onTransferFinished);
    connect(m_transfers.get(), &TransferEngine::libraryChanged, this, &MainWindow::scheduleReload);
    connect(m_transfers.get(), &TransferEngine::exportFinished, this, &MainWindow::onExportFinished);
    m_filePicker = std::make_unique<WebFilePicker>();
    connect(m_filePicker.get(), &WebFilePicker::picked, this, &MainWindow::onFilesPicked);

    connect(m_thumbnails.get(), &ThumbnailCache::requested, m_thumbnailLoader.get(), &ThumbnailLoader::request);
    connect(m_thumbnailLoader.get(), &ThumbnailLoader::thumbnailReady, m_thumbnails.get(), &ThumbnailCache::store);
    connect(m_thumbnailLoader.get(), &ThumbnailLoader::dropped, m_thumbnails.get(), &ThumbnailCache::forget);
    connect(m_thumbnailLoader.get(), &ThumbnailLoader::durationFound, this, &MainWindow::onDurationFound);
    connect(this, &MainWindow::fingerprintsRequested, m_thumbnailLoader.get(), &ThumbnailLoader::fingerprint);
    connect(m_thumbnailLoader.get(), &ThumbnailLoader::fingerprintsReady, this, &MainWindow::scheduleReload);
    connect(this, &MainWindow::openRequested, m_originalLoader.get(), &OriginalLoader::open);
    connect(m_originalLoader.get(), &OriginalLoader::imageReady, this, &MainWindow::onImageReady);
    connect(m_originalLoader.get(), &OriginalLoader::videoReady, this, &MainWindow::onVideoReady);
    connect(m_originalLoader.get(), &OriginalLoader::failed, this, &MainWindow::onLoadFailed);
    connect(this, &MainWindow::locateRequested, m_originalLoader.get(), &OriginalLoader::locate);
    connect(m_originalLoader.get(), &OriginalLoader::located, this, &MainWindow::onLocated);
    connect(m_slideshow.get(), &SlideshowPage::stepRequested, this, &MainWindow::onSlideshowStep);
    connect(m_slideshow.get(), &SlideshowPage::endRequested, this, &MainWindow::endSlideshow);

    // layout: sidebar | (library / viewer); settings as a page of their own
    m_content->addWidget(m_library.get());
    m_content->addWidget(m_viewer.get());
    m_splitter->addWidget(m_sidebar.get());
    m_splitter->addWidget(m_content.get());
    m_splitter->setStretchFactor(0, 0);
    m_splitter->setStretchFactor(1, 1);
    m_splitter->setChildrenCollapsible(false);
    m_splitter->setHandleWidth(1);
    m_splitter->setSizes({270, 930}); // room for names, numbers and sizes
    m_stack->addWidget(m_splitter.get());
    m_stack->addWidget(m_settings.get());
    m_stack->addWidget(m_slideshow.get());
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->addWidget(m_stack.get());
    setLayout(m_layout.get());

    connect(m_sidebar.get(), &Sidebar::filterChanged, this, &MainWindow::onFilterChanged);
    connect(m_sidebar.get(), &Sidebar::itemsDropped, this, &MainWindow::onMove);
    connect(m_sidebar.get(), &Sidebar::filesDropped, this, &MainWindow::onFilesDroppedOnFolder);
    connect(m_sidebar.get(), &Sidebar::settingsRequested, this, &MainWindow::onShowSettings);
    connect(m_sidebar.get(), &Sidebar::refreshRequested, this, &MainWindow::refreshNow);
    connect(m_sidebar.get(), &Sidebar::undoRequested, this, &MainWindow::undoRequested);
    connect(m_sidebar.get(), &Sidebar::zoomInRequested, this, &MainWindow::zoomIn);
    connect(m_sidebar.get(), &Sidebar::zoomOutRequested, this, &MainWindow::zoomOut);
    connect(m_sidebar.get(), &Sidebar::cancelRequested, this, &MainWindow::onCancelTransfer);
    connect(m_sidebar.get(), &Sidebar::moreDuplicatesRequested, this, &MainWindow::onSearchMoreDuplicates);

    connect(m_library.get(), &LibraryView::openRequested, this, &MainWindow::onOpenItem);
    connect(m_library.get(), &LibraryView::slideshowRequested, this, &MainWindow::onSlideshowRequested);
    connect(m_library.get(), &LibraryView::propertiesRequested, this, &MainWindow::showProperties);
    connect(m_viewer.get(), &ViewerPage::slideshowRequested, this, &MainWindow::onSlideshowRequested);
    connect(m_viewer.get(), &ViewerPage::propertiesRequested, this, &MainWindow::showProperties);
    connect(m_library.get(), &LibraryView::favoriteRequested, this, &MainWindow::onFavorite);
    connect(m_library.get(), &LibraryView::deleteRequested, this, &MainWindow::onDelete);
    connect(m_library.get(), &LibraryView::restoreRequested, this, &MainWindow::onRestore);
    connect(m_library.get(), &LibraryView::mergeRequested, this, &MainWindow::onMerge);
    connect(m_library.get(), &LibraryView::compareRequested, this, &MainWindow::compareRequested);
    connect(m_library.get(), &LibraryView::moreDuplicatesRequested, this, &MainWindow::onSearchMoreDuplicates);
    connect(m_library.get(), &LibraryView::redateRequested, this, &MainWindow::onRedate);
    connect(m_library.get(), &LibraryView::exportRequested, this, &MainWindow::onExport);
    connect(m_library.get(), &LibraryView::moveRequested, this, &MainWindow::onMove);
    connect(m_library.get(), &LibraryView::importRequested, this, &MainWindow::onImport);
    connect(m_library.get(), &LibraryView::filesDropped, this, &MainWindow::onFilesDroppedOnGrid);
    connect(m_library.get(), &LibraryView::modeChanged, this, &MainWindow::onModeChanged);
    connect(m_library.get(), &LibraryView::gridSizeChanged, this, &MainWindow::onGridSizeChanged);

    connect(m_viewer.get(), &ViewerPage::backRequested, this, &MainWindow::onViewerBack);
    connect(m_viewer.get(), &ViewerPage::previousRequested, this, &MainWindow::onViewerPrevious);
    connect(m_viewer.get(), &ViewerPage::nextRequested, this, &MainWindow::onViewerNext);
    connect(m_viewer.get(), &ViewerPage::favoriteRequested, this, &MainWindow::onViewerFavorite);
    connect(m_viewer.get(), &ViewerPage::deleteRequested, this, &MainWindow::onViewerDelete);
    connect(m_viewer.get(), &ViewerPage::restoreRequested, this, &MainWindow::onViewerRestore);
    connect(m_viewer.get(), &ViewerPage::exportRequested, this, &MainWindow::onViewerExport);
    connect(m_viewer.get(), &ViewerPage::moveRequested, this, &MainWindow::onViewerMove);

    connect(m_settings.get(), &SettingsPage::backRequested, this, &MainWindow::onBackFromSettings);
    connect(m_settings.get(), &SettingsPage::accountsChanged, this, &MainWindow::onAccountsChanged);

    m_reloadTimer->setSingleShot(true);
    m_reloadTimer->setInterval(250);
    connect(m_reloadTimer.get(), &QTimer::timeout, this, &MainWindow::reload);
    m_refreshTimer->setInterval(AppSettings::syncIntervalMinutes() * 60 * 1000);
    connect(m_refreshTimer.get(), &QTimer::timeout, this, &MainWindow::refreshNow);
    m_restoreTimer.setInterval(50);
    connect(&m_restoreTimer, &QTimer::timeout, this, &MainWindow::onRestoreGridPosition);
    if (WebPlatform::isWeb()) {
        // the browser keeps index, settings and thumbnails only once they are saved into its IndexedDB
        m_persistTimer.setInterval(30000);
        connect(&m_persistTimer, &QTimer::timeout, this, &MainWindow::onPersist);
        m_persistTimer.start();
        adoptWebServer();
    }

    // the usual key combinations: Ctrl++ (also Ctrl+= without Shift), Ctrl+-, Ctrl+0
    m_zoomInShortcut->setKeys(uniqueKeys({QKeySequence(QKeySequence::ZoomIn), QKeySequence(Qt::CTRL | Qt::Key_Plus),
                                          QKeySequence(Qt::CTRL | Qt::Key_Equal)}));
    m_zoomOutShortcut->setKeys(uniqueKeys({QKeySequence(QKeySequence::ZoomOut), QKeySequence(Qt::CTRL | Qt::Key_Minus)}));
    connect(m_zoomInShortcut.get(), &QShortcut::activated, this, &MainWindow::zoomIn);
    connect(m_zoomOutShortcut.get(), &QShortcut::activated, this, &MainWindow::zoomOut);
    connect(m_zoomResetShortcut.get(), &QShortcut::activated, this, &MainWindow::zoomReset);
    connect(m_refreshShortcut.get(), &QShortcut::activated, this, &MainWindow::refreshNow);
    connect(m_refreshShortcut2.get(), &QShortcut::activated, this, &MainWindow::refreshNow);
    connect(m_deleteShortcut.get(), &QShortcut::activated, this, &MainWindow::onDeleteShortcut);
    connect(m_favoriteShortcut.get(), &QShortcut::activated, this, &MainWindow::onFavoriteShortcut);
    connect(m_importShortcut.get(), &QShortcut::activated, this, &MainWindow::onImport);
    connect(m_exportShortcut.get(), &QShortcut::activated, this, &MainWindow::onExportShortcut);
    connect(m_undoShortcut.get(), &QShortcut::activated, this, &MainWindow::undoRequested);

    m_zoomLevel = AppSettings::zoomLevel();
    applyZoom();
    m_library->setMode(LibraryView::Mode(AppSettings::viewMode()));
    const QByteArray geometry = AppSettings::windowGeometry();
    if (!geometry.isEmpty())
        restoreGeometry(geometry);
    else
        resize(1200, 780);
    const QByteArray splitter = AppSettings::splitterState();
    if (!splitter.isEmpty())
        m_splitter->restoreState(splitter);

    m_filter = MediaFilter::fromString(AppSettings::lastSelection());
    reload();
    m_sidebar->select(m_filter);
    m_filter = m_sidebar->currentFilter();
    reload();
    m_refreshTimer->start();
    if (m_accounts.isEmpty()) {
        m_sidebar->setStatus(tr("No account yet"), QString(), false);
        onShowSettings();
    } else {
        QTimer::singleShot(300, this, &MainWindow::refreshNow);
    }
}

// Web version: the Nextcloud is reached through the proxy next to the page. If the page has moved
// (another address or folder), the stored accounts are adapted.
void MainWindow::adoptWebServer()
{
    const QString server = WebPlatform::nextcloudUrl();
    const QList<Account> accounts = m_store->accounts();
    for (Account account : accounts) {
        if (account.isOnlineNextcloud() && account.serverUrl != server) {
            account.serverUrl = server;
            m_store->saveAccount(account);
        }
    }
}

// Stops the threads (each closes its connections in its own thread).
MainWindow::~MainWindow()
{
    m_refreshTimer->stop();
    m_reloadTimer->stop();
    m_transfers->requestCancel();
    // first ask all threads to stop (a running download ends at once), then wait for them
    m_scanThread->requestInterruption();
    m_transferThread->requestInterruption();
    m_thumbnailThread->requestInterruption();
    m_originalThread->requestInterruption();
    stopThread(*m_scanThread);
    stopThread(*m_transferThread);
    stopThread(*m_thumbnailThread);
    stopThread(*m_originalThread);
}

// The sidebar.
Sidebar &MainWindow::sidebar() { return *m_sidebar; }
// The library view.
LibraryView &MainWindow::library() { return *m_library; }
// The viewer page.
ViewerPage &MainWindow::viewer() { return *m_viewer; }
// The settings page.
SettingsPage &MainWindow::settings() { return *m_settings; }
// The index (UI thread connection).
LibraryStore &MainWindow::store() { return *m_store; }
// The thumbnails in memory.
ThumbnailCache &MainWindow::thumbnails() { return *m_thumbnails; }

// The current display size.
int MainWindow::zoomLevel() const
{
    return m_zoomLevel;
}

// Whether the viewer is shown.
bool MainWindow::isViewerShown() const
{
    return m_content->currentWidget() == m_viewer.get() && m_stack->currentWidget() == m_splitter.get();
}

// Whether the settings page is shown.
bool MainWindow::isSettingsShown() const
{
    return m_stack->currentWidget() == m_settings.get();
}

// Brings the window to the front.
void MainWindow::raiseWindow()
{
    if (isMinimized())
        showNormal();
    show();
    raise();
    activateWindow();
}

// Reads all accounts again (unless a refresh is running).
void MainWindow::refreshNow()
{
    m_thumbnails->retryFailed(); // missing previews are tried again right away
    if (m_scanning || m_accounts.isEmpty())
        return;
    m_scanning = true;
    emit refreshRequested();
}

// Larger display.
void MainWindow::zoomIn()
{
    if (m_zoomLevel >= 10)
        return;
    ++m_zoomLevel;
    applyZoom();
}

// Smaller display.
void MainWindow::zoomOut()
{
    if (m_zoomLevel <= -5)
        return;
    --m_zoomLevel;
    applyZoom();
}

// Normal display size.
void MainWindow::zoomReset()
{
    m_zoomLevel = 0;
    applyZoom();
}

// Scales the application font by 1.1^level (as Pear Calendar, Pear Remind
// and Pear Notes do) and the tiles of the grid by the same factor.
void MainWindow::applyZoom()
{
    m_zoomLevel = qBound(-5, m_zoomLevel, 10);
    const double factor = std::pow(1.1, m_zoomLevel);
    QFont font = QApplication::font();
    font.setPointSizeF(m_baseFontPointSize * factor);
    QApplication::setFont(font);
    m_sidebar->updateFonts();
    m_library->updateFonts();
    m_library->setGridSize(AppSettings::gridSize(), factor);
    m_viewer->updateFonts();
    m_settings->updateFonts();
    AppSettings::setZoomLevel(m_zoomLevel);
}

// The Nextcloud folders items can be moved or imported into.
QList<MoveTarget> MainWindow::moveTargets() const
{
    QList<MoveTarget> targets;
    for (const Account &account : m_accounts) {
        if (account.isICloud())
            continue;
        for (const PhotoFolder &folder : account.folders) {
            MoveTarget target;
            target.accountId = account.id;
            target.folder = Account::normalizePath(folder.remotePath);
            target.label = account.isLocal() ? tr("%1 (local folder)").arg(account.name)
                                             : tr("%1 (online) – %2").arg(account.name, folder.remotePath);
            targets.append(target);
        }
    }
    return targets;
}

// The heading of a sidebar entry.
QString MainWindow::scopeTitle(const MediaFilter &filter) const
{
    switch (filter.scope) {
    case MediaFilter::Scope::Library: return tr("Library");
    case MediaFilter::Scope::Favorites: return tr("Favorites");
    case MediaFilter::Scope::Videos: return tr("Videos");
    case MediaFilter::Scope::RecentlyDeleted: return tr("Recently Deleted");
    case MediaFilter::Scope::Duplicates: return tr("Duplicates");
    case MediaFilter::Scope::Account:
    case MediaFilter::Scope::Folder:
        for (const Account &account : m_accounts) {
            if (account.id == filter.accountId)
                return filter.scope == MediaFilter::Scope::Account || account.isLocal()
                    ? account.name
                    : PhotoFolder{filter.folder}.displayName();
        }
        break;
    }
    return tr("Library");
}

// Where an item is kept, as text.
QString MainWindow::sourceText(const MediaItem &item) const
{
    for (const Account &account : m_accounts) {
        if (account.id != item.accountId)
            continue;
        if (account.isICloud())
            return account.name + QStringLiteral(" (iCloud)");
        if (account.isLocal())
            return tr("Local Nextcloud folder \"%1\"").arg(account.name);
        QString text = tr("Nextcloud online \"%1\": %2").arg(account.name, item.deleted ? item.trashPath : item.key);
        if (item.deleted)
            text += QLatin1Char(' ') + tr("(trash bin)");
        return text;
    }
    return QString();
}

// Reads accounts, counts and items from the index again.
void MainWindow::reload()
{
    m_accounts = m_store->accounts();
    QList<SidebarEntry> entries;
    SidebarEntry header;
    header.header = true;
    header.title = tr("Photos");
    entries.append(header);
    const struct { MediaFilter::Scope scope; Theme::Glyph glyph; QString title; } fixed[] = {
        {MediaFilter::Scope::Library, Theme::Glyph::Library, tr("Library")},
        {MediaFilter::Scope::Favorites, Theme::Glyph::Heart, tr("Favorites")},
        {MediaFilter::Scope::Videos, Theme::Glyph::Video, tr("Videos")},
        {MediaFilter::Scope::Duplicates, Theme::Glyph::Duplicates, tr("Duplicates")},
        {MediaFilter::Scope::RecentlyDeleted, Theme::Glyph::Trash, tr("Recently Deleted")}};
    for (const auto &spec : fixed) {
        SidebarEntry entry;
        entry.filter.scope = spec.scope;
        entry.glyph = spec.glyph;
        entry.title = spec.title;
        if (spec.scope == MediaFilter::Scope::Duplicates) { // found by comparing: once for both numbers
            const QList<MediaItem> duplicates = m_store->media(entry.filter);
            entry.count = int(duplicates.size());
            entry.bytes = 0;
            for (const MediaItem &item : duplicates)
                entry.bytes += item.size;
        } else {
            entry.count = m_store->count(entry.filter);
            entry.bytes = m_store->bytes(entry.filter);
        }
        entries.append(entry);
    }
    // online accounts: a heading per account, its folders below
    for (const Account &account : m_accounts) {
        if (account.isLocal())
            continue;
        SidebarEntry accountHeader;
        accountHeader.header = true;
        accountHeader.title = account.name;
        entries.append(accountHeader);
        if (account.isICloud()) {
            SidebarEntry entry;
            entry.filter.scope = MediaFilter::Scope::Account;
            entry.filter.accountId = account.id;
            entry.glyph = Theme::Glyph::Cloud;
            entry.title = tr("iCloud Photos");
            entry.count = m_store->count(entry.filter);
            entry.bytes = m_store->bytes(entry.filter);
            entries.append(entry);
            continue;
        }
        for (const PhotoFolder &folder : account.folders) {
            SidebarEntry entry;
            entry.filter.scope = MediaFilter::Scope::Folder;
            entry.filter.accountId = account.id;
            entry.filter.folder = Account::normalizePath(folder.remotePath);
            entry.glyph = Theme::Glyph::Cloud;
            entry.title = folder.displayName();
            entry.count = m_store->count(entry.filter);
            entry.bytes = m_store->bytes(entry.filter);
            entry.dropTarget = true;
            entries.append(entry);
        }
    }
    // local Nextcloud folders: one heading for all of them
    bool localHeader = false;
    for (const Account &account : m_accounts) {
        if (!account.isLocal())
            continue;
        if (!localHeader) {
            SidebarEntry header;
            header.header = true;
            header.title = tr("Local Nextcloud Folders");
            entries.append(header);
            localHeader = true;
        }
        SidebarEntry entry;
        entry.filter.scope = MediaFilter::Scope::Folder;
        entry.filter.accountId = account.id;
        entry.filter.folder = account.localRoot();
        entry.glyph = Theme::Glyph::Folder;
        entry.title = account.name;
        entry.count = m_store->count(entry.filter);
        entry.bytes = m_store->bytes(entry.filter);
        entry.dropTarget = true;
        entries.append(entry);
    }
    m_sidebar->setEntries(entries);
    if (!(m_sidebar->currentFilter() == m_filter)) // the shown entry no longer exists
        m_filter = m_sidebar->currentFilter();

    const QList<MoveTarget> targets = moveTargets();
    QSet<QString> icloudAccounts;
    const QList<Account> accounts = m_store->accounts();
    for (const Account &account : accounts) {
        if (account.isICloud())
            icloudAccounts.insert(account.id);
    }
    m_library->setMoveTargets(targets, icloudAccounts);
    m_viewer->setMoveTargets(targets, icloudAccounts);
    m_library->setTitle(scopeTitle(m_filter));
    m_library->setScope(m_filter.scope == MediaFilter::Scope::RecentlyDeleted,
                        m_filter.scope == MediaFilter::Scope::Folder,
                        m_filter.scope == MediaFilter::Scope::Duplicates);
    m_viewer->setBackText(scopeTitle(m_filter));
    m_library->setItems(m_store->media(m_filter), true);

    // possible duplicates whose pictures are not compared yet: the thumbnail loader makes their
    // fingerprints in the background; then this runs again and shows the real duplicates
    const QList<qint64> unchecked = m_store->duplicatesToCheck();
    if (!unchecked.isEmpty())
        emit fingerprintsRequested(unchecked);

    // the viewer follows changes of the shown item (favorite, deleted, moved)
    if (isViewerShown()) {
        const int row = m_library->gridModel().rowOf(m_viewer->currentId());
        if (row < 0)
            onViewerBack();
        else
            m_viewerRow = row;
    }
}

// Reloads soon.
void MainWindow::scheduleReload()
{
    m_reloadTimer->start();
}

// Another sidebar entry was selected.
void MainWindow::onFilterChanged(const MediaFilter &filter)
{
    m_filter = filter;
    AppSettings::setLastSelection(filter.toString());
    if (isViewerShown())
        onViewerBack();
    m_library->setTitle(scopeTitle(filter));
    m_library->setScope(filter.scope == MediaFilter::Scope::RecentlyDeleted, filter.scope == MediaFilter::Scope::Folder,
                        filter.scope == MediaFilter::Scope::Duplicates);
    m_viewer->setBackText(scopeTitle(filter));
    m_library->setItems(m_store->media(filter), false);
}

// Shows an item large.
void MainWindow::onOpenItem(qint64 itemId)
{
    const int row = m_library->gridModel().rowOf(itemId);
    if (row < 0)
        return;
    m_content->setCurrentWidget(m_viewer.get());
    showViewerItem(row);
}

// Shows the item of a grid row in the viewer.
void MainWindow::showViewerItem(int row)
{
    const MediaItem item = m_library->gridModel().itemAt(row);
    if (item.id == 0)
        return;
    m_viewerRow = row;
    m_viewer->showItem(item, sourceText(item), row + 1, m_library->gridModel().rowCount());
    // the thumbnail is shown at once; the full photo replaces it when it is loaded
    const QPixmap thumbnail = m_thumbnails->pixmap(item);
    if (!thumbnail.isNull() && !item.isVideo())
        m_viewer->setImage(item.id, thumbnail.toImage());
    emit openRequested(item.id);
}

// Back from the viewer to the grid (the item stays selected and visible).
void MainWindow::onViewerBack()
{
    m_viewer->stopVideo();
    const qint64 id = m_viewer->currentId();
    m_content->setCurrentWidget(m_library.get());
    m_library->selectIds({id});
    m_library->revealItem(id);
    m_library->gridView().setFocus();
}

// The previous item.
void MainWindow::onViewerPrevious()
{
    if (m_viewerRow > 0)
        showViewerItem(m_viewerRow - 1);
}

// The next item.
void MainWindow::onViewerNext()
{
    if (m_viewerRow + 1 < m_library->gridModel().rowCount())
        showViewerItem(m_viewerRow + 1);
}

// The full photo of an item is loaded.
void MainWindow::onImageReady(qint64 itemId, const QImage &image)
{
    if (isSlideshowShown())
        m_slideshow->setImage(itemId, image);
    else
        m_viewer->setImage(itemId, image);
}

// The video file of an item is ready.
void MainWindow::onVideoReady(qint64 itemId, const QString &path)
{
    if (isSlideshowShown())
        m_slideshow->setVideo(itemId, path);
    else
        m_viewer->setVideo(itemId, path);
}

// Loading an item failed.
void MainWindow::onLoadFailed(qint64 itemId, const QString &error)
{
    if (isSlideshowShown())
        m_slideshow->setFailed(itemId, error);
    else
        m_viewer->setFailed(itemId, error);
}

// Whether the slide show is shown.
bool MainWindow::isSlideshowShown() const
{
    return m_stack->currentWidget() == m_slideshow.get();
}

// The slide show page.
SlideshowPage &MainWindow::slideshow()
{
    return *m_slideshow;
}

// Whether a properties dialog is open.
bool MainWindow::isPropertiesShown() const
{
    return m_properties && m_properties->isVisible();
}

// The last properties dialog (only after showProperties()).
PropertiesDialog &MainWindow::properties()
{
    return *m_properties;
}

// "Slide Show ...".
void MainWindow::onSlideshowRequested()
{
    if (m_library->gridModel().rowCount() == 0 || isSlideshowShown())
        return;
    m_slideshowDialog = std::make_unique<SlideshowDialog>(this);
    connect(m_slideshowDialog.get(), &QDialog::accepted, this, &MainWindow::onSlideshowDialogAccepted);
    m_slideshowDialog->open();
}

// The slide show dialog was confirmed.
void MainWindow::onSlideshowDialogAccepted()
{
    if (m_slideshowDialog)
        startSlideshow(m_slideshowDialog->options());
}

// Starts a slide show.
void MainWindow::startSlideshow(const SlideshowOptions &options)
{
    const int count = m_library->gridModel().rowCount();
    if (count == 0 || isSlideshowShown())
        return;
    int row = -1;
    m_slideshowFromViewer = isViewerShown();
    if (m_slideshowFromViewer) {
        row = m_library->gridModel().rowOf(m_viewer->currentId());
        m_viewer->stopVideo();
    } else {
        const QList<qint64> selected = m_library->selectedIds();
        if (!selected.isEmpty())
            row = m_library->gridModel().rowOf(selected.first());
    }
    if (row < 0) // nothing chosen: from the first medium in the direction of the show
        row = options.backward ? count - 1 : 0;
    m_slideshowStartId = m_library->gridModel().itemAt(row).id;
    rememberGridPosition();
    m_stateBeforeSlideshow = windowState();
    setShortcutsEnabled(false);
    m_stack->setCurrentWidget(m_slideshow.get());
    m_slideshow->start(options);
    showFullScreen(); // the window itself: no second window
    showSlideshowItem(row);
    m_slideshow->setFocus();
}

// Shows the item of a grid row in the slide show.
void MainWindow::showSlideshowItem(int row)
{
    const MediaItem item = m_library->gridModel().itemAt(row);
    if (item.id == 0)
        return;
    const QPixmap thumbnail = m_thumbnails->pixmap(item);
    m_slideshow->showItem(item, item.isVideo() ? QImage() : thumbnail.toImage());
    emit openRequested(item.id);
}

// The slide show wants the next or previous item.
void MainWindow::onSlideshowStep(int step)
{
    if (!isSlideshowShown())
        return;
    const int row = m_library->gridModel().rowOf(m_slideshow->currentId()); // the grid may have changed
    const int next = row + (m_slideshow->options().backward ? -step : step);
    if (row < 0 || next < 0 || next >= m_library->gridModel().rowCount()) {
        if (m_slideshow->options().automatic && step > 0)
            endSlideshow(); // at the end
        return;
    }
    showSlideshowItem(next);
}

// Ends the slide show.
void MainWindow::endSlideshow()
{
    if (!isSlideshowShown())
        return;
    m_slideshow->stop();
    m_stack->setCurrentWidget(m_splitter.get());
    setWindowState(m_stateBeforeSlideshow);
    setShortcutsEnabled(true);
    const int row = m_library->gridModel().rowOf(m_slideshowStartId);
    if (m_slideshowFromViewer && row >= 0) { // back to the medium the show was started with
        m_content->setCurrentWidget(m_viewer.get());
        showViewerItem(row);
        return;
    }
    // back to the grid exactly as it was: selection, current medium, scroll position
    m_content->setCurrentWidget(m_library.get());
    GridView &grid = m_library->gridView();
    const int current = m_library->gridModel().rowOf(m_currentBeforeSlideshow);
    if (current >= 0)
        grid.selectionModel()->setCurrentIndex(m_library->gridModel().index(current), QItemSelectionModel::NoUpdate);
    m_library->selectIds(m_selectionBeforeSlideshow);
    grid.setFocus();
    m_restoredSize = QSize();
    m_restoreTicks = 0;
    onRestoreGridPosition();
    m_restoreTimer.start();
}

// Notes where the grid stands: selection, current medium and the topmost visible medium.
void MainWindow::rememberGridPosition()
{
    GridView &grid = m_library->gridView();
    m_selectionBeforeSlideshow = m_library->selectedIds();
    m_currentBeforeSlideshow = m_library->gridModel().itemAt(grid.currentIndex().row()).id;
    m_anchorId = 0;
    m_anchorOffset = 0;
    const QRect area = grid.viewport()->rect();
    for (int y = 0; y < area.height() && m_anchorId == 0; y += 4) {
        for (int x = 4; x < area.width(); x += qMax(8, area.width() / 8)) {
            const QModelIndex index = grid.indexAt(QPoint(x, y));
            if (index.isValid()) {
                m_anchorId = m_library->gridModel().itemAt(index.row()).id;
                m_anchorOffset = grid.visualRect(index).top();
                break;
            }
        }
    }
}

// Puts the grid back to where the slide show was started.
void MainWindow::onRestoreGridPosition()
{
    if (++m_restoreTicks > 20) // the window has had its old size for long enough
        m_restoreTimer.stop();
    GridView &grid = m_library->gridView();
    const QSize size = grid.viewport()->size();
    if (size == m_restoredSize || isSlideshowShown())
        return; // the user may scroll meanwhile: only after a change of size
    m_restoredSize = size;
    const int row = m_library->gridModel().rowOf(m_anchorId);
    if (row < 0)
        return;
    grid.scrollTo(m_library->gridModel().index(row), QAbstractItemView::PositionAtTop);
    const int top = grid.visualRect(m_library->gridModel().index(row)).top();
    grid.verticalScrollBar()->setValue(grid.verticalScrollBar()->value() + top - m_anchorOffset);
}

// Switches the shortcuts of the window on or off.
void MainWindow::setShortcutsEnabled(bool enabled)
{
    m_refreshShortcut->setEnabled(enabled);
    m_refreshShortcut2->setEnabled(enabled);
    m_zoomInShortcut->setEnabled(enabled);
    m_zoomOutShortcut->setEnabled(enabled);
    m_zoomResetShortcut->setEnabled(enabled);
    m_deleteShortcut->setEnabled(enabled);
    m_favoriteShortcut->setEnabled(enabled);
    m_importShortcut->setEnabled(enabled);
    m_exportShortcut->setEnabled(enabled);
    m_undoShortcut->setEnabled(enabled);
}

// Shows the properties of an item.
void MainWindow::showProperties(qint64 itemId)
{
    const MediaItem item = m_store->item(itemId);
    if (item.id == 0)
        return;
    QSize dimensions(item.width, item.height);
    if (dimensions.isEmpty()) {
        bool known = false;
        const PhotoMeta meta = m_store->photoMeta(item.cacheKey(), known); // from the server or the file head
        dimensions = QSize(meta.width, meta.height);
    }
    if (dimensions.isEmpty() && !item.isVideo() && !item.localPath.isEmpty())
        dimensions = QImageReader(item.localPath).size();
    if (dimensions.isEmpty() && isViewerShown() && m_viewer->currentId() == itemId)
        dimensions = m_viewer->shownSize();
    m_properties = std::make_unique<PropertiesDialog>(item, dimensions, this);
    m_properties->open();
    emit locateRequested(itemId);
}

// Where an item was taken.
void MainWindow::onLocated(qint64 itemId, bool found, double latitude, double longitude, const QString &error)
{
    if (m_properties && m_properties->itemId() == itemId)
        m_properties->setLocation(found, latitude, longitude, error);
}

// Favorite in the viewer.
void MainWindow::onViewerFavorite(qint64 itemId, bool favorite)
{
    onFavorite({itemId}, favorite);
}

// Delete in the viewer: the next item is shown.
void MainWindow::onViewerDelete(qint64 itemId)
{
    ask(deleteQuestion(1), Question::ViewerDelete, {itemId});
}

// Restore in the viewer.
void MainWindow::onViewerRestore(qint64 itemId)
{
    onRestore({itemId});
}

// Export in the viewer.
void MainWindow::onViewerExport(qint64 itemId)
{
    onExport({itemId});
}

// Move in the viewer: the next item is shown.
void MainWindow::onViewerMove(qint64 itemId, const QString &accountId, const QString &folder)
{
    onMove({itemId}, accountId, folder);
}

// A refresh began.
void MainWindow::onScanStarted()
{
    m_scanning = true;
    if (!m_transferring)
        m_sidebar->setStatus(tr("Refreshing ..."), QString(), false);
}

// An account is being read.
void MainWindow::onScanAccount(const QString &accountName)
{
    if (!m_transferring)
        m_sidebar->setStatus(tr("Reading %1 ...").arg(accountName), QString(), false);
}

// Progress while an account is read.
void MainWindow::onScanProgress(const QString &accountName, int folders, int files)
{
    if (!m_transferring)
        m_sidebar->setStatus(tr("Reading %1: %2, %3 ...")
                                 .arg(accountName, tr("%n folder(s)", nullptr, folders),
                                      tr("%n file(s)", nullptr, files)),
                             QString(), false);
}

// Shows what is going on (activity log).
void MainWindow::showActivity()
{
    if (!m_activity)
        m_activity = std::make_unique<ActivityDialog>(this);
    m_activity->refresh();
    m_activity->show();
    m_activity->raise();
    m_activity->activateWindow();
}

// Whether the activity log was opened.
bool MainWindow::hasActivity() const
{
    return bool(m_activity);
}

// The activity log.
ActivityDialog &MainWindow::activity()
{
    return *m_activity;
}

// The refresh ended.
void MainWindow::onScanFinished(const QStringList &errors)
{
    m_scanning = false;
    scheduleReload();
    m_thumbnails->retryFailed(); // e.g. iCloud session renewed or server back
    m_lastScanError = errors.join(QLatin1Char('\n'));
    if (m_transferring)
        return;
    if (errors.isEmpty())
        m_sidebar->setStatus(tr("Updated %1").arg(QLocale().toString(QTime::currentTime(), QLocale::ShortFormat)),
                             QString(), false);
    else
        m_sidebar->setStatus(tr("Not all accounts could be read."), m_lastScanError, true);
}

// The length of a Nextcloud video became known: its tile shows it.
void MainWindow::onDurationFound(qint64 itemId, double seconds)
{
    m_library->gridModel().setDuration(itemId, seconds);
}

// A transfer job began.
void MainWindow::onTransferStarted(const QString &text)
{
    m_transferring = true;
    m_sidebar->setStatus(text, QString(), false);
    m_sidebar->setProgress(0, -1);
}

// Progress of a transfer job.
void MainWindow::onTransferProgress(int done, int total, const QString &text)
{
    if (!m_transferring)
        return;
    if (total > 0) {
        m_sidebar->setProgress(done, total);
        if (!text.isEmpty())
            m_sidebar->setStatus(tr("%1 of %2: %3").arg(qMin(done + 1, total)).arg(total).arg(text), QString(), false);
    } else if (!text.isEmpty()) {
        m_sidebar->setStatus(text, QString(), false);
    }
}

// A transfer job ended.
void MainWindow::onTransferFinished(const QString &summary, const QStringList &errors)
{
    m_transferring = false;
    m_sidebar->setProgress(0, 0);
    m_sidebar->setStatus(summary, errors.join(QLatin1Char('\n')), !errors.isEmpty());
    scheduleReload();
    if (!errors.isEmpty()) {
        inform(QMessageBox::Warning, QStringLiteral("Pear Photos"),
               summary.isEmpty() ? tr("Not everything worked.") : summary,
               tr("%n item(s) could not be processed.", nullptr, int(errors.size())), errors.join(QLatin1Char('\n')));
    }
    if (WebPlatform::isWeb())
        onPersist();
}

// Stops the running transfer after the current item.
void MainWindow::onCancelTransfer()
{
    m_transfers->requestCancel();
    m_sidebar->setStatus(tr("Stopping after the current item ..."), QString(), false);
}

// Marks items as favorite or not (shown at once, stored in the background).
void MainWindow::onFavorite(const QList<qint64> &ids, bool favorite)
{
    emit favoriteRequested(ids, favorite);
}

// The question before items are deleted.
std::unique_ptr<QMessageBox> MainWindow::deleteQuestion(int count)
{
    return std::make_unique<QMessageBox>(
        QMessageBox::Question, tr("Delete"),
        tr("Move %n item(s) to \"Recently Deleted\"? iCloud keeps deleted items for 30 days, Nextcloud keeps them "
           "in its trash bin.", nullptr, count),
        QMessageBox::Yes | QMessageBox::No, this);
}

// Deletes items (into "Recently Deleted") after asking.
void MainWindow::onDelete(const QList<qint64> &ids)
{
    if (!ids.isEmpty())
        ask(deleteQuestion(int(ids.size())), Question::Delete, ids);
}

// Asks a question without waiting.
void MainWindow::ask(std::unique_ptr<QMessageBox> box, Question question, const QList<qint64> &ids)
{
    if (m_question)
        m_question->hide(); // an older question is dropped
    m_question = std::move(box);
    m_pendingQuestion = question;
    m_questionIds = ids;
    connect(m_question.get(), &QMessageBox::finished, this, &MainWindow::onQuestionAnswered);
    m_question->open();
}

// The answer to the open question.
void MainWindow::onQuestionAnswered()
{
    const Question question = m_pendingQuestion;
    m_pendingQuestion = Question::None; // answered once
    if (!m_question || question == Question::None
        || m_question->standardButton(m_question->clickedButton()) != QMessageBox::Yes)
        return;
    const QList<qint64> ids = m_questionIds;
    switch (question) {
    case Question::Delete:
    case Question::Merge:
        emit deleteRequested(ids);
        break;
    case Question::ViewerDelete:
        emit deleteRequested(ids);
        if (isViewerShown() && !ids.isEmpty() && m_viewer->currentId() == ids.first()) {
            if (m_viewerRow + 1 < m_library->gridModel().rowCount())
                showViewerItem(m_viewerRow + 1);
            else
                onViewerBack();
        }
        break;
    case Question::MoreDuplicates:
        emit duplicateSearchRequested();
        break;
    case Question::None:
        break;
    }
}

// Shows a message without waiting for it to be closed.
void MainWindow::inform(QMessageBox::Icon icon, const QString &title, const QString &text, const QString &informative,
                        const QString &details)
{
    if (m_message)
        m_message->hide();
    m_message = std::make_unique<QMessageBox>(icon, title, text, QMessageBox::Ok, this);
    if (!informative.isEmpty())
        m_message->setInformativeText(informative);
    if (!details.isEmpty())
        m_message->setDetailedText(details);
    m_message->open();
}

// Whether a question was asked.
bool MainWindow::hasQuestion() const
{
    return bool(m_question);
}

// The last question.
QMessageBox &MainWindow::question()
{
    return *m_question;
}

// Whether a message was shown.
bool MainWindow::hasMessage() const
{
    return bool(m_message);
}

// The last message.
QMessageBox &MainWindow::message()
{
    return *m_message;
}

// Whether the date dialog was opened.
bool MainWindow::hasRedateDialog() const
{
    return bool(m_redateDialog);
}

// The last date dialog.
RedateDialog &MainWindow::redateDialog()
{
    return *m_redateDialog;
}

// Whether the slide show dialog was opened.
bool MainWindow::hasSlideshowDialog() const
{
    return bool(m_slideshowDialog);
}

// The last slide show dialog.
SlideshowDialog &MainWindow::slideshowDialog()
{
    return *m_slideshowDialog;
}

// Keeps the best copy of each group of duplicates and deletes the others.
void MainWindow::onMerge(const QList<qint64> &ids)
{
    QSet<QString> icloudAccounts;
    for (const Account &account : std::as_const(m_accounts)) {
        if (account.isICloud())
            icloudAccounts.insert(account.id);
    }
    const QList<QList<MediaItem>> groups = m_store->duplicateGroups(icloudAccounts);
    const QSet<qint64> wanted(ids.cbegin(), ids.cend());
    QList<qint64> doomed;
    int merged = 0;
    for (const QList<MediaItem> &group : groups) {
        bool touched = false;
        for (const MediaItem &item : group)
            touched = touched || wanted.contains(item.id);
        if (!touched)
            continue;
        ++merged;
        for (int i = 1; i < group.size(); ++i) // the first one is kept
            doomed.append(group.at(i).id);
    }
    if (doomed.isEmpty())
        return;
    ask(std::make_unique<QMessageBox>(
            QMessageBox::Question, tr("Merge"),
            tr("Keep the best copy of %n photo(s) or video(s) and move the other copies to \"Recently Deleted\"? "
               "The best copy is the one with the most pixels, then the one in Nextcloud, then the largest file.",
               nullptr, merged)
                + QStringLiteral("\n\n") + tr("%n copy(ies) will be deleted.", nullptr, int(doomed.size())),
            QMessageBox::Yes | QMessageBox::No, this),
        Question::Merge, doomed);
}

// "Change Date and Time".
void MainWindow::onRedate(const QList<qint64> &ids)
{
    QList<MediaItem> items;
    for (const qint64 id : ids) {
        const MediaItem item = m_store->item(id);
        if (item.id != 0 && !item.deleted && !m_store->account(item.accountId).isICloud())
            items.append(item);
    }
    if (items.isEmpty())
        return;
    MediaItem earliest = items.first();
    for (const MediaItem &item : std::as_const(items)) {
        if (item.created < earliest.created)
            earliest = item;
    }
    m_redateItems = items;
    m_redateEarliest = earliest;
    m_redateDialog = std::make_unique<RedateDialog>(
        items.size() == 1 ? tr("New date and time of %1:").arg(earliest.fileName)
                          : tr("New date and time of the earliest of the %n item(s) (%1). The others are moved by "
                               "the same amount, so their order stays.", nullptr, int(items.size()))
                                .arg(earliest.fileName),
        earliest.created.toLocalTime(), this);
    connect(m_redateDialog.get(), &QDialog::accepted, this, &MainWindow::onRedateAccepted);
    m_redateDialog->open();
}

// The date dialog was confirmed.
void MainWindow::onRedateAccepted()
{
    if (!m_redateDialog || m_redateItems.isEmpty())
        return;
    const qint64 shift = m_redateEarliest.created.secsTo(m_redateDialog->dateTime());
    if (shift == 0)
        return;
    QList<qint64> changedIds;
    QList<qint64> seconds;
    for (const MediaItem &item : std::as_const(m_redateItems)) {
        changedIds.append(item.id);
        seconds.append(item.created.toSecsSinceEpoch() + shift);
    }
    emit changeDatesRequested(changedIds, seconds);
}

// "Search for More Duplicates (slow)".
void MainWindow::onSearchMoreDuplicates()
{
    const QString title = tr("Search for More Duplicates");
    const QList<MediaItem> items = m_store->nextcloudMedia();
    const int count = int(items.size());
    if (count < 2) {
        inform(QMessageBox::Information, title, tr("There are not enough photos and videos in Nextcloud to compare."));
        return;
    }
    const QSet<QString> examinedKeys = m_store->examinedKeys();
    QList<bool> examined;
    int fresh = 0;
    for (const MediaItem &item : items) {
        examined.append(DuplicateScan::isExamined(examinedKeys, item));
        if (!examined.last())
            ++fresh;
    }
    const QList<int> windows = DuplicateScan::pendingWindows(examined);
    if (windows.isEmpty()) {
        inform(QMessageBox::Information, title,
               tr("All %n photo(s) and video(s) in Nextcloud have been examined already. Media added "
                  "later are examined next time, together with their 50 neighbours on each side.",
                  nullptr, count));
        return;
    }
    int load = 0; // the media of the windows still to examine
    int covered = 0;
    for (const int start : windows) {
        const int end = DuplicateScan::windowEnd(start, count);
        load += end - qMax(start, covered);
        covered = end;
    }
    std::unique_ptr<QMessageBox> box = std::make_unique<QMessageBox>(QMessageBox::Question, title,
                    tr("Pear Photos compares the %n photo(s) and video(s) in Nextcloud exactly and pairwise, from the "
                       "oldest on: 50 at a time, moving on by 10 (media 1-50, 11-60, 21-70 and so on). So copies are "
                       "found also when their dates differ.",
                       nullptr, count),
                    QMessageBox::Yes | QMessageBox::Cancel, this);
    box->setInformativeText(
        tr("%n of them are not examined yet.", nullptr, fresh) + QLatin1Char(' ')
        + tr("Up to %1 media are examined. Photos are first told apart by their metadata (time taken, camera, "
             "proportions: from the Nextcloud server or the first kilobytes of the file); only suspected pairs are "
             "compared by their pictures, loaded once if they are not on this computer. Videos of about the same "
             "length are loaded completely. That can take a while.")
              .arg(load)
        + QStringLiteral("\n\n")
        + tr("You can go on working and stop the search at any time with the button next to the progress bar. "
             "Examined ranges are remembered: next time the search goes on there, and around new media only the 50 "
             "media before and after them are examined again. Copies found appear under \"Duplicates\"."));
    box->button(QMessageBox::Yes)->setText(tr("Search"));
    box->setDefaultButton(QMessageBox::Yes);
    ask(std::move(box), Question::MoreDuplicates, QList<qint64>());
}

// The result of "Compare Selected".
void MainWindow::onCompared(const QList<qint64> &ids, const QList<int> &groups, const QStringList &errors)
{
    QSet<QString> icloudAccounts;
    for (const Account &account : std::as_const(m_accounts)) {
        if (account.isICloud())
            icloudAccounts.insert(account.id);
    }
    QHash<int, QList<MediaItem>> byGroup;
    for (int i = 0; i < ids.size() && i < groups.size(); ++i) {
        const MediaItem item = m_store->item(ids.at(i));
        if (groups.at(i) >= 0 && item.id != 0)
            byGroup[groups.at(i)].append(item);
    }
    QList<qint64> copies;
    for (const QList<MediaItem> &group : std::as_const(byGroup)) {
        MediaItem best = group.first();
        for (const MediaItem &item : group) {
            if (Duplicates::better(item, best, icloudAccounts))
                best = item;
        }
        for (const MediaItem &item : group) {
            if (item.id != best.id)
                copies.append(item.id);
        }
    }
    const int compared = int(ids.size()) + int(errors.size());
    if (copies.isEmpty()) {
        inform(QMessageBox::Information, tr("Compare Selected"),
               tr("None of the %n compared item(s) is a copy of another one.", nullptr, compared));
        return;
    }
    m_library->selectIds(copies);
    inform(
        QMessageBox::Information, tr("Compare Selected"),
        tr("%n copy(ies) found and selected.", nullptr, int(copies.size())) + QStringLiteral(" ")
            + tr("Of each photo or video the best copy (most pixels, then the one in Nextcloud, then the largest "
                 "file) stays unselected. Press Delete to move the selected copies to \"Recently Deleted\"."));
}

// Restores items.
void MainWindow::onRestore(const QList<qint64> &ids)
{
    if (ids.isEmpty())
        return;
    emit restoreRequested(ids);
    QTimer::singleShot(1500, this, &MainWindow::refreshNow); // restored Nextcloud files appear after a refresh
}

// Exports items into a folder on the disk.
void MainWindow::onExport(const QList<qint64> &ids)
{
    if (ids.isEmpty())
        return;
#ifdef Q_OS_WASM
    // in the browser: into a folder in the memory of the tab, then offered as downloads
    const QString folder = WebPlatform::temporaryDirectory() + QStringLiteral("/export-") + QString::number(++m_exportCount);
    QDir().mkpath(folder);
    emit exportRequested(ids, folder);
    return;
#endif
    const QString directory = QFileDialog::getExistingDirectory(this, tr("Export to"), AppSettings::lastExportDirectory());
    if (directory.isEmpty())
        return;
    AppSettings::setLastExportDirectory(directory);
    emit exportRequested(ids, directory);
}

// Moves items into a Nextcloud folder.
void MainWindow::onMove(const QList<qint64> &ids, const QString &accountId, const QString &folder)
{
    if (ids.isEmpty() || accountId.isEmpty())
        return;
    // only media in iCloud are moved (also when dragged onto a folder)
    QList<qint64> movable;
    for (const qint64 id : ids) {
        const MediaItem item = m_store->item(id);
        if (item.id != 0 && !item.deleted && m_store->account(item.accountId).isICloud())
            movable.append(id);
    }
    if (movable.isEmpty()) {
        m_sidebar->setStatus(tr("Only media in iCloud can be moved to Nextcloud."), QString(), true);
        return;
    }
    emit moveRequested(movable, accountId, folder);
}

// Finds the Nextcloud folder to import files into.
void MainWindow::chooseImportTarget(const QStringList &files)
{
    m_importFiles = files;
    if (m_filter.scope == MediaFilter::Scope::Folder) {
        MoveTarget current;
        current.accountId = m_filter.accountId;
        current.folder = m_filter.folder;
        importInto(current, files);
        return;
    }
    m_importTargets = moveTargets();
    if (m_importTargets.isEmpty()) {
        inform(QMessageBox::Information, tr("Import"), tr("Please set up a Nextcloud folder in the settings first."));
        return;
    }
    if (m_importTargets.size() == 1) {
        importInto(m_importTargets.first(), files);
        return;
    }
    m_importMenu = std::make_unique<QMenu>(this);
    m_importMenu->addSection(tr("Import into"));
    for (int i = 0; i < m_importTargets.size(); ++i)
        m_importMenu->addAction(Theme::icon(Theme::Glyph::Folder, Theme::pearGreen()), m_importTargets.at(i).label)
            ->setData(i);
    connect(m_importMenu.get(), &QMenu::triggered, this, &MainWindow::onImportTargetChosen);
    m_importMenu->popup(QCursor::pos());
}

// A folder to import into was chosen in the menu.
void MainWindow::onImportTargetChosen(QAction *action)
{
    const int index = action->data().toInt();
    if (index >= 0 && index < m_importTargets.size())
        importInto(m_importTargets.at(index), m_importFiles);
}

// Imports files into a Nextcloud folder; without files the user chooses them first.
void MainWindow::importInto(const MoveTarget &target, const QStringList &files)
{
    if (target.accountId.isEmpty())
        return;
    if (!files.isEmpty()) {
        emit importRequested(files, target.accountId, target.folder);
        return;
    }
    m_importTarget = target;
#ifdef Q_OS_WASM
    m_filePicker->pick(WebPlatform::temporaryDirectory() + QStringLiteral("/import"), this);
#else
    const QStringList chosen = QFileDialog::getOpenFileNames(
        this, tr("Import Photos and Videos"), QStandardPaths::writableLocation(QStandardPaths::PicturesLocation),
        tr("Photos and videos (*.jpg *.jpeg *.png *.heic *.heif *.gif *.webp *.tif *.tiff *.dng *.mov *.mp4 *.m4v "
           "*.3gp *.avi *.mkv *.webm *.JPG *.JPEG *.PNG *.HEIC *.MOV *.MP4);;All files (*)"));
    if (!chosen.isEmpty())
        onFilesPicked(chosen);
#endif
}

// The files to import were chosen.
void MainWindow::onFilesPicked(const QStringList &files)
{
    if (!files.isEmpty() && !m_importTarget.accountId.isEmpty())
        emit importRequested(files, m_importTarget.accountId, m_importTarget.folder);
}

// Imports files chosen by the user.
void MainWindow::onImport()
{
    chooseImportTarget(QStringList());
}

// Files were dropped onto the grid.
void MainWindow::onFilesDroppedOnGrid(const QStringList &files)
{
    if (!files.isEmpty())
        chooseImportTarget(files);
}

// An export is done: the web version offers the files as downloads.
void MainWindow::onExportFinished(const QString &directory)
{
#ifdef Q_OS_WASM
    const QFileInfoList files = QDir(directory).entryInfoList(QDir::Files, QDir::Name);
    for (const QFileInfo &file : files)
        WebPlatform::offerDownload(file.absoluteFilePath(), file.fileName());
    QDir(directory).removeRecursively();
#else
    Q_UNUSED(directory)
#endif
}

// Web version: saves index, settings and thumbnails in the browser.
void MainWindow::onPersist()
{
    WebPlatform::persist();
}

// Files were dropped onto a folder in the sidebar.
void MainWindow::onFilesDroppedOnFolder(const QStringList &files, const QString &accountId, const QString &folder)
{
    emit importRequested(files, accountId, folder);
}

// Shows the settings page.
void MainWindow::onShowSettings()
{
    m_viewer->stopVideo();
    m_settings->reload();
    m_stack->setCurrentWidget(m_settings.get());
}

// Back from the settings.
void MainWindow::onBackFromSettings()
{
    m_stack->setCurrentWidget(m_splitter.get());
    m_refreshTimer->setInterval(AppSettings::syncIntervalMinutes() * 60 * 1000);
    reload();
    refreshNow();
}

// An account or folder was added or removed.
void MainWindow::onAccountsChanged()
{
    // an iCloud account may have been signed in again: all threads take the new session
    const QList<Account> accounts = m_store->accounts();
    for (const Account &account : accounts) {
        if (account.isICloud())
            AccountConnections::resetSharedSession(account.id);
    }
    m_thumbnails->clear();
    reload();
    if (m_scanning)
        QTimer::singleShot(3000, this, &MainWindow::refreshNow);
    else
        refreshNow();
}

// Remembers the view of the library.
void MainWindow::onModeChanged(int mode)
{
    AppSettings::setViewMode(mode);
}

// Remembers the tile size.
void MainWindow::onGridSizeChanged(int size)
{
    AppSettings::setGridSize(size);
}

// Delete key in the grid.
void MainWindow::onDeleteShortcut()
{
    if (isViewerShown() || isSettingsShown())
        return;
    if (m_filter.scope == MediaFilter::Scope::RecentlyDeleted)
        return;
    onDelete(m_library->selectedIds());
}

// "." in the grid: favorite on/off.
void MainWindow::onFavoriteShortcut()
{
    if (isViewerShown() || isSettingsShown())
        return;
    const QList<qint64> ids = m_library->selectedIds();
    bool all = !ids.isEmpty();
    for (const qint64 id : ids)
        all = all && m_library->gridModel().itemAt(m_library->gridModel().rowOf(id)).favorite;
    if (!ids.isEmpty())
        onFavorite(ids, !all);
}

// Ctrl+Shift+E: export the selection.
void MainWindow::onExportShortcut()
{
    if (isViewerShown())
        onExport({m_viewer->currentId()});
    else if (!isSettingsShown())
        onExport(m_library->selectedIds());
}

// Saves the window state; the program ends with the window.
void MainWindow::closeEvent(QCloseEvent *event)
{
    m_viewer->stopVideo();
    AppSettings::setWindowGeometry(saveGeometry());
    AppSettings::setSplitterState(m_splitter->saveState());
    AppSettings::setLastSelection(m_filter.toString());
    event->accept();
}
