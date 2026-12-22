#include "icloudsecret.h"
#include <QJsonDocument>
#include <QJsonObject>

// Reads the secret of an account from the credential store.
ICloudSecret ICloudSecret::load(const CredentialStore &store, const QString &accountId)
{
    ICloudSecret secret;
    const QJsonObject object = QJsonDocument::fromJson(store.loadPassword(accountId).toUtf8()).object();
    secret.password = object.value(QStringLiteral("password")).toString();
    secret.session = ICloudSession::fromJson(object.value(QStringLiteral("session")).toObject());
    return secret;
}

// Writes the secret of an account to the credential store.
bool ICloudSecret::save(CredentialStore &store, const QString &accountId) const
{
    QJsonObject object;
    object.insert(QStringLiteral("password"), password);
    object.insert(QStringLiteral("session"), session.toJson());
    return store.savePassword(accountId, QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact)));
}
