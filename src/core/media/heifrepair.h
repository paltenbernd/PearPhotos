#ifndef HEIFREPAIR_H
#define HEIFREPAIR_H

#include <QByteArray>
#include <QHash>
#include <QList>

// Makes HEIF files readable that libheif rejects because of a broken reference
// of an auxiliary image (depth map of portrait photos, alpha channel): the
// reference points to an item that does not exist or that libheif does not know
// as a picture (e.g. the HDR gain map "tmap" of newer iPhones). Only a copy in
// memory is changed: the reference ("auxl") gets an unknown type, so libheif
// ignores it; the depth map is then simply not attached to the photo. The file
// itself is never changed.
class HeifRepair
{
public:
    // Neutralises the broken auxiliary references (all: every one) in the data of a HEIF file;
    // returns how many were changed (0: nothing to repair, data unchanged).
    static int dropAuxiliaryReferences(QByteArray &data, bool all);

private:
    // A box of the ISO base media file format.
    struct Box
    {
        qint64 offset = 0;     // start of the box
        qint64 contentStart = 0; // after the header
        qint64 end = 0;        // after the box
        QByteArray type;
    };

    // The boxes in [begin, end).
    static QList<Box> boxes(const QByteArray &data, qint64 begin, qint64 end);
    // The first box of a type in a list (offset < 0 if none).
    static Box find(const QList<Box> &list, const char *type);
    // A big-endian number of 1, 2, 4 or 8 bytes (0 outside the data).
    static quint64 number(const QByteArray &data, qint64 offset, int bytes);
    // The item ids and types of the "iinf" box.
    static QHash<quint32, QByteArray> itemTypes(const QByteArray &data, const Box &iinf);
    // Whether libheif treats an item type as a picture.
    static bool isPictureType(const QByteArray &type);
};

#endif // HEIFREPAIR_H
