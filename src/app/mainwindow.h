#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "gridmodels.h"
#include "libraryview.h"
#include "activitydialog.h"
#include "propertiesdialog.h"
#include "redatedialog.h"
#include "settingspage.h"
#include "sidebar.h"
#include "slideshow.h"
#include "storage/credentialstore.h"
#include "storage/librarystore.h"
#include "sync/libraryscanner.h"
#include "sync/medialoader.h"
#include "transfer/transferengine.h"
#include "viewerpage.h"
#include "webfilepicker.h"
#include <QHBoxLayout>
#include <QMenu>
#include <QMessageBox>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>
#include <QThread>
#include <QTimer>
#include <QWidget>
#include <memory>

// The one and only window of Pear Photos: sidebar | library (or viewer);
// the settings are a page inside it. The library scan, the thumbnails, the
// viewer and the transfers each run in a thread of their own, so the
// window never waits for the network. Closing the window ends the program.
class MainWindow : public QWidget
{
    Q_OBJECT
public:
    // dataDirectory: folder for index, cache and passwords (empty = the standard
    // locations); useKeyring=false keeps tests away from the real keyring.
    explicit MainWindow(const QString &dataDirectory = QString(), bool useKeyring = true, QWidget *parent = nullptr);

    // Stops the threads.
    ~MainWindow() override;

    // Parts (for tests).
    Sidebar &sidebar();
    LibraryView &library();
    ViewerPage &viewer();
    SettingsPage &settings();
    LibraryStore &store();
    ThumbnailCache &thumbnails();

    // The current display size (-5 ... +10).
    int zoomLevel() const;

    // Whether the viewer (instead of the grid) is shown.
    bool isViewerShown() const;

    // Whether the slide show is shown (full screen).
    bool isSlideshowShown() const;

    // The slide show page (for tests).
    SlideshowPage &slideshow();

    // Whether a properties dialog is open, and the last one (for tests; only after showProperties()).
    bool isPropertiesShown() const;
    PropertiesDialog &properties();

    // Starts a slide show of this kind from the current medium (viewer) or the selected one (grid).
    void startSlideshow(const SlideshowOptions &options);

    // Shows the properties of an item.
    void showProperties(qint64 itemId);

    // Whether the settings page is shown.
    bool isSettingsShown() const;

    // The last question, message and dialogs (tests: whether one was made, then the object).
    // Questions and dialogs never block (open() instead of exec()): the browser cannot wait.
    bool hasQuestion() const;
    QMessageBox &question();
    bool hasMessage() const;
    QMessageBox &message();
    bool hasRedateDialog() const;
    RedateDialog &redateDialog();
    bool hasSlideshowDialog() const;
    bool hasActivity() const;
    ActivityDialog &activity();
    SlideshowDialog &slideshowDialog();

public slots:
    // Brings the window to the front (a second start of the program does this).
    void raiseWindow();
    // Reads all accounts again.
    void refreshNow();
    // Display size.
    void zoomIn();
    void zoomOut();
    void zoomReset();
    // Shows the settings page / goes back from it.
    void onShowSettings();
    void onBackFromSettings();

signals:
    // Requests to the worker threads (queued).
    void refreshRequested();
    void openRequested(qint64 itemId);
    void locateRequested(qint64 itemId);
    void moveRequested(const QList<qint64> &ids, const QString &accountId, const QString &folder);
    void importRequested(const QStringList &files, const QString &accountId, const QString &folder);
    void exportRequested(const QList<qint64> &ids, const QString &directory);
    void compareRequested(const QList<qint64> &ids);
    void duplicateSearchRequested();
    void undoRequested();
    void changeDatesRequested(const QList<qint64> &ids, const QList<qint64> &seconds);
    void fingerprintsRequested(const QList<qint64> &ids);
    void deleteRequested(const QList<qint64> &ids);
    void restoreRequested(const QList<qint64> &ids);
    void favoriteRequested(const QList<qint64> &ids, bool favorite);

protected:
    // Saves the window state; the program ends with the window.
    void closeEvent(QCloseEvent *event) override;

private slots:
    // The length of a Nextcloud video became known.
    void onDurationFound(qint64 itemId, double seconds);
    // Another sidebar entry was selected.
    void onFilterChanged(const MediaFilter &filter);
    // Reads accounts, counts and items from the index again.
    void reload();
    // Reloads soon (several changes in a row are combined).
    void scheduleReload();
    // Viewer.
    void onOpenItem(qint64 itemId);
    void onViewerBack();
    void onViewerPrevious();
    void onViewerNext();
    // "Slide Show ...": asks how it should run, then starts it.
    void onSlideshowRequested();
    // The slide show wants the next (+1) or previous (-1) item in its order.
    void onSlideshowStep(int step);
    // Ends the slide show: back to the window as before, at the item shown last.
    void endSlideshow();
    // Puts the grid back to where the slide show was started, also when the window only gets its
    // old size a moment later (the window manager leaves full screen asynchronously).
    void onRestoreGridPosition();
    // Where an item was taken (for the properties dialog).
    void onLocated(qint64 itemId, bool found, double latitude, double longitude, const QString &error);
    void onImageReady(qint64 itemId, const QImage &image);
    void onVideoReady(qint64 itemId, const QString &path);
    void onLoadFailed(qint64 itemId, const QString &error);
    void onViewerFavorite(qint64 itemId, bool favorite);
    void onViewerDelete(qint64 itemId);
    void onViewerRestore(qint64 itemId);
    void onViewerExport(qint64 itemId);
    void onViewerMove(qint64 itemId, const QString &accountId, const QString &folder);
    // Library scan.
    void onScanStarted();
    void onScanAccount(const QString &accountName);
    // Progress while an account is read (folders and files so far).
    void onScanProgress(const QString &accountName, int folders, int files);
    // A click on the status line: shows what is going on.
    void showActivity();
    void onScanFinished(const QStringList &errors);
    // Transfers.
    void onTransferStarted(const QString &text);
    void onTransferProgress(int done, int total, const QString &text);
    void onTransferFinished(const QString &summary, const QStringList &errors);
    void onCancelTransfer();
    // Actions of the library.
    void onFavorite(const QList<qint64> &ids, bool favorite);
    void onDelete(const QList<qint64> &ids);
    void onRestore(const QList<qint64> &ids);
    // Keeps the best copy of each group of duplicates among ids and deletes the others.
    void onMerge(const QList<qint64> &ids);
    // "Change Date and Time": asks for the new date of the earliest item; the others are moved
    // by the same amount (as in Apple Photos).
    void onRedate(const QList<qint64> &ids);
    // "Search for More Duplicates (slow)": explains the search and starts it.
    void onSearchMoreDuplicates();
    // The result of "Compare Selected": selects the copies (the best of each group stays unselected).
    void onCompared(const QList<qint64> &ids, const QList<int> &groups, const QStringList &errors);
    void onExport(const QList<qint64> &ids);
    void onMove(const QList<qint64> &ids, const QString &accountId, const QString &folder);
    void onImport();
    void onFilesDroppedOnGrid(const QStringList &files);
    void onFilesDroppedOnFolder(const QStringList &files, const QString &accountId, const QString &folder);
    // Settings.
    void onAccountsChanged();
    // Remembering the view.
    void onModeChanged(int mode);
    void onGridSizeChanged(int size);
    // Shortcuts.
    void onDeleteShortcut();
    void onFavoriteShortcut();
    void onExportShortcut();
    // The answer to the open question (delete, merge, search for duplicates).
    void onQuestionAnswered();
    // The slide show dialog was confirmed: the slide show starts.
    void onSlideshowDialogAccepted();
    // The date dialog was confirmed: the dates are changed.
    void onRedateAccepted();
    // A folder to import into was chosen in the menu.
    void onImportTargetChosen(QAction *action);
    // The files to import were chosen.
    void onFilesPicked(const QStringList &files);
    // An export is done: the web version offers the files as downloads.
    void onExportFinished(const QString &directory);
    // Web version: saves index, settings and thumbnails in the browser.
    void onPersist();

private:
    // What the open question is about.
    enum class Question { None, Delete, ViewerDelete, Merge, MoreDuplicates };

    // Asks a question without waiting (the answer arrives in onQuestionAnswered()).
    void ask(std::unique_ptr<QMessageBox> box, Question question, const QList<qint64> &ids);

    // Shows a message without waiting for it to be closed.
    void inform(QMessageBox::Icon icon, const QString &title, const QString &text,
                const QString &informative = QString(), const QString &details = QString());

    // Imports files into a Nextcloud folder; without files the user chooses them first.
    void importInto(const MoveTarget &target, const QStringList &files);

    // Web version: points the Nextcloud accounts to the proxy next to the page.
    void adoptWebServer();

    // Scales the application font by 1.1^level and lets every part adapt.
    void applyZoom();

    // The Nextcloud folders (online and local) items can be moved or imported into.
    QList<MoveTarget> moveTargets() const;

    // The heading of a sidebar entry.
    QString scopeTitle(const MediaFilter &filter) const;

    // Where an item is kept, as text for the info panel.
    QString sourceText(const MediaItem &item) const;

    // Shows the item of a grid row in the viewer.
    void showViewerItem(int row);

    // Shows the item of a grid row in the slide show.
    void showSlideshowItem(int row);
    // Notes where the grid stands (restored when the slide show ends).
    void rememberGridPosition();

    // Switches the shortcuts of the window on or off (off in the slide show: Delete must not delete).
    void setShortcutsEnabled(bool enabled);

    // Finds the Nextcloud folder to import files into (asks with a menu if there are several);
    // without files the user chooses them afterwards.
    void chooseImportTarget(const QStringList &files);

    // The question before items are deleted.
    std::unique_ptr<QMessageBox> deleteQuestion(int count);

    QString m_dataDirectory;
    bool m_useKeyring;
    QList<Account> m_accounts;
    MediaFilter m_filter;
    int m_viewerRow = -1;
    int m_zoomLevel = 0;
    qreal m_baseFontPointSize = 0;
    bool m_scanning = false;
    bool m_transferring = false;
    QString m_lastScanError;

    std::unique_ptr<CredentialStore> m_credentials;
    std::unique_ptr<LibraryStore> m_store;
    std::unique_ptr<ThumbnailCache> m_thumbnails;

    std::unique_ptr<QThread> m_scanThread;
    std::unique_ptr<QThread> m_transferThread;
    std::unique_ptr<QThread> m_thumbnailThread;
    std::unique_ptr<QThread> m_originalThread;
    std::unique_ptr<LibraryScanner> m_scanner;
    std::unique_ptr<TransferEngine> m_transfers;
    std::unique_ptr<ThumbnailLoader> m_thumbnailLoader;
    std::unique_ptr<OriginalLoader> m_originalLoader;

    std::unique_ptr<QTimer> m_reloadTimer;
    std::unique_ptr<QTimer> m_refreshTimer;

    // Members are destroyed in reverse order: parents are declared before their
    // children, widgets before the layouts set on them.
    std::unique_ptr<QHBoxLayout> m_layout;
    std::unique_ptr<QStackedWidget> m_stack;
    std::unique_ptr<QSplitter> m_splitter;
    std::unique_ptr<Sidebar> m_sidebar;
    std::unique_ptr<QStackedWidget> m_content;
    std::unique_ptr<LibraryView> m_library;
    std::unique_ptr<ViewerPage> m_viewer;
    std::unique_ptr<SettingsPage> m_settings;
    std::unique_ptr<SlideshowPage> m_slideshow;
    std::unique_ptr<PropertiesDialog> m_properties;
    bool m_slideshowFromViewer = false;       // the slide show was started in the viewer
    Qt::WindowStates m_stateBeforeSlideshow;  // restored when it ends
    // Where the grid stood when the slide show started (restored when it ends):
    qint64 m_slideshowStartId = 0;            // the medium of the viewer
    QList<qint64> m_selectionBeforeSlideshow;
    qint64 m_currentBeforeSlideshow = 0;      // the current medium of the grid
    qint64 m_anchorId = 0;                    // the topmost visible medium ...
    int m_anchorOffset = 0;                   // ... and its distance from the top
    QTimer m_restoreTimer;
    int m_restoreTicks = 0;
    QSize m_restoredSize;                     // the grid size the position was last restored for

    // the open question, message and dialogs (never blocking, see questionBox())
    std::unique_ptr<QMessageBox> m_question;
    Question m_pendingQuestion = Question::None;
    QList<qint64> m_questionIds;
    std::unique_ptr<QMessageBox> m_message;
    std::unique_ptr<ActivityDialog> m_activity;
    std::unique_ptr<SlideshowDialog> m_slideshowDialog;
    std::unique_ptr<RedateDialog> m_redateDialog;
    QList<MediaItem> m_redateItems;
    MediaItem m_redateEarliest;
    std::unique_ptr<QMenu> m_importMenu;
    QList<MoveTarget> m_importTargets;
    QStringList m_importFiles;
    MoveTarget m_importTarget;
    std::unique_ptr<WebFilePicker> m_filePicker;
    QTimer m_persistTimer;  // web version: saves into the browser now and then
    int m_exportCount = 0;  // web version: numbers the export folders

    std::unique_ptr<QShortcut> m_refreshShortcut;
    std::unique_ptr<QShortcut> m_refreshShortcut2;
    std::unique_ptr<QShortcut> m_zoomInShortcut;
    std::unique_ptr<QShortcut> m_zoomOutShortcut;
    std::unique_ptr<QShortcut> m_zoomResetShortcut;
    std::unique_ptr<QShortcut> m_deleteShortcut;
    std::unique_ptr<QShortcut> m_favoriteShortcut;
    std::unique_ptr<QShortcut> m_importShortcut;
    std::unique_ptr<QShortcut> m_exportShortcut;
    std::unique_ptr<QShortcut> m_undoShortcut;
};

#endif // MAINWINDOW_H
