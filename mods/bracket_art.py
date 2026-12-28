"""The pictures of the playoff bracket (runtime_latest/bracket.cpp), all at the size they are drawn at: writes bracket.bin into the mod's folder.

usage: python mods/bracket_art.py <folder of the mod> <app.asar of the NCAA 14 Dynasty Tool> [<folder to write to>]

Look and places are the tool's 12-team bracket (its pages are 1600 x 900): background, plates, bowl logos, lettering and font are its
files, the team logos the mod's own library. Needs ffmpeg. The result is made of other people's art: not in git, not to be passed on.
Without the tool (- in its place, as update_2026.py does) the same page gets a plain design of our own, lettered with Windows' fonts.

bracket.bin: "BRKT", number of files, then for each: name (16 bytes), width, height, size, data. Pictures are BGRA with the colours
multiplied by alpha; the font has width 0.
"""
import json
import os
import struct
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

import fcs_real
import fcs_schools as fcs
import jacksonville_art as art
from add_fcs import LOGO, LOGO_LIBRARY, Source, rebuild
from season_2026 import playoff

WIDEST = 1.5                                    # a team's logo: width to height
SCALE = 1.2                                     # 1920 x 1080
BOWLS = {12: 31, 26: 16, 17: 15, 25: 32, 28: 29, 27: 36}      # BIDX: the tool's number (UTID)


def lettered(lines, height, plate=None):
    """Words as a picture: (words, size, colour) for each line. plate: colours of a panel behind them, edge and face."""
    rows = [(art.text(words, 700, round(size * 1.3), size, colour, 2, (12, 14, 20)), round(size * 1.3)) for words, size, colour in lines]
    px, h = bytearray().join(r for r, _ in rows), sum(r for _, r in rows)
    cols = [x for x in range(700) if max(px[x * 4 + 3::2800]) > 16]
    x0, w = cols[0], cols[-1] - cols[0] + 1
    px, room = bytearray().join(px[(y * 700 + x0) * 4:(y * 700 + x0 + w) * 4] for y in range(h)), 14 if plate else 0
    if plate:
        W, back = w + 2 * room, bytearray()
        for y in range(h):
            back += b''.join(bytes((*(plate[0] if min(x, y, W - 1 - x, h - 1 - y) < 2 else plate[1]), 255)) for x in range(W))
        art.put(back, W, h, px, w, h, room, 0)
        px, w = back, W
    out = bytearray()
    for o in range(0, len(px), 4):
        r, g, b, a = px[o:o + 4]
        out += bytes((b * a // 255, g * a // 255, r * a // 255, a))
    assert h <= round(height * SCALE) + 4, (lines, h)
    return w, h, bytes(out)


def own():
    """Page and plates of our own design: name, width, height, picture."""
    W, H = 1920, round(856 * SCALE)
    page = bytearray()
    for y in range(H):
        t = 1 - abs(y - H / 2) / (H / 2)
        page += bytes((int(34 + 26 * t), int(22 + 16 * t), int(16 + 8 * t), 255)) * W

    def fill(x0, y0, x1, y1, colour):               # (on the tool's page)
        a, b = round(min(x0, x1) * SCALE), round(max(x0, x1) * SCALE)
        for y in range(round(min(y0, y1) * SCALE), round(max(y0, y1) * SCALE)):
            page[(y * W + a) * 4:(y * W + b) * 4] = bytes((*colour[::-1], 255)) * (b - a)

    def line(x0, y0, x1, y1):
        fill(min(x0, x1) - 1, min(y0, y1) - 1, max(x0, x1) + 1, max(y0, y1) + 1, (112, 118, 134))
    for side in (lambda x: x, lambda x: 1600 - x):
        # the middle of each pair (runtime_latest/bracket.cpp, PLACES), and where its winner goes
        for x, top, low, to_x, to_y in ((112, 342, 432, 365, 387), (112, 529, 624, 365, 577), (365, 243, 387, 585, 377), (365, 577, 723, 585, 587), (585, 377, 587, 700, 482)):
            joint, end = x + (100 if x == 112 else 135 if x == 365 else 75), to_x - (72 if to_x == 365 else 62 if to_x == 585 else 40)
            for y in (top, low):
                line(side(x + 40), y, side(joint), y)
            line(side(joint), top, side(joint), low)
            line(side(joint), to_y, side(end), to_y)
        for x, y in ((112, 342), (112, 432), (112, 529), (112, 624), (365, 387), (365, 577), (365, 243), (365, 723), (585, 377), (585, 587), (700, 482)):
            fill(side(x) - 48, y - 30, side(x) + 48, y + 30, (62, 70, 90))
            fill(side(x) - 47, y - 29, side(x) + 47, y + 29, (56, 64, 86))
    gold, white, grey, dark = (240, 190, 60), (240, 240, 240), (170, 176, 190), ((112, 118, 134), (20, 25, 38))
    made = [('page', W, H, bytes(page)), ('cfp', *lettered([('COLLEGE FOOTBALL', 48, white), ('PLAYOFF', 104, gold), ('12 TEAMS', 26, grey)], 215)),
            ('champions', *lettered([('NATIONAL CHAMPIONS', 46, gold)], 56))]
    plate = bytearray()
    for y in range(42):
        plate += b''.join(bytes((90, 78, 70, 255)) if min(x, y, 55 - x, 41 - y) < 2 else bytes((30, 22, 18, 255)) for x in range(56))
    made.append(('plate', 56, 42, bytes(plate)))
    for bidx, name in playoff.NAMES.items():
        words = name.upper().split()
        made.append((f'bowl{bidx}', *lettered([(' '.join(words[2:]), 32, white), (words[1], 17, grey)], 75 if bidx in (27, 28) else 60, dark)))
    return made


def main(folder, asar, out=None):
    jobs = []                                   # name, file, height on the tool's page (0: as it is)
    tool, font, mine = asar not in (None, '-'), None, []
    with tempfile.TemporaryDirectory() as tmp, open(asar if tool else os.devnull, 'rb') as f:
        if tool:
            a = struct.unpack('<4I', f.read(16))
            files = json.loads(f.read(a[3]))['files']['dist']['files']['electron']['files']

            def take(part, name):
                e = files[part]['files'][name]
                f.seek(8 + a[1] + int(e['offset']))
                path = os.path.join(tmp, name)
                with open(path, 'wb') as g:
                    g.write(f.read(e['size']))
                return path

            jobs += [('page', take('imgs', 'playoff_background_2_step4--twelve.png'), 856),
                     ('plate', take('imgs', 'scoreplate--playoffs.png'), 35.2),
                     ('champions', take('imgs', 'champions--playoffs.png'), 56),
                     ('cfp', take('imgs', 'cfb_playoff--playoffs.png'), 215)]
            for bidx, number in BOWLS.items():
                jobs.append((f'bowl{bidx}', take('imgs', f'{number}--bowl12.png'), 75 if bidx in (27, 28) else 60))
            with open(take('fonts', 'medium-cond--fonts.ttf'), 'rb') as g:
                font = g.read()
        else:
            art.OUT = tmp
            mine = own()

        real = fcs_real.logos()                 # the last 70 FCS schools: not in the mod's library

        def add(number, path):
            jobs.append((f'logo{number}', path, 56))
            jobs.append((f'big{number}', path, 80))

        def logo(e, x):
            if len(x) < 1000 or e['key'][4:] != LOGO or struct.unpack('<I', e['key'][:4])[0] >= 340:
                return
            number = struct.unpack('<I', e['key'][:4])[0]
            if number in real:
                return
            own = os.path.join(fcs.SRC, f'logo_{number}.dds')
            if os.path.exists(own):
                with open(own, 'rb') as g:
                    dds = g.read()
            else:
                try:
                    dds = art.linear(x)
                except StopIteration:           # not a texture
                    return
            if dds is None:
                return
            path = os.path.join(tmp, f'{number}.dds')
            with open(path, 'wb') as g:
                g.write(dds)
            add(number, path)
        rebuild(Source(folder, 'qkl_interface.ast').read(LOGO_LIBRARY), logo)
        for number, dds in real.items():
            path = os.path.join(tmp, f'{number}.dds')
            with open(path, 'wb') as g:
                g.write(dds)
            add(number, path)

        def run(path, chain):
            r = subprocess.run(['ffmpeg', '-hide_banner', '-loglevel', 'error', '-i', path, '-frames:v', '1', '-vf', chain, '-f', 'rawvideo', '-'], capture_output=True)
            assert r.stdout, (path, r.stderr.decode()[-500:])
            return r.stdout

        def picture(job):
            name, path, height = job
            h, crop = round(height * SCALE), ''
            if name.startswith(('logo', 'big')):        # the library's have wide empty edges: only what is drawn, as large as fits
                alpha = run(path, 'format=rgba,alphaextract,format=gray').translate(bytes(16) + b'\1' * 240)
                n = int(len(alpha) ** 0.5)
                assert n * n == len(alpha), name
                rows = [y for y in range(n) if 1 in alpha[y * n:y * n + n]] or [0, n - 1]
                cols = [x for x in range(n) if 1 in alpha[x::n]] or [0, n - 1]
                cw, ch = cols[-1] - cols[0] + 1, rows[-1] - rows[0] + 1
                h = round(min(h, WIDEST * h * ch / cw))
                crop = f'crop={cw}:{ch}:{cols[0]}:{rows[0]},'
            data = run(path, f'format=gbrap,premultiply=inplace=1,{crop}scale=-1:{h}:flags=area,format=bgra')
            w = len(data) // 4 // h
            assert w and w * h * 4 == len(data), name
            return name, w, h, data
        with ThreadPoolExecutor(8) as pool:
            made = mine + list(pool.map(picture, jobs))
    if font:                                    # (without it the game takes one of Windows')
        made.append(('font', 0, 0, font))
    with open(os.path.join(out or folder, 'bracket.bin'), 'wb') as g:
        g.write(b'BRKT' + struct.pack('<I', len(made)))
        for name, w, h, data in made:
            g.write(struct.pack('<16s3I', name.encode(), w, h, len(data)) + data)
        print(f'bracket.bin: {len(made)} files, {g.tell() / 1e6:.1f} MB')


if __name__ == '__main__':
    main(*sys.argv[1:])
