"""Reads what the editor shows out of the player's own game: teams, players, conferences, logos, uniforms, the player's 3D model.

folder: the mod's archives with the overlays add_fcs.py writes (<archive>.ast.ovl). Nothing in there is ever written to.
"""
import json
import os
import random
import re
import struct
import sys
import threading
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
MODS = os.path.join(os.path.dirname(HERE), 'mods')
sys.path.insert(0, MODS)
from build_mod import Archive  # noqa: E402
from tdb import Tdb  # noqa: E402

import custom_teams  # noqa: E402
import field_paint  # noqa: E402
from player_ratings import POSITIONS, RATINGS  # noqa: E402
from uniform_paint import KINDS, SHOES, WHAT, choose, picture, shoes  # noqa: E402, F401

ROSTER, STATIC = bytes.fromhex('10519a437e672f09'), bytes.fromhex('1447e7e80a5e7bb5')       # as in mods/add_fcs.py
LOGO_LIBRARY, LOGO = bytes.fromhex('8dc297aa4ca24b09'), bytes.fromhex('45d74e95')
MODELS = dict(player='c1db0f029762712d', helmet='8cd1567c84ae08b9', shoes='5f601659adc8c4e1', arms='c07ac934668b6963', head='826682e86e395113')
SHOE_PICTURES = bytes.fromhex('b22914541f9a1b29')       # the package with the game's own shoes
CLASSES = ('FR', 'SO', 'JR', 'SR')
STATES = '''Alabama Alaska Arizona Arkansas California Colorado Connecticut Delaware Florida Georgia Hawaii Idaho Illinois Indiana Iowa Kansas
Kentucky Louisiana Maine Maryland Massachusetts Michigan Minnesota Mississippi Missouri Montana Nebraska Nevada New_Hampshire New_Jersey New_Mexico
New_York North_Carolina North_Dakota Ohio Oklahoma Oregon Pennsylvania Rhode_Island South_Carolina South_Dakota Tennessee Texas Utah Vermont
Virginia Washington West_Virginia Wisconsin Wyoming Canada District_of_Columbia'''.split()
STATES = [s.replace('_', ' ') for s in STATES]          # RCHT.RCHD >> 8


def key(name):
    """Archive key of a file: 64-bit FNV-1a of its upper-case name without the extension."""
    h = 0xCBF29CE484222325
    for c in name.upper().encode('latin1'):
        h = ((h ^ c) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h.to_bytes(8, 'little')


def files(pkg):
    """(name, key, bytes) of the files of a package."""
    for e in Archive(pkg).ents:
        x = pkg[e['off']:e['off'] + e['z']]
        yield e['name'].split(b'\0')[0].decode('latin1'), e['key'], zlib.decompress(x) if e['flag'] & 1 else x


class Built:
    """An archive with its overlay."""
    def __init__(self, folder, name):
        self.lock = threading.Lock()
        path = os.path.join(folder, name)
        self.f, self.o, self.size = open(path, 'rb'), None, 1 << 62
        if os.path.exists(path + '.ovl'):
            self.o = open(path + '.ovl', 'rb')
            if self.o.read(8) != b'NCAAOVL1':
                raise ValueError(f'{name}.ovl is not an overlay')
            self.size, head, _ = struct.unpack('<QQQ', self.o.read(24))
            self.base, toc = 32 + head, self.o.read(head)
        else:
            h = self.f.read(64)
            self.f.seek(0)
            toc = self.f.read(int.from_bytes(h[16:20], 'little') + int.from_bytes(h[24:28], 'little'))
        self.by = {e['key']: e for e in Archive(toc).ents}

    def __contains__(self, k):
        return k in self.by

    def read(self, k):
        e = self.by[k]
        with self.lock:
            f, at = (self.o, self.base + e['off'] - self.size) if e['off'] >= self.size else (self.f, e['off'])
            f.seek(at)
            r = f.read(e['z'])
        return zlib.decompress(r) if e['flag'] & 1 else r


# ------------------------------------------------------------------ models
def _half(h):
    e, f = h >> 10 & 31, h & 1023
    v = f / 1024 * 2 ** -14 if e == 0 else (1 + f / 1024) * 2.0 ** (e - 15)
    return -v if h & 0x8000 else v


class Model:
    """An RSF scene: names of its parts, their vertices and triangles."""
    def __init__(self, x):
        self.x, o = x, 16
        while x[o:o + 4] != b'GEOM':
            o += struct.unpack_from('>I', x, o + 8)[0]
        end, o = o + struct.unpack_from('>I', x, o + 8)[0], o + 16
        n, o = self._u(o), o + 4
        for _ in range(n):                      # vertex formats
            o += 9 + self._u(o + 4)
        n, o, self.streams = self._u(o), o + 4, []
        for _ in range(n):
            count, stride = struct.unpack_from('>2I', x, o + 9)
            self.streams.append((o + 21, count, stride))
            o += 21 + count * stride
        n, o, self.index = self._u(o), o + 4, []
        for _ in range(n):
            count = self._u(o + 9)
            self.index.append((o + 17, count))
            o += 17 + 2 * count
        n, o, self.meshes = self._u(o), o + 4, []
        for _ in range(n):
            self.meshes.append(struct.unpack_from('>8I', x, o + 12))
            o += 44
        n, o, self.parts = self._u(o), o + 4, []
        for _ in range(n):
            k = self._u(o + 8)
            name, start = x[o + 12:o + 12 + k].decode('latin1').rstrip('\0'), o + 13 + k
            o = x.find(b'GEOM', start)
            o = end if o < 0 or o > end else o
            for back in (12, 20, 16, 24, 28):   # the mesh and the material are at the end, of a record whose length differs
                one, mesh, mat = struct.unpack_from('>3I', x, o - back)
                if one == 1 and mesh < len(self.meshes) and mat < 80:
                    self.parts.append((name, mesh, mat))
                    break

    def _u(self, o):
        return struct.unpack_from('>I', self.x, o)[0]

    def part(self, mesh, two=False):
        """positions, texture coordinates (and the second ones), triangles"""
        o, count, stride = self.streams[self.meshes[mesh][6]]
        at, n = self.index[self.meshes[mesh][7]]
        x = self.x
        pos, uv = [], []
        for k in range(count):
            pos += [v * 4 / 32767 for v in struct.unpack_from('>3h', x, o + k * stride)]
            uv += [_half(v) for v in struct.unpack_from('>4H' if two else '>2H', x, o + k * stride + 16)]
        return pos, uv, struct.unpack_from(f'>{n}H', x, at)


# part of the figure: model, start of the part's name, end of it or '' (the first level of detail). They all share one place in space.
FIGURE = [
    ('jersey', 'player', 'jersey_BL1Shape', ''), ('sleeve', 'player', 'sleeveStandard_BL1Shape', ''),
    ('hidden', 'player', 'sleeveTight_BL1Shape', ''),           # (other players wear these: a design has to cover them too)
    ('pants', 'player', 'pants_BL1Shape', ''),
    ('socks', 'player', 'shinSocksHigh_BL1Shape', ''), ('shoes', 'shoes', 'shoeLowL_BL1Shape', 'shoeLowCutGeneric'), ('shoes', 'shoes', 'shoeLowR_BL1Shape', 'shoeLowCutGeneric'),
    ('shoes_nike', 'shoes', 'shoeNikeLowL_BL1Shape', ''), ('shoes_nike', 'shoes', 'shoeNikeLowR_BL1Shape', ''), ('shoes_mid', 'shoes', 'shoeNikeMidL_BL1Shape', 'shoeMidCutNike'),
    ('shoes_mid', 'shoes', 'shoeNikeMidR_BL1Shape', 'shoeMidCutNike'), ('shoes_ua', 'shoes', 'shoeUnderArmourLowL_BL1Shape', ''), ('shoes_ua', 'shoes', 'shoeUnderArmourLowR_BL1Shape', ''),
    ('skin', 'arms', 'arm', 'armSkin'), ('gloves', 'arms', 'gloveL_BL1Shape', ''), ('gloves', 'arms', 'gloveR_BL1Shape', ''),
    ('skin', 'head', 'baseHead|L1|head_L1', 'head_RN'), ('shell', 'helmet', 'standardShell_LShape1', ''), ('shell', 'helmet', 'standardShellRidge_L1Shape', ''),
    ('pads', 'helmet', 'standardPads_L1Shape', ''), ('pads', 'helmet', 'stanndardBackFlap_L1Shape', ''), ('pads', 'helmet', 'standardMountClips_L11Shape', ''), ('pads', 'helmet', 'standardRiddellFlap_L1Shape', ''),
    ('strap', 'helmet', 'standardChinStrap_LShape1', ''), ('mask', 'helmet', 'ROPO_L1Shape', '')]


class Game:
    def __init__(self, folder):
        self.folder = folder
        self.boot, self.ig, self.menus = (Built(folder, f'qkl_{n}.ast') for n in ('boot', 'fe2ig', 'interface'))
        db, st = Tdb(self.boot.read(ROSTER)), Tdb(self.boot.read(STATIC))
        self.play, self.plst = db['PLAY'], st['PLST']
        c = st['RCHT']
        self.towns = {}
        for i in range(len(c.rows)):
            n = c.get(i, 'RCHD')
            self.towns[n] = (c.get(i, 'RCHN'), STATES[n >> 8] if n >> 8 < len(STATES) else '')
        self.rows = {}
        for t in (self.play, self.plst):
            for i in range(len(t.rows)):
                self.rows.setdefault((t is self.plst, t.get(i, 'TGID')), []).append(i)
        s = db['STAD']
        self.stadiums = {s.get(i, 'SGID'): dict(name=s.get(i, 'SNAM'), city=s.get(i, 'SCIT'), seats=s.get(i, 'SCAP')) for i in range(len(s.rows))}
        self.facts = {str(k): v for k, v in custom_teams.facts({int(k): v for k, v in self._json('season_2026/fcs_facts.json').items()}).items()}
        self.teams, self.conferences = self._teams(db)
        self._fields(db)
        self.logos = {}
        lib = self.menus.read(LOGO_LIBRARY)
        for e in Archive(lib).ents:
            if e['key'][4:] == LOGO:
                self.logos[int.from_bytes(e['key'][:4], 'little')] = (lib, e)
        self.packs, self.figure_cache = {}, None

    @staticmethod
    def _json(name):
        path = os.path.join(MODS, *name.split('/'))
        if not os.path.exists(path):
            return {}
        with open(path, encoding='utf-8') as f:
            return json.load(f)

    def _teams(self, db):
        t, out, c = db['TEAM'], {}, db['CONF']
        conf = {c.get(i, 'CGID'): c.get(i, 'CNAM') for i in range(len(c.rows))}
        leagues = {}
        for i in range(len(t.rows)):
            g = lambda f: t.get(i, f)
            tid, kind = g('TGID'), g('TTYP')
            fact = self.facts.get(str(tid))
            if kind not in (0, 1) or kind == 1 and not fact:
                continue
            league = f'{g("CGID")}' if kind == 0 else 'f:' + fact['league']
            leagues.setdefault(league, conf.get(g('CGID'), '?') if kind == 0 else fact['league'])
            where = self.stadiums.get(g('SGID'), {}) if kind == 0 else dict(name=fact['stadium'][0], city=g('TMCC').split(', ')[0], seats=fact['stadium'][1])
            out[tid] = dict(id=tid, kind='FBS' if kind == 0 else 'FCS', name=g('TDNA'), nick=g('TMNA'), short=g('TSNA'), campus=g('TMCC'), code=g('CSAT'), logo=g('TLGL'),
                            c1=[g('TBCR'), g('TBCG'), g('TBCB')], c2=[g('TB2R'), g('TB2G'), g('TB2B')], rival=g('TRIV'), league=league, stadium=where,
                            ovr=g('TROV'), off=g('TROF'), dfn=g('TRDE'))
        real = {k: dict(id=k, name=v, kind='FCS' if k[0] == 'f' else 'FBS') for k, v in leagues.items()}
        return out, real

    def _fields(self, db):
        """Each team's field: the code of its package; field_of: the school whose stadium (and field) it shares."""
        t, s = db['TEAM'], db['STAD']
        fields, owner = {s.get(i, 'SGID'): s.get(i, 'FLID') for i in range(len(s.rows))}, {}
        for i in range(len(t.rows)):
            x = self.teams.get(t.get(i, 'TGID'))
            if not x:
                continue
            code = fields.get(t.get(i, 'SGID'), x['code']) if x['kind'] == 'FBS' else x['code']
            x['field'] = code if key(code + '_FIELD_BIG') in self.ig else None
            if code == x['code']:
                owner[code] = x['id']
        for x in self.teams.values():
            if x['field'] and x['field'] != x['code'] and x['field'] in owner:
                x['field_of'] = owner[x['field']]

    def roster(self, tid):
        """Players in the order of the roster files (inside a position that is the depth chart)."""
        fcs = self.teams[tid]['kind'] == 'FCS'
        t, out = self.plst if fcs else self.play, []
        for i in self.rows.get((fcs, tid), ()):
            g = lambda f: t.get(i, f)
            town, state = self.towns.get(g('RCHD'), ('', ''))
            out.append(dict(id=g('PGID'), first=g('PFNA'), last=g('PLNA'), no=g('PJEN'), pos=POSITIONS[g('PPOS')], cls=CLASSES[g('PYEA')], rs=g('PRSD'), height=g('PHGT'),
                            weight=g('PWGT') + 160, ovr=g('POVR'), town=town, state=state, hand=g('PHAN'), face=g('PGHE'), r=[g(f) for f in RATINGS]))
        out.sort(key=lambda p: p['id'])
        return out

    def like(self, pos, ovr, height, weight):
        """Ratings of the player in the game who is most like that, by the rule the build uses (mods/season_2026/season.py)."""
        t = self.play
        if not hasattr(self, 'pool'):
            self.pool = {}
            for i in range(len(t.rows)):
                self.pool.setdefault(t.get(i, 'PPOS'), []).append((t.get(i, 'POVR'), t.get(i, 'PHGT'), t.get(i, 'PWGT') + 160, i))
        k = min(self.pool[POSITIONS.index(pos)], key=lambda k: 8 * abs(k[0] - ovr) + abs(k[1] - height) + abs(k[2] - weight) / 6)
        return [t.get(k[3], f) for f in RATINGS]

    def new_roster(self, tid):
        """68 made-up players, as strong as this FCS team: first and last names of all FCS players, shuffled."""
        rnd, t, out, taken = random.Random(), self.plst, [], set()
        every = [i for (fcs, team), l in self.rows.items() if fcs and str(team) in self.facts for i in l]
        for p in self.roster(tid)[:68]:
            while True:
                first, last, home = (rnd.choice(every) for _ in range(3))
                first, last = t.get(first, 'PFNA'), t.get(last, 'PLNA')
                if last not in taken:
                    break
            taken.add(last)
            town, state = self.towns.get(t.get(home, 'RCHD'), (p['town'], p['state']))
            r = self.like(p['pos'], p['ovr'], p['height'], p['weight'])
            out.append(dict(p, id=None, src=None, first=first, last=last, town=town, state=state, r=r, base=dict(pos=p['pos'], ovr=p['ovr'], r=r)))
        return out

    # -------------------------------------------------------------- pictures
    def logo(self, n):
        if n not in self.logos:
            return None
        lib, e = self.logos[n]
        x = lib[e['off']:e['off'] + e['z']]
        return picture(zlib.decompress(x) if e['flag'] & 1 else x)

    def package(self, name):
        """Files of a uniform package; it may be one of an add-on."""
        name = name.upper()
        if name not in self.packs:
            k = key(name)
            if k in self.ig:
                pkg = self.ig.read(k)
            else:
                path = next((p for p in self._addons() if os.path.basename(p).upper() == name + '.AST'), None)
                if not path:
                    return None
                with open(path, 'rb') as f:
                    pkg = f.read()
            if len(self.packs) > 24:
                self.packs.pop(next(iter(self.packs)))
            found = self.packs[name] = {}
            try:
                for n, _, x in files(pkg):
                    found[n] = x
            except (zlib.error, struct.error, ValueError):
                pass                                    # (a damaged add-on: what could be read of it)
        return self.packs[name]

    def _addons(self):
        if not hasattr(self, 'addon_files'):
            top = os.path.join(self.folder, 'dlc')
            self.addon_files = [os.path.join(d, f) for d, _, l in os.walk(top) for f in l]
        return self.addon_files

    def texture(self, package, end):
        """A picture of a uniform package."""
        pack = self.package(package) or {}
        if end.startswith('SHOE_'):
            name, _ = self.shoes(package).get(end[5:], (None, None))
            if name not in pack:
                if not hasattr(self, 'shoe_pictures'):
                    self.shoe_pictures = {n: x for n, _, x in files(self.boot.read(SHOE_PICTURES))}
                pack = self.shoe_pictures
            return picture(pack[name]) if name in pack else None
        n = choose(pack, end)
        return picture(pack[n]) if n else None

    def shoes(self, package):
        x = next((d for d in (self.package(package) or {}).values() if d[:3] == b'RSF'), None)
        return shoes(x) if x else {}

    def field(self, code):
        pack = self.package(code + '_FIELD_BIG') or {}
        n = next((n for n in pack if n.endswith('FIELD_COL')), None)
        return picture(pack[n]) if n else None

    def grain(self):
        if not hasattr(self, 'grass'):
            self.grass = field_paint.grain(self.field(field_paint.PLAIN))
        return self.grass

    def uniforms(self, tid):
        """The team's sets: name -> jersey, helmet and pants package (the first of each kind)."""
        code, sets, pieces = self.teams[tid]['code'], {}, []
        lists = [self.ig.read(key(code + '_MIXANDMATCH'))] if key(code + '_MIXANDMATCH') in self.ig else []
        for p in self._addons():
            if os.path.basename(p).upper().startswith(code + '_PACK') and p.lower().endswith('.xml'):
                with open(p, 'rb') as f:
                    lists.append(f.read())
        for xml in lists:
            xml = xml.decode('latin1')
            for s in re.findall(r'<officialType name="([^"]*)"', xml):
                sets.setdefault(s, {})
            for attrs, body in re.findall(r'(?s)<part ([^>]*)>(.*?)</part>', xml):
                kind = re.search(r'type="([^"]*)"', attrs)
                name, big = re.search(r'name="([^"]*)"', attrs), re.search(r'<bigfile name="([^"]*)"', body)
                if not kind or not big or kind[1] not in KINDS:
                    continue
                place = re.search(r'<uvSet value="([^"]*)"', body)
                pieces.append(dict(kind=kind[1], name=name[1], package=big[1], uv=place and place[1]))
                for s in re.findall(r'<official name="([^"]*)"', body):
                    if kind[1] == 'shoes':              # (of two pairs for one uniform the game takes the last)
                        sets.setdefault(s, {})[kind[1]] = big[1]
                    sets.setdefault(s, {}).setdefault(kind[1], big[1])
        return dict(sets=[dict(name=k, **v) for k, v in sets.items() if v.keys() & {'jersey', 'helmet', 'pants'}], pieces=pieces)

    def scene(self, package):
        """What a uniform package has as values: where numbers and name are (offset, scale), colours of the face mask and of the pads."""
        x, out = next((d for d in (self.package(package) or {}).values() if d[:3] == b'RSF'), b''), {}
        if b'shoeLowCutNike_mat\0' in x:
            return dict(shoes={k: tone for k, (_, tone) in shoes(x).items()})
        for k, name in (('chest', b'Base_Torso_Num_Chest'), ('back', b'Base_Torso_Num_Back'), ('shoulder', b'Base_Torso_Num_ShoulderL'), ('name', b'Base_Torso_name')):
            at = x.find(name + b'\0')
            at = x.find(b'stripeOverlayOffsetScale\0', at) if at >= 0 else -1
            if at >= 0:
                out[k] = [round(v, 4) for v in struct.unpack_from('>4f', x, at + 25)]
        at = x.rfind(b'facemask_mat\0')
        for k, at in (('mask', x.find(b'baseColor\0', at) + 1 if at >= 0 else 0), ('pads', x.find(b'modColor\0'))):
            if at > 0:
                out[k] = [max(0, min(255, round(v * 255))) for v in struct.unpack_from('>3f', x, at + 9)]
        return out

    # -------------------------------------------------------------- the figure
    def figure(self):
        """The player as one file: a JSON line (parts: kind, vertices, triangles, floats per texture coordinate), then the numbers."""
        if self.figure_cache:
            return self.figure_cache
        head, blob, models = [], bytearray(), {}
        for kind, model, start, end in FIGURE:
            if model not in models:
                x = self.boot.read(bytes.fromhex(MODELS[model]))
                if x[:4] == b'BGFA':
                    x = next(d for _, _, d in files(x) if d[:4] == b'RSF\0')
                models[model] = Model(x)
            m, seen = models[model], set()
            for name, mesh, mat in m.parts:
                if not name.startswith(start) or end not in name or start == 'arm' and '_BL1Shape' not in name:
                    continue
                plain = re.sub('<#>.*', '', name)
                if start.startswith(('glove', 'shoe')) and plain[:20] in seen or (plain, mat) in seen and start != 'arm' and kind != 'jersey':
                    continue                    # the same shape again in another colour
                seen |= {plain[:20], (plain, mat)}
                pos, uv, tri = m.part(mesh, two=kind in ('jersey', 'sleeve', 'hidden'))
                head.append(dict(kind=kind, name=plain, mat=mat, vertices=len(pos) // 3, triangles=len(tri) // 3, uv=len(uv) * 3 // len(pos)))
                blob += struct.pack(f'<{len(pos)}f{len(uv)}f{len(tri)}I', *pos, *uv, *tri)
        text = json.dumps(head).encode()
        text += b' ' * (-(len(text) + 4) % 4)
        self.figure_cache = struct.pack('<I', len(text)) + text + bytes(blob)
        return self.figure_cache
