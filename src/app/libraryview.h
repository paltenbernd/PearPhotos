#ifndef LIBRARYVIEW_H
#define LIBRARYVIEW_H

#include "griddelegates.h"
#include "gridmodels.h"
#include "longpress.h"
#include <QSet>
#include <QButtonGroup>
#include <QHBoxLayout>
#include <QLabel>
#include <QListView>
#include <QMenu>
#include <QPersistentModelIndex>
#include <QSlider>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>
#include <memory>

// A Nextcloud folder that items can be moved or imported into.
struct MoveTarget
{
    QString accountId;
    QString folder;
    QString label; // "Nextcloud privat - Photos"
};

// The photo grid: square tiles, extended selection, items can be dragged
// out (onto a folder in the sidebar), files from the file manager can be
// dropped in, Ctrl+wheel changes the tile size.
// For touch screens (web version) a tap on a selected item deselects it, and in
// "select mode" every tap adds an item to the selection or removes it.
class GridView : public QListView
{
    Q_OBJECT
public:
    // Creates the grid.
    explicit GridView(QWidget *parent = nullptr);

    // Touch selection (web version): a tap on a selected item deselects it.
    void setTouchSelection(bool on);
    bool touchSelection() const;

    // Select mode: every tap adds an item to the selection or removes it, nothing is opened.
    void setSelectMode(bool on);
    bool isSelectMode() const;

signals:
    // Files were dropped from outside.
    void filesDropped(const QStringList &files);
    // Ctrl+wheel: steps > 0 = larger tiles.
    void zoomSteps(int steps);
    // The size of the visible area changed.
    void resized();
    // Return or Space on an item.
    void openCurrent();

protected:
    // Accepts files from outside.
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    // Ctrl+wheel changes the tile size.
    void wheelEvent(QWheelEvent *event) override;
    // Reports size changes.
    void resizeEvent(QResizeEvent *event) override;
    // Return/Space open the current item.
    void keyPressEvent(QKeyEvent *event) override;
    // Drags only start from selected items (a click-and-drag elsewhere selects a range).
    void startDrag(Qt::DropActions supportedActions) override;
    // Taps of the touch selection and the select mode; everything else as usual.
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;

private:
    // Starts a tap at position: the selection of the item there is toggled when the finger
    // is lifted on it without having moved.
    void beginTap(const QPoint &position);

    bool m_touchSelection = false;
    bool m_selectMode = false;
    bool m_ownPress = false;    // the current press is a tap handled here
    bool m_tapPending = false;  // ... and has not moved
    QPoint m_tapStart;
    QPersistentModelIndex m_tapIndex;
};

// The "Years" and "Months" tiles; reports size changes so the tiles can fill the width.
class CardView : public QListView
{
    Q_OBJECT
public:
    // Creates the view.
    explicit CardView(QWidget *parent = nullptr);

signals:
    // The size of the visible area changed.
    void resized();

protected:
    // Reports size changes.
    void resizeEvent(QResizeEvent *event) override;
};

// The main part of the window: a title with the date of what is visible,
// the switch "Years | Months | All Photos" as in Apple Photos, the tile
// size slider and the buttons for the selected items (favorite, move to
// Nextcloud, export, delete/restore, import).
class LibraryView : public QWidget
{
    Q_OBJECT
public:
    // The three views of Apple Photos' library.
    enum class Mode { Years = 0, Months = 1, All = 2 };

    // Shows the thumbnails of cache.
    explicit LibraryView(ThumbnailCache &cache, QWidget *parent = nullptr);

    // Destroys the parts (in reverse order of declaration).
    ~LibraryView() override;

    // Shows items (oldest first). keepPosition: the scroll position and selection stay.
    void setItems(const QList<MediaItem> &items, bool keepPosition);

    // The heading ("Library", "Favorites", a folder name ...).
    void setTitle(const QString &title);

    // What is shown: "Recently Deleted" (restore instead of delete), a folder (import possible),
    // the duplicates (with "Merge").
    void setScope(bool deletedView, bool canImport, bool duplicatesView = false);

    // The Nextcloud folders offered under "Move to Nextcloud"; only media of the iCloud accounts
    // (icloudAccounts) can be moved there.
    void setMoveTargets(const QList<MoveTarget> &targets, const QSet<QString> &icloudAccounts);

    // Switches between Years, Months and All Photos.
    void setMode(Mode mode);
    Mode mode() const;

    // The points the selection costs to compare and whether it may be compared
    // (2 or more items, at most Similarity::kMaxPoints points, not in "Recently Deleted").
    int comparePoints() const;
    bool canCompare() const;

    // The text under the title: the date range of the selection or of what is visible (for tests).
    QString subtitleText() const;

    // The selected items whose date can be changed (in Nextcloud, not deleted).
    QList<qint64> redatableSelectedIds() const;

    // The selected items that can be moved to Nextcloud (in iCloud, not deleted).
    QList<qint64> movableSelectedIds() const;

    // The ids of the selected items.
    QList<qint64> selectedIds() const;

    // Selects items by id.
    void selectIds(const QList<qint64> &ids);

    // Shows an item in "All Photos" and scrolls to it.
    void revealItem(qint64 itemId);

    // The tile size of the slider and the display size factor.
    void setGridSize(int baseSize, double zoomFactor);
    int baseGridSize() const;

    // Adapts fonts after the display size changed.
    void updateFonts();

    // Parts (for tests).
    QToolButton &selectButton();
    QToolButton &deselectButton();
    MediaGridModel &gridModel();
    GridView &gridView();
    CardView &cardView();
    CardsModel &cardsModel();

signals:
    // An item should be shown large.
    void openRequested(qint64 itemId);
    // Buttons and context menu.
    void favoriteRequested(const QList<qint64> &ids, bool favorite);
    void deleteRequested(const QList<qint64> &ids);
    void restoreRequested(const QList<qint64> &ids);
    // "Merge" in the duplicates: keep one of each group of these items, delete the others.
    void mergeRequested(const QList<qint64> &ids);
    // "Compare Selected": compare these items pairwise and exactly.
    void compareRequested(const QList<qint64> &ids);
    // "Slide Show" (from the selected medium on).
    void slideshowRequested();
    // "Properties" of a medium (context menu).
    void propertiesRequested(qint64 id);
    // "Search for More Duplicates" (context menu of "Duplicates").
    void moreDuplicatesRequested();
    // "Change Date and Time" for these items.
    void redateRequested(const QList<qint64> &ids);
    void exportRequested(const QList<qint64> &ids);
    void moveRequested(const QList<qint64> &ids, const QString &accountId, const QString &folder);
    void importRequested();
    // Files were dropped onto the grid.
    void filesDropped(const QStringList &files);
    // The view or the slider changed (to remember them).
    void modeChanged(int mode);
    void gridSizeChanged(int size);

private slots:
    // "Properties" of the selected medium.
    void onProperties();
    // The segment buttons.
    void onModeButton(int id);
    // A tile of Years/Months was clicked.
    void onCardActivated(const QModelIndex &index);
    // An item of the grid was double-clicked.
    void onItemActivated(const QModelIndex &index);
    // Return/Space in the grid.
    void onOpenCurrent();
    // The selection changed: enable the buttons.
    void onSelectionChanged();
    // "Select" / "Done": switches the select mode of the grid.
    void onSelectButton(bool on);
    // "Deselect All".
    void onDeselectButton();
    // The grid was scrolled: show the date of what is visible.
    void updateVisibleDate();

    // The last item visible in the grid (the right-most one of the bottom row).
    int lastVisibleRow() const;
    // The slider moved.
    void onSliderMoved(int value);
    // Ctrl+wheel in the grid.
    void onZoomSteps(int steps);
    // Fits the tiles into the width.
    void updateTileSize();
    void updateCardSize();
    // A thumbnail arrived: repaint.
    void onThumbnailUpdated(qint64 itemId);
    // Many thumbnails may change: repaint the views.
    void onThumbnailsInvalidated();
    // Buttons.
    void onFavoriteButton();
    void onDeleteButton();
    // Merge button: the selected duplicates, or all shown if nothing is selected.
    void onMergeButton();
    // Compare button: the selection, if it is not too large.
    void onCompareButton();
    // Context menu "Change Date and Time".
    void onRedate();
    void onExportButton();
    // A folder of the move menu was chosen.
    void onMoveAction();
    // Context menu of the grid.
    void onContextMenu(const QPoint &position);

private:
    // Rebuilds the menu "Move to Nextcloud".
    void rebuildMoveMenu();

    // The summary of the shown items ("1,234 Photos, 56 Videos").
    QString summary() const;

    // The date range of two moments ("14. Juli 2023 – 2. März 2024"; on one day with
    // withTimes: "14. Juli 2023, 10:20 – 18:05").
    static QString rangeText(const QDateTime &from, const QDateTime &to, bool withTimes);

    ThumbnailCache &m_cache;
    Mode m_mode = Mode::All;
    bool m_deletedView = false;
    bool m_duplicatesView = false;
    bool m_canImport = false;
    int m_baseGridSize = 140;
    double m_zoomFactor = 1.0;
    QList<MoveTarget> m_targets;
    QSet<QString> m_icloudAccounts; // media of these accounts can be moved to Nextcloud (and not redated)

    std::unique_ptr<MediaGridModel> m_gridModel;
    std::unique_ptr<CardsModel> m_cardsModel;
    std::unique_ptr<GridDelegate> m_gridDelegate;
    std::unique_ptr<CardDelegate> m_cardDelegate;
    std::unique_ptr<QMenu> m_moveMenu;
    std::unique_ptr<QMenu> m_contextMenu; // the last context menu (shown with popup())
    std::unique_ptr<QButtonGroup> m_modeGroup;

    // Members are destroyed in reverse order: parents are declared before their
    // children, widgets before the layouts set on them.
    std::unique_ptr<QVBoxLayout> m_layout;
    std::unique_ptr<QWidget> m_header;
    std::unique_ptr<QHBoxLayout> m_headerLayout;
    std::unique_ptr<QVBoxLayout> m_titleLayout;
    std::unique_ptr<QHBoxLayout> m_rightLayout;
    std::unique_ptr<QStackedWidget> m_stack;
    std::unique_ptr<QWidget> m_segments;
    std::unique_ptr<QHBoxLayout> m_segmentLayout;
    std::unique_ptr<QLabel> m_title;
    std::unique_ptr<QLabel> m_subtitle;
    std::unique_ptr<QToolButton> m_yearsButton;
    std::unique_ptr<QToolButton> m_monthsButton;
    std::unique_ptr<QToolButton> m_allButton;
    std::unique_ptr<QSlider> m_sizeSlider;
    std::unique_ptr<QToolButton> m_selectButton;   // web version: select mode
    std::unique_ptr<QToolButton> m_deselectButton; // web version: deselect all
    std::unique_ptr<QToolButton> m_importButton;
    std::unique_ptr<QToolButton> m_favoriteButton;
    std::unique_ptr<QToolButton> m_moveButton;
    std::unique_ptr<QToolButton> m_exportButton;
    std::unique_ptr<QToolButton> m_compareButton;
    std::unique_ptr<QToolButton> m_slideshowButton;
    std::unique_ptr<QToolButton> m_deleteButton;
    std::unique_ptr<QToolButton> m_restoreButton;
    std::unique_ptr<QToolButton> m_mergeButton;
    std::unique_ptr<GridView> m_grid;
    std::unique_ptr<LongPress> m_gridLongPress; // context menu by pressing and holding
    std::unique_ptr<CardView> m_cards;
    std::unique_ptr<QLabel> m_empty;
};

#endif // LIBRARYVIEW_H
