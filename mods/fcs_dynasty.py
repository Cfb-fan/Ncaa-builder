"""Any of the 128 FCS schools as a full Dynasty team, one at a time.

Dynasty only offers FBS teams, and has room for 144 of them (recomp/fix_team_limit.py): 138 are taken. So the files made by add_fcs.py
have the room for one more team in every table (`room_*`), and fcs_dynasty.bin says for each FCS school which bytes of those files have to
change to put it there. The exe lays the chosen one (NCAA_FCS=team id, set by the launcher) over the files as the game reads them (fs.cpp).
The team is an independent with its real schedule of 2026; the other 127 stay what they were.

  python mods/fcs_dynasty.py <folder with the .ovl files> [team id,...]     writes fcs_dynasty.bin there (add_fcs.py does it as well)

fcs_dynasty.bin (little endian): NCAAFCS1, number of schools; per school: team id, offset, size, name (36 bytes); then for each the
changes: archive (0-3, see ARCHIVES), size, offset in the archive (64 bits), bytes.
"""
import concurrent.futures
import json
import os
import random
import re
import struct
import sys
import zlib

import custom_teams
import fcs_fields
import tdb
from build_mod import Archive
from season_2026 import conferences, fcs_rosters, playoff, season
from season_2026.season import POS, SLOTS
from tdb import Tdb

HERE = os.path.dirname(os.path.abspath(__file__))
ARCHIVES = ('qkl_boot.ast', 'qkl_fe2ig.ast', 'qkl_misc.ast', 'qkl_stream.ast')
NAME = 'fcs_dynasty.bin'
LOOK = 211                      # Western Kentucky: equipment, playbook and the like, as for the other new FBS teams
COACH_IDS = (460, 461, 462)     # free ones, apart from those fbs_teams.py hands out from 393 on
# stadium id in the menus -> the stadium it looks like
STADIUMS = {236: 222, 237: 87}
DOMES = {'Northern Iowa', 'North Dakota', 'South Dakota', 'Idaho', 'Idaho State', 'Northern Arizona'}
LATER = 29                      # seasons after the first in which the school keeps its FCS opponents
BOOT_TEMPLATE_ROOM = 6000       # the packed template of qkl_boot differs in size from school to school
KEEP = ('TDNA TLNA TMNA TMNC TSNA TMCC CSAT TLGL TLGS TRIV TCID TBCR TBCG TBCB TB2R TB2G TB2B TFRD TFFG TFFB TFOR TFOG TFOB TGPT TCRK TMRK TPRX '
        'TROV TROF TRDE TRST TRQB TRRB TWRR TROL TRDL TRLB TRDB TSI1 TSI2 TMPI TPIO DCAP OCAP').split()


# --- room for one team, in the files every school shares ----------------------------------------------------------------
def room_roster(db):
    for n, rows in dict(PLAY=70, DCHT=sum(SLOTS), COCH=3, CSKL=3, STAD=1).items():
        db[n].grow(rows)


def room_static(db):
    look = lambda n, f: len(db[n].find(f, LOOK))
    for n, rows in dict(COCH=3, LOLB=look('LOLB', 'TGID'), TFCT=3, SRRC=look('SRRC', 'RCDM'), DYWT=look('DYWT', 'TGID'), RACC=1, GEAR=1, TM2R=1, TSPH=33).items():
        db[n].grow(rows)


def room_template(db):
    for n, rows in dict(RBKS=2 * 27, TPDA=2 * len(db['TPDA'].find('TGID', LOOK)), TPHS=len(db['TPHS'].find('TGID', LOOK)), COCH=3, CSKL=3, CPRF=3, STAD=2).items():
        db[n].grow(rows)
    for n in db.order:          # as in fbs_teams.template
        t = db[n]
        if n not in ('TEAM', 'PLAY', 'DCHT', 'TPDA') and ('TGID' in t.fields or 'SGNM' in t.fields) and t.max >= 119 and n not in ('SCRT', 'TPHS'):
            t.grow(-(-t.max // 126))


def room_schedule(db):
    db['SKNW'].grow(13 + (13 if custom_teams.NEW else 12) * LATER)      # (a new school's games are a 13th for some)


# --- one school ---------------------------------------------------------------------------------------------------------
def facts():
    with open(os.path.join(HERE, 'season_2026', 'fcs_facts.json'), encoding='utf-8') as f:
        return custom_teams.facts({int(k): v for k, v in json.load(f).items()})


def put(t, key, tid, rows):
    """These records (bytes) are the ones of this id: over the ones it has, then in spare rows. The table keeps its size."""
    have = t.find(key, tid)
    assert len(have) <= len(rows) and len(rows) - len(have) <= t.spare, (t.name, len(have), len(rows), t.spare)
    size = t.max
    have += [t.add_copy(0) for _ in range(len(rows) - len(have))]
    for i, b in zip(have, rows):
        t.rows[i][:] = b
        t.set(i, key, tid)
    assert t.max == size
    return have


def like(t, key, tid, **also):
    """The rows of the team it looks like, under its own id."""
    out = put(t, key, tid, [bytes(t.rows[r]) for r in t.find(key, LOOK)])
    for i in out:
        for f, v in also.items():
            t.set(i, f, v)
    return out


def text(s):
    return s.replace('’', "'").encode('latin1', 'replace').decode('latin1')


def _coaches(db, tid, fact, short, titles=('Coach', 'OC', 'DC')):
    c = db['COCH']
    old = [c.get(r, 'CCID') for r in c.find('TGID', LOOK)]
    code = c.get(c.find('TGID', LOOK)[0], 'CLNA').split()[0]
    c_rows = like(c, 'TGID', tid, TOID=tid)
    pick = random.Random(tid)
    for i, ccid, who in zip(c_rows, COACH_IDS, fact['coaches']):
        if not who:             # nobody named: two names of other coaches
            who = [c.get(pick.randrange(300), f) for f in ('CFNM', 'CLNM')]
        first, last = (text(x) for x in who)
        room = {f: c.fields[f][2] // 8 for f in ('CFNM', 'CLNM')}
        for f, v in (('CCID', ccid), ('CFNM', first[:room['CFNM']]), ('CLNM', last[:room['CLNM']]), ('CLNA', c.get(i, 'CLNA').replace(code, short))):
            c.set(i, f, v)
    return old


def _stadium(db, tid, fact, name):
    s = db['STAD']
    sgid = 237 if (fact.get('was') or fact['name']) in DOMES else 236
    code = fcs_fields.schools()[tid][1]
    r = s.find('SGID', STADIUMS[sgid])[0]
    i = s.add_copy(r)
    own, cap = fact['stadium']
    own = text(own)
    room = s.fields['SNAM'][2] // 8
    if len(own) > room:
        own = own[:room].rsplit(' ', 1)[0]
    was = max(1, s.get(r, 'SCUL') or s.get(r, 'SCAP'))
    for f, v in dict(SGID=sgid, SUID=sgid, SORD=max(s.get(k, 'SORD') for k in range(len(s.rows))) + 1, TDNA=name, SNAM=own, SCIT=fact['campus'][0][:s.fields['SCIT'][2] // 8], STAT=list(fcs_rosters.STATE).index(fact['campus'][1]),
                     SCAP=cap, SCUL=min(65535, cap), STNN='', FLID=code, **{f: round(s.get(r, f) * cap / was) for f in ('SCLL', 'SCML')}).items():
        s.set(i, f, v)
    return sgid


def roster(db, static_db, tid, fact):
    t, p, d, g = db['TEAM'], db['PLAY'], db['DCHT'], static_db['PLST']
    i, look = t.find('TGID', tid)[0], t.find('TGID', LOOK)[0]
    assert t.get(i, 'TTYP') == 1
    mine = {f: t.get(i, f) for f in KEEP}
    t.rows[i][:] = t.rows[look]
    rgb = lambda r: [t.get(r, f) for f in ('TBCR', 'TBCG', 'TBCB')]
    fbs = [r for r in range(len(t.rows)) if t.get(r, 'TTYP') == 0 and t.get(r, 'TGID') != tid]
    own = [mine[f] for f in ('TBCR', 'TBCG', 'TBCB')]
    crowd = min((r for r in fbs if r != i), key=lambda r: sum((a - b) ** 2 for a, b in zip(rgb(r), own)))
    old = _coaches(db, tid, fact, mine['TSNA'])
    seasons = [x for x in fact['seasons'] if x[1] + x[2]]
    last = fact['seasons'][0][1:3] if fact['seasons'] else (0, 0)
    all_ = [sum(x[k] for x in seasons) for k in (1, 2, 3, 4)]
    for f, v in dict(mine, TGID=tid, TOID=tid, TSID=tid, TGRP=tid, TMCP=COACH_IDS[0], CGID=conferences.IND, DGID=30, SGID=_stadium(db, tid, fact, mine['TDNA']),
                     TCRP=t.get(crowd, 'TCRP'), TORD=1 + max(t.get(r, 'TORD') for r in fbs),
                     # ESPN's seasons, from 2003 on; titles and bowls are not in there
                     TCWI=all_[0], TCLO=all_[1], TCTI=0, TCHW=all_[2], TCHL=all_[3], TCHT=0, CBOW=0, CBOL=0, NUMC=0, FCYR=0, NCYN=0, NCYR=0,
                     TPSW=min(15, last[0]), TPSL=min(15, last[1]), TMAA=fact['attendance'] or fact['stadium'][1] // 2).items():
        t.set(i, f, v)
    k = db['CSKL']
    for a, b in zip(old, COACH_IDS):
        put(k, 'CCID', b, [bytes(k.rows[r]) for r in k.find('CCID', a)])
    # the players are those of the generic roster; what only a full player has comes from one like him
    both = [f for f in g.fields if f in p.fields]
    pool = {}
    for r in range(len(p.rows)):
        pool.setdefault(p.get(r, 'PPOS'), []).append((p.get(r, 'POVR'), r))
    rows = []
    for r in g.find('TGID', tid):
        n = p.add_copy(min(pool[g.get(r, 'PPOS')], key=lambda x: abs(x[0] - g.get(r, 'POVR')))[1])
        for f in both:
            p.set(n, f, g.get(r, f))
        rows.append(n)
    ovr = {p.get(r, 'PGID'): p.get(r, 'POVR') for r in rows}
    team = [dict(x, ovr=ovr[x['id']]) for x in fcs_rosters.players(tid)]
    best = sorted(team, key=lambda x: -x['ovr'])         # who fills up a list that has too few
    chart = [(q, n, x['id']) for q, l in enumerate(fcs_rosters.lists(team)) for n, x in enumerate((l + [x for x in best if x not in l])[:SLOTS[q]])]
    assert len(chart) == sum(SLOTS), (tid, len(chart))
    for q, n, x in chart:
        r = d.add_copy(0)
        for f, v in (('TGID', tid), ('PPOS', q), ('ddep', n), ('PGID', x)):
            d.set(r, f, v)


def _book(t, tid):
    """No list of the schools' record holders: nobody's name, and the figures of the team it looks like."""
    for r in put(t, 'RCDM', tid, [bytes(t.rows[r]) for r in t.find('RCDM', LOOK)]):
        for f, v in (('RCDH', 'Not on record'), ('RCDO', ''), ('RCDD', 0)):
            t.set(r, f, v)


def static(db, tid, fact, row):
    short, nick = row['TSNA'], row['TMNA']
    _coaches(db, tid, fact, short)
    like(db['LOLB'], 'TGID', tid, PFNA=short)
    for n in ('RACC', 'GEAR'):
        like(db[n], 'TOID', tid)
    like(db['TM2R'], 'TOID', tid, PLIX=tid)
    f, name = db['TFCT'], fact['name']
    head = text(' '.join(fact['coaches'][0]))
    y, won, lost = next((x[:3] for x in fact['seasons'] if x[1] + x[2]), (2025, 0, 0))
    lines = [f'{name} won {won} and lost {lost} of its games in {y}.' if won + lost else f'{name} plays its first seasons in the FCS.',
             f"{name} plays its home games at {text(fact['stadium'][0])} in {fact['campus'][0]}, with room for {fact['stadium'][1]:,} people.",
             f'{head} was the head coach when the 2026 season began.']
    for r, x in zip(like(f, 'TOID', tid), lines):
        f.set(r, 'FTXT', x)
    s = db['TSPH']
    if fact['seasons']:
        rows = put(s, 'TGID', tid, [bytes(s.rows[s.find('TGID', LOOK)[0]])] * len(fact['seasons']))
        for n, (r, x) in enumerate(zip(rows, fact['seasons'])):
            for k, v in (('SEYR', season.FIRST_YEAR - x[0]), ('WINS', x[1]), ('LOSE', x[2])):
                s.set(r, k, v)
    _book(db['SRRC'], tid)
    w = db['DYWT']
    signs = [['Go', nick], [short], [nick], ['Fight', nick], [short, 'Football'], ["Let's", 'Go', nick]]
    for n, r in enumerate(like(w, 'TGID', tid) if tid != 255 else []):      # (255: signs for any team; that school does with those)
        for k in range(6):
            x = signs[n % 6]
            w.set(r, f'DWS{k + 1}', x[k][:w.fields['DWS1'][2] // 8] if k < len(x) else '')


def template(db, tid, fact, name):
    _book(db['RBKS'], tid)
    like(db['TPDA'], 'TGID', tid)
    like(db['TPHS'], 'TGID', tid, PDR1=0, PDR2=0, PDR3=0, PDRL=0)
    s = db['SCRT']
    r = min((r for r in s.find('CGID', conferences.IND) if not s.get(r, 'TGID')), key=lambda r: s.get(r, 'SLNU'))
    for f in ('TGID', 'TIDR'):
        s.set(r, f, tid)
    _stadium(db, tid, fact, name)


def schedule(db, tid, fact, every, names, kind):
    """The real games. Those against FBS teams are in there already, for the other side."""
    t = db['SKNW']
    first = [r for r in range(len(t.rows)) if t.get(r, 'SESI') == 0]
    rnd = random.Random(tid)
    plays = lambda x, w: any(g[0] == w for g in every[x]['games'])
    size = t.max
    against, taken = {}, set()
    for r in first:
        h, a = t.get(r, 'GHTG'), t.get(r, 'GATG')
        if tid in (h, a):
            against[a if h == tid else h] = r
    real = {names.get(conferences.SHORTER.get(g[4], g[4])) if isinstance(g[4], str) else g[4] for g in fact['games']}
    for x, r in list(against.items()):
        if x in real:
            taken.add(t.get(r, 'SEWN'))
        else:                   # it stood in for a school the game does not have
            w = t.get(r, 'SEWN')
            t.set(r, 'GATG', rnd.choice([y for y in every if y != tid and not plays(y, w)]))
            del against[x]
    for w, day, time, home, x in sorted(fact['games'], key=lambda g: [y[0] for y in fact['games']].count(g[0]) > 1):
        x = names.get(conferences.SHORTER.get(x, x)) if isinstance(x, str) else x
        if x in against:
            continue
        if x is not None and kind[x] == 0 or w in taken:       # (an FBS team whose schedule has no such game; a second game in a week)
            free = [k for k in range(1, 13) if k not in taken and not any(g[0] == k for g in fact['games'])]
            if x is None or kind[x] == 0 or not free or len(taken) > 11:
                continue
            w = min(free, key=lambda k: (plays(x, k), k))
        if x is None:           # not in the game: a school that has the week off
            x = rnd.choice([y for y in every if y != tid and not plays(y, w)])
        taken.add(w)
        r = t.add_copy(first[0])
        for f, v in dict(SEWN=w, SEWT=w, GDAT=day, GTOD=time, GATG=x if home else tid, GHTG=tid if home else x, SESI=0).items():
            t.set(r, f, v)
    # the same FCS opponents again, home and away in turn
    mine = [r for r in range(len(t.rows)) if t.get(r, 'SESI') == 0 and tid in (t.get(r, 'GATG'), t.get(r, 'GHTG'))]
    for season_ in range(1, LATER + 1):
        for r in mine:
            a, h = t.get(r, 'GATG'), t.get(r, 'GHTG')
            if kind[a] == kind[h] == 1:         # (its own kind is still 1 here)
                k = t.add_copy(r)
                for f, v in dict(SESI=season_, GATG=h if season_ % 2 else a, GHTG=a if season_ % 2 else h).items():
                    t.set(k, f, v)
    assert t.max == size and len(taken) >= 8, (tid, sorted(taken))
    return len(taken)


# --- the changes --------------------------------------------------------------------------------------------------------
_crc, _seen = tdb.crc, {}


def _crc_once(b):               # most tables are the same for every school
    if len(b) < 2000:
        return _crc(b)
    b = bytes(b)
    if b not in _seen:
        if len(_seen) > 400:
            _seen.clear()
        _seen[b] = _crc(b)
    return _seen[b]


class Files:
    """The files that change, out of the overlays."""

    def __init__(self, folder):
        import add_fcs as a
        tdb.crc = _crc_once
        self.at, self.old = [], {}
        packs = []
        for n in ARCHIVES:
            f = open(os.path.join(folder, n + '.ovl'), 'rb')
            assert f.read(8) == b'NCAAOVL1'
            size, head, _ = struct.unpack('<QQQ', f.read(24))
            packs.append((f, size, 32 + head, {e['key']: e for e in Archive(f.read(head)).ents}))
        for what, n, k in (('roster', 0, a.ROSTER), ('static', 0, a.STATIC), ('static', 1, a.STATIC), ('static', 3, a.STATIC), ('template', 2, a.TEMPLATE['qkl_misc.ast']),
                           ('packed', 0, a.TEMPLATE['qkl_boot.ast']), ('schedule', 2, a.SCHEDULE)):
            f, size, base, by = packs[n]
            e = by[k]
            assert e['off'] >= size and not e['flag'] & 1
            self.at.append((what, n, e['off']))
            f.seek(base + e['off'] - size)
            data = f.read(e['z'])
            assert self.old.setdefault(what, data) == data
        for p in packs:
            p[0].close()
        s = self.old['schedule']
        self.size = struct.unpack_from('>I', s, 8)[0]
        self.db = {k: Tdb(s[:self.size] if k == 'schedule' else self.old[k]) for k in ('roster', 'static', 'template', 'schedule')}
        t = self.db['roster']['TEAM']
        self.names = conferences.names_of(t)
        self.kind = {t.get(i, 'TGID'): t.get(i, 'TTYP') for i in range(len(t.rows))}
        self.rebuild = a.rebuild
        self.facts = facts()
        for s in a.SCHOOLS:
            if s[0] in self.facts:
                self.facts[s[0]]['campus'] = s[6].rpartition(', ')[0], s[6][-2:]

    def school(self, tid):
        """(archive, offset, bytes) of every change."""
        keep = {k: {n: ([bytes(r) for r in t.rows], t.spare, t.tail) for n, t in db.tables.items() if n not in ('PLST', 'DCST', 'CAPT', 'HEAD')} for k, db in self.db.items()}
        fact, db = self.facts[tid], self.db
        try:
            roster(db['roster'], db['static'], tid, fact)
            t = db['roster']['TEAM']
            i = t.find('TGID', tid)[0]
            static(db['static'], tid, fact, {f: t.get(i, f) for f in ('TSNA', 'TMNA')})
            template(db['template'], tid, fact, t.get(i, 'TDNA'))
            games = schedule(db['schedule'], tid, fact, self.facts, self.names, self.kind)
            new = {k: x.bytes() for k, x in db.items()}
        finally:
            for k, tables in keep.items():
                for n, (rows, spare, tail) in tables.items():
                    t = db[k][n]
                    t.rows[:] = [bytearray(r) for r in rows]
                    t.spare, t.tail = spare, tail
        new['schedule'] += self.old['schedule'][self.size:]
        x = self.rebuild(self.old['packed'], lambda e, d: new['template'])
        assert len(x) <= len(self.old['packed']), (tid, len(x), len(self.old['packed']))
        new['packed'] = x.ljust(len(self.old['packed']), b'\0')
        out = []
        diffs = {k: changes(self.old[k], new[k]) for k in new}
        for what, n, off in self.at:
            out += [(n, off + a, b) for a, b in diffs[what]]
        return games, out


def changes(a, b, step=64):
    assert len(a) == len(b)
    out, at = [], None
    big = 1 << 14
    spots = [k for g in range(0, len(a), big) if a[g:g + big] != b[g:g + big] for k in range(g, min(len(a), g + big), step) if a[k:k + step] != b[k:k + step]]
    for k in spots:
        if at is not None and k <= end + step:
            end = k + step
        else:
            if at is not None:
                out.append((at, b[at:end]))
            at, end = k, k + step
    if at is not None:
        out.append((at, b[at:end]))
    return out


_files = None


def _start(folder):
    global _files
    _files = Files(folder)


def _one(tid):
    try:
        games, c = _files.school(tid)
    except Exception as e:
        raise SystemExit(f'team {tid}: {e!r}') from e
    return tid, games, b''.join(struct.pack('<IIQ', n, len(b), off) + b for n, off, b in c)


def build(folder, only=None):
    f = facts()
    ids = sorted(only or f, key=lambda t: f[t]['name'])
    with concurrent.futures.ProcessPoolExecutor(max(1, min(6, (os.cpu_count() or 2) // 2)), initializer=_start, initargs=(folder,)) as pool:
        done = list(pool.map(_one, ids, chunksize=4))
    pos, head, data = 12 + 48 * len(done), b'', b''
    for tid, _, b in done:
        head += struct.pack('<III', tid, pos + len(data), len(b)) + f[tid]['name'].encode('latin1').ljust(36, b'\0')
        data += b
    with open(os.path.join(folder, NAME), 'wb') as out:
        out.write(b'NCAAFCS1' + struct.pack('<I', len(done)) + head + data)
    names = conferences.names_of(Files(folder).db['roster']['TEAM'])
    playoff.fcs_season(os.path.join(folder, 'fcs_season.txt'), f, {**names, **{k: names[v] for k, v in conferences.SHORTER.items()}})
    games = [g for _, g, _ in done]
    print(f'{NAME}: {len(done)} schools for Dynasty, {min(games)}-{max(games)} games each, {len(data) / 1e6:.1f} MB')


if __name__ == '__main__':
    build(sys.argv[1], {int(x) for x in sys.argv[2].split(',')} if len(sys.argv) > 2 else None)
