"""bsp_stats.py STOCKTAGS DIR... [--csv OUT]: every Xbox map's level (its BSPs) measured for how well its portals can hide
it: clusters, portals, triangles (the BSP's surfaces), the most portals one cluster has (a visibility walk from inside
it tests each), and the biggest cluster's share of the triangles (from inside that cluster, at least that much is
always drawn). DIR: a maps folder (packs' folders with map folders; loose maps), or Halo's own maps folder (retail
maps). A map's key is "+<pack>/<folder>" as the game names it ("+<folder>" for a map folder at the top; the file's
name for loose maps), so the rows join with perf\\sweep.csv's (perf_sweep_report.py; port/oxbox/tools).

What the numbers mean (Llama, 2026-11-28: which maps would gain from better portals): a map drawn whole from
everywhere (the sweep's level_triangles near the BSP's triangles) has portals that hide little: open terrain can't do
better, but an indoor map can; a cluster with dozens of portals makes every visibility walk through it long
(render_visibility in the sweep's columns; DeathTrap's outdoor cluster: 55 of its 99).

Layouts (Xbox, from retail maps): the scenario's BSP list at scnr+0x5A4 (0x20 an entry: file offset, size, base
address); the BSP's data starts with the structure_bsp's address; in it surfaces +0xF8, clusters +0x134 (0x68 each:
subclusters +0x34 (0x24 each, surface indices +0x18), portal indices +0x5C), cluster portals +0x154."""
import csv, os, struct, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check_maps as cm                     # noqa: E402
from shared_pass import TAG_BASE            # noqa: E402


def u32(b, o): return struct.unpack_from('<I', b, o)[0]


_packs = {}


def pack_for(m, path):
    if len(m) <= 0x780 or m[0x700:0x704] == b'\0\0\0\0':
        return None, False
    name = bytes(m[0x708:0x728]).split(b'\0')[0].decode('latin1')
    if not name or name == 'stock':
        return None, False
    for folder in (os.path.dirname(path), os.path.dirname(os.path.dirname(path))):
        p = os.path.join(folder, name + '.shared')
        if os.path.exists(p):
            if p not in _packs:
                _packs.clear()
                _packs[p] = cm.unpack(p)
            return _packs[p], False
    return None, True


def bsps(path, pool):
    m = cm.unpack(path)
    pack, missing = pack_for(m, path)
    if missing:
        raise ValueError("its pack's .shared file isn't beside it")
    tags = cm.tag_data(m, pool, pack)
    at = lambda a: a - TAG_BASE
    inst, count = u32(tags, 0), u32(tags, 12)
    scnr = None
    for k in range(count):
        e = at(inst) + k * 0x20
        if bytes(tags[e:e + 4][::-1]) == b'scnr':
            scnr = at(u32(tags, e + 0x14))
            break
    if scnr is None:
        raise ValueError('no scenario')
    out = []
    n, a = u32(tags, scnr + 0x5A4), u32(tags, scnr + 0x5A8)
    for i in range(n):
        el = at(a) + i * 0x20
        fo, fs, base = u32(tags, el), u32(tags, el + 4), u32(tags, el + 8)
        b = m[fo:fo + fs]
        if len(b) < 0x200:
            continue
        o = lambda x: x - base
        p = o(u32(b, 0))
        triangles = u32(b, p + 0xF8)
        nc, ca = u32(b, p + 0x134), o(u32(b, p + 0x138))
        portals = u32(b, p + 0x154)
        cluster_portals, cluster_triangles = [], []
        for c in range(nc):
            e = ca + c * 0x68
            cluster_portals.append(u32(b, e + 0x5C))
            ns, sa = u32(b, e + 0x34), o(u32(b, e + 0x38))
            cluster_triangles.append(sum(u32(b, sa + s * 0x24 + 0x18) for s in range(ns)))
        out.append({'bsp': i, 'clusters': nc, 'portals': portals, 'triangles': triangles,
                    'most_portals': max(cluster_portals or [0]),
                    'biggest_cluster_share': max(cluster_triangles or [0]) / float(max(sum(cluster_triangles), 1))})
    return out


def keys(root):
    """(key, path) for every map under root, as the game names them"""
    for dirpath, dirs, files in os.walk(root):
        dirs.sort()
        rel = os.path.relpath(dirpath, root)
        parts = [] if rel == '.' else rel.split(os.sep)
        for f in sorted(files):
            if not f.lower().endswith('.map') or '.hmp_' in f:
                continue
            if not parts:
                yield f[:-4], os.path.join(dirpath, f)
            elif len(parts) <= 2:
                yield '+' + '/'.join(parts), os.path.join(dirpath, f)


def main():
    args = [a for a in sys.argv[1:]]
    out = None
    if '--csv' in args:
        i = args.index('--csv')
        out = args[i + 1]
        del args[i:i + 2]
    pool = cm.stock_pool(args[0])
    rows = []
    for root in args[1:]:
        for key, path in keys(root):
            try:
                for r in bsps(path, pool):
                    r['key'] = key
                    rows.append(r)
                    print('%-36s bsp %d: %4d clusters %5d portals %6d triangles; most portals in a cluster %3d; '
                          'biggest cluster %3.0f%%' % (key[:36], r['bsp'], r['clusters'], r['portals'], r['triangles'],
                                                     r['most_portals'], 100 * r['biggest_cluster_share']), flush=True)
            except Exception as error:      # (a map the tools can't read: said, and passed over)
                print('%-36s not read: %s' % (key[:36], error), flush=True)
    if out:
        with open(out, 'w', newline='') as f:
            w = csv.DictWriter(f, ['key', 'bsp', 'clusters', 'portals', 'triangles', 'most_portals',
                                   'biggest_cluster_share'])
            w.writeheader()
            w.writerows(rows)


if __name__ == '__main__':
    main()
