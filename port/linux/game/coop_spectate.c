/*
COOP_SPECTATE.C

Spectating in network co-op. A dead player watches a living teammate
until they respawn (players.c respawns them beside a teammate once it is
safe). The campaign's dead camera would watch the body; instead this
follows a teammate from behind, and A (jump on the keyboard) switches to
the next one. director.c and hud.c call in here.

It also draws the line telling players about the vote to skip a cutscene
(network_coop.c counts the votes).
*/

#include "cseries.h"
#include "camera/dead_camera.h"
#include "game/game.h"
#include "game/game_engine.h"
#include "game/players.h"
#include "bitmaps/bitmap_group.h"
#include "cache/texture_cache.h"
#include "input/input.h"
#include "interface/hud.h"
#include "interface/hud_definitions.h"
#include "interface/hud_draw.h"
#include "interface/hud_messaging.h"
#include "objects/objects.h"
#include "rasterizer/rasterizer.h"
#include "render/render.h"
#include "text/draw_string.h"
#include "text/font_group.h"
#include "text/unicode.h"
#include "units/units.h"
#include "units/bipeds.h"
#include "tag_files/tag_groups.h"
#include "text/text_group.h"

#include "coop_spectate.h"
#include "network_coop.h"

#include <math.h>

/* ---------- constants */

/* camera distance behind the unit, pitch (radians), and how much of the
turn toward the unit's facing it makes each frame */
#define SPECTATE_DISTANCE 3.5f
#define SPECTATE_PITCH -0.3f
#define SPECTATE_TURN 0.15f

/* a passenger (riding a Pelican) is watched from in front of them, above
and looking down, so the camera stays inside the vehicle; a wide view (the
observer allows up to 90 degrees) takes in all of them from that close */
#define SPECTATE_PASSENGER_DISTANCE 1.0f
#define SPECTATE_PASSENGER_PITCH -0.5f
#define SPECTATE_PASSENGER_FIELD_OF_VIEW DEGREES_TO_RADIANS(85.0f)
/* field of view for every other spectate view (dead_camera.c's default) */
#define SPECTATE_FIELD_OF_VIEW DEGREES_TO_RADIANS(70.0f)

/* a teammate the scripts hold (Pillar of Autumn's cryo tube) is watched from
in front, far enough back to see all of what holds them */
#define SPECTATE_HELD_DISTANCE 2.0f
#define SPECTATE_HELD_PITCH -0.1f

/* ---------- globals */

/* the player each local player is watching, or NONE */
static long coop_spectate_watched[MAXIMUM_LOCAL_PLAYERS] = { NONE, NONE, NONE, NONE };
/* (v1.250) a death is seen first, as the campaign shows it: the camera stays on the body this long before it follows a
teammate (it switched at once, mid-fight). Each local player's unit while alive, and when it died (game time + 1; 0:
alive, or none to see: one joining, or a new level's) */
#define SPECTATE_DEATH_HOLD_TICKS (5 * TICKS_PER_SECOND / 2)
static long coop_spectate_last_unit[MAXIMUM_LOCAL_PLAYERS] = { NONE, NONE, NONE, NONE };
static long coop_spectate_died_at[MAXIMUM_LOCAL_PLAYERS];

/* director.c, every frame, for each local player alive or dead (a client's own deaths aren't counted, so a death is
its unit gone while its body is still there) */
void coop_spectate_track(
	short local_player_index,
	long unit_index)
{
	long *last = &coop_spectate_last_unit[local_player_index];
	long *died_at = &coop_spectate_died_at[local_player_index];

	if (local_player_index < 0 || local_player_index >= MAXIMUM_LOCAL_PLAYERS)
		return;
	if (unit_index != NONE)
	{
		*last = unit_index;
		*died_at = 0;
		return;
	}
	if (*last != NONE)
	{
		*died_at = object_try_and_get(*last) ? game_time_get() + 1 : 0;
		*last = NONE;
	}
}

/* still looking at its own body: died this lately */
static boolean coop_spectate_death_held(
	short local_player_index,
	struct player_datum const *player)
{
	long died_at = coop_spectate_died_at[local_player_index];

	return player->unit_index == NONE && died_at && game_time_get() + 1 - died_at < SPECTATE_DEATH_HOLD_TICKS;
}

/* input_abstraction.c: how many ticks the keyboard's jump key has been held */
byte input_abstraction_port_accept(short controller_index);

/* ---------- private code */

/* The next living player after `after` (or the first, if `after` is NONE),
skipping `self` and wrapping around. NONE if nobody else is alive. */
static long next_living_player(long self, long after)
{
	struct data_iterator iterator;
	struct player_datum *player;
	long first = NONE;
	boolean passed = after == NONE;

	data_iterator_new(&iterator, player_data);
	while ((player = data_iterator_next(&iterator)) != NULL)
	{
		if (iterator.datum_index == after)
		{
			passed = TRUE;
			continue;
		}
		if (iterator.datum_index == self || player->unit_index == NONE)
			continue;
		if (passed)
			return iterator.datum_index;
		if (first == NONE)
			first = iterator.datum_index;
	}

	return first;
}

/* Returns TRUE once per press of A (or jump on the keyboard), however long
it is held. The buttons count ticks, and one tick can span several frames,
so testing "held" alone would switch more than once. */
static boolean next_pressed(short controller_index)
{
	static boolean held[MAXIMUM_GAMEPADS];
	struct gamepad_state const *gamepad;
	boolean down;
	boolean pressed;

	if (controller_index < 0 || controller_index >= MAXIMUM_GAMEPADS)
		return FALSE;
	gamepad = input_get_gamepad_state(controller_index);
	down = (gamepad && gamepad->buttons[FIRST_GAMEPAD_ANALOG_BUTTON + _gamepad_analog_button_a] > 0) ||
		input_abstraction_port_accept(controller_index) > 0;
	pressed = down && !held[controller_index];
	held[controller_index] = down;
	return pressed;
}

/* whether the unit rides in a vehicle it isn't driving */
static boolean unit_is_passenger(
	long unit_index)
{
	long vehicle_index = object_get(unit_index)->object.parent_object_index;

	return vehicle_index != NONE && object_try_and_get_and_verify_type(vehicle_index, _object_mask_unit) &&
		unit_get(vehicle_index)->unit.driver_object_index != unit_index;
}

/* ---------- public code */

boolean coop_spectating(
	void)
{
	return network_coop_active();
}

long coop_spectate_unit(
	short local_player_index)
{
	long self = local_player_get_player_index(local_player_index);
	long *watched = &coop_spectate_watched[local_player_index];
	struct player_datum *player;

	boolean next;

	if (self == NONE)
		return NONE;
	player = player_get(self);
	/* checked every frame so a press is never missed or counted twice */
	next = next_pressed(player->network_player_data.controller_index);
	/* alive: keep `watched`, so the next death starts on the same teammate; just dead: its own body for now */
	if (coop_spectate_death_held(local_player_index, player) || player->unit_index != NONE)
		return NONE;
	if (*watched == NONE || !player_try_and_get(*watched) || player_get(*watched)->unit_index == NONE || next)
	{
		*watched = next_living_player(self, *watched);
	}

	return *watched != NONE ? player_get(*watched)->unit_index : NONE;
}

boolean coop_spectate_watching_rider(
	short local_player_index)
{
	long self = local_player_get_player_index(local_player_index);
	long watched = coop_spectate_watched[local_player_index];
	long unit_index;
	long driver_index;

	if (self == NONE || player_get(self)->unit_index != NONE)
		return FALSE;
	/* the scripted camera may have been running since before this player
	died, so nobody has been picked to watch yet */
	if (watched == NONE || !player_try_and_get(watched) || player_get(watched)->unit_index == NONE)
		watched = next_living_player(self, NONE);
	unit_index = watched != NONE ? player_get(watched)->unit_index : NONE;
	if (unit_index == NONE || !unit_is_passenger(unit_index))
		return FALSE;
	driver_index = unit_get(object_get(unit_index)->object.parent_object_index)->unit.driver_object_index;
	return driver_index == NONE || unit_get(driver_index)->unit.player_index == NONE;
}

boolean coop_spectate_nothing_to_watch(
	short local_player_index)
{
	long self = local_player_get_player_index(local_player_index);

	return self != NONE && player_get(self)->unit_index == NONE && next_living_player(self, NONE) == NONE;
}

void coop_spectate_camera(
	struct dead_camera *camera)
{
	struct object_datum *unit = camera->unit_index != NONE ? object_try_and_get(camera->unit_index) : NULL;
	real yaw, turn;

	if (!unit)
		return;
	yaw = (real)atan2(unit->object.forward.j, unit->object.forward.i);
	if (unit_is_passenger(camera->unit_index))
	{
		/* fixed in front of the seat, turning with the vehicle */
		camera->facing.yaw = yaw + _pi;
		camera->facing.pitch = SPECTATE_PASSENGER_PITCH;
		camera->distance = SPECTATE_PASSENGER_DISTANCE;
		camera->field_of_view = SPECTATE_PASSENGER_FIELD_OF_VIEW;
		return;
	}
	camera->field_of_view = SPECTATE_FIELD_OF_VIEW;
	if (!player_input_enabled())
	{
		camera->facing.yaw = yaw + _pi;
		camera->facing.pitch = SPECTATE_HELD_PITCH;
		camera->distance = SPECTATE_HELD_DISTANCE;
		return;
	}
	/* ease the camera round behind the unit */
	turn = yaw - camera->facing.yaw;
	while (turn > _pi)
		turn -= 2.0f * _pi;
	while (turn < -_pi)
		turn += 2.0f * _pi;
	camera->facing.yaw += turn * SPECTATE_TURN;
	camera->facing.pitch = SPECTATE_PITCH;
	camera->distance = SPECTATE_DISTANCE;
}

/* (v1.251, Llama: Bungie's own messages, top left, not ours across the bottom) a dead player's: the campaign's
"Waiting to respawn..." reason, from the watched teammate (hud.c's hud_show_action_response shows it): in a vehicle,
in the air, else in combat; none while nobody is alive to watch (coop_spectate_draw says "Waiting for another
player") */
short coop_spectate_respawn_failure(
	short local_player_index)
{
	long watched = coop_spectate_watched[local_player_index];
	long unit_index = watched != NONE && player_try_and_get(watched) ? player_get(watched)->unit_index : NONE;
	struct biped_datum *biped;

	if (unit_index == NONE || coop_spectate_nothing_to_watch(local_player_index))
		return 0;
	if (object_get_ultimate_parent(unit_index) != unit_index)
		return 4;                           /* (_player_respawn_failure_vehicle) */
	biped = biped_try_and_get(unit_index);
	if (biped && TEST_FLAG(biped->biped.flags, _biped_airborne_bit))
		return 3;                           /* (_moving) */
	return 1;                               /* (_combat) */
}

void coop_spectate_draw(
	short local_player_index)
{
	static long said[MAXIMUM_LOCAL_PLAYERS];
	long now = game_time_get();
	long strings;

	/* nobody to watch yet (still joining, or everyone dead): the lobby's "Waiting for another player", every 3 s */
	if (!coop_spectate_nothing_to_watch(local_player_index) ||
		(said[local_player_index] && now >= said[local_player_index] && now - said[local_player_index] < 3 * TICKS_PER_SECOND))
	{
		return;
	}
	said[local_player_index] = now;
	strings = tag_loaded('ustr', "ui\\multiplayer_game_text");
	if (strings != NONE)
		hud_print_message(local_player_index, unicode_string_list_get_string(strings, 35));
}

/* the cutscene skip vote: nothing until someone has voted (A during the cutscene), then in the bottom right
corner the HUD's A button and "Skip 1/2" (Llama, 2026-11-26: was a white banner across the bottom, shown all
cutscene, that named a keyboard key) */
void coop_skip_vote_draw(
	short local_player_index)
{
	short votes, voters, height;
	boolean voted;
	wchar_t text[16];
	long font_index = hud_get_font_index();
	real_argb_color color = *global_real_argb_white;
	rectangle2d bounds, text_bounds, cursor_bounds;
	struct font_header *font;

	/* once, for the first local player */
	if (local_player_index != local_player_get_next(NONE) || !network_coop_skip_vote_status(&votes, &voters, &voted) ||
		votes <= 0 || font_index == NONE)
	{
		return;
	}
	usnprintf(text, NUMBEROF(text) - 1, L"Skip %d/%d", votes, voters);
	text[NUMBEROF(text) - 1] = 0;
	font = font_definition_get(font_index);
	height = (short)(font->ascending_height + font->descending_height);
	/* (v1.251: half size, nearer the corner: Llama) */
	bounds = render.camera.window_bounds;
	bounds.x1 = (short)(bounds.x1 - 24);
	bounds.y1 = (short)(bounds.y1 - 20);
	bounds.y0 = (short)(bounds.y1 - height);
	/* (draw mode: right justified; scaled about the bottom right) */
	draw_string_set_draw_mode(font_index, NONE, 1, 0, &color);
	draw_unicode_string_compute_bounds(&bounds, text, &text_bounds, &cursor_bounds);
	rasterizer_text_set_scale(0.5f, (real)bounds.x1, (real)bounds.y1);
	rasterizer_draw_unicode_string(&bounds, NULL, NULL, 0, text);
	rasterizer_text_set_scale(1.0f, 0.0f, 0.0f);
	/* the A button (the HUD messages' icon 0) just left of the words */
	if (hud_globals && hud_globals->messaging.button_icons.count > 0)
	{
		struct icon_hud_element_definition const *icon = TAG_BLOCK_GET_ELEMENT(&hud_globals->messaging.button_icons, 0,
			struct icon_hud_element_definition);
		struct bitmap_data const *bitmap = NULL;
		real_rectangle2d const *clip = NULL;

		hud_retrieve_bitmap_and_bounding_rect(hud_globals->messaging.messaging_icons.index, icon->sequence_index, 0,
			&bitmap, &clip);
		if (bitmap && _texture_cache_bitmap_get_hardware_format((struct bitmap_data *)bitmap, FALSE, TRUE))
		{
			short width = (short)(clip ? (clip->x1 - clip->x0) * bitmap->width : bitmap->width);
			short words = (short)(text_bounds.x1 - text_bounds.x0);
			point2d point;

			point.x = (short)(bounds.x1 - (words + width) / 2 - 6);
			point.y = (short)(bounds.y1 - icon->offset.y / 2);
			/* (corner 2: bottom left) */
			hud_draw_bitmap_direct(bitmap, 2, &point, clip, 0.5f, 0.0f,
				TEST_FLAG(icon->flags, 1) ? icon->color : 0xFFFFFFFF, FALSE);
		}
	}
}
