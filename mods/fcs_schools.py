"""47 more FCS schools for mods/add_fcs.py (ids 185-239), with uniforms in their colours.

Names, colours and logo numbers are those of the NCAA 14 Dynasty Tool's team list (fcs.json). The mod has their logos (Butler, Georgetown
and Chattanooga: the tool's, in the places of the logos of FCS East, West and Southeast, which no team uses any more) but no uniforms:
mods/fcs_schools_art.py paints a home and an away set for each and writes the packages into mods/fcs_src (not in git). Our own design,
not the schools' real uniforms. Players are the game's made-up FCS players; home games are where those of the generic teams are.
"""
import os

from build_mod import ART
from jacksonville import PLACE
from school_pack import School, lower_numbers

SRC = os.path.join(ART, 'fcs_src')
IDS = [*range(185, 211), *range(212, 218), *range(219, 229), 231, *range(236, 240)]
W, K, SILVER = (240, 240, 240), (26, 26, 26), (178, 181, 186)

# code, name, nickname, short name, campus, logo, first and second colour in the menus, rival, school whose cheerleaders wear similar
# colours; then the uniform: jersey, trim, helmet, home pants (None: white), words on the helmet's bumper
TABLE = [
    ('ACUXXX', 'Abilene Christian', 'Wildcats', 'ACU', 'Abilene, TX', 125, (79, 33, 112), W, 'Incarnate Word', 'KANSST', (79, 33, 112), SILVER, W, None, 'ACU', 'WILDCATS'),
    ('ALBYXX', 'UAlbany', 'Great Danes', 'ALB', 'Albany, NY', 126, (70, 22, 107), (238, 178, 17), 'Stony Brook', 'LSUXXX', (70, 22, 107), (238, 178, 17), (238, 178, 17), None, 'UALBANY', 'DANES'),
    ('PEAYXX', 'Austin Peay', 'Governors', 'PEAY', 'Clarksville, TN', 127, (190, 8, 35), W, 'UT Martin', 'LOUISV', (190, 8, 35), K, W, None, 'APSU', 'GOVERNORS'),
    ('COOKXX', 'Bethune-Cookman', 'Wildcats', 'BCU', 'Daytona Beach, FL', 128, (122, 10, 52), (253, 185, 19), 'Florida A&M', 'TEXAAM', (122, 10, 52), (253, 185, 19), (122, 10, 52), (240, 176, 26), 'BCU', 'WILDCATS'),
    ('POLYXX', 'Cal Poly', 'Mustangs', 'POLY', 'San Luis Obispo, CA', 129, (0, 66, 52), (225, 200, 130), 'UC Davis', 'BAYLOR', (0, 66, 52), (225, 200, 130), (0, 66, 52), (214, 192, 132), 'CAL POLY', 'MUSTANGS'),
    ('CHATXX', 'Chattanooga', 'Mocs', 'UTC', 'Chattanooga, TN', 124, (0, 38, 77), (224, 170, 15), 'East Tennessee State', 'NOTDAM', (0, 38, 77), (224, 170, 15), (0, 38, 77), None, 'UTC', 'MOCS'),
    ('COLGXX', 'Colgate', 'Raiders', 'COLG', 'Hamilton, NY', 131, (130, 16, 25), W, 'Holy Cross', 'TEXAAM', (130, 16, 25), K, W, None, 'COLGATE', 'RAIDERS'),
    ('DAVXXX', 'Davidson', 'Wildcats', 'DAV', 'Davidson, NC', 132, (172, 26, 47), W, 'Wofford', 'LOUISV', (172, 26, 47), K, K, None, 'DAVIDSON', 'WILDCATS'),
    ('ETSUXX', 'East Tennessee State', 'Buccaneers', 'ETSU', 'Johnson City, TN', 142, (10, 32, 62), (252, 184, 0), 'Chattanooga', 'NOTDAM', (10, 32, 62), (252, 184, 0), W, (246, 184, 20), 'ETSU', 'BUCS'),
    ('EWUXXX', 'Eastern Washington', 'Eagles', 'EWU', 'Cheney, WA', 143, (167, 25, 51), W, 'Montana', 'LOUISV', (167, 25, 51), K, W, None, 'EWU', 'EAGLES'),
    ('FAMUXX', 'Florida A&M', 'Rattlers', 'FAMU', 'Tallahassee, FL', 145, (15, 104, 64), (238, 100, 30), 'Bethune-Cookman', 'NTEXAS', (15, 104, 64), (238, 100, 30), W, (238, 104, 32), 'FAMU', 'RATTLERS'),
    ('FORDXX', 'Fordham', 'Rams', 'FORD', 'Bronx, NY', 146, (122, 10, 46), W, 'Holy Cross', 'TEXAAM', (122, 10, 46), SILVER, (122, 10, 46), None, 'FORDHAM', 'RAMS'),
    ('GRAMXX', 'Grambling', 'Tigers', 'GRAM', 'Grambling, LA', 147, (234, 169, 33), K, 'Southern', 'MISSOU', K, (234, 169, 33), (234, 169, 33), (234, 169, 33), 'GRAMBLING', 'TIGERS'),
    ('HCXXXX', 'Holy Cross', 'Crusaders', 'HC', 'Worcester, MA', 148, (96, 45, 137), W, 'Fordham', 'KANSST', (82, 36, 122), SILVER, SILVER, None, 'CROSS', 'CRUSADERS'),
    ('IDAFCS', 'Idaho', 'Vandals', 'IDHO', 'Moscow, ID', 149, K, (234, 171, 0), 'Montana', 'MISSOU', K, (234, 171, 0), K, (232, 174, 20), 'IDAHO', 'VANDALS'),
    ('IDSTXX', 'Idaho State', 'Bengals', 'IDST', 'Pocatello, ID', 150, (238, 112, 28), K, 'Weber State', 'OKLAST', (238, 112, 28), K, W, K, 'ISU', 'BENGALS'),
    ('UIWXXX', 'Incarnate Word', 'Cardinals', 'UIW', 'San Antonio, TX', 152, (196, 36, 48), K, 'Abilene Christian', 'LOUISV', (196, 36, 48), K, W, None, 'UIW', 'CARDINALS'),
    ('INSTXX', 'Indiana State', 'Sycamores', 'INST', 'Terre Haute, IN', 153, (0, 48, 150), W, 'Illinois State', 'KENTUC', (0, 48, 150), SILVER, W, None, 'STATE', 'SYCAMORES'),
    ('JKSTXX', 'Jackson State', 'Tigers', 'JKST', 'Jackson, MS', 154, (20, 40, 78), W, 'Southern', 'OLEMIS', (20, 40, 78), (196, 30, 44), W, None, 'JSU', 'TIGERS'),
    ('MCNSXX', 'McNeese', 'Cowboys', 'MCN', 'Lake Charles, LA', 158, (0, 82, 155), (255, 210, 4), 'SE Louisiana', 'PITTSB', (0, 82, 155), (255, 210, 4), (255, 210, 4), (250, 206, 22), 'MCNEESE', 'COWBOYS'),
    ('MERXXX', 'Mercer', 'Bears', 'MER', 'Macon, GA', 159, (240, 100, 10), K, 'Wofford', 'OKLAST', K, (240, 100, 10), K, (240, 104, 16), 'MERCER', 'BEARS'),
    ('MONTAN', 'Montana', 'Grizzlies', 'MONT', 'Missoula, MT', 161, (112, 18, 50), SILVER, 'Montana State', 'TEXAAM', (112, 18, 50), SILVER, SILVER, SILVER, 'MONTANA', 'GRIZZLIES'),
    ('MTSTXX', 'Montana State', 'Bobcats', 'MTST', 'Bozeman, MT', 162, (0, 32, 91), (190, 156, 94), 'Montana', 'NOTDAM', (0, 32, 91), (190, 156, 94), (0, 32, 91), (196, 164, 104), 'MSU', 'BOBCATS'),
    ('UNHXXX', 'New Hampshire', 'Wildcats', 'UNH', 'Durham, NH', 163, (4, 36, 84), SILVER, 'Rhode Island', 'KENTUC', (4, 36, 84), SILVER, (4, 36, 84), None, 'UNH', 'WILDCATS'),
    ('UNCOXX', 'Northern Colorado', 'Bears', 'UNCO', 'Greeley, CO', 168, (1, 45, 91), (254, 189, 54), 'Weber State', 'NOTDAM', (1, 45, 91), (254, 189, 54), (1, 45, 91), None, 'UNC', 'BEARS'),
    ('PVAMUX', 'Prairie View A&M', 'Panthers', 'PV', 'Prairie View, TX', 170, (80, 45, 127), (255, 200, 46), 'Grambling', 'LSUXXX', (80, 45, 127), (255, 200, 46), W, (248, 196, 50), 'PVAMU', 'PANTHERS'),
    ('URIXXX', 'Rhode Island', 'Rams', 'URI', 'Kingston, RI', 199, (0, 33, 71), (104, 171, 232), 'New Hampshire', 'DUKEXX', (0, 33, 71), (104, 171, 232), W, None, 'RHODY', 'RAMS'),
    ('RICHXX', 'Richmond', 'Spiders', 'RICH', 'Richmond, VA', 172, (0, 22, 84), W, 'William & Mary', 'OLEMIS', (0, 22, 84), (160, 10, 26), W, None, 'RICHMOND', 'SPIDERS'),
    ('SHUXXX', 'Sacred Heart', 'Pioneers', 'SHU', 'Fairfield, CT', 174, (190, 14, 56), SILVER, 'Holy Cross', 'WISCON', (190, 14, 56), SILVER, W, SILVER, 'SHU', 'PIONEERS'),
    ('SANDXX', 'San Diego', 'Toreros', 'SAND', 'San Diego, CA', 176, (14, 50, 104), (132, 188, 232), 'Davidson', 'DUKEXX', (14, 50, 104), (132, 188, 232), (14, 50, 104), None, 'USD', 'TOREROS'),
    ('SELAXX', 'SE Louisiana', 'Lions', 'SELA', 'Hammond, LA', 177, (0, 84, 56), (234, 170, 0), 'McNeese', 'BAYLOR', (0, 84, 56), (234, 170, 0), (234, 170, 0), (234, 174, 20), 'SLU', 'LIONS'),
    ('SOUXXX', 'Southern', 'Jaguars', 'SOU', 'Baton Rouge, LA', 181, (70, 154, 210), (255, 206, 52), 'Grambling', 'DUKEXX', (70, 154, 210), (255, 206, 52), W, (250, 204, 60), 'SOUTHERN', 'JAGUARS'),
    ('SFAXXX', 'Stephen F. Austin', 'Lumberjacks', 'SFA', 'Nacogdoches, TX', 183, (86, 42, 134), W, 'McNeese', 'KANSST', (86, 42, 134), (196, 30, 44), (86, 42, 134), None, 'SFA', 'JACKS'),
    ('STONYX', 'Stony Brook', 'Seawolves', 'SBU', 'Stony Brook, NY', 184, (153, 0, 0), (22, 36, 62), 'UAlbany', 'WISCON', (153, 0, 0), (22, 36, 62), W, None, 'SBU', 'SEAWOLVES'),
    ('TNTCXX', 'Tennessee Tech', 'Golden Eagles', 'TNTC', 'Cookeville, TN', 185, (79, 41, 132), (255, 221, 0), 'UT Martin', 'LSUXXX', (79, 41, 132), (255, 215, 20), (255, 215, 20), (250, 212, 30), 'TECH', 'EAGLES'),
    ('CITXXX', 'The Citadel', 'Bulldogs', 'CIT', 'Charleston, SC', 186, (57, 117, 183), (24, 48, 88), 'VMI', 'DUKEXX', (57, 117, 183), (24, 48, 88), W, None, 'CITADEL', 'BULLDOGS'),
    ('TOWSXX', 'Towson', 'Tigers', 'TOW', 'Towson, MD', 187, K, (255, 187, 0), 'Villanova', 'MISSOU', K, (255, 187, 0), K, (248, 186, 20), 'TOWSON', 'TIGERS'),
    ('UCDXXX', 'UC Davis', 'Aggies', 'UCD', 'Davis, CA', 188, (0, 40, 85), (190, 160, 90), 'Sacramento State', 'NOTDAM', (0, 40, 85), (190, 160, 90), (196, 168, 100), (196, 168, 100), 'UC DAVIS', 'AGGIES'),
    ('UTMXXX', 'UT Martin', 'Skyhawks', 'UTM', 'Martin, TN', 191, (0, 42, 91), (247, 151, 40), 'Tennessee Tech', 'OLEMIS', (0, 42, 91), (244, 128, 32), W, (242, 130, 36), 'UTM', 'SKYHAWKS'),
    ('NOVAXX', 'Villanova', 'Wildcats', 'NOVA', 'Villanova, PA', 192, (0, 32, 91), (19, 181, 234), 'Towson', 'KENTUC', (0, 32, 91), (90, 180, 226), W, None, 'NOVA', 'WILDCATS'),
    ('VMIXXX', 'VMI', 'Keydets', 'VMI', 'Lexington, VA', 193, (167, 24, 34), (255, 214, 27), 'The Citadel', 'WISCON', (167, 24, 34), (255, 208, 40), W, None, 'VMI', 'KEYDETS'),
    ('WEBSTX', 'Weber State', 'Wildcats', 'WEB', 'Ogden, UT', 194, (75, 38, 130), SILVER, 'Idaho State', 'KANSST', (75, 38, 130), SILVER, (75, 38, 130), None, 'WEBER', 'WILDCATS'),
    ('WIUXXX', 'Western Illinois', 'Leathernecks', 'WIU', 'Macomb, IL', 195, (80, 7, 120), (255, 205, 0), 'Illinois State', 'LSUXXX', (80, 7, 120), (255, 205, 0), (80, 7, 120), (250, 202, 24), 'WIU', 'NECKS'),
    ('WMXXXX', 'William & Mary', 'Tribe', 'W&M', 'Williamsburg, VA', 196, (17, 87, 64), (226, 176, 50), 'Richmond', 'BAYLOR', (17, 87, 64), (226, 176, 50), (226, 180, 60), (226, 180, 60), 'W&M', 'TRIBE'),
    ('WOFFXX', 'Wofford', 'Terriers', 'WOF', 'Spartanburg, SC', 197, K, (166, 140, 92), 'Mercer', 'MISSOU', K, (166, 140, 92), (170, 146, 98), (170, 146, 98), 'WOFFORD', 'TERRIERS'),
    ('BUTLER', 'Butler', 'Bulldogs', 'BUT', 'Indianapolis, IN', 120, (19, 41, 75), W, 'Drake', 'KENTUC', (19, 41, 75), SILVER, (19, 41, 75), None, 'BUTLER', 'BULLDOGS'),
    ('GTOWNX', 'Georgetown', 'Hoyas', 'GTWN', 'Washington, DC', 121, (4, 30, 66), SILVER, 'Holy Cross', 'KENTUC', (4, 30, 66), SILVER, SILVER, SILVER, 'GTOWN', 'HOYAS'),
]
LOGOS = {120: '200--team.png', 121: '203--team.png', 124: '211--team.png'}        # place in the logo library: the Dynasty Tool's picture
OTHERS = {'Illinois State': 168, 'Drake': 172, 'Sacramento State': 184}
GENERIC = (160, 161, 163, 164)

_ID = dict(zip((x[1] for x in TABLE), IDS), **OTHERS)
assert len(IDS) == len(TABLE) == len(set(x[0] for x in TABLE)) and all(len(x[0]) == 6 for x in TABLE)
# as in add_fcs.SCHOOLS
SCHOOLS = [(tid, x[0], x[1], *x[1:8], _ID[x[8]], None, GENERIC[n % 4], x[9]) for n, (tid, x) in enumerate(zip(IDS, TABLE))]
SETS = ('Home', 'Away')


def parts(code):
    """Own package: the one it is a copy of (the helmet's is chosen by its colour)."""
    x = next(x for x in TABLE if x[0] == code)
    r, g, b = x[12]
    # (Buffalo's blue and Colorado State's green helmet shine cyan and turquoise; Western Kentucky's has a neutral shine)
    helmet = ('MISSOU_HELMET_2013_BLACK' if max(r, g, b) < 40 else 'NCSTAT_HELMET_2012_RED' if r > 100 and max(g, b) < 90 else
              'WKENTU_HELMET_2011_WHITE')
    return {code + old[6:]: old for old in ('WKENTU_JERSEY_2009_RED', 'WKENTU_JERSEY_2009_WHITE', helmet, 'WKENTU_PANTSX_2011_WHITE', 'WKENTU_PANTSX_2011_RED')}


class Fcs(School):
    """Uniforms only, ready made in fcs_src."""
    def __init__(self, tid, code):
        self.TEAM, self.CODE, self.copies = tid, code, parts(code)
        home, away, helmet, light, dark = self.copies
        self.sets = SETS
        self.looks = [('helmet', 'Helmet', '', helmet, (0, 1)), ('jersey', 'Home', 'dark', home, (0,)), ('jersey', 'Away', 'light', away, (1,)),
                      ('pants', 'Home', '', light, (0,)), ('pants', 'Away', '', dark, (1,)), ('gloves', 'White', '', 'AIRFOR_GLOVES_2013_BLUE', (0, 1))]
        self.places = {home: PLACE, away: PLACE}

    def build(self, ig, key, rebuild, recode, like):
        for new, old in self.copies.items():
            with open(os.path.join(SRC, new + '_BIG.ast'), 'rb') as f:
                pkg = f.read()
            ig.put(key(new + '_BIG'), lower_numbers(pkg, rebuild) if '_JERSEY_' in new else pkg, key(old + '_BIG'))
        ig.put(key(self.CODE + '_MIXANDMATCH'), self.uniform_list(), like)


PACKS = {tid: Fcs(tid, x[0]) for tid, x in zip(IDS, TABLE)}


def logos():
    """The logos the mod does not have: place in its library -> DDS."""
    out = {}
    for number in LOGOS:
        with open(os.path.join(SRC, f'logo_{number}.dds'), 'rb') as f:
            out[number] = f.read()
    return out
