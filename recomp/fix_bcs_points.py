#!/usr/bin/env python3
# Post-processes XenonRecomp output: with more than 127 FBS teams the BCS ranking put the last teams of the polls first. It turns a
# place in a poll into points with 127 - place; from place 128 on that went below zero and counted as a huge number. Now it is 0.
# Usage: python fix_bcs_points.py <ppc folder>   (safe to run again)
import glob, os, re, sys
d = sys.argv[1] if len(sys.argv) > 1 else 'ppc'
HEAD = 'PPC_FUNC_IMPL(__imp__sub_829FA000)'
for f in glob.glob(os.path.join(d, 'ppc_recomp.*.cpp')):
    with open(f, encoding='latin1', newline='') as h:
        t = h.read()
    if HEAD not in t:
        continue
    a = t.index(HEAD)
    b = t.find('PPC_FUNC_IMPL(', a + 20)
    b = len(t) if b < 0 else b
    p, n = re.subn(r'(ctx\.r\d+\.s64 = )127 - (ctx\.r\d+)\.s64;', r'\1\2.u32 > 127 ? 0 : 127 - \2.s64;', t[a:b])
    done = p.count('> 127 ? 0 : 127 - ')
    assert done == 12, done
    if n:
        with open(f, 'w', encoding='latin1', newline='') as h:
            h.write(t[:a] + p + t[b:])
    print(f'BCS points: {n} places changed, {done - n} already done')
    break
else:
    raise SystemExit('BCS points: function not found')
