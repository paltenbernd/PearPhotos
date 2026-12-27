#include "libraryview.h"
#include "web/webplatform.h"
#include "media/similarity.h"
#include "theme.h"
#include <QAction>
#include <QPointer>
#include <QApplication>
#include <QDragEnterEvent>
#include <QLocale>
#include <QMimeData>
#include <QMouseEvent>
#include <QScrollBar>
#include <QTimer>
#include <QUrl>
#include <QWheelEvent>
#include <cmath>

namespace {

// The local files of dropped URLs.
QStringList localFilesOf(const QMimeData &mime)
{
    QStringList files;
    const QList<QUrl> urls = mime.urls();
    for (const QUrl &url : urls) {
        if (url.isLocalFile())
            files.append(url.toLocalFile());
    }
    return files;
}

// Makes a button one segment of "Years | Months | All Photos".
void setupSegment(QToolButton &button, QHBoxLayout &layout)
{
    button.setCheckable(true);
    button.setAutoRaise(true);
    button.setFocusPolicy(Qt::NoFocus);
    layout.addWidget(&button);
}

// Gives a toolbar button its symbol and tooltip.
void setupToolButton(QToolButton &button, Theme::Glyph glyph, const QString &tip)
{
    button.setIcon(Theme::icon(glyph, Theme::text()));
    button.setToolTip(tip);
    button.setAutoRaise(true);
    button.setIconSize(QSize(20, 20));
}

// A date as Apple shows it in the title: "14 July 2023".
QString longDate(const QDateTime &date)
{
    return Theme::longDate(date.toLocalTime().date());
}

} // namespace

// Creates the grid.
GridView::GridView(QWidget *parent)
    : QListView(parent)
{
    setViewMode(QListView::IconMode);
    setFlow(QListView::LeftToRight);
    setWrapping(true);
    setResizeMode(QListView::Adjust);
    setMovement(QListView::Static);
    setUniformItemSizes(true);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setSpacing(0);
    setFrameShape(QFrame::NoFrame);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn); // no relayout when the bar appears
    setDragEnabled(true);
    setDragDropMode(QAbstractItemView::DragOnly);
    setAcceptDrops(true);
    setContextMenuPolicy(Qt::CustomContextMenu);
    setMouseTracking(true);
}

// Accepts files from outside.
void GridView::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls() && !localFilesOf(*event->mimeData()).isEmpty())
        event->acceptProposedAction();
    else
        event->ignore();
}

// Accepts files from outside while moving.
void GridView::dragMoveEvent(QDragMoveEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
    else
        event->ignore();
}

// Files were dropped.
void GridView::dropEvent(QDropEvent *event)
{
    const QStringList files = localFilesOf(*event->mimeData());
    if (files.isEmpty()) {
        event->ignore();
        return;
    }
    event->acceptProposedAction();
    emit filesDropped(files);
}

// Ctrl+wheel changes the tile size.
void GridView::wheelEvent(QWheelEvent *event)
{
    if (event->modifiers() & Qt::ControlModifier) {
        const int steps = event->angleDelta().y() / 120;
        if (steps != 0)
            emit zoomSteps(steps);
        event->accept();
        return;
    }
    QListView::wheelEvent(event);
}

// Reports size changes.
void GridView::resizeEvent(QResizeEvent *event)
{
    QListView::resizeEvent(event);
    emit resized();
}

// Return/Space open the current item.
void GridView::keyPressEvent(QKeyEvent *event)
{
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter || event->key() == Qt::Key_Space)
        && currentIndex().isValid()) {
        emit openCurrent();
        return;
    }
    QListView::keyPressEvent(event);
}

// Drags start only from selected items.
void GridView::startDrag(Qt::DropActions supportedActions)
{
    if (selectionModel()->selectedIndexes().isEmpty())
        return;
    QListView::startDrag(supportedActions);
}

// Touch selection on or off.
void GridView::setTouchSelection(bool on)
{
    m_touchSelection = on;
}

// Whether a tap on a selected item deselects it.
bool GridView::touchSelection() const
{
    return m_touchSelection;
}

// Select mode on or off.
void GridView::setSelectMode(bool on)
{
    m_selectMode = on;
    m_ownPress = false;
    m_tapPending = false;
}

// Whether every tap toggles the selection.
bool GridView::isSelectMode() const
{
    return m_selectMode;
}

// Starts a tap.
void GridView::beginTap(const QPoint &position)
{
    m_ownPress = true;
    m_tapPending = true;
    m_tapStart = position;
    m_tapIndex = QPersistentModelIndex(indexAt(position));
}

// A tap of the select mode, a tap on a selected item (touch selection), or as usual.
void GridView::mousePressEvent(QMouseEvent *event)
{
    m_ownPress = false;
    m_tapPending = false;
    const QPoint position = event->position().toPoint();
    const QModelIndex index = indexAt(position);
    const bool plain = event->button() == Qt::LeftButton && event->modifiers() == Qt::NoModifier;
    if (plain && (m_selectMode || (m_touchSelection && index.isValid() && selectionModel()->isSelected(index)))) {
        beginTap(position);
        if (index.isValid())
            selectionModel()->setCurrentIndex(index, QItemSelectionModel::NoUpdate);
        event->accept();
        return;
    }
    QListView::mousePressEvent(event);
}

// A tap that moves is no tap (and does not drag or select a range).
void GridView::mouseMoveEvent(QMouseEvent *event)
{
    if (m_ownPress && (event->buttons() & Qt::LeftButton)) {
        if ((event->position().toPoint() - m_tapStart).manhattanLength() > LongPress::kSlop)
            m_tapPending = false;
        event->accept();
        return;
    }
    m_ownPress = false;
    QListView::mouseMoveEvent(event);
}

// The finger is lifted: a tap toggles the selection of its item.
void GridView::mouseReleaseEvent(QMouseEvent *event)
{
    if (!m_ownPress) {
        QListView::mouseReleaseEvent(event);
        return;
    }
    m_ownPress = false;
    const bool tap = m_tapPending && m_tapIndex.isValid() && indexAt(event->position().toPoint()) == m_tapIndex;
    m_tapPending = false;
    if (tap)
        selectionModel()->select(QModelIndex(m_tapIndex), QItemSelectionModel::Toggle);
    event->accept();
}

// Select mode: a double tap is two taps. Touch selection: a double tap always opens.
void GridView::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (m_selectMode) {
        mousePressEvent(event);
        return;
    }
    const QModelIndex index = indexAt(event->position().toPoint());
    if (m_touchSelection && event->button() == Qt::LeftButton && index.isValid()) {
        m_ownPress = false;
        m_tapPending = false;
        event->accept();
        emit doubleClicked(index);
        return;
    }
    QListView::mouseDoubleClickEvent(event);
}

// Creates the view.
CardView::CardView(QWidget *parent)
    : QListView(parent)
{
    setViewMode(QListView::IconMode);
    setFlow(QListView::LeftToRight);
    setWrapping(true);
    setResizeMode(QListView::Adjust);
    setMovement(QListView::Static);
    setUniformItemSizes(true);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setFrameShape(QFrame::NoFrame);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    setMouseTracking(true);
}

// Reports size changes.
void CardView::resizeEvent(QResizeEvent *event)
{
    QListView::resizeEvent(event);
    emit resized();
}

// Shows the thumbnails of cache.
LibraryView::LibraryView(ThumbnailCache &cache, QWidget *parent)
    : QWidget(parent)
    , m_cache(cache)
    , m_gridModel(std::make_unique<MediaGridModel>())
    , m_cardsModel(std::make_unique<CardsModel>())
    , m_gridDelegate(std::make_unique<GridDelegate>(cache, *m_gridModel))
    , m_cardDelegate(std::make_unique<CardDelegate>(cache, *m_cardsModel))
    , m_moveMenu(std::make_unique<QMenu>())
    , m_modeGroup(std::make_unique<QButtonGroup>())
    , m_layout(std::make_unique<QVBoxLayout>())
    , m_header(std::make_unique<QWidget>())
    , m_headerLayout(std::make_unique<QHBoxLayout>())
    , m_titleLayout(std::make_unique<QVBoxLayout>())
    , m_rightLayout(std::make_unique<QHBoxLayout>())
    , m_stack(std::make_unique<QStackedWidget>())
    , m_segments(std::make_unique<QWidget>())
    , m_segmentLayout(std::make_unique<QHBoxLayout>())
    , m_title(std::make_unique<QLabel>())
    , m_subtitle(std::make_unique<QLabel>())
    , m_yearsButton(std::make_unique<QToolButton>())
    , m_monthsButton(std::make_unique<QToolButton>())
    , m_allButton(std::make_unique<QToolButton>())
    , m_sizeSlider(std::make_unique<QSlider>(Qt::Horizontal))
    , m_selectButton(std::make_unique<QToolButton>())
    , m_deselectButton(std::make_unique<QToolButton>())
    , m_importButton(std::make_unique<QToolButton>())
    , m_favoriteButton(std::make_unique<QToolButton>())
    , m_moveButton(std::make_unique<QToolButton>())
    , m_exportButton(std::make_unique<QToolButton>())
    , m_compareButton(std::make_unique<QToolButton>())
    , m_slideshowButton(std::make_unique<QToolButton>())
    , m_deleteButton(std::make_unique<QToolButton>())
    , m_restoreButton(std::make_unique<QToolButton>())
    , m_mergeButton(std::make_unique<QToolButton>())
    , m_grid(std::make_unique<GridView>())
    , m_gridLongPress(std::make_unique<LongPress>(*m_grid->viewport()))
    , m_cards(std::make_unique<CardView>())
    , m_empty(std::make_unique<QLabel>())
{
    setAutoFillBackground(true);
    QPalette pal = palette();
    pal.setColor(QPalette::Window, Theme::contentBackground());
    pal.setColor(QPalette::Base, Theme::contentBackground());
    setPalette(pal);

    // header: title and date, segments, slider, buttons
    m_subtitle->setForegroundRole(QPalette::PlaceholderText);
    m_titleLayout->setSpacing(0);
    m_titleLayout->addWidget(m_title.get());
    m_titleLayout->addWidget(m_subtitle.get());
    m_yearsButton->setText(tr("Years"));
    m_monthsButton->setText(tr("Months"));
    m_allButton->setText(tr("All Photos"));
    setupSegment(*m_yearsButton, *m_segmentLayout);
    setupSegment(*m_monthsButton, *m_segmentLayout);
    setupSegment(*m_allButton, *m_segmentLayout);
    m_modeGroup->addButton(m_yearsButton.get(), int(Mode::Years));
    m_modeGroup->addButton(m_monthsButton.get(), int(Mode::Months));
    m_modeGroup->addButton(m_allButton.get(), int(Mode::All));
    m_modeGroup->setExclusive(true);
    m_segmentLayout->setContentsMargins(2, 2, 2, 2);
    m_segmentLayout->setSpacing(2);
    m_segments->setLayout(m_segmentLayout.get());
    m_segments->setObjectName(QStringLiteral("segments"));
    m_segments->setStyleSheet(
        QStringLiteral("#segments { background: %1; border-radius: 8px; }"
                       "#segments QToolButton { border: none; border-radius: 6px; padding: 3px 12px; }"
                       "#segments QToolButton:checked { background: %2; }")
            .arg(Theme::placeholder().name(), Theme::contentBackground().name()));

    m_sizeSlider->setRange(60, 400);
    m_sizeSlider->setFixedWidth(110);
    m_sizeSlider->setToolTip(tr("Size of the thumbnails (also Ctrl+mouse wheel)"));

    m_selectButton->setText(tr("Select"));
    m_selectButton->setToolTip(tr("Select several photos and videos by tapping them"));
    m_selectButton->setCheckable(true);
    m_selectButton->setAutoRaise(true);
    m_deselectButton->setText(tr("Deselect All"));
    m_deselectButton->setAutoRaise(true);
    m_grid->setTouchSelection(WebPlatform::isWeb());
    setupToolButton(*m_importButton, Theme::Glyph::Import, tr("Import photos and videos into this folder ..."));
    setupToolButton(*m_favoriteButton, Theme::Glyph::Heart, tr("Favorite"));
    setupToolButton(*m_moveButton, Theme::Glyph::Move, tr("Move to Nextcloud"));
    setupToolButton(*m_exportButton, Theme::Glyph::Export, tr("Export ..."));
    setupToolButton(*m_compareButton, Theme::Glyph::Compare, tr("Compare Selected"));
    setupToolButton(*m_slideshowButton, Theme::Glyph::Slideshow, tr("Slide Show ..."));
    setupToolButton(*m_deleteButton, Theme::Glyph::Trash, tr("Delete"));
    setupToolButton(*m_restoreButton, Theme::Glyph::Restore, tr("Restore"));
    m_moveButton->setMenu(m_moveMenu.get());
    m_moveButton->setPopupMode(QToolButton::InstantPopup);
    m_restoreButton->setText(tr("Restore"));
    m_restoreButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    setupToolButton(*m_mergeButton, Theme::Glyph::Duplicates,
                    tr("Keep the best copy of each photo or video and delete the others (all shown, or the "
                       "selected ones)"));
    m_mergeButton->setText(tr("Merge"));
    m_mergeButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_mergeButton->setVisible(false);

    // title | segments (always in the middle) | slider and buttons
    m_title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_subtitle->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_rightLayout->addStretch(1);
    m_rightLayout->addWidget(m_sizeSlider.get());
    m_rightLayout->addSpacing(10);
    m_rightLayout->addWidget(m_slideshowButton.get());
    m_rightLayout->addWidget(m_selectButton.get());
    m_rightLayout->addWidget(m_deselectButton.get());
    m_rightLayout->addWidget(m_importButton.get());
    m_rightLayout->addWidget(m_favoriteButton.get());
    m_rightLayout->addWidget(m_moveButton.get());
    m_rightLayout->addWidget(m_exportButton.get());
    m_rightLayout->addWidget(m_compareButton.get());
    m_rightLayout->addWidget(m_deleteButton.get());
    m_rightLayout->addWidget(m_restoreButton.get());
    m_rightLayout->addWidget(m_mergeButton.get());
    m_headerLayout->setContentsMargins(20, 12, 14, 8);
    m_headerLayout->addLayout(m_titleLayout.get(), 1);
    m_headerLayout->addSpacing(12);
    m_headerLayout->addWidget(m_segments.get());
    m_headerLayout->addSpacing(12);
    m_headerLayout->addLayout(m_rightLayout.get(), 1);
    m_header->setLayout(m_headerLayout.get());

    // grid and tiles
    m_grid->setModel(m_gridModel.get());
    m_grid->setItemDelegate(m_gridDelegate.get());
    m_cards->setModel(m_cardsModel.get());
    m_cards->setItemDelegate(m_cardDelegate.get());
    m_empty->setAlignment(Qt::AlignCenter);
    m_empty->setWordWrap(true);
    m_empty->setForegroundRole(QPalette::PlaceholderText);
    m_stack->addWidget(m_grid.get());
    m_stack->addWidget(m_cards.get());
    m_stack->addWidget(m_empty.get());

    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(0);
    m_layout->addWidget(m_header.get());
    m_layout->addWidget(m_stack.get(), 1);
    setLayout(m_layout.get());

    connect(m_modeGroup.get(), &QButtonGroup::idClicked, this, &LibraryView::onModeButton);
    connect(m_cards.get(), &QListView::clicked, this, &LibraryView::onCardActivated);
    connect(m_cards.get(), &QListView::activated, this, &LibraryView::onCardActivated);
    connect(m_cards.get(), &CardView::resized, this, &LibraryView::updateCardSize);
    connect(m_grid.get(), &QListView::doubleClicked, this, &LibraryView::onItemActivated);
    connect(m_grid.get(), &GridView::openCurrent, this, &LibraryView::onOpenCurrent);
    connect(m_grid.get(), &GridView::filesDropped, this, &LibraryView::filesDropped);
    connect(m_grid.get(), &GridView::zoomSteps, this, &LibraryView::onZoomSteps);
    connect(m_grid.get(), &GridView::resized, this, &LibraryView::updateTileSize);
    connect(m_grid.get(), &GridView::customContextMenuRequested, this, &LibraryView::onContextMenu);
    connect(m_selectButton.get(), &QToolButton::toggled, this, &LibraryView::onSelectButton);
    connect(m_deselectButton.get(), &QToolButton::clicked, this, &LibraryView::onDeselectButton);
    connect(m_grid->selectionModel(), &QItemSelectionModel::selectionChanged, this, &LibraryView::onSelectionChanged);
    connect(m_grid->verticalScrollBar(), &QScrollBar::valueChanged, this, &LibraryView::updateVisibleDate);
    connect(m_sizeSlider.get(), &QSlider::valueChanged, this, &LibraryView::onSliderMoved);
    connect(&m_cache, &ThumbnailCache::updated, this, &LibraryView::onThumbnailUpdated);
    connect(&m_cache, &ThumbnailCache::invalidated, this, &LibraryView::onThumbnailsInvalidated);
    connect(m_importButton.get(), &QToolButton::clicked, this, &LibraryView::importRequested);
    connect(m_favoriteButton.get(), &QToolButton::clicked, this, &LibraryView::onFavoriteButton);
    connect(m_exportButton.get(), &QToolButton::clicked, this, &LibraryView::onExportButton);
    connect(m_compareButton.get(), &QToolButton::clicked, this, &LibraryView::onCompareButton);
    connect(m_slideshowButton.get(), &QToolButton::clicked, this, &LibraryView::slideshowRequested);
    connect(m_deleteButton.get(), &QToolButton::clicked, this, &LibraryView::onDeleteButton);
    connect(m_restoreButton.get(), &QToolButton::clicked, this, &LibraryView::onDeleteButton);
    connect(m_mergeButton.get(), &QToolButton::clicked, this, &LibraryView::onMergeButton);

    updateFonts();
    rebuildMoveMenu();
    setScope(false, false);
    setMode(Mode::All);
    onSelectionChanged();
}

// Destroys the parts.
LibraryView::~LibraryView() = default;

// Parts (for tests).
MediaGridModel &LibraryView::gridModel() { return *m_gridModel; }
// The grid.
GridView &LibraryView::gridView() { return *m_grid; }
// The tiles of Years/Months.
CardView &LibraryView::cardView() { return *m_cards; }
// The model of the tiles.
CardsModel &LibraryView::cardsModel() { return *m_cardsModel; }

// Shows items.
void LibraryView::setItems(const QList<MediaItem> &items, bool keepPosition)
{
    const QList<qint64> selected = keepPosition ? selectedIds() : QList<qint64>();
    const int scroll = m_grid->verticalScrollBar()->value();
    const bool sameRows = items.size() == m_gridModel->items().size();
    const bool wasEmpty = m_gridModel->rowCount() == 0;
    m_gridModel->setItems(items);
    m_cardsModel->setCards(CardsModel::build(items, m_mode == Mode::Years));
    if (keepPosition && !wasEmpty) {
        selectIds(selected);
        if (sameRows)
            m_grid->verticalScrollBar()->setValue(scroll);
    } else {
        // like Apple Photos: the newest photos are in view (after the grid has laid out its items)
        QTimer::singleShot(0, m_grid.get(), &QListView::scrollToBottom);
        QTimer::singleShot(0, m_cards.get(), &QListView::scrollToBottom);
    }
    if (items.isEmpty()) {
        m_empty->setText(m_deletedView ? tr("No recently deleted items.")
                                       : tr("No photos or videos.\n\nAdd an account in the settings (gear "
                                            "below the sidebar) or drop files here."));
    }
    setMode(m_mode);
    onSelectionChanged();
    updateVisibleDate();
}

// The heading.
void LibraryView::setTitle(const QString &title)
{
    m_title->setText(title);
}

// Adapts the buttons to the shown scope.
void LibraryView::setScope(bool deletedView, bool canImport, bool duplicatesView)
{
    m_deletedView = deletedView;
    m_duplicatesView = duplicatesView;
    m_mergeButton->setVisible(duplicatesView);
    m_canImport = canImport;
    m_deleteButton->setVisible(!deletedView);
    m_restoreButton->setVisible(deletedView);
    m_favoriteButton->setVisible(!deletedView);
    m_moveButton->setVisible(!deletedView && !WebPlatform::isWeb()); // the web version has no iCloud: nothing to move
    m_importButton->setEnabled(!deletedView && !m_targets.isEmpty());
    onSelectionChanged();
}

// The Nextcloud folders offered under "Move to Nextcloud".
void LibraryView::setMoveTargets(const QList<MoveTarget> &targets, const QSet<QString> &icloudAccounts)
{
    m_targets = targets;
    m_icloudAccounts = icloudAccounts;
    rebuildMoveMenu();
    m_importButton->setEnabled(!m_deletedView && !m_targets.isEmpty());
    onSelectionChanged();
}

// Rebuilds the menu "Move to Nextcloud".
void LibraryView::rebuildMoveMenu()
{
    m_moveMenu->clear();
    if (m_targets.isEmpty()) {
        m_moveMenu->addAction(tr("No Nextcloud folder set up"))->setEnabled(false);
        return;
    }
    for (int i = 0; i < m_targets.size(); ++i) {
        const QPointer<QAction> action = m_moveMenu->addAction(Theme::icon(Theme::Glyph::Folder, Theme::pearGreen()),
                                                m_targets.at(i).label);
        action->setData(i);
        connect(action.data(), &QAction::triggered, this, &LibraryView::onMoveAction);
    }
}

// Switches between Years, Months and All Photos.
void LibraryView::setMode(Mode mode)
{
    const bool rebuild = (mode == Mode::Years) != (m_mode == Mode::Years) && mode != Mode::All;
    m_mode = mode;
    m_modeGroup->button(int(mode))->setChecked(true);
    if (rebuild)
        m_cardsModel->setCards(CardsModel::build(m_gridModel->items(), mode == Mode::Years));
    m_sizeSlider->setVisible(mode == Mode::All);
    if (mode != Mode::All)
        m_selectButton->setChecked(false);
    m_selectButton->setVisible(WebPlatform::isWeb() && mode == Mode::All);
    m_deselectButton->setVisible(WebPlatform::isWeb() && mode == Mode::All && !selectedIds().isEmpty());
    if (m_gridModel->rowCount() == 0)
        m_stack->setCurrentWidget(m_empty.get());
    else if (mode == Mode::All)
        m_stack->setCurrentWidget(m_grid.get());
    else
        m_stack->setCurrentWidget(m_cards.get());
    updateCardSize();
    updateVisibleDate();
}

// The current view.
LibraryView::Mode LibraryView::mode() const
{
    return m_mode;
}

// The segment buttons.
void LibraryView::onModeButton(int id)
{
    const Mode mode = Mode(id);
    if (mode == m_mode)
        return;
    // keep the period in view: the first visible item decides
    const QModelIndex visible = m_grid->indexAt(QPoint(4, 4));
    const MediaItem item = m_gridModel->itemAt(visible.isValid() ? visible.row() : m_gridModel->rowCount() - 1);
    setMode(mode);
    if (mode != Mode::All && item.created.isValid()) {
        const int row = m_cardsModel->rowOf(item.created.toLocalTime().date(), mode == Mode::Years);
        if (row >= 0)
            m_cards->scrollTo(m_cardsModel->index(row), QAbstractItemView::PositionAtCenter);
    }
    emit modeChanged(int(mode));
}

// A tile of Years/Months was clicked.
void LibraryView::onCardActivated(const QModelIndex &index)
{
    if (!index.isValid())
        return;
    const MediaCard card = m_cardsModel->cardAt(index.row());
    if (m_mode == Mode::Years) {
        setMode(Mode::Months);
        const int row = m_cardsModel->rowOf(card.start, false);
        if (row >= 0)
            m_cards->scrollTo(m_cardsModel->index(row), QAbstractItemView::PositionAtTop);
        emit modeChanged(int(Mode::Months));
        return;
    }
    setMode(Mode::All);
    m_grid->scrollTo(m_gridModel->index(card.firstRow), QAbstractItemView::PositionAtTop);
    emit modeChanged(int(Mode::All));
}

// An item of the grid was double-clicked.
void LibraryView::onItemActivated(const QModelIndex &index)
{
    if (index.isValid())
        emit openRequested(m_gridModel->itemAt(index.row()).id);
}

// Return/Space in the grid.
void LibraryView::onOpenCurrent()
{
    onItemActivated(m_grid->currentIndex());
}

// The ids of the selected items (in grid order).
QList<qint64> LibraryView::selectedIds() const
{
    QList<int> rows;
    const QModelIndexList indexes = m_grid->selectionModel()->selectedIndexes();
    for (const QModelIndex &index : indexes)
        rows.append(index.row());
    std::sort(rows.begin(), rows.end());
    QList<qint64> ids;
    for (int row : rows)
        ids.append(m_gridModel->itemAt(row).id);
    return ids;
}

// The selected items that can be moved to Nextcloud.
QList<qint64> LibraryView::movableSelectedIds() const
{
    QList<qint64> ids;
    const QList<qint64> selected = selectedIds();
    for (const qint64 id : selected) {
        const MediaItem item = m_gridModel->itemAt(m_gridModel->rowOf(id));
        if (!item.deleted && m_icloudAccounts.contains(item.accountId))
            ids.append(id);
    }
    return ids;
}

// Selects items by id.
void LibraryView::selectIds(const QList<qint64> &ids)
{
    QItemSelection selection;
    for (const qint64 id : ids) {
        const int row = m_gridModel->rowOf(id);
        if (row >= 0)
            selection.select(m_gridModel->index(row), m_gridModel->index(row));
    }
    m_grid->selectionModel()->select(selection, QItemSelectionModel::ClearAndSelect);
}

// Shows an item in "All Photos" and scrolls to it.
void LibraryView::revealItem(qint64 itemId)
{
    const int row = m_gridModel->rowOf(itemId);
    if (row < 0)
        return;
    if (m_mode != Mode::All) {
        setMode(Mode::All);
        emit modeChanged(int(Mode::All));
    }
    m_grid->setCurrentIndex(m_gridModel->index(row));
    m_grid->scrollTo(m_gridModel->index(row), QAbstractItemView::PositionAtCenter);
}

// The selection changed: enable the buttons.
void LibraryView::onSelectionChanged()
{
    const QList<qint64> ids = selectedIds();
    const bool any = !ids.isEmpty();
    bool allFavorites = any;
    for (const qint64 id : ids)
        allFavorites = allFavorites && m_gridModel->itemAt(m_gridModel->rowOf(id)).favorite;
    m_favoriteButton->setEnabled(any);
    m_favoriteButton->setIcon(Theme::icon(allFavorites ? Theme::Glyph::HeartFilled : Theme::Glyph::Heart,
                                          Theme::text()));
    m_favoriteButton->setToolTip(allFavorites ? tr("Remove from Favorites") : tr("Favorite"));
    const bool movable = !movableSelectedIds().isEmpty();
    m_moveButton->setEnabled(movable && !m_targets.isEmpty());
    m_moveButton->setToolTip(any && !movable ? tr("Only media in iCloud can be moved to Nextcloud.")
                                             : tr("Move to Nextcloud"));
    m_exportButton->setEnabled(any);
    const int points = comparePoints();
    m_compareButton->setEnabled(canCompare());
    if (m_deletedView)
        m_compareButton->setToolTip(tr("Compare Selected"));
    else if (ids.size() < 2)
        m_compareButton->setToolTip(tr("Compare Selected: select at least two photos or videos to find out "
                                       "whether they are the same (also in another resolution)."));
    else if (points > Similarity::kMaxPoints)
        m_compareButton->setToolTip(tr("Too many for an exact comparison: %1 of at most %2 points "
                                       "(a photo counts 1, a video 8 plus 1 per 100 MB).")
                                        .arg(points)
                                        .arg(Similarity::kMaxPoints));
    else
        m_compareButton->setToolTip(tr("Compare %n selected item(s) exactly (%1 of %2 points).", nullptr,
                                       int(ids.size()))
                                        .arg(points)
                                        .arg(Similarity::kMaxPoints));
    m_deleteButton->setEnabled(any);
    m_restoreButton->setEnabled(any);
    m_mergeButton->setEnabled(m_gridModel->rowCount() > 0);
    m_deselectButton->setVisible(WebPlatform::isWeb() && m_mode == Mode::All && any);
    updateVisibleDate();
}

// Select mode on ("Select") or off ("Done").
void LibraryView::onSelectButton(bool on)
{
    m_grid->setSelectMode(on);
    m_selectButton->setText(on ? tr("Done") : tr("Select"));
    m_selectButton->setToolTip(on ? tr("End selecting: a double tap opens a photo or video again")
                                  : tr("Select several photos and videos by tapping them"));
}

// Deselects everything.
void LibraryView::onDeselectButton()
{
    m_grid->clearSelection();
}

// The button of the select mode (for tests).
QToolButton &LibraryView::selectButton()
{
    return *m_selectButton;
}

// The button "Deselect All" (for tests).
QToolButton &LibraryView::deselectButton()
{
    return *m_deselectButton;
}

// The summary of the shown items.
QString LibraryView::summary() const
{
    int photos = 0;
    int videos = 0;
    for (const MediaItem &item : m_gridModel->items())
        (item.isVideo() ? videos : photos)++;
    const QString photoText = tr("%n photo(s)", nullptr, photos);
    const QString videoText = tr("%n video(s)", nullptr, videos);
    if (photos > 0 && videos > 0)
        return photoText + QStringLiteral(", ") + videoText;
    return videos > 0 ? videoText : photoText;
}

// The date range of two moments: "14. Juli 2023", "14. Juli 2023, 10:20 – 18:05" (same day,
// withTimes) or "14. Juli 2023 – 2. März 2024".
QString LibraryView::rangeText(const QDateTime &from, const QDateTime &to, bool withTimes)
{
    const QDateTime start = from.toLocalTime();
    const QDateTime end = to.toLocalTime();
    if (start.date() != end.date())
        return longDate(from) + QStringLiteral(" – ") + longDate(to);
    if (!withTimes)
        return longDate(from);
    const QString startTime = QLocale().toString(start.time(), QLocale::ShortFormat);
    const QString endTime = QLocale().toString(end.time(), QLocale::ShortFormat);
    return longDate(from) + QStringLiteral(", ") + startTime
        + (startTime == endTime ? QString() : QStringLiteral(" – ") + endTime);
}

// The last item visible in the grid (the right-most one of the bottom row).
int LibraryView::lastVisibleRow() const
{
    const int bottom = qMax(4, m_grid->viewport()->height() - 8);
    for (int x = m_grid->viewport()->width() - 4; x >= 0; x -= qMax(8, m_grid->gridSize().width() / 2)) {
        const QModelIndex index = m_grid->indexAt(QPoint(x, bottom));
        if (index.isValid())
            return index.row();
    }
    // the bottom row is not filled (end of the list) or empty space: the last item
    return m_gridModel->rowCount() - 1;
}

// Shows the date: of the selection, otherwise of what is visible (in All Photos), or the summary.
void LibraryView::updateVisibleDate()
{
    if (m_gridModel->rowCount() == 0) {
        m_subtitle->setText(QString());
        return;
    }
    const QList<qint64> ids = selectedIds();
    if (!ids.isEmpty()) {
        // the selection: from its earliest to its latest item (the grid is sorted by date,
        // but a selection may skip items, so all are looked at)
        QDateTime from;
        QDateTime to;
        for (const qint64 id : ids) {
            const MediaItem item = m_gridModel->itemAt(m_gridModel->rowOf(id));
            if (!item.created.isValid())
                continue;
            if (!from.isValid() || item.created < from)
                from = item.created;
            if (!to.isValid() || item.created > to)
                to = item.created;
        }
        QString text = from.isValid() ? rangeText(from, to, true) + QStringLiteral("   ·   ") : QString();
        m_subtitle->setText(text + tr("%n selected", nullptr, int(ids.size())));
        return;
    }
    if (m_mode != Mode::All) {
        m_subtitle->setText(summary());
        return;
    }
    const QModelIndex first = m_grid->indexAt(QPoint(4, 4));
    const MediaItem from = m_gridModel->itemAt(first.isValid() ? first.row() : 0);
    const MediaItem to = m_gridModel->itemAt(lastVisibleRow());
    m_subtitle->setText(rangeText(from.created, to.created, false));
}

// The text under the title (for tests).
QString LibraryView::subtitleText() const
{
    return m_subtitle->text();
}

// The tile size of the slider and the display size factor.
void LibraryView::setGridSize(int baseSize, double zoomFactor)
{
    m_baseGridSize = qBound(60, baseSize, 400);
    m_zoomFactor = zoomFactor;
    m_sizeSlider->blockSignals(true);
    m_sizeSlider->setValue(m_baseGridSize);
    m_sizeSlider->blockSignals(false);
    updateTileSize();
    updateCardSize();
}

// The tile size of the slider.
int LibraryView::baseGridSize() const
{
    return m_baseGridSize;
}

// The slider moved.
void LibraryView::onSliderMoved(int value)
{
    m_baseGridSize = value;
    updateTileSize();
    emit gridSizeChanged(value);
}

// Ctrl+wheel in the grid.
void LibraryView::onZoomSteps(int steps)
{
    m_sizeSlider->setValue(qBound(60, int(m_baseGridSize * std::pow(1.15, steps)), 400));
}

// Fits the tiles into the width (like Apple: no gap at the right edge).
void LibraryView::updateTileSize()
{
    const int width = m_grid->viewport()->width() - 2;
    const int wanted = qMax(40, int(m_baseGridSize * m_zoomFactor));
    const int columns = qMax(1, int(std::lround(double(width) / (wanted + 2))));
    const int tile = qMax(40, width / columns - 2);
    if (tile == m_gridDelegate->tileSize())
        return;
    m_gridDelegate->setTileSize(tile);
    m_grid->setGridSize(QSize(tile + 2, tile + 2));
    m_grid->doItemsLayout();
}

// Fits the tiles of Years/Months into the width.
void LibraryView::updateCardSize()
{
    const int width = m_cards->viewport()->width() - 2;
    const int wanted = int((m_mode == Mode::Years ? 560 : 400) * m_zoomFactor);
    const int columns = qMax(1, int(std::lround(double(width) / wanted)));
    const int cardWidth = qMax(160, width / columns);
    const QSize size(cardWidth, int(cardWidth * (m_mode == Mode::Years ? 0.62 : 0.72)));
    m_cardDelegate->setCardSize(size);
    m_cards->setGridSize(size);
    m_cards->doItemsLayout();
}

// Many thumbnails may change: repaint the views.
void LibraryView::onThumbnailsInvalidated()
{
    m_grid->viewport()->update();
    m_cards->viewport()->update();
}

// A thumbnail arrived: repaint its tile.
void LibraryView::onThumbnailUpdated(qint64 itemId)
{
    if (m_mode == Mode::All) {
        const int row = m_gridModel->rowOf(itemId);
        if (row >= 0)
            m_grid->update(m_gridModel->index(row));
    } else {
        m_cards->viewport()->update();
    }
}

// Adapts fonts after the display size changed.
void LibraryView::updateFonts()
{
    QFont titleFont = QApplication::font();
    titleFont.setBold(true);
    titleFont.setPointSizeF(titleFont.pointSizeF() * 1.6);
    m_title->setFont(titleFont);
    QFont subtitleFont = QApplication::font();
    m_subtitle->setFont(subtitleFont);
    QFont emptyFont = QApplication::font();
    emptyFont.setPointSizeF(emptyFont.pointSizeF() * 1.2);
    m_empty->setFont(emptyFont);
}

// Favorite button: all selected become favorites, or none if all already are.
void LibraryView::onFavoriteButton()
{
    const QList<qint64> ids = selectedIds();
    bool allFavorites = !ids.isEmpty();
    for (const qint64 id : ids)
        allFavorites = allFavorites && m_gridModel->itemAt(m_gridModel->rowOf(id)).favorite;
    if (!ids.isEmpty())
        emit favoriteRequested(ids, !allFavorites);
}

// Delete or restore button.
void LibraryView::onDeleteButton()
{
    const QList<qint64> ids = selectedIds();
    if (ids.isEmpty())
        return;
    if (m_deletedView)
        emit restoreRequested(ids);
    else
        emit deleteRequested(ids);
}

// The selected items whose date can be changed.
QList<qint64> LibraryView::redatableSelectedIds() const
{
    QList<qint64> ids;
    const QList<qint64> selected = selectedIds();
    for (const qint64 id : selected) {
        const MediaItem item = m_gridModel->itemAt(m_gridModel->rowOf(id));
        if (!item.deleted && !m_icloudAccounts.contains(item.accountId))
            ids.append(id);
    }
    return ids;
}

// Context menu "Change Date and Time".
void LibraryView::onRedate()
{
    const QList<qint64> ids = redatableSelectedIds();
    if (!ids.isEmpty())
        emit redateRequested(ids);
}

// The points the selection costs to compare.
int LibraryView::comparePoints() const
{
    QList<MediaItem> items;
    const QList<qint64> ids = selectedIds();
    for (const qint64 id : ids)
        items.append(m_gridModel->itemAt(m_gridModel->rowOf(id)));
    return Similarity::cost(items);
}

// Whether the selection may be compared.
bool LibraryView::canCompare() const
{
    return !m_deletedView && selectedIds().size() >= 2 && comparePoints() <= Similarity::kMaxPoints;
}

// Compare button.
void LibraryView::onCompareButton()
{
    if (canCompare())
        emit compareRequested(selectedIds());
}

// Merge button.
void LibraryView::onMergeButton()
{
    QList<qint64> ids = selectedIds();
    if (ids.isEmpty()) {
        const QList<MediaItem> &shown = m_gridModel->items();
        for (const MediaItem &item : shown)
            ids.append(item.id);
    }
    if (!ids.isEmpty())
        emit mergeRequested(ids);
}

// Export button.
void LibraryView::onExportButton()
{
    const QList<qint64> ids = selectedIds();
    if (!ids.isEmpty())
        emit exportRequested(ids);
}

// A folder of the move menu was chosen.
void LibraryView::onMoveAction()
{
    const QPointer<QAction> action = qobject_cast<QAction *>(sender());
    const QList<qint64> ids = movableSelectedIds(); // only media in iCloud
    if (!action || ids.isEmpty())
        return;
    const MoveTarget target = m_targets.value(action->data().toInt());
    if (!target.accountId.isEmpty())
        emit moveRequested(ids, target.accountId, target.folder);
}

// "Properties" of the selected medium.
void LibraryView::onProperties()
{
    const QList<qint64> ids = selectedIds();
    if (ids.size() == 1)
        emit propertiesRequested(ids.first());
}

// Context menu of the grid.
void LibraryView::onContextMenu(const QPoint &position)
{
    const QModelIndex index = m_grid->indexAt(position);
    if (index.isValid() && !m_grid->selectionModel()->isSelected(index)) // select mode: add it
        m_grid->selectionModel()->select(index, m_grid->isSelectMode() ? QItemSelectionModel::Select
                                                                       : QItemSelectionModel::ClearAndSelect);
    const QList<qint64> ids = selectedIds();
    m_contextMenu = std::make_unique<QMenu>(this); // popup(), not exec(): the browser cannot wait
    QMenu &menu = *m_contextMenu;
    if (!ids.isEmpty()) {
        menu.addAction(tr("Open"), this, &LibraryView::onOpenCurrent)->setEnabled(ids.size() == 1);
        if (index.isValid())
            m_grid->setCurrentIndex(index);
        if (!m_deletedView) {
            menu.addAction(m_favoriteButton->icon(), m_favoriteButton->toolTip(), this, &LibraryView::onFavoriteButton);
            if (!movableSelectedIds().isEmpty()) { // only for media in iCloud
                const QPointer<QMenu> move = menu.addMenu(Theme::icon(Theme::Glyph::Move), tr("Move to Nextcloud"));
                move->addActions(m_moveMenu->actions());
                move->setEnabled(!m_targets.isEmpty());
            }
        }
        menu.addAction(Theme::icon(Theme::Glyph::Export), tr("Export ..."), this, &LibraryView::onExportButton);
        if (!m_deletedView && !redatableSelectedIds().isEmpty()) // only media in Nextcloud
            menu.addAction(Theme::icon(Theme::Glyph::Clock), tr("Change Date and Time ..."), this,
                           &LibraryView::onRedate);
        if (!m_deletedView && selectedIds().size() >= 2) {
            const int points = comparePoints();
            const QPointer<QAction> compare = menu.addAction(
                Theme::icon(Theme::Glyph::Compare),
                points <= Similarity::kMaxPoints
                    ? tr("Compare Selected")
                    : tr("Compare Selected (too many: %1 of %2 points)").arg(points).arg(Similarity::kMaxPoints),
                this, &LibraryView::onCompareButton);
            compare->setEnabled(canCompare());
        }
        menu.addSeparator();
        if (m_duplicatesView)
            menu.addAction(Theme::icon(Theme::Glyph::Duplicates), tr("Merge"), this, &LibraryView::onMergeButton);
        if (m_deletedView)
            menu.addAction(Theme::icon(Theme::Glyph::Restore), tr("Restore"), this, &LibraryView::onDeleteButton);
        else
            menu.addAction(Theme::icon(Theme::Glyph::Trash), tr("Delete"), this, &LibraryView::onDeleteButton);
        if (ids.size() == 1) {
            menu.addSeparator();
            menu.addAction(Theme::icon(Theme::Glyph::Info), tr("Properties ..."), this, &LibraryView::onProperties);
        }
    } else if (!m_deletedView) {
        menu.addAction(Theme::icon(Theme::Glyph::Import), tr("Import ..."), this, &LibraryView::importRequested)
            ->setEnabled(!m_targets.isEmpty());
    }
    if (m_duplicatesView) {
        menu.addSeparator();
        menu.addAction(Theme::icon(Theme::Glyph::Duplicates), tr("Search for More Duplicates (slow) ..."), this,
                       &LibraryView::moreDuplicatesRequested);
    }
    if (!menu.isEmpty())
        menu.popup(m_grid->viewport()->mapToGlobal(position));
}
