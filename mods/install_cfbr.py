"""Install the Xbox 360 release of College Football Revamped (loose files) as a mod for the port.

    python mods/install_cfbr.py <folder with the six .ast files> <folder with the unpacked DLC packages> <out_dir>

The archives are hard-linked when source and target are on the same drive (no extra space), otherwise copied. Each DLC
package (STFS) is unpacked to <out_dir>/dlc/<package name>/, every block checked against the package's SHA-1 table.
Of the "Oregon (PICK ONLY ONE)" packages only #1 is installed (change OREGON to pick another).
"""
import hashlib
import os
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from build_mod import ARCHIVES, Archive  # noqa: E402
from stfs import Stfs  # noqa: E402

OREGON = '#1'


def check_archive(path):
    size = os.path.getsize(path)
    with open(path, 'rb') as f:
        head = f.read(64)
        f.seek(0)
        a = Archive(f.read(int.from_bytes(head[16:20], 'little') + int.from_bytes(head[24:28], 'little')))
    bad = [e for e in a.ents if e['off'] + e['z'] > size]
    if bad:
        raise SystemExit(f'{path}: {len(bad)} of {a.n} entries lie past the end of the file (incomplete download?)')
    return a


def main(src, dlc, out):
    os.makedirs(out, exist_ok=True)
    for name in ARCHIVES:
        s, d = os.path.join(src, name), os.path.join(out, name)
        a = check_archive(s)
        if os.path.normcase(os.path.realpath(s)) == os.path.normcase(os.path.realpath(d)):
            continue
        if os.path.exists(d):
            os.remove(d)
        try:
            os.link(s, d)
            how = 'linked'
        except OSError:
            shutil.copyfile(s, d)
            how = 'copied'
        print(f'{name}: {a.n} entries, {how}')
    total = 0
    for root, _, names in os.walk(dlc):
        for n in sorted(names):
            if 'Oregon' in n and OREGON not in n:
                continue
            with open(os.path.join(root, n), 'rb') as f:
                if f.read(4) not in (b'LIVE', b'PIRS', b'CON '):
                    continue
            st = Stfs(os.path.join(root, n))
            bad = files = 0
            for f in st.files:
                if f['dir']:
                    continue
                blocks = st.chain(f['start'], f['count'], f['consec'])
                for b in blocks:
                    h = st.base + st.l0(b) * 0x1000 + (b % 0xAA) * 0x18
                    bad += hashlib.sha1(st.block(b)).digest() != st.d[h:h + 20]
                rel = st.path(f)
                if '..' in rel or ':' in rel or rel.startswith(('/', '\\')):
                    raise SystemExit(f'{n}: unsafe path {rel!r}')
                p = os.path.join(out, 'dlc', n, rel)
                os.makedirs(os.path.dirname(p), exist_ok=True)
                with open(p, 'wb') as o:
                    o.write(st.read(f))
                files += 1
            total += files
            print(f'{n}: {files} files' + (f', {bad} BLOCKS FAILED THEIR CHECKSUM' if bad else ''))
    with open(os.path.join(out, 'mod.txt'), 'w', encoding='utf-8') as o:
        o.write('College Football Revamped V21\n')
    print(f'{total} add-on files')


if __name__ == '__main__':
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    main(*sys.argv[1:])
