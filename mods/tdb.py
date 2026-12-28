"""EA TDB databases (big endian, version 8) as NCAA 14 stores them: read, change and grow tables."""
import struct

_CRC = []
for _i in range(256):
    _c = _i << 24
    for _ in range(8):
        _c = ((_c << 1) ^ 0x04C11DB7 if _c & 0x80000000 else _c << 1) & 0xFFFFFFFF
    _CRC.append(_c)


def crc(b):
    c = 0xFFFFFFFF
    for x in b:
        c = ((c << 8) & 0xFFFFFFFF) ^ _CRC[(c >> 24) ^ x]
    return c


class Table:
    """head: the 40 header bytes; fields: name -> (type, bit offset, bits); rows: the records. tail: what follows them:
    the spare rows (left out in some empty tables), then the packed text of tables with fields of type 13 or 14."""

    def __init__(self, name, head, fielddef, rows, spare):
        self.name, self.head, self.fielddef, self.rows, self.spare = name, bytearray(head), fielddef, rows, spare
        self.len = struct.unpack_from('>I', head, 8)[0]
        self.fields = {}
        for k in range(len(fielddef) // 16):
            ty, off, fn, bits = struct.unpack_from('>II4sI', fielddef, 16 * k)
            self.fields[fn.decode('latin1')[::-1]] = (ty, off, bits)

    @property
    def max(self):
        return len(self.rows) + self.spare

    def get(self, row, f):
        ty, off, bits = self.fields[f]
        rec = self.rows[row]
        if ty == 0:
            return bytes(rec[off // 8:(off + bits) // 8]).split(b'\0')[0].decode('latin1')
        return int.from_bytes(rec, 'big') >> (self.len * 8 - off - bits) & ((1 << bits) - 1)

    def set(self, row, f, v):
        ty, off, bits = self.fields[f]
        rec = self.rows[row]
        if ty == 0:
            b = v.encode('latin1')
            if len(b) > bits // 8:
                raise ValueError(f'{self.name}.{f}: {v!r} is longer than {bits // 8} characters')
            rec[off // 8:(off + bits) // 8] = b.ljust(bits // 8, b'\0')
            return
        if ty not in (2, 3, 4) or not 0 <= v < 1 << (bits - (ty == 2)):       # 2: signed (only written with values from 0), 4: float (its bits)
            raise ValueError(f'{self.name}.{f}: {v} does not fit in {bits} bits')
        sh = self.len * 8 - off - bits
        n = int.from_bytes(rec, 'big') & ~(((1 << bits) - 1) << sh) | v << sh
        rec[:] = n.to_bytes(self.len, 'big')

    def widen(self, **bits):
        """Give number fields more bits; all fields move together into the spare bits at the end of the record."""
        order = sorted(self.fields, key=lambda f: self.fields[f][1])
        assert all(self.fields[f][0] in (2, 3) for f in order) and set(bits) <= set(order)
        vals = [[self.get(r, f) for f in order] for r in range(len(self.rows))]
        d, at = bytearray(self.fielddef), 0
        for f in order:
            ty, _, n = self.fields[f]
            self.fields[f] = (ty, at, bits.get(f, n))
            at += bits.get(f, n)
        assert at <= self.len * 8, f'{self.name}: no room'
        for k in range(len(d) // 16):
            f = bytes(d[16 * k + 8:16 * k + 12]).decode('latin1')[::-1]
            struct.pack_into('>I', d, 16 * k + 4, self.fields[f][1])
            struct.pack_into('>I', d, 16 * k + 12, self.fields[f][2])
        self.fielddef = bytes(d)
        for r, v in enumerate(vals):
            n = 0
            for f, x in zip(order, v):
                _, off, b = self.fields[f]
                n |= x << (self.len * 8 - off - b)
            self.rows[r][:] = n.to_bytes(self.len, 'big')

    def drop(self, f, v):
        """Remove the rows with this value; the table keeps its room."""
        for r in sorted(self.find(f, v), reverse=True):
            del self.rows[r]
            self.grow(1)

    def find(self, f, v):
        return [i for i in range(len(self.rows)) if self.get(i, f) == v]

    def add_copy(self, row):
        """Append a copy of a row (the table grows when it has no spare rows); returns its number."""
        self.rows.append(bytearray(self.rows[row]))
        if self.spare:
            self.spare -= 1
            self.tail = self.tail[self.len:]
        return len(self.rows) - 1

    def grow(self, rows):
        """Room for this many more rows. Tables that leave their spare rows out of the file go on doing so."""
        if not self.spare or len(self.tail) >= self.spare * self.len:
            self.tail = b'\0' * (rows * self.len) + self.tail
        self.spare += rows


class Tdb:
    def __init__(self, b):
        if b[:4] != b'DB\0\x08' or crc(b[:20]) != struct.unpack_from('>I', b, 20)[0]:
            raise ValueError('not a big-endian TDB database')
        self.head = b[:24]
        n = struct.unpack_from('>I', b, 16)[0]
        base = 24 + 8 * n
        self.order, self.tables = [], {}
        for i in range(n):
            nm, off = struct.unpack_from('>4sI', b, 24 + 8 * i)
            h = base + off
            head = b[h:h + 40]
            ln, mx, cur, nf, nidx = struct.unpack_from('>8xI8xHH4xBB', head)
            if nidx:
                raise ValueError('indexed tables are not supported')
            f = h + 40
            d = f + 16 * nf
            rows = [bytearray(b[d + r * ln:d + (r + 1) * ln]) for r in range(cur)]
            name = nm.decode('latin1')[::-1]
            self.order.append(name)
            self.tables[name] = t = Table(name, head, b[f:d], rows, mx - cur)
            t.at, t.rec = off, d + cur * ln
        ends = sorted(t.at for t in self.tables.values())[1:] + [len(b) - 4 - base]
        for t, end in zip(sorted(self.tables.values(), key=lambda t: t.at), ends):
            t.tail = b[t.rec:base + end]

        if self.bytes() != b:
            raise ValueError('this database has a layout that is not understood')

    def __getitem__(self, name):
        return self.tables[name]

    def bytes(self):
        bodies, offs, pos = [], {}, 0
        for t in sorted(self.tables.values(), key=lambda t: t.at):
            body = t.fielddef + b''.join(t.rows) + t.tail
            struct.pack_into('>HH', t.head, 20, t.max, len(t.rows))
            offs[t.name] = pos
            bodies.append((t, body))
            pos += 40 + len(body)
        directory = b''.join(struct.pack('>4sI', n.encode('latin1')[::-1], offs[n]) for n in self.order)
        out = bytearray(self.head)
        struct.pack_into('>I', out, 8, 24 + len(directory) + pos + 4)
        struct.pack_into('>I', out, 20, crc(out[:20]))
        out += directory
        last = crc(directory)
        for t, body in bodies:
            struct.pack_into('>I', t.head, 0, last)
            struct.pack_into('>I', t.head, 36, crc(t.head[4:36]))
            out += t.head + body
            last = crc(body)
        return bytes(out + struct.pack('>I', last))
