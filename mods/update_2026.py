"""The 2026 season for College Football Revamped, for someone who has only the disc and the mod (NCAA Builder runs this).

    python mods/update_2026.py <disc image> <folder of the mod> [<folder to write to>]

Puts the pictures add_fcs.py needs into the *_src folders (NCAA_ART: where those are): out of the mod, the disc, and the packs of other
people that are there (NCAA_PACKS, see packs.py), with our own simple designs in place of those that are not. Then it runs add_fcs.py and
bracket_art.py. Needs ffmpeg. Lines that start with % are for the builder: per mille, what it is doing.
"""
import hashlib
import json
import os
import shutil
import sys
from concurrent.futures import ProcessPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import packs  # noqa: E402

if packs.FOLDER and __name__ == '__main__':      # (not in the painters' processes) before the schools' modules look whether they have a pack
    packs.lay_out(os.environ['NCAA_ART'])
import add_fcs  # noqa: E402
import bracket_art  # noqa: E402
import delaware_art  # noqa: E402
import fcs_fields_art  # noqa: E402
import fcs_real  # noqa: E402
import fcs_real_art  # noqa: E402
import fcs_schools_art  # noqa: E402
import houston  # noqa: E402
import jacksonville_art as art  # noqa: E402
import kennesaw  # noqa: E402
import kennesaw_signs  # noqa: E402
import liberty_sacramento_art  # noqa: E402
import new_mexico_state  # noqa: E402
import sam_houston  # noqa: E402
import umass_uconn  # noqa: E402

LOGOS = {'jacksonville_src': 155, 'delaware_src': 140, 'liberty_src': 157, 'sacramento_src': 173, 'sam_houston_src': 175, 'kennesaw_src': 156}   # entries of the mod's library
# a change to one of these paints again
PAINTERS = ('jacksonville_art.py', 'delaware_art.py', 'liberty_sacramento_art.py', 'new_mexico_state.py', 'umass_uconn.py', 'fcs_schools_art.py', 'fcs_schools.py',
            'fcs_real.py', 'fcs_real_art.py', 'fcs_uniforms.json', 'fcs_fields_art.py', 'disc_packages.py')


def show(part, text):
    print(f'%{part} {text}', flush=True)


def _one(job):
    what, *more = job
    art.OUT = os.path.join(art.ART, 'jacksonville_src')
    {'jacksonville': art.main, 'delaware': delaware_art.main, 'like Liberty': liberty_sacramento_art.main, 'old uniforms': new_mexico_state.take,
     'older uniforms': umass_uconn.take}[what](*more)


def paint(image, folder):
    with open(os.path.join(HERE, 'season_2026', 'fcs_facts.json'), 'rb') as f:      # (the schools that get a field)
        facts = f.read()
    now = hashlib.sha256(facts)
    for n in PAINTERS:
        with open(os.path.join(HERE, n), 'rb') as f:
            now.update(f.read().replace(b'\r\n', b'\n'))
    real, tool = packs.pack('fcs_real'), packs.pack('dynasty_tool')
    now.update(repr((bool(real), bool(tool))).encode())
    stamp = os.path.join(art.ART, 'painted.json')
    if os.path.exists(stamp):
        with open(stamp) as f:
            if json.load(f) == now.hexdigest():
                return
        os.remove(stamp)
    show(0, 'Painting uniforms')
    menus = add_fcs.Source(folder, 'qkl_interface.ast').read(add_fcs.LOGO_LIBRARY)
    painted_ones = [n for n, m in (('sam_houston_src', sam_houston), ('kennesaw_src', kennesaw)) if not m.PACK]
    for name, number in LOGOS.items():
        if name.startswith(('sam', 'kenn')) and name not in painted_ones:
            continue
        os.makedirs(os.path.join(art.ART, name), exist_ok=True)
        with open(os.path.join(art.ART, name, 'logo.dds'), 'wb') as f:
            f.write(fcs_schools_art.logo_dds(menus, number))
    jobs = [('jacksonville', folder), ('delaware', folder), *(('like Liberty', folder, n) for n in ('liberty_src', 'sacramento_src', *painted_ones)),
            ('old uniforms', image), ('older uniforms', image, folder)]
    with ProcessPoolExecutor(fcs_schools_art.WORKERS) as pool:
        for k, _ in enumerate(pool.map(_one, jobs)):
            show(200 * (k + 1) // len(jobs), 'Painting uniforms')
    show(200, 'Painting uniforms for 47 FCS schools')
    fcs_schools_art.main(folder, tool)
    show(330, 'Uniforms for 70 more')
    if real:
        shutil.rmtree(fcs_real.SRC, ignore_errors=True)
        fcs_real_art.main(folder, real)
    elif not os.path.exists(os.path.join(fcs_real.SRC, 'uniforms.json')) or painted(fcs_real.SRC):
        fcs_schools_art.others(folder)
    show(520, 'Painting fields')
    fcs_fields_art.main(folder)
    with open(stamp, 'w') as f:
        json.dump(now.hexdigest(), f)


def painted(folder):
    try:
        with open(os.path.join(folder, 'uniforms.json')) as f:
            return all(u.get('painted') for u in json.load(f).values())
    except ValueError:                          # stopped while it was being written
        return True


def main(image, folder, out=None):
    out = out or folder
    os.makedirs(art.ART, exist_ok=True)
    paint(image, folder)
    if pack := packs.pack('kennesaw_src'):
        show(680, 'Signs for Kennesaw State')
        kennesaw_signs.main(folder, os.path.join(art.ART, os.path.basename(pack)))
    if pack := packs.pack('houston'):
        show(690, 'Uniforms for Houston')
        houston.main(folder, pack)
    show(700, 'Rosters, conferences, schedules and stadiums of 2026')
    add_fcs.main(folder, out)
    show(960, 'Drawing the playoff bracket')
    bracket_art.main(folder, packs.pack('dynasty_tool'), out)
    show(1000, 'Done')


if __name__ == '__main__':
    if len(sys.argv) not in (3, 4):
        raise SystemExit(__doc__)
    main(*sys.argv[1:])
