# The map library

Maps made for Halo 1 Unlimited, and whole map packs already made small, downloaded from the installer's **Download
New Maps** screen straight into the install's map list. The files live in a separate public repository's releases (github.com/h1u-librarian/map-library), never in
this one: the maps hold Halo's content.

## What a player sees

Main menu > Download New Maps (installer 72; before it, "Map Library") > **Download Individual Maps** or **Download
Full Map Packs** (each with its count; greyed while there are none): the library's maps (or packs), each with its group (Halo Map Porter's "Crossplay" or "Xbox"), size and
state: nothing (not on this Xbox), Installed, Update (a newer zip of the same map), Other version (the other group's
copy of it is installed), Replaces yours (that folder holds a map that didn't come from the library). A downloads it
into `<install>\maps\Library\<folder>\`: the library's maps together, one pack ("Library") in the game's list. A
whole pack from the library (`kind: pack`: its maps' folders and its `.shared` file, as Halo Map Porter or
`tagpool --pack` make it) goes in `maps\<its folder>\` as packs do, a pack of its own in the game's list. Maps downloaded by
installer 62, which put them in `maps\<folder>\`, move into Library at the next visit; a copy put in `maps\<folder>\`
by hand shows "Replaces yours" and is deleted once the library's is in. An installed one can be removed. The game
lists it with no other step, and map sharing finds `+Library/X` and a hand-copied `+X` as the same map
(hmp_maps_find), so a game on either needs no second copy.

The item is on the main menu once the installer has the library's key (`port/oxbox/installer/library_keys.txt`);
before that only with developer.ini's `library_url` (a test library).

## The files

**catalog.oxlb**: `"OXLB"`, u32 format (1), u32 the text's size, the text, then the signatures as a package's
(`"OXSG"`, u32 count, each an 8-byte key id and an Ed25519 signature of `"Halo 1 Unlimited map library, signed\n"` +
the 12 bytes before the text + the text). The text is ASCII `key: value` lines: the library's (`library`, `format`,
`serial`: one more each build, `date`), then each item's from its `item:` line:

    item: Coldsnap            its folder: maps\Library\Coldsnap\ (map sharing's "+Library/Coldsnap"); at most 22 characters
    kind: pack                (only for a whole pack: maps\<item>\, up to 30 characters; a map has no kind line)
    name: Coldsnap            info.txt's first line
    group: Crossplay          Halo Map Porter's output folder it came from
    about: By Tiamat, 2006.  Players: 4-16  ...   info.txt's lines up to its [sections], without Version:
    version: 5                info.txt's Version:
    file: Coldsnap-166c49b9.zip   beside the catalog (or a full address)
    size: 16169405            the zip's bytes
    unpacked: 17098444        its files' bytes
    files: 6
    sha256: 166c49b9...       the zip's

The same folder in two groups is two versions of one map: an Xbox has one or the other.

**Each map's zip** holds its folder's files (a folder in it at most), `.map` files stored (Xbox maps are zlib inside
already), the rest deflated, every time byte for byte the same for the same files: an unchanged map keeps its file
name and isn't uploaded again.

## Catalog format 2 (installer 78 and the game, v1.224)

`catalog2.oxlb`, beside `catalog.oxlb` in the same release (`releases/latest/download/catalog2.oxlb`): the same
container (`"OXLB"`, u32 **2**, u32 the text's size, the text, the `OXSG` signatures over the same prefix), the same
`key: value` lines. Installer 78 and the game read it; older installers read `catalog.oxlb`, which a format 2 build
still writes, format 1, with the standalone maps only (a pack's maps need its shared file: they're format 2's).

The library's lines add:

    pictures: pictures-1a2b3c4d.bin 819216 1a2b3c4d...   every item's picture: the file, its bytes, its SHA-256

The pictures file: `"OXLP"`, u32 1, u32 count, then count pictures of 16384 bytes each: a map's `preview.bin` as Halo
Map Porter makes it (256 x 128 DXT1, Halo's own level-select picture); an item's `picture:` is its index. The catalog's
signature covers it through its SHA-256.

The installer keeps it as `<install>\updater\library_pictures.bin`. The game (v1.260) uses the same copy: in ONLINE
PLAY, a listed game's map the console hasn't shows the library's picture of it in the games list's panel, found by the
map's library folder (`+Library/<item>`, `+<pack>/<item>`, else the folder's name alone) or, for a PC game, by the
map's `link:` lines. When the copy isn't the catalog's file (size and SHA-256), the game gets it after the masters'
lists, on their thread, so a player who never opened the installer's library sees the pictures too.

**A map** (no `kind:`). Besides format 1's fields (`name`, `group`, `about`, `version`, `file`, `size`, `unpacked`,
`files`, `sha256`; `group` only tells two versions of a standalone map apart):

    pack: Boxfight            a pack's map (the pack's item below): it goes in maps\<pack>\<item>\ beside the pack's
                              shared files; without it, a standalone map in maps\Library\<item>\ as format 1's
    play: multiplayer         or campaign (the .map's header: its scenario type)
    players: 4-16             info.txt's Players:
    gametypes: CTF, Slayer    info.txt's Gametypes:
    genres: Custom vehicles   info.txt's Genres:
    added: 2026-11-29         when it first went in the library (kept from the published catalog)
    pick: 1                   one of H1U's Picks (library.json's "pick")
    popular: 412.5            player-hours on CE/OpenCE servers (Halo Map Tracker, the newest halo-popular-*.csv),
                              matched by the .map's base name; none: not seen
    picture: 7                its picture in the pictures file
    identity: 61710336 3a2b1c0d 99887766   its .map: size, CRC-32 of its first 64 KiB and of its last 64 KiB: a copy
                              that came another way (map sharing, by hand) is known by it
    share: 14064640 f954bffa   its map sharing identity (the game's hmp_share.c): a converted map's standalone build's
                              size and checksum (its shared reference, 0x730/0x734), else the .map's size and its
                              header's checksum (0x64). A console joining a lobby on a map it hasn't asks the library
                              for this first (v1.257), the host's copy only when the library hasn't it
    link: ce custom_maps\Ambry_CE 95333756 bf3530...   its .h1ulink's ce / mcc lines (as in the file, after "link:"),
                              one each: the PC game's map it plays as; the game finds a PC server's map by it

The item key is (`pack` or the Library, `item`, `group`): the same folder name can be in two packs.

**A pack** (`kind: pack`): its maps are the items whose `pack:` names it, each downloadable alone. Its own download is
its shared part:

    shared: Boxfight-shared-1a2b3c4d.zip 3844096 3844210 1a2b3c4d...   the zip of the pack folder's own files (its
                              .shared file, series.bin, ...): file, size, unpacked, SHA-256
    sharedfile: Boxfight-738aa19c.shared   its .shared file's name (one line each): the shared part is on the Xbox
                              when that file is in maps\<pack>\, however it came (map sharing brings it too)
    play:, players:, ..., pick:, added:, popular:, picture:   as a map's (play: campaign when every map is a campaign
                              level; picture: its first map's; popular: its maps' together)

A pack map is installed with its pack's shared part: the first of the pack's maps to come in brings it (into
`maps\<pack>\` as `<pack>.hmp_sh\` then swapped, as a map's folder), and a newer shared part replaces it. The whole
pack is its shared part and all its maps; "the rest of the pack" is the maps not there yet. A pack's shared part
changes name with its contents (its checksum), so an updated pack updates all its maps.

## On the Xbox (port/oxbox/installer/library.c)

The catalog is downloaded and its signature checked against `library_keys.txt` (a test library's catalog may be
unsigned with developer.ini's `allow_unsigned = 1`). A map: its zip downloaded beside its folder
(`<folder>.hmp_dl.zip`), its size and SHA-256 checked against the catalog, unpacked into `<folder>.hmp_dl\` (names
checked: nothing outside the folder; each file's CRC-32 checked; no more than the catalog's `unpacked`), the mark
`library.oxl` written in it (the item's file, group and SHA-256: how the screen knows what's installed), then swapped
in: the folder there now renamed `<folder>.hmp_old`, the new one renamed `<folder>`, the old one deleted. The game
skips folders with `.hmp_` in their names, so a power cut never shows half a map; the next visit puts an `.hmp_old`
back if the swap was cut between its renames, and deletes the rest. Needs the zip's and the files' room on the
install's drive.

## Managing it: library_manager.pyw (on the owner's PC)

`port/oxbox/tools/library_manager.pyw`, double-clicked (Python from python.org; library.py and oxsign.py beside it): a
window with the library's items (maps, packs and their maps as `<pack>/<map>`), their state (New, Changed, Published,
To remove), Pick and Play, and buttons:

- **Add maps...**: a map's folder, or a folder of them (HMP's `Copy to Xbox maps\Crossplay`), and their group.
- **Add a pack...**: a whole map pack's folder, made small (its maps' folders and its `.shared` file); its name and
  each map's with it at most 30 characters ("<pack>/<map>"). It makes the pack's item (`kind: pack`, its download the
  shared part: the folder's own files) and an item for each of its maps, each zipped alone. Adding it again makes it
  what its folder has now (a map gone from the folder goes from the library).
- **Pick / Unpick**: the chosen rows H1U's Picks or not (`"pick": true` in library.json).
- **Remove** / **Restore**: off the library at the next publish (or not). A pack takes its maps with it; one of its maps
  can go alone (a map that failed its sweep); a map restored brings its pack back.
- **Check for changes**: every item made again from its source folder; one HMP made again shows Changed. It also says
  when a pack's folder has a map the library hasn't (Add a pack again to take it).
- **Refresh from GitHub**: what's published now (the latest release's catalogs and pictures file).
- **Publish**: both catalogs made (format 2 with everything, format 1 with the standalone maps; each map's `popular:`
  from the newest `halo-popular-*.csv` in the popularity folder, else as published; `added:` kept from the published
  catalog) and signed with the library key (its passphrase asked; Windows can remember it for your login), the new
  zips and the pictures file uploaded to the release (made the first time; the repository needs a commit first, a
  README), the catalogs swapped in (catalog2.oxlb first), then zips and pictures files nothing lists deleted. It reads
  both catalogs back from the release's download address to check. A pack's map whose pack isn't published, or a pack
  with none of its maps, is left out (the confirmation says which).

Settings (this PC's, `%LOCALAPPDATA%\Halo1Unlimited\library_manager.json`): the library's folder, the key file, the
repository and release tag, the popularity CSVs' folder (empty: `..\Logs\HMT_Maps` beside the library's folder, Halo
Map Tracker's: H:\HaloMapPorter\Logs\HMT_Maps), and a GitHub token: a fine-grained personal access token of the
library's account, for the library repository only, "Contents: Read and write", kept encrypted to your Windows login
(DPAPI). The library's folder holds `library.json` (each item's catalog fields, its pick and its source, relative to
the folder, so the same folder works from another PC's drive letter), `published2.oxlb` (and `published.oxlb`,
`published_pictures.bin`), `zips\` and `pictures\` (each preview.bin by its SHA-256). Lab test: `H1U_LIBRARY_TEST_API`
points it at a stand-in for GitHub (~/h1u-lab/library/fake_github.py).

## By hand (library.py)

    python3 port/oxbox/tools/library.py build OUT "...\output\Copy to Xbox maps\Crossplay" "...\Copy to Xbox maps\Xbox" --previous CURRENT\catalog2.oxlb --picks picks.txt --popular "...\Logs\HMT_Maps"
    python3 port/oxbox/tools/library.py build OUT "...\Copy to Xbox maps\Boxfight" --pack --group Packs --previous OUT\catalog2.oxlb --picks picks.txt --popular "...\Logs\HMT_Maps"
    python3 port/oxbox/tools/oxsign.py sign library.oxkey OUT\catalog.oxlb OUT\catalog2.oxlb
    python3 port/oxbox/tools/oxsign.py verify OUT\catalog.oxlb OUT\catalog2.oxlb --keys port/oxbox/installer/library_keys.txt
    python3 port/oxbox/tools/library.py show OUT\catalog2.oxlb

`build` writes the zips, the pictures file and both catalogs, and prints the files that are new (upload those and the
signed catalogs to the library repository's release) and the files in OUT nothing lists any more. `--previous` (the
published catalog2.oxlb with its pictures file beside it; a format 1 catalog.oxlb has no packs, pictures or dates)
keeps the items of the catalog now published that this build doesn't make again, with their pictures, picks, `added:`
and popularity, and numbers the new one after it. `--pack`: each folder given is a whole pack's: its item and its
maps' (a pack made again is what its folder has now). `--picks FILE`: H1U's Picks, a line each, `<item>` (a map or a
pack) or `<pack>/<item>`; without it each item keeps its published pick. `--popular`: a `halo-popular-*.csv`, or the
folder of them (the newest); without it each item keeps its published `popular:`.

The key: `python3 oxsign.py keygen library` once (library.oxkey stays on the owner's PC, with a backup offline); its
public line (library.pub) goes in `library_keys.txt`. It's not the package key: a leaked library key can't sign an
update.

A release holds up to 1000 files; past that, a second release, its zips named with their address in `file:`.

## Testing (the lab)

A folder with the zips and a catalog served by `python3 -m http.server 8765`, and the installer's developer.ini:

    developer = 1
    library_url = http://10.0.2.2:8765/catalog.oxlb
    allow_unsigned = 1

(xemu's NAT reaches the PC at 10.0.2.2; without `allow_unsigned`, build the installer with
`LIBRARY_KEYS=<a test key's list>` and sign the catalog with that key.)
