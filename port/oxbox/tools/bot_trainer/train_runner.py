"""Halo 1 Unlimited bot trainer runner: several xemu consoles playing the bot trainer, their learning copied out.

Run it with Python 3 (no extra packages): python train_runner.py   (or double-click train_runner.bat beside it)
Everything is relative to this file's folder:
    train_settings.ini      the settings (written with the defaults the first time)
    training_disk.qcow2     the training console's disk (Halo 1 Unlimited installed, the maps, the trainer on)
    instances/<name>/       each console's own copy of the disk, its EEPROM copy, xemu.toml, serial.log
    out/<name>_e<epoch>/    each console's learning: <group>~<map>.txt (its maps' bots_learned.txt), copied every
                            extract_minutes while it runs; a console whose disk had to be made again starts a new epoch
    out/runner.log, out/status.txt
    stop.txt                make this file (empty is fine) and the runner stops every console and ends
The consoles' BIOS, MCPX and EEPROM come from your own xemu's settings (xemu.toml), never from here.

A console that stops (xemu closed, crashed) starts again; one whose training hasn't grown for stall_minutes starts
again; one that can't start (its disk damaged after a crash) gets a fresh copy of training_disk.qcow2. Lab tool."""
import configparser, glob, os, shutil, struct, subprocess, sys, time, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, 'out')
DEFAULTS = {
    'xemu_path': '',            # (empty: looked for)
    'instances': '5',
    'name_prefix': 'pc',
    'extract_minutes': '15',
    'stall_minutes': '30',
    'start_gap_seconds': '20',  # (between consoles starting: less disk and GPU rush)
    'xemu_settings': '',        # (empty: your xemu.toml, looked for)
}


def log(text):
    line = time.strftime('%Y-%m-%d %H:%M:%S ') + text
    print(line, flush=True)
    os.makedirs(OUT, exist_ok=True)
    with open(os.path.join(OUT, 'runner.log'), 'a', encoding='utf-8') as f:
        f.write(line + '\n')


# ---------- reading an xemu disk: qcow2 (or raw), then the E: partition's FATX

class Disk:
    def __init__(self, path):
        self.f = open(path, 'rb')
        head = self.f.read(104)
        self.qcow = head[:4] == b'QFI\xfb'
        if self.qcow:
            version, backing = struct.unpack_from('>IQ', head, 4)
            if backing:
                raise ValueError('a qcow2 disk with a backing file')
            self.cluster_bits = struct.unpack_from('>I', head, 20)[0]
            self.l1_size, self.l1_offset = struct.unpack_from('>IQ', head, 36)
            self.cluster = 1 << self.cluster_bits
            self.l2_entries = self.cluster // 8
            self.f.seek(self.l1_offset)
            self.l1 = struct.unpack('>%dQ' % self.l1_size, self.f.read(8 * self.l1_size))
            self.l2_cache = {}

    def read(self, offset, size):
        if not self.qcow:
            self.f.seek(offset)
            return self.f.read(size)
        out = bytearray()
        while size > 0:
            in_cluster = offset & (self.cluster - 1)
            n = min(size, self.cluster - in_cluster)
            cluster_index = offset >> self.cluster_bits
            l1_index, l2_index = divmod(cluster_index, self.l2_entries)
            data = None
            if l1_index < len(self.l1):
                l2_offset = self.l1[l1_index] & 0x00FFFFFFFFFFFE00
                if l2_offset:
                    l2 = self.l2_cache.get(l2_offset)
                    if l2 is None:
                        self.f.seek(l2_offset)
                        l2 = struct.unpack('>%dQ' % self.l2_entries, self.f.read(self.cluster))
                        self.l2_cache[l2_offset] = l2
                    entry = l2[l2_index]
                    if entry & (1 << 62):
                        raise ValueError('a compressed cluster (not written by xemu)')
                    host = entry & 0x00FFFFFFFFFFFE00
                    if host and not (entry & 1):
                        self.f.seek(host + in_cluster)
                        data = self.f.read(n)
            out += data if data is not None else bytes(n)
            offset += n
            size -= n
        return bytes(out)

    def close(self):
        self.f.close()


class Fatx:
    E, E_SIZE = 0xABE80000, 0x1312D6000

    def __init__(self, disk):
        self.d = disk
        h = disk.read(self.E, 4096)
        if h[:4] != b'FATX':
            raise ValueError('no FATX volume at E:')
        spc, self.root = struct.unpack_from('<II', h, 8)
        self.cs = spc * 512
        clusters = self.E_SIZE // self.cs
        self.wide = clusters >= 0xFFF0
        fat_bytes = ((clusters + 1) * (4 if self.wide else 2) + 4095) & ~4095
        self.fat_at = self.E + 0x1000
        self.data = self.E + 0x1000 + fat_bytes
        self.fat_cache = {}

    def next_cluster(self, c):
        width = 4 if self.wide else 2
        page = (c * width) // 65536
        if page not in self.fat_cache:
            self.fat_cache[page] = self.d.read(self.fat_at + page * 65536, 65536)
        b = self.fat_cache[page]
        return struct.unpack_from('<I' if self.wide else '<H', b, (c * width) % 65536)[0]

    def chain(self, c):
        out, end = [], 0xFFFFFFF0 if self.wide else 0xFFF0
        while c and len(out) < 1000000:
            out.append(c)
            n = self.next_cluster(c)
            if n >= end or n == 0:
                break
            c = n
        return out

    def entries(self, c):
        for cl in self.chain(c):
            b = self.d.read(self.data + (cl - 1) * self.cs, self.cs)
            for i in range(0, self.cs, 64):
                n = b[i]
                if n in (0, 0xFF):
                    return
                if n == 0xE5 or n > 42:
                    continue
                attr = b[i + 1]
                first, size = struct.unpack_from('<II', b, i + 44)
                yield b[i + 2:i + 2 + n].decode('latin-1'), attr, first, size

    def find(self, path):
        c, attr, size = self.root, 0x10, 0
        for part in [p for p in path.replace('\\', '/').strip('/').split('/') if p]:
            m = [e for e in self.entries(c) if e[0].lower() == part.lower()]
            if not m:
                return None
            _, attr, c, size = m[0]
        return c, attr, size

    def listdir(self, path):
        f = self.find(path)
        if not f or not (f[1] & 0x10):
            return []
        return [(name, bool(attr & 0x10)) for name, attr, _, _ in self.entries(f[0])]

    def read_file(self, path, limit=1 << 22):
        f = self.find(path)
        if not f or (f[1] & 0x10) or f[2] > limit:
            return None
        out = bytearray()
        for cl in self.chain(f[0]):
            out += self.d.read(self.data + (cl - 1) * self.cs, self.cs)
            if len(out) >= f[2]:
                break
        return bytes(out[:f[2]])


INSTALL = 'Games/Halo 1 Unlimited'


def learned_files(disk_path):
    """{'<group>~<map>': text} for every map folder's bots_learned.txt on the disk; None when the disk can't be read"""
    try:
        disk = Disk(disk_path)
    except (OSError, ValueError):
        return None
    try:
        fs = Fatx(disk)
        found = {}
        for group, is_dir in fs.listdir(INSTALL + '/maps'):
            if not is_dir or group.lower() in ('showcase', 'bots'):
                continue
            for name, sub in fs.listdir(INSTALL + '/maps/' + group):
                if sub:
                    data = fs.read_file('%s/maps/%s/%s/bots_learned.txt' % (INSTALL, group, name))
                    if data:
                        found[group + '~' + name] = data
        return found
    except (OSError, ValueError, struct.error, IndexError):
        return None
    finally:
        disk.close()


def trained_seconds(text):
    """(seconds, complete): a learned file's trained line, and whether the file looks whole (its last line ended)"""
    try:
        s = text.decode('latin-1')
    except Exception:
        return 0, False
    seconds = 0
    for line in s.splitlines():
        p = line.split()
        if p and p[0] == 'trained' and len(p) >= 4:
            try:
                seconds = int(float(p[1]))
            except ValueError:
                pass
    return seconds, s.endswith('\n') and 'trained ' in s


# ---------- settings, xemu and its settings

def settings():
    path = os.path.join(HERE, 'train_settings.ini')
    c = configparser.ConfigParser()
    c['runner'] = DEFAULTS
    if os.path.exists(path):
        c.read(path, encoding='utf-8')
    else:
        with open(path, 'w', encoding='utf-8') as f:
            f.write('# Halo 1 Unlimited bot trainer runner (train_runner.py). Change and start it again.\n')
            c.write(f)
    return c['runner']


def find_xemu(given):
    if given and os.path.exists(given):
        return given
    names = ['xemu.exe'] if os.name == 'nt' else ['xemu']
    places = [HERE, os.path.join(os.environ.get('ProgramFiles', 'C:\\Program Files'), 'xemu'),
              os.path.join(os.environ.get('LOCALAPPDATA', ''), 'Programs', 'xemu'), 'C:\\xemu', os.path.expanduser('~/xemu')]
    for place in places:
        for name in names:
            p = os.path.join(place, name)
            if os.path.exists(p):
                return p
    for name in names:
        p = shutil.which(name)
        if p:
            return p
    return None


def xemu_files(given, xemu):
    """(bootrom, flashrom, eeprom) from your xemu.toml"""
    places = [given] if given else []
    places += [os.path.join(os.path.dirname(xemu), 'xemu.toml'),
               os.path.join(os.environ.get('APPDATA', ''), 'xemu', 'xemu', 'xemu.toml'),
               os.path.expanduser('~/.local/share/xemu/xemu/xemu.toml')]
    for p in places:
        if p and os.path.exists(p):
            files = {}
            section = ''
            for line in open(p, encoding='utf-8', errors='replace'):
                line = line.strip()
                if line.startswith('['):
                    section = line.strip('[]').strip()
                elif '=' in line and section == 'sys.files':
                    k, v = [x.strip() for x in line.split('=', 1)]
                    files[k] = v.strip('\'"')
            if files.get('bootrom_path') and files.get('flashrom_path'):
                return files['bootrom_path'], files['flashrom_path'], files.get('eeprom_path', ''), p
    return None


def toml_path(p):
    return "'" + p.replace("'", '') + "'"


class Console:
    def __init__(self, name, folder):
        self.name, self.folder = name, folder
        self.proc = None
        self.started = 0.0
        self.quick_exits = 0
        self.no_serial = False      # (xemu started without the serial log: one that wouldn't start with it)
        self.fresh_tried = False    # (a fresh disk tried after it kept ending at once)
        self.dead = False           # (given up on: it won't start)
        self.epoch = 1
        self.best_seconds = -1
        self.grown_at = time.time()
        epochs = sorted(int(p.rsplit('_e', 1)[1]) for p in glob.glob(os.path.join(OUT, name + '_e*'))
                        if p.rsplit('_e', 1)[1].isdigit())
        if epochs:
            self.epoch = epochs[-1]

    @property
    def disk(self):
        return os.path.join(self.folder, 'hdd.qcow2')

    def out_dir(self):
        return os.path.join(OUT, '%s_e%d' % (self.name, self.epoch))


def fresh_disk(console, base, new_epoch):
    os.makedirs(console.folder, exist_ok=True)
    tmp = console.disk + '.copying'
    shutil.copyfile(base, tmp)
    os.replace(tmp, console.disk)
    if new_epoch:
        console.epoch += 1
        log('%s: a fresh copy of the training disk (epoch %d: its earlier learning stays in out\\)' % (console.name, console.epoch))


def start(console, xemu, bios):
    bootrom, flashrom, eeprom, _ = bios
    os.makedirs(console.folder, exist_ok=True)
    own_eeprom = os.path.join(console.folder, 'eeprom.bin')
    if eeprom and os.path.exists(eeprom) and not os.path.exists(own_eeprom):
        shutil.copyfile(eeprom, own_eeprom)
    toml = os.path.join(console.folder, 'xemu.toml')
    with open(toml, 'w', encoding='utf-8') as f:
        f.write('[general]\nshow_welcome = false\nskip_boot_anim = true\n[general.updates]\ncheck = false\n'
                '[display.window]\nstartup_size = \'640x480\'\n[net]\nenable = false\n[audio]\nvolume_limit = 0.0\n'
                '[sys.files]\nbootrom_path = %s\nflashrom_path = %s\neeprom_path = %s\nhdd_path = %s\n'
                % (toml_path(bootrom), toml_path(flashrom), toml_path(own_eeprom if os.path.exists(own_eeprom) else eeprom),
                   toml_path(console.disk)))
    serial = os.path.join(console.folder, 'serial.log')
    args = [xemu, '-config_path', toml]
    if not console.no_serial:
        args += ['-chardev', 'file,id=s0,path=' + serial, '-device', 'isa-serial,iobase=0x3f8,irq=10,chardev=s0']
    flags = 0x00000008 if os.name == 'nt' else 0      # (DETACHED_PROCESS: no console window of its own)
    console.proc = subprocess.Popen(args, cwd=console.folder, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                                    creationflags=flags)
    console.started = time.time()
    console.grown_at = time.time()
    log('%s: started (xemu %d)' % (console.name, console.proc.pid))


def stop(console):
    if console.proc and console.proc.poll() is None:
        console.proc.terminate()
        try:
            console.proc.wait(20)
        except subprocess.TimeoutExpired:
            console.proc.kill()
    console.proc = None


def extract(console):
    """the console's learning copied to out\\: True when its disk was read"""
    found = learned_files(console.disk)
    if found is None:
        return False
    os.makedirs(console.out_dir(), exist_ok=True)
    total = 0
    for key, data in found.items():
        seconds, whole = trained_seconds(data)
        target = os.path.join(console.out_dir(), key + '.txt')
        old = open(target, 'rb').read() if os.path.exists(target) else b''
        old_seconds, _ = trained_seconds(old) if old else (0, False)
        if whole and seconds >= old_seconds:
            tmp = target + '.tmp'
            with open(tmp, 'wb') as f:
                f.write(data)
            os.replace(tmp, target)
            total += seconds
        else:
            total += old_seconds
    if total > console.best_seconds:
        console.best_seconds = total
        console.grown_at = time.time()
    return True


def status(consoles):
    lines = ['Halo 1 Unlimited bot trainer, %s' % time.strftime('%Y-%m-%d %H:%M:%S')]
    for c in consoles:
        up = time.time() - c.started if c.proc and c.proc.poll() is None else 0
        lines.append('%-8s %s, epoch %d, up %d min, its maps trained %.2f h in all' % (
            c.name, 'given up on' if c.dead else 'running' if up else 'stopped', c.epoch, up // 60,
            max(c.best_seconds, 0) / 3600.0))
    with open(os.path.join(OUT, 'status.txt'), 'w', encoding='utf-8') as f:
        f.write('\n'.join(lines) + '\n')


def main():
    s = settings()
    base = os.path.join(HERE, 'training_disk.qcow2')
    if not os.path.exists(base):
        sys.exit('No training_disk.qcow2 beside this file.')
    xemu = find_xemu(s['xemu_path'])
    if not xemu:
        sys.exit('xemu not found: put its path in train_settings.ini (xemu_path = ...).')
    bios = xemu_files(s['xemu_settings'], xemu)
    if not bios:
        sys.exit('Your xemu settings (xemu.toml, with the BIOS and MCPX files) not found: put its path in '
                 'train_settings.ini (xemu_settings = ...).')
    stop_path = os.path.join(HERE, 'stop.txt')
    if os.path.exists(stop_path):
        os.remove(stop_path)
    count = max(1, int(s['instances']))
    consoles = [Console('%s%d' % (s['name_prefix'], k + 1), os.path.join(HERE, 'instances', '%s%d' % (s['name_prefix'], k + 1)))
                for k in range(count)]
    log('runner: %d consoles, xemu %s, its settings %s' % (count, xemu, bios[3]))
    for c in consoles:
        if not os.path.exists(c.disk):
            log('%s: copying the training disk' % c.name)
            fresh_disk(c, base, False)
    for k, c in enumerate(consoles):
        start(c, xemu, bios)
        if k + 1 < len(consoles):
            time.sleep(int(s['start_gap_seconds']))
    extract_every = int(s['extract_minutes']) * 60
    stall = int(s['stall_minutes']) * 60
    next_extract = time.time() + extract_every
    try:
        while not os.path.exists(stop_path):
            time.sleep(10)
            now = time.time()
            for c in consoles:
                if c.dead or not (c.proc and c.proc.poll() is not None):
                    continue
                quick = now - c.started < 120
                c.quick_exits = c.quick_exits + 1 if quick else 0
                log('%s: xemu ended (code %s)%s' % (c.name, c.proc.returncode, ', soon after starting' if quick else ''))
                c.proc = None
                extract(c)
                # (ending at once twice: first without the serial log, then a fresh disk, then given up)
                if c.quick_exits >= 2 and not c.no_serial:
                    c.no_serial = True
                    c.quick_exits = 0
                    log('%s: started again without its serial log' % c.name)
                elif (c.quick_exits >= 2 and not c.fresh_tried) or learned_files(c.disk) is None:
                    fresh_disk(c, base, True)
                    c.fresh_tried = True
                    c.quick_exits = 0
                elif c.quick_exits >= 2:
                    c.dead = True
                    log('%s: xemu won\'t keep running even on a fresh disk: given up on (see out\\runner.log; '
                        'try starting instances\\%s\\xemu.toml in xemu yourself)' % (c.name, c.name))
                    continue
                start(c, xemu, bios)
            if now >= next_extract:
                next_extract = now + extract_every
                for c in consoles:
                    if not extract(c):
                        log('%s: its disk couldn\'t be read this time' % c.name)
                    if c.proc and now - c.grown_at > stall and now - c.started > stall:
                        log('%s: no training for %d minutes: started again' % (c.name, stall // 60))
                        stop(c)
                        extract(c)
                        start(c, xemu, bios)
                status(consoles)
    except KeyboardInterrupt:
        pass
    log('runner: stopping')
    for c in consoles:
        stop(c)
        extract(c)
    status(consoles)
    if os.path.exists(stop_path):
        os.remove(stop_path)
    log('runner: stopped')


if __name__ == '__main__':
    main()
