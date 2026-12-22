#include "heifrepair.h"

// Neutralises the broken auxiliary references.
int HeifRepair::dropAuxiliaryReferences(QByteArray &data, bool all)
{
    const Box meta = find(boxes(data, 0, data.size()), "meta");
    if (meta.offset < 0 || meta.contentStart + 4 > meta.end)
        return 0;
    const QList<Box> children = boxes(data, meta.contentStart + 4, meta.end); // meta is a full box
    const Box iinf = find(children, "iinf");
    const Box iref = find(children, "iref");
    if (iinf.offset < 0 || iref.offset < 0 || iref.contentStart + 4 > iref.end)
        return 0;
    const QHash<quint32, QByteArray> items = itemTypes(data, iinf);
    const int idBytes = number(data, iref.contentStart, 1) == 0 ? 2 : 4;
    int changed = 0;
    const QList<Box> references = boxes(data, iref.contentStart + 4, iref.end);
    for (const Box &reference : references) {
        if (reference.type != "auxl")
            continue;
        qint64 at = reference.contentStart;
        const quint32 from = quint32(number(data, at, idBytes));
        at += idBytes;
        const quint64 count = number(data, at, 2);
        at += 2;
        bool broken = all || !items.contains(from) || count != 1;
        for (quint64 i = 0; i < count && at + idBytes <= reference.end; ++i, at += idBytes) {
            const quint32 to = quint32(number(data, at, idBytes));
            if (!isPictureType(items.value(to)))
                broken = true;
        }
        if (broken) {
            data.replace(reference.offset + 4, 4, QByteArrayLiteral("xaux")); // same length: offsets stay
            ++changed;
        }
    }
    return changed;
}

// The boxes in [begin, end).
QList<HeifRepair::Box> HeifRepair::boxes(const QByteArray &data, qint64 begin, qint64 end)
{
    QList<Box> list;
    qint64 at = begin;
    end = qMin<qint64>(end, data.size());
    while (at + 8 <= end) {
        Box box;
        box.offset = at;
        quint64 size = number(data, at, 4);
        box.type = data.mid(at + 4, 4);
        box.contentStart = at + 8;
        if (size == 1) { // 64 bit size
            if (at + 16 > end)
                break;
            size = number(data, at + 8, 8);
            box.contentStart = at + 16;
        } else if (size == 0) { // up to the end
            size = quint64(end - at);
        }
        if (size < quint64(box.contentStart - at) || size > quint64(end - at))
            break;
        box.end = at + qint64(size);
        list.append(box);
        at = box.end;
    }
    return list;
}

// The first box of a type.
HeifRepair::Box HeifRepair::find(const QList<Box> &list, const char *type)
{
    for (const Box &box : list) {
        if (box.type == type)
            return box;
    }
    Box none;
    none.offset = -1;
    return none;
}

// A big-endian number.
quint64 HeifRepair::number(const QByteArray &data, qint64 offset, int bytes)
{
    if (offset < 0 || offset + bytes > data.size())
        return 0;
    quint64 value = 0;
    for (int i = 0; i < bytes; ++i)
        value = (value << 8) | quint8(data.at(offset + i));
    return value;
}

// The item ids and types of the "iinf" box.
QHash<quint32, QByteArray> HeifRepair::itemTypes(const QByteArray &data, const Box &iinf)
{
    QHash<quint32, QByteArray> items;
    const int countBytes = number(data, iinf.contentStart, 1) == 0 ? 2 : 4;
    const QList<Box> entries = boxes(data, iinf.contentStart + 4 + countBytes, iinf.end);
    for (const Box &entry : entries) {
        if (entry.type != "infe")
            continue;
        const int version = int(number(data, entry.contentStart, 1));
        if (version < 2) // old entries have no type (not used by pictures)
            continue;
        const int idBytes = version == 2 ? 2 : 4;
        const qint64 at = entry.contentStart + 4;
        const quint32 id = quint32(number(data, at, idBytes));
        const QByteArray type = data.mid(at + idBytes + 2, 4); // after item_protection_index
        if (type.size() == 4)
            items.insert(id, type);
    }
    return items;
}

// Whether libheif treats an item type as a picture.
bool HeifRepair::isPictureType(const QByteArray &type)
{
    static const QList<QByteArray> pictures = {"hvc1", "grid", "iden", "iovl", "av01", "unci",
                                               "vvc1", "jpeg", "j2k1", "avc1"};
    return pictures.contains(type);
}
