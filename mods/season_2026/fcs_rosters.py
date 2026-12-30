"""Real rosters for the FCS schools: fcs/<team id>.csv (written by fcs_make.py) into the game's tables.

These teams stay type 1 (FCS), so their players are not in PLAY but in the generic rosters PLST, with the depth charts in DCST. As in
season.py every player starts as a copy of one with the same position, rating and size.
"""
import csv
import os

from . import season
from .fcs_make import AB as STATE  # noqa: F401 (for add_fcs.py)
from .season import BACKUP, POS, YEARS

HERE = os.path.dirname(os.path.abspath(__file__))


def players(tid):
    with open(os.path.join(HERE, 'fcs', f'{tid}.csv'), encoding='utf-8') as f:
        text = f.read().splitlines()
    out = [dict(x, id=tid * 70 + n, name=x['first'] + ' ' + x['last'], ovr=int(x['ovr'])) for n, x in enumerate(csv.DictReader(x for x in text if x[0] != '#'))]
    assert len(out) < 70, tid
    return out


def lists(team):
    """The depth chart: a list of players per place, as DCHT and DCST count them (0-20 positions, then kick and punt returners, kickoff, long snapper)."""
    of = {q: [x for x in team if x['pos'] == q] for q in POS}
    out = []
    for q in POS:
        l = list(of[q])
        for b in BACKUP[q].split():
            l += [x for x in of[b] if x not in l]
        out.append(l)
    quick = [x for q in ('WR', 'CB', 'HB') for x in of[q][2:5]]
    line = sorted((x for q in 'LT LG C RG RT'.split() for x in of[q] if x is not of['C'][0]), key=lambda x: -x['ovr'])
    return out + [quick, quick[1:] + quick[:1], of['K'][::-1] + of['P'], of['C'][:1] + line]


def static(db, roster, campus):
    """PLST and DCST. roster: the roster database (for players to copy); campus: team id -> town, state."""
    t, d, p, c = db['PLST'], db['DCST'], roster['PLAY'], db['RCHT']
    cities, log = {}, []
    for i in range(len(c.rows)):
        n = c.get(i, 'RCHD')
        cities[c.get(i, 'RCHN'), n >> 8] = n
    both = [f for f in t.fields if f in p.fields]
    pool = {}
    for table in (p, t):
        for i in range(len(table.rows)):
            pool.setdefault(table.get(i, 'PPOS'), []).append((table.get(i, 'POVR'), table.get(i, 'PHGT'), table.get(i, 'PWGT') + 160, table is t, i, bytes(table.rows[i]) if table is t else None))
    rows, slots = {}, {}
    for i in range(len(t.rows)):
        rows.setdefault(t.get(i, 'TGID'), []).append(i)
    for i in range(len(d.rows)):
        slots.setdefault(d.get(i, 'TGID'), []).append(i)
    off = 0
    for tid in campus:
        team, used = players(tid), set()
        mine = rows[tid]
        assert len(mine) <= len(team), (tid, len(mine))
        mine = mine + [t.add_copy(mine[0]) for _ in range(len(team) - len(mine))]
        for i, x in zip(mine, team):
            pos, (copied, want, own) = POS.index(x['pos']), season.changes(x)
            ft, inch = x['height'].split('-')
            high, heavy = int(ft) * 12 + int(inch), min(415, max(160, int(x['weight'])))     # (what the game can store)
            like = min((k for k in pool[copied] if k[3:5] not in used), key=lambda k: 8 * abs(k[0] - want) + abs(k[1] - high) + abs(k[2] - heavy) / 6)
            used.add(like[3:5])
            off += abs(like[0] - want) > 2
            if like[3]:
                t.rows[i][:] = like[5]
            else:
                for f in both:
                    t.set(i, f, p.get(like[4], f))
            if copied != pos or want != x['ovr'] or own.keys() - {'PGHE', 'PHAN'}:
                own['POVR'] = x['ovr']
            else:
                x['ovr'] = like[0]
            for f, v in dict(PGID=x['id'], POID=x['id'], TGID=tid, PFNA=x['first'], PLNA=x['last'], PJEN=int(x['no']), PHGT=high, PWGT=heavy - 160, PYEA=YEARS[x['class']],
                             PRSD=int(x['rs']), PPOS=pos, RCHD=season.town(cities, x['town'], x['state'], campus[tid], log), **own).items():
                t.set(i, f, v)
        chart = lists(team)
        for i in slots[tid]:
            l = chart[d.get(i, 'PPOS')]
            d.set(i, 'PGID', l[min(d.get(i, 'ddep'), len(l) - 1)]['id'])
    print(f'FCS rosters: {len(campus)} teams, {len(t.rows)} generic players in all; {off} rated more than 2 off for want of one like that; {len(set(log))} home towns unknown')
    return sorted(set(log))


def teams(db, ids):
    """Captains, star players and ratings in TEAM, by the same rule the FBS teams' ratings follow."""
    t, p, d = db['TEAM'], db['PLAY'], db['DCHT']
    fbs = [t.get(i, 'TGID') for i in range(len(t.rows)) if t.get(i, 'TTYP') == 0]
    row = {t.get(i, 'TGID'): i for i in range(len(t.rows))}
    ovr = {p.get(i, 'PGID'): p.get(i, 'POVR') for i in range(len(p.rows))}
    chart = {(d.get(r, 'TGID'), d.get(r, 'PPOS'), d.get(r, 'ddep')): d.get(r, 'PGID') for r in range(len(d.rows))}
    of = {g: season.units(chart, ovr, g) for g in fbs}
    fit = {f: season.solve([[of[g][u] for u in parts] + [1] for g in fbs], [t.get(row[g], f) for g in fbs]) for f, parts in season.RATINGS.items()}
    seen = []
    for tid in ids:
        team = players(tid)
        now = season.units({(tid, k, n): x['id'] for k, l in enumerate(lists(team)) for n, x in enumerate(l)}, {x['id']: x['ovr'] for x in team}, tid)
        for f, w in fit.items():
            t.set(row[tid], f, max(40, min(99, round(w[-1] + sum(k * now[u] for k, u in zip(w, season.RATINGS[f]))))))
        best = lambda a, b: sorted((x for x in team if a <= POS.index(x['pos']) < b), key=lambda x: -x['ovr'])
        qb = next(x for x in team if x['pos'] == 'QB')
        off, de = [x for x in best(0, 10) if x is not qb], best(10, 19)
        for f, x in (('OCAP', qb), ('TSI1', qb), ('TSI2', off[0]), ('DCAP', de[0]), ('TMPI', de[0]), ('TPIO', de[1])):
            t.set(row[tid], f, x['id'])
        seen.append((t.get(row[tid], 'TROV'), t.get(row[tid], 'TDNA')))
    seen.sort(reverse=True)
    print('FCS ratings:', *(f'{n} {r},' for r, n in seen[:5]), '...', *(f'{n} {r},' for r, n in seen[-3:]))
