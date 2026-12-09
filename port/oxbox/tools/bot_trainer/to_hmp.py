"""bot_trainer/to_hmp.py MERGED_DIR HMP_OUTPUT_DIR OUT_DIR [--min-hours H]: the laptop's bot training as Halo Map
Porter's bots.txt files.

MERGED_DIR holds the training runner's merged learned files, <group>~<folder>.txt (srvtrain/merged: what
merge.py writes). HMP_OUTPUT_DIR is HMP's "Copy to Xbox maps" folder. For every map trained for at least H hours
(default 1) whose folder HMP_OUTPUT_DIR has, OUT_DIR/<group>/<folder>/bots.txt is written: the map's bots.txt as
HMP's own "Train bots" leaves it (botnodes.cpp keep_training), so that copying OUT_DIR over HMP_OUTPUT_DIR puts the
training in place and HMP keeps it through later conversions (a bots.txt with a 'trained' line keeps its training).

- The training: the laptop's merged with what that bots.txt was already trained with, if anything (merge.py's rules:
  links' flags combined, walked beats unusable, the training summed).
- HMP's part: its comment lines, and the waypoints, ladders and links it made that the training lacks (keep_training's
  rules: a waypoint within 0.25 across / 0.3 up of a trained one isn't added; guessed-unusable links aren't kept).
Writes OUT_DIR/report.txt (one line a map). Nothing in HMP_OUTPUT_DIR is changed."""

import os
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import merge  # noqa: E402

TRAINED_COMMENT = "# Bots trained by Halo 1 Unlimited's server (halo --train-map); l <from> <to>: links by node number"


def lines(text):
    out = [l[:-1] if l.endswith('\r') else l for l in text.split('\n')]
    while out and out[-1] == '':
        out.pop()
    return out


def point(line):
    p = line[5:].split()
    try:
        return tuple(float(x) for x in p[:3]) if len(p) >= 3 else None
    except ValueError:
        return None


def keep_training(had, fresh):
    """botnodes.cpp keep_training(had, fresh): HMP's bots.txt (fresh) with the training in had kept"""
    old, now = lines(had), lines(fresh)
    if not any(l.startswith('trained ') for l in old):
        return fresh, 0
    s = ''.join(l + '\n' for l in now if l == '' or l[0] == '#')
    s += '\n'
    in_training = False
    for l in old:
        if l.startswith('# Bots trained'):
            in_training = True
        if (in_training and l[:1] == '#') or l.startswith('trained '):
            s += l + '\n'
    if not in_training:
        s += TRAINED_COMMENT + '\n'
    nodes = []
    for l in old:
        if l.startswith('node '):
            p = point(l)
            if p:
                nodes.append(p)
            s += l + '\n'
    added = 0
    for l in now:
        p = point(l) if l.startswith('node ') else None
        if not p:
            continue
        if any(abs(p[0] - q[0]) < 0.25 and abs(p[1] - q[1]) < 0.25 and abs(p[2] - q[2]) < 0.3 for q in nodes):
            continue
        nodes.append(p)
        s += l + '\n'
        added += 1
    kept = set()
    for l in old:
        if l.startswith('l ') or l.startswith('ladder ') or l.startswith('link '):
            s += l + '\n'
            kept.add(l)
    for l in now:
        if (l.startswith('ladder ') or l.startswith('link ')) and l not in kept and not (len(l) > 2 and l.endswith(' b')):
            s += l + '\n'
    return s, added


def trained_of(text):
    for l in lines(text):
        if l.startswith('trained '):
            p = l.split()
            return int(p[1]) if len(p) > 1 and p[1].lstrip('-').isdigit() else 0
    return 0


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    min_hours = 1.0
    if '--min-hours' in sys.argv:
        min_hours = float(sys.argv[sys.argv.index('--min-hours') + 1])
        args.remove(sys.argv[sys.argv.index('--min-hours') + 1])
    if len(args) != 3:
        sys.exit(__doc__)
    merged_dir, hmp_dir, out_dir = args
    report = []
    with tempfile.TemporaryDirectory() as tmp:
        hmp_trained = os.path.join(tmp, 'hmp')
        both = os.path.join(tmp, 'both')
        os.makedirs(hmp_trained)
        names = sorted(n for n in os.listdir(merged_dir) if n.endswith('.txt') and '~' in n)
        for name in names:
            group, folder = name[:-4].split('~', 1)
            bots = os.path.join(hmp_dir, group, folder, 'bots.txt')
            if os.path.isfile(bots) and trained_of(open(bots, encoding='latin-1').read()) > 0:
                with open(os.path.join(hmp_trained, name), 'w', encoding='latin-1') as f:
                    f.write(open(bots, encoding='latin-1').read())
        sys.argv = ['merge.py', both, merged_dir, hmp_trained]
        merge.main()
        for name in names:
            group, folder = name[:-4].split('~', 1)
            where = os.path.join(hmp_dir, group, folder)
            laptop = open(os.path.join(merged_dir, name), encoding='latin-1').read()
            if trained_of(laptop) < min_hours * 3600:
                report.append('%s/%s: left out (%.1f hours of training)' % (group, folder, trained_of(laptop) / 3600))
                continue
            if not os.path.isdir(where):
                report.append('%s/%s: left out (no such folder in HMP\'s output)' % (group, folder))
                continue
            bots = os.path.join(where, 'bots.txt')
            fresh = open(bots, encoding='latin-1').read() if os.path.isfile(bots) else ''
            was = trained_of(fresh)
            trained = open(os.path.join(both, name), encoding='latin-1').read()
            body = '\n'.join(l for l in lines(trained) if not l.startswith('#'))
            had = TRAINED_COMMENT + '\n' + body + '\n'
            # (HMP's comment lines above the training, its old training comments left out: the training's own follows)
            fresh_head = []
            for l in lines(fresh):
                if l.startswith('# Bots trained'):
                    break
                fresh_head.append(l)
            fresh_rest = [l for l in lines(fresh) if not l.startswith('#')]
            text, added = keep_training(had, '\n'.join(fresh_head + fresh_rest) + '\n')
            os.makedirs(os.path.join(out_dir, group, folder), exist_ok=True)
            with open(os.path.join(out_dir, group, folder, 'bots.txt'), 'w', encoding='latin-1', newline='\n') as f:
                f.write(text)
            links = sum(1 for l in lines(text) if l.startswith('l '))
            report.append('%s/%s: %.0f bot-hours (laptop %.0f%s), %d links, %d of HMP\'s waypoints added, %d KB%s' % (
                group, folder, trained_of(text) / 3600, trained_of(laptop) / 3600,
                ', HMP\'s file %.0f' % (was / 3600) if was else '', links, added, (len(text) + 1023) // 1024,
                ' (OVER the game\'s 64 KB)' if len(text) > 65536 else ''))
    os.makedirs(out_dir, exist_ok=True)
    with open(os.path.join(out_dir, 'report.txt'), 'w', encoding='latin-1', newline='\r\n') as f:
        f.write('\n'.join(report) + '\n')
    print('\n'.join(report))


if __name__ == '__main__':
    main()
