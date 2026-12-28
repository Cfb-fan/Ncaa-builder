"""Writes fcs/<team id>.csv, the 2026 rosters of the FCS schools, out of ESPN's rosters and stats.

usage: python mods/season_2026/fcs_make.py <folder with all.json (id -> name, players), srs.json (id -> points better than an average team), wiki.json>

ESPN has no depth charts for these schools: who starts is worked out from the season's stats, All-America and all-conference teams; linemen,
who have no stats, go by class and weight. Ratings are estimates. A team's level comes from its results of 2026, on the scale of the FBS rosters.
"""
import collections
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
QUOTA = dict(QB=3, HB=5, WR=9, TE=4, LT=2, LG=2, C=2, RG=2, RT=2, LE=3, RE=3, DT=5, LOLB=2, MLB=5, ROLB=2, CB=7, FS=3, SS=3, K=1, P=1)
MOST = 68           # as many as the largest of the game's own generic rosters
START = dict(WR=3, DT=2, CB=2)
YEAR = {'Freshman': 'FR', 'Sophomore': 'SO', 'Junior': 'JR', 'Senior': 'SR'}
AB = dict(AL='Alabama', AK='Alaska', AZ='Arizona', AR='Arkansas', CA='California', CO='Colorado', CT='Connecticut', DE='Delaware', FL='Florida', GA='Georgia', HI='Hawaii', ID='Idaho',
          IL='Illinois', IN='Indiana', IA='Iowa', KS='Kansas', KY='Kentucky', LA='Louisiana', ME='Maine', MD='Maryland', MA='Massachusetts', MI='Michigan', MN='Minnesota', MS='Mississippi',
          MO='Missouri', MT='Montana', NE='Nebraska', NV='Nevada', NH='New Hampshire', NJ='New Jersey', NM='New Mexico', NY='New York', NC='North Carolina', ND='North Dakota', OH='Ohio',
          OK='Oklahoma', OR='Oregon', PA='Pennsylvania', RI='Rhode Island', SC='South Carolina', SD='South Dakota', TN='Tennessee', TX='Texas', UT='Utah', VT='Vermont', VA='Virginia',
          WA='Washington', WV='West Virginia', WI='Wisconsin', WY='Wyoming', DC='District of Columbia', **dict.fromkeys(('ON', 'PQ', 'QC', 'BC', 'AB', 'MB', 'SK', 'NS', 'NB', 'PE', 'NL'), 'Canada'))
# the honors' spelling -> ESPN's or the game's
NICK = {'southeastmissouristate': 'semissouristate', 'southeasternlouisiana': 'selouisiana', 'utrgv': 'utriograndevalley', 'gramblingstate': 'grambling', 'albany': 'ualbany',
        'kealilahyat': 'kealiiahyat', 'brookhonor': 'brookhonore', 'northcarolinacentral': 'ncarolinacentral'}
ORDER = 'QB HB WR TE LT LG C RG RT LE RE DT LOLB MLB ROLB CB FS SS K P'.split()
plain = lambda x: re.sub('[^a-z]', '', re.sub(r"\b(jr|sr|ii|iii|iv|v)\b\.?", '', x.lower()))
lerp = lambda x, a, b, p, q: p + (q - p) * max(0, min(1, (x - a) / (b - a)))


def honors(wiki):
    """(player, school) -> 1 to 3: All-America; all-conference first team; second team."""
    out = {}
    for m in re.finditer(r"^\* (.*?), \[\[2026 [^|\]]*\|([^\]]*)\]\] \((.*)\)", wiki['2026 FCS All-America college football team'], re.M):
        out[plain(re.sub(r'\[\[(?:[^|\]]*\|)?([^\]]*)\]\]', r'\1', m[1]).replace('\u02bb', '').replace('\u2019', '')), plain(m[2])] = 1
    page = wiki['2026 Missouri Valley Football Conference season']
    page = page[page.index('First Team Offense'):]
    for part, level in ((page[:page.index('Second Team Offense')], 2), (page[page.index('Second Team Offense'):][:6000], 3)):
        for m in re.finditer(r'^\|\s*(?:\[\[)?([A-Z][^|\[\]\n=]{4,}?)(?:\]\])?\n\|\s*([A-Z][A-Za-z ]{5,})\n\|', part, re.M):
            out.setdefault((plain(m[1]), plain(m[2])), level)
    return {(NICK.get(a, a), NICK.get(b, b)): v for (a, b), v in out.items()}


def team(tid, name, players, level, praise, used, usual):
    """usual: position -> the sizes of all schools' players, for the men of schools that hardly list any."""
    groups = collections.defaultdict(list)
    seen = set()
    of = collections.defaultdict(list)
    for p in players:
        of[p['pos']] += [(p['h'], p['w'])] if p['h'] and p['w'] else []
    for p in players:
        who = plain(p['first'] + p['last'])
        if p['pos'] == 'LS' or who in seen or not p['first'] or not p['last']:
            continue
        seen.add(who)
        def g(kind, what):
            try:
                return float(str(p['st'].get(kind, {}).get(what) or 0).replace(',', ''))
            except ValueError:
                return 0
        sizes = sorted(of[p['pos']] if len(of[p['pos']]) > 4 else usual[p['pos']])
        high, heavy = int(p['h'] or sizes[len(sizes) // 2][0]), int(p['w'] or sorted(w for _, w in sizes)[len(sizes) // 2])
        high = max(64, min(82, high))
        year = YEAR.get(p['cl'], 'FR')
        y = 'FR SO JR SR'.split().index(year)
        tackles, rush = g('defense', 'TOT'), g('rushing', 'YDS')
        plays = tackles + 6 * g('defense', 'SACK') + 3 * g('defense', 'PD') + 5 * g('defense', 'INT') + 3 * g('defense', 'FF')
        q = p['pos']
        pos = {'QB': 'QB', 'RB': 'HB', 'FB': 'HB', 'WR': 'WR', 'TE': 'TE', 'PK': 'K', 'P': 'P', 'C': 'C', 'G': 'G', 'OG': 'G', 'OT': 'T', 'OL': 'OL', 'CB': 'CB', 'S': 'S', 'NT': 'DT',
               'DT': 'DT', 'DE': 'DE', 'EDGE': 'DE', 'LB': 'LB'}.get(q)
        if q == 'DL':
            pos = 'DE' if heavy < 268 else 'DT'
        elif q == 'DB':
            pos = 'CB' if heavy < 188 else 'S'
        assert pos, (name, q)
        worth = {'QB': g('passing', 'ATT'), 'HB': rush + .6 * g('receiving', 'YDS'), 'WR': g('receiving', 'YDS'), 'TE': g('receiving', 'YDS'), 'K': g('kicking', 'FGA') * 3 + g('kicking', 'XPA'),
                 'P': y}.get(pos, plays)
        award = praise.get((who, plain(name)))
        if award:
            used.add((who, plain(name)))
        x = dict(p, who=who, y=y, year=year, high=high, heavy=heavy, worth=worth, plays=plays, tackles=tackles, award=award)
        # better or worse than an ordinary starter (0) of this team
        if pos == 'QB':
            a = g('passing', 'ATT')
            x['v'] = lerp((g('passing', 'YDS') + 20 * g('passing', 'TD') - 45 * g('passing', 'INT')) / a, 4.8, 9.6, -5, 9) * lerp(a, 40, 220, .4, 1) - lerp(a, 200, 40, 0, 3) if a >= 40 else -9
        elif pos == 'HB':
            x['v'] = lerp(worth, 0, 1400, -10, 9)
        elif pos == 'WR':
            x['v'] = lerp(worth, 0, 1100, -9, 9)
        elif pos == 'TE':
            x['v'] = lerp(worth, 0, 550, -7, 8)
        elif pos in ('DE', 'DT'):
            x['v'] = lerp(plays * (1.25 if pos == 'DT' else 1), 0, 105, -8, 9)
        elif pos == 'LB':
            x['v'] = lerp(plays, 0, 125, -8, 8.5)
        elif pos in ('CB', 'S'):
            x['v'] = lerp(plays, 0, 95, -8, 8)
        elif pos == 'K':
            x['v'] = lerp(g('kicking', 'FGM') / g('kicking', 'FGA'), .5, .92, -3, 8) if g('kicking', 'FGA') > 5 else -4
        elif pos == 'P':
            x['v'] = 1          # (ESPN's pages have no punting)
        else:
            x['v'] = -7 + 1.7 * y + lerp(heavy, 260, 310, -1.5, 1) + (1.5 if p['st'] else 0)
        x['v'] += .4 * y + {1: 3, 2: 2, 3: 1}.get(award, 0)
        if award:
            x['v'] = max(x['v'], {1: 8, 2: 6, 3: 4}[award])
        groups[pos].append(x)
    best = lambda x: (-x['v'], -x['y'], -x['heavy'], x['who'])
    # the offensive line: the five best start, the tallest two of them as tackles; the others fill up by turns
    line = sorted(groups.pop('OL', []) + groups['T'] + groups['G'] + groups['C'], key=best)
    fixed = {x['who']: k for k in ('T', 'G', 'C') for x in groups.pop(k, [])}
    for n in range(0, 10, 5):
        five = line[n:n + 5]
        centre = next((x for x in five if fixed.get(x['who']) == 'C'), None) or min(five, key=lambda x: (fixed.get(x['who']) in ('T', 'G'), x['high'], x['heavy']))
        rest = sorted((x for x in five if x is not centre), key=lambda x: (fixed.get(x['who']) != 'T', fixed.get(x['who']) == 'G', -x['high'], -x['heavy']))
        for k, x in zip(('LT', 'RT', 'LG', 'RG'), rest):
            groups[k].append(x)
        groups['C'].append(centre)
    ends = sorted(groups.pop('DE', []), key=best)
    while len(ends) < 4:                    # (some schools list hardly any ends)
        x = min(groups['DT'], key=lambda x: x['heavy'])
        groups['DT'].remove(x)
        ends = sorted(ends + [x], key=best)
    while len(groups['DT']) < 3:
        x = max(ends[2:], key=lambda x: x['heavy'])
        ends.remove(x)
        groups['DT'].append(x)
    groups['LE'], groups['RE'] = ends[1::2], ends[::2]
    backers = sorted(groups.pop('LB', []), key=best)
    while len(backers) < 7:                 # (or linebackers)
        x = min(groups['LE'][1:] + groups['RE'][1:], key=lambda x: x['heavy'])
        (groups['LE'] if x in groups['LE'] else groups['RE']).remove(x)
        backers = sorted(backers + [x], key=best)
    middle = max(backers[:3], key=lambda x: (x['tackles'], x['heavy']))
    others = [x for x in backers if x is not middle]
    groups['LOLB'], groups['ROLB'], groups['MLB'] = [others[0], others[3]], [others[1], others[4]], [middle, others[2], *others[5:]]
    safe, corner = sorted(groups.pop('S', []), key=best), sorted(groups['CB'], key=best)
    while len(safe) < 4:
        x = max(corner[2:], key=lambda x: x['heavy'])
        corner.remove(x)
        safe = sorted(safe + [x], key=best)
    while len(corner) < 4:
        x = min(safe[2:], key=lambda x: x['heavy'])
        safe.remove(x)
        corner = sorted(corner + [x], key=best)
    groups['CB'], groups['FS'], groups['SS'] = corner, safe[::2], safe[1::2]
    for a, b in (('K', 'P'), ('P', 'K')):       # one man for both kicks
        if not groups[a]:
            x = groups[b][1] if len(groups[b]) > 1 else max((x for k in ('WR', 'QB', 'CB') for x in groups[k][-1:]), key=lambda x: x['y'])
            for k in groups:
                groups[k] = [z for z in groups[k] if z is not x]
            groups[a] = [dict(x, v=-6)]
    for k in groups:
        groups[k].sort(key=lambda x: (-x['worth'], *best(x)) if k in ('QB', 'K', 'P') else best(x))
    for k, giver in (('TE', 'WR'), ('HB', 'WR'), ('WR', 'HB')):     # (Idaho State lists no tight end)
        while len(groups[k]) < START.get(k, 1) + 1:
            x = max(groups[giver][3:], key=lambda x: x['heavy'] if k == 'TE' else x['worth'])
            groups[giver].remove(x)
            groups[k].append(x)
    side = lambda k: 0 if k in ORDER[:9] else 2 if k in 'KP' else 1
    # a number once on offense, defense and among kickers: the better player keeps it, a man without one gets a free one
    chosen, taken = {k: [] for k in ORDER}, collections.defaultdict(set)

    def take(k, must=False):
        while groups[k]:
            x = groups[k].pop(0)
            no = int(x['no']) if x['no'] and x['no'].isdigit() and int(x['no']) < 100 else None
            if no is None or no in taken[side(k)]:
                if no is not None and len(groups[k]) >= 1 and not must and x['v'] < 0:
                    continue
                span = {'QB': (1, 19), 'HB': (20, 49), 'WR': (80, 89), 'TE': (80, 89), 'LT': (60, 79), 'LG': (60, 79), 'C': (50, 79), 'RG': (60, 79), 'RT': (60, 79), 'LE': (90, 99), 'RE': (90, 99),
                        'DT': (90, 99)}.get(k, (1, 59))
                no = next(n for n in [*range(span[0], span[1] + 1), *range(1, 100)] if n not in taken[side(k)])
            taken[side(k)].add(no)
            chosen[k].append(dict(x, no=no))
            return True
        return False
    for k in ORDER:
        for _ in range(START.get(k, 1)):
            assert take(k, True), (name, k)
    for k, n in QUOTA.items():
        while len(chosen[k]) < n and take(k):
            pass
    while sum(map(len, chosen.values())) > MOST:
        k = max(chosen, key=lambda k: len(chosen[k]) - QUOTA[k])
        chosen[k].pop()
    while sum(map(len, chosen.values())) < MOST:
        left = [(best(groups[k][0]), k) for k in ORDER if groups[k] and k not in ('K', 'P', 'QB')]
        if not left or not take(min(left)[1]):
            break
    # the average starter is at the team's level
    first = [x for k in ORDER[:18] for x in chosen[k][:START.get(k, 1)]]
    shift = level - sum(x['v'] for x in first) / len(first)
    out = []
    for k in ORDER:
        for d, x in enumerate(chosen[k]):
            o = shift + x['v'] - (0 if d < START.get(k, 1) else 1)
            if k in 'KP':
                o = max(o, 62)
            x['ovr'] = round(max(52, min(90 if x['award'] else 86, o)))
        if k not in ('QB', 'K', 'P'):
            chosen[k].sort(key=lambda x: -x['ovr'])
        for x in chosen[k]:
            f, l = x['first'].strip(), x['last'].strip()
            f = f if len(f) <= 11 else re.split('[- ]', f)[0][:11]
            if len(l) > 13:
                l = re.sub(r',? (Jr\.?|Sr\.?|I+|IV|V)$', '', l)
                l = l if len(l) <= 13 else re.split('[- ]', l)[-1][:13]
            x['name'] = f + ' ' + l
            state = AB.get(x['state'] or '', '-')
            out.append(','.join(str(v).replace(',', '') for v in (x['no'], f, l, k, x['year'], 0, f"{x['high'] // 12}-{x['high'] % 12}", x['heavy'], x['ovr'], x['town'] or 'X', state if x['town'] else '-')))
    ret = {}
    for q, kind in (('KR', 'kickReturns'), ('PR', 'puntReturns')):
        ret[q] = [x['name'] for k in ('WR', 'HB', 'CB') for x in chosen[k][2:5]]
    head = [f'# {name} 2026. Names, numbers, sizes, classes, home towns: ESPN (2026-12-25). Ratings and order: estimates, see fcs_make.py.']
    with open(os.path.join(HERE, 'fcs', f'{tid}.csv'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(head + ['no,first,last,pos,class,rs,height,weight,ovr,town,state'] + out) + '\n')
    return len(out), sum(x['ovr'] for x in first) / len(first)


def main(folder):
    data, srs, wiki = (json.load(open(os.path.join(folder, n + '.json'), encoding='utf-8')) for n in ('all', 'srs', 'wiki'))
    praise, used = honors(wiki), set()
    here = {plain(t['name']) for t in data.values()}
    sizes, usual = collections.Counter(), collections.defaultdict(list)
    for t in data.values():
        for p in t['players']:
            if p['h'] and p['w']:
                usual[p['pos']].append((p['h'], p['w']))
    for tid, t in data.items():
        n, _ = team(tid, t['name'], t['players'], 72.8 + srs[tid] / 3, praise, used, usual)
        sizes[n] += 1
    print(len(data), 'teams; players per team', dict(sizes))
    print('honored players not found:', sorted(k for k in praise if k not in used), len(praise))


if __name__ == '__main__':
    main(sys.argv[1])
