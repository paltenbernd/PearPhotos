#include "sidebar.h"
#include "gridmodels.h"
#include <QEvent>
#include <QApplication>
#include <QDragEnterEvent>
#include <QLocale>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QUrl>

namespace {

// Makes a small flat button of the bottom row.
void setupBottomButton(QToolButton &button, const QString &tip)
{
    button.setAutoRaise(true);
    button.setToolTip(tip);
    button.setFocusPolicy(Qt::NoFocus);
}

} // namespace

// Creates an empty model.
SidebarModel::SidebarModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

// Replaces the rows.
void SidebarModel::setEntries(const QList<SidebarEntry> &entries)
{
    bool sameRows = entries.size() == m_entries.size();
    for (int i = 0; sameRows && i < entries.size(); ++i)
        sameRows = entries.at(i).header == m_entries.at(i).header && entries.at(i).filter == m_entries.at(i).filter
            && entries.at(i).title == m_entries.at(i).title;
    if (sameRows) {
        m_entries = entries;
        if (!entries.isEmpty())
            emit dataChanged(index(0), index(int(entries.size()) - 1));
        return;
    }
    beginResetModel();
    m_entries = entries;
    endResetModel();
}

// The row at index.
SidebarEntry SidebarModel::entryAt(int row) const
{
    return m_entries.value(row);
}

// The row showing filter.
int SidebarModel::rowOf(const MediaFilter &filter) const
{
    for (int i = 0; i < m_entries.size(); ++i) {
        if (!m_entries.at(i).header && m_entries.at(i).filter == filter)
            return i;
    }
    return -1;
}

// Number of rows.
int SidebarModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_entries.size());
}

// Text of a row.
QVariant SidebarModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_entries.size())
        return QVariant();
    const SidebarEntry &entry = m_entries.at(index.row());
    if (role == Qt::DisplayRole || role == Qt::AccessibleTextRole)
        return entry.title;
    if (role == Qt::ToolTipRole && !entry.header) {
        QStringList lines;
        if (entry.filter.scope == MediaFilter::Scope::Folder)
            lines.append(entry.filter.folder);
        if (entry.count >= 0)
            lines.append(tr("%n photo(s) and video(s)", nullptr, entry.count));
        if (entry.bytes >= 0)
            lines.append(tr("%1 (size of the originals)").arg(SidebarDelegate::sizeText(entry.bytes, 2)));
        return lines.isEmpty() ? QVariant() : QVariant(lines.join(QLatin1Char('\n')));
    }
    return QVariant();
}

// Headings cannot be selected; folders accept drops.
Qt::ItemFlags SidebarModel::flags(const QModelIndex &index) const
{
    if (!index.isValid() || index.row() >= m_entries.size())
        return Qt::NoItemFlags;
    if (m_entries.at(index.row()).header)
        return Qt::ItemIsEnabled;
    Qt::ItemFlags result = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    if (m_entries.at(index.row()).dropTarget)
        result |= Qt::ItemIsDropEnabled;
    return result;
}

// Paints the rows of model.
SidebarDelegate::SidebarDelegate(const SidebarModel &model, QObject *parent)
    : QStyledItemDelegate(parent)
    , m_model(model)
{
}

// Highlights the row a drag is over.
void SidebarDelegate::setDropRow(int row)
{
    m_dropRow = row;
}

// The height of a row.
QSize SidebarDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const QFontMetrics metrics(option.font);
    const SidebarEntry entry = m_model.entryAt(index.row());
    if (entry.header)
        return QSize(100, metrics.height() + (index.row() == 0 ? 8 : 18));
    return QSize(100, metrics.height() + 12);
}

// Paints one row.
void SidebarDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const SidebarEntry entry = m_model.entryAt(index.row());
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    const QRect rect = option.rect;
    if (entry.header) {
        QFont font = option.font;
        font.setBold(true);
        font.setPointSizeF(font.pointSizeF() * 0.85);
        painter->setFont(font);
        painter->setPen(Theme::secondaryText());
        painter->drawText(rect.adjusted(14, 0, -8, -3), Qt::AlignLeft | Qt::AlignBottom,
                          QFontMetrics(font).elidedText(entry.title, Qt::ElideRight, rect.width() - 22));
        painter->restore();
        return;
    }
    const QRectF background = QRectF(rect).adjusted(6, 1, -6, -1);
    if (option.state & QStyle::State_Selected) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(Theme::selectionTint());
        painter->drawRoundedRect(background, 6, 6);
    }
    if (index.row() == m_dropRow) {
        painter->setPen(QPen(Theme::pearGreen(), 2));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(background.adjusted(1, 1, -1, -1), 6, 6);
    }
    const int iconSize = QFontMetrics(option.font).height() + 2;
    const QRectF iconRect(rect.left() + 14, rect.center().y() - iconSize / 2.0, iconSize, iconSize);
    Theme::paintGlyph(*painter, entry.glyph, iconRect, Theme::pearGreen());
    painter->setFont(option.font);
    QStringList numbers; // e.g. "1.234 · 5,2 GB"
    if (entry.count >= 0)
        numbers.append(QLocale().toString(entry.count));
    if (entry.bytes > 0)
        numbers.append(sizeText(entry.bytes, entry.bytes < 10LL * 1024 * 1024 * 1024 ? 1 : 0));
    const QString countText = numbers.join(QStringLiteral(" · "));
    QFont numberFont = option.font; // a little smaller, so the names keep their room
    if (option.font.pointSizeF() > 0)
        numberFont.setPointSizeF(option.font.pointSizeF() * 0.88);
    const int countWidth = countText.isEmpty() ? 0 : QFontMetrics(numberFont).horizontalAdvance(countText) + 8;
    const QRect textRect(int(iconRect.right()) + 8, rect.top(), rect.right() - int(iconRect.right()) - 22 - countWidth,
                         rect.height());
    painter->setPen(Theme::text());
    painter->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter,
                      QFontMetrics(option.font).elidedText(entry.title, Qt::ElideRight, textRect.width()));
    if (!countText.isEmpty()) {
        painter->setPen(Theme::secondaryText());
        painter->setFont(numberFont);
        painter->drawText(QRect(rect.right() - 14 - countWidth, rect.top(), countWidth, rect.height()),
                          Qt::AlignRight | Qt::AlignVCenter, countText);
    }
    painter->restore();
}

// A size for people: "5,2 GB" (units of 1024 bytes, as Nextcloud and file managers show them).
QString SidebarDelegate::sizeText(qint64 bytes, int precision)
{
    return QLocale().formattedDataSize(bytes, precision, QLocale::DataSizeTraditionalFormat);
}

// Creates the list.
SidebarList::SidebarList(const SidebarModel &model, SidebarDelegate &delegate, QWidget *parent)
    : QListView(parent)
    , m_model(model)
    , m_delegate(delegate)
{
    setAcceptDrops(true);
    setDropIndicatorShown(false);
    setFrameShape(QFrame::NoFrame);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
}

// The folder row under a position.
int SidebarList::dropRowAt(const QPoint &position) const
{
    const QModelIndex index = indexAt(position);
    if (!index.isValid() || !m_model.entryAt(index.row()).dropTarget)
        return -1;
    return index.row();
}

// A drag enters the list.
void SidebarList::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasFormat(MediaGridModel::mimeType()) || event->mimeData()->hasUrls())
        event->acceptProposedAction();
    else
        event->ignore();
}

// A drag moves over the list: only folders accept it.
void SidebarList::dragMoveEvent(QDragMoveEvent *event)
{
    const int row = dropRowAt(event->position().toPoint());
    m_delegate.setDropRow(row);
    viewport()->update();
    if (row >= 0)
        event->acceptProposedAction();
    else
        event->ignore();
}

// A drag leaves the list.
void SidebarList::dragLeaveEvent(QDragLeaveEvent *event)
{
    m_delegate.setDropRow(-1);
    viewport()->update();
    QListView::dragLeaveEvent(event);
}

// Something was dropped onto a row.
void SidebarList::dropEvent(QDropEvent *event)
{
    const int row = dropRowAt(event->position().toPoint());
    m_delegate.setDropRow(-1);
    viewport()->update();
    if (row < 0) {
        event->ignore();
        return;
    }
    event->acceptProposedAction();
    if (event->mimeData()->hasFormat(MediaGridModel::mimeType())) {
        emit itemsDropped(MediaGridModel::idsFromMime(*event->mimeData()), row);
        return;
    }
    QStringList files;
    const QList<QUrl> urls = event->mimeData()->urls();
    for (const QUrl &url : urls) {
        if (url.isLocalFile())
            files.append(url.toLocalFile());
    }
    if (!files.isEmpty())
        emit filesDropped(files, row);
}

// Creates the sidebar.
Sidebar::Sidebar(QWidget *parent)
    : QWidget(parent)
    , m_model(std::make_unique<SidebarModel>())
    , m_delegate(std::make_unique<SidebarDelegate>(*m_model))
    , m_layout(std::make_unique<QVBoxLayout>())
    , m_statusLayout(std::make_unique<QHBoxLayout>())
    , m_buttonLayout(std::make_unique<QHBoxLayout>())
    , m_list(std::make_unique<SidebarList>(*m_model, *m_delegate))
    , m_listLongPress(std::make_unique<LongPress>(*m_list->viewport()))
    , m_status(std::make_unique<QLabel>())
    , m_cancelButton(std::make_unique<QToolButton>())
    , m_progress(std::make_unique<QProgressBar>())
    , m_smallerButton(std::make_unique<QToolButton>())
    , m_largerButton(std::make_unique<QToolButton>())
    , m_undoButton(std::make_unique<QToolButton>())
    , m_refreshButton(std::make_unique<QToolButton>())
    , m_settingsButton(std::make_unique<QToolButton>())
{
    setAutoFillBackground(true);
    QPalette pal = palette();
    pal.setColor(QPalette::Window, Theme::sidebarBackground());
    pal.setColor(QPalette::Base, Theme::sidebarBackground());
    setPalette(pal);
    setMinimumWidth(180);

    m_list->setModel(m_model.get());
    m_list->setItemDelegate(m_delegate.get());

    m_status->setWordWrap(true);
    m_status->setForegroundRole(QPalette::PlaceholderText);
    m_status->setCursor(Qt::PointingHandCursor);
    m_status->setToolTip(tr("Click: what is going on"));
    m_status->installEventFilter(this);
    m_cancelButton->setIcon(Theme::icon(Theme::Glyph::Close, Theme::secondaryText(), 16));
    setupBottomButton(*m_cancelButton, tr("Stop after the current item"));
    m_cancelButton->setVisible(false);
    m_statusLayout->setContentsMargins(14, 4, 8, 0);
    m_statusLayout->addWidget(m_status.get(), 1);
    m_statusLayout->addWidget(m_cancelButton.get());
    m_progress->setTextVisible(false);
    m_progress->setMaximumHeight(6);
    m_progress->setVisible(false);

    m_smallerButton->setText(QStringLiteral("A−"));
    setupBottomButton(*m_smallerButton, tr("Smaller (Ctrl+-)"));
    m_largerButton->setText(QStringLiteral("A+"));
    setupBottomButton(*m_largerButton, tr("Larger (Ctrl++)"));
    m_undoButton->setIcon(Theme::icon(Theme::Glyph::Undo, Theme::secondaryText()));
    setUndo(QString());
    m_refreshButton->setIcon(Theme::icon(Theme::Glyph::Refresh, Theme::secondaryText()));
    setupBottomButton(*m_refreshButton, tr("Refresh now and load missing previews again (F5)"));
    m_settingsButton->setIcon(Theme::icon(Theme::Glyph::Gear, Theme::secondaryText()));
    setupBottomButton(*m_settingsButton, tr("Accounts and Settings"));
    m_buttonLayout->setContentsMargins(8, 0, 8, 8);
    m_buttonLayout->addWidget(m_smallerButton.get());
    m_buttonLayout->addWidget(m_largerButton.get());
    m_buttonLayout->addStretch(1);
    m_buttonLayout->addWidget(m_undoButton.get());
    m_buttonLayout->addWidget(m_refreshButton.get());
    m_buttonLayout->addWidget(m_settingsButton.get());

    m_layout->setContentsMargins(0, 10, 0, 0);
    m_layout->setSpacing(4);
    m_layout->addWidget(m_list.get(), 1);
    m_layout->addLayout(m_statusLayout.get());
    m_layout->addWidget(m_progress.get());
    m_layout->addLayout(m_buttonLayout.get());
    setLayout(m_layout.get());

    connect(m_list->selectionModel(), &QItemSelectionModel::currentChanged, this, &Sidebar::onCurrentChanged);
    connect(m_list.get(), &SidebarList::itemsDropped, this, &Sidebar::onItemsDropped);
    connect(m_list.get(), &SidebarList::filesDropped, this, &Sidebar::onFilesDropped);
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_list.get(), &SidebarList::customContextMenuRequested, this, &Sidebar::onContextMenu);
    connect(m_settingsButton.get(), &QToolButton::clicked, this, &Sidebar::settingsRequested);
    connect(m_refreshButton.get(), &QToolButton::clicked, this, &Sidebar::refreshRequested);
    connect(m_undoButton.get(), &QToolButton::clicked, this, &Sidebar::undoRequested);
    connect(m_smallerButton.get(), &QToolButton::clicked, this, &Sidebar::zoomOutRequested);
    connect(m_largerButton.get(), &QToolButton::clicked, this, &Sidebar::zoomInRequested);
    connect(m_cancelButton.get(), &QToolButton::clicked, this, &Sidebar::cancelRequested);
    updateFonts();
}

// Destroys the parts.
Sidebar::~Sidebar() = default;

// The list (for tests).
SidebarList &Sidebar::list()
{
    return *m_list;
}

// Replaces the rows.
void Sidebar::setEntries(const QList<SidebarEntry> &entries)
{
    const MediaFilter keep = m_current;
    m_list->selectionModel()->blockSignals(true);
    m_model->setEntries(entries);
    m_list->selectionModel()->blockSignals(false);
    select(keep);
}

// Selects the entry of filter (or the library).
void Sidebar::select(const MediaFilter &filter)
{
    int row = m_model->rowOf(filter);
    if (row < 0)
        row = m_model->rowOf(MediaFilter());
    if (row < 0)
        return;
    const QModelIndex index = m_model->index(row);
    if (m_list->currentIndex() == index) {
        m_list->selectionModel()->select(index, QItemSelectionModel::ClearAndSelect);
        m_current = m_model->entryAt(row).filter;
        return;
    }
    m_list->setCurrentIndex(index);
}

// The filter of the selected entry.
MediaFilter Sidebar::currentFilter() const
{
    return m_current;
}

// The entry of the selected row.
SidebarEntry Sidebar::currentEntry() const
{
    return m_model->entryAt(m_model->rowOf(m_current));
}

// The current row changed.
void Sidebar::onCurrentChanged(const QModelIndex &current, const QModelIndex &)
{
    if (!current.isValid())
        return;
    const SidebarEntry entry = m_model->entryAt(current.row());
    if (entry.header)
        return;
    const bool changed = !(entry.filter == m_current);
    m_current = entry.filter;
    if (changed)
        emit filterChanged(m_current);
}

// Items were dropped onto a row.
void Sidebar::onItemsDropped(const QList<qint64> &ids, int row)
{
    const SidebarEntry entry = m_model->entryAt(row);
    if (entry.dropTarget && !ids.isEmpty())
        emit itemsDropped(ids, entry.filter.accountId, entry.filter.folder);
}

// Files were dropped onto a row.
void Sidebar::onFilesDropped(const QStringList &files, int row)
{
    const SidebarEntry entry = m_model->entryAt(row);
    if (entry.dropTarget && !files.isEmpty())
        emit filesDropped(files, entry.filter.accountId, entry.filter.folder);
}

// Clicks on the status line open the activity log.
bool Sidebar::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_status.get() && event->type() == QEvent::MouseButtonRelease) {
        emit statusClicked();
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

// The text at the bottom.
void Sidebar::setStatus(const QString &text, const QString &detail, bool error)
{
    m_status->setText(text);
    m_status->setToolTip(detail.isEmpty() ? tr("Click: what is going on") : detail);
    QPalette pal = m_status->palette();
    pal.setColor(QPalette::PlaceholderText, error ? QColor(0xD7, 0x3A, 0x2F) : Theme::secondaryText());
    m_status->setPalette(pal);
}

// Shows the progress of a transfer.
void Sidebar::setProgress(int done, int total)
{
    m_progress->setVisible(total != 0);
    m_cancelButton->setVisible(total != 0);
    if (total < 0) {
        m_progress->setRange(0, 0);
    } else if (total > 0) {
        m_progress->setRange(0, total);
        m_progress->setValue(qBound(0, done, total));
    }
}

// Adapts fonts after the display size changed.
void Sidebar::updateFonts()
{
    QFont statusFont = QApplication::font();
    statusFont.setPointSizeF(statusFont.pointSizeF() * 0.9);
    m_status->setFont(statusFont);
    m_list->setFont(QApplication::font());
    m_list->doItemsLayout();
}

// What the undo button would take back.
void Sidebar::setUndo(const QString &description)
{
    m_undoButton->setEnabled(!description.isEmpty());
    setupBottomButton(*m_undoButton, description.isEmpty() ? tr("Undo (Ctrl+Z): nothing to undo")
                                                           : tr("Undo: %1 (Ctrl+Z)").arg(description));
}

// The context menu of a row.
void Sidebar::onContextMenu(const QPoint &position)
{
    const SidebarEntry entry = m_model->entryAt(m_list->indexAt(position).row());
    if (entry.header || entry.filter.scope != MediaFilter::Scope::Duplicates)
        return;
    m_contextMenu = std::make_unique<QMenu>(this); // popup(), not exec(): the browser cannot wait
    m_contextMenu->addAction(Theme::icon(Theme::Glyph::Duplicates), tr("Search for More Duplicates (slow) ..."), this,
                             &Sidebar::moreDuplicatesRequested);
    m_contextMenu->popup(m_list->viewport()->mapToGlobal(position));
}
