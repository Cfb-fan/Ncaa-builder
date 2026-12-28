"""Uniforms, field and stadium of Jacksonville State (id 177, code JAXSTX) for mods/add_fcs.py.

There is no texture pack for this school: mods/jacksonville_art.py paints jacksonville_src (not in git) out of pictures of the mod.
AmFirst Stadium is Ohio's Peden Stadium, a small one without a track or signs of its school, with its green paint in red.
"""
from school_pack import School

RED, WHITE, BLACK = 'WKENTU_JERSEY_2009_RED', 'WKENTU_JERSEY_2009_WHITE', 'WKENTU_JERSEY_2010_BLACK'


def _jersey(old, name):
    return old, {'JERSEYBAKED_COL': name + '_jersey.dds'}       # numbers and names are Western Kentucky's: red, white and black as well


def _helmet(old, name):
    return old, {'HELMETBAKED_COL': name + '_helmet.dds', 'RIDDELLBAKED_COL': name + '_bumper.dds'}


def _pants(old, name):
    return 'WKENTU_PANTSX_2011_' + old, {'PANTSBAKED_COL': name + '_pants.dds', 'PANTSBAKED_NORM': name + '_pants_relief.dds'}


# numbers a little lower than Western Kentucky's, below the school's name
PLACE = ('1', '-0.1440000087,0.2099999934,0.0700000003,0.03500000015')
PARTS = {
    'JAXSTX_JERSEY_2026_RED': _jersey(RED, 'red'),
    'JAXSTX_JERSEY_2026_WHITE': _jersey(WHITE, 'white'),
    'JAXSTX_JERSEY_2026_BLACK': _jersey(BLACK, 'black'),
    'JAXSTX_HELMET_2026_RED': _helmet('NCSTAT_HELMET_2012_RED', 'red'),
    'JAXSTX_HELMET_2026_WHITE': _helmet('WKENTU_HELMET_2011_WHITE', 'white'),
    'JAXSTX_HELMET_2026_BLACK': _helmet('MISSOU_HELMET_2013_BLACK', 'black'),
    'JAXSTX_PANTSX_2026_SCARLT': _pants('SILVER', 'red'),
    'JAXSTX_PANTSX_2026_WHITE': _pants('WHITE', 'white'),
    'JAXSTX_PANTSX_2026_BLK': _pants('RED', 'black'),
}
SETS = ('Home', 'Away', 'Alt #1', 'Alt #2', 'Alt #3')       # red with white pants, white with red, all black, all red, all white
LIST = [('helmet', 'Red', '', 'JAXSTX_HELMET_2026_RED', (0, 1, 3)), ('helmet', 'White', '', 'JAXSTX_HELMET_2026_WHITE', (4,)),
        ('helmet', 'Black', '', 'JAXSTX_HELMET_2026_BLACK', (2,)),
        ('jersey', 'Red', 'dark', 'JAXSTX_JERSEY_2026_RED', (0, 3)), ('jersey', 'White', 'light', 'JAXSTX_JERSEY_2026_WHITE', (1, 4)),
        ('jersey', 'Black', 'dark', 'JAXSTX_JERSEY_2026_BLACK', (2,)),
        ('pants', 'White', '', 'JAXSTX_PANTSX_2026_WHITE', (0, 4)), ('pants', 'Red', '', 'JAXSTX_PANTSX_2026_SCARLT', (1, 3)),
        ('pants', 'Black', '', 'JAXSTX_PANTSX_2026_BLK', (2,)),
        ('gloves', 'White', '', 'AIRFOR_GLOVES_2013_BLUE', (1, 4)), ('gloves', 'Black', '', 'ARMYXX_GLOVES_2013_GOLD', (0, 2, 3))]

SCHOOL = School(
    177, 'JAXSTX', 229, 'jacksonville_src', ('OHIOXX', 68), PARTS, SETS, LIST,
    {x[3]: PLACE for x in LIST if x[0] == 'jersey'},
    {'STAIRS_COLOR_COL_COL': 'stairs.dds', 'LAM_COL': 'door.dds'},
    dict(TDNA='Jacksonville State', SNAM='AmFirst Stadium', SCIT='Jacksonville', SCAP=22500, STAT=0, WCLC='0', SLAT=33.820, SLON=85.766,
         SCYD=31, SCUL=22500, SCLL=11250, SCML=11250))
