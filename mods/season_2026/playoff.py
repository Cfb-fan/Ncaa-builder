"""The 12-team playoff in the database a Dynasty starts from. Called by mods/add_fcs.py; runtime_latest/playoff.cpp plays it.

Four bowls more (BIDX 46-49) are the first round: with them in a Dynasty the exe runs the playoff, without them nothing changes. (45 is
the game's "no bowl".) Quarterfinals and semifinals are the six big bowls under other names. The dates here stay the game's own: it works
out the weeks from them. The exe puts in the real ones for show when the weeks are made.

Five more (50-54) are the rounds of the FCS playoff, for the games of the one FCS school that is a full team (mods/fcs_dynasty.py). `fcs_season`
writes what the exe has to know to play the other schools' seasons.
"""
FIRST_ROUND = range(46, 50)
NOBODY = 31                     # not a conference: the game passes over these rows when it makes a season's bowls
NAMES = {12: 'CFP Quarterfinal Peach Bowl', 26: 'CFP Quarterfinal Fiesta Bowl', 17: 'CFP Quarterfinal Cotton Bowl', 25: 'CFP Quarterfinal Rose Bowl',
         28: 'CFP Semifinal Orange Bowl', 27: 'CFP Semifinal Sugar Bowl'}
FCS = {50: 'FCS First Round', 51: 'FCS Second Round', 52: 'FCS Quarterfinal', 53: 'FCS Semifinal', 54: 'FCS National Championship'}
NO_BID = ('Southwestern Athletic Conference', 'Mid-Eastern Athletic Conference', 'FCS Independents')     # their champions play the Celebration Bowl
NASHVILLE = 105                 # SGID of Vanderbilt's stadium: the FCS title game of 2026
LOGO = 63                       # College Football Playoff


def template(db):
    b = db['BOWL']
    b.grow(len(FIRST_ROUND) + len(FCS))
    final = b.find('BIDX', 39)[0]
    for bidx in (*FIRST_ROUND, *FCS):
        r = b.add_copy(final)    # but no trophy (UTID)
        for f, v in dict(BIDX=bidx, BNME=FCS.get(bidx, 'CFP First Round'), BCI1=NOBODY, BCI2=NOBODY, BLGO=LOGO, UTID=0, SGID=1023, BMON=12, BDAY=19).items():
            b.set(r, f, v)
    for bidx, name in NAMES.items():
        b.set(b.find('BIDX', bidx)[0], 'BNME', name)


def fcs_season(path, facts, names):
    """fcs_season.txt: conferences, schools and the games of 2026 among FCS schools. names: school -> team id, for the opponents."""
    leagues = sorted({v['league'] for v in facts.values()})
    with open(path, 'w', newline='\n') as f:
        f.write('# made by mods/season_2026/playoff.py, read by runtime_latest/fcs_season.cpp\n')
        f.write(f'final {NASHVILLE}\n')
        for n, x in enumerate(leagues):
            f.write(f'league {n} {int(x not in NO_BID)}\n')
        for t, v in facts.items():
            f.write(f"team {t} {leagues.index(v['league'])}\n")
        for t, v in facts.items():
            for week, _, _, home, x in v['games']:
                if isinstance(x, int):
                    if home:
                        f.write(f'game {week} {t} {x}\n')
                elif x not in names:        # a school the game does not have, from a lower division: 0
                    f.write(f'game {week} {t} 0\n')
