/*
HMP_CARRY.C (oxbox, v1.143)

The player's state carried across a campaign map switch, for Halo Map Porter's split levels: HMP cuts a level too big
for the Xbox into pieces at its BSP switches, each piece its own map, each ending with (map_name "+folder/next").

- Recorded (hmp_carry_record, from main.c's main_change_map_name) when a game's script switches maps (not a game
  started from the main menu), before the old map unloads: each local player with a living body: the weapons held
  (tag path, both magazines' rounds loaded and in reserve, an energy weapon's age and heat, the slot, the one in
  hand), the grenade counts, body and shield vitality, and the vehicle they're in (tag path, the seat's label, its
  vitality). In memory only (allocated while there's something carried), cleared when a game starts from the main
  menu, at Restart mission and back at the main menu (hmp_carry_clear).
- Given (hmp_carry_spawned, from players.c's player spawn) at each local player's first spawn after the switch, when
  the starting profile that spawn uses is named "hmp_carry": the recorded weapons, grenades and vitality in place of
  the profile's, and the vehicle made at the spawn point facing the spawn's way, the player put in the same seat (by
  label; else any seat they can use). Two players carried in one vehicle share the one made for the first. A tag the
  new map doesn't have is left out. The first spawn uses the player's record up either way, so a later respawn (or a
  later piece) gets the profile as normal; a checkpoint revert restores its save, which holds what was given.
- Split-screen co-op: the same per local player.
- Network co-op (v1.144): the host's script's map_name doesn't switch maps there as in a local game: it's asked here
  (hmp_carry_coop_switch_ask, from main.c's main_set_map_name) and done from the main loop (hmp_carry_coop_update):
  every player's state recorded on the host (whose units are everyone's), each keyed by their console and controller,
  then the round ended for everyone and the piece set as the next map, as when a co-op level is won
  (network_game_server_port_cooperative_switch), and started by itself once every console has it (a console without
  it downloads it from the host first, as in a lobby). The record lives through the lobby (hmp_carry_menu) and is given
  at each player's first spawn in that piece, by the host, whose units the clients take. A player who wasn't in the
  last piece (joined since) has no record: the profile's contents.
- The record names the map it's for: given only there (a game started some other way meanwhile gets the profile),
  and freed once every recorded player has had their first spawn.
*/

#if defined(HALO_XBOX_TARGET)

#include "cseries.h"
#include "game/game.h"
#include "game/game_engine.h"
#include "game/players.h"
#include "items/weapons.h"
#include "items/weapon_definitions.h"
#include "math/real_math.h"
#include "objects/objects.h"
#include "objects/object_types.h"
#include "scenario/scenario.h"
#include "scenario/scenario_definitions.h"
#include "units/units.h"
#include "units/unit_definitions.h"
#include "units/vehicle_definitions.h"
#include "main/main.h"
#include "memory/data.h"
#include "networking/network_connection.h"
#include "networking/network_game_globals.h"
#include "networking/network_game_manager.h"

#include <stdlib.h>
#include <string.h>

void platform_log(char const *format, ...);

#define CARRY_PROFILE_NAME "hmp_carry"
#define CARRY_PATH 128
#define CARRY_PLAYERS 16                    /* (a network co-op game's most; split screen has 4) */

struct carry_weapon
{
	char tag[CARRY_PATH];
	short slot;
	short rounds_loaded[2], rounds_total[2];
	real age, heat;
};

struct carry_player
{
	boolean present;
	short machine_index, controller_index;  /* (its key: a network game's console and controller; split screen's
	                                           local player index as the controller) */
	short weapon_count, in_hand;            /* (in_hand: an index in weapons, NONE) */
	struct carry_weapon weapons[MAXIMUM_WEAPONS_PER_UNIT];
	char grenades[MAXIMUM_UNIT_GRENADE_TYPES];
	real body, shield;
	char vehicle[CARRY_PATH];               /* (empty: on foot) */
	char seat[TAG_STRING_LENGTH + 1];
	long old_vehicle;                       /* (the vehicle's index in the old map: co-op players in one share it) */
	real vehicle_body, vehicle_shield;
};

static struct
{
	boolean network;                        /* (a network co-op host's record: kept through the lobby) */
	char target[256];                       /* (the map it's for) */
	struct carry_player players[CARRY_PLAYERS];
	long made_for_old[CARRY_PLAYERS], made[CARRY_PLAYERS];   /* (the vehicles made, by their old index) */
} *carry;

static void carry_globals_clear(void);
static void carry_globals_record(char const *target, boolean keep_only);
static void carry_stats_clear(void);

/* the players' record only (a new one replacing it) */
static void carry_players_clear(void)
{
	if (carry)
	{
		free(carry);
		carry = NULL;
	}
}

void hmp_carry_clear(void)
{
	carry_globals_clear();
	carry_stats_clear();
	if (carry)
	{
		free(carry);
		carry = NULL;
	}
}

static void carry_tag_name(long tag_index, char *out)
{
	char const *name = tag_index != NONE ? tag_get_name(tag_index) : NULL;
	csstrncpy(out, name ? name : "", CARRY_PATH - 1);
	out[CARRY_PATH - 1] = 0;
}

static void carry_record_player(struct carry_player *p, struct unit_datum *unit, short machine_index,
	short controller_index)
{
	short slot;
	p->present = TRUE;
	p->machine_index = machine_index;
	p->controller_index = controller_index;
	p->in_hand = NONE;
	for (slot = 0; slot < MAXIMUM_WEAPONS_PER_UNIT; slot++)
	{
		long weapon_index = unit->unit.weapon_object_indices[slot];
		struct carry_weapon *w = &p->weapons[p->weapon_count];
		struct weapon_datum *weapon;
		short m;
		if (weapon_index == NONE || !object_try_and_get_and_verify_type(weapon_index, _object_mask_weapon))
			continue;
		weapon = weapon_get(weapon_index);
		carry_tag_name(weapon->definition_index, w->tag);
		w->slot = slot;
		for (m = 0; m < 2; m++)
		{
			w->rounds_loaded[m] = weapon->weapon.magazines[m].rounds_loaded;
			w->rounds_total[m] = weapon->weapon.magazines[m].rounds_total;
		}
		w->age = weapon->weapon.age;
		w->heat = weapon->weapon.heat;
		if (slot == unit->unit.current_weapon_index)
			p->in_hand = p->weapon_count;
		p->weapon_count++;
	}
	{
		short type;

		for (type = 0; type < MAXIMUM_UNIT_GRENADE_TYPES; type++)
			p->grenades[type] = *unit_grenade_count_at(unit, type);
	}
	p->body = unit->object.body_vitality;
	p->shield = unit->object.shield_vitality;
	p->old_vehicle = NONE;
	if (unit->object.parent_object_index != NONE &&
		object_try_and_get_and_verify_type(unit->object.parent_object_index, _object_mask_vehicle))
	{
		struct unit_datum *vehicle = unit_get(unit->object.parent_object_index);
		struct unit_definition *definition = unit_definition_get(vehicle->definition_index);
		carry_tag_name(vehicle->definition_index, p->vehicle);
		if (unit->unit.parent_seat_index >= 0 && unit->unit.parent_seat_index < definition->unit.seats.count)
			csstrncpy(p->seat, TAG_BLOCK_GET_ELEMENT(&definition->unit.seats, unit->unit.parent_seat_index,
				struct unit_seat)->label, TAG_STRING_LENGTH);
		p->old_vehicle = unit->object.parent_object_index;
		p->vehicle_body = vehicle->object.body_vitality;
		p->vehicle_shield = vehicle->object.shield_vitality;
	}
	platform_log("hmp carry: player (console %d, controller %d): %d weapons (%d in hand), %s%s",
		(int)machine_index, (int)controller_index, (int)p->weapon_count, (int)p->in_hand, p->vehicle[0] ? "in " : "on foot",
		p->vehicle);
}

/* a new record for target; FALSE when there's no memory for it (malloc: in the game's code it's the game's own
allocator, as free is; calloc isn't) */
static boolean carry_new(char const *target, boolean network)
{
	short k;
	carry_players_clear();
	if (!(carry = malloc(sizeof(*carry))))
		return FALSE;
	csmemset(carry, 0, sizeof(*carry));
	carry->network = network;
	csstrncpy(carry->target, target ? target : "", sizeof(carry->target) - 1);
	for (k = 0; k < CARRY_PLAYERS; k++)
		carry->made[k] = carry->made_for_old[k] = NONE;
	return TRUE;
}

static boolean carry_unit_alive(long unit_index)
{
	return unit_index != NONE && !TEST_FLAG(unit_get(unit_index)->object.damage_flags, _object_dead_bit);
}

/* a local game's script switching to target (main.c's main_change_map_name): each local player */
void hmp_carry_record(char const *target)
{
	short local_player_index, recorded = 0;
	carry_globals_record(target, FALSE);
	if (game_engine_running() || !carry_new(target, FALSE))
		return;
	for (local_player_index = 0; local_player_index < MAXIMUM_NUMBER_OF_LOCAL_PLAYERS; local_player_index++)
	{
		long player_index = local_player_get_player_index(local_player_index);
		if (player_index == NONE || !carry_unit_alive(player_get(player_index)->unit_index))
			continue;
		carry_record_player(&carry->players[recorded++], unit_get(player_get(player_index)->unit_index), NONE,
			local_player_index);
	}
	if (!recorded)
		carry_players_clear();
}

/* a network co-op host's: every player, by console and controller */
static void carry_record_network(char const *target)
{
	struct data_iterator iterator;
	struct player_datum *player;
	short recorded = 0;
	if (!carry_new(target, TRUE))
		return;
	data_iterator_new(&iterator, player_data);
	while ((player = data_iterator_next(&iterator)) != NULL && recorded < CARRY_PLAYERS)
	{
		if (!carry_unit_alive(player->unit_index))
			continue;
		carry_record_player(&carry->players[recorded++], unit_get(player->unit_index),
			(short)player->network_player_data.machine_index, (short)player->network_player_data.controller_index);
	}
	if (!recorded)
		carry_players_clear();
}

/* back at the main menu: nothing carried past it, but a network co-op host's record goes through the lobby (its
round ends there, and the next piece starts from it) */
void hmp_carry_menu(void)
{
	carry_globals_clear();
	if (carry && carry->network && global_network_game_server_get())
		return;
	hmp_carry_clear();
}

/* Restart mission, or a death with no checkpoint to go back to (main.c's main_reset_map_private): the piece starts
with its profile, but keep_ globals keep their values and the players' counts go back to the map's start */
void hmp_carry_reset(void)
{
	void carry_stats_back(boolean to_checkpoint);

	carry_players_clear();
	carry_globals_record(main_get_map_name(), TRUE);
	carry_stats_back(FALSE);
}

/* ---- network co-op: the host's script's map_name (main.c), done from the main loop ---- */

static char coop_switch_target[256];
static boolean coop_switch_pending;

void hmp_carry_coop_switch_ask(char const *map_name)
{
	csstrncpy(coop_switch_target, map_name, sizeof(coop_switch_target) - 1);
	coop_switch_target[sizeof(coop_switch_target) - 1] = 0;
	coop_switch_pending = TRUE;
}

void hmp_carry_coop_update(void)
{
	void network_game_server_port_cooperative_switch(char const *next_map);
#if defined(OXBOX_COOP_TEST)
	{
		void hmp_carry_coop_test(void);
		hmp_carry_coop_test();
	}
#endif
#if defined(OXBOX_CARRY_TEST)
	{
		void hmp_carry_globals_test(void);
		void hmp_stats_test(void);
		hmp_carry_globals_test();
		hmp_stats_test();
	}
#endif
	if (!coop_switch_pending)
		return;
	coop_switch_pending = FALSE;
	if (!global_network_game_server_get() || !game_in_progress())
		return;
	platform_log("co-op: the host's script switches every console to %s", coop_switch_target);
	carry_record_network(coop_switch_target);
	network_game_server_port_cooperative_switch(coop_switch_target);
}

/* the carried vehicle for this player: made at the spawn (or the one made for a co-op player in it already) */
static long carry_vehicle(struct carry_player const *p, real_point3d const *position, real facing)
{
	struct object_placement_data placement;
	long definition_index = tag_loaded(VEHICLE_DEFINITION_TAG, p->vehicle), vehicle_index;
	short k;
	for (k = 0; k < CARRY_PLAYERS; k++)
		if (carry->made[k] != NONE && carry->made_for_old[k] == p->old_vehicle && p->old_vehicle != NONE)
			return carry->made[k];
	if (definition_index == NONE)
	{
		platform_log("hmp carry: the vehicle %s isn't in this map: left out", p->vehicle);
		return NONE;
	}
	object_placement_data_new(&placement, definition_index, NONE);
	placement.position = *position;
	vector3d_from_angle(&placement.forward, facing);
	placement.up = *global_up3d;
	vehicle_index = object_new(&placement);
	if (vehicle_index == NONE)
		return NONE;
	if (!object_try_and_get_and_verify_type(vehicle_index, _object_mask_vehicle))
	{
		object_delete(vehicle_index);
		return NONE;
	}
	object_get(vehicle_index)->object.body_vitality = p->vehicle_body;
	object_get(vehicle_index)->object.shield_vitality = p->vehicle_shield;
	for (k = 0; k < CARRY_PLAYERS && carry->made[k] != NONE; k++)
		;
	if (k < CARRY_PLAYERS)
	{
		carry->made[k] = vehicle_index;
		carry->made_for_old[k] = p->old_vehicle;
	}
	return vehicle_index;
}

boolean hmp_carry_spawned(long player_index, short local_player_index, long unit_index, real_point3d const *position,
	real facing, char const *profile_name)
{
	struct carry_player p;
	struct unit_datum *unit;
	struct network_game *game = carry && carry->network ? network_game_get_game() : NULL;
	char const *map = carry && carry->network ? (game ? game->map.name : "") : main_get_map_name();
	short k, hand_slot = NONE, machine_index = NONE, controller_index = local_player_index, left = 0;
	if (!carry)
		return FALSE;
	/* (a record for another map than this: a game started some other way since) */
	if (_stricmp(map, carry->target))
	{
		platform_log("hmp carry: the record is for %s, not %s: dropped", carry->target, map);
		hmp_carry_clear();
		return FALSE;
	}
	if (carry->network)
	{
		struct player_datum *player = player_get(player_index);
		machine_index = (short)player->network_player_data.machine_index;
		controller_index = (short)player->network_player_data.controller_index;
	}
	for (k = 0; k < CARRY_PLAYERS && !(carry->players[k].present && carry->players[k].machine_index == machine_index &&
		carry->players[k].controller_index == controller_index); k++)
		;
	if (k == CARRY_PLAYERS)
		return FALSE;
	/* (the first spawn uses the record up, whatever its profile) */
	p = carry->players[k];
	carry->players[k].present = FALSE;
	for (k = 0; k < CARRY_PLAYERS; k++)
		left += carry->players[k].present;
#if defined(OXBOX_COOP_TEST)
	/* (the test: Bungie's levels' starting profiles count as hmp_carry) */
	if (unit_index == NONE)
#else
	if (!profile_name || _strnicmp(profile_name, CARRY_PROFILE_NAME, 32) || unit_index == NONE)
#endif
	{
		if (!left)
			hmp_carry_clear();
		return FALSE;
	}
	unit = unit_get(unit_index);
	unit_delete_all_weapons(unit_index);
	for (k = 0; k < p.weapon_count; k++)
	{
		struct carry_weapon const *w = &p.weapons[k];
		struct object_placement_data placement;
		long definition_index = tag_loaded(WEAPON_DEFINITION_TAG, w->tag), weapon_index;
		short m, slot;
		if (definition_index == NONE)
		{
			platform_log("hmp carry: the weapon %s isn't in this map: left out", w->tag);
			continue;
		}
		object_placement_data_new(&placement, definition_index, unit_index);
		weapon_index = object_new(&placement);
		if (weapon_index == NONE)
			continue;
		if (!object_try_and_get_and_verify_type(weapon_index, _object_mask_weapon))
		{
			object_delete(weapon_index);
			continue;
		}
		for (m = 0; m < 2; m++)
		{
			weapon_get(weapon_index)->weapon.magazines[m].rounds_loaded = w->rounds_loaded[m];
			weapon_get(weapon_index)->weapon.magazines[m].rounds_total = w->rounds_total[m];
		}
		weapon_get(weapon_index)->weapon.age = w->age;
		weapon_get(weapon_index)->weapon.heat = w->heat;
		if (!unit_add_weapon_to_inventory(unit_index, weapon_index, _unit_add_weapon_normal))
		{
			object_delete(weapon_index);
			continue;
		}
		for (slot = 0; slot < MAXIMUM_WEAPONS_PER_UNIT; slot++)
			if (unit->unit.weapon_object_indices[slot] == weapon_index && k == p.in_hand)
				hand_slot = slot;
	}
	{
		short type;

		/* (the types the new map has: MCC's maps up to four) */
		for (type = 0; type < MAXIMUM_UNIT_GRENADE_TYPES; type++)
			*unit_grenade_count_at(unit, type) = type < unit_grenade_types() ? p.grenades[type] : 0;
	}
	unit->object.body_vitality = p.body;
	unit->object.shield_vitality = p.shield;
	if (p.vehicle[0])
	{
		long vehicle_index = carry_vehicle(&p, position, facing);
		if (vehicle_index != NONE)
		{
			struct unit_definition *definition = unit_definition_get(object_get(vehicle_index)->definition_index);
			if (p.seat[0])
				unit_scripting_enter_vehicle(unit_index, vehicle_index, p.seat);
			/* (the seat isn't there, or is taken: any it can use) */
			for (k = 0; k < definition->unit.seats.count && unit_get(unit_index)->object.parent_object_index == NONE; k++)
				unit_scripting_enter_vehicle(unit_index, vehicle_index,
					TAG_BLOCK_GET_ELEMENT(&definition->unit.seats, k, struct unit_seat)->label);
		}
	}
	/* (the weapon in hand last: entering a seat chooses one) */
	if (hand_slot != NONE)
	{
		player_control_set_desired_weapon(unit_index, hand_slot);
		unit_get(unit_index)->unit.desired_weapon_index = hand_slot;
	}
	platform_log("hmp carry: console %d controller %d given %d weapons%s%s",
		(int)machine_index, (int)controller_index, (int)p.weapon_count, p.vehicle[0] ? ", in " : "", p.vehicle);
	/* (every record given: the memory back; a later vehicle share has nobody left to share it) */
	if (!left)
		hmp_carry_clear();
	return TRUE;
}

#endif


#if defined(HALO_XBOX_TARGET) && defined(OXBOX_COOP_TEST)
/* (the test build: the host's lobby made co-op on b30; 20 s into the game every player's state set and the map switched
as a piece's script does; 15 s into the next round every player's state reported) */
void hmp_carry_coop_test(void)
{
	extern boolean ui_widget_port_cooperative_level_choose(char const *map_name, short difficulty);
	extern boolean network_game_server_playing(struct network_game_server *server);
	extern boolean network_game_server_game_is_loading(struct network_game_server *server);
	static int stage = 1;                   /* (network_test.c sets up the co-op game: debug.network_test) */
	static unsigned long since;
	struct data_iterator iterator;
	struct player_datum *player;
	unsigned long now = GetTickCount();
	if (!global_network_game_server_get())
		return;
	/* (v1.259 lab: debug.coop_test_revert = N: the host reverts N s into the level, once; every player datum said
	then and 15 s later) */
	{
		static boolean reverted;
		static unsigned long report_at;
		char const *config_string(char const *key);
		void main_revert_map(void);
		long game_time_get(void);
		char const *text = config_string("debug.coop_test_revert");
		long seconds = 0;
		int pass;

		while (text && *text >= '0' && *text <= '9')
			seconds = seconds * 10 + *text++ - '0';
		for (pass = 0; pass < 2; pass++)
		{
			boolean revert_now = pass == 0 && seconds && !reverted &&
				network_game_server_playing(global_network_game_server_get()) && game_time_get() >= seconds * 30;

			if (!(revert_now || (pass == 1 && report_at && now >= report_at)))
				continue;
			data_iterator_new(&iterator, player_data);
			while ((player = data_iterator_next(&iterator)) != NULL)
				platform_log("co-op test: %s: player %d (console %d): quit %d, unit %08lx", pass ? "15 s after the revert" :
					"before the revert", (int)DATUM_INDEX_TO_ABSOLUTE_INDEX(iterator.datum_index), (int)player->network_player_data.machine_index,
					(int)player->quit_out_of_game, (unsigned long)player->unit_index);
			if (revert_now)
			{
				platform_log("co-op test: reverting");
				main_revert_map();
				reverted = TRUE;
				report_at = now + 15000;
			}
			else
				report_at = 0;
		}
	}
	if (stage == 0 && !network_game_server_playing(global_network_game_server_get()) &&
		!network_game_server_game_is_loading(global_network_game_server_get()))
	{
		static unsigned long lobby_since;
		if (!lobby_since)
			lobby_since = now;
		if (now - lobby_since > 45000 && ui_widget_port_cooperative_level_choose("levels\\b30\\b30", 1))
		{
			platform_log("co-op test: the lobby is co-op on b30");
			stage = 1;
		}
		return;
	}
	if ((stage == 1 || stage == 3) && network_game_server_playing(global_network_game_server_get()) && !since)
		since = now;
	/* (a revert test stays on its level) */
	{
		char const *config_string(char const *key);
		char const *revert = config_string("debug.coop_test_revert");

		if (revert && revert[0] >= '1' && revert[0] <= '9')
			return;
	}
	if (stage == 1 && since && now - since > 100000)
	{
		data_iterator_new(&iterator, player_data);
		while ((player = data_iterator_next(&iterator)) != NULL)
			if (player->unit_index != NONE)
			{
				struct unit_datum *unit = unit_get(player->unit_index);
				unit->unit.grenade_counts[0] = (char)(2 + player->network_player_data.machine_index);
				unit->unit.grenade_counts[1] = 1;
				unit->object.body_vitality = 0.5f + 0.1f * player->network_player_data.machine_index;
			}
		platform_log("co-op test: every player's state set (grenades 2+console/1, body 0.5+0.1 x console): switching");
		{
			void main_set_map_name(char const *map_name);
			void main_won_map(void);
			char const *config_string(char const *key);
			char const *to = config_string("debug.coop_test_switch");
			char const *win = config_string("debug.coop_test_win");

			/* (v1.250: debug.coop_test_win = 1: the level won instead, as its last script does) */
			if (win && (win[0] == '1' || win[0] == '2'))
			{
				platform_log("co-op test: the level won");
				main_won_map();
				stage = 3;
				since = 0;
				return;
			}

			/* (opence.ini debug.coop_test_switch: another map, a folder map the client lacks, say) */
			main_set_map_name(to && to[0] ? to : "levels\\a30\\a30");
		}
		stage = 3;
		since = 0;
		return;
	}
	if (stage == 3 && !since)
	{
		/* (between the rounds: what the precache is doing, every 10 s) */
		static unsigned long said;
		extern boolean cache_files_precache_in_progress(void);
		extern short cache_files_precache_map_status(real *progress);
		extern boolean cache_files_precache_map_loaded(char const *map_name);
		extern char *main_get_multiplayer_map_name(void);
		if (now - said > 10000)
		{
			real progress = 0.0f;
			boolean busy = cache_files_precache_in_progress();
			short status = busy ? cache_files_precache_map_status(&progress) : -1;
			said = now;
			platform_log("co-op test: between rounds: multiplayer map %s (loaded %d), precache %s (status %d, %.2f)",
				main_get_multiplayer_map_name(), (int)cache_files_precache_map_loaded(main_get_multiplayer_map_name()),
				busy ? "busy" : "idle", (int)status, progress);
		}
	}
	if (stage == 3 && since && now - since > 60000)
	{
		/* (v1.259 lab: debug.coop_test_win = 2: every level won, 100 s in) */
		{
			char const *config_string(char const *key);
			char const *again = config_string("debug.coop_test_win");

			if (again && again[0] == '2')
			{
				platform_log("co-op test: the next level to win");
				stage = 1;
				since = 0;
				return;
			}
		}
		stage = 4;
		data_iterator_new(&iterator, player_data);
		while ((player = data_iterator_next(&iterator)) != NULL)
			if (player->unit_index != NONE)
			{
				struct unit_datum *unit = unit_get(player->unit_index);
				platform_log("co-op test: console %d's player now: grenades %d/%d, body %.2f, %d weapons",
					(int)player->network_player_data.machine_index, (int)unit->unit.grenade_counts[0],
					(int)unit->unit.grenade_counts[1], unit->object.body_vitality,
					(int)(unit->unit.weapon_object_indices[0] != NONE) + (int)(unit->unit.weapon_object_indices[1] != NONE));
			}
	}
}

#endif

#if defined(HALO_XBOX_TARGET)
/* ---- v1.163 (Halo Map Porter's Boxfight, a test: rooms each a folder map, linked by map_name): a map's script
globals named carry_... carried to the next map a local game's script switches to. Recorded with the players
(hmp_carry_record), whether or not anyone is alive; given right after the new map's globals take their starting
values and before any of its scripts runs (hs_runtime.c's hs_runtime_initialize_for_new_map), matched by name and
type: booleans, reals, shorts and longs only (a string or an object points into the old map). In memory only while
a switch is under way; cleared with the players' record (Restart mission, a game from the main menu, the main
menu). A checkpoint in the new map saves the given values as it does any global's ---- */

#include "hs/hs.h"
#include "hs/hs_scenario_definitions.h"

#define CARRY_GLOBAL_PREFIX "carry_"
#define KEEP_GLOBAL_PREFIX "keep_"          /* (v1.167: also kept through a checkpoint revert or a restart) */
#define CARRY_GLOBALS 32

long hs_runtime_map_global_get(short global_index);
void hs_runtime_map_global_set(short global_index, long value);

static struct
{
	char target[256];
	short count;
	struct
	{
		char name[32];
		short type;
		long value;
	} globals[CARRY_GLOBALS];
} *carry_globals;

static void carry_globals_clear(void)
{
	if (carry_globals)
	{
		free(carry_globals);
		carry_globals = NULL;
	}
}

static boolean carry_global_carried(struct hs_global const *global, boolean keep_only)
{
	return ((!keep_only && !_strnicmp(global->name, CARRY_GLOBAL_PREFIX, sizeof(CARRY_GLOBAL_PREFIX) - 1)) ||
			!_strnicmp(global->name, KEEP_GLOBAL_PREFIX, sizeof(KEEP_GLOBAL_PREFIX) - 1)) &&
		(global->type == _hs_type_boolean || global->type == _hs_type_real ||
			global->type == _hs_type_short_integer || global->type == _hs_type_long_integer);
}

static void carry_globals_record(char const *target, boolean keep_only)
{
	struct scenario *scenario;
	short index;

	carry_globals_clear();
	if (global_scenario_index == NONE)
		return;
	scenario = global_scenario_get();
	for (index = 0; index < scenario->hs_globals.count; index++)
	{
		struct hs_global const *global = TAG_BLOCK_GET_ELEMENT(&scenario->hs_globals, index, struct hs_global);

		if (!carry_global_carried(global, keep_only))
			continue;
		if (!carry_globals)
		{
			if (!(carry_globals = malloc(sizeof(*carry_globals))))
				return;
			csmemset(carry_globals, 0, sizeof(*carry_globals));
			csstrncpy(carry_globals->target, target ? target : "", sizeof(carry_globals->target) - 1);
		}
		if (carry_globals->count >= CARRY_GLOBALS)
		{
			platform_log("hmp carry: over %d globals: %.32s on dropped", CARRY_GLOBALS,
				global->name);
			break;
		}
		csstrncpy(carry_globals->globals[carry_globals->count].name, global->name, 31);
		carry_globals->globals[carry_globals->count].type = global->type;
		carry_globals->globals[carry_globals->count].value = hs_runtime_map_global_get(index);
		carry_globals->count++;
	}
}

static void carry_globals_give(void)
{
	struct scenario *scenario;
	short index, k, given = 0;

	if (!carry_globals)
		return;
	if (global_scenario_index == NONE || _stricmp(main_get_map_name(), carry_globals->target))
	{
		platform_log("hmp carry: the carry_ globals are for %s, not %s: dropped", carry_globals->target,
			main_get_map_name());
		carry_globals_clear();
		return;
	}
	scenario = global_scenario_get();
	for (index = 0; index < scenario->hs_globals.count; index++)
	{
		struct hs_global const *global = TAG_BLOCK_GET_ELEMENT(&scenario->hs_globals, index, struct hs_global);

		if (!carry_global_carried(global, FALSE))
			continue;
		for (k = 0; k < carry_globals->count; k++)
		{
			if (carry_globals->globals[k].type == global->type &&
				!_strnicmp(carry_globals->globals[k].name, global->name, 31))
			{
				hs_runtime_map_global_set(index, carry_globals->globals[k].value);
				given++;
				break;
			}
		}
	}
	platform_log("hmp carry: %d of %d carry_ globals given to %s", (int)given, (int)carry_globals->count,
		carry_globals->target);
	carry_globals_clear();
}

/* a map's start, or its restart (hs_runtime.c's hs_runtime_initialize_for_new_map): the globals carried or kept
given, and the players' counts marked as the map's start */
void hmp_carry_globals_apply(void)
{
	void carry_stats_mark_start(void);

	carry_globals_give();
	carry_stats_mark_start();
}

/* a checkpoint revert (game_state.c's game_state_revert): keep_ globals recorded before the saved game is read, and
given back after it's read (then the players' kills and headshots go back to the checkpoint's, as the enemies do;
their deaths don't) */
void hmp_carry_revert(boolean read)
{
	void carry_stats_back(boolean to_checkpoint);

	if (!read)
	{
		carry_globals_record(main_get_map_name(), TRUE);
		return;
	}
	carry_globals_give();
	carry_stats_back(TRUE);
}

/* ---- v1.167 (Boxfight's end-of-run stats): each player's kills, headshots and deaths in a campaign game, for
scripts (hs.c's player_kills, player_deaths, player_headshots; by the player's index). Counted here,
not in the game state (whose layout saved games keep): a kill is an enemy biped a player's damage killed (a headshot
when the head took a shot that can kill outright: damage.c), a death a player's body dying (units.c). Kept through
map switches like keep_ globals; a checkpoint revert takes kills and headshots back to the checkpoint's and a
restart to the map's start (the enemies come back), never deaths. Cleared with the players' record (a game from the
main menu, the main menu). Not counted in multiplayer ---- */

#include "game/game_allegiance.h"

#define STATS_PLAYERS 16

struct carry_stats
{
	short kills, headshots, deaths;
};
static struct
{
	struct carry_stats now[STATS_PLAYERS], checkpoint[STATS_PLAYERS], start[STATS_PLAYERS];
} stats;

static void carry_stats_clear(void)
{
	csmemset(&stats, 0, sizeof(stats));
}

/* (game_state.c's game_state_save, once it's saved) */
void hmp_carry_checkpoint_saved(void)
{
	csmemcpy(stats.checkpoint, stats.now, sizeof(stats.now));
}

void carry_stats_mark_start(void)
{
	hmp_carry_checkpoint_saved();
	csmemcpy(stats.start, stats.now, sizeof(stats.now));
}

void carry_stats_back(boolean to_checkpoint)
{
	struct carry_stats const *mark = to_checkpoint ? stats.checkpoint : stats.start;
	short k;

	for (k = 0; k < STATS_PLAYERS; k++)
	{
		stats.now[k].kills = mark[k].kills;
		stats.now[k].headshots = mark[k].headshots;
	}
	if (!to_checkpoint)
		hmp_carry_checkpoint_saved();
}

/* an object's body killed by a damage (damage.c), whose owner was a player */
void hmp_carry_kill(long object_index, long player_index, short team_index, boolean headshot)
{
	struct object_datum *object;
	long slot = DATUM_INDEX_TO_ABSOLUTE_INDEX(player_index);

	if (player_index == NONE || slot >= STATS_PLAYERS || game_engine_running())
		return;
	object = object_get(object_index);
	if (object->object.type != _object_type_biped || !game_team_is_enemy(team_index, object->object.owner_team_index))
		return;
	stats.now[slot].kills++;
	stats.now[slot].headshots += headshot != FALSE;
}

/* a player's body died (units.c) */
void hmp_carry_died(long player_index)
{
	long slot = DATUM_INDEX_TO_ABSOLUTE_INDEX(player_index);

	if (player_index != NONE && slot < STATS_PLAYERS && !game_engine_running())
		stats.now[slot].deaths++;
}

/* hs.c: 0 kills, 1 deaths, 2 headshots, of player N (the game's player index: 0 is the first player, in a campaign
game as in (players)); 0 for one that's out of range */
short hmp_carry_count(short which, short player)
{
	if (player < 0 || player >= STATS_PLAYERS)
		return 0;
	return which == 0 ? stats.now[player].kills : which == 1 ? stats.now[player].deaths : stats.now[player].headshots;
}

#if defined(OXBOX_CARRY_TEST)
/* (lab only, v1.167: a local campaign game's counts, keep_ globals and numbered titles played through, each step
logged as "stats test:": two enemies killed by player 0's damage (the first with a shot to the head), a checkpoint,
two globals set (one of them keep_: the lab's b30 has global_delay_music renamed keep_delay_music_x in its file,
name and script alike), player 0 killed (the game goes back to the checkpoint by itself),
then a restart. The first title's text is made to start with %d and shown with the counts, as a script would) */
#include "objects/damage.h"
#include "objects/damage_resistances.h"
#include "objects/object_definitions.h"
#include "physics/collision_model_definitions.h"
#include "game/cheats.h"
#include "saved games/game_state.h"
#include <stdio.h>
#include <math.h>

boolean cinematic_title_lab_mark(char *name);

static void stats_test_damage(long victim, long player_index, boolean head)
{
	struct object_datum *object = object_get(victim);
	struct damage_data damage;
	long jpt = tag_loaded('jpt!', "weapons\\pistol\\bullet");
	short material = NONE;

	if (jpt == NONE)
		jpt = tag_loaded('jpt!', "weapons\\assault rifle\\bullet");
	if (jpt == NONE)
	{
		platform_log("stats test: no bullet damage in this map");
		return;
	}
	if (head)
	{
		long coll = object_definition_get(object->definition_index)->object.collision_model.index;

		if (coll != NONE)
		{
			struct collision_model const *model = collision_model_definition_get(coll);
			short k;

			for (k = 0; k < model->resistance.materials.count && material == NONE; k++)
			{
				if (TAG_BLOCK_GET_ELEMENT(&model->resistance.materials, k, struct damage_resistance_material)->flags & 1)
					material = k;
			}
		}
	}
	if (head)
		object_deplete_shield(victim);
	damage_data_new(&damage, jpt);
	damage.owner_player_index = player_index;
	damage.owner_object_index = player_index != NONE ? player_get(player_index)->unit_index : NONE;
	damage.owner_team_index = player_index != NONE ? object_get(damage.owner_object_index)->object.owner_team_index : NONE;
	damage.location = object->object.location;
	damage.origin = object->object.bounding_sphere_center;
	damage.epicenter = object->object.bounding_sphere_center;
	/* (level, from player 0 to it: a shot straight down leaves a unit no facing) */
	{
		real_point3d const *from = &object_get(player_get(local_player_get_player_index(0))->unit_index)->object.bounding_sphere_center;
		real i = object->object.bounding_sphere_center.x - from->x, j = object->object.bounding_sphere_center.y - from->y;
		real length = (real)sqrt(i * i + j * j);

		damage.direction.i = length > 0.01f ? i / length : 1.0f;
		damage.direction.j = length > 0.01f ? j / length : 0.0f;
		damage.direction.k = 0.0f;
	}
	damage.multiplier = head ? 1.0f : 1000.0f;   /* (scale weighs the damage's minimum against its range) */
	object_cause_damage(&damage, victim, NONE, NONE, material, NULL);
	platform_log("stats test: damaged biped %08lx (team %d, %s, damage %s) %s, head material %d: %s", victim,
		(int)object->object.owner_team_index, tag_get_name(object->definition_index), tag_get_name(jpt), player_index != NONE ? "as player 0" : "with no owner", (int)material,
		TEST_FLAG(object->object.damage_flags, _object_dead_bit) ? "dead" : "alive");
}

static long stats_test_enemy(long player_index, boolean unshielded)
{
	struct object_iterator iterator;
	struct object_datum *object;
	long unit_index = player_get(player_index)->unit_index;
	short team = object_get(unit_index)->object.owner_team_index;

	object_iterator_new(&iterator, _object_mask_biped, 0);
	while ((object = object_iterator_next(&iterator)) != NULL)
	{
		if (iterator.index != unit_index && !TEST_FLAG(object->object.damage_flags, _object_dead_bit) &&
			game_team_is_enemy(team, object->object.owner_team_index) &&
			(!unshielded || object->object.maximum_shield_vitality <= 0.0f))
		{
			return iterator.index;
		}
	}

	return NONE;
}

static void stats_test_log(char const *when, short keep, short plain)
{
	struct scenario *scenario = global_scenario_get();

	platform_log("stats test: %s: kills %d, headshots %d, deaths %d; %.32s = %ld, %.32s = %ld", when,
		(int)hmp_carry_count(0, 0), (int)hmp_carry_count(2, 0), (int)hmp_carry_count(1, 0),
		TAG_BLOCK_GET_ELEMENT(&scenario->hs_globals, keep, struct hs_global)->name, hs_runtime_map_global_get(keep),
		TAG_BLOCK_GET_ELEMENT(&scenario->hs_globals, plain, struct hs_global)->name, hs_runtime_map_global_get(plain));
}

static void stats_test_title(char const *count)
{
	static char name[TAG_STRING_LENGTH + 1];
	static boolean marked;
	char expression[160];

	if (!marked && !(marked = cinematic_title_lab_mark(name)))
	{
		platform_log("stats test: no title to show");
		return;
	}
	snprintf(expression, sizeof(expression), "(cinematic_set_title_number \"%s\" (%s 0))", name, count);
	platform_log("stats test: %s: %s", expression, hs_compile_and_evaluate(expression) ? "evaluated" : "FAILED");
}

void hmp_stats_test(void)
{
	static int stage;
	static unsigned long since;
	static short keep = NONE, plain = NONE;
	struct scenario *scenario;
	long player_index;
	unsigned long now = GetTickCount();
	static unsigned long const at[] = { 12000, 18000, 34000, 40000, 50000 };

	if (stage >= 5)
		return;
	if (!game_in_progress() || game_connection() != _game_connection_local || game_engine_running() ||
		global_scenario_index == NONE || global_scenario_get()->type != _scenario_type_solo)
	{
		if (!stage)
			since = 0;
		return;
	}
	if (!since)
		since = now;
	if (now - since < at[stage] || (player_index = local_player_get_player_index(0)) == NONE)
		return;
	scenario = global_scenario_get();
	switch (stage)
	{
	case 0:
	{
		short index;
		long enemy;

		for (index = 442; index <= 445; index++)
			platform_log("stats test: script function %d is %s", (int)index, hs_function_get(index)->name);
		for (index = 0; index < scenario->hs_globals.count && (keep == NONE || plain == NONE); index++)
		{
			struct hs_global *global = TAG_BLOCK_GET_ELEMENT(&scenario->hs_globals, index, struct hs_global);

			if (global->type != _hs_type_short_integer && global->type != _hs_type_long_integer)
				continue;
			if (!_strnicmp(global->name, KEEP_GLOBAL_PREFIX, sizeof(KEEP_GLOBAL_PREFIX) - 1))
			{
				if (keep == NONE)
					keep = index;
			}
			else if (plain == NONE)
			{
				plain = index;
			}
		}
		if (keep == NONE || plain == NONE)
		{
			platform_log("stats test: this map hasn't a short or long keep_ global and another");
			stage = 5;
			return;
		}
		stats_test_log("at the start", keep, plain);
		if ((enemy = stats_test_enemy(player_index, TRUE)) != NONE || (enemy = stats_test_enemy(player_index, FALSE)) != NONE)
			stats_test_damage(enemy, player_index, TRUE);
		else
			platform_log("stats test: no enemy biped alive");
		hs_runtime_map_global_set(keep, 5);
		hs_runtime_map_global_set(plain, 5);
		stats_test_log("one enemy killed, both globals 5", keep, plain);
		stats_test_title("player_kills");
		game_state_save();
		break;
	}
	case 1:
	{
		long enemy = stats_test_enemy(player_index, FALSE);

		if (enemy != NONE)
			stats_test_damage(enemy, player_index, FALSE);
		hs_runtime_map_global_set(keep, 7);
		hs_runtime_map_global_set(plain, 7);
		stats_test_log("after the checkpoint: another killed, both globals 7", keep, plain);
		cheat.deathless_player = FALSE;
		stats_test_damage(player_get(player_index)->unit_index, NONE, FALSE);
		stats_test_log("player 0 killed", keep, plain);
		break;
	}
	case 2:
		stats_test_log("after the revert (expect kills 1, headshots 1, deaths 1, keep_ 7, the other 5)", keep, plain);
		stats_test_title("player_deaths");
		break;
	case 3:
		stats_test_log("restarting", keep, plain);
		main_reset_map();
		break;
	case 4:
		stats_test_log("after the restart (expect kills 0, headshots 0, deaths 1, keep_ 7, the other its start)", keep, plain);
		stats_test_title("player_deaths");
		break;
	}
	stage++;
}

/* (lab only: on a local game's folder map +carrytest/..., 20 s in, the carry_ globals set to test values and the
map switched to itself by name, as a script's map_name does; 10 s into the next load, their values logged) */
void hmp_carry_globals_test(void)
{
	static int stage;
	static unsigned long since;
	struct scenario *scenario;
	short index;
	unsigned long now = GetTickCount();

	if (!game_in_progress() || game_connection() != _game_connection_local || _strnicmp(main_get_map_name(), "+carrytest/", 11))
	{
		since = 0;
		return;
	}
	if (!since)
		since = now;
	if (now - since < (stage == 0 ? 20000UL : 10000UL) || stage >= 2)
		return;
	scenario = global_scenario_get();
	for (index = 0; index < scenario->hs_globals.count; index++)
	{
		struct hs_global const *global = TAG_BLOCK_GET_ELEMENT(&scenario->hs_globals, index, struct hs_global);

		if (!carry_global_carried(global, FALSE))
			continue;
		if (stage == 0)
		{
			long value = global->type == _hs_type_boolean ? (long)!(boolean)hs_runtime_map_global_get(index) :
				global->type == _hs_type_short_integer ? 1234 : 987654;
			platform_log("carry test: %.32s (type %d) was %ld, set to %ld", global->name, (int)global->type,
				hs_runtime_map_global_get(index), value);
			hs_runtime_map_global_set(index, value);
		}
		else
		{
			platform_log("carry test: after the switch, %.32s = %ld", global->name, hs_runtime_map_global_get(index));
		}
	}
	if (stage == 0)
	{
		void main_set_map_name(char const *map_name);
		static char name[256];

		csstrncpy(name, main_get_map_name(), sizeof(name) - 1);
		platform_log("carry test: switching to %s", name);
		main_set_map_name(name);
	}
	stage++;
	since = 0;
}
#endif

#endif
