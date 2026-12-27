#ifndef SIDEBAR_H
#define SIDEBAR_H

#include "storage/librarystore.h"
#include "longpress.h"
#include "theme.h"
#include <QAbstractListModel>
#include <QHBoxLayout>
#include <QLabel>
#include <QListView>
#include <QProgressBar>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QVBoxLayout>
#include <QMenu>
#include <QWidget>
#include <memory>

// One row of the sidebar: a section heading or a selectable entry.
struct SidebarEntry
{
    bool header = false;
    QString title;
    MediaFilter filter;
    Theme::Glyph glyph = Theme::Glyph::Library;
    int count = -1;          // -1 = no number
    qint64 bytes = -1;       // space taken by the items; -1 = not shown
    bool dropTarget = false; // a Nextcloud folder: items and files can be dropped onto it
};

// The rows of the sidebar.
class SidebarModel : public QAbstractListModel
{
    Q_OBJECT
public:
    // Creates an empty model.
    explicit SidebarModel(QObject *parent = nullptr);

    // Replaces the rows.
    void setEntries(const QList<SidebarEntry> &entries);

    // The row at index (empty entry outside).
    SidebarEntry entryAt(int row) const;

    // The row showing filter (-1 if none).
    int rowOf(const MediaFilter &filter) const;

    // Number of rows.
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;

    // Text of a row.
    QVariant data(const QModelIndex &index, int role) const override;

    // Headings cannot be selected; folders accept drops.
    Qt::ItemFlags flags(const QModelIndex &index) const override;

private:
    QList<SidebarEntry> m_entries;
};

// Draws the rows of the sidebar in the style of Apple Photos.
class SidebarDelegate : public QStyledItemDelegate
{
    Q_OBJECT
public:
    // A size for people: "5,2 GB" (units of 1024 bytes, as Nextcloud and file managers show them).
    static QString sizeText(qint64 bytes, int precision);

    // Paints the rows of model.
    explicit SidebarDelegate(const SidebarModel &model, QObject *parent = nullptr);

    // Paints one row.
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;

    // The height of a row.
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;

    // Highlights the row a drag is over (-1 = none).
    void setDropRow(int row);

private:
    const SidebarModel &m_model;
    int m_dropRow = -1;
};

// The list of the sidebar; Nextcloud folders accept items dragged from the
// grid (move) and files from the file manager (import).
class SidebarList : public QListView
{
    Q_OBJECT
public:
    // Creates the list for model, drawn by delegate.
    SidebarList(const SidebarModel &model, SidebarDelegate &delegate, QWidget *parent = nullptr);

signals:
    // Items of the grid were dropped onto a row.
    void itemsDropped(const QList<qint64> &ids, int row);
    // Files were dropped onto a row.
    void filesDropped(const QStringList &files, int row);

protected:
    // Drag and drop onto folders.
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    // The folder row under a position (-1 if none).
    int dropRowAt(const QPoint &position) const;

    const SidebarModel &m_model;
    SidebarDelegate &m_delegate;
};

// The sidebar: library, favorites, videos, recently deleted, then the
// accounts with their folders; at the bottom the state of the sync and of
// running transfers and the buttons for display size, refresh and settings.
class Sidebar : public QWidget
{
    Q_OBJECT
public:
    // What the undo button would take back (empty: nothing; the button is then disabled).
    void setUndo(const QString &description);

    // Creates the sidebar.
    explicit Sidebar(QWidget *parent = nullptr);

    // Destroys the parts (in reverse order of declaration).
    ~Sidebar() override;

    // Replaces the rows (the selection stays if the entry still exists).
    void setEntries(const QList<SidebarEntry> &entries);

    // Selects the entry of filter (or the library).
    void select(const MediaFilter &filter);

    // The filter of the selected entry.
    MediaFilter currentFilter() const;

    // The entry of the selected row.
    SidebarEntry currentEntry() const;

    // The text at the bottom (detail as tooltip; error in red).
    void setStatus(const QString &text, const QString &detail, bool error);

    // Shows the progress of a transfer (total 0 = hide; total -1 = busy without numbers).
    void setProgress(int done, int total);

    // Adapts fonts after the display size changed.
    void updateFonts();

    // The list (for tests).
    SidebarList &list();

signals:
    // Another entry was selected.
    void filterChanged(const MediaFilter &filter);
    // Items were dropped onto a Nextcloud folder.
    void itemsDropped(const QList<qint64> &ids, const QString &accountId, const QString &folder);
    // Files were dropped onto a Nextcloud folder.
    void filesDropped(const QStringList &files, const QString &accountId, const QString &folder);
    // Buttons.
    void settingsRequested();
    void refreshRequested();
    void undoRequested();
    void zoomInRequested();
    void zoomOutRequested();
    void cancelRequested();
    // "Search for More Duplicates" in the context menu of "Duplicates".
    void moreDuplicatesRequested();
    // The status line was clicked: show what is going on (activity log).
    void statusClicked();

protected:
    // Clicks on the status line.
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    // The context menu of a row ("Duplicates": search for more).
    void onContextMenu(const QPoint &position);
    // The current row changed.
    void onCurrentChanged(const QModelIndex &current, const QModelIndex &previous);
    // Drops onto rows.
    void onItemsDropped(const QList<qint64> &ids, int row);
    void onFilesDropped(const QStringList &files, int row);

private:
    std::unique_ptr<SidebarModel> m_model;
    std::unique_ptr<SidebarDelegate> m_delegate;
    MediaFilter m_current;

    // Members are destroyed in reverse order: parents are declared before their
    // children, widgets before the layouts set on them.
    std::unique_ptr<QVBoxLayout> m_layout;
    std::unique_ptr<QHBoxLayout> m_statusLayout;
    std::unique_ptr<QHBoxLayout> m_buttonLayout;
    std::unique_ptr<SidebarList> m_list;
    std::unique_ptr<LongPress> m_listLongPress; // context menu by pressing and holding
    std::unique_ptr<QLabel> m_status;
    std::unique_ptr<QToolButton> m_cancelButton;
    std::unique_ptr<QProgressBar> m_progress;
    std::unique_ptr<QToolButton> m_smallerButton;
    std::unique_ptr<QToolButton> m_largerButton;
    std::unique_ptr<QToolButton> m_undoButton;
    std::unique_ptr<QToolButton> m_refreshButton;
    std::unique_ptr<QToolButton> m_settingsButton;
    std::unique_ptr<QMenu> m_contextMenu; // the last context menu (shown with popup())
};

#endif // SIDEBAR_H
