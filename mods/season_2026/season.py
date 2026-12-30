"""The 2026 season for College Football Revamped: real rosters (<team>.csv), rankings (the top 25 of the College Football
Playoff committee, cfp.txt, then ESPN's FPI, fpi.txt), first year.

Called by mods/add_fcs.py, because an archive takes only one overlay. To add a team, write its .csv and list it in ROSTERS and CAMPUS;
its returners go in RETURNERS or in "# KR:" and "# PR:" lines of the .csv.
Every player starts as a copy of one in the database with the same position and overall rating and about the same size, so
the single ratings fit the overall; names, numbers, sizes, classes and home towns are the real ones. Faces come with the
copy, except for players who were already on the team: they keep theirs.
Players changed in the team editor have a last column, set: "from=WR:74 PSPD=97 PGHE=36" is a copy of a receiver rated 74 with these fields changed;
ovr is then what he is rated with them.
"""
import csv
import os

HERE = os.path.dirname(os.path.abspath(__file__))
FIRST_YEAR = 2026
ROSTERS = {'Nebraska': 'nebraska.csv', 'Iowa': 'iowa.csv', 'Indiana': 'indiana.csv', 'FIU': 'fiu.csv',
           'Illinois': 'illinois.csv', 'Maryland': 'maryland.csv', 'Michigan': 'michigan.csv', 'Michigan State': 'michigan-state.csv', 'Minnesota': 'minnesota.csv',
           'Northwestern': 'northwestern.csv', 'Ohio State': 'ohio-state.csv', 'Oregon': 'oregon.csv', 'Penn State': 'penn-state.csv', 'Purdue': 'purdue.csv',
           'Rutgers': 'rutgers.csv', 'UCLA': 'ucla.csv', 'USC': 'usc.csv', 'Washington': 'washington.csv', 'Wisconsin': 'wisconsin.csv',
           'Alabama': 'alabama.csv', 'Arkansas': 'arkansas.csv', 'Auburn': 'auburn.csv', 'Florida': 'florida.csv', 'Georgia': 'georgia.csv',
           'Kentucky': 'kentucky.csv', 'LSU': 'lsu.csv', 'Mississippi State': 'mississippi-state.csv', 'Missouri': 'missouri.csv', 'Oklahoma': 'oklahoma.csv',
           'Ole Miss': 'ole-miss.csv', 'South Carolina': 'south-carolina.csv', 'Tennessee': 'tennessee.csv', 'Texas': 'texas.csv', 'Texas A&M': 'texas-am.csv',
           'Vanderbilt': 'vanderbilt.csv',
           'Boston College': 'boston-college.csv', 'California': 'california.csv', 'Clemson': 'clemson.csv', 'Duke': 'duke.csv', 'Florida State': 'florida-state.csv',
           'Georgia Tech': 'georgia-tech.csv', 'Louisville': 'louisville.csv', 'Miami': 'miami.csv', 'NC State': 'nc-state.csv',
           'North Carolina': 'north-carolina.csv', 'Pittsburgh': 'pittsburgh.csv', 'SMU': 'smu.csv', 'Stanford': 'stanford.csv', 'Syracuse': 'syracuse.csv',
           'Virginia': 'virginia.csv', 'Virginia Tech': 'virginia-tech.csv', 'Wake Forest': 'wake-forest.csv',
           'Arizona': 'arizona.csv', 'Arizona State': 'arizona-state.csv', 'Baylor': 'baylor.csv', 'BYU': 'byu.csv', 'Cincinnati': 'cincinnati.csv',
           'Colorado': 'colorado.csv', 'Houston': 'houston.csv', 'Iowa State': 'iowa-state.csv', 'Kansas': 'kansas.csv', 'Kansas State': 'kansas-state.csv',
           'Oklahoma State': 'oklahoma-state.csv', 'TCU': 'tcu.csv', 'Texas Tech': 'texas-tech.csv', 'UCF': 'ucf.csv', 'Utah': 'utah.csv',
           'West Virginia': 'west-virginia.csv',
           'Boise State': 'boise-state.csv', 'Colorado State': 'colorado-state.csv', 'Fresno State': 'fresno-state.csv', 'Oregon State': 'oregon-state.csv',
           'San Diego State': 'san-diego-state.csv', 'Texas State': 'texas-state.csv', 'Utah State': 'utah-state.csv', 'Washington State': 'washington-state.csv',
           'Air Force': 'air-force.csv', "Hawai'i": 'hawaii.csv', 'Nevada': 'nevada.csv', 'New Mexico': 'new-mexico.csv',
           'Northern Illinois': 'northern-illinois.csv', 'San Jose State': 'san-jose-state.csv', 'UNLV': 'unlv.csv', 'UTEP': 'utep.csv', 'Wyoming': 'wyoming.csv',
           'Army': 'army.csv', 'Charlotte': 'charlotte.csv', 'East Carolina': 'east-carolina.csv', 'Florida Atlantic': 'florida-atlantic.csv',
           'Memphis': 'memphis.csv', 'Navy': 'navy.csv', 'North Texas': 'north-texas.csv', 'Rice': 'rice.csv', 'Temple': 'temple.csv', 'Tulane': 'tulane.csv',
           'Tulsa': 'tulsa.csv', 'UAB': 'uab.csv', 'USF': 'usf.csv', 'UTSA': 'utsa.csv',
           'Akron': 'akron.csv', 'Ball State': 'ball-state.csv', 'Bowling Green': 'bowling-green.csv', 'Buffalo': 'buffalo.csv',
           'Central Michigan': 'central-michigan.csv', 'Eastern Michigan': 'eastern-michigan.csv', 'Kent State': 'kent-state.csv', 'Miami (OH)': 'miami-oh.csv',
           'Ohio': 'ohio.csv', 'Toledo': 'toledo.csv', 'Western Michigan': 'western-michigan.csv',
           'Appalachian State': 'appalachian-state.csv', 'Arkansas State': 'arkansas-state.csv', 'Coastal Carolina': 'coastal-carolina.csv',
           'Georgia Southern': 'georgia-southern.csv', 'Georgia State': 'georgia-state.csv', 'James Madison': 'james-madison.csv', 'Louisiana': 'louisiana.csv',
           'Louisiana Tech': 'louisiana-tech.csv', 'Marshall': 'marshall.csv', 'Old Dominion': 'old-dominion.csv', 'South Alabama': 'south-alabama.csv',
           'Southern Miss': 'southern-miss.csv', 'Troy': 'troy.csv', 'ULM': 'ulm.csv',
           'Notre Dame': 'notre-dame.csv', 'Western Kentucky': 'western-kentucky.csv', 'Mid Tenn State': 'middle-tennessee.csv',
           'North Dakota State': 'north-dakota-state.csv', 'Missouri State': 'missouri-state.csv', 'Sam Houston': 'sam-houston.csv',
           'Kennesaw State': 'kennesaw-state.csv', 'Jacksonville State': 'jacksonville-state.csv', 'Delaware': 'delaware.csv',
           'New Mexico State': 'new-mexico-state.csv', 'UConn': 'uconn.csv', 'UMass': 'umass.csv', 'Liberty': 'liberty.csv', 'Sacramento State': 'sacramento-state.csv'}
CAMPUS = {'Nebraska': ('Lincoln', 'Nebraska'), 'Iowa': ('Iowa City', 'Iowa'), 'Indiana': ('Bloomington', 'Indiana'), 'FIU': ('Miami', 'Florida'),
          'Illinois': ('Champaign', 'Illinois'), 'Maryland': ('College Park', 'Maryland'), 'Michigan': ('Ann Arbor', 'Michigan'), 'Michigan State': ('East Lansing', 'Michigan'),
          'Minnesota': ('Minneapolis', 'Minnesota'), 'Northwestern': ('Evanston', 'Illinois'), 'Ohio State': ('Columbus', 'Ohio'), 'Oregon': ('Eugene', 'Oregon'),
          'Penn State': ('State College', 'Pennsylvania'), 'Purdue': ('Lafayette', 'Indiana'), 'Rutgers': ('New Brunswick', 'New Jersey'), 'UCLA': ('Los Angeles', 'California'),
          'USC': ('Los Angeles', 'California'), 'Washington': ('Seattle', 'Washington'), 'Wisconsin': ('Madison', 'Wisconsin'),
          'Alabama': ('Tuscaloosa', 'Alabama'), 'Arkansas': ('Fayetteville', 'Arkansas'), 'Auburn': ('Auburn', 'Alabama'), 'Florida': ('Gainesville', 'Florida'),
          'Georgia': ('Athens', 'Georgia'), 'Kentucky': ('Lexington-Fayette', 'Kentucky'), 'LSU': ('Baton Rouge', 'Louisiana'),
          'Mississippi State': ('Starkville', 'Mississippi'), 'Missouri': ('Columbia', 'Missouri'), 'Oklahoma': ('Norman', 'Oklahoma'),
          'Ole Miss': ('Oxford', 'Mississippi'), 'South Carolina': ('Columbia', 'South Carolina'), 'Tennessee': ('Knoxville', 'Tennessee'),
          'Texas': ('Austin', 'Texas'), 'Texas A&M': ('College Station', 'Texas'), 'Vanderbilt': ('Nashville-Davidson', 'Tennessee'),
          'Boston College': ('Newton', 'Massachusetts'), 'California': ('Berkeley', 'California'), 'Clemson': ('Clemson', 'South Carolina'),
          'Duke': ('Durham', 'North Carolina'), 'Florida State': ('Tallahassee', 'Florida'), 'Georgia Tech': ('Atlanta', 'Georgia'),
          'Louisville': ('Louisville', 'Kentucky'), 'Miami': ('Coral Gables', 'Florida'), 'NC State': ('Raleigh', 'North Carolina'),
          'North Carolina': ('Chapel Hill', 'North Carolina'), 'Pittsburgh': ('Pittsburgh', 'Pennsylvania'), 'SMU': ('Dallas', 'Texas'),
          'Stanford': ('Palo Alto', 'California'), 'Syracuse': ('Syracuse', 'New York'), 'Virginia': ('Charlottesville', 'Virginia'),
          'Virginia Tech': ('Blacksburg', 'Virginia'), 'Wake Forest': ('Winston-Salem', 'North Carolina'),
          'Arizona': ('Tucson', 'Arizona'), 'Arizona State': ('Tempe', 'Arizona'), 'Baylor': ('Waco', 'Texas'), 'BYU': ('Provo', 'Utah'),
          'Cincinnati': ('Cincinnati', 'Ohio'), 'Colorado': ('Boulder', 'Colorado'), 'Houston': ('Houston', 'Texas'), 'Iowa State': ('Ames', 'Iowa'),
          'Kansas': ('Lawrence', 'Kansas'), 'Kansas State': ('Manhattan', 'Kansas'), 'Oklahoma State': ('Stillwater', 'Oklahoma'), 'TCU': ('Fort Worth', 'Texas'),
          'Texas Tech': ('Lubbock', 'Texas'), 'UCF': ('Orlando', 'Florida'), 'Utah': ('Salt Lake City', 'Utah'), 'West Virginia': ('Morgantown', 'West Virginia'),
          'Boise State': ('Boise', 'Idaho'), 'Colorado State': ('Fort Collins', 'Colorado'), 'Fresno State': ('Fresno', 'California'),
          'Oregon State': ('Corvallis', 'Oregon'), 'San Diego State': ('San Diego', 'California'), 'Texas State': ('San Marcos', 'Texas'),
          'Utah State': ('Logan', 'Utah'), 'Washington State': ('Pullman', 'Washington'),
          'Air Force': ('Colorado Springs', 'Colorado'), "Hawai'i": ('Honolulu', 'Hawaii'), 'Nevada': ('Reno', 'Nevada'), 'New Mexico': ('Albuquerque', 'New Mexico'),
          'Northern Illinois': ('DeKalb', 'Illinois'), 'San Jose State': ('San Jose', 'California'), 'UNLV': ('Las Vegas', 'Nevada'), 'UTEP': ('El Paso', 'Texas'),
          'Wyoming': ('Laramie', 'Wyoming'),
          'Army': ('West Point', 'New York'), 'Charlotte': ('Charlotte', 'North Carolina'), 'East Carolina': ('Greenville', 'North Carolina'),
          'Florida Atlantic': ('Boca Raton', 'Florida'), 'Memphis': ('Memphis', 'Tennessee'), 'Navy': ('Annapolis', 'Maryland'), 'North Texas': ('Denton', 'Texas'),
          'Rice': ('Houston', 'Texas'), 'Temple': ('Philadelphia', 'Pennsylvania'), 'Tulane': ('New Orleans', 'Louisiana'), 'Tulsa': ('Tulsa', 'Oklahoma'),
          'UAB': ('Birmingham', 'Alabama'), 'USF': ('Tampa', 'Florida'), 'UTSA': ('San Antonio', 'Texas'),
          'Akron': ('Akron', 'Ohio'), 'Ball State': ('Muncie', 'Indiana'), 'Bowling Green': ('Bowling Green', 'Ohio'), 'Buffalo': ('Buffalo', 'New York'),
          'Central Michigan': ('Mount Pleasant', 'Michigan'), 'Eastern Michigan': ('Ypsilanti', 'Michigan'), 'Kent State': ('Kent', 'Ohio'),
          'Miami (OH)': ('Oxford', 'Ohio'), 'Ohio': ('Athens', 'Ohio'), 'Toledo': ('Toledo', 'Ohio'), 'Western Michigan': ('Kalamazoo', 'Michigan'),
          'Appalachian State': ('Boone', 'North Carolina'), 'Arkansas State': ('Jonesboro', 'Arkansas'), 'Coastal Carolina': ('Conway', 'South Carolina'),
          'Georgia Southern': ('Statesboro', 'Georgia'), 'Georgia State': ('Atlanta', 'Georgia'), 'James Madison': ('Harrisonburg', 'Virginia'),
          'Louisiana': ('Lafayette', 'Louisiana'), 'Louisiana Tech': ('Ruston', 'Louisiana'), 'Marshall': ('Huntington', 'West Virginia'),
          'Old Dominion': ('Norfolk', 'Virginia'), 'South Alabama': ('Mobile', 'Alabama'), 'Southern Miss': ('Hattiesburg', 'Mississippi'),
          'Troy': ('Troy', 'Alabama'), 'ULM': ('Monroe', 'Louisiana'),
          'Notre Dame': ('South Bend', 'Indiana'), 'Western Kentucky': ('Bowling Green', 'Kentucky'), 'Mid Tenn State': ('Murfreesboro', 'Tennessee'),
          'North Dakota State': ('Fargo', 'North Dakota'), 'Missouri State': ('Springfield', 'Missouri'), 'Sam Houston': ('Huntsville', 'Texas'),
          'Kennesaw State': ('Kennesaw', 'Georgia'), 'Jacksonville State': ('Jacksonville', 'Alabama'), 'Delaware': ('Newark', 'Delaware'),
          'New Mexico State': ('Las Cruces', 'New Mexico'), 'UConn': ('Hartford', 'Connecticut'), 'UMass': ('Amherst', 'Massachusetts'), 'Liberty': ('Lynchburg', 'Virginia'), 'Sacramento State': ('Sacramento', 'California')}
# kick returners, punt returners
RETURNERS = {'Nebraska': (['Mozee', 'Hunter', 'Barney Jr.', 'Nelson', 'Bell'], ['Barney Jr.', 'Marshall', 'Mozee', 'Bell', 'Miles']),
             'Iowa': (['Jackson', 'Williams', 'McNeil', 'James', 'Diaz'], ['James', 'Vander Zee', 'Diaz', 'Buie', 'Parker']),
             'Indiana': (['Beebe Jr.', 'Morris', 'Chandler', 'Bond', 'Richard'], ['Morris', 'Becker', 'Chandler', 'Bond', 'Marsh']),
             'FIU': (['Brown', 'Carter', 'Nelson Jr.', 'Ford', 'Stone'], ['Anderson', 'McNeal', 'Carter', 'Stone', 'Brown'])}
POS = 'QB HB FB WR TE LT LG C RG RT LE RE DT LOLB MLB ROLB CB FS SS K P'.split()
SLOTS = [3, 4, 3, 6, 3, 3, 3, 3, 3, 3, 3, 3, 5, 3, 4, 3, 5, 3, 3, 3, 3, 5, 5, 3, 3]     # rows of each depth chart list
# who fills up a list that has too few players of its own position
BACKUP = {'FB': 'TE HB', 'TE': 'FB', 'LT': 'LG RT', 'LG': 'RG C', 'C': 'LG RG', 'RG': 'LG C', 'RT': 'LT RG', 'LE': 'RE', 'RE': 'LE',
          'LOLB': 'ROLB MLB', 'MLB': 'ROLB LOLB', 'ROLB': 'LOLB MLB', 'CB': 'SS FS', 'FS': 'SS CB', 'SS': 'FS CB', 'K': 'P', 'P': 'K', 'DT': 'LE RE', 'HB': 'FB', 'QB': 'WR', 'WR': 'TE'}
STATES = '''Alabama Alaska Arizona Arkansas California Colorado Connecticut Delaware Florida Georgia Hawaii Idaho Illinois Indiana Iowa Kansas
Kentucky Louisiana Maine Maryland Massachusetts Michigan Minnesota Mississippi Missouri Montana Nebraska Nevada New_Hampshire New_Jersey New_Mexico
New_York North_Carolina North_Dakota Ohio Oklahoma Oregon Pennsylvania Rhode_Island South_Carolina South_Dakota Tennessee Texas Utah Vermont
Virginia Washington West_Virginia Wisconsin Wyoming Canada District_of_Columbia'''.replace('_', '\0').split()
STATES = [s.replace('\0', ' ') for s in STATES]
# home towns the game does not know -> one near by (it knows none outside North America: the school's town)
NEAR = {'Elkhorn': 'Omaha', 'Florida City': 'Homestead', 'Ellenwood': 'Atlanta', 'Nashville': 'Nashville-Davidson', 'Ainsworth': 'North Platte',
        'Cottonwood Heights': 'Salt Lake City', 'Logan': 'Council Bluffs', 'Yulee': 'Jacksonville', 'Staten Island': 'New York', 'Argyle': 'Denton',
        'Gretna': 'Omaha', 'Stilwell': 'Overland Park', 'Cypress': 'Houston', 'Yutan': 'Omaha', 'Rancho Santa Margarita': 'Mission Viejo',
        'Eastvale': 'Corona', 'Farrell': 'Pittsburgh', 'Beverly': 'Camden', 'Creston': 'Akron',
        # Iowa
        'Fort Lauderdale': 'Ft. Lauderdale', 'Rock Rapids': 'Sioux City', 'Rock Valley': 'Sioux City', 'Breda': 'Fort Dodge', 'Waukee': 'Des Moines', 'Carlisle': 'Des Moines',
        'Robins': 'Cedar Rapids', 'Monticello': 'Cedar Rapids', 'Victor': 'Iowa City', 'Winfield': 'Burlington', 'Durant': 'Davenport', 'Sussex': 'Milwaukee',
        'Waunakee': 'Madison', 'Suamico': 'Green Bay', 'Frankfort': 'Joliet', 'Hinsdale': 'Oak Park', 'Gilman': 'Kankakee', 'Glen Carbon': 'East St. Louis',
        'Sycamore': 'DeKalb', 'Osseo': 'Minneapolis', 'Belleville': 'Ann Arbor', 'Upper Marlboro': 'Bowie',
        # Indiana
        'Heath': 'Rockwall', 'Saint James': 'New Orleans', 'Westfield': 'Indianapolis', 'Trafalgar': 'Franklin', 'Boonville': 'Evansville', 'Powell': 'Columbus',
        'Groveport': 'Columbus', 'London': 'Columbus', 'Van Buren': 'Findlay', 'Mount Horeb': 'Madison', 'Fort Atkinson': 'Janesville', 'River Falls': 'Eau Claire',
        'Lithonia': 'Decatur', 'Jonesboro': 'Atlanta', 'Macungie': 'Allentown', 'Elysburg': 'Harrisburg', 'Union': 'Florence', 'Ashburn': 'Leesburg', 'Lake City': 'Gainesville',
        # FIU
        'Lutz': 'Tampa', 'St. Augustine': 'Palm Coast', 'Pahokee': 'Belle Glade', 'Miami Gardens': 'Carol City', 'Davenport': 'Haines City',
        'Orange Park': 'Lakeside', 'Orange City': 'Deltona', 'Madison': 'Tallahassee', 'Hewitt': 'West Milford', 'Bronx': 'New York',
        'Big Prairie': 'Wooster', 'Pinson': 'Birmingham', 'Douglasville': 'Marietta', 'Powder Springs': 'Marietta', 'Norwalk': 'Des Moines'}
# the same by "town, state", for the Big Ten, SEC, ACC, Big 12, Pac-12, Mountain West, American, MAC and Sun Belt teams, Notre Dame and Conference USA
for _list in ('hometowns_fcs.txt', 'hometowns.txt'):
    with open(os.path.join(HERE, _list), encoding='utf-8') as f:
        NEAR.update((a.strip(), b.strip()) for a, b in (x.split('>') for x in f if '>' in x and x[0] != '#'))
FACE = ('PGHE', 'PHCL', 'PEYE')
YEARS = {'FR': 0, 'SO': 1, 'JR': 2, 'SR': 3}


def town(cities, name, state, campus, log):
    if state not in STATES:
        name, state = campus
    if state in STATES and (name, STATES.index(state)) in cities:
        return cities[name, STATES.index(state)]
    near = NEAR.get(f'{name}, {state}') or NEAR.get(name)
    st = STATES.index(state)
    for n in (near, near and near.split('-')[0]):
        if (n, st) in cities:
            return cities[n, st]
    log.append(f'{name}, {state}')
    return min(c for (_, s), c in cities.items() if s == st)


def changes(x):
    """The column set of a row -> position and rating of the player he is a copy of, fields to set. pos and ovr are his own without it."""
    out = dict(w.split('=') for w in (x.get('set') or '').split())
    pos, ovr = out.pop('from', f"{x['pos']}:{x['ovr']}").split(':')
    return POS.index(pos), int(ovr), {k: int(v) for k, v in out.items()}


def solve(a, b):
    """Least squares by normal equations (slightly damped)."""
    n = len(a[0])
    m = [[sum(r[i] * r[j] for r in a) + (1e-3 if i == j else 0) for j in range(n)] + [sum(r[i] * y for r, y in zip(a, b))] for i in range(n)]
    for i in range(n):
        p = max(range(i, n), key=lambda k: abs(m[k][i]))
        m[i], m[p] = m[p], m[i]
        for k in range(n):
            if k != i:
                f = m[k][i] / m[i][i]
                m[k] = [x - f * y for x, y in zip(m[k], m[i])]
    return [m[i][n] / m[i][i] for i in range(n)]


def units(depth, ovr, tid):
    """Average overall of a team's starters by unit."""
    g = lambda p, *ds: [ovr[depth[tid, POS.index(p), d]] for d in ds]
    u = {'QB': g('QB', 0), 'RB': g('HB', 0), 'WR': g('WR', 0, 1, 2) + g('TE', 0), 'OL': sum((g(p, 0) for p in 'LT LG C RG RT'.split()), []),
         'DL': g('LE', 0) + g('RE', 0) + g('DT', 0, 1), 'LB': g('LOLB', 0) + g('MLB', 0) + g('ROLB', 0), 'DB': g('CB', 0, 1) + g('FS', 0) + g('SS', 0), 'ST': g('K', 0) + g('P', 0)}
    return {k: sum(v) / len(v) for k, v in u.items()}


RATINGS = {'TRQB': ['QB'], 'TRRB': ['RB'], 'TWRR': ['WR'], 'TROL': ['OL'], 'TRDL': ['DL'], 'TRLB': ['LB'], 'TRDB': ['DB'], 'TRST': ['ST'],
           'TROF': ['QB', 'RB', 'WR', 'OL'], 'TRDE': ['DL', 'LB', 'DB'], 'TROV': ['QB', 'RB', 'WR', 'OL', 'DL', 'LB', 'DB', 'ST']}


def apply(db, static_db):
    t, p, d = db['TEAM'], db['PLAY'], db['DCHT']
    rows = {t.get(i, 'TDNA'): i for i in range(len(t.rows))}
    cities, log = {}, []
    c = static_db['RCHT']
    for i in range(len(c.rows)):
        n = c.get(i, 'RCHD')
        cities[c.get(i, 'RCHN'), n >> 8] = n
    chart = lambda: {(d.get(r, 'TGID'), d.get(r, 'PPOS'), d.get(r, 'ddep')): d.get(r, 'PGID') for r in range(len(d.rows))}
    overall = lambda: {p.get(i, 'PGID'): p.get(i, 'POVR') for i in range(len(p.rows))}
    before, ovr = chart(), overall()
    fbs = [t.get(i, 'TGID') for i in range(len(t.rows)) if t.get(i, 'TTYP') == 0]
    old = {g: units(before, ovr, g) for g in fbs}
    pool = {}
    for i in range(len(p.rows)):
        pool.setdefault(p.get(i, 'PPOS'), []).append((p.get(i, 'POVR'), p.get(i, 'PHGT'), p.get(i, 'PWGT') + 160, p.get(i, 'PSPD'), bytes(p.rows[i])))
    for team, file in ROSTERS.items():
        tr = rows[team]
        tid = t.get(tr, 'TGID')
        with open(os.path.join(HERE, file), encoding='utf-8') as f:
            text = f.read().splitlines()
        players = list(csv.DictReader(x for x in text if x[0] != '#'))
        returners = [[n.strip() for x in text if x.startswith(f'# {q}:') for n in x[5:].split(',')] for q in ('KR', 'PR')]
        returners = [own or old for own, old in zip(returners, RETURNERS.get(team, ([], [])))]
        mine = p.find('TGID', tid)
        assert len(players) == len(mine), f'{team}: {len(players)} players, the game has {len(mine)}'
        ids = sorted((p.get(i, 'PGID'), i) for i in mine)
        faces = {(p.get(i, 'PFNA'), p.get(i, 'PLNA').split('-')[0]): {f: p.get(i, f) for f in FACE} for i in mine}
        numbers, used, new, kept = set(), set(), {}, 0
        for (pid, i), x in zip(ids, players):
            pos, (copied, want, own) = POS.index(x['pos']), changes(x)
            ft, inch = x['height'].split('-')
            high, heavy = int(ft) * 12 + int(inch), max(160, int(x['weight']))      # 160: the lightest the game can store
            side = (pos > 9) + (pos > 18)       # a kicker may share a number, as on the game's own teams
            assert (x['no'], side) not in numbers, f"{team}: number {x['no']} twice"
            numbers.add((x['no'], side))
            fast = x.get('speed') or '0'
            speed = 0 if fast[0] == '=' else int(fast)      # =97: only the speed is changed, he is copied from the same player as without it
            like = min((k for k in pool[copied] if k[4] not in used), key=lambda k: 8 * abs(k[0] - want) + abs(k[1] - high) + abs(k[2] - heavy) / 6 + (abs(k[3] - speed) if speed else 0))
            assert abs(like[0] - want) <= 4 or x.get('set'), x
            if abs(like[0] - want) > 1:         # nobody in the game is rated like that at this position
                print(f"  {x['first']} {x['last']} ({team} {x['pos']}): rated {like[0]} instead of {want}")
            used.add(like[4])
            p.rows[i][:] = like[4]
            if fast != '0':
                p.set(i, 'PSPD', int(fast.strip('=')))
            face = faces.get((x['first'], x['last'].split('-')[0]), {})
            kept += bool(face)
            for f, v in dict(face, PGID=pid, POID=pid, TGID=tid, PFNA=x['first'], PLNA=x['last'], PJEN=int(x['no']), PHGT=high, PWGT=heavy - 160,
                             PYEA=YEARS[x['class']], PRSD=int(x['rs']), PPOS=pos, RCHD=town(cities, x['town'], x['state'], CAMPUS[team], log), **own).items():
                p.set(i, f, v)
            if x.get('set') and (copied != pos or want != int(x['ovr']) or len(own.keys() - {'PGHE', 'PHAN'})):
                p.set(i, 'POVR', int(x['ovr']))
            new.setdefault(x['pos'], []).append((pid, p.get(i, 'POVR'), x['last'], x['first'] + ' ' + x['last']))
        every = [y for v in new.values() for y in v]
        by_name = {}
        for y in every:
            by_name.setdefault(y[2], y[0])
            by_name.setdefault(y[3], y[0])
        lists = []
        for k, n in enumerate(SLOTS[:21]):
            names = [y[0] for y in new.get(POS[k], [])]
            for b in BACKUP[POS[k]].split():
                names += [y[0] for y in new.get(b, []) if y[0] not in names]
            lists.append(names[:n])
        line = sorted((y for q in 'LT LG C RG RT'.split() for y in new[q]), key=lambda y: -y[1])
        quick = [y[0] for q in ('WR', 'CB', 'HB') for y in new.get(q, [])[2:5]] + [y[0] for q in ('WR', 'CB', 'HB') for y in new.get(q, [])[:2]]
        kr, pr = ([by_name[n] for n in q if n in by_name] for q in returners)
        kr, pr = (list(dict.fromkeys(q + (quick if len(q) < 5 else [])))[:5] for q in (kr, pr))          # (a returner may have left in the team editor)
        kickoff = [y[0] for y in new['K']][::-1] + [y[0] for y in new['P']]
        lists += [kr, pr, kickoff[:3], [new['C'][0][0]] + [y[0] for y in line if y[0] != new['C'][0][0]][:2]]
        slots = d.find('TGID', tid)
        want = [(k, n, pid) for k, q in enumerate(lists) for n, pid in enumerate(q)]
        assert len(want) == len(slots) == sum(SLOTS), (len(want), len(slots))
        for r, (k, n, pid) in zip(slots, want):
            for f, v in (('PPOS', k), ('ddep', n), ('PGID', pid)):
                d.set(r, f, v)
        off = sorted((y for q in POS[:10] for y in new.get(q, [])), key=lambda y: -y[1])
        de = sorted((y for q in POS[10:19] for y in new.get(q, [])), key=lambda y: -y[1])
        qb = new['QB'][0]
        off.remove(qb)
        for f, v in (('OCAP', qb), ('TSI1', qb), ('TSI2', off[0]), ('DCAP', de[0]), ('TMPI', de[0]), ('TPIO', de[1])):
            t.set(tr, f, v[0])
        now = units(chart(), overall(), tid)
        row_of = {g: rows_by_id(t, g) for g in fbs}
        fit = {f: solve([[old[g][u] for u in parts] + [1] for g in fbs], [t.get(row_of[g], f) for g in fbs]) for f, parts in RATINGS.items()}
        off_by = {f: t.get(tr, f) - w[-1] - sum(k * old[tid][u] for k, u in zip(w, RATINGS[f])) for f, w in fit.items()}
        if max(abs(off_by[f]) for f in ('TROF', 'TRDE', 'TROV')) > 12:      # the mod's ratings never fitted its own players (SMU): rate the team like the others
            print(f'  {team}: old team ratings not carried over', {f: round(v) for f, v in off_by.items()})
            off_by = dict.fromkeys(fit, 0)
        for f, w in fit.items():
            v = off_by[f] + w[-1] + sum(k * now[u] for k, u in zip(w, RATINGS[f]))
            t.set(tr, f, max(40, min(99, round(v))))
        print(f"{team}: {len(players)} players, {kept} keep their face, rated {t.get(tr, 'TROV')} overall, {t.get(tr, 'TROF')} offense, {t.get(tr, 'TRDE')} defense")
    if log:
        print('home towns unknown:', '; '.join(log))
    lists = []
    for name, size in (('cfp.txt', 25), ('fpi.txt', 138)):
        with open(os.path.join(HERE, name), encoding='utf-8') as f:
            lists.append([n.strip() for x in f if x[0] != '#' for n in x.split(',')])
        assert len(lists[-1]) == len(set(lists[-1])) == size, (name, len(lists[-1]))
    top, order = lists
    assert set(top) <= set(order), set(top) - set(order)
    order = top + [n for n in order if n not in top]        # the committee ranks 25 teams only
    order = [n for n in order if n[0] != '-']
    missing = [n for n in order if n not in rows]
    others = [n for n, i in rows.items() if n not in order and t.get(i, 'TCRK') < 255]
    assert not missing and all(t.get(rows[n], 'TTYP') == 1 for n in others), (missing, others)
    for k, n in enumerate(order + sorted(others, key=lambda n: t.get(rows[n], 'TCRK')), 1):
        t.set(rows[n], 'TCRK', min(k, 254))       # 8 bits, 255 is none: the last ones share a place
        t.set(rows[n], 'TMRK', min(k, 254))
    print(f'rankings: {len(order)} teams, the first {len(top)} by the CFP committee, the others by FPI, {len(others)} behind them')


def rows_by_id(t, g):
    return t.find('TGID', g)[0]
