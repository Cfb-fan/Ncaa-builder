"""Build runtime overlays from a PS3 NCAA 14 qkl_patch.ast mod (UI parts only).

    python mods/build_mod.py <disc.iso> <qkl_patch.ast> <out_dir>

The PS3 patch archive overrides assets of the disc archives by key. This takes the overriding entries that are UI
packages (EA Apt movies and fonts), converts their PS3/PC textures (p3R / DDS) to Xbox 360 XPR2, and writes one
<archive>.ovl per disc archive it touches. The runtime (fs.cpp, NCAA_MODS) serves the overlay: a replacement table of
contents plus the new packages appended after the archive's original end. Nothing is copied from the disc into the
overlay except that archive's own table of contents.
"""
import os
import struct
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import xpr2  # noqa: E402

# where the folders with pictures (*_src) are: beside the scripts, or where NCAA Builder wants them
ART = os.environ.get('NCAA_ART') or os.path.dirname(os.path.abspath(__file__))
ARCHIVES = ('qkl_interface.ast', 'qkl_fe2ig.ast', 'qkl_boot.ast', 'qkl_misc.ast', 'qkl_stream.ast', 'qkl_cache.ast')


# ------------------------------------------------------------------ BGFA archives

class Archive:
    def __init__(self, buf):
        h = buf[:64]
        if h[:4] != b'BGFA':
            raise ValueError('not a BGFA archive')
        self.hdr = bytearray(h)
        self.n = struct.unpack_from('<I', h, 12)[0]
        self.toc_off = struct.unpack_from('<I', h, 16)[0]
        self.tsz = struct.unpack_from('<I', h, 24)[0]
        d = h[32:48]
        self.tb, self.kb, self.ob, self.zb, self.sb, self.sh, self.nl = d[1], d[2], d[3], d[4], d[5], d[6], d[12]
        es = self.es
        t = buf[self.toc_off:self.toc_off + self.tsz]
        pre = self.tsz - self.n * es
        if pre < 0:
            raise ValueError('table of contents does not fit')
        self.pre = t[:pre]
        self.ents = []
        for k in range(self.n):
            e = t[pre + k * es:pre + (k + 1) * es]
            p = 1
            ty = e[p] if self.tb else 0
            p += self.tb
            key = e[p:p + self.kb]; p += self.kb
            off = int.from_bytes(e[p:p + self.ob], 'little') << self.sh; p += self.ob
            z = int.from_bytes(e[p:p + self.zb], 'little'); p += self.zb
            s = int.from_bytes(e[p:p + self.sb], 'little'); p += self.sb
            name = e[p:p + self.nl]
            self.ents.append(dict(flag=e[0], type=ty, key=bytes(key), off=off, z=z, s=s, name=bytes(name)))

    @property
    def es(self):
        return 1 + self.tb + self.kb + self.ob + self.zb + self.sb + self.nl

    def toc_bytes(self):
        out = bytearray(self.pre)
        for e in self.ents:
            out.append(e['flag'])
            if self.tb:
                out.append(e['type'])
            out += e['key']
            for v, w in ((e['off'] >> self.sh, self.ob), (e['z'], self.zb), (e['s'], self.sb)):
                if v >= 1 << (8 * w):
                    raise ValueError(f'value {v} does not fit in {w} bytes')
                out += v.to_bytes(w, 'little')
            out += e['name']
        return bytes(out)


def entry_payload(buf, e):
    """(raw stored bytes, decoded bytes, compressed?)"""
    raw = buf[e['off']:e['off'] + e['z']]
    if e['s'] and e['s'] != e['z']:
        return raw, zlib.decompress(raw), True
    return raw, raw, False


def width(v):
    n = 1
    while v >= 1 << (8 * n):
        n += 1
    return n


# Byte patches for Apt (EA UI ActionScript) movies, applied to the mod's UI code.
# The ESPN scorebug sets its corner logos with SetByObject({_nLib: teamlogos, _nItem: teamInfo.teamLogoId + 340}):
#   af e1 (GetNamedMember teamLogoId)  b6 01 54 (PushShort 340)  47 (Add2)
# The PS3 title update's team-logo library has a second logo set from index 340; the 360 disc library doesn't, so the
# lookup failed and the movie's EA SPORTS default stayed. Push 0 instead: the 360's own logos.
APT_PATCHES = [
    (bytes.fromhex('afe1b6015447'), bytes.fromhex('afe1b6000047'), 'scorebug team logo index +340 -> +0'),
]


def patch_apt(data, stats):
    for old, new, what in APT_PATCHES:
        n = data.count(old)
        if n:
            data = data.replace(old, new)
            stats[what] = stats.get(what, 0) + n
    return data


def convert(data, stats):
    """Convert one asset: textures to XPR2, packages rebuilt recursively, anything else unchanged."""
    if data[:4] == b'Apt ':
        return patch_apt(data, stats)
    if data[:4] in (b'DDS ', b'p3R\x02'):
        if xpr2.convertible(data):
            stats['textures'] += 1
            return xpr2.to_xpr2(data)
        stats['skipped textures'] += 1
        return data
    if data[:4] == b'BGFA':
        return rebuild_package(data, stats)
    return data


def rebuild_package(buf, stats):
    a = Archive(buf)
    blobs = []
    for e in a.ents:
        raw, dec, comp = entry_payload(buf, e)
        new = convert(dec, stats)
        if new is dec:
            blobs.append((raw, e['s']))
        elif comp:
            blobs.append((zlib.compress(new, 9), len(new)))
        else:
            blobs.append((new, e['s'] and len(new)))
    align = 1 << a.sh
    # field widths: keep the original ones unless a value no longer fits
    est_end = 64 + a.tsz + 64 + sum(len(b) + align for b, _ in blobs)
    a.ob = max(a.ob, width(est_end >> a.sh))
    a.zb = max(a.zb, width(max([len(b) for b, _ in blobs] + [1])))
    if a.sb:
        a.sb = max(a.sb, width(max([s for _, s in blobs] + [1])))
    tsz = len(a.pre) + a.n * a.es
    pos = a.toc_off + tsz
    out_data = bytearray()
    for e, (b, s) in zip(a.ents, blobs):
        pos = (pos + align - 1) & ~(align - 1)
        pad = pos - (a.toc_off + tsz + len(out_data))
        out_data += b'\0' * pad
        e['off'], e['z'], e['s'] = (pos if b else 0), len(b), (s if a.sb else 0)
        out_data += b
        pos += len(b)
    hdr = bytearray(a.hdr)
    struct.pack_into('<I', hdr, 24, tsz)
    hdr[35], hdr[36], hdr[37] = a.ob, a.zb, a.sb
    head = bytes(hdr) + b'\0' * (a.toc_off - 64)
    return head + a.toc_bytes() + bytes(out_data)


def is_ui_package(data):
    """True for packages holding Apt movies or TrueType fonts."""
    if data[:4] != b'BGFA':
        return False
    a = Archive(data)
    for e in a.ents:
        _, dec, _ = entry_payload(data, e)
        if dec[:4] in (b'Apt1', b'Apt ', b'\x00\x01\x00\x00') or (dec[:4] == b'BGFA' and is_ui_package(dec)):
            return True
    return False


# ------------------------------------------------------------------ disc (XDVDFS)

def disc_files(iso):
    def rd(o, n):
        iso.seek(o)
        return iso.read(n)
    for base in (0, 0xFD90000, 0x2080000, 0x18300000):
        if rd(base + 32 * 2048, 20) == b'MICROSOFT*XBOX*MEDIA':
            break
    else:
        raise ValueError('not an Xbox 360 disc image')
    rs, rsz = struct.unpack('<II', rd(base + 32 * 2048 + 20, 8))
    d = rd(base + rs * 2048, rsz)
    out, stack, seen = {}, [0], set()
    while stack:
        o = stack.pop()
        if o + 14 > rsz or o in seen:
            continue
        seen.add(o)
        left, right = struct.unpack('<HH', d[o:o + 4])
        if left == 0xFFFF and right == 0xFFFF:
            continue
        start, length = struct.unpack('<II', d[o + 4:o + 12])
        name = d[o + 14:o + 14 + d[o + 13]].decode('latin1')
        if left:
            stack.append(left * 4)
        if right:
            stack.append(right * 4)
        out[name.lower()] = (base + start * 2048, length)
    return out


def build(iso_path, mod_path, out_dir):
    """Writes the overlays; the number of packages in them."""
    iso = open(iso_path, 'rb')
    files = disc_files(iso)
    mod_buf = open(mod_path, 'rb').read()
    mod = Archive(mod_buf)

    disc = {}
    for name in ARCHIVES:
        off, size = files[name]
        iso.seek(off)
        head = iso.read(64)
        toc_end = struct.unpack_from('<I', head, 16)[0] + struct.unpack_from('<I', head, 24)[0]
        iso.seek(off)
        disc[name] = (Archive(iso.read(toc_end)), size, toc_end)

    stats = {'textures': 0, 'skipped textures': 0, 'packages': 0}
    converted = {}
    for e in mod.ents:
        targets = [n for n in ARCHIVES if n != 'qkl_cache.ast' and any(x['key'] == e['key'] for x in disc[n][0].ents)]
        if not targets:
            continue
        _, data, _ = entry_payload(mod_buf, e)
        # UI packages anywhere, plus texture-only packages of the UI archive (the scorebug's art sheet)
        if not (is_ui_package(data) or ('qkl_interface.ast' in targets and data[:4] == b'BGFA')):
            continue
        converted[e['key']] = (rebuild_package(data, stats), targets)
        stats['packages'] += 1
    print(f"{stats['packages']} UI packages, {stats['textures']} textures converted, {stats['skipped textures']} left as is")
    for what, n in stats.items():
        if what not in ('packages', 'textures', 'skipped textures'):
            print(f'  patched {n}x: {what}')

    os.makedirs(out_dir, exist_ok=True)
    for name in ARCHIVES:
        arch, size, toc_end = disc[name]
        keys = [k for k, (_, t) in converted.items() if name in t]
        if not keys:
            continue
        align = max(1 << arch.sh, 16)
        tail = bytearray()
        base = (size + align - 1) & ~(align - 1)
        sample16 = next((x for x in arch.ents if x['flag'] == 0x10), None)
        for x in arch.ents:
            if x['key'] not in converted:
                continue
            blob = converted[x['key']][0]
            pos = base + len(tail)
            tail += blob + b'\0' * ((-len(blob)) % align)
            x['flag'], x['off'], x['z'] = 0x10, pos, len(blob)
            x['s'] = 0 if (not arch.sb or (sample16 and sample16['s'] == 0)) else len(blob)
        toc = arch.toc_bytes()
        head = bytes(arch.hdr) + b'\0' * (arch.toc_off - 64) + toc
        if len(head) != toc_end:
            raise ValueError(f'{name}: table of contents changed size')
        tail = b'\0' * (base - size) + bytes(tail)
        with open(os.path.join(out_dir, name + '.ovl'), 'wb') as f:
            f.write(b'NCAAOVL1' + struct.pack('<QQQ', size, len(head), len(tail)))
            f.write(head)
            f.write(tail)
        print(f'{name}: {len(keys)} packages overridden, {len(tail) / 1e6:.1f} MB appended')
    return stats['packages']


if __name__ == '__main__':
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    build(*sys.argv[1:])
