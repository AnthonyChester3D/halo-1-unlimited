"""mkxbe.py retail.xbe oxbox.elf out.xbe: the retail Halo XBE with OpenCE's game code (oxbox.elf, linked at
0x3B9000 against the retail libraries) appended to its last section (.cap16), and the retail startup's call to
main redirected to oxbox_entry. Every retail section stays where it was."""
import hashlib, re, struct, subprocess, sys
import os
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
sys.path.insert(0, HERE); import xbe

src, elf, dst = sys.argv[1:4]
sym = {}
for line in subprocess.run(['llvm-nm', elf], capture_output=True, text=True).stdout.splitlines():
    p = line.split()
    if len(p) == 3: sym[p[2]] = int(p[0], 16)
start, end, bss_end, entry = sym['__oxbox_image_start'], sym['__oxbox_image_end'], sym['__oxbox_bss_end'], sym['oxbox_entry']
assert start == 0x3B9000
subprocess.run(['llvm-objcopy', '-O', 'binary', '--only-section=.text', '--only-section=.rodata',
                '--only-section=.data', '--only-section=.init_array', elf, os.path.join(os.path.dirname(elf), 'oxbox_image.bin')], check=True)
image = open(os.path.join(os.path.dirname(elf), 'oxbox_image.bin'), 'rb').read()
assert len(image) == end - start, (hex(len(image)), hex(end - start))

d = bytearray(open(src, 'rb').read())
base = 0x10000

def add_section(d, name, flags, va, vsize, raw, rsize):
    """a section header added after the last one (the loader takes the section's raw data from raw, rsize bytes, and
    maps vsize bytes at va). The XBE header (one page, 0x10000-0x10FFF, under .text) has no room after its section
    headers: what follows them (the shared page counts, the section names, the library versions, the debug names and
    the logo) moves up by one header, and the new section's page counts (its own pages: none shared) and name go
    after it, in the page's unused end, which the header's size grows to take"""
    u = lambda o: struct.unpack_from('<I', d, o)[0]
    nsec, sh = u(0x11c), u(0x120) - base
    at = sh + nsec * 0x38                      # the new section header's place
    ends = [at]                                # the header's used end: as far as its pointers reach
    for i in range(nsec):
        hh = sh + i * 0x38
        ends += [d.index(b'\0', u(hh + 0x14) - base) + 1, u(hh + 0x1c) - base + 2, u(hh + 0x20) - base + 2]
    ends += [u(0x164) - base + 16 * u(0x160), u(0x168) - base + 16, u(0x16c) - base + 16, u(0x170) - base + u(0x174),
             d.index(b'\0', u(0x14c) - base) + 1, d.index(b'\0', u(0x150) - base) + 1]
    e = u(0x154) - base
    while d[e:e + 2] != b'\0\0': e += 2
    used = max(ends + [e + 2])
    assert not any(d[used:u(0x108)]), 'the XBE header past its used end'
    counts = (used + 0x38 + 3) & ~3
    name_at = counts + 4
    room = min(u(sh + i * 0x38 + 0xc) for i in range(nsec))   # (the first section's raw data)
    assert name_at + len(name) + 1 <= room, f'no room in the XBE header for {name}'
    assert not any(d[used:name_at + len(name) + 1]), 'the XBE header page past its used end'
    d[at + 0x38:used + 0x38] = d[at:used]
    d[at:at + 0x38] = bytes(0x38)
    def moved(o):
        p = u(o)
        if base + at <= p < base + used: struct.pack_into('<I', d, o, p + 0x38)
    for i in range(nsec):
        for f in (0x14, 0x1c, 0x20): moved(sh + i * 0x38 + f)
    for o in (0x14c, 0x150, 0x154, 0x164, 0x168, 0x16c, 0x170): moved(o)
    d[counts:counts + 4] = bytes(4)
    d[name_at:name_at + len(name) + 1] = name.encode() + b'\0'
    struct.pack_into('<IIIIIIIII', d, at, flags, va, vsize, raw, rsize, base + name_at, 0, base + counts, base + counts + 2)
    struct.pack_into('<I', d, 0x11c, nsec + 1)
    if u(0x108) < name_at + len(name) + 1:
        struct.pack_into('<I', d, 0x108, (name_at + len(name) + 1 + 3) & ~3)   # size of headers

def section_name(d, i):
    sh = struct.unpack_from('<I', d, 0x120)[0] - base
    nm = struct.unpack_from('<I', d, sh + i * 0x38 + 0x14)[0] - base
    return bytes(d[nm:d.index(b'\0', nm)]).decode('latin-1')

# a retail XBE (NTSC, version 1, 8 or 9), or one without the 16-player XBE's .cap16 (16 KB at 0x3B5000, the section
# this port first went into): an empty .cap16 added, as that XBE has it, so the image goes at 0x3B9000 either way.
# Every retail section stays where it was; the retail certificate (title, keys, media, region) is kept
if section_name(d, struct.unpack_from('<I', d, 0x11c)[0] - 1) != '.cap16':
    nsec0 = struct.unpack_from('<I', d, 0x11c)[0]
    last = struct.unpack_from('<I', d, 0x120)[0] - base + (nsec0 - 1) * 0x38
    assert section_name(d, nsec0 - 1) == '$$XSIMAGE' and \
        struct.unpack_from('<IIII', d, last + 4) == (0x3b37a0, 0x1000, 0x269000, 0x1000), \
        'not a retail Halo XBE (NTSC, version 1, 8 or 9) nor the 16-player one'
    assert len(d) == 0x26b000 and not any(d[0x26a000:]), 'not a retail Halo XBE: its end'
    d = d[:0x26a000] + bytearray(0x4000 + 0x1000)   # .cap16's raw data, then the empty page the 16-player XBE has
    add_section(d, '.cap16', 7, 0x3b5000, 0x4000, 0x26a000, 0x4000)   # writable (1), preload (2), executable (4)
    struct.pack_into('<I', d, 0x10c, 0x3b9000 - base)                   # size of image

# OpenCE code and data placed over the retail game's (port/oxbox/tools/gen_overlay.py): written into the retail sections' raw
# data, which the XBE loader loads at those addresses
lovl = []
for line in subprocess.run(['llvm-readelf', '-S', '-W', elf], capture_output=True, text=True).stdout.splitlines():
    m = re.search(r'\]\s+(\.lovl\d+)\s+\S+\s+([0-9a-f]+)\s+[0-9a-f]+\s+([0-9a-f]+)', line)
    if m: lovl.append((m.group(1), int(m.group(2), 16), int(m.group(3), 16)))
nsec0 = struct.unpack_from('<I', d, 0x11c)[0]
sh0 = struct.unpack_from('<I', d, 0x120)[0] - base
lovl_total = 0
for name, va, size in lovl:
    if not size: continue
    subprocess.run(['llvm-objcopy', '-O', 'binary', f'--only-section={name}', elf, os.path.join(os.path.dirname(elf), 'oxbox_lovl.bin')], check=True)
    blob = open(os.path.join(os.path.dirname(elf), 'oxbox_lovl.bin'), 'rb').read()
    assert len(blob) == size, (name, len(blob), size)
    for i in range(nsec0):
        hh = sh0 + i * 0x38
        sva, svs, sraw, srs = struct.unpack_from('<IIII', d, hh + 4)
        if sva <= va and va + size <= sva + srs:
            d[sraw + va - sva:sraw + va - sva + size] = blob
            break
    else: raise SystemExit(f'{name} at {va:#x}+{size:#x} is not in a retail section\'s raw data')
    lovl_total += size
nsec = struct.unpack_from('<I', d, 0x11c)[0]
sh = struct.unpack_from('<I', d, 0x120)[0] - base
cap = sh + (nsec - 1) * 0x38
assert d[struct.unpack_from('<I', d, cap + 0x14)[0] - base:][:6] == b'.cap16'
assert struct.unpack_from('<IIII', d, cap + 4) == (0x3b5000, 0x4000, 0x26a000, 0x4000)
assert len(d) == 0x26f000 and not any(d[0x26e000:])
raw = bytes(d[0x26a000:0x26e000]) + image
vsz = ((bss_end + 0xFFF) & ~0xFFF) - 0x3b5000
d = d[:0x26a000] + raw
d += bytes((-len(d)) % 0x1000)
struct.pack_into('<III', d, cap + 8, vsz, 0x26a000, len(raw))   # virtual size, raw address, raw size
struct.pack_into('<I', d, 0x10c, 0x3b5000 + vsz - base)          # size of image

# the developers' perf log (port/oxbox/oxbox_perf.c: link.ld's .oxperf and .oxperf.bss) as a section of its own, OXPERF,
# after .cap16: not loaded at boot (no preload flag), so with perf_log off it takes no memory; oxbox_sdk.c loads it
# with the kernel's XeLoadSection when opence.ini turns the log on (add_section).
perf_start, perf_load_end, perf_end = sym['__oxperf_start'], sym['__oxperf_load_end'], sym['__oxperf_end']
perf_size = 0
if perf_end > perf_start:
    subprocess.run(['llvm-objcopy', '-O', 'binary', '--only-section=.oxperf', elf, os.path.join(os.path.dirname(elf), 'oxbox_perf.bin')], check=True)
    perf = open(os.path.join(os.path.dirname(elf), 'oxbox_perf.bin'), 'rb').read()
    assert len(perf) == perf_load_end - perf_start, (hex(len(perf)), hex(perf_load_end - perf_start))
    assert perf_start == 0x3b5000 + vsz and not perf_start & 0xFFF
    perf_raw = len(d)
    d += perf + bytes((-len(perf)) % 0x1000)
    perf_size = ((perf_end + 0xFFF) & ~0xFFF) - perf_start
    # flags: writable (1), executable (4); not preload (2)
    add_section(d, 'OXPERF', 5, perf_start, perf_end - perf_start, perf_raw, len(perf))
    struct.pack_into('<I', d, 0x10c, perf_start + perf_size - base)   # size of image
    nsec += 1
# the developers' FTP server (port/oxbox/net/oxbox_ftp.c: link.ld's .oxftp and .oxftp.bss), likewise its own section,
# OXFTP, right after OXPERF, loaded only when opence.ini says ftp = 1 (oxbox_sdk.c oxbox_ftp_frame)
ftp_start, ftp_load_end, ftp_end = sym['__oxftp_start'], sym['__oxftp_load_end'], sym['__oxftp_end']
ftp_size = 0
if ftp_end > ftp_start:
    subprocess.run(['llvm-objcopy', '-O', 'binary', '--only-section=.oxftp', elf, os.path.join(os.path.dirname(elf), 'oxbox_ftp.bin')], check=True)
    ftpb = open(os.path.join(os.path.dirname(elf), 'oxbox_ftp.bin'), 'rb').read()
    assert len(ftpb) == ftp_load_end - ftp_start, (hex(len(ftpb)), hex(ftp_load_end - ftp_start))
    assert perf_size and ftp_start == perf_start + perf_size and not ftp_start & 0xFFF, (hex(ftp_start), hex(perf_start + perf_size))
    ftp_raw = len(d)
    d += ftpb + bytes((-len(ftpb)) % 0x1000)
    ftp_size = ((ftp_end + 0xFFF) & ~0xFFF) - ftp_start
    add_section(d, 'OXFTP', 5, ftp_start, ftp_end - ftp_start, ftp_raw, len(ftpb))
    struct.pack_into('<I', d, 0x10c, ftp_start + ftp_size - base)   # size of image
    nsec += 1
# the update check (port/oxbox/net/oxbox_update.c and Mbed TLS: link.ld's .oxupd and .oxupd.bss), likewise its own
# section, OXUPD, right after OXFTP, loaded for the check and unloaded after it (oxbox_sdk.c oxbox_update_frame)
upd_start, upd_load_end, upd_end = sym['__oxupd_start'], sym['__oxupd_load_end'], sym['__oxupd_end']
upd_size = 0
if upd_end > upd_start:
    subprocess.run(['llvm-objcopy', '-O', 'binary', '--only-section=.oxupd', elf, os.path.join(os.path.dirname(elf), 'oxbox_update.bin')], check=True)
    updb = open(os.path.join(os.path.dirname(elf), 'oxbox_update.bin'), 'rb').read()
    assert len(updb) == upd_load_end - upd_start, (hex(len(updb)), hex(upd_load_end - upd_start))
    assert ftp_size and upd_start == ftp_start + ftp_size and not upd_start & 0xFFF, (hex(upd_start), hex(ftp_start + ftp_size))
    upd_raw = len(d)
    d += updb + bytes((-len(updb)) % 0x1000)
    upd_size = ((upd_end + 0xFFF) & ~0xFFF) - upd_start
    add_section(d, 'OXUPD', 5, upd_start, upd_end - upd_start, upd_raw, len(updb))
    struct.pack_into('<I', d, 0x10c, upd_start + upd_size - base)   # size of image
    nsec += 1
# Halo 1 Unlimited's Xbox menu screens (port/oxbox/oxbox_menus.c: link.ld's .oxmenu and .oxmenu.bss), likewise its
# own section, OXMENU, right after OXUPD, loaded while ui.map is and unloaded when a game's map loads (oxbox_sdk.c)
menu_start, menu_load_end, menu_end = sym['__oxmenu_start'], sym['__oxmenu_load_end'], sym['__oxmenu_end']
menu_size = 0
if menu_end > menu_start:
    subprocess.run(['llvm-objcopy', '-O', 'binary', '--only-section=.oxmenu', elf, os.path.join(os.path.dirname(elf), 'oxbox_menus.bin')], check=True)
    menub = open(os.path.join(os.path.dirname(elf), 'oxbox_menus.bin'), 'rb').read()
    assert len(menub) == menu_load_end - menu_start, (hex(len(menub)), hex(menu_load_end - menu_start))
    assert upd_size and menu_start == upd_start + upd_size and not menu_start & 0xFFF, (hex(menu_start), hex(upd_start + upd_size))
    menu_raw = len(d)
    d += menub + bytes((-len(menub)) % 0x1000)
    menu_size = ((menu_end + 0xFFF) & ~0xFFF) - menu_start
    add_section(d, 'OXMENU', 5, menu_start, menu_end - menu_start, menu_raw, len(menub))
    struct.pack_into('<I', d, 0x10c, menu_start + menu_size - base)   # size of image
    nsec += 1
# a 128 MB console's RAM cache (port/oxbox/oxbox_ram.c: link.ld's .oxram and .oxram.bss), likewise its own section,
# OXRAM, right after OXMENU, loaded only on a console with 100 MB or more (oxbox_sdk.c oxbox_ram_load)
ram_start, ram_load_end, ram_end = sym['__oxram_start'], sym['__oxram_load_end'], sym['__oxram_end']
ram_size = 0
if ram_end > ram_start:
    subprocess.run(['llvm-objcopy', '-O', 'binary', '--only-section=.oxram', elf, os.path.join(os.path.dirname(elf), 'oxbox_ram.bin')], check=True)
    ramb = open(os.path.join(os.path.dirname(elf), 'oxbox_ram.bin'), 'rb').read()
    assert len(ramb) == ram_load_end - ram_start, (hex(len(ramb)), hex(ram_load_end - ram_start))
    assert menu_size and ram_start == menu_start + menu_size and not ram_start & 0xFFF, (hex(ram_start), hex(menu_start + menu_size))
    ram_raw = len(d)
    d += ramb + bytes((-len(ramb)) % 0x1000)
    ram_size = ((ram_end + 0xFFF) & ~0xFFF) - ram_start
    add_section(d, 'OXRAM', 5, ram_start, ram_end - ram_start, ram_raw, len(ramb))
    struct.pack_into('<I', d, 0x10c, ram_start + ram_size - base)   # size of image
    nsec += 1
# big screenshots (port/oxbox/oxbox_shot.c and zlib's deflate: link.ld's .oxshot and .oxshot.bss), likewise its own
# section, OXSHOT, right after OXRAM, loaded for a shot and unloaded after it (oxbox_sdk.c oxbox_big_screenshot)
shot_start, shot_load_end, shot_end = sym['__oxshot_start'], sym['__oxshot_load_end'], sym['__oxshot_end']
if shot_end > shot_start:
    subprocess.run(['llvm-objcopy', '-O', 'binary', '--only-section=.oxshot', elf, os.path.join(os.path.dirname(elf), 'oxbox_shot.bin')], check=True)
    shotb = open(os.path.join(os.path.dirname(elf), 'oxbox_shot.bin'), 'rb').read()
    assert len(shotb) == shot_load_end - shot_start, (hex(len(shotb)), hex(shot_load_end - shot_start))
    assert ram_size and shot_start == ram_start + ram_size and not shot_start & 0xFFF, (hex(shot_start), hex(ram_start + ram_size))
    shot_raw = len(d)
    d += shotb + bytes((-len(shotb)) % 0x1000)
    shot_size = ((shot_end + 0xFFF) & ~0xFFF) - shot_start
    add_section(d, 'OXSHOT', 5, shot_start, shot_end - shot_start, shot_raw, len(shotb))
    struct.pack_into('<I', d, 0x10c, shot_start + shot_size - base)   # size of image
    nsec += 1
    print('OXSHOT (big screenshots, loaded for a shot): %d bytes at %#x (%d from the file)' % (shot_end - shot_start, shot_start, len(shotb)))

# mainXapiStartup: call main(0, 0, 0) -> call oxbox_entry(0, 0, 0)
site = 0x15cb1
o = site - 0x11000 + 0x1000
assert d[o] == 0xE8 and struct.unpack_from('<i', d, o + 1)[0] == 0x56960 - (site + 5), 'main call site'
struct.pack_into('<i', d, o + 1, entry - (site + 5))

# the retail .text section writable: OpenCE's .bss overlays the retail game code in it (0x25000-0x180C00)
tx = sh
assert d[struct.unpack_from('<I', d, tx + 0x14)[0] - base:][:6] == b'.text\0'
struct.pack_into('<I', d, tx, struct.unpack_from('<I', d, tx)[0] | 1)

# the retail .rdata section writable too: OpenCE's .bss and data can overlay the retail game's read-only data in it
# (port/oxbox/oxbox_overlay.h)
for i in range(struct.unpack_from('<I', d, 0x11c)[0]):
    hh = sh + i * 0x38
    if d[struct.unpack_from('<I', d, hh + 0x14)[0] - base:][:7] == b'.rdata\0':
        struct.pack_into('<I', d, hh, struct.unpack_from('<I', d, hh)[0] | 1)

# the Bink player's sections (BINK*, BINKDATA) not loaded at boot: bink_playback.c loads them for a movie
# (oxbox_sdk.c oxbox_bink_sections), so a game doesn't carry ~110 KB of movie player
for i in range(nsec):
    hh = sh + i * 0x38
    nm = struct.unpack_from('<I', d, hh + 0x14)[0] - base
    if d[nm:nm + 4] == b'BINK':
        struct.pack_into('<I', d, hh, struct.unpack_from('<I', d, hh)[0] & ~2)

# retail XNet's code (the XNET section) not loaded at boot when nothing in OpenCE's image calls it or holds its address:
# the lwIP builds (OXBOX_NET_LWIP) never start XNet, and no retail library refers to it (v1.161; port/oxbox/README.md).
# A call or jump into it, or an instruction operand or an aligned word of OpenCE's loaded data naming one of its
# functions, keeps it loaded, and so does a check that can't run
def xnet_named(lo, hi):
    # (its entry points: the retail functions retail_syms.txt names in it; packed constants such as 0x1b0002 in data
    # aren't addresses)
    entries = set()
    for line in open(os.path.join(HERE, '..', 'retail_syms.txt')):
        p = line.split()
        if len(p) >= 2 and p[1].startswith('0x') and lo <= int(p[1], 16) < hi:
            entries.add(int(p[1], 16))
    try:
        dis = subprocess.run(['llvm-objdump', '-d', '--no-show-raw-insn', elf], capture_output=True, text=True, check=True).stdout
    except Exception:
        return True
    for line in dis.splitlines():
        m = re.search(r'\t(call|jmp|j[a-z]+)l?\s+0x([0-9a-f]+)', line)
        if m and lo <= int(m.group(2), 16) < hi:
            return True
        if any(int(v, 16) in entries for v in re.findall(r'\b0x([0-9a-f]{5,8})\b', line)):
            return True
    heads = subprocess.run(['llvm-readelf', '-S', '-W', elf], capture_output=True, text=True).stdout.splitlines()
    for line in heads:
        m = re.match(r'\s*\[\s*\d+\]\s+(\S+)\s+(PROGBITS|INIT_ARRAY)\s+([0-9a-f]+)\s+\S+\s+\S+\s+\S+\s+(\S+)', line)
        if not m or 'A' not in m.group(4) or 'X' in m.group(4):
            continue
        out = os.path.join(os.path.dirname(elf), 'oxbox_scan.bin')
        if subprocess.run(['llvm-objcopy', '-O', 'binary', '--only-section=' + m.group(1), elf, out]).returncode:
            return True
        blob = open(out, 'rb').read(); os.remove(out)
        va = int(m.group(3), 16)
        for k in range((-va) % 4, len(blob) - 3, 4):
            if struct.unpack_from('<I', blob, k)[0] in entries:
                return True
    return False
for i in range(nsec):
    hh = sh + i * 0x38
    nm = struct.unpack_from('<I', d, hh + 0x14)[0] - base
    if d[nm:nm + 5] == b'XNET\0':
        lo = struct.unpack_from('<I', d, hh + 4)[0]; hi = lo + struct.unpack_from('<I', d, hh + 8)[0]
        if xnet_named(lo, hi):
            print('XNET (retail XNet) stays loaded: the image names it')
        else:
            struct.pack_into('<I', d, hh, struct.unpack_from('<I', d, hh)[0] & ~2)
            print(f'XNET (retail XNet, {(hi - lo) // 1024} KB) not loaded at boot: nothing in the image names it')

# init flags: drop XINIT_LIMIT_DEVKIT_MEMORY (4), so a console with 128 MB (xemu's option) gives the title all of it
struct.pack_into('<I', d, 0x124, struct.unpack_from('<I', d, 0x124)[0] & ~4)
# DirectSound's effects image (15 KB) after the sections, where the loader does not load it: sound_dsound_xbox.c
# reads it from the file for IDirectSound_DownloadEffectsImage and frees it (oxbox_entry.c oxbox_file_blob); its
# offset and size go into the image's marker (OXFXIMG1, then offset and size)
# (the bytes come from OpenCE's own copy of the array, source/sound/sound_dsound_xbox.c's dsound_effects_image)
_snd = open(os.path.join(ROOT, 'source', 'sound', 'sound_dsound_xbox.c'), encoding='latin1').read()
_at = _snd.index('dsound_effects_image[0x3A5C]=')
fx = bytes(int(v, 0) for v in re.findall(r'0x[0-9a-fA-F]+|\b\d+\b', _snd[_snd.index('{', _at) + 1:_snd.index('};', _at)]))
assert len(fx) == 0x3A5C, len(fx)
mark = d.find(b'OXFXIMG1')
assert mark > 0 and d.find(b'OXFXIMG1', mark + 1) < 0, 'effects image marker'
while len(d) % 16: d.append(0)
struct.pack_into('<II', d, mark + 8, len(d), len(fx))
d += fx
# OpenCE's pictures, the same way: read from the file straight into their textures when they're drawn, never in
# memory otherwise (oxbox_entry.c oxbox_picture_read). 16 KB each: the main menu's OPTIONS and PROFILES words (normal,
# highlighted: DXT3 256 x 64), then the postgame's gametype pictures (CTF, King, Slayer, Oddball, Race: A8R8G8B8 64 x 64
# swizzled): port/oxbox/installer/pictures.c, which the installer runs on the Xbox too
_pictures = os.path.join(ROOT, 'port', 'oxbox', 'pictures.bin')
if os.path.exists(_pictures):
    words = open(_pictures, 'rb').read()
else:
    # (not in the repository: made from the game's own ui.map art by installer/mkpictures, see port/oxbox/README.md.
    # Without it the main menu's OPTIONS and PROFILES and the postgame's gametype pictures are blank)
    print('note: port/oxbox/pictures.bin not found: the menu words and gametype pictures will be blank')
    words = bytes(9 * 16384)
assert len(words) == 9 * 16384
mark = d.find(b'OXWORDS1')
assert mark > 0 and d.find(b'OXWORDS1', mark + 1) < 0, 'menu words marker'
while len(d) % 16: d.append(0)
struct.pack_into('<II', d, mark + 8, len(d), len(words))
d += words
# the online test builds' ONLINE GAMES header (DXT3 512 x 64, port/oxbox/installer/pictures.c), if the build has its marker
# (OXONLIN1: oxbox_entry.c, OXBOX_NET_P2P only), the same way
mark = d.find(b'OXONLIN1')
if mark > 0:
    _header = os.path.join(ROOT, 'port', 'oxbox', 'online_games.dxt3')
    if os.path.exists(_header):
        header = open(_header, 'rb').read()
    else:
        # (not in the repository: made from the game's own ui.map art by installer/mkpictures. Without it ONLINE PLAY's games
        # list has no header)
        print('note: port/oxbox/online_games.dxt3 not found: the ONLINE GAMES header will be blank')
        header = bytes(32768)
    assert len(header) == 32768 and d.find(b'OXONLIN1', mark + 1) < 0
    while len(d) % 16: d.append(0)
    struct.pack_into('<II', d, mark + 8, len(d), len(header))
    d += header
# the gametype editor's VEHICLE OPTIONS header and the main menu's OPTIONS screen's (DXT3 512 x 64, installer/pictures.c;
# oxbox_menus.c) and the campaign picker's SELECT CAMPAIGN, after it, the same way (OXVEHIC1, OXOPTNS1, OXCAMPN1:
# oxbox_entry.c). The installer fills the headers in their
# order in the file (installer/package.c)
for _magic, _file, _what in ((b'OXVEHIC1', 'vehicle_options.dxt3', 'VEHICLE OPTIONS'), (b'OXOPTNS1', 'options.dxt3', 'OPTIONS'),
                              (b'OXCAMPN1', 'select_campaign.dxt3', 'SELECT CAMPAIGN')):
    mark = d.find(_magic)
    if mark <= 0:
        continue
    _header = os.path.join(ROOT, 'port', 'oxbox', _file)
    if os.path.exists(_header):
        header = open(_header, 'rb').read()
    else:
        print('note: port/oxbox/%s not found: %s will have a plain text header' % (_file, _what))
        header = bytes(32768)
    assert len(header) == 32768 and d.find(_magic, mark + 1) < 0
    while len(d) % 16: d.append(0)
    struct.pack_into('<II', d, mark + 8, len(d), len(header))
    d += header
cert = struct.unpack_from('<I', d, 0x118)[0] - base
# The title ID: Halo 1 Unlimited's own, 0x4C4A4855 ('LJ' 'HU': Llama Juice, Halo Unlimited; v1.54 on), so its own save
# folder (E:\UDATA\4c4a4855) and storage (T:, E:\TDATA\4c4a4855): its profiles and gametypes (OpenCE's gametype
# options among them) are its own, starting empty, and retail Halo's saves are never read or written. Nothing of the
# player's saves is copied (their E: drive's room is precious); the installer only moves the game's own files (map stats,
# map lists, settings) over from Halo's storage (installer/main.c own_title_folders). The keys stay the retail XBE's. 'LJ' is no retail publisher's code (GameDB-XBOX's 1,343 releases), and no use of the ID is known.
# (Test builds 01-18 had 'OC' 0001, which is Open Crossing's; test build 19 to v1.52 and release 1 had Halo's,
# 0x4D530004; v1.53 had 'OC' 0002.)
TITLE_ID = struct.unpack_from('<I', d, cert + 0x8)[0]
assert TITLE_ID == 0x4D530004, hex(TITLE_ID)
TITLE_ID = 0x4C4A4855
struct.pack_into('<I', d, cert + 0x8, TITLE_ID)
# The certificate's title name (40 UTF-16 characters): "Halo 1 Unlimited", not "Halo", so a dashboard that lists
# games by name shows it beside retail Halo instead of taking it for that one. (The title ID stays Halo's, as above.)
TITLE_NAME = 'Halo 1 Unlimited'
d[cert + 0xC:cert + 0xC + 80] = TITLE_NAME.encode('utf-16-le').ljust(80, b'\0')
for i in range(nsec):
    hh = sh + i * 0x38
    r, rs = struct.unpack_from('<II', d, hh + 0xc)
    d[hh + 0x24:hh + 0x38] = hashlib.sha1(struct.pack('<I', rs) + bytes(d[r:r + rs])).digest()
open(dst, 'wb').write(d)
print(f'overlay code and data written into the retail sections: {lovl_total // 1024} KB in {len(lovl)} sections')
print(f'OXPERF (the perf log, loaded only with perf_log = 1): {perf_end - perf_start} bytes at {perf_start:#x} '
      f'({perf_load_end - perf_start} from the file, {perf_size // 4096} pages)' if perf_size else 'OXPERF: none')
print(f'wrote {dst}: {len(d)} bytes, image {start:#x}-{end:#x}, bss to {bss_end:#x}, entry {entry:#x}, '
      f'.cap16 vsize {vsz:#x}, md5 {hashlib.md5(d).hexdigest()}')
