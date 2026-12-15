/* library.c: the map library (library.h, docs/map_library.md).

The catalog: "OXLB", u32 format (1), u32 the text's size, the text (ASCII "key: value" lines: the library's, then an
item's from each "item:" line), then the signatures as a package's ("OXSG", u32 count, then each key's id and an
Ed25519 signature of "Halo 1 Unlimited map library, signed\n" + the 12 bytes before the text + the text).

A map: its zip downloaded beside its folder (<folder>.hmp_dl.zip), its SHA-256 and size checked as it comes, unpacked
into <folder>.hmp_dl\ (each file's CRC-32 checked, nothing outside the folder), the mark written in it, then swapped
in: the folder there now renamed <folder>.hmp_old, the new one renamed <folder>, the old one deleted. The game skips
any folder with ".hmp_" in its name, so a power cut never shows half a map; library_tidy puts an old folder back if
the swap was cut between its renames, and deletes the rest. */
#include "library.h"
#include "package.h"
#include "sha256.h"
#include "text.h"
#include "monocypher-ed25519.h"

#include <windows.h>
#include <zlib.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "library_keys.h"

#define MOST_CATALOG (4ul << 20)
#define MOST_ITEMS 4000
#define SIGNED_PREFIX "Halo 1 Unlimited map library, signed\n"
#define PIECE (256ul << 10)
#define MOST_NAME 84

/* ---- the catalog ---- */

struct grow
{
	unsigned char *data;
	unsigned long size;
};

static int grow_put(void *context, unsigned char const *data, unsigned long size)
{
	struct grow *g = context;
	if (g->size + size > MOST_CATALOG)
		return 1;
	memcpy(g->data + g->size, data, size);
	g->size += size;
	return 0;
}

static unsigned long u32(unsigned char const *p)
{
	return p[0] | (unsigned long)p[1] << 8 | (unsigned long)p[2] << 16 | (unsigned long)p[3] << 24;
}

static unsigned short u16(unsigned char const *p)
{
	return (unsigned short)(p[0] | p[1] << 8);
}

/* a value copied (at most size - 1 characters) */
static void value_copy(char *to, int size, char const *value, int length)
{
	if (length > size - 1)
		length = size - 1;
	memcpy(to, value, length);
	to[length] = 0;
}

static int hex_digest(char const *text, int length, unsigned char *digest)
{
	int k;
	if (length != 64)
		return 0;
	for (k = 0; k < 64; k++)
	{
		char c = text[k];
		int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
		if (v < 0)
			return 0;
		digest[k / 2] = (unsigned char)(k & 1 ? digest[k / 2] | v : v << 4);
	}
	return 1;
}

/* an item's folder name: what the game reads and FATX allows (and no ".hmp_", which the game skips) */
static int folder_ok(char const *name, int pack)
{
	char const *p;
	size_t n = strlen(name);
	if (!n || n > (pack ? 30 : LIBRARY_MAP_NAME) || name[0] == ' ' || name[n - 1] == ' ' || name[n - 1] == '.' || !strcmp(name, ".."))
		return 0;
	for (p = name; *p; p++)
		if (*p < 32 || *p > 126 || strchr("<>:\"/\\|?*", *p))
			return 0;
	for (p = name; *p; p++)
		if (!_strnicmp(p, ".hmp_", 5))
			return 0;
	return 1;
}

/* (format 2) a value's words: up to most of them, each cut at its space; how many */
static int words(char const *value, int length, char words_out[][200], int most)
{
	int n = 0, at = 0;
	while (n < most)
	{
		int start, w;
		while (at < length && value[at] == ' ')
			at++;
		if (at >= length)
			break;
		start = at;
		while (at < length && value[at] != ' ')
			at++;
		w = at - start < 199 ? at - start : 199;
		memcpy(words_out[n], value + start, w);
		words_out[n++][w] = 0;
	}
	return n;
}

/* "412.5": tenths (4125) */
static unsigned long tenths(char const *value)
{
	unsigned long whole = strtoul(value, NULL, 10), part = 0;
	char const *dot = strchr(value, '.');
	if (dot && dot[1] >= '0' && dot[1] <= '9')
		part = (unsigned long)(dot[1] - '0');
	return whole * 10 + part;
}

static int parse(char *text, unsigned long size, struct library *library, char *error)
{
	char *line = text, *end = text + size;
	struct library_item *item = NULL;
	int count = 0;
	for (; line < end; line++)
		count += !strncmp(line, "item: ", 6) && (line == text || line[-1] == '\n');
	if (count > MOST_ITEMS)
		count = MOST_ITEMS;
	library->items = calloc(count ? count : 1, sizeof(*library->items));
	if (!library->items)
	{
		text_print(error, 256, "not enough memory for the library's list");
		return 1;
	}
	for (line = text; line < end;)
	{
		char *next = memchr(line, '\n', end - line), *colon, *value;
		int key_length, length;
		if (!next)
			next = end;
		colon = memchr(line, ':', next - line);
		if (colon)
		{
			key_length = (int)(colon - line);
			for (value = colon + 1; value < next && *value == ' '; value++)
				;
			length = (int)(next - value);
			while (length && (value[length - 1] == '\r' || value[length - 1] == ' '))
				length--;
			if (key_length == 4 && !strncmp(line, "item", 4))
			{
				item = library->count < count ? &library->items[library->count++] : NULL;
				if (item)
				{
					value_copy(item->item, sizeof(item->item), value, length);
					item->picture = -1;
					item->pack_index = -1;
				}
			}
			else if (!item)
			{
				if (key_length == 6 && !strncmp(line, "serial", 6))
					library->serial = strtoul(value, NULL, 10);
				else if (key_length == 6 && !strncmp(line, "format", 6))
				{
					library->format = (int)strtoul(value, NULL, 10);
					if (library->format < 1 || library->format > 2)
					{
						text_print(error, 256, "the library's list is a newer kind: update the installer first");
						return 1;
					}
				}
				else if (key_length == 8 && !strncmp(line, "pictures", 8))
				{
					char w[3][200];
					if (words(value, length, w, 3) == 3 && hex_digest(w[2], (int)strlen(w[2]), library->pictures_sha256))
					{
						text_print(library->pictures_file, sizeof(library->pictures_file), "%s", w[0]);
						library->pictures_size = strtoul(w[1], NULL, 10);
					}
				}
			}
			else if (key_length == 4 && !strncmp(line, "pack", 4))
				value_copy(item->pack_of, sizeof(item->pack_of), value, length);
			else if (key_length == 4 && !strncmp(line, "play", 4))
				item->play = length == 8 && !strncmp(value, "campaign", 8) ? LIBRARY_PLAY_CAMPAIGN :
					length == 11 && !strncmp(value, "multiplayer", 11) ? LIBRARY_PLAY_MULTIPLAYER : LIBRARY_PLAY_UNKNOWN;
			else if (key_length == 7 && !strncmp(line, "players", 7))
				value_copy(item->players, sizeof(item->players), value, length);
			else if (key_length == 9 && !strncmp(line, "gametypes", 9))
				value_copy(item->gametypes, sizeof(item->gametypes), value, length);
			else if (key_length == 6 && !strncmp(line, "genres", 6))
				value_copy(item->genres, sizeof(item->genres), value, length);
			else if (key_length == 5 && !strncmp(line, "added", 5))
				value_copy(item->added, sizeof(item->added), value, length);
			else if (key_length == 4 && !strncmp(line, "pick", 4))
				item->pick = length >= 1 && value[0] == '1';
			else if (key_length == 7 && !strncmp(line, "popular", 7))
				item->popular = tenths(value);
			else if (key_length == 7 && !strncmp(line, "picture", 7))
				item->picture = (long)strtoul(value, NULL, 10);
			else if (key_length == 8 && !strncmp(line, "identity", 8))
			{
				char w[3][200];
				if (words(value, length, w, 3) == 3)
				{
					item->identity[0] = strtoul(w[0], NULL, 10);
					item->identity[1] = strtoul(w[1], NULL, 16);
					item->identity[2] = strtoul(w[2], NULL, 16);
					item->has_identity = 1;
				}
			}
			else if (key_length == 6 && !strncmp(line, "shared", 6))
			{
				/* (a pack's shared part: its download, as a map's file/size/unpacked/sha256) */
				char w[4][200];
				if (words(value, length, w, 4) == 4 && hex_digest(w[3], (int)strlen(w[3]), item->sha256))
				{
					text_print(item->file, sizeof(item->file), "%s", w[0]);
					item->size = strtoul(w[1], NULL, 10);
					item->unpacked = strtoul(w[2], NULL, 10);
				}
			}
			else if (key_length == 10 && !strncmp(line, "sharedfile", 10))
			{
				if (item->shared_files < 2)
					value_copy(item->shared_file[item->shared_files++], sizeof(item->shared_file[0]), value, length);
			}
			else if (key_length == 4 && !strncmp(line, "name", 4))
				value_copy(item->name, sizeof(item->name), value, length);
			else if (key_length == 5 && !strncmp(line, "group", 5))
				value_copy(item->group, sizeof(item->group), value, length);
			else if (key_length == 7 && !strncmp(line, "version", 7))
				value_copy(item->version, sizeof(item->version), value, length);
			else if (key_length == 5 && !strncmp(line, "about", 5))
				value_copy(item->about, sizeof(item->about), value, length);
			else if (key_length == 4 && !strncmp(line, "file", 4))
				value_copy(item->file, sizeof(item->file), value, length);
			else if (key_length == 4 && !strncmp(line, "size", 4))
				item->size = strtoul(value, NULL, 10);
			else if (key_length == 8 && !strncmp(line, "unpacked", 8))
				item->unpacked = strtoul(value, NULL, 10);
			else if (key_length == 4 && !strncmp(line, "kind", 4))
				item->pack = length == 4 && !strncmp(value, "pack", 4);
			else if (key_length == 5 && !strncmp(line, "files", 5))
				item->files = strtoul(value, NULL, 10);
			else if (key_length == 6 && !strncmp(line, "sha256", 6) && !hex_digest(value, length, item->sha256))
				item->file[0] = 0;
		}
		line = next + 1;
	}
	if (!library->format)
		library->format = 1;
	/* (an item that can't be put on an Xbox is dropped: a bad folder name, no file, no size; format 2's pack may have no
	shared part, and a pack's map needs its pack in the list) */
	{
		int i, n = 0;
		for (i = 0; i < library->count; i++)
		{
			struct library_item *it = &library->items[i];
			int shared_less = library->format == 2 && it->pack && !it->file[0];
			int name_ok;
			if (library->format < 2)
				it->pack_of[0] = 0;
			name_ok = it->pack_of[0] ? folder_ok(it->pack_of, 1) && strlen(it->pack_of) + 1 + strlen(it->item) <= 30 &&
				folder_ok(it->item, 1) : folder_ok(it->item, it->pack);
			if (name_ok && (shared_less || (it->file[0] && it->size && !strstr(it->file, ".."))) && it->unpacked < 0xF0000000ul)
			{
				if (!it->name[0])
					text_print(it->name, sizeof(it->name), "%s", it->item);
				if (library->format < 2)
					it->play = it->pack ? LIBRARY_PLAY_UNKNOWN : LIBRARY_PLAY_MULTIPLAYER;
				library->items[n++] = *it;
			}
		}
		library->count = n;
		/* (a pack's map whose pack isn't in the list is dropped: it can't be put on an Xbox without the pack's files) */
		for (i = 0, n = 0; i < library->count; i++)
		{
			struct library_item *it = &library->items[i];
			int k;
			if (it->pack_of[0])
			{
				for (k = 0; k < library->count; k++)
					if (library->items[k].pack && !_stricmp(library->items[k].item, it->pack_of))
						break;
				if (k == library->count)
					continue;
			}
			library->items[n++] = *it;
		}
		library->count = n;
		/* (then each to its pack, by its index now) */
		for (i = 0; i < library->count; i++)
		{
			struct library_item *it = &library->items[i];
			int k;
			it->members = 0;
			it->pack_index = -1;
			if (it->pack_of[0])
			{
				for (k = 0; k < library->count; k++)
					if (library->items[k].pack && !_stricmp(library->items[k].item, it->pack_of))
						break;
				it->pack_index = k < library->count ? k : -1;
			}
		}
		for (i = 0; i < library->count; i++)
			if (library->items[i].pack_index >= 0)
				library->items[library->items[i].pack_index].members++;
	}
	return 0;
}

int library_ready(void)
{
	return library_key_count > 0;   /* (none: mkkeys.py writes one empty entry and a count of 0) */
}

int library_fetch(char const *url, int allow_unsigned, struct library *library, char *error)
{
	struct grow g = {NULL, 0};
	unsigned long size, text_size, at, count, k;
	unsigned char *signed_part = NULL;
	int i, good = 0;
	char const *slash;
	memset(library, 0, sizeof(*library));
	slash = strrchr(url, '/');
	value_copy(library->base, sizeof(library->base), url, slash ? (int)(slash - url) + 1 : 0);
	g.data = malloc(MOST_CATALOG);
	if (!g.data)
	{
		text_print(error, 256, "not enough memory for the library's list");
		return 1;
	}
	if (download(url, MOST_CATALOG, grow_put, &g, NULL, &size, error))
	{
		free(g.data);
		return 1;
	}
	error[0] = 0;
	if (g.size < 12 || memcmp(g.data, "OXLB", 4) || (text_size = u32(g.data + 8)) > g.size - 12)
	{
		text_print(error, 256, "what came back isn't the library's list");
		free(g.data);
		return 2;
	}
	/* (signed by a key in library_keys.txt) */
	at = 12 + text_size;
	if (g.size >= at + 8 && !memcmp(g.data + at, "OXSG", 4) && (count = u32(g.data + at + 4)) <= 8 &&
		g.size == at + 8 + count * 72)
	{
		unsigned long prefix = sizeof(SIGNED_PREFIX) - 1, signed_size = prefix + at;
		signed_part = malloc(signed_size);
		if (signed_part)
		{
			memcpy(signed_part, SIGNED_PREFIX, prefix);
			memcpy(signed_part + prefix, g.data, at);
			for (k = 0; k < count && !good; k++)
			{
				unsigned char const *s = g.data + at + 8 + k * 72;
				for (i = 0; i < library_key_count && !good; i++)
				{
					if (library_keys[i].name[0] && !memcmp(library_keys[i].id, s, 8) &&
						!crypto_ed25519_check(s + 8, library_keys[i].key, signed_part, signed_size))
					{
						good = 1;
						text_print(library->signer, sizeof(library->signer), "%s", library_keys[i].name);
					}
				}
			}
			free(signed_part);
		}
	}
	if (!good && !allow_unsigned)
	{
		text_print(error, 256, "the library's list isn't signed by the library's key");
		free(g.data);
		return 2;
	}
	g.data[at] = 0;
	i = parse((char *)g.data + 12, text_size, library, error);
	free(g.data);
	if (i)
		library_free(library);
	return i ? 2 : 0;
}

void library_free(struct library *library)
{
	free(library->items);
	library->items = NULL;
	library->count = 0;
}

/* ---- on the Xbox ---- */

/* (nxdk's zlib is Z_SOLO: no allocator of its own) */
static voidpf z_alloc(voidpf opaque, uInt items, uInt size)
{
	(void)opaque;
	return calloc(items, size);
}

static void z_free(voidpf opaque, voidpf address)
{
	(void)opaque;
	free(address);
}

static int folder_exists(char const *path)
{
	DWORD a = GetFileAttributesA(path);
	return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

/* the mark in a folder: its sha256 and group, 0 if it has none */
static int mark_read(char const *folder, unsigned char *digest, char *group, int group_size)
{
	char path[300], line[128];
	FILE *file;
	int found = 0;
	text_print(path, sizeof(path), "%s\\" LIBRARY_MARK, folder);
	group[0] = 0;
	if (!(file = fopen(path, "r")))
		return 0;
	while (fgets(line, sizeof(line), file))
	{
		int n = (int)strlen(line);
		while (n && (line[n - 1] == '\n' || line[n - 1] == '\r'))
			line[--n] = 0;
		if (!strncmp(line, "sha256: ", 8))
			found = hex_digest(line + 8, n - 8, digest);
		else if (!strncmp(line, "group: ", 7))
			text_print(group, group_size, "%s", line + 7);
	}
	fclose(file);
	return found;
}

void library_folder(struct library_item const *item, char const *maps, char *folder, int size)
{
	if (item->pack_of[0])
		text_print(folder, size, "%s\\%s\\%s", maps, item->pack_of, item->item);
	else if (item->pack)
		text_print(folder, size, "%s\\%s", maps, item->item);
	else
		text_print(folder, size, "%s\\" LIBRARY_PACK "\\%s", maps, item->item);
}

static int read_at(HANDLE file, unsigned long at, void *buffer, unsigned long size);

int library_map_identity(char const *folder, unsigned long *identity)
{
	WIN32_FIND_DATAA found;
	char pattern[300], path[300];
	HANDLE find, file;
	unsigned char *buffer;
	unsigned long size, n;
	int ok = 0;
	/* (its first .map: "*" and the names' ends looked at, so a name with two dots is found too) */
	text_print(pattern, sizeof(pattern), "%s\\*", folder);
	find = FindFirstFileA(pattern, &found);
	if (find == INVALID_HANDLE_VALUE)
		return 0;
	path[0] = 0;
	do
	{
		size_t length = strlen(found.cFileName);
		if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && length > 4 &&
			!_stricmp(found.cFileName + length - 4, ".map"))
		{
			text_print(path, sizeof(path), "%s\\%s", folder, found.cFileName);
			break;
		}
	} while (FindNextFileA(find, &found));
	FindClose(find);
	if (!path[0])
		return 0;
	file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_HANDLE_VALUE)
		return 0;
	size = GetFileSize(file, NULL);
	n = size < 65536 ? size : 65536;
	if ((buffer = malloc(65536)) != NULL)
	{
		identity[0] = size;
		if (read_at(file, 0, buffer, n))
		{
			identity[1] = crc32(crc32(0, NULL, 0), buffer, n);
			if (read_at(file, size - n, buffer, n))
			{
				identity[2] = crc32(crc32(0, NULL, 0), buffer, n);
				ok = 1;
			}
		}
		free(buffer);
	}
	CloseHandle(file);
	return ok;
}

/* (format 2) a pack's shared part's mark in maps\<pack>\: whether it names this sha256 */
static int pack_mark_is(struct library_item const *pack, char const *maps)
{
	char path[300], line[128];
	unsigned char digest[32];
	FILE *file;
	int found = 0;
	text_print(path, sizeof(path), "%s\\%s\\" LIBRARY_PACK_MARK, maps, pack->item);
	if (!(file = fopen(path, "r")))
		return 0;
	while (fgets(line, sizeof(line), file))
	{
		int n = (int)strlen(line);
		while (n && (line[n - 1] == '\n' || line[n - 1] == '\r'))
			line[--n] = 0;
		if (!strncmp(line, "sha256: ", 8))
			found = hex_digest(line + 8, n - 8, digest) && !memcmp(digest, pack->sha256, 32);
	}
	fclose(file);
	return found;
}

/* (format 2) a pack's shared part on this Xbox: its .shared files in maps\<pack>\ (they may have come by map sharing),
or, with none named, the library's mark there; a pack with no shared part has it */
static int shared_present(struct library_item const *pack, char const *maps)
{
	char path[300];
	int k;
	if (!pack->file[0])
		return 1;
	if (!pack->shared_files)
		return pack_mark_is(pack, maps);
	for (k = 0; k < pack->shared_files; k++)
	{
		text_print(path, sizeof(path), "%s\\%s\\%s", maps, pack->item, pack->shared_file[k]);
		if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES)
			return 0;
	}
	return 1;
}

/* each item's state from the folders in maps (pack aggregates: pack_states) */
static void states_in(struct library *library, char const *maps)
{
	int i;
	/* (format 2's packs' shared parts first: a pack's map needs its pack's) */
	for (i = 0; i < library->count; i++)
	{
		struct library_item *item = &library->items[i];
		item->members_in = 0;
		if (item->pack && library->format >= 2)
			item->shared_in = shared_present(item, maps);
	}
	for (i = 0; i < library->count; i++)
	{
		struct library_item *item = &library->items[i];
		char folder[300], group[32];
		unsigned char digest[32];
		if (item->pack && library->format >= 2)
			continue;                  /* (from its maps, below) */
		library_folder(item, maps, folder, sizeof(folder));
		if (item->pack_of[0])
		{
			/* (a pack's map: in maps\<pack>\<item>\, from the library (its mark), or the same map come another way: map
			sharing, by hand (its identity); else a copy the download replaces) */
			unsigned long identity[3];
			struct library_item *pack = item->pack_index >= 0 ? &library->items[item->pack_index] : NULL;
			if (!folder_exists(folder))
				item->state = LIBRARY_NEW;
			else if (mark_read(folder, digest, group, sizeof(group)))
				item->state = !memcmp(digest, item->sha256, 32) ? LIBRARY_INSTALLED : LIBRARY_UPDATE;
			else if (item->has_identity && library_map_identity(folder, identity) && identity[0] == item->identity[0] &&
				identity[1] == item->identity[1] && identity[2] == item->identity[2])
				item->state = LIBRARY_INSTALLED;
			else
				item->state = LIBRARY_OTHER;
			/* (a map whose pack's shared part isn't here can't load: getting it again brings the shared part) */
			if (item->state == LIBRARY_INSTALLED && pack && !pack->shared_in)
				item->state = LIBRARY_UPDATE;
			if (pack && item->state != LIBRARY_NEW)
				pack->members_in++;
			continue;
		}
		if (!folder_exists(folder))
		{
			/* (a copy put in maps\<item>\ by hand: the download takes its place) */
			text_print(folder, sizeof(folder), "%s\\%s", maps, item->item);
			item->state = !item->pack && folder_exists(folder) ? LIBRARY_OTHER : LIBRARY_NEW;
		}
		else if (!mark_read(folder, digest, group, sizeof(group)))
			item->state = LIBRARY_OTHER;
		else if (!memcmp(digest, item->sha256, 32))
			item->state = LIBRARY_INSTALLED;
		else
			item->state = !_stricmp(group, item->group) ? LIBRARY_UPDATE : LIBRARY_SWAP;
	}
}

/* (a format 2 pack: from its maps' states) */
static void pack_states(struct library *library)
{
	int i;
	/* (a format 2 pack: none of it here, all of it as the library has it, some to update, or some of it) */
	for (i = 0; i < library->count; i++)
	{
		struct library_item *pack = &library->items[i];
		int k, all = 1, update = 0;
		if (!pack->pack || library->format < 2)
			continue;
		for (k = 0; k < library->count; k++)
		{
			struct library_item const *m = &library->items[k];
			if (m->pack_index != i)
				continue;
			if (m->state != LIBRARY_INSTALLED)
				all = 0;
			if (m->state == LIBRARY_UPDATE || m->state == LIBRARY_OTHER)
				update = 1;
		}
		if (!pack->members_in && !pack->shared_in)
			pack->state = LIBRARY_NEW;
		else if (all && pack->shared_in && pack->members_in == pack->members)
			pack->state = LIBRARY_INSTALLED;
		else if (update || (pack->members_in && !pack->shared_in))
			pack->state = LIBRARY_UPDATE;
		else
			pack->state = LIBRARY_PARTIAL;
	}
}

void library_states(struct library *library, char const *maps)
{
	library_states_both(library, maps, NULL);
}

/* (installer 89) a game disc: its own maps (also: the disc's, read only) and the hard drive's folder for the ones the
player adds (maps): an item's state is the hard drive's, or the disc's when the hard drive hasn't it */
void library_states_both(struct library *library, char const *maps, char const *also)
{
	unsigned char *disc = also && library->count ? malloc((size_t)library->count * 2) : NULL;
	int i;
	if (disc)
	{
		states_in(library, also);
		for (i = 0; i < library->count; i++)
		{
			disc[2 * i] = (unsigned char)library->items[i].state;
			disc[2 * i + 1] = (unsigned char)library->items[i].shared_in;
		}
	}
	states_in(library, maps);
	if (disc)
	{
		for (i = 0; i < library->count; i++)
		{
			struct library_item *item = &library->items[i];
			if (item->pack && library->format >= 2)
				item->shared_in |= disc[2 * i + 1];
			else if (item->state == LIBRARY_NEW && disc[2 * i] != LIBRARY_NEW)
				item->state = disc[2 * i];
		}
		free(disc);
		/* (each pack's maps here, counted again from the states as they are now) */
		for (i = 0; i < library->count; i++)
			if (library->items[i].pack && library->format >= 2)
				library->items[i].members_in = 0;
		for (i = 0; i < library->count; i++)
		{
			struct library_item const *item = &library->items[i];
			if (item->pack_of[0] && item->pack_index >= 0 && item->state != LIBRARY_NEW)
				library->items[item->pack_index].members_in++;
		}
	}
	pack_states(library);
}

/* a folder and what's in it (a map's folder: one level of folders in it at most, two to be safe) */
static void delete_tree(char const *folder, int depth)
{
	WIN32_FIND_DATAA found;
	char pattern[300], path[300];
	HANDLE find;
	text_print(pattern, sizeof(pattern), "%s\\*", folder);
	find = FindFirstFileA(pattern, &found);
	if (find != INVALID_HANDLE_VALUE)
	{
		do
		{
			if (!strcmp(found.cFileName, ".") || !strcmp(found.cFileName, ".."))
				continue;
			text_print(path, sizeof(path), "%s\\%s", folder, found.cFileName);
			if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			{
				if (depth > 0)
					delete_tree(path, depth - 1);
			}
			else
				DeleteFileA(path);
		} while (FindNextFileA(find, &found));
		FindClose(find);
	}
	RemoveDirectoryA(folder);
}

void library_tidy(char const *maps)
{
	WIN32_FIND_DATAA found;
	char pattern[300], path[300], base[300];
	HANDLE find;
	int pass;
	/* (first an old folder whose new one never got its name back in place, then what's left) */
	for (pass = 0; pass < 2; pass++)
	{
		text_print(pattern, sizeof(pattern), "%s\\*.hmp_*", maps);
		find = FindFirstFileA(pattern, &found);
		if (find == INVALID_HANDLE_VALUE)
			continue;
		do
		{
			char *mark = strstr(found.cFileName, ".hmp_");
			int is_old = mark && !_stricmp(mark, ".hmp_old"), is_dl = mark && (!_stricmp(mark, ".hmp_dl") ||
				!_stricmp(mark, ".hmp_dl.zip"));
			if (!is_old && !is_dl)
				continue;
			text_print(path, sizeof(path), "%s\\%s", maps, found.cFileName);
			text_print(base, sizeof(base), "%s\\%.*s", maps, (int)(mark - found.cFileName), found.cFileName);
			if (pass == 0 && is_old && !folder_exists(base))
				MoveFileA(path, base);
			else if (pass == 1)
			{
				if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
					delete_tree(path, 2);
				else
					DeleteFileA(path);
			}
		} while (FindNextFileA(find, &found));
		FindClose(find);
	}
}

void library_settle(struct library const *library, char const *maps)
{
	char pack[300], top[300], folder[300], group[32];
	unsigned char digest[32];
	int i;
	text_print(pack, sizeof(pack), "%s\\" LIBRARY_PACK, maps);
	library_tidy(maps);
	library_tidy(pack);
	for (i = 0; i < library->count; i++)
	{
		struct library_item const *item = &library->items[i];
		if (item->pack || item->pack_of[0])
			continue;
		text_print(top, sizeof(top), "%s\\%s", maps, item->item);
		library_folder(item, maps, folder, sizeof(folder));
		if (folder_exists(top) && mark_read(top, digest, group, sizeof(group)) && !folder_exists(folder))
		{
			CreateDirectoryA(pack, NULL);
			MoveFileA(top, folder);
		}
	}
}

struct writer
{
	HANDLE file;
	struct sha256 sha;
	unsigned long done;
	int failed;
};

static int write_put(void *context, unsigned char const *data, unsigned long size)
{
	struct writer *w = context;
	DWORD wrote = 0;
	if (!WriteFile(w->file, data, size, &wrote, NULL) || wrote != size)
	{
		w->failed = 1;
		return 1;
	}
	sha256_add(&w->sha, data, size);
	w->done += size;
	return 0;
}

static int read_at(HANDLE file, unsigned long at, void *buffer, unsigned long size)
{
	LONG high = 0;
	DWORD got = 0;
	if (SetFilePointer(file, (LONG)at, &high, FILE_BEGIN) == INVALID_SET_FILE_POINTER && GetLastError() != NO_ERROR)
		return 0;
	return ReadFile(file, buffer, size, &got, NULL) && got == size;
}

/* a name in the zip: a file of the map's folder, or of one folder in it ("x/y"), nothing else */
static int zip_name_ok(char const *name)
{
	char const *slash = strchr(name, '/'), *p;
	size_t n = strlen(name);
	if (!n || n > MOST_NAME || name[0] == '/' || name[n - 1] == '/' || strchr(name, '\\') || strstr(name, ".."))
		return 0;
	if (slash && strchr(slash + 1, '/'))
		return 0;
	for (p = name; *p; p++)
		if (*p < 32 || *p > 126 || strchr("<>:\"|?*", *p))
			return 0;
	return strlen(slash ? slash + 1 : name) <= 42 && (!slash || slash - name <= 42);
}

/* the zip's files into folder (made), each one's CRC-32 checked; total: what the catalog says it unpacks to */
static int unzip(char const *zip, char const *folder, unsigned long total, struct download_report const *report,
	char *error)
{
	HANDLE file = CreateFileA(zip, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	unsigned char tail[22], *directory = NULL, *in = NULL, *out = NULL;
	unsigned long size, entries, directory_size, directory_at, k, at, sum = 0, done = 0;
	int result = 1;
	if (file == INVALID_HANDLE_VALUE)
	{
		text_print(error, 256, "couldn't open what was downloaded");
		return 1;
	}
	size = GetFileSize(file, NULL);
	/* (the end of the central directory: the zips library.py makes have no comment) */
	if (size < 22 || !read_at(file, size - 22, tail, 22) || u32(tail) != 0x06054b50ul)
	{
		text_print(error, 256, "the download isn't a zip this can read");
		goto done;
	}
	entries = u16(tail + 10);
	directory_size = u32(tail + 12);
	directory_at = u32(tail + 16);
	if (directory_at + directory_size > size - 22 || directory_size > (1ul << 20) ||
		!(directory = malloc(directory_size)) || !(in = malloc(PIECE)) || !(out = malloc(PIECE)) ||
		!read_at(file, directory_at, directory, directory_size))
	{
		text_print(error, 256, "the download's list of files doesn't read");
		goto done;
	}
	if (!CreateDirectoryA(folder, NULL) && !folder_exists(folder))
	{
		text_print(error, 256, "couldn't make a folder in the maps folder");
		goto done;
	}
	for (k = 0, at = 0; k < entries; k++)
	{
		unsigned char const *e = directory + at;
		unsigned char local[30];
		unsigned long method, crc, packed, unpacked, name_length, offset, data_at, left, crc_now = crc32(0, NULL, 0);
		char name[MOST_NAME + 1], path[300], *p;
		HANDLE target;
		z_stream z;
		int inflating = 0, ok = 1;
		if (at + 46 > directory_size || u32(e) != 0x02014b50ul)
			break;
		method = u16(e + 10);
		crc = u32(e + 16);
		packed = u32(e + 20);
		unpacked = u32(e + 24);
		name_length = u16(e + 28);
		offset = u32(e + 42);
		if (at + 46 + name_length > directory_size || name_length > MOST_NAME)
			break;
		memcpy(name, e + 46, name_length);
		name[name_length] = 0;
		at += 46 + name_length + u16(e + 30) + u16(e + 32);
		sum += unpacked;
		if ((u16(e + 8) & 1) || (method != 0 && method != 8) || !zip_name_ok(name) || sum > total ||
			(method == 0 && packed != unpacked))
		{
			text_print(error, 256, "the download has a file this can't take (%.40s)", name);
			goto done;
		}
		if (!read_at(file, offset, local, 30) || u32(local) != 0x04034b50ul)
		{
			text_print(error, 256, "the download is damaged (%.40s)", name);
			goto done;
		}
		data_at = offset + 30 + u16(local + 26) + u16(local + 28);
		if (data_at + packed > directory_at)
		{
			text_print(error, 256, "the download is damaged (%.40s)", name);
			goto done;
		}
		text_print(path, sizeof(path), "%s\\%s", folder, name);
		for (p = path + strlen(folder) + 1; *p; p++)
		{
			if (*p == '/')
			{
				*p = 0;
				CreateDirectoryA(path, NULL);
				*p = '\\';
			}
		}
		target = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		if (target == INVALID_HANDLE_VALUE)
		{
			text_print(error, 256, "couldn't write %.40s", name);
			goto done;
		}
		if (method == 8)
		{
			memset(&z, 0, sizeof(z));
			z.zalloc = z_alloc;
			z.zfree = z_free;
			inflating = inflateInit2(&z, -15) == Z_OK;
			ok = inflating;
		}
		SetFilePointer(target, 0, NULL, FILE_BEGIN);
		{
			LONG high = 0;
			SetFilePointer(file, (LONG)data_at, &high, FILE_BEGIN);
		}
		for (left = packed; ok && (left || inflating);)
		{
			unsigned long piece = left < PIECE ? left : PIECE;
			DWORD got = 0, wrote = 0;
			if (piece && (!ReadFile(file, in, piece, &got, NULL) || got != piece))
			{
				ok = 0;
				break;
			}
			left -= piece;
			if (!inflating)
			{
				crc_now = crc32(crc_now, in, piece);
				ok = WriteFile(target, in, piece, &wrote, NULL) && wrote == piece;
				done += piece;
			}
			else
			{
				int status;
				z.next_in = in;
				z.avail_in = piece;
				do
				{
					unsigned long made;
					z.next_out = out;
					z.avail_out = PIECE;
					status = inflate(&z, Z_NO_FLUSH);
					made = PIECE - z.avail_out;
					if (status != Z_OK && status != Z_STREAM_END && !(status == Z_BUF_ERROR && !made))
					{
						ok = 0;
						break;
					}
					crc_now = crc32(crc_now, out, made);
					if (made && (!WriteFile(target, out, made, &wrote, NULL) || wrote != made))
						ok = 0;
					done += made;
				} while (ok && status != Z_STREAM_END && (z.avail_in || !z.avail_out));
				if (status == Z_STREAM_END)
				{
					inflateEnd(&z);
					inflating = 0;
					if (left)
						ok = 0;
				}
				else if (!left && !z.avail_in)
					ok = 0;              /* (it ran out before its end) */
			}
			if (report && report->progress)
				report->progress(report->context, done, total);
		}
		if (inflating)
			inflateEnd(&z);
		CloseHandle(target);
		if (!ok || crc_now != crc || GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES)
		{
			text_print(error, 256, "%.40s didn't unpack right (the download may be damaged)", name);
			goto done;
		}
	}
	if (k != entries)
		text_print(error, 256, "the download's list of files doesn't read");
	else
		result = 0;
done:
	free(directory);
	free(in);
	free(out);
	CloseHandle(file);
	return result;
}

static int free_megabytes(char const *maps, unsigned long *megabytes)
{
	ULARGE_INTEGER available, total, free_bytes;
	char root[4] = {maps[0], ':', '\\', 0};
	if (!GetDiskFreeSpaceExA(root, &available, &total, &free_bytes))
		return 0;
	*megabytes = (unsigned long)(available.QuadPart >> 20);
	return 1;
}

/* an item's zip downloaded to zip, its size and SHA-256 checked as the catalog has them; 0 when it is */
static int fetch_zip(struct library const *library, struct library_item const *item, char const *zip,
	char const *maps, struct download_report const *report, char *error)
{
	char url[720];
	unsigned char digest[32];
	unsigned long size = 0;
	struct writer w;
	if (!strncmp(item->file, "http://", 7) || !strncmp(item->file, "https://", 8))
		text_print(url, sizeof(url), "%s", item->file);
	else
		text_print(url, sizeof(url), "%s%s", library->base, item->file);
	memset(&w, 0, sizeof(w));
	sha256_start(&w.sha);
	w.file = CreateFileA(zip, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (w.file == INVALID_HANDLE_VALUE)
	{
		text_print(error, 256, "couldn't write in %s", maps);
		return 1;
	}
	if (download(url, item->size, write_put, &w, report, &size, error))
	{
		CloseHandle(w.file);
		DeleteFileA(zip);
		if (w.failed)
			text_print(error, 256, "couldn't write the download (is %c: full?)", maps[0]);
		return 1;
	}
	CloseHandle(w.file);
	sha256_end(&w.sha, digest);
	if (w.done != item->size || memcmp(digest, item->sha256, 32))
	{
		DeleteFileA(zip);
		text_print(error, 256, "the download isn't the library's file (it changed, or came damaged): try again");
		return 1;
	}
	return 0;
}

static void write_mark(char const *path, struct library_item const *item, char const *what)
{
	FILE *file;
	int k;
	if ((file = fopen(path, "w")) == NULL)
		return;
	fprintf(file, "From the map library: %s%s\nfile: %s\ngroup: %s\nsha256: ", item->name, what, item->file, item->group);
	for (k = 0; k < 32; k++)
		fprintf(file, "%02x", item->sha256[k]);
	fprintf(file, "\n");
	fclose(file);
}

/* (format 2) a pack's shared part put in maps\<pack>\: its zip unpacked into maps\<pack>\shared.hmp_dl\ (the game
skips it), each file then moved up in place of the one there; its mark written last */
static int shared_get(struct library const *library, struct library_item const *pack, char const *maps,
	struct download_report const *report, char *error)
{
	WIN32_FIND_DATAA found;
	char folder[300], zip[320], fresh[320], pattern[330], from[400], to[400], mark[330];
	unsigned long megabytes, need = (pack->size >> 20) + (pack->unpacked >> 20) + 2;
	HANDLE find;
	int failed = 0;
	if (!pack->file[0])
		return 0;
	library_folder(pack, maps, folder, sizeof(folder));
	CreateDirectoryA(folder, NULL);
	library_tidy(folder);
	if (free_megabytes(maps, &megabytes) && megabytes < need)
	{
		text_print(error, 256, "%c: needs %lu MB free for %s's shared files (%lu MB now)", maps[0], need, pack->name,
			megabytes);
		return 1;
	}
	text_print(zip, sizeof(zip), "%s\\shared.hmp_dl.zip", folder);
	text_print(fresh, sizeof(fresh), "%s\\shared.hmp_dl", folder);
	if (fetch_zip(library, pack, zip, maps, report, error))
		return 1;
	if (unzip(zip, fresh, pack->unpacked, report, error))
	{
		DeleteFileA(zip);
		delete_tree(fresh, 2);
		return 1;
	}
	DeleteFileA(zip);
	text_print(pattern, sizeof(pattern), "%s\\*", fresh);
	find = FindFirstFileA(pattern, &found);
	if (find != INVALID_HANDLE_VALUE)
	{
		do
		{
			if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
				continue;
			text_print(from, sizeof(from), "%s\\%s", fresh, found.cFileName);
			text_print(to, sizeof(to), "%s\\%s", folder, found.cFileName);
			DeleteFileA(to);
			if (!MoveFileA(from, to))
				failed = 1;
		} while (FindNextFileA(find, &found));
		FindClose(find);
	}
	delete_tree(fresh, 2);
	if (failed)
	{
		text_print(error, 256, "couldn't put %s's shared files in place", pack->name);
		return 1;
	}
	text_print(mark, sizeof(mark), "%s\\" LIBRARY_PACK_MARK, folder);
	write_mark(mark, pack, " (its shared files)");
	return 0;
}

int library_get(struct library const *library, struct library_item const *item, char const *maps,
	struct download_report const *report, char *error)
{
	char zip[300], fresh[300], final[300], old[300], mark[320], parent[300], top[300];
	unsigned long megabytes, need = (item->size >> 20) + (item->unpacked >> 20) + 2;
	/* (format 2: a pack is its shared part; a pack's map brings its pack's shared part when that isn't here) */
	if (item->pack && library->format >= 2)
		return shared_get(library, item, maps, report, error);
	if (item->pack_of[0] && item->pack_index >= 0)
	{
		struct library_item const *pack = &library->items[item->pack_index];
		if (!shared_present(pack, maps) && shared_get(library, pack, maps, report, error))
			return 1;
	}
	library_folder(item, maps, final, sizeof(final));
	text_print(parent, sizeof(parent), "%s", final);
	*strrchr(parent, '\\') = 0;
	CreateDirectoryA(parent, NULL);
	library_tidy(parent);
	if (free_megabytes(maps, &megabytes) && megabytes < need)
	{
		text_print(error, 256, "%c: needs %lu MB free for it (%lu MB now)", maps[0], need, megabytes);
		return 1;
	}
	text_print(zip, sizeof(zip), "%s.hmp_dl.zip", final);
	text_print(fresh, sizeof(fresh), "%s.hmp_dl", final);
	text_print(old, sizeof(old), "%s.hmp_old", final);
	if (fetch_zip(library, item, zip, maps, report, error))
		return 1;
	if (unzip(zip, fresh, item->unpacked, report, error))
	{
		DeleteFileA(zip);
		delete_tree(fresh, 2);
		return 1;
	}
	DeleteFileA(zip);
	text_print(mark, sizeof(mark), "%s\\" LIBRARY_MARK, fresh);
	write_mark(mark, item, "");
	/* (swapped in: the old one aside, the new one in its place, the old one gone) */
	if (folder_exists(final) && !MoveFileA(final, old))
	{
		delete_tree(fresh, 2);
		text_print(error, 256, "couldn't move the map that's there now aside");
		return 1;
	}
	if (!MoveFileA(fresh, final))
	{
		MoveFileA(old, final);
		delete_tree(fresh, 2);
		text_print(error, 256, "couldn't put the map in place");
		return 1;
	}
	if (folder_exists(old))
		delete_tree(old, 2);
	/* (a copy put in maps\<item>\ by hand: this one in its place now) */
	text_print(top, sizeof(top), "%s\\%s", maps, item->item);
	if (!item->pack && !item->pack_of[0] && folder_exists(top))
		delete_tree(top, 2);
	return 0;
}

/* (a file's SHA-256 and size) */
static int file_sha256(char const *path, unsigned char *digest, unsigned long *size)
{
	HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	unsigned char *buffer;
	struct sha256 sha;
	DWORD got;
	int ok = 1;
	if (file == INVALID_HANDLE_VALUE)
		return 0;
	if (!(buffer = malloc(PIECE)))
	{
		CloseHandle(file);
		return 0;
	}
	*size = 0;
	sha256_start(&sha);
	for (;;)
	{
		if (!ReadFile(file, buffer, PIECE, &got, NULL))
		{
			ok = 0;
			break;
		}
		if (!got)
			break;
		sha256_add(&sha, buffer, got);
		*size += got;
	}
	sha256_end(&sha, digest);
	free(buffer);
	CloseHandle(file);
	return ok;
}

int library_pictures(struct library const *library, char const *cache, struct download_report const *report,
	char *error)
{
	struct library_item file_item;
	char fresh[320];
	unsigned char digest[32];
	unsigned long size = 0;
	if (!library->pictures_file[0])
	{
		text_print(error, 256, "the library has no pictures");
		return 1;
	}
	/* (kept from before: the same file) */
	if (file_sha256(cache, digest, &size) && size == library->pictures_size && !memcmp(digest, library->pictures_sha256, 32))
		return 0;
	memset(&file_item, 0, sizeof(file_item));
	text_print(file_item.file, sizeof(file_item.file), "%s", library->pictures_file);
	file_item.size = library->pictures_size;
	memcpy(file_item.sha256, library->pictures_sha256, 32);
	text_print(fresh, sizeof(fresh), "%s.hmp_dl", cache);
	if (fetch_zip(library, &file_item, fresh, cache, report, error))
		return 1;
	DeleteFileA(cache);
	if (!MoveFileA(fresh, cache))
	{
		DeleteFileA(fresh);
		text_print(error, 256, "couldn't keep the library's pictures");
		return 1;
	}
	return 0;
}

int library_picture(char const *cache, struct library_item const *item, unsigned char *out)
{
	HANDLE file;
	unsigned char head[12];
	int ok;
	if (item->picture < 0)
		return 1;
	file = CreateFileA(cache, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_HANDLE_VALUE)
		return 1;
	ok = read_at(file, 0, head, 12) && !memcmp(head, "OXLP", 4) && u32(head + 4) == 1 &&
		(unsigned long)item->picture < u32(head + 8) &&
		read_at(file, 12 + (unsigned long)item->picture * LIBRARY_PICTURE_SIZE, out, LIBRARY_PICTURE_SIZE);
	CloseHandle(file);
	return ok ? 0 : 1;
}

int library_remove(struct library_item const *item, char const *maps, char *error)
{
	char folder[300];
	library_folder(item, maps, folder, sizeof(folder));
	delete_tree(folder, 2);
	if (folder_exists(folder))
	{
		text_print(error, 256, "couldn't delete all of %s", folder);
		return 1;
	}
	/* (and the Library folder, once nothing's in it) */
	if (!item->pack)
	{
		*strrchr(folder, '\\') = 0;
		RemoveDirectoryA(folder);
	}
	return 0;
}
