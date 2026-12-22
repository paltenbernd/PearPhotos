#ifndef TRANSFERPLAN_H
#define TRANSFERPLAN_H

#include <QDateTime>
#include <QSet>
#include <QString>

// The rules for where and under which name a photo or video ends up in
// Nextcloud. Pure functions, so they are easy to test.
namespace TransferPlan {

// How a file is converted on its way to Nextcloud.
enum class Conversion { None, HeicToJpeg, VideoToMp4 };

// The conversion for a file (by name and, for iCloud, its type identifier).
// Videos are only converted if they are not yet MP4 with H.264 (checked later).
Conversion conversionFor(const QString &fileName, const QString &typeHint = QString());

// The file name after the conversion ("IMG_1.HEIC" -> "IMG_1.JPG", "clip.mov" -> "clip.mp4").
QString convertedName(const QString &fileName, Conversion conversion);

// The folder for a creation date: root/YYYY/MM (in the local time zone, as the Nextcloud app does).
QString datedFolder(const QString &root, const QDateTime &created);

// The name of the favorites folder directly inside a Nextcloud photo folder ("Favorites").
// Nextcloud favorites are kept as files in this folder, so that every gallery app
// (e.g. Fossify Gallery on the phone) sees the same favorites as an album.
QString favoritesFolderName();

// root/Favorites.
QString favoritesFolder(const QString &root);

// Whether path lies in the favorites folder of root (or in a sub-folder of it; name case-insensitive).
bool isInFavoritesFolder(const QString &path, const QString &root);

// The name of the folder for media from iCloud directly inside a Nextcloud photo folder ("Apple"),
// so they stay apart from the folders the phone sorts its own photos into.
QString appleFolderName();

// Where an item goes in root: root/Favorites for favorites, root/Apple/YYYY/MM for media from
// iCloud, otherwise root/YYYY/MM.
QString targetFolder(const QString &root, const QDateTime &created, bool favorite, bool fromApple);

// The folder a file belongs in after its date changed: for a file in root/YYYY/MM or
// root/Apple/YYYY/MM the same structure with the new year and month. Empty if the file lies
// elsewhere (Favorites, the phone's folders, own folders) or already in the right folder.
QString redatedFolder(const QString &root, const QString &key, const QDateTime &when);

// name, or "name (1).ext", "name (2).ext", ... if taken (case-insensitive) contains it.
QString uniqueName(const QString &name, const QSet<QString> &takenLowerCase);

// folder + "/" + name.
QString joinPath(const QString &folder, const QString &name);

// A file name that is safe on every file system (no '/', no control characters).
QString safeFileName(const QString &name);

} // namespace TransferPlan

#endif // TRANSFERPLAN_H
