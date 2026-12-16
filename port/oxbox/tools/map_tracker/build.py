"""build.py OUT.json [SWEEP.csv]: the map tracker's data (tracker.py runs it: its "Update now" button) (Llama's release pipeline), one row a converted copy (by its console key,
"+<group>/<folder>": copies with the same .map name are different maps (a pack's own tags, a CE and an MCC version)),
plus one row a .map name played online but not converted:
HaloMaps catalog (Logs/HMT_Maps/downloaded_maps_catalog.csv: rating, author, date, conversion status), Halo Map
Tracker's popularity (newest Logs/HMT_Maps/halo-popular-*.csv), HMP's converted maps (output/Copy to Xbox maps:
group/folder = the console's key, link files = crossplay), the console sweep (the newest Send logs' perf/sweep.csv
unless given), the library (map_library/library.json), the maps marked on the console (every upload's perf/sweep_marks.txt).
Halo Map Porter's folder: H1U_TRACKER_ROOT, else the folder above this one (H:\\HaloMapPorter\\map_tracker); the Send logs
uploads: H1U_TRACKER_UPLOADS, else uploads\\ beside this file."""
import collections, csv, glob, json, os, re, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
PC = os.environ.get('H1U_TRACKER_ROOT') or os.path.dirname(HERE)
HMT = PC + '/Logs/HMT_Maps'
OUT_MAPS = PC + '/output/Copy to Xbox maps'
UPLOADS = os.environ.get('H1U_TRACKER_UPLOADS') or os.path.join(HERE, 'uploads')


def base(n):
    return os.path.splitext(os.path.basename(n.strip().replace('\\', '/')))[0].lower()


def num(v):
    try:
        return float(v)
    except (TypeError, ValueError):
        return None


rows = {}        # (by .map name: the HaloMaps catalog's and online play's facts, which name a .map file, not a copy)
copies = {}      # (by console key: one row each, the facts of its .map name copied in at the end)


def row(mid):
    if mid not in rows:
        rows[mid] = {'id': mid, 'name': None, 'author': None, 'rating': None, 'year': None, 'page': None,
                     'catalog': None, 'section': None, 'pop': None, 'keys': [], 'linked': [], 'sweep': None,
                     'library': None}
    return rows[mid]


def copy_row(key, file):
    if key not in copies:
        x = copies[key] = dict(row('\0'), id=key, file=file, keys=[key], linked=[], packs=[], folder=key.split('/')[-1])
        rows.pop('\0')
    return copies[key]


# 1. the HaloMaps catalog
for r in csv.DictReader(open(HMT + '/downloaded_maps_catalog.csv', encoding='utf-8-sig')):
    status = r['Processed Status'].strip()
    for f in re.split(r'[;|,]\s*', r['Extracted .map File(s)']):
        if not f.strip():
            continue
        x = row(base(f))
        if x['catalog'] and x['catalog'] == 'Converted':
            continue
        x['name'] = r['Map Name'].strip() or x['name']
        x['author'] = r['Author'].strip() or None
        x['rating'] = num(r['Rating'])
        m = re.search(r'(\d{4})\s*$', r['Release Date'] or '')
        x['year'] = int(m.group(1)) if m else None
        x['page'] = r['Download Page'] if (r['Download Page'] or '').startswith('https://') else None
        x['catalog'] = 'Converted' if status == 'Converted' else ('Failed' if status.startswith('Failed') else status)
        x['catalog_note'] = status[len('Failed: '):][:160] if status.startswith('Failed') else None
        x['section'] = 'Campaign' if r['Main Section'].startswith('Single') else 'Multiplayer'

# 2. popularity (Halo Map Tracker)
popular = sorted(glob.glob(HMT + '/halo-popular-*.csv'))
pop_date = re.search(r'(\d{4}-\d\d-\d\d)', popular[-1]).group(1) if popular else None
if popular:
    for r in csv.DictReader(open(popular[-1], encoding='utf-8-sig')):
        x = row(base(r['Map'] + '.map'))
        x['pop'] = {'score': num(r['Popularity']), 'hours': num(r['Player-hours']), 'draw': num(r['Draw']),
                    'servers': int(num(r['Servers']) or 0), 'as': r['Played as'], 'peak': int(num(r['Peak']) or 0),
                    'confidence': r['Confidence'], 'origin': r['Origin'][:120]}
        x['name'] = x['name'] or r['Map']

# 3. HMP's converted maps (the console's keys) and their links; packs = folders whose maps share a .shared file
packs = {}
for dirpath, dirs, files in os.walk(OUT_MAPS):
    dirs.sort()
    rel = os.path.relpath(dirpath, OUT_MAPS)
    if rel == '.':
        continue
    parts = rel.split(os.sep)
    if len(parts) > 2:
        continue
    if len(parts) == 1:
        shared = sorted(f for f in files if f.lower().endswith('.shared'))
        if shared:
            packs[parts[0]] = {'name': parts[0], 'shared': shared, 'maps': [], 'library': None,
                               'mb': round(sum(os.path.getsize(os.path.join(dirpath, f)) for f in shared) / 1048576, 1)}
    key = '+' + '/'.join(parts)
    found = [f for f in files if f.lower().endswith('.map') and '.hmp_' not in f]
    # (a folder holds one map: the console's key names the folder, and the Xbox plays the first .map it lists there;
    # a second one is a leftover: the newest is taken as the map, the others said on its row)
    found.sort(key=lambda f: -os.path.getmtime(os.path.join(dirpath, f)))
    for f in found:
        x = copy_row(key, base(f))
        x['extra_maps'] = found[1:]
        if parts[0] in packs:
            packs[parts[0]]['maps'].append({'id': key, 'key': key})
            packs[parts[0]]['mb'] = round(packs[parts[0]]['mb'] + os.path.getsize(os.path.join(dirpath, f)) / 1048576, 1)
            x['packs'] = [parts[0]]
        for g in files:
            if g.lower().endswith('.h1ulink'):
                kind = 'MCC' if g.lower().endswith('.mcc.h1ulink') else 'CE'
                if kind not in x['linked']:
                    x['linked'].append(kind)
        break

# each copy takes its .map name's facts (HaloMaps, online play); copies sharing a name show their folder's name and
# each other's keys (others); a name that has copies isn't a row of its own
by_file = collections.defaultdict(list)
for x in copies.values():
    by_file[x['file']].append(x)
for file, xs in by_file.items():
    facts = rows.pop(file, None) or {}
    for x in xs:
        for k in ('name', 'author', 'rating', 'year', 'page', 'catalog', 'catalog_note', 'section', 'pop'):
            if facts.get(k) is not None:
                x[k] = facts[k]
        if len(xs) > 1 or not x['name']:
            x['name'] = x['folder']
        x['others'] = sorted(y['id'] for y in xs if y is not x)
rows.update(copies)

# 4. the library: published = in the catalog last published (published2.oxlb, else published.oxlb: the manager's
# record of what the Xboxes see); staged = in the manager's list (library.json) but not published yet
sys.path[:0] = [HERE, os.path.dirname(HERE)]   # (library.py: beside this file, or in the repo's tools folder above)
import library as libtool
published_keys = set()
for name in ('published2.oxlb', 'published.oxlb'):
    path = PC + '/map_library/' + name
    if os.path.exists(path):
        try:
            published_keys = {libtool.item_key(i) for i in libtool.parse_library(open(path, 'rb').read(), name)['items']}
        except Exception as ex:
            print('the published catalog unreadable:', ex)
        break
lib = json.load(open(PC + '/map_library/library.json', encoding='utf-8'))
for it in lib.get('items', []):
    key = '+' + '/'.join(it['source'].replace('\\', '/').split('Copy to Xbox maps/')[-1].strip('/').split('/'))
    state = 'library' if libtool.item_key(it) in published_keys else 'staged'
    for x in rows.values():
        if key in x['keys']:
            if state == 'library':
                x['library'] = it['name']
            else:
                x['staged'] = it['name']
    if key[1:] in packs:
        packs[key[1:]]['library' if state == 'library' else 'staged'] = it['name']

# 5. the console sweep (newest Send logs unless given)
# (newest by the upload's folder name, which starts with its time: copies' file times say nothing)
sweeps = sorted(glob.glob(os.path.join(UPLOADS, '*', 'H1U', 'perf', 'sweep.csv')))
if len(sys.argv) <= 2 and not sweeps:
    sys.exit('no Send logs with a sweep in ' + UPLOADS)
sweep_path = sys.argv[2] if len(sys.argv) > 2 else sweeps[-1]
hdr = None
# (Send logs keeps a sweep.csv's last 1 MB: past that the file has no header line; take one from a pass file beside it)
for other in sorted(glob.glob(os.path.join(os.path.dirname(sweep_path), 'sweep_p*.csv'))):
    for line in open(other, encoding='latin1'):
        if line.startswith('status,'):
            hdr = next(csv.reader([line.strip()]))
            break
    if hdr:
        break
by = collections.defaultdict(list)
for line in open(sweep_path, encoding='latin1'):
    if line.startswith('#'):
        continue
    r = next(csv.reader([line]))
    if r and r[0] == 'status':
        hdr = r
        continue
    if not hdr or len(r) < len(hdr) - 1:     # (rows before v1.199 have no sweep_version column)
        continue
    d = dict(zip(hdr, r))
    # (v1.315: a campaign level's saved moment, "<key> moment <n>": one of the level's own runs, "m<n>")
    m = re.match(r'^(.*) moment (\d+)$', d['key'])
    if m:
        d = dict(d, key=m.group(1), run='m' + m.group(2))
    if ' spot ' in d['key'] or not d['key'].startswith('+'):
        continue
    if d['status'] == 'again':
        # (v1.296, perf/sweep_again.txt: the map's rows at that sweep version so far no longer count: measured again)
        v = by[(d['key'], d['identity'])]
        v[:] = [x for x in v if (num(x.get('sweep_version')) or 0) != (num(d.get('sweep_version')) or 0)]
        continue
    by[(d['key'], d['identity'])].append(d)
latest = {}
for (k, i), v in by.items():
    if not v:
        continue
    t = max(d['utc'] for d in v)
    if k not in latest or t > latest[k][0]:
        latest[k] = (t, v)
key_to_row = dict(copies)


def only_copy(path_or_key):
    """a console key HMP's output no longer has (a folder renamed, a test copy): the one copy of that .map name, if
    only one (several = can't tell which map it was)"""
    xs = by_file.get(base(path_or_key)) or []
    return xs[0] if len(xs) == 1 else None


for k, (t, v) in latest.items():
    x = key_to_row.get(k)
    if x is None:
        p = v[-1].get('path') or ''
        x = only_copy(p) if p else None
    if x is None:
        continue
    # (sweep version 10, v1.227: only the newest version's rows; 15 bots first, then 8, then 4 when one doesn't pass)
    version = lambda d: int(num(d.get('sweep_version')) or 0)
    top = max(version(d) for d in v)
    if top >= 10:
        v = [d for d in v if version(d) == top]
    runs = {}
    for d in v:
        if (d['run'] in ('0', '1', '2', '3') or d['run'].startswith('m')) and \
                (d['run'] not in runs or d['utc'] > runs[d['run']]['utc']):   # (3: a campaign level's; m<n>: its moments)
            runs[d['run']] = d
    bad = [d['status'] for d in runs.values() if d['status'] not in ('ok', 'fail_fps', 'skipped')]
    fps = {d['run']: num(d['avg_fps']) for d in runs.values() if d['status'] in ('ok', 'fail_fps')}
    slow = min(fps.values()) if fps else None
    passed = lambda r: (r in runs and runs[r]['status'] == 'ok' and (num(runs[r]['avg_fps']) or 0) >= 29 and
                        (num(runs[r].get('under25_pct')) or 0) < 2)
    by_fps = ('broken' if bad or not fps else 'ready' if slow >= 29 else 'nearly' if slow >= 22 else
              'slow' if slow >= 15 else 'too_slow')
    if top < 10 or '3' in runs or bad or not fps:
        verdict = by_fps
    elif passed('2'):
        verdict = 'ready'
    elif passed('1'):
        verdict = 'players8'
    elif passed('0'):
        verdict = 'players4'
    elif '1' not in runs or ('0' not in runs and '1' in fps):
        verdict = 'nearly' if fps.get('2', 0) >= 22 else by_fps     # (the step down not finished yet)
    else:
        verdict = 'too_slow'
    s = {'key': k, 'when': t[:10], 'build': v[-1]['build'], 'verdict': verdict, 'slowest': slow,
         'runs': [[d['run'], int(num(d['bots']) or 0), num(d['avg_fps']), d['status']] for d in
                  sorted(runs.values(), key=lambda d: d['run'])], 'problem': bad[0] if bad else None}
    x.setdefault('sweeps', {})[k] = s
    # (its own key's sweep is the copy's; another key's only while it has none)
    if x['sweep'] is None or (k in x['keys']) > (x['sweep']['key'] in x['keys']) or (
            (k in x['keys']) == (x['sweep']['key'] in x['keys']) and s['when'] > x['sweep']['when']):
        x['sweep'] = s

# 6. maps marked on the console (v1.221: White pressed in a sweep run -> perf/sweep_marks.txt), every upload's
# (v1.230: a line whose run is "unmarked" takes that key's marks back: White held again on a marked map)
seen, lines = set(), []
for path in sorted(glob.glob(os.path.join(UPLOADS, '*', 'H1U', 'perf', 'sweep_marks.txt'))):
    for r in csv.reader(open(path, encoding='latin1')):
        if not r or r[0].startswith('#') or r[0] == 'utc' or len(r) < 6 or (r[0], r[1], r[3]) in seen:
            continue
        seen.add((r[0], r[1], r[3]))
        lines.append(r)
for r in sorted(lines, key=lambda r: r[0]):
    x = key_to_row.get(r[1])
    if x is None:
        continue
    if r[3] == 'unmarked':
        x['marks'] = [k for k in x.get('marks', []) if k['key'] != r[1]]
        continue
    x.setdefault('marks', []).append({'when': r[0][:16], 'key': r[1], 'run': int(num(r[3]) or 0),
                                      'bots': int(num(r[4]) or 0)})

# rows worth tracking: converted for Xbox, or played online
out = [x for x in rows.values() if x['keys'] or x['pop']]
for x in out:
    x['name'] = x['name'] or x['id']
    x['stage'] = ('library' if x['library'] else
                  'wanted' if not x['keys'] else
                  'unswept' if not x['sweep'] else x['sweep']['verdict'])
    x.setdefault('packs', [])
    x.setdefault('others', [])
    x.setdefault('file', None if x['keys'] else x['id'])
    x.setdefault('sweeps', {})
    x.setdefault('marks', [])
    x['sweep_key'] = x['sweep']['key'] if x['sweep'] else None
    del x['sweep']                          # (the page takes it from sweeps[sweep_key])
json.dump({'built': time.strftime('%Y-%m-%d %H:%M'), 'popularity_date': pop_date,
           'sweep': os.path.relpath(sweep_path, UPLOADS).replace('\\', '/').split('/')[0],
           'maps': sorted(out, key=lambda x: x['id']),
           'packs': sorted(packs.values(), key=lambda p: p['name'].lower())}, open(sys.argv[1], 'w', encoding='utf-8'), separators=(',', ':'))
NAMES = {'wanted': 'wanted', 'unswept': 'not swept', 'too_slow': 'too slow', 'players4': 'up to 4 players',
         'players8': 'up to 8 players', 'nearly': 'nearly', 'ready': 'ready', 'library': 'in the library'}
print('%d maps: %s; %d marked on the Xbox' % (len(out), ', '.join('%d %s' % (n, NAMES.get(k, k)) for k, n in
      collections.Counter(x['stage'] for x in out).most_common()), sum(1 for x in out if x['marks'])))
