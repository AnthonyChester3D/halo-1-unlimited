/*
SERVER_POOL.H

A dedicated server's map pool (server_pool.c; docs/dedicated_server.md): server.playlist = "pool" plays, instead of
the rotation's entries in order, a map of server.pool at random (none of the server.pool_recent maps played last when
there are others) with one of the gametypes it has ticked, at random. server.pool's grammar:

    pool  := item { "," item }
    item  := map [ ":" gametype { "|" gametype } ]       (no gametype: slayer)

a map and a gametype as a rotation entry has them (server_rotation.h); rules aren't taken (a gametype file has its
own). Each map and gametype pair is checked as the rotation's entries are: the map there, the gametype one there is.
*/

#ifndef __SERVER_POOL_H
#define __SERVER_POOL_H

#include "../src/server_rotation.h" /* port: port/linux/src/server_rotation.c */

enum
{
	SERVER_POOL_MAXIMUM_MAPS = 128,
	SERVER_POOL_MAXIMUM_GAMETYPES = 16,
	SERVER_POOL_MAXIMUM_TEXT = 4096,
	SERVER_POOL_MAXIMUM_RECENT = 16,
	/* (a lobby entry's index for the pool's pick: neither the rotation's nor sv_map's, NONE) */
	SERVER_POOL_INDEX = -2,
};

struct server_pool_item
{
	char map[SERVER_MAP_SIZE];
	/* the map as server_rotation_resolve finds it (lowercased: the recent maps' list) */
	char map_name[SERVER_MAP_SIZE];
	short gametype_count;
	char gametypes[SERVER_POOL_MAXIMUM_GAMETYPES][SERVER_GAMETYPE_SIZE];
	/* each pair's reason it can't be played (empty: it can) */
	char rejected[SERVER_POOL_MAXIMUM_GAMETYPES][SERVER_REASON_SIZE];
};

struct server_pool
{
	short count;
	struct server_pool_item items[SERVER_POOL_MAXIMUM_MAPS];
	/* maps or gametypes past the limits, or a text past SERVER_POOL_MAXIMUM_TEXT, left out */
	boolean truncated;
};

/* the pool's text read (every pair, rejected ones too: server_pool_check says which) */
void server_pool_parse(char const *text, struct server_pool *pool);
/* each pair checked as a rotation entry is (its map there, its gametype one there is) */
void server_pool_check(struct server_pool *pool);
/* the number of pairs that can be played */
long server_pool_playable(struct server_pool const *pool);
/* the pool as one text: "map:gametype|gametype, ..." */
void server_pool_text(struct server_pool const *pool, char *text, long size);
/* a pick: a map at random among those not among recent (its count maps played last) when the pool has another, then
one of its gametypes at random (teams given: none it says is a team game's); its entry made and checked. TRUE, else
FALSE (nothing playable) */
boolean server_pool_pick_with(struct server_pool const *pool, char const (*recent)[SERVER_MAP_SIZE], long recent_count,
	boolean (*teams)(struct server_entry const *entry), struct server_entry *entry);
/* whether the pool has a game teams says isn't a team game's (one player can play it) */
boolean server_pool_has_solo_with(struct server_pool const *pool, boolean (*teams)(struct server_entry const *entry));

/* which gametypes the maps have shown they have, when the server loaded them (game_engine.c's
game_engine_map_supports): the engines' bits (server_rotation.h's _server_engine_*), and the map's name; noted in
map_gametypes.txt beside bans.txt. server_pool_map_supports: a map's bits, -1 when it hasn't been loaded */
void server_pool_note_supports(char const *map, unsigned long engines);
long server_pool_map_supports(char const *map);

#endif
