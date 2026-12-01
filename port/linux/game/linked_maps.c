/*
LINKED_MAPS.C

A dedicated server's linked maps: a Custom Edition map and its Xbox port played together, the server and its PCs on
the Custom Edition map, its Xboxes on the port (the native builds' host side; an Xbox needs nothing of its own: it plays
a folder map, as the host tells it). docs/linked_maps.md and HaloMapPorter's Perfect Conversion brief have the why.

The link. A link file (.h1ulink, Halo Map Porter's, or tools/h1ulink.py's for tests) sits in the Xbox port's folder
(maps\<folder>\, beside its .map). It names the Custom Edition map (custom_maps\<name>, its size and its hash, map
sharing's: map_share_files.c), the Xbox map (its path under the maps folder, size, hash), and every tag of both with
its tag ID in each. When the host's game is on a Custom Edition map, the folder maps' links are looked through for one
naming that map at the game's version (the first 32 bits of its hash, which the game's settings carry); its Xbox map
must be the one in that folder, of the hash the link names (worked out once a map, on the game's thread). That link is
then the game's (linked_map_key, linked_map_version), until the game's map changes.

What it does with it:
- An Xbox's copy of the game's settings names the Xbox map ("+folder", its version as an Xbox works it out:
  hmp_share_map_version) instead of the Custom Edition map (network_server_message_handler.c): the Xbox loads its own
  copy, or downloads it from the host (map_share_xbox.c serves the linked folder map).
- The tag IDs in the host's messages to an Xbox are the Xbox map's, and those in an Xbox's to the host the Custom
  Edition map's (network_distributed.c: linked_map_tag_to_xbox, linked_map_tag_to_ce). A tag not in the other map is
  NONE there.
- The scripts run on the host alone (network_coop.c's network_scripts_host_only: the two copies may carry different
  scripts).
- The game is listed for Xboxes (network_server_manager.c's oxbox_server_xbox_joinable).

An Xbox is a machine whose hardware id carries the Xbox's mark (p2p.h's P2P_XBOX_HARDWARE_ID_MARK).

An MCC link the other way round. A folder map whose link names an MCC map (its mcc line: the MCC map's name, content
SHA-256, metadata SHA-256 or -, checksum) and no Custom Edition one is played on the port, the host's own map, and its
PCs are told it's the MCC map: their copy of the game's settings names the MCC map with its checksum and content and
metadata identity, as OpenCE's MCC hosts send it, and the tag IDs go between the port's and the MCC map's. Its Xboxes
play the port as any folder map. A PC checks its own MCC files against that identity, holding its place with OpenCE's
admission messages (mcc_admission.c, its upstream state machine: answered here, on the host's side alone), and its
conversion of the map is waited for while it says it is converting (mcc_load_network.c's). MCC maps aren't sent to
PCs (they're too big): a PC without the map can't join.

The names below are kept from when the Custom Edition links were the only ones: "Xbox" is the machine on the link's
other map (an Xbox for a Custom Edition link, a PC for an MCC one), linked_map_tag_to_xbox the host's tag IDs as the
other map's, linked_map_tag_to_ce back.
*/

#if !defined(HALO_XBOX_TARGET)

/* ---------- headers */

#include "cseries.h"
#include "cseries/errors.h"
#include "networking/network_game_globals.h"
#include "networking/network_game_manager.h"
#include "networking/network_server_manager.h"
#include "networking/network_client_manager.h"

#include "../src/server_log.h" /* port: port/linux/src/server_log.c */
#include "bungie_net/common/message_header.h"
#include "network_distributed.h"
#include "mcc_admission.h"
#include "mcc_load_network.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <xtl.h>

/* ---------- constants */

#define LINK_PIECE_BYTES 0x40000
#define LINK_HASH_LABEL "OpenCE map 1"
#define LINK_MAXIMUM_TAGS 65536
#define LINK_LINE_SIZE 600
#define XBOX_HARDWARE_ID_MARK "0b0c0b0c"
/* OpenCE's MCC messages (its network_distributed.h's _distributed_message_mcc_admission and _mcc_load_progress; this
build's own message kinds end before them) */
#define LINK_MCC_ADMISSION_MESSAGE 105
#define LINK_MCC_LOAD_MESSAGE 106

enum
{
	_link_kind_custom_edition = 1,           /* the host on the Custom Edition map, its Xboxes on the port */
	_link_kind_mcc                           /* the host on the port, its PCs on the MCC map */
};

/* ---------- structures */

struct linked_tag
{
	unsigned long from, to;
};

/* ---------- globals */

static struct
{
	/* the game's map as last looked at: its level name and version */
	char looked_level[128];
	unsigned long looked_version;
	/* the host-scripts setting the last look wants, not yet told (linked_maps_update tells it: a look can come
	while the game's settings are being sent, which telling would send again from inside) */
	boolean host_scripts_pending, host_scripts;
	/* the link found (none: active FALSE) */
	boolean active;
	short kind;
	char key[40];
	char link_path[300];
	unsigned long xbox_version;
	struct linked_tag *by_first;             /* by the tag ID of a tag line's first map (Custom Edition, MCC) */
	struct linked_tag *by_second;            /* by the Xbox map's */
	long tag_count;
	/* an MCC link's: the MCC map's name and identity, as a PC's copy of the game's settings carries them */
	char mcc_name[128];
	byte mcc_content[32], mcc_metadata[32];
	unsigned long mcc_checksum;
	/* the other side's copy of the game's settings */
	struct network_game xbox_game;
	/* an MCC game's PCs: their file checks (admission) and their conversions of the map */
	boolean admission_ready;
	struct mcc_admission admission;
	unsigned long admission_revision;
	struct mcc_load_network loading;
	struct mcc_load_allowance allowances[MCC_ADMISSION_MACHINES];
} linked_maps;

/* ---------- prototypes */

void platform_log(char const *format, ...);
int halo_server_mode(void);

/* a line: a dedicated server's in its log (the web console shows it), else on the standard error */
static void linked_log(char const *format, ...)
{
	char line[400];
	va_list arguments;

	va_start(arguments, format);
	vsnprintf(line, sizeof(line), format, arguments);
	va_end(arguments);
	if (halo_server_mode())
		server_log(_server_log_info, "maps", "%s", line);
	else
		platform_log("%s", line);
}
void p2p_blake2b_256(const void *data, unsigned long size, unsigned char *digest);
boolean custom_edition_level_name(char const *level_name);
long hmp_maps_find(char const *level_name);
boolean hmp_map_file_path(char const *level_name, char *path, long size);
unsigned long hmp_share_map_version(char const *level_name);
char const *folder_map_key(long map_index);
int folder_maps_each(void (*each)(void *context, char const *key), void *context);
char const *network_game_server_machine_hardware_id(long machine_index);
void network_game_server_port_set_host_scripts(boolean host_scripts);
struct network_game *network_game_server_get_game(struct network_game_server *server);
int config_boolean(char const *name);

/* ---------- private code */

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

static int ieq(char const *a, char const *b)
{
	while (*a && lower((unsigned char)*a) == lower((unsigned char)*b)) { a++; b++; }
	return lower((unsigned char)*a) - lower((unsigned char)*b);
}

static int linked_tag_compare(void const *a, void const *b)
{
	unsigned long x = ((struct linked_tag const *)a)->from, y = ((struct linked_tag const *)b)->from;

	return x < y ? -1 : x > y;
}

/* map sharing's hash of a file (an Xbox path), as 64 hex digits; FALSE if it can't be read */
static boolean file_hash_text(char const *path, unsigned long *size, char *text)
{
	FILE *file = fopen(path, "rb");
	byte *piece;
	byte *hashes = NULL;
	long count = 0;
	long capacity = 0;
	unsigned char digest[32];
	long index;

	if (!file)
		return FALSE;
	piece = malloc(LINK_PIECE_BYTES);
	if (!piece)
	{
		fclose(file);
		return FALSE;
	}
	*size = 0;
	for (;;)
	{
		size_t got = fread(piece, 1, LINK_PIECE_BYTES, file);

		if (!got)
			break;
		if (count == capacity)
		{
			byte *grown;

			capacity = capacity ? capacity * 2 : 256;
			grown = realloc(hashes, 12 + 4 + (size_t)capacity * 32);
			if (!grown)
			{
				if (hashes)
					free(hashes);
				free(piece);
				fclose(file);
				return FALSE;
			}
			hashes = grown;
		}
		p2p_blake2b_256(piece, (unsigned long)got, hashes + 16 + count * 32);
		count++;
		*size += (unsigned long)got;
		if (got < LINK_PIECE_BYTES)
			break;
	}
	fclose(file);
	free(piece);
	if (!hashes)
	{
		hashes = malloc(16);
		if (!hashes)
			return FALSE;
	}
	memcpy(hashes, LINK_HASH_LABEL, 12);
	for (index = 0; index < 4; index++)
		hashes[12 + index] = (byte)(*size >> (index * 8));
	p2p_blake2b_256(hashes, (unsigned long)(16 + count * 32), digest);
	free(hashes);
	for (index = 0; index < 32; index++)
		sprintf(text + index * 2, "%02x", digest[index]);
	text[64] = 0;
	return TRUE;
}

/* a hash's first 32 bits, as the game's version (map_share_hash_version: 0 is 1) */
static unsigned long hash_text_version(char const *text)
{
	unsigned long version = 0;
	int index;

	for (index = 0; index < 8 && text[index]; index++)
	{
		int c = lower((unsigned char)text[index]);

		version = version << 4 | (unsigned long)(c >= 'a' ? c - 'a' + 10 : c - '0');
	}
	return version ? version : 1;
}

/* the next word of a line (spaces between), into word; the rest after it */
static char const *next_word(char const *line, char *word, int size)
{
	int length = 0;

	while (*line == ' ' || *line == '\t')
		line++;
	while (*line && *line != ' ' && *line != '\t' && *line != '\r' && *line != '\n')
	{
		if (length < size - 1)
			word[length++] = *line;
		line++;
	}
	word[length] = 0;
	return line;
}

/* a link's "ce" or "xbox" line after its first word: the name, then the size and the hash, the line's last two words.
The name may hold spaces (an Xbox port's folder: "xbox Delta Ruins\deltaruins.map 6354944 ..."), which split word by
word made the link never match */
static void name_size_hash(char const *rest, char *name, int name_size, char *size_text, int size_size, char *hash,
	int hash_size)
{
	char line[LINK_LINE_SIZE];
	int length;
	char *end, *word;

	name[0] = size_text[0] = hash[0] = 0;
	while (*rest == ' ' || *rest == '\t')
		rest++;
	snprintf(line, sizeof(line), "%s", rest);
	length = (int)strlen(line);
	while (length && strchr(" \t\r\n", line[length - 1]))
		line[--length] = 0;
	/* (the hash: the last word) */
	end = line + length;
	for (word = end; word > line && word[-1] != ' ' && word[-1] != '\t'; word--)
		;
	snprintf(hash, (size_t)hash_size, "%s", word);
	for (end = word; end > line && (end[-1] == ' ' || end[-1] == '\t'); end--)
		;
	*end = 0;
	/* (the size: the word before it) */
	for (word = end; word > line && word[-1] != ' ' && word[-1] != '\t'; word--)
		;
	snprintf(size_text, (size_t)size_size, "%s", word);
	for (end = word; end > line && (end[-1] == ' ' || end[-1] == '\t'); end--)
		;
	*end = 0;
	snprintf(name, (size_t)name_size, "%s", line);
}

struct link_search
{
	char const *level;                       /* custom_maps\<name> */
	unsigned long version;
	boolean found;
};

/* a link file's first lines: whether it names the Custom Edition map at that version (and its Xbox map's hash) */
static boolean link_header_matches(char const *path, char const *level, unsigned long version, char *xbox_hash)
{
	FILE *file = fopen(path, "r");
	char line[LINK_LINE_SIZE];
	boolean ce_matches = FALSE, xbox_named = FALSE, first = TRUE;

	if (!file)
		return FALSE;
	while (fgets(line, sizeof(line), file))
	{
		char word[160], name[160], size_text[32], hash[80];
		char const *rest;

		if (first)
		{
			first = FALSE;
			if (strncmp(line, "h1u-link 1", 10))
				break;
			continue;
		}
		rest = next_word(line, word, sizeof(word));
		if (!strcmp(word, "ce"))
		{
			name_size_hash(rest, name, sizeof(name), size_text, sizeof(size_text), hash, sizeof(hash));
			ce_matches = !ieq(name, level) && strlen(hash) == 64 && hash_text_version(hash) == version;
		}
		else if (!strcmp(word, "xbox"))
		{
			name_size_hash(rest, name, sizeof(name), size_text, sizeof(size_text), hash, sizeof(hash));
			if (strlen(hash) == 64)
			{
				strcpy(xbox_hash, hash);
				xbox_named = TRUE;
			}
		}
		else if (!strcmp(word, "tag"))
			break;
	}
	fclose(file);
	return ce_matches && xbox_named;
}

/* parses a link's tag lines into the tables */
static boolean link_read_tags(char const *path)
{
	FILE *file = fopen(path, "r");
	char line[LINK_LINE_SIZE];
	long capacity = 0;
	long count = 0;
	struct linked_tag *tags = NULL;

	if (!file)
		return FALSE;
	while (fgets(line, sizeof(line), file))
	{
		char word[16], group[16], ce_text[16], xbox_text[16];
		char const *rest = next_word(line, word, sizeof(word));

		if (strcmp(word, "tag"))
			continue;
		rest = next_word(rest, group, sizeof(group));
		rest = next_word(rest, ce_text, sizeof(ce_text));
		next_word(rest, xbox_text, sizeof(xbox_text));
		if (!strcmp(ce_text, "-") || !strcmp(xbox_text, "-"))
			continue;
		if (count == capacity)
		{
			struct linked_tag *grown;

			if (capacity >= LINK_MAXIMUM_TAGS)
				break;
			capacity = capacity ? capacity * 2 : 1024;
			grown = realloc(tags, (size_t)capacity * sizeof(*tags));
			if (!grown)
			{
				if (tags)
					free(tags);
				fclose(file);
				return FALSE;
			}
			tags = grown;
		}
		tags[count].from = strtoul(ce_text, NULL, 16);
		tags[count].to = strtoul(xbox_text, NULL, 16);
		count++;
	}
	fclose(file);
	/* (the game's free halts on a null pointer: cseries.h's match_free) */
	if (linked_maps.by_first)
		free(linked_maps.by_first);
	if (linked_maps.by_second)
		free(linked_maps.by_second);
	linked_maps.by_first = tags;
	linked_maps.by_second = count ? malloc((size_t)count * sizeof(*tags)) : NULL;
	linked_maps.tag_count = count;
	if (count && !linked_maps.by_second)
	{
		linked_maps.tag_count = 0;
		return FALSE;
	}
	if (count)
	{
		long index;

		for (index = 0; index < count; index++)
		{
			linked_maps.by_second[index].from = tags[index].to;
			linked_maps.by_second[index].to = tags[index].from;
		}
		qsort(linked_maps.by_first, (size_t)count, sizeof(*tags), linked_tag_compare);
		qsort(linked_maps.by_second, (size_t)count, sizeof(*tags), linked_tag_compare);
	}
	return TRUE;
}

/* a folder map: whether one of its link files links the game's Custom Edition map, which becomes the game's link */
static void link_search_folder(void *context, char const *key)
{
	struct link_search *search = context;
	char map_path[300], pattern[300], folder[300], link_path[300];
	char xbox_hash[80], hash[80];
	WIN32_FIND_DATAA find;
	HANDLE handle;
	char *slash;

	if (search->found || !hmp_map_file_path(key, map_path, sizeof(map_path)))
		return;
	snprintf(folder, sizeof(folder), "%s", map_path);
	slash = strrchr(folder, '\\');
	if (!slash)
		return;
	*slash = 0;
	snprintf(pattern, sizeof(pattern), "%s\\*.h1ulink", folder);
	handle = FindFirstFileA(pattern, &find);
	if (handle == INVALID_HANDLE_VALUE)
		return;
	do
	{
		unsigned long size = 0;

		if (find.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			continue;
		snprintf(link_path, sizeof(link_path), "%s\\%s", folder, find.cFileName);
		if (!link_header_matches(link_path, search->level, search->version, xbox_hash))
			continue;
		/* (the folder's .map must be the Xbox map the link names) */
		if (!file_hash_text(map_path, &size, hash) || ieq(hash, xbox_hash))
		{
			linked_log("linked maps: %s names %s, but %s isn't the Xbox map it names (another build?)", link_path,
				search->level, map_path);
			continue;
		}
		if (!link_read_tags(link_path))
			continue;
		snprintf(linked_maps.key, sizeof(linked_maps.key), "%s", key);
		snprintf(linked_maps.link_path, sizeof(linked_maps.link_path), "%s", link_path);
		linked_maps.xbox_version = hmp_share_map_version(key);
		linked_maps.kind = _link_kind_custom_edition;
		linked_maps.active = TRUE;
		search->found = TRUE;
		linked_log("linked maps: %s (version %08lx) is linked to the Xbox map %s (version %08lx, %ld tags in both): %s",
			search->level, search->version, key, linked_maps.xbox_version, linked_maps.tag_count, link_path);
		break;
	}
	while (FindNextFileA(handle, &find));
	CloseHandle(handle);
}

/* 64 hex digits as 32 bytes ("-": zeros); FALSE for anything else */
static boolean hex_bytes(char const *text, byte *bytes)
{
	int index;

	csmemset(bytes, 0, 32);
	if (!strcmp(text, "-"))
		return TRUE;
	if (strlen(text) != 64)
		return FALSE;
	for (index = 0; index < 64; index++)
	{
		int c = lower((unsigned char)text[index]);
		int value = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;

		if (value < 0)
			return FALSE;
		bytes[index / 2] = (byte)(bytes[index / 2] << 4 | value);
	}
	return TRUE;
}

/* a link file's first lines: an MCC link's (its mcc line, and its Xbox map's hash), into the globals' MCC identity */
static boolean link_mcc_header(char const *path, char *xbox_hash)
{
	FILE *file = fopen(path, "r");
	char line[LINK_LINE_SIZE];
	boolean mcc_named = FALSE, xbox_named = FALSE, first = TRUE;

	if (!file)
		return FALSE;
	while (fgets(line, sizeof(line), file))
	{
		char word[160], name[160], content[80], metadata[80], checksum[32], size_text[32], hash[80];
		char const *rest;

		if (first)
		{
			first = FALSE;
			if (strncmp(line, "h1u-link 1", 10))
				break;
			continue;
		}
		rest = next_word(line, word, sizeof(word));
		if (!strcmp(word, "mcc"))
		{
			rest = next_word(rest, name, sizeof(name));
			rest = next_word(rest, content, sizeof(content));
			rest = next_word(rest, metadata, sizeof(metadata));
			next_word(rest, checksum, sizeof(checksum));
			mcc_named = !strncmp(name, "mcc_maps\\", 9) && strlen(name) < sizeof(linked_maps.mcc_name) &&
				strcmp(content, "-") && hex_bytes(content, linked_maps.mcc_content) &&
				hex_bytes(metadata, linked_maps.mcc_metadata) && checksum[0];
			if (mcc_named)
			{
				csmemset(linked_maps.mcc_name, 0, sizeof(linked_maps.mcc_name));
				snprintf(linked_maps.mcc_name, sizeof(linked_maps.mcc_name), "%s", name);
				linked_maps.mcc_checksum = strtoul(checksum, NULL, 16);
			}
		}
		else if (!strcmp(word, "xbox"))
		{
			name_size_hash(rest, name, sizeof(name), size_text, sizeof(size_text), hash, sizeof(hash));
			if (strlen(hash) == 64)
			{
				strcpy(xbox_hash, hash);
				xbox_named = TRUE;
			}
		}
		else if (!strcmp(word, "tag"))
			break;
	}
	fclose(file);
	return mcc_named && xbox_named;
}

/* the host's game on a folder map: whether a link in its folder names an MCC map, which becomes the game's link */
static boolean link_mcc_search(char const *key)
{
	char map_path[300], pattern[300], folder[300], link_path[300];
	char xbox_hash[80], hash[80];
	WIN32_FIND_DATAA find;
	HANDLE handle;
	boolean found = FALSE;
	char *slash;

	if (!hmp_map_file_path(key, map_path, sizeof(map_path)))
		return FALSE;
	snprintf(folder, sizeof(folder), "%s", map_path);
	if ((slash = strrchr(folder, '\\')) == NULL)
		return FALSE;
	*slash = 0;
	snprintf(pattern, sizeof(pattern), "%s\\*.h1ulink", folder);
	handle = FindFirstFileA(pattern, &find);
	if (handle == INVALID_HANDLE_VALUE)
		return FALSE;
	do
	{
		unsigned long size = 0;

		if (find.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			continue;
		snprintf(link_path, sizeof(link_path), "%s\\%s", folder, find.cFileName);
		if (!link_mcc_header(link_path, xbox_hash))
			continue;
		if (!file_hash_text(map_path, &size, hash) || ieq(hash, xbox_hash))
		{
			linked_log("linked maps: %s names %s, but %s isn't the Xbox map it names (another build?)", link_path,
				linked_maps.mcc_name, map_path);
			continue;
		}
		if (!link_read_tags(link_path))
			continue;
		snprintf(linked_maps.key, sizeof(linked_maps.key), "%s", key);
		snprintf(linked_maps.link_path, sizeof(linked_maps.link_path), "%s", link_path);
		linked_maps.xbox_version = hmp_share_map_version(key);
		linked_maps.kind = _link_kind_mcc;
		linked_maps.active = TRUE;
		found = TRUE;
		linked_log("linked maps: %s is played as the MCC map %s (checksum %08lx, %ld tags in both) for PCs: %s", key,
			linked_maps.mcc_name, linked_maps.mcc_checksum, linked_maps.tag_count, link_path);
	}
	while (!found && FindNextFileA(handle, &find));
	CloseHandle(handle);
	return found;
}

static long linked_tag_find(struct linked_tag const *table, unsigned long tag)
{
	long low = 0, high = linked_maps.tag_count - 1;

	while (low <= high)
	{
		long middle = (low + high) / 2;

		if (table[middle].from == tag)
			return middle;
		if (table[middle].from < tag)
			low = middle + 1;
		else
			high = middle - 1;
	}
	return NONE;
}

static long linked_tag_translate(struct linked_tag const *table, long tag)
{
	long index;

	if (!linked_maps.active || tag == NONE || !table)
		return tag;
	index = linked_tag_find(table, (unsigned long)tag);
	if (index == NONE)
	{
		/* (the same tag at another salt: by its index alone) */
		long scan;

		for (scan = 0; scan < linked_maps.tag_count; scan++)
		{
			if ((table[scan].from & 0xFFFF) == ((unsigned long)tag & 0xFFFF))
				return (long)table[scan].to;
		}
		return NONE;
	}
	return (long)table[index].to;
}

static void mcc_update(void);

static void host_scripts_want(boolean host_scripts)
{
	linked_maps.host_scripts = host_scripts;
	linked_maps.host_scripts_pending = TRUE;
}

/* the host's game's link, looked for again when its map has changed since the last look. Every public question
about the link asks this first: a new map's settings go to the machines as the map is chosen
(network_game_server_change_map_name), before the frame's linked_maps_update, and an Xbox sent the Custom Edition
map's own name (no link looked for yet) left the game, saying it had no port of the map */
static void linked_maps_look(void)
{
	struct network_game_server *server = global_network_game_server_get();
	struct network_game *game = server ? network_game_server_get_game(server) : NULL;
	struct link_search search;

	if (!server || !game || !game->map.name[0])
	{
		linked_maps.looked_level[0] = 0;
		linked_maps.active = FALSE;
		return;
	}
	if (!strcmp(linked_maps.looked_level, game->map.name) && linked_maps.looked_version == (unsigned long)game->map.version)
		return;
	snprintf(linked_maps.looked_level, sizeof(linked_maps.looked_level), "%s", game->map.name);
	linked_maps.looked_version = (unsigned long)game->map.version;
	linked_maps.active = FALSE;
	linked_maps.admission_revision++;
	/* (a folder map: an MCC link of its own, its PCs on the MCC map) */
	if (game->map.name[0] == '+' && halo_server_mode())
	{
		boolean found = link_mcc_search(game->map.name);

		host_scripts_want(found || config_boolean("server.host_scripts"));
		return;
	}
	if (!custom_edition_level_name(game->map.name) || !game->map.version)
	{
		host_scripts_want(config_boolean("server.host_scripts") != 0);
		return;
	}
	search.level = game->map.name;
	search.version = (unsigned long)game->map.version;
	search.found = FALSE;
	folder_maps_each(link_search_folder, &search);
	if (!search.found)
		linked_log("linked maps: no link for %s (version %08lx): Xboxes can't join its games", game->map.name,
			(unsigned long)game->map.version);
	/* (a linked game's scripts run on the host alone, the two maps' copies of them perhaps not the same:
	network_coop.c's network_scripts_host_only; else as server.host_scripts says) */
	host_scripts_want(search.found || config_boolean("server.host_scripts"));
}

/* ---------- public code */

/* every frame (map_share_xbox_update): the host's game's link, looked for again when its map changes */
void linked_maps_update(void)
{
	mcc_update();
	linked_maps_look();
	if (linked_maps.host_scripts_pending)
	{
		linked_maps.host_scripts_pending = FALSE;
		network_game_server_port_set_host_scripts(linked_maps.host_scripts);
	}
}

/* a folder map's link (a .h1ulink in its folder): the Custom Edition map it names, its name (custom_maps\<name>'s)
and its file's size. A dedicated server asked for the folder map hosts that map instead, linked to it, so PCs see its
own name, not the folder map's key (server_rotation.c's server_rotation_resolve); FALSE for none */
boolean linked_maps_custom_edition_of(char const *key, char *name, int size, unsigned long *file_size)
{
	char map_path[300], pattern[300], folder[300], link_path[300], line[LINK_LINE_SIZE];
	WIN32_FIND_DATAA find;
	HANDLE handle;
	boolean found = FALSE;
	char *slash;

	if (!key || key[0] != '+' || !hmp_map_file_path(key, map_path, sizeof(map_path)))
		return FALSE;
	snprintf(folder, sizeof(folder), "%s", map_path);
	if ((slash = strrchr(folder, '\\')) == NULL)
		return FALSE;
	*slash = 0;
	snprintf(pattern, sizeof(pattern), "%s\\*.h1ulink", folder);
	handle = FindFirstFileA(pattern, &find);
	if (handle == INVALID_HANDLE_VALUE)
		return FALSE;
	do
	{
		FILE *file;
		boolean first = TRUE;

		if (find.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			continue;
		snprintf(link_path, sizeof(link_path), "%s\\%s", folder, find.cFileName);
		if ((file = fopen(link_path, "r")) == NULL)
			continue;
		while (!found && fgets(line, sizeof(line), file))
		{
			char word[160], level[160], size_text[32];
			char const *rest;

			if (first)
			{
				first = FALSE;
				if (strncmp(line, "h1u-link 1", 10))
					break;
				continue;
			}
			rest = next_word(line, word, sizeof(word));
			if (!strcmp(word, "tag"))
				break;
			if (strcmp(word, "ce"))
				continue;
			{
				char hash[80];

				name_size_hash(rest, level, sizeof(level), size_text, sizeof(size_text), hash, sizeof(hash));
			}
			if (!custom_edition_level_name(level) || !strchr(level, '\\'))
				break;
			snprintf(name, (size_t)size, "%s", strchr(level, '\\') + 1);
			*file_size = strtoul(size_text, NULL, 10);
			found = name[0] != 0;
		}
		fclose(file);
	}
	while (!found && FindNextFileA(handle, &find));
	CloseHandle(handle);
	return found;
}

/* whether the host's game is on a linked map: its Xbox map's key and version */
boolean linked_map_active(void)
{
	linked_maps_look();
	return linked_maps.active;
}

/* (a Custom Edition link's alone: an MCC link's game is on the Xbox map itself, which its settings and advertisement
name in full; the advertisement's linked key has 18 bytes) */
char const *linked_map_key(void)
{
	linked_maps_look();
	return linked_maps.active && linked_maps.kind != _link_kind_mcc ? linked_maps.key : NULL;
}

/* the map a game's listing names for PCs: an MCC link's MCC map, else the game's own */
char const *linked_map_listed_name(char const *map_name)
{
	linked_maps_look();
	return linked_maps.active && linked_maps.kind == _link_kind_mcc ? linked_maps.mcc_name : map_name;
}

unsigned long linked_map_version(void)
{
	linked_maps_look();
	return linked_maps.active ? linked_maps.xbox_version : 0;
}

/* the name the link's other side plays the game's map by: the Xbox map's key (a Custom Edition link), the MCC map's
name (an MCC link); NULL for none. A machine saying it precached that has the game's map */
char const *linked_map_other_name(void)
{
	linked_maps_look();
	if (!linked_maps.active)
		return NULL;
	return linked_maps.kind == _link_kind_mcc ? linked_maps.mcc_name : linked_maps.key;
}

/* whether a machine of the host's game plays the link's other map: an Xbox (its hardware id's mark) for a Custom
Edition link, a PC for an MCC one */
boolean linked_map_machine_is_xbox(long machine_index)
{
	char const *id;
	boolean console;

	linked_maps_look();
	if (!linked_maps.active || machine_index < 0)
		return FALSE;
	id = network_game_server_machine_hardware_id(machine_index);
	console = id && !strncmp(id, XBOX_HARDWARE_ID_MARK, sizeof(XBOX_HARDWARE_ID_MARK) - 1);
	if (linked_maps.kind != _link_kind_mcc)
		return console;
	/* (a PC: not the host's own machine, which plays the port) */
	{
		struct network_game_client *client = global_network_game_client_get();

		return !console && (!client || network_game_client_get_machine_index(client) != machine_index);
	}
}

/* a tag ID of the host's map as the other map's, and back (NONE: none there). A tag line names the Custom Edition or
MCC map's ID first, the Xbox map's second: the host's are the first (Custom Edition) or the second (MCC) */
long linked_map_tag_to_xbox(long tag)
{
	return linked_tag_translate(linked_maps.kind == _link_kind_mcc ? linked_maps.by_second : linked_maps.by_first, tag);
}

long linked_map_tag_to_ce(long tag)
{
	return linked_tag_translate(linked_maps.kind == _link_kind_mcc ? linked_maps.by_first : linked_maps.by_second, tag);
}

/* the game's settings as the link's other side has them: the Xbox map's level name and version (a Custom Edition
link), the MCC map's name, checksum and identity (an MCC link, as OpenCE's MCC hosts send it, its name's tail
zeros); the game's own for any other machine or game */
void const *linked_map_game_for_machine(void const *game, long game_size, long machine_index)
{
	if (!linked_map_machine_is_xbox(machine_index) || game_size != (long)sizeof(struct network_game))
		return game;
	csmemcpy(&linked_maps.xbox_game, game, sizeof(linked_maps.xbox_game));
	csmemset(linked_maps.xbox_game.map.name, 0, sizeof(linked_maps.xbox_game.map.name));
	if (linked_maps.kind == _link_kind_mcc)
	{
		csmemcpy(linked_maps.xbox_game.map.name, linked_maps.mcc_name, sizeof(linked_maps.xbox_game.map.name));
		linked_maps.xbox_game.map.version = (long)linked_maps.mcc_checksum;
		csmemcpy(linked_maps.xbox_game.mcc_content_sha256, linked_maps.mcc_content, 32);
		csmemcpy(linked_maps.xbox_game.mcc_metadata_sha256, linked_maps.mcc_metadata, 32);
		return &linked_maps.xbox_game;
	}
	csstrncpy(linked_maps.xbox_game.map.name, linked_maps.key, sizeof(linked_maps.xbox_game.map.name) - 1);
	linked_maps.xbox_game.map.version = (long)linked_maps.xbox_version;
	return &linked_maps.xbox_game;
}

/* ---------- an MCC game's PCs: their file checks and their conversions (OpenCE's admission and loading messages) */

boolean network_distributed_server_send_to_machine_reliably(long machine_index, void *message, word size);
unsigned long system_milliseconds(void);
struct network_game_server_client_machine *network_game_server_get_client_machine_at_index(
	struct network_game_server *server, long index);
boolean network_game_server_client_machine_is_joined_to_game(struct network_game_server *server,
	struct network_game_server_client_machine *machine);

/* the identity a PC's copy of the game's settings carries (mcc_admission_game.c's identity()) */
static void mcc_identity(struct mcc_admission_identity *identity)
{
	csmemset(identity, 0, sizeof(*identity));
	csmemcpy(identity->name, linked_maps.mcc_name, sizeof(identity->name));
	csmemcpy(identity->content, linked_maps.mcc_content, 32);
	csmemcpy(identity->metadata, linked_maps.mcc_metadata, 32);
	identity->checksum = (uint32_t)linked_maps.mcc_checksum;
}

static boolean mcc_game_active(void)
{
	return linked_maps.active && linked_maps.kind == _link_kind_mcc;
}

static int mcc_admission_send(void *user, long machine_index, struct mcc_admission_message const *body)
{
	struct
	{
		struct distributed_message_header header;
		struct mcc_admission_message body;
	} message;

	(void)user;
	if (machine_index < 0)
		return 0;
	csmemset(&message, 0, sizeof(message));
	build_message_header(&message.header.header, sizeof(message), 2, 0);
	message.header.type = LINK_MCC_ADMISSION_MESSAGE;
	message.header.count = 1;
	message.body = *body;
	return network_distributed_server_send_to_machine_reliably(machine_index, &message, sizeof(message));
}

/* a machine in the game (connected to it, players or not) on the MCC map */
static int mcc_peer_valid(void *user, long index)
{
	struct network_game_server *server = global_network_game_server_get();

	(void)user;
	if (!server || !mcc_game_active() || index < 0 || index >= MCC_ADMISSION_MACHINES)
		return 0;
	return network_game_server_client_machine_is_joined_to_game(server,
		network_game_server_get_client_machine_at_index(server, index)) && linked_map_machine_is_xbox(index);
}

static int mcc_peer_has_players(void *user, long index)
{
	struct network_game_server *server = global_network_game_server_get();
	struct network_game *game = server ? network_game_server_get_game(server) : NULL;
	long player;

	(void)user;
	if (!game)
		return 0;
	for (player = 0; player < (long)NUMBEROF(game->players); player++)
	{
		if (network_player_is_valid(&game->players[player]) && game->players[player].machine_index == index)
			return 1;
	}
	return 0;
}

/* every frame (linked_maps_update): the leases of the game's identity; the conversions' round */
static void mcc_update(void)
{
	struct network_game_server *server = global_network_game_server_get();
	struct network_game *game = server ? network_game_server_get_game(server) : NULL;
	struct mcc_admission_identity identity;
	uint32_t now = (uint32_t)system_milliseconds();

	if (!linked_maps.admission_ready)
	{
		struct mcc_admission_env env;

		csmemset(&env, 0, sizeof(env));
		env.send = mcc_admission_send;
		env.peer_valid = mcc_peer_valid;
		env.peer_has_players = mcc_peer_has_players;
		mcc_admission_init(&linked_maps.admission, &env);
		linked_maps.admission_ready = TRUE;
	}
	if (!mcc_game_active() || !game)
	{
		mcc_admission_tick(&linked_maps.admission, now, NULL, 0);
		linked_maps.loading.active = 0;
		return;
	}
	mcc_identity(&identity);
	/* (a revision a link: a new map's leases start again) */
	mcc_admission_tick(&linked_maps.admission, now, &identity, (uint32_t)linked_maps.admission_revision | 1);
	/* (its loading round, as a PC binds it: mcc_load_network_game.c's mcc_load_network_start) */
	mcc_load_network_bind(&linked_maps.loading, &identity, (uint32_t)game->number_of_games_played, now);
}

boolean linked_maps_handles_message(void const *message, unsigned size)
{
	struct distributed_message_header header;

	if (!message || size < sizeof(header))
		return FALSE;
	csmemcpy(&header, message, sizeof(header));
	return header.type == LINK_MCC_ADMISSION_MESSAGE || header.type == LINK_MCC_LOAD_MESSAGE;
}

/* a PC's admission or loading message, from its reliable stream (machine NONE: from the host: none here) */
void linked_maps_handle_message(long machine_index, void const *message, unsigned size, boolean reliable)
{
	struct distributed_message_header header;
	uint32_t now = (uint32_t)system_milliseconds();

	if (!reliable || machine_index < 0 || !linked_maps_handles_message(message, size))
		return;
	csmemcpy(&header, message, sizeof(header));
	if (header.count != 1 || GET_MESSAGE_FLAGS(header.header) || GET_MESSAGE_TYPE(header.header) != 2 ||
		GET_MESSAGE_SIZE(header.header) != size || !mcc_peer_valid(NULL, machine_index))
	{
		return;
	}
	mcc_update();
	if (header.type == LINK_MCC_ADMISSION_MESSAGE)
	{
		if (size == sizeof(header) + sizeof(struct mcc_admission_message))
		{
			mcc_admission_receive(&linked_maps.admission, machine_index, (byte const *)message + sizeof(header),
				size - (unsigned)sizeof(header), now);
		}
	}
	else if (size == sizeof(header) + sizeof(struct mcc_load_message))
	{
		struct mcc_load_message load;

		csmemcpy(&load, (byte const *)message + sizeof(header), sizeof(load));
		mcc_load_network_receive(&linked_maps.loading, machine_index, &load, now);
	}
}

/* whether a PC is checking its MCC files (the game waits for it as for a download: map_share.c), needs_map: only
before it says its files are right */
boolean linked_maps_machine_checking(long machine_index, boolean needs_map)
{
	return mcc_game_active() && linked_maps.admission_ready &&
		mcc_admission_active(&linked_maps.admission, machine_index, (uint32_t)system_milliseconds(), needs_map);
}

/* whether a PC still converting the MCC map holds the game's start past the ordinary wait for loading (its allowance:
mcc_load_network.h) */
boolean linked_maps_machine_converting(long machine_index)
{
	uint32_t now = (uint32_t)system_milliseconds();

	if (!mcc_game_active() || machine_index < 0 || machine_index >= MCC_ADMISSION_MACHINES ||
		!mcc_load_network_active(&linked_maps.loading, machine_index, now))
	{
		return FALSE;
	}
	if (!mcc_load_allowance_hold(&linked_maps.allowances[machine_index], now))
	{
		mcc_load_network_forget(&linked_maps.loading, machine_index);
		return FALSE;
	}
	return TRUE;
}

#endif
