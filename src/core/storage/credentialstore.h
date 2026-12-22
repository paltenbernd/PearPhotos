#ifndef CREDENTIALSTORE_H
#define CREDENTIALSTORE_H

#include <QString>

// (Taken over from Pear Photos.) Persists the secrets of the accounts (Nextcloud app
// passwords, the iCloud session) so the user is not asked again on every
// start, while keeping them encrypted at rest as required.
//
// Primary backend: the keyring of the system (keyring.h). On Linux the
// freedesktop.org Secret Service D-Bus API
// (org.freedesktop.secrets). On the target KDE Plasma system this is
// served by kwalletd's Secret-Service compatibility interface, but the
// code here only talks the generic, desktop-agnostic D-Bus protocol -
// it does not link against libkwallet or any other KDE Framework, so
// it works unchanged under GNOME (gnome-keyring) as well. On macOS it is
// the Keychain.
//
// Fallback backend: if no Secret Service is reachable (e.g. minimal
// window manager without a keyring daemon), passwords are stored in an
// AES-256-CBC encrypted file under the user's config directory, with a
// key derived via PBKDF2 from the computer id (/etc/machine-id, on macOS the
// hardware UUID) and the user name, so
// the file cannot be read by copying it to another machine or account.
class CredentialStore
{
public:
    // Constructs the store and probes whether a Secret Service is reachable.
    // allowSecretService=false: use only the encrypted file (unit tests must never touch the real keyring).
    // fileDirectory: folder of the encrypted fallback file (empty = ~/.config/pearphotos).
    explicit CredentialStore(bool allowSecretService = true, const QString &fileDirectory = QString());

    // Stores (or overwrites) the password for the given account id.
    // Returns true on success.
    bool savePassword(const QString &accountId, const QString &password);

    // Retrieves the previously stored password for the given account
    // id, or an empty string if none is stored.
    QString loadPassword(const QString &accountId) const;

    // Removes any stored password for the given account id.
    void deletePassword(const QString &accountId);

private:
    // Stores, reads and removes a password in the AES-256 encrypted fallback file.
    bool saveViaEncryptedFile(const QString &accountId, const QString &password) const;
    QString loadViaEncryptedFile(const QString &accountId) const;
    void deleteViaEncryptedFile(const QString &accountId) const;

    // Derives a 256 bit AES key from the id of this computer and the current user name.
    QByteArray deriveFallbackKey() const;

    // Path of the fallback encrypted store file.
    QString fallbackFilePath() const;

    bool m_keyringAvailable = false; // the keyring of the system (see keyring.h)
    QString m_fileDirectory;
};

#endif // CREDENTIALSTORE_H
