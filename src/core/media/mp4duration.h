// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Peter Altenbernd <peter.altenbernd@h-da.de>
#pragma once

#include <QByteArray>
#include <QFile>
#include <QString>

// Where the bytes of a file come from: the disk or the network (range requests).
class ByteSource
{
public:
    // Allows deleting through the base class.
    virtual ~ByteSource() = default;

    // The size of the whole file in bytes.
    virtual qint64 size() const = 0;

    // Reads length bytes starting at offset (fewer at the end of the file).
    virtual bool read(qint64 offset, qint64 length, QByteArray &data) = 0;
};

// A file on the disk.
class FileByteSource : public ByteSource
{
public:
    // Reads from the file at path.
    explicit FileByteSource(const QString &path);

    // The size of the file.
    qint64 size() const override;

    // Reads a piece of the file.
    bool read(qint64 offset, qint64 length, QByteArray &data) override;

private:
    QFile m_file;
    bool m_open = false;
};

// The length of an MP4 or QuickTime (MOV) video, read from the header of the
// movie ("moov/mvhd"). Only the box headers and the movie header are read
// (a few hundred bytes), wherever the header lies in the file, so this works
// over the network as well without loading the video.
namespace Mp4Duration {

// The length in seconds; 0 if the file is no MP4/MOV or has no movie header.
double read(ByteSource &source);

// The length in seconds from the content of an "mvhd" box (without its 8-byte header).
double parseMovieHeader(const QByteArray &content);

} // namespace Mp4Duration
