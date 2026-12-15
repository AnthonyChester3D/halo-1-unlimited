"""mkxiso.py FOLDER OUT.iso: an Xbox disc image ("xiso", the game partition only: what xemu's Load Disc and the BIOSes'
ISO loaders take) of a folder's files, its default.xbe the one a console starts.

XDVDFS, as installer/xiso.c reads it: 2048-byte sectors; sector 32 the volume descriptor ("MICROSOFT*XBOX*MEDIA" at its
start and at 0x7EC, the root directory's sector at 0x14 and size at 0x18, the time at 0x1C). A directory is a binary
tree of entries, sorted by name without case (the kernel's search): left and right (u16, in 4-byte steps from the
table's start; 0 none), the file's sector (u32) and size (u32), its attributes (0x10 a directory, 0x20 a file), its
name's length and the name, the next entry 4-byte aligned (0xFF padding); an entry never crosses a sector (0xFF to the
sector's end). Each file is one run of sectors. Everything is written in a fixed order with a fixed time (--time), so
the same folder gives the same image byte for byte. Empty folders can't be on a disc (no tree to write): they're left
out, and so is a folder holding only empty ones.

The folder is taken to be a Halo 1 Unlimited install, so some files are left out (--all keeps them): this console's
own (logs, caches, what the installer keeps for itself) and half-written ones (LEFT_OUT below). The installer writes
the same image on a console (installer/xisowrite.c), with the same rules.

FATX can't hold a file of 4 GiB or more, so an image bigger than SPLIT_SIZE is written as OUT.1.iso, OUT.2.iso...
(from OUT.iso's name), every part but the last exactly SPLIT_SIZE bytes."""
import argparse
import os
import string
import struct
import sys

SECTOR = 2048
MAGIC = b'MICROSOFT*XBOX*MEDIA'
# 2001-11-15 00:00 UTC (Halo's and the Xbox's launch day) as a FILETIME: the default --time
LAUNCH_FILETIME = (1005782400 + 11644473600) * 10000000
# the split point: a whole number of sectors under 4 GiB (installer/xisowrite.h's XISO_SPLIT_SIZE)
SPLIT_SIZE = 0xFFBF6000

# What isn't put on a disc: this console's own files (its logs, caches, what the installer keeps for itself) and
# half-written ones. THE SAME LISTS ARE IN installer/xisowrite.c (left_out, left_out_inside, left_out_ends): change both
# together. Names are compared without case; a name here is left out whether it's a file or a folder. Place '' is the
# folder imaged; 'updater' and 'maps' are its updater\ and maps\ (only those, not folders of that name deeper down).
LEFT_OUT = {
    '': ('oxbox_log.txt', 'oxbox_log_previous.txt', 'debug.txt', 'opence_bot_log.txt', 'maps_scan.bin',
         'links_scan.bin', 'browse_tags.bin', 'level_triangles.bin', 'hmp_pictures.bin', 'map_check.txt',
         'default_old.xbe', 'h1u_building.txt', 'perf', 'screenshots'),
    'updater': ('installer.txt', 'auto_update.txt', 'update_continue.txt', 'installer_log.txt', 'scan_cache.bin',
                'installer_settings.txt', 'installer_last.txt', 'opence_download.oxpk', 'opence_old.oxpk',
                'installer_old.xbe', 'library_pictures.bin', 'library_pictures.idx', 'install_here.txt'),
    'maps': ('~visit', 'hmp_write.tmp'),
}
# and anywhere: a name holding one of these (a map's X.hmp_dl, X.hmp_old, X.hmp_prev), or ending in one of those
LEFT_OUT_INSIDE = ('.hmp_',)
LEFT_OUT_ENDS = ('.tmp', '.new')
# (A-Z only, as the C side compares)
ASCII_LOWER = str.maketrans(string.ascii_uppercase, string.ascii_lowercase)


def sectors(size):
    return (size + SECTOR - 1) // SECTOR


def name_key(name):
    return name.upper().encode('ascii')


def left_out(place, name):
    """place: '' the folder imaged, 'updater' or 'maps' its folders of those names, None anywhere else"""
    lower = name.translate(ASCII_LOWER)
    return (place is not None and lower in LEFT_OUT.get(place, ())) or \
        any(part in lower for part in LEFT_OUT_INSIDE) or lower.endswith(LEFT_OUT_ENDS)


class Dir:
    def __init__(self, path, place=None):
        self.path = path
        self.place = place      # (for left_out)
        self.items = []         # (name, Dir or file path)
        self.table = b''
        self.sector = 0

    def load(self, rules, report):
        names = []
        for name in os.listdir(self.path):
            if rules and left_out(self.place, name):
                report['left out'] += 1
                continue
            try:
                encoded = name.encode('ascii')
            except UnicodeEncodeError:
                sys.exit('mkxiso: %r: names must be ASCII' % name)
            if len(encoded) > 255:
                sys.exit('mkxiso: %r: name over 255 characters' % name)
            names.append(name)
        for name in sorted(names, key=name_key):
            full = os.path.join(self.path, name)
            if os.path.isdir(full):
                place = name.translate(ASCII_LOWER) if self.place == '' else None
                child = Dir(full, place if place in LEFT_OUT else None)
                child.load(rules, report)
                if not child.items:
                    report['empty'].append(full)
                    continue
                self.items.append((name, child))
            else:
                if os.path.getsize(full) >= 1 << 32:
                    sys.exit('mkxiso: %s is 4 GB or more' % full)
                self.items.append((name, full))


def tree_order(count):
    """a balanced tree over indexes 0..count-1: (preorder list, {index: (left, right)})"""
    order, links = [], {}

    def build(lo, hi):
        if lo > hi:
            return None
        mid = (lo + hi) // 2
        order.append(mid)
        left = build(lo, mid - 1)
        right = build(mid + 1, hi)
        links[mid] = (left, right)
        return mid
    build(0, count - 1)
    return order, links


def entry_size(name):
    return (14 + len(name) + 3) & ~3


def place_entries(d):
    """each entry's byte offset in the table (preorder, no entry across a sector); the table's length"""
    order, links = tree_order(len(d.items))
    offsets, at = {}, 0
    for index in order:
        size = entry_size(d.items[index][0])
        if at // SECTOR != (at + size - 1) // SECTOR:
            at = (at // SECTOR + 1) * SECTOR
        if at // 4 > 0xFFFF:
            sys.exit('mkxiso: %s has too many files for a disc\'s folder (its links are 16-bit)' % d.path)
        offsets[index] = at
        at += size
    return order, links, offsets, at


def assign(d, next_sector):
    """sectors for every table (each folder's table, then its subfolders') and then every file, in a fixed order"""
    tables = []

    def walk(folder):
        tables.append(folder)
        for _, item in folder.items:
            if isinstance(item, Dir):
                walk(item)
    walk(d)
    for folder in tables:
        folder.layout = place_entries(folder)
        folder.size = sectors(folder.layout[3]) * SECTOR
        folder.sector = next_sector
        next_sector += folder.size // SECTOR
    files = []
    for folder in tables:
        for name, item in folder.items:
            if not isinstance(item, Dir):
                size = os.path.getsize(item)
                files.append((item, next_sector, size))
                folder.file_sectors = getattr(folder, 'file_sectors', {})
                folder.file_sectors[name] = (next_sector, size)
                next_sector += max(sectors(size), 1)
    return tables, files, next_sector


def table_bytes(folder):
    order, links, offsets, length = folder.layout
    table = bytearray(b'\xff' * folder.size)
    for index in order:
        name, item = folder.items[index]
        left, right = links[index]
        left_word = offsets[left] // 4 if left is not None else 0
        right_word = offsets[right] // 4 if right is not None else 0
        if isinstance(item, Dir):
            sector, size, attributes = item.sector, item.size, 0x10
        else:
            (sector, size), attributes = folder.file_sectors[name], 0x20
        raw = name.encode('ascii')
        entry = struct.pack('<HHIIBB', left_word, right_word, sector, size, attributes, len(raw)) + raw
        at = offsets[index]
        table[at:at + len(entry)] = entry
    return bytes(table)


def part_names(out, total, split_size):
    """the files the image goes in: OUT itself, or OUT.1.iso, OUT.2.iso... when it's bigger than split_size"""
    if total <= split_size:
        return [out]
    base = out[:-4] if out.lower().endswith('.iso') else out
    return ['%s.%d.iso' % (base, i + 1) for i in range(-(-total // split_size))]


class Parts:
    """the image's bytes, written in order across its parts: each but the last split_size bytes"""
    def __init__(self, names, split_size):
        self.names, self.split_size = names, split_size
        self.written, self.file = 0, None

    def write(self, data):
        data = memoryview(data)
        while len(data):
            if self.file is None:
                self.file = open(self.names[self.written // self.split_size], 'wb')
            piece = data[:self.split_size - self.written % self.split_size]
            self.file.write(piece)
            self.written += len(piece)
            data = data[len(piece):]
            if self.written % self.split_size == 0:
                self.file.close()
                self.file = None

    def tell(self):
        return self.written

    def close(self):
        if self.file is not None:
            self.file.close()
            self.file = None


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('folder')
    parser.add_argument('out')
    parser.add_argument('--time', type=int, default=LAUNCH_FILETIME, help='the volume time (FILETIME)')
    parser.add_argument('--all', action='store_true', help='keep every file (none of the console\'s own left out)')
    # (tests: a small split point, to see the parts made; installer/xisowrite.h's XISO_SPLIT_SIZE the same)
    parser.add_argument('--split-size', type=int, default=SPLIT_SIZE, help=argparse.SUPPRESS)
    args = parser.parse_args()
    if args.split_size <= 0 or args.split_size % SECTOR:
        sys.exit('mkxiso: --split-size must be a whole number of %d-byte sectors' % SECTOR)
    if not os.path.isfile(os.path.join(args.folder, 'default.xbe')):
        print('mkxiso: note: %s has no default.xbe (a console starts nothing from it)' % args.folder)
    report = {'left out': 0, 'empty': []}
    root = Dir(args.folder, '')
    root.load(not args.all, report)
    for path in report['empty']:
        print('mkxiso: note: %s left out: nothing in it to put on a disc' % path)
    if not root.items:
        sys.exit('mkxiso: there\'s nothing in %s to put on a disc' % args.folder)
    tables, files, end = assign(root, 33)
    names = part_names(args.out, end * SECTOR, args.split_size)
    out = Parts(names, args.split_size)
    out.write(b'\0' * (32 * SECTOR))
    descriptor = bytearray(SECTOR)
    descriptor[0:20] = MAGIC
    struct.pack_into('<IIQ', descriptor, 0x14, root.sector, root.size, args.time)
    descriptor[0x7EC:0x7EC + 20] = MAGIC
    out.write(descriptor)
    for folder in tables:
        assert out.tell() == folder.sector * SECTOR
        out.write(table_bytes(folder))
    for path, sector, size in files:
        assert out.tell() == sector * SECTOR
        with open(path, 'rb') as f:
            while True:
                piece = f.read(1 << 20)
                if not piece:
                    break
                out.write(piece)
        out.write(b'\0' * (max(sectors(size), 1) * SECTOR - size))
    assert out.tell() == end * SECTOR
    out.close()
    left = ', %d left out (this console\'s own: --all keeps them)' % report['left out'] if report['left out'] else ''
    print('%s: %d files, %d folders, %d sectors (%d KB)%s' % (', '.join(names), len(files), len(tables), end, end * 2,
                                                             left))


if __name__ == '__main__':
    main()
