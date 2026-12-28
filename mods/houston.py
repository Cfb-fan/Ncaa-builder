"""Five more uniforms for Houston (the Cougars, code HOUSTO), out of a texture pack for the PS3 version of the game.

  python mods/houston.py <folder of the mod> <Houston.zip>

Three "Luv Ya Blue" sets (blue and white of 2023, blue of 2024) with their helmets, pants, socks and gloves, and a red and a white jersey
with HOUSTON across the chest. The packages become Xbox 360 ones (fcs_real_art.convert) and go into the mod's add-on package for the Big 12,
which has a second, empty uniform list for the school (Pack1); the two jerseys' sets need parts of the first list, so they are in that one.
Run it again after installing the mod anew. Nothing of the pack is in git.
"""
import os
import re
import sys
import tempfile
import zipfile

import fcs_real
import fcs_real_art as art
from build_mod import Archive

PACK = os.path.join('dlc', 'CFBR DLC - Big 12 #1', 'Content')
BLOCK = {'Block Red': ('HOUSTO_JERSEY_2022_REDXXX', 'dark', 'Home'), 'Block White': ('HOUSTO_JERSEY_2022_WHITEX', 'light', 'Away')}    # set: jersey, shade, set whose other parts it wears
PLACE = '-0.1377077848,0.2449990362,0.0700000003,0.03500000015'    # of the numbers, as on the school's other jerseys


def write(path, data):
    """A new file in place of the old one (which may be a hard link to somebody's download)."""
    with open(path + '.new', 'wb') as f:
        f.write(data)
    os.replace(path + '.new', path)


def jersey(name, scene, shade):
    return f'''  <part name="{name}" shade="{shade}" type="jersey">
    <bigfile name="{scene}_big"/>
    <scene name="{scene}"/>
    <kerningTable name="{scene}_NAME"/>
    <fontColorTexture name="{scene}_NAME_DECAL"/>
    <numberColorTexture name="{scene}_NUMS_DECAL"/>
    <numberSpacingOne value="0.3"/>
    <nameScaleAtMin value="1.0"/>
    <nameMinWidth value="0.6"/>
    <nameMaxWidth value="0.6"/>
    <uvSet value="1"/>
    <official name="{name}"/>
    <decalUV value="{PLACE}"/></part>
'''


def first_list(x):
    """The two jerseys and their sets."""
    if 'name="Block Red"' in x:
        return x
    last = list(re.finditer(r'[^\n]*<officialType [^\n]*\n', x))[-1].end()
    x = x[:last] + ''.join(f'  <officialType name="{s}"/>\n' for s in BLOCK) + x[last:]
    for name, (_, _, like) in BLOCK.items():
        def also(m):
            old = f'<official name="{like}"/>'
            return m[0] if 'type="jersey"' in m[0] else m[0].replace(old, old + f'\n    <official name="{name}"/>')
        x = re.sub(r'(?s)<part name=.*?</part>', also, x)
    at = x.index('  <part name="White" type="pants">')
    return x[:at] + ''.join(jersey(n, s, d) for n, (s, d, _) in BLOCK.items()) + x[at:]


def second_list(x):
    """The pack's own list: its white gloves are in a file it does not have, and the 2024 set has no shoes."""
    x = x.replace('MIAMFL_HELMET', 'HOUSTO_GLOVES_2022_WHITE').replace('part name="White" type="gloves"', 'part name="White Luv Ya Blue" type="gloves"')
    x = x.replace('part name="2022 White" type="pants"', 'part name="White Luv Ya Blue" type="pants"')
    x = x.replace('part name="White" shade="light"', 'part name="White Luv Ya Blue" shade="light"')
    shoes = x.index('</part>', x.index('type="shoes"'))
    return x[:shoes] + '''  <official name="'24 Luv Ya Blue"/>\n  ''' + x[shoes:]


def main(folder, pack):
    keep = fcs_real.SRC, dict(art.MOST)
    try:
        _main(folder, pack)
    finally:
        fcs_real.SRC = keep[0]
        art.MOST.clear()
        art.MOST.update(keep[1])


def _main(folder, pack):
    """pack: the zip, or a folder with its files."""
    out = os.path.join(folder, PACK)
    lists = [os.path.join(out, 'HOUSTO_Pack0_MixAndMatch.XML'), os.path.join(out, 'HOUSTO_Pack1_MixAndMatch.xml')]
    art.MOST['PANTS_COL'] = 1024 * 512      # the helmets (that is what their files are called)
    if os.path.isdir(pack):
        names, read = sorted(os.listdir(pack)), lambda n: open(os.path.join(pack, n), 'rb')
    else:
        z = zipfile.ZipFile(pack)
        names, read = z.namelist(), z.open
    with tempfile.TemporaryDirectory() as tmp:
        fcs_real.SRC = tmp
        for i in names:
            name = os.path.basename(i)
            if name.lower().endswith('_big.ast'):
                name = name[:-8].upper()
                there = os.path.join(tmp, name + '.ps3')
                with open(there, 'wb') as f, read(i) as g:
                    f.write(g.read())
                _, notes = art.convert((there, name, (None, None, None)))
                with open(os.path.join(tmp, name + '_BIG.ast'), 'rb') as f:
                    data = f.read()
                assert not notes and not any(v[:4] in (b'DDS ', b'p3R\x02') for v in art.files(data).values()), name
                assert Archive(data).n
                write(os.path.join(out, name + '_BIG.ast'), data)
                print(name, len(data))
            elif name.endswith('.xml'):
                with read(i) as g:
                    own = g.read().decode('utf-8')
    with open(lists[0], encoding='latin1', newline='') as f:
        x = f.read()
    eol = '\r\n' if '\r\n' in x else '\n'
    write(lists[0], first_list(x.replace('\r\n', '\n')).replace('\n', eol).encode('latin1'))
    write(lists[1], second_list(own.replace('\r\n', '\n')).replace('\n', '\r\n').encode('latin1'))


if __name__ == '__main__':
    main(*sys.argv[1:3])
