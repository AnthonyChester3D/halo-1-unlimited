"""tracker.py: the H1U Map Releases sheet on your own PC (Llama's release pipeline; plain Python 3, nothing to install).

    python tracker.py            serves the sheet at http://127.0.0.1:8770/ and opens it in the browser
    python tracker.py update     fetches new Send logs and rebuilds the sheet, without the page

Its folder (H:\\HaloMapPorter\\map_tracker) holds:
    index.html        the sheet
    maps.json         its data, made by build.py from Halo Map Porter's folder (the one above) and the Send logs
    calls.json        your calls (Pick, Library, Later, No; plays, looks, Promote/Support, wave, lists; notes), written
                      each time you change one
    picks.json        your Picks and lists ({"maps": [...], "packs": [...], "lists": {name: [...]}}), for other tools;
                      a converted map is its console key ("+CE Digsite/Deathtrap"), one not converted its .map name
    uploads\\          the Send logs bundles fetched so far, one folder each (named by time and code)
    logs.conf         the logs Worker's address and read key ("url = ...", "key = ..."), as fetch_logs.py takes them
    build.py, fetch_logs.py, library.py   the pieces it runs

The page's "Update now" button asks the logs Worker for Send logs not in uploads\\ yet, unpacks them there, and
rebuilds maps.json. Nothing leaves this PC but that request; the server answers only this PC (127.0.0.1)."""
import http.server
import json
import os
import socketserver
import subprocess
import sys
import threading
import time
import webbrowser

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.dirname(HERE)]   # (fetch_logs.py, library.py: beside this file, or the repo's tools folder)
PORT = int(os.environ.get('H1U_TRACKER_PORT', '8770'))
UPLOADS = os.environ.get('H1U_TRACKER_UPLOADS') or os.path.join(HERE, 'uploads')
CALLS = os.path.join(HERE, 'calls.json')
PICKS = os.path.join(HERE, 'picks.json')
MAPS = os.path.join(HERE, 'maps.json')
COLLECTIONS = {'calls': 'map', 'packcalls': 'pack'}
FIELDS = ('call', 'note', 'at', 'plays', 'looks', 'role', 'wave', 'lists')
CHOICES = {'call': (None, 'pick', 'library', 'later', 'no'), 'plays': (None, 'great', 'good', 'poor'),
           'looks': (None, 'great', 'good', 'dated'), 'role': (None, 'promote', 'support')}
MOST_LISTS, MOST_LIST_NAME = 12, 24

lock = threading.Lock()          # (calls.json and the update: one at a time)


def write_json(path, value):
    """written whole beside it first, then swapped in: a crash never leaves half a file"""
    temp = path + '.new'
    with open(temp, 'w', encoding='utf-8') as f:
        json.dump(value, f, indent=1, sort_keys=True, ensure_ascii=False)
    os.replace(temp, path)


def read_calls():
    try:
        with open(CALLS, encoding='utf-8') as f:
            data = json.load(f)
    except FileNotFoundError:
        data = {}
    return {name: dict(data.get(name) or {}) for name in COLLECTIONS}


def write_picks(data):
    lists = {}
    for k, v in data['calls'].items():
        for name in v.get('lists') or []:
            lists.setdefault(name, []).append(k)
    write_json(PICKS, {'maps': sorted(k for k, v in data['calls'].items() if v.get('call') == 'pick'),
                       'packs': sorted(k for k, v in data['packcalls'].items() if v.get('call') == 'pick'),
                       'lists': {name: sorted(maps) for name, maps in lists.items()}})


def save_call(collection, ident, doc):
    if collection not in COLLECTIONS or not isinstance(ident, str) or not ident or len(ident) > 200:
        raise ValueError('not a call')
    clean = {k: doc.get(k) for k in FIELDS if k in doc}
    if any(clean.get(k) not in values for k, values in CHOICES.items()) or not isinstance(clean.get('note', ''), (str, type(None))):
        raise ValueError('not a call')
    wave, lists = clean.get('wave'), clean.get('lists')
    if wave is not None and (not isinstance(wave, int) or isinstance(wave, bool) or not 1 <= wave <= 9):
        raise ValueError('a wave is 1 to 9')
    if lists is not None and (not isinstance(lists, list) or len(lists) > MOST_LISTS or
                              not all(isinstance(n, str) and 0 < len(n.strip()) <= MOST_LIST_NAME for n in lists)):
        raise ValueError('lists: at most %d names of up to %d letters' % (MOST_LISTS, MOST_LIST_NAME))
    clean[COLLECTIONS[collection]] = ident
    with lock:
        data = read_calls()
        data[collection][ident] = clean
        write_json(CALLS, data)
        write_picks(data)
    return clean


def move_calls():
    """calls made when the sheet had one row a .map name: each moved to its copy's row (one row a console key since
    2026-12-10). Several copies of that name: the one the row showed (in the library or the manager first, else its
    newest sweep, else the first key), and the others named so the call can be checked. What it did, a line each."""
    try:
        with open(MAPS, encoding='utf-8') as f:
            maps = json.load(f)['maps']
    except (FileNotFoundError, ValueError, KeyError):
        return []
    ids = {m['id'] for m in maps}
    by_file = {}
    for m in maps:
        if m.get('file') and m.get('keys'):
            by_file.setdefault(m['file'], []).append(m)
    said = []
    with lock:
        data = read_calls()
        olds = [k for k in data['calls'] if k not in ids and k in by_file]
        if not olds:
            return []
        for old in olds:
            copies = by_file[old]
            when = lambda m: (m.get('sweeps', {}).get(m.get('sweep_key') or '') or {}).get('when') or ''
            to = sorted(copies, key=lambda m: (not (m.get('library') or m.get('staged')), when(m) == '', [-ord(c) for c in when(m)], m['id']))[0]
            call = data['calls'].pop(old)
            if to['id'] in data['calls']:
                continue                    # (a call made on the new row already wins)
            call['map'] = to['id']
            data['calls'][to['id']] = call
            if len(copies) > 1:
                said.append('Your call on %s.map is now on %s (other maps of that name: %s). Check it went on the right one.' % (
                    old, to['id'][1:], ', '.join(m['id'][1:] for m in copies if m is not to)))
        write_json(CALLS, data)
        write_picks(data)
    return said


def logs_config():
    """logs.conf beside this file, else fetch_logs.py's own (~/.config/h1u/logs.conf or the environment)"""
    path = os.path.join(HERE, 'logs.conf')
    if os.path.exists(path):
        with open(path, encoding='utf-8') as f:
            for line in f:
                name, _, value = line.partition('=')
                if name.strip() == 'url':
                    os.environ.setdefault('H1U_LOGS_URL', value.strip())
                elif name.strip() == 'key':
                    os.environ.setdefault('H1U_LOGS_KEY', value.strip())
    import fetch_logs
    try:
        return fetch_logs, fetch_logs.config()
    except SystemExit:
        raise RuntimeError('no logs.conf: put the logs Worker\'s logs.conf in ' + HERE)


def update():
    """new Send logs fetched into uploads\\, then maps.json rebuilt: what happened, a line each"""
    said = []
    with lock:
        fetch_logs, (url, key) = logs_config()
        os.makedirs(UPLOADS, exist_ok=True)
        bundles = json.loads(fetch_logs.request('GET', '/v1/logs', url, key))
        new = [b for b in bundles if not os.path.exists(os.path.join(UPLOADS, b['name']))]
        for b in sorted(new, key=lambda b: b['name']):
            data = fetch_logs.request('GET', '/v1/logs/' + b['name'], url, key)
            with open(os.path.join(UPLOADS, b['name'] + '.oxlg'), 'wb') as f:
                f.write(data)
            fetch_logs.unpack(data, os.path.join(UPLOADS, b['name']))
            said.append('Fetched %s (%s, build %s, %d KB)' % (
                b.get('code') or b['name'], fetch_logs.SOURCES.get(b.get('source'), '?'), b.get('build'), len(data) // 1024))
        if not new:
            said.append('No new Send logs (%d on the Worker, all here already).' % len(bundles))
        temp = MAPS + '.new'
        run = subprocess.run([sys.executable, os.path.join(HERE, 'build.py'), temp], cwd=HERE, capture_output=True,
                             text=True, encoding='utf-8', errors='replace')
        if run.returncode or not os.path.exists(temp):
            raise RuntimeError('the sheet wasn\'t rebuilt: ' + (run.stderr or run.stdout).strip()[-1500:])
        os.replace(temp, MAPS)
        said.append('Rebuilt: ' + run.stdout.strip().splitlines()[-1] if run.stdout.strip() else 'Rebuilt.')
    return said + move_calls()


class Handler(http.server.BaseHTTPRequestHandler):
    def answer(self, code, body, kind='application/json; charset=utf-8'):
        if isinstance(body, (dict, list)):
            body = json.dumps(body, ensure_ascii=False)
        if isinstance(body, str):
            body = body.encode('utf-8')
        self.send_response(code)
        self.send_header('Content-Type', kind)
        self.send_header('Content-Length', str(len(body)))
        self.send_header('Cache-Control', 'no-store')
        self.end_headers()
        self.wfile.write(body)

    def file(self, path, kind):
        try:
            with open(path, 'rb') as f:
                self.answer(200, f.read(), kind)
        except FileNotFoundError:
            self.answer(404, {'error': os.path.basename(path) + ' isn\'t made yet: press Update now'})

    def do_GET(self):
        path = self.path.split('?')[0]
        if path in ('/', '/index.html'):
            self.file(os.path.join(HERE, 'index.html'), 'text/html; charset=utf-8')
        elif path == '/maps.json':
            self.file(MAPS, 'application/json; charset=utf-8')
        elif path == '/api/calls':
            with lock:
                self.answer(200, read_calls())
        else:
            self.answer(404, {'error': 'no such page'})

    def do_POST(self):
        # (only the page itself: a page from anywhere else can't change calls or start an update)
        if self.headers.get('X-H1U-Tracker') != '1':
            self.answer(403, {'error': 'not from the sheet'})
            return
        size = int(self.headers.get('Content-Length') or 0)
        body = self.rfile.read(size) if 0 < size <= 65536 else b'{}'
        try:
            ask = json.loads(body or b'{}')
            if self.path == '/api/call':
                self.answer(200, {'saved': save_call(ask.get('collection'), ask.get('id'), ask.get('doc') or {})})
            elif self.path == '/api/update':
                self.answer(200, {'said': update()})
            else:
                self.answer(404, {'error': 'no such action'})
        except Exception as ex:   # (said on the page, the server goes on)
            self.answer(500, {'error': str(ex) or ex.__class__.__name__})

    def log_message(self, form, *args):
        if self.path.startswith('/api/'):
            sys.stdout.write('%s %s\n' % (time.strftime('%H:%M:%S'), form % args))


class Server(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True


def main():
    if sys.argv[1:] == ['update']:
        for line in update():
            print(line)
        return
    for line in move_calls():
        print(line)
    try:
        server = Server(('127.0.0.1', PORT), Handler)
    except OSError:
        print('The sheet is already running (port %d): opening it.' % PORT)
        webbrowser.open('http://127.0.0.1:%d/' % PORT)
        return
    print('H1U Map Releases: http://127.0.0.1:%d/  (close this window to stop it)' % PORT)
    if not os.environ.get('H1U_TRACKER_NO_BROWSER'):
        threading.Timer(0.5, webbrowser.open, ['http://127.0.0.1:%d/' % PORT]).start()
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == '__main__':
    main()
