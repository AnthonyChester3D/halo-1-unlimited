/*
HMP_ONLINE.C

ONLINE PLAY (the online test builds with OXBOX_NET_P2P): a Multiplayer item under SYSTEM LINK PLAY that opens the same
screens, with ONLINE GAMES at the top of the games list, for internet play (port/linux/src/p2p*.c) in place of the LAN.

- The item: a copy of SYSTEM LINK PLAY's, made from the same definition by its index alone (without the datum's salt:
  tag lookups take either, and the copy has its own, as END GAME's item in hmp_game.c), linked after it, a row lower,
  with EDIT GAMETYPES and the line above it a row lower too. Its text and its description (the list's extended
  description) are ours.
- A on either item sets the mode before the item's own handler (display_error_if_no_network_connection) opens the
  start-to-join screen: SYSTEM LINK PLAY is the LAN alone (no online games listed, a hosted game isn't listed
  online), ONLINE PLAY the internet alone (no LAN games; a hosted game is listed for other online Xboxes).
- The games list in ONLINE PLAY: the header is ONLINE GAMES (a picture made of ui.map's header letters,
  pictures.c, from the XBE's file: hmp_online_picture). Other Xboxes' games listed online (p2p_lobby.c, through
  OpenCE's brokers, on the Xboxes' own topics; with crossplay, OXBOX_CROSSPLAY, the PC builds' games too) are rows
  of their own. Choosing one reaches its host through internet play (p2p_join_invite: the invite its listing holds),
  and the row says "JOINING..."; once the tunnel reaches the host, its game answers the list's searches as a game on
  the LAN does, its own row takes the online one's place (selected), and A joins it as any system link game. A host
  not reached in 90 seconds is marked failed ("(failed) <name>"). Games of consoles reached through internet play
  show in ONLINE PLAY alone; the LAN's in SYSTEM LINK PLAY alone.
- Either list shows only games this Xbox can join (network_client_manager.c's advertisements, p2p_lobby.c's
  listings: another network version, a password, or a PC's game on a map the Xbox doesn't have, for more than 16
  players or playing an OpenCE gametype isn't kept: oxbox_online_pc_game_listed). Xboxes' games come first, then PCs'.
  Each row's name is a few spaces in; an Xbox host's row has an Xbox there (the system link lobby's connected console,
  smaller: hmp_online_text_drawn). The list has Halo's nine rows; with more games, up and down past its first or last
  row scroll it (games_list_scroll), and the games listed online are kept while the menus are up
  (hmp_online_release).

opence.ini online = 0 turns internet play off (port/oxbox/net/oxbox_lwip_ws.c): no ONLINE PLAY item then.
*/

#if defined(HALO_XBOX_TARGET) && defined(OXBOX_NET_P2P)

#include "cseries.h"
#if defined(OXBOX_OFFLINE_SYSTEM_LINK)
#include "oxbox_net_status.h"
#endif
#include "tag_files/tag_groups.h"
#include "interface/ui_widget.h"
#include "interface/event_manager.h"
#include "bitmaps/bitmap_group.h"
#include "text/draw_string.h"
#include "hmp.h"
#include "../src/p2p.h"

#include <string.h>
#include <xtl.h>

void platform_log(char const *format, ...);

/* ---------- constants */

enum
{
	/* the list's rows (MAXIMUM_NETWORK_ADVERTISED_GAMES); the games listed online it scrolls through (p2p_lobby.c's
	MAXIMUM_GAMES); all its rows */
	VISIBLE_ROWS = 9,
	MAXIMUM_LISTED = 32,
	MAXIMUM_ROWS = VISIBLE_ROWS + MAXIMUM_LISTED,
	/* a row's name is this many spaces in: an Xbox host's has an Xbox there */
	ROW_INDENT = 7,
	/* the Xbox: the system link lobby's connected console (XBOX_PICTURE's second picture, its 110 x 58 at the top
	left), drawn smaller beside a row's name */
	XBOX_PICTURE_INDEX = 1,
	XBOX_PICTURE_WIDTH = 110,
	XBOX_PICTURE_HEIGHT = 58,
	XBOX_ICON_WIDTH = 38,
	XBOX_ICON_HEIGHT = 20,
	/* milliseconds: rows scrolled while up or down is held, one each. (v1.230) Halo's own repeat in its lists
	(ui_widget.c DPAD_EVENT_REPEAT_MILLISECONDS): at 180 a tap a little long scrolled two rows past the list's end */
	SCROLL_REPEAT = 250,
	/* (milliseconds) a reached host's row shown before it is joined (oxbox_online_join_reached) */
	JOIN_SETTLE = 600,
	/* the menus' button events (input.h's d-pad, then the left stick's directions) */
	BUTTON_DPAD_UP = 8,
	BUTTON_DPAD_DOWN = 9,
	BUTTON_STICK_UP = 16,
	BUTTON_STICK_DOWN = 17,
	/* milliseconds: how long a host is reached for (p2p.c's JOIN_TIMEOUT) */
	JOIN_TIMEOUT = 90000,
	/* (v1.255) how long the list waits for a game it's joining: reached or not, it's given up then (it waited up to
	90 s for the tunnel, and for ever when the tunnel came up but the game never answered: Llama's "joining forever") */
	JOIN_GIVE_UP = 20000,
	/* (v1.255) a join is let go once the list hasn't been shown this long (B out of it) */
	JOIN_LEFT = 1500,
	/* (v1.192) milliseconds a row listed online is highlighted before its host is reached for its ping
	(hmp_online_peek), and how long that reach is given */
	PEEK_DWELL = 700,
	PEEK_TIMEOUT = 20000,
	/* our texts (hmp.h's HMP_ONLINE_STRING_BASE on) */
	_string_online_item = HMP_ONLINE_STRING_BASE,
	_string_online_description,
	_string_coop_item,
	_string_coop_description,
	NUMBER_OF_ONLINE_STRINGS = 4,
	/* the Multiplayer list's items, as its extended description counts them, and their pictures (mp_options) */
	MULTIPLAYER_SYSTEM_LINK_INDEX = 2,
	MULTIPLAYER_ONLINE_INDEX = 3,
	/* the ONLINE GAMES header: 512 x 64 DXT3, as the SYSTEM LINK GAMES one; a fake bitmap's number (hmp_maps.c) */
	HEADER_WIDTH = 512,
	HEADER_HEIGHT = 64,
	HEADER_SIZE = HEADER_WIDTH * HEADER_HEIGHT,
	HEADER_FAKE_INDEX = 0xfe00,
};

#define MULTIPLAYER_SCREEN "multiplayer_type_select_screen"
#define SYSTEM_LINK_ITEM "multiplayer_type_conn_item"
/* (HOST CO-OP GAME is a copy of SPLIT SCREEN's item: its definition's index is ours alone, as ONLINE PLAY's copy of
SYSTEM LINK PLAY's has the other form of that one's; its own handlers never run: hmp_online_dispatch takes its A) */
#define SPLIT_SCREEN_ITEM "multiplayer_type_split_item"
/* (a widget's name is its definition's own: EDIT GAMETYPES' and the line's, not the names the screen gives them,
"edit_gametypes" and "blue line") */
#define GAMETYPES_ITEM "multiplayer_type_gametypes_item"
#define DIVIDER "blueline"
#define FOUND_GAMES_HEADER "ui\\shell\\main_menu\\multiplayer_type_select\\connected\\server_list\\header_found_games"
#define SERVER_LIST_SCREEN "server_list_screen"
#define XBOX_PICTURE "ui\\shell\\bitmaps\\console_grafix"
#define COOP_PROFILES_SCREEN "ui\\shell\\main_menu\\player_profiles_select\\solo_game_player_profile_select_screen"

/* (wide already: no copies kept) */
static wchar_t const *const online_strings[NUMBER_OF_ONLINE_STRINGS] =
{
	L"ONLINE PLAY",
	L"Play over the internet with \r\nother Xboxes running Halo 1 \r\nUnlimited: up to 16 players.",
	L"HOST CO-OP GAME",
	L"Play the campaign together, \r\neach on your own Xbox, over \r\nsystem link or online: 4 max.",
};

/* ---------- structures */

/* (ui_widget.c's, as hmp_game.c has it) */
struct widget_animation_data
{
	short current_frame_index;
	short first_frame_index;
	short last_frame_index;
	short number_of_sprite_frames;
};
struct widget_instance
{
	long definition_tag_index;
	char const *name;
	short local_player_index;
	short horizontal_offset;
	short vertical_offset;
	short type;
	boolean visible;
	boolean render_regardless_of_controller_index;
	boolean disabled;
	boolean pause_game_time;
	boolean delete_recursion_lock;
	boolean widget_is_error_dialog;
	boolean close_if_local_player_controller_present;
	byte pad17;
	long creation_time;
	unsigned long milliseconds_to_auto_close;
	unsigned long auto_close_fade_time;
	real alpha_modifier;
	struct widget_instance *previous;
	struct widget_instance *next;
	struct widget_instance *parent;
	struct widget_instance *child;
	struct widget_instance *focused_child;
	union
	{
		struct
		{
			wchar_t *text;
			short string_list_index;
		} text_box;
		struct
		{
			short selected_index;
			short last_list_tab_direction;
			void *list_items;
			word number_of_items;
			struct widget_instance *extended_description;
			wchar_t *item_text;
		} list;
	} parameters;
	struct widget_animation_data animation;
};
typedef char verify_hmp_online_widget_instance_size[sizeof(struct widget_instance) == 0x58 ? 1 : -1];

/* an advertised game's record, as the list shows it (network_client_manager.c's struct network_advertised_game) */
struct online_row
{
	unsigned char key_id[8];
	unsigned char key[16];
	/* (its XNADDR: a host's abEnet is its internet play identifier, port/oxbox/net/oxbox_lwip_ws.c) */
	unsigned char xnaddr_size;
	unsigned char xnaddr_flags;
	unsigned char identifier[6];
	unsigned long ina;
	unsigned char nonce[8];
	unsigned long update_time;
	wchar_t game_name[16];
	long padding50;
	char map_name[0x80];
	short engine_type;
	short machine_count;
	unsigned short player_count;
	short maximum_player_count;
	short score_limit;
	short platform;
	unsigned char open;
	unsigned char valid;
	unsigned char has_teams;
	unsigned char oddball_variant;
};

typedef char online_row_size_assert[sizeof(struct online_row) == 0xE4 ? 1 : -1];
typedef char online_row_identifier_assert[offsetof(struct online_row, identifier) == 0x1A ? 1 : -1];
typedef char online_row_name_assert[offsetof(struct online_row, game_name) == 0x30 ? 1 : -1];
typedef char online_row_engine_assert[offsetof(struct online_row, engine_type) == 0xD4 ? 1 : -1];
typedef char online_row_platform_assert[offsetof(struct online_row, platform) == 0xDE ? 1 : -1];

/* ---------- prototypes */

struct widget_instance *ui_widget_load_by_name_or_tag(char const *name, long tag_index, struct widget_instance *parent,
	short local_player_index, long topmost_tag, long parent_tag, short child_index);
struct widget_instance *ui_widget_get_active_widget(short local_player_index);
int oxbox_xbe_online_header_read(void *buffer, unsigned long size);   /* (oxbox_entry.c: the XBE's ONLINE GAMES) */
void p2p_set_hosting_allowed(int allowed);
void p2p_set_system_link_play(int on);
struct widget_instance *ui_widget_port_launch(struct widget_instance *widget, long tag_index);
long tag_loaded(long group_tag, char const *name);
void *tag_get(long group_tag, long tag_index);
void *global_network_game_server_get(void);
void *global_network_game_client_get(void);
void dispose_global_network_game_server(void);
void dispose_global_network_game_client(void);
void network_game_accept_remote_connections(boolean accept);

extern int oxbox_online;                                               /* (opence.ini online, oxbox_lwip_ws.c) */
boolean network_game_client_advertised_index_on_xbox(long game_index);   /* (network_client_manager.c) */
struct bitmap_data *bitmap_group_try_and_get_bitmap(long bitmap_group_index, short bitmap_index);
unsigned long system_milliseconds(void);
char const *tag_get_name(long tag_index);
void ui_play_audio_feedback_sound(short audio_feedback);
void *__stdcall LocalAlloc(unsigned int flags, unsigned int bytes);
void *__stdcall LocalFree(void *memory);

/* ---------- globals */

/* the games listed online as the list has them, while the menus are up (hmp_online_release frees them for a game) */
struct online_listed
{
	struct online_row rows[MAXIMUM_LISTED];
	struct p2p_listing games[MAXIMUM_LISTED];
	/* (v1.223) the games' places in ONLINE PLAY: their identifiers in the order they were first listed
	(online_order). A host reached (for its ping too) moved its game from the listed rows to the list's own, and every
	row around it moved: a press meant for one game landed on another (Llama, 2026-11-29) */
	unsigned char order[MAXIMUM_ROWS][6];
	int order_count;
};
static struct online_listed *online_listed;

static struct
{
	/* ONLINE PLAY chosen (else SYSTEM LINK PLAY: the LAN) */
	boolean mode;
	boolean browsing;
	/* when ONLINE PLAY's list was last drawn (0: never) */
	unsigned long shown_at;
	/* a host being reached (its game's row: "JOINING..."), since when */
	boolean joining;
	unsigned char identifier[6];
	unsigned long time;
	/* each local player's Multiplayer screen, patched, and its ONLINE PLAY and HOST CO-OP GAME items' datums */
	struct widget_instance *screen[4];
	long screen_time[4];
	long item[4];
	long coop_item[4];
	/* HOST CO-OP GAME chosen: the campaign's screens lead to a co-op lobby (hmp_coop_hosting) */
	boolean coop_hosting;
	/* the Multiplayer screen comes back (B from the games list): ONLINE PLAY (1) or HOST CO-OP GAME (2) gets the focus */
	char focus[4];
	struct bitmap_data header;
	/* the games list: all its rows (the LAN's or the reached hosts', then those listed online; Xboxes' first), which
	an Xbox hosts, the first shown, and the list's own rows (Halo's displayed servers) and how many are shown */
	void *rows[MAXIMUM_ROWS];
	boolean on_xbox[MAXIMUM_ROWS];
	int row_count;
	int top;
	void **shown;
	int shown_count;
	/* each controller's last row scrolled (up or down held) */
	unsigned long scrolled[4];
	/* the Xbox's picture: its tag, as found for the list made then */
	long picture_tag;
	unsigned long picture_time;
	/* the controller whose A started the reaching (the games list's last A), and whether its host's own row, once
	reached, is joined at once (oxbox_online_join_reached): one A joins */
	short join_controller;
	boolean join_reached;
	/* ... its row (as shown) and when it was reached */
	short join_row;
	unsigned long join_time;
	/* the A is due: the games list's next empty event is made it (hmp_online_event) */
	boolean join_due;
	/* (v1.192) the highlighted row listed online (its host) and since when; a host reached for its ping alone (no
	join), and since when (hmp_online_peek) */
	unsigned char seen_identifier[6];
	boolean seen;
	unsigned long seen_since;
	unsigned char peek_identifier[6];
	boolean peeking;
	unsigned long peek_time;
} online;

/* ---------- private code */

static boolean name_is(struct widget_instance *w, char const *n) { return w->name && !strcmp(w->name, n); }

static void row_name(wchar_t *name, int size, char const *prefix, char const *text)
{
	int length = 0;

	while (*prefix && length < size - 1)
		name[length++] = (wchar_t)(unsigned char)*prefix++;
	while (text && *text && length < size - 1)
		name[length++] = (wchar_t)(unsigned char)*text++;
	name[length] = 0;
}

static void set_mode(boolean on)
{
	if (online.mode != on)
		platform_log("online: %s", on ? "ONLINE PLAY (the internet)" : "SYSTEM LINK PLAY (the LAN)");
	online.mode = on;
	/* (a game hosted now: joinable and listed from the internet in ONLINE PLAY alone) */
	p2p_set_hosting_allowed(on);
	p2p_set_hosting_public(on);
	/* (and system link play keeps to the LAN: no linked peer sees or joins its games) */
	p2p_set_system_link_play(!on);
}

/* an item made from model's definition (SYSTEM LINK PLAY's, by its index alone), put after after, a row lower, its text
string; EDIT GAMETYPES and the line above it a row lower too */
static struct widget_instance *item_insert(struct widget_instance *root, struct widget_instance *list,
	struct widget_instance *model, struct widget_instance *after, struct widget_instance *gametypes, short local,
	short string)
{
	struct widget_instance *item, *c;
	short step;

	/* (as the model's player: any controller's, as a screen opened from the main menu has it, not this local
	player's slot. v1.306: made the first player's, ONLINE PLAY's and HOST CO-OP GAME's screens were too, so a second
	player's A on their profile screen went nowhere: Llama couldn't join an online game with two players) */
	(void)local;
	item = ui_widget_load_by_name_or_tag(NULL, model->definition_tag_index & 0xffff, list, model->local_player_index,
		NONE, NONE, NONE);
	if (!item)
		return NULL;
	/* (made as the list's child; moved to just after after) */
	if (item->previous)
		item->previous->next = item->next;
	else if (list->child == item)
		list->child = item->next;
	if (item->next)
		item->next->previous = item->previous;
	item->previous = after;
	item->next = after->next;
	if (after->next)
		after->next->previous = item;
	after->next = item;
	step = (short)(model->vertical_offset - model->previous->vertical_offset);
	if (step <= 0 || step > 80)
		step = 33;
	/* (an instance's offsets are from its definition's own place: a copy of another item's, moved by the difference) */
	{
		short const *after_bounds = (short const *)((char const *)tag_get('DeLa', after->definition_tag_index) + 0x24);
		short const *model_bounds = (short const *)((char const *)tag_get('DeLa', model->definition_tag_index) + 0x24);

		item->horizontal_offset = (short)(after->horizontal_offset + after_bounds[1] - model_bounds[1]);
		item->vertical_offset = (short)(after->vertical_offset + step + after_bounds[0] - model_bounds[0]);
	}
	item->parameters.text_box.string_list_index = string;
	if (gametypes)
		gametypes->vertical_offset += step;
	/* (and the line between the items and EDIT GAMETYPES, the screen's own child) */
	for (c = root->child; c; c = c->next)
		if (name_is(c, DIVIDER))
			c->vertical_offset += step;
	return item;
}

/* the Multiplayer screen (each local player's): ONLINE PLAY after SYSTEM LINK PLAY, then HOST CO-OP GAME */
static void multiplayer_patch(short local, struct widget_instance *root)
{
	struct widget_instance *list = NULL, *c, *link = NULL, *split = NULL, *gametypes = NULL, *item, *after;

	online.screen[local] = root;
	online.screen_time[local] = root->creation_time;
	online.item[local] = 0;
	online.coop_item[local] = 0;
	/* (the games list opened from here starts at its top) */
	online.top = 0;
	/* (back from HOST CO-OP GAME's screens: its lobby, if it got that far, closed) */
	if (online.coop_hosting)
	{
		online.coop_hosting = FALSE;
		if (global_network_game_server_get() || global_network_game_client_get())
		{
			dispose_global_network_game_client();
			dispose_global_network_game_server();
			network_game_accept_remote_connections(FALSE);
			platform_log("co-op: lobby closed");
		}
		/* (an online co-op game's: the LAN again till ONLINE PLAY) */
		set_mode(FALSE);
	}
	for (c = root->child; c && !list; c = c->next)
		if (c->type == 3)
			list = c;
	for (c = list ? list->child : NULL; c; c = c->next)
	{
		if (name_is(c, SYSTEM_LINK_ITEM))
			link = c;
		else if (name_is(c, SPLIT_SCREEN_ITEM))
			split = c;
		else if (name_is(c, GAMETYPES_ITEM))
			gametypes = c;
	}
	if (!link || !link->previous)
	{
		platform_log("online: no SYSTEM LINK PLAY item");
		return;
	}
	after = link;
	if (oxbox_online && (item = item_insert(root, list, link, link, gametypes, local, _string_online_item)) != NULL)
	{
		online.item[local] = item->definition_tag_index;
		after = item;
		if (online.focus[local] == 1)
			list->focused_child = item;
	}
	if (split && split->previous &&
		(item = item_insert(root, list, split, after, gametypes, local, _string_coop_item)) != NULL)
	{
		online.coop_item[local] = item->definition_tag_index;
		if (online.focus[local] == 2)
			list->focused_child = item;
	}
	online.focus[local] = 0;
}

#if defined(OXBOX_OFFLINE_SYSTEM_LINK)
/* ONLINE PLAY chosen: the games list is the internet's (net_status.c says why none show up) */
boolean hmp_online_chosen(void)
{
	return online.mode;
}
#endif

/* ---------- public code: the Multiplayer screen */

/* each tick, each local player's (hmp_game_tick) */
void hmp_online_tick(short local)
{
	struct widget_instance *root = ui_widget_get_active_widget(local);

	if (local < 0 || local > 3 || !root || !name_is(root, MULTIPLAYER_SCREEN))
		return;
	if (root == online.screen[local] && root->creation_time == online.screen_time[local])
		return;
	multiplayer_patch(local, root);
}

/* the games list's screen gets up or down: past its first or last row the list scrolls (TRUE: the event is taken),
and from the very last (or first) row it goes round to the first (last) as Halo's lists do (Halo's own handler then
moves the focus) */
static boolean games_list_scroll(struct widget_instance *root, struct event_record *event)
{
	short button = event->data.button.index;
	boolean up = button == BUTTON_DPAD_UP || button == BUTTON_STICK_UP;
	boolean down = button == BUTTON_DPAD_DOWN || button == BUTTON_STICK_DOWN;
	short controller = event->controller_index >= 0 && event->controller_index < 4 ? event->controller_index : 0;
	unsigned long now = system_milliseconds();
	struct widget_instance *list;
	short selected;
	int step;

	if ((!up && !down) || online.row_count <= VISIBLE_ROWS || event->data.button.value < 1)
		return FALSE;
	for (list = root->child; list && list->type != 3; list = list->next)
		;
	if (!list || !online.shown || list->parameters.list.list_items != (void *)online.shown)
		return FALSE;
	selected = list->parameters.list.selected_index;
	if (down && selected == VISIBLE_ROWS - 1)
	{
		if (online.top + VISIBLE_ROWS >= online.row_count)
		{
			/* (round to the first: on a press, not while held) */
			if (event->data.button.value != 1)
				return TRUE;
			online.top = 0;
			return FALSE;
		}
		step = 1;
	}
	else if (up && selected == 0)
	{
		if (online.top <= 0)
		{
			if (event->data.button.value != 1)
				return TRUE;
			online.top = online.row_count - VISIBLE_ROWS;
			return FALSE;
		}
		step = -1;
	}
	else
		return FALSE;
	if (event->data.button.value == 1 || now - online.scrolled[controller] >= SCROLL_REPEAT)
	{
		online.top += step;
		online.scrolled[controller] = now;
		ui_play_audio_feedback_sound(1);
	}
	return TRUE;
}

/* a local player's top menu is about to get an event (hmp_options_dispatch): A or Start on SYSTEM LINK PLAY or ONLINE
PLAY sets the mode (the item's own handler runs after); up and down in the games list scroll it. TRUE: taken */
long hmp_online_dispatch(struct widget_instance *root, struct event_record *event)
{
	struct widget_instance *list, *item;
	short local;

	if (!root || event->type != 3)
		return FALSE;
	if (name_is(root, SERVER_LIST_SCREEN))
	{
		/* (the controller of an A on a row: the one that joins once its host is reached) */
		if (event->data.button.index == 0 && event->data.button.value == 1)
			online.join_controller = event->controller_index >= 0 && event->controller_index < 4 ?
				event->controller_index : 0;
		return games_list_scroll(root, event);
	}
	if (event->data.button.value != 1 || (event->data.button.index != 0 && event->data.button.index != 12) ||
		!name_is(root, MULTIPLAYER_SCREEN))
	{
		return FALSE;
	}
	for (local = 0; local < 4 && online.screen[local] != root; local++)
		;
	if (local > 3)
		return FALSE;
	list = root->focused_child;
	item = list ? list->focused_child : NULL;
	if (!item)
		return FALSE;
	if (online.coop_item[local] && item->definition_tag_index == online.coop_item[local])
	{
		/* (HOST CO-OP GAME: the campaign's profile screen, then its campaigns, levels and difficulty, whose last A
		opens the co-op lobby in place of starting the level: ui_widget_event_handler_functions.c) */
		long profiles = tag_loaded('DeLa', COOP_PROFILES_SCREEN);

		/* (v1.329: online whenever internet play is on, which takes LAN players as well (online play only adds the
		internet's): testers never found Black's "Go Online") */
		set_mode(oxbox_online != 0);
		online.coop_hosting = TRUE;
		online.focus[local] = 2;
		platform_log("co-op: HOST CO-OP GAME");
		if (ui_widget_port_launch(item, profiles))
			return 2;
		online.coop_hosting = FALSE;
		return 0;
	}
	if (online.item[local] && item->definition_tag_index == online.item[local])
	{
		set_mode(TRUE);
		online.focus[local] = 1;
	}
	else if (name_is(item, SYSTEM_LINK_ITEM))
	{
		set_mode(FALSE);
		online.focus[local] = 0;
	}
	else
		online.focus[local] = 0;
	return 0;
}

/* HOST CO-OP GAME chosen, and its lobby not closed (the campaign's screens open the co-op lobby, not the level) */
boolean hmp_coop_hosting(void)
{
	return online.coop_hosting;
}

/* the co-op lobby (bots.c): whether its game is online (how 0; online from the start when internet play is on, v1.329);
how 2 (the lock changed) sets the listing to follow the lock: a locked game isn't listed online, and the invite made
when it unlocks is a new one */
boolean hmp_coop_online(short how, boolean locked)
{
	if (how)
		p2p_set_hosting_public(online.mode && !locked);
	return online.mode;
}

/* the Multiplayer list's extended description (multiplayer_type_menu_update_extended_description, after it set the
picture and text to the focused item's count, index): ONLINE PLAY's, and the items' after it as without it */
void hmp_online_multiplayer_description(struct widget_instance *list, short index, short *picture, short *text)
{
	short local, online_at, coop_at;

	/* (the screen's local player: the menus' widgets have none of their own) */
	for (local = 0; local < 4 && (!list || online.screen[local] != list->parent); local++)
		;
	if (local > 3)
		return;
	/* (ours come right after SYSTEM LINK PLAY, in order: the description counts the items) */
	online_at = online.item[local] ? MULTIPLAYER_SYSTEM_LINK_INDEX + 1 : NONE;
	coop_at = !online.coop_item[local] ? NONE : online.item[local] ? MULTIPLAYER_SYSTEM_LINK_INDEX + 2 :
		MULTIPLAYER_SYSTEM_LINK_INDEX + 1;
	if (index == online_at || index == coop_at)
	{
		/* (SYSTEM LINK PLAY's picture, our text) */
		*picture = MULTIPLAYER_SYSTEM_LINK_INDEX;
		*text = index == online_at ? _string_online_description : _string_coop_description;
	}
	else
		*picture = *text = (short)(index - (online_at != NONE && index > online_at) - (coop_at != NONE && index > coop_at));
}

wchar_t *hmp_online_string(short index)
{
	if (index < HMP_ONLINE_STRING_BASE || index >= HMP_ONLINE_STRING_BASE + NUMBER_OF_ONLINE_STRINGS)
		return NULL;
	return (wchar_t *)online_strings[index - HMP_ONLINE_STRING_BASE];
}

/* ---------- public code: the games list's header */

/* a widget's picture (custom_edition_maps_picture): ONLINE GAMES in place of SYSTEM LINK GAMES in ONLINE PLAY (the XBE
has the picture: installer/pictures.c); NULL: the widget's own */
struct bitmap_data *hmp_online_picture(long bitmap_tag_index, short *frame_index)
{
	if (!online.mode || bitmap_tag_index == NONE || *frame_index != 0 ||
		csstrcasecmp(tag_get_name(bitmap_tag_index), FOUND_GAMES_HEADER))
		return NULL;
	if (!online.header.signature)
	{
		/* (as Halo's: DXT3, its registration point at the top left) */
		hmp_bitmap_setup(&online.header, HEADER_FAKE_INDEX, HEADER_WIDTH, HEADER_HEIGHT, 15, 0x83, HEADER_SIZE);
		online.header.registration_point.x = 0;
		online.header.registration_point.y = 0;
	}
	return &online.header;
}

/* its texels (hmp_texture_read, for its fake bitmap): from the XBE's file, straight into the texture cache; FALSE
for another fake bitmap */
boolean hmp_online_picture_read(long fake_index, void *buffer, long size)
{
	if (fake_index != HEADER_FAKE_INDEX)
		return FALSE;
	if (size != HEADER_SIZE || !oxbox_xbe_online_header_read(buffer, (unsigned long)size))
		memset(buffer, 0, size);
	return TRUE;
}

/* ---------- public code: the games list's rows */

/* the Xbox's stock multiplayer levels (hmp_maps.c's), by name: the maps of PC games it can play */
static char const *const stock_maps[] =
{
	"beavercreek", "sidewinder", "damnation", "ratrace", "prisoner", "hangemhigh", "chillout", "carousel",
	"boardingaction", "bloodgulch", "wizard", "putput", "longest",
};

/* whether a PC build's game (version 40 or 41) is one this Xbox can join, so the games list shows it (a listing's or
an advertisement's): on one of the Xbox's stock levels (by its name, or its path's last part: not a Custom Edition map,
nor one of the PC's own levels), for at most HALO_PORT_XBOX_JOINED_PLAYERS players, playing no OpenCE gametype (the game's kind: its mode and
Hardcore, 0 for none) */
int oxbox_online_stock_map(char const *map);

int oxbox_online_pc_game_listed(char const *map, long maximum_players, long kind)
{
	/* (its kind: none, or an OpenCE gametype's this build plays: a mode it knows, Hardcore or not, game_modes.h) */
	extern boolean hmp_links_listed(char const *map);

	/* (or a Custom Edition or MCC map this Xbox has a port of, linked: hmp_links.c) */
	return map && (kind & 0x7F) < 4 /* (game_engine.h NUMBER_OF_GAME_MODES) */ && maximum_players <= HALO_PORT_XBOX_JOINED_PLAYERS &&
		(oxbox_online_stock_map(map) || hmp_links_listed(map));
}

/* whether a map is one of the Xbox's 13 multiplayer levels (by its name, or its path's last part), and no folder map
("+folder", "+pack/folder": hmp_maps.c), whatever its name: one a PC has too. The lobby kinds
(network_server_manager.c's oxbox_crossplay_hosting) and the games list (oxbox_online_pc_game_listed) */
int oxbox_online_stock_map(char const *map)
{
	char const *name = map, *c;
	int index;

	if (!map || map[0] == '+')
		return FALSE;
	for (c = map; *c; c++)
		if (*c == '\\' || *c == '/')
			name = c + 1;
	for (index = 0; index < (int)NUMBEROF(stock_maps); index++)
		if (!csstrcasecmp(name, stock_maps[index]))
			return TRUE;
	return FALSE;
}

/* whether ONLINE PLAY's games list is on the screen (drawn in the last 3 seconds): the master servers' lists are
asked for while it is (oxbox_sdk.c oxbox_masters_frame) */
/* (v1.182: ONLINE PLAY's browsing let go once its list has been off the screen 30 seconds: while browsing, every
public game's listing keeps coming from the brokers, which cost a console's game 6% of the processor all the time) */
void hmp_online_browse_idle(void)
{
	/* (v1.255: a join let go once the list is left: it came back as JOINING... long after) */
	if (online.joining && system_milliseconds() - online.shown_at > JOIN_LEFT)
	{
		platform_log("online: join let go: the list was left");
		online.joining = FALSE;
	}
	if (online.browsing && system_milliseconds() - online.shown_at > 30000)
	{
		p2p_lobby_browse(FALSE);
		online.browsing = FALSE;
	}
}

/* (v1.191, Llama) X on the games list: ONLINE PLAY's asked for again at once, from the brokers (p2p_lobby_refresh)
and the master servers (oxbox_masters_refresh); TRUE if it was ONLINE PLAY's (the LAN's list keeps itself up to date) */
boolean hmp_online_refresh(void)
{
	void p2p_lobby_refresh(void);
	void oxbox_masters_refresh(void);

	if (!online.mode || !online.browsing)
		return FALSE;
	p2p_lobby_refresh();
	oxbox_masters_refresh();
	hmp_log("online: the games list asked for again (X)");
	return TRUE;
}

int hmp_online_list_shown(void)
{
	return online.shown_at && system_milliseconds() - online.shown_at < 3000;
}

/* the games listed online, freed with the menus' memory (hmp_menu_memory_release: a game map loaded) */
void hmp_online_release(void)
{
	if (online_listed)
		LocalFree(online_listed);
	online_listed = NULL;
	online.row_count = 0;
	online.shown = NULL;
	online.shown_count = 0;
}

/* a row of the games listed online (the list's rows, as an advertised game's record) */
boolean oxbox_online_row_join(void const *server);

static int listed_rows(int known_count, void **known)
{
	int game_count, index, row_count = 0;
#if defined(OXBOX_CROSSPLAY)
	struct online_row *library_row = NULL;     /* (its map got from the library: joined now) */
#endif

	if (!online_listed)
	{
		online_listed = (struct online_listed *)LocalAlloc(0x40 /* LMEM_ZEROINIT */, sizeof(*online_listed));
		if (!online_listed)
			return 0;
	}
	/* (no network: no online game shown, however recently it was heard: they come back with the network) */
#if defined(OXBOX_OFFLINE_SYSTEM_LINK)
	if (!net_status_online_usable())
		return 0;
#endif
	game_count = p2p_lobby_games(online_listed->games, MAXIMUM_LISTED);
	for (index = 0; index < game_count; index++)
	{
		struct p2p_listing *game = &online_listed->games[index];
		struct online_row *row = &online_listed->rows[row_count];
		int known_index;

		/* (not this console's own game, nor one with a password: an Xbox has no way to give one) */
		if (game->locked || !memcmp(game->identifier, p2p_identifier(), sizeof(game->identifier)))
			continue;
		/* (a host reached already: its own row is in the list. Only a row the list shows: a host on this LAN that
		is listed online too is the LAN's in SYSTEM LINK PLAY, and its online row stands in ONLINE PLAY) */
		for (known_index = 0; known_index < known_count; known_index++)
		{
			struct online_row const *shown = (struct online_row const *)known[known_index];

			if (shown->valid && !memcmp(shown->identifier, game->identifier, sizeof(game->identifier)))
				break;
		}
		if (known_index < known_count)
			continue;
		/* (kept where its row is: game i's row is row i) */
		if (row_count != index)
			online_listed->games[row_count] = *game;
		game = &online_listed->games[row_count];
		memset(row, 0, sizeof(*row));
		row->xnaddr_size = 12;
		memcpy(row->identifier, game->identifier, sizeof(row->identifier));
		row->update_time = system_milliseconds();
		if (online.joining && !memcmp(game->identifier, online.identifier, sizeof(online.identifier)))
			row_name(row->game_name, NUMBEROF(row->game_name), "JOINING...", NULL);
		else
			row_name(row->game_name, NUMBEROF(row->game_name), game->failed ? "(failed) " : "", game->name);
#if defined(OXBOX_CROSSPLAY)
		/* (v1.224: a PC game on a map the library has: how far its download is, once A got it going; got: joined) */
		{
			extern int (*oxbox_library_row)(unsigned char const *, char const *, unsigned short *, int);

			if (!game->on_xbox && oxbox_library_row &&
				oxbox_library_row(game->identifier, game->map, (unsigned short *)row->game_name, NUMBEROF(row->game_name)) == 2)
				library_row = row;
		}
#endif
		strncpy(row->map_name, game->map, sizeof(row->map_name) - 1);
		/* (a PC game on a linked map: by this Xbox's port's name, hmp_links.c) */
		{
			extern boolean hmp_links_shown_name(char const *map, char *name, long size);

			hmp_links_shown_name(game->map, row->map_name, sizeof(row->map_name));
		}
		row->engine_type = game->engine_type;
		row->machine_count = game->player_count;
		row->player_count = game->player_count;
		row->maximum_player_count = game->maximum_player_count;
		/* (the Xbox's platform; "open": joinable now) */
		row->platform = 0;
		row->open = game->open ? TRUE : FALSE;
		row->valid = TRUE;
		row->has_teams = game->has_teams ? TRUE : FALSE;
		row_count++;
	}
#if defined(OXBOX_CROSSPLAY)
	if (library_row)
		oxbox_online_row_join(library_row);
#endif
	return row_count;
}

/* whether an Xbox hosts the game of one of the list's rows: an advertised game's (by its place among available, the
client's), or one listed online */
static boolean row_on_xbox(void const *row, void const *available, int available_count)
{
	struct online_row const *advertised = (struct online_row const *)available;
	struct online_row const *as_row = (struct online_row const *)row;

	if (as_row >= advertised && as_row < advertised + available_count)
		return network_game_client_advertised_index_on_xbox((long)(as_row - advertised));
#if defined(OXBOX_CROSSPLAY)
	if (online_listed && as_row >= online_listed->rows && as_row < online_listed->rows + MAXIMUM_LISTED)
		return online_listed->games[as_row - online_listed->rows].on_xbox != 0;
#endif
	/* (the Xboxes' own games alone are listed without crossplay) */
	return TRUE;
}

/* ONLINE PLAY's rows (all, count) put in the order their games were first listed, a game seen for the first time
after the rest (the order forgotten for games gone when it's full); returns reached (an index in all) where it went */
static int online_order(void **all, int count, int reached)
{
	void *sorted[MAXIMUM_ROWS];
	int rank[MAXIMUM_ROWS];
	int index, place, moved = NONE;

	for (index = 0; index < count; index++)
	{
		struct online_row const *row = (struct online_row const *)all[index];

		rank[index] = MAXIMUM_ROWS;
		if (!row->valid)
			continue;
		for (place = 0; place < online_listed->order_count; place++)
			if (!memcmp(online_listed->order[place], row->identifier, 6))
				break;
		if (place == online_listed->order_count && place == MAXIMUM_ROWS)
		{
			int kept = 0, other;

			/* (full: the games no longer listed forgotten, the others kept in their order) */
			for (place = 0; place < online_listed->order_count; place++)
			{
				for (other = 0; other < count; other++)
					if (((struct online_row const *)all[other])->valid &&
						!memcmp(online_listed->order[place], ((struct online_row const *)all[other])->identifier, 6))
						break;
				if (other < count)
					memcpy(online_listed->order[kept++], online_listed->order[place], 6);
			}
			online_listed->order_count = kept;
			for (place = 0; place < kept; place++)
				if (!memcmp(online_listed->order[place], row->identifier, 6))
					break;
		}
		if (place == online_listed->order_count && place < MAXIMUM_ROWS)
			memcpy(online_listed->order[online_listed->order_count++], row->identifier, 6);
		rank[index] = place;
	}
	/* (a stable insertion: rows of the same rank keep theirs) */
	for (index = 0; index < count; index++)
	{
		int value = rank[index];

		for (place = index; place > 0 && rank[place - 1] > value; place--)
		{
			rank[place] = rank[place - 1];
			sorted[place] = sorted[place - 1];
			if (moved == place - 1)
				moved = place;
		}
		rank[place] = value;
		sorted[place] = all[index];
		if (index == reached)
			moved = place;
	}
	for (index = 0; index < count; index++)
		all[index] = sorted[index];
	return reached == NONE ? NONE : moved;
}

/* the list's rows for the mode (displayed: the advertised games the list shows, count of them, of maximum; available:
all of them, available_count): SYSTEM LINK PLAY keeps the LAN's games, ONLINE PLAY those of consoles reached through
internet play, then the games listed online; Xboxes' games first, then PCs' (crossplay). The list shows maximum of them
from online.top (games_list_scroll), into displayed. Returns the count shown. select: set to the row (as shown) of a
game whose host was just reached (its own row now), else left as it is */
int oxbox_online_add_rows(void **displayed, int count, int maximum, void const *available, int available_count,
	short *select)
{
	void *all[MAXIMUM_ROWS];
	int index, kept, all_count, reached = NONE;

	/* (the list's own rows: the LAN's, or the internet's) */
	for (index = 0, kept = 0; index < count; index++)
	{
		struct online_row const *row = (struct online_row const *)displayed[index];
		unsigned long address;
		boolean peer = p2p_peer_address(row->identifier, &address) != 0;

		if (peer == online.mode)
			displayed[kept++] = displayed[index];
	}
	count = kept;
	for (index = 0; index < count; index++)
		all[index] = displayed[index];
	all_count = count;
	if (online.mode)
	{
		/* (the list on the screen now: the master servers' lists are asked for while it is, oxbox_sdk.c) */
		online.shown_at = system_milliseconds();
		if (!online.shown_at)
			online.shown_at = 1;
		if (!online.browsing)
		{
			/* (the listings are gathered from now on: ONLINE PLAY's first list) */
			p2p_lobby_browse(TRUE);
			online.browsing = TRUE;
		}
		if (online.joining)
		{
			unsigned long address;

			/* the host reached: its own row, selected */
			for (index = 0; index < count; index++)
			{
				struct online_row const *row = (struct online_row const *)displayed[index];

				if (row->valid && !memcmp(row->identifier, online.identifier, sizeof(online.identifier)))
				{
					reached = index;
					online.joining = FALSE;
#if defined(OXBOX_TEST_MEMORY_STEPS)
					{ unsigned long oxbox_free_kb(void); platform_log("memory step: join: host reached: %lu KB free", oxbox_free_kb()); }
#endif
					/* (an open game: joined at once, as if A were pressed on it) */
					online.join_reached = row->open ? TRUE : FALSE;
					break;
				}
			}
			(void)address;
			if (online.joining && system_milliseconds() - online.time > JOIN_GIVE_UP)
			{
				platform_log("online: join given up: the game didn't answer in %d s", JOIN_GIVE_UP / 1000);
				p2p_lobby_mark_failed(online.identifier);
				online.joining = FALSE;
			}
		}
		/* (v1.192) a host reached for its ping: its own row followed while it's still the one highlighted (no join);
		not reached in PEEK_TIMEOUT, left quietly (not marked failed: no one asked to join it) */
		if (online.peeking && !online.joining)
		{
			for (index = 0; index < count; index++)
			{
				struct online_row const *row = (struct online_row const *)displayed[index];

				if (row->valid && !memcmp(row->identifier, online.peek_identifier, sizeof(online.peek_identifier)))
				{
					if (online.seen && !memcmp(online.seen_identifier, online.peek_identifier, sizeof(online.peek_identifier)))
						reached = index;
					online.peeking = FALSE;
					break;
				}
			}
			if (online.peeking && system_milliseconds() - online.peek_time > PEEK_TIMEOUT)
			{
				platform_log("online: a host reached for its ping wasn't (in %d s)", PEEK_TIMEOUT / 1000);
				online.peeking = FALSE;
			}
		}
		kept = listed_rows(count, displayed);
		for (index = 0; index < kept && all_count < MAXIMUM_ROWS; index++)
			all[all_count++] = &online_listed->rows[index];
		if (online_listed)
			reached = online_order(all, all_count, reached);
	}
	/* Xboxes' games first, each in its place (the reached host's row followed) */
	online.row_count = 0;
	for (index = 0; index < all_count; index++)
	{
		if (row_on_xbox(all[index], available, available_count))
		{
			if (index == reached)
				reached = online.row_count + MAXIMUM_ROWS;
			online.on_xbox[online.row_count] = TRUE;
			online.rows[online.row_count++] = all[index];
		}
	}
	for (index = 0; index < all_count; index++)
	{
		if (!row_on_xbox(all[index], available, available_count))
		{
			if (index == reached)
				reached = online.row_count + MAXIMUM_ROWS;
			online.on_xbox[online.row_count] = FALSE;
			online.rows[online.row_count++] = all[index];
		}
	}
	/* (the first shown: the reached host's row in sight; never past the last screenful) */
	if (reached != NONE)
	{
		reached -= MAXIMUM_ROWS;
		if (reached < online.top)
			online.top = reached;
		else if (reached >= online.top + maximum)
			online.top = reached - maximum + 1;
		if (select)
			*select = (short)(reached - online.top);
		online.join_row = (short)(reached - online.top);
		online.join_time = system_milliseconds();
	}
	if (online.top > online.row_count - maximum)
		online.top = online.row_count - maximum;
	if (online.top < 0)
		online.top = 0;
	online.shown = displayed;
	online.shown_count = MIN(maximum, online.row_count - online.top);
	for (index = 0; index < online.shown_count; index++)
		displayed[index] = online.rows[online.top + index];
	return online.shown_count;
}

/* the games list's data input, each update (after oxbox_online_add_rows selected a reached host's row): once the
list has had JOIN_SETTLE to show that row, highlighted, and the player hasn't moved off it, an A is posted for the
controller that pressed A on its listing, which joins the game as a press on the row would (an open game). One A
joins a game listed online: it took two, one to reach the host, one on its own row once reached */
void oxbox_online_join_reached(struct widget_instance *list)
{
	if (!online.join_reached || system_milliseconds() - online.join_time < JOIN_SETTLE)
		return;
	online.join_reached = FALSE;
	if (!list || !list->focused_child || list->parameters.list.selected_index != online.join_row)
	{
		platform_log("online: host reached, not joined");
		return;
	}
	platform_log("online: the host is reached: joining its game");
	online.join_due = TRUE;
}

/* a local player's top menu is about to get an event (hmp_options_dispatch, first): the games list's empty event
(each update's, for its animations) is made the A that joins a reached host's game (oxbox_online_join_reached). An
event posted from the list's data input would be lost: the menus flush the events once they have taken theirs */
void hmp_online_event(struct widget_instance *root, struct event_record *event)
{
	if (!root || event->type != 0 || !name_is(root, SERVER_LIST_SCREEN))
		return;
	{
		/* (v1.230) the list's last two rows (server_list_item7, item8): ui.map has their text box's string list index,
		horizontal and vertical offsets (0x12E-0x132) one short along, 10 5 0 where the other rows have 0 10 5, so their
		names were drawn 5 left and 5 up (retail's too, seldom seen: nine games listed). Put right while the list's up;
		the text box reads them as it draws */
		struct widget_instance *list, *item;

		for (list = root->child; list && list->type != 3; list = list->next)
			;
		for (item = list ? list->child : NULL; item; item = item->next)
		{
			short *fields = (short *)((char *)tag_get('DeLa', item->definition_tag_index) + 0x12E);

			if (fields[0] == 10 && fields[1] == 5 && fields[2] == 0)
			{
				fields[0] = 0;
				fields[1] = 10;
				fields[2] = 5;
			}
		}
	}
	if (!online.join_due)
		return;
	online.join_due = FALSE;
	event->type = 3;
	event->controller_index = online.join_controller;
	event->data.button.index = 0;
	event->data.button.value = 1;
}

/* a row's text as the list writes it (text: up to length characters): its name ROW_INDENT spaces in, where an Xbox
host's has an Xbox (hmp_online_text_drawn) */
void oxbox_online_row_text(wchar_t *text, int length)
{
	int size, index;

	if (!text)
		return;
	for (size = 0; text[size] && size < length; size++)
		;
	if (size + ROW_INDENT > length)
		size = length - ROW_INDENT;
	for (index = size - 1; index >= 0; index--)
		text[index + ROW_INDENT] = text[index];
	for (index = 0; index < ROW_INDENT; index++)
		text[index] = L' ';
	text[size + ROW_INDENT] = 0;
}

/* a text box was drawn (ui_widget.c, in bounds, its font and colour still set): a games list row's Xbox, if an Xbox
hosts its game, in its indent, in the text's alpha */
void hmp_online_text_drawn(struct widget_instance *widget, rectangle2d const *bounds)
{
	struct widget_instance *list = widget ? widget->parent : NULL, *c;
	struct bitmap_data *bitmap;
	rectangle2d text, cursor, icon, picture;
	real_argb_color color;
	unsigned long a8;
	wchar_t const *string;
	short middle;
	int index = 0;

	if (!list || !online.shown || list->type != 3 || list->parameters.list.list_items != (void *)online.shown)
		return;
	for (c = list->child; c && c != widget; c = c->next)
		index++;
	if (!c || index >= online.shown_count || online.top + index >= online.row_count || !online.on_xbox[online.top + index])
		return;
	string = widget->parameters.text_box.text;
	if (!string || !string[0])
		return;
	if (list->creation_time != (long)online.picture_time || !online.picture_tag)
	{
		online.picture_tag = tag_loaded('bitm', XBOX_PICTURE);
		online.picture_time = (unsigned long)list->creation_time;
	}
	if (online.picture_tag == NONE ||
		!(bitmap = bitmap_group_try_and_get_bitmap(online.picture_tag, XBOX_PICTURE_INDEX)))
	{
		return;
	}
	draw_unicode_string_compute_bounds(bounds, string, &text, &cursor);
	middle = draw_unicode_string_capital_middle(bounds, string);
	/* (the text's bounds start at its first letter's ink, past the spaces) */
	icon.x1 = (short)(text.x0 - 4);
	icon.x0 = (short)(icon.x1 - XBOX_ICON_WIDTH);
	icon.y0 = (short)(middle - XBOX_ICON_HEIGHT / 2);
	icon.y1 = (short)(icon.y0 + XBOX_ICON_HEIGHT);
	picture.x0 = 0;
	picture.y0 = 0;
	picture.x1 = XBOX_PICTURE_WIDTH;
	picture.y1 = XBOX_PICTURE_HEIGHT;
	draw_string_get_color(&color);
	a8 = (unsigned long)(long)(color.alpha * 255.0f + 0.5f);
	draw_bitmap_in_rect(bitmap, &icon, &picture, NULL, (a8 > 255 ? 255 : a8) << 24 | 0xffffff, NULL, TRUE);
}

/* (v1.192, Llama) the games list's highlighted row, each update (the details panel's: oxbox_games_ping_select): a
row listed online, highlighted PEEK_DWELL, has its host reached as an A would (p2p_join_invite) but not joined, so its
own row comes and the details' ping with it (only a reached host's game can be pinged: a listing has no address). One
at a time (internet play reaches one host at a time); not a host reached already, being reached, or that failed */
void hmp_online_peek(void const *server)
{
	struct online_row const *row = (struct online_row const *)server;
	struct p2p_listing const *game;
	unsigned long now = system_milliseconds();
	unsigned long address;

	if (!online.mode || !online_listed || !row || row < online_listed->rows || row >= online_listed->rows + MAXIMUM_LISTED)
	{
		online.seen = FALSE;
		return;
	}
	game = &online_listed->games[row - online_listed->rows];
	if (memcmp(game->identifier, row->identifier, sizeof(row->identifier)))
		return;
	if (!online.seen || memcmp(online.seen_identifier, row->identifier, sizeof(online.seen_identifier)))
	{
		memcpy(online.seen_identifier, row->identifier, sizeof(online.seen_identifier));
		online.seen = TRUE;
		online.seen_since = now;
		return;
	}
	if (now - online.seen_since < PEEK_DWELL || online.joining || game->failed || !game->invite[0] ||
		(online.peeking && !memcmp(online.peek_identifier, row->identifier, sizeof(online.peek_identifier))) ||
		p2p_peer_reached(row->identifier, &address))
	{
		return;
	}
	if (p2p_join_invite(game->invite))
	{
		memcpy(online.peek_identifier, row->identifier, sizeof(online.peek_identifier));
		online.peeking = TRUE;
		online.peek_time = now;
		platform_log("online: reaching \"%s\" for its ping (%s)", game->name, game->map);
	}
}

/* A on a row: an online game's host is reached (TRUE: the row was an online game's, handled here) */
boolean oxbox_online_row_join(void const *server)
{
	struct online_row const *row = (struct online_row const *)server;
	struct p2p_listing const *game;

	if (!online_listed || row < online_listed->rows || row >= online_listed->rows + MAXIMUM_LISTED)
	{
		platform_log("online: A on a reached host's row (%s)", row && row->valid ? "valid" : "not valid");
		return FALSE;
	}
	game = &online_listed->games[row - online_listed->rows];
	/* (v1.255) one join at a time: A on another game while one is being joined does nothing (it started a second) */
	if (online.joining)
	{
		platform_log("online: A while joining: one join at a time");
		return TRUE;
	}
#if defined(OXBOX_TEST_MEMORY_STEPS)
	{ unsigned long oxbox_free_kb(void); platform_log("memory step: join: A on a game: %lu KB free", oxbox_free_kb()); }
#endif
#if defined(OXBOX_CROSSPLAY)
	/* (v1.224: a PC game on a map the library has and this Xbox hasn't: the map got first, then joined) */
	{
		extern int (*oxbox_library_join)(char const *map, unsigned char const *identifier);

		if (!memcmp(game->identifier, row->identifier, sizeof(row->identifier)) && !game->on_xbox && oxbox_library_join &&
			oxbox_library_join(game->map, row->identifier))
			return TRUE;
	}
#endif
	if (!memcmp(game->identifier, row->identifier, sizeof(row->identifier)) && game->invite[0] &&
		p2p_join_invite(game->invite))
	{
		memcpy(online.identifier, row->identifier, sizeof(online.identifier));
		online.joining = TRUE;
		online.peeking = FALSE;
		online.time = system_milliseconds();
		platform_log("online: reaching \"%s\" (%s, %d of %d players)%s", game->name, game->map,
			game->player_count, game->maximum_player_count,
#if defined(OXBOX_CROSSPLAY)
			!game->on_xbox ? " (a PC game: crossplay experiment)" :
#endif
			"");
	}
	return TRUE;
}

#endif
