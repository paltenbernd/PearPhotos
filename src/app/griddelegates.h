#ifndef GRIDDELEGATES_H
#define GRIDDELEGATES_H

#include "gridmodels.h"
#include <QStyledItemDelegate>

// Draws one square tile of the photo grid like Apple Photos: the picture
// cropped to fill the square, a heart for favorites, the length of videos
// and a blue frame when selected.
class GridDelegate : public QStyledItemDelegate
{
    Q_OBJECT
public:
    // Paints the items of model with the thumbnails of cache.
    GridDelegate(ThumbnailCache &cache, const MediaGridModel &model, QObject *parent = nullptr);

    // Sets the edge length of a tile.
    void setTileSize(int size);

    // The edge length of a tile.
    int tileSize() const;

    // Paints one tile.
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;

    // The size of a tile.
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;

private:
    ThumbnailCache &m_cache;
    const MediaGridModel &m_model;
    int m_tileSize = 140;
};

// Draws one tile of the "Years" or "Months" view: a large key photo with
// rounded corners and the year or month written on it.
class CardDelegate : public QStyledItemDelegate
{
    Q_OBJECT
public:
    // Paints the tiles of model with the thumbnails of cache.
    CardDelegate(ThumbnailCache &cache, const CardsModel &model, QObject *parent = nullptr);

    // Sets the size of a tile.
    void setCardSize(const QSize &size);

    // Paints one tile.
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;

    // The size of a tile.
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;

private:
    ThumbnailCache &m_cache;
    const CardsModel &m_model;
    QSize m_cardSize = QSize(320, 240);
};

// Draws a pixmap so that it fills target completely (cropping the overflow).
void drawCovering(QPainter &painter, const QRectF &target, const QPixmap &pixmap);

#endif // GRIDDELEGATES_H
