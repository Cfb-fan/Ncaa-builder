"""Uniforms, gloves, field and stadium of Kennesaw State (id 176, code KENSAW) for mods/add_fcs.py, out of a texture pack for the PS3 version.

The pack is not in git; the files used from it are in kennesaw_src (see school_pack.py for how they get into the game). It has no
stadium, so Fifth Third Stadium is Eastern Michigan's, the smallest kind there is, with Kennesaw State's field and black and gold
signs made from the pack's logos. Its shoes have no counterpart in the Xbox 360 game and are left out.
"""
import os

from school_pack import CMICHI, JERSEY, School

RED, WHITE = 'CMICHI_JERSEY_2013_RED', 'CMICHI_JERSEY_2013_WHITE'     # numbers low enough for the words above them
HELMET, PANTS = 'MISSOU_HELMET_2013_BLACK', 'MISSOU_PANTSX_2013_BLACK'


def _jersey(old, name):
    return old, {e: (name + '.ast', e) for e in JERSEY}


def _helmet(picture):
    return HELMET, {'HELMETBAKED_COL': picture if picture.endswith('.dds') else (picture, 'HELMETBAKED_COL'),
                    'RIDDELLBAKED_COL': ('black_helmet.ast', 'RIDDELLBAKED_COL')}


def _pants(picture):
    return PANTS, {'PANTSBAKED_COL': picture if picture.endswith('.dds') else (picture, 'PANTSBAKED_COL')}


PARTS = {
    'KENSAW_JERSEY_2025_BLK': _jersey(RED, 'black_jersey_2025'),
    'KENSAW_JERSEY_2025_WNG': _jersey(RED, 'wings_jersey_2025'),
    'KENSAW_JERSEY_2025_WHITE': _jersey(WHITE, 'white_jersey_2025'),
    'KENSAW_JERSEY_2024_BLACK': _jersey(WHITE, 'black_jersey_2024'),
    'KENSAW_JERSEY_2024_WHITE': (WHITE, {**_jersey(WHITE, 'white_jersey_2024')[1], 'NUMS_DECAL': 'black_numbers.dds'}),     # its own are white on white
    'KENSAW_JERSEY_2024_GOLDX': _jersey(WHITE, 'gold_jersey_2024'),
    'KENSAW_JERSEY_2024_ALT': _jersey(RED, 'grey_jersey_2024'),
    'KENSAW_HELMET_2025_BLACK': _helmet('black_helmet.ast'),
    'KENSAW_HELMET_2024_GOLDX': _helmet('gold_helmet.ast'),
    'KENSAW_HELMET_2024_OWLSX': _helmet('owl_helmet.ast'),
    'KENSAW_HELMET_2024_WHITE': _helmet('white_helmet.dds'),
    'KENSAW_HELMET_2024_GREYX': _helmet('grey_helmet.dds'),
    'KENSAW_PANTSX_2025_BLACK': _pants('black_pants.ast'),
    'KENSAW_PANTSX_2024_WHITE': _pants('white_pants.ast'),
    'KENSAW_PANTSX_2024_GOLDX': _pants('gold_pants.ast'),
    'KENSAW_PANTSX_2024_GREYX': _pants('grey_pants.dds'),
    'KENSAW_PANTSX_2024_TREAD': _pants('treads_pants.ast'),
    'KENSAW_GLOVES_2013_YELLOW': ('MISSOU_GLOVES_2013_YELLOW', {'GLOVESBAKED_COL': ('gloves.ast', 'GLOVESBAKED_COL')}),
}
SETS = ('Home', 'Away', 'Alt #1', 'Alt #2', 'Alt #3')       # black, white, gold, grey, black with owl eyes
LIST = [('helmet', 'Black', '', 'KENSAW_HELMET_2025_BLACK', (0, 1)), ('helmet', 'Gold', '', 'KENSAW_HELMET_2024_GOLDX', (2,)),
        ('helmet', 'Grey', '', 'KENSAW_HELMET_2024_GREYX', (3,)), ('helmet', 'Owl Eyes', '', 'KENSAW_HELMET_2024_OWLSX', (4,)),
        ('helmet', 'White', '', 'KENSAW_HELMET_2024_WHITE', ()),
        ('jersey', '2025 Black', 'dark', 'KENSAW_JERSEY_2025_BLK', (0,)), ('jersey', '2025 White', 'light', 'KENSAW_JERSEY_2025_WHITE', (1,)),
        ('jersey', 'Gold', 'dark', 'KENSAW_JERSEY_2024_GOLDX', (2,)), ('jersey', 'Grey', 'dark', 'KENSAW_JERSEY_2024_ALT', (3,)),
        ('jersey', 'Gold Wings', 'dark', 'KENSAW_JERSEY_2025_WNG', (4,)), ('jersey', '2024 Black', 'dark', 'KENSAW_JERSEY_2024_BLACK', ()),
        ('jersey', '2024 White', 'light', 'KENSAW_JERSEY_2024_WHITE', ()),
        ('pants', 'Black', '', 'KENSAW_PANTSX_2025_BLACK', (0,)), ('pants', 'White', '', 'KENSAW_PANTSX_2024_WHITE', (1,)),
        ('pants', 'Gold', '', 'KENSAW_PANTSX_2024_GOLDX', (2,)), ('pants', 'Grey', '', 'KENSAW_PANTSX_2024_GREYX', (3,)),
        ('pants', 'Tire Treads', '', 'KENSAW_PANTSX_2024_TREAD', (4,)),
        ('gloves', 'Black/Gold', '', 'KENSAW_GLOVES_2013_YELLOW', (0, 1, 2, 3, 4))]

SCHOOL = School(
    176, 'KENSAW', 228, 'kennesaw_src', ('EMICHI', 25), PARTS, SETS, LIST,
    {x[3]: CMICHI for x in LIST if x[0] == 'jersey'},
    {'EMICH_FIELDWALL_01_COL': 'wall_1.dds', 'EMICH_FIELDWALL_02_COL': 'wall_2.dds', 'EMICHCARD01_TRAN': 'card.dds', 'BANNER01_COL': 'banner.dds',
     'SCOREBOARD_01_COL': 'scoreboard.dds'},
    dict(TDNA='Kennesaw State', SNAM='Fifth Third Stadium', SCIT='Kennesaw', SCAP=10200, STAT=9, WCLC='9', SLAT=34.029, SLON=84.568,
         SCYD=276, SCUL=10200, SCLL=5100, SCML=5100))

PACK = os.path.exists(os.path.join(SCHOOL.src, 'black_helmet.ast'))
if not PACK:           # no texture pack: the painted one
    from liberty_sacramento import KENNESAW as SCHOOL  # noqa: F401
