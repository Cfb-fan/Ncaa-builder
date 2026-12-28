"""70 more FCS schools for mods/add_fcs.py (ids 240-309): with them the game has every FCS school of 2026.

68 of them wear their real uniforms. Those come from TheFloridaManCustoms' FCS mod for the PS3 version (part of ericfox5/fcs-mod-companion
on GitHub), as do the 70 logos; mods/fcs_real_art.py turns the PS3 packages into Xbox 360 ones and writes them into mods/fcs_real_src
(not in git; without that mod fcs_schools_art.others paints it). Charleston Southern's and Western Carolina's jerseys and pants were not in there (their places held BYU's
and Louisiana's): theirs are our own design, painted like those of fcs_schools.py. Players are the game's made-up FCS players; home games are
where those of the generic teams are.
"""
import json
import os

from build_mod import ART
from fcs_schools import GENERIC, OTHERS, TABLE as EARLIER, IDS as EARLIER_IDS
from jacksonville import PLACE
from school_pack import School, lower_numbers

SRC = os.path.join(ART, 'fcs_real_src')
FIRST_ID, FIRST_LOGO = 240, 231       # the logo library's entries 231-339 are unused, and 571-679, the score bar's flat ones for them
W, K, SILVER = (240, 240, 240), (26, 26, 26), (178, 181, 186)

# code, name, nickname, short name, campus, first and second colour in the menus, rival, school whose cheerleaders wear similar colours,
# the school's id in the PS3 mod (it names the logo and the uniform). New schools go at the end: ids and logos go by the order.
TABLE = [
    ('AAMUXX', 'Alabama A&M', 'Bulldogs', 'AAMU', 'Huntsville, AL', (102, 0, 0), W, 'Alabama State', 'TEXAAM', 91),
    ('ALASTX', 'Alabama State', 'Hornets', 'ALST', 'Montgomery, AL', (201, 151, 0), K, 'Alabama A&M', 'MISSOU', 27),
    ('ALCNXX', 'Alcorn State', 'Braves', 'ALCN', 'Lorman, MS', (75, 48, 106), (206, 142, 0), 'Jackson State', 'LSUXXX', 30),
    ('UAPBXX', 'Arkansas-Pine Bluff', 'Golden Lions', 'UAPB', 'Pine Bluff, AR', K, (238, 179, 16), 'Grambling', 'MISSOU', 42),
    ('BRWNXX', 'Brown', 'Bears', 'BRWN', 'Providence, RI', (78, 54, 41), (196, 30, 44), 'Rhode Island', 'TEXAAM', 40),
    ('BRYNTX', 'Bryant', 'Bulldogs', 'BRY', 'Smithfield, RI', K, (180, 151, 91), 'Rhode Island', 'MISSOU', 93),
    ('BUCKXX', 'Bucknell', 'Bison', 'BUCK', 'Lewisburg, PA', (0, 56, 101), (232, 119, 34), 'Lehigh', 'OLEMIS', 80),
    ('CAMPXX', 'Campbell', 'Fighting Camels', 'CAMP', 'Buies Creek, NC', (245, 128, 37), K, 'Elon', 'OKLAST', 31),
    ('CCSUXX', 'Central Connecticut', 'Blue Devils', 'CCSU', 'New Britain, CT', (0, 83, 155), W, 'Sacred Heart', 'KENTUC', 66),
    ('CHSOXX', 'Charleston Southern', 'Buccaneers', 'CHSO', 'North Charleston, SC', (0, 38, 100), (168, 153, 110), 'The Citadel', 'NOTDAM', 16),
    ('CHISTX', 'Chicago State', 'Cougars', 'CSU', 'Chicago, IL', (16, 86, 65), W, 'Valparaiso', 'BAYLOR', 117),
    ('CLMBXX', 'Columbia', 'Lions', 'CLMB', 'New York, NY', (0, 56, 101), (155, 203, 235), 'Cornell', 'DUKEXX', 71),
    ('CORNXX', 'Cornell', 'Big Red', 'COR', 'Ithaca, NY', (179, 27, 27), W, 'Columbia', 'WISCON', 39),
    ('DARTXX', 'Dartmouth', 'Big Green', 'DART', 'Hanover, NH', (0, 105, 62), W, 'New Hampshire', 'BAYLOR', 89),
    ('DAYXXX', 'Dayton', 'Flyers', 'DAY', 'Dayton, OH', (206, 17, 65), (0, 75, 141), 'Morehead State', 'LOUISV', 60),
    ('DSUXXX', 'Delaware State', 'Hornets', 'DSU', 'Dover, DE', (0, 156, 222), (238, 49, 36), 'Howard', 'DUKEXX', 69),
    ('DUQXXX', 'Duquesne', 'Dukes', 'DUQ', 'Pittsburgh, PA', (4, 30, 66), (186, 12, 47), 'Robert Morris', 'OLEMIS', 10),
    ('ETAMXX', 'East Texas A&M', 'Lions', 'ETAM', 'Commerce, TX', (0, 56, 108), (241, 178, 15), 'Tarleton State', 'NOTDAM', 98),
    ('EIUXXX', 'Eastern Illinois', 'Panthers', 'EIU', 'Charleston, IL', (0, 75, 131), K, 'Western Illinois', 'KENTUC', 20),
    ('EKUXXX', 'Eastern Kentucky', 'Colonels', 'EKU', 'Richmond, KY', (100, 30, 52), W, 'Austin Peay', 'TEXAAM', 97),
    ('ELONXX', 'Elon', 'Phoenix', 'ELON', 'Elon, NC', (115, 0, 10), (181, 154, 87), 'North Carolina A&T', 'TEXAAM', 49),
    ('FURMXX', 'Furman', 'Paladins', 'FUR', 'Greenville, SC', (88, 44, 131), W, 'Wofford', 'KANSST', 218),
    ('WEBBXX', 'Gardner-Webb', "Runnin' Bulldogs", 'WEBB', 'Boiling Springs, NC', K, (191, 47, 56), 'Charleston Southern', 'TXTECH', 57),
    ('HAMPXX', 'Hampton', 'Pirates', 'HAMP', 'Hampton, VA', (0, 96, 169), W, 'Howard', 'KENTUC', 34),
    ('HARVXX', 'Harvard', 'Crimson', 'HARV', 'Cambridge, MA', (164, 16, 52), K, 'Yale', 'ALBAMA', 72),
    ('HCUXXX', 'Houston Christian', 'Huskies', 'HCU', 'Houston, TX', (28, 78, 157), (243, 101, 44), 'Incarnate Word', 'KENTUC', 229),
    ('HOWXXX', 'Howard', 'Bison', 'HOW', 'Washington, DC', (0, 58, 99), (227, 24, 55), 'Hampton', 'OLEMIS', 2),
    ('LAFXXX', 'Lafayette', 'Leopards', 'LAF', 'Easton, PA', (152, 0, 46), W, 'Lehigh', 'TEXAAM', 94),
    ('LAMARX', 'Lamar', 'Cardinals', 'LAM', 'Beaumont, TX', (220, 0, 50), W, 'McNeese', 'LOUISV', 234),
    ('LEHXXX', 'Lehigh', 'Mountain Hawks', 'LEH', 'Bethlehem, PA', (101, 54, 0), W, 'Lafayette', 'TEXAAM', 112),
    ('LINDXX', 'Lindenwood', 'Lions', 'LIND', 'St. Charles, MO', K, (181, 163, 106), 'SE Missouri State', 'MISSOU', 108),
    ('LIUXXX', 'Long Island', 'Sharks', 'LIU', 'Brookville, NY', (105, 179, 231), (255, 199, 44), 'Stony Brook', 'DUKEXX', 95),
    ('MAINXX', 'Maine', 'Black Bears', 'MAINE', 'Orono, ME', (0, 50, 99), (155, 203, 235), 'New Hampshire', 'DUKEXX', 28),
    ('MRSTXX', 'Marist', 'Red Foxes', 'MRST', 'Poughkeepsie, NY', (200, 16, 46), W, 'Dayton', 'WISCON', 104),
    ('MERCYX', 'Mercyhurst', 'Lakers', 'MU', 'Erie, PA', (0, 85, 59), (29, 42, 79), 'Robert Morris', 'BAYLOR', 113),
    ('MERRXX', 'Merrimack', 'Warriors', 'MERR', 'North Andover, MA', (0, 55, 104), (253, 184, 19), 'Stonehill', 'NOTDAM', 26),
    ('MVSUXX', 'Miss. Valley State', 'Delta Devils', 'MVSU', 'Itta Bena, MS', (0, 112, 60), (229, 25, 55), 'Alcorn State', 'BAYLOR', 6),
    ('MONMXX', 'Monmouth', 'Hawks', 'MONM', 'West Long Branch, NJ', (4, 30, 66), W, 'Towson', 'NOTDAM', 88),
    ('MOREXX', 'Morehead State', 'Eagles', 'MORE', 'Morehead, KY', (0, 94, 184), (255, 207, 0), 'Eastern Kentucky', 'PITTSB', 1),
    ('MORGXX', 'Morgan State', 'Bears', 'MORG', 'Baltimore, MD', (27, 67, 131), (244, 121, 55), 'Howard', 'OKLAST', 41),
    ('MURRXX', 'Murray State', 'Racers', 'MURR', 'Murray, KY', (0, 33, 68), (236, 172, 0), 'SE Missouri State', 'NOTDAM', 52),
    ('NHVNXX', 'New Haven', 'Chargers', 'UNH', 'West Haven, CT', (15, 42, 78), (255, 196, 35), 'Sacred Heart', 'NOTDAM', 116),
    ('NORFXX', 'Norfolk State', 'Spartans', 'NSU', 'Norfolk, VA', (0, 122, 83), (243, 208, 62), 'Hampton', 'BAYLOR', 14),
    ('UNAXXX', 'North Alabama', 'Lions', 'UNA', 'Florence, AL', (70, 22, 107), (219, 159, 17), 'West Georgia', 'LSUXXX', 8),
    ('NCATXX', 'North Carolina A&T', 'Aggies', 'NCAT', 'Greensboro, NC', (0, 61, 109), (243, 178, 55), 'N. Carolina Central', 'NOTDAM', 62),
    ('NCCUXX', 'N. Carolina Central', 'Eagles', 'NCCU', 'Durham, NC', (136, 0, 35), (142, 144, 147), 'North Carolina A&T', 'TEXAAM', 15),
    ('NAUXXX', 'Northern Arizona', 'Lumberjacks', 'NAU', 'Flagstaff, AZ', (0, 51, 102), (255, 210, 0), 'Southern Utah', 'NOTDAM', 111),
    ('NWSTXX', 'Northwestern State', 'Demons', 'NWST', 'Natchitoches, LA', (66, 40, 130), (255, 95, 0), 'Stephen F. Austin', 'LSUXXX', 230),
    ('PENNXX', 'Penn', 'Quakers', 'PENN', 'Philadelphia, PA', (1, 31, 91), (153, 0, 0), 'Princeton', 'OLEMIS', 38),
    ('PRTSTX', 'Portland State', 'Vikings', 'PSU', 'Portland, OR', (21, 71, 52), W, 'Eastern Washington', 'BAYLOR', 102),
    ('PRESXX', 'Presbyterian', 'Blue Hose', 'PRES', 'Clinton, SC', (0, 96, 169), (154, 34, 53), 'Davidson', 'KENTUC', 32),
    ('PRINXX', 'Princeton', 'Tigers', 'PRIN', 'Princeton, NJ', K, (216, 74, 3), 'Penn', 'OKLAST', 11),
    ('RMUXXX', 'Robert Morris', 'Colonials', 'RMU', 'Moon Township, PA', (21, 35, 75), (166, 25, 46), 'Duquesne', 'OLEMIS', 68),
    ('SAMFXX', 'Samford', 'Bulldogs', 'SAM', 'Birmingham, AL', (0, 38, 73), (196, 22, 29), 'Mercer', 'OLEMIS', 143),
    ('SCSTXX', 'South Carolina State', 'Bulldogs', 'SCST', 'Orangeburg, SC', (134, 38, 51), (0, 26, 114), 'North Carolina A&T', 'TEXAAM', 50),
    ('SUUXXX', 'Southern Utah', 'Thunderbirds', 'SUU', 'Cedar City, UT', K, (196, 20, 37), 'Utah Tech', 'TXTECH', 99),
    ('USTXXX', 'St. Thomas', 'Tommies', 'UST', 'St. Paul, MN', (80, 12, 118), SILVER, 'Drake', 'KANSST', 101),
    ('STETXX', 'Stetson', 'Hatters', 'STET', 'DeLand, FL', (0, 82, 62), W, 'Davidson', 'BAYLOR', 29),
    ('STONXX', 'Stonehill', 'Skyhawks', 'STO', 'Easton, MA', (70, 40, 130), W, 'Merrimack', 'KANSST', 21),
    ('TARLXX', 'Tarleton State', 'Texans', 'TARL', 'Stephenville, TX', (79, 38, 131), W, 'Abilene Christian', 'KANSST', 79),
    ('TNSTXX', 'Tennessee State', 'Tigers', 'TNST', 'Nashville, TN', (0, 83, 159), W, 'Jackson State', 'KENTUC', 48),
    ('TXSOXX', 'Texas Southern', 'Tigers', 'TXSO', 'Houston, TX', (124, 24, 62), (157, 166, 171), 'Prairie View A&M', 'TEXAAM', 45),
    ('RGVXXX', 'UT Rio Grande Valley', 'Vaqueros', 'RGV', 'Edinburg, TX', (240, 80, 35), (12, 35, 64), 'Houston Christian', 'OKLAST', 96),
    ('UTUXXX', 'Utah Tech', 'Trailblazers', 'UTU', 'St. George, UT', (191, 0, 0), (0, 37, 75), 'Southern Utah', 'UTAHXX', 181),
    ('VALPOX', 'Valparaiso', 'Beacons', 'VALP', 'Valparaiso, IN', (80, 48, 28), (246, 184, 21), 'Butler', 'MISSOU', 114),
    ('WAGXXX', 'Wagner', 'Seahawks', 'WAG', 'Staten Island, NY', (0, 72, 58), SILVER, 'Long Island', 'BAYLOR', 22),
    ('UWFXXX', 'West Florida', 'Argonauts', 'UWF', 'Pensacola, FL', (0, 125, 195), (7, 176, 133), 'West Georgia', 'DUKEXX', 78),
    ('UWGXXX', 'West Georgia', 'Wolves', 'UWG', 'Carrollton, GA', (0, 51, 161), (219, 25, 33), 'North Alabama', 'KENTUC', 59),
    ('WCUXXX', 'Western Carolina', 'Catamounts', 'WCU', 'Cullowhee, NC', (89, 44, 136), (193, 168, 117), 'Furman', 'KANSST', 86),
    ('YALEXX', 'Yale', 'Bulldogs', 'YALE', 'New Haven, CT', (0, 53, 107), W, 'Harvard', 'KENTUC', 92),
]
# painted like fcs_schools.TABLE: jersey, trim, helmet, home pants (None: white), words on the helmet's bumper
PAINTED = {'CHSOXX': ((0, 38, 100), (168, 153, 110), (0, 38, 100), None, 'CSU', 'BUCS'),
           'WCUXXX': ((89, 44, 136), (193, 168, 117), (89, 44, 136), None, 'WCU', 'CATS')}
IDS = range(FIRST_ID, FIRST_ID + len(TABLE))
LONG = {'Miss. Valley State': 'Miss. Valley St.', 'UT Rio Grande Valley': 'UTRGV', 'Arkansas-Pine Bluff': 'Ark.-Pine Bluff',
        'North Carolina A&T': 'N. Carolina A&T', 'N. Carolina Central': 'N.C. Central', 'South Carolina State': 'S. Carolina State',
        'Central Connecticut': 'Central Conn.', 'Charleston Southern': 'Charleston So.', 'Northwestern State': 'Northwestern St.'}       # at most 17 letters
_ID = {**dict(zip((x[1] for x in EARLIER), EARLIER_IDS)), **OTHERS, **dict(zip((x[1] for x in TABLE), IDS)), 'SE Missouri State': 173}
assert len({x[0] for x in TABLE} | {x[0] for x in EARLIER}) == len(TABLE) + len(EARLIER) and all(len(x[0]) == 6 for x in TABLE)
# as in add_fcs.SCHOOLS
SCHOOLS = [(tid, x[0], x[1], *x[1:5], FIRST_LOGO + n, *x[5:7], _ID[x[7]], None, GENERIC[n % 4], x[8]) for n, (tid, x) in enumerate(zip(IDS, TABLE))]
SETS = ('Home', 'Away')


class Real(School):
    """Uniforms only, ready made in fcs_real_src. uniforms.json: code -> helmet, jersey, pants (home, away), places (jersey: uvSet, decalUV)."""
    def __init__(self, tid, code):
        self.TEAM, self.CODE, self.sets = tid, code, SETS

    def pieces(self):
        with open(os.path.join(SRC, 'uniforms.json')) as f:
            u = json.load(f)[self.CODE]
        self.painted = u.get('painted') or self.CODE in PAINTED
        self.places = {k: tuple(v) for k, v in u['places'].items()} or {x: PLACE for x in u['jersey']}
        self.looks = []
        for kind in ('helmet', 'jersey', 'pants'):
            home, away = u[kind]
            shade = ('dark', 'light') if kind == 'jersey' else ('', '')
            if home == away:
                self.looks.append((kind, 'Home', shade[0], home, (0, 1)))
            else:
                self.looks += [(kind, 'Home', shade[0], home, (0,)), (kind, 'Away', shade[1], away, (1,))]
        self.looks.append(('gloves', 'White', '', 'AIRFOR_GLOVES_2013_BLUE', (0, 1)))
        return sorted({x for kind in ('helmet', 'jersey', 'pants') for x in u[kind]})

    def build(self, ig, key, rebuild, recode, like):
        for name in self.pieces():
            assert key(name + '_BIG') not in ig.by, name
            with open(os.path.join(SRC, name + '_BIG.ast'), 'rb') as f:
                pkg = f.read()
            ig.put(key(name + '_BIG'), lower_numbers(pkg, rebuild) if self.painted and '_JERSEY_' in name else pkg, key('WKENTU_PANTSX_2011_WHITE_BIG'))
        ig.put(key(self.CODE + '_MIXANDMATCH'), self.uniform_list(), like)


PACKS = {tid: Real(tid, x[0]) for tid, x in zip(IDS, TABLE)}


def logos():
    """Place in the mod's logo library -> DDS."""
    out = {}
    for n in range(len(TABLE)):
        with open(os.path.join(SRC, f'logo_{FIRST_LOGO + n}.dds'), 'rb') as f:
            out[FIRST_LOGO + n] = f.read()
    return out
