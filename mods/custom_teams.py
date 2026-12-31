"""Teams, conferences and logos made with the team editor (editor/): what import_edits.py put into mods/edits, for the scripts that build the game.

edits/edits.json holds:
  teams        team id -> what was changed about a school of the game ("was": its name in our lists), logo: its new place in the logo library
  new_teams    team id -> a new school, everything add_fcs.SCHOOLS and fcs_facts.json have about one. They are always FCS schools.
  leagues      moves: school's name in our lists -> conference (CGID as text); fcs: team id -> name of its conference; names: old or CGID -> new name
  uniforms     list of sets, see custom_uniforms.py
  fields       team id -> its field, see custom_fields.py
edits/art/*.png: the pictures. Players are not in here: import_edits.py writes them into the rosters (season_2026/*.csv).
Without edits.json nothing changes.
"""
import json
import os
import random
import re

HERE = os.path.dirname(os.path.abspath(__file__))
FOLDER = os.environ.get('NCAA_EDITS') or os.path.join(HERE, 'edits')
FIRST_ID, LAST_ID = 310, 339            # team ids; their logos are in the library's places 301-330 or, for schools that got a new one, 331-339
FIRST_LOGO, LAST_LOGO = 301, 339
GENERIC = (160, 161, 163, 164)          # as in add_fcs.py: the generic teams a new one is a copy of
COLOURS = ('TBCR', 'TBCG', 'TBCB', 'TB2R', 'TB2G', 'TB2B', 'TFRD', 'TFFG', 'TFFB', 'TFOR', 'TFOG', 'TFOB')


def load():
    path = os.path.join(FOLDER, 'edits.json')
    if not os.path.exists(path):
        return {}
    with open(path, encoding='utf-8') as f:
        return json.load(f)


DATA = load()
TEAMS = {int(k): v for k, v in DATA.get('teams', {}).items()}
NEW = {int(k): v for k, v in DATA.get('new_teams', {}).items()}
LEAGUES = DATA.get('leagues', {})
UNIFORMS = DATA.get('uniforms', [])
FIELDS = {int(k): v for k, v in DATA.get('fields', {}).items()}
WAS = {k: v['was'] for k, v in TEAMS.items() if v.get('name')}      # renamed schools: every list of ours has the old name
OLD = {}                                                            # conferences: old name -> new one, once the roster is made
STADIUM = {}                                                        # team id -> SGID, once the roster is made


def picture(name):
    return os.path.join(FOLDER, 'art', name + '.png')


def short(text, room, *steps):
    """The name in few letters, for places with less room."""
    for a, b in ((r'$^', ''), (r'\bState\b', 'St.'), (r'\bUniversity\b', 'U.'), (r'^(North|South|East|West|Northern|Southern|Eastern|Western|Central)\b', lambda m: m[0][0] + '.')):
        text = re.sub(a, b, text)
        if len(text) <= room:
            return text
    return text[:room].rstrip()


# ------------------------------------------------------------------ new schools
def schools():
    """As in add_fcs.SCHOOLS."""
    return [(k, v['code'], v['name'], v['name'], v['nick'], v['short'], v['campus'], v['logo'], tuple(v['c1']), tuple(v['c2']), v['rival'], None, GENERIC[k % 4], v['cheer'])
            for k, v in sorted(NEW.items())]


LONG = {v['name']: short(v['name'], 17) for v in NEW.values() if len(v['name']) > 17}


class Later:
    """Stands in add_fcs.FCS_PACKS for a new school: custom_uniforms.py makes its uniforms, when the logos are there."""
    def build(self, *_):
        pass


def packs():
    return {k: Later() for k in NEW}


def logos():
    """Place in the logo library -> DDS."""
    import uniform_paint as paint
    return {v['logo']: paint.dds(paint.compress(paint.load(picture(v['logo_pic']), 512, 512), 512, 512)) for v in [*TEAMS.values(), *NEW.values()] if v.get('logo_pic')}


def facts(all_):
    """fcs_facts.json with the new schools and what was changed (team id -> fact)."""
    for k, v in TEAMS.items():
        if k in all_:
            f = all_[k]
            f['was'] = f['name']
            f['name'] = v.get('name', f['name'])
            s = v.get('stadium', {})
            f['stadium'] = [s.get('name', f['stadium'][0]), s.get('seats', f['stadium'][1])]
    for k, v in NEW.items():
        s = v['stadium']
        all_[k] = dict(name=v['name'], was='', seasons=[], coaches=[list(c) for c in v['coaches']], stadium=[s['name'], s['seats']], league='', games=[], attendance=s['seats'] * 3 // 5)
    for k, name in LEAGUES.get('fcs', {}).items():
        if int(k) in all_:
            all_[int(k)]['league'] = name
    for f in all_.values():
        f['league'] = LEAGUES.get('names', {}).get('f:' + f['league'], f['league'])
    for k in NEW:
        _season(all_, k)
    return all_


def _season(all_, tid):
    """Twelve games for a new school, against schools that have the week off: of its own conference first, its rival among them."""
    rnd, me, met = random.Random(tid), all_[tid], set()
    rival = NEW[tid]['rival']
    busy = {k: {g[0] for g in f['games']} for k, f in all_.items()}
    lead = 0
    for week in rnd.sample(range(1, 13), 12):
        free = [k for k in all_ if k != tid and k not in met and week not in busy[k] and len(all_[k]['games']) < 13]
        if not free:
            continue
        x = min(free, key=lambda k: (k != rival, all_[k]['league'] != me['league'], len(all_[k]['games']), rnd.random()))
        home = int(lead < 0 or lead == 0 and rnd.random() < .5)
        lead += 1 if home else -1
        met.add(x)
        time = rnd.choice((780, 840, 900, 960, 1080, 1140))
        me['games'].append([week, 5, time, home, x])
        all_[x]['games'].append([week, 5, time, 1 - home, tid])
        all_[x]['games'].sort(key=lambda g: g[0])
    me['games'].sort(key=lambda g: g[0])


# ------------------------------------------------------------------ schools of the game
def finish(db):
    """The last step for the roster database: new names, colours, logos, stadiums."""
    t, s = db['TEAM'], db['STAD']
    for tid, v in TEAMS.items():
        i = t.find('TGID', tid)[0]
        STADIUM[tid] = t.get(i, 'SGID')
        name = v.get('name')
        if name:
            assert t.get(i, 'TDNA') == v['was'], (tid, t.get(i, 'TDNA'), v['was'])
        for f, x in (('TDNA', name), ('TLNA', name and short(name, 17)), ('TMNA', v.get('nick')), ('TMNC', v.get('nick')), ('TSNA', v.get('short')), ('TMCC', v.get('campus')),
                     ('TLGL', v.get('logo')), ('TLGS', v.get('logo')), ('TRIV', v.get('rival'))):
            if x is not None:
                t.set(i, f, x)
        for k, part in (('c1', 0), ('c2', 3)):
            if v.get(k):
                for f, x in zip(COLOURS[part:part + 3] + COLOURS[part + 6:part + 9], v[k] * 2):
                    t.set(i, f, x)
        if t.get(i, 'TTYP') == 0:                       # (an FCS school plays on a generic field; its own stadium is made from its facts)
            stadium(s, tid)
    titles(db)


def stadium(s, tid):
    v = TEAMS[tid]
    x = v.get('stadium', {})
    for r in s.find('SGID', STADIUM[tid]):
        for f, y in (('TDNA', v.get('name')), ('SNAM', x.get('name')), ('SCIT', x.get('city')), ('SCAP', x.get('seats')), ('SCUL', x.get('seats'))):
            if y is not None and (f != 'TDNA' or s.get(r, f) == v['was']):
                s.set(r, f, y)


def titles(db):
    """New names of conferences, wherever a database has them. Longer names than there is room for are left as they were."""
    new = {int(k): v for k, v in LEAGUES.get('names', {}).items() if k.isdigit()}
    if not new or 'CONF' not in db.tables:
        return
    c, old = db['CONF'], {}
    for r in range(len(c.rows)):
        k = c.get(r, 'CGID')
        if k in new:
            old[c.get(r, 'CNAM')] = new[k]
            c.set(r, 'CNAM', new[k])
    OLD.update(old)
    prizes(db, old)


def prizes(db, old):
    """Title games and trophies are called after the conference. old: old name -> new one"""
    for table, f in (('BOWL', 'BNME'), ('STAD', 'TDNA'), ('TRPY', 'TNME')):
        if table in db.tables:
            t = db[table]
            for r in range(len(t.rows)):
                for a, b in old.items():
                    if t.get(r, f) == a + ' Championship' and len(b) + 13 <= t.fields[f][2] // 8:
                        t.set(r, f, b + ' Championship')


def static(db):
    """(after the roster: it has the old names)"""
    prizes(db, OLD)


def template(db):
    for tid, v in TEAMS.items():
        if tid in STADIUM:
            stadium(db['STAD'], tid)
    titles(db)


# ------------------------------------------------------------------ conferences
def leagues(table, independents):
    """season_2026/conferences.LEAGUES with the schools moved. Returns the table and the conferences that are not what they were."""
    out = {c: [t, games, div, [n.strip() for n in names.split(',')]] for c, (t, games, div, names) in table.items()}
    changed = set()
    moves = {n: int(c) for n, c in LEAGUES.get('moves', {}).items() if n not in out[int(c)][3]}
    for c, x in out.items():
        come, stay = [n for n, to in moves.items() if to == c], []
        for n in x[3]:                                  # who comes takes the place of who goes: that keeps a conference's divisions
            if n in moves:
                changed.add(c)
                if come:
                    stay.append(come.pop(0))
            else:
                stay.append(n)
        if come or stay != x[3]:
            changed.add(c)
        x[3] = stay + come
        if c != independents:
            x[1] = min(x[1], len(x[3]) - 1)
    return {c: (t, games, div, ', '.join(names)) for c, (t, games, div, names) in out.items()}, changed


def division_name(cgid, name):
    return LEAGUES.get('names', {}).get(str(cgid), name)
