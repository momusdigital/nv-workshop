"""esp: writes the fork's generated plugin (PowerArmorFramesF4.esp) from records of the player's own FalloutNV.esm.

Each F4 suit piece becomes a new ARMO cloned from a New Vegas power armor record (slots, power armor flag, DT,
equip type, sounds), with its own form ID and EDID, the converted mesh as its biped models, no script and no model
texture hashes (MODT, which would name the old textures). The plugin's only master is FalloutNV.esm.

Record layout (FNV, form version 15), as documented by the modding community: a 24-byte record header (type, data
size, flags, form ID, version control, form version, unknown), subrecords of type + u16 size + data, zlib when flag
0x00040000 is set; groups are a 24-byte GRUP header whose size includes it.
"""
import re
import struct
import zlib

COMPRESSED = 0x00040000


def find_record(esm_bytes, rtype, form_id):
    """The record's header and decompressed data."""
    pat = re.escape(rtype.encode()) + b"(.{4})(.{4})" + re.escape(struct.pack("<I", form_id))
    for m in re.finditer(pat, esm_bytes, re.S):
        at = m.start()
        size, flags = struct.unpack_from("<II", esm_bytes, at + 4)
        data = esm_bytes[at + 24:at + 24 + size]
        if flags & COMPRESSED:
            data = zlib.decompress(data[4:])
        if b"EDID" in data[:8]:
            return esm_bytes[at:at + 24], data
    raise KeyError("%s %08X not found" % (rtype, form_id))


def records(esm_bytes, rtype):
    """(header, decompressed data) of every record of one type: walks the file's top-level groups."""
    o = 0
    (n,) = struct.unpack_from("<I", esm_bytes, 4)
    o = 24 + n  # past TES4
    while o < len(esm_bytes):
        size = struct.unpack_from("<I", esm_bytes, o + 4)[0]
        if esm_bytes[o:o + 4] == b"GRUP" and esm_bytes[o + 8:o + 12] == rtype.encode():
            r, end = o + 24, o + size
            while r < end:
                t = esm_bytes[r:r + 4]
                rs, flags = struct.unpack_from("<II", esm_bytes, r + 4)
                if t == b"GRUP":
                    r += rs
                    continue
                data = esm_bytes[r + 24:r + 24 + rs]
                if flags & COMPRESSED:
                    data = zlib.decompress(data[4:])
                yield esm_bytes[r:r + 24], data
                r += 24 + rs
            return
        o += size


def by_edid(esm_bytes, rtype, edid):
    for h, d in records(esm_bytes, rtype):
        for t, v in subrecords(d):
            if t == "EDID":
                if v.rstrip(b"\0").decode("cp1252").lower() == edid.lower():
                    return h, d
                break
    raise KeyError("%s %s not found" % (rtype, edid))


def form_id(header):
    return struct.unpack_from("<I", header, 12)[0]


def subrecords(data):
    out, o = [], 0
    while o < len(data):
        t = data[o:o + 4].decode("latin1")
        (n,) = struct.unpack_from("<H", data, o + 4)
        out.append((t, data[o + 6:o + 6 + n]))
        o += 6 + n
    return out


def pack_subs(subs):
    return b"".join(t.encode("latin1") + struct.pack("<H", len(d)) + d for t, d in subs)


def zstr(s):
    return s.encode("cp1252") + b"\0"


def armo(src_header, src_data, form_id, edid, name, model, slots=0, drop=(), set_slots=None, set_subs=None):
    """slots: biped slot bits to add (BMDT); set_slots: the biped slot bits to use instead of the source's; drop:
    subrecord types to leave out (e.g. BIPL, the addon list that carries the New Vegas suit's gauntlets)."""
    subs = []
    for t, d in subrecords(src_data):
        if t in ("MODT", "MO2T", "MO3T", "MO4T", "SCRI", "MODS", "MO2S", "MO3S", "MO4S") or t in drop:
            continue
        if t == "BMDT" and set_slots is not None:
            d = struct.pack("<I", set_slots) + d[4:]
        elif t == "BMDT" and slots:
            d = struct.pack("<I", struct.unpack_from("<I", d)[0] | slots) + d[4:]
        if t == "EDID":
            d = zstr(edid)
        elif t == "FULL":
            d = zstr(name)
        elif t in ("MODL", "MOD3"):  # male and female biped models
            d = zstr(model)
        elif set_subs and t in set_subs:
            d = set_subs[t](d) if callable(set_subs[t]) else set_subs[t]
        subs.append((t, d))
    body = pack_subs(subs)
    flags = struct.unpack_from("<I", src_header, 8)[0] & ~COMPRESSED
    head = b"ARMO" + struct.pack("<III", len(body), flags, form_id) + src_header[16:24]
    return head + body


def clone(rtype, src_header, src_data, form_id, edid, set_subs=None, drop=()):
    """Any record cloned with a new form ID and EDID: set_subs {type: bytes} replaces (or adds) subrecords; model
    texture hashes and scripts are always left out."""
    set_subs = dict(set_subs or {})
    subs = []
    for t, d in subrecords(src_data):
        if t in ("MODT", "MO2T", "MO3T", "MO4T", "SCRI", "MODS", "MO2S", "MO3S", "MO4S") or t in drop:
            continue
        if t == "EDID":
            d = zstr(edid)
        elif t in set_subs:
            d = set_subs.pop(t)
        subs.append((t, d))
    subs += list(set_subs.items())
    body = pack_subs(subs)
    flags = struct.unpack_from("<I", src_header, 8)[0] & ~COMPRESSED
    return rtype.encode() + struct.pack("<III", len(body), flags, form_id) + src_header[16:24] + body


def plugin(records, author="F4PA converter"):
    """records: list of (type, bytes) -> the whole .esp."""
    hedr = struct.pack("<fII", 1.34, len(records), 0x900)
    subs = [("HEDR", hedr), ("CNAM", zstr(author)), ("MAST", zstr("FalloutNV.esm")), ("DATA", b"\0" * 8)]
    body = pack_subs(subs)
    out = b"TES4" + struct.pack("<IIIIHH", len(body), 0, 0, 0, 15, 0) + body
    by_type = {}
    for t, r in records:
        by_type.setdefault(t, []).append(r)
    for t, rs in by_type.items():
        g = b"".join(rs)
        out += b"GRUP" + struct.pack("<I", 24 + len(g)) + t.encode() + struct.pack("<IHHHH", 0, 0, 0, 0, 0) + g
    return out
