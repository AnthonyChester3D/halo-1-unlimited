/*
SERVER_POOL.C

A dedicated server's map pool (server_pool.h): server.pool read and checked, a game picked from it, and the
gametypes each map has shown it has when the server loaded it (map_gametypes.txt).
*/

#include "cseries.h"
#include "server_pool.h"
#include "server_gametypes.h"
#include "../src/server_mode.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if HALO_SERVER_BUILD


static int pool_lower(int c)
{
	return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static void pool_copy_lower(char *out, char const *in, long size)
{
	long k;

	for (k = 0; k < size - 1 && in[k]; k++)
		out[k] = (char)pool_lower((unsigned char)in[k]);
	out[k] = 0;
}

/* (a piece of text, its spaces at either end left out) */
static void pool_trimmed(char const *from, char const *to, char *out, long size)
{
	long length;

	while (from < to && (*from == ' ' || *from == '\t' || *from == '\r' || *from == '\n'))
		from++;
	while (to > from && (to[-1] == ' ' || to[-1] == '\t' || to[-1] == '\r' || to[-1] == '\n'))
		to--;
	length = (long)(to - from);
	if (length > size - 1)
		length = size - 1;
	memcpy(out, from, (size_t)length);
	out[length] = 0;
}

void server_pool_parse(
	char const *text,
	struct server_pool *pool)
{
	char const *at = text ? text : "";
	long length = (long)strlen(at);

	memset(pool, 0, sizeof(*pool));
	if (length > SERVER_POOL_MAXIMUM_TEXT)
	{
		length = SERVER_POOL_MAXIMUM_TEXT;
		pool->truncated = TRUE;
	}
	while (length > 0)
	{
		char const *end = at;
		char const *colon;
		char item_text[SERVER_POOL_MAXIMUM_TEXT + 1];
		struct server_pool_item *item;

		while (end < at + length && *end != ',' && *end != ';' && *end != '\n')
			end++;
		pool_trimmed(at, end, item_text, sizeof(item_text));
		length -= (long)(end - at) + (end < at + length ? 1 : 0);
		at = end + 1;
		if (!item_text[0] || item_text[0] == '#')
			continue;
		if (pool->count == SERVER_POOL_MAXIMUM_MAPS)
		{
			pool->truncated = TRUE;
			break;
		}
		item = &pool->items[pool->count++];
		colon = strchr(item_text, ':');
		pool_trimmed(item_text, colon ? colon : item_text + strlen(item_text), item->map, sizeof(item->map));
		if (!colon)
		{
			strcpy(item->gametypes[0], "slayer");
			item->gametype_count = 1;
			continue;
		}
		for (colon++; *colon; )
		{
			char const *bar = strchr(colon, '|');
			char const *stop = bar ? bar : colon + strlen(colon);

			if (item->gametype_count == SERVER_POOL_MAXIMUM_GAMETYPES)
			{
				pool->truncated = TRUE;
				break;
			}
			pool_trimmed(colon, stop, item->gametypes[item->gametype_count], SERVER_GAMETYPE_SIZE);
			if (item->gametypes[item->gametype_count][0])
				item->gametype_count++;
			colon = bar ? bar + 1 : stop;
		}
		if (!item->gametype_count)
		{
			strcpy(item->gametypes[0], "slayer");
			item->gametype_count = 1;
		}
	}
}

/* the pair as a rotation entry: TRUE when it says something (its rejected: whether it can be played) */
static boolean pool_entry(
	struct server_pool_item const *item,
	short gametype,
	struct server_entry *entry)
{
	char text[SERVER_ENTRY_TEXT_SIZE];
	int length = snprintf(text, sizeof(text), "%s:%s", item->map, item->gametypes[gametype]);

	if (length <= 0 || length >= (int)sizeof(text) || strchr(item->gametypes[gametype], '+'))
		return FALSE;
	return server_rotation_parse_entry(text, length, entry) != 0;
}

void server_pool_check(
	struct server_pool *pool)
{
	static struct server_entry entry;
	short index, gametype;

	for (index = 0; index < pool->count; index++)
	{
		struct server_pool_item *item = &pool->items[index];

		item->map_name[0] = 0;
		for (gametype = 0; gametype < item->gametype_count; gametype++)
		{
			item->rejected[gametype][0] = 0;
			if (!pool_entry(item, gametype, &entry))
			{
				snprintf(item->rejected[gametype], SERVER_REASON_SIZE, "not a map and gametype");
				continue;
			}
			if (!entry.rejected[0])
				server_rotation_resolve(&entry);
			if (!entry.rejected[0])
				server_gametype_check_entry(&entry);
			if (!strcmp(entry.gametype, "coop"))
				snprintf(entry.rejected, sizeof(entry.rejected), "co-op isn't for the pool");
			if (entry.rejected[0])
				snprintf(item->rejected[gametype], SERVER_REASON_SIZE, "%s", entry.rejected);
			else if (!item->map_name[0])
				pool_copy_lower(item->map_name, entry.map_name[0] ? entry.map_name : item->map, sizeof(item->map_name));
		}
		if (!item->map_name[0])
			pool_copy_lower(item->map_name, item->map, sizeof(item->map_name));
	}
}

long server_pool_playable(
	struct server_pool const *pool)
{
	long count = 0;
	short index, gametype;

	for (index = 0; index < pool->count; index++)
		for (gametype = 0; gametype < pool->items[index].gametype_count; gametype++)
			count += !pool->items[index].rejected[gametype][0];
	return count;
}

void server_pool_text(
	struct server_pool const *pool,
	char *text,
	long size)
{
	long used = 0;
	short index, gametype;

	if (size <= 0)
		return;
	text[0] = 0;
	for (index = 0; index < pool->count && used < size - 1; index++)
	{
		struct server_pool_item const *item = &pool->items[index];

		used += snprintf(text + used, (size_t)(size - used), "%s%s:", index ? ", " : "", item->map);
		for (gametype = 0; gametype < item->gametype_count && used < size - 1; gametype++)
			used += snprintf(text + used, (size_t)(size - used), "%s%s", gametype ? "|" : "", item->gametypes[gametype]);
	}
	if (used >= size)
		text[size - 1] = 0;
}

static unsigned long pool_random(
	void)
{
	static unsigned long state;

	if (!state)
		state = (unsigned long)time(NULL) ^ 0x9E3779B9ul ^ ((unsigned long)clock() << 16);
	state ^= state << 13;
	state ^= state >> 17;
	state ^= state << 5;
	return state & 0x7FFFFFFF;
}

static boolean pool_recent(
	char const *map_name,
	char const (*recent)[SERVER_MAP_SIZE],
	long recent_count)
{
	long k;

	for (k = 0; k < recent_count; k++)
		if (!strcmp(recent[k], map_name))
			return TRUE;
	return FALSE;
}

/* the item's pairs that can be played (solo: and aren't a team game's, when teams is given) */
static short pool_choices(
	struct server_pool_item const *item,
	boolean (*teams)(struct server_entry const *entry),
	short *choices)
{
	static struct server_entry entry;
	short gametype, count = 0;

	for (gametype = 0; gametype < item->gametype_count; gametype++)
	{
		if (item->rejected[gametype][0])
			continue;
		if (teams && (!pool_entry(item, gametype, &entry) || (server_rotation_resolve(&entry), teams(&entry))))
			continue;
		choices[count++] = gametype;
	}
	return count;
}

boolean server_pool_pick_with(
	struct server_pool const *pool,
	char const (*recent)[SERVER_MAP_SIZE],
	long recent_count,
	boolean (*teams)(struct server_entry const *entry),
	struct server_entry *entry)
{
	short candidates[SERVER_POOL_MAXIMUM_MAPS];
	short choices[SERVER_POOL_MAXIMUM_GAMETYPES];
	short count = 0, pass, index;

	/* (first the maps not played lately, then any: a pool smaller than the recent list still plays) */
	for (pass = 0; pass < 2 && !count; pass++)
	{
		for (index = 0; index < pool->count; index++)
		{
			if (pass == 0 && pool_recent(pool->items[index].map_name, recent, recent_count))
				continue;
			if (pool_choices(&pool->items[index], teams, choices))
				candidates[count++] = index;
		}
	}
	while (count > 0)
	{
		short pick = (short)(pool_random() % (unsigned long)count);
		struct server_pool_item const *item = &pool->items[candidates[pick]];
		short choice_count = pool_choices(item, teams, choices);

		if (choice_count && pool_entry(item, choices[pool_random() % (unsigned long)choice_count], entry))
		{
			server_rotation_resolve(entry);
			if (!entry->rejected[0])
				server_gametype_check_entry(entry);
			if (!entry->rejected[0])
				return TRUE;
		}
		candidates[pick] = candidates[--count];
	}
	return FALSE;
}

boolean server_pool_has_solo_with(
	struct server_pool const *pool,
	boolean (*teams)(struct server_entry const *entry))
{
	short choices[SERVER_POOL_MAXIMUM_GAMETYPES];
	short index;

	for (index = 0; index < pool->count; index++)
		if (pool_choices(&pool->items[index], teams, choices))
			return TRUE;
	return FALSE;
}

/* (server_mode.c's start: how many of a pool text's pairs can be played; it has none of the game's headers) */
int server_pool_config_playable(
	char const *text)
{
	static struct server_pool pool;

	server_pool_parse(text, &pool);
	server_pool_check(&pool);
	return (int)server_pool_playable(&pool);
}

/* ---------- the gametypes the maps have shown they have (map_gametypes.txt) */

enum { POOL_SUPPORTS_MAXIMUM = 1024 };

static struct
{
	boolean read;
	long count;
	struct { char map[SERVER_MAP_SIZE]; unsigned long engines; } maps[POOL_SUPPORTS_MAXIMUM];
} pool_supports;

/* (a file beside bans.txt: d:\\, as network_distributed.c's bans; fopen, remove and rename translate it, as
CreateFile does: port/linux/src/xbox_files.c) */
static void pool_supports_path(char *path, int size)
{
	snprintf(path, (size_t)size, "d:\\map_gametypes.txt");
}

static void pool_supports_read(void)
{
	char path[1100], line[SERVER_MAP_SIZE + 32];
	FILE *file;

	if (pool_supports.read)
		return;
	pool_supports.read = TRUE;
	pool_supports_path(path, sizeof(path));
	if (!(file = fopen(path, "r")))
		return;
	while (fgets(line, sizeof(line), file) && pool_supports.count < POOL_SUPPORTS_MAXIMUM)
	{
		char *space = strchr(line, ' ');
		char *end;

		if (line[0] == '#' || !space)
			continue;
		pool_supports.maps[pool_supports.count].engines = strtoul(line, &end, 16) & _server_engine_all;
		pool_trimmed(space + 1, space + strlen(space), pool_supports.maps[pool_supports.count].map, SERVER_MAP_SIZE);
		if (end == space && pool_supports.maps[pool_supports.count].map[0])
			pool_supports.count++;
	}
	fclose(file);
}

long server_pool_map_supports(
	char const *map)
{
	char key[SERVER_MAP_SIZE];
	long k;

	pool_supports_read();
	pool_copy_lower(key, map, sizeof(key));
	for (k = 0; k < pool_supports.count; k++)
		if (!strcmp(pool_supports.maps[k].map, key))
			return (long)pool_supports.maps[k].engines;
	return -1;
}

void server_pool_note_supports(
	char const *map,
	unsigned long engines)
{
	char key[SERVER_MAP_SIZE], path[1100], temporary[1110];
	FILE *file;
	long k;

	if (!map || !map[0])
		return;
	pool_supports_read();
	pool_copy_lower(key, map, sizeof(key));
	engines &= _server_engine_all;
	for (k = 0; k < pool_supports.count && strcmp(pool_supports.maps[k].map, key); k++)
		;
	if (k < pool_supports.count && pool_supports.maps[k].engines == engines)
		return;
	if (k == pool_supports.count)
	{
		if (k == POOL_SUPPORTS_MAXIMUM)
			return;
		pool_supports.count++;
		snprintf(pool_supports.maps[k].map, SERVER_MAP_SIZE, "%s", key);
	}
	pool_supports.maps[k].engines = engines;
	pool_supports_path(path, sizeof(path));
	snprintf(temporary, sizeof(temporary), "%s.new", path);
	if (!(file = fopen(temporary, "w")))
		return;
	fprintf(file, "# The gametypes each map has shown it has, when this server loaded it (server_pool.c): the game\n"
		"# engines' bits in hex (1 CTF, 2 Slayer, 4 Oddball, 8 King of the Hill, 10 Race), then the map.\n");
	for (k = 0; k < pool_supports.count; k++)
		fprintf(file, "%02lx %s\n", pool_supports.maps[k].engines, pool_supports.maps[k].map);
	if (fclose(file) == 0)
	{
		remove(path);
		rename(temporary, path);
	}
}

#else

void server_pool_parse(char const *text, struct server_pool *pool) { memset(pool, 0, sizeof(*pool)); }
void server_pool_check(struct server_pool *pool) { }
long server_pool_playable(struct server_pool const *pool) { return 0; }
void server_pool_text(struct server_pool const *pool, char *text, long size) { if (size > 0) text[0] = 0; }
boolean server_pool_pick_with(struct server_pool const *pool, char const (*recent)[SERVER_MAP_SIZE], long recent_count,
	boolean (*teams)(struct server_entry const *entry), struct server_entry *entry) { return FALSE; }
boolean server_pool_has_solo_with(struct server_pool const *pool, boolean (*teams)(struct server_entry const *entry))
	{ return FALSE; }
void server_pool_note_supports(char const *map, unsigned long engines) { }
long server_pool_map_supports(char const *map) { return -1; }
int server_pool_config_playable(char const *text) { return 0; }

#endif
