#include "gridmodels.h"
#include <QDataStream>
#include <QIODevice>
#include <QLocale>
#include <QMimeData>
#include <memory>

namespace {

const int kMaxPixmaps = 450;
const int kRetryFailedSeconds = 120; // a failed thumbnail (e.g. network gone) is tried again after this time

// The local date an item was taken.
QDate localDate(const MediaItem &item)
{
    return item.created.isValid() ? item.created.toLocalTime().date() : QDate(1970, 1, 1);
}

} // namespace

// Creates an empty cache.
ThumbnailCache::ThumbnailCache(QObject *parent)
    : QObject(parent)
{
}

// The thumbnail of an item.
QPixmap ThumbnailCache::pixmap(const MediaItem &item)
{
    const auto found = m_pixmaps.constFind(item.id);
    if (found != m_pixmaps.constEnd() && m_keys.value(item.id) == item.cacheKey()) {
        m_order.removeOne(item.id);
        m_order.append(item.id);
        return found.value();
    }
    if (found != m_pixmaps.constEnd()) { // the file changed: make a new thumbnail
        m_pixmaps.remove(item.id);
        m_order.removeOne(item.id);
        m_failed.remove(item.id);
    }
    if (m_keys.value(item.id) != item.cacheKey()) {
        m_failed.remove(item.id);
        m_requested.remove(item.id);
    }
    m_keys.insert(item.id, item.cacheKey());
    const auto failedAt = m_failed.constFind(item.id);
    if (failedAt != m_failed.constEnd()
        && failedAt.value().secsTo(QDateTime::currentDateTimeUtc()) >= kRetryFailedSeconds)
        m_failed.remove(item.id);
    if (!m_requested.contains(item.id) && !m_failed.contains(item.id)) {
        m_requested.insert(item.id);
        emit requested(item.id);
    }
    return QPixmap();
}

// Whether no thumbnail could be made for the item.
bool ThumbnailCache::failed(qint64 itemId) const
{
    return m_failed.contains(itemId);
}

// Forgets everything.
void ThumbnailCache::clear()
{
    m_pixmaps.clear();
    m_keys.clear();
    m_order.clear();
    m_requested.clear();
    m_failed.clear();
}

// Tries again all thumbnails that could not be made.
void ThumbnailCache::retryFailed()
{
    if (m_failed.isEmpty())
        return;
    m_failed.clear();
    emit invalidated();
}

// The loader dropped a waiting request.
void ThumbnailCache::forget(qint64 itemId)
{
    m_requested.remove(itemId);
}

// Takes a thumbnail made by the loader.
void ThumbnailCache::store(qint64 itemId, const QImage &image)
{
    m_requested.remove(itemId);
    if (image.isNull()) {
        m_failed.insert(itemId, QDateTime::currentDateTimeUtc());
    } else {
        m_pixmaps.insert(itemId, QPixmap::fromImage(image));
        m_order.removeOne(itemId);
        m_order.append(itemId);
        while (m_order.size() > kMaxPixmaps)
            m_pixmaps.remove(m_order.takeFirst());
    }
    emit updated(itemId);
}

// The MIME type for dragged items.
QString MediaGridModel::mimeType()
{
    return QStringLiteral("application/x-pearphotos-items");
}

// Creates an empty model.
MediaGridModel::MediaGridModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

// Replaces the items.
void MediaGridModel::setItems(const QList<MediaItem> &items)
{
    bool sameRows = items.size() == m_items.size();
    for (int i = 0; sameRows && i < items.size(); ++i)
        sameRows = items.at(i).id == m_items.at(i).id;
    if (sameRows) {
        m_items = items;
        if (!items.isEmpty())
            emit dataChanged(index(0), index(int(items.size()) - 1));
        return;
    }
    beginResetModel();
    m_items = items;
    m_rows.clear();
    for (int i = 0; i < m_items.size(); ++i)
        m_rows.insert(m_items.at(i).id, i);
    endResetModel();
}

// All items.
const QList<MediaItem> &MediaGridModel::items() const
{
    return m_items;
}

// The item in a row.
MediaItem MediaGridModel::itemAt(int row) const
{
    return m_items.value(row);
}

// The row of an item.
int MediaGridModel::rowOf(qint64 itemId) const
{
    return m_rows.value(itemId, -1);
}

// Sets the length of a video found out later.
void MediaGridModel::setDuration(qint64 itemId, double seconds)
{
    const int row = rowOf(itemId);
    if (row < 0)
        return;
    m_items[row].duration = seconds;
    const QModelIndex changed = index(row, 0);
    emit dataChanged(changed, changed);
}

// Number of rows.
int MediaGridModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_items.size());
}

// Text, tooltip and id of a row.
QVariant MediaGridModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_items.size())
        return QVariant();
    const MediaItem &item = m_items.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
        return item.fileName;
    case Qt::ToolTipRole:
        return item.fileName + QLatin1Char('\n')
            + QLocale().toString(item.created.toLocalTime(), QLocale::LongFormat);
    case ItemIdRole:
        return item.id;
    default:
        return QVariant();
    }
}

// Items can be selected and dragged.
Qt::ItemFlags MediaGridModel::flags(const QModelIndex &index) const
{
    if (!index.isValid())
        return Qt::NoItemFlags;
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled;
}

// The MIME types of dragged items.
QStringList MediaGridModel::mimeTypes() const
{
    return {mimeType()};
}

// The ids of dragged items.
QMimeData *MediaGridModel::mimeData(const QModelIndexList &indexes) const
{
    // Qt's drag code takes ownership of the returned object (interface given by QAbstractItemModel)
    auto mime = std::make_unique<QMimeData>();
    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    for (const QModelIndex &index : indexes)
        stream << index.data(ItemIdRole).toLongLong();
    mime->setData(mimeType(), data);
    return mime.release();
}

// Reads the ids of dragged items.
QList<qint64> MediaGridModel::idsFromMime(const QMimeData &mime)
{
    QList<qint64> ids;
    QByteArray data = mime.data(mimeType());
    QDataStream stream(&data, QIODevice::ReadOnly);
    while (!stream.atEnd()) {
        qint64 id = 0;
        stream >> id;
        ids.append(id);
    }
    return ids;
}

// Creates an empty model.
CardsModel::CardsModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

// Builds the tiles from the items per year or per month.
QList<MediaCard> CardsModel::build(const QList<MediaItem> &items, bool years)
{
    QList<MediaCard> cards;
    for (int row = 0; row < items.size(); ++row) {
        const MediaItem &item = items.at(row);
        const QDate date = localDate(item);
        const QDate start = years ? QDate(date.year(), 1, 1) : QDate(date.year(), date.month(), 1);
        if (cards.isEmpty() || cards.last().start != start) {
            MediaCard card;
            card.start = start;
            card.firstRow = row;
            card.keyItem = item;
            card.title = years ? QString::number(date.year())
                               : QLocale().standaloneMonthName(date.month()) + QLatin1Char(' ') + QString::number(date.year());
            cards.append(card);
        }
        ++cards.last().count;
    }
    // the key photo: the first favorite photo, else the photo nearest to the middle of the period
    for (MediaCard &card : cards) {
        const int middle = card.firstRow + card.count / 2;
        card.keyItem = items.at(middle);
        int bestDistance = card.count + 1;
        for (int row = card.firstRow; row < card.firstRow + card.count; ++row) {
            const MediaItem &item = items.at(row);
            if (item.favorite && !item.isVideo()) {
                card.keyItem = item;
                break;
            }
            if (!item.isVideo() && qAbs(row - middle) < bestDistance) {
                bestDistance = qAbs(row - middle);
                card.keyItem = item;
            }
        }
    }
    for (MediaCard &card : cards)
        card.subtitle = tr("%n item(s)", nullptr, card.count);
    return cards;
}

// Replaces the tiles.
void CardsModel::setCards(const QList<MediaCard> &cards)
{
    beginResetModel();
    m_cards = cards;
    endResetModel();
}

// The tile in a row.
MediaCard CardsModel::cardAt(int row) const
{
    return m_cards.value(row);
}

// The row of the tile that contains the date.
int CardsModel::rowOf(const QDate &date, bool years) const
{
    const QDate start = years ? QDate(date.year(), 1, 1) : QDate(date.year(), date.month(), 1);
    for (int i = 0; i < m_cards.size(); ++i) {
        if (m_cards.at(i).start == start)
            return i;
    }
    return -1;
}

// Number of rows.
int CardsModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_cards.size());
}

// Title of a row.
QVariant CardsModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_cards.size())
        return QVariant();
    if (role == Qt::DisplayRole || role == Qt::AccessibleTextRole)
        return m_cards.at(index.row()).title;
    if (role == Qt::ToolTipRole)
        return m_cards.at(index.row()).subtitle;
    return QVariant();
}
