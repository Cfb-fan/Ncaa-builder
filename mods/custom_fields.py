"""Fields made with the team editor. Called by add_fcs.py when everything else is in place.

custom_teams.FIELDS: team id -> base (drawn on the school's own field; otherwise all of it is new), art (picture, 1024 x 2048), patches (grass over
old marks), logos (of the game's library, laid on top: number, size in yards, matrix). field_paint.py puts them together.
The pictures are kept in custom_built/ (they hold parts of the game: never in git).
"""
import hashlib
import json
import os
import zlib

import custom_teams
import field_paint
import uniform_paint
from build_mod import Archive
from custom_uniforms import BUILT, pixels, stamp


def _pictures(library, wanted):
    """Logos of the library: number -> (RGBA, width, height)"""
    from add_fcs import LOGO
    out = {}
    for e in Archive(library).ents:
        n = int.from_bytes(e['key'][:4], 'little')
        if e['key'][4:] == LOGO and n in wanted:
            x = library[e['off']:e['off'] + e['z']]
            pic = uniform_paint.picture(zlib.decompress(x) if e['flag'] & 1 else x)
            out[n] = pixels(pic), pic[1], pic[2]
    return out


def _entry(pkg):
    for e in Archive(pkg).ents:
        if e['name'].split(b'\0')[0].endswith(b'FIELD_COL'):
            x = pkg[e['off']:e['off'] + e['z']]
            return zlib.decompress(x) if e['flag'] & 1 else x


def put(ig, library, codes, fields_of, key, recode, rebuild):
    """codes: team id -> its code; fields_of: team id -> the code of the field its stadium asks for."""
    from school_pack import _fit
    os.makedirs(BUILT, exist_ok=True)
    todo, used, new = {k: v for k, v in custom_teams.FIELDS.items() if k in codes}, set(), 0
    logos = _pictures(library, {q['logo'] for f in todo.values() for q in f.get('logos', ())}) if todo else {}
    if todo:
        plain = ig.read(key(field_paint.PLAIN + '_FIELD_BIG'))
        code = b''
        for m in (field_paint, uniform_paint):
            with open(m.__file__, 'rb') as f:
                code += f.read()
        with open(__file__, 'rb') as f:
            code += f.read()
    for tid, f in todo.items():
        name = fields_of.get(tid) or codes[tid]
        marks = [q for q in f.get('logos', ()) if q['logo'] in logos]
        if len(marks) < len(f.get('logos', ())):
            print(f'{name}: a logo on its field is not in this game and was left out')
        k = key(name + '_FIELD_BIG')
        there = k in ig.by or k in ig.new
        if f.get('base') and not there:
            raise ValueError(f'{name}: no field to draw on')
        pkg = ig.latest(k) if there else recode(plain, field_paint.PLAIN, name)
        with open(custom_teams.picture(f['art']), 'rb') as g:
            art = g.read()
        old = _entry(pkg)
        h = hashlib.sha256(code + json.dumps([f.get('base'), f.get('patches'), marks]).encode() + art + old + _entry(plain))
        for q in marks:
            h.update(logos[q['logo']][0])
        path = os.path.join(BUILT, h.hexdigest()[:32] + '.fld')
        used.add(os.path.basename(path))
        if not os.path.exists(path):
            new += 1
            px, on = bytearray(uniform_paint.load(custom_teams.picture(f['art']), field_paint.WIDE, field_paint.HIGH)), uniform_paint.picture(old)
            for q in marks:
                stamp(px, field_paint.WIDE, field_paint.HIGH, logos[q['logo']], q['size'], q['m'])
            if on[1:3] != (field_paint.WIDE, field_paint.HIGH):
                raise ValueError(f'{name}: its field is a picture of another size')
            pic = field_paint.paint(on, bytes(px), field_paint.grain(uniform_paint.picture(_entry(plain))), f.get('patches', ()) if f.get('base') else ())
            with open(path + '.new', 'wb') as g:
                g.write(uniform_paint.dds(pic))
            os.replace(path + '.new', path)
        with open(path, 'rb') as g:
            dds = g.read()
        ig.put(k, rebuild(pkg, lambda e, d: _fit(dds, d) if e['name'].split(b'\0')[0].endswith(b'FIELD_COL') else None), k if k in ig.by else key(field_paint.PLAIN + '_FIELD_BIG'))
    for n in os.listdir(BUILT):
        if n.endswith('.fld') and n not in used:
            os.remove(os.path.join(BUILT, n))
    if todo:
        print(f'team editor: {len(todo)} fields, {new} painted')
