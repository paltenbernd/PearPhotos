// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Peter Altenbernd <peter.altenbernd@h-da.de>
// The keyring of the browser (web version): the passwords are stored in the localStorage of
// the page, encrypted with AES-GCM. The key is made by the WebCrypto API of the browser as
// "not extractable" and kept in the IndexedDB: script code can use it for encrypting and
// decrypting, but cannot read it out. Like the keyring of a desktop: whoever uses this browser
// profile is signed in.
//
// The WebCrypto API only works asynchronously, the program asks synchronously (also from its
// worker threads). Therefore packaging/wasm/pearphotos-pre.js decrypts the passwords before the
// program starts into a file in the memory of the tab (never into the IndexedDB), which is
// read here; every change is written there and encrypted into the localStorage again.
#include "keyring.h"
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QMutexLocker>
#include <emscripten.h>

EM_JS_DEPS(pearphotos_keyring, "$UTF8ToString");

namespace {

// The decrypted passwords during the visit (written by pearphotos-pre.js).
const char kSecretsFile[] = "/tmp/pearphotos-secrets.json";

// Several threads may ask at the same time.
QMutex g_mutex;

// All passwords by account id.
QJsonObject readAll()
{
    QFile file(QString::fromLatin1(kSecretsFile));
    if (!file.open(QIODevice::ReadOnly))
        return QJsonObject();
    return QJsonDocument::fromJson(file.readAll()).object();
}

// Replaces all passwords: in the memory of the tab and encrypted in the localStorage.
bool writeAll(const QJsonObject &secrets)
{
    const QByteArray json = QJsonDocument(secrets).toJson(QJsonDocument::Compact);
    QFile file(QString::fromLatin1(kSecretsFile));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(json) != json.size())
        return false;
    file.close();
    // the text is copied at once; encrypting and storing happen in the background
    MAIN_THREAD_EM_ASM(
        {
            if (Module.pearphotosStoreSecrets)
                Module.pearphotosStoreSecrets(UTF8ToString($0));
        },
        json.constData());
    return true;
}

} // namespace

// The keyring of the browser can always be used.
bool Keyring::available()
{
    return true;
}

// Stores (or overwrites) the password of an account.
bool Keyring::save(const QString &accountId, const QString &password)
{
    QMutexLocker locker(&g_mutex);
    QJsonObject secrets = readAll();
    secrets.insert(accountId, password);
    return writeAll(secrets);
}

// The password of an account.
QString Keyring::load(const QString &accountId)
{
    QMutexLocker locker(&g_mutex);
    return readAll().value(accountId).toString();
}

// Removes the password of an account.
void Keyring::remove(const QString &accountId)
{
    QMutexLocker locker(&g_mutex);
    QJsonObject secrets = readAll();
    if (secrets.contains(accountId)) {
        secrets.remove(accountId);
        writeAll(secrets);
    }
}
