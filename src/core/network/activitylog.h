// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef ACTIVITYLOG_H
#define ACTIVITYLOG_H

#include <QDateTime>
#include <QList>
#include <QString>

// What Pear Photos is doing on the network: every request to a server with its result and
// duration, and the steps of the library scan. Shown when the status line is clicked, so one
// can see where it hangs. Thread-safe (the scan, the loaders and the transfers run in threads
// of their own). Only the latest entries are kept. Never contains passwords or query strings.
class ActivityLog
{
public:
    // One entry.
    struct Entry
    {
        int id = 0;
        QDateTime started;
        QString what;        // e.g. "PROPFIND /Photos/2024"
        bool running = true; // not finished yet
        QString result;      // e.g. "207 · 340 KB"
        qint64 durationMs = 0;
    };

    // Notes the start of something; returns the id for end().
    static int begin(const QString &what);

    // Notes the end of something begun with begin().
    static void end(int id, const QString &result);

    // Notes a finished step at once (e.g. "Folder /Photos: 120 files").
    static void note(const QString &what);

    // The kept entries, oldest first.
    static QList<Entry> entries();

    // Removes all entries (tests).
    static void clear();

    // The readable form of a request: method and path of the URL (without server and query).
    static QString describe(const QByteArray &method, const QString &urlPath);

    // The readable size of a number of bytes.
    static QString size(qint64 bytes);
};

#endif // ACTIVITYLOG_H
