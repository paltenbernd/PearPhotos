// SPDX-License-Identifier: GPL-3.0-or-later
#include "activitylog.h"
#include <QCoreApplication>
#include <QLocale>
#include <QMutex>
#include <QMutexLocker>
#include <QUrl>

namespace {

// How many entries are kept.
const int kMaxEntries = 400;

QMutex g_mutex;
QList<ActivityLog::Entry> g_entries;
int g_nextId = 1;

// Keeps the list short (only finished entries are dropped).
void trim()
{
    while (g_entries.size() > kMaxEntries) {
        qsizetype oldestDone = -1;
        for (qsizetype i = 0; i < g_entries.size(); ++i) {
            if (!g_entries.at(i).running) {
                oldestDone = i;
                break;
            }
        }
        if (oldestDone < 0)
            return;
        g_entries.removeAt(oldestDone);
    }
}

} // namespace

// Notes the start of something.
int ActivityLog::begin(const QString &what)
{
    QMutexLocker locker(&g_mutex);
    Entry entry;
    entry.id = g_nextId++;
    entry.started = QDateTime::currentDateTime();
    entry.what = what;
    g_entries.append(entry);
    trim();
    return entry.id;
}

// Notes the end of something.
void ActivityLog::end(int id, const QString &result)
{
    QMutexLocker locker(&g_mutex);
    for (qsizetype i = g_entries.size() - 1; i >= 0; --i) {
        Entry &entry = g_entries[i];
        if (entry.id == id) {
            entry.running = false;
            entry.result = result;
            entry.durationMs = entry.started.msecsTo(QDateTime::currentDateTime());
            break;
        }
    }
    trim();
}

// Notes a finished step.
void ActivityLog::note(const QString &what)
{
    QMutexLocker locker(&g_mutex);
    Entry entry;
    entry.id = g_nextId++;
    entry.started = QDateTime::currentDateTime();
    entry.what = what;
    entry.running = false;
    g_entries.append(entry);
    trim();
}

// The kept entries.
QList<ActivityLog::Entry> ActivityLog::entries()
{
    QMutexLocker locker(&g_mutex);
    return g_entries;
}

// Removes all entries.
void ActivityLog::clear()
{
    QMutexLocker locker(&g_mutex);
    g_entries.clear();
}

// The readable form of a request.
QString ActivityLog::describe(const QByteArray &method, const QString &urlPath)
{
    QString path = QUrl::fromPercentEncoding(urlPath.toUtf8());
    // WebDAV: only the part inside the files of the user
    const qsizetype files = path.indexOf(QLatin1String("/remote.php/dav/files/"));
    if (files >= 0) {
        const qsizetype user = path.indexOf(QLatin1Char('/'), files + 22);
        path = user >= 0 ? path.mid(user) : QStringLiteral("/");
    } else {
        const qsizetype php = path.indexOf(QLatin1String(".php/"));
        if (php >= 0)
            path = path.mid(php + 4);
    }
    return QString::fromLatin1(method) + QLatin1Char(' ') + path;
}

// The readable size of a number of bytes.
QString ActivityLog::size(qint64 bytes)
{
    return QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
}
