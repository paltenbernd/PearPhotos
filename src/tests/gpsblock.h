#ifndef GPSBLOCK_H
#define GPSBLOCK_H

#include <QByteArray>
#include <QDataStream>
#include <QIODevice>
#include <QtMath>

// An EXIF block (TIFF, little-endian) with nothing but GPS latitude and longitude, as a camera writes
// it: references "N"/"S" and "E"/"W", each position as degrees, minutes and seconds (rationals).
inline QByteArray gpsBlock(double latitude, double longitude)
{
    QByteArray tiff;
    QDataStream out(&tiff, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::LittleEndian);
    const quint32 gpsIfd = 8 + 2 + 12 + 4;
    const quint32 data = gpsIfd + 2 + 4 * 12 + 4;
    out.writeRawData("II", 2);
    out << quint16(42) << quint32(8);
    out << quint16(1) << quint16(0x8825) << quint16(4) << quint32(1) << gpsIfd << quint32(0); // IFD0
    out << quint16(4);
    out << quint16(1) << quint16(2) << quint32(2);
    out.writeRawData(latitude < 0 ? "S\0\0\0" : "N\0\0\0", 4);
    out << quint16(2) << quint16(5) << quint32(3) << data;
    out << quint16(3) << quint16(2) << quint32(2);
    out.writeRawData(longitude < 0 ? "W\0\0\0" : "E\0\0\0", 4);
    out << quint16(4) << quint16(5) << quint32(3) << quint32(data + 24);
    out << quint32(0);
    const double values[2] = {qAbs(latitude), qAbs(longitude)};
    for (const double value : values) {
        const double degrees = std::floor(value);
        const double minutes = std::floor((value - degrees) * 60);
        const double seconds = ((value - degrees) * 60 - minutes) * 60;
        out << quint32(degrees) << quint32(1) << quint32(minutes) << quint32(1)
            << quint32(qRound(seconds * 10000)) << quint32(10000);
    }
    return tiff;
}

#endif // GPSBLOCK_H
