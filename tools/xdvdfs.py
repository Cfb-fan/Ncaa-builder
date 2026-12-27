#!/usr/bin/env python3
"""Minimal XDVDFS (Xbox 360 XGD2/XGD3) reader. Usage:
  xdvdfs.py ISO list
  xdvdfs.py ISO extract <path-in-disc> <out-file>
  xdvdfs.py ISO extractall <out-dir>
"""
import struct, sys, os
SECTOR = 2048
BASES = (0, 0xfd90000, 0x2080000, 0x18300000)
MAGIC = b'MICROSOFT*XBOX*MEDIA'

class Disc:
    def __init__(self, path):
        self.f = open(path, 'rb')
        for b in BASES:
            self.f.seek(b + 32 * SECTOR)
            if self.f.read(20) == MAGIC:
                self.base = b; break
        else:
            raise SystemExit('not an XDVDFS image')
        self.root_sec, self.root_size = struct.unpack('<II', self.f.read(8))
    def read(self, sec, size):
        self.f.seek(self.base + sec * SECTOR); return self.f.read(size)
    def walk(self, sec=None, size=None, prefix=''):
        if sec is None: sec, size = self.root_sec, self.root_size
        if size == 0: return
        data = self.read(sec, size); seen = set(); stack = [0]
        while stack:
            off = stack.pop()
            if off in seen or off + 14 > len(data): continue
            seen.add(off)
            l, r, s, sz, attr, nl = struct.unpack_from('<HHIIBB', data, off)
            if l == 0xFFFF and r == 0xFFFF: continue
            name = data[off+14:off+14+nl].decode('latin-1')
            p = prefix + '/' + name
            if l: stack.append(l * 4)
            if r: stack.append(r * 4)
            if attr & 0x10:
                yield p, s, sz, True
                yield from self.walk(s, sz, p)
            else:
                yield p, s, sz, False
    def copy(self, sec, size, out):
        os.makedirs(os.path.dirname(out) or '.', exist_ok=True)
        self.f.seek(self.base + sec * SECTOR)
        with open(out, 'wb') as o:
            while size:
                n = min(size, 8 << 20); o.write(self.f.read(n)); size -= n

if __name__ == '__main__':
    d = Disc(sys.argv[1]); cmd = sys.argv[2]
    if cmd == 'list':
        for p, s, sz, isdir in sorted(d.walk()):
            print(('D ' if isdir else 'F ') + f'{sz:>12} {p}')
    elif cmd == 'extract':
        want = sys.argv[3].lower()
        for p, s, sz, isdir in d.walk():
            if p.lower() == want and not isdir:
                d.copy(s, sz, sys.argv[4]); print('ok', sz); break
        else: raise SystemExit('not found')
    elif cmd == 'extractall':
        for p, s, sz, isdir in d.walk():
            if not isdir: d.copy(s, sz, os.path.join(sys.argv[3], p.lstrip('/')))
