"""mkxiso.py FOLDER OUT.iso: an Xbox disc image ("xiso", the game partition only: what xemu's Load Disc and the BIOSes'
ISO loaders take) of a folder's files, its default.xbe the one a console starts.

XDVDFS, as installer/xiso.c reads it: 2048-byte sectors; sector 32 the volume descriptor ("MICROSOFT*XBOX*MEDIA" at its
start and at 0x7EC, the root directory's sector at 0x14 and size at 0x18, the time at 0x1C). A directory is a binary
tree of entries, sorted by name without case (the kernel's search): left and right (u16, in 4-byte steps from the
table's start; 0 none), the file's sector (u32) and size (u32), its attributes (0x10 a directory, 0x20 a file), its
name's length and the name, the next entry 4-byte aligned (0xFF padding); an entry never crosses a sector (0xFF to the
sector's end). Each file is one run of sectors. Everything is written in a fixed order with a fixed time (--time), so
the same folder gives the same image byte for byte. Empty folders aren't allowed (no tree to write)."""
import argparse
import os
import struct
import sys

SECTOR = 2048
MAGIC = b'MICROSOFT*XBOX*MEDIA'
# 2001-11-15 00:00 UTC (Halo's and the Xbox's launch day) as a FILETIME: the default --time
LAUNCH_FILETIME = (1005782400 + 11644473600) * 10000000


def sectors(size):
    return (size + SECTOR - 1) // SECTOR


def name_key(name):
    return name.upper().encode('ascii')


class Dir:
    def __init__(self, path):
        self.path = path
        self.items = []         # (name, Dir or file path)
        self.table = b''
        self.sector = 0

    def load(self):
        names = sorted(os.listdir(self.path), key=name_key)
        if not names:
            sys.exit('mkxiso: %s is empty (XDVDFS has no empty folder)' % self.path)
        for name in names:
            try:
                encoded = name.encode('ascii')
            except UnicodeEncodeError:
                sys.exit('mkxiso: %r: names must be ASCII' % name)
            if len(encoded) > 255:
                sys.exit('mkxiso: %r: name over 255 characters' % name)
            full = os.path.join(self.path, name)
            if os.path.isdir(full):
                child = Dir(full)
                child.load()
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


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('folder')
    parser.add_argument('out')
    parser.add_argument('--time', type=int, default=LAUNCH_FILETIME, help='the volume time (FILETIME)')
    args = parser.parse_args()
    if not os.path.isfile(os.path.join(args.folder, 'default.xbe')):
        print('mkxiso: note: %s has no default.xbe (a console starts nothing from it)' % args.folder)
    root = Dir(args.folder)
    root.load()
    tables, files, end = assign(root, 33)
    with open(args.out, 'wb') as out:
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
    print('%s: %d files, %d folders, %d sectors (%d KB)' % (args.out, len(files), len(tables), end, end * 2))


if __name__ == '__main__':
    main()
