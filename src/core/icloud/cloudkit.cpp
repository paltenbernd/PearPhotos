#include "cloudkit.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QUrl>

// Whether the record has a field.
bool CloudRecord::has(const QString &field) const
{
    return fields.contains(field);
}

// The raw bytes of a BYTES / ENCRYPTED_BYTES field.
QByteArray CloudRecord::bytesField(const QString &field) const
{
    const QJsonValue value = fields.value(field).toObject().value(QStringLiteral("value"));
    if (!value.isString())
        return QByteArray();
    return QByteArray::fromBase64(value.toString().toLatin1());
}

// A text field.
QString CloudRecord::textField(const QString &field) const
{
    const QJsonObject object = fields.value(field).toObject();
    const QString type = object.value(QStringLiteral("type")).toString();
    if (type.contains(QLatin1String("BYTES")))
        return QString::fromUtf8(bytesField(field));
    return object.value(QStringLiteral("value")).toString();
}

// A number field.
qint64 CloudRecord::intField(const QString &field, qint64 fallback) const
{
    const QJsonValue value = fields.value(field).toObject().value(QStringLiteral("value"));
    return value.isDouble() ? qint64(value.toDouble()) : fallback;
}

// A floating point field.
double CloudRecord::doubleField(const QString &field, double fallback) const
{
    const QJsonValue value = fields.value(field).toObject().value(QStringLiteral("value"));
    return value.isDouble() ? value.toDouble() : fallback;
}

// The record name of a REFERENCE field.
QString CloudRecord::referenceName(const QString &field) const
{
    return fields.value(field).toObject().value(QStringLiteral("value")).toObject()
        .value(QStringLiteral("recordName")).toString();
}

// The download URL of an ASSETID field.
QString CloudRecord::assetUrl(const QString &field) const
{
    return fields.value(field).toObject().value(QStringLiteral("value")).toObject()
        .value(QStringLiteral("downloadURL")).toString();
}

// The size in bytes of an ASSETID field.
qint64 CloudRecord::assetSize(const QString &field) const
{
    return qint64(fields.value(field).toObject().value(QStringLiteral("value")).toObject()
                      .value(QStringLiteral("size")).toDouble());
}

// A record from its JSON form.
CloudRecord CloudRecord::fromJson(const QJsonObject &object)
{
    CloudRecord record;
    record.name = object.value(QStringLiteral("recordName")).toString();
    record.type = object.value(QStringLiteral("recordType")).toString();
    record.changeTag = object.value(QStringLiteral("recordChangeTag")).toString();
    record.modifiedMs = qint64(object.value(QStringLiteral("modified")).toObject()
                                   .value(QStringLiteral("timestamp")).toDouble());
    record.deleted = object.value(QStringLiteral("deleted")).toBool();
    record.fields = object.value(QStringLiteral("fields")).toObject();
    return record;
}

// Uses http, the service data of auth and the container.
CloudKitDatabase::CloudKitDatabase(HttpSession &http, const ICloudAuth &auth, const QString &databaseUrl,
                                   const QString &container)
    : m_http(http)
    , m_auth(auth)
    , m_databaseUrl(databaseUrl)
    , m_container(container)
{
    while (m_databaseUrl.endsWith(QLatin1Char('/')))
        m_databaseUrl.chop(1);
}

// POSTs body to a path of the private database.
bool CloudKitDatabase::post(const QString &path, const QJsonObject &body, QJsonObject &answer)
{
    m_error.clear();
    m_sessionExpired = false;
    m_urlExpired = false;
    QUrl url(m_databaseUrl + QStringLiteral("/database/1/") + m_container + QStringLiteral("/production/private") + path);
    QUrlQuery query = m_auth.serviceParameters();
    query.addQueryItem(QStringLiteral("remapEnums"), QStringLiteral("true"));
    query.addQueryItem(QStringLiteral("getCurrentSyncToken"), QStringLiteral("true"));
    url.setQuery(query);
    const HttpResponse response = m_http.send("POST", url, m_auth.serviceHeaders(),
                                              QJsonDocument(body).toJson(QJsonDocument::Compact));
    if (response.status == 401 || response.status == 421 || response.status == 403) {
        m_sessionExpired = true;
        m_error = QCoreApplication::translate("CloudKit", "The iCloud session has expired.");
        return false;
    }
    if (!response.isSuccess()) {
        m_error = response.status == 0
            ? response.errorString
            : QCoreApplication::translate("CloudKit", "iCloud answered with HTTP %1.").arg(response.status);
        return false;
    }
    answer = response.json().object();
    return true;
}

// Downloads an asset into a file.
bool CloudKitDatabase::download(const QString &url, const QString &fileName, const QString &targetPath)
{
    m_error.clear();
    m_urlExpired = false;
    if (url.isEmpty()) {
        m_urlExpired = true;
        m_error = QCoreApplication::translate("CloudKit", "iCloud offers no file for this item.");
        return false;
    }
    QString target = url;
    target.replace(QStringLiteral("${f}"), QString::fromUtf8(QUrl::toPercentEncoding(fileName)));
    QHash<QByteArray, QByteArray> headers;
    headers.insert("Origin", "https://www.icloud.com");
    headers.insert("Referer", "https://www.icloud.com/");
    const HttpResponse response = m_http.download(QUrl(target), headers, targetPath);
    if (!response.isSuccess()) {
        m_urlExpired = response.status == 403 || response.status == 404 || response.status == 410;
        m_error = response.status == 0
            ? response.errorString
            : QCoreApplication::translate("CloudKit", "A file could not be downloaded from iCloud (HTTP %1).")
                  .arg(response.status);
        return false;
    }
    return true;
}

// Reads a piece of an asset.
bool CloudKitDatabase::readRange(const QString &url, const QString &fileName, qint64 offset, qint64 length,
                                 QByteArray &data)
{
    m_error.clear();
    m_urlExpired = url.isEmpty();
    if (url.isEmpty() || length <= 0)
        return false;
    QString target = url;
    target.replace(QStringLiteral("${f}"), QString::fromUtf8(QUrl::toPercentEncoding(fileName)));
    QHash<QByteArray, QByteArray> headers;
    headers.insert("Origin", "https://www.icloud.com");
    headers.insert("Referer", "https://www.icloud.com/");
    headers.insert("Range", QByteArray("bytes=") + QByteArray::number(offset) + '-'
                                + QByteArray::number(offset + length - 1));
    const HttpResponse response = m_http.send("GET", QUrl(target), headers);
    if (!response.isSuccess()) {
        m_urlExpired = response.status == 403 || response.status == 404 || response.status == 410;
        m_error = response.errorString;
        return false;
    }
    // 206: just the piece; 200: the whole file
    data = response.status == 206 ? response.body.left(length) : response.body.mid(offset, length);
    return !data.isEmpty();
}

// Whether the last failure means the iCloud session expired.
bool CloudKitDatabase::sessionExpired() const
{
    return m_sessionExpired;
}

// Whether the last failure was an expired download URL.
bool CloudKitDatabase::urlExpired() const
{
    return m_urlExpired;
}

// The reason of the last failure.
QString CloudKitDatabase::errorString() const
{
    return m_error;
}

// Sets the reason of a failure found by a caller.
void CloudKitDatabase::setError(const QString &error, bool sessionExpired)
{
    m_error = error;
    m_sessionExpired = sessionExpired;
}
