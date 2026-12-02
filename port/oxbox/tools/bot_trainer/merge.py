"""bot_trainer/merge.py OUT_DIR INSTANCE_DIR... : the bot trainer's learned files merged, map by map.

Each INSTANCE_DIR holds one training console's latest bots_learned.txt per map, as <map>.txt (train1.sh's out/, or a
PC instance's folder). For each map: its nodes (deduplicated to 0.1 world units), its links with their flags combined
the way the game reads two files (bots.c bots_learned_read: g walked, b unusable unless walked, j jump, J jump failed,
c climbed, v<hex> vehicles that don't fit, OR'd), its ladders, and the training summed (each instance trained on its
own from the same start: seconds with a bot playing, games, things learned).

Writes OUT_DIR/<map>.txt (the merged learned file: as bots_learned.txt it loads in the game; its link and ladder lines
are what Halo Map Porter can fold into the map's bots.txt) and OUT_DIR/progress.json (each merge's totals per map, for
how much a map is still learning: things learned per hour of training over the last two hours of it)."""
import json, os, sys, time

ROUND = 10.0     # (points kept to 0.1 world units for matching: the game matches within 0.6)


def key3(v):
    return tuple(round(float(x) * ROUND) / ROUND for x in v)


def read(path):
    """(nodes, links {(from, to): flags}, ladders, trained (seconds, games, facts))"""
    nodes, links, ladders, trained = [], {}, [], (0, 0, 0)
    for line in open(path, encoding='latin-1'):
        p = line.split()
        if not p or p[0].startswith('#'):
            continue
        if p[0] == 'node' and len(p) >= 4:
            nodes.append(key3(p[1:4]))
        elif (p[0] == 'link' and len(p) >= 7) or (p[0] == 'l' and len(p) >= 3):
            if p[0] == 'l':
                # (v1.262: "l <from> <to>", the numbers of the file's node lines)
                try:
                    a, b = int(float(p[1])), int(float(p[2]))
                except ValueError:
                    continue
                if not (0 <= a < len(nodes) and 0 <= b < len(nodes)):
                    continue
                k, rest = (nodes[a], nodes[b]), p[3:]
            else:
                k, rest = (key3(p[1:4]), key3(p[4:7])), p[7:]
            flags = links.setdefault(k, {'g': False, 'b': False, 'j': False, 'J': False, 'c': False, 'v': 0})
            for f in rest:
                if f in ('g', 'b', 'j', 'J', 'c'):
                    flags[f] = True
                elif f.startswith('v'):
                    flags['v'] |= int(f[1:] or '0', 16)
        elif p[0] == 'ladder' and len(p) >= 9:
            ladders.append(tuple(p[1:9]))
        elif p[0] == 'trained' and len(p) >= 4:
            trained = tuple(int(float(x)) for x in p[1:4])
    return nodes, links, ladders, trained


def main():
    out, sources = sys.argv[1], sys.argv[2:]
    os.makedirs(out, exist_ok=True)
    maps = {}
    for source in sources:
        for name in sorted(os.listdir(source)):
            if name.endswith('.txt'):
                maps.setdefault(name[:-4], []).append(os.path.join(source, name))
    progress_path = os.path.join(out, 'progress.json')
    progress = json.load(open(progress_path)) if os.path.exists(progress_path) else {}
    now = time.strftime('%Y-%m-%d %H:%M')
    for name, paths in sorted(maps.items()):
        nodes, links, ladders, seconds, games, facts = [], {}, [], 0, 0, 0
        seen = set()
        for path in paths:
            n, l, d, t = read(path)
            for k in n:
                if k not in seen:
                    seen.add(k)
                    nodes.append(k)
            for k, f in l.items():
                m = links.setdefault(k, {'g': False, 'b': False, 'j': False, 'J': False, 'c': False, 'v': 0})
                for flag in 'gbjJc':
                    m[flag] = m[flag] or f[flag]
                m['v'] |= f['v']
            for x in d:
                if x not in ladders:
                    ladders.append(x)
            seconds, games, facts = seconds + t[0], games + t[1], facts + t[2]
        counts = {flag: sum(1 for f in links.values() if f[flag] and not (flag == 'b' and f['g'])) for flag in 'gbjJc'}
        counts['v'] = sum(1 for f in links.values() if f['v'])
        with open(os.path.join(out, name + '.txt'), 'w', newline='\r\n') as o:
            o.write('# What the bots learned on %s, merged from %d training consoles (train/merge.py, %s).\n' % (name, len(paths), now))
            o.write('# As bots_learned.txt it loads in the game; its link and ladder lines can go in the map\'s bots.txt.\n')
            o.write('trained %d %d %d\n' % (seconds, games, facts))
            number = {}
            for k in nodes + [k for link in links for k in link]:
                if k not in number:
                    number[k] = len(number)
                    o.write('node %.2f %.2f %.2f\n' % k)
            # (v1.262: links by node number, each node's that make a link first: a waypoint holds 8, the game keeps the
            # first that fit)
            def rank(item):
                (a, b), f = item
                return (number[a], 0 if f['g'] or f['j'] or f['c'] else 1)
            for (a, b), f in sorted(links.items(), key=rank):
                flags = ''.join(' ' + flag for flag in 'gbjJc' if f[flag] and not (flag == 'b' and f['g']))
                if f['v']:
                    flags += ' v%x' % f['v']
                o.write('l %d %d%s\n' % (number[a], number[b], flags))
            for x in ladders:
                o.write('ladder %s\n' % ' '.join(x))
        history = progress.setdefault(name, [])
        history.append({'at': now, 'seconds': seconds, 'games': games, 'facts': facts, 'links': len(links),
                        'counts': counts, 'consoles': len(paths)})
        # (how much it's still learning: things learned per hour over the last two hours of training)
        rate = None
        for older in reversed(history[:-1]):
            if seconds - older['seconds'] >= 2 * 3600:
                rate = (facts - older['facts']) * 3600.0 / (seconds - older['seconds'])
                break
        history[-1]['rate_per_hour'] = rate
        print('%-28s %6.1f h trained, %4d games, %5d learned, %5d links (%d walked, %d unusable, %d jumps, %d vehicle)%s'
              % (name, seconds / 3600.0, games, facts, len(links), counts['g'], counts['b'], counts['j'], counts['v'],
                 '' if rate is None else ', %.1f an hour lately' % rate))
    json.dump(progress, open(progress_path, 'w'), indent=1)


if __name__ == '__main__':
    main()
