#ifndef ACCOUNT_H
#define ACCOUNT_H

#include <QList>
#include <QString>

// One folder whose photos and videos Pear Photos shows (with all sub-folders).
// Online Nextcloud: a path in the user's files ("/Photos"); local folder: the
// absolute path on this computer ("/home/peter/Nextcloud/Photos").
struct PhotoFolder
{
    QString remotePath; // always starting with '/'

    // The folder name shown in the sidebar ("Photos"; "/" for the root).
    QString displayName() const;
};

// One source Pear Photos shows media of. There are three kinds, kept
// strictly apart:
// - ICloud: the iCloud photo library (Apple ID; password and session encrypted
//   in the CredentialStore).
// - Nextcloud: folders of a Nextcloud reached over the network (WebDAV; the app
//   password is encrypted in the CredentialStore). No local copy is used.
// - LocalFolder: a folder on this computer that the Nextcloud desktop client
//   keeps in sync. It is just a folder in the file system: no account data.
struct Account
{
    enum class Type { Nextcloud = 0, ICloud = 1, LocalFolder = 2 };

    QString id;
    Type type = Type::Nextcloud;
    QString name;      // shown in the sidebar, e.g. "Nextcloud privat"
    QString serverUrl; // Nextcloud: base URL, e.g. https://cloud.example.org
    QString loginName; // Nextcloud login name / Apple ID (used for authentication)
    QString userId;    // Nextcloud user id (used in the WebDAV paths; often equal to loginName)
    int position = 0;  // order in the sidebar
    QList<PhotoFolder> folders; // Nextcloud: chosen folders; LocalFolder: exactly the one local folder

    // Creates a fresh random id for a new account.
    static QString generateId();

    // Whether this is an iCloud account.
    bool isICloud() const;

    // Whether this is a local folder (no account data, no network).
    bool isLocal() const;

    // Whether this is a Nextcloud reached over the network.
    bool isOnlineNextcloud() const;

    // The local folder of a LocalFolder account ("" for other kinds).
    QString localRoot() const;

    // The kind of account as text ("nextcloud" / "icloud" / "local") for the database.
    static QString typeToString(Type type);

    // The kind of account from its text form (unknown text = Nextcloud).
    static Type typeFromString(const QString &text);

    // Normalises a remote folder path: leading '/', no trailing '/', no "//".
    static QString normalizePath(const QString &path);

    // Whether remotePath lies inside folder (or is folder itself).
    static bool isInside(const QString &remotePath, const QString &folder);

    // The configured folder that contains remotePath (the deepest one); an empty folder if none does.
    PhotoFolder folderFor(const QString &remotePath) const;
};

#endif // ACCOUNT_H
