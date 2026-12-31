"""NCAA 14 Team Editor: rosters, teams, conferences, uniforms and fields, in a window of its own.

    python editor/editor.py [<folder of the mod>] [--port N] [--no-window]

It shows what is in the player's own game and never changes it. The work is kept in Documents/NCAA 14 Team Editor and saved all the time;
"Export" writes one .ncaaedit file with the changes only (nothing out of the game). mods/import_edits.py brings such a file into the project.
The window is a browser page; the program behind it only listens on this computer and stops when the window is closed.
"""
import io
import json
import os
import re
import secrets
import subprocess
import sys
import threading
import time
import traceback
import urllib.parse
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path[:0] = [HERE, os.path.join(ROOT, 'mods')]
import edits_format  # noqa: E402
import field_paint  # noqa: E402
import gamefiles  # noqa: E402
import player_ratings as ratings  # noqa: E402
import uniform_paint  # noqa: E402

WORK = os.environ.get('NCAA_EDITOR_WORK') or os.path.join(os.path.expanduser('~'), 'Documents', 'NCAA 14 Team Editor')
TYPES = {'.html': 'text/html; charset=utf-8', '.css': 'text/css; charset=utf-8', '.js': 'text/javascript; charset=utf-8', '.svg': 'image/svg+xml', '.png': 'image/png'}
MOST = 200 << 20                # bytes of a file sent by the page


def find_game():
    """The mod's folder: of the project, or of a game made by NCAA Builder (this file is in <install>/build/source/editor there)."""
    for p in (os.path.join(ROOT, 'bin'), os.path.join(ROOT, '..', '..', 'game'), r'C:\NCAA 14\game'):
        p = os.path.normpath(os.path.join(p, 'ncaa14_data', 'mods', 'cfbr'))
        if os.path.exists(os.path.join(p, 'qkl_boot.ast')):
            return p
    return None


class Project:
    """The work in progress: project.json and pics/<id>.png."""
    def __init__(self, folder):
        self.folder, self.lock = folder, threading.Lock()
        self.pics = os.path.join(folder, 'project', 'pics')
        os.makedirs(self.pics, exist_ok=True)
        self.file = os.path.join(folder, 'project', 'project.json')

    def load(self):
        for f in (self.file, self.file + '.bak'):
            try:
                with open(f, encoding='utf-8') as g:
                    return json.load(g)
            except (OSError, ValueError):
                pass
        return None

    def save(self, edits):
        with self.lock:
            with open(self.file + '.new', 'w', encoding='utf-8') as f:
                json.dump(edits, f, ensure_ascii=False)
            if os.path.exists(self.file):
                os.replace(self.file, self.file + '.bak')
            os.replace(self.file + '.new', self.file)

    def pic(self, name):
        if not re.fullmatch(r'[A-Za-z0-9_-]{1,60}', name):
            raise ValueError('bad name')
        return os.path.join(self.pics, name + '.png')

    def bring(self, data, game):
        """An exported file: its pictures go into the project, its edits to the page."""
        edits, art = edits_format.read(io.BytesIO(data))
        for n, png in art.items():
            with open(self.pic(n), 'wb') as f:
                f.write(png)
        edits, gone = edits_format.whole(edits, game.roster, game.like)
        return dict(edits=edits, gone=gone)


class Server(ThreadingHTTPServer):
    daemon_threads = True

    def __init__(self, port, folder):
        super().__init__(('127.0.0.1', port), Page)
        self.secret, self.mod = secrets.token_urlsafe(16), folder
        self.game, self.problem, self.ready = None, None, threading.Event()
        self.project = Project(WORK)
        self.set_names = {}
        self.live, self.last, self.lock = 0, None, threading.Lock()
        threading.Thread(target=self.open_game, daemon=True).start()

    def open_game(self):
        try:
            if not self.mod:
                raise FileNotFoundError('no game with College Football Revamped found')
            self.game = gamefiles.Game(self.mod)
        except Exception as e:
            traceback.print_exc()
            self.problem = f'{type(e).__name__}: {e}'
        self.ready.set()

    def sets(self, tid):
        """Names of the team's uniforms in the game"""
        if tid not in self.set_names:
            self.set_names[tid] = [x['name'] for x in self.game.uniforms(tid)['sets']]
        return self.set_names[tid]

    def version(self):
        for p in (os.path.join(ROOT, 'VERSION'),):
            if os.path.exists(p):
                with open(p, encoding='utf-8') as f:
                    return f.readline().strip()
        return '?'


class Page(BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def log_message(self, *_):
        pass

    def reply(self, data, kind='application/json', code=200, head=()):
        if not isinstance(data, (bytes, bytearray)):
            data = json.dumps(data, ensure_ascii=False).encode()
        self.send_response(code)
        self.send_header('Content-Type', kind)
        self.send_header('Content-Length', str(len(data)))
        self.send_header('Cache-Control', 'no-store')
        for k, v in head:
            self.send_header(k, v)
        self.end_headers()
        self.wfile.write(data)

    def allowed(self):
        """Only this window: other pages in the browser know neither the secret nor may they pretend to be this address."""
        host = self.headers.get('Host', '')
        cookie = f'editor={self.server.secret}'
        return host == f'127.0.0.1:{self.server.server_port}' and cookie in [c.strip() for c in self.headers.get('Cookie', '').split(';')]

    def do_GET(self):
        self.answer(self.get)

    def do_POST(self):
        self.answer(self.post)

    def answer(self, act):
        path, _, query = self.path.partition('?')
        self.query = dict(urllib.parse.parse_qsl(query))
        try:
            if path == '/' and self.query.get('key') == self.server.secret:
                self.reply(b'', 'text/html', 302, [('Location', '/'), ('Set-Cookie', f'editor={self.server.secret}; HttpOnly; SameSite=Strict; Path=/')])
            elif not self.allowed():
                self.close_connection = True
                self.reply(dict(error='not allowed'), code=403)
            else:
                act([urllib.parse.unquote(p) for p in path.strip('/').split('/')])
        except (ConnectionError, TimeoutError):
            self.close_connection = True
        except Exception as e:
            traceback.print_exc()
            self.close_connection = True
            try:
                self.reply(dict(error=str(e) or type(e).__name__), code=400 if isinstance(e, ValueError) else 500)
            except OSError:
                pass

    def dxt(self, pic):
        if not pic:
            return self.reply(dict(error='no such picture'), code=404)
        kind, w, h, data = pic
        self.reply(data, 'application/octet-stream', head=[('X-Kind', kind), ('X-Size', f'{w}x{h}')])

    def get(self, p):
        s = self.server
        if p[0] == 'api' and p[1] == 'live':
            return self.stay()
        if p[0] == 'api' and p[1] == 'start':
            s.ready.wait()
            if s.problem:
                return self.reply(dict(error=s.problem))
            g = s.game
            towns = {}
            for name, state in g.towns.values():
                towns.setdefault(state, []).append(name)
            return self.reply(dict(version=s.version(), folder=g.folder, teams=list(g.teams.values()), conferences=list(g.conferences.values()), groups=ratings.GROUPS,
                                   positions=ratings.POSITIONS, formula=ratings.FORMULA, states=gamefiles.STATES, towns={k: sorted(set(v)) for k, v in towns.items()},
                                   limits=edits_format.LIMITS, faces=sorted(edits_format.FACES), built=[v['key'] for k, v in gamefiles.custom_teams.NEW.items() if k in g.teams], project=s.project.load(), work=WORK, blank=uniform_paint.BLANK))
        if p[0] in ('api', 'dxt'):
            s.ready.wait()
        g = s.game
        if p[0] == 'api' and p[1] == 'roster':
            return self.reply(g.roster(int(p[2])))
        if p[0] == 'api' and p[1] == 'like':
            q = self.query
            return self.reply(g.like(q['pos'], int(q['ovr']), int(q['height']), int(q['weight'])))
        if p[0] == 'api' and p[1] == 'newroster':
            return self.reply(g.new_roster(int(self.query['like'])))
        if p[0] == 'api' and p[1] == 'uniforms':
            return self.reply(g.uniforms(int(p[2])))
        if p[0] == 'api' and p[1] == 'scene':
            return self.reply(g.scene(p[2]))
        if p[0] == 'api' and p[1] == 'figure':
            return self.reply(g.figure(), 'application/octet-stream')
        if p[0] == 'api' and p[1] == 'grain':
            return self.reply(g.grain(), 'application/octet-stream')
        if p[0] == 'dxt' and p[1] == 'field':
            return self.dxt(g.field(g.teams[int(p[2])]['field'] or field_paint.PLAIN))
        if p[0] == 'dxt' and p[1] == 'logo':
            return self.dxt(g.logo(int(p[2])))
        if p[0] == 'dxt':
            return self.dxt(g.texture(p[1], p[2]))
        if p[0] == 'pic':
            with open(s.project.pic(p[1]), 'rb') as f:
                return self.reply(f.read(), 'image/png')
        name = p[0] or 'index.html'
        path = os.path.join(HERE, 'web', os.path.basename(name))
        if len(p) > 1 or not os.path.isfile(path):
            return self.reply(dict(error='not found'), code=404)
        with open(path, 'rb') as f:
            self.reply(f.read(), TYPES.get(os.path.splitext(path)[1], 'application/octet-stream'), head=[('Content-Security-Policy',
                       "default-src 'self'; img-src 'self' data: blob:; style-src 'self' 'unsafe-inline'; font-src 'self' blob: data:; frame-ancestors 'none'")])

    def body(self):
        n = int(self.headers.get('Content-Length') or 0)
        if n > MOST:
            raise ValueError('that file is too large')
        return self.rfile.read(n)

    def post(self, p):
        s, data = self.server, self.body()
        if p[1] == 'save':
            s.project.save(json.loads(data))
            return self.reply(dict(ok=True))
        if p[1] == 'pic':
            if data[:8] != b'\x89PNG\r\n\x1a\n':
                raise ValueError('not a PNG picture')
            with open(s.project.pic(p[2]), 'wb') as f:
                f.write(data)
            return self.reply(dict(ok=True))
        if p[1] == 'open':
            return self.reply(s.project.bring(data, s.game))
        if p[1] == 'check':
            return self.reply(dict(problems=edits_format.check(json.loads(data), s.game.teams, s.sets)))
        if p[1] == 'export':
            edits = json.loads(data)
            problems = edits_format.check(edits, s.game.teams, s.sets)
            if any(x['stop'] for x in problems):
                return self.reply(dict(problems=problems))
            name = re.sub(r'[^\w .-]+', '', edits['about']['name']).strip(' .') or 'My edits'
            path = os.path.join(WORK, f'{name}.{edits_format.ENDING}')
            edits_format.write(path, edits_format.slim(edits, s.game.roster), s.project.pic)
            return self.reply(dict(path=path, size=os.path.getsize(path), problems=problems))
        if p[1] == 'show':              # the exported file in the Explorer
            path = os.path.normpath(os.path.join(WORK, os.path.basename(json.loads(data)['path'])))
            if os.path.exists(path):
                subprocess.Popen(f'explorer /select,"{path}"')
            return self.reply(dict(ok=True))
        self.reply(dict(error='not found'), code=404)

    def stay(self):
        """Open as long as the window is."""
        s = self.server
        with s.lock:
            s.live += 1
        try:
            self.send_response(200)
            self.send_header('Content-Type', 'text/event-stream')
            self.end_headers()
            while True:
                self.wfile.write(b': \n\n')
                self.wfile.flush()
                time.sleep(2)
        finally:
            with s.lock:
                s.live, s.last = s.live - 1, time.time()
            self.close_connection = True


def window(url):
    for base in (os.environ.get('ProgramFiles(x86)', ''), os.environ.get('ProgramFiles', ''), os.environ.get('LOCALAPPDATA', '')):
        for exe in (r'Microsoft\Edge\Application\msedge.exe', r'Google\Chrome\Application\chrome.exe'):
            path = os.path.join(base, exe)
            if base and os.path.exists(path):
                subprocess.Popen([path, f'--app={url}', '--window-size=1500,950'])
                return
    webbrowser.open(url)


def main(args):
    port, show, folder = 0, True, None
    while args:
        a = args.pop(0)
        if a == '--port':
            port = int(args.pop(0))
        elif a == '--no-window':
            show = False
        else:
            folder = a
    s = Server(port, folder or find_game())
    url = f'http://127.0.0.1:{s.server_port}/?key={s.secret}'
    threading.Thread(target=s.serve_forever, daemon=True).start()
    if show:
        window(url)
    else:
        print(url, flush=True)
    began = time.time()
    while True:
        time.sleep(1)
        with s.lock:
            gone = not s.live and (s.last and time.time() - s.last > 8 or not s.last and time.time() - began > 180)
        if gone and show:
            return


if __name__ == '__main__':
    main(sys.argv[1:])
