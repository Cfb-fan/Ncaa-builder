"""Uniforms, fields and stadiums of UMass (id 182, code UMASSM) and UConn (id 180, code UCONNH) for mods/add_fcs.py.

The game had both; the mod put Georgia Southern and Charlotte in their places. Their own packages of 2013 come off the disc image into
umass_src and uconn_src (not in git), and go in again under new names, with nothing painted:
  python mods/umass_uconn.py <disc image> <folder of the mod, as add_fcs.py's>
Only UMass' stadium is not from there: the disc has a made-up one for 60,000, the real one holds 17,000. It gets Ohio's, like Delaware,
with maroon stairs and doors (needs ffmpeg), and the school's own field.
"""
import json
import os
import sys

from school_pack import School

ALL = tuple(range(8))
UM = {'maroon': ('1', '-0.1480000913,0.2299990207,0.07999999821,0.03999999911'),        # number places of the disc's uniform lists
      'white': ('1', '-0.1470000446,0.2239973992,0.05999999866,0.02999999933')}
UC = ('3', '0.1360000074,0.2460000068,0.07999999821,0.03999999911')


def _parts(code, looks):
    old = {'UMASSM': 'UMASSX', 'UCONNH': 'UCONNX'}[code]
    return {x[3]: (x[3].replace(code, old), {}) for x in looks}


# maroon, white and maroon, maroon and black with the script helmet, all black, all white, white and black, 2012 home and away
UMASS_LIST = [
    ('helmet', 'Black', '', 'UMASSM_HELMET_2013_BLACK1', (0, 1, 3, 4, 5)), ('helmet', 'Black Script', '', 'UMASSM_HELMET_2013_BLACK2', (2,)),
    ('helmet', 'White', '', 'UMASSM_HELMET_2012_WHITE', (6,)), ('helmet', 'White Stripes', '', 'UMASSM_HELMET_2012_WHITE2', (7,)),
    ('jersey', 'Maroon', 'dark', 'UMASSM_JERSEY_2013_MAROON', (0, 2)), ('jersey', 'White', 'light', 'UMASSM_JERSEY_2013_WHITE', (1, 4, 5)),
    ('jersey', 'Black', 'dark', 'UMASSM_JERSEY_2013_BLACK', (3,)),
    ('jersey', '12 Maroon', 'dark', 'UMASSM_JERSEY_2012_RED', (6,)), ('jersey', '12 White', 'light', 'UMASSM_JERSEY_2012_WHITE', (7,)),
    ('pants', 'Maroon', '', 'UMASSM_PANTSX_2013_MAROON', (0, 1)), ('pants', 'Black', '', 'UMASSM_PANTSX_2013_BLACK', (2, 3, 5)),
    ('pants', 'White', '', 'UMASSM_PANTSX_2013_WHITE', (4,)), ('pants', '12 White', '', 'UMASSM_PANTSX_2012_WHITE', (6,)),
    ('pants', '12 Maroon', '', 'UMASSM_PANTSX_2012_RED', (7,)), ('gloves', 'Maroon', '', 'UMASSM_GLOVES_2013_RED', ALL)]
UMASS = School(
    182, 'UMASSM', 232, 'umass_src', ('OHIOXX', 68), _parts('UMASSM', UMASS_LIST),
    ('Home', 'Away', 'Alt #1', 'Alt #2', 'Alt #3', 'Alt #4', 'Alt #5', 'Alt #6'), UMASS_LIST,
    {x[3]: UM['white' if x[3].endswith('WHITE') else 'maroon'] for x in UMASS_LIST if x[0] == 'jersey'},
    {'STAIRS_COLOR_COL_COL': 'stairs.dds', 'LAM_COL': 'door.dds'},
    dict(TDNA='UMass', SNAM='McGuirk Alumni Stadium', SCIT='Amherst', SCAP=17000, STAT=20, WCLC='20', SCYD=218, SLAT=42.377, SLON=72.536,
         SCUL=17000, SCLL=8500, SCML=8500), own='UMASSX')

# navy and white, all white, all navy, white and navy, 2009 home and away
UCONN_LIST = [
    ('helmet', 'Navy', '', 'UCONNH_HELMET_2007_BLUE', ALL[:6]),
    ('jersey', 'Navy', 'dark', 'UCONNH_JERSEY_2010_BLUE', (0, 2)), ('jersey', 'White', 'light', 'UCONNH_JERSEY_2010_WHITE', (1, 3)),
    ('jersey', '09 Navy', 'dark', 'UCONNH_JERSEY_2007_BLUE', (4,)), ('jersey', '09 White', 'light', 'UCONNH_JERSEY_2007_WHITE', (5,)),
    ('pants', 'White', '', 'UCONNH_PANTSX_2010_WHITE', (0, 1)), ('pants', 'Navy', '', 'UCONNH_PANTSX_2010_BLUE', (2, 3)),
    ('pants', '09 Silver', '', 'UCONNH_PANTSX_2007_SILVER', (4,)), ('pants', '09 Navy', '', 'UCONNH_PANTSX_2007_BLUE', (5,)),
    ('gloves', 'Navy', '', 'UCONNH_GLOVES_2013_BLUE', ALL[:6])]
UCONN = School(
    180, 'UCONNH', 233, 'uconn_src', ('UCONNX', 99), _parts('UCONNH', UCONN_LIST),
    ('Home', 'Away', 'Alt #1', 'Alt #2', 'Alt #3', 'Alt #4'), UCONN_LIST, {x[3]: UC for x in UCONN_LIST if x[0] == 'jersey'}, {},
    dict(TDNA='UConn', SNAM='Pratt & Whitney Stadium', SCIT='East Hartford', SCAP=38066, SCUL=38066, SCLL=19033, SCML=19033))


def take(image, mod):
    """Fills both folders from the disc image and the mod."""
    import disc_packages
    import jacksonville_art as art
    from add_fcs import ROSTER, Source
    from tdb import Tdb
    rows = Tdb(disc_packages.Disc(image, 'qkl_boot.ast').read(ROSTER))['STAD']
    for s in (UMASS, UCONN):
        disc_packages.main(image, s.src, *(old for old, _ in s.parts.values()), s.own + '_FIELD', s.own + '_BOTH_CLUSTERCHEERLEADER')
    disc_packages.main(image, UCONN.src, 'UCONNXSTADIUM')
    r, = rows.find('SGID', UCONN.like_id)
    with open(os.path.join(UCONN.src, 'stadium.json'), 'w') as f:
        json.dump({k: rows.get(r, k) for k in rows.fields}, f)
    art.OUT = UMASS.src
    art.signs(art.pack(Source(mod, 'qkl_fe2ig.ast'), 'OHIOXXSTADIUM'), lambda g, low: (g * 3 // 4, (g + 4 * low) // 7, (g + 3 * low) // 6))


if __name__ == '__main__':
    take(*sys.argv[1:3])
