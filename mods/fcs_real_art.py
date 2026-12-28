"""Uniforms and logos for the schools of mods/fcs_real.py: turns PS3 packages into Xbox 360 ones, in mods/fcs_real_src.

usage: python mods/fcs_real_art.py <folder of the mod, as add_fcs.py's> <folder of the PS3 mod's files> [<codes>]

That folder: u/<name>.ast (uniform packages), logo/<id in the PS3 mod>.dds, pick.json (id -> helmet, jersey, pants: home, away) and
lists.json (id -> its uniform lists). The packages came out of parts of the release of ericfox5/fcs-mod-companion, by the table in its
installer. Both consoles use the same scene files, so a package keeps everything but its textures. What the PS3 mod takes from the PS3 disc
is missing: relief maps come from the same scene of our own game, and helmets' flat areas are filled in (checked by the file's checksum).
"""
import json
import os
import re
import struct
import sys
import zlib
from concurrent.futures import ProcessPoolExecutor

import fcs_real as real
import fcs_schools as fcs
import fcs_schools_art as paint
from add_fcs import Source, key, rebuild
from build_mod import Archive
from xpr2 import dds_info, to_xpr2

BLOCK = {'DXT1': 8, 'DXT3': 16, 'DXT5': 16}
GONE = b'GONE'
PS3_TEXTURE = bytes.fromhex('5433236c')
# end of a file's name: most pixels (what the game's own files have at most, or nearly all of them)
MOST = {'HELMET': 1024 * 512, 'PANTSBAKED_NORM': 1024 * 512, 'PANTSBAKED_COL': 2048 * 1024, 'RIDDELLBAKED_COL': 512 * 512}


def mend(raw):
    """A packed file with a hole of zeros: filled where it is a repeated pattern of five bytes; None if that is not it."""
    if raw[0] == 0 and raw[1:2] == b'\x9c':
        raw = b'\x78' + raw[1:]
        try:
            zlib.decompress(raw)
            return raw
        except zlib.error:
            return None
    s = raw.find(bytes(200))
    if s < 0:
        return None
    t = s
    while t < len(raw) and raw[t] == 0:
        t += 1
    for i in range(40):
        pat = raw[t + i:t + i + 5]
        x = raw[:s] + (pat * ((t - s) // 5 + 2))[-(t - s):] + raw[t:] if pat else raw
        try:
            zlib.decompress(x)      # checks the sum over the whole file
            return x
        except zlib.error:
            pass
    return None


def sound(d):
    p = 16
    while p < len(d) - 16 and p % 16 == 0 and d[p:p + 4].isalpha():
        p += max(16, struct.unpack_from('>I', d, p + 8)[0])
    return p in (len(d) - 16, len(d)) and p % 16 == 0


def square(d):
    """A scene is a chain of blocks (name, version, size, header size). Where the mod's author changed texture names, the text block is
    not a multiple of 16 any more, so the rest is read from the wrong place."""
    if sound(d):
        return None
    text = d.index(b'TEXT')
    end = d.index(b'SHDR', text)
    block = d[text:end].ljust((end - text + 15) & ~15, b'\0')
    d = d[:text + 8] + struct.pack('>I', len(block)) + block[12:] + d[end:]
    assert sound(d)
    return d


def scene(d):
    d = re.sub(rb'(?s)..?[fF]:[\\/]NCAA[\x20-\x7e]*', b'@', d)
    return d[d.index(b'TEXT'):]


def files(pkg):
    out = {}
    for e in Archive(pkg).ents:
        x = pkg[e['off']:e['off'] + e['z']]
        out[e['name'].split(b'\0')[0].decode('latin1')] = zlib.decompress(x) if e['flag'] & 1 else x
    return out


def stand_ins(folder):
    """Relief maps of the game's own uniforms: (kind, scene, file)."""
    ig, out = Source(folder, 'qkl_fe2ig.ast'), []
    for name in ('TROYST_JERSEY_2007_RED', 'D1AANW_JERSEY_2007_GREEN', 'ARKSTX_PANTSX_2013_BLACK', 'FIUXXX_PANTSX_2013_BLUE', 'WKENTU_PANTSX_2011_WHITE'):
        f = files(ig.read(key(name + '_BIG')))
        out.append((name[7:12], scene(f[name]), next(v for k, v in f.items() if k.endswith('BAKED_NORM'))))
    metal = files(ig.read(key('NOTDAM_HELMET_2012_GOLD2_BIG')))['NOTDAM_METALLICPATTERN_NORM']
    return out, metal, files(ig.read(key('WKENTU_JERSEY_2009_RED_BIG')))['WKENTU_JERSEY_2009_RED_NAME']


def small(d, most):
    kind, w, h, mips, off, _ = dds_info(d)
    while w * h > most and mips > 1:
        off += (w // 4) * (h // 4) * BLOCK[kind]
        w, h, mips = w // 2, h // 2, mips - 1
    head = bytearray(b'DDS ' + d[4:128])
    struct.pack_into('<2I', head, 12, h, w)
    struct.pack_into('<I', head, 28, 1)
    return bytes(head) + d[off:off + (w // 4) * (h // 4) * BLOCK[kind]]


def convert(job):
    path, name, (norms, metal, kerning) = job
    with open(path, 'rb') as f:
        pkg = bytearray(f.read())
    notes, own = [], None
    for e in Archive(bytes(pkg)).ents:
        raw, n = bytes(pkg[e['off']:e['off'] + e['z']]), e['name'].split(b'\0')[0].decode('latin1')
        if not e['flag'] & 1:
            continue
        try:
            x = zlib.decompress(raw)
            own = x if x[:4] == b'RSF\0' else own
            continue
        except zlib.error:
            new = mend(raw)
        notes.append(n + (' mended' if new else ' replaced'))
        new = new or zlib.compress(GONE)
        assert len(new) <= len(raw)
        pkg[e['off']:e['off'] + e['z']] = new.ljust(len(raw), b'\0')

    def change(e, d):
        if d[:4] == b'RSF\0' and d[20:24] == b'\0\1\0\0':
            return square(d)
        n = e['name'].split(b'\0')[0].decode('latin1')
        if d == GONE:
            if n.endswith('METALLICPATTERN_NORM'):
                return metal
            if n.endswith('_NAME'):
                return kerning
            assert n.endswith('BAKED_NORM'), n
            mine = scene(own)
            far = lambda s: abs(len(s) - len(mine)) * 1000 + sum(a != b for a, b in zip(s, mine))
            return min((x for x in norms if x[0] == n[7:12]), key=lambda x: far(x[1]))[2]
        if d[:4] not in (b'DDS ', b'p3R\x02'):
            return None
        most = next((v for k, v in reversed(MOST.items()) if n.endswith(k) or k == 'HELMET' and 'HELMET' in n), 1 << 30)
        return to_xpr2(small(d, most))
    out = rebuild(bytes(pkg), change)
    toc = Archive(out)                              # its list of file types: textures are .XPR here, and the game waits forever for others
    n = toc.pre.count(PS3_TEXTURE)
    assert n == 1 and out[toc.toc_off:toc.toc_off + len(toc.pre)] == toc.pre
    out = out[:toc.toc_off] + toc.pre.replace(PS3_TEXTURE, b'RPX.') + out[toc.toc_off + len(toc.pre):]
    with open(os.path.join(real.SRC, name + '_BIG.ast'), 'wb') as f:
        f.write(out)
    return name, notes


def main(folder, ps3, only=None):
    os.makedirs(real.SRC, exist_ok=True)
    given = os.path.join(ps3, 'uniforms.json')          # (packs.py's folder: chosen already)
    if os.path.exists(given):
        with open(given) as f:
            given, lists = json.load(f), {}
        pick = {str(x[9]): given[x[0]] for x in real.TABLE if x[0] in given}
    else:
        pick, lists = (json.load(open(os.path.join(ps3, n + '.json'))) for n in ('pick', 'lists'))
    rows = [x for x in real.TABLE if not only or x[0] in only]
    uniforms, jobs = {}, {}
    for n, x in enumerate(real.TABLE):
        with open(os.path.join(ps3, 'logo', f'{x[9]}.dds'), 'rb') as f, open(os.path.join(real.SRC, f'logo_{real.FIRST_LOGO + n}.dds'), 'wb') as g:
            g.write(small(f.read(), 512 * 512))
        if x[0] in real.PAINTED:
            continue
        u = uniforms[x[0]] = {'places': {}, **pick[str(x[9])]}
        for text in (t for _, t in lists.get(str(x[9]), ())):
            for body in re.findall(r'<part name="[^"]*"[^>]*type="jersey"[^>]*>(.*?)</part>', text, re.S):
                name = re.sub('(?i)_big$', '', re.search('<bigfile name="([^"]*)"', body)[1]).upper()
                uv, at = re.search('<uvSet value="([^"]*)"', body), re.search('<decalUV value="([^"]*)"', body)
                if name in u['jersey'] and uv:
                    u['places'][name] = uv[1], at[1] if at else '-0.1470000595,0.2349994332,0.08399994671,0.03699989244'
        for j in u['jersey']:           # (Morehead State has no list: the place most of these jerseys have)
            u['places'].setdefault(j, ('1', '-0.1470000595,0.2349994332,0.08399994671,0.03699989244'))
        if x in rows:
            jobs.update({p: os.path.join(ps3, 'u', p + '.ast') for k in ('helmet', 'jersey', 'pants') for p in u[k]})
    spare = stand_ins(folder)
    helmet = 'WCUXXX_HELMET_2023_CATSX'
    jobs[helmet] = os.path.join(ps3, 'u', helmet + '.ast')
    with ProcessPoolExecutor(6) as pool:
        for n, notes in pool.map(convert, [(p, n, spare) for n, p in jobs.items()], chunksize=4):
            if notes:
                print(n, notes, flush=True)
    # the two without: painted as the schools of fcs_schools.py are
    for n, x in enumerate(real.TABLE):
        if x[0] in real.PAINTED:
            painted = (x[0], x[1], x[2], x[3], x[4], real.FIRST_LOGO + n, x[5], x[6], '', x[8], *real.PAINTED[x[0]])
            fcs.SRC, keep = real.SRC, (fcs.SRC, fcs.TABLE, fcs.PACKS)
            fcs.TABLE = [painted]
            fcs.PACKS = {0: fcs.Fcs(0, x[0])}
            with open(os.path.join(real.SRC, f'logo_{real.FIRST_LOGO + n}.dds'), 'rb') as f:
                paint.BASE = paint.base(folder)
                paint.school((folder, x[0], f.read()))
            home, away, hat, light, dark = fcs.PACKS[0].copies
            if x[0] == 'WCUXXX':        # its real helmet: the pictures only, the scene is damaged and crashes the game
                there, mine = (os.path.join(real.SRC, h + '_BIG.ast') for h in (helmet, hat))
                with open(there, 'rb') as f:
                    skins = {k.rsplit('_HELMET', 1)[1]: v for k, v in files(f.read()).items() if k.endswith('BAKED_COL')}
                with open(mine, 'rb') as f:
                    pkg = f.read()
                assert len(skins) == 2 and all(any(k.endswith('_HELMET' + s) for k in files(pkg)) for s in skins)
                pkg = rebuild(pkg, lambda e, d: skins.get(e['name'].split(b'\0')[0].decode('latin1').rpartition('_HELMET')[2]))
                with open(mine, 'wb') as f:
                    f.write(pkg)
                os.remove(there)
            uniforms[x[0]] = dict(helmet=[hat] * 2, jersey=[home, away], pants=[light, dark], places={})
            fcs.SRC, fcs.TABLE, fcs.PACKS = keep
    with open(os.path.join(real.SRC, 'uniforms.json'), 'w') as f:
        json.dump(uniforms, f, indent=1)
    print(len(jobs), 'packages')


if __name__ == '__main__':
    main(*sys.argv[1:3], *[a.split(',') for a in sys.argv[3:]])
