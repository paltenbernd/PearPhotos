// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Peter Altenbernd <peter.altenbernd@h-da.de>
#include "duplicates.h"
#include <QHash>
#include <QRegularExpression>
#include <vector>
#include <algorithm>
#include <map>
#include <numeric>

namespace {

// The root of an element in the union-find structure (with path halving).
int findRoot(std::vector<int> &parent, int index)
{
    while (parent[index] != index) {
        parent[index] = parent[parent[index]];
        index = parent[index];
    }
    return index;
}

// Whether a name carries a " (1)" counter.
bool hasCounter(const QString &fileName)
{
    static const QRegularExpression counter(QStringLiteral("\\s\\(\\d+\\)(\\.[^.]*)?$"));
    return counter.match(fileName).hasMatch();
}

// Compares two items for sorting a group: the one to keep first.
class KeepFirst
{
public:
    // Uses the iCloud accounts.
    explicit KeepFirst(const QSet<QString> &icloudAccounts)
        : m_icloud(icloudAccounts)
    {
    }

    // Whether a comes before b.
    bool operator()(const MediaItem &a, const MediaItem &b) const { return Duplicates::better(a, b, m_icloud); }

private:
    const QSet<QString> &m_icloud;
};

// Compares two groups for sorting: the one with the older oldest item first.
class OldestGroupFirst
{
public:
    // Whether group a comes before group b.
    bool operator()(const QList<MediaItem> &a, const QList<MediaItem> &b) const { return oldest(a) < oldest(b); }

private:
    // The date of the oldest item of a group.
    static QDateTime oldest(const QList<MediaItem> &group)
    {
        QDateTime result;
        for (const MediaItem &item : group) {
            if (!result.isValid() || (item.created.isValid() && item.created < result))
                result = item.created;
        }
        return result;
    }
};

} // namespace

// The name without extension and capitals.
QString Duplicates::baseName(const QString &fileName)
{
    QString name = fileName;
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot > 0)
        name.truncate(dot);
    return name.trimmed().toLower();
}

// Whether two items show the same photo or video.
bool Duplicates::same(const MediaItem &a, const MediaItem &b)
{
    if (a.id == b.id || a.kind != b.kind || !a.created.isValid() || !b.created.isValid())
        return false;
    if (qAbs(a.created.secsTo(b.created)) > kMaxSecondsApart)
        return false;
    if (a.size > 0 && a.size == b.size)
        return true;
    const QString nameA = baseName(a.fileName);
    if (!nameA.isEmpty() && nameA == baseName(b.fileName))
        return true;
    return a.isVideo() && a.duration > 0 && b.duration > 0 && qAbs(a.duration - b.duration) < 0.5;
}

// The groups of duplicates.
QList<QList<MediaItem>> Duplicates::groups(const QList<MediaItem> &sortedItems, const QSet<QString> &icloudAccounts)
{
    const int count = int(sortedItems.size());
    std::vector<int> parent(static_cast<size_t>(count));
    std::iota(parent.begin(), parent.end(), 0);
    for (int i = 0; i < count; ++i) {
        const MediaItem &item = sortedItems.at(i);
        if (!item.created.isValid())
            continue;
        // the neighbours taken shortly before (the list is sorted by date)
        for (int j = i - 1; j >= 0; --j) {
            const MediaItem &earlier = sortedItems.at(j);
            if (!earlier.created.isValid() || earlier.created.secsTo(item.created) > kMaxSecondsApart)
                break;
            if (same(earlier, item))
                parent[static_cast<size_t>(findRoot(parent, i))] = findRoot(parent, j);
        }
    }
    std::map<int, QList<MediaItem>> byRoot; // ordered by the first member: groups in date order
    for (int i = 0; i < count; ++i)
        byRoot[findRoot(parent, i)].append(sortedItems.at(i));
    QList<QList<MediaItem>> result;
    for (auto &entry : byRoot) {
        if (entry.second.size() < 2)
            continue;
        std::stable_sort(entry.second.begin(), entry.second.end(), KeepFirst(icloudAccounts));
        result.append(entry.second);
    }
    return result;
}

// All items that have a duplicate.
QList<MediaItem> Duplicates::items(const QList<MediaItem> &sortedItems)
{
    QSet<qint64> members;
    const QList<QList<MediaItem>> found = groups(sortedItems);
    for (const QList<MediaItem> &group : found) {
        for (const MediaItem &item : group)
            members.insert(item.id);
    }
    QList<MediaItem> result;
    for (const MediaItem &item : sortedItems) {
        if (members.contains(item.id))
            result.append(item);
    }
    return result;
}

// The groups of real duplicates.
QList<QList<MediaItem>> Duplicates::verifiedGroups(const QList<MediaItem> &sortedItems,
                                                   const QSet<QString> &icloudAccounts,
                                                   const FingerprintLookup &lookup, QList<MediaItem> *missing)
{
    QList<QList<MediaItem>> result;
    QSet<qint64> reported;
    const QList<QList<MediaItem>> candidates = groups(sortedItems, icloudAccounts);
    for (const QList<MediaItem> &group : candidates) {
        const int count = int(group.size());
        // fingerprints of the photos of this group
        QList<ImageFingerprint> prints;
        QList<FingerprintLookup::State> states;
        for (const MediaItem &item : group) {
            ImageFingerprint print;
            states.append(item.isVideo() ? FingerprintLookup::State::Invalid : lookup.find(item, print));
            prints.append(print);
            if (!item.isVideo() && states.last() == FingerprintLookup::State::Missing && missing
                && !reported.contains(item.id)) {
                missing->append(item);
                reported.insert(item.id);
            }
        }
        // pairs that are really the same; union-find within the group
        std::vector<int> parent(static_cast<size_t>(count));
        std::iota(parent.begin(), parent.end(), 0);
        for (int i = 0; i < count; ++i) {
            for (int j = i + 1; j < count; ++j) {
                const MediaItem &a = group.at(i);
                const MediaItem &b = group.at(j);
                bool equal = false;
                if (a.isVideo())
                    equal = same(a, b);
                else
                    equal = Similarity::sameImage(prints.at(i), prints.at(j)) && same(a, b);
                if (equal)
                    parent[static_cast<size_t>(findRoot(parent, j))] = findRoot(parent, i);
            }
        }
        std::map<int, QList<MediaItem>> byRoot;
        for (int i = 0; i < count; ++i)
            byRoot[findRoot(parent, i)].append(group.at(i));
        for (auto &entry : byRoot) {
            if (entry.second.size() >= 2)
                result.append(entry.second); // still best first (the group was sorted)
        }
    }
    return result;
}

// All items of verifiedGroups(), in date order.
QList<MediaItem> Duplicates::verifiedItems(const QList<MediaItem> &sortedItems, const FingerprintLookup &lookup,
                                           QList<MediaItem> *missing)
{
    QSet<qint64> members;
    const QList<QList<MediaItem>> found = verifiedGroups(sortedItems, QSet<QString>(), lookup, missing);
    for (const QList<MediaItem> &group : found) {
        for (const MediaItem &item : group)
            members.insert(item.id);
    }
    QList<MediaItem> result;
    for (const MediaItem &item : sortedItems) {
        if (members.contains(item.id))
            result.append(item);
    }
    return result;
}

// Merges groups with the pairs found by the search for more duplicates.
QList<QList<MediaItem>> Duplicates::combined(const QList<QList<MediaItem>> &groups,
                                             const QList<QList<MediaItem>> &pairs, const QSet<QString> &icloudAccounts)
{
    QList<MediaItem> members;    // every item once
    QHash<qint64, int> indexOf;  // id -> position in members
    std::vector<int> parent;
    QList<QList<MediaItem>> all = groups;
    all.append(pairs);
    for (const QList<MediaItem> &group : std::as_const(all)) {
        int first = -1;
        for (const MediaItem &item : group) {
            int index = int(indexOf.value(item.id, -1));
            if (index < 0) {
                index = int(members.size());
                indexOf.insert(item.id, index);
                members.append(item);
                parent.push_back(index);
            }
            if (first < 0)
                first = index;
            else
                parent[static_cast<size_t>(findRoot(parent, index))] = findRoot(parent, first);
        }
    }
    std::map<int, QList<MediaItem>> byRoot;
    for (int i = 0; i < members.size(); ++i)
        byRoot[findRoot(parent, i)].append(members.at(i));
    QList<QList<MediaItem>> result;
    for (auto &entry : byRoot) {
        if (entry.second.size() < 2)
            continue;
        std::stable_sort(entry.second.begin(), entry.second.end(), KeepFirst(icloudAccounts));
        result.append(entry.second);
    }
    std::stable_sort(result.begin(), result.end(), OldestGroupFirst());
    return result;
}

// Whether a should be kept rather than b.
bool Duplicates::better(const MediaItem &a, const MediaItem &b, const QSet<QString> &icloudAccounts)
{
    const qint64 pixelsA = qint64(a.width) * a.height;
    const qint64 pixelsB = qint64(b.width) * b.height;
    if (pixelsA > 0 && pixelsB > 0 && pixelsA != pixelsB)
        return pixelsA > pixelsB;
    const bool icloudA = icloudAccounts.contains(a.accountId);
    const bool icloudB = icloudAccounts.contains(b.accountId);
    if (icloudA != icloudB)
        return !icloudA;
    if (a.size != b.size)
        return a.size > b.size;
    const bool counterA = hasCounter(a.fileName);
    const bool counterB = hasCounter(b.fileName);
    if (counterA != counterB)
        return !counterA;
    return a.id < b.id;
}
