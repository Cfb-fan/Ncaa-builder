#!/usr/bin/env python3
# Post-processes XenonRecomp output: when a function's last instruction can fall through into the next
# function (no unconditional branch/return at the end), the recompiler just ends the C function there.
# On the console execution would continue into the next function, so add that call. This broke the game's
# memset (only one of 2-3 trailing bytes was written), which made the team database load only 8 of 10 tables.
# Usage: python3 fix_fallthrough.py <ppc folder>   (safe to run again: already-fixed functions are skipped)
import re, glob, sys, os
d = sys.argv[1] if len(sys.argv) > 1 else 'ppc'
funcs = {}
texts = {}
for f in sorted(glob.glob(os.path.join(d, 'ppc_recomp.*.cpp'))):
    t = open(f).read(); texts[f] = t
    for m in re.finditer(r'PPC_FUNC_IMPL\(__imp__sub_([0-9A-F]+)\) \{(.*?)\n\}', t, re.S):
        funcs[int(m.group(1), 16)] = (f, re.findall(r'\t// (.+)', m.group(2)), 'fallthrough into the next function' in m.group(2))
addrs = sorted(funcs); nxt = {a: addrs[i + 1] for i, a in enumerate(addrs[:-1])}
count = 0
for a, (f, ins, done) in funcs.items():
    if done or not ins: continue
    last = ins[-1].strip(); op = last.split()[0]
    if 'ERROR' in last or op in ('b', 'blr', 'bctr', '.long', 'trap') or op.startswith('tw'): continue
    if nxt.get(a) != a + 4 * len(ins): continue
    t = texts[f]; i = t.index(f'PPC_FUNC_IMPL(__imp__sub_{a:08X}) {{'); j = t.index('\n}', i)
    texts[f] = t[:j] + f'\n\t// fallthrough into the next function (host fix: the recompiler drops it)\n\tsub_{nxt[a]:08X}(ctx, base);\n\treturn;' + t[j:]
    count += 1
for f, t in texts.items(): open(f, 'w').write(t)
print(f'{count} functions fixed')
