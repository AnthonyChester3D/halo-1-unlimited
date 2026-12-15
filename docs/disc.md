# Halo 1 Unlimited on a disc

A player can play Halo 1 Unlimited from a disc: a DVD they burned, or a disc image an ISO loader serves as the disc
(Cerbios, StellarOS, XBMC4Gamers; xemu's Load Disc). The disc is made from their own install, so it holds their own
Halo's code and maps: it's theirs, never something the project hands out.

## Making the disc

- On the console: the installer's More..., **Make a disc image** (installer 89). It writes the install's folder as
  `<drive>:\Halo 1 Unlimited.iso` on the drive with the most room (E:, F: or G:); an image over 4 GiB is written in two
  parts, `.1.iso` and `.2.iso` (FATX holds no file that big). It's offered only when the install is up to date, so the
  game on the disc can play from one. `installer/xisowrite.c`.
- On a PC: `port/oxbox/tools/mkxiso.py FOLDER OUT.iso` makes the same image byte for byte (the same layout and the
  same fixed time).

Both leave out the console's own files: logs, perf and screenshots, the map lists' caches, map sharing's leftovers, and
the installer's notes, settings and caches in `updater\` (the tables in both files, which must stay the same).

## The game from a disc (v1.307)

`oxbox_entry.c` sets `oxbox_disc`: 1 when the game was started from a disc (its XBE on `\Device\CdRom`), 2 when it's the
disc's update (below). D: can't be written then, so:

- Small files go in T: (`E:\TDATA\4c4a4855`): the log, `debug.txt`, perf files, screenshots, the map scan and link
  caches, the browser's tags, the pictures caches.
- Maps the player adds (the library, map sharing, Classic Map Packs) go in the hard drive's folder for the disc,
  `oxbox_disc_home`: `T:\disc_home.txt` names it; when it isn't there, the game picks F: or G: with the most room (2 GB at
  least) as `<drive>:\Halo 1 Unlimited disc`, else `E:\TDATA\4c4a4855`. Its `maps\` is the map list's third folder
  (`hmp_maps.c` roots: 0 the disc's `d:\maps`, 1 the visits, under the hard drive folder, 2 the hard drive folder's
  maps). A map in two folders is one entry, the newer copy's: everything on a disc has the disc's one date, so a newer
  copy on the hard drive wins.
- `stock.shared` isn't read from the disc as the game plays (v1.308): the first map that draws on it copies it, once,
  to the hard drive's cache, the second cache drive's `q:\cache006.map` (688 MB; `oxbox_shared_cache_drive`), as the
  retail game copied its maps off the disc, and textures and sounds are read from there. The cache copy copies a file
  stored unpacked as it is (its size is its header's length: `cache_copy_raw`). Every other cache file is thrown away
  at a launch (a copy cut short kept a whole header over missing data); this one is kept when `T:\shared_cache.txt`
  says it's whole: written once its copy is flushed (its name, checksum and length), deleted when a copy into it
  starts. A shared file's slot is found by its plain name too ("stock" for "*stock": the key is only in memory). In
  xemu the copy of 233 MB took about 3 s; off a DVD it's a minute or two, once.
- Without a second cache drive, and for a pack's shared file stored unpacked on the disc, it's read where it is,
  opened buffered: the disc's sectors are 2048 bytes and the game reads in 512s, which an unbuffered read refused (the
  level never finished loading).

## Updates

An update can't change the disc. As a retail game starts its title update from its storage, the installer builds the
newer game into `T:\update` (`default.xbe`, `opence_release.txt` with "build N" and "data N"), and the disc's XBE,
at its start, starts that one when:

- its build is newer than the disc's own;
- its "data" (the kind of stock maps it reads, 1 now) is no more than the disc's own `opence_release.txt` says (none
  said: 1);
- it hasn't failed to reach the menus twice running: `T:\update\starting.txt` counts tries, and the update deletes it
  when the boot's work starts (`oxbox_disc_update_started`). Two tries running, and the disc's own game is played, and
  the installer offers Update again, which puts the update in afresh.

The update points D: back at the disc (when it's a Halo 1 Unlimited disc) and reads its own file through T:.

## The installer on a disc (installer 89)

Started from a game disc's `updater` folder, or from `T:\update\updater` with the disc in the drive (`game_disc`):

- The disc is the install (`R:`); what the installer writes for it goes in `T:\update` (`write_root`), and the maps added
  in the hard drive folder (`added_root`).
- The newest installer runs: the disc's copies itself and its package into `T:\update\updater` (and its
  `developer.ini`) when it's newer than the copy there, else starts that one; that folder is then the installer's own
  (its log, settings, the game's `auto_update.txt`).
- Play starts the disc's XBE (which starts the update when there's one).
- Send logs sends the game's logs from T:.
- Download New Maps counts what's on the disc and what's on the hard drive (`library_states_both`); downloads go on the
  hard drive. Manage Installed Maps lists the disc's maps (grey, "disc": not deleted). Classic Map Packs are imported
  into the hard drive folder.
- Not on a disc: Rebuild original Halo, and Make a disc image.

## What hasn't been tried

The xemu lab (`~/h1u-lab/r307`, `r308`) played maps from the disc (and, v1.308, from the copy, kept across a reboot) and from the hard drive folder, took a newer update from a
test server into `T:\update` and started it from the disc, fell back to the disc's game after two failed tries,
listed the disc's maps in Manage Installed Maps, and made an image identical to mkxiso.py's. Not yet on a console:
a burned DVD (the first copy's time), ISO loaders (whether they keep the image across the quick reboot the
update and the installer use), the library and map sharing on a disc, and the F:/G: choice.
