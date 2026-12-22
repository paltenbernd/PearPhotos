#ifndef EXIF_H
#define EXIF_H

#include "geopoint.h"
#include <QByteArray>
#include <QDateTime>
#include <QString>

// Small, dependency-free helpers for the EXIF block of photos (a TIFF
// structure). Pear Photos needs only a few things: the date a photo was
// taken, the orientation, and copying the block from a HEIC into the JPEG
// made from it, so the date and camera data survive the conversion.
namespace Exif {

// The TIFF data of the EXIF block of a JPEG file (APP1 "Exif"), empty if none.
QByteArray tiffFromJpeg(const QByteArray &jpeg);

// The TIFF data of an EXIF metadata block of a HEIF file (4-byte offset first).
QByteArray tiffFromHeifBlock(const QByteArray &block);

// The date the photo was taken (DateTimeOriginal with OffsetTimeOriginal,
// else DateTime), as UTC. Without an offset the local time zone is assumed.
// Invalid if the block has no date.
QDateTime dateTaken(const QByteArray &tiff);

// The camera maker (e.g. "Apple" for an iPhone); empty if the block has none.
QString make(const QByteArray &tiff);

// Where the photo was taken (GPS latitude and longitude); invalid if the block has none.
GeoPoint location(const QByteArray &tiff);

// The orientation (1-8, 1 = upright); 0 if the block has none.
int orientation(const QByteArray &tiff);

// Sets the orientation tag if present (true if it was found and changed).
bool setOrientation(QByteArray &tiff, int value);

// Changes the dates a block has (taken, digitized, changed, and their time offsets) to when,
// written in the local time of this computer. Only dates that are there are changed (the
// block keeps its size); false if it has no date at all.
bool setDates(QByteArray &tiff, const QDateTime &when);

// A small EXIF block with just the date taken (for pictures that have no EXIF block).
QByteArray dateBlock(const QDateTime &when);

// The JPEG with the given EXIF block as first segment (an existing EXIF block is replaced).
// Returns the JPEG unchanged if the block is empty or too large for one segment.
QByteArray insertIntoJpeg(const QByteArray &jpeg, const QByteArray &tiff);

} // namespace Exif

#endif // EXIF_H
