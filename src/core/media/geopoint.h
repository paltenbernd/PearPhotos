// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Peter Altenbernd <peter.altenbernd@h-da.de>
#ifndef GEOPOINT_H
#define GEOPOINT_H

// Where a photo or video was taken (from its EXIF GPS data or the location of a QuickTime video).
struct GeoPoint
{
    bool valid = false;
    double latitude = 0;  // degrees, north positive
    double longitude = 0; // degrees, east positive
};

#endif // GEOPOINT_H
