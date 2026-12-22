// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Peter Altenbernd <peter.altenbernd@h-da.de>
#include "duplicatescan.h"
#include <QtGlobal>

// The first index of every window.
QList<int> DuplicateScan::windowStarts(int count)
{
    QList<int> starts;
    if (count < 2)
        return starts;
    for (int start = 0;; start += kStep) {
        starts.append(start);
        if (start + kWindow >= count)
            break;
    }
    return starts;
}

// The index after the last medium of a window.
int DuplicateScan::windowEnd(int start, int count)
{
    return qMin(start + kWindow, count);
}

// The windows still to examine.
QList<int> DuplicateScan::pendingWindows(const QList<bool> &examined)
{
    const int count = int(examined.size());
    QList<int> pending;
    const QList<int> starts = windowStarts(count);
    for (const int start : starts) {
        const int end = windowEnd(start, count);
        for (int i = start; i < end; ++i) {
            if (!examined.at(i)) {
                pending.append(start);
                break;
            }
        }
    }
    return pending;
}

// The mark of an examined medium.
QString DuplicateScan::examinedMark(const MediaItem &item)
{
    return item.cacheKey() + QLatin1Char('@')
        + QString::number(item.created.isValid() ? item.created.toMSecsSinceEpoch() : 0);
}

// Whether a medium is examined.
bool DuplicateScan::isExamined(const QSet<QString> &marks, const MediaItem &item)
{
    return marks.contains(examinedMark(item)) || marks.contains(item.cacheKey());
}

// Whether the metadata of two photos show that they are different photos.
bool DuplicateScan::differentByMetadata(const PhotoMeta &a, const PhotoMeta &b)
{
    if (a.taken > 0 && b.taken > 0) {
        const qint64 apart = qAbs(a.taken - b.taken);
        const qint64 beyondHours = apart % 3600;
        const bool wholeHours = apart <= 14 * 3600 + 2 && (beyondHours <= 2 || beyondHours >= 3598);
        if (apart > 2 && !wholeHours)
            return true;
    }
    if (!a.camera.trimmed().isEmpty() && !b.camera.trimmed().isEmpty()
        && a.camera.trimmed().compare(b.camera.trimmed(), Qt::CaseInsensitive) != 0)
        return true;
    if (a.width > 0 && a.height > 0 && b.width > 0 && b.height > 0) {
        const double ratioA = double(a.width) / a.height;
        const double ratioB = double(b.width) / b.height;
        const double tolerance = 0.03 + 1.0 / qMin(qMin(a.width, a.height), qMin(b.width, b.height));
        const bool same = qAbs(ratioA - ratioB) <= tolerance * qMax(ratioA, ratioB);
        const bool turned = qAbs(ratioA - 1.0 / ratioB) <= tolerance * qMax(ratioA, 1.0 / ratioB);
        if (!same && !turned)
            return true;
    }
    return false;
}

// Whether comparing two media can find them equal.
bool DuplicateScan::worthComparing(const MediaItem &a, const MediaItem &b)
{
    if (a.id == b.id || a.isVideo() != b.isVideo())
        return false;
    if (!a.isVideo())
        return true;
    if (a.duration <= 0 || b.duration <= 0) // not known yet: the fingerprint tells
        return true;
    return qAbs(a.duration - b.duration) <= qMax(1.0, 0.02 * qMax(a.duration, b.duration));
}
