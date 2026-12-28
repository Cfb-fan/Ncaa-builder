"""Uniforms, field and stadium of New Mexico State (id 179, code NMSTAT) for mods/add_fcs.py.

The game had this school; the mod put Coastal Carolina in its place. Its own packages of 2013 come off the disc image into
new_mexico_state_src (not in git), and go in again under new names:
  python mods/new_mexico_state.py <disc image>
Only the back of the helmet is painted: it named the WAC, a conference the school left in 2013. Needs ffmpeg.
"""
import os
import sys

from school_pack import School

RED = ('3', '0.1322559416,0.2540000081,0.0700000003,0.03500000015')         # number places of the disc's uniform list
WHITE = ('3', '0.132003665,0.2509942353,0.07999999821,0.03999999911')
OLD = ('HELMET_2009_RED', 'JERSEY_2013_RED', 'JERSEY_2013_WHITE', 'JERSEY_2007_RED', 'JERSEY_2007_WHITE',
       'PANTSX_2013_RED', 'PANTSX_2013_WHITE', 'PANTSX_2007_RED', 'PANTSX_2007_WHITE', 'GLOVES_2013_RED')
PARTS = {'NMSTAT_' + x: ('NMEXST_' + x, {'HELMETBAKED_COL': 'helmet.dds', 'RIDDELLBAKED_COL': 'bumper.dds'} if 'HELMET' in x else {}) for x in OLD}
SETS = ('Home', 'Away', 'Alt #1', 'Alt #2', 'Alt #3', 'Alt #4')     # crimson and white, all white, all crimson, white and crimson, 2011 home and away
LIST = [('helmet', 'Crimson', '', 'NMSTAT_HELMET_2009_RED', (0, 1, 2, 3, 4, 5)),
        ('jersey', 'Crimson', 'dark', 'NMSTAT_JERSEY_2013_RED', (0, 2)), ('jersey', 'White', 'light', 'NMSTAT_JERSEY_2013_WHITE', (1, 3)),
        ('jersey', '11 Crimson', 'dark', 'NMSTAT_JERSEY_2007_RED', (4,)), ('jersey', '11 White', 'light', 'NMSTAT_JERSEY_2007_WHITE', (5,)),
        ('pants', 'White', '', 'NMSTAT_PANTSX_2013_WHITE', (0, 1)), ('pants', 'Crimson', '', 'NMSTAT_PANTSX_2013_RED', (2, 3)),
        ('pants', '11 White', '', 'NMSTAT_PANTSX_2007_WHITE', (4,)), ('pants', '11 Crimson', '', 'NMSTAT_PANTSX_2007_RED', (5,)),
        ('gloves', 'Crimson', '', 'NMSTAT_GLOVES_2013_RED', (0, 1, 2, 3, 4, 5))]

SCHOOL = School(
    179, 'NMSTAT', 231, 'new_mexico_state_src', ('NMEXST', 60), PARTS, SETS, LIST,
    {x[3]: RED if x[3].endswith('RED') else WHITE for x in LIST if x[0] == 'jersey'}, {},
    dict(TDNA='New Mexico State', SNAM='Aggie Memorial Stadium', SCIT='Las Cruces', SCAP=28853, STAT=30, SCUL=28853, SCLL=14427, SCML=14426),
    seats='0.35, 0.08, 0.13')


def paint(folder):
    import jacksonville_art as art
    art.OUT = folder

    class Own:
        def read(self, _):
            with open(os.path.join(folder, 'NMEXST_HELMET_2009_RED_BIG.ast'), 'rb') as f:
                return f.read()
    crimson, white = (106, 6, 30), (235, 235, 235)
    for k, pic in art.pack(Own(), 'NMEXST_HELMET_2009_RED').items():
        px, w, h = art.pixels(pic)
        small = 'RIDDELL' in k
        for y in range(310, 412) if small else range(398, 440):
            for x in range(60, 450) if small else range(440, 584):
                px[(y * w + x) * 4:(y * w + x) * 4 + 4] = bytes((*white, 255 if small else 0))
        tw, th, size, x, y = (390, 102, 92, 61, 310) if small else (144, 42, 36, 440, 398)
        art.put(px, w, h, art.text('AGGIES', tw, th, size, crimson), tw, th, x, y, None if small else 0)
        art.save('bumper.dds' if small else 'helmet.dds', px, w, h, pic)


def take(image):
    """Fills the folder from the disc image."""
    import disc_packages
    disc_packages.main(image, SCHOOL.src, *(old for old, _ in PARTS.values()), 'NMEXST_FIELD', 'NMEXSTSTADIUM', 'NMEXST_BOTH_CLUSTERCHEERLEADER')
    paint(SCHOOL.src)


if __name__ == '__main__':
    take(sys.argv[1])
