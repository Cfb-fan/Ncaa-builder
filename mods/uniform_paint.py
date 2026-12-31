"""Paints the uniforms of the team editor onto the game's cloth. The editor's page shows the same thing with the same rule:

    pixel = base * (1 - a) + design * cloth / LEVEL * a        a: how much the design covers

cloth: the plain white piece of the game with its marks taken off; its folds and seams are the shading. base: that cloth too, or the piece of
a uniform in the game that was drawn on. A helmet has no cloth; its alpha says paint (255) or sticker (0).
Pictures are (kind, width, height, blocks) as the game compresses them. Blocks the design leaves alone stay as they are, bit for bit, and those it
covers with one colour keep the cloth's own block with other colours: only blocks with an edge in them are compressed anew.
"""
import re
import struct
import subprocess

# plain pieces: package, end of the picture's name, what white cloth is there, marks to take off (x0, y0, x1, y1: cloth between left and right)
BLANK = dict(
    jersey=dict(package='WKENTU_JERSEY_2009_WHITE', end='JERSEYBAKED_COL', level=241, clear=[(328, 1556, 440, 1600), (484, 1542, 548, 1606), (606, 1556, 674, 1602)]),
    pants=dict(package='WKENTU_PANTSX_2011_WHITE', end='PANTSBAKED_COL', level=236, clear=[(168, 0, 298, 512), (306, 56, 394, 124), (630, 66, 708, 106), (732, 0, 850, 512)]),
    helmet=dict(package='WKENTU_HELMET_2011_WHITE', end='HELMETBAKED_COL', level=255, clear=[]),
    gloves=dict(package='AIRFOR_GLOVES_2013_BLUE', end='GLOVESBAKED_COL', level=240, clear=[(60, 48, 120, 108), (60, 176, 120, 236)]),      # right hand above, left hand below
    shoes=dict(package='GENERIC_SHOESX_WHIWHI', end='SHOE_LOW', level=255, clear=[]))
# The game has four models of shoes, each with a picture of its own. A design has all four in one: the quarters of 1024 x 1024 pixels, row by row.
SHOES = ('LOW', 'NIKE', 'MID', 'UA')
SHOE_MATERIALS = dict(LOW=('shoeLowCutGeneric_mat', 'shoeLowCutAdidas_mat'), NIKE=('shoeLowCutNike_mat',), MID=('shoeMidCutNike_mat', 'shoeMidCutAdidas_mat'), UA=('shoeLowCutUnderArmour_mat',))
CORNER = (710, 456, 1024, 512)      # of the helmet's picture: small parts have theirs there
SIZE = {'DXT1': 8, 'DXT5': 16}
KINDS = ('jersey', 'helmet', 'pants', 'gloves', 'shoes')
WHAT = {'JERSEYBAKED_COL': ('_JERSEY(BAKED)?_COL', (1024, 2048)), 'HELMETBAKED_COL': ('_HELMET(BAKED)?_COL', (1024, 512)), 'PANTSBAKED_COL': ('_PANTS(BAKED)?_COL', (1024, 512)),
        'GLOVESBAKED_COL': ('GLOVES?(BAKED)?\\w*_COL', (256, 256)), 'NUMS_DECAL': ('_NUMS?_(DECAL|COL)', (256, 4096)), 'NAME_DECAL': ('_NAME_(DECAL|COL)', (128, 4096))}


def _rgb(v):
    return (v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31


def _565(c):
    return (c[0] * 31 + 127) // 255 << 11 | (c[1] * 63 + 127) // 255 << 5 | (c[2] * 31 + 127) // 255


def _steps(a, b, four):
    c, d = _rgb(a), _rgb(b)
    if four or a > b:
        return c, d, tuple((2 * m + n) // 3 for m, n in zip(c, d)), tuple((m + 2 * n) // 3 for m, n in zip(c, d))
    return c, d, tuple((m + n) // 2 for m, n in zip(c, d)), (0, 0, 0)


def colours(block):
    """The 16 colours of a DXT colour block (its last 8 bytes)."""
    a, b, bits = struct.unpack_from('<HHI', block, len(block) - 8)
    s = _steps(a, b, len(block) == 16)
    return [s[bits >> 2 * i & 3] for i in range(16)]


def alphas(block):
    """The 16 alphas of a DXT5 block."""
    a, b = block[0], block[1]
    s = [a, b] + ([((7 - i) * a + i * b) // 7 for i in range(1, 7)] if a > b else [((5 - i) * a + i * b) // 5 for i in range(1, 5)] + [0, 255])
    bits = int.from_bytes(block[2:8], 'little')
    return [s[bits >> 3 * i & 7] for i in range(16)]


def pack_colours(p):
    a = max(p, key=lambda c: (c[0] - p[0][0]) ** 2 + (c[1] - p[0][1]) ** 2 + (c[2] - p[0][2]) ** 2)
    b = max(p, key=lambda c: (c[0] - a[0]) ** 2 + (c[1] - a[1]) ** 2 + (c[2] - a[2]) ** 2)
    A, B = _565(a), _565(b)
    if A < B:
        A, B = B, A
    if A == B:
        return struct.pack('<HHI', A, B, 0)
    s, bits, known = _steps(A, B, True), 0, {}
    for i, c in enumerate(p):
        if c not in known:
            known[c] = min(range(4), key=lambda k: (s[k][0] - c[0]) ** 2 + (s[k][1] - c[1]) ** 2 + (s[k][2] - c[2]) ** 2)
        bits |= known[c] << 2 * i
    return struct.pack('<HHI', A, B, bits)


def pack_alphas(v):
    a, b = max(v), min(v)
    if a == b:
        return bytes((a, b)) + bytes(6)
    s, bits = [a, b] + [((7 - i) * a + i * b) / 7 for i in range(1, 7)], 0
    for i, t in enumerate(v):
        bits |= min(range(8), key=lambda k: abs(s[k] - t)) << 3 * i
    return bytes((a, b)) + bits.to_bytes(6, 'little')


def clean(pic, boxes):
    """Takes marks off: every row of a box becomes a blend of the cloth on both sides of it."""
    kind, w, h, d = pic
    size, d = SIZE[kind], bytearray(d)
    at = lambda x, y: (y // 4 * (w // 4) + x // 4) * size
    for x0, y0, x1, y1 in boxes:
        x0, x1 = x0 // 4 * 4, -(-x1 // 4) * 4
        for y in range(y0 // 4 * 4, min(h, -(-y1 // 4) * 4), 4):
            sides = [colours(d[at(x, y):at(x, y) + size]) for x in (x0 - 8, x0 - 4, x1, x1 + 4) if 0 <= x < w]
            row = lambda s, j: tuple(sum(s[k][4 * j + i][c] for k in (0, 1) for i in range(4)) / 8 for c in range(3))
            left, right = [row(sides[:2], j) for j in range(4)], [row(sides[-2:], j) for j in range(4)]
            for x in range(x0, x1, 4):
                p = []
                for j in range(4):
                    for i in range(4):
                        t = (x + i - x0) / (x1 - x0)
                        p.append(tuple(int(a * (1 - t) + b * t + .5) for a, b in zip(left[j], right[j])))
                o = at(x, y)
                d[o + size - 8:o + size] = pack_colours(p)
    return kind, w, h, bytes(d)


def compose(base, art, cloth=None, level=255, mask=None):
    """art: RGBA of the same size. mask: for a helmet, alpha of the painted places (one byte per pixel). -> picture"""
    kind, w, h, old = base
    size, out, known, wide = SIZE[kind], bytearray(old), {}, w * 4
    shade = cloth[3] if cloth else None
    k = 1 / level
    for by in range(h // 4):
        rows = [art[(by * 4 + j) * wide:(by * 4 + j + 1) * wide] for j in range(4)]
        if not any(any(r[3::4]) for r in rows):
            continue
        for bx in range(w // 4):
            s = bx * 16
            b = rows[0][s:s + 16] + rows[1][s:s + 16] + rows[2][s:s + 16] + rows[3][s:s + 16]
            o = (by * (w // 4) + bx) * size
            one = b == b[:4] * 16
            if one and not b[3]:
                continue
            m = None
            if mask is not None:
                m = [mask[(by * 4 + j) * w + bx * 4 + i] for j in range(4) for i in range(4)]
            if one and b[3] == 255 and (m is None or m.count(m[0]) == 16):
                if m:
                    out[o:o + 8] = bytes((m[0], m[0], 0, 0, 0, 0, 0, 0))
                if not shade:
                    v = _565(b)
                    out[o + size - 8:o + size] = struct.pack('<HHI', v, v, 0)
                    continue
                c, d, bits = struct.unpack_from('<HHI', shade, o + size - 8)
                if size == 16 or c > d:         # (the other kind of DXT1 block has a see-through colour)
                    if (c, d, b[:3]) not in known:
                        known[c, d, b[:3]] = [_565([min(255, int(v * q * k + .5)) for v, q in zip(_rgb(z), b)]) for z in (c, d)]
                    c, d = known[c, d, b[:3]]
                    if c == d:
                        bits = 0
                    elif c < d and size == 8:
                        c, d, bits = d, c, bits ^ 0x55555555
                    struct.pack_into('<HHI', out, o + size - 8, c, d, bits)
                    continue
            under = colours(old[o:o + size])
            light = colours(shade[o:o + size]) if shade else None
            p, a = [], b[3::4]
            for i in range(16):
                t, c = a[i] / 255, b[4 * i:4 * i + 3]
                if light:
                    c = [min(255, v * q * k) for v, q in zip(c, light[i])]
                p.append(tuple(int(u * (1 - t) + v * t + .5) for u, v in zip(under[i], c)))
            out[o + size - 8:o + size] = pack_colours(p)
            if m is not None:
                out[o:o + 8] = pack_alphas([int(u * (255 - t) / 255 + v * t / 255 + .5) for u, v, t in zip(alphas(old[o:o + 8]), m, a)])
    return kind, w, h, bytes(out)


def compress(px, w, h, kind='DXT5'):
    """A picture of the player's own (numbers, letters, a logo, a bumper) as DXT blocks."""
    out, known, wide = [], {}, w * 4
    for y in range(0, h, 4):
        rows = [px[(y + j) * wide:(y + j + 1) * wide] for j in range(4)]
        for s in range(0, wide, 16):
            b = rows[0][s:s + 16] + rows[1][s:s + 16] + rows[2][s:s + 16] + rows[3][s:s + 16]
            if b not in known:
                p = [tuple(b[i:i + 4]) for i in range(0, 64, 4)]
                seen = [c for c in p if c[3]] or p
                mean = tuple(sum(c[i] for c in seen) // len(seen) for i in range(3))     # see-through ones: no dark rim
                known[b] = (pack_alphas([c[3] for c in p]) if kind == 'DXT5' else b'') + pack_colours([c[:3] if c[3] else mean for c in p])
            out.append(known[b])
    return kind, w, h, b''.join(out)


def dds(pic):
    from jacksonville_art import head
    kind, w, h, d = pic
    return head(kind.encode(), w, h) + d


def from_dds(d):
    h, w = struct.unpack_from('<2I', d, 12)
    return d[84:88].decode(), w, h, d[128:]


def load(path, w, h):
    """A PNG as RGBA, in this size."""
    r = subprocess.run(['ffmpeg', '-hide_banner', '-loglevel', 'error', '-f', 'png_pipe', '-i', path, '-frames:v', '1', '-vf', f'scale={w}:{h}:flags=area', '-f', 'rawvideo', '-pix_fmt', 'rgba', '-'],
                       capture_output=True)
    if len(r.stdout) != w * h * 4:
        raise ValueError(f'{path}: {r.stderr.decode(errors="replace")[-300:]}')
    return r.stdout


# ------------------------------------------------------------------ the pictures of a uniform package
_TILES = {}


def _tiles(w, h, pitch, size):
    """Where each block of an Xbox 360 picture is, row by row."""
    from xpr2 import _tiled_offset_2d
    k = w, h, pitch, size
    if k not in _TILES:
        _TILES[k] = [_tiled_offset_2d(x, y, pitch, size) * size for y in range(h) for x in range(w)]
    return _TILES[k]


def measure(x):
    f = struct.unpack_from('>I', x, next(k for k in range(12, 160, 4) if x[k] & 0x80 and struct.unpack_from('>I', x, k)[0] & 3 == 2) + 8)[0]
    return (f & 0x1FFF) + 1, (f >> 13 & 0x1FFF) + 1


def picture(x):
    """An Xbox 360 texture as (kind, width, height, blocks in the PC's order); None if it is of a kind the editor does not show."""
    k = next(k for k in range(12, 160, 4) if x[k] & 0x80 and struct.unpack_from('>I', x, k)[0] & 3 == 2)
    f = struct.unpack_from('>6I', x, k)
    kind = {18: 'DXT1', 19: 'DXT3', 20: 'DXT5'}.get(f[1] & 63)
    if not kind:
        return None
    size = 8 if kind == 'DXT1' else 16
    w, h = (f[2] & 0x1FFF) + 1, (f[2] >> 13 & 0x1FFF) + 1
    base = 12 + struct.unpack_from('>I', x, 4)[0]
    d = bytearray(x[base:])
    n = len(d) & ~1
    d[:n:2], d[1:n:2] = d[1:n:2], d[:n:2]
    d = bytes(d)
    return kind, w, h, b''.join([d[o:o + size] for o in _tiles(w // 4, h // 4, (f[0] >> 22 & 0x1FF) * 8, size)])


def choose(pack, end):
    """Name of the picture `end` (see WHAT) in a uniform package (name -> bytes). Mods name them in several ways, so: the first one its scene uses
    that has the right name or size."""
    scene = next((x for x in pack.values() if x[:3] == b'RSF'), b'')
    order = [n.decode().upper() for n in re.findall(rb'(\w+)\.p3s', scene)]
    name, size = WHAT[end]
    if end == 'GLOVESBAKED_COL':                # (Revamped keeps gloves in packages of other things: only the scene knows)
        v = _values(scene, 'gloveL_mat', ('colorMap',)) if scene else None
        n = [p.replace('\\', '/').rsplit('/', 1)[-1].rsplit('.', 1)[0].upper() for _, p in _texts(scene)][struct.unpack_from('>I', scene, v['colorMap'])[0]] if v else None
        return n if n in pack else None
    found = [(order.index(n) if n in order else 999, not re.search(name, n), n) for n, x in pack.items()
             if x[:4] == b'XPR2' and not re.search('CPATCH|RIDDELL|_NORM|_SPEC', n) and (re.search(name, n) or measure(x) == size)]
    found = [f for f in found if measure(pack[f[2]])[0] >= size[0] // 2] or found
    return min(found)[2] if found else None


# ------------------------------------------------------------------ shoes
def _texts(x):
    """The files a scene names: list of (where the path starts, path)"""
    o = x.index(b'TEXT\0\0\0\0', 16)
    n, o, out = struct.unpack_from('>I', x, o + 16)[0], o + 20, []
    for _ in range(n):
        o = x.index(b'TEXT', o) + 4
        o += 4 + struct.unpack_from('>I', x, o)[0] + 1
        k = struct.unpack_from('>I', x, o)[0]
        out.append((o + 4, x[o + 4:o + 4 + k].decode('latin1')))
        o += 5 + k
    return out


def _values(x, material, names=('decalTexture', 'diffuseMap', 'toneMap', 'teamPaletteSelection', 'playerDegCOLTexture')):
    """Where the numbers of a material's pictures and of its colours are."""
    at = x.find(b'MATL' + bytes(7) + bytes((len(material),)) + material.encode() + b'\0')
    if at < 0:
        return None
    out = {}
    for k in names:
        o = x.index(bytes((len(k),)) + k.encode() + b'\0', at)
        out[k] = o + len(k) + 2
    return out


def shoes(x):
    """What a scene of shoes shows on each model: LOW.. -> (name of the picture, how the game colours it: None: not at all, else the number of its palette)"""
    names, out = [p.replace('\\', '/').rsplit('/', 1)[-1].rsplit('.', 1)[0].upper() for _, p in _texts(x)], {}
    at = lambda o: struct.unpack_from('>I', x, o)[0]
    for k, (material, *_) in SHOE_MATERIALS.items():
        v = _values(x, material)
        if v and at(v['diffuseMap']) < len(names):
            out[k] = names[at(v['diffuseMap'])], at(v['teamPaletteSelection']) if 'TEAMCOLOR' in names[at(v['toneMap'])] else None
    return out


def shoe_scene(x, mark):
    """The game's scene of white shoes, with a picture of our own for each model, in its own colours and without a maker's marks.
    mark: letters its pictures' names begin with. -> scene, model -> name of its picture"""
    x, texts, names = bytearray(x), _texts(x), {}
    none = next(i for i, (_, p) in enumerate(texts) if 'invisible' in p.lower())
    first = {}
    for k, materials in SHOE_MATERIALS.items():
        for m in materials:
            v = _values(x, m)
            if k not in first:
                first[k] = struct.unpack_from('>I', x, v['diffuseMap'])[0]
                o, path = texts[first[k]]
                old = path.replace('\\', '/').rsplit('/', 1)[-1].rsplit('.', 1)[0]
                names[k] = (mark + k).ljust(len(old) - 4, 'X') + '_COL'
                assert len(names[k]) == len(old), names[k]
                end = o + path.rindex('.')
                x[end - len(old):end] = names[k].encode()
            struct.pack_into('>I', x, v['diffuseMap'], first[k])
            struct.pack_into('>I', x, v['decalTexture'], none)
            x[v['toneMap']:v['toneMap'] + 4] = x[v['playerDegCOLTexture']:v['playerDegCOLTexture'] + 4]
    return bytes(x), names
