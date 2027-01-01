"""NCAA Builder: makes the Windows version of NCAA Football 14 out of a person's own disc image.

  python build.py --root FOLDER --iso IMAGE     build, or rebuild what has changed since the last time
  python build.py --root FOLDER --check         is there a newer version than this one?
  python build.py --root FOLDER --update        get it and build it
  python build.py --root FOLDER --add FILE ...  put mods the person has downloaded into the game (addmods.py)

FOLDER\\game    the game: launcher, exe, saves, mods
FOLDER\\online  the league server
FOLDER\\build   everything the building needs: tools, this source, generated code, log.txt

Nothing from the disc is in this repository. The game's program is read out of the image, translated to C++ on this computer
and compiled here. The rest of the disc stays in the image, which the game reads while it runs.

Lines that start with @ are for the window (builder.cpp):
  @p PERMILLE TEXT    @error TEXT    @new VERSION|NOTES    @latest VERSION    @done VERSION    @added NAME|NAME
"""
import argparse
import ctypes
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time
import urllib.error
import urllib.request
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
SOURCE = os.path.dirname(HERE)
sys.path[:0] = [HERE, os.path.join(SOURCE, 'tools')]
import envcube  # noqa: E402  (loaded now: an update replaces this folder while we run)
import xdvdfs  # noqa: E402

REPOSITORY = 'Cfb-fan/Ncaa-builder'
GAME = 'b6697d5363bda8e61b5d56fbc5f177e707f0dfa6cfbbd4c25231c40defdc7667'      # SHA-256 of default.xex, USA disc

# name in build\tools, address, size, SHA-256 of the file
TOOLS = [
    ('llvm-mingw-20261215-ucrt-x86_64', 'https://github.com/mstorsjo/llvm-mingw/releases/download/20261215/llvm-mingw-20261215-ucrt-x86_64.zip',
     190743735, '3a8a99a53ba23f48e8f9c41214e3170a97aeb1b0b7d9dd2eb4e2c514669a2797'),
    ('cmake-4.5.2-windows-x86_64', 'https://github.com/Kitware/CMake/releases/download/v4.5.2/cmake-4.5.2-windows-x86_64.zip',
     56586402, '146cb18047db605762c0ac1297fc52236d6d03ac0b866a40bbd680534d96d01d'),
    ('ninja-1.13.2', 'https://github.com/ninja-build/ninja/releases/download/v1.13.2/ninja-win.zip',
     291570, '07fc8261b42b20e71d1720b39068c2e14ffcee6396b76fb7a795fb460b78dc65'),
]
# what paints the uniforms, fields and logos of the 2026 season; only for Revamped. A Python package: one program in a zip
FFMPEG = ('ffmpeg-imageio-0.8.2', 'https://files.pythonhosted.org/packages/d9/07/73b19acba7237928a8199c5526d9370b842bf51db457c4cbe835d7d2b9cd/'
          'imageio_ffmpeg-0.8.2-py3-none-win_amd64.whl', 38893844, 'c5d528e1daa9c17c71d7a600c31e1a0983ca739a20dd014159b2b7431b0b1ea7')
# made for this project, in a release of its own: the intro, and shots of nine stadiums for the menus. Taken away there, it is simply not in new games
EXTRAS = 'https://github.com/%s/releases/download/extras-1/' % REPOSITORY
INTRO = ('intro.vp6', 36247312, 'cd355de432f0992258fd8203952d6233ce2e16a3b71b294f2f19cc2993871810')
PICTURES = ('stadium-pictures.zip', 340849, '73d1078cc7f5be942d5dfb4d0f73a0bed700ef55fb8cb9f87dc484a46649d14b')
# XenonRecomp and its libraries: folder, repository, commit, fingerprint of the contents (see tree_hash; GitHub may pack the same files differently)
SOURCES = [
    ('', 'hedge-dev/XenonRecomp', 'ddd128bcca99fe8bfbb99bea583c972351fa6ace', 'b2403852f0d475730e76880a53e9bc035cc34e7c717eda1bd04d35cccd34aa03'),
    ('thirdparty/fmt', 'fmtlib/fmt', '873670ba3f9e7bc77ec2c1c94b04f1f8bef77e9f', '37eaf6dfde112da4180827ecd59b1162181de3e48620058b62c4cc3cef39e9bd'),
    ('thirdparty/libmspack', 'kyz/libmspack', '305907723a4e7ab2018e58040059ffb5e77db837', '19bc450fd4e7738af5da7dd4aceccd5feeab93ead12f78392f71060ff0e7218c'),
    ('thirdparty/simde', 'simd-everywhere/simde-no-tests', 'a532a12ca9bbdc5e6547eb602e6256b71a5377d4', '63ddf506d70c6be707b40ed4b6b553f1ec2aa1c740b3d09bca630bd0a4023dd3'),
    ('thirdparty/tiny-AES-c', 'kokke/tiny-AES-c', '23856752fbd139da0b8ca6e471a13d5bcc99a08d', '7459e9a90d24804813eb768d9190f31ea74f400151b2a6d7108e3bef1a39c331'),
    ('thirdparty/tomlplusplus', 'marzer/tomlplusplus', 'c4369ae1d8955cae20c4ab40b9813ef4b60e48be', '243ad7ac2780ad45e14c216485e4f355742a5005593cb157b22afc54a7f09677'),
    ('thirdparty/xxHash', 'Cyan4973/xxHash', '2bf8313b934633b2a5b7e8fd239645b85e10c852', '8fa25ac4daa83694fe2769fa57c99c99a307b25eeca6cc7692802153b37f6710'),
]
FIXES = ['fix_fallthrough.py', 'fix_safe_div.py', 'fix_switch_u32.py', 'fix_first_year.py', 'fix_team_limit.py', 'fix_title_games.py', 'fix_bcs_points.py']
LOWER = 0x4000 | 0x08000000             # below normal priority, no console window


class Problem(Exception):
    """Something the person can read and act on."""


# --- talking to the window --------------------------------------------------------------------------------------------------
LOG = None


def say(text):
    print(text, flush=True)
    if LOG:
        LOG.write(time.strftime('%H:%M:%S ') + text + '\n')
        LOG.flush()


class Steps:
    """Progress over all steps; a step's weight is about its seconds on a six-core computer."""
    def __init__(self, *steps):
        self.steps, self.total, self.at, self.last = dict(steps), sum(w for _, w in steps), 0, None

    def start(self, name):
        self.name, self.base = name, self.at
        self.at += self.steps[name]
        self.show(0, '')

    def show(self, part, detail):
        line = '@p %d %s%s' % (1000 * (self.base + part * self.steps[self.name]) / self.total, self.name, detail and ': ' + detail)
        if line != self.last:
            self.last = line
            print(line, flush=True)


# --- small helpers ----------------------------------------------------------------------------------------------------------
def sha(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        while b := f.read(1 << 20):
            h.update(b)
    return h.hexdigest()


def key(*parts):
    """A short name for exactly these texts and files."""
    h = hashlib.sha256()
    for p in parts:
        h.update((sha(p) if os.path.isfile(p) else str(p)).encode() + b'\0')
    return h.hexdigest()[:12]


def long(path):
    return '\\\\?\\' + os.path.abspath(path) if os.name == 'nt' else path


def remove(path):
    if os.path.isdir(path):
        shutil.rmtree(long(path), onexc=lambda f, p, e: (os.chmod(p, 0o700), f(p)))
    elif os.path.exists(path):
        os.remove(path)


def put(source, to):
    """Copies a file over another one, or leaves it when it is the same."""
    if os.path.exists(to) and os.path.getsize(to) == os.path.getsize(source) and sha(to) == sha(source):
        return False
    os.makedirs(os.path.dirname(to), exist_ok=True)
    shutil.copyfile(source, to + '.new')
    try:
        os.replace(to + '.new', to)
    except PermissionError:
        os.remove(to + '.new')
        raise Problem('%s is in use. Close the game and the launcher, then press Build again.' % os.path.basename(to))
    return True


def write(path, data):
    data = data.encode() if isinstance(data, str) else data
    if os.path.exists(path):
        with open(path, 'rb') as f:
            if f.read() == data:
                return
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(data)


def fetch(url, limit=None):
    q = urllib.request.Request(url, headers={'User-Agent': 'ncaa-builder'})
    with urllib.request.urlopen(q, timeout=15) as r:
        return r.read(limit) if limit else r.read()


def download(url, to, size, good, progress):
    """A file from the internet, checked before it is used. good: function of the path."""
    if os.path.exists(to):
        if good(to):
            return
        os.remove(to)
    os.makedirs(os.path.dirname(to), exist_ok=True)
    for attempt in range(3):
        try:
            say('download ' + url)
            q = urllib.request.Request(url, headers={'User-Agent': 'ncaa-builder'})
            with urllib.request.urlopen(q, timeout=30) as r, open(to + '.part', 'wb') as f:
                n = 0
                while b := r.read(1 << 18):
                    f.write(b)
                    n += len(b)
                    progress(n)
            break
        except OSError as e:
            say('  %s' % e)
            if attempt == 2:
                raise Problem('Couldn\'t download %s. Check the internet connection and press Build again; it goes on where it stopped.' % url)
            time.sleep(3)
    if not good(to + '.part'):
        os.remove(to + '.part')
        raise Problem('The download %s is not the file this builder expects, so it was not used.' % url)
    os.replace(to + '.part', to)


def tree_hash(path):
    """A fingerprint of a zip's names and contents, without the folder everything is in."""
    try:
        with zipfile.ZipFile(path) as z:
            h = hashlib.sha256()
            for n in sorted(n for n in z.namelist() if not n.endswith('/')):
                h.update(n.split('/', 1)[1].encode() + b'\0' + hashlib.sha256(z.read(n)).digest())
            return h.hexdigest()
    except (zipfile.BadZipFile, IndexError):
        return ''


def unpack(path, to, progress=lambda part: None):
    """Unpacks a zip; the one folder everything may be in is left out."""
    with zipfile.ZipFile(path) as z:
        items = [i for i in z.infolist() if not i.is_dir()]
        tops = {i.filename.split('/', 1)[0] for i in items}
        cut = 1 if len(tops) == 1 and all('/' in i.filename for i in items) else 0
        root = os.path.abspath(to)
        for k, i in enumerate(items):
            out = os.path.abspath(os.path.join(root, *i.filename.split('/')[cut:]))
            if not out.startswith(root + os.sep):
                raise Problem('%s has a file name that leaves its folder.' % path)
            os.makedirs(long(os.path.dirname(out)), exist_ok=True)
            with z.open(i) as a, open(long(out), 'wb') as b:
                shutil.copyfileobj(a, b, 1 << 20)
            if k % 50 == 0:
                progress(k / len(items))


def apply_patch(patch, root):
    """A git diff onto unpacked files. Every line has to fit; line ends stay as they are in the file."""
    with open(patch, encoding='utf-8', newline='') as f:
        parts = re.split(r'^diff --git .*$', f.read().replace('\r\n', '\n'), flags=re.M)[1:]
    for part in parts:
        name = re.search(r'^\+\+\+ b/(.*)$', part, re.M)[1].rstrip()
        path = os.path.join(root, *name.split('/'))
        with open(path, encoding='latin1', newline='') as f:
            text = f.read()
        crlf = '\r\n' in text
        old, new, at = text.replace('\r\n', '\n').split('\n'), [], 0
        for start, body in re.findall(r'^@@ -(\d+)[^@]*@@[^\n]*\n((?:[ +\\-][^\n]*\n|\n)*)', part, re.M):
            new += old[at:int(start) - 1]
            at = int(start) - 1
            for line in body.split('\n')[:-1]:
                kind, line = line[:1] or ' ', line[1:].encode().decode('latin1')
                if kind in ' -':
                    if old[at] != line:
                        raise Problem('The patch for XenonRecomp doesn\'t fit %s, line %d.' % (name, at + 1))
                    at += 1
                if kind in ' +':
                    new.append(line)
        text = '\n'.join(new + old[at:])
        with open(path, 'w', encoding='latin1', newline='') as f:
            f.write(text.replace('\n', '\r\n') if crlf else text)


def version(folder=SOURCE):
    with open(os.path.join(folder, 'VERSION'), encoding='utf-8') as f:
        return f.readline().strip()


def number(v):
    return [int(x) for x in re.findall(r'\d+', v)]


# --- the build --------------------------------------------------------------------------------------------------------------
class Build:
    def __init__(self, root, jobs):
        global addmods, packs                   # (not at the top: an update from an old version may still lack their files, see lacking())
        import addmods
        import packs
        self.root, self.work = root, os.path.join(root, 'build')
        self.game = os.path.join(root, 'game')
        self.packs = os.path.join(self.work, 'packs')
        self.state_file = os.path.join(self.work, 'state.json')
        self.state = {}
        if os.path.exists(self.state_file):
            with open(self.state_file, encoding='utf-8') as f:
                self.state = json.load(f)
        self.jobs = jobs or self.how_many()
        self.env = {k: v for k, v in os.environ.items() if not k.upper().startswith('PYTHON')}
        self.env['PATH'] = os.pathsep.join([self.tool(0) + '\\bin', self.tool(1) + '\\bin', self.tool(2), self.env.get('PATH', '')])
        self.env['PYTHONUTF8'] = '1'                                    # the same everywhere, whatever Windows' language
        self.env['NINJA_STATUS'] = '[%f/%t] '

    def tool(self, n):
        return os.path.join(self.work, 'tools', TOOLS[n][0])

    @staticmethod
    def how_many():
        """Compilers at once: one per processor, but each wants about 1.5 GB of memory."""
        class Memory(ctypes.Structure):
            _fields_ = [('size', ctypes.c_ulong), ('load', ctypes.c_ulong)] + [(n, ctypes.c_ulonglong) for n in 'total free a b c d e'.split()]
        m = Memory(size=ctypes.sizeof(Memory))
        ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(m))
        return max(1, min(os.cpu_count() or 4, int(m.total / 1.5e9)))

    def save(self, **what):
        self.state.update(what)
        write(self.state_file, json.dumps(self.state, indent=1))

    def run(self, args, cwd=None, line=None, env=None):
        """Runs a program; its output goes to the log. line: called with every line."""
        say('> ' + ' '.join('"%s"' % a if ' ' in a else a for a in args))
        p = subprocess.Popen(args, cwd=cwd or self.work, env={**self.env, **(env or {})}, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, creationflags=LOWER)
        tail = []
        for raw in p.stdout:
            t = raw.decode('utf-8', 'replace').rstrip()
            tail = tail[-30:] + [t]
            if LOG:
                LOG.write(t + '\n')
            if line:
                line(t)
        if p.wait():
            for t in tail:
                print(t, flush=True)
            raise Problem('%s stopped with an error (%d). The end of build\\log.txt says why.' % (os.path.basename(args[0]), p.returncode))

    def ninja(self, folder, target):
        def line(t):
            if m := re.match(r'\[(\d+)/(\d+)\] ', t):
                self.steps.show(int(m[1]) / int(m[2]), '%s of %s' % (m[1], m[2]))
        self.run([self.tool(2) + '\\ninja.exe', '-C', folder, '-j', str(self.jobs), target], line=line)

    def configure(self, source, folder, *more):
        try:
            with open(os.path.join(folder, 'CMakeCache.txt'), encoding='utf-8') as f:
                same = 'CMAKE_HOME_DIRECTORY:INTERNAL=%s\n' % source.replace('\\', '/') in f.read()
        except OSError:
            same = False
        if not same or not os.path.exists(os.path.join(folder, 'build.ninja')):
            remove(folder)
            self.run([self.tool(1) + '\\bin\\cmake.exe', '-S', source, '-B', folder, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
                      '-DCMAKE_C_COMPILER=x86_64-w64-mingw32-clang.exe', '-DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-clang++.exe',
                      '-DCMAKE_RC_COMPILER=x86_64-w64-mingw32-windres.exe', '-DCMAKE_POLICY_VERSION_MINIMUM=3.5', *more])

    def clang(self, out, *args):
        self.run([self.tool(0) + '\\bin\\x86_64-w64-mingw32-clang++.exe', '-O2', '-std=c++20', '-static', '-o', out, *args])

    # 1. the disc: is it the right one, and its program
    def disc(self, iso):
        if not os.path.isfile(iso):
            raise Problem('There is no disc image at %s.' % iso)
        try:
            d = xdvdfs.Disc(iso)
            files = {p.lower(): (s, n) for p, s, n, folder in d.walk() if not folder}
        except SystemExit:
            raise Problem('That file is not an Xbox 360 disc image. Choose the .iso of your NCAA Football 14 disc.')
        if '/default.xex' not in files:
            raise Problem('There is no game program on that disc image.')
        self.xex = os.path.join(self.work, 'default.xex')
        d.copy(*files['/default.xex'], self.xex + '.new')
        found = sha(self.xex + '.new')
        if found != GAME:
            os.remove(self.xex + '.new')
            say('default.xex: ' + found)
            raise Problem('That is not the disc this builder knows. It needs an unchanged image of NCAA Football 14 for Xbox 360 (USA).')
        os.replace(self.xex + '.new', self.xex)
        for name in ('qkl_boot', 'qkl_misc', 'qkl_interface', 'qkl_cache', 'qkl_stream', 'qkl_fe2ig'):
            s, n = files.get('/%s.ast' % name, (0, 0))
            if not n or d.base + s * 2048 + n > os.path.getsize(iso):
                raise Problem('The disc image is not complete: %s.AST is missing or cut off.' % name)
        self.iso = d
        self.save(iso=os.path.abspath(iso))

    # 2. the tools
    def tools(self):
        whole, done = sum(t[2] for t in TOOLS), 0
        for name, url, size, good in TOOLS:
            to = os.path.join(self.work, 'tools', name)
            if not os.path.isdir(to):
                z = os.path.join(self.work, 'downloads', os.path.basename(url))
                download(url, z, size, lambda p: os.path.getsize(p) == size and sha(p) == good,
                         lambda n: self.steps.show((done + n * .7) / whole, '%d of %d MB' % ((done + n) >> 20, whole >> 20)))
                remove(to + '.part')
                unpack(z, to + '.part', lambda part: self.steps.show((done + size * (.7 + .3 * part)) / whole, 'unpacking'))
                os.replace(to + '.part', to)
                os.remove(z)
            done += size
        names = [t[0] for t in TOOLS] + [FFMPEG[0]]
        for old in os.listdir(os.path.join(self.work, 'tools')):
            if old not in names:
                remove(os.path.join(self.work, 'tools', old))

    # 3. XenonRecomp, which translates the program, with our changes
    def recompiler(self):
        patch = os.path.join(SOURCE, 'recomp', 'xenonrecomp-ncaa14.patch')
        scanner = os.path.join(SOURCE, 'recomp', 'EASwitchScan.cpp')
        self.xr = os.path.join(self.work, 'xenonrecomp')
        have = key('1', patch, *(s[3] for s in SOURCES))
        if self.state.get('xenonrecomp') != have or not os.path.isdir(self.xr):
            remove(self.xr)
            for k, (folder, repo, commit, good) in enumerate(SOURCES):
                self.steps.show(.4 * k / len(SOURCES), repo)
                z = os.path.join(self.work, 'downloads', '%s-%s.zip' % (repo.split('/')[1], commit[:10]))
                download('https://codeload.github.com/%s/zip/%s' % (repo, commit), z, 0, lambda p: tree_hash(p) == good, lambda n: None)
                unpack(z, os.path.join(self.xr, *folder.split('/')))
            apply_patch(patch, self.xr)
            for folder, repo, commit, good in SOURCES:
                os.remove(os.path.join(self.work, 'downloads', '%s-%s.zip' % (repo.split('/')[1], commit[:10])))
            self.save(xenonrecomp=have)
        self.tools_key = key(have, TOOLS[0][0])
        out = os.path.join(self.work, 'obj', 'recompiler-' + self.tools_key)
        self.configure(self.xr, out, '-DCMAKE_CXX_FLAGS=-include cstdlib')
        self.ninja(out, 'XenonRecomp')
        self.xr_exe = os.path.join(out, 'XenonRecomp', 'XenonRecomp.exe')
        self.scan_exe = os.path.join(out, 'EASwitchScan-%s.exe' % key(scanner))
        if not os.path.exists(self.scan_exe):
            x, t = self.xr, os.path.join(self.xr, 'thirdparty')
            self.clang(self.scan_exe, '-include', 'cstdlib', '-I' + os.path.join(x, 'XenonUtils'), '-I' + os.path.join(t, 'disasm'), '-I' + t,
                       '-I' + os.path.join(t, 'fmt', 'include'), scanner, *(os.path.join(out, *p.split('/')) for p in (
                           'XenonUtils/libXenonUtils.a', 'thirdparty/disasm/libdisasm.a', 'thirdparty/fmt/libfmt.a', 'thirdparty/xxHash/cmake_unofficial/libxxhash.a')))

    # 4. the program becomes about 800 C++ files
    def translate(self):
        r = os.path.join(SOURCE, 'recomp')
        toml, extra = os.path.join(r, 'NCAA14.toml'), os.path.join(r, 'extra_entries.txt')
        self.ppc = os.path.join(self.work, 'recomp', 'ppc')
        have = key(GAME, self.tools_key, self.scan_exe[-16:], toml, extra, *(os.path.join(r, f) for f in FIXES))
        if self.state.get('ppc') == have and os.path.isdir(self.ppc):
            return
        new = os.path.join(self.work, 'recomp', 'new')
        remove(new)
        os.makedirs(os.path.join(new, 'ppc'))
        shutil.copyfile(self.xex, os.path.join(new, 'default.xex'))
        self.run([self.scan_exe, 'default.xex', 'switch_tables.toml', 'switch_report.txt'], cwd=new)
        with open(toml, encoding='utf-8') as f, open(os.path.join(new, 'switch_tables.toml.functions'), encoding='utf-8') as g:
            base, functions = re.sub(r'^functions = \[.*?^\]\s*', '', f.read(), flags=re.M | re.S), g.read()
        write(os.path.join(new, 'NCAA14.toml'), base + '\n' + functions)
        self.steps.show(.05, '')
        self.run([self.xr_exe, 'NCAA14.toml', os.path.join(self.xr, 'XenonUtils', 'ppc_context.h')], cwd=new, env={'NCAA_EXTRA_ENTRIES': extra})
        for k, f in enumerate(FIXES):
            self.steps.show(.4 + .5 * k / len(FIXES), 'corrections')
            self.run([sys.executable, '-B', os.path.join(r, f), os.path.join(new, 'ppc')], cwd=new)
        # only files that differ are replaced, so only those are compiled again
        os.makedirs(self.ppc, exist_ok=True)
        names = os.listdir(os.path.join(new, 'ppc'))
        if len(names) < 700:
            raise Problem('The translation of the game\'s program is not complete (%d files).' % len(names))
        changed = sum(put(os.path.join(new, 'ppc', n), os.path.join(self.ppc, n)) for n in names)
        for n in set(os.listdir(self.ppc)) - set(names):
            os.remove(os.path.join(self.ppc, n))
        say('%d of %d generated files are new' % (changed, len(names)))
        remove(new)
        self.save(ppc=have)

    # 5. compile it together with the runtime
    def compile(self):
        obj = os.path.join(self.work, 'obj')
        out = os.path.join(obj, 'game-' + self.tools_key)
        self.configure(os.path.join(SOURCE, 'runtime_latest'), out, '-DXENONRECOMP_DIR=' + self.xr.replace('\\', '/'), '-DPPC_DIR=' + self.ppc.replace('\\', '/'))
        self.ninja(out, 'ncaa14')
        self.exe = os.path.join(out, 'ncaa14.exe')
        for old in os.listdir(obj):
            if old not in ('game-' + self.tools_key, 'recompiler-' + self.tools_key, 'launcher', 'builder'):
                remove(os.path.join(obj, old))

    # 6. the launcher, and this builder for the next time
    def windows(self):
        L, B = os.path.join(SOURCE, 'launcher'), HERE
        self.launcher = os.path.join(self.work, 'obj', 'launcher', key(self.tools_key, L + '\\launcher.cpp', L + '\\host.h', L + '\\controls.h', os.path.join(SOURCE, 'runtime_latest', 'controls.h'), os.path.join(SOURCE, 'runtime_latest', 'dualsense.h')) + '.exe')
        if not os.path.exists(self.launcher):
            remove(os.path.dirname(self.launcher))
            os.makedirs(os.path.dirname(self.launcher))
            self.clang(self.launcher, '-municode', '-mwindows', L + '\\launcher.cpp', '-luser32', '-lgdi32', '-lshell32', '-lws2_32', '-liphlpapi')
        self.steps.show(.5, '')
        folder = os.path.join(self.work, 'obj', 'builder')
        z = os.path.join(folder, 'source.zip')
        os.makedirs(folder, exist_ok=True)
        pack(SOURCE, z + '.new')
        self.builder = os.path.join(folder, key(self.tools_key, z + '.new') + '.exe')
        if not os.path.exists(self.builder):
            for n in os.listdir(folder):
                if n != 'source.zip.new':
                    os.remove(os.path.join(folder, n))
            os.replace(z + '.new', z)
            self.run([self.tool(0) + '\\bin\\x86_64-w64-mingw32-windres.exe', '-I', folder, os.path.join(B, 'builder.rc'), os.path.join(folder, 'builder.o')])
            self.clang(self.builder, '-municode', '-mwindows', '-DBUILDER_VERSION=L"%s"' % version(), os.path.join(B, 'builder.cpp'), os.path.join(folder, 'builder.o'),
                       '-luser32', '-lgdi32', '-lshell32', '-lole32', '-lcomctl32', '-lwinhttp', '-lbcrypt', '-luuid')
        else:
            os.remove(z + '.new')

    # 7. put it all in the game's folder
    def install(self):
        g, data = self.game, os.path.join(self.game, 'ncaa14_data')
        os.makedirs(os.path.join(data, 'mods'), exist_ok=True)
        put(self.exe, os.path.join(g, 'ncaa14.exe'))
        put(self.launcher, os.path.join(g, 'NCAA14 Launcher.exe'))
        put(self.xex, os.path.join(g, 'default.xex'))
        write(os.path.join(g, 'disc.txt'), self.state['iso'] + '\n')
        if not os.path.exists(os.path.join(data, 'flags.txt')):
            write(os.path.join(data, 'flags.txt'), 'noaliascdscene packedview')
        self.steps.show(.3, '')
        if not all(os.path.exists(os.path.join(data, 'envcube_%d.rgba' % n)) for n in (256, 64)):
            large, soft = envcube.make(self.iso)
            write(os.path.join(data, 'envcube_256.rgba'), large)
            write(os.path.join(data, 'envcube_64.rgba'), soft)
        for n in os.listdir(os.path.join(SOURCE, 'online')):
            if n.endswith('.py'):
                put(os.path.join(SOURCE, 'online', n), os.path.join(self.root, 'online', n))
        # The builder itself, perhaps the one that is running: Windows lets us rename it, not overwrite it
        to, old = os.path.join(self.root, 'NCAA Builder.exe'), os.path.join(self.work, 'NCAA Builder.old')
        if not os.path.exists(to) or sha(to) != sha(self.builder):
            try:
                remove(old)
                if os.path.exists(to):
                    os.replace(to, old)
                shutil.copyfile(self.builder, to)
            except OSError as e:
                say('the new builder could not be put in place: %s' % e)
        self.steps.show(.5, 'intro')
        self.intro(os.path.join(data, INTRO[0]))
        self.save(version=version())

    def extra(self, what, to, show):
        """One of our own extras, or False: the game works without."""
        name, size, good = what
        try:
            download(EXTRAS + name, to, size, lambda p: os.path.getsize(p) == size and sha(p) == good, show)
            return True
        except Problem as e:
            say('without %s: %s' % (name, e))
            return False

    def intro(self, to):
        """Once: whoever takes it out or puts another one there keeps it that way."""
        if self.state.get('intro') == INTRO[2] or os.path.exists(to) and self.state.get('intro') != sha(to):
            return
        got = os.path.join(self.work, 'downloads', INTRO[0])
        if self.extra(INTRO, got, lambda n: self.steps.show(.5 + .5 * n / INTRO[1], 'intro, %d of %d MB' % (n >> 20, INTRO[1] >> 20))):
            os.replace(got, to)
            self.save(intro=INTRO[2])

    # What the season has from other people's release pages (mods/packs.py). Without it there are painted stand-ins; the next build tries again
    def to_fetch(self):
        return [n for n in ('pictures', 'fcs_real', 'dynasty_tool') if not os.path.exists(os.path.join(self.packs, n, packs.DONE))]

    def fetch(self):
        todo, tmp = self.to_fetch(), os.path.join(self.work, 'downloads')
        os.makedirs(tmp, exist_ok=True)
        if 'pictures' in todo and self.extra(PICTURES, z := os.path.join(tmp, PICTURES[0]), lambda n: None):
            unpack(z, os.path.join(self.packs, 'pictures'))
            write(os.path.join(self.packs, 'pictures', packs.DONE), 'ok')
            os.remove(z)
        if 'fcs_real' in todo:
            try:
                packs.fcs(self.packs, lambda part, text: self.steps.show(.05 + .4 * part, 'FCS uniforms, ' + text))
            except OSError as e:
                say('without the real FCS uniforms: %s' % e)
        if 'dynasty_tool' in todo:
            url, size, good = packs.TOOL
            z = os.path.join(tmp, os.path.basename(url))
            try:
                download(url, z, size, lambda p: os.path.getsize(p) == size and sha(p) == good,
                         lambda n: self.steps.show(.45 + .5 * n / size, 'bracket pictures, %d of %d MB' % (n >> 20, size >> 20)))
                packs.dynasty_tool(self.packs, z, tmp, addmods.TAR)
                os.remove(z)
            except (Problem, OSError, KeyError, ValueError, subprocess.CalledProcessError) as e:
                say('without the bracket\'s pictures: %s' % e)

    # College Football Revamped, if the person has added it: the 2026 season on top (rosters, conferences, schools, playoff)
    def revamped(self):
        return os.path.join(self.game, 'ncaa14_data', 'mods', 'cfbr')

    def season_key(self):
        """Changes with everything the season is made of; None: no Revamped here."""
        if not all(os.path.exists(os.path.join(self.revamped(), n)) for n in ('qkl_boot.ast', 'qkl_fe2ig.ast', 'mod.txt')):
            return None
        have = [n for n in sorted(os.listdir(self.packs)) if not packs.missing(self.packs, n)] if os.path.isdir(self.packs) else []
        return key('2', *have, *(os.path.join(SOURCE, f) for f in ours(SOURCE) if f.startswith('mods') and 'ultimate' not in f))   # the server makes the Ultimate Team cards itself

    def season_steps(self, name):
        """What there is to do for the season, for Steps. Asked again when it is its turn: more may be there by then."""
        if self.season_key() is None:
            return []
        fetch = [('Getting uniforms and pictures', 150)] * bool(self.to_fetch())
        return fetch + [(name, 500)] * (bool(fetch) or self.season_key() != self.state.get('season'))

    def season(self):
        have, to = self.season_key(), self.revamped()
        if have == self.state.get('season') and os.path.exists(os.path.join(to, 'bracket.bin')):
            return
        name, url, size, good = FFMPEG
        tool = os.path.join(self.work, 'tools', name)
        if not os.path.exists(os.path.join(tool, 'ffmpeg.exe')):
            z = os.path.join(self.work, 'downloads', os.path.basename(url))
            download(url, z, size, lambda p: os.path.getsize(p) == size and sha(p) == good, lambda n: self.steps.show(.05 * n / size, '%d of %d MB' % (n >> 20, size >> 20)))
            with zipfile.ZipFile(z) as f:
                write(os.path.join(tool, 'ffmpeg.exe'), f.read(next(n for n in f.namelist() if re.search(r'/ffmpeg[^/]*\.exe$', n))))
            os.remove(z)
        new, art = os.path.join(self.work, 'season'), os.path.join(self.work, 'art')
        if not os.path.exists(os.path.join(art, 'painted.json')):       # stopped while painting: files may be cut off
            remove(art)
        remove(new)
        os.makedirs(new)

        def line(t):
            if m := re.match(r'%(\d+) (.*)', t):
                self.steps.show(.05 + .95 * int(m[1]) / 1000, m[2])
        self.run([sys.executable, '-B', os.path.join(SOURCE, 'mods', 'update_2026.py'), self.state['iso'], to, new], line=line,
                 env={'NCAA_ART': art, 'NCAA_PACKS': self.packs, 'PATH': tool + os.pathsep + self.env['PATH']})
        for n in os.listdir(new):
            os.replace(os.path.join(new, n), os.path.join(to, n))
        remove(new)
        self.save(season=have)

    def add(self, paths):
        work = os.path.join(self.work, 'unpacked')
        remove(work)
        os.makedirs(work)
        try:
            print('@p 0 Looking at the files', flush=True)
            found = {}                          # (several of Revamped's files are one mod, several of a school's downloads one pack)
            for m in (m for p in paths for m in addmods.identify(p, work)):
                if isinstance(m, addmods.Uniforms) and m.folder in found:
                    found[m.folder].files.update(m.files)
                else:
                    found[m.folder] = m
            mods = list(found.values())
            on_top, new = any(isinstance(m, (addmods.NewBar, addmods.Uniforms)) for m in mods), any(m.folder == addmods.FOLDER for m in mods)
            if on_top and not new and self.season_key() is None:
                raise addmods.Unknown('%s goes onto College Football Revamped. Add Revamped first, or choose its qkl_boot.ast together with this.'
                                      % next(m.name for m in mods if isinstance(m, (addmods.NewBar, addmods.Uniforms))))
            steps = [('Adding ' + m.name, m.weight) for m in mods]
            fetch = [('Getting uniforms and pictures', 150)] * bool((on_top or new) and self.to_fetch())
            self.steps = Steps(*steps, *fetch, *[('Adding the 2026 season', 500)] * (on_top or new))
            for m, (name, _) in zip(mods, steps):
                self.steps.start(name)
                say(name)
                m.add(self, work, self.steps.show)
                for n in os.listdir(work):
                    remove(os.path.join(work, n))
            if fetch:
                self.steps.start(fetch[0][0])
                say(fetch[0][0])
                self.fetch()
            if 'Adding the 2026 season' in self.steps.steps:
                self.steps.start('Adding the 2026 season')
                say('Adding the 2026 season')
                if new:
                    self.save(season=None)
                try:
                    self.season()
                except Problem as e:
                    raise Problem('College Football Revamped is in the launcher\'s list now, but the 2026 season could not be put on it. %s' % e)
        except addmods.Unknown as e:
            raise Problem(str(e))
        except PermissionError as e:
            raise Problem('%s is in use. Close the game and the launcher, then try again.' % os.path.basename(e.filename2 or e.filename or 'A file'))
        finally:
            remove(work)
        print('@p 1000 Finished', flush=True)
        say('@added ' + '|'.join(m.name for m in mods))

    def everything(self, iso):
        free = shutil.disk_usage(self.root).free
        if not self.state.get('version') and free < 3e9:
            raise Problem('There are only %.1f GB free on that drive; the first build needs 3 GB.' % (free / 1e9))
        if self.state.get('root', self.root) != self.root:             # the folder was moved: compiled parts know their old place
            remove(os.path.join(self.work, 'obj'))
        self.save(root=self.root)
        self.steps = Steps(('Checking the disc image', 3), ('Getting the tools', 60), ('Building the recompiler', 40), ('Translating the game', 90),
                           ('Compiling the game', 500), ('Building the launcher', 10), ('Installing', 10),
                           *self.season_steps('Updating the 2026 season'))
        do = {'Checking the disc image': lambda: self.disc(iso), 'Getting the tools': self.tools, 'Building the recompiler': self.recompiler, 'Translating the game': self.translate,
              'Compiling the game': self.compile, 'Building the launcher': self.windows, 'Installing': self.install,
              'Getting uniforms and pictures': self.fetch, 'Updating the 2026 season': self.season}
        for name in self.steps.steps:
            t = time.time()
            self.steps.start(name)
            say(name)
            do[name]()
            say('%s: %d s' % (name, time.time() - t))
        print('@p 1000 Finished', flush=True)
        say('@done ' + version())


def ours(folder):
    """The source's files. Only kinds of files that belong to it, whatever else lies there."""
    files = [n for n in ('VERSION', 'README.md', 'LICENSE', 'THIRD_PARTY.md') if os.path.exists(os.path.join(folder, n))]
    for top in ('builder', 'editor', 'launcher', 'mods', 'online', 'recomp', 'runtime_latest', 'tools'):
        for at, folders, names in os.walk(os.path.join(folder, top)):
            folders[:] = [f for f in folders if f in ('compat', 'season_2026', 'fcs', 'web', 'edits', 'art') and (f != 'art' or os.path.basename(at) == 'edits')]
            files += [os.path.relpath(os.path.join(at, n), folder) for n in names if n.endswith(('.py', '.cpp', '.h', '.c', '.txt', '.toml', '.patch', '.cmake', '.rc', '.csv', '.json', '.js', '.css', '.html', '.svg', '.png'))]
    return sorted(files)


def pack(folder, to):
    """The source as a zip that is the same for the same files."""
    with zipfile.ZipFile(to, 'w', zipfile.ZIP_DEFLATED) as z:
        for f in ours(folder):
            with open(os.path.join(folder, f), 'rb') as h:
                z.writestr(zipfile.ZipInfo(f.replace('\\', '/')), h.read(), zipfile.ZIP_DEFLATED)


def renew(source, new):
    """Makes the folder source the same as new. Files that don't differ stay untouched, so they aren't compiled again."""
    files = ours(new)
    for f in sorted(files, key=lambda f: f == 'VERSION'):              # the version last: if this is cut short, it is done again
        put(os.path.join(new, f), os.path.join(source, f))
    for f in set(ours(source)) - set(files):
        os.remove(os.path.join(source, f))


def lacking():
    """Files of this version that aren't here: the update of an older builder leaves out kinds of files it doesn't know (the first one: mods)."""
    try:
        with open(os.path.join(HERE, 'files.txt'), encoding='utf-8') as f:      # written by publish.py
            return [n for n in f.read().split() if not os.path.exists(os.path.join(SOURCE, n))]
    except FileNotFoundError:
        return []


# --- updates ----------------------------------------------------------------------------------------------------------------
def newest():
    try:
        lines = fetch('https://raw.githubusercontent.com/%s/main/VERSION' % REPOSITORY, 20000).decode('utf-8').splitlines()
    except urllib.error.HTTPError as e:
        raise Problem('The update page github.com/%s can\'t be read (%d).' % (REPOSITORY, e.code))
    except OSError:
        raise Problem('Couldn\'t look for updates. Check the internet connection.')
    if not lines or not re.fullmatch(r'\d+(\.\d+)+', lines[0].strip()):
        raise Problem('The update page has no version number.')
    return lines[0].strip(), [t.strip() for t in lines[1:] if t.strip()]


def check(root):
    v, notes = newest()
    have = version()
    try:                                    # an update that was stopped halfway: the source is new, the game isn't
        with open(os.path.join(root, 'build', 'state.json'), encoding='utf-8') as f:
            have = min(have, json.load(f).get('version', have), key=number)
    except (OSError, ValueError):
        pass
    if number(v) > number(have):
        print('@new %s|%s' % (v, '|'.join(notes[:12])), flush=True)
    else:
        print('@latest ' + have, flush=True)


def update(root, again=False):
    """Gets the newest source and lets it build itself. again: also if it is the version that is here already."""
    v, _ = newest()
    source = os.path.join(root, 'build', 'source')
    have = version()
    if number(v) > number(have) or again:
        say('getting the rest of the source' if again else 'update %s -> %s' % (have, v))
        z, new = os.path.join(root, 'build', 'downloads', 'update.zip'), source + '.new'
        for p in (z, new):
            remove(p)
        os.makedirs(os.path.dirname(z), exist_ok=True)
        try:
            with open(z, 'wb') as f:
                f.write(fetch('https://codeload.github.com/%s/zip/refs/heads/main' % REPOSITORY))
            unpack(z, new)
        except (OSError, zipfile.BadZipFile):
            raise Problem('Couldn\'t download the update. Try again later; the game you have still works.')
        if not os.path.exists(os.path.join(new, 'builder', 'build.py')) or number(version(new)) < number(have) or not again and number(version(new)) == number(have):
            raise Problem('The update is not complete yet. Try again later; the game you have still works.')
        renew(source, new)
        remove(new)
        os.remove(z)
        if again and version() == have and lacking():
            raise Problem('The source is not complete. Get the newest NCAA Builder.exe from github.com/%s/releases and press Build in it.' % REPOSITORY)
        return True


def main():
    global LOG
    a = argparse.ArgumentParser()
    a.add_argument('--root', required=True)
    a.add_argument('--iso')
    a.add_argument('--jobs', type=int, default=0)
    a.add_argument('--check', action='store_true')
    a.add_argument('--update', action='store_true')
    a.add_argument('--add', nargs='+')
    o = a.parse_args()
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    root = os.path.abspath(o.root)
    if o.check:
        return check(root)
    if not root.isascii() or len(root) > 80:
        raise Problem('Choose a folder with a shorter path and without special letters, like C:\\NCAA 14.')
    os.makedirs(os.path.join(root, 'build'), exist_ok=True)
    LOG = open(os.path.join(root, 'build', 'log.txt'), 'a', encoding='utf-8', errors='replace')
    say('--- %s, version %s' % (time.strftime('%Y-%m-%d'), version()))
    source = os.path.join(root, 'build', 'source')
    away = os.path.normcase(os.path.realpath(SOURCE)) != os.path.normcase(os.path.realpath(source))
    if o.add:
        b = Build(root, o.jobs)
        if b.state.get('version') != version() or not os.path.exists(os.path.join(b.game, 'ncaa14.exe')):
            raise Problem('Press Build first: the game in that folder is not made yet, or by an older version of this builder.')
        return b.add([os.path.abspath(p) for p in o.add])
    new = o.update and update(root) or not away and bool(lacking()) and update(root, True)
    if away and not new:                    # started from a copy of the repository: it is always build\source that gets compiled
        renew(source, SOURCE)
    if away or new:
        script = os.path.join(source, 'builder', 'build.py')
        LOG.close()
        LOG = None
        more = (['--iso', o.iso] if o.iso else []) + (['--jobs', str(o.jobs)] if o.jobs else [])
        sys.exit(subprocess.run([sys.executable, '-B', script, '--root', root, *more], stdin=subprocess.DEVNULL, stdout=sys.stdout,
                                stderr=subprocess.STDOUT, creationflags=0x08000000).returncode)
    b = Build(root, o.jobs)
    iso = o.iso or b.state.get('iso')
    if not iso:
        raise Problem('Choose your disc image first.')
    b.everything(iso)


if __name__ == '__main__':
    try:
        main()
    except Problem as e:
        say('@error ' + str(e))
        sys.exit(1)
    except Exception as e:
        import traceback
        say(traceback.format_exc())
        say('@error %s: %s. More is in build\\log.txt.' % (type(e).__name__, str(e).replace('\n', ' ')))
        sys.exit(1)
