"""Uniforms, fields and stadiums of Liberty (id 183, code LIBRTY) and Sacramento State (id 184, code SACSTA) for mods/add_fcs.py.

Neither school was in the game and there are no texture packs: mods/liberty_sacramento_art.py paints liberty_src and sacramento_src
(not in git) out of pictures of the mod. Both stadiums are Ohio's Peden Stadium, a small one without a track or signs of its school:
Williams Stadium with its green paint in navy, Hornet Stadium as it is.

Sam Houston and Kennesaw State here are for those who don't have the texture packs sam_houston.py and kennesaw.py are made for.
"""
from jacksonville import PLACE
from school_pack import School


def _jersey(old, name, **more):
    return 'WKENTU_JERSEY_2009_' + old, {**more, 'JERSEYBAKED_COL': name + '_jersey.dds', 'NUMS_DECAL': name + '_numbers.dds', 'NAME_DECAL': name + '_letters.dds'}


def _helmet(old, name):
    return old, {'HELMETBAKED_COL': name + '_helmet.dds', 'RIDDELLBAKED_COL': name + '_bumper.dds'}


def _pants(old, name):          # (all are painted from the white ones)
    return 'WKENTU_PANTSX_2011_' + old, {'PANTSBAKED_COL': name + '_pants.dds', 'PANTSBAKED_NORM': 'pants_relief.dds'}


SETS = ('Home', 'Away', 'Alt #1', 'Alt #2', 'Alt #3')
GLOVES = ('gloves', 'White', '', 'AIRFOR_GLOVES_2013_BLUE', (0, 1, 2, 3, 4))
OHIO = ('OHIOXX', 68)

# navy with white pants, white with navy, all navy, red with white pants, all white
_L = [('helmet', 'White', '', 'LIBRTY_HELMET_2026_WHITE', (0, 1, 3, 4)), ('helmet', 'Navy', '', 'LIBRTY_HELMET_2026_BLUE', (2,)),
      ('jersey', 'Navy', 'dark', 'LIBRTY_JERSEY_2026_BLU', (0, 2)), ('jersey', 'White', 'light', 'LIBRTY_JERSEY_2026_WHITE', (1, 4)),
      ('jersey', 'Red', 'dark', 'LIBRTY_JERSEY_2027_RED', (3,)),
      ('pants', 'White', '', 'LIBRTY_PANTSX_2026_WHITE', (0, 3, 4)), ('pants', 'Navy', '', 'LIBRTY_PANTSX_2026_BLU', (1, 2)), GLOVES]
LIBERTY = School(
    183, 'LIBRTY', 234, 'liberty_src', OHIO,
    {'LIBRTY_JERSEY_2026_BLU': _jersey('RED', 'navy'), 'LIBRTY_JERSEY_2026_WHITE': _jersey('WHITE', 'white'),
     'LIBRTY_JERSEY_2027_RED': _jersey('RED', 'red'),
     'LIBRTY_HELMET_2026_WHITE': _helmet('WKENTU_HELMET_2011_WHITE', 'white'), 'LIBRTY_HELMET_2026_BLUE': _helmet('BUFFAL_HELMET_2007_BLUE', 'navy'),
     'LIBRTY_PANTSX_2026_WHITE': _pants('WHITE', 'white'), 'LIBRTY_PANTSX_2026_BLU': _pants('RED', 'navy')},
    SETS, _L, {x[3]: PLACE for x in _L if x[0] == 'jersey'},
    {'STAIRS_COLOR_COL_COL': 'stairs.dds', 'LAM_COL': 'door.dds'},
    dict(TDNA='Liberty', SNAM='Williams Stadium', SCIT='Lynchburg', SCAP=25000, STAT=45, WCLC='45', SLAT=37.354, SLON=79.175,
         SCYD=228, SCUL=25000, SCLL=12500, SCML=12500))

# green with gold pants, white with gold, all green, white with green, all white
_S = [('helmet', 'Green', '', 'SACSTA_HELMET_2026_GREEN', (0, 1, 2, 3)), ('helmet', 'White', '', 'SACSTA_HELMET_2026_WHITE', (4,)),
      ('jersey', 'Green', 'dark', 'SACSTA_JERSEY_2026_GRN', (0, 2)), ('jersey', 'White', 'light', 'SACSTA_JERSEY_2026_WHITE', (1, 3, 4)),
      ('pants', 'Gold', '', 'SACSTA_PANTSX_2026_YELLOW', (0, 1)), ('pants', 'Green', '', 'SACSTA_PANTSX_2026_GRN', (2, 3)),
      ('pants', 'White', '', 'SACSTA_PANTSX_2026_WHITE', (4,)), GLOVES]
SACRAMENTO = School(
    184, 'SACSTA', 235, 'sacramento_src', OHIO,
    {'SACSTA_JERSEY_2026_GRN': _jersey('RED', 'green', SEAM_JERSEYBAKED_NORM='jersey_relief.dds'), 'SACSTA_JERSEY_2026_WHITE': _jersey('WHITE', 'white', SEAM_JERSEYBAKED_NORM='jersey_relief.dds'),
     'SACSTA_HELMET_2026_GREEN': _helmet('COLOST_HELMET_2007_GREEN', 'green'), 'SACSTA_HELMET_2026_WHITE': _helmet('WKENTU_HELMET_2011_WHITE', 'white'),
     'SACSTA_PANTSX_2026_YELLOW': _pants('SILVER', 'gold'), 'SACSTA_PANTSX_2026_GRN': _pants('RED', 'green'),
     'SACSTA_PANTSX_2026_WHITE': _pants('WHITE', 'white')},
    SETS, _S, {x[3]: PLACE for x in _S if x[0] == 'jersey'}, {},
    dict(TDNA='Sacramento State', SNAM='Hornet Stadium', SCIT='Sacramento', SCAP=21195, STAT=4, WCLC='4', SLAT=38.556, SLON=121.423,
         SCYD=78, SCUL=21195, SCLL=10597, SCML=10597))

# orange with white pants, white with orange, all orange, white helmet and orange jersey, all white
_H = [('helmet', 'Orange', '', 'SAMHOU_HELMET_2026_ORG', (0, 1, 2)), ('helmet', 'White', '', 'SAMHOU_HELMET_2026_WHITE', (3, 4)),
      ('jersey', 'Orange', 'dark', 'SAMHOU_JERSEY_2026_ORG', (0, 2, 3)), ('jersey', 'White', 'light', 'SAMHOU_JERSEY_2026_WHITE', (1, 4)),
      ('pants', 'White', '', 'SAMHOU_PANTSX_2026_WHITE', (0, 3, 4)), ('pants', 'Orange', '', 'SAMHOU_PANTSX_2026_ORG', (1, 2)), GLOVES]
SAM_HOUSTON = School(
    175, 'SAMHOU', 226, 'sam_houston_src', OHIO,
    {'SAMHOU_JERSEY_2026_ORG': _jersey('RED', 'orange'), 'SAMHOU_JERSEY_2026_WHITE': _jersey('WHITE', 'white'),
     'SAMHOU_HELMET_2026_ORG': _helmet('NCSTAT_HELMET_2012_RED', 'orange'), 'SAMHOU_HELMET_2026_WHITE': _helmet('WKENTU_HELMET_2011_WHITE', 'white'),
     'SAMHOU_PANTSX_2026_WHITE': _pants('WHITE', 'white'), 'SAMHOU_PANTSX_2026_ORG': _pants('RED', 'orange')},
    SETS, _H, {x[3]: PLACE for x in _H if x[0] == 'jersey'},
    {'STAIRS_COLOR_COL_COL': 'stairs.dds', 'LAM_COL': 'door.dds'},
    dict(TDNA='Sam Houston', SNAM='Bowers Stadium', SCIT='Huntsville', SCAP=14000, STAT=42, WCLC='42', SLAT=30.714, SLON=95.542,
         SCYD=70, SCUL=14000, SCLL=7000, SCML=7000))

# black with gold pants, white with black, gold helmet and jersey with black pants, all black, all white
_K = [('helmet', 'Black', '', 'KENSAW_HELMET_2026_BLACK', (0, 1, 3)), ('helmet', 'Gold', '', 'KENSAW_HELMET_2026_GOLDX', (2, 4)),
      ('jersey', 'Black', 'dark', 'KENSAW_JERSEY_2026_BLK', (0, 3)), ('jersey', 'White', 'light', 'KENSAW_JERSEY_2026_WHITE', (1, 4)),
      ('jersey', 'Gold', 'dark', 'KENSAW_JERSEY_2027_GLD', (2,)),
      ('pants', 'Gold', '', 'KENSAW_PANTSX_2026_YELLOW', (0,)), ('pants', 'Black', '', 'KENSAW_PANTSX_2026_BLK', (1, 2, 3)),
      ('pants', 'White', '', 'KENSAW_PANTSX_2026_WHITE', (4,)), GLOVES]
KENNESAW = School(
    176, 'KENSAW', 228, 'kennesaw_src', OHIO,
    {'KENSAW_JERSEY_2026_BLK': _jersey('RED', 'black'), 'KENSAW_JERSEY_2026_WHITE': _jersey('WHITE', 'white'), 'KENSAW_JERSEY_2027_GLD': _jersey('RED', 'gold'),
     'KENSAW_HELMET_2026_BLACK': _helmet('MISSOU_HELMET_2013_BLACK', 'black'), 'KENSAW_HELMET_2026_GOLDX': _helmet('WKENTU_HELMET_2011_WHITE', 'gold'),
     'KENSAW_PANTSX_2026_YELLOW': _pants('SILVER', 'gold'), 'KENSAW_PANTSX_2026_BLK': _pants('RED', 'black'),
     'KENSAW_PANTSX_2026_WHITE': _pants('WHITE', 'white')},
    SETS, _K, {x[3]: PLACE for x in _K if x[0] == 'jersey'},
    {'STAIRS_COLOR_COL_COL': 'stairs.dds', 'LAM_COL': 'door.dds'},
    dict(TDNA='Kennesaw State', SNAM='Fifth Third Stadium', SCIT='Kennesaw', SCAP=10200, STAT=9, WCLC='9', SLAT=34.029, SLON=84.568,
         SCYD=276, SCUL=10200, SCLL=5100, SCML=5100))
