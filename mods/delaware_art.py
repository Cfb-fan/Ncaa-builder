"""Pictures for Delaware (mods/delaware.py): paints mods/delaware_src out of pictures that are in the mod already.

usage: python mods/delaware_art.py <folder of the mod, as add_fcs.py's>

There is no texture pack for this school. The helmet is Michigan's, which has the same wings, in Delaware's blue and gold; jerseys, pants
and field are Western Kentucky's in other colours, with the logo library's Blue Hen. Needs ffmpeg and logo.dds in delaware_src
(entry 140 of the library). A pack's own pictures under the same names can replace them.
"""
import glob
import os
import sys

import jacksonville_art as art
from add_fcs import Source
from jacksonville_art import pack, pixels, put, save, text

OUT = os.path.join(art.ART, 'delaware_src')
BLUE, GOLD, WHITE = (0, 83, 159), (255, 206, 0), (240, 240, 240)
NAMES = ('DELAWARE', 'BLUE HENS')


class Addon:
    """A package of the mod's add-ons, which are files of their own."""
    def __init__(self, folder, name):
        self.file, = glob.glob(os.path.join(folder, 'dlc', '*', 'Content', name + '_BIG.ast'))

    def read(self, _):
        with open(self.file, 'rb') as f:
            return f.read()


def redden(px, colour, cloth=None):
    """What is red becomes colour, as light or dark as it was; what has no colour is dyed cloth."""
    for o in range(0, len(px), 4):
        r, g, b = px[o:o + 3]
        low = min(g, b)
        s = min(1, max(0, r - max(g, b)) / 190)
        if s < .06:
            s = 0
        if s or cloth:
            base = [low * c / 238 for c in cloth] if cloth else (low, low, low)
            px[o:o + 3] = bytes(min(255, int(base[k] * (1 - s) + colour[k] * s)) for k in range(3))
    return px


def recoloured(pic, colour, cloth=None):
    """The picture as a file again, for the functions of the other school."""
    px, w, h = pixels(pic)
    save('_new.dds', redden(px, colour, cloth), w, h, pic)
    name = os.path.join(art.OUT, '_new.dds')
    with open(name, 'rb') as f:
        d = f.read()
    os.remove(name)
    return d


def helmet(pic):
    px, w, h = pixels(pic)
    for o in range(0, len(px), 4):
        r, g, b, a = px[o:o + 4]
        if min(r, g, b) > 120:          # the small print stays
            continue
        t = min(1, max(0, (r - b) / 235))
        px[o:o + 3] = bytes(int(BLUE[k] * (1 - t) + GOLD[k] * t) for k in range(3))
    for y in range(405, 465):           # their letter at the back
        for x in range(474, 552):
            px[(y * w + x) * 4:(y * w + x) * 4 + 4] = bytes((*BLUE, 255))
    put(px, w, h, text(NAMES[0], 160, 50, 34, WHITE), 160, 50, 512 - 80, 325, 0)
    put(px, w, h, text(NAMES[1], 160, 60, 34, WHITE), 160, 60, 512 - 80, 414, 0)
    save('helmet.dds', px, w, h, pic)


def hen():
    """The emblem where the other school's is in its picture, so that the same functions can cut it out."""
    with open(os.path.join(art.OUT, 'logo.dds'), 'rb') as f:
        px, w, h = pixels(f.read())
    xs = [x for x in range(w) if any(px[(y * w + x) * 4 + 3] > 40 for y in range(h))]
    ys = [y for y in range(h) if any(px[(y * w + x) * 4 + 3] > 40 for x in range(w))]
    x0, y0, bw, bh = xs[0], ys[0], xs[-1] - xs[0] + 1, ys[-1] - ys[0] + 1
    k = min(350 / bw, 226 / bh)
    nw, nh = int(bw * k), int(bh * k)
    # colours without their see-through part, which would leave a rim when made smaller
    return art.ffmpeg([(px, w, h)], f'[0:v]crop={bw}:{bh}:{x0}:{y0},premultiply=inplace=1,scale={nw}:{nh}:flags=area,unpremultiply=inplace=1,'
                      f'pad=512:512:{80 + (352 - nw) // 2}:{143 + (228 - nh) // 2}:black@0', 512, 512), 512, 512


def main(folder):
    art.OUT = OUT
    ig = Source(folder, 'qkl_fe2ig.ast')
    logo = hen()
    pick = lambda pics, end: next(v for k, v in pics.items() if k.endswith(end) and not (end == 'HELMETBAKED_COL' and 'RIDDELL' in k))
    for src, name, letters in (('RED', 'blue', GOLD), ('WHITE', 'white', BLUE)):
        p = pack(ig, 'WKENTU_JERSEY_2009_' + src)
        art.jersey(recoloured(pick(p, '_JERSEYBAKED_COL'), BLUE), logo, name + '_jersey.dds', letters, BLUE, NAMES[0])
        for end, what in (('NUMS_DECAL', '_numbers.dds'), ('NAME_DECAL', '_letters.dds')):
            pic = pick(p, end)
            px, w, h = pixels(pic)
            save(name + what, redden(px, BLUE), w, h, pic)
    helmet(pick(pack(Addon(folder, 'MICHIG_HELMET_2022_BLUE'), 'MICHIG_HELMET_2022_BLUE'), 'HELMETBAKED_COL'))
    art.bumper(pick(pack(ig, 'BUFFAL_HELMET_2007_BLUE'), 'RIDDELLBAKED_COL'), 'bumper.dds', BLUE, WHITE, NAMES)
    stripes = pick(pack(ig, 'GEORGA_PANTSX_2012_RED'), 'PANTSBAKED_COL')
    plain = pack(ig, 'WKENTU_PANTSX_2011_WHITE')
    for name, cloth, mark, middle, sides in (('gold', GOLD, BLUE, WHITE, BLUE), ('white', None, BLUE, GOLD, BLUE), ('blue', BLUE, WHITE, WHITE, GOLD)):
        art.pants(recoloured(pick(plain, 'PANTSBAKED_COL'), mark, cloth), stripes, logo, name + '_pants.dds', middle, sides)
    art.smooth_hip(pick(plain, 'PANTSBAKED_NORM'), 'pants_relief.dds')
    art.field(pick(pack(ig, 'WKENTU_FIELD'), 'FIELD_COL'), logo, NAMES, (0, 74, 146), (240, 196, 20), (14, 30, 66))
    art.signs({k: v for k, v in pack(ig, 'OHIOXXSTADIUM').items() if 'STAIRS' in k or 'LAM_COL' in k}, lambda g, low: (low, (g + low) // 2, g))


if __name__ == '__main__':
    main(sys.argv[1])
