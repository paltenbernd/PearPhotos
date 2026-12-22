#ifndef ICLOUDSECRET_H
#define ICLOUDSECRET_H

#include "icloudauth.h"
#include "storage/credentialstore.h"
#include <QString>

// What is kept (encrypted) for an iCloud account: the password, so the
// session can be renewed without asking, and the session itself.
struct ICloudSecret
{
    QString password;
    ICloudSession session;

    // Reads the secret of an account from the credential store.
    static ICloudSecret load(const CredentialStore &store, const QString &accountId);

    // Writes the secret of an account to the credential store.
    bool save(CredentialStore &store, const QString &accountId) const;
};

#endif // ICLOUDSECRET_H
