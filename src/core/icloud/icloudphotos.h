#ifndef ICLOUDPHOTOS_H
#define ICLOUDPHOTOS_H

#include "cloudkit.h"
#include "model/mediaitem.h"
#include <QList>

// The iCloud photo library, read and changed through the same CloudKit
// calls the iCloud web site makes (container com.apple.photos.cloud, zone
// "PrimarySync"). Pear Photos changes only two fields Apple itself uses for
// this: "isFavorite" and "isDeleted" (= moved to "Recently Deleted", where
// Apple removes it after 30 days). Not an official Apple interface.
class ICloudPhotos
{
public:
    // Uses http (with the iCloud cookies), the service data of auth and the CloudKit host.
    ICloudPhotos(HttpSession &http, const ICloudAuth &auth, const QString &databaseUrl);

    // Whether iCloud has finished preparing the library for the web.
    bool checkIndexing(bool &ready);

    // All items of the library (deleted=false) or of "Recently Deleted" (deleted=true).
    bool fetchAll(bool deleted, QList<MediaItem> &items);

    // Fetches fresh download URLs and change tags of an item (URLs expire after a few hours).
    bool refresh(MediaItem &item);

    // Moves an item to "Recently Deleted" (deleted=true) or back (false).
    bool setDeleted(MediaItem &item, bool deleted);

    // Marks an item as favorite or not.
    bool setFavorite(MediaItem &item, bool favorite);

    // Downloads a file of an item (url = item.originalUrl, renderUrl or thumbUrl) into targetPath.
    bool download(MediaItem &item, const QString &url, const QString &targetPath);

    // Reads a piece of the original of an item (range request); an expired URL is renewed once.
    bool readOriginal(MediaItem &item, qint64 offset, qint64 length, QByteArray &data);

    // Whether the last failure means the iCloud session expired.
    bool sessionExpired() const;

    // The reason of the last failure.
    QString errorString() const;

    // Builds an item from an asset record and its master record.
    static MediaItem itemFromRecords(const CloudRecord &asset, const CloudRecord &master, bool deleted);

    // Builds the items of one query answer; assets is set to the number of asset records found.
    static QList<MediaItem> itemsFromAnswer(const QJsonObject &answer, bool deleted, int &assets);

private:
    // Changes one INT64 field of the asset record (with one retry after a conflict).
    bool updateAssetField(MediaItem &item, const QString &field, qint64 value);

    CloudKitDatabase m_database;
};

#endif // ICLOUDPHOTOS_H
