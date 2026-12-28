"""Pictures for Jacksonville State (mods/jacksonville.py): paints mods/jacksonville_src out of pictures that are in the mod already.

usage: python mods/jacksonville_art.py <folder of the mod, as add_fcs.py's>

There is no texture pack for this school. The jerseys are Western Kentucky's plain ones with the logo library's Gamecocks emblem
instead of the badge and the school's name on the chest, the helmets one colour with the emblem, the pants' stripes Georgia's in
other colours, the field Western Kentucky's painted over. Needs ffmpeg. A pack's own pictures under the same names can replace them.
"""
import os
import struct
import subprocess
import sys
import zlib

from add_fcs import Source, key
from build_mod import ART, Archive
from xpr2 import _tiled_offset_2d

OUT = os.path.join(ART, 'jacksonville_src')
KINDS = {18: (b'DXT1', 8), 20: (b'DXT5', 16)}
RED, WHITE, BLACK = (204, 9, 27), (240, 240, 240), (26, 26, 26)
IMPACT, SLAB = (os.environ.get('WINDIR', 'C:\\Windows').replace('\\', '/').replace(':', '\\:') + '/Fonts/' + n for n in ('impact.ttf', 'ariblk.ttf'))


def linear(x):
    """An Xbox 360 texture (its largest size) as a DDS; None if it is of another kind."""
    k = next(k for k in range(12, 160, 4) if x[k] & 0x80 and struct.unpack_from('>I', x, k)[0] & 3 == 2)
    f = struct.unpack_from('>6I', x, k)
    if f[1] & 63 not in KINDS:
        return None
    kind, size = KINDS[f[1] & 63]
    w, h = (f[2] & 0x1FFF) + 1, (f[2] >> 13 & 0x1FFF) + 1
    base, pitch, o = 12 + struct.unpack_from('>I', x, 4)[0], (f[0] >> 22 & 0x1FF) * 8, bytearray()
    for y in range(h // 4):
        for q in range(w // 4):
            s = base + _tiled_offset_2d(q, y, pitch, size) * size
            b = bytearray(size)
            b[::2], b[1::2] = x[s + 1:s + size:2], x[s:s + size:2]
            o += b
    return head(kind, w, h) + bytes(o)


def pack(ig, name):
    """All pictures of a package: name -> DDS."""
    pkg, out = ig.read(key(name + '_BIG')), {}
    for e in Archive(pkg).ents:
        x = pkg[e['off']:e['off'] + e['z']]
        x = zlib.decompress(x) if e['flag'] & 1 else x
        pic = linear(x) if x[:4] == b'XPR2' else None
        if pic:
            out[e['name'].split(b'\0')[0].decode('latin1')] = pic
    return out


def head(kind, w, h):
    d = bytearray(128)
    d[:4] = b'DDS '
    struct.pack_into('<7I', d, 4, 124, 0x1007, h, w, 0, 0, 1)
    struct.pack_into('<2I4s', d, 76, 32, 4, kind)
    return bytes(d)


def ffmpeg(inputs, chain, w, h):
    """Runs a filter over raw pictures (pixels, w, h); RGBA out."""
    args = ['ffmpeg', '-hide_banner', '-loglevel', 'error']
    names = []
    for i, (px, iw, ih) in enumerate(inputs):
        names.append(os.path.join(OUT, f'_{i}.raw'))
        with open(names[-1], 'wb') as f:
            f.write(px)
        args += ['-f', 'rawvideo', '-pix_fmt', 'rgba', '-s', f'{iw}x{ih}', '-i', names[-1]]
    r = subprocess.run(args + ['-filter_complex', chain, '-frames:v', '1', '-f', 'rawvideo', '-pix_fmt', 'rgba', '-'], capture_output=True)
    for n in names:
        os.remove(n)
    assert len(r.stdout) == w * h * 4, r.stderr.decode()[-800:]
    return bytearray(r.stdout)


def pixels(dds):
    h, w = struct.unpack_from('<2I', dds, 12)
    name = os.path.join(OUT, '_.dds')
    with open(name, 'wb') as f:
        f.write(dds)
    r = subprocess.run(['ffmpeg', '-hide_banner', '-loglevel', 'error', '-i', name, '-frames:v', '1', '-f', 'rawvideo', '-pix_fmt', 'rgba', '-'], capture_output=True)
    os.remove(name)
    assert len(r.stdout) == w * h * 4, r.stderr.decode()[-800:]
    return bytearray(r.stdout), w, h


def colours(p):
    q = lambda c: (c[0] * 31 + 127) // 255 << 11 | (c[1] * 63 + 127) // 255 << 5 | (c[2] * 31 + 127) // 255
    u = lambda v: ((v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31)
    a = max(p, key=lambda c: sum((c[k] - p[0][k]) ** 2 for k in range(3)))
    b = max(p, key=lambda c: sum((c[k] - a[k]) ** 2 for k in range(3)))
    A, B = max(q(a), q(b)), min(q(a), q(b))
    if A == B:
        return struct.pack('<HHI', A, B, 0)
    c, d = u(A), u(B)
    steps = [c, d, [(2 * m + n) / 3 for m, n in zip(c, d)], [(m + 2 * n) / 3 for m, n in zip(c, d)]]
    bits = 0
    for i, t in enumerate(p):
        bits |= min(range(4), key=lambda k: sum((steps[k][m] - t[m]) ** 2 for m in range(3))) << 2 * i
    return struct.pack('<HHI', A, B, bits)


def alphas(v):
    a, b = max(v), min(v)
    if a == b:
        return bytes((a, b)) + bytes(6)
    steps = [a, b] + [((7 - i) * a + i * b) / 7 for i in range(1, 7)]
    bits = 0
    for i, t in enumerate(v):
        bits |= min(range(8), key=lambda k: abs(steps[k] - t)) << 3 * i
    return bytes((a, b)) + bits.to_bytes(6, 'little')


def save(name, new, w, h, dds):
    """Writes the picture; blocks that did not change stay the original's, bit for bit."""
    kind = dds[84:88]
    size = 8 if kind == b'DXT1' else 16
    old, body, done = pixels(dds)[0], bytearray(dds[128:128 + w * h // 16 * size]), {}
    for y in range(0, h, 4):
        for x in range(0, w, 4):
            rows = [((y + j) * w + x) * 4 for j in range(4)]
            b = b''.join(new[r:r + 16] for r in rows)
            if b == b''.join(old[r:r + 16] for r in rows):
                continue
            if b not in done:
                p = [tuple(b[i:i + 4]) for i in range(0, 64, 4)]
                done[b] = (alphas([c[3] for c in p]) if size == 16 else b'') + colours(p)
            o = (y // 4 * (w // 4) + x // 4) * size
            body[o:o + size] = done[b]
    with open(os.path.join(OUT, name), 'wb') as f:
        f.write(head(kind, w, h) + body)


def shape(px, w, box, colour, at=None):
    """Fills the pixels of box for which at(r, g, b) holds (or all)."""
    x0, y0, x1, y1 = box
    for y in range(y0, y1):
        for x in range(x0, x1):
            o = (y * w + x) * 4
            if at is None or at(*px[o:o + 3]):
                px[o:o + 3] = bytes(colour)


def put(px, w, h, top, tw, th, x, y, alpha=None):
    """Lays an RGBA picture over px; alpha: what the alpha of px becomes under it."""
    for j in range(th):
        for i in range(tw):
            s = (j * tw + i) * 4
            a = top[s + 3]
            if a and 0 <= y + j < h and 0 <= x + i < w:
                o = ((y + j) * w + x + i) * 4
                for k in range(3):
                    px[o + k] = (top[s + k] * a + px[o + k] * (255 - a)) // 255
                if alpha is not None:
                    px[o + 3] = (alpha * a + px[o + 3] * (255 - a)) // 255


def text(words, w, h, size, colour, border=0, edge=BLACK, font=IMPACT, turn=''):
    col = lambda c: '0x%02X%02X%02X' % tuple(c)
    # drawn on the edge's colour, so that no dark rim shows where it is see-through
    return ffmpeg([], f"color=c=black@0:s={w}x{h},format=rgba,drawtext=text='{words}':fontfile='{font}':fontsize={size}:fontcolor={col(colour)}:"
                  f"borderw={border}:bordercolor={col(edge)}:x=(w-tw)/2:y=(h-th)/2{turn}", w, h)


def emblem(logo, w, turn=''):
    h = w * 228 // 352
    return ffmpeg([logo], f'[0:v]crop=352:228:80:143,scale={w}:{h}:flags=area{turn}', *((h, w) if 'transpose' in turn else (w, h))), w, h


def jersey(pic, logo, name, colour, edge, words='JACKSONVILLE STATE'):
    px, w, h = pixels(pic)
    # the badge below the collar: the cloth beside it, row by row, then the emblem
    for y in range(1546, 1602):
        side = [(y * w + x) * 4 for x in (476, 477, 478)] if y < 1556 else [(y * w + x) * 4 for x in (470, 472, 474)]
        c = bytes(sum(px[o + k] for o in side) // 3 for k in range(4))
        for x in range(488, 544):
            o = (y * w + x) * 4
            px[o:o + 4] = c
    e, ew, eh = emblem(logo, 58)
    put(px, w, h, e, ew, eh, 512 - ew // 2, 1553)
    put(px, w, h, text(words, 300, 60, 27, colour, 1 if name.startswith('red') else 0, edge), 300, 60, 512 - 150, 1596)
    save(name, px, w, h, pic)


def helmet(pic, logo, name, shell, bumper, letters, strip=False, words=('JAX STATE', 'GAMECOCKS')):
    """One colour (alpha 255: paint) with the emblem on both sides (alpha 0: sticker) and words on the bumper."""
    old, w, h = pixels(pic)
    px = bytearray(bytes((*shell, 255)) * (w * h))
    if strip:                       # small parts have their pictures in a corner of this one
        for y in range(456, h):
            px[(y * w + 710) * 4:(y * w + w) * 4] = old[(y * w + 710) * 4:(y * w + w) * 4]
    for box in ((390, 316, 628, 390), (348, 388, 678, 494)):      # the bumper, with room for the shape of the template's
        x0, y0, x1, y1 = box
        for y in range(y0, y1):
            t = (y - y0) / (y1 - y0)
            inset = int(24 * (1 - t)) if y0 == 316 else 24 if t < .72 else 0
            for x in range(x0 + inset, x1 - inset):
                px[(y * w + x) * 4:(y * w + x) * 4 + 4] = bytes((*bumper, 0))
    for x in (241, 772):
        e, ew, eh = emblem(logo, 176)
        put(px, w, h, e, ew, eh, x - ew // 2, 226 - eh // 2, 0)
    put(px, w, h, text(words[0], 200, 50, 40 if len(words[0]) < 10 else 32, letters), 200, 50, 512 - 100, 325, 0)
    put(px, w, h, text(words[1], 240, 60, 46, letters), 240, 60, 512 - 120, 414, 0)
    save(name, px, w, h, pic)


def bumper(pic, name, colour, letters, words=('JAX STATE', 'GAMECOCKS')):
    """The bumper of the other helmet model, with its words."""
    w, h = 256, 256
    px = bytearray(bytes((*colour, 255)) * (w * h))
    put(px, w, h, text(words[0], w, 80, 50, letters), w, 80, 0, 27)
    put(px, w, h, text(words[1], w, 90, 54, letters), w, 90, 0, 142)
    save(name, px, w, h, pic)


def pants(pic, stripes, logo, name, middle, sides):
    """The stripes of another school's pants in new colours, and the emblem on the hip."""
    px, w, h = pixels(pic)
    st, _, _ = pixels(stripes)
    for y in range(h):
        for x in list(range(170, 310)) + list(range(700, 850)):
            o = (y * w + x) * 4
            r, g, b = st[o:o + 3]
            red = r - max(g, b)
            if red > 60:
                continue
            v = max(r, g, b)
            if v > 100:
                c = [min(255, k * v // 236) for k in middle]
            else:
                c = [min(255, k * (212 + v) // 236) for k in sides]
            t = min(1, max(0, (60 - red) / 40))
            for k in range(3):
                px[o + k] = int(c[k] * t + px[o + k] * (1 - t))
    # the words of the copied ones reach past the stripe nowhere; their badge goes under the emblem
    for y in range(60, 122):
        a, b = (y * w + 304) * 4, (y * w + 392) * 4
        for x in range(308, 390):
            t, o = (x - 304) / 88, (y * w + x) * 4
            for k in range(3):
                px[o + k] = int(px[a + k] * (1 - t) + px[b + k] * t)
    e, ew, eh = emblem(logo, 84)
    put(px, w, h, e, ew, eh, 348 - ew // 2, 90 - eh // 2)
    save(name, px, w, h, pic)


def smooth_hip(pic, name):
    """The relief of the copied badge on the hip, taken out of the pants' surface."""
    px, w, h = pixels(pic)
    for y in range(56, 126):
        a, b = (y * w + 306) * 4, (y * w + 394) * 4
        for x in range(307, 394):
            t, o = (x - 306) / 88, (y * w + x) * 4
            for k in range(4):
                px[o + k] = int(px[a + k] * (1 - t) + px[b + k] * t)
    save(name, px, w, h, pic)


def field(pic, logo, words=('JACKSONVILLE STATE', 'GAMECOCKS'), paint=(178, 16, 30), letters=(228, 230, 222), edge=(28, 27, 27), mark=None, out='field.dds'):
    """mark: a ready emblem (picture, turned; width and height before that) in place of the usual cut-out of the logo."""
    px, w, h = pixels(pic)
    at = lambda x, y: (y * w + x) * 4
    # 295 rows are 20 yards: the same mowing and the same lines, without the old emblem
    for y in range(840, 1080):
        for x in range(405, 700):
            if not (x > 655 and y < 910):
                t = min(1, (x - 405) / 20, (700 - x) / 20, (y - 840) / 12, (1080 - y) / 12)
                for k in range(3):
                    px[at(x, y) + k] = int(px[at(x, y - 295) + k] * t + px[at(x, y) + k] * (1 - t))
    grass = lambda x, y: sum(px[at(x, y) + k] for k in range(3)) / 3
    left = next(x for x in range(195, 260) if max(px[at(x, 82):at(x, 82) + 3]) < 60)
    right = next(x for x in range(1000, 900, -1) if max(px[at(x, 82):at(x, 82) + 3]) < 60)
    for y0, y1, name in ((74, 219, words[0]), (1700, 1844, words[1])):
        for y in range(y0, y1):
            for x in range(left, right + 1):
                v = .93 + .14 * ((grass(1010 + x % 12, y) - 60) / 60)
                px[at(x, y):at(x, y) + 3] = bytes(min(255, max(0, int(c * v))) for c in paint)
        size, room = 104 if mark or len(name) < 12 else 56, right - left
        while True:
            t = text(name, room, y1 - y0, size, letters, 4, edge, SLAB, ',hflip,vflip' if y0 > 1000 else '')
            if not mark or size < 30 or not any(t[(y * room + x) * 4 + 3] for y in range(y1 - y0) for x in (*range(24), *range(room - 24, room))):
                break
            size = size * 93 // 100                 # too long: smaller letters
        put(px, w, h, t, right - left, y1 - y0, left, y0)
    e, ew, eh = mark or emblem(logo, 290, ',transpose=2')
    put(px, w, h, e, eh, ew, 592 - eh // 2, 958 - ew // 2)
    save(out, px, w, h, pic)


def signs(pics, paint=lambda g, low: (g, low, low)):
    """Ohio's green paint in red, or as paint(the strong part, the weak part) says."""
    for end, name in (('STAIRS_COLOR_COL_COL', 'stairs.dds'), ('LAM_COL', 'door.dds')):
        pic = next(v for k, v in pics.items() if k == end or k.endswith('_' + end))
        px, w, h = pixels(pic)
        for o in range(0, len(px), 4):
            r, g, b = px[o:o + 3]
            if g > r + 6:
                m = (g - r) * (2 if name == 'stairs.dds' else 1)
                px[o:o + 3] = bytes(paint(min(255, g + m), max(0, r - m)))
        save(name, px, w, h, pic)


def main(folder):
    os.makedirs(OUT, exist_ok=True)
    ig = Source(folder, 'qkl_fe2ig.ast')
    with open(os.path.join(OUT, 'logo.dds'), 'rb') as f:      # entry 155 of the mod's logo library
        logo = pixels(f.read())
    one = lambda name, end: next(v for k, v in pack(ig, name).items() if k.endswith(end))
    for src, name, colour, edge in (('WKENTU_JERSEY_2009_RED', 'red', WHITE, BLACK), ('WKENTU_JERSEY_2009_WHITE', 'white', RED, BLACK),
                                    ('WKENTU_JERSEY_2010_BLACK', 'black', RED, WHITE)):
        jersey(one(src, '_JERSEYBAKED_COL'), logo, name + '_jersey.dds', colour, edge)
    helmet(one('NCSTAT_HELMET_2012_RED', 'HELMETBAKED_COL'), logo, 'red_helmet.dds', RED, WHITE, RED)
    helmet(one('WKENTU_HELMET_2011_WHITE', 'HELMETBAKED_COL'), logo, 'white_helmet.dds', WHITE, RED, WHITE, True)
    helmet(one('MISSOU_HELMET_2013_BLACK', 'HELMETBAKED_COL'), logo, 'black_helmet.dds', BLACK, RED, WHITE)
    for src, name, colour, letters in (('NCSTAT_HELMET_2012_RED', 'red', WHITE, RED), ('WKENTU_HELMET_2011_WHITE', 'white', RED, WHITE),
                                       ('MISSOU_HELMET_2013_BLACK', 'black', RED, WHITE)):
        bumper(one(src, 'RIDDELLBAKED_COL'), name + '_bumper.dds', colour, letters)
    stripes = one('GEORGA_PANTSX_2012_RED', 'PANTSBAKED_COL')
    for src, name, middle, sides in (('SILVER', 'red', WHITE, BLACK), ('WHITE', 'white', RED, BLACK), ('RED', 'black', RED, WHITE)):
        p = pack(ig, 'WKENTU_PANTSX_2011_' + src)
        pick = lambda end: next(v for k, v in p.items() if k.endswith(end))
        pants(pick('PANTSBAKED_COL'), stripes, logo, name + '_pants.dds', middle, sides)
        smooth_hip(pick('PANTSBAKED_NORM'), name + '_pants_relief.dds')
    field(one('WKENTU_FIELD', 'FIELD_COL'), logo)
    signs({k: v for k, v in pack(ig, 'OHIOXXSTADIUM').items() if 'STAIRS' in k or 'LAM_COL' in k})


if __name__ == '__main__':
    main(sys.argv[1])
