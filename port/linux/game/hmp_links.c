/*
HMP_LINKS.C

An Xbox in someone else's PC game on a Custom Edition or MCC map (a dedicated server or a PC host of the PC builds,
crossplay), played here on that map's Xbox port: a folder map whose folder has a link file (.h1ulink, Halo Map
Porter's) naming the PC map. It's the Xbox side of what a Halo 1 Unlimited server does for its Xboxes
(port/linux/game/linked_maps.c on the Server branch, docs/linked_maps.md): a server that isn't ours sends the PC map's
tag IDs and its name, and this Xbox works them out itself.

The link. Its first lines name the PC map and the Xbox map:
  ce   custom_maps\<name>   <size>   <hash>                        (a Custom Edition map: map sharing's hash)
  mcc  mcc_maps\<package>\<level>   <content sha256>   <metadata sha256 or ->   <checksum>   (an MCC map, OpenCE's
       identity of it: the game's settings carry it, version 42 on)
  xbox <folder>\<file>.map   <size>   <hash>
  tag <group> <PC map's tag ID> <Xbox map's tag ID> <path>         (hex, - where the map hasn't it)
A Custom Edition game matches by its name and version (the hash's first 32 bits); an MCC game by its level's file name
(not its package's folder name, which OpenCE's players may differ in), checksum (its version) and content SHA-256 (the map
and the bitmaps/sounds files it uses); the metadata SHA-256 is read but not matched. The folder's .map is checked against the
link's tag lines as it loads (each Xbox tag ID the map's tag of that path), not by the xbox line's size and hash.

What it does:
- The games list shows a PC game on a Custom Edition or MCC map this Xbox has a link for (by its name: the version is
  checked on joining), under the Xbox map's name (hmp_links_listed, hmp_links_shown_name).
- Joining: the game's settings name the Xbox map ("+folder", its version as the Xbox works it out) in place of the PC
  map (hmp_links_join, network_client_message_handler.c's crossplay_settings_to_xbox). No link at that version: the
  Xbox doesn't join, and says why.
- The tag IDs in the host's messages are translated to the Xbox map's, and those in this Xbox's to the host's
  (network_distributed.c, linked_map_tag_to_xbox/_ce, as on the server): a table of each, read from the link as the
  map loads, in pages of the AI's pools' room the map leaves (hmp_links_memory, cache_files.c), not kept otherwise.
- The scripts: each machine runs its own copy, as the host has it (a server's server.host_scripts; HMP keeps the
  port's scripts the map's).
*/

#if defined(HALO_XBOX_TARGET) && defined(OXBOX_CROSSPLAY)

/* ---------- headers */

#include "cseries.h"
#include "game/game.h"
#include "networking/network_game_globals.h"
#include "networking/network_game_manager.h"
#include "interface/ui_widget.h"
#include "hmp.h"

#include <stdlib.h>
#include <string.h>
#include <xtl.h>

/* ---------- constants */

#define LINK_LINE_SIZE 400
#define LINK_MAXIMUM 4096                    /* link files a scan takes (v1.248: was 512, and Llama's console had more) */
#define LINK_MEMORY_MAGIC 0x434C584Ful       /* "OXLC": links_scan.bin */
/* the message a translated copy of the host's is made in: a whole one (message_header.h's MAXIMUM_MESSAGE_SIZE) */
#define LINK_SCRATCH_SIZE 0x1010

enum
{
	_link_kind_ce = 1,
	_link_kind_mcc,
};

/* ---------- structures */

struct link_entry
{
	unsigned long name_hash;                 /* the PC map's name (link_match_hash) */
	unsigned long leaf_hash;                 /* its last part alone: an online listing's (link_match_hash) */
	unsigned long version;                   /* a Custom Edition map's hash's first 32 bits; an MCC map's checksum */
	unsigned long content;                   /* an MCC map's content SHA-256's first 4 bytes (0: none) */
	unsigned long metadata;                  /* ... its metadata SHA-256's (0: the link doesn't say) */
	unsigned long file_hash;                 /* the link file's name (link_name_hash) */
	short map_index;                         /* the folder map (hmp_maps.c) */
	short kind;                              /* (0 in links_scan.bin: a file that isn't a link) */
};

/* the links of the folder maps, as the last map scan found them: replaced whole, never changed (the games list's
filter reads them on internet play's and the master servers' threads) */
struct link_table
{
	long count;
	struct link_entry entry[1];
};

/* (v1.248) a link file as a scan met it, and links_scan.bin's records (map_key not used there) */
struct link_scanned
{
	long map_key;                            /* its folder map's key, as hmp_maps.c's scan holds it */
	unsigned long key_hash, size, time_low, time_high;   /* its folder map's key, the file's size and last write */
	struct link_entry entry;                 /* (file_hash: its name's) */
};

/* ---------- globals */

static struct
{
	/* the links of the folder maps (v1.248: built by the map scan, hmp_links_scan_end), and how many threads are reading
	them (the old table is let go once none is: links_hold) */
	struct link_table *volatile table;
	volatile long readers;
	/* a map scan's link files (hmp_links_scan_begin to _end), and links_scan.bin's, as read */
	boolean scanning;
	struct link_scanned *scanned;
	long scanned_count, scanned_capacity, scanned_read;
	struct link_scanned *memory;
	long memory_count;
	/* the game joined: its Xbox map's key, the link (none: active FALSE) */
	boolean active;
	char key[64];
	char pc_name[64];
	unsigned long file_hash;
	/* the tables, in the map's memory (NULL: not read): the Xbox map's tag ID by the PC map's tag index, and back */
	long *to_xbox;
	long to_xbox_count;
	long *to_ce;
	long to_ce_count;
	byte *scratch;
	unsigned long refused_time;              /* GetTickCount's when it last left a game, saying why (0: never) */
} links;

/* ---------- prototypes */

/* (the retail allocator's, as hmp_maps.c has them: xtl.h's declarations don't say stdcall, and a call through them
leaves the stack 8 bytes off) */
void *__stdcall LocalAlloc(unsigned int flags, unsigned int bytes);
void *__stdcall LocalFree(void *memory);
void *oxbox_pages_reserve(unsigned long most);   /* (v1.249: the index's tables, all of it given back: oxbox_sdk.c) */
int oxbox_pages_commit(void *base, unsigned long bytes);
void *oxbox_pages_take(unsigned long bytes);
void oxbox_pages_free(void *base);
unsigned long hmp_share_map_version(char const *level_name);
boolean hmp_map_file_path(char const *level_name, char *path, long size);

/* ---------- private code */

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

/* a name's hash: lower case, '/' as '\\' (FNV-1a) */
static unsigned long link_name_hash(char const *name)
{
	unsigned long hash = 2166136261UL;

	for (; *name; name++)
	{
		int c = lower((unsigned char)*name);

		if (c == '/')
			c = '\\';
		hash = (hash ^ (unsigned long)c) * 16777619UL;
	}
	return hash;
}

/* the name a PC map is matched by: an MCC map's level file name alone (OpenCE's players may keep a package
under another folder name: the level and its contents decide), a Custom Edition map's whole name */
static unsigned long link_match_hash(char const *name, short kind)
{
	char const *leaf = kind == _link_kind_mcc ? strrchr(name, '\\') : NULL;
	char const *slash = kind == _link_kind_mcc ? strrchr(name, '/') : NULL;

	if (slash && (!leaf || slash > leaf))
		leaf = slash;
	return link_name_hash(leaf ? leaf + 1 : name);
}

/* the PC map's kind by its name (0: neither: a stock or folder map) */
static short link_kind_of(char const *name)
{
	static char const ce[] = "custom_maps", mcc[] = "mcc_maps";
	int i;

	if (!name)
		return 0;
	for (i = 0; ce[i] && lower((unsigned char)name[i]) == ce[i]; i++);
	if (!ce[i] && (name[i] == '\\' || name[i] == '/'))
		return _link_kind_ce;
	for (i = 0; mcc[i] && lower((unsigned char)name[i]) == mcc[i]; i++);
	if (!mcc[i] && (name[i] == '\\' || name[i] == '/'))
		return _link_kind_mcc;
	return 0;
}

static unsigned long hex_value(char const *text, int digits)
{
	unsigned long value = 0;
	int index;

	for (index = 0; index < digits && text[index]; index++)
	{
		int c = lower((unsigned char)text[index]);

		value = value << 4 | (unsigned long)(c >= 'a' ? c - 'a' + 10 : c - '0');
	}
	return value;
}

/* the next word of a line, into word; the rest after it */
static char const *next_word(char const *line, char *word, int size)
{
	int length = 0;

	while (*line == ' ' || *line == '\t')
		line++;
	while (*line && *line != ' ' && *line != '\t')
	{
		if (length < size - 1)
			word[length++] = *line;
		line++;
	}
	word[length] = 0;
	return line;
}

/* a text file's lines to each (lines past LINK_LINE_SIZE cut short); each returns FALSE to stop */
static boolean link_lines(char const *path, boolean (*each)(void *context, char const *line), void *context)
{
	HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	char raw[1024], line[LINK_LINE_SIZE];
	long length = 0;
	boolean going = TRUE;

	if (file == INVALID_HANDLE_VALUE)
		return FALSE;
	while (going)
	{
		unsigned long got = 0, k;

		if (!ReadFile(file, raw, sizeof(raw), &got, NULL) || !got)
			break;
		for (k = 0; k < got && going; k++)
		{
			char c = raw[k];

			if (c == '\n' || c == '\r')
			{
				line[length] = 0;
				if (length)
					going = each(context, line);
				length = 0;
			}
			else if (length < LINK_LINE_SIZE - 1)
				line[length++] = c;
		}
	}
	if (going && length)
	{
		line[length] = 0;
		each(context, line);
	}
	CloseHandle(file);
	return TRUE;
}

struct link_header
{
	boolean first;
	boolean valid;
	struct link_entry entry;
	boolean pc_named, xbox_named;
};

/* a link's first lines: what it names */
static boolean link_header_line(void *context, char const *line)
{
	struct link_header *header = (struct link_header *)context;
	char word[16], name[160], a[80], b[80], c[80];
	char const *rest;

	if (header->first)
	{
		header->first = FALSE;
		header->valid = !strncmp(line, "h1u-link 1", 10);
		return header->valid;
	}
	rest = next_word(line, word, sizeof(word));
	if (!strcmp(word, "tag"))
		return FALSE;
	if (!strcmp(word, "ce"))
	{
		rest = next_word(rest, name, sizeof(name));
		rest = next_word(rest, a, sizeof(a));
		next_word(rest, b, sizeof(b));
		if (link_kind_of(name) != _link_kind_ce || strlen(b) != 64)
			return TRUE;
		header->entry.kind = _link_kind_ce;
		header->entry.name_hash = link_match_hash(name, _link_kind_ce);
		header->entry.leaf_hash = link_match_hash(name, _link_kind_mcc);
		header->entry.version = hex_value(b, 8);
		if (!header->entry.version)
			header->entry.version = 1;      /* (map_share_hash_version: 0 is 1) */
		header->pc_named = TRUE;
	}
	else if (!strcmp(word, "mcc"))
	{
		rest = next_word(rest, name, sizeof(name));
		rest = next_word(rest, a, sizeof(a));
		rest = next_word(rest, b, sizeof(b));
		next_word(rest, c, sizeof(c));
		if (link_kind_of(name) != _link_kind_mcc || strlen(a) != 64 || !c[0])
			return TRUE;
		header->entry.kind = _link_kind_mcc;
		header->entry.name_hash = link_match_hash(name, _link_kind_mcc);
		header->entry.leaf_hash = header->entry.name_hash;
		header->entry.content = hex_value(a, 8);
		header->entry.metadata = strlen(b) == 64 ? hex_value(b, 8) : 0;
		header->entry.version = strtoul(c, NULL, 16);
		header->pc_named = TRUE;
	}
	else if (!strcmp(word, "xbox"))
	{
		rest = next_word(rest, name, sizeof(name));
		header->xbox_named = TRUE;
	}
	return TRUE;
}

/* a link file's name: anything ending in .h1ulink (Halo Map Porter's MCC links are <map>.mcc.h1ulink). The folders are
searched for every file and the name checked here: the Xbox's own search for "*.h1ulink" passed over a name with a
second dot (deathtrap.mcc.h1ulink, the first MCC link tried: v1.217), so no MCC link was ever found */
static boolean link_file_name(char const *name)
{
	static char const suffix[] = ".h1ulink";
	size_t length = strlen(name), k;

	if (length <= sizeof(suffix) - 1)
		return FALSE;
	name += length - (sizeof(suffix) - 1);
	for (k = 0; suffix[k]; k++)
		if (lower((unsigned char)name[k]) != suffix[k])
			return FALSE;
	return TRUE;
}

/* ---------- the link index (v1.248)

The map scan (hmp_maps.c) lists every folder map's folder anyway: it hands each link file it meets here
(hmp_links_scan_file), and the index is built as the scan ends, on the game's thread. Each link file's first lines are kept
between boots in d:\links_scan.bin (none when the game's folder can't be written: read again each scan), by its folder map's key and its own name,
size and last write: a file that changed is read again. Before, the index was built when a link was first looked for after a
scan, folder by folder: 890 folder maps' listings again and 512 files read took 9.8 s on Llama's console, three to five times a
session, on whichever thread asked (internet play's went silent for it), and it stopped at 512 links. */

/* (v1.307: a disc's game keeps it in T:) */
#if defined(HALO_XBOX_TARGET)
extern int oxbox_disc;
#define LINK_MEMORY_PATH (oxbox_disc ? "T:\\links_scan.bin" : "d:\\links_scan.bin")
#else
#define LINK_MEMORY_PATH "d:\\links_scan.bin"
#endif

void hmp_links_scan_begin(void)
{
	unsigned long head[2], got = 0;
	HANDLE file = CreateFileA(LINK_MEMORY_PATH, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);

	links.scanning = TRUE;
	links.scanned = links.memory = NULL;
	links.scanned_count = links.scanned_capacity = links.scanned_read = links.memory_count = 0;
	if (file == INVALID_HANDLE_VALUE)
		return;
	if (ReadFile(file, head, sizeof(head), &got, NULL) && got == sizeof(head) && head[0] == LINK_MEMORY_MAGIC &&
		head[1] && head[1] <= LINK_MAXIMUM &&
		(links.memory = (struct link_scanned *)oxbox_pages_take(head[1] * sizeof(*links.memory))) != NULL)
	{
		if (ReadFile(file, links.memory, head[1] * sizeof(*links.memory), &got, NULL) && got == head[1] * sizeof(*links.memory))
			links.memory_count = (long)head[1];
	}
	CloseHandle(file);
}

/* a link file the scan met in folder map map_key's folder (path: its whole path) */
void hmp_links_scan_file(long map_key, char const *key, char const *path, char const *name, unsigned long size,
	unsigned long time_low, unsigned long time_high)
{
	struct link_scanned *scanned;
	long k;

	if (!links.scanning || !link_file_name(name))
		return;
	if (links.scanned_count >= links.scanned_capacity)
	{
		/* (grown in place a page at a time) */
		unsigned long bytes = ((unsigned long)(links.scanned_count + 1) * sizeof(*links.scanned) + 4095) & ~4095ul;

		if (links.scanned_count >= LINK_MAXIMUM ||
			(!links.scanned && !(links.scanned = (struct link_scanned *)oxbox_pages_reserve(LINK_MAXIMUM * sizeof(*links.scanned)))) ||
			!oxbox_pages_commit(links.scanned, bytes))
		{
			return;
		}
		links.scanned_capacity = (long)(bytes / sizeof(*links.scanned));
	}
	scanned = &links.scanned[links.scanned_count++];
	scanned->map_key = map_key;
	scanned->key_hash = link_name_hash(key);
	scanned->size = size;
	scanned->time_low = time_low;
	scanned->time_high = time_high;
	scanned->entry.file_hash = link_name_hash(name);
	for (k = 0; k < links.memory_count; k++)
	{
		struct link_scanned const *kept = &links.memory[k];

		if (kept->key_hash == scanned->key_hash && kept->entry.file_hash == scanned->entry.file_hash &&
			kept->size == size && kept->time_low == time_low && kept->time_high == time_high)
		{
			scanned->entry = kept->entry;
			scanned->entry.map_index = NONE;
			return;
		}
	}
	{
		struct link_header header;

		memset(&header, 0, sizeof(header));
		header.first = TRUE;
		if (!link_lines(path, link_header_line, &header) || !header.valid || !header.pc_named || !header.xbox_named)
			header.entry.kind = 0;
		header.entry.file_hash = scanned->entry.file_hash;
		header.entry.map_index = NONE;
		scanned->entry = header.entry;
	}
	links.scanned_read++;
}

/* (a folder the scan looked in that wasn't a map after all: its link files dropped) */
long hmp_links_scan_mark(void) { return links.scanned_count; }
void hmp_links_scan_drop(long mark) { if (links.scanning && mark <= links.scanned_count) links.scanned_count = mark; }

/* folder map map_index's place in the scan's list (its key as the scan held it): its links found */
void hmp_links_scan_map(long map_index, long map_key)
{
	long k;

	for (k = 0; k < links.scanned_count; k++)
		if (links.scanned[k].map_key == map_key)
			links.scanned[k].entry.map_index = (short)map_index;
}

/* (v1.329) folder map map_index deleted and taken out of hmp_maps.c's list without a scan: its links gone, the later
maps' a place lower, in a new table put in place as a scan's is */
void hmp_links_map_removed(long map_index)
{
	struct link_table *table, *old = links.table;
	long k;

	if (!old || links.scanning)
		return;
	table = (struct link_table *)oxbox_pages_take(sizeof(*table) + (unsigned long)old->count * sizeof(table->entry[0]));
	if (!table)
		return;
	table->count = 0;
	for (k = 0; k < old->count; k++)
	{
		struct link_entry entry = old->entry[k];

		if (entry.map_index == map_index)
			continue;
		if (entry.map_index > map_index)
			entry.map_index--;
		table->entry[table->count++] = entry;
	}
	links.table = table;
	__sync_synchronize();
	while (links.readers)
		Sleep(0);
	oxbox_pages_free(old);
}

/* the scan done: the index built and put in place, links_scan.bin written again when it learned something */
void hmp_links_scan_end(long map_count)
{
	struct link_table *table;
	long k, count = 0;

	if (!links.scanning)
		return;
	links.scanning = FALSE;
	for (k = 0; k < links.scanned_count; k++)
		if (links.scanned[k].entry.kind && links.scanned[k].entry.map_index != NONE)
			count++;
	table = (struct link_table *)oxbox_pages_take(sizeof(*table) + (unsigned long)count * sizeof(table->entry[0]));
	if (table)
	{
		for (k = 0; k < links.scanned_count; k++)
		{
			struct link_scanned const *scanned = &links.scanned[k];

			if (scanned->entry.kind && scanned->entry.map_index != NONE)
				table->entry[table->count++] = scanned->entry;
		}
	}
	{
		struct link_table *old = links.table;

		links.table = table;
		__sync_synchronize();
		while (links.readers)
			Sleep(0);
		oxbox_pages_free(old);
	}
	if (links.scanned_read || links.scanned_count != links.memory_count)
	{
		unsigned long head[2], put;
		HANDLE file = CreateFileA(LINK_MEMORY_PATH, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);

		if (file != INVALID_HANDLE_VALUE)
		{
			head[0] = LINK_MEMORY_MAGIC;
			head[1] = (unsigned long)links.scanned_count;
			WriteFile(file, head, sizeof(head), &put, NULL);
			WriteFile(file, links.scanned, head[1] * sizeof(*links.scanned), &put, NULL);
			CloseHandle(file);
		}
	}
	hmp_log("links: %ld of %ld folder maps (%ld files, %ld read)", table ? table->count : 0L, map_count,
		links.scanned_count, links.scanned_read);
	oxbox_pages_free(links.scanned);
	oxbox_pages_free(links.memory);
	links.scanned = NULL;
	links.memory = NULL;
	links.scanned_count = links.scanned_capacity = links.memory_count = 0;
}

int oxbox_online_stock_map(char const *map);   /* (hmp_online.c: one of the Xbox's 13 multiplayer levels) */

/* the link for a PC map (version 0: any version; mcc: the record's 64 bytes of MCC identity, or NULL); NULL for none */
/* the table, held while it's read (any thread); links_let_go after */
static struct link_table const *links_hold(void)
{
	__sync_fetch_and_add(&links.readers, 1);
	return links.table;
}
static void links_let_go(void) { __sync_fetch_and_sub(&links.readers, 1); }

static struct link_entry const *links_look(struct link_table const *table, char const *name, unsigned long version,
	byte const *mcc);
static struct link_entry const *links_find(char const *name, unsigned long version, byte const *mcc)
{
	struct link_entry const *entry = links_look(links_hold(), name, version, mcc);

	links_let_go();
	return entry;
}

static struct link_entry const *links_look(struct link_table const *table, char const *name, unsigned long version,
	byte const *mcc)
{
	short kind = link_kind_of(name);
	unsigned long name_hash;
	long index;

	/* (a name with no custom_maps\ or mcc_maps\: an online listing's, which carries the map's last part alone: any
	link whose PC map ends so, for the games list; the join's settings name it whole, and decide) */
	if ((!kind && (version || !name || !name[0] || name[0] == '+' || oxbox_online_stock_map(name))) || !table)
		return NULL;
	name_hash = link_match_hash(name, kind ? kind : _link_kind_mcc);
	for (index = 0; index < table->count; index++)
	{
		struct link_entry const *entry = &table->entry[index];

		if (!kind)
		{
			if (entry->leaf_hash == name_hash)
				return entry;
			continue;
		}
		if (entry->kind != kind || entry->name_hash != name_hash)
			continue;
		if (!version)
			return entry;
		if (entry->version != version)
			continue;
		if (kind == _link_kind_mcc && mcc)
		{
			/* (the map's and its resources' contents: a package's metadata changes no gameplay, so it isn't
			matched, nor is the package's folder name) */
			unsigned long content = (unsigned long)mcc[0] << 24 | (unsigned long)mcc[1] << 16 |
				(unsigned long)mcc[2] << 8 | mcc[3];

			if (entry->content != content)
				continue;
		}
		return entry;
	}
	return NULL;
}

/* the size of a file (0: none) */
static unsigned long file_size_of(char const *path)
{
	HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	unsigned long size;

	if (file == INVALID_HANDLE_VALUE)
		return 0;
	size = GetFileSize(file, NULL);
	CloseHandle(file);
	return size == 0xFFFFFFFFUL ? 0 : size;
}

/* the joined game's link file's path (FALSE: gone) */
static boolean link_path(char *path, long size)
{
	char pattern[300], folder[300];
	WIN32_FIND_DATAA find;
	HANDLE handle;
	boolean found = FALSE;
	char *slash;

	if (!hmp_map_folder_file(links.key, "*", pattern, sizeof(pattern)))
		return FALSE;
	handle = FindFirstFileA(pattern, &find);
	if (handle == INVALID_HANDLE_VALUE)
		return FALSE;
	strcpy(folder, pattern);
	slash = strrchr(folder, '\\');
	if (slash)
		*slash = 0;
	do
	{
		if (!(find.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && link_file_name(find.cFileName) &&
			link_name_hash(find.cFileName) == links.file_hash &&
			(long)(strlen(folder) + strlen(find.cFileName) + 2) <= size)
		{
			sprintf(path, "%s\\%s", folder, find.cFileName);
			found = TRUE;
		}
	}
	while (!found && FindNextFileA(handle, &find));
	CloseHandle(handle);
	return found;
}

struct link_tags
{
	long pc_highest, xbox_highest;
	boolean fill;
	long checked, wrong;                     /* (fill) the Xbox tags whose path the map has at that ID, and not */
};

char const *cache_file_tag_name_if_any(long tag_index);

/* whether two tag paths are the same (case, and '/' for '\\', aside) */
static boolean same_path(char const *a, char const *b)
{
	for (; *a && *b; a++, b++)
	{
		int x = lower((unsigned char)*a), y = lower((unsigned char)*b);

		if (x == '/')
			x = '\\';
		if (y == '/')
			y = '\\';
		if (x != y)
			return FALSE;
	}
	return !*a && !*b;
}

/* a tag line: the highest tag index of each map (counting), or the tables' entries (fill) */
static boolean link_tag_line(void *context, char const *line)
{
	struct link_tags *tags = (struct link_tags *)context;
	char word[16], group[16], pc_text[16], xbox_text[16];
	char const *rest = next_word(line, word, sizeof(word));
	unsigned long pc_id, xbox_id;

	if (strcmp(word, "tag"))
		return TRUE;
	rest = next_word(rest, group, sizeof(group));
	rest = next_word(rest, pc_text, sizeof(pc_text));
	rest = next_word(rest, xbox_text, sizeof(xbox_text));
	if (!strcmp(pc_text, "-") || !strcmp(xbox_text, "-") || !pc_text[0] || !xbox_text[0])
		return TRUE;
	pc_id = strtoul(pc_text, NULL, 16);
	xbox_id = strtoul(xbox_text, NULL, 16);
	if (!tags->fill)
	{
		tags->pc_highest = MAX(tags->pc_highest, (long)(pc_id & 0xFFFF));
		tags->xbox_highest = MAX(tags->xbox_highest, (long)(xbox_id & 0xFFFF));
		return TRUE;
	}
	/* (the Xbox map's tag must be the map's own at that ID: the link is checked against the loaded map, not by its
	xbox line's size and hash, which Halo Map Porter writes before its last steps) */
	{
		char const *name = cache_file_tag_name_if_any((long)xbox_id);

		while (*rest == ' ' || *rest == '\t')
			rest++;
		if (name && same_path(name, rest))
			tags->checked++;
		else
		{
			if (tags->wrong < 3)
				hmp_log("links: the link's tag %08lx %s isn't the map's (%s)", xbox_id, rest,
					name ? name : "no such tag");
			tags->wrong++;
			return TRUE;
		}
	}
	if ((long)(pc_id & 0xFFFF) < links.to_xbox_count)
		links.to_xbox[pc_id & 0xFFFF] = (long)xbox_id;
	if ((long)(xbox_id & 0xFFFF) < links.to_ce_count)
		links.to_ce[xbox_id & 0xFFFF] = (long)pc_id;
	return TRUE;
}

/* leaves the game, saying why */
static void links_refuse(wchar_t const *why)
{
	/* (once: the settings that made it come again before it has gone) */
	if (links.refused_time && GetTickCount() - links.refused_time < 5000)
		return;
	links.refused_time = GetTickCount();
	display_error_text_when_main_menu_loaded(why);
	network_game_client_all_local_players_have_quit();
}

static long links_translate(long const *table, long count, long tag)
{
	long index;

	if (tag == NONE || !table)
		return NONE;
	index = tag & 0xFFFF;
	return index < count ? table[index] : NONE;
}

/* ---------- public code */

/* (v1.224) the map library's, while ONLINE PLAY's list has OXUPD loaded (net/oxbox_library.c sets them): whether a
PC game's map is one the library has a port of, what its row says, and A on it (the port got first) */
int (*oxbox_library_listed)(char const *map);
int (*oxbox_library_join)(char const *map, unsigned char const *identifier);
int (*oxbox_library_row)(unsigned char const *identifier, char const *map, unsigned short *name, int size);
/* (v1.260) the library's picture of a listed game's map (a PC game's, or a folder map's "+pack/folder"): its number in
the pictures file (d:\updater\library_pictures.bin, checked against the list), -1 none; *changed: a new file */
int (*oxbox_library_picture)(char const *map, int *changed);

/* (for oxbox_library.c: the hash, kind and "a link here" of hmp_links.c's own) */
unsigned long hmp_links_hash(char const *name, int kind) { return link_match_hash(name, (short)kind); }
int hmp_links_kind(char const *name) { return link_kind_of(name); }
int hmp_links_have(char const *map) { return map && map[0] != '+' && links_find(map, 0, NULL) != NULL; }

/* whether the games list shows a PC game on this map: a Custom Edition or MCC map this Xbox has a link for (or the map
library has a port of: oxbox_library_listed) */
boolean hmp_links_listed(char const *map)
{
	struct link_table const *table;
	long map_index, index;
	boolean listed = FALSE;

	if (!map || map[0] != '+')
		return links_find(map, 0, NULL) != NULL || (oxbox_library_listed && oxbox_library_listed(map));
	/* (one already named by its port: an advertisement's, network_client_message_handler.c) */
	map_index = hmp_maps_find(map);
	if (map_index == NONE)
		return FALSE;
	table = links_hold();
	for (index = 0; table && index < table->count && !listed; index++)
		listed = table->entry[index].map_index == map_index;
	links_let_go();
	return listed;
}

/* the name the games list shows for a PC game's map: its Xbox port's key for a linked one (FALSE: as it is) */
boolean hmp_links_shown_name(char const *map, char *name, long size)
{
	struct link_entry const *entry = links_find(map, 0, NULL);
	char const *key = entry ? hmp_maps_key(entry->map_index) : NULL;

	if (!key || (long)strlen(key) >= size)
		return FALSE;
	strcpy(name, key);
	return TRUE;
}

/* joining or in a PC game (its settings, as the Xbox's, with the record's 64 bytes of MCC identity): a Custom Edition
or MCC map's game named by its Xbox port, the link the game's; FALSE when this Xbox has no link for the map at that
version (it leaves, saying so). Any other map's: TRUE, no link */
boolean hmp_links_join(struct network_game *game, byte const *mcc)
{
	struct link_entry const *entry;
	char path[300];
	char const *key;

	if (!link_kind_of(game->map.name))
	{
		links.active = FALSE;
		return TRUE;
	}
	entry = links_find(game->map.name, (unsigned long)game->map.version, mcc);
	key = entry ? hmp_maps_key(entry->map_index) : NULL;
	if (!key || strlen(key) >= sizeof(links.key))
	{
		hmp_log("links: no link here for %s (version %08lx): not joined", game->map.name,
			(unsigned long)game->map.version);
		links.active = FALSE;
		/* ((v1.234) the kind said: a games list row shows a port by the listing's short name, which a port of the other
		kind's map, or another map of that name, can share. An MCC server's Delta Ruins (CE Digsite's) showed the picture
		of a port of Custom Edition's Delta Ruins, a different map, then this said "no port" with no why) */
		links_refuse(links_find(game->map.name, 0, NULL) ?
			L"The host's copy of this map is another version than the one your Xbox port is linked to." :
			link_kind_of(game->map.name) == _link_kind_mcc ?
			L"No port on your Xbox is linked to this game's MCC map (one made from its Custom Edition version doesn't count)." :
			L"No port on your Xbox is linked to this game's Custom Edition map.");
		return FALSE;
	}
	/* (its file there; that it's the map the link is for is checked as it loads, tag by tag: hmp_links_memory) */
	if (!hmp_map_file_path(key, path, sizeof(path)) || !file_size_of(path))
	{
		hmp_log("links: %s's port %s has no map file: not joined", game->map.name, key);
		links.active = FALSE;
		links_refuse(L"Your Xbox has no port of this game's map.");
		return FALSE;
	}
	if (!links.active || strcmp(links.key, key) || links.file_hash != entry->file_hash)
	{
		hmp_log("links: %s (version %08lx) played on %s", game->map.name, (unsigned long)game->map.version, key);
		links.to_xbox = links.to_ce = NULL;
		links.scratch = NULL;
	}
	strcpy(links.key, key);
	csstrncpy(links.pc_name, game->map.name, sizeof(links.pc_name) - 1);
	links.file_hash = entry->file_hash;
	links.active = TRUE;
	csmemset(game->map.name, 0, sizeof(game->map.name));
	csstrncpy(game->map.name, key, sizeof(game->map.name) - 1);
	game->map.version = (long)hmp_share_map_version(key);
	return TRUE;
}

/* the PC map's name for this Xbox's port of it in the linked game joined (the host's name for the map: the precached
report, network_client_manager.c); FALSE: not the linked game's map */
boolean hmp_links_pc_name(char const *map, char *name, long size)
{
	if (!links.active || !map || csstrcasecmp(map, links.key) || (long)strlen(links.pc_name) >= size)
		return FALSE;
	strcpy(name, links.pc_name);
	return TRUE;
}

/* the client left (or joined another game): no link */
void hmp_links_clear(void)
{
	links.active = FALSE;
	links.to_xbox = links.to_ce = NULL;
	links.scratch = NULL;
}

/* as a map loads (cache_files.c): the joined linked game's tables read into the start of the AI's pools' room the
map leaves (*idle, whole 16 KB pages: before the rest goes to the texture cache), none otherwise */
void hmp_links_memory(void **idle, long *idle_size)
{
	struct network_game *game;
	struct link_tags tags;
	char path[300];
	long bytes, index;

	links.to_xbox = links.to_ce = NULL;
	links.scratch = NULL;
	if (!idle || !links.active || game_connection() != _game_connection_network_client)
		return;
	game = network_game_get_game();
	if (!game || csstrcasecmp(game->map.name, links.key))
		return;
	memset(&tags, 0, sizeof(tags));
	tags.pc_highest = tags.xbox_highest = -1;
	if (!link_path(path, sizeof(path)) || !link_lines(path, link_tag_line, &tags) || tags.pc_highest < 0)
	{
		hmp_log("links: %s's link can't be read", links.key);
		links_refuse(L"Your Xbox port's link to this map can't be read.");
		return;
	}
	bytes = (tags.pc_highest + 1 + tags.xbox_highest + 1) * (long)sizeof(long) + LINK_SCRATCH_SIZE;
	bytes = (bytes + 0x3FFF) & ~0x3FFFL;
	if (!*idle || *idle_size < bytes)
	{
		hmp_log("links: %s's tables need %ld KB, %ld KB free here", links.key, bytes / 1024, *idle_size / 1024);
		links_refuse(L"This map's link is too big for your Xbox's memory.");
		return;
	}
	links.to_xbox = (long *)*idle;
	links.to_xbox_count = tags.pc_highest + 1;
	links.to_ce = links.to_xbox + links.to_xbox_count;
	links.to_ce_count = tags.xbox_highest + 1;
	links.scratch = (byte *)(links.to_ce + links.to_ce_count);
	for (index = 0; index < links.to_xbox_count; index++)
		links.to_xbox[index] = NONE;
	for (index = 0; index < links.to_ce_count; index++)
		links.to_ce[index] = NONE;
	tags.fill = TRUE;
	link_lines(path, link_tag_line, &tags);
	if (tags.wrong || !tags.checked)
	{
		hmp_log("links: %s's link doesn't fit the map: %ld of its tags aren't the map's", links.key, tags.wrong);
		links.to_xbox = links.to_ce = NULL;
		links.scratch = NULL;
		links_refuse(L"Your Xbox port of this map isn't the one its link is for.");
		return;
	}
	*idle = (byte *)*idle + bytes;
	*idle_size -= bytes;
	hmp_log("links: %s's tables read (%ld tags, all the map's; %ld KB)", links.key, tags.checked, bytes / 1024);
}

/* whether this Xbox plays a linked game, its tables read */
boolean linked_map_active(void)
{
	return links.active && links.to_xbox && game_connection() == _game_connection_network_client;
}

/* a whole message's room for a translated copy of the host's (linked_map_active) */
void *linked_map_scratch(word size)
{
	return links.scratch && size <= LINK_SCRATCH_SIZE ? links.scratch : NULL;
}

/* a tag ID of the PC map as the Xbox map's, and back (NONE: none there) */
long linked_map_tag_to_xbox(long tag)
{
	return links_translate(links.to_xbox, links.to_xbox_count, tag);
}

long linked_map_tag_to_ce(long tag)
{
	return links_translate(links.to_ce, links.to_ce_count, tag);
}

#endif
