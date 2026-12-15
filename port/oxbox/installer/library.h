/* library.h: the map library (library.c, docs/map_library.md): maps to download, listed in a signed catalog
(port/oxbox/tools/library.py makes it, oxsign.py signs it), each map a zip of its folder, put in the install's
maps\Library\<folder>\ (Halo Map Porter's map folders, together in a pack of their own). */
#ifndef OXBOX_LIBRARY_H
#define OXBOX_LIBRARY_H

#include "download.h"

/* the library's catalog; its maps' zips are beside it, unless the catalog names another address */
#define LIBRARY_DEFAULT_URL "https://github.com/h1u-librarian/map-library/releases/latest/download/catalog.oxlb"

/* the library's maps go together in the install's maps\Library\ (a pack of their own in the game's list); a whole
pack from it ("kind: pack") goes in maps\<its folder>\. (A map's folder name: at most 22 characters, the game's 30
for a pack's and its map's together) */
#define LIBRARY_PACK "Library"
#define LIBRARY_MAP_NAME 22

/* a map's folder on the Xbox holds this, from the library: what was installed ("sha256: <its zip's>", "group: ...") */
#define LIBRARY_MARK "library.oxl"

enum
{
	LIBRARY_NEW,       /* not on this Xbox */
	LIBRARY_INSTALLED, /* this one, from the library */
	LIBRARY_UPDATE,    /* an older one of it, from the library */
	LIBRARY_OTHER,     /* a copy of it put in maps\<item>\ by hand (or a pack's folder not from the library) */
	LIBRARY_SWAP,      /* its folder holds the library's other version of it (another group's) */
	LIBRARY_PARTIAL    /* (format 2) a pack some of whose maps are on this Xbox, not all */
};

/* (format 2) what an item plays as: its "play:" line */
enum
{
	LIBRARY_PLAY_UNKNOWN,
	LIBRARY_PLAY_MULTIPLAYER,
	LIBRARY_PLAY_CAMPAIGN
};

/* (format 2) the library's catalog for installer 78 and the game: catalog2.oxlb beside catalog.oxlb */
#define LIBRARY_CATALOG2 "catalog2.oxlb"

/* (format 2) a pack's own mark in maps\<pack>\: its shared part from the library ("sha256: <its zip's>") */
#define LIBRARY_PACK_MARK "library_pack.oxl"

/* (format 2) the pictures file: "OXLP", u32 1, u32 count, then each item's picture (a map's preview.bin, 256x128 DXT1) */
#define LIBRARY_PICTURE_SIZE 16384

struct library_item
{
	char item[32];           /* its folder (maps\<item>\) */
	char name[49], group[25], version[13];
	char about[304];
	char file[200];          /* its zip: a name beside the catalog, or an address */
	unsigned long size, unpacked, files;
	int pack;                /* ("kind: pack": a whole pack, in maps\<item>\; else a map, in maps\Library\<item>\) */
	unsigned char sha256[32];
	int state;               /* (library_states) */
	/* (format 2; a pack's file, size, unpacked and sha256 are its shared part's: its "shared:" line) */
	char pack_of[32];        /* "pack:": the pack this map is one of: it goes in maps\<pack_of>\<item>\ */
	int play;                /* LIBRARY_PLAY_* */
	char players[16], gametypes[64], genres[64], added[12];
	int pick;                /* one of H1U's Picks */
	unsigned long popular;   /* player-hours online, in tenths (0: not seen) */
	long picture;            /* its picture in the pictures file, -1 none */
	int has_identity;
	unsigned long identity[3];   /* its .map's size, CRC-32 of its first 64 KiB and of its last 64 KiB */
	char shared_file[2][48];     /* a pack's .shared files' names */
	int shared_files;
	int pack_index;          /* (a pack's map: its pack's item, -1 none) */
	int members, members_in; /* (a pack: its maps, and how many of them are on this Xbox: library_states) */
	int shared_in;           /* (a pack: its shared part on this Xbox: library_states) */
	int marked;              /* (the player's mark: main.c) */
};

struct library
{
	unsigned long serial;
	int count;
	struct library_item *items;
	char base[512];          /* the catalog's address up to its last '/' */
	char signer[32];         /* the key that signed it ("" : not signed, used because allow_unsigned) */
	int format;              /* 1 or 2 */
	char pictures_file[200]; /* (format 2) the pictures file, its size and SHA-256 ("" none) */
	unsigned long pictures_size;
	unsigned char pictures_sha256[32];
};

/* whether the installer has the library's key (library_keys.txt): the Map Library is on the main menu then (else only
with developer.ini's library_url, a test library) */
int library_ready(void);

/* the catalog at url, checked: signed by a key in library_keys.txt (allow_unsigned: a test location's, used
unsigned too); 0 when it's in library, else why not in error (256 bytes): 1 it couldn't be downloaded, 2 what came
isn't a list this can use (not signed by the library's key, damaged, a newer kind) */
int library_fetch(char const *url, int allow_unsigned, struct library *library, char *error);
void library_free(struct library *library);

/* where an item goes: maps\Library\<item> (a map), maps\<pack_of>\<item> (a pack's map, format 2), maps\<item> (a
pack: format 1's whole pack, format 2's shared part) */
void library_folder(struct library_item const *item, char const *maps, char *folder, int size);

/* the library's maps put where they go now: ones downloaded before (installer 62, in maps\<item>\ with the mark) moved
into maps\Library\, and what an interrupted download left tidied (library_tidy) */
void library_settle(struct library const *library, char const *maps);

/* each item's state, from the folders in maps (the install's "F:\Games\H1U\maps") */
void library_states(struct library *library, char const *maps);
/* (installer 89) a game disc's: its own maps (also, read only) and the hard drive's folder for the ones added (maps) */
void library_states_both(struct library *library, char const *maps, char const *also);

/* downloads an item and puts it in its folder (library_folder: in place of what's there; a copy of a map put in
maps\<item>\ by hand is deleted once it's in), checked as it comes; 0 when it's in,
else why not in error (256 bytes). A power cut leaves only .hmp_ names, which the game skips (library_tidy) */
int library_get(struct library const *library, struct library_item const *item, char const *maps,
	struct download_report const *report, char *error);

/* (format 2) the pictures file at cache (the install's updater\library_pictures.bin): downloaded when it isn't the
catalog's; 0 when it's there */
int library_pictures(struct library const *library, char const *cache, struct download_report const *report,
	char *error);

/* (format 2) an item's picture (LIBRARY_PICTURE_SIZE bytes) from the pictures file at cache; 0 when read */
int library_picture(char const *cache, struct library_item const *item, unsigned char *out);

/* a .map's identity (size, CRC-32 of its first and last 64 KiB) for the first .map in folder; 0 when there's none */
int library_map_identity(char const *folder, unsigned long *identity);

/* an item's folder deleted (the map off this Xbox) */
int library_remove(struct library_item const *item, char const *maps, char *error);

/* what an interrupted download left in a folder (<folder>.hmp_dl, .hmp_dl.zip, .hmp_old) */
void library_tidy(char const *maps);

#endif
