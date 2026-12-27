"""The stadium reflection the runtime puts on helmets (ncaa14_data\\envcube_256.rgba) and a soft copy of it for the light
(envcube_64.rgba), read from the disc image: INDOOR_ENVCUBE_CUBE, a DXT5 cube map in an archive inside qkl_fe2ig.AST."""
import math
import struct
import zlib

PACKAGE = bytes.fromhex('28cc10ad7a4faf39')


class Archive:
    """A BGFA archive (EA's .AST) at a place in a file; entries: key -> (name, where, packed size, flags)."""
    def __init__(self, read):
        h = read(0, 64)
        if h[:4] != b'BGFA':
            raise ValueError('not a BGFA archive')
        count, toc, size = (struct.unpack_from('<I', h, o)[0] for o in (12, 16, 24))
        types, key, off, packed, full, shift, name = h[33], h[34], h[35], h[36], h[37], h[38], h[44]
        one = 1 + types + key + off + packed + full + name
        t = read(toc, size)[size - count * one:]
        self.read, self.entries = read, {}
        for k in range(count):
            e = t[k * one:(k + 1) * one]
            p = 1 + types
            o = p + key
            z = o + off
            n = z + packed + full
            self.entries[e[p:o]] = (e[n:].split(b'\0')[0], int.from_bytes(e[o:z], 'little') << shift, int.from_bytes(e[z:z + packed], 'little'), e[0])

    def get(self, key):
        name, where, size, flags = self.entries[key]
        b = self.read(where, size)
        return zlib.decompress(b) if flags & 1 else b


def tiled(x, y, width):
    """Where a 16-byte block of a tiled Xbox 360 texture is."""
    aligned = (width + 31) & ~31
    macro = ((x >> 5) + (y >> 5) * (aligned >> 5)) << 11
    micro = ((x & 7) + ((y & 14) << 2)) << 4
    o = macro + ((micro & ~15) << 1) + (micro & 15) + ((y & 1) << 4)
    return ((o & ~511) << 3) + ((y & 16) << 7) + ((o & 448) << 2) + (((((y & 8) >> 2) + (x >> 3)) & 3) << 6) + (o & 63)


def decode(xpr, n):
    """The six faces of a DXT5 cube map, n x n RGBA, one after another."""
    data = 12 + struct.unpack_from('>I', xpr, 4)[0]
    head = 12 + struct.unpack_from('>I', xpr, 20)[0]
    data += struct.unpack_from('>I', xpr, head + 32)[0] >> 12 << 12
    blocks, out = n // 4, bytearray(n * n * 4 * 6)
    colour = lambda v: ((v >> 11 & 31) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31)  # noqa: E731
    for face in range(6):
        for by in range(blocks):
            for bx in range(blocks):
                o = data + face * n * n + tiled(bx, by, blocks) + 8     # (the first 8 bytes are the alpha)
                a, b, bits = struct.unpack_from('>HHI', xpr, o)
                bits = (bits << 16 | bits >> 16) & 0xFFFFFFFF
                p, q = colour(a), colour(b)
                four = [bytes(c) + b'\xff' for c in (p, q, [(2 * s + t) // 3 for s, t in zip(p, q)], [(s + 2 * t) // 3 for s, t in zip(p, q)])]
                for y in range(4):
                    at = ((face * n + by * 4 + y) * n + bx * 4) * 4
                    out[at:at + 16] = b''.join(four[bits >> (2 * (4 * y + x)) & 3] for x in range(4))
    return bytes(out)


def soften(large, sigma=22):
    """64 x 64 per face, blurred until only the general light is left."""
    reach = 3 * sigma
    weights = [math.exp(-t * t / 2 / sigma / sigma) for t in range(-reach, reach + 1)]
    rows = []                                                           # for every pixel: how much of each other one
    for x in range(64):
        w = [0.0] * 64
        for t, v in zip(range(-reach, reach + 1), weights):
            w[min(max(x + t, 0), 63)] += v
        rows.append([v / sum(weights) for v in w])
    out = bytearray(b'\xff' * (64 * 64 * 4 * 6))
    for face in range(6):
        for c in range(3):
            small = []
            for y in range(64):
                lines = [large[((face * 256 + y * 4 + j) * 256) * 4 + c:((face * 256 + y * 4 + j) * 256 + 256) * 4:4] for j in range(4)]
                small.append([sum(sum(k[x * 4:x * 4 + 4]) for k in lines) / 16 for x in range(64)])
            across = [[sum(map(float.__mul__, w, line)) for w in rows] for line in small]
            columns = list(zip(*across))
            for x, column in enumerate(columns):
                for y, w in enumerate(rows):
                    out[((face * 64 + y) * 64 + x) * 4 + c] = int(sum(map(float.__mul__, w, column)) + .5)
    return bytes(out)


def make(disc):
    """disc: an xdvdfs.Disc"""
    start = next(s for p, s, n, folder in disc.walk() if p.lower() == '/qkl_fe2ig.ast') * 2048 + disc.base

    def reader(base):
        def read(offset, size):
            disc.f.seek(base + offset)
            return disc.f.read(size)
        return read
    package = Archive(reader(start)).entries[PACKAGE]
    inner = Archive(reader(start + package[1]))
    large = decode(inner.get(next(k for k, e in inner.entries.items() if e[0] == b'INDOOR_ENVCUBE_CUBE')), 256)
    return large, soften(large)
