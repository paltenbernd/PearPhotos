// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Peter Altenbernd <peter.altenbernd@h-da.de>
#pragma once

#include "media/similarity.h"
#include "model/mediaitem.h"
#include <QList>
#include <QSet>
#include <QString>

// Finds media that are there more than once, e.g. a photo in iCloud and its
// copy in Nextcloud. Two steps:
// 1. Candidates from the index: duplicates are neighbours in the time line,
//    so only items taken within two seconds of each other are compared. They
//    are candidates when they are of the same kind (photo/video) and
//    - have the same size in bytes, or
//    - have the same name apart from extension and capitals (a HEIC in iCloud
//      and its JPEG in Nextcloud; "Bild (1)" and "Bild (2)" are different), or
//    - are videos of the same length (within half a second).
// 2. Photos are only duplicates when their pictures are the same as well
//    (fingerprints of the thumbnails, see Similarity), so that photos with the
//    same name and a wrong date (e.g. the time they were copied) are not taken
//    for duplicates.
namespace Duplicates {

// Seconds two duplicates may lie apart (dates from different sources differ slightly).
constexpr qint64 kMaxSecondsApart = 2;

// The name without extension and capitals: "IMG_0001.JPG" -> "img_0001".
QString baseName(const QString &fileName);

// Whether two items are candidates for duplicates (step 1).
bool same(const MediaItem &a, const MediaItem &b);

// Where the fingerprints of photos come from (the index).
class FingerprintLookup
{
public:
    // What is known about the fingerprint of an item.
    enum class State { Missing, Invalid, Valid };

    // Allows deleting through the base class.
    virtual ~FingerprintLookup() = default;

    // The fingerprint of an item (valid only with State::Valid).
    virtual State find(const MediaItem &item, ImageFingerprint &fingerprint) const = 0;
};

// The groups of duplicates (each with at least two items, the one to keep first) among
// items sorted by date. icloudAccounts: to keep the Nextcloud copy rather than the iCloud one.
QList<QList<MediaItem>> groups(const QList<MediaItem> &sortedItems,
                               const QSet<QString> &icloudAccounts = QSet<QString>());

// All candidates that have a duplicate, in date order (step 1 only).
QList<MediaItem> items(const QList<MediaItem> &sortedItems);

// The groups of real duplicates (steps 1 and 2), the one to keep first. Photos whose fingerprint
// is not known yet are added to missing (if given): they are shown once it is known.
QList<QList<MediaItem>> verifiedGroups(const QList<MediaItem> &sortedItems, const QSet<QString> &icloudAccounts,
                                       const FingerprintLookup &lookup, QList<MediaItem> *missing = nullptr);

// All items of verifiedGroups(), in date order.
QList<MediaItem> verifiedItems(const QList<MediaItem> &sortedItems, const FingerprintLookup &lookup,
                               QList<MediaItem> *missing = nullptr);

// Merges groups (from verifiedGroups()) with the pairs found by "Search for More Duplicates"
// (see DuplicateScan): groups sharing an item become one. Each group has the one to keep first;
// the groups are in the order of their oldest item.
QList<QList<MediaItem>> combined(const QList<QList<MediaItem>> &groups, const QList<QList<MediaItem>> &pairs,
                                 const QSet<QString> &icloudAccounts);

// Whether a should be kept rather than b: more pixels, then not in iCloud (the Nextcloud
// copy), then larger, then without " (1)" in the name, then the older entry.
bool better(const MediaItem &a, const MediaItem &b, const QSet<QString> &icloudAccounts);

} // namespace Duplicates
