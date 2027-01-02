"""Real FCS schools (and FIU) and the 2026 season (season_2026/season.py) for College Football Revamped (Xbox 360 release).

    python mods/add_fcs.py <mod folder> [<out folder> [<team ids>]]          e.g. bin/ncaa14_data/mods/cfbr

Revamped ships the uniforms of 13 FCS schools as alternates of its "FCS Midwest" team and the logos of about 60 as unused
images of its logo library. This makes each of the 13 a team of its own: four take over FCS East, West, Midwest and
Southeast, nine are added. The result is three overlays (qkl_boot, qkl_fe2ig, qkl_misc: <archive>.ast.ovl) next to the
mod's archives, which stay as they are; delete the .ovl files to go back. The exe has to be one with the FCS hooks at the
end of runtime_latest/hooks.cpp: they put the teams on the Play Now list and give them players.
"""
import mmap
import os
import re
import struct
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from build_mod import ART, Archive, width  # noqa: E402
from tdb import Tdb  # noqa: E402
from xpr2 import to_xpr2  # noqa: E402
from season_2026 import conferences, fcs_rosters, playoff, season  # noqa: E402
import custom_teams  # noqa: E402
import custom_uniforms  # noqa: E402
import custom_fields  # noqa: E402
import fbs_teams  # noqa: E402
import delaware  # noqa: E402
import fcs_dynasty  # noqa: E402
import fcs_fields  # noqa: E402
import fcs_real  # noqa: E402
import fcs_schools  # noqa: E402
import jacksonville  # noqa: E402
import liberty_sacramento  # noqa: E402
import kennesaw  # noqa: E402
import new_mexico_state  # noqa: E402
import sam_houston  # noqa: E402
import umass_uconn  # noqa: E402
import school_pack  # noqa: E402
import season_badge  # noqa: E402
import stadium_light  # noqa: E402
from fbs_teams import FBS  # noqa: E402

# team id, code, name of its uniforms in FCS Midwest's list, name, nickname, short name, campus, logo, first colour,
# second colour, rival's team id, city id (CITY table; None keeps the template's), generic team it is copied from,
# school whose cheerleaders wear similar colours
SCHOOLS = [
    (163, 'NDSUXX', 'North Dakota St.', 'North Dakota State', 'Bison', 'NDSU', 'Fargo, ND', 167, (10, 86, 64), (255, 200, 46), 161, None, 163, 'BAYLOR'),
    (161, 'SDSTXX', 'South Dakota St.', 'South Dakota State', 'Jackrabbits', 'SDSt', 'Brookings, SD', 180, (0, 51, 160), (255, 209, 0), 163, None, 161, 'KENTUC'),
    (160, 'YNGSTX', 'Youngstown St.', 'Youngstown State', 'Penguins', 'YSU', 'Youngstown, OH', 198, (200, 16, 46), (255, 255, 255), 170, 244, 160, 'WISCON'),
    (164, 'CARKXX', 'Central Arkansas', 'Central Arkansas', 'Bears', 'UCA', 'Conway, AR', 130, (79, 45, 127), (129, 138, 143), 171, None, 164, 'KANSST'),
    (165, 'NIOWAX', 'Northern Iowa', 'Northern Iowa', 'Panthers', 'UNI', 'Cedar Falls, IA', 169, (75, 17, 111), (255, 204, 0), 172, 219, 163, 'LSUXXX'),
    (166, 'NDAKXX', 'North Dakota', 'North Dakota', 'Fighting Hawks', 'UND', 'Grand Forks, ND', 166, (0, 154, 68), (255, 255, 255), 163, None, 161, 'NTEXAS'),
    (167, 'SDAKXX', 'South Dakota', 'South Dakota', 'Coyotes', 'USD', 'Vermillion, SD', 179, (173, 0, 0), (255, 255, 255), 161, None, 160, 'UTAHXX'),
    (168, 'ILLSTX', 'Illinois St.', 'Illinois State', 'Redbirds', 'ILST', 'Normal, IL', 151, (206, 17, 38), (255, 255, 255), 170, 122, 163, 'LOUISV'),
    (169, 'MOSTXX', 'Missouri St.', 'Missouri State', 'Bears', 'MoSt', 'Springfield, MO', 160, (94, 0, 9), (255, 255, 255), 170, 106, 164, 'TEXAAM'),
    (170, 'SILLXX', 'Southern Illinois', 'Southern Illinois', 'Salukis', 'SIU', 'Carbondale, IL', 182, (114, 0, 0), (255, 255, 255), 173, 80, 161, 'TEXAAM'),
    (171, 'NICHXX', 'Nicholls St.', 'Nicholls State', 'Colonels', 'Nich', 'Thibodaux, LA', 165, (174, 19, 42), (166, 168, 171), 164, 21, 164, 'ALBAMA'),
    (172, 'DRAKEX', 'Drake', 'Drake', 'Bulldogs', 'Drake', 'Des Moines, IA', 141, (0, 68, 119), (255, 255, 255), 165, None, 160, 'DUKEXX'),
    (173, 'SEMOXX', 'SE Missouri St.', 'SE Missouri State', 'Redhawks', 'SEMO', 'Cape Girardeau, MO', 178, (200, 16, 46), (0, 0, 0), 170, 54, 160, 'TXTECH'),
    # an FBS school: James Madison has its old place (and its code FIUXXX), its uniforms are alternates of "FBS Generic"
    (174, 'FIUNIV', 'FIU', 'FIU', 'Panthers', 'FIU', 'Miami, FL', 144, (8, 30, 63), (182, 134, 44), 229, 0, 163, 'NOTDAM'),
    # uniforms, field and stadium from sam_houston.py
    (175, 'SAMHOU', 'Sam Houston', 'Sam Houston', 'Bearkats', 'SHSU', 'Huntsville, TX', 175, (254, 80, 0), (255, 255, 255), 218, 70, 163, 'OKLAST'),
    # kennesaw.py
    (176, 'KENSAW', 'Kennesaw State', 'Kennesaw State', 'Owls', 'KSU', 'Kennesaw, GA', 156, (253, 187, 48), (0, 0, 0), 211, 276, 163, 'MISSOU'),
    # jacksonville.py
    (177, 'JAXSTX', 'Jacksonville State', 'Jacksonville State', 'Gamecocks', 'JSU', 'Jacksonville, AL', 155, (204, 9, 27), (255, 255, 255), 176, 31, 163, 'NCSTAT'),
    # delaware.py
    (178, 'DELAWR', 'Delaware', 'Delaware', 'Blue Hens', 'DEL', 'Newark, DE', 140, (0, 83, 159), (255, 206, 0), 230, 258, 163, 'PITTSB'),
    # new_mexico_state.py
    (179, 'NMSTAT', 'New Mexico State', 'New Mexico State', 'Aggies', 'NMSU', 'Las Cruces, NM', 164, (140, 11, 66), (255, 255, 255), 60, 20, 163, 'NCSTAT'),
    # umass_uconn.py
    (180, 'UCONNH', 'UConn', 'UConn', 'Huskies', 'CONN', 'Storrs, CT', 189, (28, 47, 105), (255, 255, 255), 182, 215, 163, 'NCSTAT'),
    (182, 'UMASSM', 'UMass', 'UMass', 'Minutemen', 'MASS', 'Amherst, MA', 190, (125, 49, 68), (255, 255, 255), 180, 218, 163, 'NCSTAT'),
    # liberty_sacramento.py
    (183, 'LIBRTY', 'Liberty', 'Liberty', 'Flames', 'LIB', 'Lynchburg, VA', 157, (10, 37, 78), (176, 24, 36), 230, 228, 163, 'OLEMIS'),
    (184, 'SACSTA', 'Sacramento State', 'Sacramento State', 'Hornets', 'SAC', 'Sacramento, CA', 173, (4, 74, 50), (196, 178, 118), 29, 78, 163, 'BAYLOR'),
    # fcs_schools.py: 47 more of the FCS
    *fcs_schools.SCHOOLS,
    # fcs_real.py: the 70 others
    *fcs_real.SCHOOLS,
    # made with the team editor
    *custom_teams.schools(),
]
PACKS = {x.TEAM: x for x in (sam_houston.SCHOOL, kennesaw.SCHOOL, jacksonville.SCHOOL, delaware.SCHOOL, new_mexico_state.SCHOOL, umass_uconn.UCONN, umass_uconn.UMASS,
                             liberty_sacramento.LIBERTY, liberty_sacramento.SACRAMENTO)}      # with uniforms, field and stadium of their own
FCS_PACKS = {**fcs_schools.PACKS, **fcs_real.PACKS, **custom_teams.packs()}      # uniforms only
SWAPPED = {'North Dakota'}       # Revamped has the white jersey as Home and the green one as Away
# uniform list and add-on package a school's uniforms are in
WARDROBE = ('D1AAMW', 'CFBR DLC - FCS Teams')
WARDROBES = {'FIU': ('D1AANW', 'CFBR DLC - Misc')}
GENERIC = {160: 'D1AAEX', 161: 'D1AAWX', 163: 'D1AAMW', 164: 'D1AASE'}


MENU_CONSTANTS = bytes.fromhex('df67693bd6f8c1fd')


def key(name):
    """Archive key of a file: 64-bit FNV-1a of its upper-case name without the extension."""
    h = 0xCBF29CE484222325
    for c in name.upper().encode('latin1'):
        h = ((h ^ c) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h.to_bytes(8, 'little')


ROSTER = bytes.fromhex('10519a437e672f09')      # teams, players, coaches, stadiums
STATIC = bytes.fromhex('1447e7e80a5e7bb5')      # generic rosters, equipment, playbooks...
# the empty database the game copies the roster into, also outside Dynasty (the same in both; in a package of its own in boot)
SCHEDULE = bytes.fromhex('acd935f59eec8f0a')            # qkl_misc: schedule templates
INGAME = bytes.fromhex('0516212f20fc8d4c')              # qkl_fe2ig: in-match screens, score bar included
STADIUM_LISTS = bytes.fromhex('3bce8964554d47b1'), bytes.fromhex('7628a46d151056c2')     # qkl_fe2ig: which way they face, tunnels
LOGO_LIBRARY, LOGO = bytes.fromhex('8dc297aa4ca24b09'), bytes.fromhex('45d74e95')     # qkl_interface: the logos (key: TLGL + this)
STADIUM_PICTURES = bytes.fromhex('5d82af804d646888')     # qkl_interface: the menus' picture of each stadium (key: SGID + 73b17a6a)
MENU_PACKAGES = bytes.fromhex('a5cf10ff12c892d9')        # qkl_boot: a package of packages; the menu tiles' badges are in one of them
TILE_BADGES = bytes.fromhex('a32c6d51a420507c')
SCOREBUG = os.path.join(ART, 'cfbr_scorebug_src', 'ingame.pkg')    # cfbr_scorebug.py
TEMPLATE = {'qkl_boot.ast': bytes.fromhex('90f4796404d36046'), 'qkl_misc.ast': bytes.fromhex('00c05291420d7990')}


class Source:
    def __init__(self, folder, name):
        self.path = os.path.join(folder, name)
        self.name = name
        self.f = open(self.path, 'rb')
        self.m = mmap.mmap(self.f.fileno(), 0, access=mmap.ACCESS_READ)
        h = self.m[:64]
        self.a = Archive(self.m[:int.from_bytes(h[16:20], 'little') + int.from_bytes(h[24:28], 'little')])
        self.by = {e['key']: e for e in self.a.ents}
        self.new = {}       # key -> (data, type)

    def read(self, k):
        e = self.by[k]
        r = self.m[e['off']:e['off'] + e['z']]
        return zlib.decompress(r) if e['flag'] & 1 else r

    def latest(self, k):
        """The file with the changes made to it so far; read() is always the mod's own."""
        return self.new[k][0] if k in self.new else self.read(k)

    def put(self, k, data, like):
        self.new[k] = (data, self.by[like]['type'])

    def write(self, folder):
        """The overlay: a new table of contents, then the new files (and any old one the longer table runs over)."""
        a, size = self.a, len(self.m)
        for k, (_, ty) in self.new.items():
            if k not in self.by:
                e = dict(flag=0x10, type=ty, key=k, off=0, z=0, s=0, name=b'\0' * a.nl)
                a.ents.append(e)
                self.by[k] = e
        a.n = len(a.ents)
        tsz = len(a.pre) + a.n * a.es
        end = a.toc_off + tsz
        base = (size + 15) & ~15
        tail = bytearray(base - size)
        moved = 0
        for e in a.ents:
            if e['key'] in self.new:
                data = self.new[e['key']][0]
                e['flag'], e['s'] = 0x10, 0
            elif e['z'] and e['off'] < end:
                data = self.m[e['off']:e['off'] + e['z']]
                moved += 1
            else:
                continue
            e['off'], e['z'] = size + len(tail), len(data)
            tail += data + b'\0' * (-len(data) % 16)
        struct.pack_into('<I', a.hdr, 12, a.n)
        struct.pack_into('<I', a.hdr, 24, tsz)
        head = bytes(a.hdr) + b'\0' * (a.toc_off - 64) + a.toc_bytes()
        assert len(head) == end
        with open(os.path.join(folder, self.name + '.ovl'), 'wb') as f:
            f.write(b'NCAAOVL1' + struct.pack('<QQQ', size, len(head), len(tail)) + head + tail)
        print(f'{self.name}: {len(self.new)} files new or changed, {moved} moved, {len(tail) / 1e6:.1f} MB')


def roster(b, static_b):
    db = Tdb(b)
    t = db['TEAM']
    names = {t.get(i, 'TGID'): i for i in range(len(t.rows))}
    template = {g: bytearray(t.rows[names[g]]) for g in GENERIC}
    rank = max(r for r in (t.get(i, 'TCRK') for i in range(len(t.rows))) if r < 255)
    order = sorted(x[3] for x in SCHOOLS if x[0] not in FBS)
    added = 0
    def dress(i, school):
        """Names, colours and logo of a team."""
        tid, code, _, name, nick, short, campus, logo, c1, c2, rival, city = school[:12]
        for f, v in (('TDNA', name), ('TLNA', {**fcs_real.LONG, **custom_teams.LONG}[name] if name in fcs_real.LONG or name in custom_teams.LONG else name if len(name) <= 17 else 'Jacksonville St.' if tid == 177 else 'E. Tennessee St.' if tid == 193 else re.sub('^(.)[a-z]+ ', r'\1. ', name)), ('TMNA', nick), ('TMNC', nick), ('TSNA', short), ('TMCC', campus),
                     ('CSAT', code), ('TLGL', logo), ('TLGS', logo), ('TRIV', rival)):
            t.set(i, f, v)
        for f, v in zip(('TBCR', 'TBCG', 'TBCB', 'TB2R', 'TB2G', 'TB2B', 'TFRD', 'TFFG', 'TFFB', 'TFOR', 'TFOG', 'TFOB'),
                        (c1 + c2) * 2):
            t.set(i, f, v)
        if city is not None:
            t.set(i, 'TCID', city)

    for pack in PACKS.values():
        pack.stadium_row(db)
    for school in SCHOOLS:
        tid, name, like = school[0], school[3], school[12]
        if tid in FBS:
            fbs_teams.add_team(db, school, lambda i: dress(i, school))
            continue
        if tid in names:
            i = names[tid]
        else:
            i = t.add_copy(names[like])
            added += 1
            rank = min(rank + 1, 254)                           # 8 bits, 255 is none
            t.set(i, 'TCRK', rank)
            t.set(i, 'TMRK', rank)
            t.rows[i][:] = _with(t, i, template[like], ('TCRK', 'TMRK'))
            for f in ('TGID', 'TOID', 'TSID', 'TMCP', 'TGPT'):
                assert t.get(i, f) == like, f
                if f != 'TGPT' or tid < 256:                        # (8 bits; the high-school teams, 610 and up, have a generic team's too)
                    t.set(i, f, tid)
            for f in ('TSI1', 'TMPI', 'TPIO', 'OCAP', 'DCAP'):      # player ids are team id * 70 + n
                t.set(i, f, t.get(i, f) + (tid - like) * 70)
        dress(i, school)
        t.set(i, 'TORD', 433 + order.index(name))                   # place in that list: after the FBS teams, by name
        t.set(i, 'TGRP', 428 + tid - 160)
    conferences.realign(db)
    season.apply(db, Tdb(static_b))
    fcs_rosters.teams(db, [s[0] for s in SCHOOLS if s[0] not in FBS])
    # the game copies the generic players (PLST, DCST) in here, so there has to be room for those of the added teams
    db['PLAY'].grow(added * 70 + len(GENERIC) * 14)
    db['DCHT'].grow(added * 80)
    fcs_dynasty.room_roster(db)
    custom_teams.finish(db)
    print(f'roster: {len(t.rows)} teams, room for {t.max}')
    return db.bytes()


def template_db(b, names):
    """Room for the added teams: rows past the end of a table are dropped without a word."""
    db = Tdb(b)
    added = sum(x[0] not in GENERIC for x in SCHOOLS)
    for n, rows in (('TEAM', 1), ('PLAY', 71), ('DCHT', 90)):
        db[n].grow(added * rows)
    fbs_teams.template(db, SCHOOLS)
    db['STAD'].grow(len(PACKS))
    for pack in PACKS.values():
        pack.stadium_row(db)
    fcs_dynasty.room_template(db)
    conferences.template(db, names)
    playoff.template(db)
    custom_teams.template(db)
    return db.bytes()


def schedules(b, roster_b):
    """The schedules of 2026 and later, and what the exe has to know about them (conferences.txt)."""
    size = struct.unpack_from('>I', b, 8)[0]            # a few bytes follow the database
    db, t = Tdb(b[:size]), Tdb(roster_b)['TEAM']
    counts = conferences.schedule(db, t)
    fcs_dynasty.room_schedule(db)
    return db.bytes() + b[size:], counts


def _with(t, i, template, keep):
    vals = {f: t.get(i, f) for f in keep}
    t.rows[i][:] = template
    for f, v in vals.items():
        t.set(i, f, v)
    return t.rows[i]


def static(b, teams):
    """Rosters of the FCS schools (PLST), their depth charts (DCST) and the per-team equipment tables for the added teams."""
    db = Tdb(b)
    rows = {(n, g): db[n].find(f, g) for g in GENERIC for n, f in
            (('PLST', 'TGID'), ('DCST', 'TGID'), ('GEAR', 'TOID'), ('RACC', 'TOID'), ('TM2R', 'TOID'))}
    for school in SCHOOLS:
        tid, like = school[0], school[12]
        if tid in GENERIC or tid in FBS and 'was_fcs' not in FBS[tid]:
            continue
        for n, ids in (('PLST', ('PGID', 'POID')), ('DCST', ('PGID',)), ('GEAR', ()), ('RACC', ()), ('TM2R', ())):
            if tid in FBS and n not in ('PLST', 'DCST'):
                continue
            t = db[n]
            for r in rows[n, like]:
                i = t.add_copy(r)
                for f in ('TGID', 'TOID', 'PLIX'):
                    if f in t.fields:
                        t.set(i, f, tid)
                for f in ids:
                    t.set(i, f, t.get(i, f) + (tid - like) * 70)
    for school in SCHOOLS:          # afterwards: this may delete rows
        if school[0] in FBS:
            fbs_teams.static(db, school, season.FIRST_YEAR)
    campus = {s[0]: (s[6].rpartition(', ')[0], fcs_rosters.STATE[s[6][-2:]]) for s in SCHOOLS if s[0] not in FBS}
    fcs_rosters.static(db, Tdb(teams), campus)
    fcs_dynasty.room_static(db)
    custom_teams.static(db)
    return db.bytes()


def uniforms(xml, school):
    """The Home and Away sets of one school out of a generic team's uniform list."""
    kinds = [k for k in ('jersey', 'helmet', 'pants', 'socks', 'shoes', 'gloves') if f'<partType name="{k}"/>' in xml]
    out = ['<?xml version="1.0" ?><root>'] + [f'  <partType name="{k}"/>' for k in kinds]
    out += ['', '  <officialType name="Home"/>', '  <officialType name="Away"/>', '']
    seen = {'Home': set(), 'Away': set()}
    for name, attrs, body in re.findall(r'<part name="([^"]*)"([^>]*)>(.*?)</part>', xml, re.S):
        sets = [s for s in seen if f'<official name="{s} - {school}"/>' in body]
        if not sets:
            continue
        kind = re.search(r'type="([^"]*)"', attrs).group(1)
        if kind == 'jersey' and school in SWAPPED:
            other = {'Home': 'Away', 'Away': 'Home'}
            sets = [other[s] for s in sets]
            name = re.sub('^(Home|Away)', lambda m: other[m.group(1)], name)
            attrs = re.sub('dark|light', lambda m: {'dark': 'light', 'light': 'dark'}[m.group(0)], attrs)
        for s in sets:
            seen[s].add(kind)
        name = {'Home - ' + school: 'Home', 'Away - ' + school: 'Away'}.get(name, name)
        lines = [x.strip() for x in re.sub(r'<official name="[^"]*"/>', '', body).splitlines() if x.strip()]
        out += [f'  <part name="{name}"{attrs}>'] + ['    ' + x for x in lines]
        out += [f'    <official name="{s}"/>' for s in sets] + ['  </part>']
    for s, k in seen.items():
        if not k >= {'jersey', 'helmet', 'pants'}:
            raise ValueError(f'{school}: {s} uniform is incomplete ({sorted(k)})')
    return ('\r\n'.join(out + ['</root>', ''])).encode('latin1')


def rebuild(pkg, change):
    """The same package with change(entry, data) applied to its files; None keeps a file as it is."""
    a = Archive(pkg)
    blobs = []
    for e in a.ents:
        raw = pkg[e['off']:e['off'] + e['z']]
        s = e['s']
        data = change(e, zlib.decompress(raw) if e['flag'] & 1 else raw)
        if data is not None:
            raw = zlib.compress(data, 9) if e['flag'] & 1 else data
            s = len(data) - len(raw) if e['flag'] & 1 else s
        blobs.append((raw, s))
    first = pos = min(e['off'] for e in a.ents)
    out = bytearray()
    for e, (raw, s) in zip(a.ents, blobs):
        out += b'\0' * (-(pos + len(out)) % (1 << a.sh))
        e['off'], e['z'], e['s'] = pos + len(out), len(raw), s
        out += raw
    a.zb = max(a.zb, width(max(e['z'] for e in a.ents)))
    assert len(a.toc_bytes()) == a.tsz
    return bytes(pkg[:a.toc_off]) + a.toc_bytes() + bytes(pkg[a.toc_off + a.tsz:first]) + bytes(out)


def with_file(pkg, k, data, like):
    """The same package with one more file, of the kind of file `like`."""
    a = Archive(pkg)
    assert k not in [e['key'] for e in a.ents]
    order = [int.from_bytes(e['key'], 'little') for e in a.ents]
    blobs = {e['key']: pkg[e['off']:e['off'] + e['z']] for e in a.ents}
    e = dict(next(e for e in a.ents if e['key'] == like), key=k)
    blobs[k] = zlib.compress(data, 9) if e['flag'] & 1 else data
    e['z'], e['s'] = len(blobs[k]), len(data) - len(blobs[k]) if e['flag'] & 1 else e['s']
    a.ents.append(e)
    if order == sorted(order):
        a.ents.sort(key=lambda e: int.from_bytes(e['key'], 'little'))
    elif [e['key'] for e in a.ents[:-1]] == sorted(blobs.keys() - {k}):
        a.ents.sort(key=lambda e: e['key'])
    a.n, a.zb = len(a.ents), max(a.zb, width(e['z']))
    a.ob = max(a.ob, width((sum(map(len, blobs.values())) + (len(blobs) << a.sh) + a.toc_off + a.tsz) * 2 >> a.sh))
    size = len(a.pre) + a.n * a.es
    pos, out = a.toc_off + size, bytearray()
    for e in a.ents:
        out += b'\0' * (-(pos + len(out)) % (1 << a.sh))
        e['off'] = pos + len(out)
        out += blobs[e['key']]
    toc = a.toc_bytes()
    assert len(toc) == size
    struct.pack_into('<I', a.hdr, 12, a.n)
    struct.pack_into('<I', a.hdr, 24, size)
    a.hdr[35], a.hdr[36] = a.ob, a.zb
    return bytes(a.hdr) + bytes(pkg[64:a.toc_off]) + toc + bytes(out)


def recode(pkg, old, new):
    """A package whose files are named after another team code (same length, so nothing moves)."""
    nl = Archive(pkg).nl

    def change(e, data):
        name = e['name'].split(b'\0')[0].decode('latin1')
        if name and key(name) == e['key']:
            name = name.replace(old, new)
            e['key'], e['name'] = key(name), name.encode('latin1').ljust(nl, b'\0')
        if data[:4] != b'RSF\0':
            return None
        for o, n in ((old, new), (old.lower(), new.lower())):
            data = data.replace(o.encode(), n.encode())
        return data
    return rebuild(pkg, change)


def clone_choices(xml, like, codes):
    """Stadium art lists: give every new code the entries of a generic team."""
    def many(m):
        return m.group(0) + ''.join(m.group(0).replace(f'Name="{like}"', f'Name="{c}"', 1) for c in codes)
    xml, n = re.subn(rf'\s*<selectionChoice Name="{like}">.*?</selectionChoice>', many, xml, flags=re.S)
    xml, k = re.subn(rf'\s*<Team Name="{like}" />', many, xml)
    assert n + k, like
    return xml


def release_year(pkg):
    """The menus' script constant NCAA_RELEASE_YEAR (the "2013 Season" tile, the years of a coach's contract)."""
    hits = []

    def change(e, data):
        if data[:4] != b'Apt ' or data.count(b'\xb6\x07\xdd') != 1:
            return None
        hits.append(e['key'])
        return data.replace(b'\xb6\x07\xdd', b'\xb6' + season.FIRST_YEAR.to_bytes(2, 'big'))
    pkg = rebuild(pkg, change)
    assert len(hits) == 1, hits
    return pkg


def main(folder, out=None, only=None):
    global SCHOOLS
    if only:                    # for testing: just these team ids
        SCHOOLS = [s for s in SCHOOLS if s[0] in only]
    out = out or folder
    os.makedirs(out, exist_ok=True)
    codes = [s[1] for s in SCHOOLS]
    boot, ig, misc, menus, stream = (Source(folder, f'qkl_{n}.ast') for n in ('boot', 'fe2ig', 'misc', 'interface', 'stream'))
    # five of these codes are left over from EA with an empty uniform list
    taken = [c for c in codes for s in (boot, ig) if key(c + '_MIXANDMATCH') in s.by and b'<bigfile' in s.read(key(c + '_MIXANDMATCH'))]
    if taken:
        raise SystemExit(f'codes already in use: {taken}')
    teams = roster(boot.read(ROSTER), boot.read(STATIC))
    boot.put(ROSTER, teams, ROSTER)
    games, counts = schedules(misc.read(SCHEDULE), teams)
    misc.put(SCHEDULE, games, SCHEDULE)
    names = conferences.names_of(Tdb(teams)['TEAM'])
    for s in (boot, misc):
        k = TEMPLATE[s.name]
        d = s.read(k)
        s.put(k, rebuild(d, lambda e, x: template_db(x, names)) + bytes(fcs_dynasty.BOOT_TEMPLATE_ROOM) if d[:4] == b'BGFA' else template_db(d, names), k)
    data = static(boot.read(STATIC), teams)
    for s in (boot, ig, stream):        # (Dynasty's menus, which simulate the games, read qkl_stream's)
        s.put(STATIC, data, STATIC)
    for s in (boot, ig, menus):     # (the menus after a match come from qkl_interface)
        s.put(MENU_CONSTANTS, release_year(s.read(MENU_CONSTANTS)), MENU_CONSTANTS)
    mw = key('D1AAMW_MIXANDMATCH')
    for tid, code, school, *_, like, cheer in SCHOOLS:
        u = b''
        if tid in PACKS:
            PACKS[tid].build(ig, key, rebuild, recode, mw)
        elif tid in FCS_PACKS:
            FCS_PACKS[tid].build(ig, key, rebuild, recode, mw)
        else:
            wearer, package = WARDROBES.get(school, WARDROBE)
            u = uniforms(ig.read(key(wearer + '_MIXANDMATCH')).decode('latin1'), school)
            ig.put(key(code + '_MIXANDMATCH'), u, mw)
        # add-on packages only serve the team they were made for, so the pieces go in with the game's own
        for piece in re.findall(r'<bigfile name="([^"]*)"', u.decode('latin1')):
            if key(piece) not in ig.by:
                with open(os.path.join(folder, 'dlc', package, 'Content', piece + '.ast'), 'rb') as f:
                    ig.put(key(piece), f.read(), key('GENERIC_SOCKSX_WHITE_BIG'))
        g = GENERIC[like]
        for part, src in (('_HOME_CLUSTERPLAYER', g), ('_AWAY_CLUSTERPLAYER', g), ('_BOTH_CLUSTERCHEERLEADER', cheer)):
            k = key(src + part + '_BIG')
            if key(code + part + '_BIG') in ig.new:       # the school's own
                continue
            ig.put(key(code + part + '_BIG'), recode(ig.read(k), src, code), k)
    for e in list(ig.a.ents):       # the lists of stadium art by team code
        if e['z'] > 400_000 or not e['flag'] & 1:
            continue
        d = ig.read(e['key'])
        if b'<selectionChoice Name="D1AAMW"' in d:
            continue        # a list of choices holds 255 names at most, those past that are never found; the game gives a school that is missing the generic one (field.cpp)
        if b'Name="D1AAMW"' in d and e['key'] != mw:
            ig.put(e['key'], clone_choices(d.decode('latin1'), 'D1AAMW', codes).encode('latin1'), e['key'])
    for pack in PACKS.values():
        for k in STADIUM_LISTS:
            ig.put(k, pack.stadium_lists(ig.latest(k).decode('latin1')).encode('latin1'), k)
        menus.put(STADIUM_PICTURES, with_file(menus.latest(STADIUM_PICTURES), *pack.menu_picture(menus.latest(STADIUM_PICTURES))), STADIUM_PICTURES)
    fcs_fields.update(folder)
    fcs_fields.put(ig, key, recode, rebuild)
    for new, old in fcs_dynasty.STADIUMS.items():       # the pictures of the stadiums a school from the launcher's list may have
        menus.put(STADIUM_PICTURES, with_file(menus.latest(STADIUM_PICTURES), *school_pack.menu_copy(menus.latest(STADIUM_PICTURES), new, old)), STADIUM_PICTURES)
    pictures = {struct.pack('<I', n + k) + LOGO: to_xpr2(d) for n, d in {**fcs_schools.logos(), **fcs_real.logos(), **custom_teams.logos()}.items() for k in (0, 340)}     # 340: the score bar's
    menus.put(LOGO_LIBRARY, rebuild(menus.latest(LOGO_LIBRARY), lambda e, d: pictures.get(e['key'])), LOGO_LIBRARY)
    teams_, places = Tdb(teams)['TEAM'], Tdb(teams)['STAD']
    codes_ = {teams_.get(i, 'TGID'): teams_.get(i, 'CSAT') for i in range(len(teams_.rows))}
    fields = {places.get(i, 'SGID'): places.get(i, 'FLID') for i in range(len(places.rows))}
    fields = {teams_.get(i, 'TGID'): fields.get(teams_.get(i, 'SGID')) for i in range(len(teams_.rows)) if teams_.get(i, 'TTYP') == 0}     # (FCS schools: their own, fcs_fields.py)
    custom_uniforms.put(ig, folder, menus.latest(LOGO_LIBRARY), {**{t.get(i, 'TGID'): t.get(i, 'CSAT') for t in [Tdb(teams)['TEAM']] for i in range(len(t.rows))}} if not only else {s[0]: s[1] for s in SCHOOLS})
    custom_fields.put(ig, menus.latest(LOGO_LIBRARY), codes_, fields, key, recode, rebuild)
    for stadium, k in stadium_light.STADIUMS.items():
        ig.put(k, stadium_light.package(ig.read(k), stadium, rebuild), k)
    assert MENU_PACKAGES not in boot.new
    done = []

    def badge(e, d):
        new = season_badge.badge_2026(d) if d[:4] == b'DDS ' else None
        done.extend([1] if new else [])
        return new
    package = rebuild(boot.read(MENU_PACKAGES), lambda e, d: rebuild(d, badge) if e['key'] == TILE_BADGES else None)
    if done:
        boot.put(MENU_PACKAGES, package, MENU_PACKAGES)
    else:
        print("the Season tile's badge is not the one season_badge.py knows: left as it is")
    if os.path.exists(SCOREBUG):
        with open(SCOREBUG, 'rb') as f:
            ig.put(INGAME, f.read(), INGAME)
        print('with the ESPN scorebug (mods/cfbr_scorebug_src)')
    for s in (boot, ig, misc, menus, stream):
        if s.new:
            there = os.path.join(out, s.name + '.ovl')
            if os.path.exists(there):       # may be a hard link: never written into
                os.remove(there)
            s.write(out)
    with open(os.path.join(out, 'firstyear.txt'), 'w') as f:
        f.write(f'{season.FIRST_YEAR}\n')
    conferences.write(os.path.join(out, 'conferences.txt'), names, *counts)
    if not only:
        fcs_dynasty.build(out)


if __name__ == '__main__':
    if len(sys.argv) not in (2, 3, 4):
        raise SystemExit(__doc__)
    main(*sys.argv[1:3], *[{int(x) for x in a.split(',')} for a in sys.argv[3:]])
