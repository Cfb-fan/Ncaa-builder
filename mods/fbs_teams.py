"""Full FBS teams for mods/add_fcs.py: schools of its list that Dynasty offers as well, with everything the game's own have.

A team here has type 0 (TEAM.TTYP), 69 players, a depth chart, three coaches, a conference and its rows in the database a
Dynasty is built from. Dynasty was made for exactly 126 teams; recomp/fix_team_limit.py and g_maxTeams in
runtime_latest/hooks.cpp let it take as many as the roster has. To add one: a line in SCHOOLS (add_fcs.py) and one here.
"""
import random

LAST = 125                      # TEAM.TORD of the last team the game has itself; every FBS team has to come before the FCS ones

# league: conference (CGID), division (DGID). look: team whose equipment, playbook, stadium and conference data it copies.
# players: team whose ratings, sizes and depth chart it copies (names are mixed from the whole roster).
# seasons: wins and losses on the field, latest first (the game shows up to 33), up to the season before the first one played.
# totals: fields of TEAM. TCWI-TCLO-TCTI all games, TCHW-TCHL-TCHT conference games, CBOW-CBOL bowls, NUMC conference titles and
#   FCYR the last one's year (since 1750), TPSW-TPSL last season, TMAA average attendance, NCYN national titles and NCYR the last.
# bowls, titles: bowls won (year, BIDX of the BOWL table; 217 is any bowl the game does not have) and conference titles (year, CGID).
# drafted: players drafted by the NFL in each of the last four years, or a list with one entry per year, latest first.
# was_fcs: was an FCS team in earlier versions of this mod; its generic players stay for Dynasty saves from then.
# stadium: SGID of the stadium, if it is not the one of `look`. crowd: the team whose colours the crowd wears.
# A school that was one of the game's own FCS fillers (163) keeps its row and its coaches' ids; the generic players stay for older saves.
# book: the school's records (see BOOK): holder, year or years, opponent, value. Sacks are whole numbers, rounded down.
FBS = {
    174: dict(
        league=(4, 8), look=229, players=85, rival=229,
        coaches=[('Willie', 'Simmons'), ('Nick', 'Coleman'), ('Jovan', 'Dewitt')],
        # 2003-05 as played: the NCAA later took those 10 wins away (89-184 without them)
        seasons=[(7, 6), (4, 8), (4, 8), (4, 8), (1, 11), (0, 5), (6, 7), (9, 4), (8, 5), (4, 8), (5, 7), (4, 8), (1, 11),
                 (3, 9), (8, 5), (7, 6), (3, 9), (5, 7), (1, 11), (0, 12), (5, 6), (3, 7), (2, 10), (5, 6)],
        totals=dict(TCWI=99, TCLO=184, TCTI=0, TCHW=59, TCHL=100, TCHT=0, CBOW=2, CBOL=4, NUMC=1, FCYR=2010 - 1750, TPSW=7, TPSL=6,
                    NCYN=0, NCYR=0, TMAA=13864),
        drafted=(0, 0, 0, 0),   # by round 1, 2, 3, later; the same for each of the last four years (nobody since 2020)
        bowls=[(2018, 217), (2010, 4)], titles=[(2010, 13)],
        # through 2025: fiusports.com (season records) and Wikipedia's "FIU Panthers football statistical leaders"; of tied records the first
        book=[('HB Rashod Smith', '2002', 'Jacksonville', 262), ('HB Kejon Owens', '2025', '', 1334), ('HB Alex Gardner', '2014-17', '', 3037),
              ('HB Rashod Smith', '2004', 'New Mexico State', 4), ('HB Darriet Perry', '2010', '', 16), ('HB Darriet Perry', '2008-11', '', 27),
              ('QB Max Bortenschlager', '2021', 'Charlotte', 466), ('QB Max Bortenschlager', '2021', '', 2935), ('QB Josh Padrick', '2003-06', '', 9237),
              ('QB Jamie Burke', '2002', 'Albany', 4), ('QB James Morgan', '2018', '', 26), ('QB Alex McGough', '2014-17', '', 65),
              ('WR T.Y. Hilton', '2011', 'Akron', 12), ('WR T.Y. Hilton', '2011', '', 72), ('WR T.Y. Hilton', '2008-11', '', 229),
              ('WR Eric Rivers', '2024', 'New Mexico State', 295), ('WR Eric Rivers', '2024', '', 1172), ('WR T.Y. Hilton', '2008-11', '', 3531),
              ('TE Jonnu Smith', '2014', 'Middle Tennessee', 3), ('WR Eric Rivers', '2024', '', 12), ('WR T.Y. Hilton', '2008-11', '', 24),
              ('DE Antwan Barnes', '2006', 'Middle Tennessee', 4), ('DE Antwan Barnes', '2005', '', 9), ('DE Antwan Barnes', '2003-06', '', 21),
              ('DB Nick Turnbull', '2002', 'Bethune-Cookman', 2), ('DB Nick Turnbull', '2002', '', 5), ('DB Nick Turnbull', '2002-05', '', 16)],
        signs=[['#FIU'], ['Blue', 'And', 'Gold'], ['Go', 'Panthers'], ['Paws Up'], ['Panthers'], ['FIU', 'Football']],
        facts=['FIU played its first football game in 2002, with former Miami Dolphins quarterback Don Strock as head coach.',
               "The Panthers won the first bowl game they ever played in: the 2010 Little Caesars Pizza Bowl, 34-32 against Toledo.",
               'FIU and Florida Atlantic play for the Don Shula Award. The game is known as the Shula Bowl.']),
    163: dict(
        league=(9, 20), look=115, players=115, rival=115, stadium=87,       # the game's only college dome that is not a bowl's: Syracuse's
        coaches=[('Tim', 'Polasek'), ('Dan', 'Larson'), ('Grant', 'Olson')],
        seasons=[(12, 1), (14, 2), (11, 4), (12, 3), (14, 1), (7, 3), (15, 0), (15, 0), (14, 1), (12, 2), (13, 2), (15, 1), (15, 0), (14, 1), (14, 1),
                 (9, 5), (3, 8), (6, 5), (10, 1), (10, 1), (7, 4), (8, 3), (8, 3), (2, 8), (7, 3), (12, 2), (9, 2), (7, 4), (9, 3), (6, 4), (10, 3),
                 (9, 3), (7, 3)],
        # 2019 was 16-0; the game counts to 15. National titles: 3 small-college, 5 Division II, 10 FCS
        totals=dict(TCWI=812, TCLO=385, TCTI=34, TCHW=438, TCHL=214, TCHT=14, CBOW=5, CBOL=1, NUMC=37, FCYR=2025 - 1750, TPSW=12, TPSL=1,
                    NCYN=18, NCYR=2024 - 1750, TMAA=15249),
        drafted=[(0, 0, 0, 2), (1, 0, 0, 1), (0, 0, 0, 0), (0, 1, 0, 0)],    # 2026, 2025, 2024, 2023
        bowls=[(1970, 217), (1969, 217), (1968, 217), (1965, 217), (1964, 217)],
        titles=[(y, 17) for y in (2025, 2024, 2021, 2019, 2018, 2017, 2016, 2015, 2014, 2013, 2012, 2011, 2006)],
        # through 2025: Wikipedia's "North Dakota State Bison football statistical leaders"; of tied records the first
        book=[('HB Tyler Roehl', '2007', 'Minnesota', 263), ('HB John Crockett', '2014', '', 1994), ('HB Lamar Gordon', '1998-01', '', 4696),
              ('QB Cam Miller', '2022', 'North Dakota', 5), ('QB Jeff Bentrim', '1986', '', 23), ('QB Jeff Bentrim', '1983-86', '', 64),
              ('QB Steve Walker', '2006', 'Ball State', 451), ('QB Cam Miller', '2024', '', 3251), ('QB Cam Miller', '2020-24', '', 9721),
              ('QB Carson Wentz', '2014', 'Missouri State', 5), ('QB Brock Jensen', '2013', '', 34), ('QB Easton Stick', '2015-18', '', 88),
              ('WR Charles Wiest', '2001', 'Minnesota State', 13), ('WR Warren Holloway', '2011', '', 77), ('WR Zach Vraa', '2011-15', '', 195),
              ('WR Len Kretchman', '1988', 'Northern Colorado', 232), ('WR Zach Vraa', '2013', '', 1191), ('WR Zach Vraa', '2011-15', '', 2957),
              ('WR TR McDonald', '1993', 'St. Cloud State', 4), ('WR Bryce Lance', '2024', '', 17), ('WR Zach Vraa', '2011-15', '', 28),
              ('DE Jerry Dahl', '1974', 'South Dakota State', 6), ('DE Jerry Dahl', '1974', '', 27), ('DE Kyle Emanuel', '2011-14', '', 35),
              ('DB Frank Esposito', '1953', 'Northern Iowa', 4), ('DB Cole Wisniewski', '2023', '', 8), ('DB Marcus Williams', '2010-13', '', 21)],
        signs=[['#NDSU'], ['Green', 'And', 'Gold'], ['Go', 'Bison'], ['The', 'Herd'], ['Bison'], ['NDSU', 'Football']],
        facts=['North Dakota State has won 18 national titles: 10 in the FCS, 5 in Division II and 3 small-college titles.',
               'Two Bison quarterbacks were among the first three picks of an NFL draft: Carson Wentz in 2016 and Trey Lance in 2021.',
               'The Bison moved up to the FBS and joined the Mountain West in 2026.']),
    169: dict(
        league=(4, 8), look=211, players=211, rival=211, was_fcs=True,
        coaches=[('Casey', 'Woods'), ('Mark', 'Cala'), ('Jack', 'Curtis')],
        seasons=[(7, 6), (8, 4), (4, 7), (5, 6), (8, 4), (5, 5), (1, 10), (4, 7), (3, 8), (4, 7), (1, 10), (4, 8), (5, 7), (3, 8), (2, 9), (5, 6), (6, 5),
                 (4, 7), (6, 5), (2, 9), (4, 6), (6, 5), (4, 7), (4, 7), (6, 5), (5, 6), (5, 6), (5, 6), (5, 6), (7, 4), (4, 7), (4, 7), (7, 4)],
        totals=dict(TCWI=508, TCLO=550, TCTI=40, TCHW=267, TCHL=308, TCHT=19, CBOW=0, CBOL=4, NUMC=10, FCYR=2020 - 1750, TPSW=7, TPSL=6,
                    NCYN=0, NCYR=0, TMAA=11546),
        drafted=(0, 0, 0, 0),
        bowls=[], titles=[(2020, 17), (1990, 17), (1989, 17)],
        # through 2025: Wikipedia's "Missouri State Bears football statistical leaders", which has no record for sacks in a game
        book=[('HB Maurice Daniels', '1998', 'CS Northridge', 248), ('HB Michael Cosey', '1996', '', 1453), ('HB John Gianini', '1976-80', '', 2867),
              ('HB Gerald Davis', '2007', 'Indiana State', 5), ('HB Gerald Davis', '2007', '', 19), ('QB DeAndre Smith', '1987-90', '', 40),
              ('QB A.J. Porter', '2003', 'Illinois State', 460), ('QB Jacob Clark', '2024', '', 3604), ('QB Cody Kirby', '2007-10', '', 8183),
              ('QB Jay Rodgers', '1999', 'Southern Illinois', 5), ('QB Jacob Clark', '2025', '', 28), ('QB Jacob Clark', '2022-25', '', 64),
              ('WR Malik Earl', '2017', 'Western Illinois', 14), ('WR Raylen Sharpe', '2023', '', 73), ('TE Clay Harbor', '2006-09', '', 150),
              ('WR Steven Rush', '2003', 'Illinois State', 249), ('WR Ty Scott', '2021', '', 1110), ('WR J. Saffold', '2009-11', '', 2221),
              ('WR Steven Rush', '2003', 'Illinois State', 4), ('WR Jeff Hewitt', '1998', '', 8), ('WR Steve Newbold', '1977-80', '', 18),
              ('Not on record', '', '', 0), ('DT Dennis Heim', '1976', '', 16), ('DT Dennis Heim', '1974-77', '', 41),
              ('DB Chris Waters', '1979', 'Truman State', 4), ('DB Mike Armentrout', '1983', '', 10), ('DB Adrion Smith', '1990-93', '', 24)],
        signs=[['Go', 'Bears'], ['Maroon', 'And', 'White'], ['Bears'], ['MoState'], ['Bear', 'Up'], ['Bears', 'Football']],
        facts=['Missouri State moved up to the FBS in 2025 and reached a bowl game, the Xbox Bowl, in its first season there.',
               'The school was called Southwest Missouri State until 2005.',
               'The Bears played their first football season in 1909.']),
    175: dict(
        league=(4, 8), look=211, players=211, rival=218, stadium=226, crowd=91,       # 226: Bowers Stadium, made in sam_houston.py
        coaches=[('Phil', 'Longo'), ('Zack', 'Patterson'), ('F.', 'Aughtry-Lindsay')],      # as the season began
        seasons=[(2, 10), (10, 3), (3, 9), (5, 4), (11, 1), (10, 0), (7, 5), (6, 5), (12, 2), (12, 1), (11, 4), (11, 5), (9, 5), (11, 4), (14, 1),
                 (6, 5), (5, 6), (4, 6), (7, 4), (6, 5), (3, 7), (11, 3)],
        # totals: Wikipedia's list of seasons (its main page has a few wins more)
        totals=dict(TCWI=576, TCLO=500, TCTI=36, TCHW=316, TCHL=295, TCHT=16, CBOW=4, CBOL=1, NUMC=15, FCYR=2021 - 1750, TPSW=2, TPSL=10,
                    NCYN=2, NCYR=2020 - 1750, TMAA=4773),
        drafted=(0, 0, 0, 0),
        bowls=[(2024, 29)], titles=[(y, 17) for y in (2021, 2020, 2016, 2014, 2012, 2011, 2004, 2001)],
        # through 2025: Wikipedia's "Sam Houston Bearkats football statistical leaders"; of tied records the first
        book=[('HB Timothy Flanders', '2011', 'Montana', 287), ('HB Timothy Flanders', '2011', '', 1644), ('HB Tim Flanders', '2010-13', '', 5664),
              ('HB Timothy Flanders', '2011', 'New Mexico', 5), ('HB Timothy Flanders', '2011', '', 22), ('HB Tim Flanders', '2010-13', '', 66),
              ('QB Dustin Long', '2004', 'McNeese State', 577), ('QB Jeremiah Briscoe', '2017', '', 5003), ('QB Jerem. Briscoe', '2015-17', '', 11488),
              ('QB Jeremiah Briscoe', '2016', 'SF Austin', 7), ('QB Jeremiah Briscoe', '2016', '', 57), ('QB Jerem. Briscoe', '2015-17', '', 116),
              ('WR Jason Mathenia', '2004', 'Eastern Washington', 13), ('WR Jarrod Fuller', '2004', '', 99), ('WR Yedidiah Louis', '2014-17', '', 294),
              ('WR Nathan Stewart', '2016', 'McNeese State', 268), ('WR Nathan Stewart', '2017', '', 1648), ('WR Nathan Stewart', '2016-19', '', 4494),
              ('WR Matt Dominguez', '1999', 'Nicholls State', 4), ('WR Jonathon Cooper', '2001', '', 18), ('WR Davion Davis', '2015-18', '', 40),
              ('DT Michael Bankston', '1991', 'Angelo State', 4), ('DE Andre Finley', '1988', '', 15), ('DT P.J. Hall', '2014-17', '', 42),
              ('DB Charles Stanley', '1977', 'Howard Payne', 3), ('DB Dax Swanson', '2011', '', 8), ('DB Dax Swanson', '2009-12', '', 14)],
        signs=[['Eat', 'Em', 'Up', 'Kats'], ['Orange', 'And', 'White'], ['Go', 'Kats'], ['SHSU'], ['Bearkats'], ['Sam', 'Houston']],
        facts=['Sam Houston won the FCS national title of the 2020 season, which was played in the spring of 2021.',
               'The Bearkats joined Conference USA in 2023 and won their first FBS bowl game in 2024: the New Orleans Bowl.',
               'Timothy Flanders ran for 5,664 yards and 66 touchdowns from 2010 to 2013.']),
    176: dict(
        league=(4, 8), look=211, players=211, rival=211, stadium=228, crowd=56,       # 228: Fifth Third Stadium, made in kennesaw.py
        coaches=[('Jerry', 'Mack'), ('Mitch', 'Militello'), ('Marc', 'Mattioli')],
        seasons=[(10, 4), (2, 10), (3, 6), (5, 6), (11, 2), (4, 1), (11, 3), (11, 2), (12, 2), (8, 3), (6, 5)],
        totals=dict(TCWI=83, TCLO=44, TCTI=0, TCHW=39, TCHL=19, TCHT=0, CBOW=0, CBOL=1, NUMC=4, FCYR=2025 - 1750, TPSW=10, TPSL=4,
                    NCYN=0, NCYR=0, TMAA=10743),
        drafted=[(0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 1)],
        bowls=[], titles=[(2025, 4), (2021, 17), (2018, 17), (2017, 17)],
        # through 2025: Wikipedia's "Kennesaw State Owls football statistical leaders"
        book=[('HB B. Rechsteiner', '2019', 'Missouri State', 221), ('QB Chandler Burks', '2017', '', 1103), ('QB Chandler Burks', '2015-18', '', 2813),
              ('HB Trey White', '2016', 'Monmouth', 4), ('QB Chandler Burks', '2018', '', 29), ('QB Chandler Burks', '2015-18', '', 56),
              ('QB Amari Odom', '2025', 'Missouri State', 387), ('QB Amari Odom', '2025', '', 2594), ('QB Chandler Burks', '2015-18', '', 3638),
              ('QB Amari Odom', '2025', 'Missouri State', 5), ('QB Amari Odom', '2025', '', 19), ('QB Chandler Burks', '2015-18', '', 33),
              ('WR Justin Sumpter', '2016', 'Duquesne', 8), ('WR Gabriel Benyard', '2025', '', 60), ('WR Justin Sumpter', '2015-18', '', 111),
              ('WR Justin Sumpter', '2016', 'Duquesne', 187), ('WR Gabriel Benyard', '2025', '', 949), ('WR Justin Sumpter', '2015-18', '', 1989),
              ('WR Justin Sumpter', '2016', 'Point', 2), ('WR Gabriel Benyard', '2025', '', 9), ('WR Justin Sumpter', '2015-18', '', 21),
              ('LB Joel Parker', '2019', 'Alabama State', 3), ('LB Bryson Armstrong', '2017', '', 11), ('LB B. Armstrong', '2017-20', '', 18),
              ('DB Dante Blackmon', '2016', 'Duquesne', 3), ('DB Dante Blackmon', '2016', '', 6), ('DB M. Montgomery', '2018-23', '', 12)],
        signs=[['Hooty', 'Hoo'], ['Black', 'And', 'Gold'], ['Go', 'Owls'], ['KSU'], ['Owls'], ['Kennesaw', 'State']],
        facts=['Kennesaw State won Conference USA in 2025, its second season in the FBS.',
               'The Owls played their first football season in 2015.',
               'Wrestler Bron Breakker holds the single-game rushing record: 221 yards as Bronson Rechsteiner in 2019.']),
    177: dict(
        league=(4, 8), look=211, players=211, rival=176, stadium=229, crowd=211,      # 229: AmFirst Stadium, made in jacksonville.py
        coaches=[('Charles', 'Kelly'), ('Taylor', 'Housewright'), ('Brian', 'Williams')],
        seasons=[(9, 5), (9, 5), (9, 4), (9, 2), (5, 6), (10, 3), (6, 6), (9, 4), (10, 2), (10, 2), (13, 2), (10, 2), (11, 4), (6, 5), (7, 4),
                 (9, 3), (8, 3), (8, 3), (6, 5), (6, 5), (6, 5), (9, 2), (8, 4), (5, 6), (5, 6), (4, 6), (1, 10), (7, 4), (1, 10), (1, 9), (7, 4),
                 (4, 7), (3, 7)],
        totals=dict(TCWI=630, TCLO=432, TCTI=40, TCHW=314, TCHL=141, TCHT=11, CBOW=8, CBOL=3, NUMC=26, FCYR=2024 - 1750, TPSW=9, TPSL=5,
                    NCYN=1, NCYR=1992 - 1750, TMAA=19993),
        drafted=(0, 0, 0, 0),   # nobody since 2018
        bowls=[(2025, 217), (2023, 29), (1977, 217), (1970, 217), (1966, 217)],     # years go back 63 at most
        titles=[(2024, 4)] + [(y, 17) for y in (2022, 2020, 2018, 2017, 2016, 2015, 2014, 2011, 2004, 2003)],
        # through 2025: Wikipedia's "Jacksonville State Gamecocks football statistical leaders"; of tied records the first
        book=[('HB Kory Chapman', '2003', 'UT Martin', 298), ('HB Troymaine Pope', '2015', '', 1788), ('HB Boyce Callahan', '1970-73', '', 4237),
              ('HB DaMarcus James', '2013', 'Austin Peay', 5), ('HB DaMarcus James', '2013', '', 29), ('HB DaMarcus James', '2011-14', '', 49),
              ('QB Marques Ivory', '2010', 'Eastern Kentucky', 444), ('QB Zerrick Cooper', '2018', '', 3416), ('QB Zerrick Cooper', '2018-21', '', 9628),
              ('QB Marques Ivory', '2012', 'UT Martin', 6), ('QB Zerrick Cooper', '2018', '', 32), ('QB Zerrick Cooper', '2018-21', '', 74),
              ('WR Josh Barge', '2015', 'Auburn', 14), ('WR Josh Barge', '2015', '', 92), ('WR Josh Barge', '2013-16', '', 247),
              ('WR Ronald Bonner', '1997', 'Northwestern State', 247), ('WR Josh Barge', '2015', '', 1145), ('WR Josh Barge', '2013-16', '', 3611),
              ('WR Alan Bonner', '2012', 'UT Martin', 5), ('WR Josh Pearson', '2018', '', 17), ('WR Josh Pearson', '2018-19', '', 30),
              ('DE Mark Word', '1998', 'Middle Tennessee', 4), ('DE Mark Word', '1998', '', 14), ('DE Darius Jackson', '2014-17', '', 27),
              ('DB Darron Edwards', '1995', 'Samford', 4), ('DB Ray Vinson', '1966', '', 10), ('DB Ray Vinson', '1964-66', '', 16)],
        signs=[['#JaxState'], ['Red', 'And', 'White'], ['Go', 'Gamecocks'], ['Fear The', 'Beak'], ['Gamecocks'], ['Jax', 'State']],
        facts=['Jacksonville State won Conference USA in 2024, its second season in the FBS.',
               'The Gamecocks won the Division II national title in 1992, 17-13 against Pittsburg State.',
               'In 2015 Jacksonville State took Auburn to overtime and played for the FCS title.']),
    178: dict(
        league=(4, 8), look=211, players=211, rival=230, stadium=230, crowd=77,       # stadium 230: Delaware Stadium, made in delaware.py
        coaches=[('Ryan', 'Carty'), ('Terence', 'Archer'), ('Manny', 'Rojas')],
        seasons=[(7, 6), (9, 2), (9, 4), (8, 5), (5, 6), (7, 1), (5, 7), (7, 5), (7, 4), (4, 7), (4, 7), (6, 6), (7, 5), (5, 6), (7, 4),
                 (12, 3), (6, 5), (4, 8), (11, 4), (5, 6), (6, 5), (9, 4), (15, 1), (6, 6), (4, 6), (12, 2), (7, 4), (7, 4), (12, 2), (8, 4), (11, 2),
                 (7, 3), (9, 4)],
        # national titles: 4 small-college, 1 Division II, 1 FCS
        totals=dict(TCWI=748, TCLO=491, TCTI=44, TCHW=240, TCHL=143, TCHT=0, CBOW=9, CBOL=3, NUMC=17, FCYR=2020 - 1750, TPSW=7, TPSL=6,
                    NCYN=6, NCYR=2003 - 1750, TMAA=16751),
        drafted=(0, 0, 0, 0),
        bowls=[(y, 217) for y in (2025, 1979, 1974, 1971, 1970, 1969, 1968)],
        titles=[(y, 17) for y in (2020, 2010, 2004, 2003, 2000, 1995, 1992, 1991, 1988, 1986)],
        # through 2025: Wikipedia's "Delaware Fightin' Blue Hens football statistical leaders"; of tied records the first
        book=[('HB Omar Cuff', '2007', 'Delaware State', 288), ('HB Omar Cuff', '2007', '', 1945), ('HB Daryl Brown', '1991-94', '', 4587),
              ('HB Omar Cuff', '2007', 'William & Mary', 6), ('HB Omar Cuff', '2007', '', 35), ('HB Omar Cuff', '2004-07', '', 65),
              ('QB Matt Nagy', '1998', 'UConn', 556), ('QB Joe Flacco', '2007', '', 4263), ('QB Matt Nagy', '1997-00', '', 8214),
              ('QB Nolan Henderson', '2022', 'Hampton', 5), ('QB Nolan Henderson', '2022', '', 32), ('QB Matt Nagy', '1997-00', '', 58),
              ('WR Justin Long', '2004', 'Maine', 16), ('WR Eddie Conti', '1998', '', 91), ('WR Aaron Love', '2005-08', '', 193),
              ('WR Eddie Conti', '1998', 'UConn', 354), ('WR Eddie Conti', '1998', '', 1712), ('WR Eddie Conti', '1994-98', '', 3737),
              ('WR Courtney Batts', '1994', 'West Chester', 4), ('WR Pat Walker', '1969', '', 12), ('WR Eddie Conti', '1994-98', '', 31),
              ('DE Jamie Bittner', '1980', 'Villanova', 6), ('DE Joe Quigg', '1983', '', 16), ('DE Matt Morrill', '1990-93', '', 30),
              ('DB Warren McIntire', '1991', 'UMass', 3), ('DB George Schmitt', '1982', '', 13), ('DB George Schmitt', '1980-82', '', 22)],
        signs=[['#BlueHens'], ['Blue', 'And', 'Gold'], ['Go', 'Hens'], ['Fightin', 'Hens'], ['Blue Hens'], ['Delaware', 'Football']],
        facts=['Delaware won its first bowl game as an FBS team: the 2025 68 Ventures Bowl, 20-13 against Louisiana.',
               'Super Bowl MVP Joe Flacco threw for 4,263 yards for the Blue Hens in 2007.',
               'The Blue Hens have won six national titles, the last one in 2003 with a 15-1 record.']),
    179: dict(
        league=(4, 8), look=211, players=211, rival=60, stadium=231, crowd=211,       # stadium 231: its own from the disc, see new_mexico_state.py
        coaches=[('Tony', 'Sanchez'), ('David', 'Yost'), ('Joe', 'Morris')],
        seasons=[(4, 8), (3, 9), (10, 5), (7, 6), (2, 10), (1, 1), (2, 10), (3, 9), (7, 6), (3, 9), (3, 9), (2, 10), (2, 10), (1, 11), (4, 9),
                 (2, 10), (3, 10), (3, 9), (4, 9), (4, 8), (0, 12), (5, 6), (3, 9), (7, 5), (5, 7), (3, 8), (6, 5), (3, 8), (2, 9), (1, 10), (4, 7),
                 (3, 8), (5, 6)],
        totals=dict(TCWI=462, TCLO=688, TCTI=30, TCHW=130, TCHL=304, TCHT=7, CBOW=4, CBOL=1, NUMC=4, FCYR=1978 - 1750, TPSW=4, TPSL=8,
                    NCYN=0, NCYR=0, TMAA=9505),
        drafted=(0, 0, 0, 0),   # nobody since 2020
        bowls=[(2022, 4), (2017, 15)], titles=[(1978, 17), (1976, 17)],
        # through 2025: Wikipedia's "New Mexico State Aggies football statistical leaders"; of tied records the first
        book=[('HB Preacher Pilot', '1961', 'Hardin-Simmons', 319), ('HB Larry Rose III', '2015', '', 1651), ('HB Denvis Manns', '1995-98', '', 4692),
              ('HB Robert Foster', '1917', 'New Mexico', 7), ('HB Bob Gaiters', '1960', '', 23), ('HB Preacher Pilot', '1961-63', '', 37),
              ('QB Cody Ledbetter', '1995', 'UNLV', 546), ('QB Chase Holbrook', '2006', '', 4619), ('QB Chase Holbrook', '2006-08', '', 11846),
              ('QB Sal Olivas', '1967', 'Northern Arizona', 5), ('QB Chase Holbrook', '2006', '', 34), ('QB Chase Holbrook', '2006-08', '', 85),
              ('WR Paul Dombrowski', '2005', 'San Jose State', 16), ('WR Chris Williams', '2006', '', 92), ('WR A.J. Harris', '2005-08', '', 269),
              ('WR Jeff Evans', '1978', 'Southern Illinois', 310), ('WR Chris Williams', '2006', '', 1425), ('WR Chris Williams', '2005-08', '', 3555),
              ('WR Lucious Davis', '1993', 'UNLV', 4), ('WR Ryan Shaw', '1998', '', 13), ('WR Chris Williams', '2005-08', '', 32),
              ('LB Fredd Young', '1983', 'Louisiana Tech', 6), ('DE Joe Campbell', '1986', '', 19), ('DE Joe Campbell', '1984-87', '', 26),
              ('DB Abelardo Alba', '1966', 'Wichita State', 3), ('DB Abelardo Alba', '1966', '', 8), ('DB H. Menefee', '1961-65', '', 16)],
        signs=[['#AggieUp'], ['Crimson', 'And', 'White'], ['Go', 'Aggies'], ['Aggie Up'], ['Aggies'], ['NM', 'State']],
        facts=['New Mexico State went 11-0 in 1960 and won the Sun Bowl, 20-13 against Utah State.',
               'The Aggies won the 2017 Arizona Bowl in overtime. It was their first bowl game in 57 years.',
               'New Mexico State won 10 games in 2023 and played for the Conference USA title.']),
    180: dict(
        league=(5, 30), look=211, players=211, rival=182, stadium=233, crowd=76,      # stadium 233: its own from the disc, see umass_uconn.py
        coaches=[('Jason', 'Candle'), ('Nunzio', 'Campanile'), ('Ryan', 'Manalac')],
        seasons=[(9, 4), (9, 4), (3, 9), (6, 7), (1, 11), (0, 0), (2, 10), (1, 11), (3, 9), (3, 9), (6, 7), (2, 10), (3, 9), (5, 7), (5, 7),
                 (8, 5), (8, 5), (8, 5), (9, 4), (4, 8), (5, 6), (8, 4), (9, 3), (6, 6), (2, 9), (3, 8), (4, 7), (10, 3), (7, 4), (5, 6), (8, 3),
                 (4, 7), (6, 5)],
        # conference games since 1947: the coaches' records
        totals=dict(TCWI=539, TCLO=616, TCTI=38, TCHW=197, TCHL=195, TCHT=9, CBOW=4, CBOL=5, NUMC=26, FCYR=2010 - 1750, TPSW=9, TPSL=4,
                    NCYN=0, NCYR=0, TMAA=30444),
        drafted=[(0, 0, 0, 1), (0, 0, 0, 1), (0, 0, 1, 0), (0, 0, 0, 0)],       # 2026, 2025, 2024, 2023
        bowls=[(2024, 217), (2009, 21), (2008, 217), (2004, 4)],
        titles=[(y, 17) for y in (2010, 2007, 1989, 1986, 1983, 1982, 1973, 1971, 1970, 1968)],
        # through 2025: Wikipedia's "UConn Huskies football statistical leaders"; of tied records the first. It has no rushing touchdowns
        # in a game (Mensah's five: uconnhuskies.com, the most since 1993) and no sacks in a game: nobody's name, and a usual number
        book=[('HB Nick Giaquinto', '1976', 'Holy Cross', 277), ('HB Donald Brown', '2008', '', 2083), ('HB Donald Brown', '2006-08', '', 3800),
              ('HB Kevin Mensah', '2019', 'UMass', 5), ('HB Walt Trojanowski', '1945', '', 22), ('HB Wilbur Gilliard', '1992-95', '', 34),
              ('QB Casey Cochran', '2013', 'Memphis', 461), ('QB Dan Orlovsky', '2003', '', 3485), ('QB Dan Orlovsky', '2001-04', '', 10706),
              ('QB Dan Orlovsky', '2003', 'Akron', 5), ('QB Dan Orlovsky', '2003', '', 33), ('QB Dan Orlovsky', '2001-04', '', 84),
              ('WR Geremy Davis', '2013', 'Memphis', 15), ('WR Skyler Bell', '2025', '', 101), ('WR Mark Didio', '1988-91', '', 239),
              ('WR Keith Hugger', '1981', 'Delaware', 236), ('WR Mark Didio', '1991', '', 1354), ('WR Mark Didio', '1988-91', '', 3535),
              ('WR Reggie Eccleston', '1980', 'Rhode Island', 4), ('WR Skyler Bell', '2025', '', 13), ('WR Alex Davis', '1989-92', '', 24),
              ('Not known', '', '', 5), ('DE Steve Beal', '1978', '', 13), ('DE T. Williams', '2009-12', '', 30),
              ('DB Leo Pinsky', '1944', 'Norwich', 3), ('DB Lenny King', '1955', '', 10), ('DB Matt Latham', '1982-84', '', 18)],
        signs=[['#UConn'], ['Navy', 'And', 'White'], ['Go', 'Huskies'], ['Bleed', 'Blue'], ['Huskies'], ['UConn', 'Football']],
        facts=['UConn won nine games in both 2024 and 2025.',
               'Donald Brown ran for 2,083 yards in 2008, the most in a season at UConn.',
               'The Huskies won a share of the Big East title in 2010 and went to the Fiesta Bowl.']),
    182: dict(
        league=(7, 2), look=211, players=211, rival=180, stadium=232, crowd=55,       # stadium 232: McGuirk Alumni Stadium, made in umass_uconn.py
        coaches=[('Joe', 'Harasymiak'), ('Max', 'Warner'), ('Jared', 'Keyte')],
        seasons=[(0, 12), (2, 10), (3, 9), (1, 11), (1, 11), (0, 4), (1, 11), (4, 8), (4, 8), (2, 10), (3, 9), (3, 9), (1, 11), (1, 11), (5, 6),
                 (6, 5), (5, 6), (7, 5), (10, 3), (13, 2), (7, 4), (6, 5), (10, 3), (8, 4), (3, 8), (7, 4), (9, 4), (12, 3), (2, 9), (6, 5), (6, 5),
                 (5, 6), (9, 2)],
        # national title: 1 FCS
        totals=dict(TCWI=584, TCLO=657, TCTI=51, TCHW=253, TCHL=174, TCHT=6, CBOW=1, CBOL=2, NUMC=22, FCYR=2007 - 1750, TPSW=0, TPSL=12,
                    NCYN=1, NCYR=1998 - 1750, TMAA=8789),
        drafted=(0, 0, 0, 0),   # nobody since 2021
        bowls=[(1972, 217)], titles=[(y, 17) for y in (2007, 2006, 2003, 1999, 1998, 1990, 1988, 1986, 1982, 1981)],
        # through 2025: Wikipedia's "UMass Minutemen football statistical leaders"; of tied records the first
        book=[('HB Frank Alessio', '1995', 'Boston University', 337), ('HB Marcel Shipp', '1998', '', 2542), ('HB Marcel Shipp', '1997-00', '', 6250),
              ('HB Lou Bush', '1932', 'Cooper Union', 5), ('HB Marcel Shipp', '1999', '', 24), ('HB Marcel Shipp', '1997-00', '', 58),
              ('QB Blake Frohnapfel', '2014', 'Bowling Green', 589), ('QB Todd Bankhead', '1998', '', 3919), ('QB Liam Coen', '2004-08', '', 11031),
              ('QB Mike Fallon', '1977', 'Youngstown State', 5), ('QB Todd Bankhead', '1998', '', 34), ('QB Liam Coen', '2004-08', '', 90),
              ('WR Tajae Sharpe', '2015', 'FIU', 15), ('WR Tajae Sharpe', '2015', '', 111), ('WR Tajae Sharpe', '2012-15', '', 277),
              ('WR Andy Isabella', '2018', 'Liberty', 303), ('WR Andy Isabella', '2018', '', 1698), ('WR Andy Isabella', '2015-18', '', 3526),
              ('WR Jimmy Moore', '1998', 'UConn', 4), ('WR Jimmy Moore', '1998', '', 16), ('WR Adrian Zullo', '1998-02', '', 32),
              ('LB Scott Assencoa', '1992', 'UConn', 5), ('DE Mario Perry', '1992', '', 15), ('DE Mario Perry', '1989-93', '', 33),
              ('DB Steven Rogers', '1968', 'Delaware', 4), ('DB Don Junkins', '1952', '', 8), ('DB Shannon James', '2001-05', '', 20)],
        signs=[['#Flagship'], ['Maroon', 'And', 'White'], ['Go', 'UMass'], ['Fight', 'Mass'], ['Minutemen'], ['UMass', 'Football']],
        facts=['UMass won the 1998 Division I-AA national title, 55-43 against Georgia Southern.',
               'Marcel Shipp ran for 6,250 yards for the Minutemen from 1997 to 2000.',
               'Andy Isabella caught passes for 1,698 yards in 2018, a school record.']),
    183: dict(
        league=(4, 8), look=211, players=211, rival=230, stadium=234, crowd=73,       # stadium 234: Williams Stadium, made in liberty_sacramento.py
        coaches=[('Jamey', 'Chadwell'), ('Newland', 'Isaac'), ('Shawn', 'Quinn')],
        seasons=[(4, 8), (8, 4), (13, 1), (8, 5), (8, 5), (10, 1), (8, 5), (6, 6), (6, 5), (6, 5), (6, 5), (9, 5), (8, 4), (6, 5), (7, 4),
                 (8, 3), (8, 3), (10, 2), (8, 3), (6, 5), (1, 10), (6, 5), (6, 6), (2, 9), (3, 8), (3, 8), (4, 7), (5, 6), (9, 2), (5, 6), (8, 3),
                 (5, 6), (6, 5)],
        # all games: the sum of Wikipedia's seasons (its own total is out of date); conference games since 2002
        totals=dict(TCWI=311, TCLO=266, TCTI=4, TCHW=71, TCHL=31, TCHT=0, CBOW=3, CBOL=3, NUMC=9, FCYR=2023 - 1750, TPSW=4, TPSL=8,
                    NCYN=0, NCYR=0, TMAA=18371),
        drafted=[(0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 0), (0, 0, 0, 1)],       # 2026, 2025, 2024, 2023
        bowls=[(2021, 0), (2020, 217), (2019, 217)], titles=[(2023, 4)] + [(y, 17) for y in (2016, 2014, 2013, 2012, 2010, 2009, 2008, 2007)],
        # through 2025: Wikipedia's "Liberty Flames football statistical leaders"; of tied records the first, or the latest if only that is named
        book=[('HB L. Worthington', '1994', 'Charleston South.', 305), ('HB Rashad Jennings', '2008', '', 1500), ('HB Dre Barnes', '2001-04', '', 4035),
              ('HB Kim Raynor', '1979', 'Ferrum', 5), ('HB Rashad Jennings', '2008', '', 17), ('HB Rashad Jennings', '2006-08', '', 42),
              ('QB Stephen Calvert', '2019', 'UMass', 474), ('QB Stephen Calvert', '2019', '', 3663), ('QB Stephen Calvert', '2016-19', '', 12025),
              ('QB Phil Basso', '1984', 'Mars Hill', 6), ('QB Kaidon Salter', '2023', '', 32), ('QB Stephen Calvert', '2016-19', '', 93),
              ('WR Pat Kelly', '2012', 'Coastal Carolina', 16), ('WR Darrin Peterson', '2014', '', 85), ('WR A. Gandy-Golden', '2016-19', '', 240),
              ('WR A. Gandy-Golden', '2018', 'New Mexico', 245), ('WR A. Gandy-Golden', '2019', '', 1396), ('WR A. Gandy-Golden', '2016-19', '', 3184),
              ('WR Reese Smith', '2024', 'East Carolina', 3), ('WR Chris Summers', '2010', '', 15), ('WR A. Gandy-Golden', '2016-19', '', 33),
              ('DE Aaron DeBerry', '2003', 'Charleston South.', 4), ('DE Eric Simmons', '1981', '', 13), ('DE Chima Uzowihe', '2012-15', '', 25),
              ('DB Dave Hertzler', '1980', 'Lenoir-Rhyne', 4), ('DB Dave Hertzler', '1978', '', 11), ('DB Dave Hertzler', '1977-80', '', 26)],
        signs=[['#GoFlames'], ['Red', 'White', 'Blue'], ['Go', 'Flames'], ['LU'], ['Flames'], ['Liberty', 'Football']],
        facts=['Liberty won its first 13 games in 2023, took the Conference USA title and went to the Fiesta Bowl.',
               'The Flames won a bowl game in each of their first three seasons with one: 2019, 2020 and 2021.',
               'Rashad Jennings ran for 42 touchdowns in three seasons at Liberty.']),
    184: dict(
        league=(7, 2), look=211, players=211, rival=29, stadium=235, crowd=23,       # stadium 235: Hornet Stadium, made in liberty_sacramento.py
        coaches=[('Alonzo', 'Carter'), ('Eric', 'Kiesau'), ('Adam', 'Clark')],
        seasons=[(7, 5), (3, 9), (8, 5), (12, 1), (9, 3), (0, 0), (9, 4), (2, 8), (7, 4), (2, 9), (2, 9), (7, 5), (5, 7), (6, 5), (4, 7),
                 (6, 5), (5, 6), (6, 6), (3, 8), (4, 7), (2, 9), (3, 8), (2, 9), (5, 7), (2, 9), (7, 4), (6, 5), (5, 6), (1, 10), (1, 10), (4, 6),
                 (5, 5), (4, 6)],
        # all games: Wikipedia's total (its seasons add up to 332-413-8)
        totals=dict(TCWI=330, TCLO=414, TCTI=8, TCHW=190, TCHL=240, TCHT=5, CBOW=0, CBOL=2, NUMC=7, FCYR=2022 - 1750, TPSW=7, TPSL=5,
                    NCYN=0, NCYR=0, TMAA=15468),
        drafted=[(0, 0, 0, 0), (0, 0, 0, 1), (0, 0, 0, 0), (0, 0, 1, 0)],       # 2026, 2025, 2024, 2023
        bowls=[], titles=[(y, 17) for y in (2022, 2021, 2019, 1995, 1986, 1966, 1964)],
        # through 2025: Wikipedia's "Sacramento State Hornets football statistical leaders"; it has no sacks and no interceptions in a game:
        # nobody's name, and a usual number
        book=[('HB Charles Roberts', '1999', 'Idaho State', 409), ('HB Charles Roberts', '1998', '', 2260), ('HB Charles Roberts', '1997-00', '', 6553),
              ('HB Charles Roberts', '1999', 'Idaho State', 5), ('HB Charles Roberts', '1999', '', 22), ('HB Charles Roberts', '1997-00', '', 56),
              ('QB Garrett Safron', '2013', 'Portland State', 554), ('QB Garrett Safron', '2014', '', 3490), ('QB Garrett Safron', '2011-14', '', 9713),
              ('QB Garrett Safron', '2013', 'Southern Oregon', 7), ('QB Garrett Safron', '2014', '', 34), ('QB Garrett Safron', '2011-14', '', 86),
              ('WR DeAndre Carter', '2014', 'Southern Utah', 16), ('WR DeAndre Carter', '2014', '', 99), ('WR Fred Amey', '2001-04', '', 248),
              ('WR DeAndre Carter', '2014', 'Southern Utah', 273), ('WR DeAndre Carter', '2014', '', 1321), ('WR Fred Amey', '2001-04', '', 4049),
              ('WR DeAndre Carter', '2013', 'Southern Oregon', 5), ('WR DeAndre Carter', '2014', '', 17), ('WR DeAndre Carter', '2011-14', '', 35),
              ('Not known', '', '', 4), ('DE George Obinna', '2019', '', 14), ('DE George Obinna', '2015-19', '', 33),
              ('Not known', '', '', 3), ('DB Steve Tobias', '1967', '', 10), ('DB Pat Moloney', '1968-70', '', 20)],
        signs=[['#StingersUp'], ['Green', 'And', 'Gold'], ['Go', 'Hornets'], ['Stingers', 'Up'], ['Hornets'], ['Sac', 'State']],
        facts=['Sacramento State won its first 12 games in 2022.',
               'Charles Roberts ran for 6,553 yards from 1997 to 2000, the most at Sacramento State.',
               'The Hornets shared or won the Big Sky title in 2019, 2021 and 2022.']),
}
# order of `book`: each of these for a game, a season and a career (RCDI 0-8, RCDT 0-2)
BOOK = ('rushing yards', 'rushing touchdowns', 'passing yards', 'passing touchdowns', 'receptions', 'receiving yards',
        'receiving touchdowns', 'sacks', 'interceptions')
# player ids in TEAM: team id * 70 + n
STARS = ('TSI1', 'TSI2', 'TMPI', 'TPIO', 'DCAP', 'OCAP')
RATINGS = ('TROV', 'TROF', 'TRDE', 'TRST', 'TRQB', 'TRRB', 'TWRR', 'TROL', 'TRDL', 'TRLB', 'TRDB')
OWN_ID = ('TGID', 'TOID', 'TSID', 'TGPT', 'TGRP')


def teams(schools):
    return [s for s in schools if s[0] in FBS]


def _copy(t, key, src, new, **also):
    """Copies of a team's rows under another id; returns their numbers."""
    out = []
    for r in t.find(key, src):
        i = t.add_copy(r)
        t.set(i, key, new)
        for f, v in also.items():
            t.set(i, f, v)
        out.append(i)
    assert out, (t.name, src)
    return out


def _fresh(t, key, src, new, **also):
    """_copy in place of the rows the id may have as an FCS team."""
    t.drop(key, new)
    return _copy(t, key, src, new, **also)


def _history(t, key, tid, rows):
    """Replace a team's rows (at least one is there, as a pattern) by these."""
    have = t.find(key, tid)
    pattern = have[0]
    while len(have) < len(rows):
        have.append(t.add_copy(pattern))
    for r, vals in zip(have, rows):
        for f, v in vals.items():
            t.set(r, f, v)
    for r in sorted(have[len(rows):], reverse=True):
        del t.rows[r]
        t.grow(1)


def _book(t, tid, team):
    """The school's record holders (SRRC, and RBKS that a Dynasty starts from)."""
    assert len(team['book']) == 3 * len(BOOK)
    rows = _copy(t, 'RCDM', team['look'], tid)
    where = {(t.get(r, 'RCDI'), t.get(r, 'RCDT')): r for r in rows}
    assert len(where) == len(rows) == len(team['book'])
    for n, (who, when, against, value) in enumerate(team['book']):
        r = where[divmod(n, 3)]
        last = int(when[:4]) if when else 1900
        if len(when) > 4:
            last += (int(when[5:]) - last) % 100
        for f, v in (('RCDH', f'{who} ({when})' if when else who), ('RCDO', against), ('RCDV', value), ('RCDD', last - 1900 << 9)):
            t.set(r, f, v)


COACHES = (174, 169, 175, 176, 177, 178, 179, 180, 182, 183, 184)       # teams with new coach ids, 393 and up, in the order they were added


def _coach_ids(coaches, tid):
    """Free coach ids for the coaches of one team (the same in every database)."""
    own = sorted(coaches.get(r, 'CCID') for r in coaches.find('TGID', tid))
    if own:
        assert len(own) == 3, own
        return own
    first = 393 + 3 * COACHES.index(tid)
    ids = list(range(first, first + 3))
    assert not any(coaches.find('CCID', c) for c in ids) or coaches.find('TGID', tid), ids
    return ids


def _add_coaches(coaches, tid, team):
    ids = _coach_ids(coaches, tid)
    old = [coaches.get(r, 'CCID') for r in coaches.find('TGID', team['look'])]
    code = coaches.get(coaches.find('TGID', team['look'])[0], 'CLNA').split()[0]
    coaches.grow(max(0, len(coaches.rows) + 3 - coaches.max))      # the disc's has room for 409
    for i, c, (first, last) in zip(_fresh(coaches, 'TGID', team['look'], tid, TOID=tid), ids, team['coaches']):
        coaches.set(i, 'CCID', c)
        coaches.set(i, 'CFNM', first)
        coaches.set(i, 'CLNM', last)
        coaches.set(i, 'CLNA', coaches.get(i, 'CLNA').replace(code, team['short']))
    return old, ids


def add_team(db, school, setup):
    """TEAM row, players, depth chart and coaches in the roster database. setup(row) fills in names, colours and logo."""
    tid, short = school[0], school[5]
    team = dict(FBS[tid], short=short)
    t, p, d = db['TEAM'], db['PLAY'], db['DCHT']
    look, squad = (t.find('TGID', team[k])[0] for k in ('look', 'players'))
    if t.find('TGID', tid):
        i = t.find('TGID', tid)[0]
        t.rows[i][:] = t.rows[look]
    else:
        i = t.add_copy(look)
    for f in OWN_ID:
        assert t.get(i, f) == team['look'], f
        t.set(i, f, tid)
    shift = (tid - team['players']) * 70
    for f in STARS:
        t.set(i, f, t.get(squad, f) + shift)
    for f in RATINGS:
        t.set(i, f, t.get(squad, f))
    setup(i)
    for f, v in team['totals'].items():
        t.set(i, f, v)
    t.set(i, 'CGID', team['league'][0])
    t.set(i, 'DGID', team['league'][1])
    t.set(i, 'TRIV', team['rival'])
    if 'stadium' in team:
        t.set(i, 'SGID', team['stadium'])
    if 'crowd' in team:
        t.set(i, 'TCRP', t.get(t.find('TGID', team['crowd'])[0], 'TCRP'))
    t.set(i, 'TORD', LAST + 1 + sorted(FBS).index(tid))

    pick = random.Random(tid)
    names = [(p.get(r, 'PFNA'), p.get(r, 'PLNA')) for r in range(len(p.rows))]
    taken = set(names)
    for r in _copy(p, 'TGID', team['players'], tid):
        for f in ('PGID', 'POID'):
            assert p.get(r, f) // 70 == team['players'], f
            p.set(r, f, p.get(r, f) + shift)
        while True:
            name = pick.choice(names)[0], pick.choice(names)[1]
            if all(name) and name not in taken:
                break
        taken.add(name)
        p.set(r, 'PFNA', name[0])
        p.set(r, 'PLNA', name[1])
    for r in _copy(d, 'TGID', team['players'], tid):
        d.set(r, 'PGID', d.get(r, 'PGID') + shift)

    old, ids = _add_coaches(db['COCH'], tid, team)
    assert t.get(i, 'TMCP') in (old[0], team['look'])          # some teams have their own id here
    t.set(i, 'TMCP', ids[0])
    k = db['CSKL']
    k.grow(max(0, len(k.rows) + 3 - k.max))
    for a, b in zip(old, ids):
        _fresh(k, 'CCID', a, b)


def static(db, school, first):
    tid, short = school[0], school[5]
    team = dict(FBS[tid], short=short)
    look = team['look']
    _add_coaches(db['COCH'], tid, team)
    for r in _fresh(db['LOLB'], 'TGID', look, tid):
        db['LOLB'].set(r, 'PFNA', short)
    for n, key, also in (('RACC', 'TOID', {}), ('GEAR', 'TOID', {}), ('TM2R', 'TOID', {'PLIX': tid})):
        _fresh(db[n], key, look, tid, **also)
    f = db['TFCT']
    for r, text in zip(_fresh(f, 'TOID', look, tid), team['facts']):
        f.set(r, 'FTXT', text)
    s = db['TSPH']
    _copy(s, 'TGID', look, tid)
    _history(s, 'TGID', tid, [dict(SEYR=n + 1, WINS=won, LOSE=lost) for n, (won, lost) in enumerate(team['seasons'])])
    for n in ('BCHP', 'CCHP'):
        h = db[n]                   # a model team without bowls or titles has no rows: anybody's will do as a pattern
        _copy(h, 'TGID', look if h.find('TGID', look) else h.get(0, 'TGID'), tid)
    _history(db['BCHP'], 'TGID', tid, [dict(SEYR=first - year, BIDX=bowl) for year, bowl in team['bowls']])
    _history(db['CCHP'], 'TGID', tid, [dict(SEYR=first - year, CGID=league) for year, league in team['titles']])
    _book(db['SRRC'], tid, team)
    w = db['DYWT']
    for n, r in enumerate(_copy(w, 'TGID', look, tid)):
        words = team['signs'][n % len(team['signs'])]
        for k in range(6):
            w.set(r, f'DWS{k + 1}', words[k] if k < len(words) else '')


def template(db, schools):
    """The database a Dynasty starts from: conference members, position needs, and room in every table with rows per team."""
    schools = teams(schools)
    for tid, *_ in schools:
        team = FBS[tid]
        db['RBKS'].grow(3 * len(BOOK))          # as much room for new ones as before
        _book(db['RBKS'], tid, team)
        for n in ('TPDA', 'TPHS'):
            _fresh(db[n], 'TGID', team['look'], tid)
        h, years = db['TPHS'], team['drafted']
        for k, r in enumerate(sorted(h.find('TGID', tid), key=lambda r: -h.get(r, 'dryr'))):    # players drafted in the last four years
            for f, v in zip(('PDR1', 'PDR2', 'PDR3', 'PDRL'), years[k] if isinstance(years, list) else years):
                db['TPHS'].set(r, f, v)
    for n in ('COCH', 'CSKL', 'CPRF'):          # one row per coach
        db[n].grow(3 * len(schools))
    db['STAD'].grow(len(schools))               # the game adds a row for a stadium that a second school uses, and has room for two
    if LAST + 1 + len(schools) > 127:           # the teams' ranks by position had 7 bits
        db['TPDA'].widen(PPSR=8, PYPV=8)
    for n in db.order:
        t = db[n]
        if n not in ('TEAM', 'PLAY', 'DCHT') and ('TGID' in t.fields or 'SGNM' in t.fields) and t.max >= 119 and n not in ('SCRT', 'TPHS'):
            t.grow(-(-t.max // 126) * len(schools))
