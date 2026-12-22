#ifndef GRIDMODELS_H
#define GRIDMODELS_H

#include "model/mediaitem.h"
#include <QAbstractListModel>
#include <QDate>
#include <QDateTime>
#include <QHash>
#include <QImage>
#include <QList>
#include <QObject>
#include <QPixmap>
#include <QSet>

// The thumbnails in memory (the most recently used few hundred). Missing
// ones are requested from the ThumbnailLoader thread; when one arrives,
// updated() tells the views to repaint.
class ThumbnailCache : public QObject
{
    Q_OBJECT
public:
    // Creates an empty cache.
    explicit ThumbnailCache(QObject *parent = nullptr);

    // The thumbnail of an item; a null pixmap (and a request) if it is not loaded yet.
    QPixmap pixmap(const MediaItem &item);

    // Whether no thumbnail could be made for the item.
    bool failed(qint64 itemId) const;

    // Forgets everything (e.g. after an account was removed).
    void clear();

    // Tries again all thumbnails that could not be made (e.g. "Refresh").
    void retryFailed();

public slots:
    // Takes a thumbnail made by the loader.
    void store(qint64 itemId, const QImage &image);

    // The loader dropped a waiting request: it is asked again when the tile is shown next.
    void forget(qint64 itemId);

signals:
    // A thumbnail is needed.
    void requested(qint64 itemId);
    // A thumbnail arrived.
    void updated(qint64 itemId);
    // Many thumbnails may change (the views repaint everything).
    void invalidated();

private:
    QHash<qint64, QPixmap> m_pixmaps;
    QHash<qint64, QString> m_keys;   // cache key the pixmap belongs to
    QList<qint64> m_order;           // least recently used first
    QSet<qint64> m_requested;
    QHash<qint64, QDateTime> m_failed; // when making the thumbnail failed (tried again after a while)
};

// The items of the photo grid ("All Photos").
class MediaGridModel : public QAbstractListModel
{
    Q_OBJECT
public:
    // Data roles beside the standard ones.
    enum Roles { ItemIdRole = Qt::UserRole + 1 };

    // The MIME type for items dragged out of the grid (list of ids).
    static QString mimeType();

    // Creates an empty model.
    explicit MediaGridModel(QObject *parent = nullptr);

    // Replaces the items.
    void setItems(const QList<MediaItem> &items);

    // All items.
    const QList<MediaItem> &items() const;

    // The item in a row (empty item outside).
    MediaItem itemAt(int row) const;

    // The row of an item (-1 if not shown).
    int rowOf(qint64 itemId) const;

    // Sets the length of a video found out later (its tile shows it at once).
    void setDuration(qint64 itemId, double seconds);

    // Number of rows.
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;

    // Text, tooltip and id of a row.
    QVariant data(const QModelIndex &index, int role) const override;

    // Items can be selected and dragged.
    Qt::ItemFlags flags(const QModelIndex &index) const override;

    // The MIME types of dragged items.
    QStringList mimeTypes() const override;

    // The ids of dragged items.
    QMimeData *mimeData(const QModelIndexList &indexes) const override;

    // Reads the ids of dragged items.
    static QList<qint64> idsFromMime(const QMimeData &mime);

private:
    QList<MediaItem> m_items;
    QHash<qint64, int> m_rows;
};

// One tile of the "Years" or "Months" view.
struct MediaCard
{
    QString title;     // "2024" or "July 2024"
    QString subtitle;  // "1,234 items"
    QDate start;       // first day of the year / month
    int firstRow = 0;  // row of the first item in the grid model
    int count = 0;
    MediaItem keyItem; // the photo shown on the tile
};

// The tiles of the "Years" and "Months" views.
class CardsModel : public QAbstractListModel
{
    Q_OBJECT
public:
    // Creates an empty model.
    explicit CardsModel(QObject *parent = nullptr);

    // Builds the tiles from the items (sorted oldest first) per year or per month.
    static QList<MediaCard> build(const QList<MediaItem> &items, bool years);

    // Replaces the tiles.
    void setCards(const QList<MediaCard> &cards);

    // The tile in a row.
    MediaCard cardAt(int row) const;

    // The row of the tile that contains the date (-1 if none).
    int rowOf(const QDate &date, bool years) const;

    // Number of rows.
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;

    // Title of a row.
    QVariant data(const QModelIndex &index, int role) const override;

private:
    QList<MediaCard> m_cards;
};

#endif // GRIDMODELS_H
