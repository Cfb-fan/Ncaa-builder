"""Uniforms made with the team editor, as packages of the game. Called by add_fcs.py when everything else is in place.

A set (custom_teams.UNIFORMS): team, name, n (its number, 1-999, names its packages), jersey, helmet, pants, gloves, shoes (the last two: none is the
school's usual pair; shoes are either the game's own or painted whole, see uniform_paint.SHOES). A piece: base (a package of the game it was
drawn on; none: the plain white one, uniform_paint.BLANK), art (picture; a helmet's has the mask below), logos (of the game's library, laid on top: number,
size in metres, matrix), numbers, names, widths, bumper, mask, pads (colours). Without any of these it is the game's own piece.

Making one takes seconds, so the packages are kept in custom_built/ (they hold parts of the game: never in git).
"""
import concurrent.futures
import hashlib
import json
import os
import re
import struct
import sys
import zlib

import custom_teams
import uniform_paint as paint
from build_mod import ART, Archive

BUILT = os.path.join(ART, 'custom_built')
VERSION = 1                     # one more: every package is made anew
END = dict(jersey='JERSEYBAKED_COL', helmet='HELMETBAKED_COL', pants='PANTSBAKED_COL', gloves='GLOVESBAKED_COL', shoes='SHOE_LOW')
PLACE = ('1', '-0.1440000087,0.2099999934,0.0700000003,0.03500000015')          # as jacksonville.PLACE
PAINTED = ('art', 'logos', 'numbers', 'names', 'bumper', 'mask', 'pads', 'fill', 'ink')
LETTERS = b'40\r\n2\r\nABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789#-  \r\n'
_cloth = {}


def new_name(old, n):
    """Another name of the same length: _2012_ becomes _E007_."""
    x = re.sub(r'(?i)(_(?:jersey|helmet|pantsx?|gloves|socksx?|shoesx?)_)[^_]{4}', lambda m: f'{m[1]}E{n:03d}', old, count=1)
    return x if x != old else old[:-4] + f'E{n:03d}'


def renamed(names, scene, to, n):
    """Old name -> new one for the files of a package. Some mods' packages have files that are called after another one."""
    return {**{x: to + x[len(scene):] if x.upper().startswith(scene.upper()) else new_name(x, n) for x in names if x}, scene: to}


def files(pkg):
    out = {}
    for e in Archive(pkg).ents:
        x = pkg[e['off']:e['off'] + e['z']]
        out[e['name'].split(b'\0')[0].decode('latin1')] = zlib.decompress(x) if e['flag'] & 1 else x
    return out


# ------------------------------------------------------------------ pictures
def pixels(pic):
    """Blocks -> RGBA"""
    kind, w, h, d = pic
    size, out = paint.SIZE[kind], bytearray(w * h * 4)
    for n in range(w * h // 16):
        b = d[n * size:n * size + size]
        x, y = n % (w // 4) * 4, n // (w // 4) * 4
        c, a = paint.colours(b), paint.alphas(b) if size == 16 else [255] * 16
        for j in range(4):
            o = ((y + j) * w + x) * 4
            out[o:o + 16] = b''.join(bytes((*c[4 * j + i], a[4 * j + i])) for i in range(4))
    return bytes(out)


def bigger(px, w, h, W, H):
    if (w, h) == (W, H):
        return px
    out = bytearray(W * H * 4)
    for y in range(H):
        r = y * h // H * w * 4
        row = px[r:r + w * 4]
        out[y * W * 4:(y + 1) * W * 4] = b''.join(row[x * w // W * 4:x * w // W * 4 + 4] for x in range(W))
    return bytes(out)


def cloth(kind, blank, like):
    """The plain white cloth in the format of the picture that is painted on."""
    k, w, h, _ = like
    if (kind, k, w, h) not in _cloth:
        b = paint.BLANK[kind]
        x = paint.clean(paint.picture(blank[paint.choose(blank, END[kind])]), b['clear'])
        _cloth[kind, k, w, h] = x if x[:3] == (k, w, h) else paint.compress(bigger(pixels(x), x[1], x[2], w, h), w, h, k)
    return _cloth[kind, k, w, h]


def stamp(px, w, h, logo, size, m, mask=None):
    """Lays a logo on the picture. logo: RGBA, 512 wide; size: metres; m: the page's matrix from metres to its 1024 pixels wide picture."""
    lpx, lw, lh = logo
    k = w / 1024
    a, b, c, d, e, f = (v * k for v in m)
    det = a * d - b * c
    high = size * lh / lw
    corners = [(a * x + c * y + e, b * x + d * y + f) for x in (-size / 2, size / 2) for y in (-high / 2, high / 2)]
    x0, x1 = max(0, int(min(p[0] for p in corners))), min(w - 1, int(max(p[0] for p in corners)) + 1)
    y0, y1 = max(0, int(min(p[1] for p in corners))), min(h - 1, int(max(p[1] for p in corners)) + 1)
    n = 3                                       # samples each way: logos are drawn smaller than they are
    for y in range(y0, y1 + 1):
        for x in range(x0, x1 + 1):
            s = [0, 0, 0, 0]
            for q in range(n * n):
                u, v = x + (q % n + .5) / n - e, y + (q // n + .5) / n - f
                i, j = int(((d * u - c * v) / det / size + .5) * lw), int(((a * v - b * u) / det / high + .5) * lh)
                if 0 <= i < lw and 0 <= j < lh:
                    o = (j * lw + i) * 4
                    t = lpx[o + 3]
                    if t:
                        s[0] += lpx[o] * t
                        s[1] += lpx[o + 1] * t
                        s[2] += lpx[o + 2] * t
                        s[3] += t
            if not s[3]:
                continue
            t, o = s[3] / (n * n * 255), (y * w + x) * 4
            under = px[o + 3] / 255 * (1 - t)
            for i in range(3):
                px[o + i] = min(255, int((s[i] / s[3] * t + px[o + i] * under) / (t + under) + .5))
            px[o + 3] = min(255, int((t + under) * 255 + .5))
            if mask is not None:
                mask[y * w + x] = int(mask[y * w + x] * (1 - t) + .5)


def tint(pic, colour):
    """A sheet of numbers or letters in one colour."""
    px = bytearray(pixels(pic))
    for i in range(3):
        px[i::4] = bytes([colour[i]]) * (len(px) // 4)
    return paint.compress(bytes(px), pic[1], pic[2])


def looks_light(name):
    px = paint.load(custom_teams.picture(name), 32, 64)
    seen = [px[i] * .3 + px[i + 1] * .59 + px[i + 2] * .11 for i in range(0, len(px), 4) if px[i + 3] > 128]
    return bool(seen) and sum(seen) / len(seen) > 150


# ------------------------------------------------------------------ packages
def make_shoes(piece, n, base, gloves, logos, scene, to):
    """A pair of shoes: the scene of the game's white ones with a picture for each model, in a package made like the one of a pair of gloves."""
    from add_fcs import key, rebuild, with_file
    from xpr2 import to_xpr2
    px = bytearray(paint.load(custom_teams.picture(piece['art']), 1024, 1024) if piece.get('art') else bytes((*piece['fill'], 255)) * (1024 * 1024))
    for l in piece.get('logos', ()):
        if l['logo'] in logos:
            stamp(px, 1024, 1024, logos[l['logo']], l['size'], l['m'])
    x = next(d for d in files(base).values() if d[:3] == b'RSF')
    x = re.sub(re.escape(scene.encode()), to.encode(), x, flags=re.I)
    x, names = paint.shoe_scene(x, f'{to[:6]}E{n:03d}')
    pictures = {}
    for i, k in enumerate(paint.SHOES):
        o = (i // 2 * 1024 + i % 2) * 512 * 4
        quarter = b''.join(px[o + y * 4096:o + y * 4096 + 2048] for y in range(512))
        solid = bytearray(quarter)                  # (whatever the design leaves open is white)
        for q in range(0, len(solid), 4):
            a = solid[q + 3]
            if a < 255:
                solid[q:q + 4] = bytes((*((v * a + 240 * (255 - a)) // 255 for v in solid[q:q + 3]), 255))
        pictures[names[k]] = to_xpr2(paint.dds(paint.compress(bytes(solid), 512, 512, 'DXT1')))
    room, own = Archive(gloves).nl, {e['key']: d for e, d in zip(Archive(gloves).ents, files(gloves).values())}
    old = [k for k, d in own.items() if d[:4] == b'XPR2']
    fresh = list(pictures)
    gloves = with_file(gloves, key(fresh[3]), pictures[fresh[3]], old[0])
    place = {**dict(zip(old, fresh)), key(fresh[3]): fresh[3]}

    def change(e, d):
        name = place.get(e['key'], to)
        e['key'], e['name'] = key(name), name.encode('latin1').ljust(room, b'\0')
        return pictures.get(name, x)
    return rebuild(gloves, change)


def make(job):
    """One package: the base with the new pictures under new names."""
    kind, piece, n, base, blank, logos, scene, to = job
    if kind == 'shoes' and not piece.get('base'):
        return make_shoes(piece, n, base, blank, logos, scene, to)
    import tempfile

    import jacksonville_art
    import liberty_sacramento_art
    from add_fcs import key, rebuild
    from school_pack import lower_numbers
    from xpr2 import to_xpr2
    own, plain = files(base), files(blank)
    new = {}
    end = END[kind]
    if any(piece.get(k) for k in ('art', 'logos', 'fill')) or not piece.get('base'):
        at = paint.choose(own, end)
        if not at:
            raise ValueError(f'{scene}: no picture to paint on')
        old = paint.picture(own[at])
        if not old or old[0] not in paint.SIZE:
            raise ValueError(f'{scene}: a picture of this kind cannot be painted')
        _, w, h, _ = old
        if kind == 'gloves' and w < 512:                            # (small in the game; letters need more)
            old, w, h = paint.compress(bigger(pixels(old), w, h, 512, 512), 512, 512, old[0]), 512, 512
        if not piece.get('base') and kind != 'helmet':
            old = cloth(kind, plain, old)
        mask = None
        if piece.get('art'):
            px = bytearray(paint.load(custom_teams.picture(piece['art']), w, h * (2 if kind == 'helmet' else 1)))
            if kind == 'helmet':
                px, mask = px[:w * h * 4], px[w * h * 4::4]
        else:
            px = bytearray(bytes((*piece['fill'], 255)) * (w * h) if piece.get('fill') else w * h * 4)
            mask = bytearray(b'\xff' * (w * h)) if kind == 'helmet' else None
        if kind == 'helmet' and not piece.get('base'):              # its small parts stay
            x0, y0, x1, y1 = (v * w // 1024 for v in paint.CORNER)
            for y in range(y0, y1):
                px[(y * w + x0) * 4:(y * w + x1) * 4] = bytes((x1 - x0) * 4)
        for l in piece.get('logos', ()):
            if l['logo'] in logos:
                stamp(px, w, h, logos[l['logo']], l['size'], l['m'], mask)
        cut = None if kind == 'helmet' else cloth(kind, plain, old)
        new[at] = paint.compose(old, bytes(px), cut, paint.BLANK[kind]['level'], mask)
    for k, pattern in (('numbers', r'_NUMS?_(DECAL|COL)$'), ('names', r'_NAME_(DECAL|COL)$'), ('bumper', r'RIDDELL\w*_COL$')):
        for name, x in own.items():
            if x[:4] == b'XPR2' and re.search(pattern, name.upper()):
                w, h = paint.measure(x)
                if piece.get(k):
                    if k != 'bumper':
                        w, h = min(w, 256 if k == 'numbers' else 128), 4096
                    new[name] = paint.compress(paint.load(custom_teams.picture(piece[k]), w, h), w, h)
                elif piece.get('ink') and k != 'bumper':
                    new[name] = tint(paint.picture(x), piece['ink'])
                elif piece.get('ink'):
                    new[name] = paint.compress(bytes((*piece['fill'], 255)) * 4096, 64, 64)
    relief = {}
    if not piece.get('base') and kind in ('jersey', 'pants'):       # the marks pressed into the plain cloth
        with tempfile.TemporaryDirectory(dir=BUILT) as tmp:
            jacksonville_art.OUT = tmp
            for name, x in own.items():
                if x[:4] == b'XPR2' and name.endswith('_NORM'):
                    if kind == 'jersey':
                        relief[name] = liberty_sacramento_art.unpressed(jacksonville_art.linear(x))
                    else:
                        jacksonville_art.smooth_hip(jacksonville_art.linear(x), 'relief.dds')
                        with open(os.path.join(tmp, 'relief.dds'), 'rb') as f:
                            relief[name] = f.read()
    names = renamed(own, scene, to, n)
    swap = re.compile(rb'(?i)(?<![A-Za-z0-9_])(' + b'|'.join(re.escape(x.encode('latin1')) for x in sorted(names, key=len, reverse=True)) + rb')(?![A-Za-z0-9_])')
    upper = {k.upper(): v for k, v in names.items()}
    room = Archive(base).nl
    pkg = lower_numbers(base, rebuild) if scene.startswith('WKENTU_JERSEY') else base

    def change(e, x):
        name = e['name'].split(b'\0')[0].decode('latin1')
        if name and key(name) == e['key']:
            e['key'], e['name'] = key(names[name]), names[name].encode('latin1').ljust(room, b'\0')
        if name in new:
            return to_xpr2(paint.dds(new[name]))
        if name in relief:
            return to_xpr2(relief[name])
        if x[:4] == b'40\r\n' and piece.get('widths') and piece.get('names'):
            return LETTERS + ''.join(f'{a}\r\n{b}\r\n' for a, b in piece['widths']).encode()
        if x[:3] != b'RSF':
            return None
        x = bytearray(swap.sub(lambda m: upper[m[1].decode('latin1').upper()].encode('latin1'), x))
        if piece.get('pads'):
            k = x.find(b'modColor\0')
            while k >= 0:
                struct.pack_into('>3f', x, k + 9, *(v / 255 for v in piece['pads']))
                k = x.find(b'modColor\0', k + 9)
        if piece.get('mask') and b'facemask_mat\0' in x:
            struct.pack_into('>3f', x, x.index(b'baseColor\0', x.rindex(b'facemask_mat\0')) + 10, *(v / 255 for v in piece['mask']))
        return bytes(x)
    return rebuild(pkg, change)


def _file(job):
    path, job = job
    data = make(job)
    with open(path + '.new', 'wb') as f:
        f.write(data)
    os.replace(path + '.new', path)


# ------------------------------------------------------------------ the uniform screen's lists
def parts(xml):
    """(whole text, its attributes, type, package) of the pieces in a list"""
    for m in re.finditer(r'(?s)[ \t]*<part ([^>]*)>(.*?)</part>[ \t]*\r?\n?', xml):
        kind, big = re.search(r'type="([^"]*)"', m[1]), re.search(r'<bigfile name="([^"]*)"', m[2])
        yield m[0], m[1], kind[1] if kind else '', big[1] if big else ''


def add_set(xml, name, like, wears, eol):
    """wears: kind -> text of a new piece, or the package of one that is in the list already. like: whose shoes, socks and gloves (and what else is missing) it has."""
    last = [m.end() for m in re.finditer(r'[^\n]*<officialType [^\n]*\n', xml)]
    at = last[-1] if last else xml.index('\n', xml.rindex('<partType')) + 1
    xml = xml[:at] + f'  <officialType name="{name}"/>{eol}' + xml[at:]
    own = f'<official name="{name}"/>'
    for kind in {k for _, _, k, _ in parts(xml)} | set(wears):
        x = wears.get(kind)
        if x and '<part ' in x:
            end = xml.rindex('</root>')
            xml = xml[:end] + x + xml[end:]
            continue
        for whole, _, k, big in list(parts(xml)):
            if k == kind and (big.lower() == x.lower() if x else f'<official name="{like}"/>' in whole):
                close = whole.rindex('</part>')
                xml = xml.replace(whole, whole[:close].rstrip(' \t') + f'    {own}{eol}  ' + whole[close:], 1)
                if x:
                    break                           # (else all of them: of two pairs of shoes for one uniform the game takes the last)
    return xml


def new_part(kind, name, scene, piece, old, names):
    """The text of a piece in the list: like the one it was drawn on, with its own files."""
    if old:
        x = re.sub(r'[ \t]*<official name="[^"]*"/>[ \t]*(\r?\n)?', '', old)
        for a, b in names.items():
            x = re.sub(rf'(?i)(?<=")({re.escape(a)})(?=")', b, x)
        x = re.sub(r'<bigfile name="[^"]*"', f'<bigfile name="{scene}_big"', x)
        x = re.sub(r'(<part [^>]*?\bname=")[^"]*"', lambda m: m[1] + name + '"', x, count=1)
        close = x.rindex('</part>')
        return x[:close].rstrip() + f'\r\n    <official name="{name}"/>\r\n  </part>\r\n'
    lines = [f'<bigfile name="{scene}_big"/>', f'<scene name="{scene}"/>']
    shade = ''
    if kind == 'jersey':
        light = looks_light(piece['art']) if piece.get('art') else sum(piece['fill']) > 450
        shade = f' shade="{"light" if light else "dark"}"'
        lines += [f'<kerningTable name="{scene}_NAME"/>', f'<fontColorTexture name="{scene}_NAME_DECAL"/>', f'<numberColorTexture name="{scene}_NUMS_DECAL"/>', '<nameScaleAtMin value="1.0"/>',
                  '<nameMinWidth value="0.6"/>', '<nameMaxWidth value="0.6"/>', '<numberSpacingOne value="0.3"/>', f'<uvSet value="{PLACE[0]}"/>']
    lines.append(f'<official name="{name}"/>')
    if kind == 'jersey':
        lines.append(f'<decalUV value="{PLACE[1]}"/>')
    return f'  <part name="{name}"{shade} type="{kind}">\r\n' + ''.join(f'    {x}\r\n' for x in lines) + '  </part>\r\n'


def plain(team, n):
    """The two uniforms of a new school that has none: home in its first colour, away in white."""
    c, white = [int(v) for v in team['c1']], [240, 240, 240]
    ink = white if .3 * c[0] + .59 * c[1] + .11 * c[2] < 150 else [26, 26, 26]
    piece = lambda fill, ink: dict(fill=fill, ink=ink)
    return [dict(name='Home', n=n, jersey=piece(c, ink), helmet=dict(piece(c, ink), mask=ink, pads=white), pants=piece(white, c)),
            dict(name='Away', n=n + 1, jersey=piece(white, c), helmet=dict(piece(white, c), mask=c, pads=white), pants=piece(c, ink))]


def _addons(folder):
    top = os.path.join(folder, 'dlc')
    return [os.path.join(d, f) for d, _, l in os.walk(top) for f in l] if os.path.isdir(top) else []


def put(ig, folder, library, codes):
    """All sets into qkl_fe2ig. ig: add_fcs.Source; library: the package of logos; codes: team id -> code."""
    from add_fcs import key
    from school_pack import School
    sets = {}
    for u in custom_teams.UNIFORMS:
        if u['team'] in codes:
            sets.setdefault(u['team'], []).append(u)
    high = max((u['n'] for u in custom_teams.UNIFORMS), default=0)
    for tid, t in custom_teams.NEW.items():
        if tid in codes and not {'Home', 'Away'} <= {u['name'] for u in sets.get(tid, ())}:
            have = {u['name'] for u in sets.get(tid, ())}
            sets[tid] = [u for u in plain(t, high + 1) if u['name'] not in have] + sets.get(tid, [])
            high += 2
        if tid in codes:                    # (the game's choice of uniforms begins with the first)
            sets[tid].sort(key=lambda u: ('Home', 'Away', u['name']).index(u['name']))
    if not sets:
        return
    os.makedirs(BUILT, exist_ok=True)
    addons = _addons(folder)

    def package(name):
        """(the package, whether every team can use it) A new one goes before the mod's; an add-on's file is only there for its own team."""
        k = key(name)
        if k in ig.by or k in ig.new:
            return ig.latest(k)
        path = next(p for p in addons if os.path.basename(p).upper() == name.upper() + '.AST')
        with open(path, 'rb') as f:
            return f.read()
    logos, wanted = {}, {l['logo'] for l_ in sets.values() for u in l_ for k in paint.KINDS for l in (u.get(k) or {}).get('logos', ())}
    from add_fcs import LOGO
    for e in Archive(library).ents:
        n = int.from_bytes(e['key'][:4], 'little')
        if e['key'][4:] == LOGO and n in wanted:
            x = library[e['off']:e['off'] + e['z']]
            pic = paint.picture(zlib.decompress(x) if e['flag'] & 1 else x)
            logos[n] = (pixels(pic), pic[1], pic[2])
    with open(__file__, 'rb') as f, open(paint.__file__, 'rb') as g:
        code = hashlib.sha256(f.read() + g.read()).digest()
    jobs, result, used = [], [], set()
    for tid, l in sets.items():
        k = key(codes[tid] + '_MIXANDMATCH')
        if tid in custom_teams.NEW:
            s = School.__new__(School)
            s.sets, s.looks, s.places = (), [('gloves', 'White', '', 'AIRFOR_GLOVES_2013_BLUE', ())], {}
            xml, like = s.uniform_list().decode('latin1'), None
            for q in ('generic_shoesx_whiwhi', 'generic_shoesx_whipri', 'generic_socksx_white', 'AIRFOR_GLOVES_2013_BLUE'):
                old = next(w for w, _, _, big in parts(xml) if big.lower() == q.lower() + '_big')
                first = [u['name'] for u in l if not u.get('gloves' if 'GLOVES' in q else 'shoes' if 'shoes' in q else 'socks')]
                xml = xml.replace(old, old.replace('  </part>', ''.join(f'    <official name="{n}"/>\r\n' for n in first) + '  </part>', 1), 1)
        else:
            xml = ig.latest(k).decode('latin1')
            types = re.findall(r'<officialType name="([^"]*)"', xml)
            if len(types) + len(l) > 32:
                raise ValueError(f'{codes[tid]}: {len(types)} uniforms and {len(l)} new ones, the game has room for 32')
            like = 'Home' if 'Home' in types else types[0]
        eol = '\r\n' if '\r\n' in xml else '\n'
        others = [open(p, encoding='latin1', newline='').read() for p in addons if os.path.basename(p).upper().startswith(codes[tid] + '_PACK') and p.lower().endswith('.xml')]
        known = {}
        for text in (xml, *others):
            for whole, _, kind, big in parts(text):
                known.setdefault((kind, big.upper()), whole)
        in_list = {(kind, big.upper()) for _, _, kind, big in parts(xml)}
        for u in l:
            u = dict(u, name=u['name'].replace('&', 'and'))       # (a list has no way to write it)
            name = u['name']
            for k2 in range(2, 99):
                if f'<officialType name="{name}"' not in xml:
                    break
                name = f"{u['name']} {k2}"
            wears = {}
            for kind in paint.KINDS:
                p = u.get(kind)
                if not p:
                    continue
                base = (p.get('base') or '').upper()
                if kind == 'shoes' and base:            # (as they are: their pictures differ from model to model)
                    p = dict(base=p['base'])
                if base and not any(p.get(q) for q in PAINTED) and (kind, base) in in_list:
                    wears[kind] = base
                    continue
                blank = ig.read(key(paint.BLANK[kind]['package'] + '_BIG'))
                old = known.get((kind, base), '')
                scene = re.search(r'<scene name="([^"]*)"', old)[1].upper() if old else base.removesuffix('_BIG') or paint.BLANK[kind]['package']
                src = package(base) if base else blank
                if kind == 'shoes' and not base:
                    blank = ig.read(key(paint.BLANK['gloves']['package'] + '_BIG'))
                to = new_name(scene, u['n'])
                if not base:
                    to = codes[tid] + to[6:]
                h = hashlib.sha256(code + repr((VERSION, kind, scene, to, u['n'], json.dumps(p, sort_keys=True))).encode() + hashlib.sha256(src).digest() + hashlib.sha256(blank).digest())
                for q in ('art', 'numbers', 'names', 'bumper'):
                    if p.get(q):
                        with open(custom_teams.picture(p[q]), 'rb') as f:
                            h.update(f.read())
                for q in p.get('logos', ()):
                    h.update(logos.get(q['logo'], (b'',))[0])
                path = os.path.join(BUILT, h.hexdigest()[:32] + '.pkg')
                used.add(os.path.basename(path))
                if not os.path.exists(path):
                    mine = {q['logo']: logos[q['logo']] for q in p.get('logos', ()) if q['logo'] in logos}
                    jobs.append((path, (kind, p, u['n'], src, blank, mine, scene, to)))
                result.append((to, path))
                wears[kind] = new_part(kind, name, to, p, old, renamed(files(src), scene, to, u['n']))
            xml = add_set(xml, name, like, wears, eol)
        if tid in custom_teams.NEW and not all(f'<officialType name="{q}"/>' in xml for q in ('Home', 'Away')):
            raise ValueError(f'{codes[tid]}: no home or away uniform')
        ig.put(k, xml.encode('latin1'), k if k in ig.by else key('D1AAMW_MIXANDMATCH'))
    if len(jobs) > 2:
        with concurrent.futures.ProcessPoolExecutor(max(1, min(6, (os.cpu_count() or 2) // 2))) as pool:
            list(pool.map(_file, jobs))
    else:
        for j in jobs:
            _file(j)
    like = key('WKENTU_PANTSX_2011_WHITE_BIG')
    for to, path in result:
        assert key(to + '_BIG') not in ig.by and key(to + '_BIG') not in ig.new, to
        with open(path, 'rb') as f:
            ig.put(key(to + '_BIG'), f.read(), like)
    for n in os.listdir(BUILT):         # what no uniform needs any more
        if n.endswith('.pkg') and n not in used:
            os.remove(os.path.join(BUILT, n))
    print(f'team editor: {sum(map(len, sets.values()))} uniforms for {len(sets)} schools, {len(jobs)} pieces painted, {len(result) - len(jobs)} kept from before')
