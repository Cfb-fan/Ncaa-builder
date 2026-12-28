"""Night light for stadium parts the game left without any.

A stadium package holds one model file (RSF). Its STRM blocks hold the points; in those with usage 6 (12 bytes a point:
normal, light, texture position) the light is four bytes: 255, field light, stadium light, shade. At night these two are
nearly all the light there is, and some parts (New Mexico: the grass hill in the corner, buildings behind the stands)
have none at all, so they are drawn black. The disc's own file is like that.
"""
import re
import struct
from collections import namedtuple

STADIUMS = {'NEWMEX': bytes.fromhex('152237a285d72475')}     # package in qkl_fe2ig
LEVEL = 0x60            # stadium light where there was none, times the shade; a lit stand has about 0x50
MOSTLY = 0.6            # only parts with at least this share of unlit points: the rest is dark on purpose

Block = namedtuple('Block', 'start count')


def blocks(d):
    for m in re.finditer(b'STRM\0', d):
        p = m.end()
        if p + 16 > len(d):
            continue
        zero, n, size, use = struct.unpack_from('>4I', d, p)
        if zero == 0 and size == 12 and use == 6 and 0 < n < 200000 and p + 16 + n * 12 <= len(d):
            yield Block(p + 16, n)


def light(d):
    """The model with its unlit parts lit, and how many parts and points that were."""
    out = bytearray(d)
    parts = points = 0
    for b in blocks(d):
        dark = [o for o in range(b.start + 4, b.start + 4 + b.count * 12, 12) if d[o] == 255 and not d[o + 1] and not d[o + 2]]
        if len(dark) < MOSTLY * b.count:
            continue
        for o in dark:
            out[o + 2] = LEVEL * d[o + 3] // 255
        parts += 1
        points += len(dark)
    return bytes(out), parts, points


def package(pkg, name, rebuild):
    def change(e, data):
        if data[:4] != b'RSF\0':
            return None
        new, parts, points = light(data)
        print(f'{name}: light for {points} points in {parts} parts of the stadium')
        return new
    return rebuild(pkg, change)
