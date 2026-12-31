"""The files of the team editor (.ncaaedit), for the editor and for import_edits.py: a zip with edits.json and the player's own pictures.

They hold changes only. A player who is in the game is named by "First|Last|POS" and has just the fields that were changed; a player the editor
made has "base": "POS:overall" (the kind of player he starts from) instead. The editor works with whole players and turns them into this and back
(slim, whole).
"""
import json
import os
import re
import zipfile

from player_ratings import POSITIONS, RATINGS

ENDING, FORMAT, VERSION = 'ncaaedit', 'ncaa14-edits', 1
CLASSES = ('FR', 'SO', 'JR', 'SR')
LIMITS = dict(first=11, last=13, name=22, long=17, nick=18, short=7, campus=23, conference=20, league=45, stadium=30, set=24, fbs=69, fcs=[68, 69], weight=[160, 415], height=[65, 82],
              conf=[4, 18], new_teams=30, sets=8, all_sets=32)
FIELDS = ('no', 'first', 'last', 'pos', 'cls', 'rs', 'height', 'weight', 'town', 'state', 'hand', 'face')      # and r: the ratings
# (another face number, 0 first of all, has no head in the game: the match with him never finishes loading)
FACES = frozenset(range(1, 247)) - {72, 100, 101, 102, 103, 104}
TEAM_FIELDS = ('name', 'nick', 'short', 'campus', 'c1', 'c2', 'rival', 'logo', 'stadium', 'seats')
# places of a depth chart and who fills them up (mods/season_2026/season.py)
SLOTS = [3, 4, 3, 6, 3, 3, 3, 3, 3, 3, 3, 3, 5, 3, 4, 3, 5, 3, 3, 3, 3]
BACKUP = {'FB': 'TE HB', 'TE': 'FB', 'LT': 'LG RT', 'LG': 'RG C', 'C': 'LG RG', 'RG': 'LG C', 'RT': 'LT RG', 'LE': 'RE', 'RE': 'LE',
          'LOLB': 'ROLB MLB', 'MLB': 'ROLB LOLB', 'ROLB': 'LOLB MLB', 'CB': 'SS FS', 'FS': 'SS CB', 'SS': 'FS CB', 'K': 'P', 'P': 'K', 'DT': 'LE RE', 'HB': 'FB', 'QB': 'WR', 'WR': 'TE'}
NAME = re.compile(r"[A-Za-zÀ-ÖØ-öø-ÿ0-9 .,'&()\-]*")
STATES = 'AL AK AZ AR CA CO CT DE FL GA HI ID IL IN IA KS KY LA ME MD MA MI MN MS MO MT NE NV NH NJ NM NY NC ND OH OK OR PA RI SC SD TN TX UT VT VA WA WV WI WY DC'.split()
PIECES = ('jersey', 'helmet', 'pants', 'gloves', 'shoes')
SIZES = dict(jersey=dict(art=(1024, 2048), numbers=(256, 4096), names=(128, 4096)), helmet=dict(art=(1024, 1024), bumper=(256, 256)), pants=dict(art=(1024, 512)), gloves=dict(art=(1024, 1024)), shoes=dict(art=(1024, 1024)))
LOGO = (512, 512)
FIELD = (1024, 2048)


def who(p):
    return f"{p['first']}|{p['last']}|{p['pos']}"


def side(pos):
    """Two players of a side may not share a number (a kicker may)."""
    k = POSITIONS.index(pos)
    return (k > 9) + (k > 18)


def pictures(x):
    """Ids of all pictures that are used."""
    out = set()
    for t in [*x.get('teams', {}).values(), *x.get('new_teams', {}).values()]:
        if t.get('logo_pic'):
            out.add(t['logo_pic'])
    for u in x.get('uniforms', {}).values():
        for k in PIECES:
            for f in SIZES[k]:
                if (u.get(k) or {}).get(f):
                    out.add(u[k][f])
            for layer in (u.get(k) or {}).get('design', {}).get('layers', ()):
                if layer.get('pic'):
                    out.add(layer['pic'])
    for f in x.get('fields', {}).values():
        out |= {f['art']} if f.get('art') else set()
        out |= {layer['pic'] for layer in f.get('design', {}).get('layers') or () if layer.get('pic')}
    return out


def check_roster(name, rows, fcs):
    """What is wrong with a team's players: list of texts."""
    out, n = [], len(rows)
    low, high = LIMITS['fcs'] if fcs else (LIMITS['fbs'], LIMITS['fbs'])
    if not low <= n <= high:
        need = f'{low}' if low == high else f'{low} or {high}'
        out.append(f'{name} has {n} players. {"FCS" if fcs else "FBS"} teams need {need}.')
    count = {q: sum(p['pos'] == q for p in rows) for q in POSITIONS}
    for k, q in enumerate(POSITIONS):
        if not count[q] and q in ('QB', 'HB', 'WR', 'C', 'K', 'P'):
            out.append(f'{name} has nobody at {q}.')
        elif count[q] + sum(count[b] for b in BACKUP[q].split()) < (1 if fcs else SLOTS[k]):
            out.append(f'{name} has too few players for the {q} depth chart.')
    seen = {}
    for p in rows:
        full = f"{p['first']} {p['last']}".strip() or 'a player without a name'
        k = p['no'], side(p['pos'])
        if k in seen:
            out.append(f"{name}: {seen[k]} and {full} both wear number {p['no']}.")
        seen[k] = full
        for f, label in (('first', 'first name'), ('last', 'last name')):
            if len(p[f]) > LIMITS[f]:
                out.append(f'{name}: the {label} of {full} is longer than {LIMITS[f]} letters.')
            elif not NAME.fullmatch(p[f]):
                out.append(f'{name}: {full} has letters the game cannot show.')
        if not p['last'].strip():
            out.append(f"{name}: number {p['no']} has no last name.")
        for f in ('weight', 'height'):
            if not LIMITS[f][0] <= p[f] <= LIMITS[f][1]:
                out.append(f'{name}: the {f} of {full} is not possible in the game.')
        if p.get('face', 1) not in FACES:
            out.append(f'{name}: {full} has a face the game does not know.')
        if not 0 <= p['no'] <= 99:
            out.append(f'{name}: {full} needs a number from 0 to 99.')
    return out


def check(x, teams, sets=None):
    """Problems of the editor's work. x: whole players. teams: the game's teams by id. -> list of dict(text, page, team, stop)"""
    out = []
    say = lambda text, page, team=None, stop=True: out.append(dict(text=text, page=page, team=team, stop=stop))
    every = {str(k): dict(v) for k, v in teams.items()}
    for k, v in x.get('teams', {}).items():
        if k in every:
            every[k].update(v)
    for k, v in x.get('new_teams', {}).items():
        every[k] = dict(v, kind='FCS', new=True)
    names = {}
    for k, t in every.items():
        if k in x.get('teams', {}) or t.get('new'):
            label = t['name'] or 'The new school'
            for f, what in (('name', 'name'), ('nick', 'nickname'), ('short', 'short name'), ('campus', 'town')):
                if not (t.get(f) or '').strip():
                    say(f'{label} needs a {what}.', 'teams', k)
                elif len(t[f]) > LIMITS[f]:
                    say(f'{label}: the {what} is longer than {LIMITS[f]} letters.', 'teams', k)
                elif not NAME.fullmatch(t[f]):
                    say(f'{label}: the {what} has letters the game cannot show.', 'teams', k)
            if t.get('new') and (t.get('campus') or '').strip() and (not re.search(r'\w, [A-Z]{2}$', t['campus'].strip()) or t['campus'].strip()[-2:] not in STATES):
                say(f'{label}: write the town with its state, like "Fargo, ND".', 'teams', k)
            if t.get('new') and not t.get('logo_pic'):
                say(f'{label} has no logo yet.', 'teams', k, stop=False)
            if t.get('new') and k not in x.get('rosters', {}):
                say(f'{label} has no players yet.', 'rosters', k)
        low = t['name'].strip().lower()
        if low in names:
            say(f"Two teams are called {t['name']}.", 'teams', k)
        names[low] = k
    if len(x.get('new_teams', {})) > LIMITS['new_teams']:
        say(f"The game has room for {LIMITS['new_teams']} new schools.", 'teams')
    for k, rows in x.get('rosters', {}).items():
        if k in every:
            for text in check_roster(every[k]['name'], rows, every[k]['kind'] == 'FCS'):
                say(text, 'rosters', k)
    c = x.get('conferences', {})
    moves, size, first = c.get('moves', {}), {}, {}
    for k, t in every.items():
        league = moves.get(k, t.get('league'))
        size[league] = size.get(league, 0) + 1
        first.setdefault(t.get('league'), 0)
        if league and league[0] != 'c' and (league[0] == 'f') != (t['kind'] == 'FCS'):
            say(f"{t['name']} cannot change between FBS and FCS here. In the game, custom conferences can move an FCS school up.", 'conferences', k)
        if league and league[0] == 'c' and league not in c.get('new', {}):
            say(f"{t['name']} is in a conference that does not exist.", 'conferences', k)
    touched = set(moves.values()) | {every[k].get('league') for k in moves if k in every} | set(c.get('new', {}))
    for league in touched:
        n = size.get(league, 0)
        label = c.get('names', {}).get(league) or c.get('new', {}).get(league, {}).get('name') or league.removeprefix('f:')
        label = {str(i): v for i, v in enumerate('ACC,Big Ten,Big 12,American,C-USA,Independents,,MAC,,MWC,Pac-12,SEC,,Sun Belt'.split(','))}.get(label, label)
        if league == '5' or league == 'f:FCS Independents':
            continue
        if n > LIMITS['conf'][1] or n < LIMITS['conf'][0]:
            say(f"{label} has {n} teams. A conference can have {LIMITS['conf'][0]} to {LIMITS['conf'][1]}.", 'conferences')
        if league == '13' and n != 14:
            say('The Sun Belt plays in two divisions of seven. With more or fewer than 14 teams it plays without divisions.', 'conferences', stop=False)
    for k, name in {**c.get('names', {}), **{k: v.get('name', '') for k, v in c.get('new', {}).items()}}.items():
        most = LIMITS['conference'] if k.isdigit() else LIMITS['league']
        if not name.strip() or len(name) > most or not NAME.fullmatch(name):
            say(f'A conference name needs 1 to {most} letters: "{name}".', 'conferences')
    per_team = {}
    for k, u in x.get('uniforms', {}).items():
        t = every.get(str(u.get('team')))
        if not t:
            say(f"The uniform {u.get('name')} belongs to no team.", 'uniforms')
            continue
        if not any(u.get(q) for q in PIECES):
            say(f"{t['name']}: the uniform {u['name']} is empty.", 'uniforms', k)
        if not u['name'].strip() or len(u['name']) > LIMITS['set'] or not NAME.fullmatch(u['name']):
            say(f"{t['name']}: a uniform needs a name of 1 to {LIMITS['set']} letters.", 'uniforms', k)
        per_team.setdefault(str(u['team']), []).append(u['name'].strip().lower())
    for k, l in per_team.items():
        if len(l) != len(set(l)):
            say(f"{every[k]['name']} has two new uniforms with the same name.", 'uniforms', k)
        if len(l) > LIMITS['sets']:
            say(f"{every[k]['name']} has more than {LIMITS['sets']} new uniforms.", 'uniforms', k)
        elif sets and k.isdigit() and len({s.lower() for s in sets(int(k))} | set(l)) > LIMITS['all_sets']:
            say(f"{every[k]['name']} would have more than {LIMITS['all_sets']} uniforms, the most the game can show.", 'uniforms', k)
    for k, f in x.get('fields', {}).items():
        t = every.get(k)
        if not t:
            say('A field belongs to no team.', 'fields')
        elif t.get('field_of') is not None:
            say(f"{t['name']} plays on the field of {every[str(t['field_of'])]['name']}. Change that one instead.", 'fields', k)
        elif f.get('base') and not t.get('field'):
            say(f"{t['name']} has no field in the game to draw on. Start a new one.", 'fields', k)
        elif len(f.get('design', {}).get('layers') or ()) > 60:
            say(f"{t['name']}: the field has more than 60 things on it.", 'fields', k)
    return out


def slim(x, roster):
    """The editor's work as it goes into a file. roster(team id) -> the game's players of that team."""
    out = {k: v for k, v in x.items() if k not in ('rosters', 'ui') and v}
    out['format'], out['version'], out['rosters'] = FORMAT, VERSION, {}
    for tid, rows in x.get('rosters', {}).items():
        old = {p['id']: p for p in roster(int(tid))} if tid.isdigit() else {}
        new, left = [], dict(old)
        for p in rows:
            o = left.pop(p.get('src'), None)
            p = dict(p, **{f: p[f].strip() for f in ('first', 'last') if not o or p[f] != o[f]})
            if o:
                q = {f: p[f] for f in FIELDS if p[f] != o[f]}
                r = {f: b for f, a, b in zip(RATINGS, o['r'], p['r']) if a != b}
                if r:
                    q['r'] = r
                if r or 'pos' in q:
                    q['ovr'] = p['ovr']
                new.append(dict(was=who(o), **q) if q else who(o))
            else:
                b = p.get('base') or {}
                r = {f: v for f, a, v in zip(RATINGS, b.get('r') or [None] * len(RATINGS), p['r']) if a != v}
                new.append(dict({f: p[f] for f in FIELDS}, base=f"{b.get('pos', p['pos'])}:{b.get('ovr', p['ovr'])}", ovr=p['ovr'], r=r))
        out['rosters'][tid] = dict(players=new, removed=[who(o) for o in left.values()])
    if not out['rosters']:
        del out['rosters']
    return out


def whole(x, roster, like):
    """The other way: a file's players with everything the editor shows. like(pos, overall, height, weight) -> ratings to start from.
    Returns the edits and the players who are no longer in the game."""
    out, gone = dict(x, rosters={}), []
    for tid, t in x.get('rosters', {}).items():
        by = {}
        for p in (roster(int(tid)) if tid.isdigit() else []):
            by.setdefault(who(p), []).append(p)
        rows = []
        for q in t['players']:
            q = dict(was=q) if isinstance(q, str) else dict(q)
            if 'was' in q:
                l = by.get(q['was'])
                if not l:
                    gone.append(f"{q['was'].replace('|', ' ')}")
                    continue
                o = l.pop(0)
                p = dict(o, src=o['id'])
            else:
                pos, ovr = q['base'].split(':')
                r = like(pos, int(ovr), q['height'], q['weight'])
                p = dict(src=None, base=dict(pos=pos, ovr=int(ovr), r=r), r=r)
            p.update({f: q[f] for f in (*FIELDS, 'ovr') if f in q})
            p['r'] = [q.get('r', {}).get(f, v) for f, v in zip(RATINGS, p['r'])]
            rows.append(p)
        out['rosters'][tid] = rows
    return out, gone


def read(f, most=64 << 20):
    """A .ncaaedit file -> edits, {picture id: PNG}. Anything that does not look right is refused: it may come from anybody."""
    out, art, size = None, {}, 0
    with zipfile.ZipFile(f) as z:
        for i in z.infolist():
            size += i.file_size
            if size > 4 * most or len(art) > 2000:
                raise ValueError('this file is too large')
            m = re.fullmatch(r'art/([A-Za-z0-9_-]{1,60})\.png', i.filename)
            if i.filename == 'edits.json':
                out = json.loads(z.read(i).decode('utf-8'))
            elif m:
                art[m[1]] = z.read(i)
                if art[m[1]][:8] != b'\x89PNG\r\n\x1a\n':
                    raise ValueError(f'{i.filename} is not a PNG picture')
    if not isinstance(out, dict) or out.get('format') != FORMAT:
        raise ValueError('this is not a file of the team editor')
    if out['version'] > VERSION:
        raise ValueError('this file comes from a newer editor')
    missing = pictures(out) - set(art)
    if missing:
        raise ValueError(f'{len(missing)} pictures are missing in this file')
    return out, art


def write(path, x, pic):
    """pic(id) -> file of the picture"""
    with zipfile.ZipFile(path + '.new', 'w', zipfile.ZIP_DEFLATED) as z:
        z.writestr('edits.json', json.dumps(x, ensure_ascii=False, indent=1))
        for n in sorted(pictures(x)):
            z.write(pic(n), f'art/{n}.png', zipfile.ZIP_STORED)
    os.replace(path + '.new', path)
