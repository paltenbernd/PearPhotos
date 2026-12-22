#include "icloudphotos.h"
#include <QCoreApplication>
#include <QHash>
#include <QJsonArray>
#include <QTimeZone>

namespace {

const int kPageSize = 200; // records per query (asset + master per item)

// The zone of the photo library.
QJsonObject primaryZone()
{
    QJsonObject zone;
    zone.insert(QStringLiteral("zoneName"), QStringLiteral("PrimarySync"));
    return zone;
}

// A query filter "fieldName EQUALS value".
QJsonObject equalsFilter(const QString &field, const QString &type, const QJsonValue &value)
{
    QJsonObject fieldValue;
    fieldValue.insert(QStringLiteral("type"), type);
    fieldValue.insert(QStringLiteral("value"), value);
    QJsonObject filter;
    filter.insert(QStringLiteral("fieldName"), field);
    filter.insert(QStringLiteral("fieldValue"), fieldValue);
    filter.insert(QStringLiteral("comparator"), QStringLiteral("EQUALS"));
    return filter;
}

// Whether an Apple type identifier (UTI) names a video.
bool isVideoType(const QString &uti)
{
    return uti.contains(QLatin1String("movie")) || uti.contains(QLatin1String("mpeg-4"))
        || uti.contains(QLatin1String("video")) || uti.contains(QLatin1String("avi"));
}

} // namespace

// Uses http, the service data of auth and the CloudKit host.
ICloudPhotos::ICloudPhotos(HttpSession &http, const ICloudAuth &auth, const QString &databaseUrl)
    : m_database(http, auth, databaseUrl, QStringLiteral("com.apple.photos.cloud"))
{
}

// Builds an item from an asset record and its master record.
MediaItem ICloudPhotos::itemFromRecords(const CloudRecord &asset, const CloudRecord &master, bool deleted)
{
    MediaItem item;
    item.key = asset.name;
    item.etag = asset.changeTag;
    item.masterName = master.name;
    item.masterChangeTag = master.changeTag;
    item.fileName = master.textField(QStringLiteral("filenameEnc"));
    if (item.fileName.isEmpty())
        item.fileName = master.name + QStringLiteral(".JPG");
    item.originalType = master.textField(QStringLiteral("itemType"));
    if (item.originalType.isEmpty())
        item.originalType = master.textField(QStringLiteral("resOriginalFileType"));
    item.kind = isVideoType(item.originalType) || MediaItem::isVideoFileName(item.fileName) ? MediaItem::Kind::Video
                                                                                           : MediaItem::Kind::Photo;
    const qint64 assetDate = asset.intField(QStringLiteral("assetDate"));
    const qint64 addedDate = asset.intField(QStringLiteral("addedDate"));
    item.created = QDateTime::fromMSecsSinceEpoch(assetDate > 0 ? assetDate : addedDate, QTimeZone::utc());
    item.size = master.assetSize(QStringLiteral("resOriginalRes"));
    item.width = int(master.intField(QStringLiteral("resOriginalWidth")));
    item.height = int(master.intField(QStringLiteral("resOriginalHeight")));
    // no length: what iCloud lists is not the length of the video; Pear Photos reads it from the
    // movie header of the original (ThumbnailLoader), as for Nextcloud
    item.favorite = asset.intField(QStringLiteral("isFavorite")) == 1;
    item.deleted = deleted;
    if (deleted && asset.modifiedMs > 0)
        item.deletedAt = QDateTime::fromMSecsSinceEpoch(asset.modifiedMs, QTimeZone::utc());
    item.originalUrl = master.assetUrl(QStringLiteral("resOriginalRes"));
    // an edited photo has its own rendering on the asset record: that is what the user sees
    if (asset.has(QStringLiteral("resJPEGFullRes")) && !asset.textField(QStringLiteral("adjustmentType")).isEmpty()
        && item.kind == MediaItem::Kind::Photo)
        item.renderUrl = asset.assetUrl(QStringLiteral("resJPEGFullRes"));
    item.thumbUrl = asset.assetUrl(QStringLiteral("resJPEGThumbRes"));
    if (item.thumbUrl.isEmpty())
        item.thumbUrl = master.assetUrl(QStringLiteral("resJPEGThumbRes"));
    if (item.thumbUrl.isEmpty())
        item.thumbUrl = master.assetUrl(QStringLiteral("resJPEGMedRes"));
    return item;
}

// Builds the items of one query answer.
QList<MediaItem> ICloudPhotos::itemsFromAnswer(const QJsonObject &answer, bool deleted, int &assets)
{
    QList<CloudRecord> assetRecords;
    QHash<QString, CloudRecord> masters;
    const QJsonArray records = answer.value(QStringLiteral("records")).toArray();
    for (const QJsonValue &value : records) {
        const CloudRecord record = CloudRecord::fromJson(value.toObject());
        if (record.type == QLatin1String("CPLAsset"))
            assetRecords.append(record);
        else if (record.type == QLatin1String("CPLMaster"))
            masters.insert(record.name, record);
    }
    assets = int(assetRecords.size());
    QList<MediaItem> items;
    for (const CloudRecord &asset : assetRecords) {
        const QString masterName = asset.referenceName(QStringLiteral("masterRef"));
        if (!masters.contains(masterName))
            continue;
        items.append(itemFromRecords(asset, masters.value(masterName), deleted));
    }
    return items;
}

// Whether iCloud has finished preparing the library.
bool ICloudPhotos::checkIndexing(bool &ready)
{
    QJsonObject query;
    query.insert(QStringLiteral("recordType"), QStringLiteral("CheckIndexingState"));
    QJsonObject body;
    body.insert(QStringLiteral("query"), query);
    body.insert(QStringLiteral("zoneID"), primaryZone());
    QJsonObject answer;
    if (!m_database.post(QStringLiteral("/records/query"), body, answer))
        return false;
    const QJsonArray records = answer.value(QStringLiteral("records")).toArray();
    ready = records.isEmpty()
        || CloudRecord::fromJson(records.first().toObject()).textField(QStringLiteral("state")) == QLatin1String("FINISHED");
    return true;
}

// All items of the library or of "Recently Deleted".
bool ICloudPhotos::fetchAll(bool deleted, QList<MediaItem> &items)
{
    const QString listType = deleted ? QStringLiteral("CPLAssetAndMasterDeletedByExpungedDate")
                                     : QStringLiteral("CPLAssetAndMasterByAssetDateWithoutHiddenOrDeleted");
    qint64 offset = 0;
    for (int page = 0; page < 100000; ++page) {
        QJsonObject query;
        query.insert(QStringLiteral("recordType"), listType);
        query.insert(QStringLiteral("filterBy"),
                     QJsonArray{equalsFilter(QStringLiteral("startRank"), QStringLiteral("INT64"), double(offset)),
                                equalsFilter(QStringLiteral("direction"), QStringLiteral("STRING"),
                                             QStringLiteral("ASCENDING"))});
        QJsonObject body;
        body.insert(QStringLiteral("query"), query);
        body.insert(QStringLiteral("resultsLimit"), kPageSize);
        body.insert(QStringLiteral("zoneID"), primaryZone());
        QJsonObject answer;
        if (!m_database.post(QStringLiteral("/records/query"), body, answer))
            return false;
        int assets = 0;
        items.append(itemsFromAnswer(answer, deleted, assets));
        if (assets == 0)
            return true;
        offset += assets;
    }
    return true;
}

// Fetches fresh download URLs and change tags of an item.
bool ICloudPhotos::refresh(MediaItem &item)
{
    QJsonArray wanted;
    for (const QString &name : {item.key, item.masterName}) {
        QJsonObject entry;
        entry.insert(QStringLiteral("recordName"), name);
        wanted.append(entry);
    }
    QJsonObject body;
    body.insert(QStringLiteral("records"), wanted);
    body.insert(QStringLiteral("zoneID"), primaryZone());
    QJsonObject answer;
    if (!m_database.post(QStringLiteral("/records/lookup"), body, answer))
        return false;
    CloudRecord asset;
    CloudRecord master;
    const QJsonArray records = answer.value(QStringLiteral("records")).toArray();
    for (const QJsonValue &value : records) {
        const CloudRecord record = CloudRecord::fromJson(value.toObject());
        if (record.name == item.key)
            asset = record;
        else if (record.name == item.masterName)
            master = record;
    }
    if (asset.name.isEmpty() || master.name.isEmpty()) {
        m_database.setError(QCoreApplication::translate("ICloudPhotos", "The item no longer exists in iCloud."));
        return false;
    }
    const MediaItem fresh = itemFromRecords(asset, master, item.deleted);
    item.etag = fresh.etag;
    item.masterChangeTag = fresh.masterChangeTag;
    item.originalUrl = fresh.originalUrl;
    item.renderUrl = fresh.renderUrl;
    item.thumbUrl = fresh.thumbUrl;
    item.favorite = fresh.favorite;
    return true;
}

// Changes one INT64 field of the asset record.
bool ICloudPhotos::updateAssetField(MediaItem &item, const QString &field, qint64 value)
{
    for (int attempt = 0; attempt < 2; ++attempt) {
        QJsonObject fieldValue;
        fieldValue.insert(QStringLiteral("value"), double(value));
        QJsonObject fields;
        fields.insert(field, fieldValue);
        QJsonObject record;
        record.insert(QStringLiteral("recordName"), item.key);
        record.insert(QStringLiteral("recordType"), QStringLiteral("CPLAsset"));
        record.insert(QStringLiteral("recordChangeTag"), item.etag);
        record.insert(QStringLiteral("fields"), fields);
        QJsonObject operation;
        operation.insert(QStringLiteral("operationType"), QStringLiteral("update"));
        operation.insert(QStringLiteral("record"), record);
        QJsonObject body;
        body.insert(QStringLiteral("operations"), QJsonArray{operation});
        body.insert(QStringLiteral("zoneID"), primaryZone());
        body.insert(QStringLiteral("atomic"), true);
        QJsonObject answer;
        if (!m_database.post(QStringLiteral("/records/modify"), body, answer))
            return false;
        const QJsonObject result = answer.value(QStringLiteral("records")).toArray().first().toObject();
        const QString error = result.value(QStringLiteral("serverErrorCode")).toString();
        if (error.isEmpty()) {
            const QString tag = result.value(QStringLiteral("recordChangeTag")).toString();
            if (!tag.isEmpty())
                item.etag = tag;
            return true;
        }
        // someone (e.g. the iPhone) changed the record meanwhile: fetch the new change tag and try again
        if (attempt == 0 && (error == QLatin1String("CONFLICT") || error == QLatin1String("OPLOCK_FAILURE"))
            && refresh(item))
            continue;
        m_database.setError(QCoreApplication::translate("ICloudPhotos", "iCloud refused the change: %1")
                                .arg(result.value(QStringLiteral("reason")).toString(error)),
                            error == QLatin1String("AUTHENTICATION_FAILED"));
        return false;
    }
    return false;
}

// Moves an item to "Recently Deleted" or back.
bool ICloudPhotos::setDeleted(MediaItem &item, bool deleted)
{
    return updateAssetField(item, QStringLiteral("isDeleted"), deleted ? 1 : 0);
}

// Marks an item as favorite or not.
bool ICloudPhotos::setFavorite(MediaItem &item, bool favorite)
{
    return updateAssetField(item, QStringLiteral("isFavorite"), favorite ? 1 : 0);
}

// Downloads a file of an item; an expired URL is renewed once.
bool ICloudPhotos::download(MediaItem &item, const QString &url, const QString &targetPath)
{
    if (m_database.download(url, item.fileName, targetPath))
        return true;
    if (!m_database.urlExpired())
        return false;
    const bool original = url == item.originalUrl;
    const bool render = !url.isEmpty() && url == item.renderUrl;
    if (!refresh(item))
        return false;
    const QString fresh = original ? item.originalUrl : (render ? item.renderUrl : item.thumbUrl);
    return m_database.download(fresh, item.fileName, targetPath);
}

// Reads a piece of the original of an item.
bool ICloudPhotos::readOriginal(MediaItem &item, qint64 offset, qint64 length, QByteArray &data)
{
    if (m_database.readRange(item.originalUrl, item.fileName, offset, length, data))
        return true;
    if (!m_database.urlExpired() || !refresh(item))
        return false;
    return m_database.readRange(item.originalUrl, item.fileName, offset, length, data);
}

// Whether the last failure means the iCloud session expired.
bool ICloudPhotos::sessionExpired() const
{
    return m_database.sessionExpired();
}

// The reason of the last failure.
QString ICloudPhotos::errorString() const
{
    return m_database.errorString();
}
