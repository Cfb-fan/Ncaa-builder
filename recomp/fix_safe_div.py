#!/usr/bin/env python3
# Post-processes XenonRecomp output: integer divides become PPC_SAFE_DIV (defined in ppc_context.h), because the
# Xenon returns an undefined value when dividing by zero while x86 traps and crashed the game when loading a match.
# Usage: python3 fix_safe_div.py <ppc folder>   (safe to run again)
import re, glob, os, sys
d = sys.argv[1] if len(sys.argv) > 1 else 'ppc'
pat = re.compile(r'^(\t// div[wd]u?\.? [^\n]*\n\t[^\n=]+= )([^;\n]+?) / ([^;\n]+?);', re.M)
n = 0
for f in glob.glob(os.path.join(d, 'ppc_recomp.*.cpp')):
    t = open(f).read()
    t2, k = pat.subn(lambda m: f'{m.group(1)}PPC_SAFE_DIV({m.group(2)}, {m.group(3)});', t)
    if k: open(f, 'w').write(t2); n += k
print(f'{n} divisions made safe')
