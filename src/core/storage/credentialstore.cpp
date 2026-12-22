#include "credentialstore.h"
#include "keyring.h"
#include <QStandardPaths>
#include <QDir>
#include <QFile>
#include <QCryptographicHash>
#include <QUuid>
#include <QMutex>
#include <QMutexLocker>
#include <memory>
#include <cstring>
#ifndef Q_OS_WASM
#include <openssl/evp.h>
#include <openssl/rand.h>
#endif
#ifdef Q_OS_MACOS
#include <unistd.h>
#include <uuid/uuid.h>
#endif

#ifndef Q_OS_WASM
namespace {

// These three names are part of the stored data (the encryption key is derived
// from them, the keyring items are found by them): never change them, or every
// saved password becomes unreadable.
const char kFallbackMachineId[] = "pearphotos-fallback";
const char kKeyDerivationSalt[] = "pearphotos-salt";

// Frees an OpenSSL cipher context on every path out of a function.
struct CipherContextDeleter {
    // Frees the object with EVP_CIPHER_CTX_free().
    void operator()(EVP_CIPHER_CTX *ctx) const { EVP_CIPHER_CTX_free(ctx); }
};
using CipherContext = std::unique_ptr<EVP_CIPHER_CTX, CipherContextDeleter>;

// Several threads (library scan, thumbnails, transfers) may renew an iCloud
// session at the same time; the fallback file is read and rewritten as a whole.
QMutex g_fileMutex;

} // namespace
#endif

// Constructs the store and probes whether a Secret Service is reachable.
CredentialStore::CredentialStore(bool allowSecretService, const QString &fileDirectory)
    : m_fileDirectory(fileDirectory)
{
    m_keyringAvailable = allowSecretService && Keyring::available();
}

// Stores (or overwrites) the password for the given account id. Tries
// the Secret Service first, falls back to the encrypted local file.
bool CredentialStore::savePassword(const QString &accountId, const QString &password)
{
    // Always write the local file as well: if the Secret Service
    // (keyring) is locked or fails now and then, an old password left
    // there must not win over the new one when loading - see loadPassword().
    const bool fileOk = saveViaEncryptedFile(accountId, password);
    const bool serviceOk = m_keyringAvailable && Keyring::save(accountId, password);
    return serviceOk || fileOk;
}

// Retrieves the previously stored password for the given account id,
// or an empty string if none is stored.
QString CredentialStore::loadPassword(const QString &accountId) const
{
    // The file is written on every save, so it is always current;
    // the Secret Service is only the fallback for passwords saved
    // by older versions that had no file copy.
    const QString viaFile = loadViaEncryptedFile(accountId);
    if (!viaFile.isEmpty())
        return viaFile;
    if (m_keyringAvailable)
        return Keyring::load(accountId);
    return QString();
}

// Removes any stored password for the given account id, from both backends.
void CredentialStore::deletePassword(const QString &accountId)
{
    if (m_keyringAvailable)
        Keyring::remove(accountId);
    deleteViaEncryptedFile(accountId);
}

#ifndef Q_OS_WASM
// Derives a 256 bit AES key from the id of this computer (Linux: /etc/machine-id;
// macOS: the hardware UUID) and the current user name, so the fallback file cannot
// be decrypted if copied elsewhere.
QByteArray CredentialStore::deriveFallbackKey() const
{
    QByteArray machineId = kFallbackMachineId;
#ifdef Q_OS_MACOS
    uuid_t hostId;
    const timespec wait{1, 0};
    if (gethostuuid(hostId, &wait) == 0)
        machineId = QByteArray(reinterpret_cast<const char *>(hostId), sizeof(uuid_t)).toHex();
#else
    QFile machineIdFile("/etc/machine-id");
    if (machineIdFile.open(QIODevice::ReadOnly))
        machineId = machineIdFile.readAll().trimmed();
#endif

    const QByteArray seed = machineId + qgetenv("USER");
    QByteArray key(32, 0);
    PKCS5_PBKDF2_HMAC(seed.constData(), seed.size(),
                       reinterpret_cast<const unsigned char *>(kKeyDerivationSalt), int(strlen(kKeyDerivationSalt)),
                       100000, EVP_sha256(), 32, reinterpret_cast<unsigned char *>(key.data()));
    return key;
}

// Path of the fallback encrypted store file, one JSON-like line per account.
QString CredentialStore::fallbackFilePath() const
{
    // Shared by the application and the notifier, so not AppConfigLocation
    // (which differs per executable).
    const QString dir = m_fileDirectory.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/pearphotos")
        : m_fileDirectory;
    QDir().mkpath(dir);
    return dir + "/credentials.enc";
}

// Encrypts and appends/updates the password for accountId in the
// fallback file using AES-256-CBC with a random IV stored alongside the ciphertext.
bool CredentialStore::saveViaEncryptedFile(const QString &accountId, const QString &password) const
{
    QMutexLocker locker(&g_fileMutex);
    QMap<QString, QString> existing;
    QFile file(fallbackFilePath());
    if (file.open(QIODevice::ReadOnly)) {
        while (!file.atEnd()) {
            const QByteArray line = file.readLine().trimmed();
            const int sep = line.indexOf(':');
            if (sep > 0)
                existing.insert(QString::fromUtf8(line.left(sep)), QString::fromUtf8(line.mid(sep + 1)));
        }
        file.close();
    }

    const QByteArray key = deriveFallbackKey();
    QByteArray iv(16, 0);
    RAND_bytes(reinterpret_cast<unsigned char *>(iv.data()), iv.size());

    QByteArray plaintext = password.toUtf8();
    QByteArray ciphertext(plaintext.size() + 32, 0);
    int outLen1 = 0, outLen2 = 0;
    CipherContext ctx(EVP_CIPHER_CTX_new());
    EVP_EncryptInit_ex(ctx.get(), EVP_aes_256_cbc(), nullptr,
                        reinterpret_cast<const unsigned char *>(key.constData()),
                        reinterpret_cast<const unsigned char *>(iv.constData()));
    EVP_EncryptUpdate(ctx.get(), reinterpret_cast<unsigned char *>(ciphertext.data()), &outLen1,
                       reinterpret_cast<const unsigned char *>(plaintext.constData()), plaintext.size());
    EVP_EncryptFinal_ex(ctx.get(), reinterpret_cast<unsigned char *>(ciphertext.data()) + outLen1, &outLen2);
    ciphertext.resize(outLen1 + outLen2);

    existing.insert(accountId, QString::fromLatin1((iv + ciphertext).toBase64()));

    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    file.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    for (auto it = existing.constBegin(); it != existing.constEnd(); ++it)
        file.write(it.key().toUtf8() + ":" + it.value().toUtf8() + "\n");
    file.close();
    return true;
}

// Reads and decrypts the password for accountId from the fallback file, if present.
QString CredentialStore::loadViaEncryptedFile(const QString &accountId) const
{
    QMutexLocker locker(&g_fileMutex);
    QFile file(fallbackFilePath());
    if (!file.open(QIODevice::ReadOnly))
        return QString();

    QString storedValue;
    while (!file.atEnd()) {
        const QByteArray line = file.readLine().trimmed();
        const int sep = line.indexOf(':');
        if (sep > 0 && QString::fromUtf8(line.left(sep)) == accountId) {
            storedValue = QString::fromUtf8(line.mid(sep + 1));
            break;
        }
    }
    file.close();
    if (storedValue.isEmpty())
        return QString();

    const QByteArray combined = QByteArray::fromBase64(storedValue.toLatin1());
    if (combined.size() < 16)
        return QString();
    const QByteArray iv = combined.left(16);
    const QByteArray ciphertext = combined.mid(16);
    const QByteArray key = deriveFallbackKey();

    QByteArray plaintext(ciphertext.size() + 32, 0);
    int outLen1 = 0, outLen2 = 0;
    CipherContext ctx(EVP_CIPHER_CTX_new());
    EVP_DecryptInit_ex(ctx.get(), EVP_aes_256_cbc(), nullptr,
                        reinterpret_cast<const unsigned char *>(key.constData()),
                        reinterpret_cast<const unsigned char *>(iv.constData()));
    EVP_DecryptUpdate(ctx.get(), reinterpret_cast<unsigned char *>(plaintext.data()), &outLen1,
                       reinterpret_cast<const unsigned char *>(ciphertext.constData()), ciphertext.size());
    const int ok = EVP_DecryptFinal_ex(ctx.get(), reinterpret_cast<unsigned char *>(plaintext.data()) + outLen1, &outLen2);
    if (ok != 1)
        return QString();
    plaintext.resize(outLen1 + outLen2);
    return QString::fromUtf8(plaintext);
}

// Removes the accountId line from the fallback file, if present.
void CredentialStore::deleteViaEncryptedFile(const QString &accountId) const
{
    QMutexLocker locker(&g_fileMutex);
    QMap<QString, QString> existing;
    QFile file(fallbackFilePath());
    if (!file.open(QIODevice::ReadOnly))
        return;
    while (!file.atEnd()) {
        const QByteArray line = file.readLine().trimmed();
        const int sep = line.indexOf(':');
        if (sep > 0)
            existing.insert(QString::fromUtf8(line.left(sep)), QString::fromUtf8(line.mid(sep + 1)));
    }
    file.close();
    existing.remove(accountId);

    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    for (auto it = existing.constBegin(); it != existing.constEnd(); ++it)
        file.write(it.key().toUtf8() + ":" + it.value().toUtf8() + "\n");
    file.close();
}

#else // Q_OS_WASM: no encrypted file in the browser, the keyring (WebCrypto, keyring_web.cpp) is used alone

// No key: the browser keeps the passwords in its keyring.
QByteArray CredentialStore::deriveFallbackKey() const
{
    return QByteArray();
}

// No file.
QString CredentialStore::fallbackFilePath() const
{
    return QString();
}

// Nothing is written: the browser keeps the passwords in its keyring.
bool CredentialStore::saveViaEncryptedFile(const QString &, const QString &) const
{
    return false;
}

// Nothing to read.
QString CredentialStore::loadViaEncryptedFile(const QString &) const
{
    return QString();
}

// Nothing to remove.
void CredentialStore::deleteViaEncryptedFile(const QString &) const
{
}

#endif
