#!/usr/bin/env python3
"""server_bundle.py: the map library's maps made into a dedicated server's maps, ready to copy into its data root.

    python3 tools/server_bundle.py LIBRARY OUT [--pc-side DIR] [--stocktags FILE] [--only NAME...]

LIBRARY is the map library's folder (its library.json: each item's Halo Map Porter output folder, its "source").
OUT gets:
- maps/Library/<map>/ for a map of its own, maps/<pack>/<map>/ and the pack's .shared for a pack's maps: the folders
  as the installer puts a library download (installer/library.c), so an Xbox's copy has the key the server plays;
  each with its .map, info .txt, preview.bin, showcase.txt, bots.txt and its .h1ulink link files;
- custom_maps/<name>.map: the Custom Edition map a port's link names (its ce line), found in Halo Map Porter's
  "PC side/Custom Edition" folder (--pc-side, else beside the output folder the library's sources name) and checked
  against the link's size and hash (map sharing's: docs/linked_maps.md), for the server to host and to send PCs that
  lack it;
- maps/stocktags.shared with --stocktags (the stock tag pool the format 4 maps are rebuilt from: an Xbox install's,
  or tagpool.c's from Halo's maps; it is made from Halo's own data, so it isn't in the library);
- pool.txt: server.pool's value, every map with the gametypes its info .txt's "Gametypes:" line names (slayer when
  it names none), for the web page's Playlist tab or config.toml;
- report.txt: each map's kind (Campaign: a level, left out of the pool (key:coop in a rotation plays it); Crossplay:
  a Custom Edition link and its map found; Crossplay (MCC): an MCC link, the server playing the port as the MCC map
  for PCs that have it (docs/linked_maps.md); Xbox only: no link, a Custom Edition link whose map wasn't found or
  isn't that build, or an MCC link without the package's metadata hash) and anything missing.

Copies only what isn't there already the same; run it again after the library changes. Nothing in LIBRARY is changed.
OUT keeps only what the library has now: maps/Library/ and the library's pack folders (maps/<pack>/) are the tool's
(a server never writes its maps folder), so a file there this run didn't ask for goes: an older pack file (its name
carries its checksum: a converted-again pack has a new one), a map taken out of the library or renamed, a file a map
no longer has. A map or pack file whose source can't be read this run keeps its old copy. In custom_maps/ (where a
server's own Custom Edition maps may be too) only the maps a run put there before (server_bundle_files.txt) and no
map needs now go. With --only nothing is removed. report.txt lists what went.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import sys

PIECE = 0x40000
GAMETYPES = {'ctf': 'ctf', 'slayer': 'slayer', 'oddball': 'oddball', 'king': 'king', 'race': 'race',
             'king of the hill': 'king', 'capture the flag': 'ctf'}
KEEP = ('.map', '.txt', '.h1ulink', '.bin')


def map_hash(path):
    """map sharing's hash of a file: BLAKE2b-256 of 'OpenCE map 1', the size (4 bytes LE) and each 256 KiB piece's"""
    size = os.path.getsize(path)
    outer = hashlib.blake2b(digest_size=32)
    outer.update(b'OpenCE map 1' + struct.pack('<I', size))
    with open(path, 'rb') as f:
        while True:
            piece = f.read(PIECE)
            if not piece:
                break
            outer.update(hashlib.blake2b(piece, digest_size=32).digest())
    return size, outer.hexdigest()


def name_size_hash(rest):
    """a link line's name (it may hold spaces), size and hash: the last two words are the size and the hash"""
    words = rest.split()
    if len(words) < 3:
        return None
    return ' '.join(words[:-2]), words[-2], words[-1]


def links_of(folder):
    """the folder's links: [(kind 'ce'|'mcc', name, size, hash)]"""
    found = []
    for name in sorted(os.listdir(folder)):
        if not name.lower().endswith('.h1ulink'):
            continue
        with open(os.path.join(folder, name), errors='replace') as f:
            for line in f:
                word, _, rest = line.strip().partition(' ')
                if word == 'tag':
                    break
                if word == 'ce':
                    parsed = name_size_hash(rest)
                    if parsed:
                        found.append(('ce',) + parsed)
                elif word == 'mcc':
                    words = rest.split()
                    if len(words) >= 4:
                        # (name, content, metadata or -, checksum)
                        found.append(('mcc', words[0], words[2], None))
    return found


def gametypes_of(folder):
    """the gametypes the folder's info .txt names on its 'Gametypes:' line (slayer when none)"""
    texts = [n for n in os.listdir(folder) if n.lower().endswith('.txt') and n.lower() not in
             ('showcase.txt', 'bots.txt', 'order.txt')]
    texts.sort(key=lambda n: (n.lower() != 'info.txt', n.lower()))
    for name in texts:
        raw = open(os.path.join(folder, name), 'rb').read()
        text = raw.decode('utf-16') if raw[:2] in (b'\xff\xfe', b'\xfe\xff') else raw.decode('utf-8', 'replace')
        for line in text.splitlines():
            if line.lower().startswith('gametypes:'):
                found = []
                for part in re.split(r'[,/]', line.split(':', 1)[1]):
                    gametype = GAMETYPES.get(part.strip().lower())
                    if gametype and gametype not in found:
                        found.append(gametype)
                if found:
                    order = ['slayer', 'ctf', 'king', 'oddball', 'race']
                    return sorted(found, key=order.index)
        break
    return ['slayer']


def map_type(folder):
    """the folder's .map's kind from its header (0x60): 0 campaign level, 1 multiplayer, 2 user interface"""
    for name in sorted(os.listdir(folder)):
        if name.lower().endswith('.map'):
            with open(os.path.join(folder, name), 'rb') as f:
                head = f.read(0x64)
            if len(head) == 0x64 and head[:4] in (b'daeh', b'head'):
                return struct.unpack_from('<H', head, 0x60)[0]
    return 1


WANTED = set()                                      # (every file this run puts or keeps in OUT: same_path's form)
OWN_LIST = 'server_bundle_files.txt'                # (OUT's custom_maps files a run put there, relative to OUT)


def same_path(path):
    return os.path.normcase(os.path.abspath(path))


def keep_folder(folder):
    """a folder's files left as they are (its source couldn't be read this run)"""
    for root, _, names in os.walk(folder):
        for name in names:
            WANTED.add(same_path(os.path.join(root, name)))


def remove_unwanted(folder, removed, problems):
    """files under folder this run didn't ask for removed, then folders left empty"""
    for root, folders, names in os.walk(folder, topdown=False):
        for name in names:
            path = os.path.join(root, name)
            if same_path(path) not in WANTED:
                remove_file(path, removed, problems)
        if root != folder and not os.listdir(root):
            os.rmdir(root)


def remove_file(path, removed, problems):
    try:
        os.remove(path)
        removed.append(path)
    except OSError as error:
        problems.append('%s: not removed (%s: is a server running with it?)' % (path, error.strerror))


def copy_if_changed(source, destination):
    """TRUE when it was copied (missing, or another size or time)"""
    WANTED.add(same_path(destination))
    if os.path.exists(destination):
        a, b = os.stat(source), os.stat(destination)
        if a.st_size == b.st_size and int(a.st_mtime) == int(b.st_mtime):
            return False
    os.makedirs(os.path.dirname(destination), exist_ok=True)
    shutil.copy2(source, destination)
    return True


def main():
    parser = argparse.ArgumentParser(usage=__doc__)
    parser.add_argument('library')
    parser.add_argument('out')
    parser.add_argument('--pc-side')
    parser.add_argument('--stocktags')
    parser.add_argument('--only', nargs='*')
    args = parser.parse_args()
    catalog = json.load(open(os.path.join(args.library, 'library.json'), encoding='utf-8'))
    items = catalog['items'] if isinstance(catalog, dict) else catalog
    packs = {i['item']: i for i in items if i.get('kind') == 'pack'}
    copied = 0
    rows, pool, problems = [], [], []
    hashes = {}

    def source_of(item):
        return os.path.normpath(os.path.join(args.library, item['source'].replace('\\', '/')))

    pc_side = args.pc_side
    for item in items:
        if not pc_side and item.get('source'):
            # (output/Copy to Xbox maps/<group>/... -> output/PC side/Custom Edition)
            output = os.path.dirname(os.path.dirname(source_of(item))) if item.get('kind') != 'pack' else \
                os.path.dirname(source_of(item))
            candidate = os.path.join(os.path.dirname(output), 'PC side', 'Custom Edition')
            if os.path.isdir(candidate):
                pc_side = candidate
                break

    for item in items:
        if item.get('kind') == 'pack':
            # (the pack's shared file(s), beside its maps' folders)
            folder = source_of(item)
            for shared in item.get('sharedfile') or []:
                path = os.path.join(folder, shared)
                if os.path.exists(path):
                    copied += copy_if_changed(path, os.path.join(args.out, 'maps', item['item'], shared))
                else:
                    problems.append('%s: its pack file %s isn\'t in %s' % (item['item'], shared, folder))
                    # (which old pack file its maps want can't be told: all kept)
                    pack_folder = os.path.join(args.out, 'maps', item['item'])
                    if os.path.isdir(pack_folder):
                        for name in os.listdir(pack_folder):
                            if name.lower().endswith('.shared'):
                                WANTED.add(same_path(os.path.join(pack_folder, name)))
            continue
        folder = source_of(item)
        if args.only and item['item'] not in args.only and item.get('name') not in args.only:
            continue
        group = item.get('group')
        in_pack = next((p for p in packs.values() if p.get('group') == group), None)
        if in_pack:
            key = '+%s/%s' % (in_pack['item'], item['item'])
            destination = os.path.join(args.out, 'maps', in_pack['item'], item['item'])
        else:
            key = '+Library/%s' % item['item']
            destination = os.path.join(args.out, 'maps', 'Library', item['item'])
        if not os.path.isdir(folder) or not any(n.lower().endswith('.map') for n in os.listdir(folder)):
            problems.append('%s: no .map in %s (the server\'s copy kept)' % (item['item'], folder))
            keep_folder(destination)
            continue
        for name in os.listdir(folder):
            if name.lower().endswith(KEEP) and os.path.isfile(os.path.join(folder, name)):
                copied += copy_if_changed(os.path.join(folder, name), os.path.join(destination, name))
        kind, notes = 'Xbox only', []
        for link_kind, name, size, digest in links_of(folder):
            if link_kind == 'mcc':
                # (the server plays the port and shows PCs the MCC map: linked_maps.c. OpenCE's PCs check the
                # package's metadata too: a link without its hash lets in only PCs whose package has none)
                if size == '-':
                    notes.append('MCC link (%s) without the package\'s metadata hash: PCs with the workshop package '
                                 'can\'t join (Halo Map Porter to fill it in)' % name)
                else:
                    kind = 'Crossplay (MCC)'
                continue
            leaf = name.split('\\')[-1]
            found = os.path.join(pc_side, leaf + '.map') if pc_side else None
            kept = same_path(os.path.join(args.out, 'custom_maps', leaf + '.map'))
            if not found or not os.path.exists(found):
                notes.append('its Custom Edition map %s.map isn\'t in %s' % (leaf, pc_side))
                problems.append('%s: no %s.map' % (key, leaf))
                WANTED.add(kept)
                continue
            if found not in hashes:
                hashes[found] = map_hash(found)
            if hashes[found] != (int(size), digest.lower()):
                notes.append('%s.map there isn\'t the build its link names' % leaf)
                problems.append('%s: %s.map is another build' % (key, leaf))
                WANTED.add(kept)
                continue
            copied += copy_if_changed(found, os.path.join(args.out, 'custom_maps', leaf + '.map'))
            kind = 'Crossplay'
        if map_type(folder) == 0:
            # (a campaign level: a server plays it only as co-op, and not in the pool)
            rows.append((key, 'Campaign', 'coop', 'not in the pool: %s:coop in the rotation plays it' % key))
            continue
        gametypes = gametypes_of(folder)
        pool.append('%s:%s' % (key, '|'.join(gametypes)))
        rows.append((key, kind, ', '.join(gametypes), '; '.join(notes)))
    if args.stocktags:
        copied += copy_if_changed(args.stocktags, os.path.join(args.out, 'maps', 'stocktags.shared'))
    elif not os.path.exists(os.path.join(args.out, 'maps', 'stocktags.shared')):
        problems.append('no maps/stocktags.shared (--stocktags): the server can\'t load format 4 maps without it')
    os.makedirs(args.out, exist_ok=True)

    # (what the library no longer has: the tool's own folders, and the custom_maps files it put there before)
    removed = []
    own_list = os.path.join(args.out, OWN_LIST)
    custom = os.path.join(args.out, 'custom_maps')
    if not args.only:
        for name in ['Library'] + sorted(packs):
            folder = os.path.join(args.out, 'maps', name)
            if os.path.isdir(folder):
                remove_unwanted(folder, removed, problems)
        if os.path.exists(own_list):
            for line in open(own_list, encoding='utf-8'):
                path = os.path.join(args.out, line.strip())
                if line.strip() and same_path(path) not in WANTED and os.path.exists(path):
                    remove_file(path, removed, problems)
    if os.path.isdir(custom):
        # (the list: what this run put there, and with --only what earlier runs did too)
        listed = set(line.strip() for line in open(own_list, encoding='utf-8')) if \
            args.only and os.path.exists(own_list) else set()
        for name in sorted(os.listdir(custom)):
            if same_path(os.path.join(custom, name)) in WANTED:
                listed.add('custom_maps/' + name)
        with open(own_list, 'w', encoding='utf-8', newline='\n') as f:
            f.write(''.join(line + '\n' for line in sorted(listed) if os.path.exists(os.path.join(args.out, line))))
    with open(os.path.join(args.out, 'pool.txt'), 'w', newline='\n') as f:
        f.write(', '.join(pool) + '\n')
    with open(os.path.join(args.out, 'report.txt'), 'w', newline='\n') as f:
        f.write('# server_bundle.py: %d maps (%d Crossplay, %d Crossplay (MCC), %d Xbox only, %d campaign levels)\n' % (
            len(rows), sum(r[1] == 'Crossplay' for r in rows), sum(r[1] == 'Crossplay (MCC)' for r in rows),
            sum(r[1] == 'Xbox only' for r in rows), sum(r[1] == 'Campaign' for r in rows)))
        for key, kind, gametypes, notes in rows:
            f.write('%-40s %-15s %-32s %s\n' % (key, kind, gametypes, notes))
        if removed:
            f.write('\n# removed (the library no longer has them)\n' +
                    '\n'.join(os.path.relpath(p, args.out) for p in removed) + '\n')
        if problems:
            f.write('\n# problems\n' + '\n'.join(problems) + '\n')
    for path in removed:
        print('removed %s' % os.path.relpath(path, args.out))
    print('%d maps (%d Crossplay, %d Xbox only), %d files copied, %d removed; %s' % (
        len(rows), sum(r[1] == 'Crossplay' for r in rows), sum(r[1] == 'Xbox only' for r in rows), copied,
        len(removed), '%d problems (report.txt)' % len(problems) if problems else 'no problems'))
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main())
