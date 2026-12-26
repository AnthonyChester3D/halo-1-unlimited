/*
BOTS.C (oxbox)

Bots for system link games: players of the host's own machine at controller
indices no gamepad has (network_game_manager.h), which the host adds to the
game and drives with an action of its own each tick, as a person's gamepad
would (player_queues_new.c's update_server_next_update). Every machine plays
them as any other player of the host's: their units are the host's, sent to
the clients with the other players' (network_distributed.c).

The host keeps as many bots as it wants (bots_wanted), one change at a time,
while nothing holds them (network_game_server_bots_held: the lobby closed
while the game loads, a person waiting to join, a bot leaving to make room).
A person joining a full game takes a bot's place
(network_game_server_add_player_to_game).

The host picks a mode in the lobby with Y (bots_lobby_button): Off, Suggested
(up to the map's suggested most players: its card's, or 8), Max (16 players)
or Custom (a count of bots, RT more, LT fewer). The mode lasts from game to
game, but is never saved: it is Off again when the console starts. The lobby's
countdown bar says it on every machine (bots_render), from the settings
(NETWORK_GAME_BOT_MODE).

Milestone 3 (test build 28): the bots walk the map (the movement section
below). Milestone 4 (29): they fight. Milestone 5 (36): they crouch, jump and
crouch-jump, and step off ledges (moving like a player). Milestone 6 (37): the
gametype's objective. Milestone 7 (38): the difficulty (Black in the lobby),
power items, backing off when hurt, teammates. Milestone 8 (39): vehicles.

Test builds start in Custom with OXBOX_EXTRA=-DOXBOX_TEST_BOTS=<count> (and
the bot log on, and logs of each bot's goal, jumps, searches that end short,
and the waypoints); -DOXBOX_TEST_BOT_KILLS adds the host's player killing a
bot every 20 seconds.
*/

#include "cseries.h"
#include "cseries/cseries_windows.h"
#include "cseries/errors.h"
#include "game/game.h"
#include "game/game_engine.h"
#include "game/game_globals.h"
#include "game/players.h"
#include "networking/network_game_globals.h"
#include "networking/network_game_manager.h"
#include "networking/network_client_manager.h"
#include "input/input.h"
#include "interface/ui_widget.h"
#if defined(OXBOX_NET_P2P)
boolean hmp_coop_online(short how, boolean locked);
#endif
#include "text/draw_string.h"
#include "rasterizer/rasterizer.h"
#include "tag_files/tag_groups.h"
#include "objects/objects.h"
#include "units/units.h"
#include "units/bipeds.h"
#include "units/biped_definitions.h"
#include "units/unit_definitions.h"
#include "units/vehicles.h"
#include "scenario/scenario.h"
#include "scenario/scenario_definitions.h"
#include "physics/collisions.h"
#include "physics/collision_model_definitions.h"
#include "physics/collision_bsp.h"
#include "physics/collision_bsp_definitions.h"
#include "physics/collision_usage.h"
#include "physics/physics.h"
#include "ai/path.h"
#include "game/game_allegiance.h"
#include "items/items.h"
#include "items/weapons.h"
#include "items/weapon_definitions.h"
#include "items/equipment_definitions.h"
#include "bots.h"
#include "infection.h"

#include <math.h>

/* ---------- constants */

/* the players of a game with bots: one this machine hosts (bots_update does nothing elsewhere; their actions are
built by the host's update, player_queues_new.c). An Xbox hosts at most HALO_PORT_MAXIMUM_HOSTED_PLAYERS, its players
at their slots in its game, under it: the brains for the 32 players it joins were 13 KB more (v1.294) */
#define BOTS_PLAYERS HALO_PORT_MAXIMUM_HOSTED_PLAYERS

enum
{
	/* between two changes to the bots (milliseconds): one at a time, and
	the settings each sends out first */
	BOTS_CHANGE_INTERVAL = 250,
	/* ... in the showcase screensaver's game (showcase.c), which has no other console */
	BOTS_SHOWCASE_CHANGE_INTERVAL = 40,
	/* Suggested on a map that says no player count */
	BOTS_SUGGESTED_DEFAULT = 8,
	/* a network game client's lobby (network_game_globals.c's
	_network_game_client_state_pregame) */
	BOTS_CLIENT_STATE_PREGAME = 2,
};

enum bots_mode
{
	_bots_mode_off,
	_bots_mode_suggested,
	_bots_mode_max,
	_bots_mode_custom,
	NUMBER_OF_BOTS_MODES
};

static char const *const bots_mode_names[NUMBER_OF_BOTS_MODES] = { "Off", "Suggested", "Max", "Custom" };

/* ---------- globals */

/* how well bots fight (milestone 7): the host picks it in the lobby with Black */
enum bots_difficulty
{
	_bots_difficulty_easy,
	_bots_difficulty_normal,
	_bots_difficulty_heroic,
	_bots_difficulty_legendary,
	NUMBER_OF_BOTS_DIFFICULTIES
};

struct bots_skill
{
	char const *name;
	short reaction_ticks;                   /* before the first shot at a new sighting (+ up to 4) */
	real aim_error;                         /* radians, at the start of a sighting */
	real aim_settle;                        /* of the error, kept each tick */
	real aim_turn;                          /* radians a tick (the pitch two thirds of it) */
	real sight_range;
	real sight_angle;                       /* radians, half the cone it notices enemies in */
	long grenade_ticks;                     /* between grenades (+ up to 6 seconds) */
	real fire_tolerance;                    /* how well aimed before it fires (x the normal) */
};

static struct bots_skill const bots_skills[NUMBER_OF_BOTS_DIFFICULTIES] =
{
	{ "Easy", 16, 0.22f, 0.95f, 0.18f, 35.f, 0.70f, 14 * 30, 1.5f },
	{ "Normal", 8, 0.12f, 0.92f, 0.30f, 45.f, 0.87f, 8 * 30, 1.0f },
	{ "Heroic", 5, 0.07f, 0.88f, 0.40f, 50.f, 1.00f, 6 * 30, 0.85f },
	{ "Legendary", 3, 0.04f, 0.84f, 0.50f, 55.f, 1.10f, 5 * 30, 0.75f },
};

static struct
{
	unsigned long last_change;
	short mode;
	short custom_count;
	char suggested_map[128];
	short suggested_players;
	short difficulty;
	short fill_count;                       /* (v1.250 server) "fill N": the suggested mode made up to N, not the map's */
	boolean even_teams;                     /* (server.bots_even_teams) a team game's players made even by a bot */
} bots_globals =
#if defined(OXBOX_TEST_BOTS)
	{ 0, _bots_mode_custom, OXBOX_TEST_BOTS, "", 0, _bots_difficulty_normal };
#else
	{ 0, _bots_mode_off, 4, "", 0, _bots_difficulty_normal };
#endif

#if defined(OXBOX_SHOWCASE)
/* the showcase screensaver's bots are the ones in play (bots_showcase) */
static boolean bots_showcase_on = FALSE;
#endif

/* the lobby's setting (NETWORK_GAME_BOT_MODE): the mode + 1, and the difficulty in the high byte */
#define BOTS_SETTING(mode, difficulty) ((short)((mode) + 1 + ((difficulty) << 8)))
#if defined(OXBOX_CROSSPLAY)
/* oxbox: how long the host has to press Y again, once told that bots drop the lobby's PC players */
#define BOTS_CONFIRM_MILLISECONDS 20000
#endif

static struct bots_skill const *bots_skill(
	void)
{
	return &bots_skills[bots_globals.difficulty >= 0 && bots_globals.difficulty < NUMBER_OF_BOTS_DIFFICULTIES ?
		bots_globals.difficulty : _bots_difficulty_normal];
}

/* the map browser's (hmp_browse.c) and the lobby's (network_game_globals.c, hmp_share.c) */
#if defined(HALO_XBOX_TARGET)
short hmp_browse_suggested_players(char const *level_name);
boolean map_share_status_showing(void);
#endif
char const *network_game_current_map_name(void);
int halo_linux_snprintf(char *buffer, size_t count, char const *format, ...);

/* ---------- private code */

/* the most players the game's map suggests (remembered for the map) */
static short bots_suggested_players(
	void)
{
	char const *map = network_game_current_map_name();

	if (!map)
		return BOTS_SUGGESTED_DEFAULT;
	if (csstrncmp(map, bots_globals.suggested_map, sizeof(bots_globals.suggested_map) - 1))
	{
		csstrncpy(bots_globals.suggested_map, map, sizeof(bots_globals.suggested_map) - 1);
		bots_globals.suggested_map[sizeof(bots_globals.suggested_map) - 1] = 0;
#if defined(HALO_XBOX_TARGET)
		bots_globals.suggested_players = hmp_browse_suggested_players(map);
#else
		/* (a dedicated server: the map's card's, as the Xbox's browser has it: map_share_xbox.c) */
		{
			short folder_map_suggested_players(char const *level_name);

			bots_globals.suggested_players = folder_map_suggested_players(map);
		}
#endif
		if (bots_globals.suggested_players <= 0 || bots_globals.suggested_players > HALO_PORT_MAXIMUM_HOSTED_PLAYERS)
			bots_globals.suggested_players = BOTS_SUGGESTED_DEFAULT;
	}
	return bots_globals.suggested_players;
}

/* (v1.193) the most bots this machine hosts: one seat under its most players (an Xbox's 16: 15) */
#define BOTS_MOST MIN(NETWORK_BOT_MAXIMUM_COUNT, HALO_PORT_MAXIMUM_HOSTED_PLAYERS - 1)

/* how many bots the host wants, with this many people in the game */
#if defined(HALO_XBOX_TARGET)
/* oxbox: the lobby is a co-op game's (HOST CO-OP GAME: a gametype with no game engine, not split screen): no bots, and
its Y is the lock (network_game_server_port_lock), which an online game's listing follows (hmp_online.c hmp_coop_online) */
static boolean bots_coop_lobby(
	struct network_game **game_out)
{
	struct network_game_client *client = global_network_game_client_get();
	struct network_game *game = client ? network_game_client_get_game(client) : NULL;

	if (game_out)
		*game_out = game;
	return game && !game->variant.game_engine_index && !network_game_is_splitscreen_local();
}
#endif

static short bots_wanted(
	short people)
{
	short wanted = 0;
#if defined(HALO_XBOX_TARGET)
	if (bots_coop_lobby(NULL))
		return 0;
#endif

	switch (bots_globals.mode)
	{
	case _bots_mode_suggested:
		wanted = (short)((bots_globals.fill_count ? bots_globals.fill_count : bots_suggested_players()) - people);
		break;
	case _bots_mode_max:
		wanted = (short)(HALO_PORT_MAXIMUM_HOSTED_PLAYERS - people);
		break;
	case _bots_mode_custom:
		wanted = bots_globals.custom_count;
		break;
	}
	if (wanted > HALO_PORT_MAXIMUM_HOSTED_PLAYERS - people)
		wanted = (short)(HALO_PORT_MAXIMUM_HOSTED_PLAYERS - people);
	if (wanted > BOTS_MOST)
		wanted = BOTS_MOST;
	if (wanted < 0)
		wanted = 0;
#if !defined(HALO_XBOX_TARGET)
	/* (v1.250: a dedicated server's even teams: an odd count of players in a team game made even by one bot more, if
	the server has room for it) */
	{
		short most = 0;

		if (bots_globals.even_teams && network_game_server_team_game(&most) && (people + wanted) % 2 &&
			people + wanted < MIN(most, HALO_PORT_MAXIMUM_HOSTED_PLAYERS) && wanted < BOTS_MOST)
		{
			wanted++;
		}
	}
#endif
	return wanted;
}

/* the player at a slot of the host's list (its datum), or NULL */
static struct player_datum *bots_player_at(
	long absolute_player_index)
{
	struct player_datum *player;

	if (!player_data || !player_data->valid || absolute_player_index < 0 ||
		absolute_player_index >= player_data->maximum_count)
	{
		return NULL;
	}
	player = (struct player_datum *)((byte *)player_data->data + absolute_player_index * player_data->size);
	return ((struct datum_header *)player)->identifier ? player : NULL;
}

void damage_kill_object_for_player(long object_index, long player_index);

#if defined(OXBOX_TEST_BOT_KILLS)
/* test builds: every 20 seconds of a game the host's first player kills a
bot, round the bots in turn; the log says when each bot spawns */

static void bots_test_update(
	void)
{
	static long next_kill_time = 0;
	static long last_units[BOTS_PLAYERS];
	static long kill_turn = 0;
	long index;

	if (!game_in_progress() || !game_engine_running() || !player_data || !player_data->valid)
	{
		next_kill_time = 0;
		return;
	}
	for (index = 0; index < BOTS_PLAYERS; index++)
	{
		struct player_datum *player = bots_player_at(index);
		long unit_index = player && network_player_is_bot(&player->network_player_data) ?
			player->unit_index : NONE;

		if (unit_index != last_units[index] && unit_index != NONE)
			error(_error_silent, "bots test: bot at slot %ld spawned (unit %08lx)", index, unit_index);
		last_units[index] = unit_index;
	}
	if (!next_kill_time)
		next_kill_time = game_time_get() + 20 * 30;
	if (game_time_get() >= next_kill_time)
	{
		long killer_index = local_player_get_player_index(0);

		next_kill_time = game_time_get() + 20 * 30;
		for (index = 0; index < BOTS_PLAYERS; index++)
		{
			long slot = (kill_turn + index) % BOTS_PLAYERS;
			struct player_datum *player = bots_player_at(slot);

			if (player && network_player_is_bot(&player->network_player_data) &&
				player->unit_index != NONE)
			{
				error(_error_silent, "bots test: the host's player kills the bot at slot %ld", slot);
				damage_kill_object_for_player(player->unit_index, killer_index);
				kill_turn = slot + 1;
				break;
			}
		}
	}
}
#endif

/* ---------- movement (milestone 3)

The route layer: the map's own points (the multiplayer spawns, the netgame
equipment's spots, the netgame flags), each dropped onto the ground under it,
merged when closer than a world unit, and linked to its nearest neighbours. A
teleporter's way in also links to its way out: a bot whose route goes through
it walks onto it, and takes the next hop from where it comes out. A bot picks a destination (a waypoint nobody has been to
for a while), plans a route over the links (Dijkstra, from its 3 nearest
waypoints), and walks each hop between waypoints with Halo's AI path search
(path.c): a search gives the next few corners toward the hop's waypoint, or
toward the closest spot it found when the waypoint is past its 1,024 surfaces,
and the bot searches again when it has walked them.

Links start unknown. A hop walked marks its link good; a hop that fails (no
path, no progress, or a bot that gave up) counts against it, and twice makes it
unusable. What the layer learns lasts for the map (a next game on it keeps it).

Searches are the cost: one per tick at most, for all the bots, to the bot that
has waited longest. A bot keeps walking toward its last corner, or straight at
its waypoint, while it waits.

Getting unstuck: a bot that moves less than a world unit in 2 seconds jumps;
2 seconds later, sidesteps; then searches afresh; then gives up on its
destination and picks another; one that reaches no waypoint for 90 seconds is
trapped, and dies (to respawn). With bot_log = 1 in opence.ini, each give-up is
counted in opence_bot_log.txt beside oxbox_log.txt (map, spot, where the bot
was heading), and the host's log has a line every 10 seconds (searches,
arrivals, give-ups, waypoints visited, the bots' time). */

enum
{
	BOTS_WAYPOINT_MAXIMUM = 4096,    /* (192 up to release 2, 512 up to v1.84: static arrays on every Xbox. Now the network
	                                    and its searches' arrays are the host's alone, while it has bots, sized to the map:
	                                    bots_route_grow, bots_route_search_room) */
	BOTS_WAYPOINT_FIRST = 256,       /* the network's room at first, doubled as the map's waypoints need */
	BOTS_GRID_BUCKETS = 1024,        /* the build's spatial hash (2D cells of BOTS_GRID_CELL): finding a waypoint's
	                                    neighbours without looking at all the others (bots_route_build) */
	BOTS_LINK_MAXIMUM = 8,
	BOTS_LINK_MINIMUM = 2,           /* links a waypoint gets however far its neighbours are */
	BOTS_ROUTE_MAXIMUM = 40,
	BOTS_LINK_FAILURES_UNUSABLE = 2,
	BOTS_LINK_FAILURES_CERTAIN = 4,
	BOTS_EXPLORE_FAILURES_MAXIMUM = 2,      /* straight tries for a waypoint the links don't reach that failed:
	                                           no more tries for the fun of it */
	BOTS_TICKS_PER_SECOND = 30,
	BOTS_PROGRESS_TICKS = 2 * BOTS_TICKS_PER_SECOND,
	BOTS_SIDESTEP_TICKS = 20,
	BOTS_PLAN_RETRY_TICKS = BOTS_TICKS_PER_SECOND,
	BOTS_AVOID_TICKS = 10 * BOTS_TICKS_PER_SECOND,
	BOTS_AVOID_MAXIMUM = 4,
	BOTS_HOP_FAILED_RETRY_TICKS = BOTS_TICKS_PER_SECOND / 3,
	BOTS_TRAPPED_TICKS = 90 * BOTS_TICKS_PER_SECOND,     /* no waypoint reached in this long: trapped */
	BOTS_STUCK_SPOT_MAXIMUM = 48,
	BOTS_REPORT_MILLISECONDS = 10000,
	BOTS_FORGIVE_TICKS = 90 * BOTS_TICKS_PER_SECOND,   /* a link's failures count one fewer this often */
	BOTS_STUCK_LOG_MILLISECONDS = 10000,
};

#define BOTS_LINK_RANGE 40.f
#define BOTS_GRID_CELL 8.f
/* (the free memory a bigger network may never take: what's left for the game, on the Xbox) */
#define BOTS_MEMORY_RESERVE (256UL * 1024UL)
#define BOTS_MERGE_DISTANCE 1.f
#define BOTS_PATHFINDING_RADIUS 0.25f
#define BOTS_ARRIVAL_DISTANCE 0.9f
/* ladders (a bot file's ladder lines): the most a map has, and how far above the top end a climbing bot's feet go
before it steps off to it */
#define BOTS_LADDER_MAXIMUM 16
#define BOTS_LADDER_TOP_MARGIN 0.15f
/* ... and how far up a climbing bot looks (radians): a biped on a climbable surface goes the way it looks, projected
onto the surface, so looking level into a ladder goes nowhere */
#define BOTS_LADDER_PITCH 1.1f
#define BOTS_STEP_DISTANCE 0.45f
#define BOTS_TURN_PER_TICK 0.35f           /* radians (10 a second) */
#define BOTS_DESTINATION_MINIMUM 6.f        /* a destination's distance at least */
#define BOTS_PROGRESS_DISTANCE 1.f
#define BOTS_TELEPORT_DISTANCE 3.f          /* moved further in a tick: teleported (or respawned) */
#define BOTS_PI 3.14159265f
#define BOTS_HOP_SECONDS_BASE 5.f           /* a hop longer than this plus a second a world unit: given up */
#define BOTS_EXPLORE_RANGE 40.f             /* no route anywhere: straight for a waypoint this close */
/* (v1.278) Slayer's hot spots, each held a while once reached: the map's middle, the enemy team's spawns, and fights
remembered (where bots fired lately; on a server also where players died). A Slayer bot with nothing else to do went
to the waypoint nobody had visited longest, or (team games, 4 in 10) to a teammate, who early on is at its base: they
roamed their own end, and Blood Gulch's middle stayed empty (Llama, 32-player test). Lab (bots-only server, Blood
Gulch Team Slayer, 16 bots): deaths in the middle 4 tenths between the bases 14% -> 25% */
#define BOTS_FIGHT_MAXIMUM 12
#define BOTS_FIGHT_TICKS (30 * BOTS_TICKS_PER_SECOND)        /* a fight remembered this long */
#define BOTS_FIGHT_NOTE_TICKS (2 * BOTS_TICKS_PER_SECOND)    /* a bot's firing noted at most this often */
#define BOTS_FIGHT_MERGE 6.f                /* a fight this close to one remembered: that one again */
#define BOTS_HOT_RADIUS 8.f                 /* a hot spot held: about this far round it */
#define BOTS_HOT_TICKS (20 * BOTS_TICKS_PER_SECOND)     /* ... for this long, and up to as long again */
#define BOTS_PLACE_MAXIMUM 12               /* (v1.325) Slayer's places worth going to */
#define BOTS_PATROL_POSTS 6                 /* (v1.325) the waypoints walked round holding a place */
enum
{
	_bots_place_spread,                     /* a waypoint far from the others (few places) */
	_bots_place_power,                      /* a power item's spot */
	_bots_place_base,                       /* flag base 0, and 1 after it */
	_bots_place_base_last = _bots_place_base + 1,
	_bots_place_middle
};

struct bots_waypoint
{
	real_point3d point;
	long surface_index;
	long last_visit_time;                   /* game time, any bot's (or a bot heading there) */
	short link_count;
	short links[BOTS_LINK_MAXIMUM];
	byte link_good[BOTS_LINK_MAXIMUM];
	byte link_failures[BOTS_LINK_MAXIMUM];
	boolean visited;                        /* this game */
	byte explore_failures;                  /* straight tries for it that failed, this game */
	boolean teleport_source;                /* a teleporter's way in (walking onto it sends a player away) */
	boolean teleport_target;                /* a teleporter's way out (a pad both ways is both: a player who came
	                                           out on it walks off before it sends anyone back) */
	byte teleport_links;                    /* the links that are a teleporter's (a bit each): walk onto this
	                                           waypoint, come out at the link's */
	byte jump_links;                        /* links over a gap: walked straight, jumping at the edge (a bit each) */
	byte jump_failed;                       /* links whose jump didn't make it: never tried as a jump again */
	byte climb_links;                       /* links walked straight, without a search (a ladder: c in a bot file) */
	byte vehicle_once[BOTS_LINK_MAXIMUM];   /* per link: the vehicle types (vehicle_bot_type, a bit each) a driver got
	                                           stuck on it once */
	byte vehicle_bad[BOTS_LINK_MAXIMUM];    /* ... twice: those vehicles' drivers route around it (walkers don't
	                                           mind: a tank that doesn't fit a door says nothing about a biped) */
};

struct bots_stuck_spot
{
	char map[32];
	real_point3d spot;
	real_point3d heading;
	long count;
};

static struct
{
	char map[64];
	long game_time;                         /* the last tick seen: going back is a new game */
	short waypoint_count;
	unsigned long random;
	long search_round;                      /* the round the last search ran in (one a tick, however many ticks a
	                                           frame takes) */
	long rounds;
	long forgive_time;
	long forgive_count;
	struct bots_waypoint *waypoints;        /* (room for waypoint_capacity: the host's, while it has bots) */
	short waypoint_capacity;
	boolean waypoints_capped;               /* a waypoint left out: the room couldn't grow (memory, or the maximum) */
	/* the build's spatial hash: each bucket's first waypoint, each waypoint's next (NULL outside the build) */
	short *grid_head, *grid_next;

	/* the 10-second report (bot_log) */
	unsigned long report_time;
	long searches, searches_failed, arrivals, give_ups, teleports, ticks;
	long obstacle_searches;                 /* (v1.265: searches asked for a prop ahead: bots_obstacle_ahead) */
	long failed_no_path, failed_ledge, failed_stall, teleport_hops;
#if defined(BOTS_LAB_SEARCH)
	long lab_goal_crowded, lab_start_crowded, lab_other, lab_retries, lab_retries_found;
#endif
	long teleport_waits, teleport_wait_give_ups, teleport_rearms, teleport_step_offs;   /* (v1.291) */
	long edge_stops;                        /* steps kept off a death cliff (bots_act) */
	long passed_through;                    /* (v1.325) waypoints passed by for the next in sight (bots_pass_through) */
	long near_enough;                       /* (v1.325) waypoints counted reached from close by (bots_walk) */
	long hops_kept;                         /* (v1.325) new routes on through the hop's waypoint (bots_route_to) */
	long gap_hops, gap_jumps, gap_links_found, vehicle_links_learned;
	boolean learned_dirty;                  /* what the bots learned changed since it was last saved */
	/* (v1.227: how much the bots have trained on this map, kept in the file's trained line: ticks with a bot acting,
	games, things learned (links found good, unusable, jumps, vehicles that don't fit); the ticks at the last save) */
	long trained_ticks, trained_games, learned_facts, trained_saved;
	boolean learning_off;                   /* (v1.263: the map's bots.txt was trained enough: nothing learned here) */
	/* the ladders (bot files' ladder lines): a link climbed by walking along the ladder's facing, into it, until the
	feet are above the top end, then on to the top end */
	short ladder_count;
	struct { short from, to; real i, j; real_point3d foot; } ladders[BOTS_LADDER_MAXIMUM];
	/* ... and the map's own ladders, found in its collision (climbable surfaces: bots_route_find_ladders), taken as
	ladder lines once the waypoints are linked */
	short found_ladder_count;
	struct { real_point3d foot, top; real i, j; } found_ladders[BOTS_LADDER_MAXIMUM];
	long learned_save_time;                 /* game time of the last save (or the game's start) */
	long sightings, firing_ticks, grenades, melees, pickups;
	long carrier_drops;                     /* (v1.267) a flag or a ball let go by a living bot (on the ground beside it) */
	long jumps, crouch_jumps, jumps_landed, crouches, straight_up, straight_down, straight_done, overhangs;
	unsigned long long probe_cycles;
	boolean body_logged;                    /* the bots' reach said in the log, for this map */

	/* the game types' spots of this map: the flags' bases, the race's flags (bots_route_build) */
	boolean ctf_base_valid[2];
	real_point3d ctf_base[2];
	short race_flag_count;
	short race_flag_numbers[32];
	real_point3d race_flags[32];
	long goal_counts[11];                   /* bots after each kind of goal (the 10-second report; a reason each) */
	long vehicle_entries, vehicle_exits, driving_ticks, gunning_ticks, vehicle_reverses;
	long vehicle_firing_ticks, crew_waits, scouts, evades, weapon_switches, weapon_switches_done, reloads;
	long crew_gave_up, seat_misses, went_around, slow_exits;
	long objective_dismounts, turn_reverses;    /* (v1.230) out of a vehicle for an objective; reversed round onto a point */
	long stuck_reroutes;                    /* (v1.332) a driver stuck: a new route round it */
	long fight_drives;                          /* (v1.230) drives toward the nearest enemy */
	struct { long vehicle, until; } crewless[8];  /* vehicles whose driver waited for a gunner in vain */
	long items_taken, retreats, regroups;
	struct { real_point3d point; long time; } fights[BOTS_FIGHT_MAXIMUM];   /* (v1.278) hot spots: recent fights */
	short fight_next;
	real_point3d team_spawn[2];             /* (v1.278) where each team's bots come back to life (an average): Slayer's */
	/* (v1.325) Slayer's places worth going to (bots_places_update): power items' spots (seen lying there), the flag
	bases, the middle; a team's area to hold (bots_team_area) */
	short place_count;
	short places[BOTS_PLACE_MAXIMUM];       /* their waypoints */
	byte place_kind[BOTS_PLACE_MAXIMUM];    /* _bots_place_* */
	long places_time;
	short team_area[2];                     /* the place each team holds, NONE */
	long team_area_until[2];
	short team_spawn_count[2];              /* bases (Blood Gulch's Slayer spawns are at the other team's flag) */
#if !defined(HALO_XBOX_TARGET)
	/* (a server's: players' deaths are fights too (an Xbox host's bots go by their own firing alone: its memory), and
	the report's spread: bot-ticks and deaths by tenths of the way from flag base 0 to flag base 1, Slayer bots holding
	a hot spot (and those not there yet), hot spots chosen by kind) */
	struct { real_point3d point; boolean alive; } lives[BOTS_PLAYERS];
	long spread_bots[10], spread_deaths[10], hold_ticks, hold_outside, hot_trips[3];
#endif
	unsigned long long search_cycles_maximum, fight_cycles_maximum, walk_cycles_maximum;
	unsigned long long cycles, search_cycles, cycles_tick_maximum, cycles_tick;
	long round_last_index;                  /* a round of bots' actions: one tick's (several are built in a row
	                                           when a frame took several ticks: network_game_server_update_ticks) */
	short walking, walking_this_tick;

	/* where bots gave up (bot_log) */
	short stuck_spot_count;
	boolean stuck_log_dirty;
	unsigned long stuck_log_time;
	struct bots_stuck_spot stuck_spots[BOTS_STUCK_SPOT_MAXIMUM];
} bots_route;

static void bots_learned_fact(void);   /* (something learned: below) */
#if defined(HALO_XBOX_TARGET) && defined(OXBOX_SHOWCASE)
extern int oxbox_setting_showcase_train;   /* (showcase.c: the bot trainer, whose learning is saved every minute) */
#define BOTS_LEARNED_SAVE_SECONDS (oxbox_setting_showcase_train ? 60 : 180)
/* (v1.271: an Xbox doesn't write it during play: the write held the game up about a second every 3 minutes (console,
Send logs JXA2WMRE). It's written on the match's scores (bots_update), as the map changes or hosting stops) */
#define BOTS_LEARNED_SAVE_IN_PLAY oxbox_setting_showcase_train
#elif defined(HALO_XBOX_TARGET)
#define BOTS_LEARNED_SAVE_SECONDS 180
#define BOTS_LEARNED_SAVE_IN_PLAY FALSE
#else
#define BOTS_LEARNED_SAVE_SECONDS 180
#define BOTS_LEARNED_SAVE_IN_PLAY TRUE
#endif

struct bots_brain
{
	long unit_index;                        /* the unit this brain drives (another: a fresh brain) */
	long active_time;
	short destination;
	short from_waypoint;                    /* the hop's start (NONE: wherever the bot was) */
	short route[BOTS_ROUTE_MAXIMUM];
	short route_count;
	short route_position;
	long plan_retry_time;
	short avoid[BOTS_AVOID_MAXIMUM];        /* waypoints the bot keeps away from for a while (a hop that failed) */
	long avoid_until[BOTS_AVOID_MAXIMUM];
	short avoid_next;

	/* the hop: corners from the last search */
	boolean path_valid;
	boolean path_finishes;
	short step_count;
	short step_index;
	real_point3d steps[4];
	real hop_closest;                       /* the last search's closest approach to the waypoint */
	long hop_deadline;                      /* the hop's given up after this tick */
	short hop_stalls;
	boolean wants_search;
	long wants_search_since;
	real_point3d obstacle_look_from;        /* (v1.265: where the way ahead was last looked over for obstacles) */
	long obstacle_search_at;                /* (v1.265: when a search was last asked for one) */
	long wants_search_asked;               /* (v1.229) the last tick it asked for one (bots_walk): a bot that
	                                           stopped asking (walking straight for a goal) doesn't hold the queue */

	/* progress and getting unstuck */
	real_point3d progress_point;
	real_point3d progress_target;           /* the corner or waypoint the bot was heading for, and how far */
	real progress_target_distance;
	long progress_time;
	short stuck_level;
	long sidestep_until;
	real sidestep_sign;
	boolean jump;
	real_point3d last_position;

	/* moving like a player (milestone 5, bots_move_skills): crouching under what's too low to stand under,
	jumping (and crouch-jumping) onto what's too high to step onto, and hops finished straight up a ledge or off it */
	boolean jump_crouch;                    /* this jump crouches in the air (the feet come up by the crouch) */
	long jump_time;                         /* when the bot left the ground (0: not a jump of its own) */
	real jump_start_z;
	real jump_start_x, jump_start_y;
	real jump_goal;                         /* how high the top of what it jumps onto (or over) is */
	long jump_wait_until;                   /* no new jump before this tick */
	short crouch_ticks;                     /* crouching for this many more ticks */
	short push_ticks;                       /* trying to move, and not getting anywhere, for this many ticks */
	long probe_time;                        /* the next look ahead */
	boolean straight_after;                 /* the hop's corners end below (or above) its waypoint: then straight for
	                                           it, up the ledge or off it */
	boolean straight;                       /* finishing the hop straight */
	boolean gap_hop;                        /* ... over a gap: jumping at its edge (a jump link) */
	short ladder_plus_one;                  /* ... up a ladder (bots_route.ladders' index + 1; 0: none) */
	boolean ladder_topped;                  /* ... its feet above the top end now: stepping off to it */
	short ladder_last_plus_one;             /* the ladder climbed last, when it started up it (the climb's time limit,
	                                           whatever new routes onto the same ladder came meanwhile), and when it
	                                           was last on it */
	long ladder_start;
	long ladder_seen;
	short vehicle_type;                     /* the vehicle it drives (vehicle_bot_type), while driving */
	real yaw;                               /* where the bot faces (what its actions say) */
	real pitch;
	long arrival_time;                      /* the last arrival at a waypoint (or the brain's start) */

	/* this tick's walk (bots_walk): a direction in the world (length 1 at most), and the way it faces */
	real move_i, move_j;
	real walk_yaw;
	boolean walk_has_yaw;

	/* fighting (bots_fight) */
	short target;                           /* the enemy's slot (absolute player index), NONE for none */
	long target_unit;
	boolean target_visible;
	long target_seen_time;                  /* the last tick it was seen */
	long fight_noted_time;                  /* (v1.278) its firing last noted as a fight */
	long target_sighted_time;               /* when this sighting began: the reaction time counts from it */
	real_point3d target_position;           /* where it was last seen (its body's center) */
	long next_look_time;
	real aim_error_yaw, aim_error_pitch;    /* an aim that settles while the bot keeps aiming */
	boolean aimed;                          /* close enough to fire */
	short burst_ticks;                      /* the trigger held for this many more ticks */
	short pause_ticks;                      /* then released for this many */
	short trigger_ticks;                    /* how long it has been held */
	short fire_trigger;                     /* the burst's trigger: 0 the weapon's first (primary), 1 its second (a
	                                           Banshee's fuel rod, a Scorpion's other gun: the secondary trigger) */
	boolean aimed_loosely;                  /* within a few times the aim it fires at: a vehicle's gun opens up */
	long charge_next;                       /* the next charged shot (a plasma pistol's), not before */
	boolean sprayer;                        /* this life: the weapon it likes, whatever the target (a third of lives:
	                                           an assault rifle sprayed across the map is part of the fun) */
	long grenade_time;                      /* none before this tick */
	long melee_time;
	long attack_time;                       /* (v1.291) no shot, grenade or melee before this game time (3 to 5 s
	                                           into the match: bots_brain_reset) */
#if defined(BOTS_LAB_FIRST_ATTACK)
	boolean lab_attacked;
#endif
	long teleport_wait_since;               /* (v1.291) waiting for a teleporter's way out to clear, since then */
	boolean teleport_rearming;              /* (v1.291) stepping off a pad the game won't send it from yet */
	boolean teleport_clearing;              /* (v1.291) stepping off a way out someone is coming through */
#if defined(BOTS_LAB_TELEPORT)
	long lab_tele_since;
#endif
	long weapon_time;                       /* the next weapon choice */
	short wanted_weapon;                    /* the slot to switch to, NONE */
	real strafe_sign;
	long strafe_until;
	boolean chasing;                        /* heading where the target was last seen */

	/* a weapon on the ground worth picking up */
	long pickup_object;
	long pickup_until;
	long pickup_time;                       /* the next look for one */
	short action_ticks;
	long pickup_failed_object;              /* the last one it couldn't get, left alone for a while */
	long pickup_failed_until;

	/* the game type's objective (milestone 6, bots_objective) */
	short goal_kind;                        /* none, touch the point, or hold around it */
	short goal_reason;                      /* what for (the log's counts) */
	real_point3d goal_point;
	real goal_radius;                       /* holding: this close to the point */
	long goal_object;                       /* what the point follows (a flag, a ball, a carrier's unit), NONE */
	long goal_hunt_unit;                    /* an enemy carrying an objective: seen first */
	boolean goal_urgent;                    /* carrying the objective: on while fighting, no weapon pickups */
	boolean goal_visible;                   /* in a straight line, near */
	boolean goal_no_route;                 /* (v1.229) out of sight, but no waypoint nearer it than where the bot is:
	                                           straight for it (it's near), as when in sight */
	short goal_waypoint;                    /* the route's waypoint nearest the point */
	long goal_update_time;
	long goal_look_time;
	long goal_plan_time;
	long goal_direct_since;                 /* walking straight for the point since this tick (0: not) */
	long goal_blocked_until;                /* no straight walk for it before this tick */
	real_point3d hold_point;                /* where the bot holding a spot walks to next */
	boolean holding_here;                   /* (v1.325) this tick: at the spot it holds (bots_goal_walk), not on its way */
	long pass_look_time;                    /* (v1.325) the next look past the hop's waypoint (bots_pass_through) */
	short passed_to;                        /* (v1.325) the waypoint it went on to, passing one by (NONE: none) */
	short near_hop;                         /* (v1.325) the hop's waypoint it's been near since near_since (bots_walk) */
	long near_since;
	real near_best;
	long hold_until;
	real_point3d hot_point;                 /* (v1.278) Slayer: the hot spot it heads for, then holds till hot_until */
	short hot_waypoint;                     /* (v1.325) the waypoint it is (the hot spot made one the bot can reach) */
	short patrol_posts[BOTS_PATROL_POSTS];  /* (v1.325) holding it: the waypoints walked round, their ways in first */
	short patrol_count, patrol_next;
	short patrol_center;                    /* the waypoint they're round */
	long patrol_until;                      /* at a post: there till this tick (0: on the way) */
	boolean patrol_on;                      /* within the place (left only further out: no back and forth at its edge) */
	signed char patrol_step;                /* round them this way, +1 or -1 */
	short hunt_place;                       /* (v1.325) hunting (free for all, a team's hunters): the place it's going to */
	unsigned short hunt_been;               /* the places it's been lately, a bit each (BOTS_PLACE_MAXIMUM) */
	long hot_until;
	boolean hot_arrived;
	short touch_ticks;                      /* standing on a ball that wasn't picked up: the action button */
	real_point3d flee_point;                /* (v1.267) carrying a ball: the spot it runs to (its teammate's, or away) */
	long flee_until;                        /* ... looked at again then */
	boolean flee_valid;
	boolean carrier_running;                /* (v1.267) carrying an objective, no enemy within reach: it looks where it
	                                           runs, and neither aims nor fires */
	boolean was_carrying;                   /* (v1.267, the log's drops) carrying last tick: carried_object */
	long carried_object;

	/* fighting smarter (milestone 7) */
	long item_time;                         /* the next look for a power item */
	long item_object;                       /* the one it's going for, NONE */
	long item_until;
	long retreat_until;                     /* backing off (hurt) until this tick */

	/* vehicles (milestone 8) */
	long vehicle_object;                    /* the vehicle it's going to get into, NONE */
	short vehicle_seat;                     /* the seat it wants: driver, gunner */
	long vehicle_until;
	long vehicle_time;                      /* the next look for one */
	long vehicle_left_time;                 /* when it last got out (no new one for a while) */
	short seat_kind;                        /* the seat it's in now: none, driver, gunner, other */
	boolean driving;                        /* this tick: it steers a vehicle */
	boolean driver_aims;                    /* ... whose guns are the driver's (a Ghost, a Banshee, a Scorpion) */
	boolean flying;                         /* ... that flies */
	boolean press_action;                   /* the action button this tick (in, or out) */
	boolean exiting;                        /* getting out (counted once) */
	boolean drive_hold;                     /* this tick: the driver waits for its crew */
	long crew_wait_since;                   /* the driver's been waiting for its crew since (0: not) */
	boolean crew_alone;                     /* (v1.332) no gunner came in time: drives without one (till out) */
#if defined(BOTS_LAB_DRIVE)
	boolean lab_had_gunner, lab_wait_lost;
	short lab_prev_why, lab_slow_before;
	long lab_slow_since;
#endif
	long crew_unit;                         /* a Warthog driver's crew (its gunner, else a passenger) last tick, and */
	long crew_left_unit;                    /* the one who got out last (to go for the flag), and when: the driver */
	long crew_left_time;                    /* stays with them (bots_goal_driver) */

	/* build 40 */
	long scout_until;                       /* a sniper looking out over the map until this tick */
	long scout_next;                        /* no new look before this tick */
	real scout_center;                      /* the way it looks (a yaw), sweeping either side */
	short zoom;                             /* the zoom level it wants (NONE: none) */
	long evade_until;                       /* getting out of a vehicle's way until this tick */
	real evade_i, evade_j;
	long evade_time;                        /* the next look for vehicles coming at it */
	long around_until;                      /* going round a parked vehicle until this tick */
	real around_i, around_j;
	long reload_next;                       /* no reload press out of a fight before this tick */
	short last_weapon_slot;                 /* the weapon in hand last tick (the log's switches) */
	short last_wanted_weapon;
	long drive_progress_time;
	real_point3d drive_progress_point;
	short drive_stuck;
	long reverse_until;
	long idle_since;                        /* in a seat with nothing to do since */
	/* (v1.229) steering off walls: added to the way it walks for nudge_ticks more ticks (bots_move_skills) */
	real nudge_i, nudge_j;
	short nudge_ticks;
	/* (v1.229) the end of its vehicle it goes round to a seat on the far side (1 the front, -1 the back; 0: not chosen
	yet), and whether going over it (a parked Warthog or Ghost, jumped onto as a player does) failed: round it then */
	real vehicle_side;
	boolean vehicle_over_failed;
	boolean vehicle_at_entrance;            /* (v1.229) its goal is the seat's entrance itself, not a way round the vehicle:
	                                           stands still there, for the game to offer the seat */
	long spawn_time;                        /* (v1.230) when its unit came (bots_brain_reset): a wider look for a vehicle
	                                           a while after (bots_find_vehicle) */
	boolean drive_park;                     /* (v1.230) this tick: the driver stops, its goal as near as a vehicle gets */
	long drive_turn_until;                  /* (v1.230) reversing round onto a point too near, and too far to the side, to
	                                           drive at (bots_act) */
	real walk_distance;                     /* (v1.230) this tick: how far the point it walks or drives at is */
	short drive_parked_ticks;               /* (v1.230) parked for this many ticks in a row (to the last tick) */
	long drive_look_time;                   /* (v1.230) a driver's next look along its route (bots_walk) */
	boolean drive_pushing;                  /* (v1.230) this tick: a driver for an objective with its target off its way:
	                                           steering on (bots_fight, bots_act) */
	long fetch_skip_unit;                   /* (v1.230) a teammate who didn't get in when picked up: not again until */
	long fetch_skip_until;
	long headway_time;                      /* (v1.230) a driver's headway window: when it began, the goal's distance
	                                           then, windows in a row without headway (bots_vehicle_update) */
	real headway_distance;
	short headway_misses;
	long vehicle_skip_object;               /* (v1.230) a vehicle it got out of for no headway: not again until */
	long vehicle_skip_until;
#if defined(BOTS_LAB_DITHER)
	/* (lab: reversals and goals not getting nearer, bots_lab_dither) */
	short lab_mode;                         /* this tick's walk: 1 holding, 2 straight for the goal, 3 route, 4 fighting */
	real_point3d lab_points[8];             /* where it was, every 5 ticks */
	long lab_point_time;
	long lab_point_next;
	long lab_reversal_until;
	real lab_goal_best;
	long lab_goal_best_time;
	real_point3d lab_goal_point;
	long lab_stall_said;
	short lab_last_destination, lab_last_route_position, lab_last_reason, lab_last_mode;
	boolean lab_last_path_valid;
	unsigned short lab_events[3];           /* what happened in this half second and the two before */
	long lab_reversal_said;
	long lab_trace_until;
	short lab_cause;                        /* the last hop change: 1 arrived, 2 passed by, 3 new route, 4 kept, 5 failed, 6 near enough, 8 goal's nearest */
	long lab_near_tick;
	struct { real x, y, mi, mj, ti, tj; short hop, step, steps, events, flags, cause, position, count; } lab_ring[12];
#endif
#if defined(OXBOX_BOT_MOVE_COUNT)
	/* (lab: the movement counts, bots_move_count) */
	boolean lab_blind;                      /* this tick: straight at the hop's waypoint, with no corners */
	real lab_move_i, lab_move_j;            /* the way it walked at the last sample */
	long lab_sample_time;
	/* (lab: a driver's turning in 5 seconds, and from where: orbits, bots_move_count) */
	long lab_orbit_time;
	real lab_orbit_turned, lab_orbit_heading;
	real_point3d lab_orbit_point;
	boolean lab_carrying;
#endif
};

static struct bots_brain bots_brains[BOTS_PLAYERS];

/* the objectives section's (milestone 6), and the vehicles' (milestone 8) */
enum
{
	_bots_seat_none,
	_bots_seat_driver,
	_bots_seat_gunner,
	_bots_seat_other,
};

#define BOTS_DRIVE_ARRIVAL 3.f                  /* a driving bot's at a waypoint this close */
#define BOTS_DRIVE_TURN_REACH 7.f               /* (v1.230) a point this near, well to the side: reversed round onto */
#define BOTS_DRIVE_LOOK 60.f                    /* (v1.230) a driver heads straight for a waypoint it sees this near, */
#define BOTS_DRIVE_LOOK_HOPS 6                  /* ... of the next this many on its route */
#define BOTS_DRIVE_PARK_FAR 40.f                /* (v1.230) an objective this near, where its vehicle's route ends: parked,
                                                   the crew walk (bots_dismount_wanted) */

enum
{
	_bots_goal_none,
	_bots_goal_touch,
	_bots_goal_hold,
};

enum
{
	_bots_reason_none,
	_bots_reason_carry,                     /* carrying an objective (home with the flag, round the map with the ball) */
	_bots_reason_take,                      /* going for an objective on the ground */
	_bots_reason_return,                    /* its team's flag, to send home */
	_bots_reason_hunt,                      /* an enemy carrying an objective */
	_bots_reason_escort,                    /* a teammate carrying one */
	_bots_reason_defend,                    /* its team's flag base */
	_bots_reason_hill,                      /* king of the hill, or a race's flag */
	_bots_reason_item,                      /* a power weapon or a powerup (milestone 7) */
	_bots_reason_vehicle,                   /* a vehicle to get into (milestone 8) */
	_bots_reason_roam,                      /* (v1.278) Slayer: a hot spot, held a while (goal_counts' 11th) */
	NUMBER_OF_BOTS_REASONS
};

static boolean bots_carries_objective(struct unit_datum const *unit);
static long bots_carried_objective(struct unit_datum const *unit);

/* (v1.331) Infection: a zombie's unit. Its skull is the ball (weapon_is_flag), so the carrier rules took every zombie
for a ball carrier: no turning to a human until within 4, a walk to safety, no chase */
static boolean bots_zombie(
	long unit_index)
{
	return infection_enabled() && infection_unit_is_zombie(unit_index);
}
static long bots_teammate_near(long absolute_player_index, struct player_datum const *player, real_point3d const *position,
	real range, long skip_unit);
/* a vehicle's seats: the driver's, a gunner's apart from it, the others (passengers), and who's in them */
struct bots_seats
{
	short driver, gunner;                   /* seat indices, NONE for none */
	long driver_unit, gunner_unit;          /* who's in them, NONE */
	long passenger_unit;                    /* the first passenger, NONE */
	short passengers, passengers_free;
	unsigned short occupied;                /* (v1.229) the seats someone's in, a bit each (the first 16) */
};
static void bots_vehicle_seats(long vehicle_index, struct bots_seats *seats);
static boolean bots_vehicle_jumpable(long vehicle_index);
static real bots_angle_difference(real to, real from);
static struct object_datum *bots_vehicle_of(long unit_index);
static long bots_unit_team(long unit_index);
short vehicle_bot_type(long vehicle_index);  /* vehicles.c's (port: the bots') */
static boolean bots_goal_walk(struct bots_brain *brain, real_point3d const *position, long now);
static real bots_ease_turn(real left, real most);
static real bots_ease_aim(real error, real most);
static void bots_learned_save(void);
static void bots_stuck_log_write(void);
static boolean bots_route_to(struct bots_brain *brain, real_point3d const *position, short waypoint, long now);
static real bots_weapon_score(long weapon_index, real distance);
static void bots_places_update(long now);
static boolean bots_level_blocked(real_point3d const *position, real_point3d const *point);
#if defined(OXBOX_BOT_TUNING)
static void bots_brain_stagger(struct bots_brain *brain, long now);
#endif

#if defined(HALO_XBOX_TARGET)
extern int oxbox_setting_bot_log;
int oxbox_write_log_file(char const *name, void const *data, unsigned long size);
void platform_log(char const *format, ...);
#endif

#if defined(HALO_XBOX_TARGET)
#define bots_log platform_log
#else
#define bots_log(...) error(_error_silent, __VA_ARGS__)

#if defined(BOTS_LAB_DRIVE)
/* lab: what drivers do with the throttle, a driver-tick at a time, by vehicle kind (0 Warthog, 1 Scorpion, 2 Ghost,
3 other) */
enum { _drive_lab_free, _drive_lab_turn, _drive_lab_none, _drive_lab_turn_back, _drive_lab_back_start, _drive_lab_park,
	_drive_lab_hold, _drive_lab_stuck, _drive_lab_aims, _drive_lab_reasons };
static struct
{
	long ticks[4], slow[4], fast[4];
	double speed[4], top[4], turn[4], walk[4];
	long reasons[4][_drive_lab_reasons];
	double reason_speed[4][_drive_lab_reasons];
	long hold_gunner[4], waits[4], wait_ticks[4];
	long kind_waits[2], kind_ticks[2], kind_gave_up[2], kind_open[2];
	long slow_eps[2][_drive_lab_reasons + 1], slow_ticks[2][_drive_lab_reasons + 1];
} bots_drive_lab;
static boolean bots_drive_lab_gunner;
#endif
#endif

static boolean bots_log_enabled(
	void)
{
#if defined(OXBOX_TEST_BOTS)
	return TRUE;
#elif defined(HALO_XBOX_TARGET)
	return oxbox_setting_bot_log != 0;
#else
	/* (a server: HALO_BOT_LOG=1 in the environment, for lab runs) */
	static int enabled = -1;

	if (enabled < 0)
	{
		char const *value = getenv("HALO_BOT_LOG");

		enabled = value && value[0] == '1';
	}
	return enabled;
#endif
}

static unsigned long long bots_cycles(
	void)
{
#if defined(HALO_XBOX_TARGET)
	unsigned long lo, hi;

	__asm__ __volatile__("rdtsc" : "=a"(lo), "=d"(hi));
	return ((unsigned long long)hi << 32) | lo;
#else
	return 0;
#endif
}

/* the bots' own random numbers (the game's would change the host's sequence) */
static unsigned long bots_random(
	void)
{
	bots_route.random = bots_route.random * 1664525UL + 1013904223UL;
	return bots_route.random >> 8;
}

static real bots_distance2d(
	real_point3d const *a,
	real_point3d const *b)
{
	real dx = b->x - a->x, dy = b->y - a->y;

	return (real)sqrt(dx * dx + dy * dy);
}

static real bots_distance3d(
	real_point3d const *a,
	real_point3d const *b)
{
	real dx = b->x - a->x, dy = b->y - a->y, dz = b->z - a->z;

	return (real)sqrt(dx * dx + dy * dy + dz * dz);
}

/* how far for choosing nearby waypoints: a floor up or down counts extra */
static real bots_weighted_distance(
	real_point3d const *a,
	real_point3d const *b)
{
	return bots_distance2d(a, b) + 2.f * (real)fabs(b->z - a->z);
}

/* the ground under a point (within 3 world units), and its collision surface;
NONE when there is none */
static long bots_ground(
	real_point3d const *point,
	real_point3d *ground)
{
	struct collision_bsp *bsp = global_collision_bsp_get();
	struct collision_bsp_test_vector_result result;
	real_point3d origin;
	real_vector3d vector;
	long surface_index = NONE;

	if (!bsp || global_current_collision_user_depth >= MAXIMUM_COLLISION_USER_STACK_DEPTH)
		return NONE;
	global_current_collision_users[global_current_collision_user_depth++] = _collision_user_bipeds;
	origin = *point;
	origin.z += 0.5f;
	vector.i = 0.f;
	vector.j = 0.f;
	vector.k = -3.5f;
	if (collision_bsp_test_vector(FLAG(_collision_test_front_facing_surfaces_bit), bsp, 0, NULL, &origin, &vector,
		REAL_MAX, &result))
	{
		surface_index = result.surface_index;
		ground->x = origin.x;
		ground->y = origin.y;
		ground->z = origin.z + vector.k * result.t;
	}
	--global_current_collision_user_depth;
	return surface_index;
}

/* (v1.291) whether there's floor a little out from a teleporter's flag, at the flag's height (a ray down from 1.2
above it: a counter or a step there is no floor) */
static boolean bots_teleport_floor_at(
	real_point3d const *ground,
	real di,
	real dj,
	real out)
{
	struct collision_bsp *bsp = global_collision_bsp_get();
	struct collision_bsp_test_vector_result result;
	real_point3d origin;
	real_vector3d vector;
	boolean floor = FALSE;

	if (!bsp || global_current_collision_user_depth >= MAXIMUM_COLLISION_USER_STACK_DEPTH)
		return FALSE;
	global_current_collision_users[global_current_collision_user_depth++] = _collision_user_bipeds;
	origin.x = ground->x + di * out;
	origin.y = ground->y + dj * out;
	origin.z = ground->z + 1.2f;
	vector.i = 0.f;
	vector.j = 0.f;
	vector.k = -1.6f;
	if (collision_bsp_test_vector(FLAG(_collision_test_front_facing_surfaces_bit), bsp, 0, NULL, &origin, &vector,
		REAL_MAX, &result))
	{
		floor = (real)fabs(origin.z + vector.k * result.t - ground->z) < 0.25f;
	}
	--global_current_collision_user_depth;
	return floor;
}

#define BOTS_TELEPORT_DIRECTIONS 16
#define BOTS_TELEPORT_OPEN_SIDE 0.3f        /* (v1.291) a tucked teleporter's way in: this far out on its open side */

/* (v1.291, Freshy's Pizzeria) a teleporter's flag tucked against the level (at the foot of a counter 0.65 high,
reached from one side only): its way in moved out to its open side (the middle of the widest arc with floor at the
flag's height 0.3 and 0.7 out), BOTS_TELEPORT_OPEN_SIDE from the flag (the game sends feet within 0.5 of it), so a
route and Halo's path search lead round to it. Bots had aimed at the flag itself, stopped at the counter's far side
(the search's nearest reach), and jumped up on the counter, out of the game's reach. A flag with floor all round (or
none) keeps its way in */
static void bots_teleport_open_side(
	real_point3d *way_in)
{
	boolean open[BOTS_TELEPORT_DIRECTIONS];
	short k, open_count = 0, best_run = 0;
	real best_angle = 0.f;

	for (k = 0; k < BOTS_TELEPORT_DIRECTIONS; k++)
	{
		real angle = (real)k * (2.f * (real)3.14159265358979) / BOTS_TELEPORT_DIRECTIONS;
		real di = (real)cos(angle), dj = (real)sin(angle);

		open[k] = bots_teleport_floor_at(way_in, di, dj, 0.3f) && bots_teleport_floor_at(way_in, di, dj, 0.7f);
		open_count += open[k] ? 1 : 0;
	}
	if (open_count == 0 || open_count == BOTS_TELEPORT_DIRECTIONS)
		return;
	for (k = 0; k < BOTS_TELEPORT_DIRECTIONS; k++)
	{
		short run;

		if (!open[k] || open[(k + BOTS_TELEPORT_DIRECTIONS - 1) % BOTS_TELEPORT_DIRECTIONS])
			continue;
		for (run = 0; run < BOTS_TELEPORT_DIRECTIONS && open[(k + run) % BOTS_TELEPORT_DIRECTIONS]; run++)
			;
		if (run > best_run)
		{
			best_run = run;
			best_angle = ((real)k + 0.5f * (real)(run - 1)) * (2.f * (real)3.14159265358979) / BOTS_TELEPORT_DIRECTIONS;
		}
	}
	way_in->x += BOTS_TELEPORT_OPEN_SIDE * (real)cos(best_angle);
	way_in->y += BOTS_TELEPORT_OPEN_SIDE * (real)sin(best_angle);
}

/* ---------- moving like a player (milestone 5)

Halo's AI search knows the floor, not jumps or ceilings: it routes under a
ledge it can't climb, and through gaps a standing biped doesn't fit. So the bots
look ahead as they walk (bots_move_skills), with a few rays from their feet the
way they're going:

- Something at the knees that stops the bot (4 ticks pushing at it without
  getting anywhere: a biped walks up stairs and over a curb on its own): how
  high its top is, a little past its face. Up to the biped's jump height, a
  jump; up to its jump height plus the crouch's (a crouch in the air pulls the
  feet up by the difference between standing and crouching), a crouch-jump. The
  bot keeps pushing in the air, so it lands on top. Only with room to land
  (at least a crouched biped's height), never over a railing onto a drop (unless
  the hop means to go down), a slope's face (a ramp) never counts, and nothing
  past the reach of a crouch-jump.
- Nothing at the knees, something at the head: crouch, if a crouched biped fits.
  A crouched bot stays crouched while the ceiling over it is too low to stand.

The reach comes from the biped: its jump speed and Halo's gravity give the jump
height (v^2 / 2g); a safe drop is shorter than the globals' falling damage
starts at. The searches use them too: a hop whose corners end at the foot of a
ledge the bot can crouch-jump (or at the edge of a drop it survives), within 4.5
world units of the waypoint, is finished straight for the waypoint, and the
look-ahead does the jump. */

#define BOTS_PROBE_FLAGS (FLAG(_collision_test_front_facing_surfaces_bit) | FLAG(_collision_test_structure_bit) | \
	FLAG(_collision_test_objects_bit) | FLAG(_collision_test_objects_scenery_bit) | \
	FLAG(_collision_test_objects_machines_bit))
#define BOTS_PROBE_AHEAD 0.8f               /* the look-ahead past the biped's radius */
#define BOTS_KNEE_HEIGHT 0.2f               /* lower than this a biped steps onto */
#define BOTS_JUMP_DISTANCE 0.3f             /* jump when the face is this close (past the radius) */
#define BOTS_REACH_SAFETY 0.93f             /* of the jump heights, for the ones it tries */
#define BOTS_STRAIGHT_RANGE 4.5f            /* a hop's corners ending this close to its waypoint can finish straight */

/* the globals' falling damage (bipeds.c's game_globals_falling_damage) */
struct bots_falling_damage
{
	long falling_unused[2];
	real falling_distance_lower_bound;
	real falling_distance_upper_bound;
	struct tag_reference falling_damage;
	long terminal_velocity_unused[2];
	real maximum_distance;
	struct tag_reference maximum_distance_damage;
	struct tag_reference vehicle_hit_environment_damage_effect;
	struct tag_reference vehicle_killed_unit_damage_effect;
	struct tag_reference vehicle_collision_damage;
	struct tag_reference flaming_death_damage;
	long unused7c[4];
	real runtime_maximum_falling_velocity;
	real runtime_minimum_damage_velocity;
	real runtime_maximum_damage_velocity;
};

/* what a biped can do: its size, and how high it jumps */
struct bots_body
{
	real radius;
	real standing;                          /* its collision height, standing and crouched */
	real crouching;
	real jump;                              /* how high its feet go in a jump */
	real crouch_jump;                       /* ... with a crouch in the air */
	real safe_drop;                         /* a fall that doesn't hurt */
};

static void bots_body_get(
	long unit_index,
	struct bots_body *body)
{
	struct biped_datum *biped = biped_get(unit_index);
	struct biped_definition *definition = biped_definition_get(biped->definition_index);
	struct game_globals *globals = scenario_get_game_globals();
	real gravity = global_gravity > 0.0001f ? global_gravity : 0.0001f;
	real velocity = definition->biped.jump_velocity;

	body->radius = definition->biped.collision_radius > 0.05f && definition->biped.collision_radius < 1.f ?
		definition->biped.collision_radius : BOTS_PATHFINDING_RADIUS;
	body->standing = definition->biped.collision_height_standing > 0.1f ?
		definition->biped.collision_height_standing : 0.7f;
	body->crouching = definition->biped.collision_height_crouching > 0.1f &&
		definition->biped.collision_height_crouching <= body->standing ?
		definition->biped.collision_height_crouching : body->standing;
	body->jump = velocity > 0.f ? velocity * velocity / (2.f * gravity) : 0.f;
	if (body->jump > 3.f)
		body->jump = 3.f;
	body->crouch_jump = body->jump + body->standing - body->crouching;
	body->safe_drop = 1.5f;
	if (globals && globals->falling_damage.count > 0)
	{
		struct bots_falling_damage const *falling = (struct bots_falling_damage const *)
			tag_block_get_element_with_size(&globals->falling_damage, 0, sizeof(struct bots_falling_damage));

		if (falling->falling_distance_lower_bound > 0.3f && falling->falling_distance_lower_bound < 20.f)
			body->safe_drop = falling->falling_distance_lower_bound * 0.9f;
	}
}

/* a ray against what a biped walks into and stands on (the level, scenery and machines; not players or vehicles):
how far along it the first hit is (0 to 1; 1 for none), and the hit's plane */
/* (v1.229) what the probes see: the level, scenery and machines; and a parked vehicle a bot is getting into, while it
looks ahead (bots_move_skills), so it jumps onto it. The object the last probe hit: bots_ray_object (NONE: none) */
static unsigned long bots_probe_flags = BOTS_PROBE_FLAGS;
static long bots_ray_object = NONE;

static real bots_ray(
	real_point3d const *origin,
	real_vector3d const *vector,
	long ignore_object_index,
	real_plane3d *plane)
{
	struct collision_result collision;
	real t = 1.f;

	bots_ray_object = NONE;
	if (global_current_collision_user_depth >= MAXIMUM_COLLISION_USER_STACK_DEPTH)
		return 0.f;
	global_current_collision_users[global_current_collision_user_depth++] = _collision_user_bipeds;
	if (collision_test_vector(bots_probe_flags, origin, vector, ignore_object_index, &collision))
	{
		t = collision.t;
		if (plane)
			*plane = collision.plane;
		if (collision.type == _collision_result_object)
			bots_ray_object = collision.object_index;
	}
	--global_current_collision_user_depth;
	return t;
}

/* the height of what's under a point, looking down from a height above the feet to a depth below them (relative to
the feet); FALSE when there's nothing in that range */
static boolean bots_height_at(
	real_point3d const *feet,
	real i,
	real j,
	real from,
	real to,
	long ignore_object_index,
	real *height)
{
	real_point3d origin;
	real_vector3d vector;
	real t;

	origin.x = feet->x + i;
	origin.y = feet->y + j;
	origin.z = feet->z + from;
	vector.i = 0.f;
	vector.j = 0.f;
	vector.k = to - from;
	t = bots_ray(&origin, &vector, ignore_object_index, NULL);
	if (t >= 1.f)
		return FALSE;
	*height = from + (to - from) * t;
	return TRUE;
}

/* ---- the network's memory (v1.85): the host's alone, while it has bots, sized to the map. Up to v1.84 the network
(512 waypoints) and its searches' arrays were static: about 90 KB of every Xbox's memory, used only by a host with
bots. Now the waypoints' room starts at BOTS_WAYPOINT_FIRST and doubles as the map's need (up to
BOTS_WAYPOINT_MAXIMUM, and never into the last BOTS_MEMORY_RESERVE of free memory: a waypoint that doesn't fit is
left out, and said), the searches' arrays are made for the built network (bots_route_search_room), and all of it is
freed when the host stops hosting (bots_route_release) */

/* the searches' arrays, one each per waypoint (bots_explore and its callers; never two searches at once) */
static struct
{
	real *cost;
	short *previous, *route;
	short *heap, *heap_at;                  /* the queue: a binary heap of waypoints by cost, and each one's place
	                                           in it (NONE: not in it), so a waypoint is in it once (v1.85) */
	byte *done;
	short heap_count, capacity;
	void *block;
} bots_scratch;

static long bots_grid_cell(real v)
{
	return (long)floor(v / BOTS_GRID_CELL);
}

static long bots_grid_bucket(long x, long y)
{
	return (long)(((unsigned long)x * 73856093UL ^ (unsigned long)y * 19349663UL) & (BOTS_GRID_BUCKETS - 1));
}

/* whether `bytes` more leaves the game its reserve of free memory (the Xbox's; elsewhere, yes) */
#if defined(HALO_XBOX_TARGET)
/* oxbox (v1.139): the developers' perf log's own memory (its section and its writer's stack; 0 without it), counted
as free here: the bots get the room they'd have in a player's game, so the perf sweep measures bots that know the
map (its 164 KB had left ~250 KB free, under the reserve: about 1 game in 20 went without waypoints). Never under
BOTS_MEMORY_FLOOR really free. And whether this host's bots came up short (the sweep notes it in its row) */
unsigned long oxbox_perf_footprint;
long bots_oxbox_short;
#define BOTS_MEMORY_FLOOR (64UL * 1024UL)
#endif

static boolean bots_memory_allows(unsigned long bytes)
{
#if defined(HALO_XBOX_TARGET)
	MEMORYSTATUS memory;

	GlobalMemoryStatus(&memory);
	return memory.dwAvailPhys > bytes + BOTS_MEMORY_FLOOR &&
		memory.dwAvailPhys + oxbox_perf_footprint > bytes + BOTS_MEMORY_RESERVE;
#else
	(void)bytes;
	return TRUE;
#endif
}

/* the waypoints' room doubled (and the build's hash's); FALSE when it can't be: the maximum, or the memory */
static boolean bots_route_grow(void)
{
	short capacity = bots_route.waypoint_capacity ? (short)(bots_route.waypoint_capacity * 2) : BOTS_WAYPOINT_FIRST;
	struct bots_waypoint *waypoints;

	if (capacity > BOTS_WAYPOINT_MAXIMUM)
		capacity = BOTS_WAYPOINT_MAXIMUM;
	if (capacity <= bots_route.waypoint_capacity ||
		!bots_memory_allows((unsigned long)capacity * (sizeof(struct bots_waypoint) + sizeof(short))) ||
		!(waypoints = (struct bots_waypoint *)realloc(bots_route.waypoints, (size_t)capacity * sizeof(struct bots_waypoint))))
	{
		bots_route.waypoints_capped = TRUE;
		return FALSE;
	}
	bots_route.waypoints = waypoints;
	if (bots_route.grid_head)
	{
		short *next = (short *)realloc(bots_route.grid_next, (size_t)capacity * sizeof(short));

		if (!next)
		{
			bots_route.waypoints_capped = TRUE;
			return FALSE;
		}
		bots_route.grid_next = next;
	}
	bots_route.waypoint_capacity = capacity;
	return TRUE;
}

/* the searches' arrays for the network built: FALSE (and no network) when the memory hasn't room */
static boolean bots_route_search_room(void)
{
	long count = bots_route.waypoint_count;
	unsigned long bytes = (unsigned long)count * (sizeof(real) + 4 * sizeof(short) + 1) + 16;

	if (bots_scratch.block)
		free(bots_scratch.block);
	csmemset(&bots_scratch, 0, sizeof(bots_scratch));
	if (!count)
		return TRUE;
	if (!bots_memory_allows(bytes) || !(bots_scratch.block = malloc(bytes)))
		return FALSE;
	bots_scratch.cost = (real *)bots_scratch.block;
	bots_scratch.previous = (short *)(bots_scratch.cost + count);
	bots_scratch.route = bots_scratch.previous + count;
	bots_scratch.heap = bots_scratch.route + count;
	bots_scratch.heap_at = bots_scratch.heap + count;
	bots_scratch.done = (byte *)(bots_scratch.heap_at + count);
	bots_scratch.capacity = (short)count;
	return TRUE;
}

/* a waypoint for a point of the map's (the one already there within a world unit, or a new one); NONE when
there is no ground under it, or no room */
static short bots_route_add(
	real_point3d const *point)
{
	real_point3d ground;
	long surface_index;
	short index;

	if ((surface_index = bots_ground(point, &ground)) == NONE)
		return NONE;
	if (bots_route.grid_head)
	{
		/* (the build: only the waypoints of the cells about it) */
		long cx = bots_grid_cell(ground.x), cy = bots_grid_cell(ground.y), x, y;

		for (x = cx - 1; x <= cx + 1; x++)
		{
			for (y = cy - 1; y <= cy + 1; y++)
			{
				for (index = bots_route.grid_head[bots_grid_bucket(x, y)]; index != NONE; index = bots_route.grid_next[index])
				{
					if (bots_distance3d(&bots_route.waypoints[index].point, &ground) < BOTS_MERGE_DISTANCE)
						return index;
				}
			}
		}
	}
	else
	{
		for (index = 0; index < bots_route.waypoint_count; index++)
		{
			if (bots_distance3d(&bots_route.waypoints[index].point, &ground) < BOTS_MERGE_DISTANCE)
				return index;
		}
	}
	index = bots_route.waypoint_count;
	if (index >= bots_route.waypoint_capacity && !bots_route_grow())
		return NONE;
	csmemset(&bots_route.waypoints[index], 0, sizeof(bots_route.waypoints[index]));
	bots_route.waypoints[index].point = ground;
	bots_route.waypoints[index].surface_index = surface_index;
	bots_route.waypoints[index].last_visit_time = -100000;
	bots_route.waypoint_count++;
	if (bots_route.grid_head)
	{
		long bucket = bots_grid_bucket(bots_grid_cell(ground.x), bots_grid_cell(ground.y));

		bots_route.grid_next[index] = bots_route.grid_head[bucket];
		bots_route.grid_head[bucket] = index;
	}
	return index;
}

static short bots_link_index(
	short from,
	short to)
{
	struct bots_waypoint const *waypoint = &bots_route.waypoints[from];
	short index;

	for (index = 0; index < waypoint->link_count; index++)
	{
		if (waypoint->links[index] == to)
			return index;
	}
	return NONE;
}

static void bots_link_add(
	short from,
	short to)
{
	struct bots_waypoint *waypoint = &bots_route.waypoints[from];

	if (from != to && (!waypoint->teleport_source || waypoint->teleport_target) && waypoint->link_count < BOTS_LINK_MAXIMUM &&
		bots_link_index(from, to) == NONE)
	{
		waypoint->links[waypoint->link_count++] = to;
	}
}

/* a link a bot found by walking it: added, in place of an unusable one when the waypoint has no room */
static void bots_link_learn(
	short from,
	short to)
{
	struct bots_waypoint *waypoint = &bots_route.waypoints[from];
	short index;

	if (from == NONE || to == NONE || from == to || (waypoint->teleport_source && !waypoint->teleport_target) ||
		bots_link_index(from, to) != NONE)
		return;
	if (waypoint->link_count < BOTS_LINK_MAXIMUM)
	{
		index = waypoint->link_count++;
	}
	else
	{
		for (index = 0; index < waypoint->link_count; index++)
		{
			if (waypoint->link_failures[index] >= BOTS_LINK_FAILURES_UNUSABLE)
				break;
		}
		if (index == waypoint->link_count)
			return;
	}
	waypoint->links[index] = to;
	waypoint->link_good[index] = TRUE;
	waypoint->link_failures[index] = 0;
}

static void bots_learned_load_nodes(void);

/* the map's waypoints and their links (no searches: links are tried as bots walk them) */
/* the map's ladders, found in its collision: a vertical climbable surface (a ladder's, which walks a biped up while it
pushes into it) with a floor at its foot on one side and a floor near its top end, behind it or beside it (Prisoner's
ladders stand in alcoves: the floor at the top is to a side, a step below the ladder's top). Each is kept (bots_route's
found_ladders) with its foot and top waypoints added: taken as a ladder line once the waypoints are linked
(bots_route_add_found_ladders). A two-sided ladder (both faces climbable) is found once, from the side its foot is on */
#define BOTS_LADDER_FIND_STEP 0.6f          /* how far from the ladder its foot and top are looked for */
static void bots_route_find_ladders(
	void)
{
	struct collision_bsp *bsp = global_collision_bsp_get();
	long surface_index;

	bots_route.found_ladder_count = 0;
	if (!bsp)
		return;
	for (surface_index = 0; surface_index < bsp->surfaces.count &&
		bots_route.found_ladder_count < BOTS_LADDER_MAXIMUM; surface_index++)
	{
		struct collision_surface const *surface = TAG_BLOCK_GET_ELEMENT(&bsp->surfaces, surface_index,
			struct collision_surface);
		real_plane3d plane;
		real_point3d centre = { 0.f, 0.f, 0.f };
		real low = REAL_MAX, high = -REAL_MAX;
		long edge_index = surface->first_edge_index;
		short count = 0, side, index;

		if (!TEST_FLAG(surface->flags, 2 /* _collision_surface_climbable_bit */))
			continue;
		bsp3d_get_plane_from_designator(&bsp->bsp3d, surface->plane_designator, &plane);
		/* (upright: a ladder, not a climbable slope) */
		if ((real)fabs(plane.n.k) > 0.3f)
			continue;
		/* (its corners, round its edges) */
		do
		{
			struct collision_edge const *edge;
			struct collision_vertex const *vertex;
			short end;

			if (edge_index < 0 || edge_index >= bsp->edges.count)
				break;
			edge = TAG_BLOCK_GET_ELEMENT(&bsp->edges, edge_index, struct collision_edge);
			end = edge->surface_indices[0] == surface_index ? 0 : 1;
			if (edge->vertex_indices[end] < 0 || edge->vertex_indices[end] >= bsp->vertices.count)
				break;
			vertex = TAG_BLOCK_GET_ELEMENT(&bsp->vertices, edge->vertex_indices[end], struct collision_vertex);
			centre.x += vertex->point.x;
			centre.y += vertex->point.y;
			low = MIN(low, vertex->point.z);
			high = MAX(high, vertex->point.z);
			edge_index = edge->edge_indices[end];
			count++;
		}
		while (edge_index != surface->first_edge_index && count < MAXIMUM_EDGES_PER_COLLISION_SURFACE);
		if (count < 3 || high - low < 1.f)
			continue;
		centre.x /= count;
		centre.y /= count;
		/* (the other face of one found already) */
		for (index = 0; index < bots_route.found_ladder_count; index++)
		{
			real_point3d const *foot = &bots_route.found_ladders[index].foot;
			real di = foot->x - centre.x, dj = foot->y - centre.y;

			if (di * di + dj * dj < 1.f && (real)fabs(foot->z - low) < 0.7f)
				break;
		}
		if (index < bots_route.found_ladder_count)
			continue;
		/* (from either face: a floor at the foot in front of it, and one past the top behind it) */
		for (side = 0; side < 2; side++)
		{
			real i = side ? -plane.n.i : plane.n.i, j = side ? -plane.n.j : plane.n.j;
			real length = (real)sqrt(i * i + j * j);
			real_point3d probe, foot, top;

			if (length < 0.5f)
				break;
			i /= length;
			j /= length;
			probe.x = centre.x + i * BOTS_LADDER_FIND_STEP;
			probe.y = centre.y + j * BOTS_LADDER_FIND_STEP;
			probe.z = low + 0.3f;
			if (bots_ground(&probe, &foot) == NONE || (real)fabs(foot.z - low) > 0.6f)
				continue;
			/* (the top: behind it, beside it, or behind and beside; the highest floor found within reach of the top end,
			not the foot's) */
			{
				static real const offsets[5][2] = { { -1.f, 0.f }, { 0.f, 1.7f }, { 0.f, -1.7f }, { -1.f, 1.3f },
					{ -1.f, -1.3f } };
				short candidate;
				boolean found = FALSE;

				for (candidate = 0; candidate < 5; candidate++)
				{
					real_point3d ground;
					real back = offsets[candidate][0] * BOTS_LADDER_FIND_STEP, aside = offsets[candidate][1] * BOTS_LADDER_FIND_STEP;

					/* (aside: along the ladder's face, (-j, i)) */
					probe.x = centre.x + i * back - j * aside;
					probe.y = centre.y + j * back + i * aside;
					probe.z = high + 0.3f;
					if (bots_ground(&probe, &ground) == NONE || ground.z < high - 1.2f || ground.z > high + 0.4f ||
						ground.z < foot.z + 1.f)
					{
						continue;
					}
					if (!found || ground.z > top.z)
						top = ground;
					found = TRUE;
				}
				if (!found)
					continue;
			}
			index = bots_route.found_ladder_count++;
			bots_route.found_ladders[index].foot = foot;
			bots_route.found_ladders[index].top = top;
			bots_route.found_ladders[index].i = -i;
			bots_route.found_ladders[index].j = -j;
			bots_route_add(&foot);
			bots_route_add(&top);
			if (bots_log_enabled())
				bots_log("bots: ladder %.2f %.2f %.2f-%.2f to %.2f %.2f", centre.x, centre.y,
					foot.z, top.z, -i, -j);
			break;
		}
	}
}

/* a waypoint linked to its nearest (within BOTS_LINK_RANGE, but at least BOTS_LINK_MINIMUM), both ways: as up to v1.84,
which looked at every other waypoint for each of the 8; now the nearest 16 not linked yet, found in the build's hash, ring
by ring of cells until no nearer can be left (v1.85: 4096 waypoints, linked in a fraction of the time).
(v1.325) First the nearest in each of 8 directions (within range), then the nearest; another's link back fills a
waypoint to BOTS_LINK_RETURNED at most. A base's dozen waypoints (spawns, items, its rooms) took all 8 of each other's
links: its inside was an island, no way out in the links, and the trained links (the files' l lines, added after
these where there's room) found none */
#define BOTS_LINK_RETURNED 6
static void bots_route_link_nearest(
	short from)
{
	enum { CANDIDATES = 2 * BOTS_LINK_MAXIMUM };
	struct bots_waypoint const *waypoint = &bots_route.waypoints[from];
	short candidates[CANDIDATES];
	real distances[CANDIDATES];
	short sector_best[8];
	real sector_distance[8];
	short found = 0, picked = 0, index;

	for (index = 0; index < 8; index++)
	{
		sector_best[index] = NONE;
		sector_distance[index] = BOTS_LINK_RANGE;
	}
	if (bots_route.grid_head)
	{
		long cx = bots_grid_cell(waypoint->point.x), cy = bots_grid_cell(waypoint->point.y), ring;

		for (ring = 0; ring <= 64; ring++)              /* (64 rings: 500 units about; past that, the slow way below) */
		{
			long x, y;
			real reach = (real)(ring - 1) * BOTS_GRID_CELL;

			/* (none in a farther ring can be nearer than ring * cell: what's found is enough when the ring is past the
			farthest kept and the list is full, and past each direction's nearest, or past the range with the minimum
			found) */
			if (ring > 0 && found == CANDIDATES && reach > distances[CANDIDATES - 1])
			{
				for (index = 0; index < 8 && reach > sector_distance[index]; index++)
					;
				if (index == 8 || reach > BOTS_LINK_RANGE)
					break;
			}
			if (ring > 0 && reach > BOTS_LINK_RANGE && found >= BOTS_LINK_MINIMUM + waypoint->link_count)
				break;
			for (x = cx - ring; x <= cx + ring; x++)
			{
				for (y = cy - ring; y <= cy + ring; y++)
				{
					short to;

					if (x != cx - ring && x != cx + ring && y != cy - ring && y != cy + ring)
						continue;                       /* (the ring's cells only) */
					for (to = bots_route.grid_head[bots_grid_bucket(x, y)]; to != NONE; to = bots_route.grid_next[to])
					{
						real distance;
						short at, sector;

						if (to == from || bots_grid_cell(bots_route.waypoints[to].point.x) != x ||
							bots_grid_cell(bots_route.waypoints[to].point.y) != y)
							continue;
						distance = bots_weighted_distance(&waypoint->point, &bots_route.waypoints[to].point);
						sector = (short)((long)(((real)atan2(bots_route.waypoints[to].point.y - waypoint->point.y,
							bots_route.waypoints[to].point.x - waypoint->point.x) + BOTS_PI) * (4.f / BOTS_PI)) & 7);
						if (distance < sector_distance[sector])
						{
							sector_distance[sector] = distance;
							sector_best[sector] = to;
						}
						if (found == CANDIDATES && distance >= distances[CANDIDATES - 1])
							continue;
						at = found < CANDIDATES ? found++ : CANDIDATES - 1;
						while (at > 0 && distances[at - 1] > distance)
						{
							candidates[at] = candidates[at - 1];
							distances[at] = distances[at - 1];
							at--;
						}
						candidates[at] = to;
						distances[at] = distance;
					}
				}
			}
		}
	}
	if (!bots_route.grid_head || found < BOTS_LINK_MINIMUM)
	{
		/* (no hash, the memory was short; or a waypoint far from all the others: every other waypoint looked at, the
		nearest kept) */
		short to;

		found = 0;
		for (to = 0; to < bots_route.waypoint_count; to++)
		{
			real distance;
			short at;

			if (to == from)
				continue;
			distance = bots_weighted_distance(&waypoint->point, &bots_route.waypoints[to].point);
			if (found == CANDIDATES && distance >= distances[CANDIDATES - 1])
				continue;
			at = found < CANDIDATES ? found++ : CANDIDATES - 1;
			while (at > 0 && distances[at - 1] > distance)
			{
				candidates[at] = candidates[at - 1];
				distances[at] = distances[at - 1];
				at--;
			}
			candidates[at] = to;
			distances[at] = distance;
		}
	}
#if !defined(BOTS_LAB_OLD_LINKS)
	/* (each direction's nearest, the nearer first, where the level's clear between them) */
	for (;;)
	{
		short best = NONE;

		for (index = 0; index < 8; index++)
			if (sector_best[index] != NONE && (best == NONE || sector_distance[index] < sector_distance[best]))
				best = index;
		if (best == NONE)
			break;
		real_point3d low = waypoint->point, high = bots_route.waypoints[sector_best[best]].point;

		low.z += 0.2f;                          /* (both half a unit up: bots_level_blocked adds 0.3) */
		high.z += 0.5f;
		if (bots_link_index(from, sector_best[best]) == NONE && !bots_level_blocked(&low, &high))
		{
			bots_link_add(from, sector_best[best]);
			if (bots_route.waypoints[sector_best[best]].link_count < BOTS_LINK_RETURNED)
				bots_link_add(sector_best[best], from);
			picked++;
		}
		sector_best[best] = NONE;
	}
#endif
	for (index = 0; index < found && picked < BOTS_LINK_MAXIMUM; index++)
	{
		if (bots_link_index(from, candidates[index]) != NONE)
			continue;
		if (picked >= BOTS_LINK_MINIMUM && distances[index] > BOTS_LINK_RANGE)
			break;
		bots_link_add(from, candidates[index]);
#if !defined(BOTS_LAB_OLD_LINKS)
		if (bots_route.waypoints[candidates[index]].link_count < BOTS_LINK_RETURNED)
#endif
			bots_link_add(candidates[index], from);
		picked++;
	}
}

/* (v1.262: the bot trainer's stop, server_train.c by way of server_mode.c: what the bots learned saved now) */
void bots_learned_save_now(
	void)
{
	if (!bots_route.waypoints || !bots_route.map[0])
		return;
	bots_route.learned_dirty = TRUE;
	bots_learned_save();
}

/* the network and its searches' arrays freed (the host stopped hosting): what the bots learned saved first */
static void bots_route_release(
	void)
{
	if (!bots_route.waypoints)
		return;
	if (bots_route.stuck_log_dirty)
		bots_stuck_log_write();
	bots_learned_save();
	free(bots_route.waypoints);
	bots_route.waypoints = NULL;
	bots_route.waypoint_capacity = 0;
	bots_route.waypoint_count = 0;
	bots_route.map[0] = 0;
	bots_route_search_room();                   /* (none: frees them) */
	bots_log("bots: memory freed");
}

static void bots_route_build(
	char const *map)
{
	struct scenario *scenario = global_scenario_get();
	long index;
	short from;

	unsigned long started = system_milliseconds();

	csstrncpy(bots_route.map, map, sizeof(bots_route.map) - 1);
	bots_route.map[sizeof(bots_route.map) - 1] = 0;
	bots_route.waypoint_count = 0;
	bots_route.waypoints_capped = FALSE;
	bots_route.ladder_count = 0;
	bots_route.body_logged = FALSE;
	csmemset(bots_route.crewless, 0, sizeof(bots_route.crewless));
	if (!scenario)
		return;
	/* (the build's spatial hash, while the waypoints are found and linked) */
	if ((bots_route.grid_head = (short *)malloc(BOTS_GRID_BUCKETS * sizeof(short))) != NULL)
	{
		for (index = 0; index < BOTS_GRID_BUCKETS; index++)
			bots_route.grid_head[index] = NONE;
		if (!(bots_route.grid_next = (short *)malloc((size_t)(bots_route.waypoint_capacity ? bots_route.waypoint_capacity : 1) *
			sizeof(short))))
		{
			free(bots_route.grid_head);
			bots_route.grid_head = NULL;
		}
	}
	/* the teleporters first (a teleporter's way in links to its way out: the game sends a player to the first
	way out on the same channel, the flags' team index; game_engine.c) */
	for (index = 0; index < scenario->netgame_flags.count; index++)
	{
		struct scenario_netgame_flag const *flag = TAG_BLOCK_GET_ELEMENT(&scenario->netgame_flags, index,
			struct scenario_netgame_flag);
		long target_index;
		short source, target = NONE;

		if (flag->type != _netgame_flag_teleporter_source || (source = bots_route_add(&flag->position)) == NONE)
			continue;
		for (target_index = 0; target_index < scenario->netgame_flags.count; target_index++)
		{
			struct scenario_netgame_flag const *target_flag = TAG_BLOCK_GET_ELEMENT(&scenario->netgame_flags,
				target_index, struct scenario_netgame_flag);

			if (target_flag->type == _netgame_flag_teleporter_target && target_flag->team_index == flag->team_index)
			{
				target = bots_route_add(&target_flag->position);
				break;
			}
		}
		if (target == NONE || target == source || bots_route.waypoints[source].link_count >= BOTS_LINK_MAXIMUM)
			continue;
		bots_route.waypoints[target].teleport_target = TRUE;
		if (!bots_route.waypoints[source].teleport_source)
			bots_teleport_open_side(&bots_route.waypoints[source].point);
		bots_route.waypoints[source].teleport_links |= (byte)FLAG(bots_route.waypoints[source].link_count);
		bots_route.waypoints[source].links[bots_route.waypoints[source].link_count++] = target;
		bots_route.waypoints[source].teleport_source = TRUE;
#if defined(OXBOX_TEST_BOTS) || defined(BOTS_LAB_TELEPORT)
		bots_log("bots: teleporter %d: way in (%.1f %.1f %.1f) on the ground at (%.1f %.1f %.1f), way out at (%.1f %.1f %.1f)",
			(int)flag->team_index, flag->position.x, flag->position.y, flag->position.z,
			bots_route.waypoints[source].point.x, bots_route.waypoints[source].point.y, bots_route.waypoints[source].point.z,
			bots_route.waypoints[target].point.x, bots_route.waypoints[target].point.y, bots_route.waypoints[target].point.z);
#endif
	}
	for (index = 0; index < scenario->players.count; index++)
	{
		bots_route_add(&TAG_BLOCK_GET_ELEMENT(&scenario->players, index,
			struct encounter_player_starting_location)->position);
	}
	for (index = 0; index < scenario->netgame_equipment.count; index++)
	{
		bots_route_add(&TAG_BLOCK_GET_ELEMENT(&scenario->netgame_equipment, index,
			struct scenario_netgame_equipment)->position);
	}
	for (index = 0; index < scenario->netgame_flags.count; index++)
	{
		struct scenario_netgame_flag const *flag = TAG_BLOCK_GET_ELEMENT(&scenario->netgame_flags, index,
			struct scenario_netgame_flag);

		if (flag->type != _netgame_flag_teleporter_source && flag->type != _netgame_flag_teleporter_target)
			bots_route_add(&flag->position);
	}
	/* the game types' spots: each team's flag base, and the race's flags (their numbers: the flags' team index) */
	bots_route.ctf_base_valid[0] = bots_route.ctf_base_valid[1] = FALSE;
	bots_route.race_flag_count = 0;
	for (index = 0; index < scenario->netgame_flags.count; index++)
	{
		struct scenario_netgame_flag const *flag = TAG_BLOCK_GET_ELEMENT(&scenario->netgame_flags, index,
			struct scenario_netgame_flag);

		if (flag->type == _netgame_flag_ctf_flag && flag->team_index >= 0 && flag->team_index < 2 &&
			!bots_route.ctf_base_valid[flag->team_index])
		{
			bots_route.ctf_base_valid[flag->team_index] = TRUE;
			bots_route.ctf_base[flag->team_index] = flag->position;
		}
		else if (flag->type == _netgame_flag_race_track && bots_route.race_flag_count < NUMBEROF(bots_route.race_flags))
		{
			bots_route.race_flag_numbers[bots_route.race_flag_count] = flag->team_index;
			bots_route.race_flags[bots_route.race_flag_count++] = flag->position;
		}
	}
#if !defined(HALO_XBOX_TARGET)
	if (bots_log_enabled() && bots_route.ctf_base_valid[0] && bots_route.ctf_base_valid[1])
	{
		bots_log("bots: flag bases (%.1f %.1f %.1f), (%.1f %.1f %.1f)", bots_route.ctf_base[0].x, bots_route.ctf_base[0].y,
			bots_route.ctf_base[0].z, bots_route.ctf_base[1].x, bots_route.ctf_base[1].y, bots_route.ctf_base[1].z);
	}
#endif
	/* the map's own ladders: a waypoint at each one's foot and top */
	bots_route_find_ladders();
	/* the files' nodes (bots_learned.txt, bots.txt: another version's bot nodes, for a stock map) */
	bots_learned_load_nodes();
	/* each waypoint to its nearest (within the range, but at least 2), both ways */
	for (from = 0; from < bots_route.waypoint_count; from++)
		bots_route_link_nearest(from);
	if (bots_route.grid_head)
	{
		free(bots_route.grid_head);
		free(bots_route.grid_next);
		bots_route.grid_head = bots_route.grid_next = NULL;
	}
	/* (the room the doubling left over given back, and the searches' arrays made) */
	if (bots_route.waypoint_count && bots_route.waypoint_count < bots_route.waypoint_capacity)
	{
		struct bots_waypoint *waypoints = (struct bots_waypoint *)realloc(bots_route.waypoints,
			(size_t)bots_route.waypoint_count * sizeof(struct bots_waypoint));

		if (waypoints)
		{
			bots_route.waypoints = waypoints;
			bots_route.waypoint_capacity = bots_route.waypoint_count;
		}
	}
	if (!bots_route_search_room())
	{
		bots_log("bots: %s: no search memory for %d waypoints",
			bots_route.map, (int)bots_route.waypoint_count);
		bots_route.waypoint_count = 0;
	}
#if defined(HALO_XBOX_TARGET)
	if (!bots_route.waypoint_count || bots_route.waypoints_capped)
		bots_oxbox_short = bots_route.waypoint_count ? 1 : 2;
#endif
	bots_log("bots: %s: %d waypoints%s, %lu KB, built in %lu ms", bots_route.map, (int)bots_route.waypoint_count,
		bots_route.waypoints_capped ? " (some left out: no room for more)" : "",
		((unsigned long)bots_route.waypoint_capacity * sizeof(struct bots_waypoint) +
			(unsigned long)bots_scratch.capacity * (sizeof(real) + 4 * sizeof(short) + 1) + 1023) / 1024,
		system_milliseconds() - started);
#if defined(OXBOX_TEST_BOTS)
	for (from = 0; from < bots_route.waypoint_count; from++)
	{
		bots_log("bots: waypoint %d at (%.1f %.1f %.1f), %d links", (int)from, bots_route.waypoints[from].point.x,
			bots_route.waypoints[from].point.y, bots_route.waypoints[from].point.z, (int)bots_route.waypoints[from].link_count);
	}
#endif
	if (bots_log_enabled())
	{
		long links = 0, teleporters = 0;

		for (from = 0; from < bots_route.waypoint_count; from++)
		{
			links += bots_route.waypoints[from].link_count;
			teleporters += bots_route.waypoints[from].teleport_links ? 1 : 0;
		}
		bots_log("bots: %s: %d waypoints, %ld links (%ld teleporting)", bots_route.map,
			bots_route.waypoint_count, links, teleporters);
	}
}

/* ---------- what the bots learned, kept between games (milestone 12)

A host's bots learn the map's links as they walk them: which work (good), which don't (bad), which are gaps to jump
(and which jumps failed), and which a kind of vehicle doesn't fit. That's saved when the map changes or a new game
starts, and loaded when the map is next played, so they don't start from nothing each time:
- a folder map's: bots_learned.txt in its folder (on the drive the map is on; an imported pack's map's: beside its map.link);
- a stock map's: T:\bots_<map>.txt (a few KB each, 13 at most).
A map can also come with what's known to work: bots.txt in a folder map's folder (d:\maps\bots\<map>.txt for a stock
one), the same lines, read first and never written (Halo Map Porter can bake it from what testers' bots learned).
The lines (text, one link each; points in world units, matched to the nearest waypoint within 0.6):
    link <from x y z> <to x y z> [g] [b] [j] [J] [v<hex>]
    l <from> <to> [g] [b] [j] [J] [v<hex>]      (v1.262: the ends as numbers of the file's node lines, from 0)
g walked, b unusable, j a jump over a gap, J a jump that failed, v the vehicle types (vehicle_bot_type: bit 0 the tank,
1 the jeep, 4 the scout...) that don't fit. The files are written with l lines (a quarter of a link line's size: a fully
trained map passed the Xbox's 64 KB with link lines, and what came after was cut off every save). */

#if defined(HALO_XBOX_TARGET)
#define BOTS_LEARNED_FILE_MAXIMUM (64 * 1024)
#else
#define BOTS_LEARNED_FILE_MAXIMUM (1024 * 1024)     /* (v1.262: a server, the bot trainer's: never cut) */
#endif

static void bots_gap_failed(short from, short link);
#define BOTS_LEARNED_MATCH 0.6f

#if defined(HALO_XBOX_TARGET)
long oxbox_read_data_file(const char *path, void *data, unsigned long size);
int oxbox_write_data_file(const char *path, const void *data, unsigned long size);
boolean hmp_map_folder_file(char const *level_name, char const *file, char *path, long size);

/* the file for the current map: learned (TRUE) or baked (FALSE); FALSE when there's none */
static boolean bots_learned_path(
	boolean learned,
	char *path,
	long size)
{
	char const *leaf = bots_route.map;
	long index;

	if (!bots_route.map[0])
		return FALSE;
	if (bots_route.map[0] == '+')
		return hmp_map_folder_file(bots_route.map, learned ? "bots_learned.txt" : "bots.txt", path, size);
	for (index = 0; bots_route.map[index]; index++)
	{
		if (bots_route.map[index] == '\\')
			leaf = &bots_route.map[index + 1];
	}
	halo_linux_snprintf(path, size, learned ? "T:\\bots_%s.txt" : "d:\\maps\\bots\\%s.txt", leaf);
	return TRUE;
}
#else
boolean hmp_map_file_path(char const *level_name, char *path, long size);

/* the native builds (a dedicated server): the files read and written whole */
static long oxbox_read_data_file(
	const char *path,
	void *data,
	unsigned long size)
{
	FILE *file = fopen(path, "rb");
	size_t got;

	if (!file)
		return -1;
	got = fread(data, 1, size, file);
	fclose(file);
	return (long)got;
}

static int oxbox_write_data_file(
	const char *path,
	const void *data,
	unsigned long size)
{
	char part[300];
	FILE *file;
	boolean written;

	/* (a whole file or none: written beside it, then put in its place) */
	halo_linux_snprintf(part, sizeof(part), "%s.part", path);
	file = fopen(part, "wb");
	if (!file)
		return FALSE;
	written = fwrite(data, 1, size, file) == size;
	written = fclose(file) == 0 && written;
	if (!written)
	{
		remove(part);
		return FALSE;
	}
	remove(path);
	return rename(part, path) == 0;
}

/* the file for the current map: learned (TRUE) or baked (FALSE); FALSE when there's none. A dedicated server reads
what a map comes with where an Xbox does (a folder map's bots.txt beside its .map, maps\bots\<map>.txt for any
other), but writes what its bots learned in its own storage, not the maps folder (which servers share, and never
write): T:\bots_<map>.txt, a folder map's named for its folder ("+CEX/Abyss": bots_CEX_Abyss.txt) */
static boolean bots_learned_path(
	boolean learned,
	char *path,
	long size)
{
	char const *leaf = bots_route.map;
	long index, slash = NONE;

	if (!bots_route.map[0])
		return FALSE;
	if (bots_route.map[0] == '+')
	{
		if (learned)
		{
			char name[64];

			for (index = 0; bots_route.map[index + 1] && index < (long)sizeof(name) - 1; index++)
			{
				char c = bots_route.map[index + 1];

				name[index] = (c == '/' || c == '\\' || c == ':' || c == ' ') ? '_' : c;
			}
			name[index] = 0;
			halo_linux_snprintf(path, size, "T:\\bots_%s.txt", name);
			return TRUE;
		}
		if (!hmp_map_file_path(bots_route.map, path, size))
			return FALSE;
		for (index = 0; path[index]; index++)
		{
			if (path[index] == '\\')
				slash = index;
		}
		if (slash == NONE || slash + 20 >= size)
			return FALSE;
		csstrcpy(path + slash + 1, "bots.txt");
		return TRUE;
	}
	for (index = 0; bots_route.map[index]; index++)
	{
		if (bots_route.map[index] == '\\')
			leaf = &bots_route.map[index + 1];
	}
	halo_linux_snprintf(path, size, learned ? "T:\\bots_%s.txt" : "d:\\maps\\bots\\%s.txt", leaf);
	return TRUE;
}

#endif

static short bots_learned_nearest_within(
	real_point3d const *point,
	real maximum)
{
	short index, best = NONE;
	real best_distance = maximum;

	for (index = 0; index < bots_route.waypoint_count; index++)
	{
		real distance = bots_distance3d(&bots_route.waypoints[index].point, point);

		if (distance < best_distance)
		{
			best = index;
			best_distance = distance;
		}
	}
	return best;
}

static short bots_learned_nearest(
	real_point3d const *point)
{
	return bots_learned_nearest_within(point, BOTS_LEARNED_MATCH);
}

/* a ladder: its foot, its top end (each the waypoint there, or the one it merged with, within a world unit) and the way
it faces, into it: the link between them climbed (bots_walk). FALSE if it isn't one */
static boolean bots_ladder_add(
	real_point3d const *foot,
	real_point3d const *top,
	real i,
	real j)
{
	short from = bots_learned_nearest_within(foot, BOTS_MERGE_DISTANCE + 0.1f);
	short to = bots_learned_nearest_within(top, BOTS_MERGE_DISTANCE + 0.1f);
	real length = (real)sqrt(i * i + j * j);
	short index, link;

	if (from == NONE || to == NONE || from == to || length <= 0.01f)
		return FALSE;
	if (bots_link_index(from, to) == NONE)
		bots_link_learn(from, to);
	link = bots_link_index(from, to);
	/* (no room at the foot: the link that's the least use given up for it, the one that failed most, else the longest;
	never a teleporter's, a jump's or another climb's) */
	if (link == NONE && !bots_route.waypoints[from].teleport_source)
	{
		struct bots_waypoint *waypoint = &bots_route.waypoints[from];
		real best_distance = -1.f;
		short best = NONE;

		for (index = 0; index < waypoint->link_count; index++)
		{
			real distance = bots_distance3d(&waypoint->point, &bots_route.waypoints[waypoint->links[index]].point) +
				100.f * (real)waypoint->link_failures[index];

			if (TEST_FLAG(waypoint->teleport_links | waypoint->jump_links | waypoint->climb_links, index))
				continue;
			if (distance > best_distance)
			{
				best = index;
				best_distance = distance;
			}
		}
		if (best != NONE)
		{
			waypoint->links[best] = to;
			waypoint->link_good[best] = TRUE;
			waypoint->link_failures[best] = 0;
			waypoint->jump_failed &= (byte)~FLAG(best);
			waypoint->vehicle_once[best] = waypoint->vehicle_bad[best] = 0;
			link = best;
		}
	}
	for (index = 0; index < bots_route.ladder_count; index++)
	{
		if (bots_route.ladders[index].from == from && bots_route.ladders[index].to == to)
			break;
	}
	if (link == NONE || index >= BOTS_LADDER_MAXIMUM)
		return FALSE;
	bots_route.ladders[index].from = from;
	bots_route.ladders[index].to = to;
	bots_route.ladders[index].i = i / length;
	bots_route.ladders[index].j = j / length;
	/* (the foot as given: where the climb lines up, whatever waypoint it merged with) */
	bots_route.ladders[index].foot = *foot;
	if (index == bots_route.ladder_count)
		bots_route.ladder_count++;
	/* (as a climb link: no driver takes it, and a failure before is forgiven) */
	bots_route.waypoints[from].climb_links |= (byte)FLAG(link);
	bots_route.waypoints[from].link_failures[link] = 0;
	return TRUE;
}

/* the map's ladders (bots_route_find_ladders), as ladder lines, once the waypoints are linked; how many */
static short bots_route_add_found_ladders(
	void)
{
	short index, count = 0;

	for (index = 0; index < bots_route.found_ladder_count; index++)
	{
		count += bots_ladder_add(&bots_route.found_ladders[index].foot, &bots_route.found_ladders[index].top,
			bots_route.found_ladders[index].i, bots_route.found_ladders[index].j) ? 1 : 0;
	}
	return count;
}

static boolean bots_learned_number(
	char const **text,
	real *value)
{
	char const *c = *text;
	real sign = 1.f, number = 0.f, scale = 0.1f;
	boolean digits = FALSE;

	while (*c == ' ' || *c == '\t')
		c++;
	if (*c == '-')
		sign = -1.f, c++;
	while (*c >= '0' && *c <= '9')
		number = number * 10.f + (real)(*c++ - '0'), digits = TRUE;
	if (*c == '.')
	{
		for (c++; *c >= '0' && *c <= '9'; c++, scale *= 0.1f)
			number += scale * (real)(*c - '0'), digits = TRUE;
	}
	*text = c;
	*value = sign * number;
	return digits;
}

static long bots_learned_read(
	char const *path,
	char *text,
	boolean nodes)
{
	long size = oxbox_read_data_file(path, text, BOTS_LEARNED_FILE_MAXIMUM - 1);
	long lines = 0, node_count = 0, node_room = 0;
	char const *c = text;
	real_point3d *node_points = NULL;   /* (the links pass: the file's node lines, for its l lines' numbers) */

	if (size <= 0)
		return 0;
	text[size] = 0;
	if (!nodes)
	{
		for (c = text; *c; c++)
			if ((c == text || c[-1] == '\n') && c[0] == 'n' && !csstrncmp(c, "node", 4))
				node_room++;
		node_points = node_room ? (real_point3d *)malloc((size_t)node_room * sizeof(real_point3d)) : NULL;
		c = text;
	}
	while (*c)
	{
		real numbers[8];
		short k, from, to, link;
		boolean good = FALSE, bad = FALSE, jump = FALSE, jump_failed = FALSE, climb = FALSE;
		unsigned vehicles = 0;
		char const *end = c;

		while (*end && *end != '\n')
			end++;
		/* (a waypoint: added where there's ground, or merged with one within a world unit; the links pass notes where
		it is, for the l lines) */
		if (!csstrncmp(c, "node", 4))
		{
			c += 4;
			for (k = 0; k < 3 && bots_learned_number(&c, &numbers[k]); k++)
				;
			if (nodes && k == 3 && bots_route_add((real_point3d const *)&numbers[0]) != NONE)
				lines++;
			if (!nodes && node_points && node_count < node_room)
			{
				node_points[node_count].x = k == 3 ? numbers[0] : 1e9f;
				node_points[node_count].y = numbers[1];
				node_points[node_count++].z = numbers[2];
			}
		}
		/* (a ladder: its foot, its top end, and the way it faces, into it: the link between them climbed) */
		else if (!nodes && !csstrncmp(c, "ladder", 6))
		{
			c += 6;
			for (k = 0; k < 8 && bots_learned_number(&c, &numbers[k]); k++)
				;
			/* (its ends: the waypoints their node lines made, or the ones those merged with, within a world unit) */
			if (k == 8 && bots_ladder_add((real_point3d const *)&numbers[0], (real_point3d const *)&numbers[3],
				numbers[6], numbers[7]))
			{
				lines++;
			}
		}
		/* (v1.227: the training so far: seconds with a bot acting, games, things learned) */
		else if (!nodes && !csstrncmp(c, "trained", 7))
		{
			c += 7;
			for (k = 0; k < 3 && bots_learned_number(&c, &numbers[k]); k++)
				;
			if (k == 3 && numbers[0] >= 0.0f && numbers[1] >= 0.0f && numbers[2] >= 0.0f)
			{
				bots_route.trained_ticks = (long)numbers[0] * BOTS_TICKS_PER_SECOND;
				bots_route.trained_games = (long)numbers[1];
				bots_route.learned_facts = (long)numbers[2];
			}
		}
		else if (!nodes && (!csstrncmp(c, "link", 4) || (c[0] == 'l' && c[1] == ' ')))
		{
			if (c[1] == ' ')
			{
				/* (v1.262: l <from> <to>, the numbers of the file's node lines) */
				c += 1;
				for (k = 0; k < 2 && bots_learned_number(&c, &numbers[k]); k++)
					;
				if (k == 2 && node_points && numbers[0] >= 0.f && numbers[0] < (real)node_count && numbers[1] >= 0.f &&
					numbers[1] < (real)node_count)
				{
					real_point3d const from_point = node_points[(long)numbers[0]], to_point = node_points[(long)numbers[1]];

					numbers[0] = from_point.x, numbers[1] = from_point.y, numbers[2] = from_point.z;
					numbers[3] = to_point.x, numbers[4] = to_point.y, numbers[5] = to_point.z;
					k = 6;
				}
			}
			else
			{
				c += 4;
				for (k = 0; k < 6 && bots_learned_number(&c, &numbers[k]); k++)
					;
			}
			if (k == 6)
			{
				for (; c < end; c++)
				{
					if (*c == 'g') good = TRUE;
					else if (*c == 'b') bad = TRUE;
					else if (*c == 'j') jump = TRUE;
					else if (*c == 'J') jump_failed = TRUE;
					else if (*c == 'c') climb = TRUE;
					else if (*c == 'v')
					{
						for (c++; c < end && ((*c >= '0' && *c <= '9') || (*c >= 'a' && *c <= 'f')); c++)
							vehicles = vehicles * 16 + (unsigned)(*c <= '9' ? *c - '0' : *c - 'a' + 10);
						c--;
					}
				}
				from = bots_learned_nearest((real_point3d const *)&numbers[0]);
				to = bots_learned_nearest((real_point3d const *)&numbers[3]);
				if (from != NONE && to != NONE && from != to)
				{
					if (bots_link_index(from, to) == NONE && (good || jump || climb))
						bots_link_learn(from, to);
					link = bots_link_index(from, to);
					if (link != NONE)
					{
						struct bots_waypoint *waypoint = &bots_route.waypoints[from];

						if (good)
							waypoint->link_good[link] = TRUE;
						if (bad && !good && waypoint->link_failures[link] < BOTS_LINK_FAILURES_UNUSABLE)
							waypoint->link_failures[link] = BOTS_LINK_FAILURES_UNUSABLE;
						if (jump)
							waypoint->jump_links |= (byte)FLAG(link);
						if (climb)
						{
							waypoint->climb_links |= (byte)FLAG(link);
							if (!bad)
								waypoint->link_failures[link] = 0;
						}
						if (jump_failed)
						{
							waypoint->jump_failed |= (byte)FLAG(link);
							waypoint->link_failures[link] = BOTS_LINK_FAILURES_CERTAIN;
						}
						waypoint->vehicle_bad[link] |= (byte)vehicles;
						waypoint->vehicle_once[link] |= (byte)vehicles;
						lines++;
					}
				}
			}
		}
		c = *end ? end + 1 : end;
	}
	if (node_points)
		free(node_points);
	return lines;
}

#if defined(HALO_XBOX_TARGET)
/* v1.263: a map whose bots.txt was trained this much (its trained line: halo --train-map on a PC, Halo Map Porter's
"Train bots") doesn't learn on an Xbox: no learned file read, none written (the 64 KB borrowed at each save and at
the load, and the disk writes during play, saved). Other maps go on learning as they're played */
#define BOTS_TRAINED_ENOUGH_SECONDS 3600

/* the seconds a bot file's trained line gives (text: the file, as bots_learned_read left it), 0 without one */
static long bots_file_trained_seconds(
	char const *text)
{
	char const *c;

	for (c = text; *c; c++)
	{
		if ((c == text || c[-1] == '\n') && c[0] == 't' && !csstrncmp(c, "trained", 7))
		{
			real seconds = 0.0f;

			c += 7;
			return bots_learned_number(&c, &seconds) && seconds > 0.0f ? (long)seconds : 0;
		}
	}
	return 0;
}
#endif

static void bots_learned_load(
	void)
{
	char path[260];
	char *text = (char *)malloc(BOTS_LEARNED_FILE_MAXIMUM);
	long baked = 0, learned = 0;

	bots_route.trained_ticks = bots_route.trained_games = bots_route.learned_facts = 0;
	if (!text)
		return;
	if (bots_learned_path(FALSE, path, sizeof(path)))
		baked = bots_learned_read(path, text, FALSE);
	if (!bots_route.learning_off && bots_learned_path(TRUE, path, sizeof(path)))
		learned = bots_learned_read(path, text, FALSE);
	free(text);
	bots_route.learned_dirty = FALSE;
	bots_route.trained_saved = bots_route.trained_ticks;
	if ((baked || learned) && bots_log_enabled())
		bots_log("bots: %s: %ld links (%ld learned), %d ladders",
			bots_route.map, baked, learned, (int)bots_route.ladder_count);
}

/* the waypoints the files add to the map's own (node lines), before the waypoints are linked: a stock map gets a ported
version's bot nodes (Halo Map Porter's netgame equipment that never spawns) without the map being touched */
static void bots_learned_load_nodes(
	void)
{
	char path[260];
	char *text = (char *)malloc(BOTS_LEARNED_FILE_MAXIMUM);
	short before = bots_route.waypoint_count;
	long baked = 0, learned = 0;

	bots_route.learning_off = FALSE;
	if (!text)
		return;
	text[0] = 0;   /* (a map without a bots.txt: nothing to scan) */
	if (bots_learned_path(FALSE, path, sizeof(path)))
	{
		baked = bots_learned_read(path, text, TRUE);
#if defined(HALO_XBOX_TARGET)
		/* (an Xbox alone: a server always learns, and the bot trainer's servers must) */
		{
			long trained = bots_file_trained_seconds(text);

			bots_route.learning_off = trained >= BOTS_TRAINED_ENOUGH_SECONDS;
			if (bots_route.learning_off && bots_log_enabled())
				bots_log("bots: %s: trained bots.txt (%ld h): not learning", bots_route.map, trained / 3600);
		}
#endif
	}
	if (!bots_route.learning_off && bots_learned_path(TRUE, path, sizeof(path)))
		learned = bots_learned_read(path, text, TRUE);
	free(text);
	if ((baked || learned) && bots_log_enabled())
		bots_log("bots: %s: %d nodes (%ld file, %ld learned)", bots_route.map,
			(int)(bots_route.waypoint_count - before), baked, learned);
}

static void bots_learned_save(
	void)
{
	char path[260];
	char *text;
	long length, lines = 0;
	short from, link, nodes_written;

	if (bots_route.learning_off ||
		(!bots_route.learned_dirty && bots_route.trained_ticks - bots_route.trained_saved < 60 * BOTS_TICKS_PER_SECOND) ||
		!bots_learned_path(TRUE, path, sizeof(path)))
		return;
	bots_route.learned_dirty = FALSE;
	bots_route.trained_saved = bots_route.trained_ticks;
	if (!(text = (char *)malloc(BOTS_LEARNED_FILE_MAXIMUM)))
		return;
	length = halo_linux_snprintf(text, BOTS_LEARNED_FILE_MAXIMUM,
		"# What bots learned on %s (delete to forget). l from to: g walked, b unusable, j jump, J failed, c straight,"
		" v narrow\r\n"
		"trained %ld %ld %ld\r\n",
		bots_route.map, bots_route.trained_ticks / BOTS_TICKS_PER_SECOND, bots_route.trained_games,
		bots_route.learned_facts);
	/* (every waypoint, the map's own and its bot nodes: a copy of this file as another version's bots.txt brings them) */
	for (from = 0; from < bots_route.waypoint_count && length > 0 && length < BOTS_LEARNED_FILE_MAXIMUM - 128; from++)
	{
		length += halo_linux_snprintf(text + length, BOTS_LEARNED_FILE_MAXIMUM - length, "node %.2f %.2f %.2f\r\n",
			bots_route.waypoints[from].point.x, bots_route.waypoints[from].point.y, bots_route.waypoints[from].point.z);
	}
	nodes_written = from;
	for (from = 0; from < bots_route.waypoint_count && length > 0; from++)
	{
		struct bots_waypoint const *waypoint = &bots_route.waypoints[from];

		for (link = 0; link < waypoint->link_count; link++)
		{
			short to = waypoint->links[link];
			boolean bad = !waypoint->link_good[link] && waypoint->link_failures[link] >= BOTS_LINK_FAILURES_UNUSABLE;

			if (TEST_FLAG(waypoint->teleport_links, link) || !(waypoint->link_good[link] || bad ||
				TEST_FLAG(waypoint->jump_links | waypoint->climb_links, link) || waypoint->vehicle_bad[link]) ||
				from >= nodes_written || to >= nodes_written)
				continue;
			if (length >= BOTS_LEARNED_FILE_MAXIMUM - 128)
				break;
			length += halo_linux_snprintf(text + length, BOTS_LEARNED_FILE_MAXIMUM - length,
				"l %d %d%s%s%s%s", (int)from, (int)to, waypoint->link_good[link] ? " g" : "", bad ? " b" : "",
				TEST_FLAG(waypoint->jump_links, link) ? " j" : "", TEST_FLAG(waypoint->jump_failed, link) ? " J" : "");
			if (TEST_FLAG(waypoint->climb_links, link))
				length += halo_linux_snprintf(text + length, BOTS_LEARNED_FILE_MAXIMUM - length, " c");
			if (waypoint->vehicle_bad[link])
				length += halo_linux_snprintf(text + length, BOTS_LEARNED_FILE_MAXIMUM - length, " v%x",
					(unsigned)waypoint->vehicle_bad[link]);
			length += halo_linux_snprintf(text + length, BOTS_LEARNED_FILE_MAXIMUM - length, "\r\n");
			lines++;
		}
	}
	for (link = 0; link < bots_route.ladder_count && length > 0 && length < BOTS_LEARNED_FILE_MAXIMUM - 128; link++)
	{
		real_point3d const *foot = &bots_route.ladders[link].foot;
		struct bots_waypoint const *top = &bots_route.waypoints[bots_route.ladders[link].to];

		length += halo_linux_snprintf(text + length, BOTS_LEARNED_FILE_MAXIMUM - length,
			"ladder %.2f %.2f %.2f %.2f %.2f %.2f %.3f %.3f\r\n", foot->x, foot->y, foot->z,
			top->point.x, top->point.y, top->point.z, bots_route.ladders[link].i, bots_route.ladders[link].j);
		lines++;
	}
	if (length > 0 && !oxbox_write_data_file(path, text, (unsigned long)length) && bots_log_enabled())
		bots_log("bots: couldn't write %s", path);
	else if (bots_log_enabled())
		bots_log("bots: %ld learned links of %s saved in %s", lines, bots_route.map, path);
	free(text);
}

#define BOTS_START_HOLD_TICKS (3 * BOTS_TICKS_PER_SECOND)            /* (v1.291) no attack in a match's first 3 s */
#define BOTS_START_HOLD_SPREAD_TICKS (2 * BOTS_TICKS_PER_SECOND)     /* ... and up to 2 s more, each bot its own */

static void bots_brain_reset(
	struct bots_brain *brain,
	long unit_index)
{
	short index;

	/* (a bot gone in the middle of a jump over a gap, most likely fallen into it: that jump doesn't work) */
	if (brain->gap_hop && brain->from_waypoint != NONE && brain->from_waypoint < bots_route.waypoint_count &&
		brain->route_position < brain->route_count)
	{
		short link = bots_link_index(brain->from_waypoint, brain->route[brain->route_position]);

		if (link != NONE)
			bots_gap_failed(brain->from_waypoint, link);
	}
	csmemset(brain, 0, sizeof(*brain));
	brain->unit_index = unit_index;
	brain->destination = NONE;
	brain->from_waypoint = NONE;
	brain->near_hop = brain->passed_to = NONE;
	brain->hot_waypoint = brain->patrol_center = brain->hunt_place = NONE;
	for (index = 0; index < BOTS_AVOID_MAXIMUM; index++)
		brain->avoid[index] = NONE;
	brain->hop_closest = REAL_MAX;
	brain->yaw = -1.f;
	brain->arrival_time = game_time_get();
	/* (v1.230) a new unit: a vehicle at once, if one's worth it (its last time out was 0 = the game's start: none for
	the game's first 10 seconds, the time a game's bots stand by their base's vehicles) */
	brain->spawn_time = game_time_get();
	brain->vehicle_left_time = brain->spawn_time - 60 * BOTS_TICKS_PER_SECOND;
	/* (v1.291, Llama) its first attack (a shot, a grenade, a melee) no sooner than 3 to 5 seconds into the match, each
	bot its own moment: bots spawn before people have finished loading and gunned them down, all opening fire at once
	(the intro's stutter). Game time counts from the map's load; a bot spawning later is already past it */
	brain->attack_time = BOTS_START_HOLD_TICKS + (long)(bots_random() % (BOTS_START_HOLD_SPREAD_TICKS + 1));
	brain->target = NONE;
	brain->target_unit = NONE;
	brain->wanted_weapon = NONE;
	brain->pickup_object = NONE;
	brain->pickup_failed_object = NONE;
	brain->strafe_sign = 1.f;
	brain->goal_object = NONE;
	brain->goal_hunt_unit = NONE;
	brain->crew_unit = brain->crew_left_unit = NONE;
	brain->sprayer = (bots_random() % 3) == 0;
	brain->goal_waypoint = NONE;
	brain->item_object = NONE;
	brain->vehicle_object = NONE;
	brain->zoom = NONE;
}

static void bots_stuck_log_write(
	void);

static boolean bots_avoided(
	struct bots_brain const *brain,
	short waypoint,
	long now)
{
	short index;

	for (index = 0; index < BOTS_AVOID_MAXIMUM; index++)
	{
		if (brain->avoid[index] == waypoint && now < brain->avoid_until[index])
			return TRUE;
	}
	return FALSE;
}

static void bots_avoid(
	struct bots_brain *brain,
	short waypoint,
	long now)
{
	if (waypoint == NONE)
		return;
	brain->avoid[brain->avoid_next] = waypoint;
	brain->avoid_until[brain->avoid_next] = now + BOTS_AVOID_TICKS;
	brain->avoid_next = (short)((brain->avoid_next + 1) % BOTS_AVOID_MAXIMUM);
}

#if defined(HALO_XBOX_TARGET)
#define BOTS_HOT_COUNT(statement)
#else
#define BOTS_HOT_COUNT(statement) statement
#endif

/* (v1.278) a fight at a point: the one remembered near it again, else a new one in place of the oldest */
static void bots_fight_note(
	real_point3d const *point,
	long now)
{
	short index;

	for (index = 0; index < BOTS_FIGHT_MAXIMUM; index++)
	{
		long age = now - bots_route.fights[index].time;

		if (age >= 0 && age < BOTS_FIGHT_TICKS && bots_distance3d(point, &bots_route.fights[index].point) < BOTS_FIGHT_MERGE)
		{
			bots_route.fights[index].time = now;
			return;
		}
	}
	bots_route.fights[bots_route.fight_next].point = *point;
	bots_route.fights[bots_route.fight_next].time = now;
	bots_route.fight_next = (short)((bots_route.fight_next + 1) % BOTS_FIGHT_MAXIMUM);
}

/* (v1.278) a new map or game: no fights, nobody alive yet */
static void bots_fights_forget(
	void)
{
	short index;

	for (index = 0; index < BOTS_FIGHT_MAXIMUM; index++)
		bots_route.fights[index].time = -2 * BOTS_FIGHT_TICKS;
	bots_route.team_spawn_count[0] = bots_route.team_spawn_count[1] = 0;
#if !defined(HALO_XBOX_TARGET)
	for (index = 0; index < BOTS_PLAYERS; index++)
		bots_route.lives[index].alive = FALSE;
#endif
}

#if !defined(HALO_XBOX_TARGET)

/* (v1.278) which tenth of the way from flag base 0 to flag base 1 a point is in (0-9, clamped); NONE: no two bases */
static short bots_tenth(
	real_point3d const *point)
{
	real_point3d const *base = bots_route.ctf_base;
	real i = base[1].x - base[0].x, j = base[1].y - base[0].y;
	real length2 = i * i + j * j;
	long tenth;

	if (!bots_route.ctf_base_valid[0] || !bots_route.ctf_base_valid[1] || length2 < 1.f)
		return NONE;
	tenth = (long)(10.f * ((point->x - base[0].x) * i + (point->y - base[0].y) * j) / length2);
	return (short)(tenth < 0 ? 0 : tenth > 9 ? 9 : tenth);
}

/* (v1.278, once a tick, a server's) players dying: a fight where each fell; and the report's counts */
static void bots_fights_tick(
	long now)
{
	long index;

	for (index = 0; index < BOTS_PLAYERS; index++)
	{
		struct player_datum *player = bots_player_at(index);
		struct object_datum *object = player && player->unit_index != NONE ?
			(struct object_datum *)object_try_and_get(player->unit_index) : NULL;
		boolean alive = object && !TEST_FLAG(object->object.damage_flags, _object_dead_bit);
		real_point3d *point = &bots_route.lives[index].point;
		short tenth;

		if (alive)
		{
			object_get_origin(player->unit_index, point);
			if (network_player_is_bot(&player->network_player_data))
			{
				struct bots_brain const *brain = &bots_brains[index];

				if ((tenth = bots_tenth(point)) != NONE)
					bots_route.spread_bots[tenth]++;
				if (brain->goal_reason == _bots_reason_roam)
				{
					bots_route.hold_ticks++;
					if (bots_distance2d(point, &brain->goal_point) > brain->goal_radius)
						bots_route.hold_outside++;
				}
			}
		}
		else if (bots_route.lives[index].alive)
		{
			bots_fight_note(point, now);
			if ((tenth = bots_tenth(point)) != NONE)
				bots_route.spread_deaths[tenth]++;
		}
		bots_route.lives[index].alive = alive;
	}
}
#endif

/* the route layer for this map and game: built for a new map, its visits
forgotten for a new game */
static void bots_route_update(
	void)
{
	char const *map = network_game_current_map_name();
	long now = game_time_get();
	long index;

	if (!map)
		map = "";
	/* (v1.227: the training's time, ticks with a bot acting on this map: this runs once a tick while one does) */
	if (!csstrncmp(map, bots_route.map, sizeof(bots_route.map) - 1) && now >= bots_route.game_time &&
		now - bots_route.game_time <= BOTS_TICKS_PER_SECOND)
	{
		bots_route.trained_ticks += now - bots_route.game_time;
	}
	/* (a new map; or, training (server.bot_training), a new game on it: the network made again from the files, so
	a training run's other servers' learning, merged into the map's bots.txt as it goes (server_train.c), comes in) */
	if (csstrncmp(map, bots_route.map, sizeof(bots_route.map) - 1) ||
		(server_mode_bot_training() && now < bots_route.game_time && bots_route.map[0]))
	{
		if (bots_route.stuck_log_dirty)
			bots_stuck_log_write();
		bots_learned_save();
		for (index = 0; index < BOTS_PLAYERS; index++)
			bots_brains[index].gap_hop = FALSE;
		bots_route_build(map);
		bots_learned_load();
		bots_route.trained_games++;
		/* (the map's own ladders, after the files' ladder lines, which say better) */
		if (bots_route_add_found_ladders() && bots_log_enabled())
			bots_log("bots: %s: %d ladders found, %d climbed", bots_route.map,
				(int)bots_route.found_ladder_count, (int)bots_route.ladder_count);
		bots_route.game_time = now;
		for (index = 0; index < BOTS_PLAYERS; index++)
			bots_brain_reset(&bots_brains[index], NONE);
		bots_fights_forget();
	}
	else if (now < bots_route.game_time)
	{
		bots_fights_forget();
		bots_learned_save();
		bots_route.trained_games++;
		for (index = 0; index < BOTS_PLAYERS; index++)
			bots_brains[index].gap_hop = FALSE;
		for (index = 0; index < bots_route.waypoint_count; index++)
		{
			bots_route.waypoints[index].last_visit_time = -100000;
			bots_route.waypoints[index].visited = FALSE;
			bots_route.waypoints[index].explore_failures = 0;
		}
		for (index = 0; index < BOTS_PLAYERS; index++)
			bots_brain_reset(&bots_brains[index], NONE);
	}
	bots_route.game_time = now;
	if (game_engine_running() && game_engine_get_variant() && game_engine_get_variant()->game_engine_index == game_engine_slayer)
		bots_places_update(now);
	/* (and every 3 minutes of a game while it changed: a long game, the bot trainer's, or a console switched off) */
	if (now < bots_route.learned_save_time)
		bots_route.learned_save_time = now;
	if (BOTS_LEARNED_SAVE_IN_PLAY &&
		(bots_route.learned_dirty || bots_route.trained_ticks - bots_route.trained_saved >= 60 * BOTS_TICKS_PER_SECOND) &&
		now - bots_route.learned_save_time >= BOTS_LEARNED_SAVE_SECONDS * BOTS_TICKS_PER_SECOND)
	{
		bots_learned_save();
		bots_route.learned_save_time = now;
	}
	if (now - bots_route.forgive_time >= BOTS_FORGIVE_TICKS || now < bots_route.forgive_time)
	{
		/* (a link walked before that failed while bots crowded it gets another chance; one never walked, a third
		as often) */
		bots_route.forgive_time = now;
		bots_route.forgive_count++;
		for (index = 0; index < bots_route.waypoint_count; index++)
		{
			struct bots_waypoint *waypoint = &bots_route.waypoints[index];
			short link;

			for (link = 0; link < waypoint->link_count; link++)
			{
				if (waypoint->link_failures[link] && (waypoint->link_good[link] || !(bots_route.forgive_count % 3)))
					waypoint->link_failures[link]--;
			}
		}
	}
#if !defined(HALO_XBOX_TARGET)
	bots_fights_tick(now);
#endif
}

/* a jump over a gap that didn't make it: never tried as a jump again (on this console: bots_learned_save) */
static void bots_gap_failed(
	short from,
	short link)
{
	struct bots_waypoint *waypoint = &bots_route.waypoints[from];

	if (!TEST_FLAG(waypoint->jump_links, link) || TEST_FLAG(waypoint->jump_failed, link))
		return;
	waypoint->jump_failed |= (byte)FLAG(link);
	waypoint->link_failures[link] = BOTS_LINK_FAILURES_CERTAIN;
	bots_learned_fact();
	if (bots_log_enabled())
		bots_log("bots: jump %d->%d failed: not again", (int)from, (int)waypoint->links[link]);
}

/* a driver stuck on a link: once, noted; twice, that kind of vehicle routes around it from now on */
static void bots_link_vehicle_failed(
	short from,
	short link,
	short vehicle_type)
{
	struct bots_waypoint *waypoint = &bots_route.waypoints[from];

	if (vehicle_type < 0 || vehicle_type >= 8)
		return;
	if (!TEST_FLAG(waypoint->vehicle_once[link], vehicle_type))
	{
		waypoint->vehicle_once[link] |= (byte)FLAG(vehicle_type);
		return;
	}
	if (TEST_FLAG(waypoint->vehicle_bad[link], vehicle_type))
		return;
	waypoint->vehicle_bad[link] |= (byte)FLAG(vehicle_type);
	bots_route.vehicle_links_learned++;
	bots_learned_fact();
	if (bots_log_enabled())
		bots_log("bots: vehicle type %d misfits %d->%d", (int)vehicle_type,
			(int)from, (int)waypoint->links[link]);
}

/* a link a walker couldn't walk (no path, or a ledge): a gap a biped can jump? Straight from one waypoint to the other,
level or down a little, with ground on both sides, one stretch of nothing in between no longer than a running jump
clears, and nothing in the way at chest height. Then it's a jump link: walked straight, jumping at the edge */
#define BOTS_GAP_LINK_MAXIMUM 8.f           /* the waypoints this far apart at most */
#define BOTS_GAP_MAXIMUM 1.6f               /* the gap itself at most (a running jump clears about 2) */
#define BOTS_GAP_RISE_MAXIMUM 0.4f          /* the far side this much higher at most */
#define BOTS_GAP_DROP_MAXIMUM 2.5f          /* ... this much lower at most */
static void bots_gap_check(
	short from,
	short link)
{
	struct bots_waypoint *waypoint = &bots_route.waypoints[from];
	real_point3d const *a = &waypoint->point;
	real_point3d const *b = &bots_route.waypoints[waypoint->links[link]].point;
	real distance = bots_distance2d(a, b), rise = b->z - a->z, step, gap = 0.f, longest = 0.f;
	boolean ground_before = FALSE, ground_after = FALSE;
	short count, k;

	if (TEST_FLAG(waypoint->jump_links | waypoint->jump_failed | waypoint->teleport_links, link) ||
		distance < 1.f || distance > BOTS_GAP_LINK_MAXIMUM || rise > BOTS_GAP_RISE_MAXIMUM || rise < -BOTS_GAP_DROP_MAXIMUM)
		return;
	count = (short)(distance / 0.25f);
	step = distance / (real)count;
	for (k = 1; k < count; k++)
	{
		real t = (real)k / (real)count;
		real_point3d feet;
		real height;

		feet.x = a->x + (b->x - a->x) * t;
		feet.y = a->y + (b->y - a->y) * t;
		feet.z = a->z + rise * t;
		if (bots_height_at(&feet, 0.f, 0.f, 0.6f, -1.5f, NONE, &height))
		{
			if (height > 0.45f)
				return;                    /* (a step up or a wall on the way: not a gap to jump) */
			if (gap > 0.f)
				ground_after = TRUE;
			else
				ground_before = TRUE;
			if (gap > longest)
				longest = gap;
			gap = 0.f;
		}
		else
		{
			if (ground_after)
				return;                    /* (a second gap) */
			gap += step;
		}
	}
	if (gap > longest)
		longest = gap;
	if (!ground_before || longest < 0.3f || longest > BOTS_GAP_MAXIMUM)
		return;
	{
		real_point3d chest = *a;
		real_vector3d vector;

		chest.z += 0.8f;
		vector.i = b->x - a->x;
		vector.j = b->y - a->y;
		vector.k = rise;
		if (bots_ray(&chest, &vector, NONE, NULL) < 1.f)
			return;
	}
	waypoint->jump_links |= (byte)FLAG(link);
	waypoint->link_failures[link] = 0;
	bots_route.gap_links_found++;
	bots_learned_fact();
	if (bots_log_enabled())
		bots_log("bots: gap %.1f %d->%d: a jump link", longest, (int)from,
			(int)waypoint->links[link]);
}

static void bots_learned_save(void);
static void bots_learned_load(void);

/* something learned: the file is written again (and the training's count grows) */
static void bots_learned_fact(
	void)
{
	bots_route.learned_dirty = TRUE;
	bots_route.learned_facts++;
}
static void bots_learned_load_nodes(void);

static void bots_link_result(
	short from,
	short to,
	boolean walked,
	boolean certain)
{
	short index;

	if (from == NONE || to == NONE || (index = bots_link_index(from, to)) == NONE)
		return;
	if (walked)
	{
		if (!bots_route.waypoints[from].link_good[index])
			bots_learned_fact();
		bots_route.waypoints[from].link_good[index] = TRUE;
		bots_route.waypoints[from].link_failures[index] = 0;
	}
	else if (certain)
	{
		/* (no path, or a ledge: no crowd made that one fail; it takes a few rounds of forgiving) */
		if (bots_route.waypoints[from].link_failures[index] < BOTS_LINK_FAILURES_CERTAIN)
			bots_route.waypoints[from].link_failures[index] = BOTS_LINK_FAILURES_CERTAIN;
	}
	else if (bots_route.waypoints[from].link_failures[index] < 255)
	{
		bots_route.waypoints[from].link_failures[index]++;
	}
}

/* the search's queue: a binary heap of waypoints, the smallest cost (bots_heap_cost: the search's) first, each waypoint in
it once, moved up when its cost drops (v1.85: one entry a waypoint, bots_scratch.heap; up to v1.84 a waypoint could be in
it once a link, a static array of 33 KB) */
struct bots_queued { real cost; short node; };
static real const *bots_heap_cost;

static void bots_heap_place(short at, short node)
{
	bots_scratch.heap[at] = node;
	bots_scratch.heap_at[node] = at;
}

static void bots_queue_push(real cost, short node)
{
	short at = bots_scratch.heap_at[node];

	(void)cost;
	if (at == NONE)
		at = bots_scratch.heap_count++;
	while (at > 0 && bots_heap_cost[bots_scratch.heap[(at - 1) / 2]] > bots_heap_cost[node])
	{
		bots_heap_place(at, bots_scratch.heap[(at - 1) / 2]);
		at = (short)((at - 1) / 2);
	}
	bots_heap_place(at, node);
}

static struct bots_queued bots_queue_pop(void)
{
	struct bots_queued top;
	short last = bots_scratch.heap[--bots_scratch.heap_count];
	short at = 0;

	top.node = bots_scratch.heap[0];
	top.cost = bots_heap_cost[top.node];
	bots_scratch.heap_at[top.node] = NONE;
	if (!bots_scratch.heap_count)
		return top;
	for (;;)
	{
		short child = (short)(2 * at + 1);

		if (child >= bots_scratch.heap_count)
			break;
		if (child + 1 < bots_scratch.heap_count &&
			bots_heap_cost[bots_scratch.heap[child + 1]] < bots_heap_cost[bots_scratch.heap[child]])
			child++;
		if (bots_heap_cost[bots_scratch.heap[child]] >= bots_heap_cost[last])
			break;
		bots_heap_place(at, bots_scratch.heap[child]);
		at = child;
	}
	bots_heap_place(at, last);
	return top;
}

/* how far every waypoint is from where the bot is, over the usable links (Dijkstra, from its 3 nearest
waypoints): cost REAL_MAX for one it can't reach, and each one's previous on the way */
static short bots_explore(
	struct bots_brain const *brain,
	real_point3d const *position,
	long now,
	real *cost,
	short *previous)
{
	short at = NONE;
	byte *done = bots_scratch.done;
	short starts[3] = { NONE, NONE, NONE };
	real start_costs[3] = { REAL_MAX, REAL_MAX, REAL_MAX };
	short count = bots_route.waypoint_count;
	short index;

	for (index = 0; index < count; index++)
	{
		real distance;
		short slot;

		cost[index] = REAL_MAX;
		previous[index] = NONE;
		done[index] = FALSE;
		bots_scratch.heap_at[index] = NONE;
		if (bots_avoided(brain, index, now))
			continue;
		if (bots_distance2d(position, &bots_route.waypoints[index].point) < BOTS_ARRIVAL_DISTANCE &&
			(real)fabs(position->z - bots_route.waypoints[index].point.z) < 1.5f)
		{
			at = index;
		}
		distance = bots_weighted_distance(position, &bots_route.waypoints[index].point);
		/* (another floor's comes after this floor's) */
		if ((real)fabs(position->z - bots_route.waypoints[index].point.z) > 1.5f)
			distance += 100.f;
		for (slot = 0; slot < 3; slot++)
		{
			if (distance < start_costs[slot])
			{
				short move;

				for (move = 2; move > slot; move--)
				{
					starts[move] = starts[move - 1];
					start_costs[move] = start_costs[move - 1];
				}
				starts[slot] = index;
				start_costs[slot] = distance;
				break;
			}
		}
	}
	bots_scratch.heap_count = 0;
	bots_heap_cost = cost;
	if (at != NONE)
	{
		/* (on a waypoint: from it alone, so its links count what happens on the way) */
		cost[at] = 0.f;
		bots_queue_push(0.f, at);
	}
	else
	{
		for (index = 0; index < 3; index++)
		{
			if (starts[index] != NONE && start_costs[index] < cost[starts[index]])
			{
				cost[starts[index]] = start_costs[index];
				bots_queue_push(start_costs[index], starts[index]);
			}
		}
	}
	while (bots_scratch.heap_count)
	{
		struct bots_queued next = bots_queue_pop();
		real best_cost = next.cost;
		struct bots_waypoint const *waypoint;
		short node = next.node;
		short link;

		if (done[node] || best_cost > cost[node])
			continue;
		done[node] = TRUE;
		waypoint = &bots_route.waypoints[node];
		for (link = 0; link < waypoint->link_count; link++)
		{
			short to = waypoint->links[link];
			real link_cost;

			if (waypoint->link_failures[link] >= BOTS_LINK_FAILURES_UNUSABLE || done[to])
				continue;
#if defined(OXBOX_BOT_TUNING)
			/* (OXBOX_BOT_TUNING) a vehicle doesn't go through a teleporter (the game sends only players): its
			driver's routes leave out the teleporters' links, and onto any way in, where it only hits the pad */
			if (brain->driving && (TEST_FLAG(waypoint->teleport_links, link) || bots_route.waypoints[to].teleport_source))
				continue;
#endif
			/* (a driver: not a link its kind of vehicle got stuck on twice, nor a gap to jump) */
			if (brain->driving && !brain->flying && brain->vehicle_type >= 0 && brain->vehicle_type < 8 &&
				(TEST_FLAG(waypoint->vehicle_bad[link], brain->vehicle_type) ||
				TEST_FLAG(waypoint->jump_links | waypoint->climb_links, link)))
				continue;
			/* (a walker: a gap whose jump failed is as good as no link) */
			if (!brain->driving && TEST_FLAG(waypoint->jump_links, link) && TEST_FLAG(waypoint->jump_failed, link))
				continue;
			link_cost = TEST_FLAG(waypoint->teleport_links, link) ? 1.f :
				bots_distance3d(&waypoint->point, &bots_route.waypoints[to].point);
			if (!waypoint->link_good[link])
				link_cost *= 1.25f;
			if (waypoint->link_failures[link])
				link_cost *= 3.f;
			if (best_cost + link_cost < cost[to])
			{
				cost[to] = best_cost + link_cost;
				previous[to] = node;
				bots_queue_push(cost[to], to);
			}
		}
	}
	return at;
}

/* (v1.278) a Slayer bot's next hot spot to hold. The map's middle mostly: between where the two teams spawn (team
games), else between the flag bases. In a team game, 3 times in 10, the enemy's spawns; and 1 in 4 (3 in 10 in a free
for all), a fight remembered (the newer and nearer, the likelier: fights gather where players spawn). FALSE: none */
static boolean bots_hot_point(
	struct bots_brain const *brain,
	real_point3d const *position,
	long now,
	real_point3d *target)
{
	long team = bots_unit_team(brain->unit_index);
	boolean teams = game_engine_get_variant()->universal_variant.teams;
	boolean spawns = teams && bots_route.team_spawn_count[0] && bots_route.team_spawn_count[1];
	real_point3d const *ends = spawns ? bots_route.team_spawn : bots_route.ctf_base;
	boolean middle = spawns || (bots_route.ctf_base_valid[0] && bots_route.ctf_base_valid[1]);
	real weights[BOTS_FIGHT_MAXIMUM];
	real total = 0.f;
	unsigned long roll = bots_random() % 20;
	short index;

	for (index = 0; index < BOTS_FIGHT_MAXIMUM; index++)
	{
		long age = now - bots_route.fights[index].time;

		weights[index] = age >= 0 && age < BOTS_FIGHT_TICKS ? (real)(BOTS_FIGHT_TICKS - age) /
			(1.f + bots_distance2d(position, &bots_route.fights[index].point) / 20.f) : 0.f;
		total += weights[index];
	}
	if (total > 0.f && (roll < (teams ? 5UL : 6UL) || !middle))
	{
		real choice = total * (real)(bots_random() % 1024) / 1024.f;
		short chosen = NONE;

		for (index = 0; index < BOTS_FIGHT_MAXIMUM; index++)
		{
			if (weights[index] > 0.f)
			{
				chosen = index;
				if ((choice -= weights[index]) < 0.f)
					break;
			}
		}
		*target = bots_route.fights[chosen].point;
		BOTS_HOT_COUNT(bots_route.hot_trips[0]++;)
		return TRUE;
	}
	if (!middle)
		return FALSE;
	if (spawns && team >= 0 && team < 2 && roll >= 14)
	{
		*target = bots_route.team_spawn[1 - team];
		BOTS_HOT_COUNT(bots_route.hot_trips[2]++;)
		return TRUE;
	}
	target->x = 0.5f * (ends[0].x + ends[1].x);
	target->y = 0.5f * (ends[0].y + ends[1].y);
	target->z = 0.5f * (ends[0].z + ends[1].z);
	BOTS_HOT_COUNT(bots_route.hot_trips[1]++;)
	return TRUE;
}

/* ---------- (v1.325) Slayer's places, a team's area, hunting

Llama (2026-12-22): in Slayer and Team Slayer a player runs a circuit round an area, to control a power weapon or a
powerup, or just the area, covering its ways in and out; in free for all a player keeps pushing, a loop through the
map's big places, hunting. The v1.278 hot spots were points between the teams' spawns, often inside a rock or a wall:
a bot got to the waypoint nearest one, no nearer, wandered off and came back, for as long as it held the spot.

Places: the spots of power items (a weapon scoring half again the best a bot spawns with, an overshield, camouflage),
noted when seen lying there, the flag bases and the middle between them, and, when that makes fewer than 4, waypoints
spread over the map; each is a waypoint, so a bot can get there. A team's area: one of them (a power item's three
times as likely), or a fight of the last 15 seconds, held 60 to 100 seconds. Two in three of a team's bots hold it,
walking round its waypoints (its ways in first: those with links out of it), a few seconds at each looking out; the
third hunts. Hunting: on to a place it hasn't been lately, ahead of it rather than behind, not too near; a fight of the
last 10 seconds within 50 first */
static short bots_waypoint_near(
	real_point3d const *point)
{
	short best = NONE;
	real best_distance = REAL_MAX;
	short index;

	for (index = 0; index < bots_route.waypoint_count; index++)
	{
		struct bots_waypoint const *waypoint = &bots_route.waypoints[index];
		real distance;

		if (waypoint->teleport_source || !waypoint->link_count)
			continue;
		distance = bots_weighted_distance(point, &waypoint->point);
		if (distance < best_distance)
		{
			best = index;
			best_distance = distance;
		}
	}
	return best;
}

static void bots_place_add(
	real_point3d const *point,
	short kind)
{
	short waypoint = bots_waypoint_near(point);
	short index;

	if (waypoint == NONE)
		return;
	for (index = 0; index < bots_route.place_count; index++)
	{
		if (bots_distance3d(&bots_route.waypoints[bots_route.places[index]].point, &bots_route.waypoints[waypoint].point) < 6.f)
		{
			if (kind == _bots_place_power)
				bots_route.place_kind[index] = _bots_place_power;
			return;
		}
	}
	if (bots_route.place_count < BOTS_PLACE_MAXIMUM)
	{
#if !defined(HALO_XBOX_TARGET)
		if (bots_log_enabled())
			bots_log("bots: a place at (%.1f %.1f %.1f)%s", bots_route.waypoints[waypoint].point.x, bots_route.waypoints[waypoint].point.y,
				bots_route.waypoints[waypoint].point.z, kind == _bots_place_power ? ", a power item's" : "");
#endif
		bots_route.places[bots_route.place_count] = waypoint;
		bots_route.place_kind[bots_route.place_count++] = (byte)kind;
	}
}

/* (every 5 seconds: power items lying about; the rest once a game) */
static void bots_places_update(
	long now)
{
	struct object_iterator iterator;
	real reference = 0.f;
	short index;

	if (now < bots_route.places_time)
	{
		bots_route.place_count = 0;
		bots_route.places_time = 0;
		bots_route.team_area[0] = bots_route.team_area[1] = NONE;
		bots_route.team_area_until[0] = bots_route.team_area_until[1] = 0;
	}
	if (now - bots_route.places_time < 5 * BOTS_TICKS_PER_SECOND && bots_route.place_count)
		return;
	bots_route.places_time = now;
	for (index = 0; index < BOTS_PLAYERS; index++)
	{
		long unit_index = bots_brains[index].unit_index;
		short slot;

		if (unit_index == NONE || !object_try_and_get(unit_index) ||
			!TEST_FLAG(_object_mask_unit, object_get(unit_index)->object.type))
		{
			continue;
		}
		for (slot = 0; slot < MAXIMUM_WEAPONS_PER_UNIT; slot++)
		{
			real score = bots_weapon_score(unit_get(unit_index)->unit.weapon_object_indices[slot], 10.f);

			if (score > reference)
				reference = score;
		}
	}
	object_iterator_new(&iterator, _object_mask_equipment | _object_mask_weapon, 0);
	while (reference > 0.f && object_iterator_next(&iterator))
	{
		struct object_datum *object = object_get(iterator.index);
		boolean power;

		if (object->object.parent_object_index != NONE)
			continue;
		if (object->object.type == _object_type_equipment)
		{
			short type = equipment_definition_get(object->definition_index)->equipment.powerup_type;

			power = type == _equipment_powerup_overshield || type == _equipment_powerup_active_camouflage;
		}
		else
			power = !weapon_is_flag(iterator.index) && bots_weapon_score(iterator.index, 10.f) > 1.5f * reference;
		if (power)
			bots_place_add(&object->object.position, _bots_place_power);
	}
	if (bots_route.ctf_base_valid[0] && bots_route.ctf_base_valid[1])
	{
		real_point3d middle;

		middle.x = 0.5f * (bots_route.ctf_base[0].x + bots_route.ctf_base[1].x);
		middle.y = 0.5f * (bots_route.ctf_base[0].y + bots_route.ctf_base[1].y);
		middle.z = 0.5f * (bots_route.ctf_base[0].z + bots_route.ctf_base[1].z);
		bots_place_add(&bots_route.ctf_base[0], _bots_place_base);
		bots_place_add(&bots_route.ctf_base[1], _bots_place_base + 1);
		bots_place_add(&middle, _bots_place_middle);
	}
	/* (few, the power items seen by now: waypoints spread over the map, each the farthest from those already places) */
	while (bots_route.place_count < 4 && bots_route.waypoint_count && now > 10 * BOTS_TICKS_PER_SECOND)
	{
		short best = NONE;
		real best_distance = 0.f;

		for (index = 0; index < bots_route.waypoint_count; index++)
		{
			real nearest = REAL_MAX;
			short k;

			if (bots_route.waypoints[index].teleport_source || bots_route.waypoints[index].link_count < 2)
				continue;
			for (k = 0; k < bots_route.place_count; k++)
			{
				real distance = bots_weighted_distance(&bots_route.waypoints[index].point,
					&bots_route.waypoints[bots_route.places[k]].point);

				if (distance < nearest)
					nearest = distance;
			}
			if (!bots_route.place_count)
				nearest = bots_distance3d(&bots_route.waypoints[index].point, &bots_route.waypoints[0].point);
			if (nearest > best_distance)
			{
				best = index;
				best_distance = nearest;
			}
		}
		if (best == NONE || best_distance < 10.f)
			break;
		bots_route.places[bots_route.place_count] = best;
		bots_route.place_kind[bots_route.place_count++] = _bots_place_spread;
	}
}

/* a team's area (a waypoint; NONE: none) */
static short bots_team_area(
	long team,
	long now)
{
	real weights[BOTS_PLACE_MAXIMUM + BOTS_FIGHT_MAXIMUM];
	short choices[BOTS_PLACE_MAXIMUM + BOTS_FIGHT_MAXIMUM];
	real total = 0.f, choice;
	short count = 0, index;

	if (team < 0 || team > 1 || !bots_route.place_count)
		return NONE;
	if (now < bots_route.team_area_until[team] && now + 200 * BOTS_TICKS_PER_SECOND > bots_route.team_area_until[team] &&
		bots_route.team_area[team] != NONE)
	{
		return bots_route.team_area[team];
	}
	for (index = 0; index < bots_route.place_count; index++)
	{
		/* (a power item's spot, the middle: what's fought over; the enemy's base now and then; its own seldom (where it
		comes back to life: holding it is camping)) */
		short kind = bots_route.place_kind[index];

		choices[count] = bots_route.places[index];
		weights[count] = kind == _bots_place_power ? 3.f : kind == _bots_place_middle ? 2.f :
			kind == _bots_place_base + team ? 0.25f : kind == _bots_place_base + 1 - team ? 0.75f : 0.5f;
		total += weights[count++];
	}
	for (index = 0; index < BOTS_FIGHT_MAXIMUM; index++)
	{
		long age = now - bots_route.fights[index].time;
		short waypoint;

		if (age < 0 || age > 15 * BOTS_TICKS_PER_SECOND || (waypoint = bots_waypoint_near(&bots_route.fights[index].point)) == NONE)
			continue;
		choices[count] = waypoint;
		weights[count] = 1.f;
		total += weights[count++];
	}
	choice = total * (real)(bots_random() % 1024) / 1024.f;
	for (index = 0; index < count - 1 && (choice -= weights[index]) >= 0.f; index++)
		;
	bots_route.team_area[team] = choices[index];
#if !defined(HALO_XBOX_TARGET)
	if (bots_log_enabled())
		bots_log("bots: team %ld holds the area at (%.1f %.1f %.1f)", team, bots_route.waypoints[choices[index]].point.x,
			bots_route.waypoints[choices[index]].point.y, bots_route.waypoints[choices[index]].point.z);
#endif
	bots_route.team_area_until[team] = now + 60 * BOTS_TICKS_PER_SECOND + (long)(bots_random() % (40 * BOTS_TICKS_PER_SECOND));
	return choices[index];
}

/* hunting: the next place (a waypoint; NONE: none) */
static short bots_hunt_next(
	struct bots_brain *brain,
	real_point3d const *position,
	long now)
{
	real best_score = 0.f;
	short best = NONE, index;
	real ahead_i = 0.f, ahead_j = 0.f;

	for (index = 0; index < BOTS_FIGHT_MAXIMUM; index++)
	{
		long age = now - bots_route.fights[index].time;

		if (age >= 0 && age < 10 * BOTS_TICKS_PER_SECOND && bots_distance2d(position, &bots_route.fights[index].point) < 50.f &&
			bots_distance2d(position, &bots_route.fights[index].point) > 8.f)
		{
			return bots_waypoint_near(&bots_route.fights[index].point);
		}
	}
	if (brain->hunt_place != NONE)
	{
		ahead_i = bots_route.waypoints[brain->hunt_place].point.x - brain->hot_point.x;
		ahead_j = bots_route.waypoints[brain->hunt_place].point.y - brain->hot_point.y;
	}
	if ((brain->hunt_been & ((1 << bots_route.place_count) - 1)) == (1 << bots_route.place_count) - 1)
		brain->hunt_been = 0;
	for (index = 0; index < bots_route.place_count; index++)
	{
		real_point3d const *point = &bots_route.waypoints[bots_route.places[index]].point;
		real distance = bots_distance2d(position, point);
		real score = (bots_route.place_kind[index] == _bots_place_power ? 2.f : 1.f) * (1.f + (real)(bots_random() % 100) / 100.f);

		if ((brain->hunt_been & (1 << index)) || distance < 8.f)
			continue;
		if ((point->x - position->x) * ahead_i + (point->y - position->y) * ahead_j < 0.f)
			score *= 0.4f;
		if (distance > 70.f)
			score *= 0.5f;
		if (score > best_score)
		{
			best = index;
			best_score = score;
		}
	}
	if (best == NONE)
		return NONE;
	brain->hunt_been |= (unsigned short)(1 << best);
	return bots_route.places[best];
}

/* holding a team's area: round its posts (bots_goal_walk). TRUE: walking or standing as it says; FALSE: the route's
to the post; -1: not within the area yet */
static short bots_patrol(
	struct bots_brain *brain,
	real_point3d const *position,
	real distance,
	real rise,
	long now)
{
	short post;
	real_point3d const *at;
	real to, di, dj;

	if (distance < brain->goal_radius && rise < 2.f)
		brain->patrol_on = TRUE;
	else if (distance > brain->goal_radius + 4.f || rise > 3.f)
		brain->patrol_on = FALSE;
	if (!brain->patrol_on)
		return -1;
	if (brain->patrol_center != brain->hot_waypoint)
	{
		/* (its posts: the waypoints within it with the most links out of it, in their order round it) */
		real_point3d const *center = &bots_route.waypoints[brain->hot_waypoint].point;
		short scores[BOTS_PATROL_POSTS];
		real angles[BOTS_PATROL_POSTS];
		short index, k, count = 0;

		brain->patrol_center = brain->hot_waypoint;
		for (index = 0; index < bots_route.waypoint_count; index++)
		{
			struct bots_waypoint const *waypoint = &bots_route.waypoints[index];
			short out = 0, link;

			if (waypoint->teleport_source || !waypoint->link_count || bots_distance2d(center, &waypoint->point) > brain->goal_radius ||
				(real)fabs(center->z - waypoint->point.z) > 2.5f)
			{
				continue;
			}
			for (link = 0; link < waypoint->link_count; link++)
				if (bots_distance2d(center, &bots_route.waypoints[waypoint->links[link]].point) > brain->goal_radius)
					out++;
			if (index == brain->hot_waypoint)
				out++;
			for (k = count; k > 0 && scores[k - 1] < out; k--)
			{
				if (k < BOTS_PATROL_POSTS)
				{
					scores[k] = scores[k - 1];
					brain->patrol_posts[k] = brain->patrol_posts[k - 1];
				}
			}
			if (k < BOTS_PATROL_POSTS)
			{
				scores[k] = out;
				brain->patrol_posts[k] = index;
				if (count < BOTS_PATROL_POSTS)
					count++;
			}
		}
		for (index = 0; index < count; index++)
			angles[index] = (real)atan2(bots_route.waypoints[brain->patrol_posts[index]].point.y - center->y,
				bots_route.waypoints[brain->patrol_posts[index]].point.x - center->x);
		for (index = 1; index < count; index++)
		{
			for (k = index; k > 0 && angles[k - 1] > angles[k]; k--)
			{
				real angle = angles[k];
				short swap = brain->patrol_posts[k];

				angles[k] = angles[k - 1];
				angles[k - 1] = angle;
				brain->patrol_posts[k] = brain->patrol_posts[k - 1];
				brain->patrol_posts[k - 1] = swap;
			}
		}
		if (!count)
			brain->patrol_posts[count++] = brain->hot_waypoint;
		brain->patrol_count = count;
		brain->patrol_step = (bots_random() & 1) ? 1 : -1;
		brain->patrol_until = 0;
		/* (the nearest first) */
		brain->patrol_next = 0;
		for (index = 1; index < count; index++)
			if (bots_distance2d(position, &bots_route.waypoints[brain->patrol_posts[index]].point) <
				bots_distance2d(position, &bots_route.waypoints[brain->patrol_posts[brain->patrol_next]].point))
			{
				brain->patrol_next = index;
			}
	}
	post = brain->patrol_posts[brain->patrol_next];
	at = &bots_route.waypoints[post].point;
	to = bots_distance2d(position, at);
	if (brain->patrol_until ||
		(to < 1.2f && (real)fabs(at->z - position->z) < 1.5f) || bots_avoided(brain, post, now))
	{
		if (!brain->patrol_until && !bots_avoided(brain, post, now))
			brain->patrol_until = now + 3 * BOTS_TICKS_PER_SECOND / 2 + (long)(bots_random() % (2 * BOTS_TICKS_PER_SECOND));
		if (now < brain->patrol_until)
		{
			/* (there: looking out of the area, a slow sweep either side) */
			real_point3d const *center = &bots_route.waypoints[brain->hot_waypoint].point;
			real sweep = (real)sin((real)(now % (6 * BOTS_TICKS_PER_SECOND)) * 2.f * BOTS_PI / (6.f * BOTS_TICKS_PER_SECOND));

			brain->walk_yaw = (post == brain->hot_waypoint ? (real)(brain->patrol_until % 628) / 100.f :
				(real)atan2(at->y - center->y, at->x - center->x)) + 0.8f * sweep;
			brain->walk_has_yaw = TRUE;
			brain->holding_here = TRUE;
#if defined(BOTS_LAB_DITHER)
			brain->lab_mode = 1;
#endif
			brain->goal_direct_since = 0;
			brain->arrival_time = now;
			brain->progress_point = *position;
			brain->progress_time = now;
			brain->route_count = 0;
			brain->path_valid = FALSE;
			brain->wants_search = FALSE;
			return TRUE;
		}
		brain->patrol_until = 0;
		brain->patrol_next = (short)((brain->patrol_next + brain->patrol_step + brain->patrol_count) % brain->patrol_count);
		post = brain->patrol_posts[brain->patrol_next];
		at = &bots_route.waypoints[post].point;
		to = bots_distance2d(position, at);
	}
	brain->goal_waypoint = post;
	if (brain->destination == post && brain->route_position < brain->route_count)
		return FALSE;
	if (now >= brain->goal_plan_time)
	{
		brain->goal_plan_time = now + BOTS_TICKS_PER_SECOND;
		if (bots_route_to(brain, position, post, now))
			return FALSE;
	}
	/* (no route to it: on it, or near; straight there) */
	brain->arrival_time = now;
	brain->progress_point = *position;
	brain->progress_time = now;
	di = at->x - position->x;
	dj = at->y - position->y;
	if (to > 0.05f)
	{
		brain->move_i = di / to;
		brain->move_j = dj / to;
		brain->walk_distance = to;
		brain->walk_yaw = (real)atan2(dj, di);
		brain->walk_has_yaw = TRUE;
	}
	brain->route_count = 0;
	brain->path_valid = FALSE;
	brain->wants_search = FALSE;
	return TRUE;
}

/* (v1.230) a driver's destination with nothing else to do: the waypoint nearest the nearest enemy, at least
BOTS_DESTINATION_MINIMUM away (NONE: none). Its drives went from one item's spot to the next, those being the
waypoints a map's bots know first */
static short bots_drive_toward_fight(
	struct bots_brain const *brain,
	real_point3d const *position)
{
	long team = bots_unit_team(brain->unit_index);
	real_point3d enemy_position;
	real best_distance = REAL_MAX;
	short best = NONE;
	long index;

	if (team == NONE)
		return NONE;
	for (index = 0; index < BOTS_PLAYERS; index++)
	{
		struct player_datum *other = bots_player_at(index);
		real_point3d origin;
		real distance;

		if (!other || other->unit_index == NONE || other->unit_index == brain->unit_index ||
			!object_try_and_get(other->unit_index) ||
			TEST_FLAG(object_get(other->unit_index)->object.damage_flags, _object_dead_bit) ||
			!game_team_is_enemy((short)team, (short)other->team_index))
		{
			continue;
		}
		object_get_origin(other->unit_index, &origin);
		distance = bots_distance2d(position, &origin);
		if (distance < best_distance)
		{
			best_distance = distance;
			enemy_position = origin;
		}
	}
	if (best_distance == REAL_MAX)
		return NONE;
	best_distance = REAL_MAX;
	for (index = 0; index < bots_route.waypoint_count; index++)
	{
		struct bots_waypoint const *waypoint = &bots_route.waypoints[index];
		real distance;

		if (waypoint->teleport_source || bots_distance2d(position, &waypoint->point) < BOTS_DESTINATION_MINIMUM)
			continue;
		distance = bots_weighted_distance(&enemy_position, &waypoint->point);
		if (distance < best_distance)
		{
			best = (short)index;
			best_distance = distance;
		}
	}
	return best;
}

/* a destination the bot can reach that nobody has been to for a while (with a little chance), and the route
there; FALSE when there is none */
static boolean bots_pick_destination(
	struct bots_brain *brain,
	real_point3d const *position,
	long now)
{
	real *cost = bots_scratch.cost;
	short *previous = bots_scratch.previous;
	short *route = bots_scratch.route;
	short best = NONE;
	long best_score = 0;
	short length = 0;
	short index;
	short node;
	short at;

	brain->straight = brain->straight_after = brain->gap_hop = FALSE;
	/* (an objective first: the route to the waypoint nearest it) */
	if (brain->goal_kind && brain->goal_waypoint != NONE && bots_route_to(brain, position, brain->goal_waypoint, now))
		return TRUE;
	/* ((v1.230) a driver with nothing else to do: toward the nearest enemy) */
	if (brain->driving && !brain->goal_kind)
	{
		short toward = bots_drive_toward_fight(brain, position);

		if (toward != NONE && bots_route_to(brain, position, toward, now))
		{
			bots_route.fight_drives++;
			return TRUE;
		}
	}
	/* (team games with nothing else to do: now and then, toward a teammate, a person first) */
	if (!brain->goal_kind && game_engine_get_variant() && game_engine_get_variant()->universal_variant.teams &&
		bots_random() % 10 < 4)
	{
		struct player_datum *self = NULL, *mate = NULL;
		long index;

		for (index = 0; index < BOTS_PLAYERS; index++)
		{
			struct player_datum *other = bots_player_at(index);

			if (other && other->unit_index == brain->unit_index)
				self = other;
		}
		for (index = 0; self && index < BOTS_PLAYERS; index++)
		{
			struct player_datum *other = bots_player_at(index);
			real_point3d other_position;

			if (!other || other == self || other->team_index != self->team_index || other->unit_index == NONE ||
				!object_try_and_get(other->unit_index))
			{
				continue;
			}
			object_get_origin(other->unit_index, &other_position);
			if (bots_distance3d(position, &other_position) < 8.f)
				continue;
			if (!mate || (!network_player_is_bot(&other->network_player_data) &&
				network_player_is_bot(&mate->network_player_data)))
			{
				mate = other;
			}
		}
		if (mate)
		{
			real_point3d mate_position;
			short best = NONE;
			real best_distance = REAL_MAX;

			object_get_origin(mate->unit_index, &mate_position);
			for (index = 0; index < bots_route.waypoint_count; index++)
			{
				real distance = bots_weighted_distance(&mate_position, &bots_route.waypoints[index].point);

				if (!bots_route.waypoints[index].teleport_source && distance < best_distance)
				{
					best = (short)index;
					best_distance = distance;
				}
			}
			if (best != NONE && bots_route_to(brain, position, best, now))
			{
				bots_route.regroups++;
				return TRUE;
			}
		}
	}
	at = bots_explore(brain, position, now, cost, previous);
	for (index = 0; index < bots_route.waypoint_count; index++)
	{
		struct bots_waypoint const *waypoint = &bots_route.waypoints[index];
		long score;

		if (cost[index] == REAL_MAX || waypoint->teleport_source ||
			bots_distance2d(position, &waypoint->point) < BOTS_DESTINATION_MINIMUM ||
			bots_avoided(brain, index, now))
		{
			continue;
		}
		score = now - waypoint->last_visit_time + (long)(bots_random() % (20 * BOTS_TICKS_PER_SECOND));
		if (best == NONE || score > best_score)
		{
			best = index;
			best_score = score;
		}
	}
	{
		/* waypoints the links don't reach yet: straight for one not too far now and then, or when nothing else is
		left, by Halo's search alone (it knows the ramps and stairs the links don't); a hop walked from a waypoint
		becomes a link */
		short from = NONE;
		short explore = NONE;
		short candidates = 0;

		for (index = 0; index < bots_route.waypoint_count; index++)
		{
			real distance = bots_distance2d(position, &bots_route.waypoints[index].point);

			if (distance < 2.f * BOTS_ARRIVAL_DISTANCE && (real)fabs(position->z - bots_route.waypoints[index].point.z) < 1.5f)
				from = index;
			if (cost[index] != REAL_MAX || bots_route.waypoints[index].teleport_source ||
				(best != NONE && (bots_route.waypoints[index].visited ||
					bots_route.waypoints[index].explore_failures >= BOTS_EXPLORE_FAILURES_MAXIMUM)) ||
				distance < BOTS_DESTINATION_MINIMUM || distance > BOTS_EXPLORE_RANGE ||
				bots_avoided(brain, index, now))
			{
				continue;
			}
			/* (one of them at random) */
			if (bots_random() % (unsigned long)(++candidates) == 0)
				explore = index;
		}
		if (explore != NONE && (best == NONE || bots_random() % 4 == 0))
		{
			brain->route[0] = explore;
			brain->route_count = 1;
			brain->route_position = 0;
			brain->destination = explore;
			brain->from_waypoint = from;
			brain->path_valid = FALSE;
			brain->wants_search = FALSE;
			brain->hop_closest = REAL_MAX;
			brain->hop_stalls = 0;
			brain->hop_deadline = 0;
			return TRUE;
		}
		if (best == NONE)
			return FALSE;
	}
	/* (others look elsewhere: a bot is heading there) */
	bots_route.waypoints[best].last_visit_time = now;
	for (node = best; node != NONE && length < bots_route.waypoint_count; node = previous[node])
		route[length++] = node;
	brain->route_count = 0;
	for (index = length - 1; index >= 0 && brain->route_count < BOTS_ROUTE_MAXIMUM; index--)
		brain->route[brain->route_count++] = route[index];
	brain->route_position = 0;
	brain->destination = best;
	brain->from_waypoint = at;
	brain->path_valid = FALSE;
	brain->wants_search = FALSE;
	brain->hop_closest = REAL_MAX;
	brain->hop_stalls = 0;
	brain->hop_deadline = 0;
	return TRUE;
}

/* the hop failed: its link counts it, and the bot plans again from where it is */
#if defined(BOTS_LAB_SEARCH)
/* (lab) live bipeds within 1.5 of a failed search's waypoint / its bot: kind 0 no path, 1 no closer, 2 ledge */
static long bots_lab_crowd_counts[3][3];
static long bots_lab_disc_counts[8];   /* build failed: start in a disc, goal in one, discs elsewhere, none; then the same for steps 0 */
static void bots_lab_crowd(long unit_index, real_point3d const *start, real_point3d const *goal, short kind)
{
	long near[32];
	short n, k, by_goal = 0, by_start = 0;

	n = objects_in_sphere(_object_mask_biped, _object_mask_biped, &object_get(unit_index)->object.location, goal, 1.5f, near, NUMBEROF(near));
	for (k = 0; k < n; k++)
		if (near[k] != unit_index && !TEST_FLAG(object_get(near[k])->object.damage_flags, _object_dead_bit))
			by_goal++;
	n = objects_in_sphere(_object_mask_biped, _object_mask_biped, &object_get(unit_index)->object.location, start, 1.5f, near, NUMBEROF(near));
	for (k = 0; k < n; k++)
		if (near[k] != unit_index && !TEST_FLAG(object_get(near[k])->object.damage_flags, _object_dead_bit))
			by_start++;
	bots_lab_crowd_counts[kind][by_goal ? 0 : by_start ? 1 : 2]++;
}
#endif

static void bots_hop_failed(
	struct bots_brain *brain,
	long now,
	boolean certain)
{
	short target = brain->route_position < brain->route_count ? brain->route[brain->route_position] : NONE;
	struct bots_waypoint const *from = brain->from_waypoint != NONE ? &bots_route.waypoints[brain->from_waypoint] : NULL;
	short link = from ? bots_link_index(brain->from_waypoint, target) : NONE;

	/* ((v1.325) a hop begun by passing a waypoint by that didn't work: no passing by for a while, or round again) */
	if (target != NONE && target == brain->passed_to)
		brain->pass_look_time = now + 10 * BOTS_TICKS_PER_SECOND;

	if (brain->gap_hop && link != NONE)
	{
		/* (a jump that didn't get there, wherever the bot ended up) */
		bots_gap_failed(brain->from_waypoint, link);
	}
	/* (the link's fault only when the bot was still near its start: one that sidestepped off a ledge, or got
	pushed somewhere, had another hop than the link's) */
	else if (link != NONE &&
		bots_distance2d(&brain->last_position, &from->point) < 3.f && (real)fabs(brain->last_position.z - from->point.z) < 1.5f)
	{
		if (brain->driving && !brain->flying)
			bots_link_vehicle_failed(brain->from_waypoint, link, brain->vehicle_type);   /* (a vehicle's, not the link's) */
		else
		{
			bots_link_result(brain->from_waypoint, target, FALSE, certain);
			if (certain && !brain->driving)
				bots_gap_check(brain->from_waypoint, link);
		}
	}
	else if (target != NONE)
	{
		/* (no link: the first hop, from wherever the bot was, or one straight for a waypoint the links don't reach;
		another for a while) */
		bots_avoid(brain, target, now);
		if (brain->route_count == 1 && bots_route.waypoints[target].explore_failures < 255)
			bots_route.waypoints[target].explore_failures++;
	}
#if defined(BOTS_LAB_DITHER)
	brain->lab_cause = 5;
#endif
	brain->route_count = 0;
	brain->path_valid = FALSE;
	brain->wants_search = FALSE;
	brain->straight = brain->straight_after = brain->gap_hop = FALSE;
	/* (not straight away: a bot somewhere its nearest waypoints are behind walls would spend every tick's search) */
	if (brain->plan_retry_time < now + BOTS_HOP_FAILED_RETRY_TICKS)
		brain->plan_retry_time = now + BOTS_HOP_FAILED_RETRY_TICKS;
}

/* the hop finished straight for its waypoint, up a ledge or off one */
static void bots_go_straight(
	struct bots_brain *brain,
	real_point3d const *position,
	real_point3d const *waypoint)
{
	if (!brain->straight)
	{
		if (waypoint->z > position->z)
			bots_route.straight_up++;
		else
			bots_route.straight_down++;
	}
	brain->straight = TRUE;
	brain->path_valid = FALSE;
	brain->wants_search = FALSE;
	/* (a short time to make it: a ledge it can't get up, or a drop that isn't there, gives up soon) */
	brain->hop_deadline = game_time_get() + (long)((2.f + bots_distance3d(position, waypoint)) * BOTS_TICKS_PER_SECOND);
}

/* the ladder climbed from one waypoint to another (bots_route.ladders' index), NONE if none is */
static short bots_ladder_of(
	short from,
	short to)
{
	short index;

	for (index = 0; index < bots_route.ladder_count; index++)
	{
		if (bots_route.ladders[index].from == from && bots_route.ladders[index].to == to)
			return index;
	}
	return NONE;
}

/* onto a ladder's hop (bots_route.ladders' index): straight up it (bots_walk), within a time from when it started up
the same ladder, however many new routes onto it came meanwhile (a bot whose goal changes while it climbs gets the
same hop again, and no new time) */
#define BOTS_LADDER_SAME_CLIMB_TICKS (2 * BOTS_TICKS_PER_SECOND)
static void bots_ladder_engage(
	struct bots_brain *brain,
	short ladder,
	real_point3d const *position,
	long now)
{
	struct bots_waypoint const *top = &bots_route.waypoints[bots_route.ladders[ladder].to];

	bots_go_straight(brain, position, &top->point);
	if (brain->ladder_last_plus_one != ladder + 1 || now - brain->ladder_seen > BOTS_LADDER_SAME_CLIMB_TICKS)
	{
		brain->ladder_start = now;
		if (bots_log_enabled())
			bots_log("bots: ladder %.1f %.1f %.1f for %.1f %.1f %.1f", position->x, position->y,
				position->z, top->point.x, top->point.y, top->point.z);
	}
	brain->ladder_last_plus_one = (short)(ladder + 1);
	brain->ladder_seen = now;
	brain->ladder_plus_one = (short)(ladder + 1);
	brain->ladder_topped = FALSE;
	brain->hop_deadline = brain->ladder_start +
		(long)((6.f + 2.f * bots_distance3d(&bots_route.ladders[ladder].foot, &top->point)) * BOTS_TICKS_PER_SECOND);
}

/* a path search for the hop to the bot's waypoint */
static void bots_search(
	struct bots_brain *brain,
	long unit_index,
	long now)
{
	struct bots_waypoint const *waypoint = &bots_route.waypoints[brain->route[brain->route_position]];
	struct path_input input;
	struct path_state state;
	struct path_result result;
	real_point3d start;
	long start_surface_index = biped_find_pathfinding_surface_index(unit_index, &start);
	unsigned long long cycles = bots_cycles();
	real closest;
	boolean found;
	short index;

	brain->wants_search = FALSE;
	brain->straight = FALSE;
	brain->straight_after = FALSE;
	brain->gap_hop = FALSE;
	brain->ladder_plus_one = 0;
	/* (a jump link: no search, straight for the waypoint, jumping at the gap's edge: bots_move_skills) */
	if (!brain->driving && brain->from_waypoint != NONE)
	{
		short link = bots_link_index(brain->from_waypoint, brain->route[brain->route_position]);
		short ladder = bots_ladder_of(brain->from_waypoint, brain->route[brain->route_position]);

		/* (a ladder: up it along its facing, then off to the top end: bots_walk) */
		if (ladder != NONE)
		{
			bots_ladder_engage(brain, ladder, &brain->last_position, game_time_get());
			return;
		}

		if (link != NONE && TEST_FLAG(bots_route.waypoints[brain->from_waypoint].jump_links, link) &&
			!TEST_FLAG(bots_route.waypoints[brain->from_waypoint].jump_failed, link))
		{
			start = brain->last_position;
			bots_go_straight(brain, &start, &waypoint->point);
			brain->gap_hop = TRUE;
			bots_route.gap_hops++;
			return;
		}
		/* (a climb link: straight at the waypoint, pushing into the ladder, which walks a biped up it) */
		if (link != NONE && TEST_FLAG(bots_route.waypoints[brain->from_waypoint].climb_links, link))
		{
			start = brain->last_position;
			bots_go_straight(brain, &start, &waypoint->point);
			brain->hop_deadline = game_time_get() +
				(long)((4.f + 2.f * bots_distance3d(&start, &waypoint->point)) * BOTS_TICKS_PER_SECOND);
			return;
		}
	}
	if (start_surface_index == NONE)
	{
		/* (in the air, or off the walkable surfaces: straight at the waypoint, and again a little later) */
		brain->path_valid = FALSE;
		return;
	}
	bots_route.search_round = bots_route.rounds;
	bots_route.searches++;
	{
		/* (the biped's own collision radius, and a little room) */
		struct biped_datum *biped = biped_get(unit_index);
		real radius = biped_definition_get(biped->definition_index)->biped.collision_radius + 0.05f;

		if (!(radius >= BOTS_PATHFINDING_RADIUS && radius < 1.f))
			radius = BOTS_PATHFINDING_RADIUS;
		path_input_new(&input, radius, FALSE, unit_index);
	}
	/* (no further than twice the way, and 60 world units: a waypoint it can't reach doesn't search the whole map) */
	{
		real bound = 2.f * bots_distance3d(&start, &waypoint->point) + 10.f;

#if defined(OXBOX_BOT_TUNING)
		/* (OXBOX_BOT_TUNING) a waypoint well above or below: the way up or down is often round the long way (a ramp,
		a walkway to a raised flag stand), past twice the straight distance, and the search ended under the waypoint:
		the whole 60 */
		if ((real)fabs(waypoint->point.z - start.z) > 1.5f)
			bound = 60.f;
#endif
		path_input_set_search_bounds(&input, bound < 60.f ? bound : 60.f);
	}
	{
		/* the worst spot where bots gave up before near the way there: a cost for the search to go around */
		struct bots_stuck_spot const *hazard = NULL;
		real hazard_score = 0.f;
		real segment_i = waypoint->point.x - start.x, segment_j = waypoint->point.y - start.y;
		real segment_length_squared = segment_i * segment_i + segment_j * segment_j;

		for (index = 0; index < bots_route.stuck_spot_count; index++)
		{
			struct bots_stuck_spot const *spot = &bots_route.stuck_spots[index];
			real t = 0.f, di, dj, distance, score;

			if (spot->count < 2 || (real)fabs(spot->spot.z - start.z) > 3.f ||
				csstrncmp(spot->map, bots_route.map, sizeof(spot->map) - 1))
			{
				continue;
			}
			if (segment_length_squared > 0.01f)
			{
				t = ((spot->spot.x - start.x) * segment_i + (spot->spot.y - start.y) * segment_j) / segment_length_squared;
				t = t < 0.f ? 0.f : t > 1.f ? 1.f : t;
			}
			di = start.x + segment_i * t - spot->spot.x;
			dj = start.y + segment_j * t - spot->spot.y;
			distance = (real)sqrt(di * di + dj * dj);
			if (distance > 4.f)
				continue;
			score = (real)spot->count * (4.f - distance);
			if (score > hazard_score)
			{
				hazard = spot;
				hazard_score = score;
			}
		}
		if (hazard)
			path_input_set_attractor(&input, &hazard->spot, 2.f, NONE, 10.f);
	}
	path_input_set_start(&input, &start, start_surface_index);
	path_state_new(&input, &state, NULL);
	/* (any distance: a waypoint past the search's surfaces gives the way to the closest spot it found) */
	path_state_destination(&state, &waypoint->point, waypoint->surface_index, 1000.f);
	found = path_state_find(&state);
#if defined(BOTS_LAB_SEARCH)
	boolean lab_find = found, lab_build;
#endif
	if (found)
	{
		found = path_state_build_path(&state, &result) && result.valid && result.step_count > 0;
#if !defined(BOTS_LAB_OLD_PLAN) && !defined(BOTS_LAB_NO_RETRY)
		/* (v1.333) a bot's plan: when the obstacles' discs leave no way, the plan again without other players and the
		props' spheres the bot or its waypoint is in: before, a failed search (a third of all on 37 maps, 55% on New
		Mombasa), blamed on the link (path.h path_bots_mode) */
		if (!found)
		{
#if defined(BOTS_LAB_RETRY_NO_OBJECTS)
			path_bots_mode = _path_bots_plan_no_objects;
#else
			path_bots_mode = _path_bots_plan_loose;
			path_bots_goal.x = waypoint->point.x;
			path_bots_goal.y = waypoint->point.y;
#endif
			found = path_state_build_path(&state, &result) && result.valid && result.step_count > 0;
			path_bots_mode = _path_bots_none;
#if defined(BOTS_LAB_SEARCH)
			bots_route.lab_retries++;
			if (found)
				bots_route.lab_retries_found++;
#endif
		}
#endif
	}
#if defined(BOTS_LAB_SEARCH)
	lab_build = found;
	if (!found)
		result.valid = FALSE, result.step_count = 0;
#endif
#if defined(OXBOX_TEST_BOTS) || defined(BOTS_LAB_SEARCH)
	if (!found)
		bots_route.failed_no_path++;
#endif
	cycles = bots_cycles() - cycles;
	bots_route.search_cycles += cycles;
	if (cycles > bots_route.search_cycles_maximum)
		bots_route.search_cycles_maximum = cycles;
	if (!found)
	{
#if defined(BOTS_LAB_SEARCH)
		{
			static long lab_logged;
			static char lab_map[64];
			short lab_link = brain->from_waypoint != NONE ? bots_link_index(brain->from_waypoint, brain->route[brain->route_position]) : NONE;

			if (csstrncmp(lab_map, bots_route.map, sizeof(lab_map) - 1))
			{
				csstrncpy(lab_map, bots_route.map, sizeof(lab_map) - 1);
				lab_logged = 0;
			}
			long lab_near[32];
			short lab_goal_bipeds = 0, lab_start_bipeds = 0, lab_k, lab_n, lab_discs = 0;
			boolean lab_goal_in = FALSE, lab_start_in = FALSE;

			lab_n = objects_in_sphere(_object_mask_biped, _object_mask_biped, &object_get(unit_index)->object.location,
				&waypoint->point, 1.5f, lab_near, NUMBEROF(lab_near));
			for (lab_k = 0; lab_k < lab_n; lab_k++)
				if (lab_near[lab_k] != unit_index && !TEST_FLAG(object_get(lab_near[lab_k])->object.damage_flags, _object_dead_bit))
					lab_goal_bipeds++;
			lab_n = objects_in_sphere(_object_mask_biped, _object_mask_biped, &object_get(unit_index)->object.location,
				&start, 1.5f, lab_near, NUMBEROF(lab_near));
			for (lab_k = 0; lab_k < lab_n; lab_k++)
				if (lab_near[lab_k] != unit_index && !TEST_FLAG(object_get(lab_near[lab_k])->object.damage_flags, _object_dead_bit))
					lab_start_bipeds++;
			bots_lab_crowd(unit_index, &start, &waypoint->point, 0);
			{
				static struct obstacles lab_obstacles;
				real_vector3d lab_dir;
				real lab_radius = input.pathfinding_radius > 0.2f ? input.pathfinding_radius : 0.2f;

				vector_from_points3d(&start, &waypoint->point, &lab_dir);
				normalize3d(&lab_dir);
				obstacles_new(&lab_obstacles);
				obstacles_get_discs_in_sphere(&lab_obstacles, &start, 4.f, &lab_dir, unit_index, NONE);
				obstacles_recompute(&lab_obstacles, lab_radius);
				lab_discs = lab_obstacles.disc_count;
				lab_goal_in = obstacles_test_circle(&lab_obstacles, NONE, (real_point2d const *)&waypoint->point, lab_radius) != NONE;
				lab_start_in = obstacles_test_circle(&lab_obstacles, NONE, (real_point2d const *)&start, lab_radius) != NONE;
				if (!lab_build)
					bots_lab_disc_counts[lab_discs ? (lab_start_in ? 0 : lab_goal_in ? 1 : 2) : 3]++;
				else
					bots_lab_disc_counts[4 + (lab_discs ? (lab_start_in ? 0 : lab_goal_in ? 1 : 2) : 3)]++;
			}
			if (lab_find && !lab_build)
			{
				if (lab_goal_bipeds)
					bots_route.lab_goal_crowded++;
				else if (lab_start_bipeds)
					bots_route.lab_start_crowded++;
				else
					bots_route.lab_other++;
			}
			if (lab_logged++ < 80)
				bots_log("bots lab: no path: from (%.2f %.2f %.2f) surf %ld wp %d for wp %d (%.2f %.2f %.2f) surf %ld: %.2f away, %.2f up; "
					"link %d good %d; %d of %d nodes; find %d build %d valid %d steps %d closest %.2f; bipeds by goal %d by start %d; discs %d start in %d goal in %d", start.x, start.y, start.z,
					start_surface_index, (int)brain->from_waypoint, (int)brain->route[brain->route_position],
					waypoint->point.x, waypoint->point.y, waypoint->point.z, (long)waypoint->surface_index,
					bots_distance3d(&start, &waypoint->point), waypoint->point.z - start.z, (int)lab_link,
					lab_link != NONE ? (int)bots_route.waypoints[brain->from_waypoint].link_good[lab_link] : -1,
					(int)state.node_count, (int)PATH_NODE_LIST_SIZE, (int)lab_find, (int)lab_build, (int)result.valid, (int)result.step_count, (double)state.closest_distance, (int)lab_goal_bipeds, (int)lab_start_bipeds, (int)lab_discs, (int)lab_start_in, (int)lab_goal_in);
		}
#endif
		bots_route.searches_failed++;
		bots_hop_failed(brain, now, TRUE);
		return;
	}
	closest = result.endpoint.target_radius;
	if (closest > BOTS_ARRIVAL_DISTANCE && bots_distance2d(&result.endpoint.point, &waypoint->point) < BOTS_STRAIGHT_RANGE)
	{
		/* the corners end at the foot of a ledge the bot can crouch-jump onto, or at the edge of a drop it survives:
		they, then straight for the waypoint (the look-ahead jumps) */
		struct bots_body body;
		real rise = waypoint->point.z - result.endpoint.point.z;

		bots_body_get(unit_index, &body);
		if ((rise > BOTS_KNEE_HEIGHT && rise <= body.crouch_jump * BOTS_REACH_SAFETY) ||
			(rise < -0.5f && -rise <= body.safe_drop))
		{
			/* (and nothing in the way above the ledge's top, or at the waist over the edge: a wall or a railing
			there makes it no ledge to jump, or no edge to step off) */
			real_point3d over = result.endpoint.point;
			real_vector3d across;

			over.z += (rise > 0.f ? rise : 0.f) + 0.45f;
			across.i = waypoint->point.x - result.endpoint.point.x;
			across.j = waypoint->point.y - result.endpoint.point.y;
			across.k = 0.f;
			if (bots_ray(&over, &across, unit_index, NULL) < 1.f)
				goto not_straight;
			if (rise < 0.f)
			{
				/* (a drop: open above the waypoint, not a floor over it the bot would walk along) */
				real_point3d above = waypoint->point;
				real_vector3d down;

				above.z = result.endpoint.point.z + 0.5f;
				down.i = 0.f;
				down.j = 0.f;
				down.k = waypoint->point.z + 0.3f - above.z;
				if (bots_ray(&above, &down, unit_index, NULL) < 1.f)
					goto not_straight;
			}
			brain->straight_after = TRUE;
			brain->hop_stalls = 0;
			if (bots_distance2d(&start, &result.endpoint.point) < 2.f * BOTS_STEP_DISTANCE)
			{
				/* (already there) */
				bots_go_straight(brain, &start, &waypoint->point);
				return;
			}
			brain->path_valid = TRUE;
			brain->path_finishes = result.steps_finish_path;
			brain->step_count = result.step_count > 4 ? 4 : result.step_count;
			for (index = 0; index < brain->step_count; index++)
				brain->steps[index] = result.steps[index].point;
			brain->step_index = 0;
			return;
		}
	}
not_straight:
#if defined(OXBOX_TEST_BOTS) || defined(BOTS_LAB_SEARCH)
	{
		/* (test builds: where the searches that won't finish end, for the jumps and ledges) */
		static long logged;
		static char logged_map[64];

		if (csstrncmp(logged_map, bots_route.map, sizeof(logged_map) - 1))
		{
			csstrncpy(logged_map, bots_route.map, sizeof(logged_map) - 1);
			logged = 0;
		}
		if (closest > BOTS_ARRIVAL_DISTANCE && !brain->straight_after &&
			(closest > bots_distance3d(&start, &waypoint->point) - 1.f ||
				(bots_distance2d(&result.endpoint.point, &waypoint->point) < 2.f &&
					(real)fabs(result.endpoint.point.z - waypoint->point.z) > 1.5f)) && logged++ < 60)
		{
			bots_log("bots: short search: from (%.2f %.2f %.2f) for (%.2f %.2f %.2f), ends at (%.2f %.2f %.2f): %.2f away, "
				"%.2f across, %.2f up; %d of %d nodes", start.x, start.y, start.z, waypoint->point.x, waypoint->point.y,
				waypoint->point.z, result.endpoint.point.x, result.endpoint.point.y, result.endpoint.point.z, closest,
				bots_distance2d(&result.endpoint.point, &waypoint->point), waypoint->point.z - result.endpoint.point.z,
				(int)state.node_count, (int)PATH_NODE_LIST_SIZE);
		}
	}
#endif
	if (closest > BOTS_ARRIVAL_DISTANCE && closest > bots_distance3d(&start, &waypoint->point) - 1.f)
	{
		/* (no closer than where the bot is: a wall, a floor it has no way to) */
		bots_route.searches_failed++;
#if defined(OXBOX_TEST_BOTS) || defined(BOTS_LAB_SEARCH)
		bots_route.failed_stall++;
#endif
#if defined(BOTS_LAB_SEARCH)
		bots_lab_crowd(unit_index, &start, &waypoint->point, 1);
#endif
		bots_hop_failed(brain, now, TRUE);
		return;
	}
	if (closest > BOTS_ARRIVAL_DISTANCE &&
		bots_distance2d(&result.endpoint.point, &waypoint->point) < 2.f &&
		(real)fabs(result.endpoint.point.z - waypoint->point.z) > 1.5f)
	{
		/* (the closest it gets is under the waypoint, or over it: a ledge, a floor it has no way up or down to) */
		bots_route.searches_failed++;
#if defined(OXBOX_TEST_BOTS) || defined(BOTS_LAB_SEARCH)
		bots_route.failed_ledge++;
#endif
#if defined(BOTS_LAB_SEARCH)
		bots_lab_crowd(unit_index, &start, &waypoint->point, 2);
#endif
		bots_hop_failed(brain, now, TRUE);
		return;
	}
	if (closest > BOTS_ARRIVAL_DISTANCE && closest > brain->hop_closest - 0.5f)
	{
		/* (no closer than the last search: twice is a dead end) */
		if (++brain->hop_stalls >= 2)
		{
			bots_route.searches_failed++;
#if defined(OXBOX_TEST_BOTS) || defined(BOTS_LAB_SEARCH)
			bots_route.failed_stall++;
#endif
#if defined(BOTS_LAB_SEARCH)
			bots_lab_crowd(unit_index, &start, &waypoint->point, 1);
#endif
			bots_hop_failed(brain, now, FALSE);
			return;
		}
	}
	else
	{
		brain->hop_stalls = 0;
	}
	if (closest < brain->hop_closest)
		brain->hop_closest = closest;
	brain->path_valid = TRUE;
	brain->path_finishes = result.steps_finish_path;
	brain->step_count = result.step_count;
	if (brain->step_count > 4)
		brain->step_count = 4;
	for (index = 0; index < brain->step_count; index++)
		brain->steps[index] = result.steps[index].point;
	brain->step_index = 0;
}

static void bots_stuck_log_write(
	void)
{
#if defined(HALO_XBOX_TARGET)
	char text[BOTS_STUCK_SPOT_MAXIMUM * 96 + 256];
	byte written[BOTS_STUCK_SPOT_MAXIMUM];
	long length;
	short count;

	length = halo_linux_snprintf(text, sizeof(text),
		"Where bots gave up, most first (2 world units apart).\r\n\r\n"
		"map                              times    spot (x y z)                heading for (x y z)\r\n");
	csmemset(written, 0, sizeof(written));
	for (count = 0; count < bots_route.stuck_spot_count; count++)
	{
		struct bots_stuck_spot const *spot = NULL;
		char const *leaf;
		short best = NONE;
		short index;

		for (index = 0; index < bots_route.stuck_spot_count; index++)
		{
			if (!written[index] && (best == NONE || bots_route.stuck_spots[index].count > bots_route.stuck_spots[best].count))
				best = index;
		}
		written[best] = TRUE;
		spot = &bots_route.stuck_spots[best];
		if (length < 0 || length >= (long)sizeof(text) - 100)
			break;
		/* (the map's name without its folders: levels\test\longest\longest is longest) */
		leaf = spot->map;
		for (index = 0; spot->map[index]; index++)
		{
			if (spot->map[index] == '\\')
				leaf = &spot->map[index + 1];
		}
		length += halo_linux_snprintf(text + length, sizeof(text) - length,
			"%-32s %5ld    %7.1f %7.1f %6.1f    %7.1f %7.1f %6.1f\r\n", leaf, spot->count,
			spot->spot.x, spot->spot.y, spot->spot.z, spot->heading.x, spot->heading.y, spot->heading.z);
	}
	if (length > 0)
		oxbox_write_log_file("opence_bot_log.txt", text, (unsigned long)length);
#endif
	bots_route.stuck_log_dirty = FALSE;
	bots_route.stuck_log_time = system_milliseconds();
}

/* a bot gave up here, heading there: kept as a spot searches go around (bots_search), and in the log with bot_log */
static void bots_stuck_log_add(
	real_point3d const *position,
	real_point3d const *heading)
{
	real_point3d spot;
	short index;

	spot.x = 2.f * (real)floor(position->x / 2.f + 0.5f);
	spot.y = 2.f * (real)floor(position->y / 2.f + 0.5f);
	spot.z = 2.f * (real)floor(position->z / 2.f + 0.5f);
	for (index = 0; index < bots_route.stuck_spot_count; index++)
	{
		struct bots_stuck_spot *entry = &bots_route.stuck_spots[index];

		if (!csstrncmp(entry->map, bots_route.map, sizeof(entry->map) - 1) && entry->spot.x == spot.x &&
			entry->spot.y == spot.y && entry->spot.z == spot.z)
		{
			entry->count++;
			entry->heading = *heading;
			break;
		}
	}
	if (index == bots_route.stuck_spot_count && index < BOTS_STUCK_SPOT_MAXIMUM)
	{
		struct bots_stuck_spot *entry = &bots_route.stuck_spots[bots_route.stuck_spot_count++];

		csstrncpy(entry->map, bots_route.map, sizeof(entry->map) - 1);
		entry->map[sizeof(entry->map) - 1] = 0;
		entry->spot = spot;
		entry->heading = *heading;
		entry->count = 1;
	}
	if (!bots_log_enabled())
		return;

	bots_log("bots: gave up %.1f %.1f %.1f for %.1f %.1f %.1f",
		position->x, position->y, position->z, heading->x, heading->y, heading->z);
	bots_route.stuck_log_dirty = TRUE;
}

/* the host's bot report, every 10 seconds (bot_log), and the stuck spots' file when they changed */
#if defined(OXBOX_BOT_MOVE_COUNT)
/* (lab: how the bots move, a line every 10 seconds: ticks on foot walking (not fighting), of them pushing at something
without getting anywhere, walking straight at the hop's waypoint with no corners, crouched; wall samples (every 15
ticks a walking bot looks 1 unit round it at the waist, 8 ways): the nearest wall under 0.35, under 0.6; near a vehicle
it's going to get into (8 units): ticks, and its way reversing (sampled every 10 ticks)) */
static struct
{
	unsigned long report_time;
	long walking, pushing, blind, crouched, samples, near35, near60, vehicle_ticks, vehicle_reversals, vehicle_blocked;
	long vehicle_stood;
	/* (v1.230: drivers' ticks, parked; 5-second windows a driver turned a full circle and more within 12 units of where
	it began (a Warthog's, and anyone's); vehicles chosen just after spawning; flags or balls picked up by bots) */
	long driving, parked, orbits, orbits_jeep, windows, spawn_choices, grabs;
} bots_move_counts;

static void bots_move_count(
	struct bots_brain *brain,
	long unit_index,
	long now)
{
	real move = (real)sqrt(brain->move_i * brain->move_i + brain->move_j * brain->move_j);

	{
		struct unit_datum *unit = (struct unit_datum *)object_try_and_get(unit_index);
		boolean carrying = unit && bots_carries_objective(unit);

		if (carrying && !brain->lab_carrying)
			bots_move_counts.grabs++;
		brain->lab_carrying = carrying;
		if (brain->driving && unit && unit->object.parent_object_index != NONE &&
			object_try_and_get(unit->object.parent_object_index))
		{
			struct object_datum *vehicle = object_get(unit->object.parent_object_index);
			real heading = (real)atan2(vehicle->object.forward.j, vehicle->object.forward.i);

			bots_move_counts.driving++;
			if (brain->drive_park)
				bots_move_counts.parked++;
			if (!brain->lab_orbit_time)
			{
				brain->lab_orbit_time = now;
				brain->lab_orbit_turned = 0.f;
				brain->lab_orbit_point = vehicle->object.position;
			}
			else
				brain->lab_orbit_turned += (real)fabs(bots_angle_difference(heading, brain->lab_orbit_heading));
			brain->lab_orbit_heading = heading;
			if (now - brain->lab_orbit_time >= 5 * BOTS_TICKS_PER_SECOND)
			{
				bots_move_counts.windows++;
				if (brain->lab_orbit_turned > 2.f * BOTS_PI && bots_distance2d(&vehicle->object.position, &brain->lab_orbit_point) < 12.f)
				{
					bots_move_counts.orbits++;
					if (brain->vehicle_type == 1 /* (a jeep: BOTS_VEHICLE_TYPE_JEEP) */)
						bots_move_counts.orbits_jeep++;
				}
				brain->lab_orbit_time = now;
				brain->lab_orbit_turned = 0.f;
				brain->lab_orbit_point = vehicle->object.position;
			}
		}
		else
			brain->lab_orbit_time = 0;
	}
	if (brain->driving || brain->seat_kind != _bots_seat_none)
		return;
	if (brain->vehicle_object != NONE && move < 0.3f && object_try_and_get(brain->vehicle_object) &&
		(now + (long)(brain - bots_brains)) % 10 == 0)
	{
		/* (standing by its vehicle: is it offered the seat?) */
		static long stood_traced;
		real_point3d position;
		struct player_datum *player = NULL;
		long index;

		object_get_origin(unit_index, &position);
		for (index = 0; index < BOTS_PLAYERS; index++)
		{
			struct player_datum *other = bots_player_at(index);

			if (other && other->unit_index == unit_index)
				player = other;
		}
		if (bots_distance2d(&position, &object_get(brain->vehicle_object)->object.position) < 8.f)
		{
			bots_move_counts.vehicle_stood++;
			if (stood_traced++ < 200)
			{
				struct bots_seats seats;
				short nearby_seat = NONE;
				short nearby = unit_find_nearby_seat(unit_index, brain->vehicle_object, &nearby_seat);
				struct object_datum *vehicle = object_get(brain->vehicle_object);

				bots_vehicle_seats(brain->vehicle_object, &seats);
				bots_log("bots vtrace: slot %d STANDING at (%.1f %.1f %.1f), goal (%.1f %.1f %.1f) %.2f away kind %d reason %d, "
					"seat %d, vehicle type %d up %.2f, offer %d, speed2 %.4f, nearby %d seat %d, driver %lx gunner %lx occupied %x, "
					"blocked %ld, until %ld, push %d, hold %ld",
					(int)(brain - bots_brains), position.x, position.y, position.z,
					brain->goal_point.x, brain->goal_point.y, brain->goal_point.z, bots_distance2d(&position, &brain->goal_point),
					(int)brain->goal_kind, (int)brain->goal_reason,
					(int)brain->vehicle_seat, vehicle_bot_type(brain->vehicle_object), vehicle->object.up.k,
					player ? (int)player->action_result : -1,
					unit_get(unit_index)->object.translational_velocity.i * unit_get(unit_index)->object.translational_velocity.i +
					unit_get(unit_index)->object.translational_velocity.j * unit_get(unit_index)->object.translational_velocity.j,
					(int)nearby, (int)nearby_seat, (unsigned long)seats.driver_unit, (unsigned long)seats.gunner_unit,
					(unsigned)seats.occupied, brain->goal_blocked_until - now, brain->vehicle_until - now, (int)brain->push_ticks,
					brain->hold_until - now);
			}
		}
	}
	if (brain->target_visible || move < 0.3f)
		return;
	bots_move_counts.walking++;
	if (brain->push_ticks >= 4)
		bots_move_counts.pushing++;
	if (brain->lab_blind)
		bots_move_counts.blind++;
	if (brain->crouch_ticks > 0)
		bots_move_counts.crouched++;
	if ((now + (long)(brain - bots_brains)) % 15 == 0)
	{
		real_point3d origin;
		real nearest = 1.f;
		short way;

		object_get_origin(unit_index, &origin);
		origin.z += 0.55f;
		for (way = 0; way < 8; way++)
		{
			real_vector3d vector;
			real t;

			vector.i = (real)cos(way * BOTS_PI / 4.f);
			vector.j = (real)sin(way * BOTS_PI / 4.f);
			vector.k = 0.f;
			t = bots_ray(&origin, &vector, unit_index, NULL);
			if (t < nearest)
				nearest = t;
		}
		bots_move_counts.samples++;
		if (nearest < 0.35f)
			bots_move_counts.near35++;
		else if (nearest < 0.6f)
			bots_move_counts.near60++;
	}
	if (brain->vehicle_object != NONE && object_try_and_get(brain->vehicle_object))
	{
		real_point3d position;

		object_get_origin(unit_index, &position);
		if (bots_distance2d(&position, &object_get(brain->vehicle_object)->object.position) < 8.f)
		{
			bots_move_counts.vehicle_ticks++;
			if (now - brain->lab_sample_time >= 10)
			{
				if (brain->lab_sample_time && (brain->move_i * brain->lab_move_i + brain->move_j * brain->lab_move_j) /
					move < -0.3f)
				{
					bots_move_counts.vehicle_reversals++;
				}
				brain->lab_move_i = brain->move_i;
				brain->lab_move_j = brain->move_j;
				brain->lab_sample_time = now;
			}
		}
	}
}

static void bots_move_report(
	void)
{
	unsigned long now = system_milliseconds();

	if (!bots_move_counts.report_time)
		bots_move_counts.report_time = now;
	if (now - bots_move_counts.report_time < BOTS_REPORT_MILLISECONDS)
		return;
	bots_move_counts.report_time = now;
	if (bots_move_counts.walking)
	{
		long w = bots_move_counts.walking, n = bots_move_counts.samples ? bots_move_counts.samples : 1;

		bots_log("bots move: %ld walking ticks: pushing %.1f%%, blind %.1f%%, crouched %.1f%%; walls under 0.35 %.1f%%, "
			"under 0.6 %.1f%% of %ld samples; near its vehicle %ld ticks, %ld reversals, %ld blocked, %ld stood",
			w, 100.0 * bots_move_counts.pushing / w, 100.0 * bots_move_counts.blind / w, 100.0 * bots_move_counts.crouched / w,
			100.0 * bots_move_counts.near35 / n, 100.0 * bots_move_counts.near60 / n, bots_move_counts.samples,
			bots_move_counts.vehicle_ticks, bots_move_counts.vehicle_reversals, bots_move_counts.vehicle_blocked,
			bots_move_counts.vehicle_stood);
	}
	{
		/* (v1.230: where the bots are now, by seat; drivers' 10 seconds; the teams' scores) */
		short seated[4] = { 0, 0, 0, 0 };
		short index;

		for (index = 0; index < BOTS_PLAYERS; index++)
		{
			struct bots_brain const *brain = &bots_brains[index];

			if (brain->unit_index != NONE && object_try_and_get(brain->unit_index) && brain->seat_kind >= 0 &&
				brain->seat_kind < 4 && bots_player_at(index) && bots_player_at(index)->unit_index == brain->unit_index)
			{
				seated[brain->driving ? 1 : brain->seat_kind]++;
			}
		}
		for (index = 0; index < BOTS_PLAYERS; index++)
		{
			/* (each driver: where, its goal, its route) */
			struct bots_brain const *brain = &bots_brains[index];
			struct object_datum *vehicle = brain->driving ? bots_vehicle_of(brain->unit_index) : NULL;
			struct bots_seats seats;

			if (!vehicle)
				continue;
			bots_vehicle_seats(object_get(brain->unit_index)->object.parent_object_index, &seats);
			bots_log("bots driver: slot %d type %d at (%.1f %.1f %.1f) speed %.2f, crew %d/%d; goal kind %d reason %d (%.1f %.1f %.1f) "
				"%.1f away, park %d; route %d of %d to %d, from %d",
				(int)index, (int)brain->vehicle_type, vehicle->object.position.x, vehicle->object.position.y,
				vehicle->object.position.z, (real)sqrt(vehicle->object.translational_velocity.i * vehicle->object.translational_velocity.i +
					vehicle->object.translational_velocity.j * vehicle->object.translational_velocity.j),
				seats.gunner_unit != NONE, seats.passenger_unit != NONE, (int)brain->goal_kind, (int)brain->goal_reason,
				brain->goal_point.x, brain->goal_point.y, brain->goal_point.z,
				bots_distance2d(&vehicle->object.position, &brain->goal_point), (int)brain->drive_parked_ticks,
				(int)brain->route_position, (int)brain->route_count, (int)brain->destination, (int)brain->from_waypoint);
		}
		bots_log("bots vehicles: at %ld s: %d on foot, %d driving, %d gunning, %d riding; %.1f bot-s driving, %.1f parked, "
			"%ld circles of %ld windows (%ld Warthogs'); %ld chosen after spawning; %ld grabs; score %ld:%ld",
			(long)(game_time_get() / BOTS_TICKS_PER_SECOND), (int)seated[_bots_seat_none], (int)seated[1],
			(int)seated[_bots_seat_gunner], (int)seated[_bots_seat_other],
			(double)bots_move_counts.driving / BOTS_TICKS_PER_SECOND, (double)bots_move_counts.parked / BOTS_TICKS_PER_SECOND,
			bots_move_counts.orbits, bots_move_counts.windows, bots_move_counts.orbits_jeep, bots_move_counts.spawn_choices,
			bots_move_counts.grabs, game_engine ? game_engine_get_team_score(0) : 0L,
			game_engine ? game_engine_get_team_score(1) : 0L);
	}
	csmemset(&bots_move_counts, 0, sizeof(bots_move_counts));
	bots_move_counts.report_time = now;
}
#endif

#if defined(BOTS_LAB_DITHER)
/* (lab) a reversal: the way it moved over the last half second against the half second before, both at least
0.6 units, the two more than ~110 degrees apart (one counted a second at most). A goal getting no nearer: out of a
fight, not holding, its goal 1 unit no nearer in 10 s */
static struct
{
	long reversals[5], ticks[5], stall_ticks, stall_count, goal_ticks;
	long route_reversals, route_events[9];
	long reason_changes[NUMBER_OF_BOTS_REASONS][NUMBER_OF_BOTS_REASONS];
} bots_lab_dither_counts;

static void bots_lab_dither(
	struct bots_brain *brain,
	long unit_index,
	long now)
{
	real_point3d position;
	short mode = brain->target_visible ? 4 : brain->lab_mode;

	if (brain->driving || brain->seat_kind != _bots_seat_none || mode < 1 || mode > 4)
		return;
	object_get_origin(unit_index, &position);
	bots_lab_dither_counts.ticks[mode]++;
	/* (events: 1 new destination, 2 next hop, 4 goal reason, 8 walk mode, 16 new corners, 32 corners lost, 64 stuck) */
	if (brain->destination != brain->lab_last_destination)
		brain->lab_events[0] |= 1;
	else if (brain->route_position != brain->lab_last_route_position)
		brain->lab_events[0] |= 2;
	if (brain->goal_reason != brain->lab_last_reason)
	{
		brain->lab_events[0] |= 4;
		if (brain->lab_last_reason >= 0 && brain->lab_last_reason < NUMBER_OF_BOTS_REASONS && brain->goal_reason >= 0 &&
			brain->goal_reason < NUMBER_OF_BOTS_REASONS)
		{
			bots_lab_dither_counts.reason_changes[brain->lab_last_reason][brain->goal_reason]++;
		}
	}
	if (brain->lab_mode != brain->lab_last_mode)
		brain->lab_events[0] |= 8;
	if (brain->path_valid && !brain->lab_last_path_valid)
		brain->lab_events[0] |= 16;
	if (!brain->path_valid && brain->lab_last_path_valid)
		brain->lab_events[0] |= 32;
	if (brain->stuck_level)
		brain->lab_events[0] |= 64;
	brain->lab_last_destination = brain->destination;
	brain->lab_last_route_position = brain->route_position;
	brain->lab_last_reason = brain->goal_reason;
	brain->lab_last_mode = brain->lab_mode;
	brain->lab_last_path_valid = brain->path_valid;
	if (now - brain->lab_point_time >= 5 || now < brain->lab_point_time)
	{
		long n = brain->lab_point_next;
		real_point3d const *a = &brain->lab_points[(n - 6) & 7];
		real_point3d const *b = &brain->lab_points[(n - 3) & 7];
		real i1 = b->x - a->x, j1 = b->y - a->y, i2 = position.x - b->x, j2 = position.y - b->y;
		real l1 = (real)sqrt(i1 * i1 + j1 * j1), l2 = (real)sqrt(i2 * i2 + j2 * j2);

		brain->lab_point_time = now;
		if ((n % 3) == 0)
		{
			brain->lab_events[2] = brain->lab_events[1];
			brain->lab_events[1] = brain->lab_events[0];
			brain->lab_events[0] = 0;
		}
		if (n >= 6 && l1 > 0.6f && l2 > 0.6f && l1 < 3.f && l2 < 3.f &&
			i1 * i2 + j1 * j2 < -0.35f * l1 * l2 && now >= brain->lab_reversal_until)
		{
			unsigned short events = brain->lab_events[0] | brain->lab_events[1] | brain->lab_events[2];
			short bit;

			bots_lab_dither_counts.reversals[mode]++;
			brain->lab_reversal_until = now + BOTS_TICKS_PER_SECOND;
			if (mode == 3)
			{
				bots_lab_dither_counts.route_reversals++;
				for (bit = 0; bit < 8; bit++)
					if (events & (1 << bit))
						bots_lab_dither_counts.route_events[bit]++;
				if (!events)
					bots_lab_dither_counts.route_events[8]++;
				if (now - brain->lab_reversal_said > 10 * BOTS_TICKS_PER_SECOND)
				{
					brain->lab_reversal_said = now;
					{
						long k;

						for (k = n - 11; k <= n; k++)
						{
							short m = (short)(((k % 12) + 12) % 12);

							bots_log("bots lab:   ring %ld (%.2f %.2f) move (%.2f %.2f) target (%.1f %.1f) hop %d step %d/%d ev %x fl %x cause %d route %d/%d",
								k - n, brain->lab_ring[m].x, brain->lab_ring[m].y, brain->lab_ring[m].mi, brain->lab_ring[m].mj,
								brain->lab_ring[m].ti, brain->lab_ring[m].tj, (int)brain->lab_ring[m].hop, (int)brain->lab_ring[m].step,
								(int)brain->lab_ring[m].steps, (unsigned)brain->lab_ring[m].events, (unsigned)brain->lab_ring[m].flags,
								(int)brain->lab_ring[m].cause, (int)brain->lab_ring[m].position, (int)brain->lab_ring[m].count);
						}
					}
					bots_log("bots lab: route reversal at (%.1f %.1f %.1f) events %x; hop waypoint %d (%.1f %.1f %.1f) %d/%d, path %d steps %d/%d, straight %d, stuck %d, reason %d",
						position.x, position.y, position.z, events,
						brain->route_position < brain->route_count ? brain->route[brain->route_position] : -1,
						brain->route_position < brain->route_count ? bots_route.waypoints[brain->route[brain->route_position]].point.x : 0.f,
						brain->route_position < brain->route_count ? bots_route.waypoints[brain->route[brain->route_position]].point.y : 0.f,
						brain->route_position < brain->route_count ? bots_route.waypoints[brain->route[brain->route_position]].point.z : 0.f,
						(int)brain->route_position, (int)brain->route_count, (int)brain->path_valid, (int)brain->step_index,
						(int)brain->step_count, (int)brain->straight, (int)brain->stuck_level, (int)brain->goal_reason);
				}
			}
		}
		brain->lab_points[n & 7] = position;
		brain->lab_point_next = n + 1;
		{
			short hop = brain->route_position < brain->route_count ? brain->route[brain->route_position] : -1;
			real_point3d const *t = brain->path_valid && brain->step_index < brain->step_count ? &brain->steps[brain->step_index] :
				hop >= 0 ? &bots_route.waypoints[hop].point : &position;
			short k = (short)(n % 12);

			brain->lab_ring[k].x = position.x;
			brain->lab_ring[k].y = position.y;
			brain->lab_ring[k].mi = brain->move_i;
			brain->lab_ring[k].mj = brain->move_j;
			brain->lab_ring[k].ti = t->x;
			brain->lab_ring[k].tj = t->y;
			brain->lab_ring[k].hop = hop;
			brain->lab_ring[k].step = brain->path_valid ? brain->step_index : -1;
			brain->lab_ring[k].steps = brain->step_count;
			brain->lab_ring[k].events = brain->lab_events[0];
			brain->lab_ring[k].cause = brain->lab_cause;
			brain->lab_ring[k].position = brain->route_position;
			brain->lab_ring[k].count = brain->route_count;
			brain->lab_ring[k].flags = (short)((brain->target_visible ? 1 : 0) | (now < brain->sidestep_until ? 2 : 0) |
				(brain->nudge_ticks > 0 ? 4 : 0) | (now < brain->evade_until ? 8 : 0) | (brain->stuck_level << 4) |
				(brain->holding_here ? 0x100 : 0) | (brain->pickup_object != NONE ? 0x200 : 0) | (brain->lab_mode << 12));
		}
	}
	if (brain->goal_kind && !brain->target_visible && mode != 1)
	{
		real distance = bots_distance3d(&position, &brain->goal_point);

		bots_lab_dither_counts.goal_ticks++;
		if (bots_distance3d(&brain->goal_point, &brain->lab_goal_point) > 2.f || distance < brain->lab_goal_best - 1.f)
		{
			brain->lab_goal_point = brain->goal_point;
			brain->lab_goal_best = distance;
			brain->lab_goal_best_time = now;
		}
		else if (now - brain->lab_goal_best_time > 10 * BOTS_TICKS_PER_SECOND)
		{
			bots_lab_dither_counts.stall_ticks++;
			if (now - brain->lab_goal_best_time == 10 * BOTS_TICKS_PER_SECOND + 1)
				bots_lab_dither_counts.stall_count++;
			if (now - brain->lab_stall_said > 20 * BOTS_TICKS_PER_SECOND)
			{
				brain->lab_stall_said = now;
				brain->lab_trace_until = now + 4 * BOTS_TICKS_PER_SECOND;
				bots_log("bots lab: stalled: reason %d kind %d mode %d at (%.1f %.1f %.1f) goal (%.1f %.1f %.1f) %.1f away, goal waypoint %d, no route %d; hop %d/%d to %d, path %d, straight %d, stuck %d, plan retry %ld",
					(int)brain->goal_reason, (int)brain->goal_kind, (int)mode, position.x, position.y, position.z,
					brain->goal_point.x, brain->goal_point.y, brain->goal_point.z, distance, (int)brain->goal_waypoint,
					(int)brain->goal_no_route, (int)brain->route_position, (int)brain->route_count,
					brain->route_position < brain->route_count ? brain->route[brain->route_position] : -1,
					(int)brain->path_valid, (int)brain->straight, (int)brain->stuck_level, brain->plan_retry_time - now);
				if (brain->route_position >= brain->route_count)
				{
					short w;
					short reach = 0, at = bots_explore(brain, &position, now, bots_scratch.cost, bots_scratch.previous);

					for (w = 0; w < bots_route.waypoint_count; w++)
						if (bots_scratch.cost[w] != REAL_MAX)
							reach++;
					bots_log("bots lab:   reachable %d of %d from here (at %d); goal waypoint cost %s, avoid list %d %d %d %d", (int)reach,
						(int)bots_route.waypoint_count, (int)at,
						brain->goal_waypoint != NONE && bots_scratch.cost[brain->goal_waypoint] != REAL_MAX ? "ok" : "none",
						(int)brain->avoid[0], (int)brain->avoid[1], (int)brain->avoid[2], (int)brain->avoid[3]);

					for (w = 0; w < bots_route.waypoint_count; w++)
					{
						struct bots_waypoint const *wp = &bots_route.waypoints[w];
						short l, bad = 0, failed = 0;

						if (bots_distance2d(&position, &wp->point) > 2.5f || (real)fabs(wp->point.z - position.z) > 1.5f)
							continue;
						for (l = 0; l < wp->link_count; l++)
						{
							if (wp->link_failures[l] >= BOTS_LINK_FAILURES_UNUSABLE)
								bad++;
							else if (wp->link_failures[l])
								failed++;
						}
						bots_log("bots lab:   near waypoint %d (%.1f %.1f %.1f): %d links, %d unusable, %d failed, avoided %d",
							(int)w, wp->point.x, wp->point.y, wp->point.z, (int)wp->link_count, (int)bad, (int)failed,
							(int)bots_avoided(brain, w, now));
					}
				}
			}
		}
	}
	else
	{
		brain->lab_goal_best = REAL_MAX;
		brain->lab_goal_point.x = REAL_MAX;
	}
	if (now < brain->lab_trace_until && (now % 5) == 0)
	{
		short hop = brain->route_position < brain->route_count ? brain->route[brain->route_position] : -1;
		real_point3d const *step = brain->path_valid && brain->step_index < brain->step_count ? &brain->steps[brain->step_index] : NULL;

		bots_log("bots lab: trace %p t%ld (%.2f %.2f %.2f) mode %d hop %d %d/%d (%.1f %.1f %.1f) step %d/%d (%.1f %.1f) want %d straight %d stuck %d move (%.2f %.2f) push %d",
			(void *)brain, now, position.x, position.y, position.z, (int)mode, (int)hop, (int)brain->route_position, (int)brain->route_count,
			hop >= 0 ? bots_route.waypoints[hop].point.x : 0.f, hop >= 0 ? bots_route.waypoints[hop].point.y : 0.f,
			hop >= 0 ? bots_route.waypoints[hop].point.z : 0.f, (int)brain->step_index, (int)brain->step_count,
			step ? step->x : 0.f, step ? step->y : 0.f, (int)brain->wants_search, (int)brain->straight, (int)brain->stuck_level,
			brain->move_i, brain->move_j, (int)brain->push_ticks);
	}
}
#endif

static void bots_report(
	void)
{
	unsigned long now = system_milliseconds();
#if !defined(HALO_XBOX_TARGET) || defined(OXBOX_BOT_REPORT)
	short visited = 0;
	short index;
#endif

	if (!bots_log_enabled())
		return;
	if (bots_route.stuck_log_dirty && now - bots_route.stuck_log_time >= BOTS_STUCK_LOG_MILLISECONDS)
		bots_stuck_log_write();
	/* ((v1.278) the 10-second report: a server's, or an Xbox lab build's (OXBOX_BOT_REPORT). On the Xbox it took
	~3.8 KB of the always-loaded memory, and bots are measured on servers now) */
#if !defined(HALO_XBOX_TARGET) || defined(OXBOX_BOT_REPORT)
	if (!bots_route.report_time)
		bots_route.report_time = now;
	if (now - bots_route.report_time < BOTS_REPORT_MILLISECONDS)
		return;
	bots_route.report_time = now;
	if (!bots_route.ticks || !game_in_progress())
	{
		bots_route.searches = bots_route.searches_failed = bots_route.obstacle_searches = bots_route.arrivals = bots_route.give_ups = 0;
		bots_route.teleports = 0;
		bots_route.ticks = 0;
		bots_route.cycles = bots_route.search_cycles = bots_route.cycles_tick_maximum = 0;
		return;
	}
	for (index = 0; index < bots_route.waypoint_count; index++)
		visited += bots_route.waypoints[index].visited ? 1 : 0;
#if defined(OXBOX_TEST_BOTS)
	{
		static short reports;

		if (reports++ % 3 == 0)
		{
			struct object_iterator iterator;

			object_iterator_new(&iterator, _object_mask_vehicle, 0);
			while (object_iterator_next(&iterator))
			{
				struct object_datum *vehicle = object_get(iterator.index);
				struct bots_seats seats;

				bots_vehicle_seats(iterator.index, &seats);
				bots_log("bots: vehicle %lx type %d at (%.1f %.1f %.1f) up %.2f, driver %s, gunner %s, %d of %d other seats taken",
					iterator.index, (int)vehicle_bot_type(iterator.index), vehicle->object.position.x,
					vehicle->object.position.y, vehicle->object.position.z, vehicle->object.up.k,
					seats.driver == NONE ? "-" : seats.driver_unit == NONE ? "empty" : "in",
					seats.gunner == NONE ? "-" : seats.gunner_unit == NONE ? "empty" : "in",
					(int)(seats.passengers - seats.passengers_free), (int)seats.passengers);
			}
		}
	}
#endif
	{
		long now_ticks = game_time_get();
		short planless = 0, waiting = 0, straight = 0, stuck = 0;
		long slowest = 0;

		for (index = 0; index < BOTS_PLAYERS; index++)
		{
			struct bots_brain const *brain = &bots_brains[index];

			if (brain->unit_index == NONE || brain->active_time < now_ticks - BOTS_TICKS_PER_SECOND)
				continue;
			planless += brain->route_position >= brain->route_count ? 1 : 0;
			waiting += brain->wants_search ? 1 : 0;
			straight += !brain->path_valid && brain->route_position < brain->route_count ? 1 : 0;
			stuck += brain->stuck_level > 0 ? 1 : 0;
			if (now_ticks - brain->arrival_time > slowest)
				slowest = now_ticks - brain->arrival_time;
#if defined(OXBOX_TEST_BOTS)
			if (now_ticks - brain->arrival_time > 20 * BOTS_TICKS_PER_SECOND && brain->route_position >= brain->route_count)
			{
				bots_log("bots: slot %d: %ld s since a waypoint, at (%.1f %.1f %.1f) with nowhere to go", (int)index,
					(now_ticks - brain->arrival_time) / BOTS_TICKS_PER_SECOND,
					brain->last_position.x, brain->last_position.y, brain->last_position.z);
			}
			else if (now_ticks - brain->arrival_time > 20 * BOTS_TICKS_PER_SECOND)
			{
				struct bots_waypoint const *target = &bots_route.waypoints[brain->route[brain->route_position]];

				bots_log("bots: slot %d: %ld s since a waypoint, at (%.1f %.1f %.1f) heading for %d (%.1f %.1f %.1f), "
					"hop %d of %d, corners %d of %d%s, stuck %d", (int)index,
					(now_ticks - brain->arrival_time) / BOTS_TICKS_PER_SECOND,
					brain->last_position.x, brain->last_position.y, brain->last_position.z,
					(int)brain->route[brain->route_position], target->point.x, target->point.y, target->point.z,
					(int)brain->route_position + 1, (int)brain->route_count, (int)brain->step_index,
					(int)(brain->path_valid ? brain->step_count : 0), brain->path_finishes ? "" : " (more)",
					(int)brain->stuck_level);
			}
#endif
		}
#if defined(OXBOX_TEST_BOTS)
		for (index = 0; index < BOTS_PLAYERS; index++)
		{
			struct bots_brain const *brain = &bots_brains[index];

			if (brain->unit_index == NONE || brain->active_time < now_ticks - BOTS_TICKS_PER_SECOND || !brain->goal_reason)
				continue;
			bots_log("bots: slot %d: goal %d (reason %d) at (%.1f %.1f %.1f), %.1f away, %s, %s, route %d/%d to %d, from (%.1f %.1f %.1f)",
				(int)index, (int)brain->goal_kind, (int)brain->goal_reason, brain->goal_point.x, brain->goal_point.y,
				brain->goal_point.z, bots_distance3d(&brain->last_position, &brain->goal_point),
				brain->goal_visible ? "in sight" : "out of sight", brain->goal_direct_since ? "straight" : "by route",
				(int)brain->route_position, (int)brain->route_count, (int)brain->destination,
				brain->last_position.x, brain->last_position.y, brain->last_position.z);
		}
#endif
#if defined(BOTS_LAB_DITHER)
		{
			long *r = bots_lab_dither_counts.reversals, *t = bots_lab_dither_counts.ticks;
#define BOTS_LAB_PER_MINUTE(k) (t[k] ? (double)r[k] * 60.f * BOTS_TICKS_PER_SECOND / (double)t[k] : 0.)
			bots_log("bots lab: reversals a bot-minute: holding %.1f (%ld s), goal %.1f (%ld s), route %.1f (%ld s), fighting %.1f (%ld s); goals stalled %.1f%% of %ld s (%ld times)",
				BOTS_LAB_PER_MINUTE(1), t[1] / BOTS_TICKS_PER_SECOND, BOTS_LAB_PER_MINUTE(2), t[2] / BOTS_TICKS_PER_SECOND,
				BOTS_LAB_PER_MINUTE(3), t[3] / BOTS_TICKS_PER_SECOND, BOTS_LAB_PER_MINUTE(4), t[4] / BOTS_TICKS_PER_SECOND,
				bots_lab_dither_counts.goal_ticks ? 100. * bots_lab_dither_counts.stall_ticks / bots_lab_dither_counts.goal_ticks : 0.,
				bots_lab_dither_counts.goal_ticks / BOTS_TICKS_PER_SECOND, bots_lab_dither_counts.stall_count);
#undef BOTS_LAB_PER_MINUTE
			bots_log("bots lab: %ld route reversals after: destination %ld, next hop %ld, goal %ld, mode %ld, corners %ld, corners lost %ld, stuck %ld, nothing %ld",
				bots_lab_dither_counts.route_reversals, bots_lab_dither_counts.route_events[0], bots_lab_dither_counts.route_events[1],
				bots_lab_dither_counts.route_events[2], bots_lab_dither_counts.route_events[3], bots_lab_dither_counts.route_events[4],
				bots_lab_dither_counts.route_events[5], bots_lab_dither_counts.route_events[6], bots_lab_dither_counts.route_events[8]);
			{
				short a, b;
				char line[256];
				long used = 0;

				line[0] = 0;

				for (a = 0; a < NUMBER_OF_BOTS_REASONS; a++)
					for (b = 0; b < NUMBER_OF_BOTS_REASONS; b++)
						if (bots_lab_dither_counts.reason_changes[a][b] && used < 230)
							used += halo_linux_snprintf(line + used, sizeof(line) - used, "%d>%d:%ld ", (int)a, (int)b,
								bots_lab_dither_counts.reason_changes[a][b]);
				line[used < 255 ? used : 255] = 0;
				bots_log("bots lab: goal changes %s", line);
			}
			memset(&bots_lab_dither_counts, 0, sizeof(bots_lab_dither_counts));
			bots_log("bots lab: %ld waypoints passed by, %ld near enough, %ld hops kept, %ld edge stops", bots_route.passed_through,
				bots_route.near_enough, bots_route.hops_kept, bots_route.edge_stops);
			bots_route.passed_through = bots_route.near_enough = bots_route.hops_kept = 0;
			bots_route.edge_stops = 0;
		}
#endif
		bots_log("bots 10s:%d planless, %d await search, %d no corners, %d stuck; longest off a waypoint %ld s", planless, waiting, straight, stuck, slowest / BOTS_TICKS_PER_SECOND);
		bots_log("bots 10s:fight: %ld seen, %ld firing, %ld grenades, %ld melee, %ld pickups; walk most %.2f ms (search %.2f), fight %.2f",
			bots_route.sightings, bots_route.firing_ticks, bots_route.grenades, bots_route.melees, bots_route.pickups,
			(double)bots_route.walk_cycles_maximum / 733000.0, (double)bots_route.search_cycles_maximum / 733000.0,
			(double)bots_route.fight_cycles_maximum / 733000.0);
		bots_log("bots 10s:move: %ld jumps (%ld crouch), %ld over, %ld crouched; straight %ld up %ld down %ld done; %ld under ramps; look %.2f ms",
			bots_route.jumps, bots_route.crouch_jumps, bots_route.jumps_landed, bots_route.crouches,
			bots_route.straight_up, bots_route.straight_down, bots_route.straight_done, bots_route.overhangs,
			(double)bots_route.probe_cycles / 733000.0 / (double)bots_route.ticks);
		if (game_engine_get_variant() && game_engine_get_variant()->game_engine_index != game_engine_slayer)
		{
			long const *counts = bots_route.goal_counts;

			/* (a count a third of a second: bot-s x 3) */
			bots_log("bots 10s:goals (bot-s): carry %ld (%ld dropped), take %ld, return %ld, hunt %ld, escort %ld, defend %ld, hill/race %ld, none %ld",
				counts[_bots_reason_carry] / 3, bots_route.carrier_drops, counts[_bots_reason_take] / 3, counts[_bots_reason_return] / 3,
				counts[_bots_reason_hunt] / 3, counts[_bots_reason_escort] / 3, counts[_bots_reason_defend] / 3,
				counts[_bots_reason_hill] / 3, counts[_bots_reason_none] / 3);
		}
		bots_log("bots 10s:%s: %ld bot-s for power items (%ld got), %ld retreats, %ld regroups",
			bots_skill()->name, bots_route.goal_counts[_bots_reason_item] / 3, bots_route.items_taken, bots_route.retreats,
			bots_route.regroups);
		bots_route.items_taken = bots_route.retreats = bots_route.regroups = 0;
#if !defined(HALO_XBOX_TARGET)
		{
			long const *bots = bots_route.spread_bots, *deaths = bots_route.spread_deaths, *trips = bots_route.hot_trips;

			if (bots_route.ctf_base_valid[0] && bots_route.ctf_base_valid[1])
			{
				bots_log("bots 10s:spread (tenths, flag base 0 to 1): bots %ld %ld %ld %ld %ld %ld %ld %ld %ld %ld; deaths %ld %ld %ld %ld %ld %ld %ld %ld %ld %ld",
					bots[0], bots[1], bots[2], bots[3], bots[4], bots[5], bots[6], bots[7], bots[8], bots[9],
					deaths[0], deaths[1], deaths[2], deaths[3], deaths[4], deaths[5], deaths[6], deaths[7], deaths[8], deaths[9]);
			}
			if (bots_route.hold_ticks)
			{
				bots_log("bots 10s:hot spots: %ld bot-ticks holding (%ld on the way), chosen: fight %ld, middle %ld, enemy spawns %ld",
					bots_route.hold_ticks, bots_route.hold_outside, trips[0], trips[1], trips[2]);
			}
			csmemset(bots_route.spread_bots, 0, sizeof(bots_route.spread_bots));
			csmemset(bots_route.spread_deaths, 0, sizeof(bots_route.spread_deaths));
			csmemset(bots_route.hot_trips, 0, sizeof(bots_route.hot_trips));
			bots_route.hold_ticks = bots_route.hold_outside = 0;
		}
#endif
		bots_log("bots 10s:vehicles: %ld in, %ld out (%ld goal), %.1f bot-s driving, %.1f gunning, %ld reversed (%ld turn), %ld to fights; %ld bot-s fetching", bots_route.vehicle_entries,
			bots_route.vehicle_exits, bots_route.objective_dismounts,
			(double)bots_route.driving_ticks / BOTS_TICKS_PER_SECOND, (double)bots_route.gunning_ticks / BOTS_TICKS_PER_SECOND,
			bots_route.vehicle_reverses, bots_route.turn_reverses, bots_route.fight_drives,
			bots_route.goal_counts[_bots_reason_vehicle] / 3);
		bots_route.vehicle_entries = bots_route.vehicle_exits = bots_route.driving_ticks = bots_route.gunning_ticks = 0;
		bots_route.vehicle_reverses = bots_route.objective_dismounts = bots_route.turn_reverses = bots_route.fight_drives = 0;
		bots_log("bots 10s:%.1f bot-s firing aboard, %ld crew waits (%ld vain); %ld switches (%ld done), %ld reloads; %ld scopes; %ld dodges",
			(double)bots_route.vehicle_firing_ticks / BOTS_TICKS_PER_SECOND, bots_route.crew_waits, bots_route.crew_gave_up,
			bots_route.weapon_switches, bots_route.weapon_switches_done, bots_route.reloads, bots_route.scouts,
			bots_route.evades);
#if defined(BOTS_LAB_DRIVE)
		{
			static char const *const kinds[4] = { "warthog", "scorpion", "ghost", "other" };
			short k;

			for (k = 0; k < 4; k++)
			{
				long n = bots_drive_lab.ticks[k];
				long *r = bots_drive_lab.reasons[k];

				if (!n)
					continue;
				bots_log("bots lab: drive %s %.1f s: speed %.3f (top %.3f), under 0.05 %ld%%, over 0.15 %ld%%, turn %.2f, walk %.1f; "
					"full %ld%% turn %ld%% none %ld%% back %ld%% (%ld started) park %ld%% hold %ld%% stuck %ld%% aims %ld%%",
					kinds[k], (double)n / BOTS_TICKS_PER_SECOND, bots_drive_lab.speed[k] / n, bots_drive_lab.top[k],
					100 * bots_drive_lab.slow[k] / n, 100 * bots_drive_lab.fast[k] / n, bots_drive_lab.turn[k] / n,
					bots_drive_lab.walk[k] / n,
					100 * r[_drive_lab_free] / n, 100 * r[_drive_lab_turn] / n, 100 * r[_drive_lab_none] / n,
					100 * r[_drive_lab_turn_back] / n, r[_drive_lab_back_start], 100 * r[_drive_lab_park] / n,
					100 * r[_drive_lab_hold] / n, 100 * r[_drive_lab_stuck] / n, 100 * r[_drive_lab_aims] / n);
				{
					static char const *const names[] = { "full", "turn", "none", "back", "-", "park", "hold", "stuck", "aims" };
					char line[256];
					short w, at = 0;

					for (w = 0; w < _drive_lab_reasons; w++)
						if (r[w] && w != _drive_lab_back_start)
							at += (short)sprintf(line + at, " %s %.3f", names[w], bots_drive_lab.reason_speed[k][w] / r[w]);
					bots_log("bots lab: drive %s speeds:%s; hold for a gunner %ld%%", kinds[k], at ? line : "",
						r[_drive_lab_hold] ? 100 * bots_drive_lab.hold_gunner[k] / r[_drive_lab_hold] : 0);
				}
			}
			{
				short k2, w;

				for (k2 = 0; k2 < 2; k2++)
				{
					char line[256];
					short at = 0;

					for (w = 0; w <= _drive_lab_reasons; w++)
						if (bots_drive_lab.slow_eps[k2][w])
							at += (short)sprintf(line + at, " %d:%ld/%.1f", w, bots_drive_lab.slow_eps[k2][w],
								(double)bots_drive_lab.slow_ticks[k2][w] / BOTS_TICKS_PER_SECOND);
					if (at)
						bots_log("bots lab: slow at full %s by before:%s", k2 ? "scorpion" : "warthog", line);
				}
			}
			bots_log("bots lab: crew waits: first %ld (%.1f s, %ld gave up), crew lost %ld (%.1f s, %ld gave up)",
				bots_drive_lab.kind_waits[0], (double)bots_drive_lab.kind_ticks[0] / BOTS_TICKS_PER_SECOND, bots_drive_lab.kind_gave_up[0],
				bots_drive_lab.kind_waits[1], (double)bots_drive_lab.kind_ticks[1] / BOTS_TICKS_PER_SECOND, bots_drive_lab.kind_gave_up[1]);
			csmemset(&bots_drive_lab, 0, sizeof(bots_drive_lab));
		}
#endif
		bots_log("bots 10s:%ld seats missed; %ld went round parked; %ld left slow ones; %ld stuck rerouted",
			bots_route.seat_misses, bots_route.went_around, bots_route.slow_exits, bots_route.stuck_reroutes);
		bots_route.stuck_reroutes = 0;
		bots_route.crew_gave_up = bots_route.seat_misses = bots_route.went_around = bots_route.slow_exits = 0;
		bots_route.vehicle_firing_ticks = bots_route.crew_waits = bots_route.weapon_switches = bots_route.reloads = 0;
		bots_route.weapon_switches_done = 0;
		bots_route.scouts = bots_route.evades = 0;
		csmemset(bots_route.goal_counts, 0, sizeof(bots_route.goal_counts));
		bots_route.jumps = bots_route.crouch_jumps = bots_route.jumps_landed = bots_route.crouches = 0;
		bots_route.straight_up = bots_route.straight_down = bots_route.straight_done = bots_route.overhangs = 0;
		bots_route.probe_cycles = 0;
		bots_route.walk_cycles_maximum = bots_route.search_cycles_maximum = bots_route.fight_cycles_maximum = 0;
		bots_route.sightings = bots_route.firing_ticks = bots_route.grenades = bots_route.melees = bots_route.pickups = 0;
		bots_route.carrier_drops = 0;
#if defined(OXBOX_TEST_BOTS) || defined(BOTS_LAB_SEARCH)
		bots_log("bots 10s:failed searches: %ld no path, %ld ledges, %ld no closer; %ld onto teleporters; "
			"%ld kept off a cliff", bots_route.failed_no_path, bots_route.failed_ledge, bots_route.failed_stall,
			bots_route.teleport_hops, bots_route.edge_stops);
#if defined(BOTS_LAB_SEARCH)
		bots_log("bots lab: obstacle failures: %ld a biped by the waypoint, %ld one by the bot, %ld other",
			bots_route.lab_goal_crowded, bots_route.lab_start_crowded, bots_route.lab_other);
		bots_route.lab_goal_crowded = bots_route.lab_start_crowded = bots_route.lab_other = 0;
		bots_log("bots lab: plan retries without objects %ld (%ld found)", bots_route.lab_retries, bots_route.lab_retries_found);
		bots_route.lab_retries = bots_route.lab_retries_found = 0;
		bots_log("bots lab: crowd (by waypoint/by bot/clear): no path %ld %ld %ld, no closer %ld %ld %ld, ledge %ld %ld %ld",
			bots_lab_crowd_counts[0][0], bots_lab_crowd_counts[0][1], bots_lab_crowd_counts[0][2],
			bots_lab_crowd_counts[1][0], bots_lab_crowd_counts[1][1], bots_lab_crowd_counts[1][2],
			bots_lab_crowd_counts[2][0], bots_lab_crowd_counts[2][1], bots_lab_crowd_counts[2][2]);
		csmemset(bots_lab_crowd_counts, 0, sizeof(bots_lab_crowd_counts));
		bots_log("bots lab: discs: build failed: start in %ld, goal in %ld, elsewhere %ld, none %ld; no steps: %ld %ld %ld %ld",
			bots_lab_disc_counts[0], bots_lab_disc_counts[1], bots_lab_disc_counts[2], bots_lab_disc_counts[3],
			bots_lab_disc_counts[4], bots_lab_disc_counts[5], bots_lab_disc_counts[6], bots_lab_disc_counts[7]);
		csmemset(bots_lab_disc_counts, 0, sizeof(bots_lab_disc_counts));
#endif
		bots_route.failed_no_path = bots_route.failed_ledge = bots_route.failed_stall = bots_route.teleport_hops = 0;
		bots_route.edge_stops = 0;
#endif
		if (bots_route.gap_hops || bots_route.gap_links_found || bots_route.vehicle_links_learned)
			bots_log("bots 10s:gaps: %ld jump links, %ld hops, %ld edge jumps; %ld vehicle misfits", bots_route.gap_links_found, bots_route.gap_hops, bots_route.gap_jumps,
				bots_route.vehicle_links_learned);
		bots_route.gap_links_found = bots_route.gap_hops = bots_route.gap_jumps = bots_route.vehicle_links_learned = 0;
	}
	/* (the Xbox's processor: 733 MHz) */
	bots_log("bots 10s:%d walking, %ld searches (%ld failed, %ld for props), %ld arrived (%ld teleported), %ld gave up; teleporters: %ld waits (%ld gave up), %ld stepped back, %ld stepped off; %d/%d waypoints seen; %.2f ms/tick (search %.2f), most %.2f",
		bots_route.walking, bots_route.searches, bots_route.searches_failed, bots_route.obstacle_searches,
		bots_route.arrivals, bots_route.teleports,
		bots_route.give_ups, bots_route.teleport_waits, bots_route.teleport_wait_give_ups, bots_route.teleport_rearms,
		bots_route.teleport_step_offs,
		visited, bots_route.waypoint_count,
		(double)bots_route.cycles / 733000.0 / (double)bots_route.ticks,
		(double)bots_route.search_cycles / 733000.0 / (double)bots_route.ticks,
		(double)bots_route.cycles_tick_maximum / 733000.0);
	bots_route.searches = bots_route.searches_failed = bots_route.obstacle_searches = bots_route.arrivals = bots_route.give_ups = 0;
	bots_route.teleports = 0;
	bots_route.teleport_waits = bots_route.teleport_wait_give_ups = bots_route.teleport_rearms = bots_route.teleport_step_offs = 0;
	bots_route.ticks = 0;
	bots_route.cycles = bots_route.search_cycles = bots_route.cycles_tick_maximum = 0;
#endif
}

/* whether this bot has waited longest for a search (of the bots playing now) */
static boolean bots_search_turn(
	struct bots_brain const *brain,
	long now)
{
	long index;

	if (bots_route.search_round == bots_route.rounds)
		return FALSE;
	for (index = 0; index < BOTS_PLAYERS; index++)
	{
		struct bots_brain const *other = &bots_brains[index];

		if (other == brain || !other->wants_search || other->active_time < now - 1 || other->wants_search_asked < now - 1)
			continue;
		if (other->wants_search_since < brain->wants_search_since ||
			(other->wants_search_since == brain->wants_search_since && other < brain))
		{
			return FALSE;
		}
	}
	return TRUE;
}

static void bots_want_search(
	struct bots_brain *brain,
	long now)
{
	if (!brain->wants_search)
	{
		brain->wants_search = TRUE;
		brain->wants_search_since = now;
	}
}

/* whether the bot's hop is a teleporter's (from the way in it reached to the way out) */
static boolean bots_teleport_hop(
	struct bots_brain const *brain)
{
	short link;

	if (brain->from_waypoint == NONE || brain->route_position >= brain->route_count)
		return FALSE;
	link = bots_link_index(brain->from_waypoint, brain->route[brain->route_position]);
	return link != NONE && TEST_FLAG(bots_route.waypoints[brain->from_waypoint].teleport_links, link);
}


/* (v1.230) the vehicle a unit is in (NULL: none) */
static struct object_datum *bots_vehicle_of(
	long unit_index)
{
	struct object_datum *unit = unit_index != NONE ? (struct object_datum *)object_try_and_get(unit_index) : NULL;

	return unit && unit->object.parent_object_index != NONE ?
		(struct object_datum *)object_try_and_get(unit->object.parent_object_index) : NULL;
}

/* at the hop's waypoint: its link walked, and the next hop (FALSE: nowhere to go on to, for now) */
static boolean bots_arrive(
	struct bots_brain *brain,
	real_point3d const *position,
	long now)
{
	short reached = brain->route[brain->route_position];

	if (brain->driving && brain->from_waypoint != NONE && brain->vehicle_type >= 0 && brain->vehicle_type < 8)
	{
		short link = bots_link_index(brain->from_waypoint, reached);

		if (link != NONE)
		{
			struct bots_waypoint *from = &bots_route.waypoints[brain->from_waypoint];

			if (TEST_FLAG(from->vehicle_bad[link], brain->vehicle_type))
				bots_learned_fact();
			from->vehicle_once[link] &= (byte)~FLAG(brain->vehicle_type);
			from->vehicle_bad[link] &= (byte)~FLAG(brain->vehicle_type);
		}
	}
	bots_link_result(brain->from_waypoint, reached, TRUE, FALSE);
	bots_link_learn(brain->from_waypoint, reached);
	bots_route.waypoints[reached].last_visit_time = now;
	bots_route.waypoints[reached].visited = TRUE;
	bots_route.arrivals++;
	if (brain->straight)
		bots_route.straight_done++;
	brain->straight = brain->straight_after = brain->gap_hop = FALSE;
	if (brain->ladder_plus_one && bots_log_enabled())
		bots_log("bots: off the ladder's top at (%.1f %.1f %.1f)", position->x, position->y, position->z);
	brain->ladder_plus_one = 0;
	brain->arrival_time = now;
	brain->from_waypoint = reached;
	brain->route_position++;
#if defined(BOTS_LAB_DITHER)
	brain->lab_cause = brain->lab_near_tick == now ? 6 : 1;
#endif

	brain->hop_deadline = 0;
#if defined(OXBOX_TEST_BOTS)
	if (bots_teleport_hop(brain))
		bots_route.teleport_hops++;
#endif
	brain->path_valid = FALSE;
	brain->wants_search = FALSE;
	brain->hop_closest = REAL_MAX;
	brain->hop_stalls = 0;
	brain->stuck_level = 0;
	brain->progress_point = *position;
	brain->progress_time = now;
	if (brain->route_position >= brain->route_count && !bots_pick_destination(brain, position, now))
	{
		brain->plan_retry_time = now + BOTS_PLAN_RETRY_TICKS;
		return FALSE;
	}
	return TRUE;
}

/* the bot's move for this tick: the direction to walk (a unit 2d vector, or zero) and the yaw to face */
/* v1.265 (HMP's training data: links whose path runs through a prop failed 30%, clear ones 8%): Halo's obstacle
avoidance (path_avoid_obstacles, in every search's path build) looks for objects only within 4 world units of a path
step's start, and a bot's step can run 40: a prop farther along was never seen. Every BOTS_OBSTACLE_STRIDE walked
along a step that still reaches past that, the way ahead (BOTS_OBSTACLE_LOOK) is looked over for an object's
pathfinding sphere near the line; one there = a search from here, whose avoidance now sees it. A path already round it
doesn't run through it, so it asks no more */
#define BOTS_OBSTACLE_REACH 4.0f            /* (path_obstacles.c's: objects within this of a step's start) */
#define BOTS_OBSTACLE_STRIDE 2.5f
#define BOTS_OBSTACLE_LOOK 6.0f
#define BOTS_OBSTACLE_SEARCH_TICKS 15       /* (not more often than every half second) */

static boolean bots_obstacle_ahead(
	long unit_index,
	real_point3d const *from,
	real_point3d const *to)
{
	struct object_datum *unit = object_get(unit_index);
	real dx = to->x - from->x, dy = to->y - from->y;
	real length = sqrtf(dx * dx + dy * dy), look, ux, uy;
	long objects[64];
	real_point3d center;
	short count, k;

	if (length <= BOTS_OBSTACLE_REACH)
		return FALSE;
	look = length < BOTS_OBSTACLE_LOOK ? length : BOTS_OBSTACLE_LOOK;
	ux = dx / length;
	uy = dy / length;
	center.x = from->x + ux * look * 0.5f;
	center.y = from->y + uy * look * 0.5f;
	center.z = from->z + (to->z - from->z) * (look / length) * 0.5f;
	count = objects_in_sphere(_object_mask_biped, FLAG(_object_type_scenery) | FLAG(_object_type_vehicle),
		&unit->object.location, &center, look * 0.5f + 3.0f, objects, (short)NUMBEROF(objects));
	for (k = 0; k < count; k++)
	{
		struct object_datum *object = object_get(objects[k]);
		struct object_definition const *definition = object_definition_get(object->definition_index);
		struct collision_model const *model;
		real_matrix4x3 world;
		short sphere;

		if (TEST_FLAG(object->object.flags, _object_invisible_bit) ||
			TEST_FLAG(definition->object.flags, _object_not_pathfinding_obstacle_bit) ||
			definition->object.collision_model.index == NONE)
		{
			continue;
		}
		model = collision_model_definition_get(definition->object.collision_model.index);
		if (model->pathfinding_spheres.count <= 0)
			continue;
		object_get_world_matrix(objects[k], &world);
		for (sphere = 0; sphere < MIN(model->pathfinding_spheres.count, 16); sphere++)
		{
			struct pathfinding_sphere const *p = TAG_BLOCK_GET_ELEMENT(&model->pathfinding_spheres, sphere,
				struct pathfinding_sphere);
			real_point3d at;
			real radius, t, side;

			/* (NONE = the object's own matrix; short in the tag, so compared as Halo's path_obstacles.c does) */
			if ((word)p->node_index != (word)NONE)
			{
				real_matrix4x3 const *node = object_get_node_matrix(objects[k], p->node_index);

				matrix4x3_transform_point(node, &p->center, &at);
				radius = p->radius * node->scale;
			}
			else
			{
				matrix4x3_transform_point(&world, &p->center, &at);
				radius = p->radius * world.scale;
			}
			/* (on the way: ahead within the look, beside the line by less than its radius and a body's, and at
			walking height, not a floor above or below) */
			t = (at.x - from->x) * ux + (at.y - from->y) * uy;
			side = (at.x - from->x) * uy - (at.y - from->y) * ux;
			if (t > 0.0f && t < look + radius && fabsf(side) < radius + 0.3f &&
				at.z + radius > from->z - 0.5f && at.z - radius < from->z + 1.5f)
			{
				return TRUE;
			}
		}
	}
	return FALSE;
}

#define BOTS_TELEPORT_EXIT_CLEAR 0.5f                         /* (v1.291) someone this near a way out blocks it (the game:
                                                                 a body where the one sent would stand) */
#define BOTS_TELEPORT_QUEUE 1.3f                              /* ... and a bot waits this far from its way in */
#define BOTS_TELEPORT_WAIT_TICKS (4 * BOTS_TICKS_PER_SECOND)  /* ... this long, then takes another route */

/* (v1.291) whether someone alive stands at a teleporter's way out: the game sends nobody through it then */
static boolean bots_teleport_exit_taken(
	real_point3d const *exit,
	long unit_index)
{
	long index;

	for (index = 0; index < BOTS_PLAYERS; index++)
	{
		struct player_datum *other = bots_player_at(index);
		real_point3d at;

		if (!other || other->unit_index == NONE || other->unit_index == unit_index || !object_try_and_get(other->unit_index) ||
			TEST_FLAG(object_get(other->unit_index)->object.damage_flags, _object_dead_bit))
		{
			continue;
		}
		object_get_origin(other->unit_index, &at);
		if (bots_distance2d(&at, exit) < BOTS_TELEPORT_EXIT_CLEAR && (real)fabs(at.z - exit->z) < 2.f)
			return TRUE;
	}
	return FALSE;
}

/* (v1.291) a teleporter's flag by its way in's waypoint (the flag dropped onto the ground): the game sends a player
whose feet come within 0.5 of the flag itself */
static boolean bots_teleport_flag(
	real_point3d const *ground,
	real_point3d *flag_position)
{
	struct scenario *scenario = global_scenario_get();
	real best = 1.f;
	boolean found = FALSE;
	long index;

	for (index = 0; index < scenario->netgame_flags.count; index++)
	{
		struct scenario_netgame_flag const *flag = TAG_BLOCK_GET_ELEMENT(&scenario->netgame_flags, index,
			struct scenario_netgame_flag);

		if (flag->type == _netgame_flag_teleporter_source && bots_distance2d(&flag->position, ground) < best)
		{
			best = bots_distance2d(&flag->position, ground);
			*flag_position = flag->position;
			found = TRUE;
		}
	}
	return found;
}

/* (v1.291) a step straight away from a point (a teleporter's pad) */
static void bots_step_away(
	struct bots_brain *brain,
	real_point3d const *position,
	real_point3d const *point)
{
	real di = position->x - point->x, dj = position->y - point->y;
	real length = (real)sqrt(di * di + dj * dj);

	if (length < 0.05f)
	{
		di = (real)cos(brain->yaw);
		dj = (real)sin(brain->yaw);
		length = 1.f;
	}
	brain->move_i = di / length;
	brain->move_j = dj / length;
	/* (not stuck: the hop waits) */
	brain->progress_point = *position;
	brain->progress_time = game_time_get();
	if (brain->hop_deadline)
		brain->hop_deadline++;
}

/* (v1.325, Llama: bots step forward, step back, as if making up their minds) a route's waypoint that's off to the side,
with the next one in plain sight on the same floor: on to the next. Over half the walkers' turnarounds came the moment
a waypoint was reached, the next lying back the way it came (a waypoint by an item, a spawn, a pillar's far side). Not
a teleporter's, a ladder's, a jump's hop, nor driving; the hop then starts from no waypoint (nothing learned of it) */
#define BOTS_PASS_LOOK_TICKS 10
#define BOTS_PASS_DETOUR 1.f                /* the way through the waypoint this much longer than straight to the next */
#define BOTS_PASS_RANGE 20.f                /* the next this near */

static void bots_pass_through(
	struct bots_brain *brain,
	long unit_index,
	real_point3d const *position,
	long now)
{
	struct bots_waypoint const *hop, *next;
	short hop_index, next_index, link;
	real to_hop, hop_to_next, to_next;
	real_point3d from, to, middle, ground;
	real_vector3d way;

	if (now < brain->pass_look_time || brain->driving || brain->ladder_plus_one || brain->gap_hop ||
		brain->route_position + 1 >= brain->route_count || bots_teleport_hop(brain))
	{
		return;
	}
	brain->pass_look_time = now + BOTS_PASS_LOOK_TICKS;
	hop_index = brain->route[brain->route_position];
	next_index = brain->route[brain->route_position + 1];
	hop = &bots_route.waypoints[hop_index];
	next = &bots_route.waypoints[next_index];
	link = bots_link_index(hop_index, next_index);
	if (hop->teleport_source || next->teleport_source ||
		(link != NONE && TEST_FLAG(hop->teleport_links | hop->jump_links | hop->climb_links, link)) ||
		bots_ladder_of(hop_index, next_index) != NONE ||
		(real)fabs(next->point.z - position->z) > 1.f || (real)fabs(hop->point.z - position->z) > 1.f)
	{
		return;
	}
	to_hop = bots_distance2d(position, &hop->point);
	hop_to_next = bots_distance2d(&hop->point, &next->point);
	to_next = bots_distance2d(position, &next->point);
	if (to_next > BOTS_PASS_RANGE || to_hop + hop_to_next - to_next < BOTS_PASS_DETOUR)
		return;
	/* (room for the whole biped on the way, knees and head; floor at its middle, no gap) */
	from = *position;
	to = next->point;
	way.i = to.x - from.x;
	way.j = to.y - from.y;
	way.k = to.z - from.z;
	from.z = position->z + 0.25f;
	if (bots_ray(&from, &way, unit_index, NULL) < 1.f)
		return;
	from.z = position->z + 0.65f;
	if (bots_ray(&from, &way, unit_index, NULL) < 1.f)
		return;
	middle.x = 0.5f * (position->x + to.x);
	middle.y = 0.5f * (position->y + to.y);
	middle.z = 0.5f * (position->z + to.z) + 0.3f;
	if (bots_ground(&middle, &ground) == NONE || (real)fabs(ground.z - (middle.z - 0.3f)) > 0.8f)
		return;
	brain->route_position++;
	brain->from_waypoint = NONE;
	brain->passed_to = next_index;
#if defined(BOTS_LAB_DITHER)
	brain->lab_cause = 2;
#endif
	brain->path_valid = FALSE;
	brain->wants_search = FALSE;
	brain->straight = brain->straight_after = brain->gap_hop = FALSE;
	brain->hop_closest = REAL_MAX;
	brain->hop_stalls = 0;
	brain->hop_deadline = 0;
	brain->stuck_level = 0;
	brain->progress_point = *position;
	brain->progress_time = now;
	bots_route.passed_through++;
}

/* (v1.325, Llama: a bot ran circles round a rock its waypoint was in) near the hop's waypoint, within BOTS_NEAR_ENOUGH on
its floor, a second without getting closer: reached. A waypoint in a rock, by a wall or on a ledge's lip can't be stood
on within BOTS_ARRIVAL_DISTANCE; the walk round it, steered off the rock by the whiskers, went on till the hop's
deadline. Not a teleporter's way in (it must be stepped on), a ladder or a jump */
#define BOTS_NEAR_ENOUGH 2.f
#define BOTS_NEAR_TICKS BOTS_TICKS_PER_SECOND

static boolean bots_near_enough(
	struct bots_brain *brain,
	real_point3d const *position,
	long now)
{
	short hop = brain->route[brain->route_position];
	struct bots_waypoint const *waypoint = &bots_route.waypoints[hop];
	real distance = bots_distance2d(position, &waypoint->point);

	if (brain->driving || bots_teleport_hop(brain) || brain->ladder_plus_one || brain->gap_hop ||
		waypoint->teleport_source || distance > BOTS_NEAR_ENOUGH || (real)fabs(position->z - waypoint->point.z) > 1.f)
	{
		brain->near_hop = NONE;
		return FALSE;
	}
	if (brain->near_hop != hop || distance < brain->near_best - 0.2f)
	{
		brain->near_hop = hop;
		brain->near_since = now;
		brain->near_best = distance;
		return FALSE;
	}
	if (now - brain->near_since < BOTS_NEAR_TICKS)
		return FALSE;
	brain->near_hop = NONE;
	bots_route.near_enough++;
#if defined(BOTS_LAB_DITHER)
	brain->lab_near_tick = now;
#endif
	return TRUE;
}

static void bots_walk(
	struct bots_brain *brain,
	long absolute_player_index,
	long unit_index,
	struct player_action *action)
{
	long now = game_time_get();
	struct bots_waypoint const *waypoint;
	real_point3d position;
	real_point3d const *target;
	real_point3d const *hop_point;
	boolean teleported, teleport_hop, teleport_near = FALSE;
	real_point3d flag_position;
	real move_i, move_j, length;
	real desired_yaw;
	long index;

	brain->move_i = brain->move_j = 0.f;
	brain->walk_has_yaw = FALSE;
	brain->walk_distance = REAL_MAX;
	object_get_origin(unit_index, &position);
	if (brain->unit_index != unit_index)
	{
		long team = bots_unit_team(unit_index);

		bots_brain_reset(brain, unit_index);
		/* ((v1.278) a team's spawns: where its bots come back to life, an average of the last few) */
		if (team >= 0 && team < 2 && game_engine_get_variant() && game_engine_get_variant()->universal_variant.teams)
		{
			real_point3d *spawn = &bots_route.team_spawn[team];

			if (!bots_route.team_spawn_count[team]++)
				*spawn = position;
			spawn->x += 0.2f * (position.x - spawn->x);
			spawn->y += 0.2f * (position.y - spawn->y);
			spawn->z += 0.2f * (position.z - spawn->z);
		}
#if defined(OXBOX_BOT_TUNING)
		bots_brain_stagger(brain, now);
#endif
		brain->last_position = position;
		brain->progress_point = position;
		brain->progress_time = now;
	}
	brain->active_time = now;
	if (brain->target_visible || brain->pickup_object != NONE)
	{
		/* (fighting, or walking to a weapon: not stuck, and the hop waits) */
		brain->progress_point = position;
		brain->progress_time = now;
		brain->stuck_level = 0;
		if (brain->hop_deadline)
			brain->hop_deadline++;
		if (brain->target_visible)
			brain->arrival_time = now;
	}
	teleported = bots_distance3d(&brain->last_position, &position) > BOTS_TELEPORT_DISTANCE;
#if defined(BOTS_LAB_TELEPORT)
	if (teleported && brain->last_position.x != 0.f)
		bots_log("bots lab: teleported from (%.2f %.2f %.2f) to (%.2f %.2f %.2f)", brain->last_position.x,
			brain->last_position.y, brain->last_position.z, position.x, position.y, position.z);
#endif
	brain->last_position = position;
	if (teleported)
	{
		/* (through a teleporter on the route: at the way out, the next hop; any other, a route from here) */
		brain->path_valid = FALSE;
		brain->straight = brain->straight_after = brain->gap_hop = FALSE;
		brain->progress_point = position;
		brain->progress_time = now;
		if (!(brain->route_position < brain->route_count &&
			bots_distance2d(&position, &bots_route.waypoints[brain->route[brain->route_position]].point) < 2.5f))
		{
			brain->route_count = 0;
		}
		else
		{
			bots_route.teleports++;
		}
	}

	/* an objective close by (or a spot to hold): straight for it, no route */
#if defined(BOTS_LAB_DITHER)
	brain->lab_mode = 3;
#endif
	if (bots_goal_walk(brain, &position, now))
		return;

	if (brain->route_position >= brain->route_count)
	{
		if (now < brain->plan_retry_time)
			return;
		if (!bots_pick_destination(brain, &position, now))
		{
			brain->plan_retry_time = now + BOTS_PLAN_RETRY_TICKS;
			return;
		}
		teleported = FALSE;
	}
	waypoint = &bots_route.waypoints[brain->route[brain->route_position]];

	/* at the hop's waypoint (or out of the hop's teleporter): the next hop */
	if (teleported ||
		(!bots_teleport_hop(brain) && !(brain->ladder_plus_one && !brain->ladder_topped) &&
			bots_distance2d(&position, &waypoint->point) < (brain->driving ? BOTS_DRIVE_ARRIVAL : BOTS_ARRIVAL_DISTANCE) &&
			(real)fabs(position.z - waypoint->point.z) < (brain->driving ? 3.f : 1.5f)) ||
		bots_near_enough(brain, &position, now))
	{
		if (!bots_arrive(brain, &position, now))
			return;
		waypoint = &bots_route.waypoints[brain->route[brain->route_position]];
	}
	/* (a teleporter's hop: onto its way in, the waypoint the bot just reached) */
#if !defined(BOTS_LAB_NO_PASS_THROUGH)
	bots_pass_through(brain, unit_index, &position, now);
	waypoint = &bots_route.waypoints[brain->route[brain->route_position]];
#endif
	teleport_hop = bots_teleport_hop(brain);
	hop_point = teleport_hop ? &bots_route.waypoints[brain->from_waypoint].point : &waypoint->point;
#if defined(BOTS_LAB_TELEPORT)
	if (teleport_hop && bots_distance2d(&position, hop_point) < 2.f)
	{
		if (!brain->lab_tele_since)
			brain->lab_tele_since = now;
		else if (now - brain->lab_tele_since == 3 * BOTS_TICKS_PER_SECOND)
			bots_log("bots lab: teleporter wait 3 s: bot at (%.2f %.2f %.2f), way in (%.2f %.2f %.2f): across %.2f, up %.2f; stuck %d, path %d, straight %d, target %d",
				position.x, position.y, position.z, hop_point->x, hop_point->y, hop_point->z,
				bots_distance2d(&position, hop_point), position.z - hop_point->z, (int)brain->stuck_level,
				(int)brain->path_valid, (int)brain->straight, (int)brain->target_visible);
	}
	else
		brain->lab_tele_since = 0;
#endif
	/* (v1.291, Llama: bots side-stepped by Freshy's Pizzeria's teleporters instead of going through) the game sends
	nobody through a teleporter while someone stands at its way out, telefrags whoever stands there 3 s (game_engine.c,
	players.c), and doesn't send a player from the pad it came out on until it has been a world unit away
	(teleporter_index). On a pad that works both ways the way out is the other's way in: bots came out on it and
	stood there for a route back through it, or waited on both pads at once, each holding the other off */
	if (!brain->driving)
	{
		struct player_datum const *player = bots_player_at(absolute_player_index);

		/* (someone is trying to come through where this bot stands: off it) */
		if (player && player->telefrag_timeout > 0 && !teleport_hop)
		{
			short nearest = NONE;
			real best = 1.5f;

			for (index = 0; index < bots_route.waypoint_count; index++)
			{
				struct bots_waypoint const *pad = &bots_route.waypoints[index];

				if ((pad->teleport_source || pad->teleport_target) && bots_distance2d(&position, &pad->point) < best)
				{
					best = bots_distance2d(&position, &pad->point);
					nearest = (short)index;
				}
			}
			if (nearest != NONE)
			{
				if (!brain->teleport_clearing)
					bots_route.teleport_step_offs++;
				brain->teleport_clearing = TRUE;
				bots_step_away(brain, &position, &bots_route.waypoints[nearest].point);
				return;
			}
		}
		brain->teleport_clearing = FALSE;
		if (teleport_hop)
		{
			real near = bots_distance2d(&position, hop_point);

			/* (out of the pad it came out on, first: a world unit away, then back on) */
			if (player && player->teleporter_index != NONE && near < 1.3f)
			{
				if (!brain->teleport_rearming)
					bots_route.teleport_rearms++;
				brain->teleport_rearming = TRUE;
				bots_step_away(brain, &position, hop_point);
				return;
			}
			brain->teleport_rearming = FALSE;
			/* (its way out taken: waiting off the pad, then another way) */
			if (near < BOTS_TELEPORT_QUEUE + 1.f && bots_teleport_exit_taken(&waypoint->point, unit_index))
			{
				if (!brain->teleport_wait_since)
				{
					brain->teleport_wait_since = now;
					bots_route.teleport_waits++;
				}
				if (now - brain->teleport_wait_since > BOTS_TELEPORT_WAIT_TICKS)
				{
					bots_route.teleport_wait_give_ups++;
					brain->teleport_wait_since = 0;
					bots_avoid(brain, brain->from_waypoint, now);
					brain->route_count = 0;
					brain->path_valid = FALSE;
					brain->hop_deadline = 0;
					brain->plan_retry_time = now;
					return;
				}
				if (near < BOTS_TELEPORT_QUEUE)
					bots_step_away(brain, &position, hop_point);
				else
				{
					brain->progress_point = position;
					brain->progress_time = now;
					if (brain->hop_deadline)
						brain->hop_deadline++;
				}
				return;
			}
			brain->teleport_wait_since = 0;
			/* (onto the pad: only feet within 0.5 of the teleporter's flag are sent, and a flag can be tucked against
			the level (Freshy's Pizzeria's, at the foot of a counter 0.65 high: reached from its open side only). Near
			it a stuck bot searches again rather than jumping (its jump put bots up on the counter, out of the game's
			reach); one up on something over the flag steps off it; close in, straight at the flag; under a flag in the
			air, a jump for it) */
			if (near < 1.5f && bots_teleport_flag(hop_point, &flag_position))
			{
				real across = bots_distance2d(&position, &flag_position);

				teleport_near = TRUE;
				if (position.z > flag_position.z + 0.4f && across < 1.2f)
				{
					bots_step_away(brain, &position, &flag_position);
					return;
				}
				if (across >= 0.8f)
					goto walk_on;
				if (across < 0.35f && flag_position.z > position.z + 0.45f && !brain->jump)
				{
					brain->jump = TRUE;
					brain->jump_crouch = TRUE;
					brain->jump_time = now;
					brain->jump_start_z = position.z;
					brain->jump_goal = 0.f;
				}
				/* (at its way in: the open side's spot, or the flag's ground) */
				across = bots_distance2d(&position, hop_point);
				if (across > 0.05f)
				{
					brain->move_i = (hop_point->x - position.x) / across;
					brain->move_j = (hop_point->y - position.y) / across;
				}
				brain->stuck_level = 0;
				brain->progress_point = position;
				brain->progress_time = now;
				return;
			}
		}
	}
walk_on:

	/* (v1.230) a driver: straight at the furthest of the next few waypoints on its route it sees (a vehicle's height
	clear, within BOTS_DRIVE_LOOK), the hops before it skipped; none seen, Halo's search as before. A person's
	waypoints round a base kept a vehicle against its walls, and the search's path took it round corners too tight
	for it: drivers crept about their own base */
	if (brain->driving && !brain->flying && !teleport_hop && now >= brain->drive_look_time)
	{
		short last = brain->route_position + BOTS_DRIVE_LOOK_HOPS < brain->route_count ?
			brain->route_position + BOTS_DRIVE_LOOK_HOPS : brain->route_count - 1;
		short seen = NONE, k;

		brain->drive_look_time = now + BOTS_TICKS_PER_SECOND / 3;
		for (k = last; k >= brain->route_position && seen == NONE; k--)
		{
			real_point3d const *point = &bots_route.waypoints[brain->route[k]].point;
			real_point3d from = position;
			real_vector3d way;

			if (bots_distance2d(&position, point) > BOTS_DRIVE_LOOK)
				continue;
			from.z += 1.f;
			way.i = point->x - from.x;
			way.j = point->y - from.y;
			way.k = point->z + 1.f - from.z;
			if (bots_ray(&from, &way, unit_index, NULL) >= 1.f)
				seen = k;
		}
		if (seen != NONE)
		{
			if (seen > brain->route_position)
			{
				/* (no link learned from the skip: from no waypoint) */
				brain->route_position = seen;
				brain->from_waypoint = NONE;
				brain->hop_deadline = 0;
				brain->hop_closest = REAL_MAX;
				brain->hop_stalls = 0;
				waypoint = &bots_route.waypoints[brain->route[brain->route_position]];
				hop_point = &waypoint->point;
			}
			bots_go_straight(brain, &position, hop_point);
		}
		else if (brain->straight)
		{
			brain->straight = FALSE;
			bots_want_search(brain, now);
		}
	}

	/* a hop that takes too long (bots pushing each other, or a path the bot can't follow): given up */
	if (!brain->hop_deadline)
	{
		brain->hop_deadline = now + (long)((BOTS_HOP_SECONDS_BASE + bots_distance3d(&position, hop_point)) *
			BOTS_TICKS_PER_SECOND);
	}
	else if (now > brain->hop_deadline)
	{
		bots_route.give_ups++;
		bots_stuck_log_add(&position, hop_point);
		bots_hop_failed(brain, now, FALSE);
		bots_avoid(brain, brain->destination, now);
		brain->stuck_level = 0;
		brain->plan_retry_time = now + BOTS_PLAN_RETRY_TICKS / 2;
		return;
	}

	/* a ladder's hop (a new route's, or the same climb's again after a new route): up it now, not after a search */
	if (!brain->ladder_plus_one && !brain->driving && !teleport_hop && brain->from_waypoint != NONE)
	{
		short ladder = bots_ladder_of(brain->from_waypoint, brain->route[brain->route_position]);

		if (ladder != NONE)
		{
			bots_ladder_engage(brain, ladder, &position, now);
			hop_point = &waypoint->point;
		}
	}

	/* the corners: the next one, and a search when they run out */
	if (teleport_hop)
	{
		brain->path_valid = FALSE;
		brain->wants_search = FALSE;
	}
	else if (brain->path_valid)
	{
		while (brain->step_index < brain->step_count &&
			bots_distance2d(&position, &brain->steps[brain->step_index]) < BOTS_STEP_DISTANCE)
		{
			brain->step_index++;
		}
		if (brain->step_index >= brain->step_count)
		{
			brain->path_valid = FALSE;
			/* (corners to the foot of a ledge, or the edge of a drop: then straight on) */
			if (brain->straight_after)
				bots_go_straight(brain, &position, hop_point);
			else
				bots_want_search(brain, now);
		}
		/* (v1.265: a prop farther along the step than the search's avoidance looked: bots_obstacle_ahead) */
		else if (!brain->driving && bots_distance2d(&position, &brain->obstacle_look_from) >= BOTS_OBSTACLE_STRIDE)
		{
			brain->obstacle_look_from = position;
			if (now - brain->obstacle_search_at >= BOTS_OBSTACLE_SEARCH_TICKS &&
				bots_obstacle_ahead(unit_index, &position, &brain->steps[brain->step_index]))
			{
				brain->obstacle_search_at = now;
				bots_route.obstacle_searches++;
				bots_want_search(brain, now);
			}
		}
	}
	else if (!brain->straight)
	{
		bots_want_search(brain, now);
	}
	if (brain->wants_search)
		brain->wants_search_asked = now;
	if (brain->wants_search && bots_search_turn(brain, now))
	{
		bots_search(brain, unit_index, now);
		if (brain->route_position >= brain->route_count)
			return;
		waypoint = &bots_route.waypoints[brain->route[brain->route_position]];
		hop_point = &waypoint->point;
	}
	target = brain->path_valid && brain->step_index < brain->step_count ? &brain->steps[brain->step_index] : hop_point;
#if defined(OXBOX_BOT_MOVE_COUNT)
	brain->lab_blind = target == hop_point && !brain->straight && !teleport_hop && !brain->ladder_plus_one;
#endif

	/* up a ladder: along its facing, into it, until the feet are above the top end (a climbable surface walks a biped
	up while it pushes into it); then on to the top end, with a jump off the ladder's top */
	if (brain->ladder_plus_one && !brain->ladder_topped)
	{
		short ladder = (short)(brain->ladder_plus_one - 1);

		if (ladder >= bots_route.ladder_count || bots_route.ladders[ladder].from != brain->from_waypoint ||
			brain->route_position >= brain->route_count ||
			brain->route[brain->route_position] != bots_route.ladders[ladder].to)
		{
			if (bots_log_enabled())
				bots_log("bots: off a ladder early (%.1f %.1f %.1f)", position.x, position.y,
					position.z);
			brain->ladder_plus_one = 0;
		}
		else if (position.z > waypoint->point.z + BOTS_LADDER_TOP_MARGIN)
		{
			if (bots_log_enabled())
				bots_log("bots: up the ladder at (%.1f %.1f %.1f) in %.1f s", position.x, position.y, position.z,
					(real)(now - brain->arrival_time) / BOTS_TICKS_PER_SECOND);
			brain->ladder_topped = TRUE;
			brain->jump = TRUE;
			brain->jump_crouch = FALSE;
			brain->jump_time = now;
			brain->jump_start_z = position.z;
			brain->jump_goal = 0.f;
		}
		else
		{
			/* (not stuck: the hop's deadline is the limit) */
			brain->ladder_seen = now;
			brain->progress_point = position;
			brain->progress_time = now;
			brain->stuck_level = 0;
			/* (into it along its facing, and back onto the line through the foot node: a bot that arrived beside it
			isn't walking into the alcove's side) */
			real_point3d const *foot = &bots_route.ladders[ladder].foot;
			real face_i = bots_route.ladders[ladder].i, face_j = bots_route.ladders[ladder].j;
			real lateral = (position.x - foot->x) * -face_j + (position.y - foot->y) * face_i;
			real correction = lateral * 2.f > 1.f ? 1.f : lateral * 2.f < -1.f ? -1.f : lateral * 2.f;

			/* (fallen below the foot: given up, next tick) */
			if (position.z < foot->z - 1.f)
				brain->hop_deadline = now;
			/* (still on the floor, off to a side of it: to the foot first, not into the alcove's side) */
			if (position.z < foot->z + 0.5f && (real)fabs(lateral) > 0.3f)
			{
				move_i = foot->x - position.x;
				move_j = foot->y - position.y;
			}
			else
			{
				move_i = face_i + face_j * correction;
				move_j = face_j - face_i * correction;
			}
			length = (real)sqrt(move_i * move_i + move_j * move_j);
			brain->move_i = move_i / length;
			brain->move_j = move_j / length;
			brain->walk_yaw = (real)atan2(face_j, face_i);
			brain->walk_has_yaw = TRUE;
			return;
		}
	}

	/* getting unstuck: in 2 seconds, less than a world unit moved, or no closer to the same corner (sliding along
	a wall, or bots pushing each other) */
	if (now - brain->progress_time >= BOTS_PROGRESS_TICKS)
	{
		real target_distance = bots_distance3d(&position, target);
		boolean same_target = bots_distance3d(target, &brain->progress_target) < 0.01f;

		if (bots_distance3d(&position, &brain->progress_point) < BOTS_PROGRESS_DISTANCE ||
			(same_target && target_distance > brain->progress_target_distance - 0.5f))
		{
			/* ((v1.291) by a teleporter: no jumps, a new search) */
			if (teleport_near && brain->stuck_level < 2)
				brain->stuck_level = 2;
			switch (++brain->stuck_level)
			{
			case 1:
				/* (a crouch-jump: the most a biped climbs) */
				brain->jump = TRUE;
				brain->jump_crouch = TRUE;
				brain->jump_time = now;
				brain->jump_start_z = position.z;
				brain->jump_goal = 0.f;
				break;
			case 2:
				brain->sidestep_until = now + BOTS_SIDESTEP_TICKS;
				brain->sidestep_sign = (bots_random() & 1) ? 1.f : -1.f;
				brain->jump = TRUE;
				brain->jump_crouch = TRUE;
				brain->jump_time = now;
				brain->jump_start_z = position.z;
				brain->jump_goal = 0.f;
				break;
			case 3:
				brain->path_valid = FALSE;
				bots_want_search(brain, now);
				break;
			default:
				bots_route.give_ups++;
				bots_stuck_log_add(&position, &waypoint->point);
				bots_hop_failed(brain, now, FALSE);
				/* (and this destination isn't worth it for a while) */
				bots_avoid(brain, brain->destination, now);
				brain->stuck_level = 0;
				break;
			}
		}
		else
		{
			brain->stuck_level = 0;
		}
		brain->progress_point = position;
		brain->progress_target = *target;
		brain->progress_target_distance = target_distance;
		brain->progress_time = now;
	}

	move_i = target->x - position.x;
	move_j = target->y - position.y;
	length = (real)sqrt(move_i * move_i + move_j * move_j);
	if (length < 0.01f)
		return;
	brain->walk_distance = length;
	move_i /= length;
	move_j /= length;
	desired_yaw = (real)atan2(move_j, move_i);

	/* another player close ahead: around them, to the right */
	for (index = 0; index < BOTS_PLAYERS; index++)
	{
		struct player_datum *other = index != absolute_player_index ? bots_player_at(index) : NULL;
		real_point3d other_position;
		real di, dj, distance;

		if (!other || other->unit_index == NONE || !object_try_and_get(other->unit_index))
			continue;
		object_get_origin(other->unit_index, &other_position);
		if ((real)fabs(other_position.z - position.z) > 1.f)
			continue;
		di = other_position.x - position.x;
		dj = other_position.y - position.y;
		distance = (real)sqrt(di * di + dj * dj);
		if (distance < 1.2f && distance > 0.01f && (di * move_i + dj * move_j) / distance > 0.6f)
		{
			real right_i = move_j, right_j = -move_i;

			move_i += right_i * 0.8f;
			move_j += right_j * 0.8f;
			break;
		}
	}
	if (now < brain->sidestep_until)
	{
		real side_i = -move_j * brain->sidestep_sign, side_j = move_i * brain->sidestep_sign;

		move_i = move_i * 0.4f + side_i * 0.9f;
		move_j = move_j * 0.4f + side_j * 0.9f;
	}
	length = (real)sqrt(move_i * move_i + move_j * move_j);
	if (length > 1.f)
	{
		move_i /= length;
		move_j /= length;
	}

	brain->move_i = move_i;
	brain->move_j = move_j;
	brain->walk_yaw = desired_yaw;
	brain->walk_has_yaw = TRUE;
}

/* ---------- fighting (milestone 4)

Seeing: every 5 ticks a bot looks for enemies (game_team_is_enemy: the other
team, or everyone in free for all) within 45 world units. One in front (within
50 degrees) is noticed; one to the side when within 8 units, any when within
2.5, or when it hit the bot in the last 2 seconds. The nearest few noticed are
tried with Halo's line of sight ray (structure, vehicles, scenery, machines),
the target kept a little longer than a new one would be picked.

Aiming: a target sighted is fired on after a reaction time (a quarter second
and a bit). The aim starts off by a few degrees and settles while the bot keeps
aiming; it leads the target by the weapon's projectile speed
(weapon_estimate_time_to_target). The bot turns at a capped speed, and fires
only when its facing is close enough for the distance: automatic weapons in
bursts, others tapped at their rate of fire.

Weapons: each one scored by its damage a second (weapon_definition_get_damage_
potential and its rate of fire), less past its aim assist range and much less
inside its AI minimum range (rockets up close); a bot switches to its best for
the target's distance, and walks over to a weapon on the ground within 10 units
that's better than the worse of its two (the stock pickup: the action button
held, a swap, with the weapon to give up in hand).

Grenades at an enemy 2 to 6 units away that it can see, one every 8 to 14
seconds; melee within arm's reach. While it sees its target, a bot goes on
along its route, strafing, and closer or back for its weapon; when it loses
sight for a second, it heads for where it last saw it. */

enum
{
	BOTS_LOOK_TICKS = 5,
	BOTS_REACTION_TICKS = 8,                /* + up to 4 */
	BOTS_TARGET_MEMORY_TICKS = 5 * BOTS_TICKS_PER_SECOND,
	BOTS_ATTACKED_TICKS = 2 * BOTS_TICKS_PER_SECOND,
	BOTS_LOOK_CANDIDATES = 3,
	BOTS_WEAPON_TICKS = BOTS_TICKS_PER_SECOND,
	BOTS_PICKUP_LOOK_TICKS = BOTS_TICKS_PER_SECOND,
	BOTS_PICKUP_TICKS = 5 * BOTS_TICKS_PER_SECOND,
	BOTS_PICKUP_REST_TICKS = 10 * BOTS_TICKS_PER_SECOND, /* after one, none for this long */
	BOTS_GRENADE_TICKS = 8 * BOTS_TICKS_PER_SECOND, /* + up to 6 s */
	BOTS_MELEE_TICKS = BOTS_TICKS_PER_SECOND,
};

#define BOTS_SIGHT_RANGE 45.f
#define BOTS_SIGHT_ANGLE 0.87f              /* radians (50 degrees) */
#define BOTS_SIDE_SIGHT_RANGE 8.f
#define BOTS_CLOSE_SIGHT_RANGE 2.5f
#define BOTS_CAMO_HIDDEN 0.5f            /* (v1.291) an enemy's camouflage over this hides it (Halo's AI's line) */
#define BOTS_CAMO_SIGHT_RANGE 4.f        /* ... but within this, in front, it's noticed */
#define BOTS_AIM_TURN_PER_TICK 0.3f         /* radians */
#define BOTS_PITCH_TURN_PER_TICK 0.2f
#define BOTS_AIM_ERROR 0.12f                /* radians, at the start of a sighting */
#define BOTS_AIM_SETTLE 0.92f               /* the error kept each tick */
#define BOTS_MELEE_RANGE 0.9f
#define BOTS_INFECTION_HOLD_RADIUS 4.f    /* (v1.331) Infection: humans hold this near the one nearest their middle */
#define BOTS_INFECTION_HUMAN_SPACE 5.f    /* (v1.331) Infection: a human backs off a zombie nearer than this */
#define BOTS_CARRIER_FACE_RANGE 4.f         /* (v1.267) carrying an objective: an enemy this close is turned to (its melee) */
#define BOTS_GRENADE_RANGE_MINIMUM 2.f
#define BOTS_GRENADE_RANGE_MAXIMUM 6.f
#define BOTS_PICKUP_RANGE 10.f

/* (the sensible part of a turn: -pi to pi) */
static real bots_angle_difference(
	real to,
	real from)
{
	real turn = to - from;

	while (turn > BOTS_PI)
		turn -= 2.f * BOTS_PI;
	while (turn < -BOTS_PI)
		turn += 2.f * BOTS_PI;
	return turn;
}

static real bots_random_signed(
	void)
{
	return (real)(long)(bots_random() % 2001) / 1000.f - 1.f;
}

/* where an object's body is (its bounding sphere's center) */
static void bots_object_center(
	long object_index,
	real_point3d *center)
{
	struct object_datum *object = object_get(object_index);

	*center = object->object.bounding_sphere_center;
}

/* whether nothing that blocks sight is between two points */
static boolean bots_line_of_sight(
	real_point3d const *from,
	real_point3d const *to,
	long ignore_object_index)
{
	struct collision_result collision;
	real_vector3d vector;
	boolean blocked;

	if (global_current_collision_user_depth >= MAXIMUM_COLLISION_USER_STACK_DEPTH)
		return FALSE;
	vector.i = to->x - from->x;
	vector.j = to->y - from->y;
	vector.k = to->z - from->z;
	global_current_collision_users[global_current_collision_user_depth++] = _collision_user_ai_lineofsight;
	blocked = collision_test_vector(_collision_test_for_line_of_sight_flags, from, &vector, ignore_object_index, &collision);
	--global_current_collision_user_depth;
	return !blocked;
}

/* the object an object rides in at the top (itself when it's in nothing) */
static long bots_ultimate_parent(
	long object_index)
{
	long count;

	for (count = 0; count < 4 && object_get(object_index)->object.parent_object_index != NONE; count++)
		object_index = object_get(object_index)->object.parent_object_index;
	return object_index;
}

/* whether a bot sees a target from its eye: from inside a vehicle the ray starts past the vehicle (its own
vehicle blocked every look, so drivers and gunners never fired), and hitting the target's own vehicle counts as
seeing the target */
static boolean bots_can_see(
	real_point3d const *eye,
	real_point3d const *center,
	long viewer_unit,
	long target_unit)
{
	struct collision_result collision;
	real_point3d from = *eye;
	real_vector3d vector;
	long viewer_vehicle = bots_ultimate_parent(viewer_unit);
	long target_vehicle = bots_ultimate_parent(target_unit);
	real length;
	boolean blocked;

	vector.i = center->x - from.x;
	vector.j = center->y - from.y;
	vector.k = center->z - from.z;
	length = (real)sqrt(vector.i * vector.i + vector.j * vector.j + vector.k * vector.k);
	if (length < 0.01f)
		return TRUE;
	if (viewer_vehicle != viewer_unit)
	{
		real skip = object_get(viewer_vehicle)->object.bounding_sphere_radius + 0.2f;

		if (skip > 0.5f * length)
			skip = 0.5f * length;
		from.x += vector.i * skip / length;
		from.y += vector.j * skip / length;
		from.z += vector.k * skip / length;
		vector.i = center->x - from.x;
		vector.j = center->y - from.y;
		vector.k = center->z - from.z;
	}
	if (global_current_collision_user_depth >= MAXIMUM_COLLISION_USER_STACK_DEPTH)
		return FALSE;
	global_current_collision_users[global_current_collision_user_depth++] = _collision_user_ai_lineofsight;
	blocked = collision_test_vector(_collision_test_for_line_of_sight_flags, &from, &vector,
		viewer_vehicle != viewer_unit ? viewer_vehicle : viewer_unit, &collision);
	--global_current_collision_user_depth;
	/* (object_index is only set for an object's hit: the level's leaves it as it was) */
	if (blocked && collision.type == _collision_result_object && collision.object_index != NONE &&
		(collision.object_index == target_unit || collision.object_index == target_vehicle ||
			bots_ultimate_parent(collision.object_index) == target_vehicle))
	{
		blocked = FALSE;
	}
	return !blocked;
}

/* a burst (bots_fight: the trigger held for burst_ticks, then let go for pause_ticks), by the weapon:
- a first trigger that charges (a plasma pistol's): tapped as fast as a person taps it, 6 to 7 shots a second; now and then,
  at a target within 20 with its shields up or in a vehicle, held until it's charged, and let go at the target
- an automatic one (not latched, its fastest rate of fire 4 a second or more): held, and a vehicle's gun much
  longer, with short pauses (a Ghost's, a Banshee's, a Warthog's chain gun)
- the rest (latched: a press a shot) tapped at their rate of fire
A vehicle's weapon with a second trigger (a Banshee's fuel rod, a Scorpion's other gun): the heavier of the two (the
slower) at a vehicle or a target further than 12, the lighter at someone on foot closer */
static void bots_fire_burst(
	struct bots_brain *brain,
	long weapon_index,
	struct object_datum const *target,
	real distance,
	long now)
{
	struct weapon_definition *definition = weapon_definition_get(weapon_get(weapon_index)->definition_index);
	struct weapon_trigger_definition const *trigger;
	boolean target_in_vehicle = target && target->object.parent_object_index != NONE;
	short trigger_index = 0;
	real rate;

	brain->fire_trigger = 0;
	if (!definition->weapon.triggers.count)
	{
		brain->burst_ticks = 2;
		brain->pause_ticks = BOTS_TICKS_PER_SECOND;
		return;
	}
	if (brain->seat_kind != _bots_seat_none && definition->weapon.triggers.count > 1)
	{
		struct weapon_trigger_definition const *first =
			TAG_BLOCK_GET_ELEMENT(&definition->weapon.triggers, 0, struct weapon_trigger_definition);
		struct weapon_trigger_definition const *second =
			TAG_BLOCK_GET_ELEMENT(&definition->weapon.triggers, 1, struct weapon_trigger_definition);

		if (first->projectile.index != NONE && second->projectile.index != NONE)
		{
			real first_rate = first->initial_rate_of_fire > first->final_rate_of_fire ? first->initial_rate_of_fire :
				first->final_rate_of_fire;
			real second_rate = second->initial_rate_of_fire > second->final_rate_of_fire ? second->initial_rate_of_fire :
				second->final_rate_of_fire;
			short heavy = second_rate < first_rate ? 1 : 0;

			trigger_index = target_in_vehicle || distance > 12.f ? heavy : (short)(1 - heavy);
		}
	}
	trigger = TAG_BLOCK_GET_ELEMENT(&definition->weapon.triggers, trigger_index, struct weapon_trigger_definition);
	brain->fire_trigger = trigger_index;
	rate = trigger->initial_rate_of_fire > trigger->final_rate_of_fire ? trigger->initial_rate_of_fire :
		trigger->final_rate_of_fire;
	/* (the plasma pistol's first trigger charges, with no rate of fire of its own: a press charges it and letting go
	fires; its second trigger is the overcharge's. Tapped, or held through the charge) */
	if (trigger->charging_time > 0.f && trigger_index == 0)
	{
		if (now >= brain->charge_next && target && distance < 20.f &&
			(target_in_vehicle || target->object.shield_vitality > 0.3f) && !(bots_random() % 4))
		{
			/* (held through the charge, a few ticks more, then let go: the charged shot) */
			brain->burst_ticks = (short)(trigger->charging_time * BOTS_TICKS_PER_SECOND) + 4;
			brain->pause_ticks = 8;
			brain->charge_next = now + 4 * BOTS_TICKS_PER_SECOND + (long)(bots_random() % (3 * BOTS_TICKS_PER_SECOND));
		}
		else
		{
			brain->burst_ticks = 2;
			brain->pause_ticks = (short)(2 + bots_random() % 2);
		}
		return;
	}
	if (rate >= 4.f && !TEST_FLAG(trigger->flags, _weapon_trigger_latched_bit))
	{
		if (brain->seat_kind != _bots_seat_none)
		{
			brain->burst_ticks = (short)(30 + bots_random() % 31);
			brain->pause_ticks = (short)(3 + bots_random() % 6);
		}
		else
		{
			brain->burst_ticks = (short)(12 + bots_random() % 13);
			brain->pause_ticks = (short)(6 + bots_random() % 9);
		}
		return;
	}
	brain->burst_ticks = 2;
	brain->pause_ticks = (short)(rate > 0.5f ? BOTS_TICKS_PER_SECOND / rate - 2.f : BOTS_TICKS_PER_SECOND);
	if (brain->pause_ticks < 2)
		brain->pause_ticks = 2;
}

/* a weapon's worth at a distance: its damage a second, less past its range, much less inside its minimum
range; 0 when it can't fire */
static real bots_weapon_score(
	long weapon_index,
	real distance)
{
	struct weapon_datum *weapon;
	struct weapon_definition *definition;
	struct weapon_trigger_definition const *trigger;
	real rate_of_fire = 1.f;
	real score, range;

	if (weapon_index == NONE || !object_try_and_get(weapon_index) || !weapon_can_be_fired(weapon_index))
		return 0.f;
	weapon = weapon_get(weapon_index);
	definition = weapon_definition_get(weapon->definition_index);
	if (!definition->weapon.triggers.count)
		return 0.f;
	trigger = TAG_BLOCK_GET_ELEMENT(&definition->weapon.triggers, 0, struct weapon_trigger_definition);
	if (trigger->projectile.index == NONE)
		return 0.f;
	score = weapon_definition_get_damage_potential(weapon->definition_index, &rate_of_fire);
	if (rate_of_fire < 0.5f)
		rate_of_fire = 0.5f;
	score *= rate_of_fire * (real)(trigger->projectiles_per_shot > 1 ? trigger->projectiles_per_shot : 1);
	if (score <= 0.f)
		score = 1.f;
	range = definition->weapon.aim_assist_parameters.autoaim_distance;
	if (range <= 0.f)
		range = 15.f;
	if (definition->weapon.zoom_magnification_maximum >= 4.f && range < 40.f)
		range = 40.f;
	if (distance < definition->weapon.ai_minimum_target_range)
		score *= 0.05f;
	if (distance > range)
		score *= (range / distance) * (range / distance);
	return score;
}

/* a weapon's worth against the target in sight: its score (bots_weapon_score), and what it's for. A precise weapon
(a zoom, and a press a shot or a slow rate of fire: a pistol, a sniper rifle) is better at someone on foot past 10; an
automatic one (an assault rifle, a plasma rifle) is better at a vehicle within 25, and worse at someone on foot far
off. A sprayer (a third of the bots' lives) goes by the score alone */
static real bots_weapon_choice_score(
	struct bots_brain const *brain,
	long weapon_index,
	real distance,
	boolean target_in_vehicle)
{
	real score = bots_weapon_score(weapon_index, distance);
	struct weapon_definition *definition;
	struct weapon_trigger_definition const *trigger;
	real rate;
	boolean precise, automatic;

	if (score <= 0.f || brain->sprayer || brain->target == NONE)
		return score;
	definition = weapon_definition_get(weapon_get(weapon_index)->definition_index);
	trigger = TAG_BLOCK_GET_ELEMENT(&definition->weapon.triggers, 0, struct weapon_trigger_definition);
	rate = trigger->initial_rate_of_fire > trigger->final_rate_of_fire ? trigger->initial_rate_of_fire :
		trigger->final_rate_of_fire;
	automatic = rate >= 4.f && !TEST_FLAG(trigger->flags, _weapon_trigger_latched_bit) && trigger->charging_time <= 0.f;
	precise = !automatic && definition->weapon.zoom_magnification_maximum > 1.f;
	if (target_in_vehicle)
	{
		if (automatic && distance < 25.f)
			score *= 1.6f;
	}
	else if (distance > 10.f)
	{
		if (precise)
			score *= 1.8f;
		else if (automatic)
			score *= 0.6f;
	}
	return score;
}

/* the slot of the unit's best weapon for a distance (NONE: none can fire) */
static short bots_best_weapon(
	struct bots_brain const *brain,
	struct unit_datum const *unit,
	real distance,
	boolean target_in_vehicle,
	real *best_score)
{
	short best = NONE;
	short slot;

	*best_score = 0.f;
	for (slot = 0; slot < MAXIMUM_WEAPONS_PER_UNIT; slot++)
	{
		real score = bots_weapon_choice_score(brain, unit->unit.weapon_object_indices[slot], distance, target_in_vehicle);

		if (score > *best_score)
		{
			best = slot;
			*best_score = score;
		}
	}
	return best;
}

/* the enemy the bot sees, if any (its slot), and where its body is */
static short bots_look(
	struct bots_brain *brain,
	long absolute_player_index,
	struct player_datum const *player,
	struct unit_datum const *unit,
	long now,
	real_point3d *seen_center)
{
	real_point3d eye;
	real facing_i, facing_j, facing_k;
	short candidates[BOTS_LOOK_CANDIDATES];
	real candidate_scores[BOTS_LOOK_CANDIDATES];
	real_point3d candidate_centers[BOTS_LOOK_CANDIDATES];
	short count = 0;
	long index;

	unit_get_camera_position(player->unit_index, &eye);
	facing_i = (real)(cos(brain->pitch) * cos(brain->yaw));
	facing_j = (real)(cos(brain->pitch) * sin(brain->yaw));
	facing_k = (real)sin(brain->pitch);
	for (index = 0; index < BOTS_PLAYERS; index++)
	{
		struct player_datum *other = index != absolute_player_index ? bots_player_at(index) : NULL;
		real_point3d center;
		real di, dj, dk, distance, angle, score;
		boolean noticed, hidden;
		short attacker;
		short slot;

		if (!other || other->unit_index == NONE || !object_try_and_get(other->unit_index) ||
			!game_team_is_enemy((short)player->team_index, (short)other->team_index))
		{
			continue;
		}
		if (TEST_FLAG(object_get(other->unit_index)->object.damage_flags, _object_dead_bit))
			continue;
		/* (v1.291, Llama: camouflage had no effect on bots) an enemy on foot whose camouflage is up (over half, where
		Halo's own AI stops seeing it: actor_perception.c) is noticed only close and in front, and neither its shots at
		the bot nor the bot's memory of it give it away. Its own firing and its wounds drop the camouflage
		(game_engine.c, units.c): then it's seen as anyone is. In a vehicle the vehicle shows */
		hidden = object_get(other->unit_index)->object.parent_object_index == NONE &&
			unit_get(other->unit_index)->unit.active_camouflage > BOTS_CAMO_HIDDEN;
#if defined(BOTS_LAB_CAMO_OFF)
		hidden = FALSE;
#endif
		bots_object_center(other->unit_index, &center);
		di = center.x - eye.x;
		dj = center.y - eye.y;
		dk = center.z - eye.z;
		distance = (real)sqrt(di * di + dj * dj + dk * dk);
		if (distance > bots_skill()->sight_range * (brain->zoom != NONE ? 1.8f : 1.f) || distance < 0.01f ||
			(hidden && distance > BOTS_CAMO_SIGHT_RANGE))
		{
			continue;
		}
		angle = (real)acos(PIN((di * facing_i + dj * facing_j + dk * facing_k) / distance, -1.f, 1.f));
		if (hidden)
		{
			if (angle >= 2.f * bots_skill()->sight_angle)
				continue;
			noticed = TRUE;
		}
		else
		{
			noticed = angle < bots_skill()->sight_angle || (distance < BOTS_SIDE_SIGHT_RANGE && angle < 2.f * bots_skill()->sight_angle) ||
				distance < BOTS_CLOSE_SIGHT_RANGE ||
				(index == brain->target && now - brain->target_seen_time < BOTS_TICKS_PER_SECOND);
		}
		for (attacker = 0; !noticed && attacker < MAXIMUM_ATTACKERS_PER_UNIT; attacker++)
		{
			struct unit_attacker const *record = &unit->unit.attackers[attacker];

			if (record->player_index != NONE && DATUM_INDEX_TO_ABSOLUTE_INDEX(record->player_index) == index &&
				(long)(now - (long)record->game_time_stamp) < BOTS_ATTACKED_TICKS)
			{
				noticed = TRUE;
			}
		}
		if (!noticed)
			continue;
		score = index == brain->target ? distance * 0.6f : distance;
		/* (an enemy carrying an objective first) */
		if (other->unit_index == brain->goal_hunt_unit)
			score *= 0.3f;
		/* (the nearest few, by score) */
		for (slot = count; slot > 0 && candidate_scores[slot - 1] > score; slot--)
		{
			if (slot < BOTS_LOOK_CANDIDATES)
			{
				candidates[slot] = candidates[slot - 1];
				candidate_scores[slot] = candidate_scores[slot - 1];
				candidate_centers[slot] = candidate_centers[slot - 1];
			}
		}
		if (slot < BOTS_LOOK_CANDIDATES)
		{
			candidates[slot] = (short)index;
			candidate_scores[slot] = score;
			candidate_centers[slot] = center;
			if (count < BOTS_LOOK_CANDIDATES)
				count++;
		}
	}
	for (index = 0; index < count; index++)
	{
		struct player_datum *candidate = bots_player_at(candidates[index]);

		if (candidate && candidate->unit_index != NONE &&
			bots_can_see(&eye, &candidate_centers[index], player->unit_index, candidate->unit_index))
		{
			*seen_center = candidate_centers[index];
			return candidates[index];
		}
	}
	return NONE;
}

/* a route to the waypoint nearest a point (where a target was last seen); FALSE when none is near */
static boolean bots_head_for(
	struct bots_brain *brain,
	real_point3d const *position,
	real_point3d const *point,
	long now)
{
	real *cost = bots_scratch.cost;
	short *previous = bots_scratch.previous;
	short *route = bots_scratch.route;
	short best = NONE;
	real best_distance = 8.f;
	short length = 0;
	short index;
	short node;
	short at;

	brain->straight = brain->straight_after = brain->gap_hop = FALSE;
	at = bots_explore(brain, position, now, cost, previous);
	for (index = 0; index < bots_route.waypoint_count; index++)
	{
		real distance;

		if (cost[index] == REAL_MAX || bots_route.waypoints[index].teleport_source)
			continue;
		distance = bots_distance3d(point, &bots_route.waypoints[index].point);
		if (distance < best_distance)
		{
			best = index;
			best_distance = distance;
		}
	}
	if (best == NONE || best == at)
		return FALSE;
	for (node = best; node != NONE && length < bots_route.waypoint_count; node = previous[node])
		route[length++] = node;
	brain->route_count = 0;
	for (index = length - 1; index >= 0 && brain->route_count < BOTS_ROUTE_MAXIMUM; index--)
		brain->route[brain->route_count++] = route[index];
	brain->route_position = 0;
	brain->destination = best;
	brain->from_waypoint = at;
	brain->path_valid = FALSE;
	brain->wants_search = FALSE;
	brain->hop_closest = REAL_MAX;
	brain->hop_stalls = 0;
	brain->hop_deadline = 0;
	return TRUE;
}

/* a weapon on the ground near the bot better than the worse of its own (NONE: none) */
static long bots_find_pickup(
	struct unit_datum const *unit,
	long unit_index,
	real_point3d const *position,
	long ignore_object_index)
{
	struct object_iterator iterator;
	real worst_score = REAL_MAX;
	real best_score;
	long best = NONE;
	short carried = 0;
	short slot;

	for (slot = 0; slot < MAXIMUM_WEAPONS_PER_UNIT; slot++)
	{
		long weapon_index = unit->unit.weapon_object_indices[slot];
		real score;

		if (weapon_index == NONE)
			continue;
		carried++;
		score = bots_weapon_score(weapon_index, 10.f);
		if (score < worst_score)
			worst_score = score;
	}
	if (carried < 2)
		worst_score = 0.f;
	best_score = worst_score * 1.3f + 1.f;
	object_iterator_new(&iterator, _object_mask_weapon, 0);
	while (object_iterator_next(&iterator))
	{
		struct weapon_datum *weapon = weapon_get(iterator.index);
		real_point3d origin;
		real score;

		if (iterator.index == ignore_object_index || weapon->object.parent_object_index != NONE ||
			TEST_FLAG(weapon->item.flags, _item_attached_to_unit_bit))
		{
			continue;
		}
		object_get_origin(iterator.index, &origin);
		if (bots_distance2d(position, &origin) > BOTS_PICKUP_RANGE || (real)fabs(origin.z - position->z) > 1.5f)
			continue;
		/* (not one like a weapon it has: walking over that only takes its ammunition) */
		for (slot = 0; slot < MAXIMUM_WEAPONS_PER_UNIT; slot++)
		{
			long carried_index = unit->unit.weapon_object_indices[slot];

			if (carried_index != NONE && object_try_and_get(carried_index) &&
				weapon_get(carried_index)->definition_index == weapon->definition_index)
			{
				break;
			}
		}
		if (slot < MAXIMUM_WEAPONS_PER_UNIT)
			continue;
		score = bots_weapon_score(iterator.index, 10.f);
		if (score > best_score)
		{
			best = iterator.index;
			best_score = score;
		}
	}
	if (best != NONE)
	{
		/* (one it can walk straight to: nothing in the way) */
		real_point3d from = *position, to;

		object_get_origin(best, &to);
		from.z += 0.4f;
		to.z += 0.2f;
		if (!bots_line_of_sight(&from, &to, unit_index))
			best = NONE;
	}
	return best;
}

/* a weapon's rounds: in its magazine, and the rest it carries (FALSE: it has no magazine, as a plasma weapon) */
static boolean bots_weapon_rounds(
	long weapon_index,
	long *loaded,
	long *total)
{
	struct weapon_datum *weapon;

	if (weapon_index == NONE || !object_try_and_get(weapon_index))
		return FALSE;
	weapon = weapon_get(weapon_index);
	if (!weapon_definition_get(weapon->definition_index)->weapon.magazines.count)
		return FALSE;
	*loaded = weapon->weapon.magazines[0].rounds_loaded;
	*total = weapon->weapon.magazines[0].rounds_total;
	return TRUE;
}

static long bots_weapon_magazine_size(
	long weapon_index)
{
	struct weapon_definition *definition = weapon_definition_get(weapon_get(weapon_index)->definition_index);

	return definition->weapon.magazines.count ? TAG_BLOCK_GET_ELEMENT(&definition->weapon.magazines, 0,
		struct weapon_magazine_definition)->rounds_loaded_maximum : 0;
}

/* Snipers (build 40): a bot holding a weapon that zooms 4x or more, with nothing
to fight and no objective in a hurry, now and then (every 15-30 seconds) stops
for 4-7 seconds, zooms in and sweeps its view across the longest open sight line
it finds; zoomed it sees enemies 1.8 times as far. In a fight, it zooms in on a
target more than 15 units away (the second zoom past 40). */
static void bots_scout(
	struct bots_brain *brain,
	struct unit_datum const *unit,
	long weapon_index,
	real distance,
	long now)
{
	struct weapon_definition *definition;
	long index;

	if (weapon_index == NONE || !object_try_and_get(weapon_index) || brain->seat_kind != _bots_seat_none)
	{
		brain->scout_until = 0;
		return;
	}
	definition = weapon_definition_get(weapon_get(weapon_index)->definition_index);
	if (definition->weapon.zoom_level_count <= 0 || definition->weapon.zoom_magnification_maximum < 4.f)
	{
		brain->scout_until = 0;
		return;
	}
	if (brain->target_visible)
	{
		brain->scout_until = 0;
		if (distance > 15.f)
			brain->zoom = distance > 40.f && definition->weapon.zoom_level_count > 1 ? 1 : 0;
		return;
	}
	if (brain->goal_urgent || brain->pickup_object != NONE || brain->goal_reason == _bots_reason_hill ||
		brain->goal_reason == _bots_reason_take || brain->goal_reason == _bots_reason_return ||
		brain->goal_reason == _bots_reason_vehicle || brain->target != NONE)
	{
		brain->scout_until = 0;
		return;
	}
	if (!brain->scout_until && now >= brain->scout_next)
	{
		/* (the longest open sight line of 4 around it, at eye height: 4 rays, once in a while) */
		real_point3d eye;
		real best = 0.f;

		unit_get_camera_position(brain->unit_index, &eye);
		brain->scout_center = brain->yaw;
		for (index = 0; index < 4; index++)
		{
			real yaw = brain->yaw + BOTS_PI / 4.f + (real)index * BOTS_PI / 2.f;
			real_vector3d vector;
			real t;

			vector.i = 45.f * (real)cos(yaw);
			vector.j = 45.f * (real)sin(yaw);
			vector.k = 0.f;
			t = bots_ray(&eye, &vector, brain->unit_index, NULL);
			if (t > best)
			{
				best = t;
				brain->scout_center = yaw;
			}
		}
		if (best > 0.4f)
		{
			brain->scout_until = now + 4 * BOTS_TICKS_PER_SECOND + (long)(bots_random() % (3 * BOTS_TICKS_PER_SECOND));
			bots_route.scouts++;
		}
		brain->scout_next = now + 15 * BOTS_TICKS_PER_SECOND + (long)(bots_random() % (15 * BOTS_TICKS_PER_SECOND));
	}
	if (brain->scout_until && now < brain->scout_until)
	{
		/* (still, zoomed, a slow sweep of a quarter turn either side) */
		real sweep = (real)sin((real)(now % (4 * BOTS_TICKS_PER_SECOND)) * 2.f * BOTS_PI / (4.f * BOTS_TICKS_PER_SECOND));

		brain->zoom = 0;
		brain->move_i = brain->move_j = 0.f;
		brain->walk_yaw = brain->scout_center + 0.8f * sweep;
		brain->walk_has_yaw = TRUE;
		brain->arrival_time = now;
		brain->progress_time = now;
		object_get_origin(brain->unit_index, &brain->progress_point);
		if (brain->hop_deadline)
			brain->hop_deadline++;
	}
	else
	{
		brain->scout_until = 0;
	}
}

/* Vehicles coming at it (build 40): on foot, every other tick, an enemy's
vehicle moving faster than 1.5 units a second whose path passes within its
size plus a unit of the bot in the next 1.5 seconds: the bot runs to the side
away from its path for a second, and jumps when it's about to be hit. */
static void bots_evade(
	struct bots_brain *brain,
	struct player_datum const *player,
	long unit_index,
	long now)
{
	if (brain->seat_kind != _bots_seat_none)
		return;
	if (now >= brain->evade_time)
	{
		struct object_iterator iterator;
		real_point3d position;

		brain->evade_time = now + 2;
		object_get_origin(unit_index, &position);
		object_iterator_new(&iterator, _object_mask_vehicle, 0);
		while (object_iterator_next(&iterator))
		{
			struct object_datum *vehicle = object_get(iterator.index);
			real_vector3d const *v = &vehicle->object.translational_velocity;
			real speed_squared = v->i * v->i + v->j * v->j;
			real pi, pj, t, ci, cj, miss;
			struct bots_seats seats;
			long team;

			if (speed_squared < 0.05f * 0.05f || vehicle->object.parent_object_index != NONE)
				continue;
			pi = position.x - vehicle->object.position.x;
			pj = position.y - vehicle->object.position.y;
			if (pi * pi + pj * pj > 20.f * 20.f || (real)fabs(position.z - vehicle->object.position.z) > 3.f)
				continue;
			t = (pi * v->i + pj * v->j) / speed_squared;
			if (t <= 0.f || t > 1.5f * BOTS_TICKS_PER_SECOND)
				continue;
			ci = pi - v->i * t;
			cj = pj - v->j * t;
			miss = (real)sqrt(ci * ci + cj * cj);
			if (miss > vehicle->object.bounding_sphere_radius + 1.f)
				continue;
			bots_vehicle_seats(iterator.index, &seats);
			team = bots_unit_team(seats.driver_unit);
			if (seats.driver_unit == NONE || team == NONE || !game_team_is_enemy((short)player->team_index, (short)team))
				continue;
			/* (away from its path: the side the bot's already on) */
			{
				real speed = (real)sqrt(speed_squared);
				real side_i = -v->j / speed, side_j = v->i / speed;

				if (ci * side_i + cj * side_j < 0.f)
				{
					side_i = -side_i;
					side_j = -side_j;
				}
				if (now >= brain->evade_until)
					bots_route.evades++;
				brain->evade_i = side_i;
				brain->evade_j = side_j;
				brain->evade_until = now + BOTS_TICKS_PER_SECOND;
				if (t < 6.f && now >= brain->jump_wait_until)
				{
					brain->jump = TRUE;
					brain->jump_crouch = TRUE;
					brain->jump_time = now;
					brain->jump_start_z = position.z;
					brain->jump_start_x = position.x;
					brain->jump_start_y = position.y;
					brain->jump_goal = 0.f;
					brain->jump_wait_until = now + BOTS_TICKS_PER_SECOND;
				}
			}
			break;
		}
	}
	if (now < brain->evade_until)
	{
		brain->move_i = brain->evade_i;
		brain->move_j = brain->evade_j;
		return;
	}
	/* a parked vehicle (not one it's going for) in its way: round it, to the side away from its middle */
	if (now >= brain->around_until && (now & 1))
	{
		real length = (real)sqrt(brain->move_i * brain->move_i + brain->move_j * brain->move_j);
		struct object_iterator iterator;
		real_point3d position;

		if (length > 0.3f)
		{
			real mi = brain->move_i / length, mj = brain->move_j / length;

			object_get_origin(unit_index, &position);
			object_iterator_new(&iterator, _object_mask_vehicle, 0);
			while (object_iterator_next(&iterator))
			{
				struct object_datum *vehicle = object_get(iterator.index);
				real radius = vehicle->object.bounding_sphere_radius;
				real di = vehicle->object.position.x - position.x, dj = vehicle->object.position.y - position.y;
				real along = di * mi + dj * mj, across = mi * dj - mj * di;

				if (iterator.index == brain->vehicle_object || vehicle->object.parent_object_index != NONE)
					continue;
				radius = 0.7f * (radius < 4.f ? radius : 4.f) + 0.4f;
				if (along <= 0.f || along > radius + 1.5f || (real)fabs(across) > radius ||
					(real)fabs(vehicle->object.position.z - position.z) > 2.5f)
				{
					continue;
				}
				/* (left of the way: round it to the right, and the other way) */
				brain->around_i = across > 0.f ? mj : -mj;
				brain->around_j = across > 0.f ? -mi : mi;
				brain->around_i = 0.95f * brain->around_i + 0.3f * mi;
				brain->around_j = 0.95f * brain->around_j + 0.3f * mj;
				brain->around_until = now + 12;
				bots_route.went_around++;
				break;
			}
		}
	}
	if (now < brain->around_until)
	{
		brain->move_i = brain->around_i;
		brain->move_j = brain->around_j;
	}
}

/* the bot's fight this tick: what it sees, where it aims, whether it fires; and its weapons */
static void bots_fight(
	struct bots_brain *brain,
	long absolute_player_index,
	struct player_datum const *player,
	struct unit_datum *unit,
	struct player_action *action)
{
	long now = game_time_get();
	real_point3d position, eye, center;
#if defined(BOTS_LAB_ALL_CAMO)
	SET_FLAG(unit->unit.flags, _unit_active_camouflaged_bit, TRUE);
#endif
	short seen = brain->target_visible ? brain->target : NONE;
	long weapon_index;
	real distance = 10.f;
	/* (v1.267) carrying a flag or a ball: a trigger drops it (players.c: a weapon that must be readied is dropped by
	either trigger), and a grenade's throw is the secondary trigger. The carriers fired at whoever they saw and
	dropped the ball the moment they had it */
	long carried = bots_carried_objective(unit);
	boolean carrying = carried != NONE;

	object_get_origin(player->unit_index, &position);
	unit_get_camera_position(player->unit_index, &eye);
	/* (the log: a flag or a ball let go alive lies beside the bot; a captured flag goes home, far off) */
	if (!carrying && brain->was_carrying)
	{
		struct object_datum *object = (struct object_datum *)object_try_and_get(brain->carried_object);

		/* (no parent: its position is the world's) */
		if (object && object->object.parent_object_index == NONE && bots_distance3d(&object->object.position, &position) < 3.f)
			bots_route.carrier_drops++;
	}
	brain->was_carrying = carrying;
	brain->carried_object = carried;
	if (brain->yaw < 0.f)
	{
		brain->yaw = action->desired_facing.yaw;
		brain->pitch = 0.f;
	}

	/* looking (the bots take turns: a fifth of them a tick) */
	if (!brain->next_look_time)
		brain->next_look_time = now + absolute_player_index % BOTS_LOOK_TICKS;
	if (now >= brain->next_look_time)
	{
		brain->next_look_time = now + BOTS_LOOK_TICKS;
		seen = bots_look(brain, absolute_player_index, player, unit, now, &center);
	}
	else if (seen != NONE)
	{
		/* (between looks: following the target it saw) */
		struct player_datum *target = bots_player_at(seen);

		if (!target || target->unit_index != brain->target_unit || !object_try_and_get(target->unit_index) ||
			TEST_FLAG(object_get(target->unit_index)->object.damage_flags, _object_dead_bit))
		{
			seen = NONE;
		}
		else
		{
			bots_object_center(target->unit_index, &center);
		}
	}
	if (seen != NONE)
	{
		struct player_datum *target = bots_player_at(seen);

		if (seen != brain->target || !brain->target_visible)
		{
			/* (a new sighting: a reaction time, and an aim that has to settle) */
			bots_route.sightings++;
			brain->target_sighted_time = now + bots_skill()->reaction_ticks + (long)(bots_random() % 5);
			brain->aim_error_yaw = bots_skill()->aim_error * bots_random_signed();
			brain->aim_error_pitch = 0.5f * bots_skill()->aim_error * bots_random_signed();
			brain->weapon_time = now;
		}
		brain->target = seen;
		brain->target_unit = target->unit_index;
		brain->target_visible = TRUE;
		brain->target_seen_time = now;
		brain->target_position = center;
		brain->chasing = FALSE;
	}
	else
	{
		struct player_datum *target = brain->target != NONE ? bots_player_at(brain->target) : NULL;

		brain->target_visible = FALSE;
		/* (forgotten after a while, or at once when it died) */
		if (brain->target != NONE &&
			(now - brain->target_seen_time > BOTS_TARGET_MEMORY_TICKS || !target || target->unit_index != brain->target_unit))
		{
			brain->target = NONE;
		}
	}

	/* the weapon for the distance (and a reload or a switch when the one in hand is empty) */
	if (brain->target != NONE)
		distance = bots_distance3d(&eye, &brain->target_position);
	if (now >= brain->weapon_time)
	{
		real best_score;
		struct object_datum *target_unit = brain->target != NONE && brain->target_unit != NONE ?
			(struct object_datum *)object_try_and_get(brain->target_unit) : NULL;
		boolean target_in_vehicle = target_unit && target_unit->object.parent_object_index != NONE;
		short best = bots_best_weapon(brain, unit, distance, target_in_vehicle, &best_score);
		real current_score = bots_weapon_choice_score(brain,
			unit->unit.weapon_object_indices[unit->unit.current_weapon_index >= 0 &&
			unit->unit.current_weapon_index < MAXIMUM_WEAPONS_PER_UNIT ? unit->unit.current_weapon_index : 0], distance,
			target_in_vehicle);

		brain->weapon_time = now + BOTS_WEAPON_TICKS;
		brain->wanted_weapon = best != NONE && best != unit->unit.current_weapon_index && best_score > current_score * 1.1f ?
			best : NONE;
		{
			/* (the one in the pocket when the one in hand is out of ammunition, or empty with an enemy close: a switch
			is quicker than a reload) */
			short current = unit->unit.current_weapon_index;
			short slot;

			for (slot = 0; brain->wanted_weapon == NONE && slot < MAXIMUM_WEAPONS_PER_UNIT; slot++)
			{
				long loaded, total, other_loaded, other_total;

				if (slot == current || current < 0 || current >= MAXIMUM_WEAPONS_PER_UNIT ||
					!bots_weapon_rounds(unit->unit.weapon_object_indices[current], &loaded, &total) ||
					!bots_weapon_rounds(unit->unit.weapon_object_indices[slot], &other_loaded, &other_total))
				{
					continue;
				}
				if ((loaded + total == 0 && other_loaded + other_total > 0) ||
					(loaded == 0 && other_loaded > 0 && brain->target_visible && distance < 10.f))
				{
					brain->wanted_weapon = slot;
				}
			}
		}
		if (brain->wanted_weapon != NONE && unit->object.parent_object_index == NONE &&
			brain->wanted_weapon != brain->last_wanted_weapon)
		{
			bots_route.weapon_switches++;
		}
		brain->last_wanted_weapon = brain->wanted_weapon;
		/* (carrying a flag or a ball: a switch would drop it; in a seat: the seat's weapon is the vehicle's) */
		if (bots_carries_objective(unit) || unit->object.parent_object_index != NONE)
			brain->wanted_weapon = NONE;
	}
	if (unit->object.parent_object_index != NONE)
		brain->wanted_weapon = NONE;
	if (brain->wanted_weapon != NONE && brain->wanted_weapon != unit->unit.current_weapon_index)
		action->desired_weapon_index = brain->wanted_weapon;
	weapon_index = unit->unit.current_weapon_index >= 0 && unit->unit.current_weapon_index < MAXIMUM_WEAPONS_PER_UNIT ?
		unit->unit.weapon_object_indices[unit->unit.current_weapon_index] : NONE;
	/* in a seat, the gun is the vehicle's: a Ghost's, a Banshee's or a Scorpion's for its driver, a Warthog's for
	its gunner. (The biped's own weapon is put away in a seat, so this was NONE there: nobody ever fired from a
	vehicle, though the drivers and gunners aimed) */
	if (brain->seat_kind == _bots_seat_driver || brain->seat_kind == _bots_seat_gunner)
	{
		struct unit_datum *vehicle = unit->object.parent_object_index != NONE &&
			object_try_and_get(unit->object.parent_object_index) ?
			(struct unit_datum *)object_get(unit->object.parent_object_index) : NULL;

		weapon_index = NONE;
		if (vehicle && TEST_FLAG(_object_mask_vehicle, vehicle->object.type) && vehicle->unit.current_weapon_index >= 0 &&
			vehicle->unit.current_weapon_index < MAXIMUM_WEAPONS_PER_UNIT)
		{
			weapon_index = vehicle->unit.weapon_object_indices[vehicle->unit.current_weapon_index];
		}
	}
	{
		/* (out of a fight with a magazine under half: a reload, as a player would) */
		long loaded, total, maximum;

		if (brain->target == NONE && now >= brain->reload_next && brain->seat_kind == _bots_seat_none &&
			bots_weapon_rounds(weapon_index, &loaded, &total) && total > 0 &&
			(maximum = bots_weapon_magazine_size(weapon_index)) > 0 && loaded * 2 < maximum)
		{
			/* (a press, then 3 seconds for the reload to run) */
			action->control_flags |= FLAG(_unit_control_weapon_reload_bit);
			brain->reload_next = now + 3 * BOTS_TICKS_PER_SECOND;
			bots_route.reloads++;
		}
	}
	if (unit->unit.current_weapon_index != brain->last_weapon_slot)
	{
		if (brain->wanted_weapon != NONE && unit->unit.current_weapon_index == brain->wanted_weapon)
			bots_route.weapon_switches_done++;
		brain->last_weapon_slot = unit->unit.current_weapon_index;
	}
	/* (v1.267) carrying an objective: away to safety (bots_objective's goal), looking where it runs; only an enemy
	within reach is turned to, for a melee, the one attack that keeps the flag or the ball */
	brain->carrier_running = carrying && brain->target_visible && distance > BOTS_CARRIER_FACE_RANGE &&
		!bots_zombie(brain->unit_index);
	if (carrying)
	{
		brain->burst_ticks = 0;
		brain->pause_ticks = 0;
		brain->trigger_ticks = 0;
	}
	/* a sniper's zoom: out at a distance, looking out over the map or shooting far */
	brain->zoom = NONE;
	bots_scout(brain, unit, weapon_index, distance, now);
	action->desired_zoom_level = brain->zoom;

	/* (v1.230) a driver whose guns are its own (a Ghost, a Scorpion) on its way to an objective (the enemy flag, its
	own, or home with one): an enemy well off its way isn't turned to; one ahead it fires on as it goes. Ghosts stopped
	short of the enemy base, fighting whoever was there, and nobody took the flag */
	brain->drive_pushing = brain->target_visible && brain->driving && brain->driver_aims && brain->walk_has_yaw &&
		brain->goal_kind == _bots_goal_touch && (brain->goal_reason == _bots_reason_take ||
			brain->goal_reason == _bots_reason_return || brain->goal_reason == _bots_reason_carry) &&
		(real)fabs(bots_angle_difference((real)atan2(brain->target_position.y - eye.y, brain->target_position.x - eye.x),
			brain->walk_yaw)) > 0.7f;
	/* aiming and firing (not a Warthog's driver: it steers; nor a bot up a ladder: it looks up the ladder) */
	if (brain->target_visible && (!brain->driving || brain->driver_aims) && !brain->drive_pushing &&
		!(brain->ladder_plus_one && !brain->ladder_topped) && !brain->carrier_running)
	{
		struct object_datum *target_object = object_get(brain->target_unit);
		real_point3d aim = brain->target_position;
		real di, dj, dk, aim_yaw, aim_pitch, yaw_error, pitch_error, tolerance;

		if (weapon_index != NONE && object_try_and_get(weapon_index))
		{
			struct weapon_definition *definition = weapon_definition_get(weapon_get(weapon_index)->definition_index);

			if (definition->weapon.triggers.count &&
				TAG_BLOCK_GET_ELEMENT(&definition->weapon.triggers, 0, struct weapon_trigger_definition)->projectile.index != NONE)
			{
				/* (leading: where it will be when the shot gets there) */
				real ticks = weapon_estimate_time_to_target(weapon_index, 0, distance);

				if (ticks > 0.f && ticks < 90.f)
				{
					aim.x += target_object->object.translational_velocity.i * ticks;
					aim.y += target_object->object.translational_velocity.j * ticks;
					aim.z += target_object->object.translational_velocity.k * ticks;
				}
			}
		}
		di = aim.x - eye.x;
		dj = aim.y - eye.y;
		dk = aim.z - eye.z;
		aim_yaw = (real)atan2(dj, di) + brain->aim_error_yaw;
		aim_pitch = (real)atan2(dk, sqrt(di * di + dj * dj)) + brain->aim_error_pitch;
		brain->aim_error_yaw = brain->aim_error_yaw * bots_skill()->aim_settle + 0.004f * bots_random_signed();
		brain->aim_error_pitch = brain->aim_error_pitch * bots_skill()->aim_settle + 0.002f * bots_random_signed();
		yaw_error = bots_angle_difference(aim_yaw, brain->yaw);
		pitch_error = aim_pitch - brain->pitch;
		brain->yaw += bots_ease_aim(yaw_error, bots_skill()->aim_turn);
		brain->pitch += bots_ease_aim(pitch_error, bots_skill()->aim_turn * 0.67f);
		tolerance = (real)atan2(0.35f * bots_skill()->fire_tolerance, distance > 0.5f ? distance : 0.5f);
		if (tolerance < 0.03f)
			tolerance = 0.03f;
		brain->aimed = (real)fabs(bots_angle_difference(aim_yaw, brain->yaw)) < tolerance &&
			(real)fabs(aim_pitch - brain->pitch) < tolerance;
		brain->aimed_loosely = (real)fabs(bots_angle_difference(aim_yaw, brain->yaw)) < 3.f * tolerance &&
			(real)fabs(aim_pitch - brain->pitch) < 3.f * tolerance;

		/* (no melee or grenades from a seat: the vehicle's gun alone. No grenades with a flag or a ball in hand, which
		the throw drops: checked on the unit itself, as goal_urgent can lag a pickup by the goal's next look) */
		if (brain->seat_kind == _bots_seat_none && distance < BOTS_MELEE_RANGE + 0.6f && now >= brain->melee_time &&
			now >= brain->attack_time)
		{
			/* (within arm's reach) */
			action->control_flags |= FLAG(_unit_control_use_equipment_bit);
			brain->melee_time = now + BOTS_MELEE_TICKS;
			bots_route.melees++;
		}
		else if (brain->seat_kind == _bots_seat_none && now >= brain->target_sighted_time && now >= brain->attack_time &&
			brain->aimed && weapon_index != NONE &&
			distance > BOTS_GRENADE_RANGE_MINIMUM && distance < BOTS_GRENADE_RANGE_MAXIMUM && now >= brain->grenade_time &&
			!brain->goal_urgent && !bots_carries_objective(unit) &&
			(unit->unit.grenade_counts[0] > 0 || unit->unit.grenade_counts[1] > 0))
		{
			/* (a grenade: thrown a little high, for its arc; of the other kind when the one in hand has run out) */
			short current = unit->unit.current_grenade_index;

			if (current < 0 || current >= NUMBER_OF_UNIT_GRENADE_TYPES || unit->unit.grenade_counts[current] <= 0)
				action->desired_grenade_index = unit->unit.grenade_counts[0] > 0 ? 0 : 1;
			action->control_flags |= FLAG(_unit_control_throw_grenade_bit) | FLAG(_unit_control_weapon_secondary_trigger_bit);
			brain->pitch += 0.12f;
			brain->grenade_time = now + bots_skill()->grenade_ticks + (long)(bots_random() % (6 * BOTS_TICKS_PER_SECOND));
			bots_route.grenades++;
		}
		else if (!carrying && now >= brain->target_sighted_time && now >= brain->attack_time && weapon_index != NONE &&
			object_try_and_get(weapon_index))
		{
			if (brain->seat_kind != _bots_seat_none)
				bots_route.vehicle_firing_ticks++;
			/* bursts: an automatic weapon held, others tapped at their rate of fire */
			if (brain->burst_ticks > 0)
			{
				brain->burst_ticks--;
				brain->trigger_ticks++;
				action->control_flags |= FLAG(brain->fire_trigger ? _unit_control_weapon_secondary_trigger_bit :
					_unit_control_weapon_primary_trigger_bit);
				action->primary_trigger = brain->trigger_ticks < 255 ? (real)brain->trigger_ticks / 255.f : 1.f;
				bots_route.firing_ticks++;
				/* ((v1.278) a fight: between it and its target) */
				if (seen != NONE && (now - brain->fight_noted_time >= BOTS_FIGHT_NOTE_TICKS || now < brain->fight_noted_time))
				{
					real_point3d between;

					between.x = 0.5f * (position.x + brain->target_position.x);
					between.y = 0.5f * (position.y + brain->target_position.y);
					between.z = 0.5f * (position.z + brain->target_position.z);
					brain->fight_noted_time = now;
					bots_fight_note(&between, now);
				}
			}
			else if (brain->pause_ticks > 0)
			{
				brain->pause_ticks--;
				brain->trigger_ticks = 0;
			}
			else if (brain->aimed || (brain->seat_kind != _bots_seat_none && brain->aimed_loosely))
			{
				/* (a vehicle's gun opens up before it's quite on, as a person's does, and keeps on while the target's
				in sight: bursts back to back) */
				bots_fire_burst(brain, weapon_index, target_object, distance, now);
			}
		}
#if defined(BOTS_LAB_FIRST_ATTACK)
		if (!brain->lab_attacked && (action->control_flags & (FLAG(_unit_control_use_equipment_bit) |
			FLAG(_unit_control_throw_grenade_bit) | FLAG(_unit_control_weapon_primary_trigger_bit) |
			FLAG(_unit_control_weapon_secondary_trigger_bit))))
		{
			brain->lab_attacked = TRUE;
			if (brain->spawn_time < 2 * BOTS_TICKS_PER_SECOND)
				bots_log("bots lab: first attack %.2f s into the match (allowed from %.2f)",
					(double)now / BOTS_TICKS_PER_SECOND, (double)brain->attack_time / BOTS_TICKS_PER_SECOND);
		}
#endif

		/* moving while fighting: strafing, and the distance for the weapon */
		{
			real to_i = di, to_j = dj, length = (real)sqrt(di * di + dj * dj);
			real move_i, move_j, preferred = 8.f, minimum = 2.f;

			if (weapon_index != NONE && object_try_and_get(weapon_index))
			{
				struct weapon_definition *definition = weapon_definition_get(weapon_get(weapon_index)->definition_index);
				real range = definition->weapon.aim_assist_parameters.autoaim_distance;

				if (range > 0.f)
					preferred = 0.6f * range;
				if (definition->weapon.ai_minimum_target_range > minimum)
					minimum = definition->weapon.ai_minimum_target_range;
			}
			if (length > 0.01f)
			{
				to_i /= length;
				to_j /= length;
			}
			/* ((v1.331) Infection: a human keeps a zombie at arm's length and more, backing off as it shoots) */
			if (infection_enabled() && !bots_zombie(brain->unit_index) && bots_zombie(brain->target_unit) &&
				minimum < BOTS_INFECTION_HUMAN_SPACE)
			{
				minimum = BOTS_INFECTION_HUMAN_SPACE;
			}
			if (now >= brain->strafe_until)
			{
				brain->strafe_sign = (bots_random() & 1) ? 1.f : -1.f;
				brain->strafe_until = now + 15 + (long)(bots_random() % 30);
			}
			/* (on along its route while it fights, as a player would, rather than standing in a crowd: the walk,
			a strafe, and closer or back for the weapon) */
			move_i = brain->move_i * 0.7f - to_j * brain->strafe_sign * 0.6f;
			move_j = brain->move_j * 0.7f + to_i * brain->strafe_sign * 0.6f;
			if (unit->object.shield_vitality < 0.05f && unit->object.body_vitality < 0.5f && !brain->goal_urgent &&
				now >= brain->retreat_until + 3 * BOTS_TICKS_PER_SECOND)
			{
				/* (hurt: back off for a while) */
				brain->retreat_until = now + 2 * BOTS_TICKS_PER_SECOND;
				bots_route.retreats++;
			}
			if (bots_zombie(brain->unit_index))
			{
				/* ((v1.331) a zombie: straight at the human, weaving a little while it's further than a lunge, and
				never back: its skull's melee is its one attack) */
				real weave = distance > 5.f ? 0.35f : 0.f;

				move_i = to_i - to_j * brain->strafe_sign * weave;
				move_j = to_j + to_i * brain->strafe_sign * weave;
			}
			else if (now < brain->retreat_until)
			{
				move_i = -to_i * 0.8f - to_j * brain->strafe_sign * 0.5f;
				move_j = -to_j * 0.8f + to_i * brain->strafe_sign * 0.5f;
			}
			else if (brain->goal_urgent || brain->goal_reason == _bots_reason_take || brain->goal_reason == _bots_reason_return)
			{
				/* (carrying an objective, or about to: on for it, a little strafe) */
				move_i = brain->move_i - to_j * brain->strafe_sign * 0.25f;
				move_j = brain->move_j + to_i * brain->strafe_sign * 0.25f;
			}
			else if (distance > preferred)
			{
				move_i += to_i * 0.4f;
				move_j += to_j * 0.4f;
			}
			else if (distance < minimum)
			{
				move_i -= to_i * 0.6f;
				move_j -= to_j * 0.6f;
			}
			brain->move_i = move_i;
			brain->move_j = move_j;
		}
	}
	else
	{
		brain->aimed = FALSE;
		brain->burst_ticks = 0;
		brain->trigger_ticks = 0;
		/* lost sight (for a second: not every time it ducks behind something): where it was last seen */
		if (brain->target != NONE && !brain->chasing && now - brain->target_seen_time >= BOTS_TICKS_PER_SECOND &&
			!brain->goal_kind && brain->seat_kind == _bots_seat_none && (!carrying || bots_zombie(brain->unit_index)))
		{
			brain->chasing = TRUE;
			bots_head_for(brain, &position, &brain->target_position, now);
		}
		/* a better weapon nearby, out of a fight (and not on the way to an objective) */
		if (brain->target == NONE && now >= brain->pickup_time && !brain->goal_urgent && brain->seat_kind == _bots_seat_none &&
#if defined(OXBOX_BOT_TUNING)
			!bots_carries_objective(unit) &&
#endif
			!bots_zombie(brain->unit_index) &&
			(!brain->goal_kind || brain->goal_reason == _bots_reason_defend || brain->goal_reason == _bots_reason_item))
		{
			brain->pickup_time = now + BOTS_PICKUP_LOOK_TICKS;
			if (brain->pickup_object == NONE)
			{
				brain->pickup_object = bots_find_pickup(unit, player->unit_index, &position,
					now < brain->pickup_failed_until ? brain->pickup_failed_object : NONE);
				brain->pickup_until = now + BOTS_PICKUP_TICKS;
				brain->action_ticks = 0;
			}
		}
		if (brain->pickup_object != NONE)
		{
			struct weapon_datum *weapon = object_try_and_get(brain->pickup_object) ?
				(struct weapon_datum *)object_get_and_verify_type(brain->pickup_object, _object_mask_weapon) : NULL;
			real_point3d origin;

			if (!weapon || weapon->object.parent_object_index != NONE || now > brain->pickup_until)
			{
				if (weapon && weapon->object.parent_object_index == NONE)
				{
					brain->pickup_failed_object = brain->pickup_object;
					brain->pickup_failed_until = now + 20 * BOTS_TICKS_PER_SECOND;
				}
				brain->pickup_object = NONE;
				brain->pickup_time = now + BOTS_PICKUP_REST_TICKS;
			}
			else
			{
				real di, dj, length;

				object_get_origin(brain->pickup_object, &origin);
				di = origin.x - position.x;
				dj = origin.y - position.y;
				length = (real)sqrt(di * di + dj * dj);
				if (length > 0.6f)
				{
					brain->move_i = di / length;
					brain->move_j = dj / length;
					brain->walk_yaw = (real)atan2(dj, di);
					brain->walk_has_yaw = TRUE;
				}
				else
				{
					/* (on it: the worse weapon in hand, then the action button) */
					real worst_score = REAL_MAX;
					short worst = NONE;
					short slot;

					for (slot = 0; slot < MAXIMUM_WEAPONS_PER_UNIT; slot++)
					{
						real score;

						if (unit->unit.weapon_object_indices[slot] == NONE)
							continue;
						score = bots_weapon_score(unit->unit.weapon_object_indices[slot], 10.f);
						if (score < worst_score)
						{
							worst = slot;
							worst_score = score;
						}
					}
					brain->move_i = brain->move_j = 0.f;
					if (worst != NONE && worst != unit->unit.current_weapon_index)
					{
						action->desired_weapon_index = worst;
					}
					else if (brain->action_ticks < 15)
					{
						/* (the action button held: a swap, as players_update_before_game reads it; the action alone
						would reload, or get into a vehicle) */
						action->control_flags |= FLAG(_unit_control_swap_weapons_bit);
						if (!brain->action_ticks)
							bots_route.pickups++;
						brain->action_ticks++;
					}
					else
					{
						brain->pickup_failed_object = brain->pickup_object;
						brain->pickup_failed_until = now + 20 * BOTS_TICKS_PER_SECOND;
						brain->pickup_object = NONE;
						brain->pickup_time = now + BOTS_PICKUP_REST_TICKS;
					}
				}
			}
		}
	}
	/* (v1.267: whatever above asked for, a carrier's triggers stay up, in a seat too: players.c reads the biped's own
	weapon, the flag, when a vehicle's gun is fired) */
	if (carrying)
	{
		action->control_flags &= ~(FLAG(_unit_control_weapon_primary_trigger_bit) |
			FLAG(_unit_control_weapon_secondary_trigger_bit) | FLAG(_unit_control_throw_grenade_bit));
		action->primary_trigger = 0.f;
	}
}

/* ---------- objectives (milestone 6)

What the game type asks for, on top of fighting and walking the map. Every
third of a second each bot picks a goal (bots_objective): a point to touch, or
a spot to hold. Within 12 world units, on the same floor and in a straight line
(or once at the waypoint nearest it), the bot walks straight for it
(bots_goal_walk); further away, its route goes to the waypoint nearest it.

- Capture the flag: a bot carrying the enemy flag takes it home to its own
  flag's base. A team's flag dropped somewhere: its bots go and touch it (it
  goes home); carried off: they hunt the carrier (seen first in a fight). Every
  third bot of a team defends (holds its base while its flag is home); the
  others go for the enemy flag, or escort the teammate carrying it. With one
  flag (assault), the flag's team defends and the other attacks.
- Oddball: the bot carrying a ball goes to safety and holds it there (v1.267):
  in a team game to its nearest teammate; free for all, or with nobody left on
  its side, to a spot away from the others (bots_goal_carrier_safety). The
  others go for a ball on the ground, hunt the enemy carrying one, or escort
  the teammate who has it.
- King of the hill: everyone holds the hill the game counts now (it moves with
  a moving hill).
- Race: the nearest flag the bot can touch now (the next one, or any one left
  this lap, by the race's type).

A bot carrying an objective never switches weapons, fires or throws grenades (a
switch or either trigger drops it); it turns to an enemy only within reach, for
a melee, and otherwise looks where it runs (v1.267). Slayer has no goal. */

#define BOTS_GOAL_TICKS 10
#define BOTS_GOAL_NEAR 12.f                 /* walking straight for a goal this close (and in sight) */
#define BOTS_GOAL_DIRECT_TICKS (8 * BOTS_TICKS_PER_SECOND)
#define BOTS_GOAL_BLOCKED_TICKS (5 * BOTS_TICKS_PER_SECOND)

/* the race's and the hill's (game_engine_race.c, game_engine_king.c) */
boolean game_engine_race_bot_can_touch(long player_index, long flag_number);
boolean game_engine_king_bot_hill(real_point3d *center, real *radius);

/* whose unit carries a weapon (an absolute player index, NONE for none) */
static long bots_carrier(
	long weapon_index)
{
	struct weapon_datum *weapon = weapon_get(weapon_index);
	struct unit_datum *unit;

	if (weapon->object.parent_object_index == NONE ||
		!(unit = (struct unit_datum *)object_try_and_get(weapon->object.parent_object_index)) ||
		!TEST_FLAG(_object_mask_unit, unit->object.type) || unit->unit.player_index == NONE)
	{
		return NONE;
	}
	return DATUM_INDEX_TO_ABSOLUTE_INDEX(unit->unit.player_index);
}

/* the objective (a flag, a ball) the unit carries, NONE */
static long bots_carried_objective(
	struct unit_datum const *unit)
{
	short slot;

	for (slot = 0; slot < MAXIMUM_WEAPONS_PER_UNIT; slot++)
	{
		long weapon_index = unit->unit.weapon_object_indices[slot];

		if (weapon_index != NONE && object_try_and_get(weapon_index) && weapon_is_flag(weapon_index))
			return weapon_index;
	}
	return NONE;
}

/* whether the unit carries an objective */
static boolean bots_carries_objective(
	struct unit_datum const *unit)
{
	return bots_carried_objective(unit) != NONE;
}

static void bots_set_goal(
	struct bots_brain *brain,
	short kind,
	short reason,
	real_point3d const *point,
	real radius,
	long object_index)
{
	if (brain->goal_kind != kind || bots_distance3d(point, &brain->goal_point) > 3.f)
	{
		/* (a new goal, or one gone far: a route to it now) */
		brain->goal_plan_time = 0;
		brain->goal_direct_since = 0;
		brain->hold_until = 0;
		brain->goal_no_route = FALSE;
	}
	brain->goal_kind = kind;
	brain->goal_reason = reason;
	brain->goal_point = *point;
	brain->goal_radius = radius;
	brain->goal_object = object_index;
}

/* the bot's place among its team's bots (0 first): every third defends */
static short bots_team_rank(
	long absolute_player_index,
	struct player_datum const *player)
{
	short rank = 0;
	long index;

	for (index = 0; index < absolute_player_index; index++)
	{
		struct player_datum *other = bots_player_at(index);

		if (other && other->team_index == player->team_index &&
			network_player_is_bot(&other->network_player_data))
		{
			rank++;
		}
	}
	return rank;
}

/* how many bots are on a player's team */
static short bots_team_bots(
	struct player_datum const *player)
{
	short count = 0;
	long index;

	for (index = 0; index < BOTS_PLAYERS; index++)
	{
		struct player_datum *other = bots_player_at(index);

		if (other && other->team_index == player->team_index &&
			network_player_is_bot(&other->network_player_data))
		{
			count++;
		}
	}
	return count;
}

/* game_engine_ctf.c's (port: the bots') */
boolean game_engine_ctf_bot_flag(long team_index, real_point3d *spot, long *weapon_index, boolean *at_home);

static void bots_goal_ctf(
	struct bots_brain *brain,
	long absolute_player_index,
	struct player_datum const *player,
	struct unit_datum const *unit,
	real_point3d const *position)
{
	long flags[2] = { NONE, NONE };
	long carriers[2] = { NONE, NONE };
	real_point3d flag_points[2], spots[2];
	boolean at_home[2] = { FALSE, FALSE }, spot_valid[2];
	short team = (short)player->team_index;
	short other = (short)(1 - team);
	boolean defender;
	short index;

	if (team < 0 || team > 1)
		return;
	/* (the game's own: each team's flag spot, where its flag goes home to and where it scores, its flag, and
	whether the flag's at home: untouched since it was put there. A map with more than one flag spot a team, or a
	game that swaps them, threw the bots' own guess off: they kept going back to a flag that was home) */
	for (index = 0; index < 2; index++)
	{
		spot_valid[index] = game_engine_ctf_bot_flag(index, &spots[index], &flags[index], &at_home[index]);
		if (flags[index] != NONE)
		{
			item_get_position_even_if_in_inventory(flags[index], &flag_points[index]);
			carriers[index] = bots_carrier(flags[index]);
		}
	}
	/* carrying the enemy flag: home with it */
	if (flags[other] != NONE && carriers[other] == absolute_player_index && spot_valid[team])
	{
		bots_set_goal(brain, _bots_goal_touch, _bots_reason_carry, &spots[team], 0.f, NONE);
		brain->goal_urgent = TRUE;
		return;
	}
	/* (one guard a team, and only a team of 3 or more bots: the second of them; every third bot guarded, two on a
	team of 5, and they crowded the flag) */
	defender = flags[other] == NONE ? TRUE : flags[team] == NONE ? FALSE :
		bots_team_rank(absolute_player_index, player) == 1 && bots_team_bots(player) >= 3;
	/* its team's flag away from home: hunt the carrier, or touch the flag (the defenders, and anyone near) */
	if (flags[team] != NONE && !at_home[team])
	{
		if (carriers[team] != NONE)
		{
			struct player_datum *carrier = bots_player_at(carriers[team]);

			if (carrier && carrier->unit_index != NONE && (defender || bots_distance3d(position, &flag_points[team]) < 30.f ||
				flags[other] == NONE))
			{
				object_get_origin(carrier->unit_index, &flag_points[team]);
				bots_set_goal(brain, _bots_goal_touch, _bots_reason_hunt, &flag_points[team], 0.f, carrier->unit_index);
				brain->goal_hunt_unit = carrier->unit_index;
				return;
			}
		}
		else if (defender || bots_distance3d(position, &flag_points[team]) < 25.f || flags[other] == NONE)
		{
			bots_set_goal(brain, _bots_goal_touch, _bots_reason_return, &flag_points[team], 0.f, flags[team]);
			return;
		}
	}
	if (defender && spot_valid[team])
	{
		bots_set_goal(brain, _bots_goal_hold, _bots_reason_defend, &spots[team], 6.f, NONE);
		return;
	}
	if (flags[other] == NONE)
		return;
	/* attacking: the enemy flag, or escorting the teammate who has it */
	if (carriers[other] != NONE)
	{
		struct player_datum *carrier = bots_player_at(carriers[other]);

		if (carrier && carrier->unit_index != NONE)
		{
			object_get_origin(carrier->unit_index, &flag_points[other]);
			bots_set_goal(brain, _bots_goal_hold, _bots_reason_escort, &flag_points[other], 5.f, carrier->unit_index);
		}
		return;
	}
	bots_set_goal(brain, _bots_goal_touch, _bots_reason_take, &flag_points[other], 0.f, flags[other]);
	(void)unit;
}

/* (v1.267) a ball carrier's way to safety. A team game: the nearest teammate on foot, held beside (its team escorts
the carrier, so they close on each other). Free for all, or nobody left on its side: a spot nearer it than any enemy
(none can cut it off on the way), as far from the nearest of them as it can be less a little for the walk there;
looked at again every 4 seconds, or at once when an enemy gets nearer it than the carrier, and changed only for one
clearly better. Held there: the ball scores while it's held. The enemies' places are known, as a motion tracker
shows them. The carriers had kept walking round the map with it, into whoever was there */
#define BOTS_FLEE_TICKS (4 * BOTS_TICKS_PER_SECOND)
#define BOTS_FLEE_TRAVEL 0.3f                /* a unit of walk costs this much of the distance from the enemies */
#define BOTS_FLEE_BETTER 3.f                 /* a new spot only this much better than the one it's going to */
#define BOTS_FLEE_RANGE 80.f                 /* the waypoints looked at: this near the carrier */
#define BOTS_FLEE_HOLD 3.f

static real bots_flee_score(
	real_point3d const *spot,
	real_point3d const *position,
	real_point3d const *enemies,
	short enemy_count)
{
	real di = spot->x - position->x, dj = spot->y - position->y, dk = spot->z - position->z;
	real mine = di * di + dj * dj + dk * dk;
	real nearest = REAL_MAX;
	short index;

	for (index = 0; index < enemy_count; index++)
	{
		real ei = spot->x - enemies[index].x, ej = spot->y - enemies[index].y, ek = spot->z - enemies[index].z;
		real distance = ei * ei + ej * ej + ek * ek;

		if (distance < nearest)
			nearest = distance;
	}
	/* (on their side of it: they'd meet the carrier on its way) */
	if (nearest <= mine)
		return -REAL_MAX;
	return (real)sqrt(nearest) - BOTS_FLEE_TRAVEL * (real)sqrt(mine);
}

static __attribute__((noinline)) void bots_goal_carrier_safety(
	struct bots_brain *brain,
	long absolute_player_index,
	struct player_datum const *player,
	real_point3d const *position,
	boolean teams)
{
	long mate = teams ? bots_teammate_near(absolute_player_index, player, position, REAL_MAX, NONE) : NONE;

	if (mate != NONE)
	{
		/* (its point the teammate's: a new spot looked for when there's none) */
		object_get_origin(mate, &brain->flee_point);
		brain->flee_valid = FALSE;
	}
	else
	{
		real_point3d enemies[BOTS_PLAYERS];
		short enemy_count = 0;
		long now = game_time_get();
		real current;
		long index;

		for (index = 0; index < BOTS_PLAYERS; index++)
		{
			struct player_datum *other = index != absolute_player_index ? bots_player_at(index) : NULL;
			struct object_datum *object;

			if (other && other->unit_index != NONE && (!teams || other->team_index != player->team_index) &&
				(object = (struct object_datum *)object_try_and_get(other->unit_index)) &&
				!TEST_FLAG(object->object.damage_flags, _object_dead_bit))
			{
				object_get_origin(other->unit_index, &enemies[enemy_count++]);
			}
		}
		/* (nobody about: every spot scores alike, so it stays where it is) */
		current = brain->flee_valid ? bots_flee_score(&brain->flee_point, position, enemies, enemy_count) : -REAL_MAX;
		if (!brain->flee_valid || now >= brain->flee_until || current == -REAL_MAX)
		{
			real best = bots_flee_score(position, position, enemies, enemy_count);
			real_point3d const *best_point = position;
			short waypoint;

			for (waypoint = 0; waypoint < bots_route.waypoint_count; waypoint++)
			{
				struct bots_waypoint const *candidate = &bots_route.waypoints[waypoint];
				real score;

				if (!candidate->link_count || candidate->teleport_source ||
					bots_distance2d(&candidate->point, position) > BOTS_FLEE_RANGE)
				{
					continue;
				}
				score = bots_flee_score(&candidate->point, position, enemies, enemy_count);
				if (score > best)
				{
					best = score;
					best_point = &candidate->point;
				}
			}
			if (current == -REAL_MAX || best > current + BOTS_FLEE_BETTER)
				brain->flee_point = *best_point;
			brain->flee_valid = TRUE;
			brain->flee_until = now + BOTS_FLEE_TICKS;
		}
	}
	bots_set_goal(brain, _bots_goal_hold, _bots_reason_carry, &brain->flee_point, BOTS_FLEE_HOLD, mate);
	brain->goal_urgent = TRUE;
}

static void bots_goal_oddball(
	struct bots_brain *brain,
	long absolute_player_index,
	struct player_datum const *player,
	struct unit_datum const *unit,
	real_point3d const *position)
{
	struct object_iterator iterator;
	boolean teams = game_engine_get_variant()->universal_variant.teams;
	long best = NONE;
	short best_reason = _bots_reason_none;
	real best_distance = REAL_MAX;
	real_point3d best_point;
	long best_object = NONE;

	if (bots_carries_objective(unit))
	{
		/* (v1.267: to safety with it, and held there. It had walked round the map, the walk's own destinations) */
		bots_goal_carrier_safety(brain, absolute_player_index, player, position, teams);
		return;
	}
	brain->flee_valid = FALSE;
	object_iterator_new(&iterator, _object_mask_weapon, 0);
	while (object_iterator_next(&iterator))
	{
		long carrier_index;
		real_point3d point;
		short reason;
		long object_index = iterator.index;
		real distance;

		if (!weapon_is_flag(iterator.index))
			continue;
		item_get_position_even_if_in_inventory(iterator.index, &point);
		carrier_index = bots_carrier(iterator.index);
		if (carrier_index == NONE)
		{
			reason = _bots_reason_take;
		}
		else
		{
			struct player_datum *carrier = bots_player_at(carrier_index);

			if (!carrier || carrier->unit_index == NONE)
				continue;
			object_index = carrier->unit_index;
			object_get_origin(carrier->unit_index, &point);
			reason = teams && carrier->team_index == player->team_index ? _bots_reason_escort : _bots_reason_hunt;
		}
		distance = bots_distance3d(position, &point);
		if (distance < best_distance)
		{
			best = iterator.index;
			best_reason = reason;
			best_distance = distance;
			best_point = point;
			best_object = object_index;
		}
	}
	if (best == NONE)
		return;
	if (best_reason == _bots_reason_escort)
	{
		bots_set_goal(brain, _bots_goal_hold, best_reason, &best_point, 5.f, best_object);
	}
	else
	{
		bots_set_goal(brain, _bots_goal_touch, best_reason, &best_point, 0.f, best_object);
		if (best_reason == _bots_reason_hunt)
			brain->goal_hunt_unit = best_object;
	}
	(void)absolute_player_index;
}

static void bots_goal_race(
	struct bots_brain *brain,
	long absolute_player_index,
	struct player_datum const *player,
	real_point3d const *position)
{
	long player_index = DATUM_INDEX_NEW(absolute_player_index, ((struct datum_header *)player)->identifier);
	short best = NONE;
	real best_distance = REAL_MAX;
	short index;

	for (index = 0; index < bots_route.race_flag_count; index++)
	{
		real distance = bots_distance3d(position, &bots_route.race_flags[index]);

		if (distance < best_distance && game_engine_race_bot_can_touch(player_index, bots_route.race_flag_numbers[index]))
		{
			best = index;
			best_distance = distance;
		}
	}
	if (best != NONE)
		bots_set_goal(brain, _bots_goal_touch, _bots_reason_hill, &bots_route.race_flags[best], 0.f, NONE);
}

/* ---------- fighting smarter (milestone 7)

Out of an objective (Slayer, a defender, nothing else to do), every 3 seconds
a bot looks for something worth going out of its way for, within 30 world units:
a powerup (overshield, camouflage; a health pack when its body is hurt), or a
weapon on the ground much better than both of its own (a rocket launcher, a
sniper rifle). Worth over distance; the walk to it is an objective's
(bots_goal_walk), and the weapon pickup picks it up there. A bot whose shield
is gone and whose body is under half backs off from what it fights for 2
seconds (and goes for a health pack, when there's one). In team games with
nothing else to do, a bot now and then heads for a teammate (a person first)
rather than an empty part of the map. */

#define BOTS_ITEM_RANGE 20.f
#define BOTS_ITEM_LOOK_TICKS (3 * BOTS_TICKS_PER_SECOND)
#define BOTS_ITEM_REST_TICKS (15 * BOTS_TICKS_PER_SECOND)  /* after going for one: none for a while */
#define BOTS_ITEM_TICKS (12 * BOTS_TICKS_PER_SECOND)

/* the worth of an item on the ground for this bot (0: none) */
static real bots_item_worth(
	struct unit_datum const *unit,
	long object_index,
	real best_carried)
{
	struct object_datum *object = object_get(object_index);

	if (object->object.parent_object_index != NONE)
		return 0.f;
	if (object->object.type == _object_type_equipment)
	{
		struct equipment_definition *definition = equipment_definition_get(object->definition_index);

		switch (definition->equipment.powerup_type)
		{
		case _equipment_powerup_overshield: return unit->object.shield_vitality > 1.01f ? 0.f : 100.f;
		case _equipment_powerup_active_camouflage:
			/* (not while its own camouflage lasts: one bot stood on a new one waiting for its own to run out) */
			return TEST_FLAG(unit->unit.flags, _unit_active_camouflaged_bit) || unit->unit.active_camouflage > 0.05f ? 0.f : 80.f;
		case _equipment_powerup_health: return unit->object.body_vitality < 0.6f ? 120.f * (1.f - unit->object.body_vitality) : 0.f;
		}
		return 0.f;
	}
	if (object->object.type == _object_type_weapon && !weapon_is_flag(object_index))
	{
		real score = bots_weapon_score(object_index, 10.f);
		short slot;

		/* (not one like a weapon it has: walking over that only takes its ammunition) */
		for (slot = 0; slot < MAXIMUM_WEAPONS_PER_UNIT; slot++)
		{
			long carried = unit->unit.weapon_object_indices[slot];

			if (carried != NONE && object_try_and_get(carried) && object_get(carried)->definition_index == object->definition_index)
				return 0.f;
		}
		return score > best_carried * 2.f && score > 1.f ? 60.f : 0.f;
	}
	return 0.f;
}

/* a power item worth the walk (NONE: none) */
static long bots_find_item(
	struct unit_datum const *unit,
	real_point3d const *position)
{
	struct object_iterator iterator;
	real best_carried = 0.f, best_value = 0.f;
	long best = NONE;
	short slot;

	for (slot = 0; slot < MAXIMUM_WEAPONS_PER_UNIT; slot++)
	{
		long weapon_index = unit->unit.weapon_object_indices[slot];

		if (weapon_index != NONE && object_try_and_get(weapon_index))
		{
			real score = bots_weapon_score(weapon_index, 10.f);

			if (score > best_carried)
				best_carried = score;
		}
	}
	object_iterator_new(&iterator, _object_mask_equipment | _object_mask_weapon, 0);
	while (object_iterator_next(&iterator))
	{
		real_point3d origin;
		real distance, value;

		object_get_origin(iterator.index, &origin);
		distance = bots_distance3d(position, &origin);
		if (distance > BOTS_ITEM_RANGE)
			continue;
		{
			/* (one bot an item: this one's looking, so it has none) */
			long index;

			for (index = 0; index < BOTS_PLAYERS; index++)
			{
				if (bots_brains[index].item_object == iterator.index && bots_brains[index].unit_index != NONE)
				{
					break;
				}
			}
			if (index < BOTS_PLAYERS)
				continue;
		}
		value = bots_item_worth(unit, iterator.index, best_carried);
		if (value <= 0.f)
			continue;
		value /= 5.f + distance;
		if (value > best_value)
		{
			best = iterator.index;
			best_value = value;
		}
	}
	return best;
}

/* out of an objective: an item worth the walk */
static void bots_goal_item(
	struct bots_brain *brain,
	struct unit_datum const *unit,
	real_point3d const *position,
	long now)
{
	real_point3d origin;

	if (brain->item_object != NONE &&
		(!object_try_and_get(brain->item_object) || object_get(brain->item_object)->object.parent_object_index != NONE ||
			now > brain->item_until))
	{
		if (!object_try_and_get(brain->item_object) || object_get(brain->item_object)->object.parent_object_index != NONE)
			bots_route.items_taken++;
		brain->item_object = NONE;
		brain->item_time = now + BOTS_ITEM_REST_TICKS;
	}
	if (unit->object.parent_object_index != NONE)
	{
		/* (in a vehicle: nothing to pick up) */
		brain->item_object = NONE;
		return;
	}
	if (brain->item_object == NONE && now >= brain->item_time)
	{
		brain->item_time = now + BOTS_ITEM_LOOK_TICKS;
		brain->item_object = bots_find_item(unit, position);
		brain->item_until = now + BOTS_ITEM_TICKS;
	}
	if (brain->item_object == NONE)
		return;
	object_get_origin(brain->item_object, &origin);
	bots_set_goal(brain, _bots_goal_touch, _bots_reason_item, &origin, 0.f, brain->item_object);
}

/* ---------- vehicles (milestone 8)

A bot on foot looks for a vehicle every 2 seconds (not while carrying an
objective, holding a hill or defending): an empty one within 15 world units to
drive when where it's going is more than 25 away; a teammate's Warthog with
its gun free to man; a turret to man when it has seen an enemy in the last 5
seconds. The walk to it is an objective's, to the side of the vehicle the seat
is on; there the game offers the seat (the action button's "enter"), and the bot
presses the button. 10 seconds without getting in: given up.

Crews (build 40): a teammate's free gun is what a bot wants most (within 25),
then a vehicle to drive, then a teammate's passenger seat (within 12). A
Warthog's driver waits for its gunner before it goes anywhere (20 seconds, or 6
with no teammate on foot within 25; then it gets out, and no bot drives that
Warthog for 30 seconds); a bot only takes a Warthog's wheel with a teammate on
foot within 20 of it, and any driver waits up to 8 seconds while
teammates are on their way to its seats. In free for all a bot doesn't drive a
vehicle with a separate gun. Passengers stay in while there's a driver. A bot in
a vehicle sees past its own vehicle (it used to block every look, so drivers
and gunners never fired), and an enemy's vehicle counts as seeing the enemy.

Driving: Halo's vehicles steer toward where the camera faces, so the bot faces
the way its route goes (its waypoints, 3 world units counting as there) and
holds the throttle forward (slower into sharp turns). A Ghost's, a Banshee's or
a Scorpion's driver also aims its guns at what it fights (and so drives at it);
a Warthog's driver keeps to its route. A Banshee climbs or dives toward a
waypoint's height plus 2. Stuck for 3 seconds: reverse for 1.5; stuck twice, or
the vehicle on its side: out. Gunning (a Warthog's gun, a turret): the fight's
aiming and firing, no walking; out when the Warthog has had no driver for 5
seconds, or a turret has had nothing to shoot for 15. A passenger seat: out at
once.

v1.230: just spawned (a game's start, or back from a death), a bot looks
further for 12 seconds: within 40 by its route, any trip counting as long, with
a teammate within 30 to man a Warthog's gun (a game's bots had stood by their
base's vehicles for its first 10 seconds, then walked off past them). A teammate
on the way to a Warthog's wheel makes its gun worth the walk, and a gunner in
first waits for the driver. Drivers park (braked to a stop) at a spot to hold
and at a goal a vehicle can't take, rather than going round and round it; the
crew gets out there for the flag, the ball, or home with the flag (the driver
only when alone). A lone Warthog's driver in CTF picks up a teammate on foot
within 60, else parks at home and waits; with its crew out, it parks by them.
With nothing else to do (Slayer), drivers head for the nearest enemy, not from
one item's spot to the next. A waypoint passed close by counts as reached, and
a point too near, too far to the side, is reversed round onto.

v1.332: a Warthog's driver waits 4 seconds for a gunner to set off toward it
(still up to 20 while one's on the way), then drives without one, the seat left
open (lab, Blood Gulch: drivers had held 36-40% of their time). A driver stuck
counts the hop's link against its kind of vehicle, keeps away from its waypoint
a while and plans a new route; after a reverse, the 3 seconds start again where
it ended (Scorpions got the same route into their base three times, and the
window that began before the reverse failed them each time: drivers out of a
stuck vehicle 229 -> 79 in Team Slayer, 110 -> 71 in CTF). */

#define BOTS_VEHICLE_RANGE 15.f
#define BOTS_SEAT_RANGE 25.f                    /* a teammate's free gun this far away */
#define BOTS_PASSENGER_RANGE 12.f
#define BOTS_VEHICLE_TRIP 25.f                  /* driving only for a trip longer than this */
#define BOTS_CREW_WAIT_TICKS (20 * BOTS_TICKS_PER_SECOND)      /* a Warthog's driver waits this long for a gunner on the way */
#define BOTS_CREW_NOTICE_TICKS (4 * BOTS_TICKS_PER_SECOND)     /* (v1.332) ... and this long for one to set off */
#define BOTS_PASSENGER_WAIT_TICKS (8 * BOTS_TICKS_PER_SECOND)  /* ... and this long for others on their way */
#define BOTS_VEHICLE_LOOK_TICKS (2 * BOTS_TICKS_PER_SECOND)
#define BOTS_VEHICLE_TRY_TICKS (10 * BOTS_TICKS_PER_SECOND)
#define BOTS_VEHICLE_REST_TICKS (15 * BOTS_TICKS_PER_SECOND)     /* after a seat it didn't get: none for a while */
#define BOTS_SPAWN_VEHICLE_TICKS (12 * BOTS_TICKS_PER_SECOND)   /* (v1.230) just spawned: a wider look for a vehicle */
#define BOTS_SPAWN_VEHICLE_RANGE 40.f           /* ... this far (by its route, when that's further than BOTS_VEHICLE_RANGE) */
#define BOTS_SPAWN_MATE_RANGE 30.f              /* ... with a teammate this near it to man a Warthog's gun */

/* vehicles.c's (port: the bots') */
short vehicle_bot_type(long vehicle_index);
#define BOTS_VEHICLE_TYPE_TANK 0
#define BOTS_VEHICLE_TYPE_JEEP 1
#define BOTS_VEHICLE_TYPE_ALIEN_SCOUT 4
#define BOTS_VEHICLE_TYPE_ALIEN_FIGHTER 5
#define BOTS_VEHICLE_TYPE_TURRET 6

/* (v1.229) a vehicle a bot may jump onto on its way to a seat past it, as players do: a Warthog or a Ghost, upright
and parked (a moving one isn't stood on) */
static boolean bots_vehicle_jumpable(
	long vehicle_index)
{
	struct object_datum *vehicle = (struct object_datum *)object_try_and_get(vehicle_index);
	short type;

	if (!vehicle || !TEST_FLAG(_object_mask_vehicle, vehicle->object.type))
		return FALSE;
	type = vehicle_bot_type(vehicle_index);
	return (type == BOTS_VEHICLE_TYPE_JEEP || type == BOTS_VEHICLE_TYPE_ALIEN_SCOUT) && vehicle->object.up.k > 0.9f &&
		vehicle->object.translational_velocity.i * vehicle->object.translational_velocity.i +
		vehicle->object.translational_velocity.j * vehicle->object.translational_velocity.j +
		vehicle->object.translational_velocity.k * vehicle->object.translational_velocity.k < 0.01f;
}

#if defined(OXBOX_BOT_TUNING)
/* (test build switch OXBOX_BOT_TUNING) a bot just spawned: its periodic looks (its goal, a better weapon, an item, a
vehicle, the look ahead, a look round) start at its own point in their intervals. Bots that spawn together, as all
of them do when a game starts, otherwise did each of these on the same tick as each other, for the rest of their
lives: a slow tick every second or so, with fast ones between. (Looking for enemies was staggered already: a fifth
of them a tick, bots_fight; Halo's own path searches are one a tick, bots_search_turn.) */
static void bots_brain_stagger(
	struct bots_brain *brain,
	long now)
{
	long index = (long)(brain - bots_brains);

	if (index < 0)
		index = 0;
	brain->goal_update_time = now + 1 + index % BOTS_GOAL_TICKS;
	brain->goal_look_time = now + 1 + (index * 3 + 5) % BOTS_GOAL_TICKS;
	brain->weapon_time = now + (index * 7) % BOTS_WEAPON_TICKS;
	brain->pickup_time = now + (index * 11 + 3) % BOTS_PICKUP_LOOK_TICKS;
	brain->item_time = now + (index * 13 + 7) % BOTS_ITEM_LOOK_TICKS;
	brain->vehicle_time = now + (index * 17 + 11) % BOTS_VEHICLE_LOOK_TICKS;
	brain->probe_time = now + index % 3;
	brain->scout_next = now + (index * 23) % (3 * BOTS_TICKS_PER_SECOND);
}
#endif

static short bots_seat_kind(
	long vehicle_index,
	short seat_index)
{
	if (seat_index < 0)
		return _bots_seat_none;
	if (unit_seat_is_driver(vehicle_index, seat_index))
		return _bots_seat_driver;
	if (unit_seat_is_gunner(vehicle_index, seat_index))
		return _bots_seat_gunner;
	return _bots_seat_other;
}

/* whether a vehicle has a gunner's seat apart from its driver's (a Warthog: the driver doesn't aim the gun) */
static boolean bots_vehicle_has_gunner_seat(
	long vehicle_index)
{
	struct unit_definition *definition = unit_definition_get(object_get(vehicle_index)->definition_index);
	short seat;

	for (seat = 0; seat < definition->unit.seats.count; seat++)
	{
		if (unit_seat_is_gunner(vehicle_index, seat) && !unit_seat_is_driver(vehicle_index, seat))
			return TRUE;
	}
	return FALSE;
}

/* a vehicle's seats (struct bots_seats, up with the prototypes) */
static void bots_vehicle_seats(
	long vehicle_index,
	struct bots_seats *seats)
{
	struct unit_definition *definition = unit_definition_get(object_get(vehicle_index)->definition_index);
	struct object_iterator units;
	struct unit_datum *rider;
	long riders[16];
	short seat;

	for (seat = 0; seat < NUMBEROF(riders); seat++)
		riders[seat] = NONE;
	object_iterator_new(&units, _object_mask_unit, 0);
	while ((rider = object_iterator_next(&units)) != NULL)
	{
		if (rider->object.parent_object_index == vehicle_index && rider->unit.parent_seat_index >= 0 &&
			rider->unit.parent_seat_index < NUMBEROF(riders))
		{
			riders[rider->unit.parent_seat_index] = units.index;
		}
	}
	seats->occupied = 0;
	for (seat = 0; seat < NUMBEROF(riders); seat++)
		if (riders[seat] != NONE)
			seats->occupied |= (unsigned short)FLAG(seat);
	seats->driver = seats->gunner = NONE;
	seats->driver_unit = seats->gunner_unit = NONE;
	seats->passenger_unit = NONE;
	seats->passengers = seats->passengers_free = 0;
	for (seat = 0; seat < definition->unit.seats.count && seat < NUMBEROF(riders); seat++)
	{
		short kind = bots_seat_kind(vehicle_index, seat);

		if (kind == _bots_seat_driver && seats->driver == NONE)
		{
			seats->driver = seat;
			seats->driver_unit = riders[seat];
		}
		else if (kind == _bots_seat_gunner && seats->gunner == NONE)
		{
			seats->gunner = seat;
			seats->gunner_unit = riders[seat];
		}
		else if (kind == _bots_seat_other)
		{
			seats->passengers++;
			if (riders[seat] == NONE)
				seats->passengers_free++;
			else if (seats->passenger_unit == NONE)
				seats->passenger_unit = riders[seat];
		}
	}
}

/* (v1.229) where a bot gets into its seat: the seat's entrance as the game finds it (unit_find_nearby_seat offers a
seat to a player within 1 of it, standing still). A passenger: the free passenger seat whose entrance is nearest.
NONE: none (the side the seat's on, as before) */
static short bots_seat_entrance(
	struct bots_brain const *brain,
	long vehicle_index,
	real_point3d const *position,
	real_point3d *entrance)
{
	struct unit_definition *definition = unit_definition_get(object_get(vehicle_index)->definition_index);
	struct bots_seats seats;
	real_point3d exit, point;
	real best_distance = REAL_MAX;
	short best = NONE;
	short seat;

	bots_vehicle_seats(vehicle_index, &seats);
	if (brain->vehicle_seat == _bots_seat_driver || brain->vehicle_seat == _bots_seat_gunner)
	{
		seat = brain->vehicle_seat == _bots_seat_driver ? seats.driver : seats.gunner;
		if (seat != NONE && unit_get_seat_entrance_point(brain->unit_index, vehicle_index, seat, entrance, &exit, NULL))
			return seat;
		return NONE;
	}
	for (seat = 0; seat < definition->unit.seats.count && seat < 16; seat++)
	{
		real distance;

		if (bots_seat_kind(vehicle_index, seat) != _bots_seat_other || TEST_FLAG(seats.occupied, seat) ||
			!unit_get_seat_entrance_point(brain->unit_index, vehicle_index, seat, &point, &exit, NULL))
		{
			continue;
		}
		distance = bots_distance3d(position, &point);
		if (distance < best_distance)
		{
			best_distance = distance;
			best = seat;
			*entrance = point;
		}
	}
	return best;
}

/* a unit's player's team (NONE: no player's) */
static long bots_unit_team(
	long unit_index)
{
	struct unit_datum *unit = unit_index != NONE ? (struct unit_datum *)object_try_and_get(unit_index) : NULL;
	struct player_datum *player = unit && unit->unit.player_index != NONE ?
		bots_player_at(DATUM_INDEX_TO_ABSOLUTE_INDEX(unit->unit.player_index)) : NULL;

	return player ? player->team_index : NONE;
}

/* how many other bots are going for a vehicle's seats of a kind */
static short bots_seat_takers(
	struct bots_brain const *brain,
	long vehicle_index,
	short seat_kind)
{
	short count = 0;
	long index;

	for (index = 0; index < BOTS_PLAYERS; index++)
	{
		struct bots_brain const *other = &bots_brains[index];

		if (other != brain && other->unit_index != NONE && other->vehicle_object == vehicle_index &&
			(seat_kind == NONE || other->vehicle_seat == seat_kind))
		{
			count++;
		}
	}
	return count;
}

/* (v1.230) how many other bots of a team are going for a vehicle's seat of a kind (a teammate on the way to a
Warthog's wheel: its gun's worth going for before the driver's in) */
static short bots_team_seat_takers(
	struct bots_brain const *brain,
	long vehicle_index,
	short seat_kind,
	long team)
{
	short count = 0;
	long index;

	for (index = 0; index < BOTS_PLAYERS; index++)
	{
		struct bots_brain const *other = &bots_brains[index];

		if (other != brain && other->unit_index != NONE && other->vehicle_object == vehicle_index &&
			other->vehicle_seat == seat_kind && bots_unit_team(other->unit_index) == team)
		{
			count++;
		}
	}
	return count;
}

#define BOTS_CREWLESS_TICKS (30 * BOTS_TICKS_PER_SECOND)

static void bots_crewless_add(
	long vehicle_index,
	long now)
{
	short index, oldest = 0;

	for (index = 0; index < NUMBEROF(bots_route.crewless); index++)
	{
		if (bots_route.crewless[index].vehicle == vehicle_index || bots_route.crewless[index].until < now)
		{
			oldest = index;
			break;
		}
		if (bots_route.crewless[index].until < bots_route.crewless[oldest].until)
			oldest = index;
	}
	bots_route.crewless[oldest].vehicle = vehicle_index;
	bots_route.crewless[oldest].until = now + BOTS_CREWLESS_TICKS;
}

static boolean bots_crewless(
	long vehicle_index,
	long now)
{
	short index;

	for (index = 0; index < NUMBEROF(bots_route.crewless); index++)
	{
		/* (a time more than the wait away: an earlier game's) */
		if (bots_route.crewless[index].vehicle == vehicle_index && bots_route.crewless[index].until > now &&
			bots_route.crewless[index].until - now <= BOTS_CREWLESS_TICKS)
		{
			return TRUE;
		}
	}
	return FALSE;
}

/* a teammate on foot (not the bot itself, not one guarding or carrying an objective, holding a hill, or ((v1.230)) on
the way to a vehicle) within a distance: someone to man a gun, or for a lone Warthog's driver to pick up. The nearest;
(v1.230) a bot before a person, who may not want in. NONE: none */
static long bots_teammate_near(
	long absolute_player_index,
	struct player_datum const *player,
	real_point3d const *position,
	real range,
	long skip_unit)
{
	real best_score = REAL_MAX;
	long best = NONE;
	long index;

	for (index = 0; index < BOTS_PLAYERS; index++)
	{
		struct player_datum *other = index != absolute_player_index ? bots_player_at(index) : NULL;
		struct bots_brain const *mate = &bots_brains[index];
		struct unit_datum *unit;
		real_point3d origin;
		real distance;

		if (!other || other->team_index != player->team_index || other->unit_index == NONE || other->unit_index == skip_unit ||
			!(unit = (struct unit_datum *)object_try_and_get(other->unit_index)) ||
			unit->object.parent_object_index != NONE || TEST_FLAG(unit->object.damage_flags, _object_dead_bit) ||
			bots_carries_objective(unit))
		{
			continue;
		}
		if (mate->unit_index == other->unit_index &&
			(mate->goal_reason == _bots_reason_defend || mate->goal_reason == _bots_reason_hill ||
				mate->vehicle_object != NONE))
		{
			continue;
		}
		object_get_origin(other->unit_index, &origin);
		distance = bots_distance3d(position, &origin);
		if (distance >= range)
			continue;
		if (mate->unit_index != other->unit_index)
			distance += 20.f;
		if (distance < best_score)
		{
			best = other->unit_index;
			best_score = distance;
		}
	}
	return best;
}

/* (v1.230) how far a vehicle is by the bot's route: to the waypoint nearest it, and on (REAL_MAX: no route there).
The waypoints' costs are found once a look (explored) */
static real bots_vehicle_route_distance(
	struct bots_brain const *brain,
	real_point3d const *position,
	real_point3d const *point,
	long now,
	boolean *explored)
{
	real *cost = bots_scratch.cost;
	real best_distance = 12.f;
	short best = NONE;
	short index;

	if (!*explored)
	{
		bots_explore(brain, position, now, cost, bots_scratch.previous);
		*explored = TRUE;
	}
	for (index = 0; index < bots_route.waypoint_count; index++)
	{
		struct bots_waypoint const *waypoint = &bots_route.waypoints[index];
		real distance;

		if (cost[index] == REAL_MAX || (real)fabs(waypoint->point.z - point->z) > 3.f)
			continue;
		distance = bots_distance2d(&waypoint->point, point);
		if (distance < best_distance)
		{
			best = index;
			best_distance = distance;
		}
	}
	return best == NONE ? REAL_MAX : cost[best] + best_distance;
}

/* a vehicle worth getting into (NONE: none), and the seat: a teammate's free gun first (a Warthog's no use without
its gunner), an empty vehicle to drive on a long trip, a turret after a fight, a teammate's passenger seat (a
Scorpion's sides) last. (v1.230) Just spawned (a game's start, or back from a death): one further off, by its
route (on another floor too), and any trip counts as long: a game's bots had walked off past their base's
vehicles, only one within 15 on the same floor, for a trip of 25 or more, being worth it */
#define BOTS_HEADWAY_FAR 25.f                   /* (v1.230) a driver this far from its goal ... */
#define BOTS_HEADWAY_TICKS (6 * BOTS_TICKS_PER_SECOND) /* ... getting no nearer it by this in each of two windows
                                                   this long gets out, and leaves the vehicle a while: */
#define BOTS_HEADWAY_GAIN 6.f
#define BOTS_HEADWAY_SKIP_TICKS (30 * BOTS_TICKS_PER_SECOND)

static long bots_find_vehicle(
	struct bots_brain *brain,
	struct player_datum const *player,
	real_point3d const *position,
	boolean long_trip,
	long now,
	short *seat_wanted)
{
	struct object_iterator iterator;
	boolean teams = game_engine_get_variant() && game_engine_get_variant()->universal_variant.teams;
	boolean fighting = brain->target != NONE && now - brain->target_seen_time < 5 * BOTS_TICKS_PER_SECOND;
	boolean fresh = now - brain->spawn_time < BOTS_SPAWN_VEHICLE_TICKS;
	real drive_range = fresh ? BOTS_SPAWN_VEHICLE_RANGE : BOTS_VEHICLE_RANGE;
	short engine = game_engine_get_variant() ? game_engine_get_variant()->game_engine_index : 0;
	real seat_range = fresh ? BOTS_SPAWN_VEHICLE_RANGE : BOTS_SEAT_RANGE;
	boolean explored = FALSE;
	real best_score = 0.f;
	long best = NONE;
	/* ((v1.329) the flag or the ball carried: never a turret, which goes nowhere) */
	boolean carrier = brain->unit_index != NONE && object_try_and_get(brain->unit_index) &&
		bots_carries_objective((struct unit_datum *)object_get(brain->unit_index));

	if (fresh)
		long_trip = TRUE;
	/* (v1.230) an objective game (the flag, the ball, the hill): a third of a team's bots in vehicles at most, the rest on
	foot for it (a flag carrier aside: its ride home). With every bot that could driving, nobody took the flag.
	((v1.278) Slayer too, a third of all bots in a free for all: on Blood Gulch half of them were after the vehicles
	parked at the bases, and fought and died round them, never out in the middle) */
	if ((engine == game_engine_slayer || (teams && (engine == game_engine_ctf || engine == game_engine_oddball ||
		engine == game_engine_king))) &&
		!(engine == game_engine_ctf && brain->unit_index != NONE && object_try_and_get(brain->unit_index) &&
			bots_carries_objective((struct unit_datum *)object_get(brain->unit_index))))
	{
		short riding = 0, others = 0;
		long index;

		for (index = 0; index < BOTS_PLAYERS; index++)
		{
			struct bots_brain const *other = &bots_brains[index];

			if (other != brain && other->unit_index != NONE &&
				(!teams || bots_unit_team(other->unit_index) == player->team_index))
			{
				others++;
				if (other->seat_kind != _bots_seat_none || other->vehicle_object != NONE)
					riding++;
			}
		}
		if (riding * 3 >= (teams ? bots_team_bots(player) : others + 1))
			return NONE;
	}
	object_iterator_new(&iterator, _object_mask_vehicle, 0);
	while (object_iterator_next(&iterator))
	{
		struct object_datum *vehicle = object_get(iterator.index);
		boolean turret = vehicle_bot_type(iterator.index) == BOTS_VEHICLE_TYPE_TURRET;
		boolean still = vehicle->object.translational_velocity.i * vehicle->object.translational_velocity.i +
			vehicle->object.translational_velocity.j * vehicle->object.translational_velocity.j < 0.01f;
		boolean mate_drives, mate_coming, enemy_aboard;
		struct bots_seats seats;
		real distance, score, rise = (real)fabs(vehicle->object.position.z - position->z);

		if (vehicle->object.parent_object_index != NONE || TEST_FLAG(vehicle->object.damage_flags, _object_dead_bit) ||
			rise > (fresh ? 8.f : 2.f) || (iterator.index == brain->vehicle_skip_object && now < brain->vehicle_skip_until))
		{
			continue;
		}
		distance = bots_distance2d(position, &vehicle->object.position);
		if (distance > seat_range)
			continue;
		if (fresh && (distance > BOTS_VEHICLE_RANGE || rise > 2.f))
		{
			distance = bots_vehicle_route_distance(brain, position, &vehicle->object.position, now, &explored);
			if (distance > seat_range)
				continue;
		}
		bots_vehicle_seats(iterator.index, &seats);
		if (vehicle->object.up.k < 0.6f)
		{
			/* (on its side or its roof: an empty one to drive, flipped back first, as a player does with the action
			button: bots_vehicle_update) */
			score = 2.f - distance / 30.f;
			if (!turret && seats.driver != NONE && seats.driver_unit == NONE && seats.gunner_unit == NONE && long_trip &&
				still && distance < drive_range && !bots_seat_takers(brain, iterator.index, _bots_seat_driver) &&
				score > best_score)
			{
				best = iterator.index;
				best_score = score;
				*seat_wanted = _bots_seat_driver;
			}
			continue;
		}
		mate_drives = teams && seats.driver_unit != NONE && bots_unit_team(seats.driver_unit) == player->team_index;
		/* (v1.230) a teammate on the way to its wheel: its gun's worth the walk now (the driver waits for it), and the
		vehicle isn't for driving with someone else's in it */
		mate_coming = teams && seats.driver_unit == NONE &&
			bots_team_seat_takers(brain, iterator.index, _bots_seat_driver, player->team_index) > 0;
		enemy_aboard = teams &&
			((seats.gunner_unit != NONE && bots_unit_team(seats.gunner_unit) != player->team_index) ||
				(seats.passenger_unit != NONE && bots_unit_team(seats.passenger_unit) != player->team_index));
#if !defined(BOTS_LAB_OLD_TURRET)
		if (turret && carrier)
			continue;
#endif
		if (turret)
		{
			/* (a turret: manned when there's been a fight; its seat, the driver's or the gunner's) */
			short kind = seats.driver != NONE ? _bots_seat_driver : _bots_seat_gunner;
			long rider = seats.driver != NONE ? seats.driver_unit : seats.gunner_unit;

			score = 3.f - distance / 30.f;
			if (fighting && distance < drive_range && (seats.driver != NONE || seats.gunner != NONE) && rider == NONE &&
				!bots_seat_takers(brain, iterator.index, NONE) && score > best_score)
			{
				best = iterator.index;
				best_score = score;
				*seat_wanted = kind;
			}
			continue;
		}
		/* a teammate's free gun (driving, or waiting for its gunner; (v1.230) or a teammate on the way to drive) */
		score = 4.f - distance / 30.f;
		if (seats.gunner != NONE && seats.gunner_unit == NONE && (mate_drives || mate_coming) &&
			!bots_seat_takers(brain, iterator.index, _bots_seat_gunner) && score > best_score)
		{
			best = iterator.index;
			best_score = score;
			*seat_wanted = _bots_seat_gunner;
			continue;
		}
		/* an empty one to drive (one with a separate gun only in a team game, with a teammate near to man it, and
		not one whose last driver waited for a gunner in vain) */
		score = 2.f - distance / 30.f;
		if (seats.driver != NONE && seats.driver_unit == NONE && long_trip && still && distance < drive_range && !enemy_aboard &&
			(seats.gunner == NONE || (teams && !bots_crewless(iterator.index, now) &&
				bots_teammate_near((long)(brain - bots_brains), player, &vehicle->object.position,
					fresh ? BOTS_SPAWN_MATE_RANGE : 20.f, NONE) != NONE)) &&
			!bots_seat_takers(brain, iterator.index, _bots_seat_driver) && score > best_score)
		{
			best = iterator.index;
			best_score = score;
			*seat_wanted = _bots_seat_driver;
			continue;
		}
		/* a teammate's passenger seat, close by */
		score = 1.f - distance / 30.f;
		if (seats.passengers_free > bots_seat_takers(brain, iterator.index, _bots_seat_other) && mate_drives &&
			distance < (fresh ? BOTS_PASSENGER_RANGE * 1.5f : BOTS_PASSENGER_RANGE) && score > best_score)
		{
			best = iterator.index;
			best_score = score;
			*seat_wanted = _bots_seat_other;
		}
	}
	return best;
}

#define BOTS_FETCH_RANGE 60.f                   /* (v1.230) a lone Warthog's driver picks up a teammate this near, */
#define BOTS_FETCH_WAIT_TICKS (10 * BOTS_TICKS_PER_SECOND)  /* ... parked by them this long at most, */
#define BOTS_FETCH_SKIP_TICKS (30 * BOTS_TICKS_PER_SECOND)  /* ... then not them again for this long */
#define BOTS_CREW_LEFT_TICKS (40 * BOTS_TICKS_PER_SECOND)
#define BOTS_CREW_LEFT_RANGE 40.f
#define BOTS_HOME_RANGE 15.f
/* whether a Warthog driver's crew who got out last is still with it: on foot, alive, within 40, for 40 seconds since
(bots_goal_driver) */
static boolean bots_crew_left_near(
	struct bots_brain const *brain,
	real_point3d const *position,
	long now)
{
	struct unit_datum *crew;
	real_point3d crew_position;

	if (brain->crew_left_unit == NONE || now - brain->crew_left_time > BOTS_CREW_LEFT_TICKS ||
		!object_try_and_get(brain->crew_left_unit))
	{
		return FALSE;
	}
	crew = (struct unit_datum *)object_get(brain->crew_left_unit);
	if (!TEST_FLAG(_object_mask_unit, crew->object.type) || crew->object.parent_object_index != NONE ||
		crew->object.body_vitality <= 0.f)
	{
		return FALSE;
	}
	object_get_origin(brain->crew_left_unit, &crew_position);
	return bots_distance3d(position, &crew_position) < BOTS_CREW_LEFT_RANGE;
}

boolean game_engine_ctf_bot_flag(long team_index, real_point3d *spot, long *weapon_index, boolean *at_home);

#define BOTS_DISMOUNT_RANGE 15.f                /* (v1.230) out of a vehicle for an objective this near (a base's flag
                                                   is inside it, past where a vehicle goes) */
#define BOTS_DISMOUNT_SPEED 0.15f               /* ... the vehicle this slow (world units a tick) */

/* (v1.230) whether a bot in a vehicle gets out for its objective: one a vehicle can't take (the enemy flag or the
ball, its own flag to bring back, home with the flag to score) a short walk off, and the vehicle slow (parked
there, bots_goal_walk, or stuck). (A Warthog's crew went
round and round the enemy flag: nobody got out for it.) A driver only with nobody else aboard: its gunner gets
out for it while the driver waits (bots_goal_driver) */
static boolean bots_dismount_wanted(
	struct bots_brain const *brain,
	struct object_datum const *vehicle)
{
	real_vector3d const *velocity = &vehicle->object.translational_velocity;
	real_point3d position;

	object_get_origin(brain->unit_index, &position);
	/* (a defender: out at its flag, stopped there, to guard it on foot: one sat in a parked Ghost all game) */
	if (brain->goal_kind == _bots_goal_hold && brain->goal_reason == _bots_reason_defend)
	{
		return bots_distance2d(&position, &brain->goal_point) < brain->goal_radius + 6.f &&
			velocity->i * velocity->i + velocity->j * velocity->j < 0.04f * 0.04f;
	}
	if (brain->goal_kind != _bots_goal_touch ||
		(brain->goal_reason != _bots_reason_take && brain->goal_reason != _bots_reason_return &&
			brain->goal_reason != _bots_reason_carry))
	{
		return FALSE;
	}
	if (velocity->i * velocity->i + velocity->j * velocity->j >= BOTS_DISMOUNT_SPEED * BOTS_DISMOUNT_SPEED ||
		(real)fabs(position.z - brain->goal_point.z) >= 4.f)
	{
		return FALSE;
	}
	/* (near, or (parked where the vehicle can get no nearer) within BOTS_DRIVE_PARK_FAR and stopped: on foot from there) */
	return bots_distance2d(&position, &brain->goal_point) <
		(velocity->i * velocity->i + velocity->j * velocity->j < 0.04f * 0.04f ? BOTS_DRIVE_PARK_FAR : BOTS_DISMOUNT_RANGE);
}

/* the bot's vehicle, this tick: in one (what to do there), or going for one (a goal) */
static void bots_vehicle_update(
	struct bots_brain *brain,
	struct player_datum const *player,
	struct unit_datum *unit,
	long now)
{
	long vehicle_index = unit->object.parent_object_index;
	struct object_datum *vehicle = vehicle_index != NONE ? object_try_and_get(vehicle_index) : NULL;
	real_point3d position;

	brain->driving = FALSE;
	brain->flying = FALSE;
	brain->drive_hold = FALSE;
	brain->drive_parked_ticks = brain->drive_park && brain->drive_parked_ticks < 0x7000 ? brain->drive_parked_ticks + 1 : 0;
	brain->drive_park = FALSE;
	brain->press_action = FALSE;
	brain->seat_kind = _bots_seat_none;
	/* (v1.230) a unit new to the brain (its first tick: bots_walk makes it the brain's after this): nothing yet. A
	seat's entrance is found for the brain's unit (unit_get_seat_entrance_point): the last life's, or none at a game's
	start, crashed once bots looked for a vehicle at once */
	if (brain->unit_index != player->unit_index)
		return;
	if (vehicle && !TEST_FLAG(_object_mask_vehicle, vehicle->object.type))
		vehicle = NULL;
	if (vehicle)
	{
		long since = brain->idle_since;

		brain->vehicle_object = NONE;
		brain->seat_kind = bots_seat_kind(vehicle_index, unit->unit.parent_seat_index);
		if (!brain->drive_progress_time)
		{
			/* (just in) */
			bots_route.vehicle_entries++;
			brain->drive_progress_time = now;
			brain->drive_progress_point = vehicle->object.position;
			brain->drive_stuck = 0;
			brain->idle_since = now;
			brain->route_count = 0;
			brain->path_valid = FALSE;
		}
		switch (brain->seat_kind)
		{
		case _bots_seat_driver:
		{
			boolean turret = vehicle_bot_type(vehicle_index) == BOTS_VEHICLE_TYPE_TURRET;

			if (turret)
			{
				/* (a turret's seat: gunning. (v1.329) Never with the flag or the ball: a turret goes nowhere, and a carrier
				that got on one on tls_devils_drop sat there for good) */
				brain->seat_kind = _bots_seat_gunner;
#if defined(BOTS_LAB_CARRIER_TURRET)
				if (bots_carries_objective(unit))
					bots_log("bots lab: a carrier on a turret");
#endif
#if !defined(BOTS_LAB_OLD_TURRET)
				if (bots_carries_objective(unit))
#else
				if (0)
#endif
				{
					brain->press_action = TRUE;
					break;
				}
				bots_route.gunning_ticks++;
				brain->arrival_time = now;
				if (brain->target_visible)
					brain->idle_since = now;
				if (now - since > 15 * BOTS_TICKS_PER_SECOND)
					brain->press_action = TRUE;
				break;
			}
			brain->driving = TRUE;
			brain->vehicle_type = vehicle_bot_type(vehicle_index);
			brain->driver_aims = !bots_vehicle_has_gunner_seat(vehicle_index);
			brain->flying = vehicle_bot_type(vehicle_index) == BOTS_VEHICLE_TYPE_ALIEN_FIGHTER;
			bots_route.driving_ticks++;
			if (vehicle->object.up.k < 0.3f)
			{
				brain->press_action = TRUE;
				break;
			}
			/* (v1.230) headway: a driver far from its goal and getting no nearer it (a Warthog creeping round, a
			Scorpion that never got going: CTF bots sat in them while the flag stayed home) gets out and leaves that
			vehicle a while: on foot is faster. Not while it waits for its crew or parks */
			{
				real_point3d const *aim = brain->goal_kind ? &brain->goal_point :
					brain->route_position < brain->route_count ?
						&bots_route.waypoints[brain->route[brain->route_count - 1]].point : NULL;
				real away = aim ? bots_distance2d(&vehicle->object.position, aim) : 0.f;

				if (away < BOTS_HEADWAY_FAR || brain->crew_wait_since || brain->drive_parked_ticks)
				{
					brain->headway_time = 0;
					brain->headway_misses = 0;
				}
				else if (!brain->headway_time)
				{
					brain->headway_time = now;
					brain->headway_distance = away;
				}
				else if (now - brain->headway_time >= BOTS_HEADWAY_TICKS)
				{
					brain->headway_misses = brain->headway_distance - away < BOTS_HEADWAY_GAIN ? brain->headway_misses + 1 : 0;
					brain->headway_time = now;
					brain->headway_distance = away;
					if (brain->headway_misses >= 2)
					{
						brain->headway_time = 0;
						brain->headway_misses = 0;
						brain->vehicle_skip_object = vehicle_index;
						brain->vehicle_skip_until = now + BOTS_HEADWAY_SKIP_TICKS;
						bots_route.slow_exits++;
						brain->press_action = TRUE;
						break;
					}
				}
			}
			{
				/* the crew first: a Warthog waits for its gunner (20 seconds, then out: nobody's coming), and any
				vehicle a little for teammates on their way to its seats */
				struct bots_seats seats;
				boolean teams = game_engine_get_variant() && game_engine_get_variant()->universal_variant.teams;
				boolean need_gunner, coming;

				bots_vehicle_seats(vehicle_index, &seats);
				need_gunner = teams && seats.gunner != NONE && seats.gunner_unit == NONE;
				coming = bots_seat_takers(brain, vehicle_index, NONE) > 0;
#if !defined(BOTS_LAB_OLD_CREW_WAIT)
				/* ((v1.332) nobody on the way after BOTS_CREW_NOTICE_TICKS: off without a gunner, the seat left open (a
				Warthog's driver sat 20 seconds for a gunner nobody was sending, a third to a half of all its time,
				then got out); a gunner on its way is still waited for) */
				if (brain->crew_alone && !coming)
					need_gunner = FALSE;
#endif
				/* (the crew: who got out last, which the driver stays with in capture the flag: bots_goal_driver) */
				{
					long crew = seats.gunner_unit != NONE ? seats.gunner_unit : seats.passenger_unit;

					if (crew == NONE && brain->crew_unit != NONE)
					{
						brain->crew_left_unit = brain->crew_unit;
						brain->crew_left_time = now;
					}
					brain->crew_unit = crew;
				}
				/* (capture the flag, no gunner: no wait while the crew who got out is near, nor away from home, where
				the driver heads to pick one up; at home, the wait as before) */
				if (need_gunner && !coming && game_engine_get_variant() &&
					game_engine_get_variant()->game_engine_index == game_engine_ctf)
				{
					real_point3d home;
					long home_flag;
					boolean home_flag_at_home;

					if (bots_crew_left_near(brain, &vehicle->object.position, now) ||
						(game_engine_ctf_bot_flag(player->team_index, &home, &home_flag, &home_flag_at_home) &&
							bots_distance3d(&home, &vehicle->object.position) > BOTS_HOME_RANGE))
					{
						need_gunner = FALSE;
						brain->crew_wait_since = 0;
					}
				}
#if defined(BOTS_LAB_DRIVE)
				if (seats.gunner_unit != NONE)
					brain->lab_had_gunner = TRUE;
#endif
				if (need_gunner || coming)
				{
					if (!brain->crew_wait_since)
					{
						brain->crew_wait_since = now;
						bots_route.crew_waits++;
#if defined(BOTS_LAB_DRIVE)
						brain->lab_wait_lost = brain->lab_had_gunner;
						bots_drive_lab.kind_waits[brain->lab_wait_lost]++;
#endif
					}
#if !defined(BOTS_LAB_OLD_CREW_WAIT)
					if (need_gunner && !coming && now - brain->crew_wait_since > BOTS_CREW_NOTICE_TICKS)
					{
						brain->crew_alone = TRUE;
						need_gunner = FALSE;
#if defined(BOTS_LAB_DRIVE)
						bots_drive_lab.kind_gave_up[brain->lab_wait_lost]++;
						bots_drive_lab.kind_ticks[brain->lab_wait_lost] += now - brain->crew_wait_since;
#endif
						brain->crew_wait_since = 0;
					}
					else
#endif
					if (need_gunner && (now - brain->crew_wait_since > BOTS_CREW_WAIT_TICKS ||
						(!coming && now - brain->crew_wait_since > 6 * BOTS_TICKS_PER_SECOND &&
							bots_teammate_near((long)(brain - bots_brains), player, &vehicle->object.position, 25.f, NONE) == NONE)))
					{
						/* (nobody's coming: out, and the vehicle left a while) */
						bots_crewless_add(vehicle_index, now);
#if defined(BOTS_LAB_DRIVE)
						bots_drive_lab.kind_gave_up[brain->lab_wait_lost]++;
						bots_drive_lab.kind_ticks[brain->lab_wait_lost] += now - brain->crew_wait_since;
						brain->crew_wait_since = 0;
#endif
						if (!brain->exiting)
							bots_route.crew_gave_up++;
						brain->press_action = TRUE;
						break;
					}
					if (need_gunner || now - brain->crew_wait_since < BOTS_PASSENGER_WAIT_TICKS)
					{
#if defined(BOTS_LAB_DRIVE)
						bots_drive_lab_gunner = need_gunner;
#endif
						brain->drive_hold = TRUE;
						brain->arrival_time = now;
						brain->drive_progress_time = now;
						brain->drive_progress_point = vehicle->object.position;
						if (brain->hop_deadline)
							brain->hop_deadline++;
						break;
					}
				}
				else
				{
#if defined(BOTS_LAB_DRIVE)
					if (brain->crew_wait_since)
						bots_drive_lab.kind_ticks[brain->lab_wait_lost] += now - brain->crew_wait_since;
#endif
					brain->crew_wait_since = 0;
				}
				/* (v1.230) alone at its objective: out for it */
				if (seats.gunner_unit == NONE && seats.passenger_unit == NONE && bots_dismount_wanted(brain, vehicle))
				{
					bots_route.objective_dismounts++;
					brain->press_action = TRUE;
					break;
				}
			}
#if !defined(BOTS_LAB_OLD_STUCK)
			/* ((v1.332) a reverse over: a new 3 seconds from where it ended. The window had begun at the stuck check,
			so half of it went on the reverse and the rest on getting going again: back near the same spot, stuck
			again, three times, out. Most Scorpion drivers left so) */
			if (now >= brain->reverse_until && brain->drive_progress_time < brain->reverse_until)
			{
				brain->drive_progress_time = now;
				brain->drive_progress_point = vehicle->object.position;
			}
#endif
			if (now - brain->drive_progress_time >= 3 * BOTS_TICKS_PER_SECOND && now >= brain->reverse_until)
			{
				if (bots_distance3d(&vehicle->object.position, &brain->drive_progress_point) < 1.5f)
				{
#if defined(BOTS_LAB_DRIVE)
					{
						real_point3d const *to = brain->route_position < brain->route_count ?
							&bots_route.waypoints[brain->route[brain->route_position]].point : &brain->goal_point;
						real fwd[3], back = 0.f;
						short h;
						real_point3d from;
						real_vector3d ahead;
						unsigned long saved = bots_probe_flags;
						long vehicle_object = object_get(brain->unit_index)->object.parent_object_index;

						bots_probe_flags = BOTS_PROBE_FLAGS | FLAG(_collision_test_objects_bipeds_bit) |
							FLAG(_collision_test_objects_vehicles_bit);
						for (h = 0; h < 3; h++)
						{
							from = vehicle->object.position;
							from.z += 0.3f + 0.6f * h;
							ahead.i = vehicle->object.forward.i * 5.f;
							ahead.j = vehicle->object.forward.j * 5.f;
							ahead.k = 0.f;
							fwd[h] = 5.f * bots_ray(&from, &ahead, vehicle_object, NULL);
						}
						from = vehicle->object.position;
						from.z += 0.6f;
						ahead.i = -vehicle->object.forward.i * 5.f;
						ahead.j = -vehicle->object.forward.j * 5.f;
						ahead.k = 0.f;
						back = 5.f * bots_ray(&from, &ahead, vehicle_object, NULL);
						bots_probe_flags = saved;
						bots_log("bots lab: stuck %d (%s) at (%.1f %.1f %.1f) up %.2f speed %.3f heading %.2f walk_yaw %.2f to (%.1f %.1f %.1f) "
							"hop %d/%d goal %d/%d; clear ahead %.1f %.1f %.1f behind %.1f",
							brain->drive_stuck + 1, brain->vehicle_type == BOTS_VEHICLE_TYPE_TANK ? "scorpion" :
							brain->vehicle_type == BOTS_VEHICLE_TYPE_JEEP ? "warthog" :
							brain->vehicle_type == BOTS_VEHICLE_TYPE_ALIEN_SCOUT ? "ghost" : "other",
							vehicle->object.position.x, vehicle->object.position.y, vehicle->object.position.z, vehicle->object.up.k,
							magnitude3d(&vehicle->object.translational_velocity),
							(real)atan2(vehicle->object.forward.j, vehicle->object.forward.i), brain->walk_yaw, to->x, to->y, to->z,
							brain->route_position, brain->route_count, brain->goal_kind, brain->goal_reason, fwd[0], fwd[1], fwd[2], back);
					}
#endif
#if !defined(BOTS_LAB_OLD_STUCK)
					/* ((v1.332) the hop it's stuck on: its link counted against this kind of vehicle (twice: routed round
					from now on), its waypoint avoided a while, a new route after the reverse. A Scorpion at Blood
					Gulch's base got the same route through the base three times, then its driver got out) */
					if (!brain->flying && brain->route_position < brain->route_count)
					{
						short target = brain->route[brain->route_position];
						short link = brain->from_waypoint != NONE ? bots_link_index(brain->from_waypoint, target) : NONE;

						if (link != NONE)
							bots_link_vehicle_failed(brain->from_waypoint, link, brain->vehicle_type);
						bots_avoid(brain, target, now);
						brain->route_count = 0;
						brain->path_valid = FALSE;
						brain->wants_search = FALSE;
						brain->straight = brain->straight_after = brain->gap_hop = FALSE;
						bots_route.stuck_reroutes++;
					}
#endif
					if (++brain->drive_stuck > 2)
						brain->press_action = TRUE;
					else
					{
						brain->reverse_until = now + BOTS_TICKS_PER_SECOND * 3 / 2;
						bots_route.vehicle_reverses++;
					}
				}
				else
				{
					brain->drive_stuck = 0;
				}
				brain->drive_progress_time = now;
				brain->drive_progress_point = vehicle->object.position;
			}
			break;
		}
		case _bots_seat_gunner:
		{
			struct unit_definition *definition = unit_definition_get(vehicle->definition_index);
			boolean driver = FALSE;
			short seat;

			bots_route.gunning_ticks++;
			brain->arrival_time = now;
			/* ((v1.329) a turret's gun with the flag or the ball: off it; it goes nowhere) */
			if (vehicle_bot_type(vehicle_index) == BOTS_VEHICLE_TYPE_TURRET && bots_carries_objective(unit))
			{
				brain->press_action = TRUE;
				break;
			}
			for (seat = 0; seat < definition->unit.seats.count; seat++)
			{
				if (unit_seat_is_driver(vehicle_index, seat) && unit_seat_filled(vehicle_index, seat))
					driver = TRUE;
			}
			/* ((v1.230) a teammate on the way to drive: waited for) */
			if (driver || brain->target_visible || bots_seat_takers(brain, vehicle_index, _bots_seat_driver) > 0)
				brain->idle_since = now;
			if (now - since > 5 * BOTS_TICKS_PER_SECOND)
				brain->press_action = TRUE;
			/* (v1.230) at its objective: out for it */
			else if (bots_dismount_wanted(brain, vehicle))
			{
				bots_route.objective_dismounts++;
				brain->press_action = TRUE;
			}
			break;
		}
		default:
		{
			/* a passenger: in while the vehicle has a driver (3 seconds without one: out) */
			struct bots_seats seats;

			brain->arrival_time = now;
			bots_vehicle_seats(vehicle_index, &seats);
			if (seats.driver_unit != NONE)
				brain->idle_since = now;
			if (now - since > 3 * BOTS_TICKS_PER_SECOND || vehicle->object.up.k < 0.3f)
				brain->press_action = TRUE;
			/* (v1.230) at its objective: out for it */
			else if (bots_dismount_wanted(brain, vehicle))
			{
				bots_route.objective_dismounts++;
				brain->press_action = TRUE;
			}
			break;
		}
		}
		if (brain->press_action)
		{
			if (!brain->exiting)
				bots_route.vehicle_exits++;
			brain->exiting = TRUE;
			brain->vehicle_left_time = now;
		}
		return;
	}
	brain->exiting = FALSE;
	brain->drive_progress_time = 0;
	brain->reverse_until = 0;
	brain->crew_wait_since = 0;
	object_get_origin(player->unit_index, &position);
	/* going for one: still worth it? */
	if (brain->vehicle_object != NONE)
	{
		struct object_datum *target = object_try_and_get(brain->vehicle_object);

		/* ((v1.230) a vehicle chosen just after spawning may be further) */
		real range = (now - brain->spawn_time < BOTS_SPAWN_VEHICLE_TICKS + BOTS_VEHICLE_TRY_TICKS ?
			BOTS_SPAWN_VEHICLE_RANGE : BOTS_SEAT_RANGE) + 5.f;

		if (!target || !TEST_FLAG(_object_mask_vehicle, target->object.type) || now > brain->vehicle_until ||
			(target->object.up.k < 0.6f && brain->vehicle_seat != _bots_seat_driver) ||
#if !defined(BOTS_LAB_OLD_TURRET)
			/* ((v1.329) a turret it was going for, and the flag or the ball picked up on the way) */
			(vehicle_bot_type(brain->vehicle_object) == BOTS_VEHICLE_TYPE_TURRET && bots_carries_objective(unit)) ||
#endif
			bots_distance2d(&position, &target->object.position) > range)
		{
			if (now > brain->vehicle_until)
			{
				brain->vehicle_time = now + BOTS_VEHICLE_REST_TICKS;
				bots_route.seat_misses++;
			}
			brain->vehicle_object = NONE;
		}
		else if (player->action_result == _player_action_result_enter_vehicle &&
			player->action_object_index == brain->vehicle_object &&
			(bots_seat_kind(brain->vehicle_object, player->action_seat_index) == brain->vehicle_seat ||
				(brain->vehicle_seat == _bots_seat_other &&
					bots_seat_kind(brain->vehicle_object, player->action_seat_index) == _bots_seat_gunner)))
		{
			/* (the game offers the seat: in) */
			brain->press_action = TRUE;
		}
		else if (player->action_result == _player_action_result_flip_vehicle &&
			player->action_object_index == brain->vehicle_object)
		{
			/* (flipped, and the game offers to flip it back: the action button, as a player does; its seat next) */
			brain->press_action = TRUE;
		}
	}
	/* ((v1.230) the enemy flag in hand: a vehicle home, as players take one (the flag doesn't stop driving or riding);
	at once, though it just got out (for the flag)) */
	if (brain->vehicle_object == NONE && now >= brain->vehicle_time && !bots_zombie(brain->unit_index) &&
		((bots_carries_objective(unit) && game_engine_get_variant() &&
			game_engine_get_variant()->game_engine_index == game_engine_ctf) ||
		(now - brain->vehicle_left_time > 10 * BOTS_TICKS_PER_SECOND && !bots_carries_objective(unit) &&
		brain->goal_reason != _bots_reason_hill && brain->goal_reason != _bots_reason_defend &&
		brain->goal_reason != _bots_reason_carry)))
	{
		/* a look for one: a long trip (its goal, or its route's destination, far) */
		real trip = 0.f;

		brain->vehicle_time = now + BOTS_VEHICLE_LOOK_TICKS;
		if (brain->goal_kind)
			trip = bots_distance3d(&position, &brain->goal_point);
		else if (brain->route_position < brain->route_count)
			trip = bots_distance3d(&position, &bots_route.waypoints[brain->route[brain->route_count - 1]].point);
		brain->vehicle_object = bots_find_vehicle(brain, player, &position, trip > BOTS_VEHICLE_TRIP, now,
			&brain->vehicle_seat);
		brain->vehicle_side = 0.f;
		brain->vehicle_over_failed = FALSE;
		brain->vehicle_until = now + BOTS_VEHICLE_TRY_TICKS + (brain->vehicle_seat == _bots_seat_gunner ?
			5 * BOTS_TICKS_PER_SECOND : 0);
		if (brain->vehicle_object != NONE)
		{
			/* ((v1.230) one further off: the walk's time too, two thirds of a second a unit past 10) */
			real far = bots_distance2d(&position, &object_get(brain->vehicle_object)->object.position) - 10.f;

			if (far > 0.f)
				brain->vehicle_until += (long)(far * 0.67f * BOTS_TICKS_PER_SECOND);
#if defined(OXBOX_BOT_MOVE_COUNT)
			if (now - brain->spawn_time < BOTS_SPAWN_VEHICLE_TICKS)
				bots_move_counts.spawn_choices++;
#endif
		}
	}
	if (brain->vehicle_object != NONE)
	{
		/* (walk to the seat's side: the driver's on the left, the gunner at the back) */
		struct object_datum *target = object_get(brain->vehicle_object);
		real_point3d side = target->object.position;
		real left_i = -target->object.forward.j, left_j = target->object.forward.i;
		boolean flipped = target->object.up.k < 0.6f;

		if (flipped)
		{
			/* (flipped: up to its side nearest the bot, where the game offers to flip it) */
			real radius = object_definition_get(target->definition_index)->object.bounding_radius;
			real di = position.x - side.x, dj = position.y - side.y;
			real length = (real)sqrt(di * di + dj * dj);
			real reach = radius * 0.6f + 0.4f;

			if (length > 0.01f)
			{
				side.x += di / length * reach;
				side.y += dj / length * reach;
			}
		}
		else if (brain->vehicle_seat == _bots_seat_gunner)
		{
			side.x -= target->object.forward.i * 1.2f;
			side.y -= target->object.forward.j * 1.2f;
		}
		else if (brain->vehicle_seat == _bots_seat_other)
		{
			/* (a passenger's seat: the vehicle's side nearer the bot, where its seat is offered; not its middle, which
			walked bots into the bonnet) */
			real lateral = (position.x - side.x) * left_i + (position.y - side.y) * left_j;

			side.x += left_i * (lateral >= 0.f ? 1.0f : -1.0f);
			side.y += left_j * (lateral >= 0.f ? 1.0f : -1.0f);
		}
		else if (vehicle_bot_type(brain->vehicle_object) != BOTS_VEHICLE_TYPE_TURRET)
		{
			side.x += left_i * 1.0f;
			side.y += left_j * 1.0f;
		}
		/* (v1.229) the seat's own entrance, where the game offers it (the offsets above were guesses that put some
		vehicles' (a Scorpion's, a Ghost's) inside their bodies: bots pushed at them, never offered the seat) */
		brain->vehicle_at_entrance = FALSE;
		if (!flipped)
		{
			real_point3d entrance;

			if (bots_seat_entrance(brain, brain->vehicle_object, &position, &entrance) != NONE)
			{
				side = entrance;
				brain->vehicle_at_entrance = TRUE;
			}
		}
		/* round the vehicle, not through it: when the line to the seat's side passes over the vehicle, a point on the
		way round first. (v1.229) The seat on the bot's side: beside the vehicle, level with the seat. On the far side:
		past the end nearer the bot (chosen once: re-chosen as the bot moved, it turned back and forth), then along the
		far side. (Before, a point beside it on the bot's side, from which the line still crossed a big vehicle: a bot
		stood there, or stepped about it, until it gave up.) Not a parked Warthog or Ghost: over it, the look-ahead
		jumping onto it, as a player does, unless that failed */
		if (!flipped && vehicle_bot_type(brain->vehicle_object) != BOTS_VEHICLE_TYPE_TURRET &&
			(brain->vehicle_over_failed || !bots_vehicle_jumpable(brain->vehicle_object)))
		{
			real_point3d const *center = &target->object.position;
			real radius = object_definition_get(target->definition_index)->object.bounding_radius;
			real clear = radius * 0.6f > 0.8f ? radius * 0.6f : 0.8f;
			real di = side.x - position.x, dj = side.y - position.y;
			real length_squared = di * di + dj * dj;
			real t = length_squared > 0.01f ?
				((center->x - position.x) * di + (center->y - position.y) * dj) / length_squared : 0.f;

			if (t > 0.f && t < 1.f && length_squared > 0.8f * 0.8f)
			{
				real ci = position.x + di * t - center->x, cj = position.y + dj * t - center->y;

				if (ci * ci + cj * cj < clear * clear)
				{
					real forward_i = target->object.forward.i, forward_j = target->object.forward.j;
					real bot_lateral = (position.x - center->x) * left_i + (position.y - center->y) * left_j;
					real seat_lateral = (side.x - center->x) * left_i + (side.y - center->y) * left_j;
					real seat_along = (side.x - center->x) * forward_i + (side.y - center->y) * forward_j;
					real seat_sign = seat_lateral >= 0.f ? 1.f : -1.f;

					brain->vehicle_at_entrance = FALSE;
					if (bot_lateral * seat_sign > clear * 0.5f)
					{
						/* (on the seat's side: alongside, level with the seat) */
						side.x = center->x + left_i * seat_sign * (clear + 0.6f) + forward_i * seat_along;
						side.y = center->y + left_j * seat_sign * (clear + 0.6f) + forward_j * seat_along;
					}
					else
					{
						/* (the far side, or in front or behind: round the nearer end first) */
						real bot_along = (position.x - center->x) * forward_i + (position.y - center->y) * forward_j;
						real end = radius * 0.9f + 0.6f;

						if (brain->vehicle_side == 0.f)
							brain->vehicle_side = bot_along >= 0.f ? 1.f : -1.f;
						if (bot_along * brain->vehicle_side > end - 1.f)
						{
							/* (past the end: to its corner on the seat's side) */
							side.x = center->x + forward_i * brain->vehicle_side * end + left_i * seat_sign * (clear + 0.6f);
							side.y = center->y + forward_j * brain->vehicle_side * end + left_j * seat_sign * (clear + 0.6f);
						}
						else
						{
							/* (to the end, on the bot's own side of the middle) */
							real bot_sign = bot_lateral >= 0.f ? 1.f : -1.f;

							side.x = center->x + forward_i * brain->vehicle_side * end + left_i * bot_sign * (clear + 0.6f) * 0.5f;
							side.y = center->y + forward_j * brain->vehicle_side * end + left_j * bot_sign * (clear + 0.6f) * 0.5f;
						}
					}
				}
			}
		}
		bots_set_goal(brain, _bots_goal_touch, _bots_reason_vehicle, &side, 0.f, NONE);
	}
}

/* the bot's goal for the game type (every BOTS_GOAL_TICKS; a goal that follows an object follows it every tick) */
/* a Warthog's driver in capture the flag (a vehicle with a gun of its own for someone else): with a crew, the enemy
flag (or home, when the crew carries it); without one, with the crew who just got out (40 seconds, while within 40
and on foot: a gunner who hopped out for the flag isn't left behind); else home, to pick up a crew there
(bots_vehicle_update waits for one at home) */
static void bots_goal_driver(
	struct bots_brain *brain,
	struct player_datum const *player,
	struct unit_datum const *unit,
	real_point3d const *position,
	long now)
{
	struct bots_seats seats;
	real_point3d spots[2], flag_point;
	long flags[2];
	boolean at_home[2], valid[2];
	short team = (short)player->team_index;
	long crew;

	if (!brain->driving || brain->driver_aims || team < 0 || team > 1 || unit->object.parent_object_index == NONE ||
		!object_try_and_get(unit->object.parent_object_index))
	{
		return;
	}
	valid[0] = game_engine_ctf_bot_flag(0, &spots[0], &flags[0], &at_home[0]);
	valid[1] = game_engine_ctf_bot_flag(1, &spots[1], &flags[1], &at_home[1]);
	if (!valid[team])
		return;
	bots_vehicle_seats(unit->object.parent_object_index, &seats);
	crew = seats.gunner_unit != NONE ? seats.gunner_unit : seats.passenger_unit;
	if (crew != NONE)
	{
		struct unit_datum *crew_unit = (struct unit_datum *)object_try_and_get(crew);

		/* (the crew has the flag: home with it; else the enemy flag) */
		if (crew_unit && bots_carries_objective(crew_unit))
		{
			bots_set_goal(brain, _bots_goal_touch, _bots_reason_carry, &spots[team], 0.f, NONE);
			brain->goal_urgent = TRUE;
		}
		else if (flags[1 - team] != NONE)
		{
			item_get_position_even_if_in_inventory(flags[1 - team], &flag_point);
			bots_set_goal(brain, _bots_goal_touch, _bots_reason_take, &flag_point, 0.f, flags[1 - team]);
		}
		else if (valid[1 - team])
		{
			bots_set_goal(brain, _bots_goal_touch, _bots_reason_take, &spots[1 - team], 0.f, NONE);
		}
		return;
	}
	if (bots_crew_left_near(brain, position, now))
	{
		/* (the crew who got out: alongside them, flag or not; (v1.230) parked by them (bots_goal_walk), not round and
		round them as a spot to hold, a new place in it every 2 seconds) */
		object_get_origin(brain->crew_left_unit, &flag_point);
		bots_set_goal(brain, _bots_goal_touch, _bots_reason_escort, &flag_point, 0.f, brain->crew_left_unit);
		return;
	}
	/* (v1.230) a teammate on foot with the enemy flag: picked up (the flag doesn't stop riding), parked by them till
	they're in (bots_vehicle_update: a carrier looks for a seat at once) */
	if (flags[1 - team] != NONE)
	{
		long carrier = bots_carrier(flags[1 - team]);
		struct player_datum *mate = carrier != NONE ? bots_player_at(carrier) : NULL;
		struct unit_datum *mate_unit = mate && mate->team_index == team && mate->unit_index != NONE ?
			(struct unit_datum *)object_try_and_get(mate->unit_index) : NULL;

		if (mate_unit && mate_unit->object.parent_object_index == NONE)
		{
			object_get_origin(mate->unit_index, &flag_point);
			if (bots_distance3d(position, &flag_point) < BOTS_FETCH_RANGE)
			{
				bots_set_goal(brain, _bots_goal_touch, _bots_reason_escort, &flag_point, 0.f, mate->unit_index);
				return;
			}
		}
	}
	/* (v1.230) no crew: a teammate on foot to pick up, parked by them till they're in (their look for a seat finds a
	teammate's free gun); else home, parked there, where it waits for one (bots_vehicle_update). It held a spot about
	home before, round and round it */
	if (brain->goal_reason == _bots_reason_escort && brain->goal_object != NONE &&
		brain->drive_parked_ticks > BOTS_FETCH_WAIT_TICKS)
	{
		/* (parked by them a while, and they didn't get in (a person, perhaps): someone else) */
		brain->fetch_skip_unit = brain->goal_object;
		brain->fetch_skip_until = now + BOTS_FETCH_SKIP_TICKS;
	}
	crew = bots_teammate_near((long)(brain - bots_brains), player, position, BOTS_FETCH_RANGE,
		now < brain->fetch_skip_until ? brain->fetch_skip_unit : NONE);
	if (crew != NONE)
	{
		object_get_origin(crew, &flag_point);
		bots_set_goal(brain, _bots_goal_touch, _bots_reason_escort, &flag_point, 0.f, crew);
		return;
	}
	bots_set_goal(brain, _bots_goal_touch, _bots_reason_defend, &spots[team], 0.f, NONE);
}

/* (v1.331) Infection (Slayer's engine, two teams by role). A zombie hunts the nearest living human, wherever it is
(Halo's Infection shows the last humans to the zombies; the bots had roamed Slayer's hot spots and lost humans behind
a corner). A human holds with the other humans, at the one nearest their middle, so they cover each other; the last
human has no one to hold with and plays Slayer's walk. FALSE: nothing for Infection to say */
static boolean bots_goal_infection(
	struct bots_brain *brain,
	real_point3d const *position)
{
	boolean zombie = bots_zombie(brain->unit_index);
	long nearest = NONE, index;
	real nearest_distance = REAL_MAX;
	real_point3d nearest_point, middle = *position;
	long humans = 1;
	struct player_datum *player;

	if (!player_data || !player_data->valid)
		return FALSE;
	for (index = 0; index < player_data->maximum_count; index++)
	{
		struct object_datum *object;
		real_point3d point;

		if ((player = bots_player_at(index)) == NULL || player->unit_index == NONE ||
			player->unit_index == brain->unit_index || (object = object_try_and_get(player->unit_index)) == NULL ||
			TEST_FLAG(object->object.damage_flags, _object_dead_bit) || bots_zombie(player->unit_index))
		{
			continue;
		}
		object_get_origin(player->unit_index, &point);
		if (zombie)
		{
			real distance = bots_distance3d(position, &point);

			if (distance < nearest_distance)
			{
				nearest = player->unit_index;
				nearest_distance = distance;
				nearest_point = point;
			}
		}
		else
		{
			middle.x += point.x;
			middle.y += point.y;
			middle.z += point.z;
			humans++;
		}
	}
	if (zombie)
	{
		if (nearest == NONE)
			return FALSE;
		bots_set_goal(brain, _bots_goal_touch, _bots_reason_hunt, &nearest_point, 0.f, nearest);
		brain->goal_hunt_unit = nearest;
		return TRUE;
	}
	if (humans < 2)
		return FALSE;
	middle.x /= humans;
	middle.y /= humans;
	middle.z /= humans;
	/* (at the human nearest the middle, a place someone stands on: the middle itself can be in a rock or over a gap) */
	nearest_point = *position;
	nearest_distance = bots_distance3d(position, &middle);
	for (index = 0; index < player_data->maximum_count; index++)
	{
		struct object_datum *object;
		real_point3d point;
		real distance;

		if ((player = bots_player_at(index)) == NULL || player->unit_index == NONE ||
			player->unit_index == brain->unit_index || (object = object_try_and_get(player->unit_index)) == NULL ||
			TEST_FLAG(object->object.damage_flags, _object_dead_bit) || bots_zombie(player->unit_index) ||
			object->object.parent_object_index != NONE)
		{
			continue;
		}
		object_get_origin(player->unit_index, &point);
		distance = bots_distance3d(&point, &middle);
		if (distance < nearest_distance)
		{
			nearest_distance = distance;
			nearest_point = point;
		}
	}
	bots_set_goal(brain, _bots_goal_hold, _bots_reason_escort, &nearest_point, BOTS_INFECTION_HOLD_RADIUS, NONE);
	return TRUE;
}

static void bots_objective(
	struct bots_brain *brain,
	long absolute_player_index,
	struct player_datum const *player,
	struct unit_datum const *unit,
	long now)
{
	real_point3d position;
	short engine = game_engine_get_variant() ? game_engine_get_variant()->game_engine_index : 0;

#if defined(OXBOX_BOT_TUNING)
	/* (OXBOX_BOT_TUNING) carrying a flag or a ball: home with it and nothing else. A weapon it was walking to before
	it picked the flag up, an item, a vehicle: forgotten (the pickup's switch to its worse weapon would even have
	dropped the flag). ((v1.230) Not a vehicle with the flag: the flag doesn't stop a player driving or riding, and a
	vehicle's the quick way home) */
	if (bots_carries_objective(unit))
	{
		brain->pickup_object = NONE;
		brain->item_object = NONE;
		if (engine != game_engine_ctf)
			brain->vehicle_object = NONE;
	}
#endif
	if (now < brain->goal_update_time)
	{
		if (brain->goal_kind && brain->goal_object != NONE)
		{
			if (!object_try_and_get(brain->goal_object))
				brain->goal_update_time = 0;
			else if (TEST_FLAG(_object_mask_weapon, object_get(brain->goal_object)->object.type))
				item_get_position_even_if_in_inventory(brain->goal_object, &brain->goal_point);
			else
				object_get_origin(brain->goal_object, &brain->goal_point);
		}
		if (now < brain->goal_update_time)
			return;
	}
	brain->goal_update_time = now + BOTS_GOAL_TICKS;
	object_get_origin(player->unit_index, &position);
	brain->goal_kind = _bots_goal_none;
	brain->goal_reason = _bots_reason_none;
	brain->goal_urgent = FALSE;
	brain->goal_object = NONE;
	brain->goal_hunt_unit = NONE;
	if (!game_engine_running())
		return;
	/* ((v1.331) Infection's goal, else Slayer's walk) */
	if (infection_enabled() && bots_goal_infection(brain, &position))
		engine = NONE;
	switch (engine)
	{
	case game_engine_ctf:
		bots_goal_ctf(brain, absolute_player_index, player, unit, &position);
		break;
	case game_engine_oddball:
		bots_goal_oddball(brain, absolute_player_index, player, unit, &position);
		break;
	case game_engine_king:
	{
		real_point3d center;
		real radius;

		if (game_engine_king_bot_hill(&center, &radius))
		{
			radius = radius > 1.f ? radius * 0.7f : 0.7f;
			bots_set_goal(brain, _bots_goal_hold, _bots_reason_hill, &center, radius > 4.f ? 4.f : radius, NONE);
		}
		break;
	}
	case game_engine_race:
		bots_goal_race(brain, absolute_player_index, player, &position);
		break;
	case game_engine_slayer:
		/* ((v1.278) a hot spot held a while: the map's middle, the enemy's base, a fight. Its bots roamed waypoints
		nobody had visited for a while, or followed a teammate (early on at its base): Blood Gulch's middle stayed
		empty. Not a driver: drivers head for the nearest enemy (bots_pick_destination). Lab: BOTS_LAB_NO_HOT_SPOTS =
		as before) */
#if !defined(BOTS_LAB_NO_HOT_SPOTS)
		if (!brain->driving)
		{
			long team = bots_unit_team(brain->unit_index);
			boolean teams = game_engine_get_variant()->universal_variant.teams;
			short area = NONE;

#if !defined(BOTS_LAB_OLD_HOT_SPOTS)
			/* ((v1.325) two in three of a team's bots hold its area, round its posts; the rest, and everyone in free
			for all, hunt from place to place) */
			if (bots_route.place_count)
			{
				if (teams && bots_team_rank(absolute_player_index, player) % 3 != 2)
					area = bots_team_area(team, now);
				if (area != NONE)
				{
					brain->hot_waypoint = area;
					brain->hunt_place = NONE;
					bots_set_goal(brain, _bots_goal_hold, _bots_reason_roam, &bots_route.waypoints[area].point, BOTS_HOT_RADIUS + 2.f, NONE);
				}
				else
				{
					if (brain->hunt_place == NONE || now >= brain->hot_until ||
						(bots_distance2d(&position, &bots_route.waypoints[brain->hunt_place].point) < 3.f &&
							(real)fabs(position.z - bots_route.waypoints[brain->hunt_place].point.z) < 1.5f))
					{
						short next;

						if (brain->hunt_place != NONE)
							brain->hot_point = bots_route.waypoints[brain->hunt_place].point;
						next = bots_hunt_next(brain, &position, now);
						brain->hunt_place = next;
						brain->hot_until = now + 3 * BOTS_HOT_TICKS;
					}
					brain->hot_waypoint = NONE;
					if (brain->hunt_place != NONE)
						bots_set_goal(brain, _bots_goal_touch, _bots_reason_roam, &bots_route.waypoints[brain->hunt_place].point, 0.f, NONE);
				}
				break;
			}
#endif
			/* (a minute to get there; held 20 to 40 seconds from its arrival) */
			if ((now >= brain->hot_until || now + 4 * BOTS_HOT_TICKS < brain->hot_until) &&
				bots_hot_point(brain, &position, now, &brain->hot_point))
			{
				brain->hot_until = now + 3 * BOTS_HOT_TICKS;
				brain->hot_arrived = FALSE;
			}
			if (!brain->hot_arrived && now < brain->hot_until &&
				bots_distance2d(&position, &brain->hot_point) < BOTS_HOT_RADIUS)
			{
				brain->hot_arrived = TRUE;
				brain->hot_until = now + BOTS_HOT_TICKS + (long)(bots_random() % BOTS_HOT_TICKS);
			}
			if (now < brain->hot_until)
				bots_set_goal(brain, _bots_goal_hold, _bots_reason_roam, &brain->hot_point, BOTS_HOT_RADIUS, NONE);
		}
#endif
		break;
	}
	/* ((v1.331) never for a zombie: it can't pick anything up) */
	if (engine != NONE && !bots_zombie(brain->unit_index) &&
		((brain->goal_kind == _bots_goal_none && brain->goal_reason == _bots_reason_none) ||
		brain->goal_reason == _bots_reason_defend || brain->goal_reason == _bots_reason_roam))
	{
		bots_goal_item(brain, unit, &position, now);
	}
	/* (a Warthog's driver: where its crew, or the lack of one, says) */
	if (engine == game_engine_ctf)
		bots_goal_driver(brain, player, unit, &position, now);
	if (brain->vehicle_object != NONE)
		brain->goal_reason = _bots_reason_vehicle;
	if (brain->goal_kind == _bots_goal_none)
		brain->goal_waypoint = NONE;
	if (brain->goal_reason >= 0 && brain->goal_reason < NUMBEROF(bots_route.goal_counts))
		bots_route.goal_counts[brain->goal_reason]++;
}

/* the route to a waypoint (FALSE: not reachable, or the bot is on it) */
static boolean bots_route_to(
	struct bots_brain *brain,
	real_point3d const *position,
	short waypoint,
	long now)
{
	real *cost = bots_scratch.cost;
	short *previous = bots_scratch.previous;
	short *route = bots_scratch.route;
	short length = 0;
	short index;
	short node;
	short at;
	short hop;

	if (waypoint == NONE)
		return FALSE;
	hop = brain->route_position < brain->route_count && !bots_teleport_hop(brain) && !brain->ladder_plus_one ?
		brain->route[brain->route_position] : NONE;
	at = bots_explore(brain, position, now, cost, previous);
	if (cost[waypoint] == REAL_MAX || waypoint == at)
		return FALSE;
	for (node = waypoint; node != NONE && length < bots_route.waypoint_count; node = previous[node])
		route[length++] = node;
	brain->route_count = 0;
	for (index = length - 1; index >= 0 && brain->route_count < BOTS_ROUTE_MAXIMUM; index--)
		brain->route[brain->route_count++] = route[index];
	brain->route_position = 0;
	brain->destination = waypoint;
#if !defined(BOTS_LAB_NO_KEEP_HOP)
	/* ((v1.325) the new route on through the waypoint it's walking to: on there, its corners kept. A goal's route made
	again every second or so began with whichever waypoints were nearest, behind as often as not: a step back, then on
	again) */
	if (hop != NONE)
	{
		for (index = 0; index < brain->route_count && index < 4; index++)
		{
			if (brain->route[index] == hop)
			{
				brain->route_position = index;
				bots_route.hops_kept++;
#if defined(BOTS_LAB_DITHER)
				brain->lab_cause = 4;
#endif
				return TRUE;
			}
		}
	}
#endif
	brain->from_waypoint = at;
#if defined(BOTS_LAB_DITHER)
	brain->lab_cause = 3;
#endif
	brain->path_valid = FALSE;
	brain->wants_search = FALSE;
	brain->straight = brain->straight_after = brain->gap_hop = FALSE;
	brain->hop_closest = REAL_MAX;
	brain->hop_stalls = 0;
	brain->hop_deadline = 0;
	return TRUE;
}

/* (v1.230) how near a driver's goal it parks: a spot to hold, within it; with a teammate or home, 8; at an objective
for its crew to get out for (the flag, the ball, home with the flag), 12: a base's flag is inside it, and a driver
heading straight for one (in sight, near) drove into the base's walls. 0: driven through (a carrier it's after:
run down; a race's flag) */
static real bots_drive_park_distance(
	struct bots_brain const *brain)
{
	if (brain->goal_kind == _bots_goal_hold)
		return brain->goal_radius > 3.f ? brain->goal_radius : 3.f;
	if (brain->goal_kind != _bots_goal_touch)
		return 0.f;
	switch (brain->goal_reason)
	{
	case _bots_reason_escort:
	case _bots_reason_defend:
		return 8.f;
	case _bots_reason_take:
	case _bots_reason_return:
	case _bots_reason_carry:
		return 12.f;
	default:
		return 0.f;
	}
}

/* walking for the goal: straight for it when it's near (or holding a spot), TRUE; else the route's for it, FALSE */
static boolean bots_goal_walk(
	struct bots_brain *brain,
	real_point3d const *position,
	long now)
{
	real_point3d const *toward;
	real distance, rise, di, dj, length, park;
	boolean at_waypoint;

	brain->holding_here = FALSE;
	if (!brain->goal_kind || !bots_route.waypoint_count)
		return FALSE;
	distance = bots_distance2d(position, &brain->goal_point);
	rise = (real)fabs(brain->goal_point.z - position->z);
	park = bots_drive_park_distance(brain);
	if (brain->driving && !brain->flying && rise < 4.f &&
		(distance < park || (park > 0.f && brain->goal_no_route && distance < BOTS_DRIVE_PARK_FAR)))
	{
		/* (v1.230) driving, and as near its goal as a vehicle gets (near it, or where its vehicle's route ends, within
		BOTS_DRIVE_PARK_FAR): parked, facing it (bots_act brakes). It went round and round a spot to hold, a new place in
		it every 2 seconds, and round a flag it couldn't pick up. Not stuck while parked (bots_vehicle_update's check) */
		struct object_datum *vehicle = bots_vehicle_of(brain->unit_index);

		brain->drive_park = TRUE;
		brain->walk_has_yaw = distance > 0.5f;
		if (brain->walk_has_yaw)
			brain->walk_yaw = (real)atan2(brain->goal_point.y - position->y, brain->goal_point.x - position->x);
		brain->walk_distance = distance;
		brain->goal_direct_since = 0;
		brain->arrival_time = now;
		brain->progress_point = *position;
		brain->progress_time = now;
		brain->route_count = 0;
		brain->path_valid = FALSE;
		brain->wants_search = FALSE;
		if (vehicle)
		{
			brain->drive_progress_time = now;
			brain->drive_progress_point = vehicle->object.position;
		}
		return TRUE;
	}
	if (brain->goal_kind == _bots_goal_hold && brain->goal_reason == _bots_reason_roam && brain->hot_waypoint != NONE)
	{
		short patrol = bots_patrol(brain, position, distance, rise, now);

		if (patrol >= 0)
			return (boolean)patrol;
	}
	if (brain->goal_kind == _bots_goal_hold && distance < brain->goal_radius && rise < 1.5f)
	{
		/* holding: about the spot, a new place in it every 2 or 3 seconds, waiting there till then (a new place the
		moment it got there had it darting about). Guarding its own flag: a place 3 to 5.4 units from the flag, not
		on it, kept 5 to 9 seconds (darting onto the flag looked like trying to pick it up; touching its own flag
		at home does nothing) */
		if (now >= brain->hold_until)
		{
			boolean guard = brain->goal_reason == _bots_reason_defend;
			real angle = (real)(bots_random() % 628) / 100.f;
			real reach = brain->goal_radius * (guard ? 0.5f + 0.4f * (real)(bots_random() % 100) / 100.f :
				0.6f * (real)(bots_random() % 100) / 100.f);

			brain->hold_point = brain->goal_point;
			brain->hold_point.x += reach * (real)cos(angle);
			brain->hold_point.y += reach * (real)sin(angle);
			brain->hold_until = now + (guard ? 8 * BOTS_TICKS_PER_SECOND + (long)(bots_random() % (7 * BOTS_TICKS_PER_SECOND)) :
				2 * BOTS_TICKS_PER_SECOND + (long)(bots_random() % BOTS_TICKS_PER_SECOND));
		}
		toward = &brain->hold_point;
		brain->holding_here = TRUE;
#if defined(BOTS_LAB_DITHER)
		brain->lab_mode = 1;
#endif
		brain->goal_direct_since = 0;
	}
	else
	{
		if (now >= brain->goal_look_time)
		{
			real_point3d from = *position, to = brain->goal_point;

			brain->goal_look_time = now + BOTS_GOAL_TICKS;
			from.z += 0.4f;
			to.z += 0.3f;
			/* (a clear way for a biped: the level, scenery and machines; not the objective itself, or a player. Very
			close on the same floor, straight anyway) */
			brain->goal_visible = distance < BOTS_GOAL_NEAR && rise < 1.5f;
			if (brain->goal_visible)
			{
				/* (room for the whole biped: at the knees and at the head; under a ramp, or past a low overhang, no) */
				real_vector3d way;

				way.i = to.x - from.x;
				way.j = to.y - from.y;
				way.k = to.z - from.z;
				from.z = position->z + 0.25f;
				to.z = brain->goal_point.z + 0.25f;
				{
					/* (at the knees, something just in front of the goal counts as clear: what it stands on, a
					flag's stand; the look-ahead jumps onto it) */
					real t = bots_ray(&from, &way, brain->unit_index, NULL);
					real length = (real)sqrt(way.i * way.i + way.j * way.j + way.k * way.k);

					brain->goal_visible = t >= 1.f || (1.f - t) * length < 1.5f;
				}
				from.z = position->z + 0.65f;
				to.z = brain->goal_point.z + 0.65f;
				brain->goal_visible = brain->goal_visible && bots_ray(&from, &way, brain->unit_index, NULL) >= 1.f;
			}
		}
		at_waypoint = brain->goal_waypoint != NONE &&
			bots_distance2d(position, &bots_route.waypoints[brain->goal_waypoint].point) < 2.f &&
			(real)fabs(position->z - bots_route.waypoints[brain->goal_waypoint].point.z) < 1.5f;
		if (now < brain->goal_blocked_until ||
			!(brain->goal_visible || (at_waypoint && distance < BOTS_GOAL_NEAR) ||
				(brain->goal_no_route && distance < BOTS_GOAL_NEAR && rise < 1.5f)) ||
			(brain->goal_kind == _bots_goal_touch && distance < 0.2f && rise < 1.f))
		{
			/* far, or out of sight: the route to the waypoint nearest the goal */
			brain->goal_direct_since = 0;
			if (now >= brain->goal_plan_time)
			{
				/* (the waypoint nearest the goal of those the bot can reach; a little for the way there too) */
				real *cost = bots_scratch.cost;
				short *previous = bots_scratch.previous;
				short best = NONE;
				real best_distance = REAL_MAX;
				short index;
				short at;

				brain->goal_plan_time = now + BOTS_TICKS_PER_SECOND;
				at = bots_explore(brain, position, now, cost, previous);
				for (index = 0; index < bots_route.waypoint_count; index++)
				{
					real weighted;

					if (bots_route.waypoints[index].teleport_source || (cost[index] == REAL_MAX && index != at))
						continue;
					weighted = bots_weighted_distance(&brain->goal_point, &bots_route.waypoints[index].point) +
						(index == at ? 0.f : 0.05f * cost[index]);
					if (weighted < best_distance)
					{
						best = index;
						best_distance = weighted;
					}
				}
				{
					/* (the links don't reach near it, yet: straight for the waypoint nearest it, by Halo's search alone,
					as for a waypoint the links don't reach) */
					short nearest = NONE;
					real nearest_distance = REAL_MAX;

					for (index = 0; index < bots_route.waypoint_count; index++)
					{
						real weighted;

						if (bots_route.waypoints[index].teleport_source || bots_avoided(brain, index, now))
							continue;
						weighted = bots_weighted_distance(&brain->goal_point, &bots_route.waypoints[index].point);
						if (weighted < nearest_distance)
						{
							nearest = index;
							nearest_distance = weighted;
						}
					}
					/* (a driver too: across open ground it gets there, where a vehicle's own route kept it about its base
					(v1.230, tried and dropped); it parks within 12 of an objective, short of the base's walls, and its
					crew walk on: bots_goal_walk) */
					if (nearest != NONE && nearest != at && nearest != best &&
						(best == NONE || best == at || best_distance > nearest_distance + 10.f))
					{
						brain->goal_waypoint = nearest;
						if (brain->destination != nearest || brain->route_position >= brain->route_count)
						{
#if defined(BOTS_LAB_DITHER)
							brain->lab_cause = 8;
#endif
							brain->route[0] = nearest;
							brain->route_count = 1;
							brain->route_position = 0;
							brain->destination = nearest;
							brain->from_waypoint = at;
							brain->path_valid = FALSE;
							brain->wants_search = FALSE;
							brain->straight = brain->straight_after = brain->gap_hop = FALSE;
							brain->hop_closest = REAL_MAX;
							brain->hop_stalls = 0;
							brain->hop_deadline = 0;
						}
						return FALSE;
					}
				}
#if !defined(BOTS_LAB_NO_KEEP_HOP)
				/* ((v1.325) the waypoint its route already goes to, still reachable and nearly as near the goal (a goal
				that moves, or a bot that walks: the nearest changes): kept. A new one each time had it turning back) */
				if (best != NONE && brain->destination != NONE && brain->destination != best &&
					brain->route_position < brain->route_count && brain->destination < bots_route.waypoint_count &&
					cost[brain->destination] != REAL_MAX && !bots_route.waypoints[brain->destination].teleport_source &&
					bots_weighted_distance(&brain->goal_point, &bots_route.waypoints[brain->destination].point) <
						bots_weighted_distance(&brain->goal_point, &bots_route.waypoints[best].point) + 3.f)
				{
					best = brain->destination;
				}
#endif
				brain->goal_waypoint = best;
				/* (v1.229) no waypoint nearer the goal than the bot's own: no route there, so straight for it next time
				(it stood still, a Ghost's seat 3 units off, until its try ran out) */
				brain->goal_no_route = best == NONE || best == at ||
					(brain->driving && bots_distance2d(position, &bots_route.waypoints[best].point) < 6.f);
				if (best != NONE && best != at && (brain->destination != best || brain->route_position >= brain->route_count))
					bots_route_to(brain, position, best, now);
			}
			return FALSE;
		}
		/* near and in sight: straight for it (not for ever: a wall in the way, or a second pushing at something
		without getting anywhere, gives up for a while) */
		if (!brain->goal_direct_since)
			brain->goal_direct_since = now;
		else if (brain->goal_reason == _bots_reason_vehicle && distance < 6.f && !brain->vehicle_over_failed &&
			brain->push_ticks > BOTS_TICKS_PER_SECOND)
		{
			/* (v1.229) pushing at its vehicle (going over it didn't work: too high, or no room on it): round it now, on
			its side, rather than off to a waypoint and back (bots_vehicle_update) */
			brain->vehicle_over_failed = TRUE;
			brain->push_ticks = 0;
			brain->goal_direct_since = now;
		}
		else if (now - brain->goal_direct_since > BOTS_GOAL_DIRECT_TICKS || brain->push_ticks > BOTS_TICKS_PER_SECOND)
		{
			brain->goal_blocked_until = now + BOTS_GOAL_BLOCKED_TICKS;
#if defined(OXBOX_BOT_MOVE_COUNT)
			if (brain->goal_reason == _bots_reason_vehicle)
				bots_move_counts.vehicle_blocked++;
#endif
			brain->goal_direct_since = 0;
			return FALSE;
		}
		toward = &brain->goal_point;
#if defined(BOTS_LAB_DITHER)
		brain->lab_mode = 2;
#endif
	}
#if defined(OXBOX_BOT_TUNING)
	/* (standing on a ball that isn't picked up on its own: the action button, after a third of a second. And
	(OXBOX_BOT_TUNING) on the power weapon it walked to: with two weapons already, walking over one doesn't take it,
	the button held does, in place of the weapon in hand; the item's worth is twice what it carries or more, so
	either may go) */
	if (brain->goal_kind == _bots_goal_touch && distance < 0.6f && rise < 1.f &&
		(brain->goal_reason == _bots_reason_take ||
			(brain->goal_reason == _bots_reason_item && brain->goal_object != NONE && object_try_and_get(brain->goal_object) &&
				TEST_FLAG(_object_mask_weapon, object_get(brain->goal_object)->object.type))))
	{
		brain->touch_ticks++;
	}
#else
	/* (standing on a ball that isn't picked up on its own: the action button, after a third of a second) */
	if (brain->goal_kind == _bots_goal_touch && brain->goal_reason == _bots_reason_take && distance < 0.6f && rise < 1.f)
		brain->touch_ticks++;
#endif
	else
		brain->touch_ticks = 0;
	/* (not trapped while it goes for its goal) */
	brain->arrival_time = now;
	brain->progress_point = *position;
	brain->progress_time = now;
	brain->route_count = 0;
	brain->path_valid = FALSE;
	brain->wants_search = FALSE;
	di = toward->x - position->x;
	dj = toward->y - position->y;
	length = (real)sqrt(di * di + dj * dj);
	/* (at its place while holding: stands there, within a stride of it; full speed to within 0.05 overshot and
	stepped back and forth. (v1.229) At a seat's entrance: still, within half a unit of it: the game offers a seat
	only to a player standing still, and a bot that kept stepping about the spot was never offered it) */
	if (length < 0.05f || (toward == &brain->hold_point && length < 0.6f) ||
		(brain->goal_reason == _bots_reason_vehicle && brain->goal_kind == _bots_goal_touch && brain->vehicle_at_entrance &&
			length < 0.5f &&
			(real)fabs(brain->goal_point.z - position->z) < 1.5f))
	{
		/* (a guard at its place looks about slowly, a sweep either side of facing away from its flag, ten seconds a
		sweep: where it looks eased round to (bots_act), not snapped from one way to another) */
		if (toward == &brain->hold_point && brain->goal_reason == _bots_reason_defend)
		{
			real outward = (real)atan2(position->y - brain->goal_point.y, position->x - brain->goal_point.x);
			real sweep = (real)sin((real)(now % (10 * BOTS_TICKS_PER_SECOND)) * 2.f * BOTS_PI /
				(10.f * BOTS_TICKS_PER_SECOND));

			brain->walk_yaw = outward + 0.9f * sweep;
			brain->walk_has_yaw = TRUE;
		}
		return TRUE;
	}
	brain->move_i = di / length;
	brain->move_j = dj / length;
	brain->walk_distance = length;
	/* (a guard about its own flag walks, as a guard would: under half speed, the stick part way) */
	if (toward == &brain->hold_point && brain->goal_reason == _bots_reason_defend)
	{
		brain->move_i *= 0.4f;
		brain->move_j *= 0.4f;
	}
	brain->walk_yaw = (real)atan2(dj, di);
	brain->walk_has_yaw = TRUE;
	return TRUE;
}

/* this tick's crouch and jump for the way the bot moves (the look-ahead: the movement section's top) */
static void bots_move_skills(
	struct bots_brain *brain,
	long unit_index)
{
	long now = game_time_get();
	struct biped_datum *biped = biped_get(unit_index);
	boolean airborne = TEST_FLAG(biped->biped.flags, _biped_airborne_bit);
	struct bots_body body;
	real_point3d feet, origin;
	real_vector3d vector;
	real_plane3d plane;
	real move_length = (real)sqrt(brain->move_i * brain->move_i + brain->move_j * brain->move_j);
	real di, dj, length, t_knee, t_head;
	unsigned long long cycles;

	if (brain->crouch_ticks > 0)
		brain->crouch_ticks--;
	/* (up a ladder: no jump at it, nor a crouch under it, whatever's ahead: bots_walk) */
	if (brain->ladder_plus_one && !brain->ladder_topped)
	{
		brain->crouch_ticks = 0;
		return;
	}
	if (airborne)
	{
		/* (a crouch-jump crouches on the way up, and stays crouched until it lands) */
		if (brain->jump_time && brain->jump_crouch)
			brain->crouch_ticks = 2;
		return;
	}
	object_get_origin(unit_index, &feet);
	if (brain->jump_time && now - brain->jump_time > 2)
	{
		/* (landed: higher, as it meant to?) */
		/* (over it: higher, or on the far side of something thin) */
		if (brain->jump_goal > 0.f && (feet.z > brain->jump_start_z + 0.6f * brain->jump_goal ||
			(feet.x - brain->jump_start_x) * (feet.x - brain->jump_start_x) +
				(feet.y - brain->jump_start_y) * (feet.y - brain->jump_start_y) > 0.6f * 0.6f))
		{
			bots_route.jumps_landed++;
		}
#if defined(OXBOX_TEST_BOTS)
		{
			static long logged;

			if (logged++ < 80)
				bots_log("bots: jump landed at (%.2f %.2f %.2f): %.2f up (meant %.2f), %ld ticks", feet.x, feet.y, feet.z,
					feet.z - brain->jump_start_z, brain->jump_goal, now - brain->jump_time);
		}
#endif
		brain->jump_time = 0;
		brain->jump_crouch = FALSE;
	}
	{
		/* (trying to move, and not getting anywhere: pushing at something) */
		real speed = move_length > 0.01f ? (biped->object.translational_velocity.i * brain->move_i +
			biped->object.translational_velocity.j * brain->move_j) / move_length : 0.f;

		if (move_length >= 0.5f && speed < 0.02f)
			brain->push_ticks++;
		else
			brain->push_ticks = 0;
	}
	/* (v1.229: off a wall it's near, a little, for a few ticks after a look saw it: the length kept) */
	if (brain->nudge_ticks > 0)
	{
		brain->nudge_ticks--;
		if (move_length >= 0.3f && (!brain->target_visible || brain->carrier_running))
		{
			real i = brain->move_i + brain->nudge_i * move_length, j = brain->move_j + brain->nudge_j * move_length;
			real nudged = (real)sqrt(i * i + j * j);

			if (nudged > 0.01f)
			{
				brain->move_i = i / nudged * move_length;
				brain->move_j = j / nudged * move_length;
			}
		}
	}
	if (move_length < 0.3f || now < brain->probe_time)
		return;
	cycles = bots_cycles();
	bots_body_get(unit_index, &body);
	if (!bots_route.body_logged && bots_log_enabled())
	{
		bots_route.body_logged = TRUE;
		bots_log("bots: body %.3f %.3f %.3f jump %.3f %.3f fall %.2f", body.radius, body.standing, body.crouching, body.jump, body.crouch_jump, body.safe_drop);
	}
	di = brain->move_i / move_length;
	dj = brain->move_j / move_length;
	length = body.radius + BOTS_PROBE_AHEAD;
	vector.i = di * length;
	vector.j = dj * length;
	vector.k = 0.f;
	/* (v1.229: getting into a parked Warthog or Ghost whose seat is past it: it's seen, so the look-ahead jumps onto it
	and over, as a player does; restored at the end) */
	if (brain->vehicle_object != NONE && !brain->vehicle_over_failed && bots_vehicle_jumpable(brain->vehicle_object) &&
		bots_distance2d(&feet, &object_get(brain->vehicle_object)->object.position) < 6.f)
	{
		bots_probe_flags = BOTS_PROBE_FLAGS | FLAG(_collision_test_objects_vehicles_bit);
	}
	origin = feet;
	origin.z += BOTS_KNEE_HEIGHT;
	plane.n.k = 0.f;
	t_knee = bots_ray(&origin, &vector, unit_index, &plane);
	/* (looking every 3 ticks; every tick with something close ahead, or over a gap) */
	brain->probe_time = now + (t_knee < 1.f || brain->gap_hop ? 1 : 3);
	/* (v1.229) walls alongside: a whisker at the waist 50 degrees either side of the way it walks; a wall nearer on one
	side than the other steers it off a little (bots_move_skills' start), so it doesn't scrape along walls and round
	their corners. Not over a gap, up a ladder or fighting */
	if (!brain->gap_hop && (!brain->target_visible || brain->carrier_running) && !brain->straight)
	{
		real reach = body.radius + 0.45f;
		real_point3d waist = feet;
		real_vector3d whisker;
		real t_left, t_right;

		waist.z += 0.55f;
		whisker.k = 0.f;
		whisker.i = (di * 0.643f - dj * 0.766f) * reach;
		whisker.j = (di * 0.766f + dj * 0.643f) * reach;
		t_left = bots_ray(&waist, &whisker, unit_index, NULL);
		whisker.i = (di * 0.643f + dj * 0.766f) * reach;
		whisker.j = (-di * 0.766f + dj * 0.643f) * reach;
		t_right = bots_ray(&waist, &whisker, unit_index, NULL);
		if (t_left < 1.f || t_right < 1.f)
		{
			/* (to its right: (dj, -di); the side with more room) */
			real push = (t_right - t_left) * 0.6f;

			brain->nudge_i = dj * push;
			brain->nudge_j = -di * push;
			brain->nudge_ticks = 3;
		}
	}
	/* (a jump link: at the gap's edge, no ground just ahead, a running jump) */
	if (brain->gap_hop && !brain->jump && !brain->jump_time && now >= brain->jump_wait_until)
	{
		real land;

		if (!bots_height_at(&feet, di * (body.radius + 0.3f), dj * (body.radius + 0.3f), 0.3f, -0.6f, unit_index, &land))
		{
			brain->jump = TRUE;
			brain->jump_crouch = FALSE;
			brain->jump_time = now;
			brain->jump_start_z = feet.z;
			bots_route.gap_jumps++;
			bots_route.jumps++;
		}
	}
#if defined(OXBOX_TEST_BOTS)
	if (brain->push_ticks == 8)
	{
		/* (test builds: a bot pushing at something it doesn't jump: what its rays see) */
		static long logged;
		real top_test = -9.f, land_test = -9.f, head_test;
		real_point3d head = feet;

		head.z += body.standing - 0.03f;
		head_test = bots_ray(&head, &vector, unit_index, NULL);
		if (t_knee < 1.f)
		{
			bots_height_at(&feet, di * (t_knee * length + 0.05f), dj * (t_knee * length + 0.05f), body.crouch_jump + 0.05f,
				BOTS_KNEE_HEIGHT * 0.5f, unit_index, &top_test);
			bots_height_at(&feet, di * (t_knee * length + body.radius + 0.15f), dj * (t_knee * length + body.radius + 0.15f),
				body.crouch_jump + 0.1f, -0.3f, unit_index, &land_test);
		}
		if (logged++ < 60)
		{
			bots_log("bots: pushing at (%.2f %.2f %.2f) heading %.2f %.2f: knee %.2f (normal k %.2f), head %.2f, top %.2f, land %.2f",
				feet.x, feet.y, feet.z, di, dj, t_knee * length, plane.n.k, head_test * length, top_test, land_test);
		}
	}
#endif
	if (t_knee < 1.f && plane.n.k < -0.1f && brain->push_ticks == 10)
	{
		/* (the underside of a ramp or a stair: Halo's search knows the floor under it, not the ceiling; a spot to
		go around from now on, and a search from here) */
		real_point3d ahead = feet;

		ahead.x += di * length;
		ahead.y += dj * length;
		bots_stuck_log_add(&feet, &ahead);
		bots_stuck_log_add(&feet, &ahead);
		brain->path_valid = FALSE;
		bots_route.overhangs++;
	}
	if (t_knee < 1.f && plane.n.k < 0.6f)
	{
		/* at the knees: what's its top, and is there room on it? */
		real face = t_knee * length;
		real reach = body.crouch_jump * BOTS_REACH_SAFETY;
		real top, land, room;
		boolean standing_room;

		origin.z = feet.z + reach + 0.05f;
		if (now >= brain->jump_wait_until && face - body.radius < BOTS_JUMP_DISTANCE && brain->push_ticks >= 4 &&
			bots_ray(&origin, &vector, unit_index, NULL) >= 1.f &&
			bots_height_at(&feet, di * (face + 0.05f), dj * (face + 0.05f), reach + 0.05f, BOTS_KNEE_HEIGHT * 0.5f,
				unit_index, &top) &&
			top > BOTS_KNEE_HEIGHT * 0.75f &&
			bots_height_at(&feet, di * (face + body.radius + 0.15f), dj * (face + body.radius + 0.15f), top + 0.1f,
				brain->straight ? -body.safe_drop : -0.3f, unit_index, &land))
		{
			/* (room to land: up from the top, past the face) */
			origin.x = feet.x + di * (face + body.radius + 0.15f);
			origin.y = feet.y + dj * (face + body.radius + 0.15f);
			origin.z = feet.z + land + 0.05f;
			vector.i = 0.f;
			vector.j = 0.f;
			vector.k = body.standing;
			room = bots_ray(&origin, &vector, unit_index, NULL) * body.standing;
			standing_room = room >= body.standing - 0.01f;
			if (room >= body.crouching + 0.02f)
			{
				if (top <= body.jump * BOTS_REACH_SAFETY && standing_room)
				{
					brain->jump = TRUE;
					brain->jump_crouch = FALSE;
					bots_route.jumps++;
				}
				else if (top <= reach)
				{
					brain->jump = TRUE;
					brain->jump_crouch = TRUE;
					bots_route.jumps++;
					bots_route.crouch_jumps++;
				}
				if (brain->jump)
				{
#if defined(OXBOX_TEST_BOTS)
					static long logged;

					if (logged++ < 80)
						bots_log("bots: %s at (%.2f %.2f %.2f) heading %.2f %.2f: face %.2f, top %.2f, land %.2f, room %.2f, "
							"speed %.3f", brain->jump_crouch ? "crouch-jump" : "jump", feet.x, feet.y, feet.z, di, dj, face, top,
							land, room, (real)sqrt(biped->object.translational_velocity.i * biped->object.translational_velocity.i +
								biped->object.translational_velocity.j * biped->object.translational_velocity.j));
#endif
					brain->jump_time = now;
					brain->jump_start_z = feet.z;
					brain->jump_start_x = feet.x;
					brain->jump_start_y = feet.y;
					brain->jump_goal = top;
					brain->jump_wait_until = now + BOTS_TICKS_PER_SECOND / 2;
				}
			}
		}
	}
	else if (t_knee >= 1.f)
	{
		/* nothing at the knees: something at the head? Crouch, if a crouched biped fits */
		real_plane3d head_plane;

		origin = feet;
		origin.z += body.standing - 0.03f;
		head_plane.n.i = head_plane.n.j = head_plane.n.k = 0.f;
		t_head = bots_ray(&origin, &vector, unit_index, &head_plane);
		if (t_head < 1.f && body.crouching < body.standing - 0.05f)
		{
			/* (v1.229) something to go under, not a wall leaning over the way: at a crouch's height the way is clear a
			stride past the look-ahead. Under a wall that leans out it isn't (its foot is further on): steered off it
			instead, where it doesn't crouch along it */
			real_vector3d further;
			real scale = (length + 1.f) / length;

			further.i = vector.i * scale;
			further.j = vector.j * scale;
			further.k = 0.f;
			origin.z = feet.z + body.crouching - 0.03f;
			if (bots_ray(&origin, &further, unit_index, NULL) >= 1.f)
			{
				if (brain->crouch_ticks <= 0)
					bots_route.crouches++;
				brain->crouch_ticks = 20;
			}
			else
			{
				real across = (real)sqrt(head_plane.n.i * head_plane.n.i + head_plane.n.j * head_plane.n.j);

				if (across > 0.1f)
				{
					brain->nudge_i = head_plane.n.i / across * 0.7f;
					brain->nudge_j = head_plane.n.j / across * 0.7f;
					brain->nudge_ticks = 4;
				}
			}
		}
	}
	if (brain->crouch_ticks > 0 && brain->crouch_ticks < 4 && biped->biped.crouch > 0.f)
	{
		/* (still under something too low to stand: stay down) */
		origin = feet;
		origin.z += body.crouching;
		vector.i = 0.f;
		vector.j = 0.f;
		vector.k = body.standing - body.crouching + 0.02f;
		if (bots_ray(&origin, &vector, unit_index, NULL) < 1.f)
			brain->crouch_ticks = 10;
	}
	bots_probe_flags = BOTS_PROBE_FLAGS;
	bots_route.probe_cycles += bots_cycles() - cycles;
}

/* a turn's step this tick, eased: a part of what's left (so it slows into where it's turning to, as a person's does,
instead of snapping round at the full rate and stopping dead), at most `most`, and at least a little */
static real bots_ease_turn(real left, real most)
{
	real step = left * 0.25f, least = 0.01f;

	if (step > most) step = most;
	if (step < -most) step = -most;
	if (step > -least && step < least)
		step = left > least ? least : left < -least ? -least : left;
	return step;
}

/* an aim's step: a swing onto a new target eased as a turn is; small corrections (tracking a target) whole, so the
aim stays as good as it was */
static real bots_ease_aim(real error, real most)
{
	real step = (real)fabs(error) > 0.15f ? error * 0.45f : error;

	return PIN(step, -most, most);
}

/* whether a step in this direction would go over a drop with no floor within 3 units below (a death cliff, the
edge of Boarding Action's ships): looked at 1 and 1.8 units ahead */
/* (v1.325) the level in the way from a bot's knees to a point at the same height (a wall, a step up) */
static boolean bots_level_blocked(
	real_point3d const *position,
	real_point3d const *point)
{
	struct collision_bsp *bsp = global_collision_bsp_get();
	struct collision_bsp_test_vector_result result;
	real_point3d origin = *position;
	real_vector3d vector;
	boolean blocked;

	if (!bsp || global_current_collision_user_depth >= MAXIMUM_COLLISION_USER_STACK_DEPTH)
		return FALSE;
	origin.z += 0.3f;
	vector.i = point->x - origin.x;
	vector.j = point->y - origin.y;
	vector.k = point->z - origin.z;
	global_current_collision_users[global_current_collision_user_depth++] = _collision_user_bipeds;
	blocked = collision_bsp_test_vector(FLAG(_collision_test_front_facing_surfaces_bit), bsp, 0, NULL, &origin, &vector,
		REAL_MAX, &result);
	--global_current_collision_user_depth;
	return blocked;
}

static boolean bots_edge_ahead(
	real_point3d const *position,
	real direction_i,
	real direction_j)
{
	real length = (real)sqrt(direction_i * direction_i + direction_j * direction_j);
	real ahead;

	if (length < 0.05f)
		return FALSE;
	for (ahead = 1.f; ahead < 2.f; ahead += 0.8f)
	{
		real_point3d point, ground;

		point.x = position->x + direction_i / length * ahead;
		point.y = position->y + direction_j / length * ahead;
		point.z = position->z + 0.3f;
		/* ((v1.325) a wall or a step up in the way: no cliff there. The look down started inside it and found no floor:
		bots by a base's ledge stepped left, right, left, a few ticks each) */
		if (bots_level_blocked(position, &point))
			return FALSE;
		if (bots_ground(&point, &ground) == NONE)
			return TRUE;
	}
	return FALSE;
}

/* the bot's action from its walk and its fight: facing (turning at a person's speed), throttle, jump, crouch */
static void bots_act(
	struct bots_brain *brain,
	struct player_action *action)
{
	real forward_i, forward_j, length;
	/* (up a ladder: facing it, looking up it, whatever it sees: bots_walk) */
	boolean climbing = brain->ladder_plus_one && !brain->ladder_topped && !brain->driving;

	if (!brain->driving)
		brain->crew_alone = FALSE;
#if defined(BOTS_LAB_DRIVE)
	if (!brain->driving)
	{
		brain->lab_had_gunner = FALSE;
		brain->lab_prev_why = _drive_lab_reasons;
		brain->lab_slow_since = 0;
	}
#endif

	if (brain->yaw < 0.f)
	{
		brain->yaw = action->desired_facing.yaw;
		brain->pitch = 0.f;
	}
	if (!brain->target_visible || climbing || brain->carrier_running)
	{
		/* (a guard turns slowly, as a guard does: a third of the rate) */
		if (brain->walk_has_yaw)
			brain->yaw += bots_ease_turn(bots_angle_difference(brain->walk_yaw, brain->yaw),
				brain->goal_kind == _bots_goal_hold && brain->goal_reason == _bots_reason_defend ?
				BOTS_TURN_PER_TICK / 3.f : BOTS_TURN_PER_TICK);
		brain->pitch += PIN((climbing ? BOTS_LADDER_PITCH : 0.f) - brain->pitch,
			-BOTS_PITCH_TURN_PER_TICK, BOTS_PITCH_TURN_PER_TICK);
	}
	while (brain->yaw >= 2.f * BOTS_PI)
		brain->yaw -= 2.f * BOTS_PI;
	while (brain->yaw < 0.f)
		brain->yaw += 2.f * BOTS_PI;
	brain->pitch = PIN(brain->pitch, -1.4f, 1.4f);
	action->desired_facing.yaw = brain->yaw;
	action->desired_facing.pitch = brain->pitch;

	/* (on foot, fighting or holding a spot: never a step over a death cliff. The route's own hops know the floor;
	a strafe, or closing on a target, went straight off Boarding Action's edges) */
	if (!brain->driving && brain->seat_kind == _bots_seat_none && (brain->target_visible || brain->holding_here) &&
		brain->unit_index != NONE && object_try_and_get(brain->unit_index))
	{
		real_point3d position;

		object_get_origin(brain->unit_index, &position);
		if (bots_edge_ahead(&position, brain->move_i, brain->move_j))
		{
			/* (along the edge instead, if that's floor; else stand) */
			real side_i = -brain->move_j, side_j = brain->move_i;

			if (!bots_edge_ahead(&position, side_i, side_j))
			{
				brain->move_i = side_i * 0.5f;
				brain->move_j = side_j * 0.5f;
			}
			else if (!bots_edge_ahead(&position, -side_i, -side_j))
			{
				brain->move_i = -side_i * 0.5f;
				brain->move_j = -side_j * 0.5f;
			}
			else
				brain->move_i = brain->move_j = 0.f;
			bots_route.edge_stops++;
		}
	}
	/* the throttle is the unit's own: forward and left of where it faces */
	length = (real)sqrt(brain->move_i * brain->move_i + brain->move_j * brain->move_j);
	if (length > 1.f)
	{
		brain->move_i /= length;
		brain->move_j /= length;
	}
	forward_i = (real)cos(brain->yaw);
	forward_j = (real)sin(brain->yaw);
	action->throttle.i = brain->move_i * forward_i + brain->move_j * forward_j;
	action->throttle.j = -brain->move_i * forward_j + brain->move_j * forward_i;
	if (brain->jump)
	{
		action->control_flags |= FLAG(_unit_control_jump_bit);
		brain->jump = FALSE;
	}
	if (brain->crouch_ticks > 0)
		action->control_flags |= FLAG(_unit_control_crouch_modifier_bit);
#if defined(OXBOX_BOT_TUNING)
	/* (held for half a second, and again each second it's still there) */
	if (brain->touch_ticks > 10 && (brain->touch_ticks - 11) % BOTS_TICKS_PER_SECOND < 15)
		action->control_flags |= FLAG(_unit_control_swap_weapons_bit);
#else
	if (brain->touch_ticks > 10 && brain->touch_ticks <= 25)
		action->control_flags |= FLAG(_unit_control_swap_weapons_bit);
#endif
	if (brain->driving)
	{
		/* (a vehicle steers toward where the camera faces: the route's way, unless its driver aims its guns; the
		throttle forward, slower into a sharp turn, back when stuck) */
		struct object_datum *vehicle = bots_vehicle_of(brain->unit_index);
		long now = game_time_get();
		real turn;

		if (!brain->driver_aims || !brain->target_visible || brain->drive_pushing || brain->carrier_running)
		{
			if (brain->walk_has_yaw)
				brain->yaw += PIN(bots_angle_difference(brain->walk_yaw, brain->yaw), -BOTS_TURN_PER_TICK, BOTS_TURN_PER_TICK);
			action->desired_facing.yaw = brain->yaw;
		}
		/* ((v1.230) the turn still to make is the vehicle's own, its nose to the way it's going: the camera's, which
		turns quickly, had it full speed into every turn, round and round a point inside its turning circle) */
		if (vehicle && brain->walk_has_yaw)
			turn = (real)fabs(bots_angle_difference(brain->walk_yaw,
				(real)atan2(vehicle->object.forward.j, vehicle->object.forward.i)));
		else
			turn = (real)fabs(bots_angle_difference(brain->walk_yaw, brain->yaw));
		action->throttle.i = brain->walk_has_yaw || brain->target_visible ? (turn > 1.4f ? 0.5f : 1.f) : 0.f;
		/* (v1.230) a point too near and too far to the side to drive round onto: reversed round onto it (backing up
		swings the nose toward where the camera faces: vehicles.c), then on. A Warthog's and a Scorpion's; a Ghost turns
		on the spot, a Banshee flies */
		if (vehicle && brain->walk_has_yaw && !brain->flying && !(brain->driver_aims && brain->target_visible) &&
			(brain->vehicle_type == BOTS_VEHICLE_TYPE_JEEP || brain->vehicle_type == BOTS_VEHICLE_TYPE_TANK))
		{
			if (now < brain->drive_turn_until)
			{
				if (turn < 0.5f)
					brain->drive_turn_until = now;
				else
					action->throttle.i = -1.f;
			}
			else if (turn > 1.4f && brain->walk_distance < BOTS_DRIVE_TURN_REACH && !brain->drive_park && !brain->drive_hold &&
				now > brain->drive_turn_until + BOTS_TICKS_PER_SECOND)
			{
				brain->drive_turn_until = now + 2 * BOTS_TICKS_PER_SECOND;
				bots_route.turn_reverses++;
				action->throttle.i = -1.f;
			}
		}
		if (brain->drive_park && vehicle)
		{
			/* ((v1.230) parked: braked to a stop) */
			real speed = vehicle->object.translational_velocity.i * vehicle->object.forward.i +
				vehicle->object.translational_velocity.j * vehicle->object.forward.j;

			action->throttle.i = speed > 0.08f ? -1.f : speed < -0.08f ? 1.f : 0.f;
		}
		if (brain->drive_hold)
			action->throttle.i = 0.f;
		action->throttle.j = 0.f;
		if (now < brain->reverse_until)
			action->throttle.i = -1.f;
#if defined(BOTS_LAB_DRIVE)
		if (vehicle)
		{
			short k = brain->vehicle_type == BOTS_VEHICLE_TYPE_JEEP ? 0 : brain->vehicle_type == BOTS_VEHICLE_TYPE_TANK ? 1 :
				brain->vehicle_type == BOTS_VEHICLE_TYPE_ALIEN_SCOUT ? 2 : 3;
			real speed = (real)sqrt(vehicle->object.translational_velocity.i * vehicle->object.translational_velocity.i +
				vehicle->object.translational_velocity.j * vehicle->object.translational_velocity.j);
			short why;

			if (now < brain->reverse_until)
				why = _drive_lab_stuck;
			else if (brain->drive_hold)
				why = _drive_lab_hold;
			else if (brain->drive_park)
				why = _drive_lab_park;
			else if (action->throttle.i < 0.f)
				why = _drive_lab_turn_back;
			else if (action->throttle.i == 0.f)
				why = _drive_lab_none;
			else if (action->throttle.i < 1.f)
				why = _drive_lab_turn;
			else if (brain->driver_aims && brain->target_visible)
				why = _drive_lab_aims;
			else
				why = _drive_lab_free;
			bots_drive_lab.ticks[k]++;
			bots_drive_lab.reasons[k][why]++;
			bots_drive_lab.reason_speed[k][why] += speed;
			if (why == _drive_lab_hold && bots_drive_lab_gunner)
				bots_drive_lab.hold_gunner[k]++;
			if (why == _drive_lab_turn_back && now + 2 * BOTS_TICKS_PER_SECOND == brain->drive_turn_until)
				bots_drive_lab.reasons[k][_drive_lab_back_start]++;
			bots_drive_lab.speed[k] += speed;
			if (speed > bots_drive_lab.top[k])
				bots_drive_lab.top[k] = speed;
			if (speed < 0.05f)
				bots_drive_lab.slow[k]++;
			if (speed > 0.15f)
				bots_drive_lab.fast[k]++;
			bots_drive_lab.turn[k] += turn;
			bots_drive_lab.walk[k] += brain->walk_distance;
			if (k < 2)
			{
				boolean slowfree = why == _drive_lab_free && speed < 0.05f;

				if (slowfree && !brain->lab_slow_since)
				{
					brain->lab_slow_since = now;
					brain->lab_slow_before = brain->lab_prev_why;
				}
				else if (!slowfree && brain->lab_slow_since)
				{
					bots_drive_lab.slow_eps[k][brain->lab_slow_before]++;
					bots_drive_lab.slow_ticks[k][brain->lab_slow_before] += now - brain->lab_slow_since;
					brain->lab_slow_since = 0;
				}
				brain->lab_prev_why = why;
			}
			if (why == _drive_lab_free && k < 2 && speed < 0.05f && (now % 90) == ((brain - bots_brains) * 7) % 90)
			{
				real heading = (real)atan2(vehicle->object.forward.j, vehicle->object.forward.i);
				real along = vehicle->object.translational_velocity.i * vehicle->object.forward.i +
					vehicle->object.translational_velocity.j * vehicle->object.forward.j;

				real_point3d from = vehicle->object.position;
				real_vector3d ahead;
				real hit;
				char const *what = "nothing";
				unsigned long saved = bots_probe_flags;

				from.z += 0.6f;
				ahead.i = vehicle->object.forward.i * 4.f;
				ahead.j = vehicle->object.forward.j * 4.f;
				ahead.k = vehicle->object.forward.k * 4.f;
				bots_probe_flags = BOTS_PROBE_FLAGS | FLAG(_collision_test_objects_bipeds_bit) |
					FLAG(_collision_test_objects_vehicles_bit);
				hit = bots_ray(&from, &ahead, object_get(brain->unit_index)->object.parent_object_index, NULL);
				bots_probe_flags = saved;
				if (hit < 1.f)
				{
					what = "level";
					if (bots_ray_object != NONE)
					{
						struct object_datum *o = object_get(bots_ray_object);
						what = o->object.type == _object_type_biped ? "biped" : o->object.type == _object_type_vehicle ? "vehicle" :
							o->object.type == _object_type_scenery ? "scenery" : "object";
					}
				}
				bots_log("bots lab: slow %s ahead %s at %.1f; at (%.1f %.1f %.1f) along %.3f up %.2f turn %.2f walk_yaw %.2f heading %.2f camera %.2f "
					"hop %d/%d progress %ld ticks ago (%.1f away), crew %d",
					k ? "scorpion" : "warthog", what, hit * 4.f, vehicle->object.position.x, vehicle->object.position.y, vehicle->object.position.z,
					along, vehicle->object.up.k, turn, brain->walk_yaw, heading, brain->yaw, brain->route_position, brain->route_count,
					now - brain->drive_progress_time, bots_distance3d(&vehicle->object.position, &brain->drive_progress_point),
					brain->crew_unit != NONE);
			}
		}
#endif
		if (brain->flying && !brain->target_visible && brain->route_position < brain->route_count)
		{
			/* (a Banshee: toward the waypoint's height, and 2 over it) */
			real_point3d const *waypoint = &bots_route.waypoints[brain->route[brain->route_position]].point;
			real dx = waypoint->x - brain->last_position.x, dy = waypoint->y - brain->last_position.y;

			action->desired_facing.pitch = PIN((real)atan2(waypoint->z + 2.f - brain->last_position.z,
				sqrt(dx * dx + dy * dy) + 1.f), -0.5f, 0.5f);
		}
	}
	if (brain->press_action)
		action->control_flags |= FLAG(_unit_control_action_bit);
}

/* ---------- public code */

#if !defined(HALO_XBOX_TARGET)
int halo_server_mode(void);
char const *config_string(char const *name);
int config_boolean(const char *name);

/* a setting's word, whatever its letters' case */
static boolean bots_setting_is(
	char const *value,
	char const *word)
{
	while (*value && *word && (*value | 0x20) == (*word | 0x20))
		value++, word++;
	return !*value && !*word;
}

/* a dedicated server's bots (server.bots, server.bots_difficulty: port_config.c), read every 2 seconds, so a change
(sv_set) takes at once */
static void bots_server_settings(
	void)
{
	static unsigned long read_time = 0;
	unsigned long now = system_milliseconds();
	char const *mode;
	char const *difficulty;

	if (read_time && now - read_time < 2000)
		return;
	read_time = now;
	mode = config_string("server.bots");
	difficulty = config_string("server.bots_difficulty");
	bots_globals.even_teams = (boolean)(config_boolean("server.bots_even_teams") != 0);
	bots_globals.fill_count = 0;
	if (!mode || bots_setting_is(mode, "off") || !mode[0])
		bots_globals.mode = _bots_mode_off;
	else if (bots_setting_is(mode, "suggested"))
		bots_globals.mode = _bots_mode_suggested;
	else if ((mode[0] | 0x20) == 'f' && (mode[1] | 0x20) == 'i' && (mode[2] | 0x20) == 'l' && (mode[3] | 0x20) == 'l')
	{
		/* (v1.250: "fill N": bots make the game up to N players, giving a person who joins their place) */
		char const *digit = mode + 4;
		long count = 0;

		while (*digit && (*digit < '0' || *digit > '9'))
			digit++;
		for (; *digit >= '0' && *digit <= '9' && count < 1000; digit++)
			count = count * 10 + (*digit - '0');
		bots_globals.mode = count > 0 ? _bots_mode_suggested : _bots_mode_off;
		bots_globals.fill_count = (short)MIN(count, HALO_PORT_MAXIMUM_HOSTED_PLAYERS);
	}
	else if (bots_setting_is(mode, "max"))
		bots_globals.mode = _bots_mode_max;
	else
	{
		long count = 0;
		char const *digit;

		for (digit = mode; *digit >= '0' && *digit <= '9' && count < 1000; digit++)
			count = count * 10 + (*digit - '0');

		bots_globals.mode = count > 0 ? _bots_mode_custom : _bots_mode_off;
		bots_globals.custom_count = (short)(count > NETWORK_BOT_MAXIMUM_COUNT ? NETWORK_BOT_MAXIMUM_COUNT : count);
	}
	/* (a server training bots has them whatever server.bots says: the map's suggested count if it says none) */
	if (server_mode_bot_training() && bots_globals.mode == _bots_mode_off)
		bots_globals.mode = _bots_mode_suggested;
	if (difficulty && bots_setting_is(difficulty, "easy"))
		bots_globals.difficulty = _bots_difficulty_easy;
	else if (difficulty && (bots_setting_is(difficulty, "heroic") || bots_setting_is(difficulty, "hard")))
		bots_globals.difficulty = _bots_difficulty_heroic;
	else if (difficulty && bots_setting_is(difficulty, "legendary"))
		bots_globals.difficulty = _bots_difficulty_legendary;
	else
		bots_globals.difficulty = _bots_difficulty_normal;
}
#endif

/* whether a dedicated server plays with bots (server.bots, or server.bots_even_teams' one) */
boolean bots_server_on(
	void)
{
#if !defined(HALO_XBOX_TARGET)
	if (halo_server_mode())
	{
		bots_server_settings();
		return bots_globals.mode != _bots_mode_off || bots_globals.even_teams;
	}
#endif
	return FALSE;
}

/* the host, every frame */
void bots_update(
	void)
{
	unsigned long now;
	short people;
	short bots;
	short wanted;

	if (!global_network_game_server_get())
	{
		bots_route_release();                   /* (not hosting: the waypoints' memory back to the game) */
		return;
	}
#if !defined(HALO_XBOX_TARGET)
	if (halo_server_mode())
		bots_server_settings();
#endif
#if defined(OXBOX_TEST_BOT_KILLS)
	bots_test_update();
#endif
	bots_report();
#if defined(OXBOX_BOT_MOVE_COUNT)
	bots_move_report();
#endif
	if (!BOTS_LEARNED_SAVE_IN_PLAY && game_engine_showing_postgame())
		bots_learned_save();                    /* (the match over: what was learned in it; once, it isn't new after) */
	network_game_server_set_bot_mode(BOTS_SETTING(bots_globals.mode, bots_globals.difficulty));
	if (network_game_server_bots_held())
		return;
	now = system_milliseconds();
#if defined(OXBOX_SHOWCASE)
	/* (the showcase screensaver's lobby has no other console to tell each change: its bots join quicker) */
	if (bots_showcase_on && bots_globals.last_change && now - bots_globals.last_change < BOTS_SHOWCASE_CHANGE_INTERVAL)
		return;
	if (!bots_showcase_on)
#endif
	if (bots_globals.last_change && now - bots_globals.last_change < BOTS_CHANGE_INTERVAL)
		return;
	bots = network_game_server_bot_count(&people);
	/* (the host's own player first: a lobby being set up has none yet) */
#if !defined(HALO_XBOX_TARGET)
	/* (a dedicated server training bots: games of bots alone, server.bot_training) */
	if (!people && !server_mode_bot_training())
#else
	if (!people)
#endif
	{
#if !defined(HALO_XBOX_TARGET)
		/* (a dedicated server's bots leave with the last person: no game of bots alone) */
		if (halo_server_mode() && bots > 0 && network_game_server_remove_bot(NONE))
			bots_globals.last_change = now;
#endif
		return;
	}
	wanted = bots_wanted(people);
	if (bots < wanted)
	{
		if (network_game_server_add_bot())
			bots_globals.last_change = now;
	}
	else if (bots > wanted)
	{
#if defined(OXBOX_SHOWCASE)
		/* (the showcase's game: a bot drops out while it's dead, waiting to respawn, so none vanishes on screen) */
		if (bots_showcase_on && game_in_progress())
		{
			long index;

			for (index = 0; index < BOTS_PLAYERS; index++)
			{
				struct player_datum *player = bots_player_at(index);

				if (player && network_player_is_bot(&player->network_player_data) &&
					player->unit_index == NONE)
				{
					break;
				}
			}
			if (index >= BOTS_PLAYERS)
				return;
		}
#endif
		if (network_game_server_remove_bot(NONE))
			bots_globals.last_change = now;
	}
}

#if defined(OXBOX_SHOWCASE)
/* the showcase screensaver's bots (showcase.c): that many (0 to 15), at Normal,
while it runs (fewer later: those over the count drop out, one at a time);
-1: the host's own setting back */
void bots_showcase(
	short count)
{
	static boolean saved = FALSE;
	static short saved_mode, saved_count, saved_difficulty;

	bots_showcase_on = count >= 0;
	if (count >= 0)
	{
		if (!saved)
		{
			saved = TRUE;
			saved_mode = bots_globals.mode;
			saved_count = bots_globals.custom_count;
			saved_difficulty = bots_globals.difficulty;
		}
		bots_globals.mode = _bots_mode_custom;
		bots_globals.custom_count = count > BOTS_MOST ? BOTS_MOST : count;
		bots_globals.difficulty = _bots_difficulty_normal;
	}
	else if (saved)
	{
		saved = FALSE;
		bots_globals.mode = saved_mode;
		bots_globals.custom_count = saved_count;
		bots_globals.difficulty = saved_difficulty;
	}
}
#endif

/* the bot to leave: (v1.250: in a team game, one of the team with the most players, so the teams stay even when a
person takes its place) one dead (waiting to respawn, so nobody sees a player vanish), else the lowest score, else the
last; NONE when there is none */
long bots_pick_leaver(
	struct network_player *players,
	long count)
{
	long best_index = NONE;
	boolean best_dead = FALSE;
	long best_score = 0;
	long index;
	long team_counts[2] = { 0, 0 };
	long big_team = NONE;
	boolean teams = FALSE;

#if !defined(HALO_XBOX_TARGET)
	teams = network_game_server_team_game(NULL);
#endif
	for (index = 0; teams && index < count; index++)
	{
		if (network_player_is_valid(&players[index]) && players[index].team_index >= 0 && players[index].team_index < 2)
			team_counts[players[index].team_index]++;
	}
	if (teams && team_counts[0] != team_counts[1])
	{
		big_team = team_counts[0] > team_counts[1] ? 0 : 1;
		for (index = 0; index < count; index++)
		{
			if (network_player_is_bot(&players[index]) && players[index].team_index == big_team)
				break;
		}
		if (index >= count)
			big_team = NONE;               /* (no bot on it: any) */
	}

	for (index = 0; index < count; index++)
	{
		struct network_player *player = &players[index];
		struct player_datum *datum;
		boolean dead = FALSE;
		long score = 0;

		if (!network_player_is_bot(player) || (big_team != NONE && player->team_index != big_team))
			continue;
		datum = game_in_progress() ? bots_player_at(player->player_list_index) : NULL;
		if (datum)
		{
			long datum_index = DATUM_INDEX_NEW(player->player_list_index, ((struct datum_header *)datum)->identifier);

			dead = datum->unit_index == NONE;
			if (game_engine && game_engine->get_player_score)
				score = game_engine->get_player_score(datum_index, _get_score_individual);
		}
		if (best_index == NONE ||
			(dead && !best_dead) ||
			(dead == best_dead && score <= best_score))
		{
			best_index = index;
			best_dead = dead;
			best_score = score;
		}
	}
	return best_index;
}

/* a bot's action for the host's tick (FALSE: the player is no bot) */
boolean bots_player_action(
	long absolute_player_index,
	struct player_action *action)
{
	struct player_datum *player = bots_player_at(absolute_player_index);
	struct unit_datum *unit;

	if (!player || !network_player_is_bot(&player->network_player_data))
		return FALSE;
	csmemset(action, 0, sizeof(*action));
	action->desired_weapon_index = NONE;
	action->desired_grenade_index = NONE;
	action->desired_zoom_level = NONE;
	unit = player->unit_index != NONE ? (struct unit_datum *)object_try_and_get(player->unit_index) : NULL;
	if (unit)
	{
		real_vector3d const *facing = &unit->unit.desired_facing_vector;

		action->desired_facing.yaw = (real)atan2(facing->j, facing->i);
		if (action->desired_facing.yaw < 0.f)
			action->desired_facing.yaw += (real)(2.0 * 3.14159265358979323846);
		action->desired_facing.pitch = 0.f;
	}
	/* (milestone 3: walking the map, on foot) */
	if (unit && biped_try_and_get(player->unit_index) &&
		absolute_player_index >= 0 && absolute_player_index < BOTS_PLAYERS)
	{
		long now = game_time_get();
		unsigned long long cycles = bots_cycles();

		if (absolute_player_index <= bots_route.round_last_index)
		{
			if (bots_route.cycles_tick > bots_route.cycles_tick_maximum)
				bots_route.cycles_tick_maximum = bots_route.cycles_tick;
			bots_route.cycles_tick = 0;
			bots_route.ticks++;
			bots_route.rounds++;
			bots_route.walking = bots_route.walking_this_tick;
			bots_route.walking_this_tick = 0;
			bots_route_update();
		}
		bots_route.round_last_index = absolute_player_index;
		if (bots_route.waypoint_count)
		{
			struct bots_brain *brain = &bots_brains[absolute_player_index];

			if (brain->unit_index == player->unit_index && now - brain->arrival_time > BOTS_TRAPPED_TICKS)
			{
				/* trapped (fallen somewhere with no way out): it dies, and respawns */
				real_point3d position;

				object_get_origin(player->unit_index, &position);
				bots_stuck_log_add(&position, &position);
				brain->arrival_time = now;
				damage_kill_object_for_player(player->unit_index,
					DATUM_INDEX_NEW(absolute_player_index, ((struct datum_header *)player)->identifier));
				return TRUE;
			}
			{
				unsigned long long walk_start = bots_cycles(), fight_start, fight_end;

				bots_objective(brain, absolute_player_index, player, unit, now);
				bots_vehicle_update(brain, player, unit, now);
				if (brain->seat_kind == _bots_seat_none || brain->driving)
					bots_walk(brain, absolute_player_index, player->unit_index, action);
				else
					brain->move_i = brain->move_j = 0.f;
				fight_start = bots_cycles();
				bots_fight(brain, absolute_player_index, player, unit, action);
				bots_evade(brain, player, player->unit_index, now);
				if (brain->seat_kind == _bots_seat_none)
					bots_move_skills(brain, player->unit_index);
				bots_act(brain, action);
#if defined(BOTS_LAB_DITHER)
				bots_lab_dither(brain, player->unit_index, now);
#endif
#if defined(OXBOX_BOT_MOVE_COUNT)
				bots_move_count(brain, player->unit_index, now);
#endif
				fight_end = bots_cycles();
				if (fight_start - walk_start > bots_route.walk_cycles_maximum)
					bots_route.walk_cycles_maximum = fight_start - walk_start;
				if (fight_end - fight_start > bots_route.fight_cycles_maximum)
					bots_route.fight_cycles_maximum = fight_end - fight_start;
			}
			bots_route.walking_this_tick++;
		}
		cycles = bots_cycles() - cycles;
		bots_route.cycles += cycles;
		bots_route.cycles_tick += cycles;
	}
	return TRUE;
}

/* a button on the lobby screen (the host's: Y the mode, LT / RT Custom's
count); FALSE leaves it to the screen */
boolean bots_lobby_button(
	short button)
{
	if (!network_game_server_bots_in_lobby())
		return FALSE;
#if defined(HALO_XBOX_TARGET)
	{
		struct network_game *game;

		if (bots_coop_lobby(&game))
		{
			void network_game_server_port_lock(boolean locked);
			boolean locked = TEST_FLAG(game->cooperative_flags, _network_game_locked_bit);

			/* (Y the lock, which an online game's listing follows: hmp_online.c) */
			if (button != _gamepad_analog_button_y)
				return FALSE;
			network_game_server_port_lock(locked = !locked);
#if defined(OXBOX_NET_P2P)
			hmp_coop_online(2, locked);
#endif
			ui_play_audio_feedback_sound(1);
			return TRUE;
		}
	}
#endif
	if (button == _gamepad_analog_button_y)
	{
#if defined(OXBOX_CROSSPLAY)
		/* oxbox, lobby kinds: bots turned on in a crossplay lobby with a PC in it make it the Xboxes' alone, which
		drops the PC (network_server_manager.c): said first, and Y again within BOTS_CONFIRM_MILLISECONDS turns them
		on */
		{
			extern boolean oxbox_crossplay_lobby_has_pc(void);
			static unsigned long asked_time;
			unsigned long now = system_milliseconds();

			if (bots_globals.mode == _bots_mode_off && oxbox_crossplay_lobby_has_pc() &&
				(!asked_time || now - asked_time > BOTS_CONFIRM_MILLISECONDS))
			{
				asked_time = now;
				display_error_text_deferred(L"PC players can't play\r\nwith bots: turning them\r\non drops them from the\r\nlobby. Press Y again\r\nto add bots.",
					NONE);
				return TRUE;
			}
			asked_time = 0;
		}
#endif
		bots_globals.mode = (short)((bots_globals.mode + 1) % NUMBER_OF_BOTS_MODES);
		network_game_server_set_bot_mode(BOTS_SETTING(bots_globals.mode, bots_globals.difficulty));
		ui_play_audio_feedback_sound(1);
		return TRUE;
	}
	if (button == _gamepad_analog_button_black && bots_globals.mode != _bots_mode_off)
	{
		/* (Black: how well they fight) */
		bots_globals.difficulty = (short)((bots_globals.difficulty + 1) % NUMBER_OF_BOTS_DIFFICULTIES);
		network_game_server_set_bot_mode(BOTS_SETTING(bots_globals.mode, bots_globals.difficulty));
		ui_play_audio_feedback_sound(1);
		return TRUE;
	}
	if (bots_globals.mode == _bots_mode_custom &&
		(button == _gamepad_analog_button_left_trigger || button == _gamepad_analog_button_right_trigger))
	{
		short count = (short)(bots_globals.custom_count + (button == _gamepad_analog_button_right_trigger ? 1 : -1));

		if (count < 0 || count > BOTS_MOST)
		{
			ui_play_audio_feedback_sound(4);
			return TRUE;
		}
		bots_globals.custom_count = count;
		ui_play_audio_feedback_sound(1);
		return TRUE;
	}
	return FALSE;
}

/* the lobby's label, in its countdown bar on every machine: "Bots: Suggested
(6)", with the host's buttons on the host's ("Y: Bots ...") */
void bots_render(
	void)
{
	struct network_game_client *client = global_network_game_client_get();
	struct network_game *game;
	boolean host = global_network_game_server_get() != NULL;
	real_argb_color color = { 1.0f, 0.156863f, 0.588235f, 1.0f };
	rectangle2d bounds;
	char text[64];
	wchar_t wide[64];
	short mode;
	short difficulty;
	short bots = 0;
	long index;
	long font;

	if (!client || game_engine || network_game_client_get_state(client, NULL) != BOTS_CLIENT_STATE_PREGAME ||
		network_game_is_splitscreen_local() || !ui_widget_lobby_showing())
	{
		return;
	}
#if defined(HALO_XBOX_TARGET)
	if (map_share_status_showing())
		return;
#endif
#if defined(OXBOX_SHOWCASE)
	/* (not over the showcase screensaver's black: showcase.c) */
	{
		extern boolean showcase_active(void);

		if (showcase_active())
			return;
	}
#endif
	game = network_game_client_get_game(client);
	if ((font = tag_loaded('font', "ui\\large_ui")) == NONE)
		return;
#if defined(HALO_XBOX_TARGET)
	/* (a co-op lobby: its lock, not bots) */
	if (bots_coop_lobby(NULL))
	{
		boolean locked = TEST_FLAG(game->cooperative_flags, _network_game_locked_bit);

		if (!host && !locked)
			return;
#if defined(OXBOX_NET_P2P)
		/* (v1.329: who may join, and the lock's button; online or system link isn't a choice any more) */
		halo_linux_snprintf(text, sizeof(text), "%s", !host ? "Lobby locked" :
			locked ? "Locked  Y: Unlock" : "Anyone can join  Y: Lock");
#else
		halo_linux_snprintf(text, sizeof(text), "%s", !host ? "Lobby Locked" : locked ? "Locked  Y: Unlock" : "Y: Lock Lobby");
#endif
		goto draw;
	}
#endif
	mode = host ? bots_globals.mode : (short)((NETWORK_GAME_BOT_MODE(game) & 0xFF) - 1);
	difficulty = host ? bots_globals.difficulty : (short)((NETWORK_GAME_BOT_MODE(game) >> 8) & 0xFF);
	if (difficulty < 0 || difficulty >= NUMBER_OF_BOTS_DIFFICULTIES)
		difficulty = _bots_difficulty_normal;
	if (mode < 0 || mode >= NUMBER_OF_BOTS_MODES || (!host && mode == _bots_mode_off))
		return;
	for (index = 0; index < BOTS_PLAYERS; index++)
	{
		struct network_player *player = &game->players[index];

		/* (a dedicated server's bot is the one player of a machine index no machine has, which only the host knows
		for a bot: here, a player whose machine the game has no record of) */
		if (network_player_is_bot(player) || (!host && network_player_is_valid(player) &&
			player->machine_index >= 0 && player->machine_index < HALO_PORT_MAXIMUM_NETWORK_MACHINES &&
			game->machines[player->machine_index].machine_index != player->machine_index))
		{
			bots++;
		}
	}
	if (mode == _bots_mode_off)
		halo_linux_snprintf(text, sizeof(text), "Y: Bots Off");
	else if (host && mode == _bots_mode_custom)
		halo_linux_snprintf(text, sizeof(text), "Y: Custom %d LT/RT  %s", (int)bots_globals.custom_count,
			bots_skills[difficulty].name);
	else
		halo_linux_snprintf(text, sizeof(text), host ? "Y: Bots %s (%d)  %s" : "Bots: %s (%d)  %s", bots_mode_names[mode],
			(int)bots, bots_skills[difficulty].name);
#if defined(HALO_XBOX_TARGET)
draw:
#endif
	for (index = 0; text[index] && index < (long)NUMBEROF(wide) - 1; index++)
		wide[index] = (wchar_t)(unsigned char)text[index];
	wide[index] = 0;
	draw_string_set_draw_mode(font, NONE, 1, 0, &color);
	draw_string_set_tab_stops(NULL, 0);
	bounds.y0 = 82;
	bounds.x0 = 250;
	bounds.y1 = 106;
	bounds.x1 = 565;
	rasterizer_draw_unicode_string(&bounds, NULL, NULL, 0, wide);
}
