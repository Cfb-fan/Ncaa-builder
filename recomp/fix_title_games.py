#!/usr/bin/env python3
# Post-processes XenonRecomp output: the smallest conference with a title game. The game asks in eleven places whether a conference has at
# least 12 teams; they now compare with g_titleTeams, which runtime_latest/conferences.cpp sets (12 unless a mod says otherwise).
# Usage: python fix_title_games.py <ppc folder>   (safe to run again)
import glob, os, re, sys
d = sys.argv[1] if len(sys.argv) > 1 else 'ppc'
PLACES = {'82917EA0': 1, '82935B18': 1, '82959B98': 1, '82959CD8': 1, '82960088': 1, '82960410': 1, '8298AE90': 1, '829D7C70': 1, '829DDB50': 1, '829ED3B8': 1, '829F51F8': 2}
DECL = '#include "ppc_recomp_shared.h"\nextern "C" int g_titleTeams; // recomp/fix_title_games.py\n'
todo, files, old = dict(PLACES), 0, 0
for f in glob.glob(os.path.join(d, 'ppc_recomp.*.cpp')):
    with open(f, encoding='latin1', newline='') as h:
        t = h.read()
    here = [fn for fn in todo if f'PPC_FUNC_IMPL(__imp__sub_{fn})' in t]
    if not here:
        continue
    nl = '\r\n' if '\r\n' in t else '\n'
    was = t
    for fn in here:
        a = t.index(f'PPC_FUNC_IMPL(__imp__sub_{fn})')
        b = t.find('PPC_FUNC_IMPL(', a + 20)
        b = len(t) if b < 0 else b
        body = t[a:b]
        if 'g_titleTeams' in body:
            old += 1
        else:
            body, n = re.subn(r'(// cmpwi cr6,(r\d+),12\r?\n\t[^\n]*compare<int32_t>\(ctx\.\2\.s32, )12(, ctx\.xer\))', r'\1g_titleTeams\3', body)
            assert n == todo[fn], (fn, n)
            t = t[:a] + body + t[b:]
        del todo[fn]
    if t != was:
        if 'int g_titleTeams;' not in t:
            t = t.replace('#include "ppc_recomp_shared.h"' + nl, DECL.replace('\n', nl), 1)
            assert 'int g_titleTeams;' in t, f
        with open(f, 'w', encoding='latin1', newline='') as h:
            h.write(t)
        files += 1
assert not todo, f'not found: {sorted(todo)}'
print(f'title games: {len(PLACES) - old} functions changed in {files} files, {old} already done')
