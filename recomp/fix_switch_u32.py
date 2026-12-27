# Run on the XenonRecomp output folder after every regeneration:
#   python fix_switch_u32.py <ppc output dir>
# Jump-table switches must index with the low 32 bits of the register (the PPC code bounds-checks with cmplwi and
# builds the table offset with rlwinm, both 32-bit). Using .u64 crashed in game when a carry had set bit 32.
import re, sys, pathlib
pat = re.compile(r'switch \(ctx\.r(\d+)\.u64\)')
n = 0
for p in pathlib.Path(sys.argv[1]).glob('*.cpp'):
    s = p.read_text()
    s2, k = pat.subn(r'switch (ctx.r\1.u32)', s)
    if k: p.write_text(s2); n += k
print(n, 'switches fixed')
