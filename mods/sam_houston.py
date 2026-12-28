"""Uniforms, field and stadium of Sam Houston (id 175, code SAMHOU) for mods/add_fcs.py, out of two texture packs for the game.

The packs (one of single textures, one for the PS3 version that puts Sam Houston in Army's place and repaints Eastern Michigan's
stadium) are not in git; the files used from them are in sam_houston_src. Here the school gets packages of its own: copies of
packages of the Xbox 360 game under new names of the same length, with the packs' pictures in them. Army and Eastern Michigan
stay as they are. Without sam_houston_src the school is the one
liberty_sacramento.py has painted.
"""
import os

from school_pack import ARMY, JERSEY, School
from xpr2 import dds_info

# new package: (package it is a copy of, {end of a file's name: picture}). A picture is a .dds, or a pack's package and the end of the name in it.
A, B, C = 'ARMYXX_JERSEY_2013_BLACK', 'ARMYXX_JERSEY_2013_WHITE', 'IDAHOX_PANTSX_2007_WHITE'
PARTS = {
    'SAMHOU_JERSEY_2013_ORANG': (A, {e: ('orange_jersey.ast', e) for e in JERSEY}),
    'SAMHOU_JERSEY_2013_WHITE': (B, {e: ('white_jersey.ast', e) for e in JERSEY}),
    'SAMHOU_JERSEY_2013_GREYX': (A, {'NUMS_DECAL': 'grey_numbers.dds', 'NAME_DECAL': ('orange_jersey.ast', 'NAME_DECAL'), 'BAKED_COL': 'grey_jersey.dds'}),
    'SAMHOU_HELMET_2013_ORAN': ('ARMYXX_HELMET_2013_GOLD', {'HELMETBAKED_COL': ('orange_helmet.ast', 'HELMETBAKED_COL'), 'RIDDELLBAKED_COL': 'bumper.dds'}),
    'SAMHOU_HELMET_2013_WHIT': ('ARMYXX_HELMET_2013_GOLD', {'HELMETBAKED_COL': 'white_helmet.dds', 'RIDDELLBAKED_COL': 'bumper.dds'}),
    'SAMHOU_HELMET_2013_BKATS': ('CMICHI_HELMET_2013_BLACK', {'HELMETBAKED_COL': ('bearkat_helmet.ast', 'HELMETBAKED_COL'), 'RIDDELLBAKED_COL': 'bumper.dds'}),
    'SAMHOU_PANTSX_2013_ORAN': ('ARMYXX_PANTSX_2013_GOLD', {'PANTSBAKED_COL': ('orange_pants.ast', 'PANTSBAKED_COL')}),
    'SAMHOU_PANTSX_2007_WHITE': (C, {'PANTSBAKED_COL': ('white_pants.ast', 'PANTSBAKED_COL')}),
    'SAMHOU_PANTSX_2007_GREYX': (C, {'PANTSBAKED_COL': 'grey_pants.dds'}),
}
# the uniform screen: part, look, shade, package, sets it belongs to
SETS = ('Home', 'Away', 'Alt #1', 'Alt #2')
LIST = [('helmet', 'Orange', '', 'SAMHOU_HELMET_2013_ORAN', (0, 1)), ('helmet', 'White', '', 'SAMHOU_HELMET_2013_WHIT', (2,)),
        ('helmet', 'Bearkat', '', 'SAMHOU_HELMET_2013_BKATS', (3,)),
        ('jersey', 'Orange', 'dark', 'SAMHOU_JERSEY_2013_ORANG', (0, 3)), ('jersey', 'White', 'light', 'SAMHOU_JERSEY_2013_WHITE', (1,)),
        ('jersey', 'Grey', 'dark', 'SAMHOU_JERSEY_2013_GREYX', (2,)),
        ('pants', 'Orange', '', 'SAMHOU_PANTSX_2013_ORAN', (0,)), ('pants', 'White', '', 'SAMHOU_PANTSX_2007_WHITE', (1, 3)),
        ('pants', 'Grey', '', 'SAMHOU_PANTSX_2007_GREYX', (2,))]
# repainted in the pack's copy of Eastern Michigan's stadium; all its other pictures are the game's
SIGNS = ('EMICH_FIELDWALL_01_COL', 'EMICH_FIELDWALL_02_COL', 'EMICHCARD01_TRAN', 'BANNER01_COL', 'SCOREBOARD_01_COL')


def _helmet(d):
    """The white helmet was painted over Bowling Green's: that school's name on the bumpers and its falcon in the shine (alpha).
    Shine from nowhere, and the bumpers from the orange helmet, which has the same layout."""
    other = SCHOOL.picture(('orange_helmet.ast', 'HELMETBAKED_COL'))
    kind, w, h, _, off, _ = dds_info(d)
    assert dds_info(other)[:3] == (kind, w, h) == ('DXT5', 2048, 1024)
    out = bytearray(d)
    for y in range(h // 4):
        for x in range(w // 4):
            o = off + (y * (w // 4) + x) * 16
            if 0.33 < x / (w // 4) < 0.675 and y / (h // 4) > 0.6:
                p = dds_info(other)[4] + (y * (w // 4) + x) * 16
                out[o:o + 16] = other[p:p + 16]
            else:
                out[o:o + 8] = b'\xff\xff' + bytes(6)
    return bytes(out)


SCHOOL = School(
    175, 'SAMHOU', 226, 'sam_houston_src', ('EMICHI', 25), PARTS, SETS, LIST, {x[3]: ARMY for x in LIST if x[0] == 'jersey'},
    {n: ('stadium.ast', n) for n in SIGNS},
    # Bowers Stadium: Eastern Michigan's is about as small
    dict(TDNA='Sam Houston', SNAM='Bowers Stadium', SCIT='Huntsville', SCAP=14000, STAT=42, WCLC='42', SLAT=30.714, SLON=95.542,
         SCYD=70, SCUL=14000, SCLL=7000, SCML=7000),
    fix={'white_helmet.dds': _helmet}, number_of={'ARMYXX_HELMET': (A, 'SAMHOU_JERSEY_2013_ORANG')})

PACK = os.path.exists(os.path.join(SCHOOL.src, 'orange_jersey.ast'))
if not PACK:           # no texture pack: the painted one
    from liberty_sacramento import SAM_HOUSTON as SCHOOL  # noqa: F401
