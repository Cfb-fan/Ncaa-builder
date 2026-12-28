"""Other people's uniforms and pictures for the 2026 season. None of them are in git: each person gets them from where their makers put them.

Fetched by the builder itself, from the makers' own release pages on GitHub:
  fcs_real        uniforms and logos of 70 FCS schools: github.com/ericfox5/fcs-mod-companion. fcs_uniforms.json says where in its release files
                  each one lies, so only those pieces are read
  dynasty_tool    the bracket's look and three logos: the NCAA 14 Dynasty Tool, github.com/Bowersrd/NCAA14DynastyToolRelease

From this project's own release (build.py, EXTRAS): pictures, shots of nine stadiums for the menus, taken in the game.

Downloads a person has and chooses with "Add mods..." (packs.json: the files used, known by their contents, whatever they are called):
  sam_houston_src, kennesaw_src, houston, and cfbr_scorebug_src (cfbr_scorebug.py)

They lie in a folder of their own, NCAA_PACKS. lay_out() puts them where the season's scripts look (NCAA_ART). Without a pack there is a
painted stand-in; without NCAA_PACKS (the maker's own computer, where the *_src folders are filled by hand) nothing here does anything.
"""
import hashlib
import io
import json
import os
import re
import shutil
import struct
import subprocess
import time
import urllib.error
import urllib.request
import zipfile
import zlib
from concurrent.futures import ThreadPoolExecutor, as_completed

HERE = os.path.dirname(os.path.abspath(__file__))
FOLDER = os.environ.get('NCAA_PACKS')
DONE = 'done.txt'
with open(os.path.join(HERE, 'packs.json'), encoding='utf-8') as _f:
    PICKED = json.load(_f)                      # pack: {file: [bytes, fingerprint]}
SIZES = {n for files in PICKED.values() for n, _ in files.values()}
BAR = {'cfbr_scorebug_src': ['ingame.pkg']}     # Revamped's new ESPN score bar, out of its own download
MOST_NESTED = 300_000_000                       # an archive in an archive is opened up to this size

FCS_RELEASE = 'https://github.com/ericfox5/fcs-mod-companion/releases/download/'
TOOL = ('https://github.com/Bowersrd/NCAA14DynastyToolRelease/releases/download/v2.2.1/NCAA.14.Dynasty.Tool.v2.2.1.zip', 227700671,
        'a384e17c190b4ab7f6973d6a80f8c5c3872274712e50158bffface937311ed69')
TOOL_FILES = [('fonts', 'medium-cond--fonts.ttf')] + [('imgs', n) for n in (
    'playoff_background_2_step4--twelve.png', 'scoreplate--playoffs.png', 'champions--playoffs.png', 'cfb_playoff--playoffs.png',
    '15--bowl12.png', '16--bowl12.png', '29--bowl12.png', '31--bowl12.png', '32--bowl12.png', '36--bowl12.png',
    '200--team.png', '203--team.png', '211--team.png')]


def sha(data):
    return hashlib.sha256(data).hexdigest()


def files_of(name):
    return [*PICKED.get(name, BAR.get(name, [DONE]))]


def missing(folder, name):
    return [n for n in files_of(name) if not os.path.exists(os.path.join(folder, name, n))]


def pack(name):
    """The folder of a pack that is whole; None: there is none."""
    return os.path.join(FOLDER, name) if FOLDER and not missing(FOLDER, name) else None


def put(path, data):
    """A file that is there whole or not at all."""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path + '.new', 'wb') as f:
        f.write(data)
    os.replace(path + '.new', path)


def lay_out(art):
    """The packs that are pictures and packages for a school, in the place of the painted ones."""
    for name in ('sam_houston_src', 'kennesaw_src', *BAR):
        if there := pack(name):
            to = os.path.join(art, name)
            shutil.rmtree(to, ignore_errors=True)       # (the painted ones have the same names in part)
            shutil.copytree(there, to)
    shots = pack('pictures')
    for n in os.listdir(shots) if shots else ():
        school = n[:-4] + '_src'
        if n.endswith('.dds') and (school not in PICKED or pack(school)):
            os.makedirs(os.path.join(art, school), exist_ok=True)
            shutil.copyfile(os.path.join(shots, n), os.path.join(art, school, 'menu_picture.dds'))


# --- the two from GitHub ----------------------------------------------------------------------------------------------------
def _piece(url, first, n):
    for attempt in range(4):
        try:
            q = urllib.request.Request(url, headers={'Range': f'bytes={first}-{first + n - 1}', 'User-Agent': 'ncaa-builder'})
            with urllib.request.urlopen(q, timeout=60) as r:
                if r.status != 206:
                    raise OSError('no part of the file, but all of it')
                data = r.read()
            if len(data) != n:
                raise OSError('the connection was cut')
            return data
        except urllib.error.HTTPError as e:
            if e.code in (403, 404, 410, 451) or attempt == 3:
                raise
        except OSError:
            if attempt == 3:
                raise
        time.sleep(2 + 3 * attempt)


def fcs(folder, show):
    """Uniforms and logos of the 70 schools. What is there already isn't read again. OSError: they can't be had (now)."""
    to = os.path.join(folder, 'fcs_real')
    with open(os.path.join(HERE, 'fcs_uniforms.json'), encoding='utf-8') as f:
        index = json.load(f)
    todo, rows = {}, []
    for name, (good, pieces, *packed) in index['files'].items():
        path = os.path.join(to, *name.split('/'))
        if os.path.exists(path):
            continue
        todo[name] = [good, bool(packed), [b'' if p >= 0 else bytes(n) for p, _, n in pieces], sum(p >= 0 for p, _, _ in pieces)]
        rows += [(p, at, n, name, k) for k, (p, at, n) in enumerate(pieces) if p >= 0]
    jobs = []                                   # neighbours in one go, about 6 MB each: part, from, to, rows
    for r in sorted(rows):
        p, at, n = r[:3]
        if jobs and jobs[-1][0] == p and at - jobs[-1][2] < 200_000 and at + n - jobs[-1][1] < 6_000_000:
            jobs[-1][2] = max(jobs[-1][2], at + n)
            jobs[-1][3].append(r)
        else:
            jobs.append([p, at, at + n, [r]])
    total, got = sum(b - a for _, a, b, _ in jobs) or 1, 0
    pool = ThreadPoolExecutor(6)
    try:
        running = {pool.submit(_piece, FCS_RELEASE + index['parts'][p], a, b - a): (a, b, rs) for p, a, b, rs in jobs}
        for done in as_completed(running):
            data, (a, b, rs) = done.result(), running.pop(done)
            for _, at, n, name, k in rs:
                f = todo[name]
                f[2][k] = data[at - a:at - a + n]
                f[3] -= 1
                if not f[3]:
                    whole = b''.join(f[2])
                    try:
                        whole = zlib.decompress(whole) if f[1] else whole
                    except zlib.error:
                        whole = b''
                    if sha(whole) != f[0]:
                        raise OSError('%s has changed' % name)
                    put(os.path.join(to, *name.split('/')), whole)
                    todo[name] = None
            got += b - a
            show(got / total, '%d of %d MB' % (got >> 20, total >> 20))
    finally:
        pool.shutdown(cancel_futures=True)
    put(os.path.join(to, 'uniforms.json'), json.dumps(index['uniforms']).encode())
    put(os.path.join(to, DONE), b'')


def dynasty_tool(folder, archive, work, tar):
    """The pictures out of the tool's download. Its installer isn't started: the files are in a 7z inside it, those in the asar of a web app."""
    with zipfile.ZipFile(archive) as z:
        setup = z.read(max(z.infolist(), key=lambda i: i.file_size))
    at = setup.index(b'7z\xbc\xaf\x27\x1c')
    size = 32 + sum(struct.unpack_from('<QQ', setup, at + 12))
    inner = os.path.join(work, 'tool.7z')
    put(inner, setup[at:at + size])
    del setup
    subprocess.run([tar, '-xf', inner, '-C', work, 'resources/app.asar'], check=True, capture_output=True, stdin=subprocess.DEVNULL, creationflags=0x08000000)
    os.remove(inner)
    asar = os.path.join(work, 'resources', 'app.asar')
    for part, name in TOOL_FILES:
        put(os.path.join(folder, 'dynasty_tool', part, name), tool_file(asar, part, name))
    shutil.rmtree(os.path.dirname(asar))
    put(os.path.join(folder, 'dynasty_tool', DONE), b'')


def tool_file(tool, part, name):
    """A file of the Dynasty Tool. tool: its app.asar, or the folder dynasty_tool() made."""
    if os.path.isdir(tool):
        with open(os.path.join(tool, part, name), 'rb') as f:
            return f.read()
    with open(tool, 'rb') as f:
        a = struct.unpack('<4I', f.read(16))
        e = json.loads(f.read(a[3]))['files']['dist']['files']['electron']['files'][part]['files'][name]
        f.seek(8 + a[1] + int(e['offset']))
        return f.read(e['size'])


# --- those a person chooses -------------------------------------------------------------------------------------------------
def _known(data):
    good = sha(data)
    return [(p, n) for p, files in PICKED.items() for n, (_, s) in files.items() if s == good]


def look(path):
    """The files of packs in an archive, or this file itself: (pack, name) -> contents."""
    out = {}

    def archive(f):
        with zipfile.ZipFile(f) as z:
            for i in z.infolist():
                if i.file_size in SIZES:
                    data = z.read(i)
                    out.update({k: data for k in _known(data)})
                elif re.search(r'(?i)\.zip$', i.filename) and i.file_size < MOST_NESTED:
                    archive(io.BytesIO(z.read(i)))
    try:
        if zipfile.is_zipfile(path):
            archive(path)
        elif os.path.getsize(path) in SIZES:
            with open(path, 'rb') as f:
                data = f.read()
            out.update({k: data for k in _known(data)})
    except (OSError, zipfile.BadZipFile, zlib.error, NotImplementedError, RuntimeError):    # (cut off, or locked with a password)
        pass
    return out


def collect(path):
    """look(), and what lies beside the file of the same packs: they come in several downloads."""
    out = look(path)
    packs, folder = {p for p, _ in out}, os.path.dirname(os.path.abspath(path))
    want = {(p, n) for p in packs for n in PICKED[p]}
    for n in sorted(os.listdir(folder)) if want - set(out) else ():
        p = os.path.join(folder, n)
        if os.path.isfile(p) and (os.path.getsize(p) in SIZES or n.lower().endswith('.zip') and os.path.getsize(p) < MOST_NESTED):
            out.update({k: v for k, v in look(p).items() if k in want and k not in out})
            if not want - set(out):
                break
    return out
