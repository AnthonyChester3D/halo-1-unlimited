"""library_manager.pyw: the map library's manager, on the owner's PC (docs/map_library.md). Double-click it (Windows:
Python from python.org, nothing else to install); it needs library.py and oxsign.py beside it.

The library's folder (chosen in Settings) holds:
    library.json     the library as it should be: each item's catalog fields, its source folder (Halo Map
                     Porter's "Copy to Xbox maps\\<group>\\<map>"), kept relative to this folder where it can be,
                     and "pick": true for H1U's Picks
    published2.oxlb  the catalog last published (format 2, signed), what the Xboxes see now; published.oxlb its
                     format 1 copy (older installers: the standalone maps), published_pictures.bin its pictures
    zips\\            each map's zip (a pack's: its shared part's), made from its source
    pictures\\        each map's preview.bin, by its SHA-256

Add maps (a map's folder, or a folder of them: HMP's "Crossplay"), Add a pack (a whole map pack's folder, made small:
its maps' folders and its .shared file: the pack, its shared part, and each of its maps, which the Xbox puts in
maps\\<pack>\\<map>\\, each downloadable alone), Pick / Unpick (H1U's Picks), Remove (or Restore), Check for changes
(each item made again from its source: one HMP made again shows Changed), then Publish: both catalogs signed with
the library key (its passphrase asked, or remembered by Windows for this login), with the popularity of each map
from the newest halo-popular-*.csv in the popularity folder (Settings), the new zips and the pictures file uploaded
to the library repository's release, the catalogs put in place of the old ones, and files nothing lists any more
deleted from the release. The players' installers see it at once.

GitHub: a fine-grained personal access token of the library's account, for the library repository alone, with
"Contents: Read and write" (Settings). Windows keeps it encrypted to your login (DPAPI), as oxsign.py remembers a
passphrase. (H1U_LIBRARY_TEST_API=http://host:port: a stand-in for GitHub, for testing.)
"""
import base64, hashlib, json, os, queue, re, struct, sys, threading, time, traceback, urllib.error, urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import library  # noqa: E402
import oxsign   # noqa: E402

import tkinter as tk                                    # noqa: E402
from tkinter import filedialog, messagebox, simpledialog, ttk  # noqa: E402

DEFAULT_REPO = 'h1u-librarian/map-library'
DEFAULT_TAG = 'library'
CATALOG, CATALOG2 = library.CATALOG, library.CATALOG2
TEST_API = os.environ.get('H1U_LIBRARY_TEST_API', '').rstrip('/')
API = TEST_API or 'https://api.github.com'
UPLOADS = TEST_API or 'https://uploads.github.com'
WEB = TEST_API or 'https://github.com'
# (the installer's list of library keys: in the repository, or a copy beside this)
LIBRARY_KEYS = next((p for p in (os.path.join(HERE, '..', 'installer', 'library_keys.txt'),
                                 os.path.join(HERE, 'library_keys.txt')) if os.path.exists(p)), '')
USER_AGENT = 'H1U-library-manager'


# ---- settings (this PC's: %LOCALAPPDATA%\Halo1Unlimited\library_manager.json) ----

def settings_path():
    return os.path.join(oxsign._settings_folder(), 'library_manager.json')


def load_settings():
    try:
        return json.load(open(settings_path(), encoding='utf-8'))
    except (OSError, ValueError):
        return {}


def save_settings(settings):
    os.makedirs(oxsign._settings_folder(), exist_ok=True)
    with open(settings_path(), 'w', encoding='utf-8') as f:
        json.dump(settings, f, indent=1)


def seal(text):
    """the token, kept so only this Windows login can read it (elsewhere, a test machine: only encoded)"""
    data = text.encode()
    if sys.platform == 'win32':
        return 'dpapi:' + base64.b64encode(oxsign._dpapi(data, True)).decode()
    return 'plain:' + base64.b64encode(data).decode()


def unseal(value):
    if not value:
        return ''
    kind, _, data = value.partition(':')
    data = base64.b64decode(data)
    return (oxsign._dpapi(data, False) if kind == 'dpapi' else data).decode()


# ---- the library (its folder) ----

PRIVATE = ('source', 'removed', 'with_pack')   # (library.json's own: not the catalog's)


def default_popularity(folder):
    """the popularity CSVs' folder beside the library's (HaloMapPorter\\Logs\\HMT_Maps), when it's there"""
    there = os.path.normpath(os.path.join(folder or '', '..', 'Logs', 'HMT_Maps'))
    return there if folder and os.path.isdir(there) else ''


class Library:
    def __init__(self, folder):
        self.folder = folder
        self.items = []          # (the library as it should be: catalog fields + 'source', 'removed', 'pick')
        self.published = []      # (the published catalog's items: format 2's when there is one)
        self.published_serial = 0
        self.published_format = 0
        self.published_pictures = {}   # (digest -> picture, from the published pictures file)
        self.load()

    def path(self, *parts):
        return os.path.join(self.folder, *parts)

    def load(self):
        try:
            data = json.load(open(self.path('library.json'), encoding='utf-8'))
            self.items = data.get('items', [])
        except (OSError, ValueError):
            self.items = []
        self.published_serial, self.published, self.published_format = 0, [], 0
        self.published_pictures = {}
        for name in ('published2.oxlb', 'published.oxlb'):
            try:
                published = library.parse_library(open(self.path(name), 'rb').read(), name)
            except (OSError, SystemExit):
                continue
            self.published_serial, self.published = published['serial'], published['items']
            self.published_format = published['format']
            if published['format'] == library.FORMAT:
                # (format 1's whole packs aren't format 2's: the library has them again only as Add a pack makes them)
                self.published = [p for p in self.published if not library.is_pack(p)]
            try:
                pictures = open(self.path('published_pictures.bin'), 'rb').read()
            except OSError:
                pictures = None
            library.resolve_pictures(published, pictures, self.published_pictures)
            for p in self.published:
                p.pop('picture', None)
            break

    def save(self):
        os.makedirs(self.folder, exist_ok=True)
        temp = self.path('library.json.new')
        with open(temp, 'w', encoding='utf-8') as f:
            json.dump({'about': 'Halo 1 Unlimited map library (library_manager.pyw)', 'items': self.items}, f,
                      indent=1)
        os.replace(temp, self.path('library.json'))

    def source(self, item):
        """an item's source folder (kept relative to the library's folder)"""
        return os.path.normpath(os.path.join(self.folder, item.get('source', '').replace('/', os.sep)))

    def relative(self, folder):
        try:
            return os.path.relpath(folder, self.folder).replace(os.sep, '/')
        except ValueError:
            return folder.replace(os.sep, '/')          # (another drive)

    def state(self, item):
        published = {library.item_key(p): p for p in self.published}
        old = published.get(library.item_key(item))
        if item.get('removed'):
            return 'To remove' if old else None
        if not old:
            return 'New'
        return 'Published' if library.same_item(old, item) else 'Changed'

    def rows(self):
        """(state, item) for each item in the catalog's order: the library's, and the published ones it has no record
        of (taken over)"""
        mine = {library.item_key(i) for i in self.items}
        rows = [(self.state(i), i) for i in self.items if self.state(i)]
        rows += [('Published (no source)', p) for p in self.published if library.item_key(p) not in mine]
        order = [item for _, item in rows]
        library.sort_items(order)
        at = {id(item): n for n, item in enumerate(order)}
        rows.sort(key=lambda r: at[id(r[1])])
        return rows

    def keep_zip(self, item, data):
        os.makedirs(self.path('zips'), exist_ok=True)
        zip_path = self.path('zips', item['file'])
        if not os.path.exists(zip_path):
            with open(zip_path + '.new', 'wb') as f:
                f.write(data)
            os.replace(zip_path + '.new', zip_path)

    def keep_pictures(self, pictures):
        """pictures (digest -> bytes) kept in pictures\\ (by their SHA-256)"""
        os.makedirs(self.path('pictures'), exist_ok=True)
        for digest, data in pictures.items():
            path = self.path('pictures', digest + '.bin')
            if not os.path.exists(path):
                with open(path + '.new', 'wb') as f:
                    f.write(data)
                os.replace(path + '.new', path)

    def picture(self, digest):
        """a picture by its SHA-256: kept in pictures\\, or the published pictures file's; None when there's none"""
        try:
            data = open(self.path('pictures', digest + '.bin'), 'rb').read()
            if hashlib.sha256(data).hexdigest() == digest:
                return data
        except OSError:
            pass
        return self.published_pictures.get(digest)

    def add(self, folder, group, say, pack=False):
        """a map's folder (or each in a folder of them) made into its zip and put in the library; pack: a whole pack's
        folder, made into the pack (its shared part) and an item for each of its maps"""
        pictures = {}
        if pack:
            triples = library.make_pack(folder, group, pictures=pictures)
            if triples[0][1] is None:
                say('skipped %s: %s' % (os.path.basename(os.path.normpath(folder)), triples[0][2]))
                return 0
        else:
            triples = [(m,) + library.make_item(m, group, pictures=pictures) for m in library.map_folders(folder)]
        self.keep_pictures(pictures)
        made = []
        for map_folder, item, data in triples:
            name = os.path.basename(os.path.normpath(map_folder))
            if item is None:
                say('skipped %s: %s' % (name, data))
                continue
            self.keep_zip(item, data)
            item['source'] = self.relative(map_folder)
            key = library.item_key(item)
            old = [i for i in self.items if library.item_key(i) == key]
            if old and old[0].get('pick'):
                item['pick'] = True
            shown = '%s/%s' % (item['pack'], name) if item.get('pack') else name
            if old and library.same_item(old[0], item) and old[0].get('preview') == item.get('preview') and \
                    not old[0].get('removed'):
                say('%s (%s): unchanged' % (shown, group))
            else:
                say('%s (%s): %s' % (shown, group, 'made again' if old else 'added'))
            self.items = [i for i in self.items if library.item_key(i) != key] + [item]
            made.append(item)
        if pack and made:
            # (a pack made again is what its folder has now: its maps gone from the folder go from the library too)
            name, group_key = made[0]['item'].lower(), made[0].get('group', '').lower()
            keys = {library.item_key(i) for i in made}
            for item in list(self.items):
                if item.get('pack', '').lower() == name and item.get('group', '').lower() == group_key and \
                        library.item_key(item) not in keys:
                    if self.state(item) == 'New':
                        self.items.remove(item)
                    else:
                        item['removed'] = True
                    say('%s/%s: not in the pack\'s folder any more: removed' % (item['pack'], item['item']))
        self.save()
        return len(made)

    def remake(self, item, pictures):
        """an item made again from its source: (fresh item, zip bytes) or (None, why not)"""
        source = self.source(item)
        if library.is_pack(item):
            return library.make_pack_item(source, item.get('group', ''))
        return library.make_item(source, item.get('group', ''), pack=item.get('pack') or None, pictures=pictures)

    def check(self, say, progress):
        """every item made again from its source: what changed"""
        changed = missing = 0
        for n, item in enumerate(list(self.items)):
            progress(n, len(self.items))
            if item.get('removed'):
                continue
            if not item.get('source'):
                say('%s: no source folder recorded (add it again to have one)' % item['item'])
                continue
            source = self.source(item)
            if not os.path.isdir(source):
                say('%s: its source isn\'t there (%s)' % (item['item'], source))
                missing += 1
                continue
            pictures = {}
            fresh, data = self.remake(item, pictures)
            if fresh is None:
                say('%s: %s' % (item['item'], data))
                continue
            self.keep_zip(fresh, data)
            self.keep_pictures(pictures)
            for key in PRIVATE + ('pick',):
                if key in item:
                    fresh[key] = item[key]
            if not library.same_item(fresh, item) or fresh.get('preview') != item.get('preview'):
                say('%s (%s): changed' % (item['item'], item.get('group', '')))
                changed += 1
            self.items[self.items.index(item)] = fresh
            if library.is_pack(item):
                there = {i['item'].lower() for i in self.items if i.get('pack', '').lower() == item['item'].lower()}
                for m in library.map_folders(source):
                    if m != source and os.path.basename(m).lower() not in there:
                        say('%s: a new map in its folder, %s (Add a pack again to take it)' % (
                            item['item'], os.path.basename(m)))
        progress(1, 1)
        self.save()
        say('Checked %d items: %d changed%s.' % (len(self.items), changed,
                                                ', %d sources missing' % missing if missing else ''))

    def wanted(self):
        """the catalog's items to publish: the library's, and published ones it has no record of (kept)"""
        mine = {library.item_key(i) for i in self.items}
        items = [dict({k: v for k, v in i.items() if k not in PRIVATE}, pick='1' if library.picked(i) else '')
                 for i in self.items if not i.get('removed')]
        items += [dict(p) for p in self.published if library.item_key(p) not in mine]
        library.sort_items(items)
        return items

    def toggle_pick(self, items):
        """H1U's Picks: the items picked, or unpicked when all of them are"""
        pick = not all(i.get('pick') for i in items)
        for item in items:
            if pick:
                item['pick'] = True
            else:
                item.pop('pick', None)
        self.save()
        return pick

    def remove(self, items, orphans=()):
        """items off the library at the next publish (a New one at once); a pack's maps go with it"""
        chosen = list(items)
        for item in items:
            if library.is_pack(item):
                for m in self.items:
                    if m.get('pack', '').lower() == item['item'].lower() and \
                            m.get('group', '').lower() == item.get('group', '').lower() and \
                            not m.get('removed') and m not in chosen:
                        m['with_pack'] = True
                        chosen.append(m)
        for item in chosen:
            if self.state(item) == 'New':
                self.items.remove(item)
            else:
                item['removed'] = True
        for p in orphans:
            self.items.append(dict(p, removed=True, source=''))
        self.save()

    def restore(self, items):
        """back in the library: a pack's map with its pack, a pack with the maps that went with it"""
        chosen = list(items)
        for item in items:
            for other in self.items:
                if other.get('group', '').lower() != item.get('group', '').lower():
                    continue
                if library.is_pack(item) and other.get('with_pack') and \
                        other.get('pack', '').lower() == item['item'].lower():
                    chosen.append(other)
                elif item.get('pack') and library.is_pack(other) and other['item'].lower() == item['pack'].lower():
                    chosen.append(other)
        for item in chosen:
            item.pop('removed', None)
            item.pop('with_pack', None)
        self.save()


def popularity(folder):
    """the newest halo-popular-*.csv's player-hours in folder: (table, its file) or (None, None)"""
    if not folder or not os.path.isdir(folder):
        return None, None
    return library.read_popular(folder)


def make_publication(lib, popular_folder, say):
    """what publishing makes now: (catalog bytes, catalog2 bytes, pictures file name or None, its bytes, items,
    left out [(item, why)]), not signed"""
    items = lib.wanted()
    pictures = {}
    for item in items:
        if item.get('preview'):
            data = lib.picture(item['preview'])
            if data is None:
                say('%s: its picture isn\'t here any more (Check for changes keeps it again)' % item['item'])
                item.pop('preview')
            else:
                pictures[item['preview']] = data
    table, csv_path = popularity(popular_folder)
    say('Popularity: %s.' % (os.path.basename(csv_path) if csv_path else 'no halo-popular-*.csv found: kept as '
                                                                          'published'))
    return library.make_catalogs(lib.published_serial + 1, items, pictures, lib.published, None, table)


def publish_library(lib, repo, tag, token, made, seed, say, set_progress):
    """made (make_publication's) signed with seed and published to the release: the files it needs uploaded, both
    catalogs swapped in, then the files nothing lists deleted; True when the release gives back both catalogs"""
    one, two, picture_name, picture_data, items, _ = made
    serial = lib.published_serial + 1
    catalog, catalog2 = sign_catalog(one, seed), sign_catalog(two, seed)
    hub = GitHub(repo, token)
    release = hub.release(tag)
    if release is None:
        say('Making the release "%s"...' % tag)
        release = hub.create_release(tag)
    assets = hub.assets(release)
    needed = {i['file'] for i in items}
    if picture_name:
        os.makedirs(lib.path('zips'), exist_ok=True)
        with open(lib.path('zips', picture_name) + '.new', 'wb') as f:
            f.write(picture_data)
        os.replace(lib.path('zips', picture_name) + '.new', lib.path('zips', picture_name))
        needed.add(picture_name)
    to_upload = [f for f in sorted(needed) if f not in assets]
    total = sum(os.path.getsize(lib.path('zips', f)) for f in to_upload)
    done_before = [0]
    say('%d files to upload (%.0f MB), %d there already.' % (len(to_upload), total / 1e6,
                                                             len(needed) - len(to_upload)))
    for n, name in enumerate(to_upload, 1):
        say('Uploading %s (%d of %d)...' % (name, n, len(to_upload)))
        hub.upload(release, name, lib.path('zips', name),
                   'application/zip' if name.endswith('.zip') else 'application/octet-stream',
                   lambda done, size: set_progress(done_before[0] + done, total))
        done_before[0] += os.path.getsize(lib.path('zips', name))
    # (the catalogs last: the files they list are all there by then; format 2's first, which installer 78 reads)
    for name, data, local in ((CATALOG2, catalog2, 'published2.oxlb'), (CATALOG, catalog, 'published.oxlb')):
        staged = lib.path(local + '.new')
        with open(staged, 'wb') as f:
            f.write(data)
        if name in assets:
            hub.delete_asset(assets[name])
        say('Putting %s (serial %d) in place...' % (name, serial))
        hub.upload(release, name, staged, 'application/octet-stream', lambda done, size: None)
        os.replace(staged, lib.path(local))
    if picture_name:
        with open(lib.path('published_pictures.bin'), 'wb') as f:
            f.write(picture_data)
    else:
        try:
            os.remove(lib.path('published_pictures.bin'))
        except OSError:
            pass
    hub.make_latest(release)
    # (then the files nothing lists any more: zips, old pictures files)
    stale = [a for name, a in assets.items() if name not in needed and
             (name.endswith('.zip') or re.match(r'pictures-[0-9a-f]{8}\.bin$', name))]
    for asset in stale:
        say('Deleting %s (not listed any more)...' % asset['name'])
        hub.delete_asset(asset)
    lib.items = [i for i in lib.items if not i.get('removed')]
    lib.save()
    lib.load()
    # (what players get now, checked)
    same = fetch_published(repo, tag, CATALOG2) == catalog2 and fetch_published(repo, tag, CATALOG) == catalog
    say('Published: %d items, serial %d. %s' % (
        len(items), serial, 'The release gives back exactly these catalogs.' if same else
        'The release\'s catalogs don\'t read back the same yet (GitHub may take a moment): Refresh from GitHub to '
        'check.'))
    set_progress(1, 1)
    return same


def refresh_published(lib, repo, tag, say):
    """what's published now (both catalogs, and the pictures file format 2's lists) kept in the library's folder"""
    data2 = fetch_published(repo, tag, CATALOG2)
    data = fetch_published(repo, tag, CATALOG)
    if data is None and data2 is None:
        say('Nothing published yet on %s.' % repo)
        return
    for name, got in (('published2.oxlb', data2), ('published.oxlb', data)):
        if got is None:
            try:
                os.remove(lib.path(name))
            except OSError:
                pass
        else:
            with open(lib.path(name), 'wb') as f:
                f.write(got)
    pictures = None
    if data2 is not None:
        line = library.parse_library(data2)['pictures']
        if line:
            pictures = fetch_published(repo, tag, line[0]) if '/' not in line[0] else None
            if pictures is None or hashlib.sha256(pictures).hexdigest() != line[2]:
                say('The published pictures file (%s) didn\'t come, or isn\'t the one the catalog lists.' % line[0])
                pictures = None
    if pictures is not None:
        with open(lib.path('published_pictures.bin'), 'wb') as f:
            f.write(pictures)
    lib.load()
    shown = data2 if data2 is not None else data
    size = struct.unpack_from('<I', shown, 8)[0]
    signed = shown[12 + size:12 + size + 4] == b'OXSG'
    say('Published: %d items, serial %d, format %d%s, %s.' % (
        len(lib.published), lib.published_serial, lib.published_format,
        '' if data2 is not None else ' (no catalog2.oxlb yet: the next publish makes it)',
        'signed' if signed else 'NOT signed'))


# ---- GitHub ----

class GitHub:
    def __init__(self, repo, token):
        self.repo, self.token = repo, token

    def call(self, method, url, body=None, headers=None, raw=False):
        headers = dict(headers or {})
        headers.setdefault('Accept', 'application/vnd.github+json')
        headers['Authorization'] = 'Bearer ' + self.token
        headers['User-Agent'] = USER_AGENT
        headers['X-GitHub-Api-Version'] = '2022-11-28'
        data = body
        if isinstance(body, (dict, list)):
            data = json.dumps(body).encode()
            headers['Content-Type'] = 'application/json'
        request = urllib.request.Request(url, data=data, method=method, headers=headers)
        try:
            with urllib.request.urlopen(request, timeout=600) as response:
                content = response.read()
        except urllib.error.HTTPError as e:
            text = e.read().decode('utf-8', 'replace')
            try:
                text = json.loads(text).get('message', text)
            except ValueError:
                pass
            raise GitHubError(e.code, text)
        if raw:
            return content
        return json.loads(content) if content else None

    def release(self, tag):
        """the release with this tag, or None"""
        try:
            return self.call('GET', '%s/repos/%s/releases/tags/%s' % (API, self.repo, tag))
        except GitHubError as e:
            if e.code == 404:
                return None
            raise

    def create_release(self, tag):
        try:
            return self.call('POST', '%s/repos/%s/releases' % (API, self.repo),
                             {'tag_name': tag, 'name': 'Map library', 'make_latest': 'true',
                              'body': 'The Halo 1 Unlimited map library: the installer\'s Map Library reads '
                                      'catalog.oxlb here. Managed with library_manager.pyw.'})
        except GitHubError as e:
            if e.code == 422:
                raise GitHubError(422, '%s (an empty repository can\'t have a release: on GitHub, add a README to '
                                       'it first)' % e.message)
            raise

    def assets(self, release):
        """all its files (name -> asset), page by page"""
        found, page = {}, 1
        while True:
            batch = self.call('GET', '%s/repos/%s/releases/%d/assets?per_page=100&page=%d' %
                              (API, self.repo, release['id'], page))
            for asset in batch:
                found[asset['name']] = asset
            if len(batch) < 100:
                return found
            page += 1

    def upload(self, release, name, path, content_type, progress):
        size = os.path.getsize(path)

        class Reader:
            def __init__(self):
                self.file, self.done, self.shown = open(path, 'rb'), 0, 0

            def read(self, n=-1):
                data = self.file.read(1 << 20 if n is None or n < 0 else n)
                self.done += len(data)
                if self.done - self.shown >= 1 << 20 or self.done == size:
                    self.shown = self.done
                    progress(self.done, size)
                return data

        reader = Reader()
        try:
            return self.call('POST', '%s/repos/%s/releases/%d/assets?name=%s' %
                             (UPLOADS, self.repo, release['id'], urllib.request.quote(name)), reader,
                             {'Content-Type': content_type, 'Content-Length': str(size)})
        finally:
            reader.file.close()

    def delete_asset(self, asset):
        self.call('DELETE', '%s/repos/%s/releases/assets/%d' % (API, self.repo, asset['id']))

    def make_latest(self, release):
        self.call('PATCH', '%s/repos/%s/releases/%d' % (API, self.repo, release['id']),
                  {'make_latest': 'true', 'draft': False, 'prerelease': False})


class GitHubError(Exception):
    def __init__(self, code, message):
        Exception.__init__(self, 'GitHub said %s: %s' % (code, message))
        self.code, self.message = code, message


def fetch_published(repo, tag, name=CATALOG):
    """a file players see now (the latest release's: a catalog), or None when there's none"""
    url = '%s/%s/releases/latest/download/%s' % (WEB, repo, name)
    request = urllib.request.Request(url, headers={'User-Agent': USER_AGENT})
    try:
        with urllib.request.urlopen(request, timeout=60) as response:
            return response.read()
    except urllib.error.HTTPError as e:
        if e.code == 404:
            return None
        raise


# ---- signing ----

def sign_catalog(data, seed):
    """the catalog with one signature by the seed's key (oxsign.py's catalog signing)"""
    public = oxsign.ed25519_public(seed)
    signature = oxsign.ed25519_sign(seed, oxsign.CATALOG_SIGNED_PREFIX + data)
    if not oxsign.ed25519_verify(public, oxsign.CATALOG_SIGNED_PREFIX + data, signature):
        raise RuntimeError('the signature didn\'t check out')
    return data + b'OXSG' + struct.pack('<I', 1) + oxsign.key_id(public) + signature


def trusted_by_installer(public):
    """whether the installer's library_keys.txt has this key (None: no library_keys.txt here)"""
    if not LIBRARY_KEYS:
        return None
    try:
        return any(k[2] == public for k in oxsign.load_trusted(LIBRARY_KEYS))
    except SystemExit:
        return None


# ---- the window ----

class App:
    def __init__(self, root):
        self.root = root
        self.settings = load_settings()
        self.library = None
        self.busy = False
        self.messages = queue.Queue()
        root.title('Halo 1 Unlimited map library')
        root.geometry('1080x640')
        root.minsize(760, 480)

        top = ttk.Frame(root, padding=(8, 8, 8, 0))
        top.pack(fill='x')
        self.summary = ttk.Label(top, text='', font=('TkDefaultFont', 10, 'bold'))
        self.summary.pack(side='left')
        ttk.Button(top, text='Settings...', command=self.open_settings).pack(side='right')
        self.folder_label = ttk.Label(root, text='', foreground='#57606a', padding=(8, 2, 8, 0))
        self.folder_label.pack(fill='x')

        columns = ('state', 'pick', 'group', 'folder', 'name', 'play', 'version', 'mb')
        middle = ttk.Frame(root, padding=8)
        middle.pack(fill='both', expand=True)
        self.tree = ttk.Treeview(middle, columns=columns, show='headings', selectmode='extended')
        for column, title, width, anchor in (('state', 'State', 130, 'w'), ('pick', 'Pick', 40, 'center'),
                                             ('group', 'Group', 90, 'w'), ('folder', 'Folder', 220, 'w'),
                                             ('name', 'Name', 260, 'w'), ('play', 'Play', 95, 'w'),
                                             ('version', 'Version', 60, 'center'), ('mb', 'MB', 70, 'e')):
            self.tree.heading(column, text=title)
            self.tree.column(column, width=width, anchor=anchor, stretch=column == 'name')
        scroll = ttk.Scrollbar(middle, orient='vertical', command=self.tree.yview)
        self.tree.configure(yscrollcommand=scroll.set)
        self.tree.pack(side='left', fill='both', expand=True)
        scroll.pack(side='right', fill='y')
        for state, colour in (('New', '#1a7f37'), ('Changed', '#9a6700'), ('To remove', '#cf222e'),
                              ('Published (no source)', '#6e7781')):
            self.tree.tag_configure(state, foreground=colour)

        buttons = ttk.Frame(root, padding=(8, 0, 8, 8))
        buttons.pack(fill='x')
        self.buttons = []
        for text, command in (('Add maps...', self.add_maps), ('Add a pack...', self.add_pack),
                              ('Pick / Unpick', self.pick), ('Remove', self.remove), ('Restore', self.restore),
                              ('Check for changes', self.check), ('Refresh from GitHub', self.refresh)):
            b = ttk.Button(buttons, text=text, command=command)
            b.pack(side='left', padx=(0, 6))
            self.buttons.append(b)
        self.publish_button = ttk.Button(buttons, text='Publish', command=self.publish)
        self.publish_button.pack(side='right')
        self.buttons.append(self.publish_button)

        bottom = ttk.Frame(root, padding=(8, 0, 8, 8))
        bottom.pack(fill='x')
        self.progress = ttk.Progressbar(bottom, mode='determinate', maximum=1000)
        self.progress.pack(fill='x')
        self.log = tk.Text(bottom, height=8, wrap='word', state='disabled', font=('Consolas', 9))
        self.log.pack(fill='x', pady=(6, 0))

        self.open_library()
        root.after(100, self.pump)
        if self.library:
            self.refresh()

    # (work in the background, its messages shown as they come)
    def pump(self):
        try:
            while True:
                kind, value = self.messages.get_nowait()
                if kind == 'say':
                    self.say_now(value)
                elif kind == 'progress':
                    self.progress['value'] = value
                elif kind == 'done':
                    self.busy = False
                    for b in self.buttons:
                        b.state(['!disabled'])
                    self.show()
                    if value:
                        value()
        except queue.Empty:
            pass
        self.root.after(100, self.pump)

    def say(self, text):
        self.messages.put(('say', text))

    def say_now(self, text):
        self.log.configure(state='normal')
        self.log.insert('end', time.strftime('%H:%M:%S  ') + text + '\n')
        self.log.see('end')
        self.log.configure(state='disabled')

    def set_progress(self, done, total):
        self.messages.put(('progress', 1000 * done / total if total else 0))

    def run(self, work, then=None):
        """work(), in the background (one thing at a time)"""
        if self.busy:
            return
        self.busy = True
        for b in self.buttons:
            b.state(['disabled'])

        def go():
            after = then
            try:
                result = work()
                if callable(result):
                    after = result
            except SystemExit as e:
                self.say('Stopped: %s' % e.code)
            except (GitHubError, urllib.error.URLError, OSError) as e:
                self.say('Stopped: %s' % e)
            except Exception as e:
                self.say('Stopped: %s' % e)
                self.say(traceback.format_exc().strip().splitlines()[-1])
            self.messages.put(('done', after))
        threading.Thread(target=go, daemon=True).start()

    def open_library(self):
        folder = self.settings.get('folder')
        if not folder:
            self.folder_label.configure(text='No library folder chosen: Settings...')
            self.library = None
        else:
            self.library = Library(folder)
            self.folder_label.configure(text='%s  ->  %s, release "%s"' % (
                folder, self.settings.get('repo', DEFAULT_REPO), self.settings.get('tag', DEFAULT_TAG)))
        self.show()

    def show(self):
        self.tree.delete(*self.tree.get_children())
        if not self.library:
            self.summary.configure(text='')
            return
        counts = {}
        rows = self.library.rows()
        plays = {}
        for _, item in rows:
            if item.get('pack') and item.get('play'):
                plays.setdefault((item['pack'].lower(), item.get('group', '').lower()), set()).add(item['play'])
        for state, item in rows:
            counts[state] = counts.get(state, 0) + 1
            play = item.get('play', '')
            if library.is_pack(item):
                found = plays.get((item['item'].lower(), item.get('group', '').lower()), set())
                play = play or ('campaign' if found == {'campaign'} else 'multiplayer' if found else '')
            folder = ('%s/%s' % (item['pack'], item['item']) if item.get('pack') else
                      '%s (pack)' % item['item'] if library.is_pack(item) else item['item'])
            self.tree.insert('', 'end', iid='|'.join(library.item_key(item)), tags=(state,), values=(
                state, 'Pick' if library.picked(item) else '', item.get('group', ''), folder, item['name'],
                play, item.get('version', ''), '%.1f' % (int(item['size']) / 1e6)))
        pending = sum(n for s, n in counts.items() if s in ('New', 'Changed', 'To remove'))
        self.summary.configure(text='%d items, %d published (serial %d, format %d)%s' % (
            sum(n for s, n in counts.items() if s != 'To remove'), len(self.library.published),
            self.library.published_serial, self.library.published_format,
            ', %d to publish' % pending if pending else ', nothing to publish'))

    def need_library(self):
        if not self.library:
            messagebox.showinfo('Map library', 'Choose the library\'s folder first (Settings).')
            return False
        return not self.busy

    def selected_keys(self):
        return set(tuple(i.split('|', 2)) for i in self.tree.selection())

    def selected(self):
        keys = self.selected_keys()
        return [i for i in self.library.items if library.item_key(i) in keys]

    # ---- the buttons ----

    def add_pack(self):
        if not self.need_library():
            return
        folder = filedialog.askdirectory(title='A whole map pack\'s folder (its maps\' folders and its .shared file)',
                                         initialdir=self.settings.get('last_add') or self.library.folder)
        if not folder:
            return
        folder = os.path.normpath(folder)
        self.settings['last_add'] = os.path.dirname(folder)
        save_settings(self.settings)
        problem = library.pack_problem(folder)
        if problem:
            messagebox.showinfo('Add a pack', '%s: %s.' % (os.path.basename(folder), problem))
            return
        group = simpledialog.askstring('Add a pack', '%s: %d maps, each downloadable alone with the pack\'s shared '
                                       'part. Its group (for example Classic packs):' % (
                                           os.path.basename(folder), len(library.map_folders(folder))),
                                       initialvalue='Packs', parent=self.root)
        if group is None:
            return
        self.say('Adding the pack %s (its shared part and each map)...' % folder)
        self.run(lambda: self.say('%d made.' % self.library.add(folder, group.strip(), self.say, pack=True)))

    def add_maps(self):
        if not self.need_library():
            return
        folder = filedialog.askdirectory(title='A map\'s folder, or a folder of them (HMP\'s Crossplay or Xbox)',
                                         initialdir=self.settings.get('last_add') or self.library.folder)
        if not folder:
            return
        folder = os.path.normpath(folder)
        self.settings['last_add'] = os.path.dirname(folder)
        save_settings(self.settings)
        maps = library.map_folders(folder)
        if not maps:
            messagebox.showinfo('Add maps', 'No map in %s (a map\'s folder has its .map in it).' % folder)
            return
        single = maps == [folder]
        default = os.path.basename(os.path.dirname(folder) if single else folder)
        group = simpledialog.askstring('Add maps', '%d map%s. Their group (HMP\'s output folder: Crossplay or Xbox):'
                                       % (len(maps), '' if len(maps) == 1 else 's'), initialvalue=default,
                                       parent=self.root)
        if group is None:
            return
        self.say('Adding %d map%s from %s...' % (len(maps), '' if len(maps) == 1 else 's', folder))
        self.run(lambda: self.say('%d made.' % self.library.add(folder, group.strip(), self.say)))

    def pick(self):
        if not self.need_library():
            return
        chosen = self.selected()
        if not chosen:
            if self.tree.selection():
                self.say('Only the library\'s own items can be picked (Remove and add again a published one with no '
                         'source).')
            return
        picked = self.library.toggle_pick(chosen)
        self.say('%s: %s.' % ('Picked' if picked else 'Unpicked', ', '.join(i['item'] for i in chosen)))
        self.show()

    def remove(self):
        if not self.need_library():
            return
        keys = self.selected_keys()
        mine = {library.item_key(i) for i in self.library.items}
        orphans = [p for p in self.library.published if library.item_key(p) in keys and library.item_key(p) not in mine]
        self.library.remove(self.selected(), orphans)
        self.show()

    def restore(self):
        if not self.need_library():
            return
        self.library.restore(self.selected())
        self.show()

    def check(self):
        if not self.need_library():
            return
        self.say('Making every map again from its source...')
        self.run(lambda: self.library.check(self.say, self.set_progress))

    def refresh(self):
        if not self.library or self.busy:
            return
        repo, tag = self.settings.get('repo', DEFAULT_REPO), self.settings.get('tag', DEFAULT_TAG)

        self.say('Looking at what\'s published...')
        self.run(lambda: refresh_published(self.library, repo, tag, self.say))

    def passphrase_seed(self, key):
        """the key's seed: remembered by Windows, else its passphrase asked (in the window)"""
        seed = oxsign._remembered_seed(key)
        if seed:
            return seed
        for attempt in range(3):
            answer = PassphraseDialog(self.root, key.name).result
            if answer is None:
                return None
            passphrase, remember = answer
            seed = key.unseal(passphrase)
            if seed:
                if remember and sys.platform == 'win32':
                    try:
                        with open(oxsign._remembered_path(key), 'wb') as f:
                            f.write(oxsign._dpapi(seed, True))
                    except OSError as e:
                        messagebox.showwarning('Signing', 'Couldn\'t remember it: %s' % e)
                return seed
            messagebox.showerror('Signing', 'Wrong passphrase.')
        return None

    def popularity_folder(self):
        return self.settings.get('popular') or default_popularity(self.settings.get('folder'))

    def publish(self):
        if not self.need_library():
            return
        lib = self.library
        rows = lib.rows()
        pending = [r for r in rows if r[0] in ('New', 'Changed', 'To remove')]
        if not pending and lib.published and lib.published_format == library.FORMAT2 and not messagebox.askyesno(
                'Publish', 'Nothing has changed since the last publish. Publish again anyway (for the newest '
                           'popularity numbers)?'):
            return
        token = unseal(self.settings.get('token', ''))
        key_path = self.settings.get('key')
        if not token or not key_path or not os.path.exists(key_path):
            messagebox.showinfo('Publish', 'Settings first: the library key (library.oxkey) and a GitHub token.')
            return
        try:
            key = oxsign.KeyFile(key_path)
        except SystemExit as e:
            messagebox.showerror('Publish', str(e.code))
            return
        trusted = trusted_by_installer(key.public)
        if trusted is False and not messagebox.askyesno(
                'Publish', 'The installer\'s library_keys.txt doesn\'t have the key %s: Xboxes won\'t take a catalog '
                           'signed with it. Publish anyway?' % key.name):
            return
        try:
            made = make_publication(lib, self.popularity_folder(), self.say)
        except SystemExit as e:
            messagebox.showerror('Publish', str(e.code))
            return
        items, dropped = made[4], made[5]
        mine = {library.item_key(x) for x in lib.items}
        missing = [i['file'] for i in items if not os.path.exists(lib.path('zips', i['file'])) and
                   library.item_key(i) in mine]
        if missing:
            messagebox.showerror('Publish', 'Some zips aren\'t in the library\'s zips folder (Check for changes makes '
                                            'them again): %s' % ', '.join(missing[:5]))
            return
        counts = {}
        for state, _ in pending:
            counts[state] = counts.get(state, 0) + 1
        packs = sum(1 for i in items if library.is_pack(i))
        left_out = ''
        if dropped:
            left_out = '\n\nLeft out: %s.' % '; '.join('%s (%s)' % (i['item'], why) for i, why in dropped[:6])
        if not messagebox.askyesno('Publish', 'Publish %d items (%d maps, %d pack%s; %s) as serial %d to %s?%s' % (
                len(items), len(items) - packs, packs, '' if packs == 1 else 's',
                ', '.join('%d %s' % (n, s.lower()) for s, n in sorted(counts.items())) or 'first time',
                lib.published_serial + 1, self.settings.get('repo', DEFAULT_REPO), left_out)):
            return
        seed = self.passphrase_seed(key)
        if not seed:
            return
        repo, tag = self.settings.get('repo', DEFAULT_REPO), self.settings.get('tag', DEFAULT_TAG)
        self.say('Publishing serial %d...' % (lib.published_serial + 1))
        self.run(lambda: publish_library(lib, repo, tag, token, made, seed, self.say, self.set_progress))

    def open_settings(self):
        if self.busy:
            return
        dialog = SettingsDialog(self.root, self.settings)
        if dialog.result:
            self.settings = dialog.result
            save_settings(self.settings)
            self.open_library()


class PassphraseDialog(simpledialog.Dialog):
    def __init__(self, parent, name):
        self.name = name
        simpledialog.Dialog.__init__(self, parent, 'Sign the catalog')

    def body(self, frame):
        ttk.Label(frame, text='Passphrase for the key "%s":' % self.name).grid(row=0, column=0, sticky='w')
        self.entry = ttk.Entry(frame, show='*', width=40)
        self.entry.grid(row=1, column=0, pady=4)
        self.remember = tk.BooleanVar(value=False)
        if sys.platform == 'win32':
            ttk.Checkbutton(frame, text='Remember it on this PC (Windows keeps it encrypted to your login)',
                            variable=self.remember).grid(row=2, column=0, sticky='w')
        return self.entry

    def apply(self):
        self.result = (self.entry.get(), self.remember.get())


class SettingsDialog(simpledialog.Dialog):
    def __init__(self, parent, settings):
        self.settings = dict(settings)
        simpledialog.Dialog.__init__(self, parent, 'Settings')

    def body(self, frame):
        self.values = {}
        rows = (('folder', 'Library folder', 'folder'), ('key', 'Library key (library.oxkey)', 'file'),
                ('repo', 'GitHub repository', None), ('tag', 'Release tag', None),
                ('popular', 'Popularity CSVs folder', 'folder'))
        defaults = {'repo': DEFAULT_REPO, 'tag': DEFAULT_TAG,
                    'popular': default_popularity(self.settings.get('folder'))}
        for n, (name, title, browse) in enumerate(rows):
            ttk.Label(frame, text=title).grid(row=n, column=0, sticky='w', pady=2)
            var = tk.StringVar(value=self.settings.get(name, defaults.get(name, '')))
            ttk.Entry(frame, textvariable=var, width=60).grid(row=n, column=1, pady=2)
            if browse:
                ttk.Button(frame, text='...', width=3, command=lambda v=var, b=browse: self.browse(v, b)).grid(
                    row=n, column=2, padx=2)
            self.values[name] = var
        n = len(rows)
        ttk.Label(frame, text='GitHub token').grid(row=n, column=0, sticky='w', pady=2)
        self.token = tk.StringVar(value='')
        ttk.Entry(frame, textvariable=self.token, width=60, show='*').grid(row=n, column=1, pady=2)
        ttk.Label(frame, text=('A token is saved (type a new one to replace it).' if self.settings.get('token') else
                               'None yet: the library account\'s fine-grained token, this repository only, '
                               '"Contents: Read and write".'), wraplength=480).grid(row=n + 1, column=1, sticky='w')
        ttk.Label(frame, text='Popularity: the newest halo-popular-*.csv (Halo Map Tracker\'s) in that folder, read at '
                              'each publish (empty: HaloMapPorter\\Logs\\HMT_Maps beside the library\'s folder).',
                  wraplength=480).grid(row=n + 2, column=1, sticky='w')

    def browse(self, var, kind):
        chosen = (filedialog.askdirectory(parent=self, initialdir=var.get() or None) if kind == 'folder' else
                  filedialog.askopenfilename(parent=self, filetypes=[('Signing key', '*.oxkey'), ('All', '*')]))
        if chosen:
            var.set(os.path.normpath(chosen))

    def apply(self):
        result = dict(self.settings)
        for name, var in self.values.items():
            result[name] = var.get().strip()
        if self.token.get().strip():
            result['token'] = seal(self.token.get().strip())
        self.result = result


def main():
    root = tk.Tk()
    try:
        ttk.Style().theme_use('vista' if sys.platform == 'win32' else 'clam')
    except tk.TclError:
        pass
    App(root)
    root.mainloop()


if __name__ == '__main__':
    main()
