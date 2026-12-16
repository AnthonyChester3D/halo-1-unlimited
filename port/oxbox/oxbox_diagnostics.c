/* oxbox_diagnostics.c: what the log says for testers and developers, beyond the perf log (oxbox_perf.c)

- Limits: the first time in a map that one of the game state's pools is full (a datum it couldn't make: data.c),
  or the sound cache or the texture cache couldn't fit something, a "limit:" line says which, and where the
  player was. When the map ends, how many times each was full. Always on: nothing runs until a limit is hit.
- Bookmarks: both thumbsticks clicked together write a "bookmark N:" line (where, when, the frame rate, the memory
  free) and show "Bookmark N" on the screen, so what a tester saw can be found in the log. Always on: one look at
  the first controller's two buttons a frame.
- Pools (opence.ini log_pools = 1): every 10 seconds of a game, how full the game state's pools have been this
  map (saved games/game_state.c's game_state_report_pools). Off: nothing runs.
- Crashes: the call chain a crash left on the stack, as addresses of the game's code ("crash:" and "halt:" lines,
  oxbox_entry.c and main.c), to look up in the build's oxbox.elf (llvm-addr2line). */

#include "cseries.h"
#include "game/game.h"
#include "game/game_engine.h"
#include "main/main.h"
#include "interface/ui_widget.h"
#include "tag_files/tag_files.h"
#include "game/players.h"
#include "objects/objects.h"
#include "scenario/scenario.h"
#include "input/input.h"
#include "interface/hud_messaging.h"
#if defined(OXBOX_SHOWCASE)
#include "oxbox_showcase.h"
#endif

#include <stdlib.h>
#include <string.h>
#include <xtl.h>

void platform_log(char const *format, ...);
int halo_linux_snprintf(char *buffer, size_t count, const char *format, ...);

int oxbox_setting_log_pools = 0;   /* log_pools = 1: the pools' use every 10 seconds of a game */

/* ---------- where the player is */

/* the map, its BSP, the first player's place and how long the game has run: "a10, BSP 2, (12.3 -4.5 6.7), 312 s" */
static void oxbox_where(char *text, int size)
{
	char const *map = global_scenario_index != NONE ? tag_get_name(global_scenario_index) : "no map";
	char const *leaf = strrchr(map, '\\');
	long player_index = local_player_get_player_index(0);
	real_point3d origin;
	boolean placed = FALSE;

	if (player_index != NONE)
	{
		struct player_datum *player = player_get(player_index);

		if (player && player->unit_index != NONE)
		{
			object_get_origin(player->unit_index, &origin);
			placed = TRUE;
		}
	}
	if (placed)
		halo_linux_snprintf(text, size, "%s, BSP %d, (%.1f %.1f %.1f), %ld s", leaf ? leaf + 1 : map,
			(int)global_structure_bsp_index, origin.x, origin.y, origin.z, (long)(game_time_get() / 30));
	else
		halo_linux_snprintf(text, size, "%s, BSP %d, no player, %ld s", leaf ? leaf + 1 : map,
			(int)global_structure_bsp_index, (long)(game_time_get() / 30));
}

/* ---------- limits */

#define LIMIT_KINDS 24

/* (the perf sweep's rows read them too: oxbox_perf.c) */
struct oxbox_limit
{
	char name[32];
	long limit, times;
} oxbox_limits[LIMIT_KINDS];
int oxbox_limit_count;

void oxbox_limit_hit(char const *what, long limit)
{
	int k;
	char where[128];

	for (k = 0; k < oxbox_limit_count && strcmp(oxbox_limits[k].name, what); k++)
		;
	if (k < oxbox_limit_count)
	{
		oxbox_limits[k].times++;
		return;
	}
	if (oxbox_limit_count == LIMIT_KINDS)
		return;
	strncpy(oxbox_limits[k].name, what, sizeof(oxbox_limits[k].name) - 1);
	oxbox_limits[k].limit = limit;
	oxbox_limits[k].times = 1;
	oxbox_limit_count++;
	oxbox_where(where, sizeof(where));
	if (limit > 0)
		platform_log("limit: %s is full (%ld): first at %s", what, limit, where);
	else
		platform_log("limit: %s is full: first at %s", what, where);
}

/* a map ended (or the next is starting): how many times each limit was hit in it, and a clean slate */
void oxbox_limits_new_map(void)
{
	int k;
	for (k = 0; k < oxbox_limit_count; k++)
		platform_log("limit: %s was full %ld time%s in that map", oxbox_limits[k].name, oxbox_limits[k].times,
			oxbox_limits[k].times == 1 ? "" : "s");
	oxbox_limit_count = 0;
}

/* ---------- bookmarks */

/* (v1.315) a bookmark in a campaign game on this Xbox (not a network one): the moment kept for the perf sweep, which
plays it again (oxbox_perf.c): the whole game state saved as d:\core\moment_<n>.bin (Bungie's core files, at the
main loop's next turn: main.c) and a line in d:\core\moments.txt, "<the level's key>\tmoment_<n>.bin\t<local
players>". Its number, 0 when it isn't one */
static int oxbox_moment_save(void)
{
	char const *key = main_get_map_name();
	char line[96];
	WIN32_FIND_DATAA find;
	HANDLE handle;
	unsigned long put;
	int number = 0;

	if (!game_in_progress() || main_menu_is_active() || game_connection() != _game_connection_local ||
		game_engine_running() || !key || !key[0] || strlen(key) > 40)
	{
		return 0;
	}
	CreateDirectoryA("d:\\core", NULL);
	/* (one past the highest there) */
	handle = FindFirstFileA("d:\\core\\moment_*.bin", &find);
	if (handle != INVALID_HANDLE_VALUE)
	{
		do
		{
			int n = atoi(find.cFileName + 7);

			if (n > number)
				number = n;
		}
		while (FindNextFileA(handle, &find));
		CloseHandle(handle);
	}
	number++;
	handle = CreateFileA("d:\\core\\moments.txt", GENERIC_WRITE, 0, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (handle == INVALID_HANDLE_VALUE)
		return 0;
	SetFilePointer(handle, 0, NULL, FILE_END);
	halo_linux_snprintf(line, sizeof(line), "%s\tmoment_%d.bin\t%d\r\n", key, number, (int)local_player_count());
	WriteFile(handle, line, (unsigned long)strlen(line), &put, NULL);
	CloseHandle(handle);
	halo_linux_snprintf(line, sizeof(line), "moment_%d.bin", number);
	main_save_core_name(line);
	return number;
}

static void oxbox_bookmark(void)
{
	static int number;
	int moment;
	char where[128];
	MEMORYSTATUS memory;
	wchar_t message[32];
	int k;
	char ascii[32];

	number++;
	oxbox_where(where, sizeof(where));
	GlobalMemoryStatus(&memory);
	moment = oxbox_moment_save();
	{
		extern float oxbox_diagnostics_fps;
		platform_log("bookmark %d: %s, %.1f frames a second, %lu KB free%s%d%s", number, where, oxbox_diagnostics_fps,
			(unsigned long)(memory.dwAvailPhys / 1024), moment ? "; moment " : "", moment, moment ? " saved" : "");
	}
	if (moment)
		halo_linux_snprintf(ascii, sizeof(ascii), "Moment %d saved", moment);
	else
		halo_linux_snprintf(ascii, sizeof(ascii), "Bookmark %d", number);
	for (k = 0; ascii[k] && k < 31; k++)
		message[k] = (wchar_t)ascii[k];
	message[k] = 0;
	if (game_in_progress() && local_player_get_player_index(0) != NONE)
		hud_print_message(0, message);
}

float oxbox_diagnostics_fps;

/* each frame (main.c): the bookmark buttons, the frame rate, and the pools' log when it's on */
void oxbox_diagnostics_frame(void)
{
	static unsigned long second_start, frames;
#if defined(OXBOX_SHOWCASE)
	static unsigned long white_down[MAXIMUM_GAMEPADS];
#endif
	unsigned long now = GetTickCount();
	short pad_index;

	frames++;
	if (now - second_start >= 1000)
	{
		oxbox_diagnostics_fps = second_start ? frames * 1000.0f / (float)(now - second_start) : 0.0f;
		second_start = now;
		frames = 0;
	}
#if defined(OXBOX_TEST_MOMENT_SECONDS)
	/* (lab: a bookmark, so in a campaign game a saved moment, that many seconds of game time into the first game) */
	{
		static boolean test_moment_saved;

		if (!test_moment_saved && game_in_progress() && !main_menu_is_active() && !game_engine_running() &&
			game_time_get() > OXBOX_TEST_MOMENT_SECONDS * 30)
		{
			test_moment_saved = TRUE;
			oxbox_bookmark();
		}
	}
#endif
	/* (both sticks in on any controller (v1.221; was the first only): when the second of them goes down) */
	for (pad_index = 0; pad_index < MAXIMUM_GAMEPADS; pad_index++)
	{
		struct gamepad_state const *pad = input_has_gamepad(pad_index) ? input_get_gamepad_state(pad_index) : NULL;

		if (pad && pad->buttons[_gamepad_binary_button_left_thumb] && pad->buttons[_gamepad_binary_button_right_thumb] &&
			(pad->buttons[_gamepad_binary_button_left_thumb] == 1 || pad->buttons[_gamepad_binary_button_right_thumb] == 1))
		{
			oxbox_bookmark();
			break;
		}
#if defined(OXBOX_SHOWCASE)
		/* (in a perf sweep's run: White tapped, the map's name shown; (v1.230) held a second, the map marked for later, or
		its mark taken back (v1.221: tapped marked it); Black, a screenshot. Else nothing) */
		if (pad && pad->buttons[_gamepad_analog_button_white] == 1)
		{
			white_down[pad_index] = now | 1;
			if (showcase_mark(FALSE))
				break;
		}
		else if (pad && pad->buttons[_gamepad_analog_button_white] && white_down[pad_index] &&
			now - white_down[pad_index] >= 1000)
		{
			white_down[pad_index] = 0;
			if (showcase_mark(TRUE))
				break;
		}
		if (pad && pad->buttons[_gamepad_analog_button_black] == 1 && showcase_screenshot())
			break;
#endif
	}
	if (oxbox_setting_log_pools)
	{
		void game_state_report_pools(void);

		game_state_report_pools();
	}
}

/* ---------- crashes */

/* the addresses of the game's code on the stack from start up to its base (the thread's: fs:[4]), the call chain a
crash or a halt left there (with some of the code's other addresses among them), a line at a time */
void oxbox_log_stack(char const *why, unsigned long const *start)
{
	extern char __oxbox_image_end[];
	unsigned long base, const *p;
	char line[200];
	int length = 0, found = 0;

	__asm__ volatile ("movl %%fs:4, %0" : "=r"(base));
	if (base <= (unsigned long)start || base - (unsigned long)start > 0x80000)
		base = (unsigned long)start + 0x4000;
	for (p = start; (unsigned long)p < base && found < 48; p++)
	{
		unsigned long v = *p;
		if (v < 0x11000 || v >= (unsigned long)__oxbox_image_end)
			continue;
		length += halo_linux_snprintf(line + length, sizeof(line) - length, " %08lx", v);
		found++;
		if (found % 12 == 0)
		{
			platform_log("%s: stack%s", why, line);
			length = 0;
		}
	}
	if (length)
		platform_log("%s: stack%s", why, line);
}
