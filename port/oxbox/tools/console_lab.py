#!/usr/bin/env python3
"""console_lab.py: tests on a real Xbox from this computer, through the game's console lab link (v1.337: the FTP server
in port/oxbox/net/oxbox_ftp.c, on only when the game's folder has lab_link.txt with a "password = text" line).

The game's folder is "/". The server runs only while the game is in its menus (a map loaded: it's off), so every
command waits for it to answer (--wait seconds, default 60).

  console_lab.py [--host H] [--wait S] build                 this build's number
  console_lab.py ls [PATH]                                   a folder's listing
  console_lab.py get REMOTE [LOCAL]                          a file from the console
  console_lab.py put LOCAL REMOTE                            a file to the console (written as REMOTE.lab, then renamed)
  console_lab.py rm REMOTE                                   a file deleted
  console_lab.py restart                                     the game started again (opence.ini read again)
  console_lab.py install PACKAGE.oxpk [--build N]            the package installed by the updater, the game started;
                                                             waits for the build (the package's, or N) to answer
  console_lab.py logs OUT_DIR                                oxbox_log.txt, oxbox_log_previous.txt, debug.txt and perf\\
                                                             ("/tdata" is the title data, T:, where the log may be)
  console_lab.py sweep OUT_DIR --ini FILE [--list FILE]      opence.ini (and perf\\sweep_list_pN.txt) put, the game
                [--timeout MIN]                            restarted, waited for until the log says the sweep is
                                                             done, then the logs fetched

Settings: ~/.config/h1u/console.conf (H1U_CONSOLE_CONF: another file), lines "host = 192.168.x.y" and "password = ..." (the password lab_link.txt has).
"""
import argparse, ftplib, io, os, re, socket, struct, sys, time

CONF = os.environ.get('H1U_CONSOLE_CONF') or os.path.expanduser('~/.config/h1u/console.conf')


def settings():
    s = {}
    if os.path.exists(CONF):
        for line in open(CONF, encoding='utf-8'):
            if '=' in line and not line.lstrip().startswith('#'):
                k, v = line.split('=', 1)
                s[k.strip().lower()] = v.strip()
    return s


class Console:
    def __init__(self, host, password, wait):
        self.host, self.password, self.wait = host, password, wait
        self.ftp = None

    def connect(self, wait=None):
        """the server, waited for (it's off while a map is loaded, and gone while the console restarts)"""
        if self.ftp:
            try:
                self.ftp.voidcmd('NOOP')
                return self.ftp
            except (OSError, EOFError, ftplib.Error):
                self.ftp = None   # (one client at a time: a dead one let go before a new one)
        deadline = time.time() + (self.wait if wait is None else wait)
        last = None
        while True:
            try:
                f = ftplib.FTP()
                f.connect(self.host, 21, timeout=60)   # (a big file's last bytes: the console's disk can take a while)
                f.login('lab', self.password)
                if 'Halo 1 Unlimited' not in f.welcome:
                    f.close()
                    raise ftplib.error_perm('not the game (a dashboard\'s FTP?): ' + f.welcome.splitlines()[0])
                self.ftp = f
                return f
            except (OSError, EOFError, ftplib.Error) as e:
                last = e
                if isinstance(e, ftplib.error_perm) and 'Wrong password' in str(e):
                    raise
            if time.time() > deadline:
                raise SystemExit('the console\'s lab link didn\'t answer (%s)' % last)
            time.sleep(3)

    def close(self):
        if self.ftp:
            try:
                self.ftp.quit()
            except Exception:
                pass
        self.ftp = None

    def build(self):
        reply = self.connect().sendcmd('SITE BUILD')
        m = re.search(r'build (\d+)', reply)
        return int(m.group(1)) if m else None

    def site(self, what):
        f = self.connect()
        try:
            f.sendcmd('SITE ' + what)
        except (EOFError, OSError):
            pass
        self.ftp = None   # (the server ends the session as it goes)

    def get(self, remote, local):
        f = self.connect()
        os.makedirs(os.path.dirname(os.path.abspath(local)), exist_ok=True)
        with open(local + '.part', 'wb') as out:
            f.retrbinary('RETR ' + remote, out.write)
        os.replace(local + '.part', local)

    def put(self, local, remote):
        f = self.connect()
        self.make_folders(remote)
        with open(local, 'rb') as data:
            f.storbinary('STOR ' + remote + '.lab', data)
        try:
            f.delete(remote)
        except ftplib.error_perm:
            pass
        f.rename(remote + '.lab', remote)
        if f.size(remote) != os.path.getsize(local):
            raise SystemExit('%s: the console has %s bytes, not %d' % (remote, f.size(remote), os.path.getsize(local)))

    def make_folders(self, remote):
        """the folders a remote file goes in, made where missing"""
        f = self.connect()
        parts = remote.strip('/').split('/')[:-1]
        path = ''
        for part in parts:
            path += '/' + part
            try:
                f.mkd(path)
            except ftplib.error_perm:
                pass

    def put_bytes(self, data, remote):
        f = self.connect()
        f.storbinary('STOR ' + remote, io.BytesIO(data))

    def names(self, folder):
        try:
            return self.connect().nlst(folder)
        except ftplib.error_perm:
            return []

    def wait_gone(self, seconds=90):
        """after SITE RESTART or UPDATE: until the server stops answering (the game has gone), so the wait after it
        can't take the old game for the new one"""
        deadline = time.time() + seconds
        while time.time() < deadline:
            try:
                s = socket.create_connection((self.host, 21), timeout=3)
                s.close()
            except OSError:
                return True
            time.sleep(1)
        return False

    def wait_for_build(self, build, minutes):
        """after a restart or an install: the server back with that build (or any, when build is None)"""
        deadline = time.time() + minutes * 60
        if not self.wait_gone():
            print('the console\'s lab link never went away: it may not have restarted')
        while time.time() < deadline:
            try:
                got = Console.build(self)
                if build is None or got == build:
                    return got
                print('the console answers with build %s, waiting for %s' % (got, build))
            except SystemExit:
                pass
            self.close()
            time.sleep(10)
        raise SystemExit('no build %s on the console after %d minutes' % (build, minutes))


def package_build(path):
    """the build number a package says (mkpackage.py --build: its name's "v1.N", the usual way)"""
    head = open(path, 'rb').read(4096)
    m = re.search(rb'v1\.(\d+)', head)
    return int(m.group(1)) if m else None


def fetch_logs(c, out):
    os.makedirs(out, exist_ok=True)
    got = []
    for name in ('oxbox_log.txt', 'oxbox_log_previous.txt', 'debug.txt'):
        for folder in ('/', '/tdata/'):   # (the log is on T: when the game's folder can't be written)
            try:
                c.get(folder + name, os.path.join(out, name))
                got.append(folder + name)
                break
            except ftplib.error_perm:
                pass
    for name in c.names('/perf'):
        leaf = name.rsplit('/', 1)[-1]
        if leaf in ('.', '..') or '.' not in leaf:
            continue
        try:
            c.get('/perf/' + leaf, os.path.join(out, 'perf', leaf))
            got.append('perf/' + leaf)
        except ftplib.error_perm:
            pass
    return got


def main():
    s = settings()
    p = argparse.ArgumentParser(description='tests on a real Xbox through the game\'s console lab link')
    p.add_argument('--host', default=s.get('host'))
    p.add_argument('--wait', type=int, default=60, help='seconds to wait for the lab link to answer')
    p.add_argument('command')
    p.add_argument('args', nargs='*')
    p.add_argument('--build', type=int)
    p.add_argument('--ini')
    p.add_argument('--list')
    p.add_argument('--timeout', type=int, default=120, help='minutes (sweep, install)')
    a = p.parse_args()
    if not a.host or not s.get('password'):
        raise SystemExit('host and password: %s ("host = ..." and "password = ..." lines)' % CONF)
    c = Console(a.host, s['password'], a.wait)
    if a.command == 'build':
        print(c.build())
    elif a.command == 'ls':
        c.connect().retrlines('LIST ' + (a.args[0] if a.args else '/'))
    elif a.command == 'get':
        c.get(a.args[0], a.args[1] if len(a.args) > 1 else os.path.basename(a.args[0]))
    elif a.command == 'put':
        c.put(a.args[0], a.args[1])
    elif a.command == 'rm':
        c.connect().delete(a.args[0])
    elif a.command == 'restart':
        before = c.build()
        c.site('RESTART')
        print('build', c.wait_for_build(before, a.timeout))
    elif a.command == 'install':
        package = a.args[0]
        want = a.build or package_build(package)
        # (the updater installs a test package, not signed, only with developer.ini's developer = 1 beside it)
        if not any(n.rsplit('/', 1)[-1].lower() == 'developer.ini' for n in c.names('/updater')):
            c.put_bytes(b'developer = 1\r\n', '/updater/developer.ini')
        c.put(package, '/updater/opence.oxpk')
        c.put_bytes(b'console lab install: update this Halo folder from the package here, then start it (console_lab.py)\r\n',
                    '/updater/auto_update.txt')
        c.site('UPDATE')
        print('installing; waiting for build %s' % want)
        print('build', c.wait_for_build(want, a.timeout))
    elif a.command == 'logs':
        for name in fetch_logs(c, a.args[0]):
            print(name)
    elif a.command == 'sweep':
        out = a.args[0]
        if not a.ini:
            raise SystemExit('sweep needs --ini FILE')
        ini = open(a.ini, 'rb').read()
        c.put(a.ini, '/opence.ini')
        m = re.search(rb'perf_sweep_pass\s*=\s*(\d+)', ini)
        if a.list:
            if not m:
                raise SystemExit('--list needs perf_sweep_pass in the ini')
            try:
                c.connect().mkd('/perf')
            except ftplib.error_perm:
                pass   # (there already)
            c.put(a.list, '/perf/sweep_list_p%s.txt' % m.group(1).decode())
        before = c.build()
        c.site('RESTART')
        c.wait_for_build(before, 10)
        deadline = time.time() + a.timeout * 60
        while time.time() < deadline:
            time.sleep(30)
            try:
                try:
                    c.get('/oxbox_log.txt', os.path.join(out, 'oxbox_log.txt'))
                except ftplib.error_perm:
                    c.get('/tdata/oxbox_log.txt', os.path.join(out, 'oxbox_log.txt'))
            except (SystemExit, ftplib.Error, OSError, EOFError):
                c.close()
                continue
            log = open(os.path.join(out, 'oxbox_log.txt'), 'rb').read()
            if b'every map is done' in log or b'nothing left to do' in log:
                break
            c.close()
        else:
            print('the sweep didn\'t finish in %d minutes: the logs as they are' % a.timeout)
        for name in fetch_logs(c, out):
            print(name)
    else:
        raise SystemExit('commands: build ls get put rm restart install logs sweep')
    c.close()


if __name__ == '__main__':
    main()
