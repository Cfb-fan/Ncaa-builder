"""A field for each FCS school that can be a full team in Dynasty (fcs_dynasty.py): its name and nickname in the end zones, its colours and its logo.

  python mods/fcs_fields_art.py <folder of the mod> [team id,...]      paints mods/fcs_fields_src/<code>.dds (needs ffmpeg; about two minutes for all)

Painted on Western Kentucky's plain field with jacksonville_art.field, as Delaware's and Liberty's. The pictures hold the mod's art: not in git.
"""
import concurrent.futures
import os
import shutil
import struct
import sys
import tempfile

import custom_teams
import fcs_real
import fcs_schools
import fcs_schools_art
import jacksonville_art as art
import liberty_sacramento_art as liberty
from fcs_schools_art import light
from add_fcs import LOGO, LOGO_LIBRARY, Source, rebuild
from fcs_fields import SRC, schools

WHITE, DARK = (232, 232, 228), (26, 26, 28)
_shared = {}


def mark(logo, widest=290, highest=190):
    """The logo without its empty edges, turned as it lies on the field."""
    px, w, h = logo
    rows = [y for y in range(h) if max(px[y * w * 4 + 3:(y + 1) * w * 4:4]) > 24]
    cols = [x for x in range(w) if max(px[x * 4 + 3::w * 4]) > 24]
    cw, ch = cols[-1] - cols[0] + 1, rows[-1] - rows[0] + 1
    k = min(widest / cw, highest / ch)
    nw, nh = round(cw * k), round(ch * k)
    return art.ffmpeg([logo], f'[0:v]crop={cw}:{ch}:{cols[0]}:{rows[0]},scale={nw}:{nh}:flags=area,transpose=2', nh, nw), nw, nh


def _start(grass):
    art.OUT, _shared['grass'] = tempfile.mkdtemp(prefix='fields_', dir=SRC), grass        # (the functions of jacksonville_art keep a file there)


def _paint(job):
    row, logo = job
    _, code, _, name, nick, *_ = row
    paint, letters = row[8], row[9]
    if abs(light(paint) - light(letters)) < 70:         # hard to read on each other
        letters = WHITE if light(paint) < 140 else DARK
    edge = DARK if light(letters) > 90 else WHITE
    clean = lambda s: s.upper().replace("'", '\u2019').replace(':', '')
    art.field(_shared['grass'], None, (clean(name), clean(nick)), paint, letters, edge, mark(art.pixels(logo)), code + '.dds')
    os.replace(os.path.join(art.OUT, code + '.dds'), os.path.join(SRC, code + '.dds'))
    return code


def main(folder, only=None):
    os.makedirs(SRC, exist_ok=True)
    art.OUT = SRC
    grass = liberty.without(art.pack(Source(folder, 'qkl_fe2ig.ast'), 'WKENTU_FIELD')[next(
        k for k in art.pack(Source(folder, 'qkl_fe2ig.ast'), 'WKENTU_FIELD') if k.endswith('FIELD_COL'))], False)
    logos = {}

    def logo(e, x):
        if len(x) > 1000 and e['key'][4:] == LOGO and struct.unpack('<I', e['key'][:4])[0] < 340:
            try:
                logos[struct.unpack('<I', e['key'][:4])[0]] = art.linear(x)
            except StopIteration:                       # not a texture
                pass
    rebuild(Source(folder, 'qkl_interface.ast').read(LOGO_LIBRARY), logo)
    logos.update(fcs_schools.logos())
    logos.update(fcs_real.logos())
    logos.update(custom_teams.logos())
    jobs = [(row, logos[row[7]]) for tid, row in schools().items() if not only or tid in only]
    with concurrent.futures.ProcessPoolExecutor(fcs_schools_art.WORKERS, initializer=_start, initargs=(grass,)) as pool:
        done = list(pool.map(_paint, jobs))
    for name in os.listdir(SRC):
        if name.startswith('fields_'):
            shutil.rmtree(os.path.join(SRC, name))
    for name in ('_.dds', '_new.dds'):
        if os.path.exists(os.path.join(SRC, name)):
            os.remove(os.path.join(SRC, name))
    print(f'{len(done)} fields')


if __name__ == '__main__':
    main(sys.argv[1], {int(x) for x in sys.argv[2].split(',')} if len(sys.argv) > 2 else None)
