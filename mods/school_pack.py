"""Schools with uniforms, a field and a stadium of their own, out of texture packs for the game: what sam_houston.py and kennesaw.py share.

Each school gets packages of its own: copies of packages of the Xbox 360 game under new names of the same length, with the
packs' pictures in them. The schools the copies come from stay as they are. The packs are not in git, only named there.
"""
import json
import os
import re
import struct
import zlib

from build_mod import ART, Archive
from xpr2 import dds_info, to_xpr2

BLOCK = {'DXT1': 8, 'DXT3': 16, 'DXT5': 16}
JERSEY = ('NUMS_DECAL', 'NAME_DECAL', 'BAKED_COL')
LOWER = 0.14        # how much lower: Western Kentucky's and Army's chest numbers are at 0.05, those of jerseys with a name above down to -0.17
# how a jersey shows numbers and name: uvSet and decalUV of the uniform lists of the schools the copies come from
ARMY = ('0', '-0.1279993802,0.2700020373,0.08900039643,0.04400037602')
CMICHI = ('1', '-0.1440000087,0.2279982269,0.0700000003,0.03500000015')
MENU_KEY = bytes.fromhex('73b17a6a')


def _files(pkg):
    out = {}
    for e in Archive(pkg).ents:
        raw = pkg[e['off']:e['off'] + e['z']]
        out[e['name'].split(b'\0')[0].decode('latin1')] = zlib.decompress(raw) if e['flag'] & 1 else raw
    return out


def _fit(dds, like):
    """The picture as an Xbox 360 texture no larger than the one it replaces: a pack's smaller copy if the picture itself is larger."""
    i = next(i for i in range(12, 160, 4) if like[i] & 0x80 and struct.unpack_from('>I', like, i)[0] & 3 == 2)
    size = struct.unpack_from('>I', like, i + 8)[0]
    most = ((size & 0x1FFF) + 1) * ((size >> 13 & 0x1FFF) + 1)
    kind, w, h, mips, off, _ = dds_info(dds)
    while w * h > most:
        assert mips > 1
        off += (w // 4) * (h // 4) * BLOCK[kind]
        w, h, mips = w // 2, h // 2, mips - 1
    head = bytearray(dds[:128])
    head[:4] = b'DDS '
    struct.pack_into('<2I', head, 12, h, w)
    struct.pack_into('<I', head, 28, 1)
    return to_xpr2(bytes(head) + dds[off:off + (w // 4) * (h // 4) * BLOCK[kind]])


def lower_numbers(pkg, rebuild):
    """Western Kentucky's or Army's jersey with the chest number lower, so that it does not cover the name above it."""
    def change(e, x):
        if x[:3] != b'RSF':
            return None
        x = bytearray(x)
        for build in (b'Base', b'Heavy', b'Muscular', b'Thin'):
            k = x.index(b'\0', x.index(b'stripeOverlayOffsetScale\0', x.index(build + b'_Torso_Num_Chest\0'))) + 1
            y = struct.unpack_from('>f', x, k + 4)[0]
            assert 0.04 < y < 0.06, y
            struct.pack_into('>f', x, k + 4, y - LOWER)
        done.append(1)
        return bytes(x)
    done = []
    pkg = rebuild(pkg, change)
    assert len(done) == 1, done
    return pkg


def menu_copy(library, new, old):
    """A stadium's picture in the menus for another stadium: for add_fcs.with_file."""
    k = struct.pack('<I', old) + MENU_KEY
    e = next(e for e in Archive(library).ents if e['key'] == k)
    d = library[e['off']:e['off'] + e['z']]
    return struct.pack('<I', new) + MENU_KEY, zlib.decompress(d) if e['flag'] & 1 else d, k


class School:
    """team, code: ids; sgid: a stadium number that is free in the roster database and in the template; src: folder of the pictures;
    like: whose stadium the copy is of, and that one's number; parts: new package: (package it is a copy of, {end of a file's name: picture});
    sets, looks: the uniform screen (part, look, shade, package, sets it belongs to); places: package of a jersey: its number places;
    signs: pictures of the stadium; row: its values in the database; fix: {file: function} for pictures that need repair;
    number_of: {start of a copied package's name: (jersey it names, own jersey)};
    seats: their colour, if not the copied stadium's;
    own: the code of its own old packages, if the stadium is another school's: field and cheerleaders are from there. A package <name>_BIG.ast in src goes before the mod's of that name,
    and a stadium.json (the disc's row of the stadium) before the mod's row. A picture is a .dds, or a package and the end of the name in it."""

    def __init__(self, team, code, sgid, src, like, parts, sets, looks, places, signs, row, fix=(), number_of=(), seats=None, own=None):
        self.TEAM, self.CODE, self.SGID, self.src = team, code, sgid, os.path.join(ART, src)
        self.like, self.like_id = like
        self.own = own or self.like
        self.parts, self.sets, self.looks, self.places, self.signs, self.row = parts, sets, looks, places, signs, row
        self.fix, self.number_of, self.seats = dict(fix), dict(number_of), seats

    def picture(self, src):
        name, end = src if isinstance(src, tuple) else (src, None)
        with open(os.path.join(self.src, name), 'rb') as f:
            d = f.read()
        if end is None:
            return self.fix[name](d) if name in self.fix else d
        hits = [v for k, v in _files(d).items() if k.endswith(end)]
        assert len(hits) == 1, (src, len(hits))
        return hits[0]

    def paint(self, pkg, pictures, rebuild):
        left = set(pictures)

        def change(e, data):
            name = e['name'].split(b'\0')[0].decode('latin1')
            for end, src in pictures.items():
                if name.endswith(end) and not (end == 'HELMETBAKED_COL' and 'RIDDELL' in name):
                    left.discard(end)
                    return _fit(src if isinstance(src, bytes) else self.picture(src), data)
            return None
        pkg = rebuild(pkg, change)
        assert not left, left
        return pkg

    def uniform_list(self):
        kinds = ('jersey', 'helmet', 'pants', 'socks', 'shoes', 'gloves')
        out = ['<?xml version="1.0" ?><root>'] + [f'  <partType name="{k}"/>' for k in kinds] + ['']
        out += [f'  <officialType name="{s}"/>' for s in self.sets] + ['']

        def part(name, kind, shade, scene, sets, extra=(), end=()):
            out.append(f'  <part name="{name}"' + (f' shade="{shade}"' if shade else '') + f' type="{kind}">')
            out.extend(['    ' + x for x in (f'<bigfile name="{scene}_big"/>', f'<scene name="{scene}"/>', *extra)])
            out.extend([f'    <official name="{self.sets[s]}"/>' for s in sets] + ['    ' + x for x in end] + ['  </part>'])

        for kind, name, shade, scene, sets in self.looks:
            extra = end = ()
            if kind == 'jersey':
                uv, place = self.places[scene]
                extra = (f'<kerningTable name="{scene}_NAME"/>', f'<fontColorTexture name="{scene}_NAME_DECAL"/>', f'<numberColorTexture name="{scene}_NUMS_DECAL"/>',
                         '<nameScaleAtMin value="1.0"/>', '<nameMinWidth value="0.6"/>', '<nameMaxWidth value="0.6"/>', '<numberSpacingOne value="0.3"/>',
                         f'<uvSet value="{uv}"/>')
                end = (f'<decalUV value="{place}"/>',)
            elif kind == 'gloves':
                end = ('<MUSEAnimation value="small_triangle"/>',)
            part(name, kind, shade, scene, sets, extra, end)
        everyone = range(len(self.sets))
        for name, scene in (('White/Team Color', 'whipri'), ('White', 'whiwhi'), ('Black/White', 'blawhi'), ('Black', 'blabla')):
            part(name, 'shoes', '', 'generic_shoesx_' + scene, everyone if scene in ('whipri', 'whiwhi') else ())
        part('White', 'socks', '', 'generic_socksx_white', everyone)
        part('Black', 'socks', '', 'generic_socksx_black', ())
        return '\r\n'.join(out + ['</root>', '']).encode('latin1')

    def stadium_row(self, db):
        """The stadium in the roster database or the template (a match reads the template's list): the copied one's row, under its own name."""
        t = db['STAD']
        r = t.find('SGID', self.like_id)          # the template has other schools in the same stadium
        own, disc = os.path.join(self.src, 'stadium.json'), {}
        if os.path.exists(own):
            with open(own) as f:
                disc = {k: v for k, v in json.load(f).items() if k in t.fields}
        assert len(r) == 1 and (disc or t.get(r[0], 'STAA') == self.like) and not t.find('SGID', self.SGID)
        i = t.add_copy(r[0])
        real = lambda x: struct.unpack('>I', struct.pack('>f', x))[0]
        for f, v in disc.items():
            t.set(i, f, v)
        for f, v in dict(SGID=self.SGID, SUID=self.SGID, SORD=max(t.get(k, 'SORD') for k in range(len(t.rows))) + 1, STAA=self.CODE, FLID=self.CODE,
                         **self.row).items():
            t.set(i, f, real(v) if f in ('SLAT', 'SLON') else v)

    def package(self, ig, key, name):
        file = os.path.join(self.src, name + '.ast')
        if os.path.exists(file):
            with open(file, 'rb') as f:
                return f.read()
        return ig.read(key(name))

    def build(self, ig, key, rebuild, recode, like):
        """All packages; ig: qkl_fe2ig of the mod."""
        def rename(pkg, old, new):
            assert len(old) == len(new), (old, new)
            return recode(pkg, old, new)
        for new, (old, pictures) in self.parts.items():
            pkg = rename(self.paint(self.package(ig, key, old + '_BIG'), pictures, rebuild), old, new)
            if old.startswith(('WKENTU_JERSEY', 'ARMYXX_JERSEY')):
                pkg = lower_numbers(pkg, rebuild)
            for start, names in self.number_of.items():     # a helmet can show the numbers of the jersey it was made for
                if old.startswith(start):
                    pkg = rename(pkg, *names)
            ig.put(key(new + '_BIG'), pkg, key(old + '_BIG'))
        ig.put(key(self.CODE + '_MIXANDMATCH'), self.uniform_list(), like)
        field = key(self.own + '_FIELD_BIG')
        ig.put(key(self.CODE + '_FIELD_BIG'), rename(self.paint(self.package(ig, key, self.own + '_FIELD_BIG'), {'FIELD_COL': 'field.dds'} if os.path.exists(os.path.join(self.src, 'field.dds')) else {}, rebuild), self.own, self.CODE), field)
        ground = key(self.like + 'STADIUM_BIG')
        ig.put(key(self.CODE + 'STADIUM_BIG'), rename(self.paint(self.package(ig, key, self.like + 'STADIUM_BIG'), self.signs, rebuild), self.like, self.CODE), ground)
        cheer = '_BOTH_CLUSTERCHEERLEADER_BIG'
        if os.path.exists(os.path.join(self.src, self.own + cheer + '.ast')):
            ig.put(key(self.CODE + cheer), rename(self.package(ig, key, self.own + cheer), self.own, self.CODE), key(self.own + cheer))

    def stadium_lists(self, xml):
        """The lists with one line per stadium (which way it faces, its tunnel): the copied one's line once more."""
        def twice(m):
            own = m.group(0).replace(f'"{self.like}"', f'"{self.CODE}"')
            return m.group(0) + (re.sub('SeatColor="[^"]*"', f'SeatColor="{self.seats}"', own) if self.seats else own)
        return re.sub(rf'[^\n]*<Stadium (?:name|Asset)="{self.like}"[^\n]*\n', twice, xml)

    def menu_picture(self, library):
        """The stadium's picture in the menus (key, file, key of the one it is like), made from a shot of this very stadium; without one,
        that of the copied stadium. library: the package of all of them."""
        if not os.path.exists(os.path.join(self.src, 'menu_picture.dds')):
            return menu_copy(library, self.SGID, self.like_id)
        with open(os.path.join(self.src, 'menu_picture.dds'), 'rb') as f:
            return struct.pack('<I', self.SGID) + MENU_KEY, f.read(), struct.pack('<I', self.like_id) + MENU_KEY
