// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Peter Altenbernd <peter.altenbernd@h-da.de>
#include "similarity.h"
#include <QColorSpace>
#include <QDataStream>
#include <QIODevice>
#include <QtMath>
#include <algorithm>
#include <QtAlgorithms>
#include <vector>

namespace {

// Thresholds of sameImage(): hash distance and correlation.
const int kMaxDistance = 12;
const double kMinCorrelation = 0.90;
const double kSureCorrelation = 0.985;
const double kMaxAspectDifference = 0.03;
// the loose check of previews (mightBeSame): well below the correlation sameImage requires in
// any case (kMinCorrelation); the hash is no help here, unrelated pictures come close to 20 bits
const double kCandidateCorrelation = 0.75;

// The grey values of a picture scaled to size x size (aspect ratio ignored). The colour
// space of the picture is left out and the grey value is computed here, so that the result
// is the same with every Qt version (newer ones convert to grey in the colour space of the
// picture, e.g. Display P3 of an iPhone photo, older ones do not).
std::vector<double> greyPixels(const QImage &image, int size)
{
    QImage plain = image;
    plain.setColorSpace(QColorSpace());
    const QImage small = plain.scaled(size, size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                             .convertToFormat(QImage::Format_RGB32);
    std::vector<double> values(static_cast<size_t>(size * size));
    for (int y = 0; y < size; ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(small.constScanLine(y));
        for (int x = 0; x < size; ++x)
            values[static_cast<size_t>(y * size + x)] = 0.299 * qRed(line[x]) + 0.587 * qGreen(line[x])
                + 0.114 * qBlue(line[x]);
    }
    return values;
}

// The 8x8 lowest frequencies of the 2D DCT of a 32x32 picture.
std::array<double, 64> lowFrequencies(const std::vector<double> &pixels)
{
    const int n = 32;
    std::array<double, 64> result {};
    for (int u = 0; u < 8; ++u) {
        for (int v = 0; v < 8; ++v) {
            double sum = 0;
            for (int y = 0; y < n; ++y) {
                const double cy = qCos((2 * y + 1) * u * M_PI / (2 * n));
                for (int x = 0; x < n; ++x)
                    sum += pixels[static_cast<size_t>(y * n + x)] * cy * qCos((2 * x + 1) * v * M_PI / (2 * n));
            }
            result[static_cast<size_t>(u * 8 + v)] = sum;
        }
    }
    return result;
}

} // namespace

// What comparing an item costs.
int Similarity::cost(const MediaItem &item)
{
    if (!item.isVideo())
        return 1;
    return 8 + int(item.size / (100LL * 1024 * 1024));
}

// The points of several items.
int Similarity::cost(const QList<MediaItem> &items)
{
    int sum = 0;
    for (const MediaItem &item : items)
        sum += cost(item);
    return sum;
}

// The fingerprint of a picture.
ImageFingerprint Similarity::fingerprint(const QImage &image)
{
    ImageFingerprint result;
    if (image.isNull() || image.width() < 2 || image.height() < 2)
        return result;
    result.aspect = double(image.width()) / image.height();
    result.width = image.width();
    result.height = image.height();
    // perceptual hash: which low frequencies lie above their median (the constant part left out)
    const std::array<double, 64> frequencies = lowFrequencies(greyPixels(image, 32));
    std::array<double, 63> sorted {};
    std::copy(frequencies.begin() + 1, frequencies.end(), sorted.begin());
    std::nth_element(sorted.begin(), sorted.begin() + 31, sorted.end());
    const double median = sorted[31];
    for (int i = 1; i < 64; ++i) {
        if (frequencies[static_cast<size_t>(i)] > median)
            result.hash |= quint64(1) << i;
    }
    // grey thumbnail with mean 0
    const std::vector<double> grey = greyPixels(image, 16);
    double mean = 0;
    for (const double value : grey)
        mean += value;
    mean /= double(grey.size());
    double variance = 0;
    for (size_t i = 0; i < grey.size(); ++i) {
        result.grey[i] = float(grey[i] - mean);
        variance += (grey[i] - mean) * (grey[i] - mean);
    }
    result.spread = float(qSqrt(variance / double(grey.size())));
    result.valid = true;
    return result;
}

// Hamming distance of two hashes.
int Similarity::distance(quint64 a, quint64 b)
{
    return qPopulationCount(a ^ b);
}

// The correlation of the grey thumbnails.
double Similarity::correlation(const ImageFingerprint &a, const ImageFingerprint &b)
{
    if (a.spread < 1.0f || b.spread < 1.0f) // plain pictures: same if both are plain
        return a.spread < 1.0f && b.spread < 1.0f ? 1.0 : 0.0;
    double sum = 0;
    for (size_t i = 0; i < a.grey.size(); ++i)
        sum += double(a.grey[i]) * double(b.grey[i]);
    return sum / (double(a.grey.size()) * double(a.spread) * double(b.spread));
}

// Whether two pictures show the same.
bool Similarity::sameImage(const ImageFingerprint &a, const ImageFingerprint &b)
{
    if (!a.valid || !b.valid)
        return false;
    // other proportions: another picture (small pictures: allow for rounding to whole pixels)
    const double rounding = 0.5 / a.width + 0.5 / a.height + 0.5 / b.width + 0.5 / b.height;
    if (qAbs(a.aspect - b.aspect) > (kMaxAspectDifference + rounding) * qMax(a.aspect, b.aspect))
        return false;
    const double similar = correlation(a, b);
    // the hash is unsteady for very smooth pictures (many frequencies near the median): an
    // almost perfect correlation of the grey pictures decides alone
    if (similar >= kSureCorrelation)
        return true;
    return distance(a.hash, b.hash) <= kMaxDistance && similar >= kMinCorrelation;
}

// Whether two pictures might show the same.
bool Similarity::mightBeSame(const ImageFingerprint &a, const ImageFingerprint &b)
{
    if (!a.valid || !b.valid || a.aspect <= 0 || b.aspect <= 0)
        return true;
    const double rounding = 0.5 / a.width + 0.5 / a.height + 0.5 / b.width + 0.5 / b.height;
    const double tolerance = 2 * kMaxAspectDifference + rounding;
    if (qAbs(a.aspect - b.aspect) <= tolerance * qMax(a.aspect, b.aspect))
        return correlation(a, b) >= kCandidateCorrelation;
    const double turned = 1.0 / b.aspect; // turned by 90 degrees: left to the exact check
    return qAbs(a.aspect - turned) <= tolerance * qMax(a.aspect, turned);
}

// A fingerprint as bytes.
QByteArray Similarity::toBytes(const ImageFingerprint &fingerprint)
{
    QByteArray bytes;
    if (!fingerprint.valid)
        return bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    stream.setFloatingPointPrecision(QDataStream::SinglePrecision);
    stream << quint8(2) << fingerprint.hash << fingerprint.aspect << qint32(fingerprint.width)
           << qint32(fingerprint.height) << fingerprint.spread;
    for (const float value : fingerprint.grey)
        stream << value;
    return bytes;
}

// A fingerprint from bytes (invalid if they are none).
ImageFingerprint Similarity::fromBytes(const QByteArray &bytes)
{
    ImageFingerprint fingerprint;
    QDataStream stream(bytes);
    stream.setFloatingPointPrecision(QDataStream::SinglePrecision);
    quint8 version = 0;
    qint32 width = 0;
    qint32 height = 0;
    stream >> version;
    if (version != 2)
        return fingerprint; // made by an earlier version (other grey values): made again
    stream >> fingerprint.hash >> fingerprint.aspect >> width >> height >> fingerprint.spread;
    for (float &value : fingerprint.grey)
        stream >> value;
    fingerprint.width = width;
    fingerprint.height = height;
    fingerprint.valid = stream.status() == QDataStream::Ok && width > 0 && height > 0;
    return fingerprint;
}

// A video fingerprint as bytes: version, length, then each picture with its size.
QByteArray Similarity::toBytes(const VideoFingerprint &fingerprint)
{
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    stream << quint8(1) << fingerprint.duration << qint32(fingerprint.frames.size());
    for (const ImageFingerprint &frame : fingerprint.frames)
        stream << toBytes(frame);
    return bytes;
}

// A video fingerprint from bytes.
VideoFingerprint Similarity::videoFromBytes(const QByteArray &bytes)
{
    VideoFingerprint fingerprint;
    QDataStream stream(bytes);
    quint8 version = 0;
    qint32 count = 0;
    double duration = 0;
    stream >> version >> duration >> count;
    if (version != 1 || stream.status() != QDataStream::Ok || count < 0 || count > 16)
        return fingerprint;
    QList<ImageFingerprint> frames;
    for (int i = 0; i < count; ++i) {
        QByteArray frame;
        stream >> frame;
        frames.append(fromBytes(frame));
        if (stream.status() != QDataStream::Ok || !frames.last().valid)
            return fingerprint;
    }
    fingerprint.duration = duration;
    fingerprint.frames = frames;
    return fingerprint;
}

// Whether two videos are the same.
bool Similarity::sameVideo(const VideoFingerprint &a, const VideoFingerprint &b)
{
    if (a.duration <= 0 || b.duration <= 0)
        return false;
    if (qAbs(a.duration - b.duration) > qMax(1.0, 0.02 * qMax(a.duration, b.duration)))
        return false;
    if (a.frames.isEmpty() || a.frames.size() != b.frames.size())
        return false;
    for (int i = 0; i < a.frames.size(); ++i) {
        if (!sameImage(a.frames.at(i), b.frames.at(i)))
            return false;
    }
    return true;
}
