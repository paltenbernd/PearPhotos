#ifndef CLOUDKIT_H
#define CLOUDKIT_H

#include "icloudauth.h"
#include "network/httpsession.h"
#include <QJsonObject>
#include <QString>
#include <QStringList>

// One CloudKit record (a photo asset, its master file, ...).
// (Taken over from Pear Notes.)
struct CloudRecord
{
    QString name;       // recordName
    QString type;       // recordType, e.g. "CPLAsset"
    QString changeTag;  // recordChangeTag: changes with every change of the record
    qint64 modifiedMs = 0; // when the record was changed last
    bool deleted = false;
    QJsonObject fields;

    // Whether the record has a field.
    bool has(const QString &field) const;

    // The raw bytes of a BYTES / ENCRYPTED_BYTES field (base64 in JSON).
    QByteArray bytesField(const QString &field) const;

    // A text field (STRING, or bytes read as UTF-8).
    QString textField(const QString &field) const;

    // A number field (INT64, TIMESTAMP, DOUBLE ...); fallback if missing.
    qint64 intField(const QString &field, qint64 fallback = 0) const;

    // A floating point field; fallback if missing.
    double doubleField(const QString &field, double fallback = 0) const;

    // The record name of a REFERENCE field.
    QString referenceName(const QString &field) const;

    // The download URL of an ASSETID field.
    QString assetUrl(const QString &field) const;

    // The size in bytes of an ASSETID field.
    qint64 assetSize(const QString &field) const;

    // A record from its JSON form.
    static CloudRecord fromJson(const QJsonObject &object);
};

// The private database of one CloudKit container of the signed-in iCloud
// account, reached the way the iCloud web site reaches it.
class CloudKitDatabase
{
public:
    // Uses http (with the iCloud cookies), the service data of auth and the container (e.g. "com.apple.photos.cloud").
    CloudKitDatabase(HttpSession &http, const ICloudAuth &auth, const QString &databaseUrl, const QString &container);

    // POSTs body to a path of the private database ("/records/query", ...) and returns the JSON answer.
    bool post(const QString &path, const QJsonObject &body, QJsonObject &answer);

    // Downloads an asset from its download URL ("${f}" is replaced by fileName) into a file.
    bool download(const QString &url, const QString &fileName, const QString &targetPath);

    // Whether the last failure means the iCloud session expired.
    bool sessionExpired() const;

    // Reads length bytes from offset of an asset (a range request), e.g. the header of a video.
    bool readRange(const QString &url, const QString &fileName, qint64 offset, qint64 length, QByteArray &data);

    // Whether the last failure was an expired download URL (403/404/410).
    bool urlExpired() const;

    // The reason of the last failure.
    QString errorString() const;

    // Sets the reason of a failure found by a caller.
    void setError(const QString &error, bool sessionExpired = false);

private:
    HttpSession &m_http;
    const ICloudAuth &m_auth;
    QString m_databaseUrl;
    QString m_container;
    QString m_error;
    bool m_sessionExpired = false;
    bool m_urlExpired = false;
};

#endif // CLOUDKIT_H
