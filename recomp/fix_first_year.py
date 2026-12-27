#!/usr/bin/env python3
# Post-processes XenonRecomp output: the game's first season is no longer fixed at 2013. The game keeps years as "seasons
# since 2013" and adds 2013 where it needs a year (2012 for the high school season of Road to Glory, 2014 for the next
# recruiting class); histories store years since 1750, so there it adds 263. All of them now use g_firstYear, which
# runtime_latest/fs.cpp sets from a mod's firstyear.txt (2013 without one).
# The one comparison with 2013 (sub_8297FBF0) stays: it is about that year's calendar (title games on December 7).
# Usage: python fix_first_year.py <ppc folder>   (safe to run again)
import glob, os, re, sys
d = sys.argv[1] if len(sys.argv) > 1 else 'ppc'
ALWAYS = [(re.compile(r'(= ctx\.r\d+\.s64 \+ )2013;'), r'\1g_firstYear;')]
ONLY = {  # function -> the same for numbers that mean something else in other places
    '82593078': [(r'(= ctx\.r\d+\.s64 \+ )2014;', r'\1(g_firstYear + 1);')],
    '82630B58': [(r'(= (?:ctx\.r\d+\.s64 \+ )?)2012;', r'\1(g_firstYear - 1);')],
    '82980410': [(r'<= 263;', '<= uint32_t(g_firstYear - 1750);'), (r'= 263 - ', '= (g_firstYear - 1750) - ')],
}
ONLY['825978A8'] = ONLY['82630C40'] = ONLY['82630B58']
for f in ('827BCE60', '827BCEE8', '829B5170', '829B5800', '829D7C70'):
    ONLY[f] = [(r'(= ctx\.r\d+\.s64 \+ )263;', r'\1(g_firstYear - 1750);')]
DECL = '#include "ppc_recomp_shared.h"\nextern "C" int g_firstYear;\n'
total = files = 0
for f in glob.glob(os.path.join(d, 'ppc_recomp.*.cpp')):
    with open(f, encoding='latin1', newline='') as h:
        t = h.read()
    nl = '\r\n' if '\r\n' in t else '\n'
    parts = re.split(r'(?=PPC_FUNC_IMPL\(__imp__sub_)', t)
    n = 0
    for i, p in enumerate(parts):
        m = re.match(r'PPC_FUNC_IMPL\(__imp__sub_([0-9A-F]+)\)', p)
        for pat, new in ALWAYS + (ONLY.get(m.group(1), []) if m else []):
            p, k = re.subn(pat, new, p)
            n += k
        parts[i] = p
    if n:
        t = ''.join(parts)
        if 'int g_firstYear;' not in t:
            t = t.replace('#include "ppc_recomp_shared.h"' + nl, DECL.replace('\n', nl), 1)
            assert 'int g_firstYear;' in t, f
        with open(f, 'w', encoding='latin1', newline='') as h:
            h.write(t)
        total += n
        files += 1
print(f'{total} uses of the first year in {files} files')
