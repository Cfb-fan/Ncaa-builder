"""Mods a person has downloaded: what a file is, and how it gets into the game's folder. Used by build.py.

  a scorebug       qkl_patch.ast of a mod for the PS3 or the Xbox 360: as it is, in a .zip, .rar or .7z, or in an Xbox 360 update package
                   (tu...), also one that is in an archive. mods/build_mod.py makes an overlay for the disc's files out of it.
  Revamped         College Football Revamped V21 for Xbox 360: any of its six qkl_*.ast (the others are beside it) or an archive with them, and
                   its add-on packages "CFBR DLC - ..." in the same folder, a folder below, or in an archive there (DLC.rar)
  a score bar      qkl_fe2ig.ast of Revamped's set "New ESPN Scorebug" alone, for a Revamped with the old one
  uniforms         packs for Sam Houston, Kennesaw State and Houston: any of their files or zips, known by what is in them (mods/packs.py)

Nothing of these mods is in this repository. The downloads themselves are only read.
"""
import os
import re
import shutil
import struct
import subprocess
import sys
import zlib

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'mods'))
import build_mod  # noqa: E402
import install_cfbr  # noqa: E402
import packs  # noqa: E402
from stfs import Stfs  # noqa: E402

TAR = os.path.join(os.environ.get('WINDIR', 'C:\\Windows'), 'System32', 'tar.exe')
PATCH = 'qkl_patch.ast'
# scorebugs we know by the size of their qkl_patch.ast: folder, name in the launcher
KNOWN = {523468550: ('cbs', 'CBS (Xbox buttons)'), 525341501: ('espn_scorebug', 'ESPN 2018-19'), 12385490: ('fox2020', 'FOX 2020-22')}
# Revamped V21; qkl_fe2ig comes with the old or the new scorebug
REVAMPED = {'qkl_boot.ast': [79766082], 'qkl_cache.ast': [469479416], 'qkl_fe2ig.ast': [3326152602, 3326220376], 'qkl_interface.ast': [369267061],
            'qkl_misc.ast': [236731112], 'qkl_stream.ast': [1463069515]}
FOLDER, NAME = 'cfbr', 'College Football Revamped V21'
ADDONS = 'CFBR DLC - FCS Teams'          # one of its add-on packages, and one the 2026 season needs
NEW_BAR = 3326220376                    # qkl_fe2ig.ast with the new scorebug
PACKS = {'sam_houston_src': 'Sam Houston uniforms', 'kennesaw_src': 'Kennesaw State uniforms', 'houston': 'Houston uniforms'}
KNOWS = 'It knows College Football Revamped V21 for Xbox 360, scorebugs that come as a qkl_patch.ast, and the uniform packs its README lists.'


class Unknown(Exception):
    """Something the person can read and act on."""


def magic(path):
    with open(path, 'rb') as f:
        m = f.read(4)
    return 'archive' if m[:2] == b'PK' or m == b'Rar!' or m == b'7z\xbc\xaf' else 'package' if m in (b'LIVE', b'PIRS', b'CON ') else 'files' if m == b'BGFA' else ''


def listing(archive):
    """Size and name of an archive's files, with the tar that comes with Windows."""
    r = subprocess.run([TAR, '-tvf', archive], capture_output=True, stdin=subprocess.DEVNULL, creationflags=0x08000000)
    out = re.findall(r'^-\S*\s+\d+\s+\S+\s+\S+\s+(\d+)\s+\S+\s+\S+\s+\S+\s(.*?)\r?$', r.stdout.decode('utf-8', 'replace'), re.M)
    if r.returncode and not out:
        raise Unknown('%s can\'t be opened here. Unpack it with another program and choose the file in it.' % os.path.basename(archive))
    return [(int(n), name) for n, name in out]


def take(archive, name, to):
    """One file of an archive."""
    with open(to, 'wb') as f:
        r = subprocess.run([TAR, '-xOf', archive, re.sub(r'([\\*?\[\]])', r'\\\1', name)], stdout=f, stderr=subprocess.PIPE, stdin=subprocess.DEVNULL, creationflags=0x08000000)
    if r.returncode or not os.path.getsize(to):
        raise Unknown('%s could not be unpacked: %s' % (os.path.basename(archive), r.stderr.decode('utf-8', 'replace').strip()[:200]))


def unpack(archive, to):
    os.makedirs(to)
    r = subprocess.run([TAR, '-xf', archive, '-C', to], capture_output=True, stdin=subprocess.DEVNULL, creationflags=0x08000000)
    if r.returncode:
        raise Unknown('%s could not be unpacked: %s' % (os.path.basename(archive), r.stderr.decode('utf-8', 'replace').strip()[:200]))


def base(name):
    return name.replace('\\', '/').rsplit('/', 1)[-1].lower()


class Scorebug:
    weight = 25

    def __init__(self, size, title, get):
        self.folder, self.name = KNOWN.get(size) or (re.sub('[^a-z0-9]+', '_', title.lower()).strip('_') or 'scorebug', title)
        self.get = get                  # function: path for the file -> path where it is

    def add(self, b, work, show):
        show(0, 'unpacking')
        patch = self.get(os.path.join(work, PATCH))
        show(.4, '')
        to = os.path.join(b.game, 'ncaa14_data', 'mods', self.folder)
        new = os.path.join(work, 'new')
        try:
            n = build_mod.build(b.state['iso'], patch, new)
        except (ValueError, IndexError) as e:
            raise Unknown('%s has a file this builder can\'t read (%s).' % (self.name, e))
        if not n:
            raise Unknown('There is no scorebug in %s.' % self.name)
        with open(os.path.join(new, 'mod.txt'), 'w', encoding='utf-8') as f:
            f.write(self.name + '\n')
        os.makedirs(to, exist_ok=True)
        if any(x.lower().endswith('.ast') for x in os.listdir(to)):
            raise Unknown('There is another mod in %s.' % to)
        for n in os.listdir(new):
            os.replace(os.path.join(new, n), os.path.join(to, n))


class Revamped:
    weight, folder, name = 40, FOLDER, NAME

    def __init__(self, folder=None, archive=None):
        self.source, self.archive = folder, archive

    def add(self, b, work, show):
        if self.archive:
            show(0, 'unpacking, this takes a while')
            unpack(self.archive, os.path.join(work, 'mod'))
            self.source = next(at for at, _, names in os.walk(os.path.join(work, 'mod')) if set(REVAMPED) <= {n.lower() for n in names})
        check(self.source)
        show(.1, 'its add-on packages')
        addons = self.addons(self.source, work) or self.archive and self.addons(os.path.join(work, 'mod'), work)
        if not addons:
            raise Unknown('Revamped\'s add-on packages ("CFBR DLC - ...") are missing. They come with the mod as DLC.rar; put it into the folder of qkl_boot.ast and try again.')
        same = os.stat(self.source).st_dev == os.stat(b.root).st_dev
        free, need = shutil.disk_usage(b.root).free, 5e9 if same else 11e9
        if free < need:
            raise Unknown('There are only %.1f GB free on the game\'s drive; Revamped needs %d GB.' % (free / 1e9, need / 1e9))
        show(.3, '')
        to = os.path.join(b.game, 'ncaa14_data', 'mods', FOLDER)
        try:
            install_cfbr.main(self.source, addons, to)
        except (SystemExit, ValueError, IndexError) as e:       # (a file that isn't whole)
            raise Unknown('A file of Revamped is damaged. Download the mod again. (%s)' % e)

    @staticmethod
    def addons(folder, work):
        """The folder with the packages, unpacked if they are in an archive."""
        for at, folders, names in os.walk(folder):
            if at.count(os.sep) - folder.count(os.sep) > 3:
                folders.clear()
            if ADDONS in names and magic(os.path.join(at, ADDONS)) == 'package':
                return at
        for n in sorted(os.listdir(folder)):
            p = os.path.join(folder, n)
            if os.path.isfile(p) and magic(p) == 'archive' and any(x.rsplit('/', 1)[-1] == ADDONS for _, x in listing(p)):
                unpack(p, os.path.join(work, 'dlc'))
                return Revamped.addons(os.path.join(work, 'dlc'), work)
        return None


class NewBar:
    """The in-match screens of the set with the new scorebug, for add_fcs.py."""
    weight, folder, name = 5, 'cfbr_scorebug_src', 'Revamped\'s new ESPN score bar'

    def __init__(self, path):
        self.path = path

    def add(self, b, work, show):
        from add_fcs import INGAME, Source
        try:
            data = Source(*os.path.split(self.path)).read(INGAME)
        except (KeyError, ValueError, IndexError, struct.error, zlib.error):
            data = b''
        if data[:4] != b'BGFA':
            raise Unknown('%s is damaged. Download it again.' % self.path)
        packs.put(os.path.join(b.packs, self.folder, 'ingame.pkg'), data)


class Uniforms:
    weight = 5

    def __init__(self, pack, files):
        self.folder, self.name, self.files = pack, PACKS[pack], files

    def add(self, b, work, show):
        for name, data in self.files.items():
            packs.put(os.path.join(b.packs, self.folder, name), data)
        if n := len(packs.missing(b.packs, self.folder)):
            self.name += ' (not used yet: %d of its %d files are in another download)' % (n, len(packs.PICKED[self.folder]))


def check(folder):
    have = {n.lower(): os.path.getsize(os.path.join(folder, n)) for n in os.listdir(folder) if n.lower() in REVAMPED}
    missing = sorted(set(REVAMPED) - set(have))
    if missing:
        raise Unknown('In %s there is no %s. All six qkl_*.ast files of Revamped have to be in one folder.' % (folder, ', '.join(missing)))
    other = sorted(n for n, size in have.items() if size not in REVAMPED[n])
    if other:
        raise Unknown('%s in %s is not the one of College Football Revamped V21 for Xbox 360, the version this builder knows.' % (other[0], folder))


def title(path):
    """A name for the launcher's list out of a file's."""
    name = os.path.basename(path)
    if base(name) == PATCH:
        name = os.path.basename(os.path.dirname(path))
    name = re.sub(r'(?i)\.(zip|rar|7z|ast)$|[_-]?qkl[_-]patch', '', name)
    name = re.sub(r'[\s_]+', ' ', name).strip()[:40] or 'Scorebug'
    return name.upper() if len(name) < 5 else name


def package(path, before=None):
    """A scorebug in an Xbox 360 package. before: unpacks the package itself first."""
    def get(to):
        p = before(to + '.package') if before else path
        s = Stfs(p)
        with open(to, 'wb') as f:
            f.write(s.read(next(x for x in s.files if base(x['name']) == PATCH)))
        return to
    return get


def identify(path, work):
    """What a chosen file is: a list, a zip can hold the uniforms of several schools."""
    if os.path.isfile(path) and (found := packs.collect(path)):
        return [Uniforms(p, {n: data for (q, n), data in found.items() if q == p}) for p in PACKS if any(q == p for q, _ in found)]
    return [_mod(path, work)]


def _mod(path, work):
    name = os.path.basename(path)
    if not os.path.isfile(path):
        raise Unknown('There is no file %s.' % path)
    kind = magic(path)
    if kind == 'files' and name.lower() in REVAMPED:
        if os.path.getsize(path) == NEW_BAR and not {n.lower() for n in os.listdir(os.path.dirname(path))} >= set(REVAMPED):
            return NewBar(path)
        check(os.path.dirname(path))
        return Revamped(folder=os.path.dirname(path))
    if kind == 'files' and 'patch' in name.lower():
        return Scorebug(os.path.getsize(path), title(path), lambda to: path)
    if kind == 'package':
        f = next((x for x in Stfs(path).files if base(x['name']) == PATCH), None)
        if f:
            return Scorebug(f['size'], title(path), package(path))
        if 'DLC' in name:
            raise Unknown('%s belongs to College Football Revamped. Choose qkl_boot.ast in its folder; the add-ons are found by themselves.' % name)
    if kind == 'archive':
        files = listing(path)
        patches = [(size, n) for size, n in files if base(n) == PATCH]
        if patches:
            size, n = patches[0]

            def get(to):
                take(path, n, to)
                return to
            return Scorebug(size, title(path), get)
        if set(REVAMPED) <= {base(n) for _, n in files}:
            return Revamped(archive=path)
        if any(ADDONS in n for _, n in files):
            raise Unknown('%s belongs to College Football Revamped. Choose qkl_boot.ast in its folder; the add-ons are found by themselves.' % name)
        for size, n in files:               # an Xbox 360 update package: tu00000002_00000000
            if base(n).startswith('tu') and '.' not in base(n):
                p = os.path.join(work, 'look')
                take(path, n, p)
                f = magic(p) == 'package' and next((x for x in Stfs(p).files if base(x['name']) == PATCH), None)
                if f:
                    def before(to, n=n):
                        take(path, n, to)
                        return to
                    return Scorebug(f['size'], title(path), package(None, before))
    raise Unknown('%s is not a mod this builder knows. %s' % (name, KNOWS))
