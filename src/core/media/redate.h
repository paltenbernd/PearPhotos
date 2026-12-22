// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Peter Altenbernd <peter.altenbernd@h-da.de>
#pragma once

#include <QDateTime>
#include <QString>

// Changes the date and time a photo or video was taken, inside the file, the
// way cameras write it, so that every app (Nextcloud, Fossify Gallery, ...)
// reads the new date:
// - photos (JPEG, HEIC): the EXIF dates (taken, digitized, changed and their
//   time offsets) are overwritten in place; a JPEG without EXIF block gets a
//   small one with the date. Nothing else in the file changes.
// - videos (MP4, MOV): the times of the movie, its tracks and media headers
//   and the QuickTime creation date are overwritten in place.
namespace Redate {

// Changes the date inside a photo; inFile tells whether the file had a place for it
// (false: e.g. a PNG or an EXIF block without dates; then only the file time can tell).
bool photo(const QString &path, const QDateTime &when, bool &inFile, QString &error);

// Changes the date inside an MP4/MOV video; inFile as with photo().
bool video(const QString &path, const QDateTime &when, bool &inFile, QString &error);

// The QuickTime creation dates ("2023-07-14T10:20:30+0200") and the movie, track and
// media header times in a "moov" box are set to when; false if there were none.
bool patchMovie(QByteArray &moov, const QDateTime &when);

} // namespace Redate
