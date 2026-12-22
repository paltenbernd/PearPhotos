#include "griddelegates.h"
#include "theme.h"
#include <QApplication>
#include <QPainter>
#include <QPainterPath>

// Draws a pixmap so that it fills target completely.
void drawCovering(QPainter &painter, const QRectF &target, const QPixmap &pixmap)
{
    const QSizeF source = pixmap.deviceIndependentSize();
    if (source.isEmpty())
        return;
    const qreal scale = qMax(target.width() / source.width(), target.height() / source.height());
    const QSizeF shown(target.width() / scale, target.height() / scale);
    const QRectF part((source.width() - shown.width()) / 2, (source.height() - shown.height()) / 2, shown.width(),
                      shown.height());
    const qreal ratio = pixmap.devicePixelRatio();
    painter.drawPixmap(target, pixmap,
                       QRectF(part.x() * ratio, part.y() * ratio, part.width() * ratio, part.height() * ratio));
}

// Paints the items of model with the thumbnails of cache.
GridDelegate::GridDelegate(ThumbnailCache &cache, const MediaGridModel &model, QObject *parent)
    : QStyledItemDelegate(parent)
    , m_cache(cache)
    , m_model(model)
{
}

// Sets the edge length of a tile.
void GridDelegate::setTileSize(int size)
{
    m_tileSize = qMax(40, size);
}

// The edge length of a tile.
int GridDelegate::tileSize() const
{
    return m_tileSize;
}

// The size of a tile (2 pixels gap like Apple Photos).
QSize GridDelegate::sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const
{
    return QSize(m_tileSize + 2, m_tileSize + 2);
}

// Paints one tile.
void GridDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const MediaItem item = m_model.itemAt(index.row());
    const QRectF tile = QRectF(option.rect).adjusted(1, 1, -1, -1);
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setRenderHint(QPainter::SmoothPixmapTransform);
    const QPixmap pixmap = m_cache.pixmap(item);
    if (pixmap.isNull()) {
        painter->fillRect(tile, Theme::placeholder());
        const qreal glyph = qMin(tile.width(), tile.height()) / 3;
        const QRectF glyphRect(tile.center().x() - glyph / 2, tile.center().y() - glyph / 2, glyph, glyph);
        Theme::paintGlyph(*painter, item.isVideo() ? Theme::Glyph::Video : Theme::Glyph::Library, glyphRect,
                          Theme::secondaryText());
    } else {
        drawCovering(*painter, tile, pixmap);
    }

    const qreal badge = qBound(12.0, tile.width() / 8, 20.0);
    // a soft shade at the bottom keeps the white badges readable on bright photos
    if (item.favorite || item.isVideo()) {
        QLinearGradient shade(tile.bottomLeft() - QPointF(0, badge * 2.2), tile.bottomLeft());
        shade.setColorAt(0, QColor(0, 0, 0, 0));
        shade.setColorAt(1, QColor(0, 0, 0, 110));
        painter->fillRect(QRectF(tile.left(), tile.bottom() - badge * 2.2, tile.width(), badge * 2.2), shade);
    }
    if (item.favorite)
        Theme::paintGlyph(*painter, Theme::Glyph::HeartFilled,
                          QRectF(tile.left() + 4, tile.bottom() - badge - 4, badge, badge), Qt::white);
    if (item.isVideo()) {
        QFont font = option.font;
        font.setPixelSize(int(badge * 0.8));
        font.setBold(true);
        painter->setFont(font);
        painter->setPen(Qt::white);
        const QString text = item.duration > 0 ? Theme::formatDuration(item.duration) : QString();
        const QRectF textRect(tile.left(), tile.bottom() - badge - 4, tile.width() - 6, badge);
        painter->drawText(textRect, Qt::AlignRight | Qt::AlignVCenter, text);
        const qreal textWidth = text.isEmpty() ? 0 : painter->fontMetrics().horizontalAdvance(text) + 3;
        Theme::paintGlyph(*painter, Theme::Glyph::Video,
                          QRectF(tile.right() - 6 - textWidth - badge, tile.bottom() - badge - 4, badge, badge),
                          Qt::white);
    }
    if (option.state & QStyle::State_Selected) {
        painter->setBrush(QColor(255, 255, 255, 50));
        painter->setPen(QPen(Theme::selectionBlue(), 3));
        painter->drawRect(tile.adjusted(1.5, 1.5, -1.5, -1.5));
        // the round blue check mark in the corner
        const QRectF check(tile.right() - badge - 6, tile.bottom() - badge - 6, badge + 2, badge + 2);
        painter->setBrush(Theme::selectionBlue());
        painter->setPen(QPen(Qt::white, 1.5));
        painter->drawEllipse(check);
        QPainterPath tick;
        tick.moveTo(check.left() + check.width() * 0.28, check.top() + check.height() * 0.52);
        tick.lineTo(check.left() + check.width() * 0.44, check.top() + check.height() * 0.68);
        tick.lineTo(check.left() + check.width() * 0.72, check.top() + check.height() * 0.34);
        painter->setBrush(Qt::NoBrush);
        painter->setPen(QPen(Qt::white, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter->drawPath(tick);
    }
    if (option.state & QStyle::State_HasFocus && !(option.state & QStyle::State_Selected)) {
        painter->setBrush(Qt::NoBrush);
        painter->setPen(QPen(Theme::selectionBlue(), 1, Qt::DotLine));
        painter->drawRect(tile.adjusted(0.5, 0.5, -0.5, -0.5));
    }
    painter->restore();
}

// Paints the tiles of model with the thumbnails of cache.
CardDelegate::CardDelegate(ThumbnailCache &cache, const CardsModel &model, QObject *parent)
    : QStyledItemDelegate(parent)
    , m_cache(cache)
    , m_model(model)
{
}

// Sets the size of a tile.
void CardDelegate::setCardSize(const QSize &size)
{
    m_cardSize = size;
}

// The size of a tile.
QSize CardDelegate::sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const
{
    return m_cardSize;
}

// Paints one tile.
void CardDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const MediaCard card = m_model.cardAt(index.row());
    const QRectF tile = QRectF(option.rect).adjusted(8, 8, -8, -8);
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath rounded;
    rounded.addRoundedRect(tile, 12, 12);
    painter->setClipPath(rounded);
    const QPixmap pixmap = m_cache.pixmap(card.keyItem);
    if (pixmap.isNull())
        painter->fillRect(tile, Theme::placeholder());
    else
        drawCovering(*painter, tile, pixmap);
    // shade at the top for the title
    QLinearGradient shade(tile.topLeft(), tile.topLeft() + QPointF(0, tile.height() * 0.45));
    shade.setColorAt(0, QColor(0, 0, 0, 140));
    shade.setColorAt(1, QColor(0, 0, 0, 0));
    painter->fillRect(tile, shade);
    if (option.state & QStyle::State_MouseOver)
        painter->fillRect(tile, QColor(255, 255, 255, 30));
    painter->setClipping(false);

    QFont titleFont = option.font;
    titleFont.setBold(true);
    titleFont.setPointSizeF(titleFont.pointSizeF() * 1.9);
    painter->setFont(titleFont);
    painter->setPen(Qt::white);
    const QFontMetricsF titleMetrics(titleFont);
    const QRectF titleRect(tile.left() + 16, tile.top() + 12, tile.width() - 32, titleMetrics.height());
    painter->drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter,
                      titleMetrics.elidedText(card.title, Qt::ElideRight, titleRect.width()));
    QFont subtitleFont = option.font;
    subtitleFont.setPointSizeF(subtitleFont.pointSizeF() * 1.05);
    painter->setFont(subtitleFont);
    painter->setPen(QColor(255, 255, 255, 220));
    painter->drawText(QRectF(titleRect.left(), titleRect.bottom() + 2, titleRect.width(), QFontMetricsF(subtitleFont).height()),
                      Qt::AlignLeft | Qt::AlignVCenter, card.subtitle);
    if (option.state & QStyle::State_HasFocus) {
        painter->setBrush(Qt::NoBrush);
        painter->setPen(QPen(Theme::selectionBlue(), 2));
        painter->drawRoundedRect(tile.adjusted(1, 1, -1, -1), 12, 12);
    }
    painter->restore();
}
