"""Uniforms for the schools of mods/fcs_schools.py: paints them and writes their packages into mods/fcs_src.

usage: python mods/fcs_schools_art.py <folder of the mod, as add_fcs.py's> <app.asar of the NCAA 14 Dynasty Tool> [<codes>]

Jerseys and pants are Western Kentucky's in the school's colours, the helmet one colour, all with the logo library's emblem. Needs ffmpeg.
Without the tool (update_2026.py) the three logos it is for are the school's letters. `others` paints the schools of fcs_real.py the same way, for
those who don't have the PS3 mod their real uniforms and logos come from.
"""
import json
import os
import struct
import sys
from concurrent.futures import ProcessPoolExecutor

import delaware_art as dye
import fcs_real
import fcs_schools as fcs
import jacksonville_art as art
from add_fcs import Source, key, rebuild, recode
from liberty_sacramento_art import unpressed, without

LIBRARY, LOGO = bytes.fromhex('8dc297aa4ca24b09'), bytes.fromhex('45d74e95')       # qkl_interface: the logos (key: number + this)
WHITE = fcs.W
WORKERS = max(1, min(6, (os.cpu_count() or 2) // 2))


def dyed(pic, colour, cloth=None):
    """delaware_art.redden for the two colours each block is made of, which is much faster and keeps the cloth as sharp as it was."""
    size, n = (8, 0) if pic[84:88] == b'DXT1' else (16, 8)
    out, done = bytearray(pic), {}
    for o in range(128 + n, len(pic), size):
        ends = pic[o:o + 4]
        if ends not in done:
            a, b = struct.unpack('<2H', ends)
            px = bytearray()
            for v in (a, b):
                px += bytes(((v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31, 255))
            dye.redden(px, colour, cloth)
            q = [(px[k] * 31 + 127) // 255 << 11 | (px[k + 1] * 63 + 127) // 255 << 5 | (px[k + 2] * 31 + 127) // 255 for k in (0, 4)]
            done[ends] = q, (a > b) != (q[0] > q[1]), a > b
        (c, d), turned, four = done[ends]
        bits = struct.unpack_from('<I', pic, o + 4)[0]
        if c == d:
            bits = 0 if four or n else bits         # (three colours and see-through: both ends the same is fine)
        elif turned:
            c, d = d, c
            bits ^= 0x55555555 if four or n else ~(bits >> 1) & 0x55555555
        struct.pack_into('<HHI', out, o, c, d, bits)
    return bytes(out)


def pick(pics, end):
    return next(v for k, v in pics.items() if k.endswith(end) and not (end == 'HELMETBAKED_COL' and 'RIDDELL' in k))


def logo_dds(menus, number):
    data = {}

    def look(e, x):
        if e['key'] == struct.pack('<I', number) + LOGO:
            data[0] = x
    rebuild(menus, look)
    return art.linear(data[0])


def tool_logos(asar, menus):
    """The three logos the mod does not have, as the library's."""
    with open(asar, 'rb') as f:
        a = struct.unpack('<4I', f.read(16))
        files = json.loads(f.read(a[3]))['files']['dist']['files']['electron']['files']['imgs']['files']
        for number, name in fcs.LOGOS.items():
            f.seek(8 + a[1] + int(files[name]['offset']))
            png = os.path.join(art.OUT, '_logo.png')
            with open(png, 'wb') as g:
                g.write(f.read(files[name]['size']))
            old = logo_dds(menus, number)
            px = art.ffmpeg([], "movie='" + png.replace('\\', '/').replace(':', '\\:') + "',format=rgba,scale=512:512:flags=area", 512, 512)
            art.save(f'logo_{number}.dds', px, 512, 512, old)
            os.remove(png)


def light(c):
    return .3 * c[0] + .59 * c[1] + .11 * c[2]


def letters(name, words, first, second, old):
    """A logo made of a school's letters in its two colours, as the picture old."""
    inner = WHITE if light(first) < 140 else fcs.K
    outer = second if second not in (inner, first) else first
    col = lambda c: '0x%02X%02X%02X' % tuple(c)

    def drawn(size):
        one = f"drawtext=text='{words}':fontfile='{art.IMPACT}':fontsize={size}:x=(w-tw)/2:y=(h-th)/2"
        return art.ffmpeg([], f'color=c={col(outer)}@0:s=512x512,format=rgba,{one}:fontcolor={col(outer)}:borderw=24:bordercolor={col(outer)},'
                          f'{one}:fontcolor={col(first)}:borderw=13:bordercolor={col(inner)}', 512, 512)
    px = drawn(120)
    cols = [x for x in range(512) if max(px[x * 4 + 3::2048]) > 40]
    px = drawn(min(290, int(120 * (424 - 48) / (cols[-1] - cols[0] + 1 - 48))))
    art.save(name, px, 512, 512, old)


def plastics(pads, mask):
    """For rebuild: the colours that are values in the helmet's scene: chin guard, straps and pads (modColor), face mask (baseColor)."""
    def change(e, x):
        if x[:3] != b'RSF':
            return None
        x, n, k = bytearray(x), 0, x.find(b'modColor\0')
        while k >= 0:
            struct.pack_into('>3f', x, k + 9, *(v / 255 for v in pads))
            n, k = n + 1, x.find(b'modColor\0', k + 9)
        struct.pack_into('>3f', x, x.index(b'baseColor\0', x.rindex(b'facemask_mat\0')) + 10, *(v / 255 for v in mask))
        assert n == 3, n
        return bytes(x)
    return change


def base(folder):
    """The pictures all schools start from."""
    ig = Source(folder, 'qkl_fe2ig.ast')
    names = {old for t in fcs.TABLE for old in fcs.parts(t[0]).values()}
    pkgs = {n: ig.read(key(n + '_BIG')) for n in names}
    pics = {n: art.pack(ig, n) for n in names}
    for n in ('WKENTU_JERSEY_2009_RED', 'WKENTU_JERSEY_2009_WHITE'):
        k = next(k for k in pics[n] if k.endswith('_JERSEYBAKED_COL'))
        pics[n][k] = without(pics[n][k], True)
        k = next(k for k in pics[n] if k.endswith('_JERSEYBAKED_NORM'))
        pics[n][k] = unpressed(pics[n][k])
    return pkgs, pics, pick(art.pack(ig, 'GEORGA_PANTSX_2012_RED'), 'PANTSBAKED_COL')


def school(job):
    folder, code, logo = job
    x = next(x for x in fcs.TABLE if x[0] == code)
    main, trim, shell, light = x[10:14]
    words = x[14:16]
    art.OUT = os.path.join(fcs.SRC, '_' + code)
    os.makedirs(art.OUT, exist_ok=True)
    global BASE
    if 'BASE' not in globals():
        BASE = base(folder)
    pkgs, pics, stripes = BASE
    with open(os.path.join(art.OUT, 'logo.dds'), 'wb') as f:
        f.write(logo)
    emblem = dye.hen()
    painter = fcs.PACKS[next(t for t, p in fcs.PACKS.items() if p.CODE == code)]
    painter.src, painter.fix = art.OUT, {}
    home, away, helmet, pants, dark = painter.copies
    made = {}
    for new, letters in ((home, WHITE), (away, main)):
        p = pics[painter.copies[new]]
        art.jersey(dyed(pick(p, '_JERSEYBAKED_COL'), main), emblem, new + '.dds', letters, main, x[1].upper())
        made[new] = {'JERSEYBAKED_COL': new + '.dds', 'SEAM_JERSEYBAKED_NORM': pick(p, '_JERSEYBAKED_NORM')}
        for end in ('NUMS_DECAL', 'NAME_DECAL'):
            made[new][end] = dyed(pick(p, end), main)
    p = pics[painter.copies[helmet]]
    pale = sum(shell) > 380
    other = sum(abs(a - b) for a, b in zip(shell, main)) > 60
    bumper, letters = (main, WHITE) if other else (WHITE, main) if sum(trim) > 420 or trim == fcs.K else (trim, WHITE)
    art.helmet(pick(p, 'HELMETBAKED_COL'), emblem, 'helmet.dds', shell, bumper, letters, painter.copies[helmet].startswith('WKENTU'), words)
    art.bumper(pick(p, 'RIDDELLBAKED_COL'), 'bumper.dds', bumper, letters, words)
    made[helmet] = {'HELMETBAKED_COL': 'helmet.dds', 'RIDDELLBAKED_COL': 'bumper.dds'}
    white = pics['WKENTU_PANTSX_2011_WHITE']
    for new, mark, cloth, middle, sides in ((pants, WHITE if light and sum(light) < 120 else main, light, WHITE if light == trim or light and sum(abs(a - b) for a, b in zip(light, trim)) < 60 else trim,
                                             main if light != main else trim), (dark, WHITE, main, trim, WHITE)):
        art.pants(dyed(pick(white, 'PANTSBAKED_COL'), mark, cloth), stripes, emblem, new + '.dds', middle, sides)
        made[new] = {'PANTSBAKED_COL': new + '.dds', 'PANTSBAKED_NORM': 'relief.dds'}
    art.smooth_hip(pick(white, 'PANTSBAKED_NORM'), 'relief.dds')
    for new, old in painter.copies.items():
        pkg = painter.paint(pkgs[old], made[new], rebuild)
        if new == helmet:
            pkg = rebuild(pkg, plastics(main, main if pale else WHITE))
        pkg = recode(pkg, old, new)
        with open(os.path.join(fcs.SRC, new + '_BIG.ast'), 'wb') as f:
            f.write(pkg)
    return code


def main(folder, asar, only=None):
    os.makedirs(fcs.SRC, exist_ok=True)
    art.OUT = fcs.SRC
    menus = Source(folder, 'qkl_interface.ast').read(LIBRARY)
    if asar:
        tool_logos(asar, menus)
    else:
        for x in fcs.TABLE:
            if x[5] in fcs.LOGOS:
                letters(f'logo_{x[5]}.dds', x[3], x[6], x[7], logo_dds(menus, x[5]))
    jobs = []
    for x in fcs.TABLE:
        if only and x[0] not in only:
            continue
        if x[5] in fcs.LOGOS:
            with open(os.path.join(fcs.SRC, f'logo_{x[5]}.dds'), 'rb') as f:
                logo = f.read()
        else:
            logo = logo_dds(menus, x[5])
        jobs.append((folder, x[0], logo))
    with ProcessPoolExecutor(WORKERS) as pool:
        for code in pool.map(school, jobs):
            print(code, flush=True)


def other_rows():
    """The schools of fcs_real.py as rows of fcs_schools.TABLE, their uniforms by a simple rule."""
    rows, brief = [], {'LUMBERJACKS': 'JACKS', 'THUNDERBIRDS': 'T-BIRDS', 'TRAILBLAZERS': 'BLAZERS'}
    for n, (code, name, nick, short, campus, first, second, _, cheer, _) in enumerate(fcs_real.TABLE):
        look = fcs_real.PAINTED.get(code)
        if not look:
            main, trim = (second, first) if light(first) > 140 and light(second) < 60 else (first, second)
            if trim == WHITE:
                trim = fcs.SILVER if n % 2 or main == fcs.K else fcs.K
            colourful = max(trim) - min(trim) > 60 and light(trim) > 90
            shell = (main, WHITE, trim if colourful else main)[n % 3]
            word = nick.upper() if len(nick) < 10 else nick.upper().split()[-1]
            look = main, trim, shell, trim if colourful and n % 2 else None, short.upper(), brief.get(word, word)
        rows.append((code, name, nick, short, campus, fcs_real.FIRST_LOGO + n, first, second, '', cheer, *look))
    return rows


def _others():
    fcs.SRC, fcs.TABLE = fcs_real.SRC, other_rows()
    fcs.PACKS = {n: fcs.Fcs(n, x[0]) for n, x in enumerate(fcs.TABLE)}


def others(folder):
    os.makedirs(fcs_real.SRC, exist_ok=True)
    art.OUT = fcs_real.SRC
    old, jobs, uniforms = logo_dds(Source(folder, 'qkl_interface.ast').read(LIBRARY), 167), [], {}
    for x in other_rows():
        letters(f'logo_{x[5]}.dds', x[3], x[6], x[7], old)
        with open(os.path.join(fcs_real.SRC, f'logo_{x[5]}.dds'), 'rb') as f:
            jobs.append((folder, x[0], f.read()))
    with ProcessPoolExecutor(WORKERS, initializer=_others) as pool:
        for code in pool.map(school, jobs):
            print(code, flush=True)
    keep = fcs.SRC, fcs.TABLE, fcs.PACKS
    _others()
    for p in fcs.PACKS.values():
        home, away, hat, pale, dark = p.copies
        uniforms[p.CODE] = dict(helmet=[hat] * 2, jersey=[home, away], pants=[pale, dark], places={}, painted=True)
    fcs.SRC, fcs.TABLE, fcs.PACKS = keep
    with open(os.path.join(fcs_real.SRC, 'uniforms.json'), 'w') as f:
        json.dump(uniforms, f, indent=1)


if __name__ == '__main__':
    main(*sys.argv[1:3], *[a.split(',') for a in sys.argv[3:]])
