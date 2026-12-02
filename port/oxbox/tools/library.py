"""library.py: the map library's files (docs/map_library.md), made on the PC from Halo Map Porter's output.

    python3 library.py build OUT FOLDER... [--group NAME] [--previous CATALOG] [--base URL] [--pack]
                                           [--picks FILE] [--popular CSV]
    python3 library.py show CATALOG

build: each FOLDER is a map's folder (a .map and what goes with it: info.txt, preview.bin, bots.txt, showcase.txt,
a .h1ulink), or a folder of them (HMP's "Copy to Xbox maps\\Crossplay": each folder in it with a .map is one; its name
is their group unless --group says another). OUT gets a zip for each map (<folder>-<first 8 hex of its SHA-256>.zip:
the same files always make the same zip, so an unchanged map keeps its file and isn't uploaded again), the pictures
file (pictures-<8 hex>.bin: the items' preview.bin), catalog2.oxlb (format 2: every item) and catalog.oxlb (format 1,
for older installers: the standalone maps only), NOT signed: sign both on the owner's PC with oxsign.py (python3
oxsign.py sign library.oxkey catalog.oxlb catalog2.oxlb).
--previous: the catalog now published (catalog2.oxlb, with its pictures file beside it; a format 1 catalog.oxlb works
but has no packs, pictures or dates), whose serial this one's goes past and whose items are kept when they aren't made
again (so a build can add one group at a time), with their pictures, picks, dates and popularity; the files to upload
are those it lists as new.
--base: where the zips are, when not beside the catalog (a URL ending in /).
--pack: each FOLDER is a whole map pack's folder (its maps' folders and its .shared file, as Halo Map Porter or
tagpool --pack make it): a "kind: pack" item whose download is its shared part (<pack>-shared-<8 hex>.zip: the pack
folder's own files, not its subfolders), and an item for each of its maps ("pack: <pack>", each zipped alone), which
the Xbox puts in maps\\<pack>\\<map>\\.
--picks: H1U's Picks, a line each: "<item>" (a standalone map or a pack) or "<pack>/<item>" (a pack's map); without
it, each item keeps the pick the previous catalog gave it.
--popular: Halo Map Tracker's halo-popular-*.csv (or the folder of them: the newest), each map's player-hours on
CE/OpenCE servers by its .map's name; without it, each item keeps the previous catalog's.

A folder's name is where the Xbox puts the map (maps\\Library\\<folder>\\, the library's maps together), and the map's
name in map sharing ("+Library/<folder>", which the game also finds as a copy put in maps\\<folder>\\ by hand), so it
must be the name the map has everywhere: Halo Map Porter's. At most 22 characters (the game's 30 for a pack's and its
map's together, "Library/" taking 8), and only what FATX allows.
"""
import csv, glob, hashlib, io, os, re, struct, sys, time, unicodedata, zipfile, zlib

MAGIC = b'OXLB'
FORMAT = 1            # catalog.oxlb: the standalone maps (installers before 78)
FORMAT2 = 2           # catalog2.oxlb: everything (installer 78, the game v1.224)
CATALOG, CATALOG2 = 'catalog.oxlb', 'catalog2.oxlb'
MAXIMUM_FOLDER = 22   # (the Xbox's maps\Library\<folder>: the game's 30 for "Library/<folder>")
MAXIMUM_NAME = 30     # (the game's, for a pack's name and its map's together: "<pack>/<map>")
MAXIMUM_ABOUT = 300
MAXIMUM_FILE = 199    # (the installer's fields: item 31, name 48, group 24, version 12, about 303, file 199)
MAXIMUM_PLAYERS = 15
MAXIMUM_LIST = 63     # (gametypes, genres)
MAXIMUM_LINE = 511    # (a catalog line, its '\n' not counted)
PICTURE_SIZE = 16384  # (preview.bin: 256 x 128 DXT1)
PICTURES_MAGIC = b'OXLP'
IDENTITY_PART = 65536
FATX_BAD = set('<>:"/\\|?*')
STORED = ('.map', '.zip')   # (Xbox maps are zlib inside already: 98% of their size when packed again)
REPEATED = ('link', 'sharedfile')   # (a line each)


def ascii_text(text):
    """the installer's font is ASCII: accents dropped, anything else as '?'"""
    text = unicodedata.normalize('NFKD', text)
    return ''.join(c if 32 <= ord(c) < 127 else '' if unicodedata.combining(c) else '?' for c in text)


def today():
    return time.strftime('%Y-%m-%d', time.gmtime())


def info_lines(path):
    """info.txt's lines (UTF-8, UTF-16 with a BOM, or ANSI; "|n" breaks a line), blank ones dropped"""
    data = open(path, 'rb').read()
    if data[:2] in (b'\xff\xfe', b'\xfe\xff'):
        text = data.decode('utf-16')
    else:
        try:
            text = data.decode('utf-8-sig')
        except UnicodeDecodeError:
            text = data.decode('cp1252', 'replace')
    lines = [line.strip() for line in text.replace('|n', '\n').splitlines()]
    return [line for line in lines if line]


def read_info(path):
    """info.txt: line 1 the name, then the description"""
    lines = info_lines(path)
    # (the description stops at Halo Map Porter's sections, "[Vehicles]"; "Version:" is a line of its own)
    about, version = [], ''
    for line in lines[1:]:
        if line.startswith('['):
            break
        if line.lower().startswith('version:'):
            version = line.split(':', 1)[1].strip()
        else:
            about.append(line)
    return (lines[0] if lines else ''), about, version


def info_fields(path):
    """info.txt's Players:, Gametypes: and Genres: lines (they stay in the description too): {'players': ...}"""
    fields = {}
    for line in info_lines(path)[1:]:
        if line.startswith('['):
            break
        key, _, value = line.partition(':')
        key = key.strip().lower()
        if key in ('players', 'gametypes', 'genres') and value.strip() and key not in fields:
            fields[key] = ascii_text(' '.join(value.split()))[:MAXIMUM_PLAYERS if key == 'players' else MAXIMUM_LIST]
            fields[key] = fields[key].strip()
    return fields


def about_text(lines):
    about = ascii_text('  '.join(lines))
    if len(about) > MAXIMUM_ABOUT:
        about = about[:MAXIMUM_ABOUT - 3].rsplit(' ', 1)[0] + '...'
    return about


def map_folders(folder):
    """a map's folder itself, or the folders in it that are maps'"""
    files = os.listdir(folder)
    if any(f.lower().endswith('.map') and os.path.isfile(os.path.join(folder, f)) for f in files):
        return [folder]
    return sorted(os.path.join(folder, f) for f in files if os.path.isdir(os.path.join(folder, f)) and
                  any(g.lower().endswith('.map') for g in os.listdir(os.path.join(folder, f))))


def folder_problem(name):
    if len(name) > MAXIMUM_FOLDER:
        return 'its name is longer than %d characters (the Xbox\'s Library pack\'s limit): rename it in HMP\'s output' % \
            MAXIMUM_FOLDER
    if any(c in FATX_BAD or not 32 <= ord(c) < 127 for c in name) or name != name.strip() or name.endswith('.'):
        return 'its name has characters an Xbox folder can\'t have'
    if '.hmp_' in name.lower():
        return 'its name has ".hmp_" in it (the game skips such folders)'
    return None


def shared_files(folder):
    """a pack folder's own .shared files (their names)"""
    return sorted(f for f in os.listdir(folder) if f.lower().endswith('.shared') and
                  os.path.isfile(os.path.join(folder, f)))


def pack_problem(folder):
    """a whole pack's folder: its name, and each of its maps' names with it, within the game's limit"""
    name = os.path.basename(os.path.normpath(folder))
    if len(name) > MAXIMUM_NAME - 2:
        return 'its name is longer than %d characters' % (MAXIMUM_NAME - 2)
    if any(c in FATX_BAD or not 32 <= ord(c) < 127 for c in name) or name != name.strip() or name.endswith('.'):
        return 'its name has characters an Xbox folder can\'t have'
    if '.hmp_' in name.lower() or name.lower() == 'library':
        return 'its name can\'t be "%s"' % name
    maps = [m for m in map_folders(folder) if m != folder]
    if not maps:
        return 'no map\'s folder in it (a pack\'s maps are each in a folder of their own)'
    if not shared_files(folder):
        return 'no .shared file in it (a pack made small has one beside its maps\' folders)'
    for m in maps:
        leaf = os.path.basename(m)
        if len(name) + 1 + len(leaf) > MAXIMUM_NAME:
            return '"%s/%s" is longer than the game\'s %d characters' % (name, leaf, MAXIMUM_NAME)
        if any(c in FATX_BAD or not 32 <= ord(c) < 127 for c in leaf) or leaf != leaf.strip() or leaf.endswith('.'):
            return '%s: its name has characters an Xbox folder can\'t have' % leaf
        if '.hmp_' in leaf.lower():
            return '%s: its name has ".hmp_" in it (the game skips such folders)' % leaf
    return None


def make_zip(folder, top_only=False):
    """the folder's files (top_only: not its subfolders') as a zip, the same bytes every time: (zip bytes, unpacked
    size, file count)"""
    names = []
    for root, dirs, files in os.walk(folder):
        dirs.sort()
        for f in sorted(files):
            names.append(os.path.relpath(os.path.join(root, f), folder).replace(os.sep, '/'))
        if top_only:
            break
    out = io.BytesIO()
    unpacked = 0
    with zipfile.ZipFile(out, 'w') as z:
        for name in names:
            if name.count('/') > 1 or len(name) > 42 * 2 or any(len(part) > 42 for part in name.split('/')):
                sys.exit('library: %s: %s is too deep or too long a name (an Xbox file or folder name: 42 characters '
                         'at most)' % (folder, name))
            data = open(os.path.join(folder, name), 'rb').read()
            info = zipfile.ZipInfo(name, (1980, 1, 1, 0, 0, 0))
            info.create_system = 0
            info.external_attr = 0
            info.compress_type = zipfile.ZIP_STORED if name.lower().endswith(STORED) else zipfile.ZIP_DEFLATED
            z.writestr(info, data, compresslevel=9)
            unpacked += len(data)
    return out.getvalue(), unpacked, len(names)


# ---- reading catalogs ----

def read_catalog(path):
    """(serial, items: a dict of each item's fields, in order)"""
    return parse_catalog(open(path, 'rb').read(), path)


def parse_catalog(data, path='the catalog'):
    library = parse_library(data, path)
    return library['serial'], library['items']


def parse_library(data, path='the catalog'):
    """a catalog, either format: {'format', 'serial', 'date', 'pictures': (file, size, sha256) or None, 'items'}; a
    pack's "shared:" read into its file, size, unpacked and sha256, its link and sharedfile lines as lists"""
    if data[:4] != MAGIC:
        sys.exit('library: %s isn\'t a catalog' % path)
    fmt, size = struct.unpack_from('<II', data, 4)
    text = data[12:12 + size].decode('ascii')
    library = {'format': fmt, 'serial': 0, 'date': '', 'pictures': None, 'items': []}
    item = None
    for line in text.split('\n'):
        key, _, value = line.partition(':')
        key, value = key.strip(), value.strip()
        if not key:
            item = None
            continue
        if key == 'item':
            item = {'item': value}
            library['items'].append(item)
        elif item is None:
            if key == 'serial':
                library['serial'] = int(value)
            elif key == 'date':
                library['date'] = value
            elif key == 'pictures' and len(value.split()) == 3:
                name, length, digest = value.split()
                library['pictures'] = (name, int(length), digest)
        elif key in REPEATED:
            item.setdefault(key, []).append(value)
        elif key == 'shared' and len(value.split()) == 4:
            item['file'], item['size'], item['unpacked'], item['sha256'] = value.split()
        else:
            item[key] = value
    return library


def read_pictures(data):
    """a pictures file's pictures (16384 bytes each), or None when it isn't one"""
    if not data or len(data) < 12 or data[:4] != PICTURES_MAGIC:
        return None
    version, count = struct.unpack_from('<II', data, 4)
    if version != 1 or len(data) != 12 + count * PICTURE_SIZE:
        return None
    return [data[12 + k * PICTURE_SIZE:12 + (k + 1) * PICTURE_SIZE] for k in range(count)]


def resolve_pictures(library, data, pictures):
    """a read catalog's items given their pictures' digests ('preview', as made items have) from its pictures file's
    bytes (data, checked against the catalog's pictures line), the pictures put in pictures (digest -> bytes); False
    when data isn't that file"""
    line = library.get('pictures')
    pieces = read_pictures(data) if line else None
    if pieces is None or len(data) != line[1] or hashlib.sha256(data).hexdigest() != line[2]:
        return False
    for item in library['items']:
        try:
            piece = pieces[int(item.get('picture', ''))]
        except (ValueError, IndexError):
            continue
        digest = hashlib.sha256(piece).hexdigest()
        pictures[digest] = piece
        item['preview'] = digest
    return True


# ---- writing them ----

def picked(item):
    return item.get('pick') in (True, 1, '1', 'true', 'True')


def is_pack(item):
    return item.get('kind') == 'pack'


def standalone(item):
    """a map in maps\\Library\\ (format 1's kind of item)"""
    return not is_pack(item) and not item.get('pack')


def item_lines(item, fmt=FORMAT2, volatile=True):
    """an item's catalog lines (volatile: also what each build works out again: added, popular, picture, and a pack's
    play, players, gametypes and genres, from its maps)"""
    lines = ['item: %s' % item['item']]

    def put(key, value):
        if value not in (None, '', []):
            lines.append('%s: %s' % (key, str(value).strip()))
    if fmt == FORMAT:
        for key in ('kind', 'name', 'group', 'about', 'version', 'file', 'size', 'unpacked', 'files', 'sha256'):
            put(key, item.get(key))
        return lines
    for key in ('kind', 'name', 'group', 'pack', 'about', 'version', 'play', 'players', 'gametypes', 'genres'):
        if volatile or not is_pack(item) or key not in ('play', 'players', 'gametypes', 'genres'):
            put(key, item.get(key))
    if volatile:
        put('added', item.get('added'))
    put('pick', '1' if picked(item) else None)
    if volatile:
        put('popular', item.get('popular'))
        put('picture', item.get('picture'))
    if is_pack(item):
        for name in item.get('sharedfile', []):
            put('sharedfile', name)
        put('shared', '%s %s %s %s' % (item['file'], item['size'], item['unpacked'], item['sha256']))
    else:
        put('identity', item.get('identity'))
        put('share', item.get('share'))
        for link in item.get('link', []):
            put('link', link)
        for key in ('file', 'size', 'unpacked', 'files', 'sha256'):
            put(key, item.get(key))
    return lines


def same_item(a, b):
    """whether two items publish the same (their pictures too, when both are known)"""
    if a.get('preview') and b.get('preview') and a['preview'] != b['preview']:
        return False
    return item_lines(a, volatile=False) == item_lines(b, volatile=False)


def catalog_bytes(serial, items, fmt=FORMAT, pictures=None, date=None):
    """a catalog's bytes: format 1 lists only the standalone maps (a pack's maps need its shared file); pictures: the
    pictures file's (file, size, sha256), for format 2"""
    lines = ['library: Halo 1 Unlimited map library', 'format: %d' % fmt, 'serial: %d' % serial,
             'date: %s' % (date or today())]
    if fmt == FORMAT2 and pictures:
        lines.append('pictures: %s %d %s' % pictures)
    lines.append('')
    for item in items:
        if fmt == FORMAT and not standalone(item):
            continue
        lines += item_lines(item, fmt)
        lines.append('')
    for line in lines:
        if len(line) > MAXIMUM_LINE:
            sys.exit('library: a catalog line is longer than %d characters: %s...' % (MAXIMUM_LINE, line[:60]))
    text = '\n'.join(lines).encode('ascii')
    return MAGIC + struct.pack('<II', fmt, len(text)) + text


def write_catalog(path, serial, items, fmt=FORMAT, pictures=None):
    with open(path, 'wb') as f:
        f.write(catalog_bytes(serial, items, fmt, pictures))


def pictures_file(items, pictures):
    """the pictures file (name, bytes) for items in catalog order, each item's 'picture' its index (the same picture
    stored once), or (None, None) when no item has one"""
    order, at = [], {}
    for item in items:
        item.pop('picture', None)
        digest = item.get('preview')
        if digest not in pictures:
            continue
        if digest not in at:
            at[digest] = len(order)
            order.append(pictures[digest])
        item['picture'] = str(at[digest])
    if not order:
        return None, None
    data = PICTURES_MAGIC + struct.pack('<II', 1, len(order)) + b''.join(order)
    return 'pictures-%s.bin' % hashlib.sha256(data).hexdigest()[:8], data


# ---- an item from a folder ----

def item_key(item):
    """an item is its folder in its pack (or the Library) in its group: the same folder in two groups is two versions
    of a map, one or the other on an Xbox; the same folder can be in two packs"""
    return item.get('pack', '').lower(), item['item'].lower(), item.get('group', '').lower()


def zip_name(folder_name, digest):
    """(GitHub renames an uploaded file with other characters: letters, digits, '-', '.', '_' between them)"""
    safe = ''.join(c if c.isalnum() or c in '-.' else '_' for c in folder_name)
    while '__' in safe:
        safe = safe.replace('__', '_')
    return '%s-%s.zip' % (safe.strip('_.-') or 'map', digest[:8])


def map_file(folder):
    """the folder's .map (the first by name)"""
    maps = sorted(f for f in os.listdir(folder) if f.lower().endswith('.map') and
                  os.path.isfile(os.path.join(folder, f)))
    return maps[0] if maps else None


def map_facts(path):
    """a .map's play (campaign or multiplayer: its header's scenario type, a u16 at 0x60: 0 or 1), identity (its
    size, CRC-32 of its first and of its last 64 KiB, all of it when it's smaller) and share (map sharing's identity,
    the game's hmp_share.c map_head_read: a converted map's standalone build's size and checksum from its shared
    reference at 0x700, else the file's size and the header's checksum at 0x64; None for no header)"""
    size = os.path.getsize(path)
    with open(path, 'rb') as f:
        head = f.read(IDENTITY_PART)
        f.seek(max(0, size - IDENTITY_PART))
        tail = f.read(IDENTITY_PART)
    kind = struct.unpack_from('<H', head, 0x60)[0] if len(head) >= 0x800 and head[:4] == b'daeh' else None
    play = {0: 'campaign', 1: 'multiplayer'}.get(kind)
    share = None
    if len(head) >= 0x800:
        share_size, share_chk = size, struct.unpack_from('<I', head, 0x64)[0]
        if head[0x700:0x704] == b'drhs' and 1 <= struct.unpack_from('<I', head, 0x704)[0] <= 4:
            share_size, share_chk = struct.unpack_from('<II', head, 0x730)
        share = '%d %08x' % (share_size, share_chk)
    return play, '%d %08x %08x' % (size, zlib.crc32(head), zlib.crc32(tail)), share


def link_lines(folder):
    """the ce and mcc lines of the folder's .h1ulink files (runs of spaces as one)"""
    links = []
    for name in sorted(f for f in os.listdir(folder) if f.lower().endswith('.h1ulink')):
        for line in open(os.path.join(folder, name), 'rb').read().decode('utf-8', 'replace').splitlines():
            parts = line.split()
            if parts and parts[0] in ('ce', 'mcc'):
                line = ' '.join(parts)
                # (an accented name wouldn't match the PC's once made ASCII: left out)
                if all(32 <= ord(c) < 127 for c in line) and len('link: ' + line) <= MAXIMUM_LINE:
                    links.append(line)
    return links


def make_item(folder, group, base='', pack=None, pictures=None):
    """a map's folder as an item (pack: the pack it's in, by name: it's checked with it, pack_problem): (its catalog
    fields, its zip's bytes), or (None, why not). pictures: its preview.bin put in it (digest -> bytes), the digest in
    the item's 'preview'; its .map's name in 'map'"""
    name = os.path.basename(os.path.normpath(folder))
    problem = None if pack else folder_problem(name)
    if problem:
        return None, problem
    data, unpacked, count = make_zip(folder)
    digest = hashlib.sha256(data).hexdigest()
    title, about, version = ('', [], '')
    info = os.path.join(folder, 'info.txt')
    if os.path.isfile(info):
        title, about, version = read_info(info)
    item = {'item': name, 'name': ascii_text(title)[:48].strip() or name, 'about': about_text(about),
            'group': ascii_text(group or '')[:24], 'file': base + zip_name(name, digest), 'size': str(len(data)),
            'unpacked': str(unpacked), 'files': str(count), 'version': ascii_text(version)[:12], 'sha256': digest}
    if len(item['file']) > MAXIMUM_FILE:
        return None, 'its zip\'s address is longer than %d characters' % MAXIMUM_FILE
    if pack:
        item['pack'] = pack
    if os.path.isfile(info):
        item.update(info_fields(info))
    the_map = map_file(folder)
    if the_map:
        item['map'] = the_map
        play, item['identity'], share = map_facts(os.path.join(folder, the_map))
        if share:
            item['share'] = share
        if play:
            item['play'] = play
    item['link'] = link_lines(folder)
    preview = os.path.join(folder, 'preview.bin')
    if os.path.isfile(preview) and os.path.getsize(preview) == PICTURE_SIZE:
        picture = open(preview, 'rb').read()
        item['preview'] = hashlib.sha256(picture).hexdigest()
        if pictures is not None:
            pictures[item['preview']] = picture
    return item, data


def make_pack_item(folder, group, base=''):
    """a whole pack's folder as its own item, kind: pack: (its fields, its shared part's zip: the folder's own files),
    or (None, why not)"""
    name = os.path.basename(os.path.normpath(folder))
    problem = pack_problem(folder)
    if problem:
        return None, problem
    data, unpacked, count = make_zip(folder, top_only=True)
    digest = hashlib.sha256(data).hexdigest()
    item = {'item': name, 'kind': 'pack', 'name': name, 'group': ascii_text(group or '')[:24],
            'file': base + zip_name(name + '-shared', digest), 'size': str(len(data)), 'unpacked': str(unpacked),
            'files': str(count), 'sha256': digest, 'sharedfile': shared_files(folder)}
    if len(item['file']) > MAXIMUM_FILE:
        return None, 'its zip\'s address is longer than %d characters' % MAXIMUM_FILE
    info = os.path.join(folder, 'info.txt')
    if os.path.isfile(info):
        title, about, version = read_info(info)
        item.update({'name': ascii_text(title)[:48].strip() or name, 'about': about_text(about),
                     'version': ascii_text(version)[:12]})
        own = info_fields(info)
        item.update(own)
        item['own'] = sorted(own)      # (from its own info.txt: not worked out from its maps)
    return item, data


def make_pack(folder, group, base='', pictures=None):
    """a whole pack's folder: [(folder, item, zip bytes)] for the pack (its shared part) and each of its maps; an item
    None: why not in its zip's place (the pack's own first: nothing else then)"""
    pack, data = make_pack_item(folder, group, base)
    if pack is None:
        return [(folder, None, data)]
    return [(folder, pack, data)] + [(m,) + make_item(m, group, base, pack['item'], pictures)
                                     for m in map_folders(folder)]


# ---- what a build works out ----

def players_range(text):
    numbers = [int(n) for n in re.findall(r'\d+', text or '')]
    return (min(numbers), max(numbers)) if numbers else None


def joined(values):
    """comma lists together, each name once, by name"""
    seen = {}
    for value in values:
        for part in (value or '').split(','):
            part = part.strip()
            if part and part.lower() not in seen:
                seen[part.lower()] = part
    return ', '.join(sorted(seen.values(), key=str.lower))


def read_popular(path):
    """Halo Map Tracker's halo-popular-*.csv (or a folder of them: the newest, by name): ({.map name lowercased,
    without .map: player-hours}, the file read), as the map tracker (build.py) reads it; (None, None): none there"""
    if os.path.isdir(path):
        found = sorted(glob.glob(os.path.join(path, 'halo-popular-*.csv')))
        if not found:
            return None, None
        path = found[-1]
    table = {}
    for row in csv.DictReader(open(path, encoding='utf-8-sig')):
        name = os.path.splitext(os.path.basename((row.get('Map') or '').strip().replace('\\', '/') + '.map'))[0]
        try:
            table[name.lower()] = float(row.get('Player-hours') or '')
        except ValueError:
            pass
    return table, path


def read_picks(path):
    """a picks file: "<item>" or "<pack>/<item>" a line (# comments)"""
    picks = set()
    for line in open(path, encoding='utf-8-sig'):
        line = line.split('#', 1)[0].strip()
        if line:
            picks.add(line.replace('\\', '/').lower())
    return picks


def complete(items):
    """the items whose pack is there (a pack's map can't be installed without it; a pack without maps gives
    nothing): (items kept, [(item, why) left out])"""
    packs = {(i['item'].lower(), i.get('group', '').lower()) for i in items if is_pack(i)}
    having = {(i['pack'].lower(), i.get('group', '').lower()) for i in items if i.get('pack') and not is_pack(i)}
    kept, dropped = [], []
    for item in items:
        if item.get('pack') and not is_pack(item) and \
                (item['pack'].lower(), item.get('group', '').lower()) not in packs:
            dropped.append((item, 'its pack (%s) isn\'t in the library' % item['pack']))
        elif is_pack(item) and (item['item'].lower(), item.get('group', '').lower()) not in having:
            dropped.append((item, 'none of its maps is in the library'))
        else:
            kept.append(item)
    return kept, dropped


def finish(items, previous=(), picks=None, popular=None):
    """format 2's worked-out fields: added (the published catalog's, else today), pick (picks: a set of "<item>" /
    "<pack>/<item>"; None: as each item has it, or previous had it when it has none), popular (popular: player-hours
    by .map name; None: as before), and a pack's play, players, gametypes, genres, popular and picture from its maps"""
    before = {item_key(p): p for p in previous}
    for item in items:
        old = before.get(item_key(item), {})
        item['added'] = old.get('added') or item.get('added') or today()
        if picks is not None:
            name = ('%s/%s' % (item['pack'], item['item']) if item.get('pack') else item['item']).lower()
            item['pick'] = '1' if name in picks else ''
        elif 'pick' not in item and picked(old):
            item['pick'] = '1'
        if not is_pack(item):
            if popular is not None and item.get('map'):
                hours = popular.get(os.path.splitext(item['map'])[0].lower())
                item['popular'] = '%.1f' % hours if hours is not None else ''
            elif not item.get('popular') and old.get('popular'):
                item['popular'] = old['popular']
    for pack in [i for i in items if is_pack(i)]:
        maps = [i for i in items if not is_pack(i) and i.get('pack', '').lower() == pack['item'].lower() and
                i.get('group', '').lower() == pack.get('group', '').lower()]
        maps.sort(key=lambda i: (i['name'].lower(), i['item'].lower()))
        plays = [i.get('play') for i in maps if i.get('play')]
        if plays:
            pack['play'] = 'campaign' if all(p == 'campaign' for p in plays) else 'multiplayer'
        own = pack.get('own', [])
        if 'players' not in own:
            # (only when every map says: one without would make it look smaller than it is)
            ranges = [players_range(i.get('players')) for i in maps]
            pack['players'] = ''
            if maps and all(ranges):
                low, high = min(r[0] for r in ranges), max(r[1] for r in ranges)
                pack['players'] = ('%d-%d' % (low, high) if low != high else str(low))[:MAXIMUM_PLAYERS]
        for key in ('gametypes', 'genres'):
            if key not in own:
                pack[key] = joined(i.get(key) for i in maps)[:MAXIMUM_LIST].strip(' ,')
        hours = [float(i['popular']) for i in maps if i.get('popular')]
        pack['popular'] = '%.1f' % sum(hours) if hours else (pack.get('popular', '') if popular is None else '')
        previews = [i['preview'] for i in maps if i.get('preview')]
        if previews:
            pack['preview'] = previews[0]
        else:
            pack.pop('preview', None)


def sort_items(items):
    """the catalog's order: the standalone maps by group and name, then each pack followed by its maps"""
    packs = {(i['item'].lower(), i.get('group', '').lower()): i for i in items if is_pack(i)}

    def key(item):
        group = item.get('group', '').lower()
        if standalone(item):
            return (0, group, item['name'].lower(), item['item'].lower(), 0, '', '')
        name = (item['item'] if is_pack(item) else item['pack']).lower()
        pack = packs.get((name, group), {'name': name})
        return (1, group, pack['name'].lower(), name, 0 if is_pack(item) else 1, item['name'].lower(),
                item['item'].lower())
    items.sort(key=key)


def make_catalogs(serial, items, pictures, previous=(), picks=None, popular=None, base=''):
    """both catalogs and the pictures file from the items (worked out and put in order here): (catalog.oxlb's bytes,
    catalog2.oxlb's, the pictures file's name or None, its bytes, the items listed, [(item, why) left out])"""
    items, dropped = complete(items)
    finish(items, previous, picks, popular)
    sort_items(items)
    name, data = pictures_file(items, pictures)
    line = (base + name, len(data), hashlib.sha256(data).hexdigest()) if name else None
    date = today()
    return (catalog_bytes(serial, items, FORMAT, date=date), catalog_bytes(serial, items, FORMAT2, line, date),
            name, data, items, dropped)


# ---- by hand ----

def read_previous(path, pictures):
    """the published catalog's items (format 2's when there's a catalog2.oxlb beside a format 1 one) and their
    pictures, from the pictures file beside it: (serial, items, its pictures file's name or None)"""
    library = parse_library(open(path, 'rb').read(), path)
    beside = os.path.join(os.path.dirname(path), CATALOG2)
    if library['format'] == FORMAT and os.path.isfile(beside):
        print('--previous: %s (format 2) beside it read instead' % beside)
        path, library = beside, parse_library(open(beside, 'rb').read(), beside)
    items = library['items']
    if library['format'] == FORMAT:
        for item in [i for i in items if is_pack(i)]:
            print('  not kept: %s, format 1\'s whole pack in one zip (make it again with --pack)' % item['item'])
        items = [i for i in items if not is_pack(i)]
    if library['pictures']:
        there = os.path.join(os.path.dirname(path), os.path.basename(library['pictures'][0]))
        data = open(there, 'rb').read() if os.path.isfile(there) else None
        if not resolve_pictures(library, data, pictures):
            print('  %s isn\'t beside %s (or isn\'t the one it lists): the items kept have no pictures' % (
                os.path.basename(library['pictures'][0]), path))
    for item in items:
        item.pop('picture', None)
    return library['serial'], items, library['pictures'][0] if library['pictures'] else None


def build(out, folders, group=None, previous=None, base=None, pack=False, picks=None, popular=None):
    os.makedirs(out, exist_ok=True)
    base = base or ''
    pictures = {}
    serial, before, published_pictures = read_previous(previous, pictures) if previous else (0, [], None)
    kept = list(before)
    published = {item['file'] for item in before}
    table = None
    if popular:
        table, popular = read_popular(popular)
        print('popularity: %s' % (popular or 'no halo-popular-*.csv there'))
    seen = set()
    made, new = [], []
    for given in folders:
        if pack:
            triples = make_pack(given, group or '', base, pictures)
            if triples[0][1] is None:
                print('  skipped %s: %s' % (os.path.basename(os.path.normpath(given)), triples[0][2]))
                continue
            name = triples[0][1]['item'].lower()
            # (a pack made again is what its folder has now: maps gone from it go from the library)
            kept = [i for i in kept if not ((i['item'] if is_pack(i) else i.get('pack', '')).lower() == name and
                                            i.get('group', '').lower() == triples[0][1]['group'].lower())]
        else:
            triples = []
            for folder in map_folders(given):
                in_group = group or (os.path.basename(os.path.normpath(given)) if folder != given else '')
                triples.append((folder,) + make_item(folder, in_group, base, None, pictures))
        for folder, item, data in triples:
            if item is None:
                print('  skipped %s: %s' % (os.path.basename(os.path.normpath(folder)), data))
                continue
            if item_key(item) in seen:
                print('  skipped %s: a second folder of that name in the group' % item['item'])
                continue
            seen.add(item_key(item))
            with open(os.path.join(out, item['file'][len(base):]), 'wb') as f:
                f.write(data)
            made.append(item)
            if item['file'] not in published:
                new.append(item['file'])
    names = {item_key(item) for item in made}
    items = [item for item in kept if item_key(item) not in names] + made
    one, two, picture_name, picture_data, items, dropped = make_catalogs(
        serial + 1, items, pictures, before, read_picks(picks) if picks else None, table, base)
    for item, why in dropped:
        print('  left out %s: %s' % (item['item'], why))
    if picture_name:
        with open(os.path.join(out, picture_name), 'wb') as f:
            f.write(picture_data)
        if base + picture_name != published_pictures:
            new.append(base + picture_name)
    for name, data in ((CATALOG, one), (CATALOG2, two)):
        with open(os.path.join(out, name), 'wb') as f:
            f.write(data)
    print('%s: %d items (%d made now), serial %d, not signed; %s: its %d standalone maps' % (
        os.path.join(out, CATALOG2), len(items), len(made), serial + 1, CATALOG, sum(map(standalone, items))))
    print('new files to upload (%d): %s' % (len(new), ', '.join(new) if new else 'none'))
    listed = {os.path.basename(i['file']) for i in items} | {picture_name}
    stale = sorted(f for f in os.listdir(out) if f not in listed and
                   (f.endswith('.zip') or re.match(r'pictures-[0-9a-f]{8}\.bin$', f)))
    if stale:
        print('in %s, not listed any more (%d): %s' % (out, len(stale), ', '.join(stale)))


def show(path):
    data = open(path, 'rb').read()
    library = parse_library(data, path)
    size = struct.unpack_from('<I', data, 8)[0]
    print('%s: format %d, serial %d, %s, %d items, %s' % (
        path, library['format'], library['serial'], library['date'], len(library['items']),
        'signed' if data[12 + size:12 + size + 4] == b'OXSG' else 'not signed'))
    if library['pictures']:
        print('  pictures: %s (%d of them, %d bytes)' % (library['pictures'][0],
                                                        (library['pictures'][1] - 12) // PICTURE_SIZE,
                                                        library['pictures'][1]))
    for item in library['items']:
        name = '%s/%s' % (item['pack'], item['item']) if item.get('pack') else item['item']
        flags = [f for f in ('pack' if is_pack(item) else '', 'pick' if picked(item) else '', item.get('play', ''),
                             'picture %s' % item['picture'] if item.get('picture') else '',
                             '%s h' % item['popular'] if item.get('popular') else '') if f]
        print('  %-12s %-30s %7.1f MB  %s%s' % (item.get('group', ''), name, int(item['size']) / 1e6, item['file'],
                                               '  (%s)' % ', '.join(flags) if flags else ''))
        if is_pack(item):
            print('  %12s %-30s shared files: %s' % ('', '', ', '.join(item.get('sharedfile', [])) or 'none listed'))


def main():
    args = sys.argv[1:]
    options = {}
    for flag in ('--group', '--previous', '--base', '--picks', '--popular'):
        if flag in args:
            at = args.index(flag)
            options[flag[2:]] = args[at + 1]
            del args[at:at + 2]
    if '--pack' in args:
        args.remove('--pack')
        options['pack'] = True
    if len(args) >= 3 and args[0] == 'build':
        build(args[1], args[2:], **options)
    elif len(args) == 2 and args[0] == 'show':
        show(args[1])
    else:
        sys.exit(__doc__)


if __name__ == '__main__':
    main()
