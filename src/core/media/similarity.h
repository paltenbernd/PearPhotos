// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Peter Altenbernd <peter.altenbernd@h-da.de>
#pragma once

#include "model/mediaitem.h"
#include <QImage>
#include <QList>
#include <array>

// A fingerprint of a picture that does not depend on its resolution, file
// format or compression: a perceptual hash (DCT of a 32x32 grey picture)
// and a 16x16 grey thumbnail for a correlation check.
struct ImageFingerprint
{
    bool valid = false;
    quint64 hash = 0;               // perceptual hash (64 bits)
    std::array<float, 256> grey {}; // 16x16 grey values, mean 0
    float spread = 0;               // standard deviation of grey (0 = a plain picture)
    double aspect = 0;              // width / height
    int width = 0;                  // size of the picture the fingerprint was made of
    int height = 0;
};

// A fingerprint of a video: its length and pictures at 20 %, 50 % and 80 % of it.
struct VideoFingerprint
{
    double duration = 0;
    QList<ImageFingerprint> frames;
};

// The exact comparison of media the user chose ("Compare Selected"): the same
// photo is recognized also in another resolution, format or compression
// (e.g. the HEIC original and a smaller JPEG copy); the same video also with
// another resolution or encoding.
namespace Similarity {

// The picture positions of a video fingerprint (fractions of its length).
constexpr double kFramePositions[] = {0.2, 0.5, 0.8};

// The work allowed for one comparison in points (see cost()).
constexpr int kMaxPoints = 100;

// What comparing an item costs: a photo 1 point; a video 8 points plus 1 per
// 100 MB (it has to be loaded completely and decoded three times).
int cost(const MediaItem &item);

// The points of several items.
int cost(const QList<MediaItem> &items);

// The fingerprint of a picture.
ImageFingerprint fingerprint(const QImage &image);

// Hamming distance of two perceptual hashes (0 = equal, 64 = opposite).
int distance(quint64 a, quint64 b);

// The correlation of the grey thumbnails (1 = same, 0 = unrelated).
double correlation(const ImageFingerprint &a, const ImageFingerprint &b);

// Whether two pictures show the same (allowing other resolution and compression).
bool sameImage(const ImageFingerprint &a, const ImageFingerprint &b);

// Whether two pictures might show the same: a loose check of fingerprints made of previews,
// before the exact check with the originals. True when a fingerprint is missing (nothing is
// known) and for pictures turned by 90 degrees (one preview may ignore the orientation).
bool mightBeSame(const ImageFingerprint &a, const ImageFingerprint &b);

// Whether two videos are the same (length and the three pictures).
bool sameVideo(const VideoFingerprint &a, const VideoFingerprint &b);

// A fingerprint as bytes (to keep it in the index) and back.
QByteArray toBytes(const ImageFingerprint &fingerprint);
ImageFingerprint fromBytes(const QByteArray &bytes);

// A video fingerprint as bytes and back (an empty or damaged one comes back without frames).
QByteArray toBytes(const VideoFingerprint &fingerprint);
VideoFingerprint videoFromBytes(const QByteArray &bytes);

} // namespace Similarity
