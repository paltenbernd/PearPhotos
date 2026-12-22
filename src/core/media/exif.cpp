#include "exif.h"
#include <QTimeZone>

namespace {

const quint16 kTagMake = 0x010F;
const quint16 kTagOrientation = 0x0112;
const quint16 kTagDateTime = 0x0132;
const quint16 kTagExifIfd = 0x8769;
const quint16 kTagGpsIfd = 0x8825;
const quint16 kTagGpsLatitudeRef = 0x0001;
const quint16 kTagGpsLatitude = 0x0002;
const quint16 kTagGpsLongitudeRef = 0x0003;
const quint16 kTagGpsLongitude = 0x0004;
const quint16 kTagDateTimeOriginal = 0x9003;
const quint16 kTagOffsetTimeOriginal = 0x9011;
const quint16 kTagDateTimeDigitized = 0x9004;
const quint16 kTagOffsetTime = 0x9010;
const quint16 kTagOffsetTimeDigitized = 0x9012;

// Reads TIFF numbers in the byte order of the block.
class TiffReader
{
public:
    // Wraps the TIFF data (byte order from its header).
    explicit TiffReader(const QByteArray &data)
        : m_data(data)
        , m_bigEndian(data.startsWith("MM"))
    {
    }

    // Whether the data starts with a valid TIFF header.
    bool isValid() const
    {
        return m_data.size() >= 8 && (m_data.startsWith("MM") || m_data.startsWith("II")) && u16(2) == 42;
    }

    // A 16 bit number at offset (0 outside the data).
    quint16 u16(qint64 offset) const
    {
        if (offset < 0 || offset + 2 > m_data.size())
            return 0;
        const auto *p = reinterpret_cast<const uchar *>(m_data.constData() + offset);
        return m_bigEndian ? quint16((p[0] << 8) | p[1]) : quint16((p[1] << 8) | p[0]);
    }

    // A 32 bit number at offset (0 outside the data).
    quint32 u32(qint64 offset) const
    {
        if (offset < 0 || offset + 4 > m_data.size())
            return 0;
        const auto *p = reinterpret_cast<const uchar *>(m_data.constData() + offset);
        return m_bigEndian ? (quint32(p[0]) << 24) | (quint32(p[1]) << 16) | (quint32(p[2]) << 8) | p[3]
                           : (quint32(p[3]) << 24) | (quint32(p[2]) << 16) | (quint32(p[1]) << 8) | p[0];
    }

    // The offset of the directory entry for tag in the directory at ifd (-1 if missing).
    qint64 findEntry(qint64 ifd, quint16 tag) const
    {
        const int count = u16(ifd);
        for (int i = 0; i < count && i < 1000; ++i) {
            const qint64 entry = ifd + 2 + qint64(i) * 12;
            if (entry + 12 > m_data.size())
                return -1;
            if (u16(entry) == tag)
                return entry;
        }
        return -1;
    }

    // The text of an ASCII entry (trailing zeros removed).
    QByteArray ascii(qint64 entry) const
    {
        if (entry < 0 || u16(entry + 2) != 2)
            return QByteArray();
        const quint32 count = u32(entry + 4);
        const qint64 at = count <= 4 ? entry + 8 : qint64(u32(entry + 8));
        if (count > 4096 || at + count > m_data.size())
            return QByteArray();
        QByteArray text = m_data.mid(at, count);
        while (text.endsWith('\0'))
            text.chop(1);
        return text.trimmed();
    }

    // Where the value of an ASCII entry lies and how long it may be (-1 if it is no ASCII entry).
    qint64 asciiValue(qint64 entry, quint32 &count) const
    {
        if (entry < 0 || u16(entry + 2) != 2)
            return -1;
        count = u32(entry + 4);
        const qint64 at = count <= 4 ? entry + 8 : qint64(u32(entry + 8));
        return at + count <= m_data.size() ? at : -1;
    }

    // Degrees from an entry of three rationals (degrees, minutes, seconds); -1 if it is none.
    double degrees(qint64 entry) const
    {
        if (entry < 0 || u16(entry + 2) != 5 || u32(entry + 4) != 3)
            return -1;
        const qint64 at = u32(entry + 8);
        double value = 0;
        const double scale[3] = {1.0, 60.0, 3600.0};
        for (int i = 0; i < 3; ++i) {
            const quint32 numerator = u32(at + i * 8);
            const quint32 denominator = u32(at + i * 8 + 4);
            if (denominator == 0) {
                if (numerator != 0)
                    return -1;
                continue;
            }
            value += double(numerator) / denominator / scale[i];
        }
        return at + 24 <= m_data.size() ? value : -1;
    }

    // The offset of the first directory (IFD0).
    qint64 firstIfd() const { return u32(4); }

    // Whether the numbers are big-endian.
    bool bigEndian() const { return m_bigEndian; }

private:
    const QByteArray &m_data;
    bool m_bigEndian;
};

// A date of the form "YYYY:MM:DD HH:MM:SS" with an optional offset "+02:00", as UTC.
QDateTime parseExifDate(const QByteArray &text, const QByteArray &offset)
{
    QDateTime date = QDateTime::fromString(QString::fromLatin1(text.left(19)), QStringLiteral("yyyy:MM:dd HH:mm:ss"));
    if (!date.isValid())
        return QDateTime();
    if (offset.size() >= 6 && (offset.at(0) == '+' || offset.at(0) == '-')) {
        const int hours = offset.mid(1, 2).toInt();
        const int minutes = offset.mid(4, 2).toInt();
        const int seconds = (hours * 3600 + minutes * 60) * (offset.at(0) == '-' ? -1 : 1);
        date.setTimeZone(QTimeZone(seconds));
    } else {
        date.setTimeZone(QTimeZone::systemTimeZone());
    }
    return date.toUTC();
}

} // namespace

// The TIFF data of the EXIF block of a JPEG file.
QByteArray Exif::tiffFromJpeg(const QByteArray &jpeg)
{
    if (!jpeg.startsWith("\xFF\xD8"))
        return QByteArray();
    qint64 pos = 2;
    while (pos + 4 <= jpeg.size()) {
        if (uchar(jpeg.at(pos)) != 0xFF)
            return QByteArray();
        const uchar marker = uchar(jpeg.at(pos + 1));
        if (marker == 0xDA || marker == 0xD9) // start of scan / end: no more metadata
            return QByteArray();
        const int length = (uchar(jpeg.at(pos + 2)) << 8) | uchar(jpeg.at(pos + 3));
        if (marker == 0xE1 && jpeg.mid(pos + 4, 6) == QByteArray("Exif\0\0", 6))
            return jpeg.mid(pos + 10, length - 8);
        pos += 2 + length;
    }
    return QByteArray();
}

// The TIFF data of an EXIF metadata block of a HEIF file.
QByteArray Exif::tiffFromHeifBlock(const QByteArray &block)
{
    if (block.size() < 4)
        return QByteArray();
    const auto *p = reinterpret_cast<const uchar *>(block.constData());
    const quint32 offset = (quint32(p[0]) << 24) | (quint32(p[1]) << 16) | (quint32(p[2]) << 8) | p[3];
    QByteArray data = block.mid(4 + qint64(offset));
    if (data.startsWith(QByteArray("Exif\0\0", 6)))
        data = data.mid(6);
    return TiffReader(data).isValid() ? data : QByteArray();
}

// The date the photo was taken.
QDateTime Exif::dateTaken(const QByteArray &tiff)
{
    const TiffReader reader(tiff);
    if (!reader.isValid())
        return QDateTime();
    const qint64 ifd0 = reader.firstIfd();
    const qint64 exifPointer = reader.findEntry(ifd0, kTagExifIfd);
    if (exifPointer >= 0) {
        const qint64 exifIfd = reader.u32(exifPointer + 8);
        const QByteArray original = reader.ascii(reader.findEntry(exifIfd, kTagDateTimeOriginal));
        if (!original.isEmpty()) {
            const QDateTime date = parseExifDate(original, reader.ascii(reader.findEntry(exifIfd, kTagOffsetTimeOriginal)));
            if (date.isValid())
                return date;
        }
    }
    return parseExifDate(reader.ascii(reader.findEntry(ifd0, kTagDateTime)), QByteArray());
}

// The camera maker (e.g. "Apple"); empty if the block has none.
QString Exif::make(const QByteArray &tiff)
{
    const TiffReader reader(tiff);
    if (!reader.isValid())
        return QString();
    return QString::fromLatin1(reader.ascii(reader.findEntry(reader.firstIfd(), kTagMake))).trimmed();
}

// Where the photo was taken.
GeoPoint Exif::location(const QByteArray &tiff)
{
    GeoPoint point;
    const TiffReader reader(tiff);
    if (!reader.isValid())
        return point;
    const qint64 pointer = reader.findEntry(reader.firstIfd(), kTagGpsIfd);
    if (pointer < 0)
        return point;
    const qint64 gps = reader.u32(pointer + 8);
    const QByteArray latitudeRef = reader.ascii(reader.findEntry(gps, kTagGpsLatitudeRef));
    const QByteArray longitudeRef = reader.ascii(reader.findEntry(gps, kTagGpsLongitudeRef));
    const double latitude = reader.degrees(reader.findEntry(gps, kTagGpsLatitude));
    const double longitude = reader.degrees(reader.findEntry(gps, kTagGpsLongitude));
    if (latitude < 0 || longitude < 0 || latitude > 90 || longitude > 180)
        return point;
    if (latitude == 0 && longitude == 0) // a camera without a fix writes zeros
        return point;
    point.valid = true;
    point.latitude = latitudeRef.startsWith('S') ? -latitude : latitude;
    point.longitude = longitudeRef.startsWith('W') ? -longitude : longitude;
    return point;
}

// The orientation (1-8); 0 if the block has none.
int Exif::orientation(const QByteArray &tiff)
{
    const TiffReader reader(tiff);
    if (!reader.isValid())
        return 0;
    const qint64 entry = reader.findEntry(reader.firstIfd(), kTagOrientation);
    return entry < 0 ? 0 : reader.u16(entry + 8);
}

// Overwrites the value of an ASCII entry (text padded with zeros; false if it does not fit).
static bool writeAscii(QByteArray &tiff, quint16 tag, qint64 ifd, const QByteArray &text)
{
    quint32 count = 0;
    qint64 at = -1;
    {
        const TiffReader reader(tiff);
        at = reader.asciiValue(reader.findEntry(ifd, tag), count);
    }
    if (at < 0 || count < quint32(text.size()) + 1)
        return false;
    QByteArray value = text;
    value.append(QByteArray(int(count) - int(text.size()), '\0'));
    tiff.replace(at, count, value);
    return true;
}

// The date for EXIF: local time of this computer and its offset ("+01:00").
static void exifTexts(const QDateTime &when, QByteArray &date, QByteArray &offset)
{
    const QDateTime local = when.toLocalTime();
    date = local.toString(QStringLiteral("yyyy:MM:dd HH:mm:ss")).toLatin1();
    const int seconds = local.offsetFromUtc();
    const int minutes = qAbs(seconds) / 60;
    offset = QStringLiteral("%1%2:%3")
                 .arg(seconds < 0 ? QLatin1Char('-') : QLatin1Char('+'))
                 .arg(minutes / 60, 2, 10, QLatin1Char('0'))
                 .arg(minutes % 60, 2, 10, QLatin1Char('0'))
                 .toLatin1();
}

// Changes the dates the block has (taken, digitized, changed, with their offsets).
bool Exif::setDates(QByteArray &tiff, const QDateTime &when)
{
    qint64 ifd0 = -1;
    qint64 exifIfd = -1;
    {
        const TiffReader reader(tiff);
        if (!reader.isValid())
            return false;
        ifd0 = reader.firstIfd();
        const qint64 pointer = reader.findEntry(ifd0, kTagExifIfd);
        if (pointer >= 0)
            exifIfd = reader.u32(pointer + 8);
    }
    QByteArray date;
    QByteArray offset;
    exifTexts(when, date, offset);
    bool taken = false;
    if (exifIfd > 0) {
        taken = writeAscii(tiff, kTagDateTimeOriginal, exifIfd, date);
        writeAscii(tiff, kTagDateTimeDigitized, exifIfd, date);
        writeAscii(tiff, kTagOffsetTimeOriginal, exifIfd, offset);
        writeAscii(tiff, kTagOffsetTimeDigitized, exifIfd, offset);
        writeAscii(tiff, kTagOffsetTime, exifIfd, offset);
    }
    const bool changed = writeAscii(tiff, kTagDateTime, ifd0, date);
    return taken || changed;
}

// Appends a little-endian 16 bit number.
static void appendU16(QByteArray &out, quint16 value)
{
    out.append(char(value & 0xFF));
    out.append(char(value >> 8));
}

// Appends a little-endian 32 bit number.
static void appendU32(QByteArray &out, quint32 value)
{
    appendU16(out, quint16(value & 0xFFFF));
    appendU16(out, quint16(value >> 16));
}

// Appends a directory entry.
static void appendEntry(QByteArray &out, quint16 tag, quint16 type, quint32 count, quint32 value)
{
    appendU16(out, tag);
    appendU16(out, type);
    appendU32(out, count);
    appendU32(out, value);
}

// A small EXIF block with just the date (for pictures that have none).
QByteArray Exif::dateBlock(const QDateTime &when)
{
    QByteArray date;
    QByteArray offset;
    exifTexts(when, date, offset);
    date.append('\0');   // 20 bytes
    offset.append('\0'); // 7 bytes
    const quint32 ifd0 = 8;
    const quint32 exifIfd = ifd0 + 2 + 2 * 12 + 4;
    const quint32 data = exifIfd + 2 + 2 * 12 + 4;
    QByteArray tiff("II", 2);
    appendU16(tiff, 42);
    appendU32(tiff, ifd0);
    appendU16(tiff, 2); // IFD0: DateTime, pointer to the EXIF directory
    appendEntry(tiff, kTagDateTime, 2, quint32(date.size()), data);
    appendEntry(tiff, kTagExifIfd, 4, 1, exifIfd);
    appendU32(tiff, 0);
    appendU16(tiff, 2); // EXIF directory: DateTimeOriginal, OffsetTimeOriginal
    appendEntry(tiff, kTagDateTimeOriginal, 2, quint32(date.size()), data + quint32(date.size()));
    appendEntry(tiff, kTagOffsetTimeOriginal, 2, quint32(offset.size()), data + 2 * quint32(date.size()));
    appendU32(tiff, 0);
    tiff += date;
    tiff += date;
    tiff += offset;
    return tiff;
}

// Sets the orientation tag if present.
bool Exif::setOrientation(QByteArray &tiff, int value)
{
    qint64 entry = -1;
    bool bigEndian = false;
    {
        const TiffReader reader(tiff);
        if (!reader.isValid())
            return false;
        entry = reader.findEntry(reader.firstIfd(), kTagOrientation);
        bigEndian = reader.bigEndian();
    }
    if (entry < 0)
        return false;
    const quint16 number = quint16(value);
    tiff[entry + 8] = char(bigEndian ? (number >> 8) : (number & 0xFF));
    tiff[entry + 9] = char(bigEndian ? (number & 0xFF) : (number >> 8));
    return true;
}

// The JPEG with the given EXIF block as first segment.
QByteArray Exif::insertIntoJpeg(const QByteArray &jpeg, const QByteArray &tiff)
{
    if (!jpeg.startsWith("\xFF\xD8") || tiff.isEmpty() || tiff.size() + 8 > 0xFFFF)
        return jpeg;
    // copy all segments except an existing EXIF block
    QByteArray rest;
    qint64 pos = 2;
    while (pos + 4 <= jpeg.size()) {
        const uchar marker = uchar(jpeg.at(pos + 1));
        if (uchar(jpeg.at(pos)) != 0xFF || marker == 0xDA) {
            rest += jpeg.mid(pos);
            pos = jpeg.size();
            break;
        }
        const int length = (uchar(jpeg.at(pos + 2)) << 8) | uchar(jpeg.at(pos + 3));
        const bool isExif = marker == 0xE1 && jpeg.mid(pos + 4, 6) == QByteArray("Exif\0\0", 6);
        if (!isExif)
            rest += jpeg.mid(pos, 2 + length);
        pos += 2 + length;
    }
    if (pos < jpeg.size())
        rest += jpeg.mid(pos);
    const int length = int(tiff.size()) + 8; // length field + "Exif\0\0" + data
    QByteArray segment("\xFF\xE1", 2);
    segment += char(length >> 8);
    segment += char(length & 0xFF);
    segment += QByteArray("Exif\0\0", 6);
    segment += tiff;
    return QByteArray("\xFF\xD8", 2) + segment + rest;
}
