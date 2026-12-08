/*
SERVER_GAMETYPES.H

A dedicated server's gametypes (server_gametypes.c): a rotation entry's
gametype (a built-in's name, an OpenCE gametype's, a gametype file's, a saved
gametype's) and its rules made into the game's variant and PC options.
*/

#ifndef __SERVER_GAMETYPES_H
#define __SERVER_GAMETYPES_H

#include "../src/server_rotation.h" /* port: port/linux/src/server_rotation.c */

struct game_variant;
struct game_variant_options;

/* the variant and options of the gametype, the rules over it: TRUE, else
FALSE and why */
boolean server_gametype_build(char const *gametype, struct server_rule const *rules, long rule_count,
	struct game_variant *variant, struct game_variant_options *options, char *reason, long reason_size);
/* the entry rejected if its gametype and rules cannot be built (or it is a
co-op entry: those need nothing more) */
void server_gametype_check_entry(struct server_entry *entry);
/* the built-in gametypes' names (game_engine_get_variant_by_name's and the
Xbox's other default gametypes'), and OpenCE's; NULL past the last */
char const *server_gametype_builtin_name(long index);
/* the name of a game engine (game_engine_index): "ctf", "slayer", "oddball",
"king", "race" */
char const *server_gametype_engine_name(long game_engine_index);

/* the page's gametype editor: /api/gametypes "builtin_values", each built-in gametype's value of every rule of its
engine (what a field a file leaves out plays as) */
struct server_json;
void server_gametype_builtin_values(struct server_json *json);

/* the last build's spawn_grenades as game_engine.c's game_engine_spawn_grenades_players: SHORT_MAX always, 16 only up
to 16 players, 0 never */
short server_gametype_spawn_grenades_players(void);

#endif
