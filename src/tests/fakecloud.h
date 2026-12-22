#ifndef FAKECLOUD_H
#define FAKECLOUD_H

#include "fakeserver.h"
#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <QUrlQuery>
#include <functional>
#include <QTimeZone>

// A simulated Nextcloud (WebDAV files of user "peter", trash bin, OCS user
// API) and a simulated iCloud photo library (CloudKit queries, modify,
// lookup and downloads) on one local FakeServer. The tests check what the
// app sends and what ends up "on the server".
class FakeCloud : public QObject
{
    Q_OBJECT
public:
    // A file on the simulated Nextcloud.
    struct File {
        QByteArray data;
        qint64 mtime = 0;
        qint64 ctime = 0;
        bool favorite = false;
        QByteArray checksum; // as sent in OC-Checksum
        int fileId = 0;
        qint64 taken = 0;   // photo metadata of the server (Nextcloud 28+; 0 / empty: none)
        int width = 0;
        int height = 0;
        QByteArray make;
    };
    // An item of the simulated iCloud library.
    struct Asset {
        QString name;       // asset record name
        QString tag = QStringLiteral("a1");
        QString master;     // master record name
        QString fileName;
        QString type = QStringLiteral("public.heic");
        qint64 dateMs = 0;
        bool favorite = false;
        bool deleted = false;
        QByteArray data;
        double listedDuration = 0; // a "duration" field of the asset record (if > 0)
    };

    QMap<QString, File> files;      // remote path -> file
    QSet<QString> directories;      // remote folder paths ("/Photos")
    QMap<QString, File> trash;      // trash entry name -> file (original path in trashOrigin)
    QMap<QString, QString> trashOrigin;
    QList<Asset> assets;
    int nextFileId = 100;
    int expireCloudKit = 0;         // the next n CloudKit requests answer "session expired" (421)
    FakeServer server;

    // Starts the server with an empty Nextcloud (only the root folder).
    FakeCloud()
    {
        directories.insert(QStringLiteral("/"));
        server.setHandler(std::bind(&FakeCloud::handle, this, std::placeholders::_1));
    }

    // The server address.
    QString url() const { return server.url(QString()); }

    // Creates a folder with all parents.
    void addDirectory(const QString &path)
    {
        QString current;
        const QStringList parts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        for (const QString &part : parts) {
            current += QLatin1Char('/') + part;
            directories.insert(current);
        }
    }

    // Whether the server answers every request with 503 (down, maintenance).
    bool offline = false;

    // Whether the server makes previews (/index.php/core/preview).
    bool previews = false;

    // Puts a file on the server (with its folder).
    void addFile(const QString &path, const QByteArray &data, qint64 mtime = 1600000000)
    {
        addDirectory(path.section(QLatin1Char('/'), 0, -2));
        File file;
        file.data = data;
        file.mtime = mtime;
        file.fileId = nextFileId++;
        files.insert(path, file);
    }

private:
    // The parent folder of a path.
    static QString parentOf(const QString &path)
    {
        const QString parent = path.section(QLatin1Char('/'), 0, -2);
        return parent.isEmpty() ? QStringLiteral("/") : parent;
    }

    // One <d:response> of a PROPFIND answer.
    QByteArray davResponse(const QString &href, bool directory, const File &file, const QString &trashName = QString(),
                           const QString &trashOriginal = QString()) const
    {
        QByteArray xml = "<d:response><d:href>" + QUrl::toPercentEncoding(href, "/") + "</d:href><d:propstat><d:prop>";
        if (directory) {
            xml += "<d:resourcetype><d:collection/></d:resourcetype>";
        } else {
            xml += "<d:resourcetype/><d:getcontentlength>" + QByteArray::number(file.data.size())
                + "</d:getcontentlength><d:getlastmodified>"
                + QDateTime::fromSecsSinceEpoch(file.mtime, QTimeZone::utc()).toString(Qt::RFC2822Date).toUtf8()
                + "</d:getlastmodified><d:getetag>\"e" + QByteArray::number(file.fileId) + "-"
                + QByteArray::number(file.mtime) + "\"</d:getetag><oc:fileid>" + QByteArray::number(file.fileId)
                + "</oc:fileid><oc:favorite>" + (file.favorite ? "1" : "0") + "</oc:favorite><nc:creation_time>"
                + QByteArray::number(file.ctime) + "</nc:creation_time><d:getcontenttype>image/jpeg</d:getcontenttype>";
            if (!file.checksum.isEmpty())
                xml += "<oc:checksums><oc:checksum>" + file.checksum + "</oc:checksum></oc:checksums>";
            if (file.taken > 0)
                xml += "<nc:metadata-photos-original_date_time>" + QByteArray::number(file.taken)
                    + "</nc:metadata-photos-original_date_time>";
            if (file.width > 0)
                xml += "<nc:metadata-photos-size>{&quot;width&quot;:" + QByteArray::number(file.width)
                    + ",&quot;height&quot;:" + QByteArray::number(file.height) + "}</nc:metadata-photos-size>";
            if (!file.make.isEmpty())
                xml += "<nc:metadata-photos-ifd0>{&quot;Make&quot;:&quot;" + file.make
                    + "&quot;,&quot;Model&quot;:&quot;x&quot;}</nc:metadata-photos-ifd0>";
            if (!trashName.isEmpty())
                xml += "<nc:trashbin-filename>" + trashName.toUtf8() + "</nc:trashbin-filename>"
                    "<nc:trashbin-original-location>" + trashOriginal.toUtf8() + "</nc:trashbin-original-location>"
                    "<nc:trashbin-deletion-time>1700000000</nc:trashbin-deletion-time>";
        }
        return xml + "</d:prop><d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>";
    }

    // A multistatus document.
    static FakeServer::Response multistatus(const QByteArray &responses)
    {
        return FakeServer::Response(207,
                                    "<?xml version=\"1.0\"?><d:multistatus xmlns:d=\"DAV:\" xmlns:oc=\"http://owncloud.org/ns\" "
                                    "xmlns:nc=\"http://nextcloud.org/ns\">" + responses + "</d:multistatus>",
                                    "application/xml");
    }

    // Answers WebDAV requests on the user's files.
    FakeServer::Response handleFiles(const FakeServer::Request &request, QString path)
    {
        const QString prefix = QStringLiteral("/remote.php/dav/files/peter");
        if (path.isEmpty())
            path = QStringLiteral("/");
        if (path.size() > 1 && path.endsWith(QLatin1Char('/')))
            path.chop(1);
        if (request.method == "PROPFIND") {
            if (files.contains(path))
                return multistatus(davResponse(prefix + path, false, files.value(path)));
            if (!directories.contains(path))
                return FakeServer::Response(404);
            QByteArray xml = davResponse(prefix + (path == QLatin1String("/") ? QString() : path) + QLatin1Char('/'), true, File());
            if (request.headers.value("depth") != "0") {
                for (const QString &directory : directories) {
                    if (directory != path && parentOf(directory) == path)
                        xml += davResponse(prefix + directory + QLatin1Char('/'), true, File());
                }
                for (auto it = files.cbegin(); it != files.cend(); ++it) {
                    if (parentOf(it.key()) == path)
                        xml += davResponse(prefix + it.key(), false, it.value());
                }
            }
            return multistatus(xml);
        }
        if (request.method == "MKCOL") {
            if (directories.contains(path))
                return FakeServer::Response(405);
            if (!directories.contains(parentOf(path)))
                return FakeServer::Response(409);
            directories.insert(path);
            return FakeServer::Response(201);
        }
        if (request.method == "PUT") {
            if (!directories.contains(parentOf(path)))
                return FakeServer::Response(409);
            if (request.headers.value("if-none-match") == "*" && files.contains(path))
                return FakeServer::Response(412); // only if new, but there is one
            File file;
            file.data = request.body;
            file.mtime = request.headers.value("x-oc-mtime").toLongLong();
            file.ctime = request.headers.value("x-oc-ctime").toLongLong();
            file.checksum = request.headers.value("oc-checksum");
            file.fileId = nextFileId++;
            files.insert(path, file);
            return FakeServer::Response(201);
        }
        if (request.method == "PROPPATCH") {
            if (!files.contains(path))
                return FakeServer::Response(404);
            File &file = files[path];
            static const QRegularExpression creation(QStringLiteral("<nc:creation_time>(\\d+)</nc:creation_time>"));
            static const QRegularExpression favorite(QStringLiteral("<oc:favorite>(\\d)</oc:favorite>"));
            const QString body = QString::fromUtf8(request.body);
            const QRegularExpressionMatch c = creation.match(body);
            if (c.hasMatch())
                file.ctime = c.captured(1).toLongLong();
            const QRegularExpressionMatch f = favorite.match(body);
            if (f.hasMatch())
                file.favorite = f.captured(1) == QLatin1String("1");
            return multistatus("<d:response><d:href>x</d:href><d:propstat><d:status>HTTP/1.1 200 OK</d:status>"
                               "</d:propstat></d:response>");
        }
        if (request.method == "GET") {
            if (!files.contains(path))
                return FakeServer::Response(404);
            const QByteArray data = files.value(path).data;
            const QByteArray range = request.headers.value("range"); // "bytes=first-last"
            if (range.startsWith("bytes=")) {
                const qint64 first = range.mid(6).split('-').value(0).toLongLong();
                const qint64 last = range.mid(6).split('-').value(1).toLongLong();
                return FakeServer::Response(206, data.mid(first, last - first + 1), "application/octet-stream");
            }
            return FakeServer::Response(200, data, "image/jpeg");
        }
        if (request.method == "MOVE") {
            if (!files.contains(path))
                return FakeServer::Response(404);
            QString target = QUrl::fromPercentEncoding(QUrl(QString::fromUtf8(request.headers.value("destination"))).path(QUrl::FullyEncoded).toUtf8());
            target = target.mid(prefix.size());
            if (files.contains(target))
                return FakeServer::Response(412);
            if (!directories.contains(parentOf(target)))
                return FakeServer::Response(409);
            files.insert(target, files.take(path));
            return FakeServer::Response(201);
        }
        if (request.method == "DELETE") {
            if (!files.contains(path))
                return FakeServer::Response(404);
            const QString name = path.section(QLatin1Char('/'), -1) + QStringLiteral(".d1700000000");
            trash.insert(name, files.take(path));
            trashOrigin.insert(name, path.mid(1));
            return FakeServer::Response(204);
        }
        return FakeServer::Response(405);
    }

    // A CloudKit record of an asset.
    QJsonObject assetRecord(const Asset &asset) const
    {
        QJsonObject fields;
        fields.insert(QStringLiteral("assetDate"), QJsonObject{{QStringLiteral("value"), double(asset.dateMs)},
                                                               {QStringLiteral("type"), QStringLiteral("TIMESTAMP")}});
        fields.insert(QStringLiteral("isFavorite"), QJsonObject{{QStringLiteral("value"), asset.favorite ? 1 : 0}});
        if (asset.listedDuration > 0)
            fields.insert(QStringLiteral("duration"), QJsonObject{{QStringLiteral("value"), asset.listedDuration}});
        fields.insert(QStringLiteral("masterRef"),
                      QJsonObject{{QStringLiteral("value"), QJsonObject{{QStringLiteral("recordName"), asset.master}}},
                                  {QStringLiteral("type"), QStringLiteral("REFERENCE")}});
        return QJsonObject{{QStringLiteral("recordName"), asset.name}, {QStringLiteral("recordType"), QStringLiteral("CPLAsset")},
                           {QStringLiteral("recordChangeTag"), asset.tag}, {QStringLiteral("fields"), fields}};
    }

    // A CloudKit record of the master (original file) of an asset.
    QJsonObject masterRecord(const Asset &asset) const
    {
        const QString download = url() + QStringLiteral("/download/") + asset.name + QStringLiteral("/${f}");
        QJsonObject fields;
        fields.insert(QStringLiteral("filenameEnc"),
                      QJsonObject{{QStringLiteral("value"), QString::fromLatin1(asset.fileName.toUtf8().toBase64())},
                                  {QStringLiteral("type"), QStringLiteral("ENCRYPTED_BYTES")}});
        fields.insert(QStringLiteral("itemType"), QJsonObject{{QStringLiteral("value"), asset.type}});
        fields.insert(QStringLiteral("resOriginalRes"),
                      QJsonObject{{QStringLiteral("value"), QJsonObject{{QStringLiteral("downloadURL"), download},
                                                                        {QStringLiteral("size"), double(asset.data.size())}}}});
        fields.insert(QStringLiteral("resJPEGThumbRes"),
                      QJsonObject{{QStringLiteral("value"), QJsonObject{{QStringLiteral("downloadURL"), download}}}});
        return QJsonObject{{QStringLiteral("recordName"), asset.master}, {QStringLiteral("recordType"), QStringLiteral("CPLMaster")},
                           {QStringLiteral("recordChangeTag"), QStringLiteral("m1")}, {QStringLiteral("fields"), fields}};
    }

    // Answers CloudKit requests of the photo library.
    FakeServer::Response handleCloudKit(const FakeServer::Request &request, const QString &path)
    {
        const QJsonObject body = QJsonDocument::fromJson(request.body).object();
        QJsonArray records;
        if (path.endsWith(QLatin1String("/records/query"))) {
            const QJsonObject query = body.value(QStringLiteral("query")).toObject();
            const QString type = query.value(QStringLiteral("recordType")).toString();
            if (type == QLatin1String("CheckIndexingState")) {
                records.append(QJsonObject{{QStringLiteral("recordName"), QStringLiteral("state")},
                                           {QStringLiteral("fields"), QJsonObject{{QStringLiteral("state"),
                                            QJsonObject{{QStringLiteral("value"), QStringLiteral("FINISHED")}}}}}});
            } else {
                const bool deleted = type.contains(QLatin1String("DeletedByExpungedDate"));
                const int start = int(query.value(QStringLiteral("filterBy")).toArray().first().toObject()
                                          .value(QStringLiteral("fieldValue")).toObject().value(QStringLiteral("value")).toDouble());
                QList<Asset> matching;
                for (const Asset &asset : assets) {
                    if (asset.deleted == deleted)
                        matching.append(asset);
                }
                // one asset per page, so the paging is tested
                if (start < matching.size()) {
                    records.append(assetRecord(matching.at(start)));
                    records.append(masterRecord(matching.at(start)));
                }
            }
        } else if (path.endsWith(QLatin1String("/records/modify"))) {
            const QJsonObject record = body.value(QStringLiteral("operations")).toArray().first().toObject()
                                           .value(QStringLiteral("record")).toObject();
            for (Asset &asset : assets) {
                if (asset.name != record.value(QStringLiteral("recordName")).toString())
                    continue;
                if (asset.tag != record.value(QStringLiteral("recordChangeTag")).toString()) {
                    records.append(QJsonObject{{QStringLiteral("recordName"), asset.name},
                                               {QStringLiteral("serverErrorCode"), QStringLiteral("CONFLICT")}});
                    break;
                }
                const QJsonObject fields = record.value(QStringLiteral("fields")).toObject();
                if (fields.contains(QStringLiteral("isDeleted")))
                    asset.deleted = fields.value(QStringLiteral("isDeleted")).toObject().value(QStringLiteral("value")).toInt() == 1;
                if (fields.contains(QStringLiteral("isFavorite")))
                    asset.favorite = fields.value(QStringLiteral("isFavorite")).toObject().value(QStringLiteral("value")).toInt() == 1;
                asset.tag += QLatin1Char('x');
                records.append(assetRecord(asset));
            }
        } else if (path.endsWith(QLatin1String("/records/lookup"))) {
            const QJsonArray wanted = body.value(QStringLiteral("records")).toArray();
            for (const QJsonValue &value : wanted) {
                const QString name = value.toObject().value(QStringLiteral("recordName")).toString();
                for (const Asset &asset : assets) {
                    if (asset.name == name)
                        records.append(assetRecord(asset));
                    else if (asset.master == name)
                        records.append(masterRecord(asset));
                }
            }
        }
        return FakeServer::Response(200, QJsonDocument(QJsonObject{{QStringLiteral("records"), records}}).toJson(),
                                    "application/json");
    }

    // Answers every request of the app.
    FakeServer::Response handle(const FakeServer::Request &request)
    {
        if (offline)
            return FakeServer::Response(503, "Service Unavailable", "text/plain");
        const QString full = QUrl::fromPercentEncoding(request.path);
        const QString path = full.section(QLatin1Char('?'), 0, 0);
        if (path.startsWith(QLatin1String("/remote.php/dav/files/peter")))
            return handleFiles(request, path.mid(QStringLiteral("/remote.php/dav/files/peter").size()));
        if (path.startsWith(QLatin1String("/remote.php/dav/trashbin/peter/trash")) && request.method == "MOVE") {
            const QString name = path.section(QLatin1Char('/'), -1); // restore: back to where it was
            if (!trash.contains(name))
                return FakeServer::Response(404);
            files.insert(QLatin1Char('/') + trashOrigin.take(name), trash.take(name));
            return FakeServer::Response(201);
        }
        if (path.startsWith(QLatin1String("/remote.php/dav/trashbin/peter/trash"))) {
            QByteArray xml = davResponse(QStringLiteral("/remote.php/dav/trashbin/peter/trash/"), true, File());
            for (auto it = trash.cbegin(); it != trash.cend(); ++it)
                xml += davResponse(QStringLiteral("/remote.php/dav/trashbin/peter/trash/") + it.key(), false, it.value(),
                                   it.key().section(QStringLiteral(".d"), 0, 0), trashOrigin.value(it.key()));
            return multistatus(xml);
        }
        if (path == QLatin1String("/index.php/core/preview") && previews) {
            // the preview service: the picture of a file, at most x by y pixels, as JPEG
            const QUrlQuery query(QUrl(full).query());
            const int fileId = query.queryItemValue(QStringLiteral("fileId")).toInt();
            const int size = query.queryItemValue(QStringLiteral("x")).toInt();
            for (auto it = files.cbegin(); it != files.cend(); ++it) {
                if (it.value().fileId != fileId)
                    continue;
                QImage image;
                if (!image.loadFromData(it.value().data))
                    break;
                QByteArray jpeg;
                QBuffer buffer(&jpeg);
                buffer.open(QIODevice::WriteOnly);
                image.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation).save(&buffer, "JPEG", 80);
                return FakeServer::Response(200, jpeg, "image/jpeg");
            }
            return FakeServer::Response(404, QByteArray(), "text/plain");
        }
        if (path.startsWith(QLatin1String("/ocs/v2.php/cloud/user")))
            return FakeServer::Response(200, "{\"ocs\":{\"data\":{\"id\":\"peter\"}}}", "application/json");
        if (path.startsWith(QLatin1String("/database/1/com.apple.photos.cloud/"))) {
            if (expireCloudKit > 0) {
                --expireCloudKit;
                return FakeServer::Response(421, "{}", "application/json");
            }
            return handleCloudKit(request, path);
        }
        if (path.startsWith(QLatin1String("/download/"))) {
            const QString name = path.section(QLatin1Char('/'), 2, 2);
            for (const Asset &asset : assets) {
                if (asset.name != name)
                    continue;
                const QByteArray range = request.headers.value("range"); // "bytes=first-last"
                if (range.startsWith("bytes=")) {
                    const qint64 first = range.mid(6).split('-').value(0).toLongLong();
                    const qint64 last = range.mid(6).split('-').value(1).toLongLong();
                    return FakeServer::Response(206, asset.data.mid(first, last - first + 1), "application/octet-stream");
                }
                return FakeServer::Response(200, asset.data, "application/octet-stream");
            }
        }
        return FakeServer::Response(404);
    }
};

#endif // FAKECLOUD_H
