#include "account.h"
#include <QUuid>

// The folder name shown in the sidebar.
QString PhotoFolder::displayName() const
{
    const QString path = Account::normalizePath(remotePath);
    if (path == QLatin1String("/"))
        return path;
    return path.section(QLatin1Char('/'), -1);
}

// Creates a fresh random id for a new account.
QString Account::generateId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

// Whether this is an iCloud account.
bool Account::isICloud() const
{
    return type == Type::ICloud;
}

// Whether this is a local folder.
bool Account::isLocal() const
{
    return type == Type::LocalFolder;
}

// Whether this is a Nextcloud reached over the network.
bool Account::isOnlineNextcloud() const
{
    return type == Type::Nextcloud;
}

// The local folder of a LocalFolder account.
QString Account::localRoot() const
{
    return isLocal() && !folders.isEmpty() ? normalizePath(folders.first().remotePath) : QString();
}

// The kind of account as text.
QString Account::typeToString(Type type)
{
    switch (type) {
    case Type::ICloud: return QStringLiteral("icloud");
    case Type::LocalFolder: return QStringLiteral("local");
    case Type::Nextcloud: break;
    }
    return QStringLiteral("nextcloud");
}

// The kind of account from its text form.
Account::Type Account::typeFromString(const QString &text)
{
    if (text == QLatin1String("icloud"))
        return Type::ICloud;
    if (text == QLatin1String("local"))
        return Type::LocalFolder;
    return Type::Nextcloud;
}

// Normalises a remote folder path.
QString Account::normalizePath(const QString &path)
{
    QString result = path.trimmed();
    result.replace(QLatin1Char('\\'), QLatin1Char('/'));
    while (result.contains(QLatin1String("//")))
        result.replace(QLatin1String("//"), QLatin1String("/"));
    if (!result.startsWith(QLatin1Char('/')))
        result.prepend(QLatin1Char('/'));
    while (result.size() > 1 && result.endsWith(QLatin1Char('/')))
        result.chop(1);
    return result;
}

// Whether remotePath lies inside folder (or is folder itself).
bool Account::isInside(const QString &remotePath, const QString &folder)
{
    const QString path = normalizePath(remotePath);
    const QString root = normalizePath(folder);
    if (root == QLatin1String("/"))
        return true;
    return path == root || path.startsWith(root + QLatin1Char('/'));
}

// The configured folder that contains remotePath (the deepest one).
PhotoFolder Account::folderFor(const QString &remotePath) const
{
    PhotoFolder best;
    for (const PhotoFolder &folder : folders) {
        if (isInside(remotePath, folder.remotePath)
            && (best.remotePath.isEmpty() || folder.remotePath.size() > best.remotePath.size()))
            best = folder;
    }
    return best;
}
