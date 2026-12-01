/*
NETWORK_GAME_MANAGER.H

header included in hcex build.
*/

#ifndef __NETWORK_GAME_MANAGER_H
#define __NETWORK_GAME_MANAGER_H
#pragma once

/* ---------- headers */

#include "game/game_engine.h"
#include "game/players.h"

/* ---------- constants */

/* ---------- macros */

/* ---------- structures */

struct network_game;
struct network_machine;
struct network_player;

struct network_machine
{
	wchar_t name[32];
	char machine_index;
	byte __padding41[3];
};

/* oxbox: the host's marks in a machine's padding, which the settings carry
(retail and older builds send 0 there): its own machine (1), and how far
along a machine's download of the map is (1 + percent; 0: none), for the
lobby's machine names (ui_widget_game_data_input_functions.c) */
#define NETWORK_MACHINE_HOST_MARK(machine) ((machine)->__padding41[0])
#define NETWORK_MACHINE_DOWNLOAD_MARK(machine) ((machine)->__padding41[1])

struct network_game_map
{
	long version;
	char name[0x80];
};

struct network_game_local_data
{
	boolean game_objects_loaded;
	byte __padding431[3];
};

/* port: network_game's cooperative_flags */
enum
{
	/* the players pass through each other (Server Setup's PLAYER COLLISIONS:
	OFF, co-op's): network_coop_player_collisions */
	_network_game_cooperative_no_player_collisions_bit = 0,
	/* the players do their AI allies no harm (Server Setup's ALLY FRIENDLY
	FIRE: OFF, co-op's): network_coop_ally_friendly_fire */
	_network_game_cooperative_no_ally_friendly_fire_bit = 1,
	/* the host is a dedicated server: its loading zones ask for most of the
	players, not the host's (network_coop_host_dedicated) */
	_network_game_cooperative_dedicated_bit = 2,
	/* port: players standing on a vehicle are carried by it (OpenCE's network version 43, the host's decision for the
	running game). Halo 1 Unlimited doesn't carry them: an Xbox client plays on, riders drawn where the host puts them
	(network_distributed.c) */
	_network_game_cooperative_vehicle_riding_bit = 3,
	/* oxbox (v1.250): the network co-op level just played was won (the host's win, not a script's switch): each client
	saves it to its players' profiles as it hears it (network_client_manager.c); cleared once the next round runs */
	_network_game_cooperative_won_bit = 5,
	/* oxbox: the host alone runs the scripts, in a multiplayer game too (a
	dedicated server's server.host_scripts): network_scripts_host_only. The
	byte's last bit, clear of the co-op bits OpenCE may add */
	_network_game_host_scripts_bit = 7,
	/* oxbox: a co-op lobby its host locked (HOST CO-OP GAME's Y): no console new to it joins, in the lobby or the game
	(network_server_manager.c's network_game_server_port_lock); its clients' lobbies say so */
	_network_game_locked_bit = 6,
};

struct network_game
{
	wchar_t name[16];
	struct network_game_map map;
	struct game_variant variant;
	/* port: co-op's switches (_network_game_cooperative_*_bit), in a byte the
	Xbox's game left as padding, which builds before them send as 0 */
	byte cooperative_flags;
	char minimum_players;
	/* port: 128 does not fit a signed char */
	byte maximum_players;
	byte maximum_teams;
	short difficulty;
	short machine_count;
	/* port: the native builds' session limits, 128 machines and players
	(port/linux/include/halo_port_limits.h) */
	struct network_machine machines[HALO_PORT_MAXIMUM_NETWORK_MACHINES];
	short player_count;
	struct network_player players[HALO_PORT_MAXIMUM_NETWORK_PLAYERS];
	short __unknown426;
	unsigned long random_seed;
	long number_of_games_played;
	/* port: the gametype's PC options (game_engine.h) */
	struct game_variant_options variant_options;
	struct network_game_local_data local_data;
	/* port: OpenCE's MCC identity (network version 42): the map's content and its package's metadata, SHA-256; zero
	for an Xbox or Custom Edition map */
	byte mcc_content_sha256[32];
	byte mcc_metadata_sha256[32];
};

/* ---------- prototypes/EXAMPLE.C */

void network_game_invalidate_player(
	struct network_player *player);
void network_game_end_and_load_ui(
	struct network_game *game);
void network_game_assign_players_to_team(
	struct network_game *game,
	char const *prefix);
boolean network_player_is_valid(
	struct network_player *player);
/* oxbox: bots (port/linux/game/bots.c). A bot is a player of the host's
machine at a controller index no gamepad has, NETWORK_BOT_CONTROLLER_FIRST
on: network_player_is_valid() says no to it, so the code that walks a
machine's local players (the menus, the gamepads) passes it by, and the
code that holds every player in the game asks network_player_is_present().
A host's bot may instead be the one player of a machine index no machine has,
at controller 0 (network_game_server_add_bot): a player as any other to the
other machines, PCs too, which know only controllers 0 to 3. Only the host
knows it for a bot: its machine's bit in network_game_bot_machines */
#define NETWORK_BOT_CONTROLLER_FIRST 16
/* the host's bots' machine indices, a bit each (0 on every other machine) */
extern unsigned long network_game_bot_machines;
#define NETWORK_BOT_MACHINE_LIMIT 16
/* the host's bot mode + 1 in a field the Xbox game left unused (0: off, or
a host without bots), for the lobby's label on every machine */
#define NETWORK_GAME_BOT_MODE(game) ((game)->__unknown426)
/* (oxbox: one under the most players an Xbox joins, so every machine knows the bots of any game an Xbox is in (31 in
v1.193, 15 again since v1.194); a host's own bots stay under its most players, bots.c BOTS_MOST) */
#define NETWORK_BOT_MAXIMUM_COUNT (HALO_PORT_XBOX_JOINED_PLAYERS - 1)
boolean network_player_is_bot(
	struct network_player const *player);
boolean network_player_is_present(
	struct network_player *player);
boolean network_game_add_machine(
	struct network_game *game,
	struct network_machine *machine);
boolean network_game_update_machine(
	struct network_game *game,
	struct network_machine *machine);
void xbox_set_machine_name(
	char const *machine_name);
void network_game_generate_local_machine_name(
	wchar_t *machine_name);
boolean network_game_spawn_player(
	struct network_player *player);
boolean network_game_player_is_valid(
	struct network_player *player,
	struct network_game *game);
void network_game_reset_for_next_round(
	struct network_game *game,
	boolean unload_game_objects);
boolean network_game_add_player(
	struct network_game *game,
	struct network_player *player);
boolean network_game_has_free_player_slot(
	struct network_game *game);
boolean network_game_has_open_player_slot(
	struct network_game *game);
void network_game_invalidate_machine(
	struct network_game *game,
	word machine_index);
void network_game_invalidate(
	struct network_game *game);
boolean network_game_update_player(
	struct network_game *game,
	struct network_player *player);
boolean network_game_remove_player(
	struct network_game *game,
	struct network_player *player);
boolean network_game_remove_machine(
	struct network_game *game,
	struct network_machine *machine);
boolean network_game_create_game_objects(
	struct network_game *game);

/* ---------- globals */

/* ---------- public code */

#endif // __NETWORK_GAME_MANAGER_H
