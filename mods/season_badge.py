"""The badge on the main menu's Season tile: Revamped's picture says 2022, this makes it 2026.

The picture is a 256x256 DXT5 DDS with mipmaps. The last 2 becomes a 6 put together from pieces of the badge itself (the 0, the
hook and the foot of a 2), so its metal look stays and no artwork has to be kept here. Only the blocks that change are packed again.
"""
import hashlib
import struct

ORIGINAL = 'cb1d8206cb0899abb0e1448413d19dde'     # the badge this was made for; any other picture stays as it is
BOX = (173, 76, 219, 140)                         # the last digit


def _rgb(v):
    return (v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31


def _ramp(a, b):
    a, b = _rgb(a), _rgb(b)
    return a, b, tuple((2 * x + y) // 3 for x, y in zip(a, b)), tuple((x + 2 * y) // 3 for x, y in zip(a, b))


def _colours(d, w, h):
    """The rows of colours of one DXT5 picture."""
    rows = [[None] * w for _ in range(h)]
    across = (w + 3) // 4
    for n in range(across * ((h + 3) // 4)):
        a, b, bits = struct.unpack_from('<HHI', d, n * 16 + 8)
        ramp = _ramp(a, b)
        for k in range(16):
            x, y = n % across * 4 + k % 4, n // across * 4 + k // 4
            if x < w and y < h:
                rows[y][x] = ramp[bits >> 2 * k & 3]
    return rows


def _pack(px):
    """16 colours -> the 8 colour bytes of a DXT5 block."""
    to565 = lambda c: (c[0] * 31 + 127) // 255 << 11 | (c[1] * 63 + 127) // 255 << 5 | (c[2] * 31 + 127) // 255
    ends = sorted(set(px), key=sum)
    best = None
    for lo in ends[:3]:
        for hi in ends[-3:]:
            a, b = to565(hi), to565(lo)
            ramp = _ramp(a, b)
            pick = [min((sum((x - y) ** 2 for x, y in zip(c, r)), i) for i, r in enumerate(ramp)) for c in px]
            score = sum(p[0] for p in pick)
            if best is None or score < best[0]:
                best = score, a, b, sum(p[1] << 2 * k for k, p in enumerate(pick))
    return struct.pack('<HHI', *best[1:])


def _six(old):
    new = [r[:] for r in old]
    for y in range(BOX[1], BOX[3]):
        for x in range(BOX[0], BOX[2]):
            new[y][x] = old[y][x - 90]                      # the 0 as the body
            if 94 <= y < 102 and x >= 201:
                new[y][x] = old[y][x - 26]                  # the hook of the 2: the end of the top arm
            elif 102 <= y < 110 and x >= 187:
                new[y][x] = old[y + 24][max(x, 202)]        # the foot of the 2: the middle bar
            elif 110 <= y < 119 and 187 <= x < 202:
                new[y][x] = old[y - 23][x - 90]             # the bar's underside: the top of the 0
    return new


def badge_2026(dds):
    """The picture with 2026 in place of 2022, or None if it isn't the badge this knows."""
    if hashlib.md5(dds).hexdigest() != ORIGINAL:
        return None
    out = bytearray(dds)
    h, w, mips = struct.unpack_from('<2I', dds, 12) + struct.unpack_from('<I', dds, 28)
    pos, level = 128, _six(_colours(dds[128:128 + w * h], w, h))
    for m in range(max(mips, 1)):
        across, down = (w + 3) // 4, (h + 3) // 4
        if m:
            level = [[tuple(sum(c) // 4 for c in zip(level[2 * y][2 * x], level[2 * y][2 * x + 1], level[2 * y + 1][2 * x],
                                                    level[2 * y + 1][2 * x + 1])) for x in range(w)] for y in range(h)]
        for by in range(BOX[1] >> m + 2, (BOX[3] - 1 >> m + 2) + 1):
            for bx in range(BOX[0] >> m + 2, (BOX[2] - 1 >> m + 2) + 1):
                at = pos + (by * across + bx) * 16 + 8
                out[at:at + 8] = _pack([level[min(by * 4 + k // 4, h - 1)][min(bx * 4 + k % 4, w - 1)] for k in range(16)])
        pos += across * down * 16
        w, h = w // 2, h // 2
        if min(w, h) < 4:
            break                                           # the last few are only specks
    return bytes(out)
