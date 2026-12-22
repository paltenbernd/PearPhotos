// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Peter Altenbernd <peter.altenbernd@h-da.de>
#pragma once

#include "model/mediaitem.h"
#include <QList>
#include <QSet>

// "Search for More Duplicates (slow)": the Nextcloud media are compared
// exactly and pairwise (as with "Compare Selected"), in date order, in
// windows of 50 that move on by 10: media 1-50, then 11-60, 21-70 and so on
// up to the end. So every medium is compared with its neighbours, also when
// the dates of two copies differ a lot (e.g. the time they were copied).
//
// What was examined is remembered per medium (by its MediaItem::cacheKey()):
// a window is examined only if one of its media is not examined yet. So a
// stopped search goes on where it stopped, and a new medium (or a changed
// one) has the windows around it examined again - its 50 neighbours before
// and after - while everything else is skipped.
// What is known of a photo without loading it: from the Nextcloud server (its photo metadata,
// Nextcloud 28 or newer) or read from the first kilobytes of the file (JPEG).
struct PhotoMeta
{
    qint64 taken = 0;  // EXIF DateTimeOriginal (seconds; 0 = unknown)
    int width = 0;     // stored size of the picture (0 = unknown)
    int height = 0;
    QString camera;    // camera maker (EXIF Make; empty = unknown)
};

namespace DuplicateScan {

// Media per window.
constexpr int kWindow = 50;

// Media a window moves on.
constexpr int kStep = 10;

// The first index of every window for count media in date order: 0, 10, 20, ...;
// the last window reaches the end (none for fewer than two media).
QList<int> windowStarts(int count);

// The first index of the windows still to examine: those holding at least one medium
// that is not examined yet (examined[i]: medium i in date order).
QList<int> pendingWindows(const QList<bool> &examined);

// The index after the last medium of the window starting at start.
int windowEnd(int start, int count);

// The mark of an examined medium: its version (MediaItem::cacheKey()) and its date. A medium whose
// date changes (e.g. the server found the time taken later) moves to other neighbours and counts
// as new again.
QString examinedMark(const MediaItem &item);

// Whether a medium is examined (marks: examinedMark() of the examined media; the plain cache key
// of earlier versions of Pear Photos counts as well).
bool isExamined(const QSet<QString> &marks, const MediaItem &item);

// Whether the metadata of two photos show that they are different photos, so that neither has to
// be loaded for this pair. Only what a copy keeps counts, and only when both are known:
// - the time taken differs by more than 2 seconds, apart from whole hours (time zones are read
//   differently by the server and by Pear Photos);
// - the camera maker differs;
// - the proportions differ, also when one is turned by 90 degrees.
// A copy without EXIF data (e.g. sent by a messenger) has no time or maker: nothing is decided.
bool differentByMetadata(const PhotoMeta &a, const PhotoMeta &b);

// Whether comparing two media can find them equal, so that loading them is worthwhile:
// both photos, or both videos of about the same length (as Similarity::sameVideo() requires;
// an unknown length is no reason to skip).
bool worthComparing(const MediaItem &a, const MediaItem &b);

} // namespace DuplicateScan
