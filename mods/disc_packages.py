"""Copies packages of the game's own out of the disc image: for schools the mod replaced with others.

usage: python mods/disc_packages.py <disc image> <folder> <package name without _BIG> ...

The files are part of the disc: they stay on this computer (the *_src folders are not in git).
"""
import mmap
import os
import struct
import sys
import zlib

from add_fcs import key
from build_mod import Archive

MAGIC = b'MICROSOFT*XBOX*MEDIA'


class Disc:
    """An archive inside the disc image, to read files from by their key."""

    def __init__(self, image, archive):
        self.f = open(image, 'rb')
        m = self.m = mmap.mmap(self.f.fileno(), 0, access=mmap.ACCESS_READ)
        base = next(b for b in (0, 0x2080000, 0xFD90000, 0x18300000) if m[b + 0x10000:b + 0x10014] == MAGIC)
        sector, size = struct.unpack_from('<II', m, base + 0x10014)
        d, todo, files = m[base + sector * 2048:base + sector * 2048 + size], [0], {}
        while todo:                 # the root folder is a tree of entries
            o = todo.pop()
            left, right, start, length, _, n = struct.unpack_from('<HHIIBB', d, o)
            if left == 0xFFFF:
                continue
            files[d[o + 14:o + 14 + n].decode('latin1').lower()] = base + start * 2048
            todo += [x * 4 for x in (left, right) if x]
        self.o = files[archive.lower()]
        h = m[self.o:self.o + 64]
        self.by = {e['key']: e for e in Archive(m[self.o:self.o + int.from_bytes(h[16:20], 'little') + int.from_bytes(h[24:28], 'little')]).ents}

    def read(self, k):
        e = self.by[k]
        r = self.m[self.o + e['off']:self.o + e['off'] + e['z']]
        return zlib.decompress(r) if e['flag'] & 1 else r


def main(image, folder, *names):
    os.makedirs(folder, exist_ok=True)
    disc = Disc(image, 'qkl_fe2ig.ast')
    for n in names:
        with open(os.path.join(folder, n + '_BIG.ast'), 'wb') as f:
            f.write(disc.read(key(n + '_BIG')))
        print(n)


if __name__ == '__main__':
    main(*sys.argv[1:])
