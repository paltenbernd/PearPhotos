// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Peter Altenbernd <peter.altenbernd@h-da.de>
#include "redate.h"
#include "exif.h"
#include "mediadecoder.h"
#include <QCoreApplication>
#include <QFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QtEndian>

namespace {

// Seconds between 1904-01-01 (QuickTime) and 1970-01-01.
const quint64 kMacEpochOffset = 2082844800ULL;

// The largest movie header read into memory.
const qint64 kMaxMovieBytes = 64LL * 1024 * 1024;

// The header of a box at offset in data: size and header length; false if there is none.
bool boxAt(const QByteArray &data, qint64 offset, qint64 end, qint64 &size, int &headerLength, QByteArray &type)
{
    if (offset + 8 > end)
        return false;
    const auto *bytes = reinterpret_cast<const uchar *>(data.constData() + offset);
    size = qFromBigEndian<quint32>(bytes);
    type = data.mid(offset + 4, 4);
    headerLength = 8;
    if (size == 1) {
        if (offset + 16 > end)
            return false;
        size = qint64(qFromBigEndian<quint64>(bytes + 8));
        headerLength = 16;
    } else if (size == 0) {
        size = end - offset;
    }
    return size >= headerLength && offset + size <= end;
}

// Sets creation and modification time of a full box (mvhd, tkhd, mdhd) whose content starts at at.
bool setHeaderTimes(QByteArray &data, qint64 at, qint64 end, quint64 macTime)
{
    if (at + 4 > end)
        return false;
    auto *bytes = reinterpret_cast<uchar *>(data.data() + at);
    if (bytes[0] == 0 && at + 12 <= end) {
        qToBigEndian<quint32>(quint32(macTime), bytes + 4);
        qToBigEndian<quint32>(quint32(macTime), bytes + 8);
        return true;
    }
    if (bytes[0] == 1 && at + 20 <= end) {
        qToBigEndian<quint64>(macTime, bytes + 4);
        qToBigEndian<quint64>(macTime, bytes + 12);
        return true;
    }
    return false;
}

// Sets the header times in the boxes between begin and end (descending into trak and mdia).
bool patchBoxes(QByteArray &data, qint64 begin, qint64 end, quint64 macTime)
{
    bool changed = false;
    qint64 offset = begin;
    for (int count = 0; count < 500 && offset < end; ++count) {
        qint64 size = 0;
        int header = 0;
        QByteArray type;
        if (!boxAt(data, offset, end, size, header, type))
            break;
        if (type == "mvhd" || type == "tkhd" || type == "mdhd")
            changed = setHeaderTimes(data, offset + header, offset + size, macTime) || changed;
        else if (type == "trak" || type == "mdia")
            changed = patchBoxes(data, offset + header, offset + size, macTime) || changed;
        offset += size;
    }
    return changed;
}

// Writes data to path at once (the old file stays if writing fails).
bool writeFile(const QString &path, const QByteArray &data, QString &error)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        error = QCoreApplication::translate("Redate", "The file %1 cannot be written.").arg(path);
        return false;
    }
    return true;
}

} // namespace

// Changes the date inside a photo.
bool Redate::photo(const QString &path, const QDateTime &when, bool &inFile, QString &error)
{
    inFile = false;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = QCoreApplication::translate("Redate", "The file %1 cannot be read.").arg(path);
        return false;
    }
    QByteArray data = file.readAll();
    file.close();
    const QByteArray tiff = MediaDecoder::exifOf(path);
    if (!tiff.isEmpty()) {
        const qint64 at = data.indexOf(tiff);
        QByteArray patched = tiff;
        if (at < 0 || !Exif::setDates(patched, when))
            return true; // no date in the block (or a compressed block): only the file time
        data.replace(at, tiff.size(), patched);
        inFile = true;
        return writeFile(path, data, error);
    }
    if (data.startsWith("\xFF\xD8")) { // a JPEG without EXIF block (e.g. a screenshot): add one
        data = Exif::insertIntoJpeg(data, Exif::dateBlock(when));
        inFile = true;
        return writeFile(path, data, error);
    }
    return true;
}

// Changes the date inside an MP4/MOV video.
bool Redate::video(const QString &path, const QDateTime &when, bool &inFile, QString &error)
{
    inFile = false;
    QFile file(path);
    if (!file.open(QIODevice::ReadWrite)) {
        error = QCoreApplication::translate("Redate", "The file %1 cannot be written.").arg(path);
        return false;
    }
    const qint64 end = file.size();
    qint64 offset = 0;
    for (int count = 0; count < 200 && offset + 8 <= end; ++count) {
        file.seek(offset);
        const QByteArray head = file.read(16);
        qint64 size = 0;
        int header = 0;
        QByteArray type;
        // the header is checked against the file size, not against the 16 bytes read
        QByteArray padded = head;
        padded.resize(16);
        if (!boxAt(padded, 0, end - offset, size, header, type))
            return true; // no MP4/MOV
        for (const char c : std::as_const(type)) {
            if (c < 0x20 || c > 0x7e)
                return true;
        }
        if (type == "moov") {
            if (size > kMaxMovieBytes)
                return true;
            file.seek(offset);
            QByteArray moov = file.read(size);
            if (moov.size() != size || !patchMovie(moov, when))
                return true;
            file.seek(offset);
            if (file.write(moov) != moov.size()) {
                error = QCoreApplication::translate("Redate", "The file %1 cannot be written.").arg(path);
                return false;
            }
            inFile = true;
            return true;
        }
        offset += size;
    }
    return true;
}

// Sets the dates in a "moov" box.
bool Redate::patchMovie(QByteArray &moov, const QDateTime &when)
{
    qint64 size = 0;
    int header = 0;
    QByteArray type;
    if (!boxAt(moov, 0, moov.size(), size, header, type) || type != "moov")
        return false;
    const quint64 macTime = quint64(when.toSecsSinceEpoch()) + kMacEpochOffset;
    bool changed = patchBoxes(moov, header, size, macTime);
    // QuickTime creation date of iPhones and cameras (keys "com.apple.quicktime.creationdate")
    static const QRegularExpression isoDate(QStringLiteral("\\d{4}-\\d{2}-\\d{2}T\\d{2}:\\d{2}:\\d{2}[+-]\\d{4}"));
    const QDateTime local = when.toLocalTime();
    const int seconds = local.offsetFromUtc();
    const int minutes = qAbs(seconds) / 60;
    const QByteArray text = (local.toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss"))
                             + (seconds < 0 ? QLatin1Char('-') : QLatin1Char('+'))
                             + QStringLiteral("%1%2").arg(minutes / 60, 2, 10, QLatin1Char('0'))
                                   .arg(minutes % 60, 2, 10, QLatin1Char('0')))
                                .toLatin1();
    const QString latin = QString::fromLatin1(moov);
    QRegularExpressionMatchIterator it = isoDate.globalMatch(latin);
    while (it.hasNext()) {
        const QRegularExpressionMatch match = it.next();
        moov.replace(match.capturedStart(), text.size(), text); // same length: 24 characters
        changed = true;
    }
    return changed;
}
