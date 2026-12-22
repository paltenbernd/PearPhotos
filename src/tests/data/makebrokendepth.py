# Builds brokendepth.heic from sample.heic: adds a depth map (item 3, the same picture data
# as item 1, with an auxC "depth" property) whose "auxl" reference points to item 4 of the
# type "tmap" (HDR gain map, unknown to libheif 1.17) -- like iPhone portrait photos.
import struct, sys
src, dst, target = sys.argv[1], sys.argv[2], sys.argv[3]   # target: "tmap" or "missing"
d = open(src, 'rb').read()
def box(t, payload): return struct.pack('>I4s', 8 + len(payload), t) + payload
def full(t, v, f, payload): return box(t, struct.pack('>I', (v << 24) | f) + payload)
ftyp = d[0:28]
meta_start, meta_size = 28, 456
def sub(off, size): return d[off:off+size]
hdlr = sub(40, 33); pitm = sub(73, 14)
hvcC = sub(211, 118); ispe = sub(329, 20); clap = sub(349, 40); irot = sub(389, 9); colr = sub(398, 19); pixi = sub(417, 16)
mdat = d[484:]
def build(delta):
    # iloc v0, sizes 4/4/4
    entries = [(1, 0x1ec + delta, 0, 0xe0), (2, 0x2cc + delta, 0, 0xfc), (3, 0x1ec + delta, 0, 0xe0)]
    if target == 'tmap':  # like on the iPhone, the gain map item has data (here: some bytes of the EXIF block)
        entries.append((4, 0x2cc + delta, 0, 0x10))
    p = bytes([0x44, 0x40]) + struct.pack('>H', len(entries))
    for i, base, off, ln in entries:
        p += struct.pack('>HHIHII', i, 0, base, 1, off, ln)
    iloc = full(b'iloc', 0, 0, p)
    infes = [full(b'infe', 2, 0, struct.pack('>HH', 1, 0) + b'hvc1' + b'\0'),
             full(b'infe', 2, 0, struct.pack('>HH', 2, 0) + b'Exif' + b'\0'),
             full(b'infe', 2, 1, struct.pack('>HH', 3, 0) + b'hvc1' + b'\0')]
    if target == 'tmap':
        infes.append(full(b'infe', 2, 1, struct.pack('>HH', 4, 0) + b'tmap' + b'\0'))
    iinf = full(b'iinf', 0, 0, struct.pack('>H', len(infes)) + b''.join(infes))
    auxC = full(b'auxC', 0, 0, b'urn:mpeg:hevc:2015:auxid:2\0')
    ipco = box(b'ipco', hvcC + ispe + clap + irot + colr + pixi + auxC)
    ipma = full(b'ipma', 0, 0, struct.pack('>I', 2) + struct.pack('>HB', 1, 6) + bytes([0x81, 2, 0x83, 4, 5, 6])
                + struct.pack('>HB', 3, 3) + bytes([0x81, 2, 7]))
    iprp = box(b'iprp', ipco + ipma)
    refs = box(b'cdsc', struct.pack('>HHH', 2, 1, 1)) + box(b'auxl', struct.pack('>HHH', 3, 1, 4 if target == 'tmap' else 99))
    iref = full(b'iref', 0, 0, refs)
    return full(b'meta', 0, 0, hdlr + pitm + iloc + iinf + iprp + iref)
meta = build(0)
meta = build(len(meta) - meta_size)
open(dst, 'wb').write(ftyp + meta + mdat)
