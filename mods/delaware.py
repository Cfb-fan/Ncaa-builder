"""Uniforms, field and stadium of Delaware (id 178, code DELAWR) for mods/add_fcs.py.

There is no texture pack for this school: mods/delaware_art.py paints delaware_src (not in git) out of pictures of the mod.
Delaware Stadium is Ohio's Peden Stadium, a small one without a track or signs of its school, with its green paint in blue.
"""
from jacksonville import PLACE
from school_pack import School


def _jersey(old, name):
    return 'WKENTU_JERSEY_2009_' + old, {'JERSEYBAKED_COL': name + '_jersey.dds', 'NUMS_DECAL': name + '_numbers.dds', 'NAME_DECAL': name + '_letters.dds'}


def _pants(old, name):          # (all three are painted from the white ones)
    return 'WKENTU_PANTSX_2011_' + old, {'PANTSBAKED_COL': name + '_pants.dds', 'PANTSBAKED_NORM': 'pants_relief.dds'}


PARTS = {
    'DELAWR_JERSEY_2026_BLU': _jersey('RED', 'blue'),
    'DELAWR_JERSEY_2026_WHITE': _jersey('WHITE', 'white'),
    'DELAWR_HELMET_2026_BLUE': ('BUFFAL_HELMET_2007_BLUE', {'HELMETBAKED_COL': 'helmet.dds', 'RIDDELLBAKED_COL': 'bumper.dds'}),
    'DELAWR_PANTSX_2026_YELLOW': _pants('SILVER', 'gold'),
    'DELAWR_PANTSX_2026_WHITE': _pants('WHITE', 'white'),
    'DELAWR_PANTSX_2026_BLU': _pants('RED', 'blue'),
}
SETS = ('Home', 'Away', 'Alt #1', 'Alt #2', 'Alt #3')       # blue with gold pants, white with gold, all blue, white with blue, all white
LIST = [('helmet', 'Blue', '', 'DELAWR_HELMET_2026_BLUE', (0, 1, 2, 3, 4)),
        ('jersey', 'Blue', 'dark', 'DELAWR_JERSEY_2026_BLU', (0, 2)), ('jersey', 'White', 'light', 'DELAWR_JERSEY_2026_WHITE', (1, 3, 4)),
        ('pants', 'Gold', '', 'DELAWR_PANTSX_2026_YELLOW', (0, 1)), ('pants', 'Blue', '', 'DELAWR_PANTSX_2026_BLU', (2, 3)),
        ('pants', 'White', '', 'DELAWR_PANTSX_2026_WHITE', (4,)),
        ('gloves', 'White', '', 'AIRFOR_GLOVES_2013_BLUE', (0, 1, 2, 3, 4))]

SCHOOL = School(
    178, 'DELAWR', 230, 'delaware_src', ('OHIOXX', 68), PARTS, SETS, LIST,
    {x[3]: PLACE for x in LIST if x[0] == 'jersey'},
    {'STAIRS_COLOR_COL_COL': 'stairs.dds', 'LAM_COL': 'door.dds'},
    dict(TDNA='Delaware', SNAM='Delaware Stadium', SCIT='Newark', SCAP=18500, STAT=7, WCLC='0', SLAT=39.661, SLON=75.749,
         SCYD=258, SCUL=18500, SCLL=9250, SCML=9250))
