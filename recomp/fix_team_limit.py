#!/usr/bin/env python3
# Post-processes XenonRecomp output: Dynasty is no longer built for exactly 126 FBS teams. The game keeps one entry per team
# in fixed arrays (inside objects, on the stack and in temporary blocks) and loops over 126 slots. This script
#  - moves those arrays to new room for ROOM teams: behind the old end of the object, or behind the old end of the stack frame
#    (so nothing else in the object or frame changes its place);
#  - makes every loop, clamp and block size use g_maxTeams. runtime_latest/hooks.cpp sets it to the number of FBS teams each
#    time the game fills its team lists (sub_8291D918), never below 126, so the disc game and old saves work as before.
# Usage: python fix_team_limit.py <ppc folder>   (safe to run again: functions that carry the marker are left alone)
import glob, os, re, sys
d = sys.argv[1] if len(sys.argv) > 1 else 'ppc'
ROOM = 144      # kMaxTeams in runtime_latest/hooks.cpp must be the same
CAP = 'g_maxTeams'
MARK = '\t// team limit raised by fix_team_limit.py'
EDITS = {}      # function -> [(asm line, old text, new text, how many times)]

def ed(fn, asm, old, new, n=1):
    EDITS.setdefault(fn, []).append((asm, str(old), str(new), n))

def cap(fn, *lines, mul=1, add=0):
    """lines whose last number stands for the team count (times mul, plus add)"""
    e = CAP if mul == 1 and not add else f'({CAP} * {mul} + {add})' if add else f'({CAP} * {mul})'
    for l in lines:
        l, n = l if isinstance(l, tuple) else (l, 1)
        ed(fn, l, re.search(r'(-?\d+)$', l).group(1), e, n)

def off(fn, line, new, n=1):
    """a load, store or addi whose offset changes to new (a number)"""
    ed(fn, line, re.search(r',(?:r\d+,)?(\d+)(?:\(r\d+\))?$|[ ,](\d+)\(r\d+\)$', line).group(1), new, n)

FRAMES = {}     # function -> (old frame size, room to add, {old offset from r1: new offset past the old frame})
def frame(fn, size, room, moves):
    FRAMES[fn] = (size, (room + 192 + 15) & ~15, moves)

# --- plain loops and clamps -------------------------------------------------------------------------------------------
for fn, l in {
    '82924420': 'cmplwi cr6,r30,126', '8295AE40': 'cmplwi cr6,r31,126', '829629D8': 'cmplwi cr6,r31,126',
    '8297B800': 'cmpwi cr6,r29,126', '8297EAC0': 'cmplwi cr6,r21,126', '82984D50': 'cmpwi cr6,r27,126',
    '829A1AD0': 'cmplwi cr6,r30,126', '829C69D0': 'cmpwi cr6,r20,126', '829CFA78': 'cmplwi cr6,r27,126',
    '829CFC18': 'cmplwi cr6,r26,126', '829D4308': 'cmplwi cr6,r11,126', '829D4608': 'cmplwi cr6,r11,126',
    '829ED1E8': 'cmplwi cr6,r22,126', '829FE5B8': 'cmplwi cr6,r11,126', '829F6088': 'cmplwi cr6,r30,126',
    '82693BB0': 'cmpwi cr6,r29,126', '8278C4C0': 'cmplwi cr6,r26,126', '828A67D0': 'cmplwi cr6,r31,126',
    '828DC0C0': 'cmplwi cr6,r30,126', '82653280': 'cmplwi cr6,r27,126', '8298C7E8': 'cmplwi cr6,r4,126',
    '82595F90': 'li r3,126', '82926520': 'cmplwi cr6,r11,126', '829B5170': 'li r10,126', '829B5800': 'li r11,126',
    '829FE6B8': 'cmplwi cr6,r11,126', '8292A9F0': 'cmplwi cr6,r29,126', '8292B350': 'cmplwi cr6,r30,126',
    '8292B3C0': 'cmplwi cr6,r11,126', '82996318': 'cmplwi cr6,r31,126', '8292B410': 'cmplwi cr6,r11,126'}.items():
    cap(fn, l)
# screens that make a table of their own with one row per team (828AA670: the job chooser of a new Dynasty)
for fn in ('828AA670', '828B1970', '828B1CB8', '828E2A48'):
    cap(fn, 'li r6,126')
cap('828AC3E8', 'li r6,378', mul=3)
cap('82774F80', ('cmpwi cr6,r30,126', 3)); cap('82776E2C', ('cmpwi cr6,r30,126', 3))
cap('8263C1C0', 'li r28,126', 'cmplwi cr6,r8,126', 'cmplwi cr6,r31,126')
cap('829558D0', 'cmpwi cr6,r11,126', 'li r11,126'); ed('829558D0', 'subfic r6,r10,126', 126, CAP, 2)
ed('82952000', 'subfic r10,r11,126', 126, CAP, 2)
cap('829DCD48', ('cmpwi cr6,r10,125', 2), ('li r10,125', 2), add=-1)
cap('829ED8E8', 'cmplwi cr6,r11,126', 'li r11,126'); cap('829FB5F8', 'cmplwi cr6,r11,126', 'li r11,126')
cap('829B2250', ('li r4,126', 2)); cap('82A09BA8', ('li r4,126', 2))
# polls: four lists with room for 126 pairs inside, points by rank
cap('82A040E0', 'cmpwi cr6,r31,126'); cap('82A040E0', 'cmpwi cr6,r28,1008', mul=8)
cap('82A04298', 'cmpwi cr6,r30,126'); ed('82A04298', 'subfic r10,r11,126', 126, CAP, 2)
cap('82A06AA8', 'cmpwi cr6,r30,1008', mul=8)
ed('829CBB68', 'li r4,1028', 1028, 20 + ROOM * 8, 4); ed('829CBB68', 'addi r10,r11,1008', 1008, ROOM * 8, 4)
# 44 bytes per team in a block of its own
# (16 more: schools that share a stadium come twice until runtime_latest/more_teams.cpp has gone over the list)
ed('82963280', 'li r4,5552', 5552, 8 + (ROOM + 16) * 44)

# --- recruiting object (51228 bytes): 8 bytes per team at 2824, 376 bytes per team at 3840 ---------------------------------
VEC, REC = 51232, 51232 + ROOM * 8
MV = REC - 3840
ed('82582760', 'ori r3,r3,51228', 51228, REC + ROOM * 376)
off('829C1900', 'addi r8,r3,2824', VEC); ed('829C1900', 'li r9,126', 126, ROOM)
ed('829C1900', 'sth r11,1008(r8)', '+ 1008', f'+ {1008 + 2824} - {VEC}'); ed('829C1900', 'stb r11,1010(r8)', '+ 1010', f'+ {1010 + 2824} - {VEC}')
ed('829C1900', 'ori r5,r5,47376', 47376, ROOM * 376); off('829C1900', 'addi r3,r31,3840', REC)
off('829E2530', 'addi r5,r27,2824', VEC); off('8296ADB8', 'lhz r9,2826(r8)', VEC + 2)
off('829F6150', 'addi r29,r31,2824', VEC); cap('829F6150', 'li r5,1008', mul=8); cap('829F6150', 'li r5,126')
ed('82996318', 'ori r5,r5,47376', 47376, ROOM * 376)
for fn, l in (('8292A9F0', 'addi r31,r3,3846'), ('8292B350', 'lbz r9,3845(r11)'), ('8292B3C0', 'lbz r3,3845(r11)'),
              ('82968DB8', 'addi r11,r11,3840'), ('82996318', 'addi r30,r3,3840'), ('829E9E10', 'addi r19,r11,3840'),
              ('829EA958', 'addi r14,r11,3840'), ('829EB7E8', 'addi r4,r11,3840'), ('829EB7E8', 'lbz r9,3867(r11)'),
              ('829EB7E8', 'lbz r11,3848(r11)'), ('829FE5B8', 'lbz r11,3845(r31)'), ('829FE5B8', 'lbz r11,3847(r31)'),
              ('829FE5B8', 'stb r24,3847(r31)'), ('829FE6B8', 'addi r10,r11,3845'), ('829FE6B8', 'lbz r10,3845(r11)'),
              ('829FE6B8', 'stb r10,3845(r11)'), ('82A02378', 'lbz r11,3847(r11)'), ('82A02378', 'addi r11,r11,3840')):
    off(fn, l, int(re.search(r'(38\d\d)', l).group(1)) + MV)

# --- ratings object (12728 bytes): 24 bytes per team at 12, 76 bytes per team at 3036 --------------------------------------
RA, RB = 12728, 12728 + ROOM * 24
ed('82582760', 'li r3,12728', 12728, RB + ROOM * 76)
off('8296C170', 'addi r3,r31,12', RA); ed('8296C170', 'li r5,756', 756, ROOM * 6)
off('829E3A00', 'addi r3,r3,12', RA); ed('829E3A00', 'li r5,756', 756, ROOM * 6)
for fn, b, regs in (('829974A0', 24, ('r10', 'r10', 'r9')), ('82997580', 12, ('r10', 'r10', 'r9'))):
    cap(fn, ('cmpwi cr6,r30,126', 2))
    for i, (ld, st) in enumerate(zip(regs, ('r10', 'r8', 'r7'))):
        off(fn, f'lwz {ld},{b + 4 * i}(r11)', b + 4 * i + RA - 12); off(fn, f'stw {st},{b + 4 * i}(r11)', b + 4 * i + RA - 12)
for fn, l in (('8292B7C0', 'addi r30,r11,3036'), ('8292B9A8', 'addi r4,r11,3036'), ('8292C2E8', 'sth r11,3036(r3)'),
              ('829B13D8', 'sth r6,3036(r3)'), ('829B1BD0', 'addi r25,r3,3036'), ('829B1BD0', 'sth r26,3036(r10)'),
              ('829B1BD0', 'addi r5,r10,3036'), ('829BEEA0', 'sth r9,3036(r3)'), ('829CA4E0', 'addi r5,r11,3036'),
              ('829CA658', 'addi r5,r11,3036'), ('829F6BD0', 'addi r6,r31,3036')):
    off(fn, l, RB)

# --- calendar object (212292 bytes): one pointer per team at 4 -------------------------------------------------------------
# and the recruiting boards: one 20-byte entry per recruit, 126 * 35 of them. Room for the others (and their 12-byte list nodes) goes
# behind the pointers; runtime_latest/more_teams.cpp puts them into the object's list of free entries.
CAL = 212296
ed('829E1B50', 'ori r3,r3,15684', 15684, CAL + ROOM * 4 + (ROOM - 126) * 35 * 32 - 3 * 65536)
off('829D2728', 'addi r3,r25,4', CAL); ed('829D2728', 'li r5,504', 504, ROOM * 4)
off('829D2C90', 'addi r27,r3,4', CAL); ed('829D2C90', 'li r11,126', 126, ROOM)
for fn, ls in {'82926400': ('lwzx r11,r10,r31',), '82926468': ('lwzx r11,r10,r28',), '82926520': ('lwzx r11,r10,r31',),
               '829265B8': ('lwzx r11,r10,r30',), '829D2E40': ('lwzx r11,r9,r30', 'stwx r10,r9,r30'),
               '829C9FF8': ('lwzx r9,r10,r30', 'stwx r11,r10,r30'), '829D2728': ('lwzx r9,r10,r25', 'stwx r11,r10,r25')}.items():
    for l in ls:
        a, b = l.split(',')[1:]
        ed(fn, l, f'ctx.{a}.u32 + ctx.{b}.u32', f'ctx.{a}.u32 + ctx.{b}.u32 + {CAL - 4}')

# --- temporary blocks of 8 bytes per team ----------------------------------------------------------------------------------
for fn, end in (('829E2530', 'r29'), ('829E3618', 'r31'), ('829F6BD0', 'r29'), ('829F7060', 'r30')):
    cap(fn, 'li r3,1008', f'addi {end},r3,1008', mul=8); cap(fn, 'li r5,1000', mul=8, add=-8)
cap('829E2530', 'li r11,126', ('li r6,126', 2)); cap('829E3618', 'li r6,126'); cap('829F7060', 'li r4,126', ('li r6,126', 2))

# --- arrays on the stack -----------------------------------------------------------------------------------------------------
POOL = (24 + ROOM * 28 + 27 + 15) & ~15       # three lists with one 28-byte node per team each
frame('829E3A00', 11664, 3 * POOL + ROOM * 4,
      {7952: 0, 7960: 8, 4368: POOL, 4376: POOL + 8, 784: 2 * POOL, 792: 2 * POOL + 8, 272: 3 * POOL, 276: 3 * POOL + 4})
cap('829E3A00', 'li r5,500', mul=4, add=-4); cap('829E3A00', 'cmpwi cr6,r31,126')
ed('829B78B0', 'li r5,3528', 3528, ROOM * 28, 2); ed('829B78B0', 'li r5,3555', 3555, ROOM * 28 + 27)
frame('829C3390', 2880, 160 + ROOM * 20, {160: 0, **{o: o - 288 + 160 for o in (288, 292, 296, 300, 304)}})
cap('829C3390', 'li r30,126', 'li r5,126', ('cmplwi cr6,r31,126', 2)); cap('829C3390', 'li r5,630', mul=5)
frame('829DE938', 2704, ROOM * 20, {128: 0, 2648: ROOM * 20}); cap('829DE938', 'cmplwi cr6,r10,126', 'li r30,126')
frame('829E38A8', 2688, ROOM * 20, {128: 0, 2648: ROOM * 20})
frame('829E3710', 2720, ROOM * 20, {144: 0, 2664: ROOM * 20})
frame('829E41F8', 2768, ROOM * 20, {192: 0, 2712: ROOM * 20})
frame('829CA1E0', 2208, ROOM * 16, {112: 0, 2128: ROOM * 16})
frame('82A05C88', 1408, 8 + ROOM * 4, {734: 6, 736: 8, 738: 10}); cap('82A05C88', 'li r10,126')
frame('82A03D68', 18672, ROOM * 144, {464: 0}); cap('82A03D68', ('cmplwi cr6,r31,126', 2))
frame('8296B008', 1168, ROOM * 7, {o: o - 208 for o in (208, 212, 214, 215)})
cap('8296B008', 'cmplwi cr6,r29,126'); cap('8296B008', 'li r5,875', mul=7, add=-7)
frame('828C5C70', 2224, 16 + ROOM * 16, {112: 0, 116: 4})
ed('82A007D0', 'addi r10,r11,2016', 2016, ROOM * 16); cap('82A007D0', ('cmplwi cr6,r11,126', 4))
frame('825CC278', 272, ROOM * 4, {128: 0}); cap('825CC278', 'cmplwi cr6,r31,126')
frame('828BB118', 1168, 8 + ROOM * 8, {124: 4, 128: 8}); cap('828BB118', 'li r10,126')
frame('829E79D8', 19792, ROOM * 156, {96: 0, 19752: ROOM * 156})
frame('829BF848', 3200, ROOM * 24, {128: 0, 132: 4})                       # three coaches per team
cap('829BF848', 'li r5,3024', mul=24); cap('829BF848', 'cmplwi cr6,r31,378', mul=3)
frame('82A08DD0', 7776, 8 + ROOM * 60, {108: 4, 112: 8, 124: 20}); cap('82A08DD0', 'li r10,378', 'li r5,378', mul=3)

# --- lists of all coaches: room for 409 (12 bytes each while they are sorted, 4 bytes each for the result) -------------------
COACHES = 480   # more than three per team of ROOM: 138 teams have 436
frame('829DF928', 5392, COACHES * 12, {336: 0, 340: 4, 344: 8}); ed('829DF928', 'cmplwi cr6,r11,409', 409, COACHES); ed('829DF928', 'li r11,409', 409, COACHES)
frame('829F24D8', 1920, COACHES * 4, {160: 0}); ed('829F24D8', 'li r9,409', 409, COACHES)

# --- the team list of Play Now: ids of the FBS teams and of the FCS schools after them, room for 143 on the stack -----------------
frame('828DD898', 784, 300 * 4, {144: 0}); ed('828DD898', 'li r5,143', 143, 300)

def patch(fn, p):
    done = {}
    for asm, old, new, n in EDITS.get(fn, []):
        pat = re.compile(r'(\t// ' + re.escape(asm) + r'\r?\n)((?:(?!\t// |loc_|\}).*\n)+)')
        hits = 0
        def sub(m):
            nonlocal hits
            body, k = re.subn(r'(?<![\w.])' + re.escape(old) + r'(?!\w)' if old[0].isdigit() else re.escape(old) + r'(?!\w)', new, m.group(2))
            hits += k
            return m.group(1) + body
        p = pat.sub(sub, p)
        assert hits == n, f'{fn}: "{asm}": {hits} places instead of {n}'
        done[asm] = 1
    if fn in FRAMES:
        size, room, moves = FRAMES[fn]
        big = size + room
        def line(m):
            asm, body = m.group(2), m.group(3)
            if asm == f'stwu r1,-{size}(r1)': o, w = f'-{size}', f'-{big}'
            elif asm == f'addi r1,r1,{size}': o, w = f'{size}', f'{big}'
            else:
                x = re.search(r'^addi r\d+,r1,(\d+)$|,(\d+)\(r1\)$', asm)
                if not x or int(x.group(1) or x.group(2)) not in moves: return m.group(0)
                o = x.group(1) or x.group(2); w = str(size + moves[int(o)])
                line.seen.add(int(o))
            body, k = re.subn(r'(?<![\w.])' + re.escape(o) + r'(?!\w)', w, body)
            assert k == 1, f'{fn}: {asm}: {k}'
            line.n += 1
            return m.group(1) + body
        line.seen, line.n = set(), 0
        p = re.sub(r'(\t// (.*?)\r?\n)((?:(?!\t// |loc_|\}).*\n)+)', line, p)
        assert line.seen == set(moves) and f'-{big} + ctx.r1' in p and f'+ {big};' in p, (fn, line.seen, moves)
    return p

DECL = '#include "ppc_recomp_shared.h"\nextern "C" int g_maxTeams;\n'
todo, old, files = set(EDITS) | set(FRAMES), 0, 0
for f in glob.glob(os.path.join(d, 'ppc_recomp.*.cpp')):
    with open(f, encoding='latin1', newline='') as h:
        t = h.read()
    if not any(f'__imp__sub_{fn})' in t for fn in todo):
        continue
    nl = '\r\n' if '\r\n' in t else '\n'
    parts = re.split(r'(?=PPC_FUNC_IMPL\(__imp__sub_)', t)
    n = 0
    for i, p in enumerate(parts):
        m = re.match(r'PPC_FUNC_IMPL\(__imp__sub_([0-9A-F]+)\) \{\r?\n', p)
        if not m or m.group(1) not in todo:
            continue
        todo.discard(m.group(1))
        if MARK in p:
            old += 1
            continue
        end = re.search(r'\n\}\r?\n', p).end()      # only the function itself, not what follows it
        parts[i] = p[:m.end()] + MARK + nl + patch(m.group(1), p[m.end():end]) + p[end:]
        n += 1
    if n:
        t = ''.join(parts)
        if 'int g_maxTeams;' not in t:
            t = t.replace('#include "ppc_recomp_shared.h"' + nl, DECL.replace('\n', nl), 1)
            assert 'int g_maxTeams;' in t, f
        with open(f, 'w', encoding='latin1', newline='') as h:
            h.write(t)
        files += 1
assert not todo, f'not found: {sorted(todo)}'
print(f'team limit: {len(set(EDITS) | set(FRAMES)) - old} functions changed in {files} files, {old} already done')
