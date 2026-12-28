"""Pictures for Liberty and Sacramento State (mods/liberty_sacramento.py): paints mods/liberty_src and mods/sacramento_src.

usage: python mods/liberty_sacramento_art.py <folder of the mod, as add_fcs.py's> [<folder to paint> ...]     e.g. sam_houston_src

There are no texture packs for these schools. Helmets of one colour with the logo library's emblem; jerseys, pants and field are Western
Kentucky's in other colours. Our own design, not the schools' real uniforms. Needs ffmpeg and logo.dds in both folders (entries 157 and
173 of the library). A pack's own pictures under the same names can replace them.
Sam Houston and Kennesaw State are here for those who don't have the texture packs of sam_houston.py and kennesaw.py (entries 175 and 156).
"""
import os
import struct
import sys

import delaware_art as dye
import jacksonville_art as art
from add_fcs import Source
from jacksonville_art import pack, pixels, save

WHITE = (240, 240, 240)
NAVY, RED = (10, 37, 78), (176, 24, 36)
GREEN, GOLD = (4, 74, 50), (196, 178, 118)
ORANGE, BLACK, YELLOW = (254, 80, 0), (26, 26, 26), (253, 187, 48)
# jerseys: old one, name, its colour, colour of the school's name. helmets: old one, name, shell, bumper, bumper's words, small parts kept.
# pants: name, colour of the marks, cloth (None: white), middle stripe, side stripes. league: Western
# Kentucky's Conference USA marks stay. field: end zones, letters, their edge
LOOKS = {
    'liberty_src': dict(
        words=('LIBERTY', 'FLAMES'), league=True,
        jerseys=[('RED', 'navy', NAVY, WHITE), ('WHITE', 'white', NAVY, NAVY), ('RED', 'red', RED, WHITE)],
        helmets=[('WKENTU_HELMET_2011_WHITE', 'white', WHITE, NAVY, WHITE, True), ('BUFFAL_HELMET_2007_BLUE', 'navy', NAVY, RED, WHITE, False)],
        pants=[('white', NAVY, None, RED, NAVY), ('navy', WHITE, NAVY, RED, WHITE)],
        field=((14, 42, 88), (228, 230, 232), (150, 20, 32)),
        signs=lambda g, low: (low, (g + 5 * low) // 6, (2 * g + low) // 3)),
    'sacramento_src': dict(
        words=('SAC STATE', 'HORNETS'), league=False,
        jerseys=[('RED', 'green', GREEN, WHITE), ('WHITE', 'white', GREEN, GREEN)],
        helmets=[('COLOST_HELMET_2007_GREEN', 'green', GREEN, WHITE, GREEN, False), ('WKENTU_HELMET_2011_WHITE', 'white', WHITE, GREEN, WHITE, True)],
        pants=[('gold', GREEN, GOLD, WHITE, GREEN), ('green', WHITE, GREEN, GOLD, WHITE), ('white', GREEN, None, GOLD, GREEN)],
        field=((6, 78, 52), (228, 230, 222), (24, 34, 28)),
        signs=None),
    'sam_houston_src': dict(
        words=('SAM HOUSTON', 'BEARKATS'), league=True,
        jerseys=[('RED', 'orange', ORANGE, WHITE), ('WHITE', 'white', ORANGE, ORANGE)],
        helmets=[('NCSTAT_HELMET_2012_RED', 'orange', ORANGE, WHITE, ORANGE, False), ('WKENTU_HELMET_2011_WHITE', 'white', WHITE, ORANGE, WHITE, True)],
        pants=[('white', ORANGE, None, ORANGE, BLACK), ('orange', WHITE, ORANGE, WHITE, BLACK)],
        field=((206, 74, 14), (232, 232, 226), (36, 32, 30)),
        signs=lambda g, low: (g, (g + 2 * low) // 3, low)),
    'kennesaw_src': dict(
        words=('KENNESAW', 'OWLS'), league=True,
        jerseys=[('RED', 'black', BLACK, YELLOW), ('WHITE', 'white', BLACK, BLACK), ('RED', 'gold', YELLOW, BLACK)],
        helmets=[('MISSOU_HELMET_2013_BLACK', 'black', BLACK, YELLOW, BLACK, False), ('WKENTU_HELMET_2011_WHITE', 'gold', YELLOW, BLACK, YELLOW, True)],
        pants=[('white', BLACK, None, YELLOW, BLACK), ('black', YELLOW, BLACK, YELLOW, WHITE), ('gold', BLACK, YELLOW, BLACK, WHITE)],
        field=((30, 29, 28), (240, 182, 52), (12, 12, 12)),
        signs=lambda g, low: (g, (3 * g + low) // 4, low)),
}


def without(pic, jersey):
    """The picture as a file without the mark of Conference USA: cloth between its two sides, or the grass beside it."""
    px, w, h = pixels(pic)
    at = lambda x, y: (y * w + x) * 4
    if jersey:
        for y in range(1562, 1594):
            for x in range(331, 437):
                t = (x - 330) / 107
                px[at(x, y):at(x, y) + 3] = bytes(int(px[at(330, y) + k] * (1 - t) + px[at(437, y) + k] * t) for k in range(3))
    else:
        for x0, y0, y1, step in ((780, 512, 666, -40), (371, 1250, 1405, 40)):
            for y in range(y0, y1):
                px[at(x0, y):at(x0 + 38, y)] = px[at(x0 + step, y):at(x0 + step + 38, y)]
    save('_new.dds', px, w, h, pic)
    name = os.path.join(art.OUT, '_new.dds')
    with open(name, 'rb') as f:
        d = f.read()
    os.remove(name)
    return d


def on(shell, logo):
    """The emblem for a helmet: in white if it would have the helmet's own colour."""
    px, *more = logo
    seen = [o for o in range(0, len(px), 4) if px[o + 3] > 200]
    if sum(abs(sum(px[o + k] for o in seen) / len(seen) - shell[k]) for k in range(3)) > 150:
        return logo
    px = bytearray(px)
    for o in range(0, len(px), 4):
        px[o:o + 3] = bytes(WHITE)
    return px, *more


def unpressed(relief):
    """The jersey's relief map without that mark's letters: the plain cloth 40 rows further down, block for block."""
    assert relief[84:88] == b'DXT1' and struct.unpack_from('<2I', relief, 12) == (1024, 512)
    out = bytearray(relief)
    for y in range(780 // 4, 800 // 4):
        o, n = 128 + (y * 128 + 168 // 4) * 8, 56 // 4 * 8
        out[o:o + n] = relief[o + 10 * 128 * 8:o + 10 * 128 * 8 + n]
    return bytes(out)


def main(folder, *only):
    ig = Source(folder, 'qkl_fe2ig.ast')
    pick = lambda pics, end: next(v for k, v in pics.items() if k.endswith(end) and not (end == 'HELMETBAKED_COL' and 'RIDDELL' in k))
    stripes = pick(pack(ig, 'GEORGA_PANTSX_2012_RED'), 'PANTSBAKED_COL')
    plain = pack(ig, 'WKENTU_PANTSX_2011_WHITE')
    for out in only or ('liberty_src', 'sacramento_src'):
        look = LOOKS[out]
        art.OUT = os.path.join(art.ART, out)
        words, logo = look['words'], dye.hen()
        for old, name, colour, letters in look['jerseys']:
            p = pack(ig, 'WKENTU_JERSEY_2009_' + old)
            cloth = dye.recoloured(pick(p, '_JERSEYBAKED_COL'), colour)
            art.jersey(cloth if look['league'] else without(cloth, True), logo, name + '_jersey.dds', letters, colour, words[0])
            if not look['league']:
                with open(os.path.join(art.OUT, 'jersey_relief.dds'), 'wb') as f:       # (the same for both)
                    f.write(unpressed(pick(p, '_JERSEYBAKED_NORM')))
            for end, what in (('NUMS_DECAL', '_numbers.dds'), ('NAME_DECAL', '_letters.dds')):
                pic = pick(p, end)
                px, w, h = pixels(pic)
                save(name + what, dye.redden(px, colour), w, h, pic)
        for old, name, shell, bumper, letters, strip in look['helmets']:
            p = pack(ig, old)
            art.helmet(pick(p, 'HELMETBAKED_COL'), on(shell, logo), name + '_helmet.dds', shell, bumper, letters, strip, words)
            art.bumper(pick(p, 'RIDDELLBAKED_COL'), name + '_bumper.dds', bumper, letters, words)
        for name, mark, cloth, middle, sides in look['pants']:
            art.pants(dye.recoloured(pick(plain, 'PANTSBAKED_COL'), mark, cloth), stripes, logo, name + '_pants.dds', middle, sides)
        art.smooth_hip(pick(plain, 'PANTSBAKED_NORM'), 'pants_relief.dds')
        grass = pick(pack(ig, 'WKENTU_FIELD'), 'FIELD_COL')
        art.field(grass if look['league'] else without(grass, False), logo, words, *look['field'])
        if look['signs']:
            art.signs({k: v for k, v in pack(ig, 'OHIOXXSTADIUM').items() if 'STAIRS' in k or 'LAM_COL' in k}, look['signs'])


if __name__ == '__main__':
    main(*sys.argv[1:])
