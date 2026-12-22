#include "transferplan.h"
#include "model/account.h"
#include "model/mediaitem.h"
#include <QRegularExpression>

namespace {

// The base name and the extension (without dot) of a file name.
void split(const QString &name, QString &base, QString &extension)
{
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0) {
        base = name;
        extension.clear();
    } else {
        base = name.left(dot);
        extension = name.mid(dot + 1);
    }
}

// Whether a text has letters and all of them are upper case.
bool isUpperCase(const QString &text)
{
    bool letters = false;
    for (const QChar c : text) {
        if (c.isLetter()) {
            letters = true;
            if (c.isLower())
                return false;
        }
    }
    return letters;
}

} // namespace

// The conversion for a file.
TransferPlan::Conversion TransferPlan::conversionFor(const QString &fileName, const QString &typeHint)
{
    const QString lower = fileName.toLower();
    const QString type = typeHint.toLower();
    if (lower.endsWith(QLatin1String(".heic")) || lower.endsWith(QLatin1String(".heif"))
        || type == QLatin1String("public.heic") || type == QLatin1String("public.heif")
        || type == QLatin1String("image/heic") || type == QLatin1String("image/heif"))
        return Conversion::HeicToJpeg;
    if (MediaItem::isVideoFileName(fileName) || type.contains(QLatin1String("movie"))
        || type.startsWith(QLatin1String("video/")) || type == QLatin1String("public.mpeg-4"))
        return Conversion::VideoToMp4;
    return Conversion::None;
}

// The file name after the conversion.
QString TransferPlan::convertedName(const QString &fileName, Conversion conversion)
{
    if (conversion == Conversion::None)
        return fileName;
    QString base;
    QString extension;
    split(fileName, base, extension);
    const bool upper = extension.isEmpty() ? isUpperCase(base) : isUpperCase(extension);
    const QString target = conversion == Conversion::HeicToJpeg ? QStringLiteral("jpg") : QStringLiteral("mp4");
    return base + QLatin1Char('.') + (upper ? target.toUpper() : target);
}

// The folder for a creation date.
QString TransferPlan::datedFolder(const QString &root, const QDateTime &created)
{
    const QDateTime local = (created.isValid() ? created : QDateTime::currentDateTimeUtc()).toLocalTime();
    return Account::normalizePath(root + QLatin1Char('/') + local.toString(QStringLiteral("yyyy")) + QLatin1Char('/')
                                  + local.toString(QStringLiteral("MM")));
}

// The folder a file belongs in after its date changed.
QString TransferPlan::redatedFolder(const QString &root, const QString &key, const QDateTime &when)
{
    static const QRegularExpression dated(QStringLiteral("^(?:([^/]+)/)?(\\d{4})/(\\d{2})$"));
    const QString base = Account::normalizePath(root);
    const QString parent = Account::normalizePath(key.section(QLatin1Char('/'), 0, -2));
    const QString prefix = base == QLatin1String("/") ? base : base + QLatin1Char('/');
    if (!parent.startsWith(prefix))
        return QString();
    const QRegularExpressionMatch match = dated.match(parent.mid(prefix.size()));
    if (!match.hasMatch())
        return QString();
    const QString sub = match.captured(1);
    const int month = match.captured(3).toInt();
    if (month < 1 || month > 12)
        return QString();
    if (!sub.isEmpty() && sub.compare(appleFolderName(), Qt::CaseInsensitive) != 0)
        return QString(); // e.g. "Trips/2023/07": a folder of its own
    const QString target = datedFolder(sub.isEmpty() ? base : joinPath(base, sub), when);
    return target == parent ? QString() : target;
}

// The name of the favorites folder.
QString TransferPlan::favoritesFolderName()
{
    return QStringLiteral("Favorites");
}

// The name of the folder for media from iCloud.
QString TransferPlan::appleFolderName()
{
    return QStringLiteral("Apple");
}

// root/Favorites.
QString TransferPlan::favoritesFolder(const QString &root)
{
    return joinPath(root, favoritesFolderName());
}

// Whether path lies in the favorites folder of root.
bool TransferPlan::isInFavoritesFolder(const QString &path, const QString &root)
{
    const QString base = Account::normalizePath(root);
    const QString file = Account::normalizePath(path);
    const QString prefix = base == QLatin1String("/") ? base : base + QLatin1Char('/');
    if (!file.startsWith(prefix))
        return false;
    const QString relative = file.mid(prefix.size());
    if (!relative.contains(QLatin1Char('/')))
        return false; // a file directly in root, even if it were named "favorites"
    return relative.section(QLatin1Char('/'), 0, 0).compare(favoritesFolderName(), Qt::CaseInsensitive) == 0;
}

// Where an item goes in root.
QString TransferPlan::targetFolder(const QString &root, const QDateTime &created, bool favorite, bool fromApple)
{
    if (favorite)
        return favoritesFolder(root);
    return datedFolder(fromApple ? joinPath(root, appleFolderName()) : root, created);
}

// A unique variant of name.
QString TransferPlan::uniqueName(const QString &name, const QSet<QString> &takenLowerCase)
{
    if (!takenLowerCase.contains(name.toLower()))
        return name;
    QString base;
    QString extension;
    split(name, base, extension);
    for (int n = 1; n < 100000; ++n) {
        const QString candidate = base + QStringLiteral(" (%1)").arg(n)
            + (extension.isEmpty() ? QString() : QLatin1Char('.') + extension);
        if (!takenLowerCase.contains(candidate.toLower()))
            return candidate;
    }
    return name;
}

// folder + "/" + name.
QString TransferPlan::joinPath(const QString &folder, const QString &name)
{
    return Account::normalizePath(folder + QLatin1Char('/') + name);
}

// A file name that is safe on every file system.
QString TransferPlan::safeFileName(const QString &name)
{
    QString result;
    for (const QChar c : name) {
        if (c == QLatin1Char('/') || c == QLatin1Char('\\') || c.category() == QChar::Other_Control)
            result += QLatin1Char('_');
        else
            result += c;
    }
    result = result.trimmed();
    if (result.isEmpty() || result == QLatin1String(".") || result == QLatin1String(".."))
        result = QStringLiteral("photo");
    return result;
}
