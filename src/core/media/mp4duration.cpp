// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Peter Altenbernd <peter.altenbernd@h-da.de>
#include "mp4duration.h"
#include <QtEndian>

namespace {

// At most this many boxes are looked at per level (protects against broken files).
const int kMaxBoxes = 200;

// A box header: its size (including the header), the header length and the type.
struct BoxHeader
{
    qint64 size = 0;
    int headerLength = 8;
    QByteArray type;
};

// Reads the box header at offset; false if there is none.
bool readHeader(ByteSource &source, qint64 offset, qint64 end, BoxHeader &header)
{
    QByteArray data;
    if (offset + 8 > end || !source.read(offset, 16, data) || data.size() < 8)
        return false;
    const uchar *bytes = reinterpret_cast<const uchar *>(data.constData());
    header.size = qFromBigEndian<quint32>(bytes);
    header.type = data.mid(4, 4);
    header.headerLength = 8;
    if (header.size == 1) { // 64-bit size follows
        if (data.size() < 16)
            return false;
        header.size = qint64(qFromBigEndian<quint64>(bytes + 8));
        header.headerLength = 16;
    } else if (header.size == 0) { // up to the end of the file
        header.size = end - offset;
    }
    for (const char c : std::as_const(header.type)) {
        if (c < 0x20 || c > 0x7e)
            return false; // no box type: not an MP4/MOV file
    }
    return header.size >= header.headerLength && offset + header.size <= end;
}

// Finds a box of the given type between begin and end; its offset and header go to found.
bool findBox(ByteSource &source, qint64 begin, qint64 end, const QByteArray &type, qint64 &foundOffset,
             BoxHeader &found)
{
    qint64 offset = begin;
    for (int count = 0; count < kMaxBoxes && offset < end; ++count) {
        BoxHeader header;
        if (!readHeader(source, offset, end, header))
            return false;
        if (header.type == type) {
            foundOffset = offset;
            found = header;
            return true;
        }
        offset += header.size;
    }
    return false;
}

} // namespace

// Reads from the file at path.
FileByteSource::FileByteSource(const QString &path)
    : m_file(path)
{
    m_open = m_file.open(QIODevice::ReadOnly);
}

// The size of the file.
qint64 FileByteSource::size() const
{
    return m_open ? m_file.size() : 0;
}

// Reads a piece of the file.
bool FileByteSource::read(qint64 offset, qint64 length, QByteArray &data)
{
    if (!m_open || !m_file.seek(offset))
        return false;
    data = m_file.read(length);
    return !data.isEmpty();
}

// The length in seconds.
double Mp4Duration::read(ByteSource &source)
{
    const qint64 end = source.size();
    qint64 moovOffset = 0;
    BoxHeader moov;
    if (!findBox(source, 0, end, QByteArrayLiteral("moov"), moovOffset, moov))
        return 0;
    qint64 mvhdOffset = 0;
    BoxHeader mvhd;
    if (!findBox(source, moovOffset + moov.headerLength, moovOffset + moov.size, QByteArrayLiteral("mvhd"),
                 mvhdOffset, mvhd))
        return 0;
    QByteArray content;
    if (!source.read(mvhdOffset + mvhd.headerLength, qMin<qint64>(mvhd.size - mvhd.headerLength, 32), content))
        return 0;
    return parseMovieHeader(content);
}

// The length in seconds from the content of an "mvhd" box.
double Mp4Duration::parseMovieHeader(const QByteArray &content)
{
    const uchar *bytes = reinterpret_cast<const uchar *>(content.constData());
    quint32 timescale = 0;
    quint64 duration = 0;
    if (content.size() >= 20 && content.at(0) == 0) { // version 0: 32-bit times
        timescale = qFromBigEndian<quint32>(bytes + 12);
        duration = qFromBigEndian<quint32>(bytes + 16);
    } else if (content.size() >= 32 && content.at(0) == 1) { // version 1: 64-bit times
        timescale = qFromBigEndian<quint32>(bytes + 20);
        duration = qFromBigEndian<quint64>(bytes + 24);
    }
    if (timescale == 0 || duration == 0 || duration == 0xffffffffULL || duration == ~0ULL)
        return 0;
    return double(duration) / timescale;
}
