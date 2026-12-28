"""Black and gold signs for Kennesaw State's small stadium, out of the texture pack's own lettering and owl and the school's logo.

  main(folder of the mod, folder of the pack: kennesaw_src with _bumper.dds and _owl.dds) writes wall_1, wall_2, card, banner and scoreboard .dds
  into that folder. Needs ffmpeg. The copied stadium is Eastern Michigan's (kennesaw.py); its scoreboard loses the green.
"""
import os
import struct
import subprocess
import tempfile

import jacksonville_art as art
from add_fcs import LOGO_LIBRARY, Source
from fcs_schools_art import logo_dds

LOGO, GOLD, GREY = 156, '0xfdb913', '0xDCDBDD'
FONT = os.path.join(os.environ.get('WINDIR', 'C:\\Windows'), 'Fonts', 'timesbd.ttf').replace('\\', '/').replace(':', '\\:')


def ffmpeg(inputs, chain, w, h):
    args = ['ffmpeg', '-hide_banner', '-loglevel', 'error']
    for i in inputs:
        args += i if isinstance(i, list) else ['-i', i]
    r = subprocess.run(args + ['-filter_complex', chain, '-frames:v', '1', '-f', 'rawvideo', '-pix_fmt', 'rgba', '-'], capture_output=True)
    assert len(r.stdout) == w * h * 4, r.stderr.decode()[-600:]
    return bytearray(r.stdout)


def dxt1(px, w, h, alpha):
    def q(c):
        return (c[0] * 31 + 127) // 255 << 11 | (c[1] * 63 + 127) // 255 << 5 | (c[2] * 31 + 127) // 255

    def u(v):
        return (v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31

    def far(a, b):
        return sum((a[k] - b[k]) ** 2 for k in range(3))
    out = bytearray()
    for y in range(0, h, 4):
        for x in range(0, w, 4):
            p = [tuple(px[((y + j) * w + x + i) * 4:((y + j) * w + x + i) * 4 + 4]) for j in range(4) for i in range(4)]
            solid = [c for c in p if not alpha or c[3] >= 128]
            if not solid:
                out += struct.pack('<HHI', 0, 0, 0xFFFFFFFF)
                continue
            a = max(solid, key=lambda c: far(c, solid[0]))
            b = max(solid, key=lambda c: far(c, a))
            a, b, three = q(a), q(b), len(solid) < 16
            if (a > b) == three:
                a, b = b, a
            if a == b:
                out += struct.pack('<HHI', a, b, sum((3 if c not in solid else 0) << 2 * i for i, c in enumerate(p)))
                continue
            m, n = u(a), u(b)
            row = [m, n] + ([tuple((i + j) // 2 for i, j in zip(m, n))] if three else
                            [tuple((2 * i + j) // 3 for i, j in zip(m, n)), tuple((i + 2 * j) // 3 for i, j in zip(m, n))])
            bits = 0
            for i, c in enumerate(p):
                bits |= (3 if alpha and c[3] < 128 else min(range(len(row)), key=lambda k: far(row[k], c))) << 2 * i
            out += struct.pack('<HHI', a, b, bits)
    return bytes(out)


def main(folder, pack):
    def save(name, px, w, h, alpha=False):
        head = bytearray(128)
        head[:4] = b'DDS '
        struct.pack_into('<7I', head, 4, 124, 0x1007, h, w, 0, 0, 1)
        struct.pack_into('<2I4s', head, 76, 32, 4, b'DXT1')
        with open(os.path.join(pack, name), 'wb') as f:
            f.write(bytes(head) + dxt1(px, w, h, alpha))

    def logo(i, size, name):
        return f'[{i}:v]scale={size}:{size}[{name}];'

    def words(i, y, high, w, h, name):          # lettering on the pack's white bumper
        return f'[{i}:v]format=rgba,colorkey=white:0.12:0.08,crop={"512" if high == 140 else "400"}:{high}:{0 if high == 140 else 56}:{y},scale={w}:{h}[{name}];'
    bumper, owl = (os.path.join(pack, n) for n in ('_bumper.dds', '_owl.dds'))
    wall = (f'color=c=0x141414:s=1024x128,format=rgba[b];color=c={GOLD}:s=1024x5[t];[b][t]overlay=0:0[b1];color=c={GOLD}:s=1024x5[t2];'
            '[b1][t2]overlay=0:123[b2];')
    with tempfile.TemporaryDirectory() as tmp:
        ks, board = os.path.join(tmp, 'logo.dds'), os.path.join(tmp, 'board.dds')
        with open(ks, 'wb') as f:
            f.write(logo_dds(Source(folder, 'qkl_interface.ast').read(LOGO_LIBRARY), LOGO))
        with open(board, 'wb') as f:
            f.write(art.pack(Source(folder, 'qkl_fe2ig.ast'), 'EMICHISTADIUM')['SCOREBOARD_01_COL'])
        save('wall_1.dds', ffmpeg(
            [bumper, bumper, ks, ks, bumper], wall + words(0, 50, 140, 420, 115, 'w') + logo(2, 130, 'k1') + logo(3, 130, 'k2') + words(1, 270, 220, 190, 104, 'o')
            + words(4, 270, 220, 190, 104, 'p') + '[b2][w]overlay=302:7[a];[a][k1]overlay=0:-1[c];[c][k2]overlay=894:-1[d];[d][o]overlay=121:12[e];[e][p]overlay=713:12',
            1024, 128), 1024, 128)
        save('wall_2.dds', ffmpeg(
            [bumper, ks, bumper, owl, owl], wall + words(0, 50, 140, 360, 98, 'w') + words(2, 50, 140, 360, 98, 'w2') + logo(1, 130, 'k')
            + '[b2][w]overlay=60:15[a];[a][w2]overlay=604:15[c];[c][k]overlay=447:-1', 1024, 128), 1024, 128)
        save('card.dds', ffmpeg([], f"color=c=black@0:s=1024x64,format=rgba,drawtext=text='KENNESAW STATE UNIVERSITY':fontfile='{FONT}':fontsize=54:"
                                'fontcolor=0x141414:x=(w-tw)/2:y=(h-th)/2', 1024, 64), 1024, 64, True)
        save('banner.dds', ffmpeg([ks], f'color=c={GREY}:s=128x128,format=rgba[b];[0:v]scale=126:126[k];[b][k]overlay=1:1', 128, 128), 128, 128)
        px = ffmpeg([board], '[0:v]format=rgba', 1024, 1024)
        for y in range(1024):
            for x in range(1024):
                o = (y * 1024 + x) * 4
                if (y < 222 and x < 950 or x < 490 and y < 440) and not (px[o + 1] > px[o] + 12 and px[o + 1] < 110):
                    continue
                if x >= 690 and 382 <= y <= 664:
                    px[o:o + 3] = bytes((220, 219, 221))
                else:
                    px[o:o + 3] = bytes((int(20 + 225 * max(0, min(1, (px[o + 1] - 74) / (235 - 74)))),)) * 3
        raw = os.path.join(tmp, 'board.raw')
        with open(raw, 'wb') as f:
            f.write(px)
        save('scoreboard.dds', ffmpeg(
            [['-f', 'rawvideo', '-pix_fmt', 'rgba', '-s', '1024x1024', '-i', raw], ks, ks],
            f'[0:v]drawbox=x=770:y=400:w=150:h=235:c={GREY}:t=fill[b];[1:v]scale=116:116[k];[2:v]scale=116:116[l];[b][k]overlay=782:398[c];[c][l]overlay=782:524',
            1024, 1024), 1024, 1024)
