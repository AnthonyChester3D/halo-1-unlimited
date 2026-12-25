/*
HMP_MAPS.C

Halo Universal's map folders on the Xbox (hmp.h; Halo Universal's maplist.c, written against OpenCE's code instead of
the retail XBE's addresses).

	maps\
		bloodgulch.map ...       the stock maps, as before
		order.txt                optional: the menu's order
		Precipice\               a map: a folder with a .map (any name), an info .txt, a preview.bin
		CEX\                     a pack: a folder without a .map; each folder in it with a .map is a map
			series.bin           optional: the pack's logo, stamped on its maps' pictures
			order.txt            optional: the pack's own order
			Abyss\ ...

A map's folder can hold a map.link in place of its .map: one line, the path of a .map somewhere else on the hard drive
("F:\Games\Halo NHE\maps\atlas.map"), played where it is. The installer makes these for a map pack it imports (another
Halo's maps: port/oxbox/installer/packs.c), as a pack in the install's d:\maps (installers before 41: T:\maps); deleting
such a map deletes its folder, never the .map.

T:\maps (E:\TDATA\4c4a4855\maps: the game's own storage on the hard drive) is read the same way after d:\maps; a map in
both is listed once (the higher "Version:" in its info .txt, else the newer .map; map sharing can switch to the copy
that matches the host for a game, and switches back when the game is left: hmp_maps_unpin_all).

info.txt: line 1 the name, the rest the description (UTF-8, UTF-16 with a BOM, or ANSI; "|n" breaks a line).
"Version: N" (Halo Map Porter raises it each time a map is re-released; none: 0) says which copy of a map is newer:
map sharing never puts an older one in place of a newer one. "Genres:", "Gametypes:" and "Players:" lines are the browser's (hmp_browse.c) and aren't shown. Halo's text boxes
never wrap, so names and descriptions are broken into lines here, with the menu fonts' letter widths.

preview.bin: 256x128 DXT1 (16,384 bytes, no header), the layout of Halo's own map pictures (the top-left 140x114
shows). It's read straight into the texture cache's memory when the picture is first drawn (hmp_texture_read), through
a bitmap set up as Halo's own map pictures are; a few of those bitmaps are kept, for the pictures on screen.

series.bin: "HUSB", width, height, x, y (16 bits each, up to 64x64 inside the 256x128 picture), 4 bytes reserved,
then the pixels (blue, green, red, alpha), top row first. Blended over the picture's DXT1 blocks as it loads.

Memory: the maps found (a small record each, and their names in one block) stay, as a game's map is found by its key;
the list's table and the text caches are the menus' and are freed when a game map loads.
*/

#ifdef HALO_XBOX_TARGET

/* ---------- headers */

#include "cseries.h"
#include "errors.h"
#include "tag_files/tag_groups.h"
#include "tag_files/tag_files.h"
#include "bitmaps/bitmap_group.h"
#include "cache/texture_cache.h"
#include "text/text_group.h"
#include "hmp.h"
#if defined(OXBOX_OFFLINE_SYSTEM_LINK)
#include "oxbox_net_status.h"
#endif

#include <stdlib.h>
#include <string.h>
#include <xtl.h>

/* ---------- constants */

#define MAXIMUM_FOLDER_MAPS 2048
#define MAXIMUM_LIST_POSITIONS 4096          /* (a map can be in several of the browser's groups) */
#define MAXIMUM_FOLDER_NAME 30               /* a folder's name (a pack's and its map's together) */
#define INFO_CACHE_COUNT 8
#define NAME_TEXT_WIDTH 141                  /* large_ui: the boxes are 145 wide, text starts 4 in */
#define DESCRIPTION_TEXT_WIDTH 142           /* small_ui: 3 in */
#define PREVIEW_SIZE 16384
#define SERIES_MAXIMUM_SIZE (16 + 64 * 64 * 4)
#define FAKE_TAG 0x484d0000                  /* a fake bitmap's tag index: 'HM' << 16 | its number */
#define FAKE_ICON_BASE 0xff00                /* (hmp_browse.c's pictures: FAKE_TAG | FAKE_ICON_BASE + n) */
#define FAKE_LIBRARY_BASE 0xe000             /* (v1.260: the map library's pictures: FAKE_TAG | FAKE_LIBRARY_BASE + n) */
#define LIBRARY_PICTURES_PATH "d:\\updater\\library_pictures.bin"   /* (the installer's copy of the library's pictures file) */
#define FAKE_HOST_BASE (FAKE_LIBRARY_BASE + HMP_LIBRARY_PICTURES)   /* (...then the hosts' pictures, by missing name slot) */
/* (oxbox_menus.c's: 16 KB a missing name's slot; v1.307: a disc's game keeps it in T:) */
#if defined(HALO_XBOX_TARGET)
extern int oxbox_disc;
extern char oxbox_disc_home[];
#define HOST_PICTURES_PATH (oxbox_disc ? "T:\\hmp_pictures.bin" : "d:\\hmp_pictures.bin")
#else
#define oxbox_disc 0
static char oxbox_disc_home[1];
#define HOST_PICTURES_PATH "d:\\hmp_pictures.bin"
#endif
#define PREVIEW_SLOTS 16                     /* preview bitmaps kept (the 3 cards, the lobby, the game browser) */
#define NOT_IN_PACK_ORDER 0x7fff
#define LEVEL_PICTURES_TAG_NAME "ui\\shell\\bitmaps\\mp_map_grafix"
#define CAMPAIGN_PICTURES_TAG_NAME "ui\\shell\\bitmaps\\sp_levels"
#define CAMPAIGN_UNKNOWN_PICTURE 10          /* (sp_levels' frame for a level not reached) */
#define INVALID_FILE ((HANDLE)-1)
#define MAXIMUM_LINK_PATH 200                /* a map.link's path */

/* ---------- structures */

/* a folder map: its key ("+folder", "+pack/folder"), .map and .txt file names are offsets into the name block */
struct hmp_map
{
	long key, map_file, info_file;
	unsigned long map_time_low, map_time_high;   /* the .map's last write */
	short order;                                 /* order.txt: 0 not listed, 1 listed, 2 hidden */
	short pack_order;                            /* place in its pack's order.txt (NOT_IN_PACK_ORDER) */
	char root;                                   /* 0 d:\maps, 1 maps\~visit, 2 a disc's hard drive folder (maps_roots) */
	char both;                                   /* a copy in the other too */
	char picture;                                /* a preview.bin */
	char series;                                 /* its pack has a series.bin */
	char hidden;                                 /* "-name" in its pack's order.txt */
	char mark;
	char pinned;                                 /* map sharing chose this copy for the session */
	char problem;                                /* the map checks': 0 not checked, 1 fine, else a reason's + 2 */
	char linked;                                 /* map_file is a map.link's path (a pack's .map, played in place) */
	char solo;                                   /* a campaign map (its header's scenario type): CUSTOM SINGLEPLAYER's */
	char shots;                                  /* (v1.233) a showcase.txt in its folder (the showcase: hmp_maps_shots) */
};

struct hmp_info
{
	long map_index;
	wchar_t name[64];
	wchar_t wrapped_name[96];
	wchar_t description[384];
};

#define HMP_CAMPAIGNS 48                     /* the campaign picker's campaigns, at most (Halo's not counted) */

/* what only the menus need (hmp_menu_memory_release frees it) */
struct hmp_menu_memory
{
	struct hmp_info info[INFO_CACHE_COUNT];
	long info_next;
	wchar_t composed[3][640];
	long composed_next;
	wchar_t raw_description[320];
	unsigned char raw[1024];
	/* the campaign picker's: each campaign's first level (a folder map), its level count and name; the cards' text */
	long campaign_count;
	long campaign_first[HMP_CAMPAIGNS];
	short campaign_levels[HMP_CAMPAIGNS];
	wchar_t campaign_name[HMP_CAMPAIGNS][40];
	wchar_t card_name[3][64], card_text[3][400];
};

struct preview_slot
{
	struct bitmap_data bitmap;
	long map_index;
	unsigned long last_used;
};

/* ---------- prototypes */

void *__stdcall LocalAlloc(unsigned int flags, unsigned int bytes);
void *__stdcall LocalFree(void *memory);
/* (v1.249) the big tables' memory straight from the kernel, all of it given back (oxbox_sdk.c): see names_add */
void *oxbox_pages_reserve(unsigned long most);
int oxbox_pages_commit(void *base, unsigned long bytes);
void *oxbox_pages_take(unsigned long bytes);
void oxbox_pages_free(void *base);
#define NAMES_MOST (512 * 1024)                 /* the name block's address space (2048 maps' keys, files and links) */
/* (stdcall, as XAPI's own: undeclared, it was called as cdecl and the caller took its argument off the stack a second
time. hmp_maps_note_gametypes then returned to its own first argument: v1.211's dense sweep crashed on Gemini, a map
without CTF's flags played as Slayer, writing "Gametypes:" into its info .txt) */
int __stdcall FlushFileBuffers(HANDLE file);

/* ---------- globals */

static struct
{
	boolean scanned;
	struct hmp_map *maps;
	long map_count;
	char *names;
	long names_size, names_capacity;
	char const *stock_levels[HMP_STOCK_LEVELS];
	char **table;
	long table_count, table_capacity, listed;
	unsigned char stock_order[HMP_STOCK_LEVELS];
	struct hmp_menu_memory *menu;
	long visible_entry[3], visible_position[3];
	unsigned char *series;                      /* a series.bin being stamped (the menus') */
	struct preview_slot previews[PREVIEW_SLOTS];
	unsigned long preview_clock;
	long scan_t, scan_both;
	char const *pack_key;
	long pack_position;
	struct _WIN32_FIND_DATAA find[3];
	char path[300], picture_path[300], info_path[300];
	wchar_t key_name[32];
} hmp_maps_globals;

/* (v1.253) the second root is a visit: a host's other build for one game, deleted when the game is left and at boot
(hmp_share.c hmp_share_visits_clear); it was T:\maps, kept for good. (v1.307) The game on a disc: D: can't be written,
so the visits and the maps the player adds (the library's, map sharing's) go in the hard drive's folder for it
(oxbox_entry.c's oxbox_disc_home): a third root, its maps\, and the visits under it. A map in two roots is one entry,
the newer copy's (newer: a disc's files all have its one date) */
#define MAPS_ROOTS 3
static char maps_root_paths[MAPS_ROOTS][80];

static char const *root_path(short root)
{
	if (!maps_root_paths[0][0])
	{
		strcpy(maps_root_paths[0], "d:\\maps\\");
		if (oxbox_disc && oxbox_disc_home[0])
		{
			strcpy(maps_root_paths[1], oxbox_disc_home);
			strcat(maps_root_paths[1], "maps\\~visit\\");
			strcpy(maps_root_paths[2], oxbox_disc_home);
			strcat(maps_root_paths[2], "maps\\");
		}
		else
			strcpy(maps_root_paths[1], "d:\\maps\\~visit\\");
	}
	return maps_root_paths[root > 0 && root < MAPS_ROOTS ? root : 0];
}

/* the maps folders scanned: the game's and the visits', and a disc's hard drive folder */
static short roots_used(void) { root_path(0); return (short)(maps_root_paths[2][0] ? 3 : 2); }
char const *hmp_maps_root_path(short root) { return root_path(root); }
short hmp_maps_roots(void) { return roots_used(); }
/* where the maps it gets go (map sharing's, the library's): the game's maps folder, or a disc's hard drive folder */
short hmp_maps_own_root(void) { return (short)(roots_used() == 3 ? 2 : 0); }

/* the stock levels' names, in the list's stock order (the Xbox's 13; event_handler_functions' multiplayer_levels) */
static char const *const default_stock_levels[HMP_STOCK_LEVELS] =
{
	"levels\\test\\beavercreek\\beavercreek", "levels\\test\\sidewinder\\sidewinder", "levels\\test\\damnation\\damnation",
	"levels\\test\\ratrace\\ratrace", "levels\\test\\prisoner\\prisoner", "levels\\test\\hangemhigh\\hangemhigh",
	"levels\\test\\chillout\\chillout", "levels\\test\\carousel\\carousel", "levels\\test\\boardingaction\\boardingaction",
	"levels\\test\\bloodgulch\\bloodgulch", "levels\\test\\wizard\\wizard", "levels\\test\\putput\\putput",
	"levels\\test\\longest\\longest"
};

/* letter widths of ui\large_ui and ui\small_ui (codes 32-255, then the Windows-1252 extras; -1 = none) */
static signed char const large_widths[224] = {6,5,9,13,11,19,12,4,6,6,9,11,4,7,4,9,12,7,13,12,13,12,12,12,13,12,4,4,8,11,8,11,15,14,12,12,12,11,11,13,13,5,12,13,11,15,13,13,12,13,13,12,12,13,13,16,12,15,12,6,9,7,10,10,8,10,10,10,10,10,8,10,10,6,6,10,5,16,11,10,10,10,7,10,8,10,12,15,11,12,9,8,4,8,10,9,-1,9,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,9,-1,9,9,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,9,-1,-1,3,5,9,12,15,13,15,12,9,15,8,12,11,15,15,8,8,15,15,15,8,15,13,4,8,15,8,11,15,15,15,11,13,13,13,13,13,13,19,12,11,11,11,11,6,5,7,7,13,13,13,13,13,13,13,15,13,13,13,13,13,14,12,10,10,10,10,10,10,10,15,9,9,9,9,9,6,4,6,6,10,10,10,10,10,10,10,15,10,10,10,10,10,11,10,11};
static signed char const small_widths[224] = {4,3,7,10,8,13,9,6,5,5,7,8,3,5,3,6,9,6,9,9,10,9,9,8,9,9,3,3,6,7,6,8,11,10,10,9,10,8,7,10,10,4,9,9,8,11,10,10,9,10,10,9,9,11,9,12,9,10,9,5,6,4,8,7,5,8,8,7,9,7,5,9,9,4,5,7,4,12,8,8,8,9,6,8,6,9,7,11,7,8,7,6,4,5,8,6,-1,6,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,6,-1,6,6,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,6,-1,-1,4,3,7,8,6,9,6,9,9,4,6,8,6,5,6,5,5,6,6,6,4,6,9,6,5,6,6,8,6,6,6,8,6,7,7,6,6,6,6,6,6,5,5,6,7,5,7,7,6,5,6,6,6,6,6,6,6,5,5,5,5,6,6,6,6,14,6,6,6,6,6,6,6,10,6,7,7,5,7,7,6,11,6,6,6,6,6,6,6,7,5,7,5,6,6,6};
struct extra_width { unsigned short code; signed char width; };
static struct extra_width const large_extra_widths[] = {{338,20},{339,16},{352,13},{353,10},{376,14},{381,13},{382,11},{402,8},{710,10},{732,10},{8211,9},{8212,12},{8216,5},{8217,5},{8218,5},{8220,10},{8221,10},{8222,10},{8224,11},{8225,11},{8226,9},{8230,16},{8240,27},{8249,7},{8250,7},{8364,10},{8482,16}};
static struct extra_width const small_extra_widths[] = {{338,6},{339,6},{352,6},{353,6},{376,6},{381,9},{382,7},{402,6},{710,6},{732,6},{8211,6},{8212,6},{8216,6},{8217,6},{8218,6},{8220,6},{8221,6},{8222,6},{8224,6},{8225,6},{8226,6},{8230,6},{8240,6},{8249,6},{8250,6},{8364,6},{8482,6}};

/* ---------- private code: strings */

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int ieq(char const *a, char const *b)
{
	while (*a && lower(*a) == lower(*b)) { a++; b++; }
	return lower(*a) - lower(*b);
}
static char *scpy(char *d, char const *s) { while ((*d = *s) != 0) { d++; s++; } return d; }
static boolean ends_with(char const *s, char const *ext)
{
	long a = (long)strlen(s), b = (long)strlen(ext);
	return a > b && !ieq(s + a - b, ext);
}
static boolean has_text(char const *s, char const *t)
{
	long n = (long)strlen(t), k;
	for (; *s; s++) { for (k = 0; k < n && lower(s[k]) == lower(t[k]); k++) ; if (k == n) return TRUE; }
	return FALSE;
}

static char const *map_string(long offset) { return hmp_maps_globals.names + offset; }
#define MAP_KEY(i) map_string(hmp_maps_globals.maps[i].key)

/* a string into the name block (grown as needed): its offset, NONE when out of memory. (v1.249) The block grows in place,
a page at a time, in address space reserved at the first name (oxbox_pages_reserve): it grew by doubling in the heap, and
the heap kept the old copies' room (~60 KB of 890 maps' 288 KB) */
static long names_add(char const *s)
{
	long length = (long)strlen(s) + 1, offset;
	if (hmp_maps_globals.names_size + length > hmp_maps_globals.names_capacity)
	{
		long capacity = (hmp_maps_globals.names_size + length + 4095) & ~4095L;
		if (!hmp_maps_globals.names && !(hmp_maps_globals.names = (char *)oxbox_pages_reserve(NAMES_MOST))) return NONE;
		if (capacity > NAMES_MOST || !oxbox_pages_commit(hmp_maps_globals.names, (unsigned long)capacity)) return NONE;
		hmp_maps_globals.names_capacity = capacity;
	}
	offset = hmp_maps_globals.names_size;
	memcpy(hmp_maps_globals.names + offset, s, length);
	hmp_maps_globals.names_size += length;
	return offset;
}

/* "<root><folder>\<file>" for a key ("+folder"; "+pack/folder" -> "<root>pack\folder\<file>") */
static char *key_path(char *buffer, short root, char const *key, char const *file)
{
	char *p = scpy(buffer, root_path(root));
	char const *k;
	for (k = key + 1; *k; k++) *p++ = *k == '/' ? '\\' : *k;
	*p++ = '\\';
	return scpy(p, file);
}
static char *folder_path(char *buffer, long i, char const *file)
{
	return key_path(buffer, hmp_maps_globals.maps[i].root, MAP_KEY(i), file);
}
/* a map's .map: in its folder, or where its map.link points */
static char *map_path(char *buffer, struct hmp_map const *map)
{
	if (map->linked) { scpy(buffer, map_string(map->map_file)); return buffer; }
	return key_path(buffer, map->root, map_string(map->key), map_string(map->map_file));
}
/* "<root><pack>\<file>" for a pack's map */
static char *pack_path(char *buffer, long i, char const *file)
{
	char *p = scpy(buffer, root_path(hmp_maps_globals.maps[i].root));
	char const *k;
	for (k = MAP_KEY(i) + 1; *k && *k != '/'; k++) *p++ = *k;
	*p++ = '\\';
	scpy(p, file);
	return buffer;
}
static boolean in_pack(long i) { return strchr(MAP_KEY(i), '/') != NULL; }
/* the top-level folders' names compared (a pack's name, up to its '/') */
static int top_compare(char const *a, char const *b)
{
	for (;; a++, b++)
	{
		int x = *a == '/' ? 0 : lower(*a), y = *b == '/' ? 0 : lower(*b);
		if (x != y || !x) return x - y;
	}
}

static HANDLE open_read(char const *path)
{
	return CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
}

/* ---------- private code: order.txt */

char const *hmp_maps_stock_name(long k)
{
	/* (Halo's multiplayer levels, in its order, until the map list has been built: a client that joined from the
	system link browser never builds it, and its postgame asked for these: it crashed, the host's END GAME left
	the clients frozen) */
	char const *s, *b;
	if (k < 0 || k >= HMP_STOCK_LEVELS) return "";
	s = hmp_maps_globals.stock_levels[k] ? hmp_maps_globals.stock_levels[k] : default_stock_levels[k];
	b = s;
	for (; *s; s++) if (*s == '\\') b = s + 1;
	return b;
}

/* a line trimmed; NULL = nothing on it (blank or a note). *hide: it started with '-' */
static char *clean_line(char *s, boolean *hide)
{
	char *t;
	*hide = FALSE;
	while (*s == ' ' || *s == '\t') s++;
	for (t = s + strlen(s); t > s && (t[-1] == ' ' || t[-1] == '\t'); t--) ;
	*t = 0;
	if (!*s || *s == '#' || *s == ';') return NULL;
	if (*s == '-') { *hide = TRUE; s++; while (*s == ' ' || *s == '\t') s++; }
	if (*s == '+') s++;
	for (t = s; *t; t++) if (*t == '\\') *t = '/';
	return *s ? s : NULL;
}

static void order_line(char *s)
{
	boolean hide;
	long i, entry = NONE;
	if (!(s = clean_line(s, &hide))) return;
	for (i = 0; i < hmp_maps_globals.map_count; i++) if (!ieq(MAP_KEY(i) + 1, s)) { entry = HMP_STOCK_LEVELS + i; break; }
	if (entry == NONE) for (i = 0; i < HMP_STOCK_LEVELS; i++) if (!ieq(hmp_maps_stock_name(i), s)) { entry = i; break; }
	if (entry == NONE)
	{
		/* a pack's name: all its maps, in the pack's order (one its pack hides can still be listed by itself) */
		if (!strchr(s, '/'))
		{
			for (i = 0; i < hmp_maps_globals.map_count; i++)
			{
				struct hmp_map *map = &hmp_maps_globals.maps[i];
				if (map->order || !in_pack(i) || top_compare(MAP_KEY(i) + 1, s) || (map->hidden && !hide)) continue;
				map->order = hide ? 2 : 1;
				if (!hide && hmp_maps_globals.listed < hmp_maps_globals.table_capacity)
					hmp_maps_globals.table[hmp_maps_globals.listed++] = (char *)MAP_KEY(i);
			}
		}
		return;
	}
	if (entry < HMP_STOCK_LEVELS)
	{
		if (hmp_maps_globals.stock_order[entry]) return;
		hmp_maps_globals.stock_order[entry] = hide ? 2 : 1;
	}
	else
	{
		if (hmp_maps_globals.maps[entry - HMP_STOCK_LEVELS].order) return;
		hmp_maps_globals.maps[entry - HMP_STOCK_LEVELS].order = hide ? 2 : 1;
	}
	if (!hide && hmp_maps_globals.listed < hmp_maps_globals.table_capacity)
	{
		hmp_maps_globals.table[hmp_maps_globals.listed++] = entry < HMP_STOCK_LEVELS ?
			(char *)hmp_maps_globals.stock_levels[entry] : (char *)MAP_KEY(entry - HMP_STOCK_LEVELS);
	}
}

/* a pack's order.txt: the maps whose key starts with pack_key ("+pack/") */
static void pack_line(char *s)
{
	boolean hide;
	long i;
	if (!(s = clean_line(s, &hide))) return;
	hmp_maps_globals.pack_position++;
	for (i = 0; i < hmp_maps_globals.map_count; i++)
	{
		char const *m = MAP_KEY(i) + 1;
		if (top_compare(m, hmp_maps_globals.pack_key + 1)) continue;
		while (*m && *m != '/') m++;
		if (*m == '/' && !ieq(m + 1, s) && hmp_maps_globals.maps[i].pack_order == NOT_IN_PACK_ORDER)
		{
			hmp_maps_globals.maps[i].pack_order = (short)hmp_maps_globals.pack_position;
			hmp_maps_globals.maps[i].hidden = (char)hide;
		}
	}
}

/* a small text file line by line (UTF-8, UTF-16 with a BOM, ANSI; names are plain ASCII). FALSE = no file */
static boolean read_lines(char const *path, void (*line_proc)(char *))
{
	unsigned char raw[512];
	char line[64];
	long length = 0, k;
	boolean first = TRUE, utf16 = FALSE, half = FALSE;
	HANDLE file = open_read(path);
	if (file == INVALID_FILE) return FALSE;
	for (;;)
	{
		unsigned long got = 0;
		if (!ReadFile(file, raw, sizeof(raw), &got, NULL) || !got) break;
		k = 0;
		if (first)
		{
			first = FALSE;
			if (got >= 3 && raw[0] == 0xef && raw[1] == 0xbb && raw[2] == 0xbf) k = 3;
			else if (got >= 2 && raw[0] == 0xff && raw[1] == 0xfe) { k = 2; utf16 = TRUE; }
		}
		for (; k < (long)got; k++)
		{
			unsigned char c = raw[k];
			if (utf16 && (half = !half) == FALSE) continue;
			if (c == '\n' || c == '\r') { line[length] = 0; line_proc(line); length = 0; continue; }
			if (length < 63) line[length++] = (char)c;
		}
	}
	line[length] = 0;
	line_proc(line);
	CloseHandle(file);
	return TRUE;
}

/* ---------- private code: the menus' memory */

static struct hmp_menu_memory *menu_memory(void)
{
	if (!hmp_maps_globals.menu)
	{
		long k;
		hmp_maps_globals.menu = (struct hmp_menu_memory *)oxbox_pages_take(sizeof(struct hmp_menu_memory));
		if (hmp_maps_globals.menu) for (k = 0; k < INFO_CACHE_COUNT; k++) hmp_maps_globals.menu->info[k].map_index = NONE;
	}
	return hmp_maps_globals.menu;
}

static boolean table_allocate(void)
{
	long capacity = (HMP_STOCK_LEVELS + hmp_maps_globals.map_count) * 3;
	if (capacity > MAXIMUM_LIST_POSITIONS) capacity = MAXIMUM_LIST_POSITIONS;
	if (hmp_maps_globals.table && hmp_maps_globals.table_capacity >= capacity) return TRUE;
	oxbox_pages_free(hmp_maps_globals.table);
	hmp_maps_globals.table = (char **)oxbox_pages_take((unsigned long)capacity * sizeof(char *));
	hmp_maps_globals.table_capacity = hmp_maps_globals.table ? capacity : 0;
	return hmp_maps_globals.table != NULL;
}

/* the campaign levels (folder maps whose header says campaign) left out of the multiplayer list: the campaign picker's
(SELECT CAMPAIGN, oxbox_menus.c) */
static void drop_campaign_levels(void)
{
	long k, n = 0, entry;
	for (k = 0; k < hmp_maps_globals.map_count && !hmp_maps_globals.maps[k].solo; k++)
		;
	if (k == hmp_maps_globals.map_count) return;   /* (none: the usual) */
	for (k = 0; k < hmp_maps_globals.table_count; k++)
	{
		entry = hmp_maps_entry(hmp_maps_globals.table[k]);
		if (entry >= HMP_STOCK_LEVELS && hmp_maps_globals.maps[entry - HMP_STOCK_LEVELS].solo) continue;
		hmp_maps_globals.table[n++] = hmp_maps_globals.table[k];
	}
	hmp_maps_globals.table_count = n;
}

/* the list in Halo's order (order.txt), then sorted as the browser says */
static void build_list(void)
{
	long i, k, n, s = 0;
	if (!table_allocate()) { hmp_maps_globals.table_count = 0; return; }
	hmp_maps_globals.listed = 0;
	for (k = 0; k < HMP_STOCK_LEVELS; k++) hmp_maps_globals.stock_order[k] = 0;
	for (i = 0; i < hmp_maps_globals.map_count; i++) hmp_maps_globals.maps[i].order = 0;
	if (read_lines("d:\\maps\\order.txt", order_line))
	{
		/* stock maps not listed stay at the top, the listed ones follow in the file's order, folders not listed at the end */
		for (k = 0; k < HMP_STOCK_LEVELS; k++) if (!hmp_maps_globals.stock_order[k]) s++;
		if (hmp_maps_globals.listed + s > hmp_maps_globals.table_capacity) hmp_maps_globals.listed = hmp_maps_globals.table_capacity - s;
		for (i = hmp_maps_globals.listed - 1; i >= 0; i--) hmp_maps_globals.table[i + s] = hmp_maps_globals.table[i];
		n = 0;
		for (k = 0; k < HMP_STOCK_LEVELS; k++) if (!hmp_maps_globals.stock_order[k]) hmp_maps_globals.table[n++] = (char *)hmp_maps_globals.stock_levels[k];
		n += hmp_maps_globals.listed;
		for (i = 0; i < hmp_maps_globals.map_count && n < hmp_maps_globals.table_capacity; i++)
		{
			if (!hmp_maps_globals.maps[i].order && !hmp_maps_globals.maps[i].hidden) hmp_maps_globals.table[n++] = (char *)MAP_KEY(i);
		}
		hmp_maps_globals.table_count = n;
		drop_campaign_levels();
		if (hmp_maps_globals.table_count) { hmp_browse_apply(); return; }
	}
	for (k = 0; k < HMP_STOCK_LEVELS; k++) hmp_maps_globals.table[k] = (char *)hmp_maps_globals.stock_levels[k];
	n = HMP_STOCK_LEVELS;
	for (i = 0; i < hmp_maps_globals.map_count && n < hmp_maps_globals.table_capacity; i++)
	{
		if (!hmp_maps_globals.maps[i].hidden) hmp_maps_globals.table[n++] = (char *)MAP_KEY(i);
	}
	hmp_maps_globals.table_count = n;
	drop_campaign_levels();
	hmp_browse_apply();
}

/* ---------- private code: the scan */

/* a .txt's claim to be a folder map's info .txt: info.txt only (v1.282: any other .txt had stood in when there was
none: the game's own bots_learned.txt named maps "# what bots learned"; HMP and the installer always write info.txt);
0 for none */
static short info_rank(char const *f)
{
	return !ieq(f, "info.txt") ? 1 : 0;
}

/* a map.link's path: one line, a .map on the hard drive's E:, F: or G: ("F:\Games\Halo NHE\maps\atlas.map"). FALSE =
none, or not such a path */
static boolean link_read(char const *path, char *target)
{
	unsigned long got = 0;
	long n;
	HANDLE file = open_read(path);
	if (file == INVALID_FILE) return FALSE;
	if (!ReadFile(file, target, MAXIMUM_LINK_PATH - 1, &got, NULL)) got = 0;
	CloseHandle(file);
	target[got] = 0;
	for (n = 0; target[n] && target[n] != '\r' && target[n] != '\n'; n++) ;
	while (n && target[n - 1] == ' ') n--;
	target[n] = 0;
	return n > 7 && n < MAXIMUM_LINK_PATH - 1 && strchr("EFGefg", target[0]) && target[1] == ':' && target[2] == '\\' &&
		ends_with(target, ".map") && !strstr(target, "..");
}

/* (v1.233) the scan's memory of each .map's scenario type, kept between boots in d:\maps_scan.bin (T:\ when the game's
folder can't be written): by its key and its .map's last write. A map whose .map changed is read again. Each map's
header read was a seek: 881 maps took 11 seconds to scan, behind the boot's loading screen */
#define SCAN_MEMORY_MAGIC 0x534D584Ful           /* "OXMS" */
struct scan_memory_entry { unsigned long key_hash, time_low, time_high, solo; };
static struct scan_memory_entry *scan_memory;
static long scan_memory_count, scan_memory_misses;
static char const *const scan_memory_paths[] = { "d:\\maps_scan.bin", "T:\\maps_scan.bin" };

static unsigned long scan_key_hash(char const *key)
{
	unsigned long h = 2166136261ul;
	while (*key) h = (h ^ (unsigned long)lower((unsigned char)*key++)) * 16777619ul;
	return h;
}

static void scan_memory_load(void)
{
	unsigned long head[2], got = 0;
	long k;
	scan_memory = NULL;
	scan_memory_count = scan_memory_misses = 0;
	for (k = 0; k < 2 && !scan_memory; k++)
	{
		HANDLE file = CreateFileA(scan_memory_paths[k], GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
		if (file == INVALID_FILE) continue;
		if (ReadFile(file, head, sizeof(head), &got, NULL) && got == sizeof(head) && head[0] == SCAN_MEMORY_MAGIC &&
			head[1] > 0 && head[1] <= MAXIMUM_FOLDER_MAPS &&
			(scan_memory = (struct scan_memory_entry *)oxbox_pages_take(head[1] * sizeof(*scan_memory))) != NULL)
		{
			if (ReadFile(file, scan_memory, head[1] * sizeof(*scan_memory), &got, NULL) && got == head[1] * sizeof(*scan_memory))
				scan_memory_count = (long)head[1];
			else
			{
				oxbox_pages_free(scan_memory);
				scan_memory = NULL;
			}
		}
		CloseHandle(file);
	}
}

/* the memory's answer for a map (FALSE: none, or its .map is newer) */
static boolean scan_memory_solo(struct hmp_map const *map, char *solo)
{
	unsigned long h = scan_key_hash(map_string(map->key));
	long k;
	for (k = 0; k < scan_memory_count; k++)
	{
		struct scan_memory_entry const *e = &scan_memory[k];
		if (e->key_hash == h && e->time_low == map->map_time_low && e->time_high == map->map_time_high)
		{
			*solo = (char)e->solo;
			return TRUE;
		}
	}
	return FALSE;
}

/* after a scan: the memory written again when it learned something (or lost maps), and let go */
static void scan_memory_save(void)
{
	long k, count = hmp_maps_globals.map_count;
	struct scan_memory_entry *table;
	if (scan_memory_misses || count != scan_memory_count)
	{
		table = count ? (struct scan_memory_entry *)oxbox_pages_take((unsigned long)count * sizeof(*table)) : NULL;
		for (k = 0; table && k < count; k++)
		{
			table[k].key_hash = scan_key_hash(MAP_KEY(k));
			table[k].time_low = hmp_maps_globals.maps[k].map_time_low;
			table[k].time_high = hmp_maps_globals.maps[k].map_time_high;
			table[k].solo = (unsigned long)hmp_maps_globals.maps[k].solo;
		}
		for (k = 0; table && k < 2; k++)
		{
			unsigned long head[2] = { SCAN_MEMORY_MAGIC, (unsigned long)count }, put = 0;
			HANDLE file = CreateFileA(scan_memory_paths[k], GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
			boolean done;
			if (file == INVALID_FILE) continue;
			done = WriteFile(file, head, sizeof(head), &put, NULL) && put == sizeof(head) &&
				WriteFile(file, table, (unsigned long)count * sizeof(*table), &put, NULL) && put == count * sizeof(*table);
			CloseHandle(file);
			if (done) break;
		}
		oxbox_pages_free(table);
	}
	oxbox_pages_free(scan_memory);
	scan_memory = NULL;
	scan_memory_count = 0;
}

#if defined(OXBOX_CROSSPLAY)
/* (v1.248) each link file a scan meets goes to the link index (hmp_links.c): the scan's folder listing is the one it uses */
void hmp_links_scan_begin(void);
void hmp_links_scan_file(long map_key, char const *key, char const *path, char const *name, unsigned long size,
	unsigned long time_low, unsigned long time_high);
long hmp_links_scan_mark(void);
void hmp_links_scan_drop(long mark);
void hmp_links_scan_map(long map_index, long map_key);
void hmp_links_scan_end(long map_count);
#endif

/* whether a .map is a campaign one: its header's scenario type (0 solo) */
static char map_is_solo(char const *path)
{
	unsigned char header[0x64];
	unsigned long got = 0;
	HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_FILE) return 0;
	if (!ReadFile(file, header, sizeof(header), &got, NULL)) got = 0;
	CloseHandle(file);
	if (got < sizeof(header) || header[0] != 'd' || header[1] != 'a' || header[2] != 'e' || header[3] != 'h') return 0;
	return header[0x60] == 0 && header[0x61] == 0;
}

/* what's in a map's folder (in maps folder map->root): its .map, .txt, preview.bin and the .map's time. TRUE = a .map */
static boolean list_folder(struct hmp_map *map)
{
	struct _WIN32_FIND_DATAA *find = &hmp_maps_globals.find[1];
	char map_file[48] = "", info_file[48] = "";
	short info_best = 0;
	boolean link = FALSE;
	HANDLE handle;
	map->picture = 0;
	map->linked = 0;
	map->solo = 0;
	map->shots = 0;
	map->map_time_low = map->map_time_high = 0;
	key_path(hmp_maps_globals.path, map->root, map_string(map->key), "*.*");
	handle = FindFirstFileA(hmp_maps_globals.path, find);
	if (handle == INVALID_FILE) return FALSE;
	do
	{
		char const *f = find->cFileName;
		if (find->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
		if (strlen(f) > 43) continue;
		if (!map_file[0] && ends_with(f, ".map"))
		{
			scpy(map_file, f);
			map->map_time_low = find->ftLastWriteTime.dwLowDateTime;
			map->map_time_high = find->ftLastWriteTime.dwHighDateTime;
		}
		else if (ends_with(f, ".txt"))
		{
			short rank = info_rank(f);
			if (rank > info_best) { scpy(info_file, f); info_best = rank; }
			if (!ieq(f, "showcase.txt")) map->shots = 1;
		}
		else if (!ieq(f, "preview.bin") && !find->nFileSizeHigh && find->nFileSizeLow == PREVIEW_SIZE) map->picture = 1;
		else if (!ieq(f, "map.link")) link = TRUE;
#if defined(OXBOX_CROSSPLAY)
		else if (ends_with(f, ".h1ulink"))
		{
			char path[300];
			key_path(path, map->root, map_string(map->key), f);
			hmp_links_scan_file(map->key, map_string(map->key), path, f, find->nFileSizeLow, find->ftLastWriteTime.dwLowDateTime,
				find->ftLastWriteTime.dwHighDateTime);
		}
#endif
	}
	while (FindNextFileA(handle, find));
	CloseHandle(handle);
	if (!map_file[0] && link)
	{
		/* (a pack's .map elsewhere: its path, and its time from its own folder) */
		char target[MAXIMUM_LINK_PATH];
		HANDLE target_find;
		key_path(hmp_maps_globals.path, map->root, map_string(map->key), "map.link");
		if (!link_read(hmp_maps_globals.path, target)) return FALSE;
		target_find = FindFirstFileA(target, find);
		if (target_find == INVALID_FILE) return FALSE;
		CloseHandle(target_find);
		map->map_time_low = find->ftLastWriteTime.dwLowDateTime;
		map->map_time_high = find->ftLastWriteTime.dwHighDateTime;
		map->map_file = names_add(target);
		map->info_file = info_file[0] ? names_add(info_file) : NONE;
		map->linked = 1;
		if (!scan_memory_solo(map, &map->solo)) { scan_memory_misses++; map->solo = map_is_solo(target); }
		return map->map_file != NONE;
	}
	if (!map_file[0]) return FALSE;
	key_path(hmp_maps_globals.path, map->root, map_string(map->key), map_file);
	if (!scan_memory_solo(map, &map->solo)) { scan_memory_misses++; map->solo = map_is_solo(hmp_maps_globals.path); }
	map->map_file = names_add(map_file);
	map->info_file = info_file[0] ? names_add(info_file) : NONE;
	return map->map_file != NONE;
}

/* adds <root>\<top>\ (<root>\<top>\<sub>\ for a pack's map) if it holds a .map */
static boolean add_folder(short root, char const *top, char const *sub)
{
	struct hmp_map *map = &hmp_maps_globals.maps[hmp_maps_globals.map_count];
	char key[40], *p = scpy(key, "+");
	long names_size = hmp_maps_globals.names_size;
#if defined(OXBOX_CROSSPLAY)
	long links_mark = hmp_links_scan_mark();
#endif
	p = scpy(p, top);
	if (sub) { *p++ = '/'; scpy(p, sub); }
	memset(map, 0, sizeof(*map));
	map->pack_order = sub ? NOT_IN_PACK_ORDER : 0;
	map->root = (char)root;
	map->key = names_add(key);
	if (map->key == NONE || !list_folder(map))
	{
		hmp_maps_globals.names_size = names_size;    /* (nothing kept for a folder that isn't a map) */
#if defined(OXBOX_CROSSPLAY)
		hmp_links_scan_drop(links_mark);
#endif
		return FALSE;
	}
	hmp_maps_globals.map_count++;
	return TRUE;
}

static boolean is_folder(struct _WIN32_FIND_DATAA const *find)
{
	return (find->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && find->cFileName[0] != '.' && !has_text(find->cFileName, ".hmp_");
}
static char *top_path(char *buffer, short root, char const *top, char const *file)
{
	char *p = scpy(buffer, root_path(root));
	p = scpy(p, top);
	*p++ = '\\';
	scpy(p, file);
	return buffer;
}
static boolean is_series(struct _WIN32_FIND_DATAA const *find)
{
	return !(find->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !ieq(find->cFileName, "series.bin") && !find->nFileSizeHigh &&
		find->nFileSizeLow > 16 && find->nFileSizeLow <= SERIES_MAXIMUM_SIZE;
}
/* the list's order: by top-level folder (a pack's name), then the pack's order, then the name */
static int map_compare(struct hmp_map const *a, struct hmp_map const *b)
{
	int c = top_compare(map_string(a->key) + 1, map_string(b->key) + 1);
	if (c) return c;
	if (a->pack_order != b->pack_order) return a->pack_order - b->pack_order;
	return ieq(map_string(a->key), map_string(b->key));
}

/* every folder, and every folder in one, in a maps folder */
static long count_root(short root)
{
	struct _WIN32_FIND_DATAA *find = &hmp_maps_globals.find[0], *inner = &hmp_maps_globals.find[2];
	char pattern[96];
	HANDLE handle, handle2;
	long n = 0;
	scpy(scpy(pattern, root_path(root)), "*.*");
	handle = FindFirstFileA(pattern, find);
	if (handle == INVALID_FILE) return 0;
	do
	{
		if (!is_folder(find)) continue;
		n++;
		handle2 = FindFirstFileA(top_path(hmp_maps_globals.path, root, find->cFileName, "*.*"), inner);
		if (handle2 == INVALID_FILE) continue;
		do if (is_folder(inner)) n++; while (FindNextFileA(handle2, inner));
		CloseHandle(handle2);
	}
	while (FindNextFileA(handle, find));
	CloseHandle(handle);
	return n;
}

/* the maps in one maps folder (at most `maximum` in all) */
static void scan_root(short root, long maximum)
{
	struct _WIN32_FIND_DATAA *find = &hmp_maps_globals.find[0], *inner = &hmp_maps_globals.find[2];
	char pattern[96];
	HANDLE handle, handle2;
	long i, first;
	boolean series;
	scpy(scpy(pattern, root_path(root)), "*.*");
	handle = FindFirstFileA(pattern, find);
	if (handle == INVALID_FILE) return;
	do
	{
		char const *name = find->cFileName;
#if defined(HALO_XBOX_TARGET)
		{
			extern char const *volatile oxbox_boot_detail;   /* (the boot's watch: oxbox_sdk.c) */
			oxbox_boot_detail = name;
		}
#if defined(OXBOX_TEST_SCAN_SPIN)
		/* (lab only: the boot's watch tried before the first frame, the scan held up 25 seconds) */
		{
			static int once;
			unsigned long t0 = GetTickCount();
			if (!once++) while (GetTickCount() - t0 < 25000) ;
		}
#endif
#endif
		if (!is_folder(find) || strlen(name) > MAXIMUM_FOLDER_NAME || hmp_maps_globals.map_count >= maximum ||
			name[0] == '~') continue;
		if (add_folder(root, name, NULL)) continue;
		first = hmp_maps_globals.map_count;          /* no .map: a pack */
		series = FALSE;
		handle2 = FindFirstFileA(top_path(hmp_maps_globals.picture_path, root, name, "*.*"), inner);
		if (handle2 == INVALID_FILE) continue;
		do
		{
			if (is_series(inner)) series = TRUE;
			else if (is_folder(inner) && strlen(name) + 1 + strlen(inner->cFileName) <= MAXIMUM_FOLDER_NAME &&
				hmp_maps_globals.map_count < maximum)
			{
				add_folder(root, name, inner->cFileName);
			}
		}
		while (FindNextFileA(handle2, inner));
		CloseHandle(handle2);
		for (i = first; i < hmp_maps_globals.map_count; i++) hmp_maps_globals.maps[i].series = (char)series;
	}
	while (FindNextFileA(handle, find));
	CloseHandle(handle);
}

static boolean pack_has_series(short root, char const *key)
{
	struct _WIN32_FIND_DATAA *find = &hmp_maps_globals.find[2];
	char top[32];
	long k;
	boolean series = FALSE;
	HANDLE handle;
	for (key++, k = 0; key[k] && key[k] != '/' && k < 31; k++) top[k] = key[k];
	if (key[k] != '/') return FALSE;
	top[k] = 0;
	handle = FindFirstFileA(top_path(hmp_maps_globals.picture_path, root, top, "*.*"), find);
	if (handle == INVALID_FILE) return FALSE;
	do if (is_series(find)) series = TRUE; while (FindNextFileA(handle, find));
	CloseHandle(handle);
	return series;
}

/* a copy's "Version:" line (its info .txt): 0 when it has none */
static unsigned long version_found;
static void version_line(char *line)
{
	static char const name[] = "version:";
	long n;
	while (*line == ' ' || *line == '\t') line++;
	for (n = 0; name[n] && lower((unsigned char)line[n]) == name[n]; n++) ;
	if (name[n]) return;
	for (line += n; *line == ' ' || *line == '\t'; line++) ;
	for (n = 0; *line >= '0' && *line <= '9' && n < 9; line++, n++)
		version_found = (n ? version_found * 10 : 0) + (unsigned long)(*line - '0');
}
static unsigned long copy_version(struct hmp_map const *map)
{
	char buffer[300];
	if (map->info_file == NONE) return 0;
	version_found = 0;
	key_path(buffer, map->root, map_string(map->key), map_string(map->info_file));
	return read_lines(buffer, version_line) ? version_found : 0;
}

/* the copy to use when a map is in both maps folders: the higher version, else the newer .map (the same age: the
   game's folder) */
static boolean newer(struct hmp_map const *a, struct hmp_map const *b)
{
	unsigned long va = copy_version(a), vb = copy_version(b);
	if (va != vb) return va > vb;
	return a->map_time_high != b->map_time_high ? a->map_time_high > b->map_time_high :
		a->map_time_low != b->map_time_low ? a->map_time_low > b->map_time_low : a->root < b->root;
}

static void info_forget(long map_index)
{
	long k;
	if (!hmp_maps_globals.menu) return;
	for (k = 0; k < INFO_CACHE_COUNT; k++) if (map_index == NONE || hmp_maps_globals.menu->info[k].map_index == map_index)
		hmp_maps_globals.menu->info[k].map_index = NONE;
}

static void previews_forget(long map_index)
{
	long k;
	for (k = 0; k < PREVIEW_SLOTS; k++)
	{
		struct preview_slot *slot = &hmp_maps_globals.previews[k];
		if (slot->map_index == NONE || (map_index != NONE && slot->map_index != map_index)) continue;
		if (slot->bitmap.signature) texture_cache_bitmap_delete(&slot->bitmap);
		memset(slot, 0, sizeof(*slot));
		slot->map_index = NONE;
	}
}

/* map i's copy in maps folder `root` becomes the one used. TRUE = it's there */
static boolean set_root(long i, short root)
{
	struct hmp_map *map = &hmp_maps_globals.maps[i], copy;
	if (map->root == root) return TRUE;
	copy = *map;
	copy.root = (char)root;
#if defined(OXBOX_CROSSPLAY)
	{
		/* (its links: the ones the scan found for the copy it kept) */
		long links_mark = hmp_links_scan_mark();
		boolean listed = list_folder(&copy);
		hmp_links_scan_drop(links_mark);
		if (!listed) return FALSE;
	}
#else
	if (!list_folder(&copy)) return FALSE;
#endif
	copy.series = (char)(in_pack(i) && pack_has_series(root, map_string(copy.key)));
	copy.both = 1;
	*map = copy;
	info_forget(i);
	previews_forget(i);
	hmp_browse_forget(i);
	return TRUE;
}

/* ---------- private code: info.txt */

static boolean valid_utf8(unsigned char const *b, long n)
{
	long k = 0, m, t;
	while (k < n)
	{
		unsigned char c = b[k];
		m = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
		if (!m) return FALSE;
		if (k + m > n) return k + m - n < 4 && n == 1024;   /* (cut off by the read size) */
		for (t = 1; t < m; t++) if ((b[k + t] >> 6) != 2) return FALSE;
		k += m;
	}
	return TRUE;
}
/* a line that's the browser's ("Genres:", "Gametypes:", "Players:") or map sharing's ("Version:") */
static boolean browser_line(wchar_t const *s)
{
	static char const *const names[4] = { "genres:", "gametypes:", "players:", "version:" };
	long j, n;
	while (*s == ' ') s++;
	for (j = 0; j < 4; j++)
	{
		for (n = 0; names[j][n] && s[n] < 128 && lower(s[n]) == names[j][n]; n++) ;
		if (!names[j][n]) return TRUE;
	}
	return FALSE;
}
static long drop_browser_lines(wchar_t *d)
{
	wchar_t *o = d, *l = d;
	while (*l)
	{
		wchar_t *e = l;
		while (*e && *e != '\r') e++;
		if (!browser_line(l)) { while (l < e) *o++ = *l++; if (*e) *o++ = '\r'; }
		l = *e ? e + 1 : e;
	}
	*o = 0;
	return (long)(o - d);
}

/* map i's name into info->name, its description (unwrapped) into the menus' raw_description */
static void info_load(long i, struct hmp_info *info, struct hmp_menu_memory *menu)
{
	unsigned char *raw = menu->raw;
	unsigned long got = 0;
	long k = 0, nn = 0, nd = 0, ls = 0;
	boolean line = FALSE, utf16 = FALSE, ansi = FALSE;
	wchar_t *description = menu->raw_description;
	HANDLE file = INVALID_FILE;
	info->map_index = i;
	info->name[0] = description[0] = 0;
	if (hmp_maps_globals.maps[i].info_file != NONE)
	{
		folder_path(hmp_maps_globals.info_path, i, map_string(hmp_maps_globals.maps[i].info_file));
		file = open_read(hmp_maps_globals.info_path);
	}
	if (file != INVALID_FILE)
	{
		if (!ReadFile(file, raw, sizeof(menu->raw), &got, NULL)) got = 0;
		CloseHandle(file);
	}
	if (got >= 3 && raw[0] == 0xef && raw[1] == 0xbb && raw[2] == 0xbf) k = 3;
	else if (got >= 2 && raw[0] == 0xff && raw[1] == 0xfe) { k = 2; utf16 = TRUE; }
	else ansi = !valid_utf8(raw, (long)got);         /* Windows-1252 from an old editor: its Latin-1 part as is */
	while (k < (long)got)
	{
		unsigned long ch = raw[k++];
		if (utf16) { if (k >= (long)got) break; ch |= raw[k++] << 8; }
		else if (ansi || ch < 0x80) { }
		else if (ch >= 0xc0 && ch < 0xe0 && k < (long)got) ch = ((ch & 0x1f) << 6) | (raw[k++] & 0x3f);
		else if (ch >= 0xe0 && ch < 0xf0 && k + 1 < (long)got) { ch = ((ch & 0x0f) << 12) | ((raw[k] & 0x3f) << 6) | (raw[k + 1] & 0x3f); k += 2; }
		else { while (k < (long)got && (raw[k] >> 6) == 2) k++; ch = '?'; }   /* beyond Halo's fonts */
		if (ch == '\r') continue;
		if (ch == '|' && line)                       /* Halo's own "|n" line break */
		{
			if (utf16 && k + 1 < (long)got && raw[k] == 'n' && !raw[k + 1]) { k += 2; ch = '\n'; }
			else if (!utf16 && k < (long)got && raw[k] == 'n') { k++; ch = '\n'; }
		}
		if (ch == '\n')
		{
			if (!line) line = TRUE;
			else
			{
				description[nd] = 0;
				if (description[ls] == '[') { nd = ls; break; }   /* (a section: [Vehicles], game_engine.c's) */
				if (browser_line(description + ls)) nd = ls;   /* (takes no room from the description) */
				else if (nd && nd < 318) description[nd++] = '\r';
				ls = nd;
			}
			continue;
		}
		if (ch == '\t') ch = ' ';
		if (!line) { if (nn < 63) info->name[nn++] = (wchar_t)ch; }
		else if (nd < 318) description[nd++] = (wchar_t)ch;
	}
	while (nn && info->name[nn - 1] == ' ') nn--;
	description[nd] = 0;
	if (description[ls] == '[' || browser_line(description + ls)) description[nd = ls] = 0;
	nd = drop_browser_lines(description);
	while (nd && (description[nd - 1] == ' ' || description[nd - 1] == '\r')) nd--;
	info->name[nn] = 0;
	description[nd] = 0;
	if (!nn)                                         /* no info .txt: the folder's name */
	{
		char const *s = MAP_KEY(i) + 1, *q;
		for (q = s; *q; q++) if (*q == '/') s = q + 1;
		while (*s && nn < 63) info->name[nn++] = (wchar_t)(unsigned char)*s++;
		info->name[nn] = 0;
	}
}

static struct hmp_info *info_get(long i)
{
	struct hmp_menu_memory *menu = menu_memory();
	struct hmp_info *info;
	long k;
	if (!menu || i < 0 || i >= hmp_maps_globals.map_count) return NULL;
	for (k = 0; k < INFO_CACHE_COUNT; k++) if (menu->info[k].map_index == i) return &menu->info[k];
	info = &menu->info[menu->info_next];
	menu->info_next = (menu->info_next + 1) % INFO_CACHE_COUNT;
	info_load(i, info, menu);
	hmp_wrap_text(info->name, info->wrapped_name, NUMBEROF(info->wrapped_name), TRUE, NAME_TEXT_WIDTH);
	hmp_wrap_text(menu->raw_description, info->description, NUMBEROF(info->description), FALSE, DESCRIPTION_TEXT_WIDTH);
	return info;
}

/* ---------- private code: text */

static long glyph_width(boolean large, wchar_t c)
{
	struct extra_width const *extra = large ? large_extra_widths : small_extra_widths;
	long k, w;
	if (c >= 32 && c <= 255) { w = (large ? large_widths : small_widths)[c - 32]; return w > 0 ? w : 0; }
	for (k = 0; k < (long)NUMBEROF(large_extra_widths); k++) if (extra[k].code == c) return extra[k].width;
	return 0;
}

long hmp_text_width(wchar_t const *text, boolean large)
{
	long w = 0;
	while (*text) w += glyph_width(large, *text++);
	return w;
}

/* word wrap, as Halo Map Porter's card preview: breaks at spaces, splits a word wider than a line, keeps the breaks
there ('\r') */
void hmp_wrap_text(wchar_t const *s, wchar_t *out, long cap, boolean large, long max_width)
{
	long i = 0, k, n = 0, line_width, start;
#define PUT(c) do { if (n < cap - 1) out[n++] = (c); } while (0)
	for (;;)
	{
		line_width = 0;
		start = n;
		while (s[i] && s[i] != '\r')
		{
			long j = i, width = 0;
			boolean space = s[i] == ' ';
			while (s[j] && s[j] != '\r' && (s[j] == ' ') == space) width += glyph_width(large, s[j++]);
			if (space)
			{
				if (!s[j] || s[j] == '\r') { i = j; continue; }   /* (trailing spaces never start a line) */
				if (line_width + width > max_width) { PUT('\r'); start = n; line_width = 0; }
				else if (n > start) { for (k = i; k < j; k++) PUT(s[k]); line_width += width; }
			}
			else if (line_width + width <= max_width)
			{
				for (k = i; k < j; k++) PUT(s[k]);
				line_width += width;
			}
			else
			{
				if (n > start)
				{
					while (n > start && out[n - 1] == ' ') n--;
					PUT('\r'); start = n; line_width = 0;
				}
				for (k = i; k < j; k++)
				{
					long cw = glyph_width(large, s[k]);
					if (line_width + cw > max_width && n > start) { PUT('\r'); start = n; line_width = 0; }
					PUT(s[k]);
					line_width += cw;
				}
			}
			i = j;
		}
		while (n > start && out[n - 1] == ' ') n--;
		if (!s[i]) break;
		PUT('\r');
		i++;
	}
#undef PUT
	out[n] = 0;
}

/* a card's description: its group in the current sort, its favorite / hidden mark, a blank line, the description; or,
while Black is held on the map, what holding it does */
static wchar_t *compose(long entry, wchar_t const *description)
{
	struct hmp_menu_memory *menu = menu_memory();
	char const *entry_name = entry < HMP_STOCK_LEVELS ? hmp_maps_globals.stock_levels[entry] : MAP_KEY(entry - HMP_STOCK_LEVELS);
	wchar_t *o, *start, *end, line[48];
	wchar_t const *t;
	char const *unsupported;
	long k, position = NONE, n;
	short black;
	if (!menu) return (wchar_t *)description;
	start = o = menu->composed[menu->composed_next = (menu->composed_next + 1) % 3];
	end = o + NUMBEROF(menu->composed[0]) - 1;
	if ((t = hmp_browse_prompt_text(entry_name)) != NULL)   /* Black held: the map's options */
	{
		while (*t && o < end) *o++ = *t++;
		*o = 0;
		return start;
	}
	if ((black = hmp_browse_black(entry_name)) != 0)
	{
		wchar_t const *mark = hmp_browse_mark(entry_name);
		boolean hidden = FALSE;
		char const *q;
		for (k = 0; mark[k]; k++) if (mark[k] == 'H') hidden = TRUE;
		(void)hidden;
		if (black == 1) q = "Keep holding Black\rfor this map's\roptions";
		else q = "Hold Black for\rthis map's options\r(delete, hide)";
		while (*q) *o++ = (unsigned char)*q++;
		*o = 0;
		return start;
	}
	/* a map that can't load (the map checks): the card says why (in yellow), and A won't choose it */
	if (entry >= HMP_STOCK_LEVELS && (unsupported = hmp_maps_problem(entry - HMP_STOCK_LEVELS)) != NULL)
	{
		wchar_t text[128];
		char const *q = "Problem: ", *g = unsupported;
		n = 0;
		while (*q && n < 127) text[n++] = (unsigned char)*q++;
		while (*g && n < 127) text[n++] = (unsigned char)*g++;
		text[n] = 0;
		hmp_wrap_text(text, o, (long)(end - o), FALSE, DESCRIPTION_TEXT_WIDTH);
		return start;
	}
	/* the chosen gametype isn't on this map: the card says only that (in yellow: ui_widget.c), and A won't start it */
	if ((unsupported = hmp_browse_unsupported(entry_name)) != NULL)
	{
		char const *q = "Does not support ", *g = unsupported;
		while (*q && o < end) *o++ = (unsigned char)*q++;
		while (*g && o < end) *o++ = (unsigned char)*g++;
		*o = 0;
		return start;
	}
	for (k = 0; k < 3; k++) if (hmp_maps_globals.visible_entry[k] == entry) { position = hmp_maps_globals.visible_position[k]; break; }
	if (position != NONE && (t = hmp_browse_label(position))[0])
	{
		hmp_wrap_text(t, o, (long)(end - o), FALSE, DESCRIPTION_TEXT_WIDTH);
		while (*o) o++;
		*o++ = '\r';
	}
	t = hmp_browse_mark(entry_name);
	if (t[0])
	{
		for (n = 0; t[n] && n < 47; n++) line[n] = t[n];
		line[n] = 0;
		hmp_wrap_text(line, o, (long)(end - o), FALSE, DESCRIPTION_TEXT_WIDTH);
		while (*o) o++;
		*o++ = '\r';
	}
	if (o > start) *o++ = '\r';
	for (t = description; t && *t && o < end; ) *o++ = *t++;
	*o = 0;
	return start;
}

/* ---------- private code: pictures */

static long picture_frame(long i)
{
	return i >= 0 && i < hmp_maps_globals.map_count && hmp_maps_globals.maps[i].picture ? HMP_NAME_BASE + i : HMP_UNKNOWN_PICTURE;
}

void hmp_bitmap_setup(struct bitmap_data *bitmap, long fake_index, short width, short height, short format,
	unsigned short flags, long size)
{
	memset(bitmap, 0, sizeof(*bitmap));
	bitmap->signature = 'bitm';
	bitmap->width = width;
	bitmap->height = height;
	bitmap->depth = 1;
	bitmap->type = 0;
	bitmap->format = format;
	bitmap->flags = flags;
	bitmap->registration_point.x = width / 2;
	bitmap->registration_point.y = height / 2;
	bitmap->pixels_size = size;
	bitmap->tag_index = FAKE_TAG | fake_index;
	bitmap->cache_block_index = NONE;
}

/* the preview bitmap of folder map i: one of the few kept (the least recently drawn is reused), set up as Halo's own
map pictures are (256x128 DXT1, cached); the texture cache reads it with hmp_texture_read */
static struct bitmap_data *preview_bitmap(long i)
{
	struct preview_slot *slot = NULL, *oldest = NULL;
	long k;
	hmp_maps_globals.preview_clock++;
	for (k = 0; k < PREVIEW_SLOTS; k++)
	{
		struct preview_slot *s = &hmp_maps_globals.previews[k];
		if (s->map_index == i) { slot = s; break; }
		if (!oldest || (s->map_index == NONE && oldest->map_index != NONE) ||
			(s->map_index != NONE && oldest->map_index != NONE && s->last_used < oldest->last_used))
		{
			oldest = s;
		}
	}
	if (!slot)
	{
		slot = oldest;
		if (slot->bitmap.signature) texture_cache_bitmap_delete(&slot->bitmap);
		/* (power-of-two dimensions, compressed, cached) */
		hmp_bitmap_setup(&slot->bitmap, i, 256, 128, 14 /* dxt1 */, 0x83, PREVIEW_SIZE);
		slot->map_index = i;
	}
	slot->last_used = hmp_maps_globals.preview_clock;
	return &slot->bitmap;
}

/* ---------- private code: series.bin */

static void rgb565(unsigned long c, long *o)
{
	o[0] = (c >> 11 & 31) * 255 / 31;
	o[1] = (c >> 5 & 63) * 255 / 63;
	o[2] = (c & 31) * 255 / 31;
}
static unsigned long to565(long const *c)
{
	return (unsigned long)((c[0] * 31 + 127) / 255) << 11 | (unsigned long)((c[1] * 63 + 127) / 255) << 5 |
		(unsigned long)((c[2] * 31 + 127) / 255);
}
static void dxt1_palette(unsigned long c0, unsigned long c1, long palette[4][3])
{
	long c;
	rgb565(c0, palette[0]);
	rgb565(c1, palette[1]);
	for (c = 0; c < 3; c++)
	{
		if (c0 > c1)
		{
			palette[2][c] = (2 * palette[0][c] + palette[1][c]) / 3;
			palette[3][c] = (palette[0][c] + 2 * palette[1][c]) / 3;
		}
		else
		{
			palette[2][c] = (palette[0][c] + palette[1][c]) / 2;
			palette[3][c] = 0;
		}
	}
}
static void dxt1_decode(unsigned char const *b, long pixels[16][3])
{
	unsigned long bits = b[4] | b[5] << 8 | b[6] << 16 | (unsigned long)b[7] << 24;
	long palette[4][3], k, c;
	dxt1_palette(b[0] | b[1] << 8, b[2] | b[3] << 8, palette);
	for (k = 0; k < 16; k++) for (c = 0; c < 3; c++) pixels[k][c] = palette[bits >> (2 * k) & 3][c];
}
/* the colour box's diagonal that follows the pixels, pulled in by 1/16 at each end; each pixel the nearest colour */
static void dxt1_encode(long pixels[16][3], unsigned char *b)
{
	long low[3], high[3], mean[3], palette[4][3], k, c, t;
	long covariance[3] = { 0, 0, 0 };
	unsigned long c0, c1, bits = 0;
	for (c = 0; c < 3; c++)
	{
		low[c] = 255; high[c] = 0; mean[c] = 0;
		for (k = 0; k < 16; k++) { t = pixels[k][c]; if (t < low[c]) low[c] = t; if (t > high[c]) high[c] = t; mean[c] += t; }
		mean[c] >>= 4;
	}
	for (k = 0; k < 16; k++) for (c = 1; c < 3; c++) covariance[c] += (pixels[k][0] - mean[0]) * (pixels[k][c] - mean[c]);
	for (c = 1; c < 3; c++) if (covariance[c] < 0) { t = low[c]; low[c] = high[c]; high[c] = t; }
	for (c = 0; c < 3; c++) { t = (high[c] - low[c]) / 16; high[c] -= t; low[c] += t; }
	c0 = to565(high);
	c1 = to565(low);
	if (c0 < c1) { unsigned long x = c0; c0 = c1; c1 = x; }
	if (c0 != c1)
	{
		dxt1_palette(c0, c1, palette);
		for (k = 0; k < 16; k++)
		{
			long best = 0, best_distance = 0x7fffffff, s;
			for (s = 0; s < 4; s++)
			{
				long d = 0;
				for (c = 0; c < 3; c++) { t = pixels[k][c] - palette[s][c]; d += t * t; }
				if (d < best_distance) { best_distance = d; best = s; }
			}
			bits |= (unsigned long)best << (2 * k);
		}
	}
	b[0] = (unsigned char)c0; b[1] = (unsigned char)(c0 >> 8); b[2] = (unsigned char)c1; b[3] = (unsigned char)(c1 >> 8);
	b[4] = (unsigned char)bits; b[5] = (unsigned char)(bits >> 8); b[6] = (unsigned char)(bits >> 16); b[7] = (unsigned char)(bits >> 24);
}
/* stamps the series image (got bytes) on a 256x128 DXT1 texture. TRUE = stamped */
static boolean series_stamp(unsigned char *texture, unsigned char const *series, long got)
{
	long w, h, x0, y0, bx, by, k, c;
	if (got < 16 || series[0] != 'H' || series[1] != 'U' || series[2] != 'S' || series[3] != 'B') return FALSE;
	w = series[4] | series[5] << 8; h = series[6] | series[7] << 8; x0 = series[8] | series[9] << 8; y0 = series[10] | series[11] << 8;
	if (w < 1 || w > 64 || h < 1 || h > 64 || x0 + w > 256 || y0 + h > 128 || got != 16 + w * h * 4) return FALSE;
	for (by = y0 >> 2; by <= (y0 + h - 1) >> 2; by++)
	{
		for (bx = x0 >> 2; bx <= (x0 + w - 1) >> 2; bx++)
		{
			unsigned char *block = texture + (by * 64 + bx) * 8;
			long pixels[16][3];
			dxt1_decode(block, pixels);
			for (k = 0; k < 16; k++)
			{
				long x = bx * 4 + (k & 3) - x0, y = by * 4 + (k >> 2) - y0, a;
				unsigned char const *q;
				if (x < 0 || x >= w || y < 0 || y >= h) continue;
				q = series + 16 + (y * w + x) * 4;   /* blue, green, red, alpha */
				a = q[3];
				for (c = 0; c < 3; c++) pixels[k][c] = (pixels[k][c] * (255 - a) + q[2 - c] * a + 127) / 255;
			}
			dxt1_encode(pixels, block);
		}
	}
	return TRUE;
}
static void stamp_series(long i, unsigned char *texture)
{
	unsigned long got = 0;
	HANDLE file;
	unsigned char *series = (unsigned char *)oxbox_pages_take(SERIES_MAXIMUM_SIZE);
	if (!series) return;
	file = open_read(pack_path(hmp_maps_globals.picture_path, i, "series.bin"));
	if (file != INVALID_FILE)
	{
		if (!ReadFile(file, series, SERIES_MAXIMUM_SIZE, &got, NULL)) got = 0;
		CloseHandle(file);
		series_stamp(texture, series, (long)got);
	}
	oxbox_pages_free(series);
}

/* ---------- public code */

char const *cache_files_loaded_map_name(void);
/* the menus are up (the main menu's map, or none loaded yet) */
static boolean hmp_menus_running(void)
{
	char const *map = cache_files_loaded_map_name();
	return !map || !map[0] || !ieq(map, "ui");
}

/* how many times the maps were scanned (hmp_links.c lists their links again after one) */
static long hmp_maps_scans;
long hmp_maps_generation(void) { return hmp_maps_scans; }

#if defined(OXBOX_TEST_MEMORY_STEPS)
/* lab: free memory at the scan's steps (where a big collection's memory goes) */
#define MEMORY_STEP(what) do { unsigned long oxbox_free_kb(void); platform_log("memory step: %s: %lu KB free", what, oxbox_free_kb()); } while (0)
#else
#define MEMORY_STEP(what) ((void)0)
#endif

void hmp_maps_scan(void)
{
	long i, j, n, old_count = hmp_maps_globals.map_count, misses = 0;
	struct hmp_map *old_maps = hmp_maps_globals.maps;
	char *old_names = hmp_maps_globals.names;
	unsigned long start = GetTickCount(), listed = 0;
	static boolean visits_cleared;
#if defined(HALO_XBOX_TARGET)
	/* (v1.253: last session's visits, left by a power cut or a crash, go before the first scan) */
	if (!visits_cleared)
	{
		visits_cleared = TRUE;
		hmp_share_visits_clear();
	}
	extern char const *volatile oxbox_boot_step, *volatile oxbox_boot_detail;   /* (the boot's watch: oxbox_sdk.c) */
	char const *step_before = oxbox_boot_step;

	oxbox_boot_step = "scanning the folder maps";
#endif
	MEMORY_STEP("scan: start");

	if (!hmp_maps_globals.scanned)
	{
		for (i = 0; i < HMP_STOCK_LEVELS; i++) if (!hmp_maps_globals.stock_levels[i]) hmp_maps_globals.stock_levels[i] = default_stock_levels[i];
		for (i = 0; i < PREVIEW_SLOTS; i++) hmp_maps_globals.previews[i].map_index = NONE;
	}
	hmp_maps_globals.scanned = TRUE;
	hmp_maps_scans++;
	previews_forget(NONE);
	info_forget(NONE);
	hmp_maps_globals.maps = NULL;
	hmp_maps_globals.map_count = 0;
	hmp_maps_globals.names = NULL;
	hmp_maps_globals.names_size = hmp_maps_globals.names_capacity = 0;
	hmp_maps_globals.scan_t = hmp_maps_globals.scan_both = 0;
	n = count_root(0) + count_root(1) + (roots_used() > 2 ? count_root(2) : 0);
	if (n > MAXIMUM_FOLDER_MAPS) n = MAXIMUM_FOLDER_MAPS;
#if defined(OXBOX_CROSSPLAY)
	hmp_links_scan_begin();
#endif
	if (n && (hmp_maps_globals.maps = (struct hmp_map *)oxbox_pages_take((unsigned long)n * sizeof(struct hmp_map))) != NULL)
	{
		scan_memory_load();
		MEMORY_STEP("scan: table allocated");
		scan_root(0, n);
		scan_root(1, n);
		if (roots_used() > 2) scan_root(2, n);
		listed = GetTickCount() - start;
		/* each pack's order.txt (the game's folder's first) */
		for (i = 0; i < hmp_maps_globals.map_count; i++)
		{
			struct hmp_map *map = &hmp_maps_globals.maps[i];
			char top[32];
			if (map->mark || !in_pack(i)) continue;
			for (j = 0; MAP_KEY(i)[j + 1] != '/' && j < 31; j++) top[j] = MAP_KEY(i)[j + 1];
			top[j] = 0;
			hmp_maps_globals.pack_key = MAP_KEY(i);
			hmp_maps_globals.pack_position = 0;
			read_lines(top_path(hmp_maps_globals.picture_path, 0, top, "order.txt"), pack_line);
			read_lines(top_path(hmp_maps_globals.picture_path, 1, top, "order.txt"), pack_line);
			if (roots_used() > 2) read_lines(top_path(hmp_maps_globals.picture_path, 2, top, "order.txt"), pack_line);
			for (j = i; j < hmp_maps_globals.map_count; j++)
				if (!top_compare(MAP_KEY(j) + 1, MAP_KEY(i) + 1)) hmp_maps_globals.maps[j].mark = 1;
		}
		/* in list order (insertion sort) */
		for (i = 1; i < hmp_maps_globals.map_count; i++)
		{
			struct hmp_map t = hmp_maps_globals.maps[i];
			for (j = i - 1; j >= 0 && map_compare(&hmp_maps_globals.maps[j], &t) > 0; j--) hmp_maps_globals.maps[j + 1] = hmp_maps_globals.maps[j];
			hmp_maps_globals.maps[j + 1] = t;
		}
		for (i = 0; i < hmp_maps_globals.map_count; i++) if (hmp_maps_globals.maps[i].root == 1) hmp_maps_globals.scan_t++;
		/* a map in both folders (side by side now): one entry */
		for (i = j = 0; i < hmp_maps_globals.map_count; i++)
		{
			if (j && !ieq(MAP_KEY(j - 1), MAP_KEY(i)))
			{
				struct hmp_map *kept = &hmp_maps_globals.maps[j - 1];
				if (newer(&hmp_maps_globals.maps[i], kept)) *kept = hmp_maps_globals.maps[i];
				kept->both = 1;
				hmp_maps_globals.scan_both++;
				continue;
			}
			if (j != i) hmp_maps_globals.maps[j] = hmp_maps_globals.maps[i];
			j++;
		}
		hmp_maps_globals.map_count = j;
		/* a copy map sharing chose earlier stays chosen (Halo may have it cached) */
		for (i = 0; i < hmp_maps_globals.map_count; i++)
		{
			hmp_maps_globals.maps[i].mark = 0;
			if (!hmp_maps_globals.maps[i].both || !old_maps) continue;
			for (j = 0; j < old_count; j++)
			{
				if (old_maps[j].pinned && !ieq(old_names + old_maps[j].key, MAP_KEY(i)))
				{
					if (set_root(i, old_maps[j].root)) hmp_maps_globals.maps[i].pinned = 1;
					break;
				}
			}
		}
	}
#if defined(OXBOX_CROSSPLAY)
	for (i = 0; i < hmp_maps_globals.map_count; i++) hmp_links_scan_map(i, hmp_maps_globals.maps[i].key);
	hmp_links_scan_end(hmp_maps_globals.map_count);
#endif
	MEMORY_STEP("scan: folders listed, sorted");
	misses = scan_memory_misses;
	scan_memory_save();
	MEMORY_STEP("scan: memory saved");
	oxbox_pages_free(old_maps);
	oxbox_pages_free(old_names);
	/* (the list is the menus': during a game it's built when the menus come back) */
	if (hmp_menus_running())
	{
		hmp_browse_scan(hmp_maps_globals.map_count);
		MEMORY_STEP("scan: browser");
		build_list();
		MEMORY_STEP("scan: list built");
	}
	else if (hmp_maps_globals.table)
	{
		oxbox_pages_free(hmp_maps_globals.table);
		hmp_maps_globals.table = NULL;
		hmp_maps_globals.table_count = hmp_maps_globals.table_capacity = 0;
	}
	for (i = 0; i < HMP_STOCK_LEVELS; i++) hmp_stats_seen(hmp_maps_stock_name(i));
	for (i = 0; i < hmp_maps_globals.map_count; i++) hmp_stats_seen(MAP_KEY(i));
	MEMORY_STEP("scan: stats");
	hmp_log("maps: %d folder maps (%d visiting, %d both), %d KB names, %d ms (folders %d, %d headers)",
		hmp_maps_globals.map_count, hmp_maps_globals.scan_t, hmp_maps_globals.scan_both,
		(hmp_maps_globals.names_capacity + 1023) / 1024, GetTickCount() - start, listed, misses);
#if defined(HALO_XBOX_TARGET)
	oxbox_boot_step = step_before;
	oxbox_boot_detail = NULL;
#endif
}

static void scan_if_needed(void)
{
	if (!hmp_maps_globals.scanned) hmp_maps_scan();
	else if (!hmp_maps_globals.table) build_list();   /* (freed while a game ran) */
}

long hmp_maps_count(void) { return hmp_maps_globals.map_count; }
/* (v1.282) a map as the browser's tags file knows it: its key and its .map's last write (hmp_browse.c) */
unsigned long hmp_maps_identity(long i)
{
	struct hmp_map const *m = &hmp_maps_globals.maps[i];
	return scan_key_hash(MAP_KEY(i)) ^ m->map_time_low ^ (m->map_time_high << 7) ^ (m->info_file == NONE ? 0x9E3779B9ul : 0);
}
char const *hmp_maps_key(long i) { return i >= 0 && i < hmp_maps_globals.map_count ? MAP_KEY(i) : NULL; }
/* (v1.233) whether map i's folder has a showcase.txt, as the scan listed it (the showcase opened each map's: 881 opens held
the menu up 4 seconds after the intro) */
boolean hmp_maps_shots(long i) { return i >= 0 && i < hmp_maps_globals.map_count && hmp_maps_globals.maps[i].shots; }
char const *hmp_maps_stock_level(long k)
{
	return k < 0 || k >= HMP_STOCK_LEVELS ? NULL : hmp_maps_globals.stock_levels[k] ? hmp_maps_globals.stock_levels[k] : default_stock_levels[k];
}
char **hmp_maps_table(void) { return hmp_maps_globals.table; }
long hmp_maps_table_count(void) { return hmp_maps_globals.table_count; }
void hmp_maps_table_set_count(long count) { hmp_maps_globals.table_count = count; }
long hmp_maps_table_capacity(void) { return hmp_maps_globals.table_capacity; }
long hmp_maps_visible_position(short card) { return card >= 0 && card < 3 ? hmp_maps_globals.visible_position[card] : NONE; }

/* (the installer's map library puts its maps in maps\Library\, where a map copied by hand is in maps\: "+Library/X" and
"+X" are the same map, so a game's map is found either way) */
#define LIBRARY_KEY "+Library/"

/* a map was fetched ahead during a level (map prefetch, hmp_share.c): the list is made again when a map isn't found (the
switch looking for the next level), not after each fetch (a scan reads every folder: seconds) */
int hmp_maps_rescan_pending;

long hmp_maps_find(char const *name)
{
	long i, n = sizeof(LIBRARY_KEY) - 1;
	char other[48];
	int pass;
	if (!name || name[0] != '+') return NONE;
	if (!hmp_maps_globals.scanned) hmp_maps_scan();
	for (pass = 0; pass < 2; pass++)
	{
		for (i = 0; i < hmp_maps_globals.map_count; i++) if (!ieq(MAP_KEY(i), name)) return i;
		/* (not there: the other place's key, "+Library/X" for "+X" and the other way round) */
		other[0] = 0;
		if (!_strnicmp(name, LIBRARY_KEY, n)) snprintf(other, sizeof(other), "+%s", name + n);
		else if (!strchr(name, '/')) snprintf(other, sizeof(other), LIBRARY_KEY "%s", name + 1);
		for (i = 0; other[0] && i < hmp_maps_globals.map_count; i++) if (!ieq(MAP_KEY(i), other)) return i;
		/* (a map fetched ahead may be the one looked for: the list made again, once) */
		if (pass || !hmp_maps_rescan_pending) break;
		hmp_maps_rescan_pending = 0;
		hmp_maps_scan();
	}
	return NONE;
}

long hmp_maps_entry(char const *s)
{
	long k;
	if (!s) return NONE;
	if (s >= hmp_maps_globals.names && s < hmp_maps_globals.names + hmp_maps_globals.names_size)
	{
		long i, offset = (long)(s - hmp_maps_globals.names);
		for (i = 0; i < hmp_maps_globals.map_count; i++) if (hmp_maps_globals.maps[i].key == offset) return HMP_STOCK_LEVELS + i;
	}
	for (k = 0; k < HMP_STOCK_LEVELS; k++) if (s == hmp_maps_globals.stock_levels[k]) return k;
	return NONE;
}

long hmp_maps_read_info(long i, unsigned char *buffer, long size)
{
	unsigned long got = 0;
	HANDLE file;
	if (i < 0 || i >= hmp_maps_globals.map_count || hmp_maps_globals.maps[i].info_file == NONE) return 0;
	folder_path(hmp_maps_globals.info_path, i, map_string(hmp_maps_globals.maps[i].info_file));
	file = open_read(hmp_maps_globals.info_path);
	if (file == INVALID_FILE) return 0;
	if (!ReadFile(file, buffer, (unsigned long)size, &got, NULL)) got = 0;
	CloseHandle(file);
	return (long)got;
}

/* oxbox: a folder map's info .txt says "Gametypes: <text>" in place of any line it had (game_engine.c: the map
turned out not to have what the chosen gametype needs, so the map browser stops it next time: hmp_browse.c). Written
beside as .new, checked, swapped in; UTF-16 stays UTF-16. Nothing when the map has no info .txt (its first line is
the map's name) or it's over 8 KB. FALSE when it wasn't written */
boolean hmp_maps_note_gametypes(char const *level_name, char const *text)
{
	enum { IN_SIZE = 8192, OUT_SIZE = 8192 + 512 };
	static char const name[] = "gametypes:";
	unsigned char *in, *out;
	boolean result = FALSE;
	char path[310];
	long i = hmp_maps_find(level_name), got, n = 0, at, unit, k;
	unsigned long put = 0;
	HANDLE file;
	if (i == NONE || !(in = (unsigned char *)LocalAlloc(0, IN_SIZE + OUT_SIZE))) return FALSE;   /* (only for this) */
	out = in + IN_SIZE;
	if ((got = hmp_maps_read_info(i, in, IN_SIZE)) <= 0 || got >= IN_SIZE) { LocalFree(in); return FALSE; }
	unit = got >= 2 && in[0] == 0xff && in[1] == 0xfe ? 2 : 1;
	at = unit == 2 ? 2 : got >= 3 && in[0] == 0xef && in[1] == 0xbb && in[2] == 0xbf ? 3 : 0;
	memcpy(out, in, at);
	n = at;
	while (at < got)
	{
		long end = at, s = at;
		while (end < got && in[end] != '\n') end += unit;
		end = end < got ? end + unit : got;            /* (the line with its newline) */
		while (s < end && (in[s] == ' ' || in[s] == '\t') && (unit == 1 || !in[s + 1])) s += unit;
		for (k = 0; name[k] && s + k * unit < end && lower(in[s + k * unit]) == name[k] && (unit == 1 || !in[s + k * unit + 1]); k++) ;
		if (name[k])
		{
			memcpy(out + n, in + at, end - at);
			n += end - at;
		}
		at = end;
	}
	if (n > (unit == 2 ? 2 : 0) && out[n - unit] != '\n')
	{
		out[n] = '\r'; if (unit == 2) out[n + 1] = 0; n += unit;
		out[n] = '\n'; if (unit == 2) out[n + 1] = 0; n += unit;
	}
	{
		char line[128], *p = line;
		char const *q = "Gametypes: ";
		while (*q) *p++ = *q++;
		for (q = text; *q && p < line + sizeof(line) - 3; ) *p++ = *q++;
		*p++ = '\r'; *p++ = '\n'; *p = 0;
		for (p = line; *p; p++) { out[n++] = (unsigned char)*p; if (unit == 2) out[n++] = 0; }
	}
	strcpy(path, hmp_maps_globals.info_path);       /* (hmp_maps_read_info's) */
	strcat(path, ".new");
	file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file != INVALID_FILE)
	{
		boolean written = WriteFile(file, out, (unsigned long)n, &put, NULL) && put == (unsigned long)n;
		FlushFileBuffers(file);
		CloseHandle(file);
		if (!written) DeleteFileA(path);
		else
		{
			DeleteFileA(hmp_maps_globals.info_path);
			result = MoveFileA(path, hmp_maps_globals.info_path) != 0;
			hmp_browse_forget(i);                   /* (v1.282: its tags read again) */
		}
	}
	LocalFree(in);
	return result;
}

/* a folder and what's in it (depth: how many levels of folders in it go too); TRUE when it's gone */
#define NO_FILE_ATTRIBUTES ((DWORD)0xFFFFFFFF)
static boolean delete_tree(char const *path, long depth)
{
	char pattern[320], item[320];
	WIN32_FIND_DATAA find;
	HANDLE handle;
	if (strlen(path) > 250) return FALSE;
	strcpy(pattern, path);
	strcat(pattern, "\\*");
	handle = FindFirstFileA(pattern, &find);
	if (handle != INVALID_HANDLE_VALUE)
	{
		do
		{
			if (find.cFileName[0] == '.' && (!find.cFileName[1] || (find.cFileName[1] == '.' && !find.cFileName[2]))) continue;
			if (strlen(find.cFileName) > 60) continue;
			strcpy(item, path);
			strcat(item, "\\");
			strcat(item, find.cFileName);
			if (find.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (depth > 0) delete_tree(item, depth - 1); }
			else
			{
				SetFileAttributesA(item, FILE_ATTRIBUTE_NORMAL);
				if (!DeleteFileA(item)) hmp_log("maps: couldn't delete %s (error %d)", item, (int)GetLastError());
			}
		} while (FindNextFileA(handle, &find));
		CloseHandle(handle);
	}
	if (RemoveDirectoryA(path) || GetFileAttributesA(path) == NO_FILE_ATTRIBUTES) return TRUE;
	hmp_log("maps: couldn't remove the folder %s (error %d)", path, (int)GetLastError());
	return FALSE;
}

/* whether a folder has a folder in it (a pack: a map still in it) */
static boolean has_folder(char const *path)
{
	char pattern[320];
	WIN32_FIND_DATAA find;
	HANDLE handle;
	boolean found = FALSE;
	strcpy(pattern, path);
	strcat(pattern, "\\*");
	handle = FindFirstFileA(pattern, &find);
	if (handle == INVALID_HANDLE_VALUE) return FALSE;
	do if ((find.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && find.cFileName[0] != '.') found = TRUE;
	while (!found && FindNextFileA(handle, &find));
	CloseHandle(handle);
	return found;
}

/* the pack's shared file a .map draws on (docs/shared_maps.md): its name in name[32]; "" for none */
static void map_pack_shared(char const *path, char *name)
{
	unsigned char header[0x728];
	unsigned long got = 0;
	HANDLE file = CreateFileA(path, GENERIC_READ, 1 /* FILE_SHARE_READ */, NULL, OPEN_EXISTING, 0, NULL);
	name[0] = 0;
	if (file == INVALID_HANDLE_VALUE) return;
	if (!ReadFile(file, header, sizeof header, &got, NULL)) got = 0;
	CloseHandle(file);
	if (got == sizeof header && *(unsigned long *)(header + 0x700) == 'shrd' && memchr(header + 0x708, 0, 32))
		strcpy(name, (char const *)header + 0x708);
}

/* a map that drew on the pack's shared file `name` has gone (key: where it was): the file goes too once no map in the list
draws on it, from the folder above that map's in either maps folder. Never the stock one: the installer's, for every map.
The list is as it is now: hmp_maps_scan first */
void hmp_maps_shared_release(char const *name, char const *key)
{
	char path[310], other[32];
	char const *k;
	long i;
	short root;
	if (!name || !name[0] || !ieq(name, "stock") || !key || key[0] != '+' || strchr(name, '\\') || strchr(name, '/') || strstr(name, "..")) return;
	k = strchr(key, '/');
	for (i = 0; i < hmp_maps_globals.map_count; i++)
	{
		/* (v1.329: only maps beside it can draw on it, a pack's or the loose ones: opening every map's header took
		seconds with ~800 maps) */
		if (k ? !in_pack(i) || top_compare(MAP_KEY(i) + 1, key + 1) : in_pack(i)) continue;
		map_path(path, &hmp_maps_globals.maps[i]);
		map_pack_shared(path, other);
		if (!ieq(other, name)) return;
	}
	for (root = 0; root < roots_used(); root++)
	{
		char *q = scpy(path, root_path(root));
		if (k)
		{
			memcpy(q, key + 1, k - key - 1);
			q += k - key - 1;
			*q++ = '\\';
		}
		scpy(scpy(q, name), ".shared");
		if (GetFileAttributesA(path) != NO_FILE_ATTRIBUTES && DeleteFileA(path))
			hmp_log("maps: deleted %s (no map draws on it now)", path);
	}
}

/* (v1.329) folder map i, deleted from every maps folder, out of the list as a scan would leave it, without the scan
(listing ~800 folders took 7 s, twice a delete): its entry gone, the link index's entries for it gone, the menus'
list built again */
static void forget_deleted(long i)
{
	if (i < 0 || i >= hmp_maps_globals.map_count)
		return;
	previews_forget(NONE);
	info_forget(NONE);
	memmove(&hmp_maps_globals.maps[i], &hmp_maps_globals.maps[i + 1],
		(size_t)(hmp_maps_globals.map_count - i - 1) * sizeof(struct hmp_map));
	hmp_maps_globals.map_count--;
#if defined(OXBOX_CROSSPLAY)
	{
		void hmp_links_map_removed(long map_index);

		hmp_links_map_removed(i);
	}
#endif
	if (hmp_menus_running())
	{
		hmp_browse_scan(hmp_maps_globals.map_count);
		build_list();
	}
}

/* oxbox: the map browser's Delete (hmp_browse.c): folder map key ("+folder", "+pack/folder") gone from both maps
folders, with its .hmp_prev copy (map sharing's), out of Halo's map cache; a pack with no map left goes too.
The list after it is as a scan would make it (v1.329: without one when every copy went). TRUE when no copy is left */
boolean hmp_maps_delete(char const *key)
{
	extern boolean cache_files_forget_cached_map(char const *map_name);
	char folder[310];
	char const *k;
	short root;
	boolean gone = TRUE;
	size_t length = key ? strlen(key) : 0;
	char shared_names[MAPS_ROOTS][32], own_key[MAXIMUM_FOLDER_NAME + 2];
	/* (a map's own folder, never a maps folder itself or a pack: "+x" at least, no empty part, no "..") */
	if (length < 2 || length > 200 || key[0] != '+' || key[1] == '/' || key[length - 1] == '/' || strstr(key, "//") ||
		strstr(key, "..") || strchr(key, '\\') || hmp_maps_find(key) == NONE)
	{
		hmp_log("maps: %s isn't a folder map this console has: not deleted", key ? key : "(none)");
		return FALSE;
	}
	/* (the copy found: "+X" may be a library map's "+Library/X", hmp_maps_find) */
	scpy(own_key, MAP_KEY(hmp_maps_find(key)));
	key = own_key;
	cache_files_forget_cached_map(key);              /* (first: a precache may hold the map open) */
	/* (what its copies draw on, before they go) */
	for (root = 0; root < MAPS_ROOTS; root++) shared_names[root][0] = 0;
	for (root = 0; root < roots_used(); root++)
	{
		if (hmp_maps_map_path(hmp_maps_find(key), root, folder, sizeof folder))
			map_pack_shared(folder, shared_names[root]);
	}
	for (root = 0; root < roots_used(); root++)
	{
		char *p = key_path(folder, root, key, "");
		p[-1] = 0;                                   /* (without the last backslash) */
		if (GetFileAttributesA(folder) != NO_FILE_ATTRIBUTES)
		{
			if (delete_tree(folder, 2)) hmp_log("maps: deleted %s", folder);
			else { gone = FALSE; hmp_log("maps: couldn't delete all of %s", folder); }
		}
		strcpy(p - 1, ".hmp_prev");
		if (GetFileAttributesA(folder) != NO_FILE_ATTRIBUTES) delete_tree(folder, 2);
		if ((k = strchr(key, '/')) != NULL)          /* a pack's map: the pack too, when no map is left in it */
		{
			char *q = scpy(folder, root_path(root));
			memcpy(q, key + 1, k - key - 1);
			q[k - key - 1] = 0;
			if (GetFileAttributesA(folder) != NO_FILE_ATTRIBUTES && !has_folder(folder) && delete_tree(folder, 0))
				hmp_log("maps: deleted the pack %s (no maps left in it)", folder);
		}
	}
	cache_files_forget_cached_map(key);
	if (gone)
		forget_deleted(hmp_maps_find(key));
	else
		hmp_maps_scan();
	if (shared_names[0][0] || shared_names[1][0] || shared_names[2][0])
	{
		for (root = 0; root < MAPS_ROOTS; root++)
			hmp_maps_shared_release(shared_names[root], key);
	}
	return gone;
}

boolean hmp_maps_same_pack(char const *a, char const *b)
{
	long x = hmp_maps_entry(a), y = hmp_maps_entry(b);
	if (x == NONE || y == NONE) return FALSE;
	if (x < HMP_STOCK_LEVELS || y < HMP_STOCK_LEVELS) return x < HMP_STOCK_LEVELS && y < HMP_STOCK_LEVELS;
	x -= HMP_STOCK_LEVELS;
	y -= HMP_STOCK_LEVELS;
	if (in_pack(x) != in_pack(y)) return FALSE;
	return !in_pack(x) || !top_compare(MAP_KEY(x) + 1, MAP_KEY(y) + 1);
}

wchar_t const *hmp_maps_title(char const *level_name)
{
	long i = hmp_maps_find(level_name);
	struct hmp_info *info = info_get(i);
	return info ? info->name : NULL;
}

/* A level name a script asks for (map_name) as a folder map's key, when it names one (TRUE, the key in `out`):
- "+./folder": the folder map beside `current` (in its pack; a loose one's: a loose one), as Halo Map Porter names a
  split level's pieces (its opening cutscene, the level, its closing cutscene) without knowing the folders' names here;
- a plain name ("lumoria_b", "levels\\x\\lumoria_b"): a folder map whose folder or .map is that name, in `current`'s
  pack first, as a campaign's maps name the next one (a Custom Edition campaign's map_name). */
boolean hmp_maps_resolve(char const *name, char const *current, char *out, long size)
{
	char key[300];
	char const *leaf, *slash;
	long i, best = NONE, prefix = 0;
	if (!name || !out || size < 2) return FALSE;
	if (!hmp_maps_globals.scanned) hmp_maps_scan();
	/* the current map's pack: "+pack/" (or "+" for a loose map) */
	if (current && current[0] == '+')
	{
		slash = strrchr(current, '/');
		prefix = slash ? (long)(slash - current) + 1 : 1;
		if (prefix >= (long)sizeof(key) - 2) prefix = 1;
	}
	if (name[0] == '+' && name[1] == '.' && name[2] == '/')
	{
		if (prefix && (long)strlen(name + 3) + prefix < (long)sizeof(key))
		{
			memcpy(key, current, (size_t)prefix);
			strcpy(key + prefix, name + 3);
			i = hmp_maps_find(key);
			if (i != NONE && (long)strlen(MAP_KEY(i)) < size)
			{
				strcpy(out, MAP_KEY(i));
				return TRUE;
			}
		}
		/* (not beside it, or the current map isn't a folder map (a stock level's file stood in for): any folder
		map with that folder's name) */
		leaf = name + 3;
	}
	else
	{
		if (name[0] == '+') return FALSE;
		leaf = strrchr(name, '\\');
		leaf = leaf ? leaf + 1 : name;
	}
	if (!leaf[0]) return FALSE;
	for (i = 0; i < hmp_maps_globals.map_count; i++)
	{
		char const *k = MAP_KEY(i), *kl = strrchr(k, '/'), *file = map_string(hmp_maps_globals.maps[i].map_file), *fl;
		char stem[128];
		long n;
		boolean match;
		kl = kl ? kl + 1 : k + 1;
		fl = strrchr(file, '\\');
		fl = fl ? fl + 1 : file;
		for (n = 0; fl[n] && fl[n] != '.' && n < (long)sizeof(stem) - 1; n++) stem[n] = fl[n];
		stem[n] = 0;
		match = !ieq(kl, leaf) || !ieq(stem, leaf);
		if (!match) continue;
		if (best == NONE) best = i;
		if (prefix && !strncmp(k, current, (size_t)prefix) && (prefix == 1 ? !strchr(k + 1, '/') : TRUE)) { best = i; break; }
	}
	if (best == NONE || (long)strlen(MAP_KEY(best)) >= size) return FALSE;
	strcpy(out, MAP_KEY(best));
	return TRUE;
}

boolean hmp_map_file_path(char const *level_name, char *path, long size)
{
	long i;
	char buffer[300];
	if (!level_name || level_name[0] != '+') return FALSE;
	i = hmp_maps_find(level_name);
	if (i == NONE) buffer[0] = 0;          /* (a folder map this console hasn't: no file) */
	else map_path(buffer, &hmp_maps_globals.maps[i]);
	if ((long)strlen(buffer) >= size) buffer[0] = 0;
	strcpy(path, buffer);
	if (!path[0]) strcpy(path, "d:\\maps\\+missing+.map");   /* (a path no file has) */
	return TRUE;
}

/* file in folder map level_name's own folder: beside its .map, or beside its map.link for a pack's map played in place
(never the pack's maps folder: it's left as it is, and all its maps would share the one file). FALSE for no such map */
boolean hmp_map_folder_file(char const *level_name, char const *file, char *path, long size)
{
	long i;
	char buffer[300];
	if (!level_name || level_name[0] != '+' || (i = hmp_maps_find(level_name)) == NONE) return FALSE;
	folder_path(buffer, i, file);
	if ((long)strlen(buffer) >= size) return FALSE;
	strcpy(path, buffer);
	return TRUE;
}

char const *hmp_maps_file(long i, short which)
{
	struct hmp_map *map;
	if (i < 0 || i >= hmp_maps_globals.map_count) return NULL;
	map = &hmp_maps_globals.maps[i];
	switch (which)
	{
	case 0:
		/* (a map.link's .map is sent under its own file name) */
		if (map->linked && strrchr(map_string(map->map_file), '\\')) return strrchr(map_string(map->map_file), '\\') + 1;
		return map_string(map->map_file);
	case 1: return map->info_file != NONE ? map_string(map->info_file) : NULL;
	case 2: return map->picture ? "preview.bin" : NULL;
	case 3: return map->series ? "series.bin" : NULL;
	default: return "showcase.txt";        /* (map sharing sends it when the folder has one) */
	}
}
/* where a folder's map.link points ("pack/map" in maps folder root): map sharing sends that .map. FALSE = no link */
boolean hmp_maps_link_path(short root, char const *folder, char *path, long size)
{
	char buffer[300], target[MAXIMUM_LINK_PATH], key[64];
	if (strlen(folder) > sizeof(key) - 2) return FALSE;
	key[0] = '+';
	scpy(key + 1, folder);
	key_path(buffer, root, key, "map.link");
	if (!link_read(buffer, target) || (long)strlen(target) >= size) return FALSE;
	strcpy(path, target);
	return TRUE;
}

short hmp_maps_root(long i) { return i >= 0 && i < hmp_maps_globals.map_count ? hmp_maps_globals.maps[i].root : 0; }
boolean hmp_maps_both(long i) { return i >= 0 && i < hmp_maps_globals.map_count && hmp_maps_globals.maps[i].both; }

boolean hmp_maps_map_path(long i, short root, char *path, long size)
{
	struct hmp_map copy;
	char buffer[300];
	long names_size = hmp_maps_globals.names_size;
	if (i < 0 || i >= hmp_maps_globals.map_count) return FALSE;
	if (root == NONE || root == hmp_maps_globals.maps[i].root)
	{
		map_path(buffer, &hmp_maps_globals.maps[i]);
	}
	else
	{
		copy = hmp_maps_globals.maps[i];
		copy.root = (char)root;
		if (!list_folder(&copy)) { hmp_maps_globals.names_size = names_size; return FALSE; }
		map_path(buffer, &copy);
		hmp_maps_globals.names_size = names_size;    /* (the names just looked at aren't kept) */
	}
	if ((long)strlen(buffer) >= size) return FALSE;
	strcpy(path, buffer);
	return TRUE;
}

boolean hmp_maps_use_root(long i, short root)
{
	if (i < 0 || i >= hmp_maps_globals.map_count || !set_root(i, root)) return FALSE;
	hmp_maps_globals.maps[i].pinned = 1;
	return TRUE;
}

/* the version of the copy in use ("Version:" in its info .txt; 0: none) */
unsigned long hmp_maps_version(long i)
{
	return i >= 0 && i < hmp_maps_globals.map_count ? copy_version(&hmp_maps_globals.maps[i]) : 0;
}

/* the game left: no copy stays chosen by map sharing (the next hmp_maps_scan picks the newer again). each(key) for each
   that was; how many */
/* (v1.329) how many maps hmp_maps_unpin_all last let go of had a copy in another maps folder too: only those need a
scan to give way to the newer copy again */
long hmp_maps_unpinned_both;

long hmp_maps_unpin_all(void (*each)(char const *key))
{
	long i, n = 0;
	hmp_maps_unpinned_both = 0;
	for (i = 0; i < hmp_maps_globals.map_count; i++)
	{
		if (!hmp_maps_globals.maps[i].pinned) continue;
		hmp_maps_globals.maps[i].pinned = 0;
		if (hmp_maps_globals.maps[i].both) hmp_maps_unpinned_both++;
		if (each) each(MAP_KEY(i));
		n++;
	}
	return n;
}

void hmp_menu_memory_release(void)
{
	long before = (hmp_maps_globals.menu ? (long)sizeof(struct hmp_menu_memory) : 0) + hmp_maps_globals.table_capacity * 4;
	oxbox_pages_free(hmp_maps_globals.menu);
	hmp_maps_globals.menu = NULL;
	oxbox_pages_free(hmp_maps_globals.table);
	hmp_maps_globals.table = NULL;
	hmp_maps_globals.table_count = hmp_maps_globals.table_capacity = 0;
	hmp_browse_scan(NONE);                      /* (the browser's tables too) */
	previews_forget(NONE);
#if defined(OXBOX_NET_P2P)
	hmp_online_release();                       /* (and ONLINE PLAY's games list's listed games) */
#endif
	if (before) hmp_log("maps: the menus' memory freed (%d KB of map list and text)", (before + 1023) / 1024);
}

/* the main menu's words OpenCE changes (hmp_game.c): GAME DEMOS shown as OPTIONS, SETTINGS as PROFILES (pictures
made from ui.map's letters by pictures.c, kept in the XBE's file past what the loader loads: xbox/oxbox_entry.c
oxbox_picture_read). TRUE when this bitmap is one of them, read */
static boolean menu_word_read(struct bitmap_data *bitmap, unsigned char *buffer, long size)
{
	extern int oxbox_picture_read(long index, void *buffer, unsigned long size);
	extern int oxbox_xbe_menu_header_read(int which, void *buffer, unsigned long size);
	char const *name;
	long word, frame;
	/* (port/oxbox/oxbox_menus.c's headers, VEHICLE OPTIONS and OPTIONS: its bitmaps, from the XBE's file) */
	if (bitmap->width == 512 && bitmap->height == 64 && bitmap->format == 15 && size == 32768 &&
		bitmap->tag_index != NONE)
	{
		name = tag_get_name(bitmap->tag_index);
		if (!csstrcasecmp(name, "h1u\\vehicle_options_header"))
			return oxbox_xbe_menu_header_read(0, buffer, (unsigned long)size) != 0;
		if (!csstrcasecmp(name, "h1u\\options_header"))
			return oxbox_xbe_menu_header_read(1, buffer, (unsigned long)size) != 0;
		if (!csstrcasecmp(name, "h1u\\select_campaign_header"))
			return oxbox_xbe_menu_header_read(2, buffer, (unsigned long)size) != 0;
	}
	if (bitmap->width != 256 || bitmap->height != 64 || bitmap->format != 15 /* DXT3 */ || size != 16384 ||
		bitmap->tag_index == NONE) return FALSE;
	name = tag_get_name(bitmap->tag_index);
	if (!csstrcasecmp(name, "ui\\shell\\main_menu\\menu_game_demos")) word = 0;
	else if (!csstrcasecmp(name, "ui\\shell\\main_menu\\menu_settings")) word = 1;
	else return FALSE;
	frame = bitmap == bitmap_group_get_bitmap_from_sequence(bitmap->tag_index, 0, 1) ? 1 : 0;
	/* (from the XBE's file, straight into the texture: not kept in memory. Unreadable: Halo's own word) */
	return oxbox_picture_read(word * 2 + frame, buffer, (unsigned long)size) != 0;
}

boolean hmp_texture_read(struct bitmap_data *bitmap, void *buffer, long size)
{
	long i = bitmap->tag_index & 0xffff, k;
	unsigned long got = 0;
	HANDLE file = INVALID_FILE;
	if ((bitmap->tag_index & 0xffff0000) != FAKE_TAG) return menu_word_read(bitmap, (unsigned char *)buffer, size);
#if defined(OXBOX_NET_P2P)
	if (hmp_online_picture_read(i, buffer, size)) return TRUE;   /* (ONLINE GAMES: 0xfe00) */
#endif
	if (i >= FAKE_ICON_BASE)
	{
		if (!hmp_browse_icon_read(i - FAKE_ICON_BASE, buffer, size)) memset(buffer, 0, size);
		return TRUE;
	}
	if (size > PREVIEW_SIZE) size = PREVIEW_SIZE;
	if (i >= FAKE_HOST_BASE)
	{
		/* (a host's picture, in its missing name's slot) */
		file = open_read(HOST_PICTURES_PATH);
		if (file != INVALID_FILE) SetFilePointer(file, (i - FAKE_HOST_BASE) * PREVIEW_SIZE, NULL, FILE_BEGIN);
	}
	else if (i >= FAKE_LIBRARY_BASE)
	{
		/* (the library's picture n: the pictures file's 12-byte header, then 16 KB each) */
		file = open_read(LIBRARY_PICTURES_PATH);
		if (file != INVALID_FILE) SetFilePointer(file, 12 + (i - FAKE_LIBRARY_BASE) * PREVIEW_SIZE, NULL, FILE_BEGIN);
	}
	else if (i < hmp_maps_globals.map_count)
	{
		folder_path(hmp_maps_globals.picture_path, i, "preview.bin");
		file = open_read(hmp_maps_globals.picture_path);
	}
	if (file != INVALID_FILE)
	{
		if (!ReadFile(file, buffer, (unsigned long)size, &got, NULL)) got = 0;
		CloseHandle(file);
	}
	if (i >= FAKE_LIBRARY_BASE) i = NONE;
	for (k = (long)got; k < size; k++) ((unsigned char *)buffer)[k] = 0;   /* (unreadable: black) */
	if (got == PREVIEW_SIZE && i != NONE && hmp_maps_globals.maps[i].series) stamp_series(i, (unsigned char *)buffer);
	return TRUE;
}

/* ---------- public code: OpenCE's hooks for the menus' maps (custom_edition_maps.h) */

char **custom_edition_maps_level_list(char **xbox_levels, short xbox_level_count, short *level_count)
{
	long k;
	for (k = 0; k < HMP_STOCK_LEVELS && k < xbox_level_count; k++) hmp_maps_globals.stock_levels[k] = xbox_levels[k];
	scan_if_needed();
	if (!hmp_maps_globals.table)
	{
		*level_count = xbox_level_count;
		return xbox_levels;
	}
	*level_count = (short)hmp_maps_globals.table_count;
	return hmp_maps_globals.table;
}

void custom_edition_maps_look_again(void)
{
	/* (the folders are read once, and again after a download: hmp_share.c) */
	scan_if_needed();
}

short custom_edition_maps_level_display_index(short position)
{
	long entry = position >= 0 && position < hmp_maps_globals.table_count ? hmp_maps_entry(hmp_maps_globals.table[position]) : NONE;
	return entry == NONE ? position : entry < HMP_STOCK_LEVELS ? (short)entry : (short)(HMP_NAME_BASE + entry - HMP_STOCK_LEVELS);
}

/* the map list's three cards: card `card` shows list position `position`: its name, picture and description */
void hmp_maps_list_item(short card, long position, short *name, short *frame, short *description)
{
	long entry = position >= 0 && position < hmp_maps_globals.table_count ? hmp_maps_entry(hmp_maps_globals.table[position]) : NONE;
	if (card == 0)
	{
		long k;
		for (k = 0; k < 3; k++) hmp_maps_globals.visible_entry[k] = hmp_maps_globals.visible_position[k] = NONE;
	}
	if (card < 0 || card >= 3 || entry == NONE) return;
	hmp_maps_globals.visible_entry[card] = entry;
	hmp_maps_globals.visible_position[card] = position;
	if (entry < HMP_STOCK_LEVELS)                /* a stock map, wherever order.txt put it */
	{
		*name = (short)entry;
		*frame = (short)entry;
		*description = (short)(HMP_STOCK_DESCRIPTION_BASE + entry);
	}
	else
	{
		*name = (short)(HMP_WRAPPED_NAME_BASE + entry - HMP_STOCK_LEVELS);
		*frame = (short)picture_frame(entry - HMP_STOCK_LEVELS);
		*description = (short)(HMP_DESCRIPTION_BASE + entry - HMP_STOCK_LEVELS);
	}
}

/* a map this console hasn't got: a game in the system link browser, or the lobby before the map arrives. Its name is
the key's last folder ("+pack/folder" -> "folder"), kept in a small ring so the browser's games each keep theirs */
static struct
{
	char key[48];
	wchar_t name[32];
} missing_names[HMP_MISSING_NAMES];
static long missing_names_next;

static void key_folder_name(char const *key, wchar_t *name, long size)
{
	char const *start = key, *p;
	long k;
	if (*start == '+') start++;
	for (p = start; *p; p++) if (*p == '/' || *p == '\\') start = p + 1;
	for (k = 0; start[k] && k < size - 1; k++) name[k] = (wchar_t)(unsigned char)start[k];
	name[k] = 0;
}

static short missing_name_index(char const *key)
{
	long i;
	for (i = 0; i < HMP_MISSING_NAMES; i++)
		if (missing_names[i].key[0] && !csstrncmp(missing_names[i].key, key, sizeof(missing_names[i].key) - 1))
			return (short)(HMP_MISSING_NAME_BASE + i);
	i = missing_names_next;
	missing_names_next = (missing_names_next + 1) % HMP_MISSING_NAMES;
	csstrncpy(missing_names[i].key, key, sizeof(missing_names[i].key) - 1);
	missing_names[i].key[sizeof(missing_names[i].key) - 1] = 0;
	key_folder_name(key, missing_names[i].name, NUMBEROF(missing_names[i].name));
	return (short)(HMP_MISSING_NAME_BASE + i);
}

/* a map this console is downloading: its own name (its info .txt's first line, which comes first), shown for it from
then on in place of its folder's (hmp_share.c) */
void hmp_maps_missing_title(char const *key, wchar_t const *title)
{
	short index = missing_name_index(key);
	long i = index - HMP_MISSING_NAME_BASE, k;
	if (!title || !title[0] || i < 0 || i >= HMP_MISSING_NAMES) return;
	for (k = 0; title[k] && k < (long)NUMBEROF(missing_names[i].name) - 1; k++) missing_names[i].name[k] = title[k];
	missing_names[i].name[k] = 0;
}

short custom_edition_maps_display_index(char const *level_name)
{
	long i;
	if (!level_name || level_name[0] != '+') return NONE;
	if (hmp_share_status_active()) return HMP_LIVE_NAME;
	i = hmp_maps_find(level_name);
	if (i != NONE) return (short)(HMP_NAME_BASE + i);
	return missing_name_index(level_name);
}

/* (v1.250) a campaign map the level lists show: not "-name" in its pack's order.txt, nor a later part of a level split
in pieces ("..._part2", "..._part_3", "... part 4": the level before it loads it with map_name; Boxfight's rooms the
same way), unless opence.ini show_campaign_parts = 1 */
extern int oxbox_setting_show_campaign_parts;
static boolean solo_part(long i)
{
	char const *f = map_string(hmp_maps_globals.maps[i].map_file), *p, *leaf = f;
	long n = 0;
	for (p = f; *p; p++) if (*p == '\\' || *p == '/') leaf = p + 1;
	for (p = leaf; *p; p++)
	{
		char const *q;
		if (_strnicmp(p, "part", 4) || p == leaf || (p[-1] != '_' && p[-1] != ' ')) continue;
		q = p + 4;
		if (*q == '_' || *q == ' ') q++;
		for (n = 0; *q >= '0' && *q <= '9'; q++) n = n * 10 + (*q - '0');
		if (n >= 2 && (!*q || *q == '.')) return TRUE;
	}
	return FALSE;
}
static boolean solo_listed(long i)
{
	struct hmp_map const *m = &hmp_maps_globals.maps[i];
	return m->solo && (oxbox_setting_show_campaign_parts || (!m->hidden && !solo_part(i)));
}

/* The folder maps that are campaign maps (their header's scenario type), for the menus' CUSTOM SINGLEPLAYER list
(menu_functions.c): the n-th of them (in the folder maps' order), and whether a display index or level name is one.
Halo Map Porter's campaign levels and their split-off cutscenes are these; multiplayer folder maps stay the
browser's. */
static long solo_map(long n)
{
	long i;
	if (!hmp_maps_globals.scanned) hmp_maps_scan();
	for (i = 0; i < hmp_maps_globals.map_count; i++)
		if (solo_listed(i) && n-- == 0) return i;
	return NONE;
}
static long solo_display(short display_index)
{
	long i = (long)display_index - HMP_NAME_BASE;
	return i >= 0 && i < hmp_maps_globals.map_count && hmp_maps_globals.maps[i].solo ? i : NONE;
}
boolean custom_edition_maps_campaign(short display_index) { return solo_display(display_index) != NONE; }
short custom_edition_maps_campaign_level(short display_index) { return NONE; }
boolean custom_edition_maps_level_campaign(char const *level_name)
{
	long i = hmp_maps_find(level_name);
	return i != NONE && hmp_maps_globals.maps[i].solo;
}
short custom_edition_maps_count(boolean campaign)
{
	long i, n = 0;
	if (!campaign) return 0;
	if (!hmp_maps_globals.scanned) hmp_maps_scan();
	for (i = 0; i < hmp_maps_globals.map_count; i++)
		if (solo_listed(i)) n++;
	return (short)MIN(n, 0x1000);
}
short custom_edition_maps_display_index_of(boolean campaign, short index)
{
	long i = campaign ? solo_map(index) : NONE;
	return i == NONE ? NONE : (short)(HMP_NAME_BASE + i);
}
char const *custom_edition_maps_level_name(short display_index)
{
	long i = solo_display(display_index);
	return i == NONE ? NULL : MAP_KEY(i);
}
wchar_t *custom_edition_maps_name(short display_index) { return hmp_string(NONE, display_index); }
wchar_t *custom_edition_maps_description(short display_index) { return hmp_string(NONE, display_index); }

/* the lobby's map name while a folder map is up: map sharing's status, else its name (or its folder's while this
console hasn't the map) */
static wchar_t *live_name(void);
static wchar_t *coop_string(long k);

wchar_t *hmp_string(long tag_index, short index)
{
	struct hmp_info *info;
	long i;
	if (index < HMP_NAME_BASE) return NULL;
	if (index == HMP_LIVE_NAME) return live_name();
	if (index >= HMP_STOCK_DESCRIPTION_BASE && index < HMP_STOCK_DESCRIPTION_BASE + HMP_STOCK_LEVELS)
	{
		return compose(index - HMP_STOCK_DESCRIPTION_BASE, tag_index != NONE ?
			unicode_string_list_get_string(tag_index, index - HMP_STOCK_DESCRIPTION_BASE) : L"");
	}
#if defined(OXBOX_OFFLINE_SYSTEM_LINK)
	/* (the games list's "Looking for games..." with why none show up: net_status.c) */
	if (index == HMP_NET_STATUS_STRING) return net_status_server_list_message(tag_index);
#endif
	if (index >= HMP_STRING_BASE && index < HMP_STOCK_DESCRIPTION_BASE) return hmp_game_string(index);
	if (index >= HMP_MISSING_NAME_BASE && index < HMP_MISSING_NAME_BASE + HMP_MISSING_NAMES)
		return missing_names[index - HMP_MISSING_NAME_BASE].name;
	if (index >= HMP_CAMPAIGN_STRING_BASE && index < HMP_CAMPAIGN_STRING_BASE + 6)
	{
		struct hmp_menu_memory *menu = menu_memory();
		long k = index - HMP_CAMPAIGN_STRING_BASE;
		return menu ? (k & 1 ? menu->card_text[k >> 1] : menu->card_name[k >> 1]) : NULL;
	}
	if (index >= HMP_COOP_STRING_BASE && index < HMP_COOP_STRING_BASE + 12) return coop_string(index - HMP_COOP_STRING_BASE);
	if (index == HMP_LOBBY_READY_STRING) return (wchar_t *)L"Game ready in:";
	if (index >= 0x7000) return NULL;
	i = index - (index >= HMP_DESCRIPTION_BASE ? HMP_DESCRIPTION_BASE : index >= HMP_WRAPPED_NAME_BASE ? HMP_WRAPPED_NAME_BASE : HMP_NAME_BASE);
	if (!(info = info_get(i))) return NULL;
	if (index >= HMP_DESCRIPTION_BASE) return compose(HMP_STOCK_LEVELS + i, info->description);
	return index >= HMP_WRAPPED_NAME_BASE ? info->wrapped_name : info->name;
}

char const *network_game_current_map_name(void);

static wchar_t *live_name(void)
{
	char const *map = network_game_current_map_name();
	long i, k;
	if (hmp_share_status_active()) return hmp_share_status_text();
	i = map ? hmp_maps_find(map) : NONE;
	if (i != NONE) return hmp_string(NONE, (short)(HMP_NAME_BASE + i));
	(void)k;
	if (map && map[0]) key_folder_name(map, hmp_maps_globals.key_name, NUMBEROF(hmp_maps_globals.key_name));
	else hmp_maps_globals.key_name[0] = 0;
	return hmp_maps_globals.key_name;
}

static char const campaign_levels[] = "a10a30a50b30b40c10c20c40d20d40";   /* (Halo's campaign, in order) */

/* the games list's panel for a co-op game (no game engine: ui_widget_game_data_input_functions.c): its level's name and
picture index (a folder map's, or HMP_COOP_STRING_BASE + Halo's level), or NONE */
short hmp_maps_coop_level(char const *map_name)
{
	char const *leaf = map_name ? tag_name_strip_path(map_name) : "";
	long k;
	if (map_name && map_name[0] == '+') return custom_edition_maps_display_index(map_name);
	for (k = 0; strlen(leaf) == 3 && k < 30; k += 3)
		if (!_strnicmp(leaf, campaign_levels + k, 3)) return (short)(HMP_COOP_STRING_BASE + k / 3);
	return NONE;
}

/* (v1.260) the games list's panel, a map this console hasn't (Halo's unknown picture, or a folder map's missing name):
the map library's picture of it (ONLINE PLAY's catalog: net/oxbox_library.inc; else the index of the last one,
oxbox_menus.c), and only when the library hasn't one, a folder map's from its host (oxbox_menus.c, by way of
oxbox_sdk.c: Llama); else frame as it is */
int oxbox_host_picture(void const *server, char const *map, long slot, int library_unread);
#if defined(OXBOX_CROSSPLAY)
extern int (*oxbox_library_picture)(char const *map, int *changed);
#endif
short hmp_maps_library_frame(char const *map_name, short frame, void const *server)
{
	int changed = 0, p = -3;
	long k, slot = frame - HMP_MISSING_NAME_BASE;
	if (!map_name || (frame != HMP_UNKNOWN_PICTURE && (slot < 0 || slot >= HMP_MISSING_NAMES))) return frame;
#if defined(OXBOX_CROSSPLAY)
	if (oxbox_library_picture) p = oxbox_library_picture(map_name, &changed);
#endif
	/* (a new pictures file: the pictures kept from the old one forgotten) */
	for (k = 0; changed && k < PREVIEW_SLOTS; k++)
		if (hmp_maps_globals.previews[k].map_index >= FAKE_LIBRARY_BASE) previews_forget(hmp_maps_globals.previews[k].map_index);
	if (p >= 0 && p < HMP_LIBRARY_PICTURES) return (short)(HMP_LIBRARY_PICTURE_BASE + p);
	if (frame == HMP_UNKNOWN_PICTURE || p == -2 || !(p = oxbox_host_picture(server, map_name, slot, p == -3))) return frame;
	if (p & 0x10000) return (short)(HMP_LIBRARY_PICTURE_BASE + (p & (HMP_LIBRARY_PICTURES - 1)));   /* (the index's) */
	if (p & 2) previews_forget(FAKE_HOST_BASE + slot);   /* (the slot's picture just got: another map's before) */
	return (short)(HMP_HOST_PICTURE_BASE + slot);
}

/* its texts: Halo's level's name on one line (the level select's has two), "Campaign", "Co-op". (In the lobby's map
name's buffer: the games list and the lobby aren't up together) */
static wchar_t *coop_string(long k)
{
	wchar_t *name = hmp_maps_globals.key_name;
	wchar_t const *s;
	long tag = tag_loaded('ustr', "ui\\shell\\main_menu\\map_list"), n = 0;
	if (k >= 10) return k == 10 ? (wchar_t *)L"Campaign" : (wchar_t *)L"Co-op";
	for (s = tag != NONE ? unicode_string_list_get_string(tag, (short)k) : NULL; s && *s && n < 31; s++)
		if (*s != '\r' && *s != '\n') name[n++] = *s;
		else if (n && name[n - 1] != ' ') name[n++] = ' ';
	name[n] = 0;
	return name;
}

struct bitmap_data *custom_edition_maps_picture(long bitmap_tag_index, short *frame_index)
{
	long i = *frame_index - HMP_NAME_BASE;
#if defined(OXBOX_NET_P2P)
	struct bitmap_data *online_picture = hmp_online_picture(bitmap_tag_index, frame_index);   /* (ONLINE GAMES) */
	if (online_picture) return online_picture;
#endif
	boolean levels;
	if (*frame_index >= HMP_LIBRARY_PICTURE_BASE && *frame_index < HMP_HOST_PICTURE_BASE + HMP_MISSING_NAMES)
	{
		/* (the games list's map this console hasn't: the library's picture, or its host's) */
		i = *frame_index - HMP_LIBRARY_PICTURE_BASE;
		*frame_index = HMP_UNKNOWN_PICTURE;
		return bitmap_tag_index != NONE && !csstrcasecmp(tag_get_name(bitmap_tag_index), LEVEL_PICTURES_TAG_NAME) ?
			preview_bitmap(FAKE_LIBRARY_BASE + i) : NULL;
	}
	if (*frame_index >= HMP_MISSING_NAME_BASE && *frame_index < HMP_MISSING_NAME_BASE + HMP_MISSING_NAMES)
	{
		*frame_index = HMP_UNKNOWN_PICTURE;   /* (v1.260: a map this console hasn't: not a stock map's picture by wrap) */
		return NULL;
	}
	if (*frame_index >= HMP_COOP_STRING_BASE && *frame_index < HMP_COOP_STRING_BASE + 10)   /* (a co-op game's level) */
	{
		long pictures = tag_loaded('bitm', CAMPAIGN_PICTURES_TAG_NAME);
		i = *frame_index - HMP_COOP_STRING_BASE;
		*frame_index = HMP_UNKNOWN_PICTURE;
		return pictures != NONE ? bitmap_group_get_bitmap_from_sequence(pictures, 0, (short)i) : NULL;
	}
	if (*frame_index < HMP_NAME_BASE || *frame_index >= HMP_WRAPPED_NAME_BASE || bitmap_tag_index == NONE) return NULL;
	/* (the multiplayer list's pictures, or the campaign picker's and its levels': the level select's) */
	levels = !csstrcasecmp(tag_get_name(bitmap_tag_index), CAMPAIGN_PICTURES_TAG_NAME);
	if (!levels && csstrcasecmp(tag_get_name(bitmap_tag_index), LEVEL_PICTURES_TAG_NAME)) return NULL;
	*frame_index = levels ? CAMPAIGN_UNKNOWN_PICTURE : HMP_UNKNOWN_PICTURE;
	if (i < 0 || i >= hmp_maps_globals.map_count || !hmp_maps_globals.maps[i].picture) return NULL;
	return preview_bitmap(i);
}


/* ---------- public code: the campaign picker (oxbox_menus.c's SELECT CAMPAIGN screen, then the level select for the
campaign chosen: ui_widget_event_handler_functions.c's and ui_widget_game_data_input_functions.c's solo level list)

A campaign is a pack's folder maps whose headers say campaign (an imported campaign's levels, the installer's packs.c,
or Halo Map Porter's): its name from <root>campaigns\<pack>\campaign.txt's "Name:" (else the pack's folder's), its levels
in the folder maps' order; a loose one ("+folder") is a campaign of its own. The picker's first card is Halo's own. Its
table and the cards' text are menu memory; what's chosen is kept for the level select that follows. */

static long campaign_chosen = NONE;          /* the level select's campaign: its first level's folder map, or NONE */
static wchar_t *campaign_name_target;

/* "+pack/folder" -> the length of "+pack/"; "+folder" -> all of it */
static long key_prefix(char const *key)
{
	char const *slash = strchr(key, '/');
	return slash ? (long)(slash - key) + 1 : (long)strlen(key);
}

static boolean same_campaign(long a, long b)
{
	char const *x = MAP_KEY(a), *y = MAP_KEY(b);
	long n = key_prefix(x), k;
	if (n != key_prefix(y) || hmp_maps_globals.maps[a].root != hmp_maps_globals.maps[b].root) return FALSE;
	for (k = 0; k < n; k++) if (lower((unsigned char)x[k]) != lower((unsigned char)y[k])) return FALSE;
	return TRUE;
}

static void ascii_wide(wchar_t *out, long cap, char const *in, long length)
{
	long k;
	for (k = 0; k < length && k < cap - 1 && in[k]; k++) out[k] = (unsigned char)in[k];
	out[k] = 0;
}

static void campaign_name_line(char *s)
{
	if (!campaign_name_target || strncmp(s, "Name:", 5)) return;
	for (s += 5; *s == ' '; s++) ;
	if (*s) ascii_wide(campaign_name_target, 40, s, (long)strlen(s));
	campaign_name_target = NULL;
}

/* whether there's a campaign to play: one of Halo's levels in the maps folder (the installer's "Campaign: Not
included" leaves them out), or another campaign */
long hmp_campaigns_count(void);
/* oxbox: whether Halo's campaign level leaf ("b30"; NULL: any of them) has its map in the maps folder */
static boolean stock_level_here(char const *leaf)
{
	char path[32];
	int k;
	for (k = 0; k < 30; k += 3)
	{
		snprintf(path, sizeof(path), "d:\\maps\\%.3s.map", campaign_levels + k);
		if ((!leaf || (strlen(leaf) == 3 && !_strnicmp(leaf, campaign_levels + k, 3))) && GetFileAttributesA(path) != (DWORD)-1)
			return TRUE;
	}
	return FALSE;
}

/* oxbox: whether level_name is one of Halo's campaign levels ("levels\\b30\\b30") and its map is in the maps folder */
boolean hmp_stock_level_present(char const *level_name)
{
	return level_name && !strncmp(level_name, "levels\\", 7) && stock_level_here(strrchr(level_name, '\\') + 1);
}

boolean hmp_campaign_playable(void)
{
	return stock_level_here(NULL) || hmp_campaigns_count() > 0;
}

/* how many campaigns there are besides Halo's (the table made again) */
long hmp_campaigns_count(void)
{
	struct hmp_menu_memory *menu = menu_memory();
	long i, c;
	if (!menu) return 0;
	scan_if_needed();
	menu->campaign_count = 0;
	for (i = 0; i < hmp_maps_globals.map_count; i++)
	{
		char const *key = MAP_KEY(i);
		if (!solo_listed(i)) continue;
		for (c = 0; c < menu->campaign_count && !same_campaign(menu->campaign_first[c], i); c++) ;
		if (c < menu->campaign_count) { menu->campaign_levels[c]++; continue; }
		if (c == HMP_CAMPAIGNS) continue;
		menu->campaign_first[c] = i;
		menu->campaign_levels[c] = 1;
		menu->campaign_count++;
		if (strchr(key, '/'))
		{
			char path[96], *p;
			long n = key_prefix(key) - 2;
			ascii_wide(menu->campaign_name[c], 40, key + 1, n);
			/* (v1.307: a disc's hard drive folder's pack: its campaigns folder beside its maps) */
			p = scpy(path, hmp_maps_globals.maps[i].root == 2 ? oxbox_disc_home : "d:\\");
			p = scpy(p, "campaigns\\");
			memcpy(p, key + 1, n);
			scpy(p + n, "\\campaign.txt");
			campaign_name_target = menu->campaign_name[c];
			read_lines(path, campaign_name_line);
			campaign_name_target = NULL;
		}
		else
		{
			struct hmp_info *info = info_get(i);
			if (info) { long k; for (k = 0; k < 39 && info->name[k]; k++) menu->campaign_name[c][k] = info->name[k];
				menu->campaign_name[c][k] = 0; }
		}
	}
	return menu->campaign_count;
}

/* the picker's card `card` shows position `position` (0 Halo's, then each campaign): its name, picture (NONE: none) and
text */
void hmp_campaigns_card(short card, long position, short *name, short *frame, short *text)
{
	struct hmp_menu_memory *menu = menu_memory();
	wchar_t raw[160];
	char line[160];
	if (!menu || card < 0 || card >= 3) return;
	*name = (short)(HMP_CAMPAIGN_STRING_BASE + card * 2);
	*text = (short)(HMP_CAMPAIGN_STRING_BASE + card * 2 + 1);
	if (position <= 0 || position > menu->campaign_count)
	{
		ascii_wide(menu->card_name[card], 64, "Halo", 4);
		snprintf(line, sizeof(line), "Halo's own campaign, from the Pillar of Autumn to the Maw: 10 levels");
		*frame = 0;
	}
	else
	{
		long c = position - 1, k;
		for (k = 0; k < 63 && menu->campaign_name[c][k]; k++) menu->card_name[card][k] = menu->campaign_name[c][k];
		menu->card_name[card][k] = 0;
		snprintf(line, sizeof(line), "%d level%s", (int)menu->campaign_levels[c],
			menu->campaign_levels[c] == 1 ? "" : "s");
		*frame = hmp_maps_globals.maps[menu->campaign_first[c]].picture ? (short)(HMP_NAME_BASE + menu->campaign_first[c]) :
			NONE;
	}
	ascii_wide(raw, NUMBEROF(raw), line, (long)strlen(line));
	hmp_wrap_text(raw, menu->card_text[card], NUMBEROF(menu->card_text[card]), FALSE, DESCRIPTION_TEXT_WIDTH);
}

/* the picker's A: the level select that follows shows that campaign's levels (position 0: Halo's) */
void hmp_campaigns_choose(long position)
{
	struct hmp_menu_memory *menu = menu_memory();
	campaign_chosen = menu && position > 0 && position <= menu->campaign_count ? menu->campaign_first[position - 1] : NONE;
}

/* the level select's: the chosen campaign's level at position (its folder map), or NONE */
static long campaign_level(long position)
{
	long i;
	if (campaign_chosen == NONE || campaign_chosen >= hmp_maps_globals.map_count) return NONE;
	for (i = campaign_chosen; i < hmp_maps_globals.map_count; i++)
	{
		if (!solo_listed(i) || !same_campaign(campaign_chosen, i)) continue;
		if (position-- == 0) return i;
	}
	return NONE;
}

/* how many levels the level select shows: NONE when it's Halo's own (Bungie's code shows them) */
long hmp_campaigns_level_count(void)
{
	long n = 0;
	if (campaign_chosen == NONE) return NONE;
	while (campaign_level(n) != NONE) n++;
	return n;
}

/* the level select's card `card` shows level `position` of the campaign chosen */
void hmp_campaigns_level_card(short card, long position, short *name, short *frame, short *text)
{
	struct hmp_menu_memory *menu = menu_memory();
	long i = campaign_level(position), k;
	struct hmp_info *info = i != NONE ? info_get(i) : NULL;
	if (!menu || !info || card < 0 || card >= 3) return;
	for (k = 0; k < 63 && info->name[k]; k++) menu->card_name[card][k] = info->name[k];
	menu->card_name[card][k] = 0;
	for (k = 0; k < (long)NUMBEROF(menu->card_text[card]) - 1 && info->description[k]; k++)
		menu->card_text[card][k] = info->description[k];
	menu->card_text[card][k] = 0;
	*name = (short)(HMP_CAMPAIGN_STRING_BASE + card * 2);
	*text = (short)(HMP_CAMPAIGN_STRING_BASE + card * 2 + 1);
	*frame = hmp_maps_globals.maps[i].picture ? (short)(HMP_NAME_BASE + i) : NONE;
}

/* the level chosen's map name ("+pack/level"), or NULL */
char const *hmp_campaigns_level_name(long position)
{
	long i = campaign_level(position);
	return i == NONE ? NULL : MAP_KEY(i);
}

/* ---------- oxbox (v1.265): the level triangles' room (source/structures/structure_render.c)

A map whose views want more than 16,384 level triangles borrows room for 32,768 at load when its folder's showcase.txt
says so ("# h1u level_triangles <count>", Halo Map Porter's busiest view: a comment to older readers, which refuse a
showcase.txt with unknown lines), or when it went over on this Xbox before: d:\level_triangles.bin, "OXLT" then up to
256 maps' identities (FNV-1a of the map's header, u32 each), newest last. */
#define LEVEL_ROOM_FILE (oxbox_disc ? "T:\\level_triangles.bin" : "d:\\level_triangles.bin")
#define LEVEL_ROOM_MOST 256
#define LEVEL_ROOM_MAGIC 0x544C584FUL   /* ("OXLT") */

static long level_room_read(unsigned long *ids)
{
	HANDLE file = CreateFileA(LEVEL_ROOM_FILE, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	unsigned long got = 0;
	long count = 0;
	if (file == INVALID_HANDLE_VALUE) return 0;
	if (ReadFile(file, ids, (LEVEL_ROOM_MOST + 1) * 4, &got, NULL) && got >= 4 && ids[0] == LEVEL_ROOM_MAGIC)
		count = (long)(got / 4) - 1;
	CloseHandle(file);
	return count;
}

boolean hmp_maps_level_triangles_listed(unsigned long identity)
{
	unsigned long ids[LEVEL_ROOM_MOST + 1];
	long count = level_room_read(ids), k;
	for (k = 1; k <= count; k++) if (ids[k] == identity) return TRUE;
	return FALSE;
}

void hmp_maps_level_triangles_remember(unsigned long identity)
{
	unsigned long ids[LEVEL_ROOM_MOST + 1], put;
	long count = level_room_read(ids);
	HANDLE file;
	if (count >= LEVEL_ROOM_MOST)
	{
		memmove(&ids[1], &ids[2], (LEVEL_ROOM_MOST - 1) * 4);   /* (full: the oldest goes) */
		count = LEVEL_ROOM_MOST - 1;
	}
	ids[0] = LEVEL_ROOM_MAGIC;
	ids[++count] = identity;
	file = CreateFileA(LEVEL_ROOM_FILE, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_HANDLE_VALUE) return;
	WriteFile(file, ids, (unsigned long)(count + 1) * 4, &put, NULL);
	CloseHandle(file);
}

long hmp_maps_level_triangles_hint(char const *level_name)
{
	static char const tag[] = "# h1u level_triangles ";
	char path[310], buffer[512];
	long count = 0, matched = 0, k;
	unsigned long got;
	boolean line_start = TRUE, number = FALSE;
	HANDLE file;
	if (!hmp_map_folder_file(level_name, "showcase.txt", path, sizeof(path))) return 0;
	file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_HANDLE_VALUE) return 0;
	while (ReadFile(file, buffer, sizeof(buffer), &got, NULL) && got)
	{
		for (k = 0; k < (long)got; k++)
		{
			char c = buffer[k];
			if (number)
			{
				if (c >= '0' && c <= '9' && count < 1000000) { count = count * 10 + (c - '0'); continue; }
				CloseHandle(file);
				return count;
			}
			if (c == '\n' || c == '\r') { line_start = TRUE; matched = 0; continue; }
			if (line_start && lower(c) == tag[matched]) { if (!tag[++matched]) number = TRUE; continue; }
			line_start = FALSE;
		}
	}
	CloseHandle(file);
	return count;
}

#endif /* HALO_XBOX_TARGET */


#ifdef HALO_XBOX_TARGET
/* ---------- oxbox: map checks

A folder map that can't be loaded ended the game for everyone (the damaged disc error, at the end of the lobby's
countdown), and map sharing could already have sent it to the others. Three things:
- the quick check (every map, from its header: cut short, not a map, another version's, not multiplayer, too big for
  the Xbox's map cache): the map browser's card says "Problem: ..." in yellow and A won't choose it. Once a boot,
  every map is checked a few a frame, and oxbox_log.txt lists the ones with a problem.
- maps known to load: one that loaded once on this Xbox (or passed the full check) is remembered, by its size and
  header checksum, in T:\hmp_good_maps.txt. Map sharing sends only those (hmp_share.c): a joining console waits
  ("the host is checking the map") until the host's own copy has loaded.
- the full check (opence.ini map_check = 1, for testing): after the quick check, every map not yet known to load is
  read and unpacked whole on a thread of its own, as loading it does, one by one; each result, and at the end the
  list of the ones that failed, goes in oxbox_log.txt ("map check: ..."). */

char const *cache_files_map_problem(char const *map_name);
char const *cache_files_map_full_check(char const *path, void *work, unsigned long work_size, volatile long const *stop);
void cache_files_map_file_path(char const *map_name, char *path);
unsigned long hmp_share_map_version(char const *level_name);
int oxbox_setting_map_check = 0;   /* opence.ini map_check = 1: the full check (oxbox_entry.c) */

#define CHECK_REASONS 16
#define CHECK_FAILED_MAXIMUM 64
#define GOOD_MAXIMUM 512
#define BAD_MAXIMUM 128
#define QUICK_PER_FRAME 1                     /* (4 a frame dropped the menus' frame rate: each is a file opened and read) */
#define CHECK_WORK_SIZE (112 * 1024)          /* the full check's memory, while it runs: 64 KB of buffers, zlib's 48 KB */

static struct
{
	char const *reasons[CHECK_REASONS];      /* the reasons the maps' problem codes stand for */
	long reason_count;
	struct { char key[48]; char const *why; } failed[CHECK_FAILED_MAXIMUM];   /* the full check's failures */
	long failed_count;
	/* the maps known to load, and the ones known not to (failed to load, or the full check): by key and file */
	struct { unsigned long key_hash, identity; } good[GOOD_MAXIMUM], bad[BAD_MAXIMUM];
	long good_count, bad_count;
	boolean good_loaded, bad_loaded;
	/* the checks' progress: 0 not started, 1 quick, 2 full, 3 done */
	short stage;
	long next, problems, passed, skipped;
	unsigned long started;
	/* the full check's result for each map (the report): 0 not yet, else a STATUS_ */
	unsigned char *status;
	long status_count;
	/* the full check's thread and its one job */
	HANDLE thread;
	void *work;
	volatile long job;                       /* 0 idle, 1 asked, 2 done, -1 quit */
	char job_key[48], job_path[260];
	char const *volatile job_why;
	unsigned long job_started;
	unsigned long done_time;                 /* when the full check ended (its status line stays a while) */
	wchar_t status_text[96];
} check;

static char const good_path[] = "T:\\hmp_good_maps.txt";
static char const bad_path[] = "T:\\hmp_bad_maps.txt";
static char const bad_reason[] = "it failed to load on this Xbox (or the full check)";
static char good_text[GOOD_MAXIMUM * 18 + 1];   /* (the file's text, read or written) */
static boolean is_bad(char const *key);

static unsigned long key_hash(char const *key)
{
	unsigned long h = 2166136261ul;
	for (; *key; key++) h = (h ^ (unsigned long)lower((unsigned char)*key)) * 16777619ul;
	return h;
}

static long reason_code(char const *why)
{
	long k;
	if (!why) return 1;
	for (k = 0; k < check.reason_count; k++) if (check.reasons[k] == why) return k + 2;
	if (check.reason_count >= CHECK_REASONS) return 2;
	check.reasons[check.reason_count++] = why;
	return check.reason_count + 1;
}

/* the quick check's (or the full check's) reason folder map i can't be loaded, NULL when it can (as far as is known) */
char const *hmp_maps_problem(long i)
{
	struct hmp_map *map;
	long k;
	if (i < 0 || i >= hmp_maps_globals.map_count) return NULL;
	map = &hmp_maps_globals.maps[i];
	if (!map->problem)
	{
		char const *why = NULL;
		for (k = 0; k < check.failed_count; k++) if (!ieq(check.failed[k].key, MAP_KEY(i))) { why = check.failed[k].why; break; }
		if (!why && is_bad(MAP_KEY(i))) why = bad_reason;
		if (!why) why = cache_files_map_problem(MAP_KEY(i));
		map->problem = (char)reason_code(why);
	}
	return map->problem >= 2 ? check.reasons[map->problem - 2] : NULL;
}

struct map_record { unsigned long key_hash, identity; };

static void records_load(char const *path, struct map_record *list, long *count, long maximum)
{
	char line[64];
	HANDLE file;
	unsigned long got = 0, k, start = 0;
	char *text = good_text;
	file = open_read(path);
	if (file == INVALID_FILE) return;
	if (!ReadFile(file, text, sizeof(good_text) - 1, &got, NULL)) got = 0;
	CloseHandle(file);
	text[got] = 0;
	for (k = 0; k <= got && *count < maximum; k++)
	{
		if (k < got && text[k] != '\n') continue;
		if (k - start >= 17 && k - start < sizeof(line))
		{
			memcpy(line, text + start, k - start);
			line[k - start] = 0;
			list[*count].key_hash = strtoul(line, NULL, 16);
			list[*count].identity = strtoul(line + 9, NULL, 16);
			(*count)++;
		}
		start = k + 1;
	}
}

static void records_write(char const *path, struct map_record const *list, long count)
{
	char *text = good_text;
	long k, n = 0;
	unsigned long put;
	HANDLE file;
	for (k = 0; k < count; k++)
		n += snprintf(text + n, sizeof(good_text) - n, "%08lx %08lx\n", list[k].key_hash, list[k].identity);
	file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_FILE) return;
	WriteFile(file, text, (unsigned long)n, &put, NULL);
	CloseHandle(file);
}

static void good_load(void)
{
	if (check.good_loaded) return;
	check.good_loaded = TRUE;
	records_load(good_path, (struct map_record *)check.good, &check.good_count, GOOD_MAXIMUM);
}
static void good_write_all(void) { records_write(good_path, (struct map_record const *)check.good, check.good_count); }
static void bad_load(void)
{
	if (check.bad_loaded) return;
	check.bad_loaded = TRUE;
	records_load(bad_path, (struct map_record *)check.bad, &check.bad_count, BAD_MAXIMUM);
}

/* whether this file of a folder map failed to load, or the full check, on this Xbox */
static boolean is_bad(char const *key)
{
	unsigned long h, id;
	long k;
	bad_load();
	if (!check.bad_count || !(id = hmp_share_map_version(key))) return FALSE;
	h = key_hash(key);
	for (k = 0; k < check.bad_count; k++) if (check.bad[k].key_hash == h && check.bad[k].identity == id) return TRUE;
	return FALSE;
}

/* a folder map failed to load (cache_files.c) or the full check: remembered as bad (its card says so, after a
restart too, until its file changes) */
void hmp_maps_mark_failed(char const *key)
{
	unsigned long id;
	long i = key ? hmp_maps_find(key) : NONE, k;
	if (!key || key[0] != '+') return;
	if (i != NONE) hmp_maps_globals.maps[i].problem = (char)reason_code(bad_reason);
	if (is_bad(key) || !(id = hmp_share_map_version(key))) return;
	if (check.bad_count >= BAD_MAXIMUM)
	{
		memmove(&check.bad[0], &check.bad[1], (BAD_MAXIMUM - 1) * sizeof(check.bad[0]));
		check.bad_count--;
	}
	k = check.bad_count++;
	check.bad[k].key_hash = key_hash(key);
	check.bad[k].identity = id;
	records_write(bad_path, (struct map_record const *)check.bad, check.bad_count);
}

/* whether a folder map is known to load on this Xbox, as its file is now */
boolean hmp_maps_is_good(char const *key)
{
	unsigned long h, id;
	long k;
	if (!key || key[0] != '+') return TRUE;          /* (Halo's own maps) */
	good_load();
	if (!(id = hmp_share_map_version(key))) return FALSE;
	h = key_hash(key);
	for (k = 0; k < check.good_count; k++) if (check.good[k].key_hash == h && check.good[k].identity == id) return TRUE;
	return FALSE;
}

/* a folder map loaded (cache_files.c), or passed the full check: known to load, as its file is now */
void hmp_maps_mark_good(char const *key)
{
	unsigned long h, id;
	long k;
	if (!key || key[0] != '+' || hmp_maps_is_good(key) || !(id = hmp_share_map_version(key))) return;
	h = key_hash(key);
	for (k = 0; k < check.good_count && check.good[k].key_hash != h; k++) ;
	if (k == check.good_count)
	{
		if (check.good_count >= GOOD_MAXIMUM)
		{
			memmove(&check.good[0], &check.good[1], (GOOD_MAXIMUM - 1) * sizeof(check.good[0]));   /* (the oldest goes) */
			k = GOOD_MAXIMUM - 1;
		}
		else check.good_count++;
	}
	check.good[k].key_hash = h;
	check.good[k].identity = id;
	good_write_all();
	hmp_log("map check: %s loads: map sharing may send it", key);
}

/* v1.296: a folder map measured again on purpose (the perf sweep's sweep_again.txt: it's been mended, though its own
file, so its identity, may be the same): its "failed to load" mark goes, and its card's problem is worked out again */
void hmp_maps_forget_failed(char const *key)
{
	unsigned long h;
	long k, n = 0, i;
	if (!key || key[0] != '+') return;
	bad_load();
	h = key_hash(key);
	for (k = 0; k < check.bad_count; k++) if (check.bad[k].key_hash != h) check.bad[n++] = check.bad[k];
	if (n != check.bad_count)
	{
		check.bad_count = n;
		records_write(bad_path, (struct map_record const *)check.bad, n);
		hmp_log("map check: %s may load now: its failed-to-load mark is gone", key);
	}
	if ((i = hmp_maps_find(key)) != NONE) hmp_maps_globals.maps[i].problem = 0;
}

/* a folder map failed to load (cache_files.c): not known to load any more */
void hmp_maps_forget_good(char const *key)
{
	unsigned long h;
	long k, n = 0;
	if (!key) return;
	good_load();
	h = key_hash(key);
	for (k = 0; k < check.good_count; k++) if (check.good[k].key_hash != h) check.good[n++] = check.good[k];
	if (n != check.good_count) { check.good_count = n; good_write_all(); }
}

static DWORD WINAPI full_check_thread(void *parameter)
{
	(void)parameter;
	for (;;)
	{
		if (check.job == -1) break;
		if (check.job != 1) { Sleep(50); continue; }
		check.job_why = cache_files_map_full_check(check.job_path, check.work, CHECK_WORK_SIZE, NULL);
		check.job = 2;
	}
	return 0;
}

enum { STATUS_NONE, STATUS_CHECKED, STATUS_KNOWN, STATUS_FAILED, STATUS_BUSY };

/* the full check's report: every map, the failures first, then the ones that passed, in d:\map_check.txt (beside
the XBE; T:\map_check.txt when the game's folder can't be written) */
static void check_report(void)
{
	static char const *const paths[2] = { "d:\\map_check.txt", "T:\\map_check.txt" };
	char buffer[2048];
	long n = 0, pass, k, failed = 0, passed = 0, busy = 0, path;
	unsigned long put;
	HANDLE file = INVALID_FILE;
	SYSTEMTIME now;
	for (path = 0; path < 2 && file == INVALID_FILE; path++)
		file = CreateFileA(paths[path], GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_FILE) { hmp_log("map check (full): couldn't write map_check.txt"); return; }
	for (k = 0; k < check.status_count && k < hmp_maps_globals.map_count; k++)
	{
		if (check.status[k] == STATUS_FAILED) failed++;
		else if (check.status[k] == STATUS_CHECKED || check.status[k] == STATUS_KNOWN) passed++;
		else busy++;
	}
	GetSystemTime(&now);
#define REPORT_FLUSH() do { WriteFile(file, buffer, (unsigned long)n, &put, NULL); n = 0; } while (0)
	n += snprintf(buffer + n, sizeof(buffer) - n, "Map check (opence.ini map_check = 1), %04d-%02d-%02d %02d:%02d UTC\r\n"
		"%ld folder maps: %ld failed, %ld passed, %ld not checked (loading)\r\n",
		now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, check.status_count, failed, passed, busy);
	for (pass = 0; pass < 3; pass++)
	{
		long total = pass == 0 ? failed : pass == 1 ? busy : passed;
		if (!total) continue;
		n += snprintf(buffer + n, sizeof(buffer) - n, "\r\n%s (%ld)\r\n", pass == 0 ? "FAILED" : pass == 1 ?
			"NOT CHECKED (busy: try again)" : "PASSED", total);
		for (k = 0; k < check.status_count && k < hmp_maps_globals.map_count; k++)
		{
			unsigned char st = check.status[k];
			if (pass == 0 ? st != STATUS_FAILED : pass == 1 ? (st != STATUS_BUSY && st != STATUS_NONE) :
				(st != STATUS_CHECKED && st != STATUS_KNOWN))
			{
				continue;
			}
			if (n > (long)sizeof(buffer) - 400) REPORT_FLUSH();
			if (pass == 0)
			{
				char const *why = hmp_maps_globals.maps[k].problem >= 2 ? check.reasons[hmp_maps_globals.maps[k].problem - 2] : "?";
				n += snprintf(buffer + n, sizeof(buffer) - n, "  %s: %s\r\n", MAP_KEY(k) + 1, why);
			}
			else
				n += snprintf(buffer + n, sizeof(buffer) - n, "  %s%s\r\n", MAP_KEY(k) + 1,
					st == STATUS_KNOWN ? " (loaded on this Xbox before)" : "");
		}
	}
	REPORT_FLUSH();
#undef REPORT_FLUSH
	CloseHandle(file);
	hmp_log("map check (full): every map's result is in %s", paths[path - 1]);
}

static void check_summary(char const *what)
{
	long k;
	hmp_log("map check (%s): done in %lu s: %ld maps, %ld fine, %ld with a problem%s", what,
		(GetTickCount() - check.started) / 1000, hmp_maps_globals.map_count, check.passed, check.problems,
		check.problems ? ":" : "");
	for (k = 0; k < hmp_maps_globals.map_count; k++)
	{
		char const *why = hmp_maps_globals.maps[k].problem >= 2 ? check.reasons[hmp_maps_globals.maps[k].problem - 2] : NULL;
		if (why) hmp_log("map check:   %s: %s", MAP_KEY(k), why);
	}
}

/* the map checks' line on the menus' screen (interface.c), while opence.ini map_check = 1 has them running and for 20
seconds after: how far along, how many failed, the map being unpacked now; NULL when there's nothing to say */
wchar_t const *hmp_maps_check_status(void)
{
	char text[96];
	long k, done = check.passed + check.problems + check.skipped, total = hmp_maps_globals.map_count;
	if (!oxbox_setting_map_check) return NULL;
	if (check.stage == 1)
		snprintf(text, sizeof(text), "Map check: reading headers, %ld / %ld", check.next, total);
	else if (check.stage == 2)
		snprintf(text, sizeof(text), "Map check: %ld / %ld, %ld failed%s%.40s", done, total, check.problems,
			check.job == 1 ? ", now: " : "", check.job == 1 ? check.job_key + 1 : "");
	else if (check.stage == 3 && check.done_time && GetTickCount() - check.done_time < 20000)
		snprintf(text, sizeof(text), "Map check done: %ld failed, %ld passed: see map_check.txt", check.problems,
			check.passed);
	else
		return NULL;
	for (k = 0; text[k] && k < (long)NUMBEROF(check.status_text) - 1; k++) check.status_text[k] = (unsigned char)text[k];
	check.status_text[k] = 0;
	return check.status_text;
}

/* every frame (hmp_share.c's map_share_update): the checks, a little at a time, in the menus */
void hmp_maps_check_tick(void)
{
	long k;
	if (check.stage == 3 || !hmp_menus_running() || !hmp_maps_globals.map_count) return;
	if (check.stage == 0 && !oxbox_setting_map_check)
	{
		check.stage = 3;                              /* (without map_check: each card is checked when it's shown) */
		return;
	}
	if (check.stage == 0)
	{
		check.stage = 1;
		check.next = check.problems = check.passed = check.skipped = 0;
		check.started = GetTickCount();
	}
	if (check.stage == 1)
	{
		for (k = 0; k < QUICK_PER_FRAME && check.next < hmp_maps_globals.map_count; k++, check.next++)
		{
			if (hmp_maps_problem(check.next)) check.problems++;
			else check.passed++;
		}
		if (check.next < hmp_maps_globals.map_count) return;
		check_summary("quick");
		if (!oxbox_setting_map_check) { check.stage = 3; return; }
		check.stage = 2;
		check.next = check.problems = check.passed = check.skipped = 0;
		check.started = GetTickCount();
		check.work = LocalAlloc(0, CHECK_WORK_SIZE);
		check.status_count = hmp_maps_globals.map_count;
		check.status = (unsigned char *)LocalAlloc(LMEM_ZEROINIT, (unsigned int)check.status_count + 1);
		check.job = 0;
		check.thread = check.work ? CreateThread(NULL, 16 * 1024, full_check_thread, NULL, 0, NULL) : NULL;
		if (!check.thread)
		{
			hmp_log("map check (full): couldn't start (no memory)");
			if (check.work) LocalFree(check.work);
			check.work = NULL;
			check.stage = 3;
			return;
		}
		/* (at the game's priority, giving way after every piece it unpacks: at the lowest it got only what the
		menus left, a minute or more a map, v1.44) */
		hmp_log("map check (full): every map not yet known to load, one at a time");
	}
	/* the full check: a result in, then the next map out */
	if (check.job == 2)
	{
		char const *why = check.job_why;
		unsigned long seconds10 = (GetTickCount() - check.job_started) / 100;
		long i = hmp_maps_find(check.job_key);
		if (check.status && i != NONE && i < check.status_count)
			check.status[i] = !why ? STATUS_CHECKED : !strncmp(why, "busy", 4) ? STATUS_BUSY : STATUS_FAILED;
		if (why && !strncmp(why, "busy", 4))
		{
			check.skipped++;
			hmp_log("map check: %s: %s", check.job_key, why);
		}
		else if (why)
		{
			check.problems++;
			hmp_log("map check: %s: FAILED (%lu.%lu s): %s", check.job_key, seconds10 / 10, seconds10 % 10, why);
			if (check.failed_count < CHECK_FAILED_MAXIMUM)
			{
				strcpy(check.failed[check.failed_count].key, check.job_key);
				check.failed[check.failed_count++].why = why;
			}
			hmp_maps_forget_good(check.job_key);
			hmp_maps_mark_failed(check.job_key);
			if (i != NONE) hmp_maps_globals.maps[i].problem = (char)reason_code(why);
		}
		else
		{
			check.passed++;
			hmp_log("map check: %s: fine (%lu.%lu s)", check.job_key, seconds10 / 10, seconds10 % 10);
			hmp_maps_mark_good(check.job_key);
		}
		check.job = 0;
	}
	if (check.job != 0) return;
	for (k = 0; k < 2 && check.next < hmp_maps_globals.map_count; k++)   /* (2 a frame: each is a header or two read) */
	{
		long i = check.next++;
		char const *key = MAP_KEY(i);
		if (strlen(key) >= sizeof(check.job_key)) continue;
		if (hmp_maps_problem(i))                      /* (the quick check said already) */
		{
			check.problems++;
			if (check.status && i < check.status_count) check.status[i] = STATUS_FAILED;
			continue;
		}
		if (hmp_maps_is_good(key))
		{
			check.passed++;
			if (check.status && i < check.status_count) check.status[i] = STATUS_KNOWN;
			continue;
		}
		strcpy(check.job_key, key);
		cache_files_map_file_path(key, check.job_path);
		check.job_started = GetTickCount();
		check.job = 1;
		return;
	}
	if (check.next < hmp_maps_globals.map_count) return;   /* (more next frame) */
	check.job = -1;                                   /* (the thread ends) */
	WaitForSingleObject(check.thread, 1000);
	CloseHandle(check.thread);
	check.thread = NULL;
	LocalFree(check.work);
	check.work = NULL;
	if (check.skipped) hmp_log("map check (full): %ld maps were busy (being loaded) and weren't checked", check.skipped);
	check_summary("full");
	check.done_time = GetTickCount() | 1;
	if (check.status)
	{
		check_report();
		LocalFree(check.status);
		check.status = NULL;
	}
	check.stage = 3;
}
#endif
