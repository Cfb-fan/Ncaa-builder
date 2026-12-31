"""Paints the fields of the team editor. The editor's page (editor/web/field.js) shows the same thing with the same rule:

    pixel = base * (1 - a) + design * grass * a        a: how much the design covers

base: the school's own field, after patches of its grass were laid over old marks. grass: the grain of the game's own grass, 256 x 128, 128 = as it is;
paint has less of it the brighter it is (1 - .6 * its largest part / 255).
All fields of the game are one picture of 1024 x 2048 with the same lines in the same places; 14.756 pixels are a yard both ways.
Pictures are (kind, width, height, blocks) as in uniform_paint.py; blocks nothing was painted on stay as they are, bit for bit.
"""
from uniform_paint import SIZE, colours, pack_colours

PLAIN = 'WKENTU'                    # the grain, and the packages of schools without a field, come from this one
WIDE, HIGH = 1024, 2048
GRAIN = (756, 1912, 256, 128)       # a corner of the picture with grass only
SOFT = 6                            # pixels in which a patch fades in
HASH = ((484, 500), (688, 704))     # columns of the hash marks


def grain(pic):
    """The grain of the grass in that corner: light and dark spots, without what is larger than them, so that it can be repeated."""
    x0, y0, w, h = GRAIN
    kind, wide, _, d = pic
    size, v = SIZE[kind], [0.0] * (w * h)
    for by in range(h // 4):
        for bx in range(w // 4):
            o = ((y0 // 4 + by) * (wide // 4) + x0 // 4 + bx) * size
            for i, c in enumerate(colours(d[o:o + size])):
                v[(by * 4 + i // 4) * w + bx * 4 + i % 4] = sum(c) / 3
    r, rows = 12, []
    for y in range(h):              # the mean of 25 x 25 around each pixel, over the edges
        row = v[y * w:(y + 1) * w]
        s = sum(row[x % w] for x in range(-r, r + 1))
        out = []
        for x in range(w):
            out.append(s)
            s += row[(x + r + 1) % w] - row[(x - r) % w]
        rows.append(out)
    n, out = (2 * r + 1) ** 2, bytearray(w * h)
    s = [sum(rows[y % h][x] for y in range(-r, r + 1)) for x in range(w)]
    for y in range(h):
        for x in range(w):
            out[y * w + x] = max(90, min(166, round(128 * v[y * w + x] * n / max(1, s[x]))))
            s[x] += rows[(y + r + 1) % h][x] - rows[(y - r) % h][x]
    return bytes(out)


def paint(base, art, grass, patches=()):
    """art: RGBA of the whole picture. patches: (x0, y0, x1, y1, s0, s1, dy), grass over the marks in there: along the yard lines, from the columns
    s0 to s1 (to and fro), which keeps lines and mowing; the hash marks come from dy pixels further down."""
    kind, w, h, old = base
    size, out, wide, seen, known = SIZE[kind], bytearray(old), w * 4, {}, {}
    gw, gh = GRAIN[2:]

    def block(bx, by):
        k = by * (w // 4) + bx
        if k not in seen:
            seen[k] = colours(old[k * size:k * size + size])
        return seen[k]

    def under(x, y):
        c = block(x >> 2, y >> 2)[(y & 3) * 4 + (x & 3)]
        for x0, y0, x1, y1, s0, s1, dy in patches:
            if x0 <= x < x1 and y0 <= y < y1:
                t = min(1, (min(x - x0, x1 - 1 - x, y - y0, y1 - 1 - y) + 1) / SOFT)
                u, v, n = x, y, s1 - s0
                if any(a <= x < b for a, b in HASH):
                    v = min(h - 1, max(0, y + dy))
                else:
                    u = (x - x0) % (2 * n)
                    u = s0 + (u if u < n else 2 * n - 1 - u)
                p = block(u >> 2, v >> 2)[(v & 3) * 4 + (u & 3)]
                c = tuple(a * (1 - t) + b * t for a, b in zip(c, p))
        return c
    for by in range(h // 4):
        rows = [art[(by * 4 + j) * wide:(by * 4 + j + 1) * wide] for j in range(4)]
        here = [p for p in patches if p[1] < by * 4 + 4 and p[3] > by * 4]
        if not here and not any(any(r[3::4]) for r in rows):
            continue
        for bx in range(w // 4):
            s = bx * 16
            b = rows[0][s:s + 16] + rows[1][s:s + 16] + rows[2][s:s + 16] + rows[3][s:s + 16]
            a = b[3::4]
            if not any(a) and not any(p[0] < bx * 4 + 4 and p[2] > bx * 4 for p in here):
                continue
            place = by * 4 % gh * gw + bx * 4 % gw
            full = min(a) == 255
            new = known.get((b, place)) if full else None
            if not new:
                p = []
                for i in range(16):
                    t, g = a[i] / 255, grass[place + (i >> 2) * gw + (i & 3)] / 128
                    c = b[4 * i:4 * i + 3]
                    g = 1 + (g - 1) * (1 - .6 * max(c) / 255)
                    c = [min(255, v * g) for v in c]
                    if t < 1:
                        c = [u * (1 - t) + v * t for u, v in zip(under(bx * 4 + (i & 3), by * 4 + (i >> 2)), c)]
                    p.append(tuple(int(v + .5) for v in c))
                new = pack_colours(p)
                if full:
                    known[b, place] = new
            o = (by * (w // 4) + bx) * size
            out[o + size - 8:o + size] = new
    return kind, w, h, bytes(out)
