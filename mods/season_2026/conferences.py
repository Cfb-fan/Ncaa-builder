"""The conferences of 2026 for College Football Revamped: members, title games and schedules. Called by mods/add_fcs.py.

All 138 FBS teams of 2026 are in here.
Every conference uses the game's schedule style without divisions, which takes a season straight from the conference's own table when the
table is complete. runtime_latest/conferences.cpp lets it do so for every size; it reads conferences.txt, which `write` makes.
"""
import collections
import os
import random

import custom_teams

HERE = os.path.dirname(os.path.abspath(__file__))
STYLE = 'NoDivsAllConfOppsPlayedStyle'
SEASONS = 8                     # later seasons in the tables; after them they start again
FIRST, LAST = 2, 13             # weeks (0 = the one before Labor Day) with conference games from the second season on
IND = 5
# CGID: (table, conference games per team, divisions, members)
LEAGUES = {
    0: ('SACC', 9, (6, 7), 'Boston College, California, Clemson, Duke, Florida State, Georgia Tech, Louisville, Miami, North Carolina, NC State, Pittsburgh, SMU, Stanford, Syracuse, Virginia, Virginia Tech, Wake Forest'),
    1: ('SBTN', 9, (10, 11), 'Illinois, Indiana, Iowa, Maryland, Michigan, Michigan State, Minnesota, Nebraska, Northwestern, Ohio State, Oregon, Penn State, Purdue, Rutgers, UCLA, USC, Washington, Wisconsin'),
    2: ('SBTW', 9, (12, 13), 'Arizona, Arizona State, Baylor, BYU, Cincinnati, Colorado, Houston, Iowa State, Kansas, Kansas State, Oklahoma State, TCU, Texas Tech, UCF, Utah, West Virginia'),
    3: ('SBEA', 8, (14, 15), 'Army, Charlotte, East Carolina, Florida Atlantic, Memphis, Navy, North Texas, Rice, Temple, Tulane, Tulsa, UAB, USF, UTSA'),
    4: ('SCUS', 8, None, 'Delaware, FIU, Jacksonville State, Kennesaw State, Liberty, Mid Tenn State, Missouri State, New Mexico State, Sam Houston, Western Kentucky'),
    IND: (None, 0, None, 'Notre Dame, UConn'),
    7: ('SMAC', 8, (2, 3), 'Akron, Ball State, Bowling Green, Buffalo, Central Michigan, Eastern Michigan, Kent State, Miami (OH), Ohio, Sacramento State, Toledo, UMass, Western Michigan'),
    9: ('SMWS', 8, (20, 21), "Air Force, Hawai'i, Nevada, New Mexico, North Dakota State, Northern Illinois, San Jose State, UNLV, UTEP, Wyoming"),
    10: ('SPTN', 7, (0, 1), 'Boise State, Colorado State, Fresno State, Oregon State, San Diego State, Texas State, Utah State, Washington State'),
    11: ('SSEC', 9, (4, 5), 'Alabama, Arkansas, Auburn, Florida, Georgia, Kentucky, LSU, Mississippi State, Missouri, Oklahoma, Ole Miss, South Carolina, Tennessee, Texas, Texas A&M, Vanderbilt'),
    # the only one with real divisions: East, West
    13: ('SSUN', 8, (16, 17), 'Appalachian State, Coastal Carolina, Georgia Southern, Georgia State, James Madison, Marshall, Old Dominion, '
         'Arkansas State, Louisiana, Louisiana Tech, South Alabama, Southern Miss, Troy, ULM'),
}
SUN_BELT = 13
REAL = {n.strip(): c for c, v in LEAGUES.items() for n in v[3].split(',')}         # school -> its conference of 2026
LEAGUES, CHANGED = custom_teams.leagues(LEAGUES, IND)           # as the team editor left them
if SUN_BELT in CHANGED and len(LEAGUES[SUN_BELT][3].split(',')) != 14:
    SUN_BELT = None             # no two halves of seven: one table, as the others
# games of every season: week, teams (no week: any)
RIVALS = '''13 Alabama - Auburn; 13 Ole Miss - Mississippi State; 13 Texas - Texas A&M; 13 Missouri - Oklahoma; 13 Arkansas - LSU; 13 Tennessee - Vanderbilt; 9 Florida - Georgia;
7 Alabama - Tennessee; 6 Oklahoma - Texas; Auburn - Georgia; LSU - Ole Miss; Florida - Kentucky; Kentucky - Tennessee; Georgia - South Carolina; Alabama - Mississippi State; Arkansas - Texas;
LSU - Texas A&M; Arkansas - Missouri; Auburn - Vanderbilt; Kentucky - South Carolina; Florida - South Carolina; Mississippi State - Vanderbilt; Missouri - Texas A&M; Ole Miss - Oklahoma;
13 Michigan - Ohio State; 13 Indiana - Purdue; 13 Iowa - Nebraska; 13 Minnesota - Wisconsin; 13 Illinois - Northwestern; 13 UCLA - USC; 13 Oregon - Washington; 13 Maryland - Rutgers; 13 Michigan State - Penn State;
Michigan - Michigan State; Iowa - Minnesota; Iowa - Wisconsin;
13 Virginia - Virginia Tech; 13 NC State - North Carolina; 13 Boston College - Syracuse; 13 California - Stanford; Florida State - Miami; Duke - North Carolina; Clemson - Florida State; Pittsburgh - Syracuse; Duke - Wake Forest;
Clemson - NC State; Louisville - Virginia; Boston College - Pittsburgh; Miami - Virginia Tech; Georgia Tech - Clemson; California - SMU; SMU - Stanford;
13 Arizona - Arizona State; 13 Kansas - Kansas State; 13 TCU - Texas Tech; 13 Cincinnati - West Virginia; BYU - Utah; Baylor - TCU; Iowa State - Kansas State; Baylor - Houston; Colorado - Utah;
13 North Texas - UTSA; 13 Florida Atlantic - USF; Memphis - UAB; Rice - Tulsa; Charlotte - East Carolina; Memphis - Tulane; Navy - Temple;
13 Bowling Green - Toledo; 13 Akron - Kent State; 13 Central Michigan - Western Michigan; Central Michigan - Eastern Michigan; Eastern Michigan - Western Michigan; Miami (OH) - Ohio; Buffalo - UMass'''
# other opponents the game keeps for every season, if they met in 2026
YEARLY = '''Iowa - Iowa State; Clemson - South Carolina; Florida - Florida State; Georgia - Georgia Tech; Kentucky - Louisville; Air Force - Army; Air Force - Navy; Navy - Notre Dame;
Colorado State - Wyoming; Colorado - Colorado State; Notre Dame - Stanford; Miami - Notre Dame; Cincinnati - Miami (OH); SMU - TCU; Boise State - Oregon; Oregon - Oregon State; Washington - Washington State;
Fresno State - San Jose State; Pittsburgh - West Virginia; New Mexico - New Mexico State; UConn - UMass; James Madison - Liberty; Notre Dame - Purdue; Notre Dame - USC; Utah - Utah State; Marshall - Ohio; Appalachian State - East Carolina'''


def pairs(text):
    out = {}
    for x in text.replace('\n', ' ').split(';'):
        x = x.strip()
        week = None
        if x[0].isdigit():
            week, x = x.split(' ', 1)
        out[frozenset(n.strip() for n in x.split(' - '))] = week and int(week)
    return out


def members(names):
    """CGID -> team ids; names: school -> TGID"""
    return {c: [names[n.strip()] for n in v[3].split(',')] for c, v in LEAGUES.items()}


def division(c, teams, team):
    """(DGID) Two groups wherever there is a title game: it is played by the first of each. The runtime moves the two best teams of a
    conference without real divisions into different groups."""
    d, k = LEAGUES[c][2], teams.index(team)
    return 30 if not d else d[k >= 7] if c == SUN_BELT else d[k % 2]


def names_of(t):
    return {custom_teams.WAS.get(t.get(i, 'TGID'), t.get(i, 'TDNA')): t.get(i, 'TGID') for i in range(len(t.rows))}


def realign(db):
    """the roster database"""
    t = db['TEAM']
    league = members(names_of(t))
    where = {x: (c, division(c, l, x)) for c, l in league.items() for x in l}
    fbs = {t.get(i, 'TGID') for i in range(len(t.rows)) if t.get(i, 'TTYP') == 0}
    assert set(where) == fbs and len(where) == sum(map(len, league.values())), (fbs ^ set(where))
    moved = 0
    for i in range(len(t.rows)):
        g = t.get(i, 'TGID')
        if g in where:
            moved += t.get(i, 'CGID') != where[g][0]
            t.set(i, 'CGID', where[g][0])
            t.set(i, 'DGID', where[g][1])
    _names(db)
    print(f'conferences: {moved} teams moved')


def _names(db):
    d = db['DIVI']
    for i in range(len(d.rows)):
        c = d.get(i, 'CGID')
        if c in LEAGUES and c != IND:
            conf = custom_teams.division_name(c, d.get(i, 'DNAM').split(' (')[0])
            second = d.get(i, 'DGID') % 2
            short = ('East', 'West')[second] if c == SUN_BELT else ('Group A', 'Group B')[second]
            d.set(i, 'DNAM', f'{conf[:17 - len(short)].strip()} ({short})')
            d.set(i, 'SDNM', short)


def template(db, names):
    """the database a Dynasty starts from"""
    league = members(names)
    s = db['SCRT']
    for c, teams in league.items():
        rows = sorted(s.find('CGID', c), key=lambda r: s.get(r, 'SLNU'))
        while len(rows) < len(teams) + (c == IND):          # (one more for the FCS school of fcs_dynasty.py)
            s.grow(1)
            r = s.add_copy(rows[-1])
            s.set(r, 'SLNU', len(rows))
            rows.append(r)
        for n, r in enumerate(rows):
            for f in ('TGID', 'TIDR'):
                s.set(r, f, teams[n] if n < len(teams) else 0)
    x = db['CSST']
    for r in range(len(x.rows)):
        if x.get(r, 'CGID') in league and x.get(r, 'CGID') != IND:
            x.set(r, 'STNA', STYLE)
            x.set(r, 'RVPF', 0)
    x = db['CNFR']
    for r in range(len(x.rows)):
        rule = x.get(r, 'RUID')
        if x.get(r, 'CGID') in league:
            if rule == 4:           # first week with conference games: the tables decide
                x.set(r, 'CRV1', 0)
            elif 6 <= rule <= 13:   # protected rivals: in the tables
                x.set(r, 'CRV1', 1023)
                x.set(r, 'CRV2', 1023)
    _names(db)


# --- schedules ----------------------------------------------------------------------------------------------------------
def opponents(teams, games, always, never, met, rnd):
    """A set of pairs in which every team has `games` opponents (one team one less if that is odd), first those it met least."""
    n = len(teams)
    if games == n - 1:
        return {frozenset((a, b)) for i, a in enumerate(teams) for b in teams[i + 1:]}
    for attempt in range(3000):
        need = {x: games for x in teams}
        if n * games % 2:
            need[teams[attempt % n]] -= 1
        out = set()
        for p in always:
            out.add(p)
            for x in p:
                need[x] -= 1
        while any(need.values()):
            a = max(teams, key=lambda x: (need[x], rnd.random()))
            free = [b for b in teams if b != a and need[b] > 0 and frozenset((a, b)) not in out | never]
            if len(free) < need[a]:
                break
            for b in sorted(free, key=lambda b: (met[frozenset((a, b))] - need[b] * .35 + rnd.random() * .3))[:need[a]]:
                out.add(frozenset((a, b)))
                need[a] -= 1
                need[b] -= 1
        if not any(need.values()):
            return out
    raise SystemExit('no set of opponents found')


def weeks(games, fixed, busy, rnd):
    """Week for each pair: no team twice in a week; busy: team -> weeks taken by other games. An edge colouring by alternating paths."""
    span = range(FIRST, LAST + 1)
    for attempt in range(400):
        at = collections.defaultdict(dict)      # team -> week -> pair
        for p, w in fixed.items():
            for x in p:
                assert w not in at[x] and w not in busy[x], (p, w)
                at[x][w] = p
        todo = [p for p in games if p not in fixed]
        rnd.shuffle(todo)
        steps = 0
        while todo and steps < 6000:
            steps += 1
            p = todo.pop()
            a, b = p
            ok = [w for w in span if not any(w in at[x] or w in busy[x] for x in p)]
            if ok:
                w = min(ok, key=lambda w: (sum(w in v for v in at.values()), rnd.random()))
            else:                               # push out one or two games that are in the way
                ok = [w for w in span if not any(w in busy[x] or at[x].get(w) in fixed for x in p)]
                w = min(ok, key=lambda w: (len({at[x][w] for x in p if w in at[x]}), rnd.random()))
                for q in {at[x][w] for x in p if w in at[x]}:
                    for x in q:
                        del at[x][w]
                    todo.insert(rnd.randrange(len(todo) + 1), q)
            at[a][w] = at[b][w] = p
        if not todo:
            return {p: w for v in at.values() for w, p in v.items()}
    raise SystemExit('no weeks found')


def homes(games, last, rnd):
    """Home team of each pair: the other one than last time, then evened out."""
    host = {p: next((x for x in p if x != last.get(p)), None) if p in last else rnd.choice(sorted(p)) for p in games}
    teams = {x for p in games for x in p}
    while True:
        lead = {x: sum((host[p] == x) * 2 - 1 for p in games if x in p) for x in teams}
        a = max(lead, key=lead.get)
        if lead[a] <= 1 and min(lead.values()) >= -1:
            return host
        if lead[a] <= 1:                        # someone with too few: work from there
            a = min(lead, key=lead.get)
        sign = 1 if lead[a] > 0 else -1
        path, todo = {a: None}, [a]
        for x in todo:                          # shortest chain to a team with room
            for p in games:
                if x in p and (host[p] == x) == (sign > 0):
                    y = next(z for z in p if z != x)
                    if y not in path:
                        path[y] = (x, p)
                        todo.append(y)
        end = next(y for y in todo[1:] if lead[y] * sign < 0)
        while path[end]:
            x, p = path[end]
            host[p] = next(z for z in p if z != host[p])
            end = x


def _row(t, week, day, time, away, home, season):
    t.grow(1)
    r = t.add_copy(0)
    for f, v in dict(SEWN=week, SEWT=week, GDAT=day, GTOD=time, GATG=away, GHTG=home, SESI=season).items():
        t.set(r, f, v)


def _first_season(first, league, where, names, rivals, army, small, rnd):
    """The season as played, but with conference games to match for the conferences that have other members now. A school that is an independent now
    keeps its games."""
    was = {names[n]: c for n, c in REAL.items()}
    def gone(g):
        a, h = g[3:]
        if a not in where or h not in where or frozenset((a, h)) == army:
            return False
        return where[a] == where[h] in CHANGED - {IND} or was[a] == was[h] in CHANGED - {IND} and IND not in (where[a], where[h])
    out = [g for g in first if not gone(g)]
    for c in sorted(CHANGED - {IND}):
        teams = league[c]
        busy = collections.defaultdict(set)
        for g in out:
            for x in g[3:]:
                busy[x].add(g[0])
        n = min(LEAGUES[c][1], *(sum(w not in busy[x] for w in range(FIRST, LAST + 1)) for x in teams))
        always = {p: w for p, w in rivals.items() if p <= set(teams)}
        if c == SUN_BELT:
            always = {frozenset((a, b)): None for d in (teams[:7], teams[7:]) for i, a in enumerate(d) for b in d[i + 1:]}
        elif any(sum(x in p for p in always) > n for x in teams):
            always = {}
        games = sorted(opponents(teams, n, always, {army}, collections.Counter(), rnd), key=sorted)
        at = weeks(games, {p: w for p, w in always.items() if w and not any(w in busy[x] for x in p)}, busy, rnd)
        host = homes(games, {}, rnd)
        for p, w in sorted(at.items(), key=lambda y: (y[1], sorted(y[0]))):
            out.append([w, 5, rnd.choice((720, 750, 930, 960, 1140, 1170, 1200)), next(x for x in p if x != host[p]), host[p]])
    # whoever has fewer than twelve games now gets some against each other, then an FCS school as a visitor
    busy, met = collections.defaultdict(set), {frozenset(g[3:]) for g in out}
    for g in out:
        for x in g[3:]:
            busy[x].add(g[0])
    was_full = collections.Counter(x for g in first for x in g[3:])
    short = {x: min(12, was_full[x]) - len(busy[x]) for x in where if len(busy[x]) < min(12, was_full[x])}
    visits = 0
    while any(short.values()):
        a = max((x for x in short if short[x]), key=lambda x: (short[x], -x))
        free = [w for w in range(1, LAST + 1) if w not in busy[a]]
        others = [(sum(w not in busy[b] for w in free), b) for b in short if short[b] and b != a and where[a] != where[b] and frozenset((a, b)) not in met]
        others = [o for o in others if o[0]]
        if others:
            b = max(others)[1]
            w = min(w for w in free if w not in busy[b])
            short[b] -= 1
        elif free:
            w = free[0]
            b = min(small, key=lambda g: (w in busy[g], len(busy[g]), rnd.random()))
            visits += 1
        else:
            short[a] = 0
            continue
        short[a] -= 1
        met.add(frozenset((a, b)))
        busy[a].add(w)
        busy[b].add(w)
        out.append([w, 5, 900, b, a])
    print(f'new conference games in the first season for {len(CHANGED - {IND})} conferences; {len(first)} games before, {len(out)} now, {visits} of them against FCS schools to fill up')
    return sorted(out, key=lambda g: g[:3])


# names of schedule.csv that are others in the game (22 letters at most)
SHORTER = {'Nicholls': 'Nicholls State', 'Mississippi Valley State': 'Miss. Valley State', 'North Carolina Central': 'N. Carolina Central',
           'Long Island University': 'Long Island'}


def schedule(db, t):
    """t: TEAM of the roster. Returns games per conference in the first season and later."""
    rnd = random.Random(2026)
    names = names_of(t)
    back = {v: k for k, v in names.items()}
    kind = {t.get(i, 'TGID'): t.get(i, 'TTYP') for i in range(len(t.rows))}
    league = members(names)
    where = {x: c for c, l in league.items() for x in l}
    ids = lambda text: {frozenset(names[n] for n in p): w for p, w in pairs(text).items() if all(n in names for n in p)}
    yearly, rivals = ids(YEARLY), ids(RIVALS)
    if CHANGED:
        rivals = {p: w for p, w in rivals.items() if len({where[x] for x in p}) == 1}
    assert all(len({where[x] for x in p}) == 1 for p in rivals), [set(back[x] for x in p) for p in rivals if len({where[x] for x in p}) > 1]
    skip = {'FBS Generic'}
    small = [g for n, g in names.items() if kind[g] == 1 and n not in skip and 'HS' not in n]
    # the first season as played; a school the game does not have is replaced by one of its FCS teams, as a visitor
    first, used, played = [], collections.Counter(), set()
    with open(os.path.join(HERE, 'schedule.csv'), encoding='utf-8') as f:
        real = [x.strip().split(',') for x in f if x[0] != '#']
    real = [[*g[:3], *(SHORTER.get(x, x) for x in g[3:])] for g in real]
    played |= {(names.get(g[3]), names.get(g[4])) for g in real} | {(names.get(g[4]), names.get(g[3])) for g in real}
    for w, day, time, away, home in real:
        a, h = names.get(away), names.get(home)
        if h not in where and a in where:
            a, h = h, a                         # the FBS team is at home
        if a is None:
            a = min(small, key=lambda g: ((g, h) in played, used[g, w] > 0, used[g], rnd.random()))
        played.add((a, h))
        used[a] += 1
        used[a, w] += 1
        first.append([int(w), int(day), int(time), a, h])
    # one game a week (San Jose State played twice around Labor Day, in different weeks)
    seen = collections.Counter((g[0], x) for g in first for x in g[3:] if x in where)
    assert max(seen.values()) == 1, [(w, back[x]) for (w, x), n in seen.items() if n > 1]
    same = lambda a, h: a in where and h in where and where[a] == where[h] != IND
    # Army - Navy is no conference game, but both are in the American, and the game leaves out other games between members: so it goes with
    # the American's. It is alone in week 14, and the game counts the dates of a season back from the last week that has a game.
    army = frozenset((names['Army'], names['Navy']))
    if CHANGED:
        first = _first_season(first, league, where, names, rivals, army, small, rnd)
    every = [g for g in first if frozenset(g[3:]) in yearly and not same(*g[3:])]
    met, once = set(), []
    for g in first:                             # the Pac-12's second meetings: a conference pair plays once in the game
        p = frozenset(g[3:])
        if not (same(*g[3:]) and p in met):
            once.append(g)
        met.add(p)
    print(f'{len(first) - len(once)} second meetings left out')
    first = once
    n = db['SANN']
    old_later = [{f: db['SKNW'].get(r, f) for f in db['SKNW'].fields} for r in range(len(db['SKNW'].rows)) if db['SKNW'].get(r, 'SESI')]
    copy = {k: bytes(db[k].rows[0]) for k in ('SKNW', 'SANN', *(v[0] for v in LEAGUES.values() if v[0]))}
    for k, b in copy.items():
        db[k].rows[:] = [type(db[k].rows[0])(b)]
    for w, day, time, a, h in every:
        _row(n, w, day, time, a, h, 0)
        _row(n, w, day, time, h, a, 1)
    k = db['SKNW']
    for g in first:
        if g not in every:
            _row(k, *g, 0)
    count0 = {c: sum(same(*g[3:]) and where[g[3]] == c for g in first) for c in league}
    blocked = collections.defaultdict(set)
    for g in every:
        for x in g[3:]:
            blocked[x].add(g[0])
    # later seasons, conference by conference
    count, taken = {}, collections.defaultdict(set)     # taken: (season, team) -> weeks
    for c, (table, games, _, _) in LEAGUES.items():
        if not table:
            continue
        teams, tab = league[c], db[table]
        always = {p: w for p, w in rivals.items() if p <= set(teams)}
        if c == SUN_BELT:
            always = {frozenset((a, b)): None for d in (teams[:7], teams[7:]) for i, a in enumerate(d) for b in d[i + 1:]}
        met = collections.Counter(frozenset(g[3:]) for g in first if same(*g[3:]) and where[g[3]] == c)
        last = {frozenset(g[3:]): g[4] for g in first if same(*g[3:]) and where[g[3]] == c}
        for season in range(1, SEASONS + 1):
            games_now = opponents(teams, min(games, len(teams) - 1), always, {army}, met, rnd)
            fixed = {p: w for p, w in always.items() if w and not any(w in blocked[x] for x in p)}
            at = weeks(sorted(games_now, key=sorted), fixed, blocked, rnd)
            host = homes(sorted(games_now, key=sorted), last, rnd)
            for p, w in sorted(at.items(), key=lambda y: (y[1], sorted(y[0]))):
                h = host[p]
                a = next(x for x in p if x != h)
                _row(tab, w, 5, rnd.choice((720, 750, 930, 960, 1140, 1170, 1200)), a, h, season % SEASONS + 1)
                last[p] = h
                met[p] += 1
                for x in p:
                    taken[season, x].add(w)
            count[c] = len(games_now)
            if army <= set(teams) and army in last:
                h = names['Army' if season % 2 else 'Navy'] if last[army] == names['Navy'] else names['Navy' if season % 2 else 'Army']
                _row(tab, 14, 5, 900, next(x for x in army if x != h), h, season % SEASONS + 1)
                count[c] += 1
    # games the game itself has arranged for later seasons, as far as they still fit
    kept, load = 0, collections.Counter()
    for g in old_later:
        season, w, a, h = g['SESI'], g['SEWN'], g['GATG'], g['GHTG']
        cyc = (season - 1) % SEASONS + 1
        if a not in where or h not in where or where[a] == where[h] or frozenset((a, h)) in yearly:
            continue
        room = lambda x: LEAGUES[where[x]][1] + len(blocked[x]) + load[season, x] < 11
        if all(w not in taken[cyc, x] and w not in blocked[x] and w not in taken['more', season, x] and room(x) for x in (a, h)):
            _row(k, w, g['GDAT'], g['GTOD'], a, h, season)
            kept += 1
            for x in (a, h):
                taken['more', season, x].add(w)
                load[season, x] += 1
    for name in copy:                           # the row they were all copied from
        t2 = db[name]
        del t2.rows[0]
    print(f"schedules: {len(first)} games in the first season, {len(every)} of them every year; conference games {dict((c, (count0[c], count.get(c, 0))) for c in league)}; {kept} fixed games in later seasons")
    return count0, count


def write(path, names, count0, count):
    """What the exe has to know: one line per conference."""
    league = members(names)
    with open(path, 'w', newline='\n') as f:
        f.write('# made by mods/season_2026/conferences.py, read by runtime_latest/conferences.cpp\n'
                '# conference, teams, conference games per team, games in the first season, games in later ones, 1 = the title game is for the two best teams, team ids\n')
        for c, teams in league.items():
            if c != IND:
                f.write(f'{c} {len(teams)} {LEAGUES[c][1]} {count0[c]} {count[c]} {int(c != SUN_BELT)} {" ".join(map(str, teams))}\n')
