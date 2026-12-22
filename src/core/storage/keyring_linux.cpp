// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Peter Altenbernd <peter.altenbernd@h-da.de>
// The system keyring on Linux: the freedesktop.org Secret Service over D-Bus
// (KWallet, gnome-keyring, KeePassXC, ...).
#include "keyring.h"
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QMap>
#include <QVariant>
#include <mutex>

namespace {

// Represents the freedesktop Secret Service "Secret" struct
// (session object path, empty parameters, secret bytes, content type),
// see the Secret Service API specification section 2.2.
struct DBusSecret
{
    QDBusObjectPath session;
    QByteArray parameters;
    QByteArray value;
    QString contentType = "text/plain; charset=utf8";
};

// Serializes a DBusSecret into a D-Bus "(oayays)" argument.
QDBusArgument &operator<<(QDBusArgument &arg, const DBusSecret &secret)
{
    arg.beginStructure();
    arg << secret.session << secret.parameters << secret.value << secret.contentType;
    arg.endStructure();
    return arg;
}

// Deserializes a D-Bus "(oayays)" argument into a DBusSecret.
const QDBusArgument &operator>>(const QDBusArgument &arg, DBusSecret &secret)
{
    arg.beginStructure();
    arg >> secret.session >> secret.parameters >> secret.value >> secret.contentType;
    arg.endStructure();
    return arg;
}

// Part of the stored data (the keyring items are found by it): never change it.
const char kKeyringApplicationAttribute[] = "pearphotos";

const char SERVICE[] = "org.freedesktop.secrets";
const char DEFAULT_COLLECTION[] = "/org/freedesktop/secrets/aliases/default";

} // namespace

Q_DECLARE_METATYPE(DBusSecret)

namespace {

// Registers the D-Bus types. The Secret Service "Attributes" property is a plain
// string/string dictionary (a{ss}); Qt6 requires it to be registered explicitly,
// or QDBusMarshaller aborts at runtime.
void registerTypesNow()
{
    qDBusRegisterMetaType<DBusSecret>();
    qDBusRegisterMetaType<QMap<QString, QString>>();
}

// Registers the D-Bus types once (several threads make credential stores).
void registerTypes()
{
    static std::once_flag once;
    std::call_once(once, registerTypesNow);
}

// Opens a plain (unencrypted-transport) session with the Secret
// Service and returns its object path. "plain" is an officially
// supported algorithm in the spec for use over the already-trusted
// local D-Bus transport, so no key exchange/encryption is negotiated.
QDBusObjectPath openPlainSession()
{
    QDBusMessage msg = QDBusMessage::createMethodCall(
        SERVICE, "/org/freedesktop/secrets", "org.freedesktop.Secret.Service", "OpenSession");
    msg << QString("plain") << QVariant::fromValue(QDBusVariant(QString()));
    const QDBusMessage reply = QDBusConnection::sessionBus().call(msg);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() < 2)
        return QDBusObjectPath();
    return reply.arguments().at(1).value<QDBusObjectPath>();
}

} // namespace

// Returns true if org.freedesktop.secrets is reachable on the session bus.
bool Keyring::available()
{
    registerTypes();
    return QDBusConnection::sessionBus().interface() != nullptr &&
           QDBusConnection::sessionBus().interface()->isServiceRegistered(SERVICE);
}

// Creates/overwrites a Secret Service item tagged with our
// application id and the given account id in the default collection.
bool Keyring::save(const QString &accountId, const QString &password)
{
    const QDBusObjectPath session = openPlainSession();
    if (session.path().isEmpty())
        return false;

    QMap<QString, QString> attributes;
    attributes.insert("application", kKeyringApplicationAttribute);
    attributes.insert("accountId", accountId);

    QVariantMap properties;
    properties.insert("org.freedesktop.Secret.Item.Label", QString("Pear Photos: %1").arg(accountId));
    properties.insert("org.freedesktop.Secret.Item.Attributes", QVariant::fromValue(attributes));

    DBusSecret secret;
    secret.session = session;
    secret.value = password.toUtf8();

    QDBusMessage msg = QDBusMessage::createMethodCall(
        SERVICE, DEFAULT_COLLECTION, "org.freedesktop.Secret.Collection", "CreateItem");
    msg << properties << QVariant::fromValue(secret) << true;
    const QDBusMessage reply = QDBusConnection::sessionBus().call(msg);
    return reply.type() == QDBusMessage::ReplyMessage;
}

// Looks up the item matching our application/accountId attributes and
// reads its secret value back via Item.GetSecret().
QString Keyring::load(const QString &accountId)
{
    const QDBusObjectPath session = openPlainSession();
    if (session.path().isEmpty())
        return QString();

    QMap<QString, QString> attributes;
    attributes.insert("application", kKeyringApplicationAttribute);
    attributes.insert("accountId", accountId);

    QDBusMessage searchMsg = QDBusMessage::createMethodCall(
        SERVICE, "/org/freedesktop/secrets", "org.freedesktop.Secret.Service", "SearchItems");
    searchMsg << QVariant::fromValue(attributes);
    const QDBusMessage searchReply = QDBusConnection::sessionBus().call(searchMsg);
    if (searchReply.type() != QDBusMessage::ReplyMessage || searchReply.arguments().isEmpty())
        return QString();

    const QDBusArgument unlockedArg = searchReply.arguments().at(0).value<QDBusArgument>();
    QList<QDBusObjectPath> unlocked;
    unlockedArg.beginArray();
    while (!unlockedArg.atEnd()) {
        QDBusObjectPath path;
        unlockedArg >> path;
        unlocked.append(path);
    }
    unlockedArg.endArray();
    if (unlocked.isEmpty())
        return QString();

    QDBusMessage getMsg = QDBusMessage::createMethodCall(
        SERVICE, unlocked.first().path(), "org.freedesktop.Secret.Item", "GetSecret");
    getMsg << QVariant::fromValue(session);
    const QDBusMessage getReply = QDBusConnection::sessionBus().call(getMsg);
    if (getReply.type() != QDBusMessage::ReplyMessage || getReply.arguments().isEmpty())
        return QString();

    const DBusSecret secret = qdbus_cast<DBusSecret>(getReply.arguments().at(0));
    return QString::fromUtf8(secret.value);
}

// Deletes the Secret Service item matching our application/accountId attributes, if any.
void Keyring::remove(const QString &accountId)
{
    QMap<QString, QString> attributes;
    attributes.insert("application", kKeyringApplicationAttribute);
    attributes.insert("accountId", accountId);

    QDBusMessage searchMsg = QDBusMessage::createMethodCall(
        SERVICE, "/org/freedesktop/secrets", "org.freedesktop.Secret.Service", "SearchItems");
    searchMsg << QVariant::fromValue(attributes);
    const QDBusMessage searchReply = QDBusConnection::sessionBus().call(searchMsg);
    if (searchReply.type() != QDBusMessage::ReplyMessage || searchReply.arguments().isEmpty())
        return;

    const QDBusArgument unlockedArg = searchReply.arguments().at(0).value<QDBusArgument>();
    unlockedArg.beginArray();
    while (!unlockedArg.atEnd()) {
        QDBusObjectPath path;
        unlockedArg >> path;
        QDBusMessage deleteMsg = QDBusMessage::createMethodCall(
            SERVICE, path.path(), "org.freedesktop.Secret.Item", "Delete");
        QDBusConnection::sessionBus().call(deleteMsg);
    }
    unlockedArg.endArray();
}

