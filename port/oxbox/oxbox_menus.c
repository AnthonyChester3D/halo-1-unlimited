/*
OXBOX_MENUS.C

Halo 1 Unlimited's own Xbox menu screens: widget tags built when ui.map has loaded (cache_files.c calls
menu_tags_loaded, oxbox_sdk.c's, which loads this unit's XBE section, OXMENU, for as long as ui.map is loaded: no
game carries its code) and added to its tag table, then run by the game's widgets as Bungie's are. ui.map itself is
never changed: what's built is let go when it unloads (menu_tags_unloaded), and the next load builds it again.
The PC build has its own (port/linux/game/menu_tags.c, from XML); this one is the Xbox's, made from the player's
own ui.map's widgets: each new widget is a copy of one of Bungie's (its look: font, colour, size), with our text,
so nothing of Bungie's is in the build.

VEHICLE OPTIONS, on the gametype editor's list (Settings > Multiplayer Setup > a gametype), before SAVE CHANGES:
its screen is laid out as ITEM OPTIONS' is (a copy of its rows), with
	SHARED VEHICLES     YES / NO                          (game_variant_options' shared_vehicles)
	LIGHT VEHICLES ... TURRETS: ALL, NONE, 1, 2, 3, 4, 6, 8 (its vehicle_categories: game_engine.c)
Its A or START keeps what's chosen in the gametype being edited (player_ui's edit options), which SAVE CHANGES
writes with the rest.

OPTIONS, the main menu's (hmp_game.c opens it in place of its old dialog, and keeps the settings): SCREEN SHAPE,
ATTRACT MODE (the showcase, Halo's movies, off), ATTRACT MODE WAIT, KEEP DOWNLOADS UNDER (map sharing's limit:
hmp_share.c), TALKING TIMERS (v1.297: OFF at first; a map's timer voice and beeps heard on this console, never in the
showcase: hs.c hs_talking_timer_quiet), CHECK FOR UPDATES and INSTALLER (v1.181: A starts the installer that last started the game, which
writes its place in updater\installer.txt (installer 73): for maps, map packs and Send logs; its Play comes back),
SEND LOGS (v1.226: the same installer, told in the launch data to send the logs at once: it shows their code and
starts the game again; installer 79).

SELECT CAMPAIGN, when there's a campaign besides Halo's (an imported pack's levels, or Halo Map Porter's: hmp_maps.c):
a copy of the level select's screen, its cards the campaigns (Halo's first), opened by the profile screens in place of
the level select; its A opens the level select, which then shows the campaign chosen's levels.

VEHICLE OPTIONS and OPTIONS are laid out as ITEM OPTIONS is (copies of its rows, its help box under them: a line for each row's values),
with a header picture made by the installer from Halo's own header letters (oxbox_entry.c), or a text title.

Anything it can't find (a ui.map unlike the ones it knows) is logged, and nothing is added: the menus stay
Bungie's.
*/

#include "cseries.h"
#include "bitmaps/bitmap_group.h"
#include "game/game_engine.h"
#include "interface/player_ui.h"
#include "saved games/player_profile.h"
#include "tag_files/tag_groups.h"
#include "text/text_group.h"
#include "main/main.h"
#include "game/players.h"
#include "networking/network_game_globals.h"
#include "networking/network_game_manager.h"
#include "networking/network_client_manager.h"
#include "networking/network_server_manager.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

void platform_log(char const *format, ...);
void *cache_files_tag_instances(long *count);
void cache_files_set_tag_instances(void *instances, long count);
char *tag_get_name(long tag_index);
int oxbox_xbe_menu_header_present(int which);   /* (oxbox_entry.c: the installer's pictures: 0 VEHICLE OPTIONS, 1 OPTIONS,
	2 SELECT CAMPAIGN) */
/* (the campaign picker's: port/linux/game/hmp_maps.c's campaigns, ui_widget_event_handler_functions.c's list) */
long hmp_campaigns_count(void);
boolean hmp_campaign_playable(void);
boolean oxbox_campaign_picker_created(void *widget);
boolean oxbox_campaign_picker_chosen(void *widget);
int halo_linux_snprintf(char *buffer, size_t count, const char *format, ...);
#define text_print halo_linux_snprintf
/* (hmp_game.c's: the main menu's OPTIONS, OPTIONS_ROWS values) */
void hmp_options_get(short *values);
void hmp_options_set(short const *values);
void oxbox_update_check_now(void);

/* ---------- constants */

#define MENU_FUNCTION_BASE 256              /* (halo_menus.h's PC_MENU_FUNCTION_BASE) */
#define TAG_PREFIX "h1u\\"
#define DEFINITION_SIZE 0x3EC
#define WIDGET_TAG 'DeLa'
#define STRINGS_TAG 'ustr'

#define SETUP "ui\\shell\\main_menu\\settings_select\\multiplayer_setup\\"
#define EDIT_LIST SETUP "playlist_edit\\edit_playlist_select_list"
#define EDIT_ROW SETUP "playlist_edit\\playlist_edit_indicators_item"
#define EDIT_SCREEN SETUP "playlist_edit\\gametype_edit_screen"
#define HEADER_FONT "ui\\interstate"
#define EDIT_DESCRIPTION_TEXT SETUP "playlist_edit\\playlist_edit_ext_desc_text"
#define ITEMS_SCREEN SETUP "item_options_edit\\item_options_screen"
#define ITEMS_LIST SETUP "item_options_edit\\item_options_menu"
#define ITEMS_HELP SETUP "item_options_edit\\item_options_help"
#define ITEMS_HEADER_BITMAP SETUP "item_options_edit\\header_item_options"
#define ITEMS_HEADER SETUP "item_options_edit\\header_item_options"
#define ITEMS_YES_NO_ROW SETUP "item_options_edit\\op_infinite_grenades"
#define ITEMS_WIDE_ROW SETUP "item_options_edit\\op_vehicle_set"
#define ITEMS_WIDEST_ROW SETUP "item_options_edit\\op_weapon_set"
#define LEVELS "ui\\shell\\main_menu\\solo_level_select\\"
#define LEVELS_SCREEN LEVELS "solo_level_select_screen"
#define LEVELS_LIST LEVELS "level_select_list"
#define LEVELS_HEADER LEVELS "header_replay_level"
#define PROFILES "ui\\shell\\main_menu\\player_profiles_select\\"
#define PROFILES_SOLO PROFILES "solo_game_player_profile_select_screen"
#define ADVANCED "ui\\shell\\main_menu\\settings_select\\player_setup\\player_profile_edit\\advanced_controls\\"
#define ADVANCED_LIST ADVANCED "advanced_controls_menu"
#define ADVANCED_ROW ADVANCED "op_controller_vibration"

enum
{
	/* our functions (MENU_FUNCTION_BASE + these) */
	_menu_function_vehicle_options_load = 0,
	_menu_function_vehicle_options_save,
	_menu_function_options_load,
	_menu_function_options_save,
	_menu_function_campaign_picker_created,
	_menu_function_campaign_picker_chosen,

	/* the rows our screens copy: ITEM OPTIONS' INFINITE GRENADES (YES / NO), VEHICLE SET and WEAPON SET (wider
	spinners) */
	_row_model_yes_no = 0,
	_row_model_wide,
	_row_model_widest,
	NUMBER_OF_ROW_MODELS,

	_event_handler_open_widget_bit = 3,
	_event_handler_run_function_bit = 7,
	_event_handler_go_back_bit = 9,

	_event_a_button = 0,
	_event_start_button = 12,
	_event_created = 24,
	_event_deleted = 25,
	_event_handler_function_dispose_sp_level_list = 7,   /* (Bungie's "dispose sp level list") */

	_widget_type_container = 0,
	_widget_type_text_box,
	_widget_type_spinner_list,

	VEHICLE_OPTION_ROWS = 1 + NUMBER_OF_VEHICLE_CATEGORIES,
	OPTIONS_ROWS = 8,
	MAXIMUM_ROWS = 8,
	ROW_STEP = 30,
	EDIT_ROW_STEP = 33,
	/* the tags it adds, at most: each screen's screen, header, picture, list, help, help's, labels' and title's
	string lists, and each row's container, label, spinner and values; the editor's row and its strings */
	ADVANCED_ROWS = 5,                      /* (the profile's ADVANCED CONTROLS: INVERT ... AUTOCENTER) */
	ADVANCED_HELP_LINES = 18,               /* (their values' help lines: 2 + 10 + 2 + 2 + 2) */
	INPUT_DELAY_ROWS = 2,
	INPUT_DELAY_SPINNER_WIDER = 104,
	MAXIMUM_ADDED_TAGS = 2 * 8 + 4 * (VEHICLE_OPTION_ROWS + OPTIONS_ROWS) + 3 + 4 + 5 * INPUT_DELAY_ROWS + 1,
	/* the help: a line for each row's each value, in order (the game picks it: game_options_menu_update_text_desc) */
	VEHICLE_HELP_LINES = 2 + NUMBER_OF_VEHICLE_CATEGORIES * NUMBER_OF_VEHICLE_CATEGORY_COUNTS,
	MAXIMUM_HELP = 64,
	HELP_SIZE = 128,
	MAXIMUM_BLOCKS = 640,
};

/* ---------- structures (ui_widget.c's, as menu_tags.c has them) */

struct cache_file_tag_instance
{
	long group_tag;
	long parent_group_tags[2];
	long tag_index;
	char *name;
	void *base_address;
	unsigned long unused[2];
};

struct ui_widget_event_handler_reference
{
	long flags;
	short event_type;
	short function;
	struct tag_reference widget_tag;
	struct tag_reference sound_effect;
	char script[32];
};

struct ui_widget_child_reference
{
	struct tag_reference widget_tag;
	char name[32];
	long flags;
	short custom_controller_index;
	short vertical_offset;
	short horizontal_offset;
	byte unknown03A[0x50 - 0x3A];
};

struct ui_widget_definition
{
	short type;
	short controller_index;
	char name[32];
	rectangle2d bounds;
	long flags;
	long milliseconds_to_auto_close;
	long auto_close_fade_time;
	struct tag_reference background_bitmap;
	struct tag_block game_data_inputs;
	struct tag_block event_handlers;
	struct tag_block search_and_replace_functions;
	byte unknown06C[0xEC - 0x6C];
	struct tag_reference text_label_string_list;
	struct tag_reference text_font;
	real_argb_color text_color;
	short justification;
	word text_box_flags;
	byte unknown120[0x12E - 0x120];
	short string_list_index;
	short horizontal_offset;
	short vertical_offset;
	byte unknown134[0x150 - 0x134];
	long list_flags;
	struct tag_reference list_header_bitmap;
	struct tag_reference list_footer_bitmap;
	rectangle2d list_header_bounds;
	rectangle2d list_footer_bounds;
	byte unknown184[0x1A4 - 0x184];
	struct tag_reference extended_description_widget;
	byte unknown1B4[0x2D4 - 0x1B4];
	struct tag_block conditional_widgets;
	byte unknown2E0[0x3E0 - 0x2E0];
	struct tag_block child_widgets;
};

#define widget_get(index) ((struct ui_widget_definition *)tag_get(WIDGET_TAG, (index)))

typedef char verify_oxbox_menus_definition_size[sizeof(struct ui_widget_definition) == DEFINITION_SIZE ? 1 : -1];
typedef char verify_oxbox_menus_handler_size[sizeof(struct ui_widget_event_handler_reference) == 0x48 ? 1 : -1];
typedef char verify_oxbox_menus_child_size[sizeof(struct ui_widget_child_reference) == 0x50 ? 1 : -1];
typedef char verify_oxbox_menus_instance_size[sizeof(struct cache_file_tag_instance) == 0x20 ? 1 : -1];

/* a widget's instance, as far as a spinner's choice (ui_widget_event_handler_functions.c's) */
struct menu_widget_instance
{
	long definition_tag_index;
	char const *name;
	short local_player_index;
	byte unknown0A[4];
	short type;
	byte unknown10[0x2C - 0x10];
	struct menu_widget_instance *next;
	struct menu_widget_instance *parent;
	struct menu_widget_instance *child;
	struct menu_widget_instance *focused_child;
	short selected_index;
};

/* ---------- globals */

static struct
{
	struct cache_file_tag_instance *original_instances;
	long original_count;
	long first_index, first_salt, next, count;
	long edit_list_index;                    /* (the editor's list, whose row it added: NONE when not) */
	long edit_row_position;                  /* (where in that list) */
	boolean failed;
	void *blocks[MAXIMUM_BLOCKS];
	long block_count;
} oxbox_menus = { NULL, 0, 0, 0, 0, 0, NONE, NONE };

/* ---------- private code */

static void *allocate(long size)
{
	void *block;

	if (oxbox_menus.failed || oxbox_menus.block_count >= MAXIMUM_BLOCKS || !(block = malloc(size > 0 ? size : 1)))
	{
		if (!oxbox_menus.failed)
			platform_log("menus: out of memory (or blocks: %ld): Halo 1 Unlimited's screens aren't added",
				oxbox_menus.block_count);
		oxbox_menus.failed = TRUE;
		return NULL;
	}
	memset(block, 0, size > 0 ? size : 1);
	oxbox_menus.blocks[oxbox_menus.block_count++] = block;
	return block;
}

/* (restore: the map's own table back, when it's still loaded) */
static void release(boolean restore)
{
	long index;

	if (restore && oxbox_menus.original_instances)
		cache_files_set_tag_instances(oxbox_menus.original_instances, oxbox_menus.original_count);
	/* (the game's free takes no NULL) */
	for (index = 0; index < oxbox_menus.block_count; index++)
		free(oxbox_menus.blocks[index]);
	memset(&oxbox_menus, 0, sizeof(oxbox_menus));
	oxbox_menus.edit_list_index = NONE;
	oxbox_menus.edit_row_position = NONE;
}

static long found(long group_tag, char const *name)
{
	long tag_index = tag_loaded(group_tag, name);

	if (tag_index == NONE)
	{
		platform_log("menus: ui.map has no %s: Halo 1 Unlimited's screens aren't added", name);
		oxbox_menus.failed = TRUE;
	}
	return tag_index;
}

static void reference_set(struct tag_reference *reference, long group_tag, long tag_index)
{
	reference->group_tag = group_tag;
	reference->name = tag_index == NONE ? (char *)"" : tag_get_name(tag_index);
	reference->name_length = (long)strlen(reference->name);
	reference->index = tag_index;
}

static long next_tag(void)
{
	long tag_index = ((oxbox_menus.first_salt + oxbox_menus.next) << 16) | (oxbox_menus.first_index + oxbox_menus.next);

	oxbox_menus.next++;
	return tag_index;
}

/* a tag of ours, named h1u\<name>, in the grown table */
static void instance_set(struct cache_file_tag_instance *instances, long group_tag, long tag_index, char const *name,
	void *definition)
{
	struct cache_file_tag_instance *instance = &instances[tag_index & 0xFFFF];
	char *copy = allocate((long)strlen(TAG_PREFIX) + (long)strlen(name) + 1);

	if (copy)
	{
		strcpy(copy, TAG_PREFIX);
		strcat(copy, name);
	}
	instance->group_tag = group_tag;
	instance->parent_group_tags[0] = NONE;
	instance->parent_group_tags[1] = NONE;
	instance->tag_index = tag_index;
	instance->name = copy ? copy : "";
	instance->base_address = definition;
}

/* a unicode string list of ASCII strings (and, first, count of an existing list's, copied, with ours put at
insert) */
static struct string_list *strings_build(char const *const *strings, long count, long copy_from, long insert)
{
	struct string_list *existing = copy_from == NONE ? NULL : unicode_string_list_definition_get(copy_from);
	long existing_count = existing ? existing->strings.count : 0;
	struct string_list *list = allocate(sizeof(struct string_list));
	struct string_list_entry *entries = allocate((existing_count + count) * sizeof(struct string_list_entry));
	long index, at = 0;

	if (!list || !entries)
		return list;
	list->strings.count = existing_count + count;
	list->strings.address = entries;
	for (index = 0; index < existing_count + count; index++)
	{
		struct string_list_entry *entry = &entries[index];
		long own = existing ? index - insert : index;

		if (existing && (own < 0 || own >= count))
		{
			/* (the map's own string, as it is) */
			*entry = ((struct string_list_entry *)existing->strings.address)[at++];
			continue;
		}
		{
			long length = (long)strlen(strings[own]), k;
			unsigned short *characters = allocate((length + 1) * sizeof(unsigned short));

			if (!characters)
				return list;
			for (k = 0; k <= length; k++)
				characters[k] = (unsigned char)strings[own][k];
			entry->string.size = (length + 1) * (long)sizeof(unsigned short);
			entry->string.address = characters;
		}
	}
	return list;
}

/* text joined: up to 8 pieces (NULL ends them early), into out (HELP_SIZE) */
static char *joined(char *out, char const *a, char const *b, char const *c, char const *d, char const *e, char const *f,
	char const *g, char const *h)
{
	char const *pieces[8];
	long n = 0, k;

	pieces[0] = a, pieces[1] = b, pieces[2] = c, pieces[3] = d, pieces[4] = e, pieces[5] = f, pieces[6] = g;
	pieces[7] = h;
	for (k = 0; k < 8 && pieces[k]; k++)
	{
		char const *s = pieces[k];

		while (*s && n < HELP_SIZE - 1)
			out[n++] = *s++;
	}
	out[n] = 0;
	return out;
}

/* a copy of one of the map's widgets, its blocks its own (children: child_count of them, from the model's, the
rest zeroed) */
static struct ui_widget_definition *widget_copy(long model_index, long child_count)
{
	struct ui_widget_definition const *model = widget_get(model_index);
	struct ui_widget_definition *copy = allocate(DEFINITION_SIZE);
	struct ui_widget_child_reference *children;

	if (!copy)
		return NULL;
	memcpy(copy, model, DEFINITION_SIZE);
	children = child_count ? allocate(child_count * sizeof(*children)) : NULL;
	if (child_count && !children)
		return copy;
	if (children)
		memcpy(children, model->child_widgets.address, MIN(child_count, model->child_widgets.count) * sizeof(*children));
	copy->child_widgets.count = child_count;
	copy->child_widgets.address = children;
	return copy;
}

/* its event handlers: count of them, each (when event isn't NONE) the event, flags, function and widget given */
static void handlers_set(struct ui_widget_definition *definition, long count, short const *events, long const *flags,
	short const *functions, long const *widgets)
{
	struct ui_widget_event_handler_reference *handlers = count ? allocate(count * sizeof(*handlers)) : NULL;
	long index;

	definition->event_handlers.count = handlers ? count : 0;
	definition->event_handlers.address = handlers;
	for (index = 0; handlers && index < count; index++)
	{
		handlers[index].event_type = events[index];
		handlers[index].flags = flags[index];
		handlers[index].function = functions[index];
		reference_set(&handlers[index].widget_tag, WIDGET_TAG, widgets[index]);
		reference_set(&handlers[index].sound_effect, 'snd!', NONE);
	}
}

static void child_set(struct ui_widget_definition *definition, long index, long widget_index, short x, short y)
{
	struct ui_widget_child_reference *child = (struct ui_widget_child_reference *)definition->child_widgets.address;

	if (!child || index >= definition->child_widgets.count)
		return;
	child += index;
	reference_set(&child->widget_tag, WIDGET_TAG, widget_index);
	child->horizontal_offset = x;
	child->vertical_offset = y;
}

/* the model row's label and spinner (its children's widgets) */
static boolean row_parts(long row_index, long *label_index, long *spinner_index, short *spinner_x, short *spinner_y)
{
	struct ui_widget_definition const *row = widget_get(row_index);
	struct ui_widget_child_reference const *children = (struct ui_widget_child_reference const *)row->child_widgets.address;
	long index;

	*label_index = *spinner_index = NONE;
	for (index = 0; index < row->child_widgets.count; index++)
	{
		long child_index = children[index].widget_tag.index;

		if (child_index == NONE)
			continue;
		if (widget_get(child_index)->type == _widget_type_spinner_list)
		{
			*spinner_index = child_index;
			*spinner_x = children[index].horizontal_offset;
			*spinner_y = children[index].vertical_offset;
		}
		else
			*label_index = child_index;
	}
	return *label_index != NONE && *spinner_index != NONE;
}

/* the editor's list's child that opens the model row's screen: its position, or NONE */
static long child_position(struct ui_widget_definition const *list, long widget_index)
{
	struct ui_widget_child_reference const *children = (struct ui_widget_child_reference const *)list->child_widgets.address;
	long index;

	for (index = 0; index < list->child_widgets.count; index++)
	{
		if (children[index].widget_tag.index == widget_index)
			return index;
	}
	return NONE;
}

/* ITEM OPTIONS' widgets, which our screens are copies of */
struct menu_models
{
	long screen, list, header, help, header_bitmap;
	long rows[NUMBER_OF_ROW_MODELS], labels[NUMBER_OF_ROW_MODELS], spinners[NUMBER_OF_ROW_MODELS];
	short spinner_x[NUMBER_OF_ROW_MODELS], spinner_y[NUMBER_OF_ROW_MODELS];
};

/* a row of a screen: its label, the model it's a copy of (its spinner's width), its values, and a line of help for
each value */
struct menu_row
{
	char const *label;
	short model, value_count;
	char const *const *values;
	char const **help;
};

/* a screen: its name (h1u\<name>_screen), its title, its header picture (oxbox_entry.c's: NONE for none), its rows,
and our functions that show the values (on its list's creation) and keep them (A or START, then back) */
struct menu_screen
{
	char const *name, *title;
	int picture;
	short row_count;
	struct menu_row const *rows;
	short load_function, save_function;
};

static long screen_build(struct cache_file_tag_instance *grown, struct menu_models const *models,
	struct menu_screen const *spec)
{
	char name[64];
	long screen_tag = next_tag(), header_tag = next_tag(), picture_tag = next_tag(), list_tag = next_tag();
	long help_tag = next_tag(), help_strings_tag = next_tag(), labels_tag = next_tag(), title_tag = next_tag();
	long row_tags[MAXIMUM_ROWS], label_tags[MAXIMUM_ROWS], spinner_tags[MAXIMUM_ROWS], values_tags[MAXIMUM_ROWS];
	char const *labels[MAXIMUM_ROWS], *help[MAXIMUM_HELP];
	struct ui_widget_definition *definition, *screen, *list;
	struct ui_widget_definition const *model;
	boolean picture = spec->picture != NONE && oxbox_xbe_menu_header_present(spec->picture);
	long index, value, help_count = 0;

	for (index = 0; index < spec->row_count && index < MAXIMUM_ROWS; index++)
	{
		row_tags[index] = next_tag();
		label_tags[index] = next_tag();
		spinner_tags[index] = next_tag();
		values_tags[index] = next_tag();
		labels[index] = spec->rows[index].label;
		for (value = 0; value < spec->rows[index].value_count && help_count < MAXIMUM_HELP; value++)
			help[help_count++] = spec->rows[index].help[value];
	}

	/* (its string lists: the labels, the title, the help, each row's values) */
	text_print(name, sizeof(name), "%s_labels", spec->name);
	instance_set(grown, STRINGS_TAG, labels_tag, name, strings_build(labels, spec->row_count, NONE, 0));
	text_print(name, sizeof(name), "%s_title", spec->name);
	instance_set(grown, STRINGS_TAG, title_tag, name, strings_build(&spec->title, 1, NONE, 0));
	text_print(name, sizeof(name), "%s_help", spec->name);
	instance_set(grown, STRINGS_TAG, help_strings_tag, name, strings_build(help, help_count, NONE, 0));
	for (index = 0; index < spec->row_count; index++)
	{
		text_print(name, sizeof(name), "%s_values_%ld", spec->name, index);
		instance_set(grown, STRINGS_TAG, values_tags[index], name,
			strings_build(spec->rows[index].values, spec->rows[index].value_count, NONE, 0));
	}

	/* (the screen: ITEM OPTIONS' children, its header and list ours) */
	model = widget_get(models->screen);
	screen = widget_copy(models->screen, model->child_widgets.count);
	if (screen)
	{
		struct ui_widget_child_reference *children = (struct ui_widget_child_reference *)screen->child_widgets.address;

		text_print(screen->name, sizeof(screen->name), "%s_screen", spec->name);
		for (index = 0; children && index < screen->child_widgets.count; index++)
		{
			if (children[index].widget_tag.index == models->header)
				reference_set(&children[index].widget_tag, WIDGET_TAG, header_tag);
			else if (children[index].widget_tag.index == models->list)
				reference_set(&children[index].widget_tag, WIDGET_TAG, list_tag);
		}
	}
	text_print(name, sizeof(name), "%s_screen", spec->name);
	instance_set(grown, WIDGET_TAG, screen_tag, name, screen);

	/* (its header: ITEM OPTIONS' with our picture, the installer's (made of Halo's letters, as ONLINE GAMES is), a copy
	of ITEM OPTIONS' bitmap that reads it (hmp_maps.c's menu_word_read: by its name, h1u\<name>_header); with none in
	the XBE, a label's look and the title's text) */
	text_print(name, sizeof(name), "%s_header", spec->name);
	if (picture)
	{
		struct bitmap_group *group = allocate(sizeof(struct bitmap_group));
		struct bitmap_data *bitmap = allocate(sizeof(struct bitmap_data));
		struct bitmap_group const *model_group = (struct bitmap_group const *)tag_get('bitm', models->header_bitmap);

		if (group && bitmap && model_group->bitmaps.count >= 1)
		{
			memcpy(group, model_group, sizeof(*group));
			memcpy(bitmap, model_group->bitmaps.address, sizeof(*bitmap));
			bitmap->tag_index = picture_tag;
			bitmap->cache_block_index = NONE;
			bitmap->hardware_format = NULL;
			bitmap->base_address = NULL;
			group->bitmaps.count = 1;
			group->bitmaps.address = bitmap;
		}
		instance_set(grown, 'bitm', picture_tag, name, group);
		definition = widget_copy(models->header, 0);
		if (definition)
		{
			text_print(definition->name, sizeof(definition->name), "%s_title", spec->name);
			reference_set(&definition->background_bitmap, 'bitm', picture_tag);
			definition->bounds.x1 += 100;      /* (a title may be longer than ITEM OPTIONS) */
		}
	}
	else
	{
		/* (a placeholder in the table: a bitmap group of no bitmaps) */
		instance_set(grown, 'bitm', picture_tag, name, allocate(sizeof(struct bitmap_group)));
		definition = widget_copy(models->labels[_row_model_yes_no], 0);
		if (definition)
		{
			rectangle2d header_bounds = widget_get(models->header)->bounds;

			text_print(definition->name, sizeof(definition->name), "%s_title", spec->name);
			definition->bounds.y0 = header_bounds.y0 + 14;
			definition->bounds.x0 = header_bounds.x0 + 14;
			definition->bounds.y1 = definition->bounds.y0 + 40;
			definition->bounds.x1 = header_bounds.x1 + 250;
			reference_set(&definition->text_label_string_list, STRINGS_TAG, title_tag);
			definition->string_list_index = 0;
		}
	}
	text_print(name, sizeof(name), "%s_title", spec->name);
	instance_set(grown, WIDGET_TAG, header_tag, name, definition);

	/* (its list: ITEM OPTIONS', our rows, its help ours, and our functions to show and keep the values) */
	list = widget_copy(models->list, spec->row_count);
	if (list)
	{
		static short const events[3] = { _event_created, _event_a_button, _event_start_button };
		struct ui_widget_child_reference const *first =
			(struct ui_widget_child_reference const *)widget_get(models->list)->child_widgets.address;
		long flags[3], widgets[3] = { NONE, NONE, NONE };
		short functions[3];

		flags[0] = 1L << _event_handler_run_function_bit;
		flags[1] = flags[2] = (1L << _event_handler_run_function_bit) | (1L << _event_handler_go_back_bit);
		functions[0] = MENU_FUNCTION_BASE + spec->load_function;
		functions[1] = functions[2] = MENU_FUNCTION_BASE + spec->save_function;
		text_print(list->name, sizeof(list->name), "%s_list", spec->name);
		/* (its help: ITEM OPTIONS' text box, our lines; the list's game data input picks the line, as ITEM OPTIONS'
		does: the rows' values in order) */
		reference_set(&list->extended_description_widget, WIDGET_TAG, help_tag);
		handlers_set(list, 3, events, flags, functions, widgets);
		for (index = 0; index < spec->row_count; index++)
			child_set(list, index, row_tags[index], first->horizontal_offset,
				(short)(first->vertical_offset + index * ROW_STEP));
	}
	text_print(name, sizeof(name), "%s_list", spec->name);
	instance_set(grown, WIDGET_TAG, list_tag, name, list);

	definition = widget_copy(models->help, 0);
	if (definition)
	{
		text_print(definition->name, sizeof(definition->name), "%s_help", spec->name);
		reference_set(&definition->text_label_string_list, STRINGS_TAG, help_strings_tag);
		definition->string_list_index = 0;
	}
	text_print(name, sizeof(name), "%s_help", spec->name);
	instance_set(grown, WIDGET_TAG, help_tag, name, definition);

	/* (each row: a copy of one of ITEM OPTIONS' rows, for its spinner's width) */
	for (index = 0; index < spec->row_count; index++)
	{
		short kind = spec->rows[index].model;
		struct ui_widget_definition *row = widget_copy(models->rows[kind], 2);
		struct ui_widget_definition *label = widget_copy(models->labels[kind], 0);
		struct ui_widget_definition *spinner = widget_copy(models->spinners[kind], 0);

		if (row)
		{
			child_set(row, 0, label_tags[index], 0, 0);
			child_set(row, 1, spinner_tags[index], models->spinner_x[kind], models->spinner_y[kind]);
		}
		if (label)
		{
			reference_set(&label->text_label_string_list, STRINGS_TAG, labels_tag);
			label->string_list_index = (short)index;
		}
		if (spinner)
			reference_set(&spinner->text_label_string_list, STRINGS_TAG, values_tags[index]);
		text_print(name, sizeof(name), "%s_row", spec->name);
		instance_set(grown, WIDGET_TAG, row_tags[index], name, row);
		text_print(name, sizeof(name), "%s_label", spec->name);
		instance_set(grown, WIDGET_TAG, label_tags[index], name, label);
		text_print(name, sizeof(name), "%s_spinner", spec->name);
		instance_set(grown, WIDGET_TAG, spinner_tags[index], name, spinner);
	}
	return screen_tag;
}

/* ---- the gametype editor's VEHICLE OPTIONS */

static char const *const yes_no_values[2] = { "YES", "NO" };
static char const *const vehicle_option_labels[VEHICLE_OPTION_ROWS] =
	{ "SHARED VEHICLES:", "LIGHT VEHICLES:", "MEDIUM VEHICLES:", "HEAVY VEHICLES:", "FLYING VEHICLES:", "TURRETS:" };
static char const *const vehicle_option_counts[NUMBER_OF_VEHICLE_CATEGORY_COUNTS] =
	{ "ALL", "NONE", "1", "2", "3", "4", "6", "8" };
/* each category, for the help: a vehicle, vehicles, and its kind */
static char const *const vehicle_help_names[NUMBER_OF_VEHICLE_CATEGORIES][3] = {
	{ "light vehicle", "light vehicles", "Ghosts" },
	{ "medium vehicle", "medium vehicles", "Warthogs" },
	{ "heavy vehicle", "heavy vehicles", "Scorpions" },
	{ "flying vehicle", "flying vehicles", "Banshees" },
	{ "turret", "turrets", "gun turrets" },
};
static char const vehicle_options_description[] =
	"Choose how many vehicles of\r\neach kind appear, and whether\r\nenemies can ride together.\r\n\r\nThis gametype:";

/* its rows, their help lines made (lines of 48 characters at most: the help box's width) */
static void vehicle_rows(struct menu_row *rows, char (*lines)[HELP_SIZE], char const **help)
{
	long category, count, at = 0;

	rows[0].label = vehicle_option_labels[0];
	rows[0].model = _row_model_yes_no;
	rows[0].value_count = 2;
	rows[0].values = yes_no_values;
	rows[0].help = help;
	joined(lines[at], "Players on different teams can ride in the same\r\n",
		"vehicle (in free for all, anyone with anyone).", NULL, NULL, NULL, NULL, NULL, NULL);
	help[at] = lines[at], at++;
	joined(lines[at], "Only teammates can ride in the same vehicle.", NULL, NULL, NULL, NULL, NULL, NULL, NULL);
	help[at] = lines[at], at++;
	for (category = 0; category < NUMBER_OF_VEHICLE_CATEGORIES; category++)
	{
		char const *const *names = vehicle_help_names[category];
		struct menu_row *row = &rows[category + 1];

		row->label = vehicle_option_labels[category + 1];
		row->model = _row_model_wide;
		row->value_count = NUMBER_OF_VEHICLE_CATEGORY_COUNTS;
		row->values = vehicle_option_counts;
		row->help = help + at;
		for (count = 0; count < NUMBER_OF_VEHICLE_CATEGORY_COUNTS; count++)
		{
			if (count == _vehicle_category_count_all)
				joined(lines[at], "All of the map's ", names[1], " appear\r\n(", names[2],
					" and the like), as the map places them.", NULL, NULL, NULL);
			else if (count == _vehicle_category_count_none)
				joined(lines[at], "No ", names[1], " (", names[2], " and the like)\r\nappear on this map.", NULL, NULL,
					NULL);
			else
				joined(lines[at], "Each team gets ", vehicle_option_counts[count], " ",
					names[count == _vehicle_category_count_1 ? 0 : 1], " (", names[2],
					" and\r\nthe like), shuffled each game; both teams match.", NULL);
			help[at] = lines[at], at++;
		}
	}
}

/* the editor's row, opening the screen, before SAVE CHANGES; the editor's description gets its line, and its line
under the list moves down with it */
/* SELECT CAMPAIGN, when there's a campaign besides Halo's (port/linux/game/hmp_maps.c): the level select's screen copied,
with the installer's header (made of Halo's letters, as OPTIONS' is) and a copy of its list whose cards are the campaigns
(Halo's first: ui_widget_game_data_input_functions.c draws them) and whose A opens the level select, which then shows
the campaign chosen's levels. The profile screens that open the level select (one player's, and player 2's for co-op),
and a new profile's (which opens CHOOSE DIFFICULTY for the Pillar of Autumn), open it instead, in ui.map's loaded copy.
With no other campaign, nothing changes */
static void campaign_picker_build(struct cache_file_tag_instance *grown)
{
	/* (the screens that lead on to the level select, or for a new profile straight to CHOOSE DIFFICULTY) */
	static char const *const profile_screens[] = { PROFILES_SOLO,
		"ui\\shell\\main_menu\\multiplayer_type_select\\coop\\player2_profile_select_screen",
		"ui\\shell\\main_menu\\new_campaign_saving_profile" };
	long difficulty_screen = tag_loaded(WIDGET_TAG, "ui\\shell\\main_menu\\difficulty_select\\difficulty_select_list_screen");
	long level_screen, level_list, level_header, screen_tag, list_tag, header_tag, picture_tag, index, k;
	struct ui_widget_definition *screen, *list, *header;
	struct ui_widget_child_reference *children;
	long campaigns = hmp_campaigns_count();

	if (oxbox_menus.failed || campaigns <= 0)
		return;
	level_screen = tag_loaded(WIDGET_TAG, LEVELS_SCREEN);
	level_list = tag_loaded(WIDGET_TAG, LEVELS_LIST);
	level_header = tag_loaded(WIDGET_TAG, LEVELS_HEADER);
	if (level_screen == NONE || level_list == NONE || level_header == NONE || widget_get(level_list)->type !=
		_widget_type_spinner_list || widget_get(level_list)->child_widgets.count != 3)
	{
		platform_log("menus: the level select isn't as expected: SELECT CAMPAIGN isn't added");
		return;
	}
	screen_tag = next_tag();
	list_tag = next_tag();
	header_tag = next_tag();
	picture_tag = next_tag();

	/* (its list: the level select's, its cards the same, its functions ours: made, and A opening the level select) */
	list = widget_copy(level_list, 3);
	if (list)
	{
		static short const events[4] = { _event_created, _event_deleted, _event_a_button, _event_start_button };
		long flags[4], widgets[4];
		short functions[4];

		strncpy(list->name, "select_campaign_list", sizeof(list->name) - 1);
		flags[0] = flags[1] = FLAG(_event_handler_run_function_bit);
		flags[2] = flags[3] = FLAG(_event_handler_run_function_bit) | FLAG(_event_handler_open_widget_bit);
		functions[0] = MENU_FUNCTION_BASE + _menu_function_campaign_picker_created;
		functions[1] = _event_handler_function_dispose_sp_level_list;
		functions[2] = functions[3] = MENU_FUNCTION_BASE + _menu_function_campaign_picker_chosen;
		widgets[0] = widgets[1] = NONE;
		widgets[2] = widgets[3] = level_screen;
		handlers_set(list, 4, events, flags, functions, widgets);
	}
	instance_set(grown, WIDGET_TAG, list_tag, "select_campaign_list", list);

	/* (its header: the level select's, with the installer's SELECT CAMPAIGN; none in the XBE, LOAD LEVEL's) */
	header = widget_copy(level_header, widget_get(level_header)->child_widgets.count);
	if (header && oxbox_xbe_menu_header_present(2))
	{
		long model_bitmap = header->background_bitmap.index;
		struct bitmap_group const *model_group = model_bitmap == NONE ? NULL :
			(struct bitmap_group const *)tag_get('bitm', model_bitmap);
		struct bitmap_group *group = allocate(sizeof(struct bitmap_group));
		struct bitmap_data *bitmap = allocate(sizeof(struct bitmap_data));

		if (model_group && group && bitmap && model_group->bitmaps.count >= 1)
		{
			memcpy(group, model_group, sizeof(*group));
			memcpy(bitmap, model_group->bitmaps.address, sizeof(*bitmap));
			bitmap->tag_index = picture_tag;
			bitmap->cache_block_index = NONE;
			bitmap->hardware_format = NULL;
			bitmap->base_address = NULL;
			group->bitmaps.count = 1;
			group->bitmaps.address = bitmap;
			instance_set(grown, 'bitm', picture_tag, "select_campaign_header", group);
			reference_set(&header->background_bitmap, 'bitm', picture_tag);
		}
		else
			instance_set(grown, 'bitm', picture_tag, "select_campaign_header", allocate(sizeof(struct bitmap_group)));
	}
	else
	{
		platform_log("menus: no SELECT CAMPAIGN header in the XBE (an installer before 42 made it): LOAD LEVEL's shows");
		instance_set(grown, 'bitm', picture_tag, "select_campaign_header", allocate(sizeof(struct bitmap_group)));
	}
	if (header)
	{
		strncpy(header->name, "select_campaign_title", sizeof(header->name) - 1);
		/* (as wide as its picture: LOAD LEVEL's is narrower than SELECT CAMPAIGN) */
		if (header->bounds.x0 + 512 <= 640)
			header->bounds.x1 = header->bounds.x0 + 512;
	}
	instance_set(grown, WIDGET_TAG, header_tag, "select_campaign_title", header);

	/* (the screen: the level select's, its list and header ours) */
	screen = widget_copy(level_screen, widget_get(level_screen)->child_widgets.count);
	if (screen)
	{
		strncpy(screen->name, "select_campaign_screen", sizeof(screen->name) - 1);
		children = (struct ui_widget_child_reference *)screen->child_widgets.address;
		for (index = 0; children && index < screen->child_widgets.count; index++)
		{
			if (children[index].widget_tag.index == level_list)
				reference_set(&children[index].widget_tag, WIDGET_TAG, list_tag);
			else if (children[index].widget_tag.index == level_header)
				reference_set(&children[index].widget_tag, WIDGET_TAG, header_tag);
		}
	}
	instance_set(grown, WIDGET_TAG, screen_tag, "select_campaign_screen", screen);
	if (oxbox_menus.failed)
		return;

	/* (the profile screens open it in place of the level select, and a new profile's last screen in place of CHOOSE
	DIFFICULTY: their handlers copied, in ui.map's loaded copy) */
	for (k = 0; k < (long)NUMBEROF(profile_screens); k++)
	{
		long profile = tag_loaded(WIDGET_TAG, profile_screens[k]);
		struct ui_widget_definition *definition = profile == NONE ? NULL : widget_get(profile);
		struct ui_widget_event_handler_reference *handlers;
		long count = definition ? definition->event_handlers.count : 0;

		if (!count || !(handlers = allocate(count * sizeof(*handlers))))
			continue;
		memcpy(handlers, definition->event_handlers.address, count * sizeof(*handlers));
		for (index = 0; index < count; index++)
		{
			if (handlers[index].widget_tag.index == level_screen || (k == 2 && difficulty_screen != NONE &&
				handlers[index].widget_tag.index == difficulty_screen))
				reference_set(&handlers[index].widget_tag, WIDGET_TAG, screen_tag);
		}
		definition->event_handlers.address = handlers;
	}
	platform_log("menus: SELECT CAMPAIGN added (%ld campaigns besides Halo's)", campaigns);
#if defined(OXBOX_TEST_MEMORY_STEPS)
	{ unsigned long oxbox_free_kb(void); platform_log("memory step: menus: %lu KB free", oxbox_free_kb()); }
#endif
}

/* no campaign to play (Halo's levels weren't installed: the installer's "Campaign: Not included"; and none imported): the
main menu without CAMPAIGN, its other items each a place up, in ui.map's loaded copy (its list's extended description is
an empty widget: the index it follows doesn't matter) */
static void main_menu_without_campaign(void)
{
	long list_index = tag_loaded(WIDGET_TAG, "ui\\shell\\main_menu\\main_menu_select_list");
	long campaign = tag_loaded(WIDGET_TAG, "ui\\shell\\main_menu\\main_menu_item_load_camp");
	struct ui_widget_definition *list;
	struct ui_widget_child_reference *old, *children;
	long count, k, n = 0;

	if (oxbox_menus.failed || list_index == NONE || campaign == NONE || hmp_campaign_playable())
		return;
	list = widget_get(list_index);
	count = list->child_widgets.count;
	old = (struct ui_widget_child_reference *)list->child_widgets.address;
	if (count < 2 || count > 16 || !(children = allocate(count * sizeof(*children))))
		return;
	for (k = 0; k < count; k++)
	{
		if (old[k].widget_tag.index == campaign)
			continue;
		children[n] = old[k];
		/* (in the place of the one before it) */
		children[n].vertical_offset = old[n].vertical_offset;
		children[n].horizontal_offset = old[n].horizontal_offset;
		n++;
	}
	if (n == count)
		return;
	list->child_widgets.count = n;
	list->child_widgets.address = children;
	platform_log("menus: no campaign to play: CAMPAIGN taken off the main menu");
}

static void vehicle_editor_patch(struct cache_file_tag_instance *grown, long screen_tag)
{
	long edit_list = found(WIDGET_TAG, EDIT_LIST), edit_row = found(WIDGET_TAG, EDIT_ROW);
	long description_text = found(WIDGET_TAG, EDIT_DESCRIPTION_TEXT);
	long row_position, save_position, editor_row_tag, description_tag, title_tag, index;
	struct ui_widget_definition *editor_list, *definition;
	struct ui_widget_definition const *model;
	struct ui_widget_child_reference *edit_children;
	char const *strings[1];

	if (oxbox_menus.failed)
		return;
	model = widget_get(edit_list);
	row_position = child_position(model, edit_row);
	if (row_position == NONE || row_position + 1 >= model->child_widgets.count)
	{
		platform_log("menus: the gametype editor's list isn't as expected: VEHICLE OPTIONS isn't added");
		return;
	}
	save_position = row_position + 1;          /* (SAVE CHANGES, after INDICATOR OPTIONS) */
	editor_row_tag = next_tag();
	description_tag = next_tag();
	title_tag = next_tag();
	strings[0] = vehicle_options_description;
	instance_set(grown, STRINGS_TAG, description_tag, "playlist_edit_descriptions",
		strings_build(strings, 1, widget_get(description_text)->text_label_string_list.index, row_position + 1));
	strings[0] = "VEHICLE OPTIONS";
	instance_set(grown, STRINGS_TAG, title_tag, "playlist_edit_vehicles", strings_build(strings, 1, NONE, 0));

	/* (the editor's row: a copy of INDICATOR OPTIONS', a row lower, opening our screen) */
	definition = widget_copy(edit_row, 0);
	if (definition)
	{
		struct ui_widget_event_handler_reference *handlers;
		long count = definition->event_handlers.count;

		strncpy(definition->name, "playlist_edit_vehicles_item", sizeof(definition->name) - 1);
		definition->bounds.y0 += EDIT_ROW_STEP;
		definition->bounds.y1 += EDIT_ROW_STEP;
		reference_set(&definition->text_label_string_list, STRINGS_TAG, title_tag);
		definition->string_list_index = 0;
		handlers = count ? allocate(count * sizeof(*handlers)) : NULL;
		if (handlers)
		{
			memcpy(handlers, definition->event_handlers.address, count * sizeof(*handlers));
			for (index = 0; index < count; index++)
			{
				if (TEST_FLAG(handlers[index].flags, _event_handler_open_widget_bit))
					reference_set(&handlers[index].widget_tag, WIDGET_TAG, screen_tag);
			}
		}
		definition->event_handlers.address = handlers;
	}
	instance_set(grown, WIDGET_TAG, editor_row_tag, "playlist_edit_vehicles_item", definition);
	if (oxbox_menus.failed)
		return;

	/* the map's own, changed in its loaded copy (as loaded again each time) */
	editor_list = widget_get(edit_list);
	edit_children = allocate((editor_list->child_widgets.count + 1) * sizeof(*edit_children));
	if (!edit_children)
		return;
	{
		struct ui_widget_child_reference const *old =
			(struct ui_widget_child_reference const *)editor_list->child_widgets.address;
		long count = editor_list->child_widgets.count;

		memcpy(edit_children, old, save_position * sizeof(*edit_children));
		edit_children[save_position] = old[row_position];
		reference_set(&edit_children[save_position].widget_tag, WIDGET_TAG, editor_row_tag);
		memcpy(edit_children + save_position + 1, old + save_position, (count - save_position) * sizeof(*edit_children));
		for (index = save_position + 1; index <= count; index++)
			edit_children[index].vertical_offset += EDIT_ROW_STEP;
		editor_list->child_widgets.count = count + 1;
		editor_list->child_widgets.address = edit_children;
	}
	reference_set(&widget_get(description_text)->text_label_string_list, STRINGS_TAG, description_tag);
	{
		long edit_screen = tag_loaded(WIDGET_TAG, EDIT_SCREEN);
		struct ui_widget_definition *screen_definition = edit_screen == NONE ? NULL : widget_get(edit_screen);
		struct ui_widget_child_reference *children = screen_definition ?
			allocate(screen_definition->child_widgets.count * sizeof(*children)) : NULL;

		if (children)
		{
			memcpy(children, screen_definition->child_widgets.address,
				screen_definition->child_widgets.count * sizeof(*children));
			for (index = 0; index < screen_definition->child_widgets.count; index++)
			{
				char const *child_name = children[index].widget_tag.index == NONE ? "" :
					tag_get_name(children[index].widget_tag.index);
				long length = (long)strlen(child_name);

				if (length >= 8 && !strcmp(child_name + length - 8, "blueline"))
					children[index].vertical_offset += EDIT_ROW_STEP;
			}
			screen_definition->child_widgets.address = children;
		}
	}
	oxbox_menus.edit_list_index = edit_list;
	oxbox_menus.edit_row_position = save_position;
}

/* ---- the profile's ADVANCED CONTROLS: H1U's TICK DELAY rows (v1.342), copies of CONTROLLER VIBRATION's after
AUTOCENTER (TICK DELAY IN's spinner wider); ui_widget_event_handler_functions.c shows and keeps them (the profile's
flags) */

static char const *const input_delay_labels[INPUT_DELAY_ROWS] = { "TICK DELAY:", "TICK DELAY IN:" };
static char const *const input_delay_ticks[4] = { "0", "1", "2", "3" };
static char const *const input_delay_where[4] = { "NONE", "CAMPAIGN", "MULTIPLAYER", "BOTH" };
/* (the help line of each value, after the screen's own: game_options_menu_update_text_desc counts them in order) */
static char const *const input_delay_help[4 + 4] = {
	"Your shots and moves happen as soon as you\r\npress, with no tick delay.",
	"Your shots and moves happen 1 tick later, as on a\r\nretail system link host. Your view still turns.",
	"Your shots and moves happen 2 ticks later, as on a\r\nretail system link client. Your view still turns.",
	"Your shots and moves happen 3 ticks later, as on a\r\nretail client further away. Your view still turns.",
	"No tick delay anywhere.",
	"Tick delay in campaign levels only, alone\r\nor in co-op.",
	"Tick delay in multiplayer games only: split\r\nscreen, system link and online.",
	"Tick delay in campaign levels and\r\nmultiplayer games." };
static char const *const input_delay_names[INPUT_DELAY_ROWS][5] = {
	{ "input_delay_labels", "var_input_delay", "input_delay_label", "input_delay_spinner", "op_input_delay" },
	{ "input_delay_in_labels", "var_input_delay_in", "input_delay_in_label", "input_delay_in_spinner",
		"op_input_delay_in" } };

static void input_delay_patch(struct cache_file_tag_instance *grown)
{
	long list = found(WIDGET_TAG, ADVANCED_LIST), model = found(WIDGET_TAG, ADVANCED_ROW);
	long label, spinner, row;
	short spinner_x, spinner_y;
	struct ui_widget_definition *list_definition;
	struct ui_widget_child_reference *children;
	struct ui_widget_child_reference const *old;

	if (oxbox_menus.failed)
		return;
	list_definition = widget_get(list);
	if (list_definition->child_widgets.count != ADVANCED_ROWS || !row_parts(model, &label, &spinner, &spinner_x, &spinner_y))
	{
		platform_log("menus: ADVANCED CONTROLS isn't as expected: TICK DELAY isn't added");
		return;
	}
	old = (struct ui_widget_child_reference const *)list_definition->child_widgets.address;
	children = allocate((ADVANCED_ROWS + INPUT_DELAY_ROWS) * sizeof(*children));
	if (!children)
		return;
	memcpy(children, old, ADVANCED_ROWS * sizeof(*children));
	for (row = 0; row < INPUT_DELAY_ROWS; row++)
	{
		long label_strings = next_tag(), value_strings = next_tag(), label_tag = next_tag(), spinner_tag = next_tag();
		long row_tag = next_tag(), index;
		char const *strings[1];
		struct ui_widget_definition *definition;

		strings[0] = input_delay_labels[row];
		instance_set(grown, STRINGS_TAG, label_strings, input_delay_names[row][0], strings_build(strings, 1, NONE, 0));
		instance_set(grown, STRINGS_TAG, value_strings, input_delay_names[row][1],
			row ? strings_build(input_delay_where, 4, NONE, 0) : strings_build(input_delay_ticks, 4, NONE, 0));
		definition = widget_copy(label, 0);
		if (definition)
		{
			reference_set(&definition->text_label_string_list, STRINGS_TAG, label_strings);
			definition->string_list_index = 0;
		}
		instance_set(grown, WIDGET_TAG, label_tag, input_delay_names[row][2], definition);
		definition = widget_copy(spinner, 0);
		if (definition && row)
		{
			definition->bounds.x1 += INPUT_DELAY_SPINNER_WIDER;
			definition->list_footer_bounds.x0 += INPUT_DELAY_SPINNER_WIDER;   /* (its right arrow, to the new edge) */
			definition->list_footer_bounds.x1 += INPUT_DELAY_SPINNER_WIDER;
		}
		if (definition)
		{
			reference_set(&definition->text_label_string_list, STRINGS_TAG, value_strings);
			definition->string_list_index = 0;
		}
		instance_set(grown, WIDGET_TAG, spinner_tag, input_delay_names[row][3], definition);
		definition = widget_copy(model, widget_get(model)->child_widgets.count);
		if (definition)
		{
			struct ui_widget_child_reference const *parts =
				(struct ui_widget_child_reference const *)widget_get(model)->child_widgets.address;

			strncpy(definition->name, input_delay_names[row][4], sizeof(definition->name) - 1);
			for (index = 0; index < definition->child_widgets.count; index++)
			{
				if (parts[index].widget_tag.index == spinner)
					child_set(definition, index, spinner_tag, (short)(spinner_x - (row ? INPUT_DELAY_SPINNER_WIDER / 2 : 0)), spinner_y);
				else if (parts[index].widget_tag.index == label)
					child_set(definition, index, label_tag, parts[index].horizontal_offset, parts[index].vertical_offset);
			}
		}
		instance_set(grown, WIDGET_TAG, row_tag, input_delay_names[row][4], definition);
		children[ADVANCED_ROWS + row] = old[ADVANCED_ROWS - 1];
		reference_set(&children[ADVANCED_ROWS + row].widget_tag, WIDGET_TAG, row_tag);
		children[ADVANCED_ROWS + row].vertical_offset =
			(short)(old[ADVANCED_ROWS - 1].vertical_offset + (row + 1) * ROW_STEP);
	}
	{
		long help = list_definition->extended_description_widget.index;
		long help_strings = next_tag();
		long existing = help == NONE ? NONE : widget_get(help)->text_label_string_list.index;

		if (existing == NONE || unicode_string_list_definition_get(existing)->strings.count != ADVANCED_HELP_LINES)
			platform_log("menus: ADVANCED CONTROLS' help isn't as expected: TICK DELAY has none");
		else
		{
			instance_set(grown, STRINGS_TAG, help_strings, "advanced_controls_help",
				strings_build(input_delay_help, 4 + 4, existing, ADVANCED_HELP_LINES));
			if (!oxbox_menus.failed)
				reference_set(&widget_get(help)->text_label_string_list, STRINGS_TAG, help_strings);
		}
	}
	if (oxbox_menus.failed)
		return;
	list_definition->child_widgets.count = ADVANCED_ROWS + INPUT_DELAY_ROWS;
	list_definition->child_widgets.address = children;
}

/* ---- the main menu's OPTIONS (hmp_game.c opens it, and keeps the settings: hmp_options_get, hmp_options_set) */

static char const *const options_labels[OPTIONS_ROWS] =
	{ "SCREEN SHAPE:", "ATTRACT MODE:", "ATTRACT MODE WAIT:", "KEEP DOWNLOADS UNDER:", "TALKING TIMERS:",
	"CHECK FOR UPDATES:", "INSTALLER:", "SEND LOGS:" };
static char const *const options_shape_values[3] = { "AS THE DASHBOARD", "4:3", "WIDESCREEN" };
static char const *const options_shape_help[3] = {
	"The screen shape the Xbox dashboard's settings\r\nsay (the dashboard's Settings, Video).",
	"A standard 4:3 picture, whatever the dashboard\r\nsays.",
	"A 16:9 widescreen picture, whatever the dashboard\r\nsays." };
static char const *const options_attract_values[3] = { "SHOWCASE", "HALO'S MOVIES", "OFF" };
static char const *const options_attract_help[3] = {
	"Left on the main menu, the showcase starts: a\r\nmatch between bots on one of your maps.",
	"Left on the main menu, Halo's own movies play.",
	"Nothing plays, however long the main menu is\r\nleft alone." };
static char const *const options_wait_values[4] = { "30 SECONDS", "1 MINUTE", "2 MINUTES", "5 MINUTES" };
static char const *const options_wait_help[4] = {
	"The attract mode starts after 30 seconds on the\r\nmain menu with nothing pressed.",
	"The attract mode starts after a minute on the\r\nmain menu with nothing pressed.",
	"The attract mode starts after 2 minutes on the\r\nmain menu with nothing pressed.",
	"The attract mode starts after 5 minutes on the\r\nmain menu with nothing pressed." };
static char const *const options_downloads_values[5] = { "300 MB", "600 MB", "1 GB", "2 GB", "NO LIMIT" };
static char const *const options_downloads_help[5] = {
	"Downloaded maps are kept under 300 MB: older\r\nones go when you say (never your favorites).",
	"Downloaded maps are kept under 600 MB: older\r\nones go when you say (never your favorites).",
	"Downloaded maps are kept under 1 GB: older\r\nones go when you say (never your favorites).",
	"Downloaded maps are kept under 2 GB: older\r\nones go when you say (never your favorites).",
	"Downloaded maps are kept until the drive is\r\nfull. The map list's DOWNLOADED sort lists them." };
/* (v1.297: a map's voice calling the minutes and its beeps, as CE Digsite's maps have: hs.c finds them) */
static char const *const options_timers_values[2] = { "OFF", "ON" };
static char const *const options_timers_help[2] = {
	"Maps with a talking timer (a voice calling the\r\nminutes, beeps) keep it quiet on this Xbox.",
	"Maps with a talking timer call the minutes and\r\nbeep on this Xbox (not in the attract mode)." };
static char const *const options_updates_values[1] = { "NOW" };
static char const *const options_updates_help[1] = {
	"Press A to look online for a newer release now.\r\nIt's looked for at every startup too." };
static char const *const options_installer_values[1] = { "OPEN" };
static char const *const options_installer_help[1] = {
	"Press A for the installer: new maps and map\r\npacks, Send logs. Its Play brings you back." };
/* (Llama: just this; the installer masks internet and network card addresses before it sends, installer 80) */
static char const *const options_logs_values[1] = { "NOW" };
static char const *const options_logs_help[1] = { "Press A to send your logs to the developers." };

static void options_rows(struct menu_row *rows)
{
	rows[0].label = options_labels[0], rows[0].model = _row_model_widest, rows[0].value_count = 3;
	rows[0].values = options_shape_values, rows[0].help = (char const **)options_shape_help;
	rows[1].label = options_labels[1], rows[1].model = _row_model_widest, rows[1].value_count = 3;
	rows[1].values = options_attract_values, rows[1].help = (char const **)options_attract_help;
	rows[2].label = options_labels[2], rows[2].model = _row_model_widest, rows[2].value_count = 4;
	rows[2].values = options_wait_values, rows[2].help = (char const **)options_wait_help;
	rows[3].label = options_labels[3], rows[3].model = _row_model_widest, rows[3].value_count = 5;
	rows[3].values = options_downloads_values, rows[3].help = (char const **)options_downloads_help;
	rows[4].label = options_labels[4], rows[4].model = _row_model_yes_no, rows[4].value_count = 2;
	rows[4].values = options_timers_values, rows[4].help = (char const **)options_timers_help;
	rows[5].label = options_labels[5], rows[5].model = _row_model_yes_no, rows[5].value_count = 1;
	rows[5].values = options_updates_values, rows[5].help = (char const **)options_updates_help;
	rows[6].label = options_labels[6], rows[6].model = _row_model_wide, rows[6].value_count = 1;
	rows[6].values = options_installer_values, rows[6].help = (char const **)options_installer_help;
	rows[7].label = options_labels[7], rows[7].model = _row_model_yes_no, rows[7].value_count = 1;
	rows[7].values = options_logs_values, rows[7].help = (char const **)options_logs_help;
}

static void menus_build(void)
{
	long existing, index;
	struct cache_file_tag_instance *instances = cache_files_tag_instances(&existing);
	struct cache_file_tag_instance *grown;
	struct menu_models models;
	struct menu_row vehicle[VEHICLE_OPTION_ROWS], options[OPTIONS_ROWS];
	struct menu_screen spec;
	char (*lines)[HELP_SIZE];
	char const **help;
	long vehicle_screen;
	static char const *const row_names[NUMBER_OF_ROW_MODELS] = { ITEMS_YES_NO_ROW, ITEMS_WIDE_ROW, ITEMS_WIDEST_ROW };

	if (oxbox_menus.failed || !instances || existing <= 0 || existing > 0xFFFF - MAXIMUM_ADDED_TAGS)
		return;
	models.screen = found(WIDGET_TAG, ITEMS_SCREEN);
	models.list = found(WIDGET_TAG, ITEMS_LIST);
	models.header = found(WIDGET_TAG, ITEMS_HEADER);
	models.help = found(WIDGET_TAG, ITEMS_HELP);
	models.header_bitmap = found('bitm', ITEMS_HEADER_BITMAP);
	for (index = 0; index < NUMBER_OF_ROW_MODELS; index++)
	{
		models.rows[index] = found(WIDGET_TAG, row_names[index]);
		if (oxbox_menus.failed || !row_parts(models.rows[index], &models.labels[index], &models.spinners[index],
			&models.spinner_x[index], &models.spinner_y[index]))
		{
			platform_log("menus: ITEM OPTIONS' rows aren't as expected: Halo 1 Unlimited's screens aren't added");
			oxbox_menus.failed = TRUE;
			return;
		}
	}

	/* (the table, grown: every tag keeps its index, ours after them) */
	grown = allocate((existing + MAXIMUM_ADDED_TAGS) * sizeof(*grown));
	lines = allocate(VEHICLE_HELP_LINES * HELP_SIZE);
	help = allocate(VEHICLE_HELP_LINES * sizeof(*help));
	if (!grown || !lines || !help)
		return;
	memcpy(grown, instances, existing * sizeof(*grown));
	for (index = 0; index < existing; index++)
	{
		long salt = (unsigned long)instances[index].tag_index >> 16;

		if (salt > oxbox_menus.first_salt)
			oxbox_menus.first_salt = salt;
	}
	oxbox_menus.first_salt++;
	oxbox_menus.first_index = existing;

	vehicle_rows(vehicle, lines, help);
	spec.name = "vehicle_options", spec.title = "VEHICLE OPTIONS", spec.picture = 0;
	spec.row_count = VEHICLE_OPTION_ROWS, spec.rows = vehicle;
	spec.load_function = _menu_function_vehicle_options_load, spec.save_function = _menu_function_vehicle_options_save;
	vehicle_screen = screen_build(grown, &models, &spec);
	options_rows(options);
	spec.name = "options", spec.title = "OPTIONS", spec.picture = 1;
	spec.row_count = OPTIONS_ROWS, spec.rows = options;
	spec.load_function = _menu_function_options_load, spec.save_function = _menu_function_options_save;
	screen_build(grown, &models, &spec);
	if (oxbox_menus.failed || oxbox_menus.next > MAXIMUM_ADDED_TAGS)
		return;
	vehicle_editor_patch(grown, vehicle_screen);
	if (oxbox_menus.failed || oxbox_menus.next > MAXIMUM_ADDED_TAGS)
		return;
	input_delay_patch(grown);
	if (oxbox_menus.failed || oxbox_menus.next > MAXIMUM_ADDED_TAGS)
		return;
	campaign_picker_build(grown);
	if (oxbox_menus.failed || oxbox_menus.next > MAXIMUM_ADDED_TAGS)
		return;
	main_menu_without_campaign();

	oxbox_menus.count = oxbox_menus.next;
	oxbox_menus.original_instances = instances;
	oxbox_menus.original_count = existing;
	cache_files_set_tag_instances(grown, existing + oxbox_menus.count);
	platform_log("menus: VEHICLE OPTIONS and OPTIONS added (%ld tags)", oxbox_menus.count);
#if defined(OXBOX_TEST_MEMORY_STEPS)
	{ unsigned long oxbox_free_kb(void); platform_log("memory step: menus: %lu KB free", oxbox_free_kb()); }
#endif
}

/* a list's rows' spinners, in order (count at most) */
static long spinners_of(struct menu_widget_instance *list, struct menu_widget_instance **spinners, long count)
{
	struct menu_widget_instance *row;
	long found_count = 0;

	for (row = list ? list->child : NULL; row && found_count < count; row = row->next)
	{
		struct menu_widget_instance *child = row->child;

		while (child && child->type != _widget_type_spinner_list)
			child = child->next;
		if (child)
			spinners[found_count++] = child;
	}
	return found_count;
}

static boolean vehicle_options_function(struct menu_widget_instance *list, boolean save)
{
	struct game_variant_options *options = player_ui_get_edit_playlist_options();
	struct menu_widget_instance *spinners[VEHICLE_OPTION_ROWS];
	long index, bits;

	if (!options || spinners_of(list, spinners, VEHICLE_OPTION_ROWS) != VEHICLE_OPTION_ROWS)
	{
		platform_log("menus: VEHICLE OPTIONS has no gametype being edited, or not its rows");
		return FALSE;
	}
	bits = options->vehicle_categories[0] | (options->vehicle_categories[1] << 8);
	if (!save)
	{
		spinners[0]->selected_index = options->shared_vehicles ? 0 : 1;
		for (index = 0; index < NUMBER_OF_VEHICLE_CATEGORIES; index++)
			spinners[index + 1]->selected_index = (short)VEHICLE_CATEGORY_COUNT(options, index);
		return TRUE;
	}
	options->shared_vehicles = spinners[0]->selected_index == 0;
	for (index = 0; index < NUMBER_OF_VEHICLE_CATEGORIES; index++)
	{
		long count = spinners[index + 1]->selected_index;

		if (count < 0 || count >= NUMBER_OF_VEHICLE_CATEGORY_COUNTS)
			count = _vehicle_category_count_all;
		bits = (bits & ~(7L << (3 * index))) | (count << (3 * index));
	}
	options->vehicle_categories[0] = (byte)bits;
	options->vehicle_categories[1] = (byte)(bits >> 8);
	return TRUE;
}

extern int oxbox_disc;   /* (v1.307: 1 the game was started from a disc, 2 its update in T:\\update: oxbox_entry.c) */

/* OPTIONS > INSTALLER's A: the installer that last started the game (above); returns only when it couldn't */
static void options_start_installer_named(void);

static void options_start_installer(void)
{
	/* (v1.307: a disc's game: the newest installer it has, the update's copy in T:\\update\\updater when that's what
	runs, else the disc's own; the disc's updater\\installer.txt was the install's it was made from, not this console's) */
	if (oxbox_disc)
	{
		void oxbox_launch_title(char const *launch);
		void display_error_text_deferred(wchar_t const *text, short local_player_index);   /* (interface/ui_widget.c) */

		platform_log("options: the %s installer", oxbox_disc == 2 ? "update's" : "disc's");
		oxbox_launch_title(NULL);
		platform_log("options: the installer didn't start");
		display_error_text_deferred(L"The installer didn't\r\nstart.", NONE);
		return;
	}
	options_start_installer_named();
}

static void options_start_installer_named(void)
{
	static char const *const partitions[4][2] = { { "\\Device\\Harddisk0\\Partition1\\", "E:\\" },
		{ "\\Device\\Harddisk0\\Partition2\\", "C:\\" }, { "\\Device\\Harddisk0\\Partition6\\", "F:\\" },
		{ "\\Device\\Harddisk0\\Partition7\\", "G:\\" } };
	void oxbox_launch_title(char const *launch);
	void display_error_text_deferred(wchar_t const *text, short local_player_index);   /* (interface/ui_widget.c) */
	char path[260], check[264], *slash;
#if defined(OXBOX_LAB_LAUNCH)
	/* (lab builds only: updater\\launch_lab.txt, which no installer writes, names another XBE to start: the retail
	Halo's, for comparisons in xemu) */
	FILE *file = fopen("D:\\updater\\launch_lab.txt", "rb");

	if (!file)
		file = fopen("D:\\updater\\installer.txt", "rb");
#else
	FILE *file = fopen("D:\\updater\\installer.txt", "rb");
#endif
	size_t length = 0, prefix;
	long k;

	if (file)
	{
		length = fread(path, 1, sizeof(path) - 1, file);
		fclose(file);
	}
	while (length && (path[length - 1] == '\r' || path[length - 1] == '\n' || path[length - 1] == ' '))
		length--;
	path[length] = 0;
	check[0] = 0;
	for (k = 0; k < 4; k++)
	{
		prefix = strlen(partitions[k][0]);
		if (length > prefix && !strncmp(path, partitions[k][0], prefix))
		{
			strcpy(check, partitions[k][1]);
			strcat(check, path + prefix);
		}
	}
	/* (the game maps E:, F: and G: only, oxbox_entry.c; an installer on C: is looked for through a C: made now, as the
	game's own are made: IoCreateSymbolicLink) */
	if (check[0] == 'C')
	{
		typedef struct { unsigned short length, maximum_length; char *buffer; } object_string;
		void *oxbox_kernel_export(unsigned long ordinal);
		long (__stdcall *create_link)(object_string *, object_string *) =
			(long (__stdcall *)(object_string *, object_string *))oxbox_kernel_export(67);
		static char name[] = "\\??\\C:", target[] = "\\Device\\Harddisk0\\Partition2\\";
		object_string link = { 6, 7, name }, to = { sizeof(target) - 1, sizeof(target), target };

		if (create_link)
			create_link(&link, &to);
	}
	file = check[0] ? fopen(check, "rb") : NULL;
	if (!file || (slash = strrchr(path, '\\')) == NULL)
	{
		FILE *package = fopen("D:\\updater\\opence.oxpk", "rb");

		if (file)
			fclose(file);
		/* (v1.304: no installer named, or it's gone: the install's own updater copy, when it has its package beside it
		(installer 87 and later put it there): a whole installer, the one a disc's install has) */
		if (package)
		{
			fclose(package);
			platform_log("options: starting the install's updater (%s)", length ? path : "no updater\\installer.txt");
			oxbox_launch_title(NULL);
			platform_log("options: the installer didn't start");
			display_error_text_deferred(L"The installer didn't\r\nstart.", NONE);
			return;
		}
		platform_log("options: no installer to start (%s): start Halo 1 Unlimited from the installer once",
			length ? path : "no updater\\installer.txt");
		/* (v1.303: said on screen too; A on it did nothing a player could see. Installer 86 writes installer.txt whenever
		it runs, not only at its Play) */
		display_error_text_deferred(L"No installer found.\r\nRun the Halo 1\r\nUnlimited installer\r\nonce, then try again.",
			NONE);
		return;
	}
	fclose(file);
	*slash = ';';                                /* ("\\Device\\...\\folder;default.xbe": the folder as its D:) */
	platform_log("options: starting the installer, %s", check);
	oxbox_launch_title(path);
	platform_log("options: the installer didn't start");
	display_error_text_deferred(L"The installer didn't\r\nstart.", NONE);
}

/* OPTIONS > SEND LOGS's A: the installer as INSTALLER starts it, with "H1U send logs" in the launch data page
(oxbox_sdk.c's oxbox_launch_title: it lasts through the quick reboot, and a cold one clears it): installer 79 and
later send the logs at once and show their code (older ones open their menus) */
static void options_send_logs(void)
{
	extern char const *oxbox_launch_data;

	platform_log("options: Send logs");
	oxbox_launch_data = "H1U send logs";
	options_start_installer();
	oxbox_launch_data = NULL;
}

static boolean options_function(struct menu_widget_instance *list, boolean save)
{
	struct menu_widget_instance *spinners[OPTIONS_ROWS];
	short values[OPTIONS_ROWS] = { 0 };          /* (hmp_options_get fills the settings' rows; the actions' are 0) */
	long index;

	if (spinners_of(list, spinners, OPTIONS_ROWS) != OPTIONS_ROWS)
	{
		platform_log("menus: OPTIONS hasn't its rows");
		return FALSE;
	}
	if (!save)
	{
		hmp_options_get(values);
		for (index = 0; index < OPTIONS_ROWS; index++)
			spinners[index]->selected_index = values[index];
		return TRUE;
	}
	for (index = 0; index < OPTIONS_ROWS; index++)
		values[index] = spinners[index]->selected_index;
	hmp_options_set(values);
	/* (A on CHECK FOR UPDATES: the settings kept as any A keeps them, then a look online now, its answer on the main
	menu the screen goes back to: oxbox_sdk.c. A on INSTALLER: kept, then the installer that last started the game
	(updater\\installer.txt, its own place as the kernel names it, written by installers 73 and later), started as the
	dashboard starts a title (oxbox_sdk.c's oxbox_launch_title), when it's still there. Not the install's own updater
	copy: without its package beside it, it can't tell the install from another Halo) */
	{
		struct menu_widget_instance *row = list->child;

		for (index = 0; row && list->focused_child != row; index++)
			row = row->next;
		if (row && index == 5)
			oxbox_update_check_now();
		if (row && index == 6)
			options_start_installer();
		if (row && index == 7)
			options_send_logs();
	}
	return TRUE;
}

/* ---- map sharing's room (OPTIONS' KEEP DOWNLOADS UNDER), menu work (v1.86: here, not in memory during a game). A
download that would take the downloads over the limit, or that the drive hasn't room for (hmp_share.c's room_check
asks room_choose), offers to delete older downloads first: the least recently played (hidden ones before the rest),
never a favorite, one of the last 10 played, the map being fetched, or a map with a copy in both maps folders (the
player's own may be one of them). The lobby asks (A: delete them, B: keep them); nothing is deleted unasked */

/* (hmp's: hmp.h's struct hmp_rating, the fields read here) */
struct room_rating
{
	unsigned long plays, order;
	unsigned char favorite, hidden, known, recent;
	unsigned short download_mb, pad;
};
unsigned long hmp_stats_downloads(void (*each)(void *context, char const *key, struct room_rating const *rating),
	void *context);
void hmp_stats_downloaded(char const *name, unsigned long mb);
long hmp_downloads_limit_mb(void);
long hmp_maps_find(char const *level_name);
boolean hmp_maps_both(long map_index);
boolean hmp_maps_delete(char const *key);
void hmp_maps_scan(void);
void hmp_log(char const *format, ...);
char const *hmp_share_room_waiting(void);
void hmp_share_room_resume(void);
unsigned long __stdcall GetTickCount(void);

#define ROOM_VICTIMS 8

static struct
{
	char keys[ROOM_VICTIMS][32];
	unsigned short mb[ROOM_VICTIMS];
	short count;
	boolean short_of_room;                  /* the drive itself hasn't room without them */
	char const *fetching;                   /* (the map being fetched: never one of them) */
	unsigned long freed_mb, need_mb, drawn, closed;
} room;

struct room_pick { char const *best; unsigned long best_order; long best_hidden; unsigned short best_mb; unsigned long own_mb; };

static boolean room_same(char const *a, char const *b)
{
	for (; *a && *b; a++, b++)
	{
		if ((*a | 0x20) != (*b | 0x20) && !(*a == '\\' && *b == '/') && !(*a == '/' && *b == '\\'))
			return FALSE;
	}
	return *a == *b;
}

static void room_each(void *context, char const *key, struct room_rating const *rating)
{
	struct room_pick *pick = (struct room_pick *)context;
	long map = hmp_maps_find(key);
	short index;

	if (room_same(key, room.fetching))
	{
		pick->own_mb = rating->download_mb;     /* (an older copy of the map being fetched: replaced) */
		return;
	}
	if (rating->favorite || rating->recent || map == NONE || hmp_maps_both(map))
		return;
	for (index = 0; index < room.count; index++)
	{
		if (room_same(room.keys[index], key))
			return;
	}
	if (pick->best && (pick->best_hidden > rating->hidden ||
		(pick->best_hidden == rating->hidden && pick->best_order <= rating->order)))
		return;
	pick->best = key;
	pick->best_order = rating->order;
	pick->best_hidden = rating->hidden;
	pick->best_mb = rating->download_mb;
}

/* the downloads to offer for key's (need_mb, with have_mb free): how many (0: none needed, or none to offer) */
int oxbox_menus_room_choose(char const *key, unsigned long need_mb, unsigned long have_mb)
{
	struct room_pick pick;
	unsigned long used, over = 0, short_mb = 0, want;
	long limit = hmp_downloads_limit_mb();

	csmemset(&room, 0, sizeof(room));
	csmemset(&pick, 0, sizeof(pick));
	room.fetching = key;
	used = hmp_stats_downloads(room_each, &pick);
	used -= pick.own_mb < used ? pick.own_mb : used;
	if (limit > 0 && used + need_mb > (unsigned long)limit)
		over = used + need_mb - (unsigned long)limit;
	if (have_mb < need_mb + 1)
		short_mb = need_mb + 1 - have_mb;
	want = over > short_mb ? over : short_mb;
	if (!want)
		return 0;
	while (room.count < ROOM_VICTIMS && room.freed_mb < want)
	{
		csmemset(&pick, 0, sizeof(pick));
		hmp_stats_downloads(room_each, &pick);
		if (!pick.best)
			break;
		strncpy(room.keys[room.count], pick.best, sizeof(room.keys[0]) - 1);
		room.mb[room.count++] = pick.best_mb;
		room.freed_mb += pick.best_mb;
	}
	room.need_mb = need_mb;
	room.short_of_room = short_mb != 0;
	if (!room.count)
	{
		hmp_log("downloads: %s (%lu MB) takes them over %ld MB (%lu MB used), but every older download is a favorite or "
			"played lately: none deleted", key, need_mb, limit, used);
		return 0;
	}
	hmp_log("downloads: %s needs %lu MB (%lu MB of downloads, limit %ld MB, %lu MB free): asking to delete %d older "
		"downloads (%lu MB)", key, need_mb, used, limit, have_mb, (int)room.count, room.freed_mb);
	return room.count;
}

/* the prompt's lines (up to 5), while hmp_share.c waits for its answer; 0 when there's none */
int oxbox_menus_room_lines(wchar_t lines[5][100])
{
	char text[5][100], *o, *end;
	char const *key = hmp_share_room_waiting(), *name, *slash;
	short count = 0, line, k;
	long i;

	if (!key || !room.count)
		return 0;
	name = key[0] == '+' ? key + 1 : key;
	if ((slash = strrchr(name, '/')) != NULL)
		name = slash + 1;
	text_print(text[count++], 100, "Making room for %s (%lu MB).", name, room.need_mb);
	text_print(text[count++], 100, "Delete %d older downloaded map%s (%lu MB)?", (int)room.count, room.count == 1 ? "" : "s",
		room.freed_mb);
	o = text[count];
	end = text[count] + 90;
	for (k = 0; k < room.count && o < text[count] + 80; k++)
	{
		char const *n = room.keys[k][0] == '+' ? room.keys[k] + 1 : room.keys[k], *s = strrchr(n, '/');

		if (s)
			n = s + 1;
		if (k)
		{
			*o++ = ',';
			*o++ = ' ';
		}
		while (*n && o < end)
			*o++ = *n++;
	}
	if (k < room.count)
	{
		*o++ = '.';
		*o++ = '.';
		*o++ = '.';
	}
	*o = 0;
	count++;
	text[count++][0] = 0;
	text_print(text[count++], 100, "%s%s", room.count == 1 ? "A: delete it   B: keep it" : "A: delete them   B: keep them",
		room.short_of_room ? " (no download)" : " (over the limit)");
	for (line = 0; line < count; line++)
	{
		for (i = 0; text[line][i] && i < 99; i++)
			lines[line][i] = (wchar_t)(unsigned char)text[line][i];
		lines[line][i] = 0;
	}
	room.drawn = GetTickCount();
	return count;
}

/* a button while the prompt may be up: 1 when it's the prompt's (A deletes them, B keeps them) */
int oxbox_menus_room_button(int a, int b, int pressed)
{
	unsigned long now = GetTickCount();
	short k;

	if (room.closed && now - room.closed < 500 && (a || b) && !pressed)
		return 1;                                /* (still held from answering) */
	if (!hmp_share_room_waiting() || !room.count || now - room.drawn > 500)
		return 0;
	if (pressed && (a || b))
	{
		room.closed = now;
		if (a)
		{
			for (k = 0; k < room.count; k++)
			{
				if (hmp_maps_delete(room.keys[k]))
					hmp_log("downloads: deleted %s (%d MB) to make room", room.keys[k], (int)room.mb[k]);
				hmp_stats_downloaded(room.keys[k], 0);
			}
		}
		else
			hmp_log("downloads: kept the older downloads%s", room.short_of_room ? " (no room for this map without them)" :
				" (over the limit)");
		room.count = 0;
		hmp_share_room_resume();
	}
	return a || b;
}

/* the map list's DOWNLOADED title: what the downloads take, of KEEP DOWNLOADS UNDER (hmp_browse.c) */
void oxbox_menus_downloads_title(char *out, int size, long used_mb)
{
	long limit = hmp_downloads_limit_mb();

	if (limit > 0)
		text_print(out, size, "DOWNLOADS %ld/%ld MB", used_mb, limit);
	else
		text_print(out, size, "DOWNLOADS %ld MB", used_mb);
}

/* ---------- public code (oxbox_sdk.c's, while OXMENU is loaded: its menu_tags_loaded and the rest call these) */

/* ui.map has loaded: TRUE when screens were added (else nothing is, and the section can go) */
/* (v1.282) the map browser's tags file, d:\\browse_tags.bin (hmp_browse.c): 'OXBT', the count, a hash of the
genres genres.txt names and its assignments, the genres' count and names as they were (the info files add theirs
after genres.txt's: the tags' genre bits are their places), then each folder map's identity (its key and .map's last
write: hmp_maps.c) and its 20 bytes of tags (byte 7: read). Read as the browser makes its tags (through its hook,
while this is loaded), each map's entry looked for near its place (maps added or gone move them); written as the
menus go, when tags were read since */
/* (v1.307: a disc's game keeps these in T:) */
#define BROWSE_TAGS_PATH (oxbox_disc ? "T:\\browse_tags.bin" : "d:\\browse_tags.bin")
#define BROWSE_TAGS_MAGIC 0x5442584Ful
#define BROWSE_TAGS_NEAR 64
#define BROWSE_GENRES 32
struct browse_genres                       /* (hmp_browse.c's globals from genre_names to genre_base_count) */
{
	char names[BROWSE_GENRES][24];
	long count;
	struct { unsigned char genre; char spec[32]; } assignments[128];
	long assignment_count;
	long base_count;
};
struct browse_tags_head { unsigned long magic, count, hash, genre_count; char genre_names[BROWSE_GENRES][24]; };
struct browse_tags_entry { unsigned long identity; unsigned char tags[20]; };
extern void (*hmp_browse_tags_read)(void);
void *hmp_browse_tags(long *count, boolean **dirty, void **genres);
unsigned long hmp_maps_identity(long i);
long oxbox_read_data_file(const char *path, void *data, unsigned long size);
int oxbox_write_data_file(const char *path, const void *data, unsigned long size);
void *oxbox_pages_take(unsigned long bytes);
void oxbox_pages_free(void *base);

static unsigned long browse_hash_text(unsigned long h, char const *s)
{
	for (; *s; s++)
		h = (h ^ (unsigned char)*s) * 16777619ul;
	return (h ^ 0xFF) * 16777619ul;
}

static void browse_tags_file(boolean write)
{
	long count, i, k, n;
	boolean *dirty;
	struct browse_genres *genres;
	unsigned long hash = 2166136261ul, size;
	unsigned char *tags = (unsigned char *)hmp_browse_tags(&count, &dirty, (void **)&genres);
	struct browse_tags_head *head;
	struct browse_tags_entry *e;

#if defined(OXBOX_BROWSE_TAGS_LAB)
	platform_log("browse lab: %s: tags %p count %ld dirty %d base %ld genres %ld assignments %ld", write ? "write" : "read",
		tags, count, (int)*dirty, genres->base_count, genres->count, genres->assignment_count);
#endif
	if (!tags || count <= 0 || (write && !*dirty) || genres->base_count > BROWSE_GENRES ||
		genres->count > BROWSE_GENRES || genres->assignment_count > 128)
	{
		return;
	}
	for (i = 0; i < genres->base_count; i++)
		hash = browse_hash_text(hash, genres->names[i]);
	for (i = 0; i < genres->assignment_count; i++)
		hash = browse_hash_text(hash ^ genres->assignments[i].genre, genres->assignments[i].spec);
	size = sizeof(struct browse_tags_head) + (unsigned long)(count + BROWSE_TAGS_NEAR) * sizeof(struct browse_tags_entry);
	if (!(head = (struct browse_tags_head *)oxbox_pages_take(size)))
		return;
	e = (struct browse_tags_entry *)(head + 1);
	if (write)
	{
		head->magic = BROWSE_TAGS_MAGIC;
		head->count = (unsigned long)count;
		head->hash = hash;
		head->genre_count = (unsigned long)genres->count;
		memcpy(head->genre_names, genres->names, sizeof(head->genre_names));
		for (i = 0; i < count; i++)
		{
			e[i].identity = hmp_maps_identity(i);
			memcpy(e[i].tags, tags + i * 20, 20);
		}
		if (oxbox_write_data_file(BROWSE_TAGS_PATH, head,
			sizeof(struct browse_tags_head) + (unsigned long)count * sizeof(struct browse_tags_entry)))
		{
			*dirty = FALSE;
		}
	}
	else if ((n = oxbox_read_data_file(BROWSE_TAGS_PATH, head, size)) > (long)sizeof(struct browse_tags_head) &&
		head->magic == BROWSE_TAGS_MAGIC && head->hash == hash && head->genre_count <= BROWSE_GENRES &&
		(long)head->genre_count >= genres->base_count)
	{
		long read = 0;

		/* (the genres the info files had added, in their places) */
		memcpy(genres->names, head->genre_names, sizeof(genres->names));
		genres->count = (long)head->genre_count;
		n = MIN((n - (long)sizeof(struct browse_tags_head)) / (long)sizeof(struct browse_tags_entry), (long)head->count);
		for (i = 0; i < count; i++)
		{
			unsigned long id = hmp_maps_identity(i);

			for (k = 0; k <= 2 * BROWSE_TAGS_NEAR; k++)
			{
				long j = i + (k & 1 ? -(k + 1) / 2 : k / 2);

				if (j >= 0 && j < n && e[j].identity == id)
				{
					if (e[j].tags[7])
					{
						memcpy(tags + i * 20, e[j].tags, 20);
						read++;
					}
					break;
				}
			}
		}
		platform_log("browse: %ld of %ld maps' tags from %s", read, count, BROWSE_TAGS_PATH);
	}
#if defined(OXBOX_BROWSE_TAGS_LAB)
	else
		platform_log("browse lab: %s (%ld maps, hash %08lx)", write ? "not written" : "not read", count, hash);
	if (write)
		platform_log("browse lab: written (%ld maps, %ld genres, hash %08lx)", count, genres->count, hash);
#endif
	oxbox_pages_free(head);
}

static void browse_tags_read(void)
{
	browse_tags_file(FALSE);
}

boolean oxbox_menus_loaded(
	void)
{
	release(FALSE);
	hmp_browse_tags_read = browse_tags_read;
	menus_build();
	if (!oxbox_menus.original_instances)
		release(FALSE);
	return oxbox_menus.original_instances != NULL;
}

static void host_picture_stop(void);
static void library_index_forget(void);
static void confirm_forget(void);

void oxbox_menus_unloaded(
	void)
{
	host_picture_stop();
	library_index_forget();
	confirm_forget();
	browse_tags_file(TRUE);
	hmp_browse_tags_read = NULL;
	release(TRUE);
}

boolean oxbox_menus_tag(
	long tag_index)
{
	long absolute = tag_index & 0xFFFF;

	return tag_index != NONE && oxbox_menus.original_instances && absolute >= oxbox_menus.first_index &&
		absolute < oxbox_menus.first_index + oxbox_menus.count;
}

boolean oxbox_menus_function(
	void *widget,
	void *event,
	long function_index,
	boolean *widget_deleted)
{
	(void)event;
	(void)widget_deleted;
	switch (function_index)
	{
	case _menu_function_vehicle_options_load:
		return vehicle_options_function((struct menu_widget_instance *)widget, FALSE);
	case _menu_function_vehicle_options_save:
		return vehicle_options_function((struct menu_widget_instance *)widget, TRUE);
	case _menu_function_options_load:
		return options_function((struct menu_widget_instance *)widget, FALSE);
	case _menu_function_options_save:
		return options_function((struct menu_widget_instance *)widget, TRUE);
	case _menu_function_campaign_picker_created:
		return oxbox_campaign_picker_created(widget);
	case _menu_function_campaign_picker_chosen:
		return oxbox_campaign_picker_chosen(widget);
	}
	return FALSE;
}

/* the extended description's picture for a list's item: the gametype editor's, past the row added, is the one
the row it moved took (VEHICLE OPTIONS shows ITEM OPTIONS') */
short oxbox_menus_frame(
	long list_tag_index,
	short index)
{
	if (list_tag_index != oxbox_menus.edit_list_index || oxbox_menus.edit_row_position == NONE)
		return index;
	if (index == oxbox_menus.edit_row_position)
		return (short)(oxbox_menus.edit_row_position - 2);
	return index > oxbox_menus.edit_row_position ? (short)(index - 1) : index;
}

/* ---------- (v1.260) a game's picture from its host

The games list's panel, a game on a folder map this console hasn't and the map library has no picture of
(hmp_maps.c hmp_maps_library_frame, by way of oxbox_sdk.c oxbox_host_picture): its host's preview.bin, asked for as a
console joining asks for the map (hmp_share.c's request, port 5152, with PICTURE_FLAG). A host from v1.260 (and the
Linux server) sends preview.bin alone, quietly; an older one sends the folder, its small files first (the info .txt,
then preview.bin), and the connection is closed once preview.bin is in. Its block's CRC checked, it's kept in
d:\hmp_pictures.bin at its missing name's slot (16 KB each), where the texture cache reads it (hmp_texture_read).
One host at a time, the one the panel shows, moved on each frame the panel draws (no thread: OXMENU unloads with
ui.map, and the connection is closed then). */

#define HOST_PICTURE_SLOTS 8                  /* (hmp.h's HMP_MISSING_NAMES) */
#define HOST_PICTURE_SIZE 16384
#define HOST_PICTURE_FILE (oxbox_disc ? "T:\\hmp_pictures.bin" : "d:\\hmp_pictures.bin")
#define HOST_PICTURE_MOST_MS 8000            /* a host that hasn't sent it by then: given up on... */
#define HOST_PICTURE_AGAIN_MS 15000          /* ...and asked again after this */
/* (hmp_share.c's: map sharing version 8) */
#define SHARE_PORT_BE 0x2014
#define SHARE_REQ_MAGIC 0x71504d48
#define SHARE_REP_MAGIC 0x72504d48
#define SHARE_VERSION 8
#define SHARE_REP_SENDING 1
#define SHARE_PICTURE_FLAG 0x400
#define SHARE_FILES 5
#define SHARE_CHUNK 16384

struct share_req { unsigned long magic, version; char key[32]; unsigned long have_size, have_chk, resume_size, resume_chk,
	resume_offset, flags, rtt, token, stream, machine, shared_ok; char shared[32]; unsigned long small; };
struct share_rep { unsigned long magic, version, status, nfiles, map_chk, start, streams, token, in_game, map_version,
	map_size, file_chk; struct { char name[44]; unsigned long size; } f[SHARE_FILES];
	struct { char name[32]; unsigned long chk, length, size; } shared[2]; };
typedef char share_req_size_assert[sizeof(struct share_req) == 120 ? 1 : -1];
typedef char share_rep_size_assert[sizeof(struct share_rep) == 376 ? 1 : -1];

int __stdcall retail_ws_socket(int af, int type, int protocol);
int __stdcall retail_ws_connect(int s, void const *name, int length);
int __stdcall retail_ws_send(int s, char const *buffer, int length, int flags);
int __stdcall retail_ws_recv(int s, char *buffer, int length, int flags);
int __stdcall retail_ws_closesocket(int s);
int __stdcall halo_ws_ioctlsocket(unsigned int s, long command, unsigned long *argument);
int __stdcall halo_ws_select(int count, void *reading, void *writing, void *errors, void const *timeout);
int __stdcall WSAGetLastError(void);
int __stdcall XNetXnAddrToInAddr(void const *xnaddr, void const *key_id, unsigned long *in_addr);
void *__stdcall CreateFileA(char const *name, unsigned long access, unsigned long share, void *security,
	unsigned long disposition, unsigned long flags, void *template_file);
int __stdcall WriteFile(void *file, void const *buffer, unsigned long size, unsigned long *put, void *overlapped);
int __stdcall ReadFile(void *file, void *buffer, unsigned long size, unsigned long *got, void *overlapped);
unsigned long __stdcall GetFileSize(void *file, unsigned long *high);
unsigned long __stdcall SetFilePointer(void *file, long distance, long *high, unsigned long method);
int __stdcall CloseHandle(void *handle);

enum { HOST_PICTURE_CONNECTING = 1, HOST_PICTURE_ASKING, HOST_PICTURE_REPLY, HOST_PICTURE_HEAD, HOST_PICTURE_DATA,
	HOST_PICTURE_CRC };

static struct
{
	char key[HOST_PICTURE_SLOTS][32];         /* the map whose picture each slot of the file holds ("" none) */
	char fresh[HOST_PICTURE_SLOTS];           /* just got: the panel forgets the slot's last picture */
	char failed[32];                          /* the last map whose host didn't send it, and when */
	unsigned long failed_at;
	/* the one being got */
	int s;                                    /* (0 none: a good socket is never 0 here, as hmp_share.c's says) */
	int phase, preview;
	long slot;
	char want[32];
	unsigned long started, need, have, where, said_crc, crc, file;
	struct share_req q;
	struct share_rep r;
	unsigned char *picture;
	unsigned char skip[2048];
	/* the library's index (net/oxbox_library.inc's library_pictures.idx): which folder maps it has pictures of */
	unsigned long (*index)[4];               /* {folder hash, item hash, cut folder hash, picture} */
	unsigned long index_count, index_read_at;
	int index_read;
} host_picture;

#define LIBRARY_INDEX_FILE (oxbox_disc ? "T:\\library_pictures.idx" : "d:\\updater\\library_pictures.idx")
#define LIBRARY_PICTURES_FILE (oxbox_disc ? "T:\\library_pictures.bin" : "d:\\updater\\library_pictures.bin")
#define LIBRARY_INDEX_MOST 4096
#define LIBRARY_INDEX_AGAIN_MS 10000         /* read again after this: ONLINE PLAY may have made a new one */
#define LIBRARY_ADVERT_KEY 18                /* (oxbox_library.inc's: a server's linked game's advert key, cut) */

static unsigned long host_picture_crc(unsigned long crc, unsigned char const *data, unsigned long size)
{
	int k;

	while (size--)
		for (crc ^= *data++, k = 0; k < 8; k++)
			crc = crc & 1 ? 0xEDB88320ul ^ (crc >> 1) : crc >> 1;
	return crc;
}

/* (oxbox_library.inc's library_name_hash: FNV-1a, lower case, '\\' as '/', length characters (-1: all)) */
static unsigned long library_index_hash(char const *name, int length)
{
	unsigned long hash = 2166136261ul;

	for (; length && *name; name++, length--)
	{
		unsigned char c = (unsigned char)*name;

		if (c >= 'A' && c <= 'Z')
			c = (unsigned char)(c + 32);
		if (c == '\\')
			c = '/';
		hash = (hash ^ c) * 16777619ul;
	}
	return hash;
}

static void library_index_forget(void)
{
	if (host_picture.index)
		free(host_picture.index);
	host_picture.index = NULL;
	host_picture.index_count = 0;
	host_picture.index_read = 0;
}

/* the library's picture of folder map map by the last catalog's index (its pictures file the same size), -1 none */
static long library_index_picture(char const *map)
{
	unsigned long now = system_milliseconds(), hash, k, words[4];
	char const *leaf = map, *p;
	int which;

	if (!host_picture.index_read || now - host_picture.index_read_at > LIBRARY_INDEX_AGAIN_MS)
	{
		void *file = CreateFileA(LIBRARY_INDEX_FILE, 0x80000000, 1, NULL, 3 /* OPEN_EXISTING */, 0, NULL);
		void *pictures = CreateFileA(LIBRARY_PICTURES_FILE, 0x80000000, 1, NULL, 3, 0, NULL);
		unsigned long got = 0, size = pictures != (void *)-1 ? GetFileSize(pictures, NULL) : 0;

		library_index_forget();
		host_picture.index_read = 1;
		host_picture.index_read_at = now;
		if (pictures != (void *)-1)
			CloseHandle(pictures);
		if (file != (void *)-1)
		{
			if (ReadFile(file, words, sizeof(words), &got, NULL) && got == sizeof(words) && !memcmp(words, "OXLI", 4) &&
				words[1] == 1 && words[2] == size && words[3] && words[3] <= LIBRARY_INDEX_MOST &&
				(host_picture.index = (unsigned long (*)[4])malloc(words[3] * sizeof(words))) != NULL &&
				ReadFile(file, host_picture.index, words[3] * sizeof(words), &got, NULL) && got == words[3] * sizeof(words))
			{
				host_picture.index_count = words[3];
			}
			CloseHandle(file);
		}
	}
	/* (as the catalog's table looks: the folder, a server's cut advert key, then the folder's name alone) */
	for (p = map; *p; p++)
		if (*p == '/' || *p == '\\')
			leaf = p + 1;
	for (which = 0; which < 3; which++)
	{
		if (which == 1 && strlen(map) != LIBRARY_ADVERT_KEY)
			continue;
		hash = which == 2 ? library_index_hash(leaf + (*leaf == '+'), -1) : library_index_hash(map + 1, -1);
		for (k = 0; k < host_picture.index_count; k++)
			if (host_picture.index[k][which == 0 ? 0 : which == 1 ? 2 : 1] == hash)
				return (long)host_picture.index[k][3];
	}
	return -1;
}

static void host_picture_stop(void)
{
	if (host_picture.s)
		retail_ws_closesocket(host_picture.s);
	host_picture.s = 0;
	host_picture.phase = 0;
	if (host_picture.picture)
		free(host_picture.picture);
	host_picture.picture = NULL;
}

static void host_picture_fail(char const *why)
{
	platform_log("menus: no picture of %s from its host (%s)", host_picture.want, why);
	strcpy(host_picture.failed, host_picture.want);
	host_picture.failed_at = system_milliseconds();
	host_picture_stop();
}

static void host_picture_start(void const *server, char const *map, long slot)
{
	struct { short family; unsigned short port; unsigned long address; char zero[8]; } a;
	unsigned char const *row = (unsigned char const *)server;   /* (an advertised game: its key id at 0, XNADDR at 0x18) */
	unsigned long address = 0, one = 1;

	strcpy(host_picture.want, map);
	host_picture.slot = slot;
	host_picture.key[slot][0] = 0;
	host_picture.started = system_milliseconds();
	if (!row || XNetXnAddrToInAddr(row + 0x18, row, &address) || !address)
	{
		host_picture_fail("no address");
		return;
	}
	host_picture.s = retail_ws_socket(2, 1, 0);
	if (host_picture.s == -1)
	{
		host_picture.s = 0;
		host_picture_fail("no socket");
		return;
	}
	halo_ws_ioctlsocket((unsigned int)host_picture.s, 0x8004667e /* FIONBIO */, &one);
	memset(&a, 0, sizeof(a));
	a.family = 2;
	a.port = SHARE_PORT_BE;
	a.address = address;
	retail_ws_connect(host_picture.s, &a, sizeof(a));
	host_picture.phase = HOST_PICTURE_CONNECTING;
}

/* the phase that's done: what comes next (0: the picture's in) */
static int host_picture_next(void)
{
	struct share_rep *r = &host_picture.r;
	unsigned long k, length;

	host_picture.have = 0;
	switch (host_picture.phase)
	{
	case HOST_PICTURE_REPLY:
		host_picture.preview = -1;
		for (k = 0; r->magic == SHARE_REP_MAGIC && r->status == SHARE_REP_SENDING && k < r->nfiles && k < SHARE_FILES; k++)
			if (!strcmp(r->f[k].name, "preview.bin") && r->f[k].size == HOST_PICTURE_SIZE)
				host_picture.preview = (int)k;
		if (host_picture.preview < 0)
		{
			host_picture_fail(r->magic != SHARE_REP_MAGIC || r->version != SHARE_VERSION ? "another map sharing version" :
				r->status != SHARE_REP_SENDING ? "not sent" : "the map has none");
			return -1;
		}
		host_picture.phase = HOST_PICTURE_HEAD;
		host_picture.need = 4;
		return 1;
	case HOST_PICTURE_HEAD:
		/* (a block: its file << 28 | its number, its data, the CRC32 of both) */
		host_picture.file = host_picture.where >> 28;
		k = (host_picture.where & 0x0FFFFFFF) * SHARE_CHUNK;
		if (host_picture.file >= r->nfiles || host_picture.file >= SHARE_FILES || k >= r->f[host_picture.file].size ||
			(host_picture.file == (unsigned long)host_picture.preview && k))
		{
			host_picture_fail("a block it didn't say");
			return -1;
		}
		length = r->f[host_picture.file].size - k;
		host_picture.need = length > SHARE_CHUNK ? SHARE_CHUNK : length;
		host_picture.crc = host_picture_crc(~0ul, (unsigned char const *)&host_picture.where, 4);
		host_picture.phase = HOST_PICTURE_DATA;
		return 1;
	case HOST_PICTURE_DATA:
		host_picture.phase = HOST_PICTURE_CRC;
		host_picture.need = 4;
		return 1;
	default:
		if (~host_picture.crc != host_picture.said_crc)
		{
			host_picture_fail("a block's CRC");
			return -1;
		}
		if (host_picture.file == (unsigned long)host_picture.preview)
			return 0;
		host_picture.phase = HOST_PICTURE_HEAD;
		host_picture.need = 4;
		return 1;
	}
}

/* what's come since the last frame read (the picture's in: kept) */
static void host_picture_step(void)
{
	int n, loops;
	unsigned long now = system_milliseconds();

	if (!host_picture.phase)
		return;
	if (now - host_picture.started > HOST_PICTURE_MOST_MS)
	{
		host_picture_fail("nothing in 8 s");
		return;
	}
	if (host_picture.phase == HOST_PICTURE_CONNECTING)
	{
		struct { unsigned long count; int s; } writing, errors;
		struct { long seconds, microseconds; } now_only = {0, 0};

		writing.count = errors.count = 1;
		writing.s = errors.s = host_picture.s;
		if (halo_ws_select(0, NULL, &writing, &errors, &now_only) < 0 || errors.count)
		{
			host_picture_fail("no connection");
			return;
		}
		if (!writing.count)
			return;
		memset(&host_picture.q, 0, sizeof(host_picture.q));
		host_picture.q.magic = SHARE_REQ_MAGIC;
		host_picture.q.version = SHARE_VERSION;
		strcpy(host_picture.q.key, host_picture.want);
		host_picture.q.flags = 1 | SHARE_PICTURE_FLAG;
		host_picture.q.machine = 0xFF;            /* (not one of the game's machines) */
		host_picture.q.shared_ok = 1;             /* (the files at once: no shared files asked about) */
		host_picture.have = 0;
		host_picture.phase = HOST_PICTURE_ASKING;
	}
	if (host_picture.phase == HOST_PICTURE_ASKING)
	{
		n = retail_ws_send(host_picture.s, (char const *)&host_picture.q + host_picture.have,
			(int)(sizeof(host_picture.q) - host_picture.have), 0);
		if (n < 0 && WSAGetLastError() != 10035 /* WSAEWOULDBLOCK */)
		{
			host_picture_fail("couldn't ask");
			return;
		}
		if (n > 0)
			host_picture.have += (unsigned long)n;
		if (host_picture.have < sizeof(host_picture.q))
			return;
		if (!host_picture.picture && !(host_picture.picture = (unsigned char *)malloc(HOST_PICTURE_SIZE)))
		{
			host_picture_fail("no memory");
			return;
		}
		host_picture.phase = HOST_PICTURE_REPLY;
		host_picture.need = sizeof(host_picture.r);
		host_picture.have = 0;
	}
	for (loops = 0; loops < 16; loops++)
	{
		unsigned long room = host_picture.need - host_picture.have;
		unsigned char *to;

		switch (host_picture.phase)
		{
		case HOST_PICTURE_REPLY: to = (unsigned char *)&host_picture.r + host_picture.have; break;
		case HOST_PICTURE_HEAD: to = (unsigned char *)&host_picture.where + host_picture.have; break;
		case HOST_PICTURE_CRC: to = (unsigned char *)&host_picture.said_crc + host_picture.have; break;
		default:
			if (host_picture.file == (unsigned long)host_picture.preview)
				to = host_picture.picture + host_picture.have;
			else
			{
				to = host_picture.skip;
				if (room > sizeof(host_picture.skip))
					room = sizeof(host_picture.skip);
			}
			break;
		}
		n = retail_ws_recv(host_picture.s, (char *)to, (int)room, 0);
		if (n < 0 && WSAGetLastError() == 10035)
			return;
		if (n <= 0)
		{
			host_picture_fail("the host hung up");
			return;
		}
		if (host_picture.phase == HOST_PICTURE_DATA)
			host_picture.crc = host_picture_crc(host_picture.crc, to, (unsigned long)n);
		host_picture.have += (unsigned long)n;
		if (host_picture.have < host_picture.need)
			continue;
		n = host_picture_next();
		if (n < 0)
			return;
		if (!n)
			break;
	}
	if (loops == 16)
		return;
	/* (the picture's in: kept at its slot) */
	{
		void *file = CreateFileA(HOST_PICTURE_FILE, 0xC0000000 /* read, write */, 0, NULL, 4 /* OPEN_ALWAYS */, 0x80, NULL);
		unsigned long put = 0;

		if (file != (void *)-1)
		{
			SetFilePointer(file, host_picture.slot * HOST_PICTURE_SIZE, NULL, 0);
			WriteFile(file, host_picture.picture, HOST_PICTURE_SIZE, &put, NULL);
			CloseHandle(file);
		}
		if (put != HOST_PICTURE_SIZE)
		{
			host_picture_fail("couldn't keep it");
			return;
		}
	}
	strcpy(host_picture.key[host_picture.slot], host_picture.want);
	host_picture.fresh[host_picture.slot] = 1;
	platform_log("menus: the picture of %s from its host (%lu ms)", host_picture.want,
		system_milliseconds() - host_picture.started);
	host_picture_stop();
}

/* the games list's panel, each frame: a folder map's picture (server: its advertised game). The catalog not read now
(library_unread: system link's list, or ONLINE PLAY's first seconds), the library's index of the last one first:
0x10000 | its picture there. Only when the library hasn't one, its host's, at its missing name's slot: 1 in the file,
3 just got, 0 not (yet) */
int oxbox_menus_host_picture(void const *server, char const *map, long slot, int library_unread)
{
	int result;
	long library_picture;

	if (!map || map[0] != '+' || strlen(map) >= sizeof(host_picture.want) || slot < 0 || slot >= HOST_PICTURE_SLOTS)
		return 0;
	if (library_unread && (library_picture = library_index_picture(map)) >= 0)
	{
		if (host_picture.phase && !strcmp(host_picture.want, map))
			host_picture_stop();
		return (int)(0x10000 | (library_picture & 0x3FF));
	}
	if (!strcmp(host_picture.key[slot], map))
	{
		result = host_picture.fresh[slot] ? 3 : 1;
		host_picture.fresh[slot] = 0;
		return result;
	}
	if (host_picture.phase && (strcmp(host_picture.want, map) || host_picture.slot != slot))
		host_picture_stop();                     /* (another game's panel now: that one's asked for instead) */
	if (!host_picture.phase)
	{
		if (!strcmp(host_picture.failed, map) && system_milliseconds() - host_picture.failed_at < HOST_PICTURE_AGAIN_MS)
			return 0;
		host_picture_start(server, map, slot);
	}
	host_picture_step();
	if (strcmp(host_picture.key[slot], map))
		return 0;
	host_picture.fresh[slot] = 0;
	return 3;
}

/* ---------- (v1.261) the update offer in one of Bungie's boxes

Llama: the main menu's offer of a newer release in a Bungie box, not ours: ui.map's profile delete confirmation
(ATTENTION, its text, B=CANCEL A=OK), its text box showing ours (ui_widget.c ui_widget_port_text_set). Its A and B
call the profile delete's event functions (76 delete_player_profile_final, 78 cancel_profile_delete), which ask
oxbox_confirm_answer first: while the box is ours, they answer the offer (oxbox_sdk.c oxbox_update_answer). */

#define CONFIRM_WIDGET "ui\\shell\\error\\confirm_delete_profile_modal_fullscreen"

void *ui_widget_load_by_name_or_tag(char const *name, long tag_index, void *parent, short local_player_index,
	long topmost_tag, long parent_tag, short child_index);
void *ui_widget_get_active_widget(short local_player_index);
void ui_widget_port_text_set(void *text_box, wchar_t const *text);
void oxbox_update_answer(int ok);

static struct
{
	struct menu_widget_instance *widget;     /* (the box open for our question, NULL none) */
	wchar_t text[160];
} confirm;

/* the offer's box opened at the main menu (oxbox_sdk.c oxbox_update_frame): TRUE when it's up */
int oxbox_menus_update_dialog(long found_release, long installed_release, long found_build, long build)
{
	struct menu_widget_instance *top = (struct menu_widget_instance *)ui_widget_get_active_widget(0), *widget;
	char text[160];
	int k;

	if (found_release > installed_release)
		text_print(text, sizeof(text), "Halo 1 Unlimited Update Available\rDownload update?\rV%ld -> V%ld",
			installed_release, found_release);
	else
		text_print(text, sizeof(text), "Halo 1 Unlimited Update Available\rDownload update?\rv1.%02ld -> v1.%02ld", build,
			found_build);
	for (k = 0; text[k] && k < (int)NUMBEROF(confirm.text) - 1; k++)
		confirm.text[k] = (wchar_t)(unsigned char)text[k];
	confirm.text[k] = 0;
	widget = (struct menu_widget_instance *)ui_widget_load_by_name_or_tag(CONFIRM_WIDGET, NONE, NULL, NONE,
		top ? top->definition_tag_index : NONE, NONE, NONE);
	/* (its box, then the text box: confirm_delete_profile's first child) */
	if (!widget || !widget->child || !widget->child->child)
	{
		platform_log("menus: no update box (%s): the offer in our own", CONFIRM_WIDGET);
		return FALSE;
	}
	ui_widget_port_text_set(widget->child->child, confirm.text);
	confirm.widget = widget;
	platform_log("update: offered in Bungie's box");
	return TRUE;
}

static void confirm_forget(void)
{
	confirm.widget = NULL;
}

/* A (ok 1) or B in a profile delete box: 1 when it's ours, the offer answered */
int oxbox_menus_confirm_answer(void *widget, int ok)
{
	if (!confirm.widget || (struct menu_widget_instance *)widget != confirm.widget)
		return 0;
	confirm.widget = NULL;
	oxbox_update_answer(ok);
	return 1;
}

/* ---------- (v1.270) White's map list preview from a system link lobby, then that lobby's map list again

The preview leaves the lobby (the showcase hosts its own game: showcase.c), so what makes it again is kept here in
pages of its own (OXMENU itself goes while the preview's map plays): the map previewed, the gametype and its options,
and which of this console's players were in it. Once the menus are back, a LAN lobby as the showcase makes its own
(the fast setup), then a moment later (the fast setup clears the map and gametype) those settings and players, and
the host's map list as after a match (network_game_reset_to_pregame_ui: B goes to the lobby, A takes the map). The
lobby's bots come back by themselves (bots.c: the showcase's own count is undone as it ends). Split screen, online
play and the co-op lobby aren't kept: those still go to the main menu */

#define PREVIEW_LOBBY_MAGIC 0x4c425650

struct preview_lobby
{
	unsigned long magic;
	short step;
	unsigned long time;
	char key[128];
	struct game_variant variant;
	struct game_variant_options options;
	boolean joined[MAXIMUM_NUMBER_OF_LOCAL_PLAYERS];
	long profiles[MAXIMUM_NUMBER_OF_LOCAL_PLAYERS];
};

void *oxbox_pages_take(unsigned long bytes);
void oxbox_pages_free(void *base);
boolean hmp_online_chosen(void);
boolean hmp_coop_hosting(void);
struct network_game *network_game_server_get_game(struct network_game_server *server);
boolean main_menu_screen_is_active(void);   /* (ui_widget.h, whose prototypes clash with this file's own) */
void network_game_reset_to_pregame_ui(void);
void saved_game_file_remember_last_used_multiplayer_map(char const *map_name);

void *oxbox_menus_preview_remember(char const *key)
{
	struct network_game_server *server = global_network_game_server_get();
	struct network_game_client *client = global_network_game_client_get();
	struct network_game *game;
	struct preview_lobby *p;
	short k, machine;

	if (!key || strlen(key) >= sizeof(p->key) || !server || !client || network_game_is_splitscreen_local() ||
		hmp_online_chosen() || hmp_coop_hosting() || !(game = network_game_server_get_game(server)) ||
		!(p = (struct preview_lobby *)oxbox_pages_take(sizeof(*p))))
	{
		platform_log("showcase: the preview goes back to the main menu (%s)", !server || !client ? "no lobby" :
			network_game_is_splitscreen_local() ? "split screen" : hmp_online_chosen() ? "online play" :
			hmp_coop_hosting() ? "the co-op lobby" : "no memory");
		return NULL;
	}
	memset(p, 0, sizeof(*p));
	p->magic = PREVIEW_LOBBY_MAGIC;
	strcpy(p->key, key);
	/* (a game just created has no gametype until its map is chosen: Slayer stands in, the next screen asks) */
	if (game->variant.game_engine_index)
		p->variant = game->variant;
	else
		game_engine_get_variant_by_name(&p->variant, "slayer");
	p->options = game->variant_options;
	machine = network_game_client_get_machine_index(client);
	for (k = 0; k < HALO_PORT_MAXIMUM_NETWORK_PLAYERS; k++)
	{
		short controller = game->players[k].controller_index;

		if (network_player_is_present(&game->players[k]) && game->players[k].machine_index == machine && controller >= 0 && controller < MAXIMUM_NUMBER_OF_LOCAL_PLAYERS)
			p->joined[controller] = TRUE;
	}
	/* (a game just created has nobody in it yet: whoever picked a profile for it is joined once it's made again) */
	if (!memchr(p->joined, TRUE, sizeof(p->joined)))
		for (k = 0; k < MAXIMUM_NUMBER_OF_LOCAL_PLAYERS; k++)
			p->joined[k] = player_ui_get_active_player_profile_index(k) != NONE;
	/* (and each one's profile: the main menu the preview comes back through clears them all (main_menu_initialize),
	and a player joined with none gets a made-up name) */
	for (k = 0; k < MAXIMUM_NUMBER_OF_LOCAL_PLAYERS; k++)
		p->profiles[k] = player_ui_get_active_player_profile_index(k);
	platform_log("showcase: the preview comes back to this lobby's map list");
	return p;
}

/* each frame once the preview is over: the lobby made again, step by step; NULL when done (or given up) */
void *oxbox_menus_preview_step(void *state)
{
	struct preview_lobby *p = (struct preview_lobby *)state;
	struct network_game_server *server;
	unsigned long now = GetTickCount();
	short k;

	if (!p || p->magic != PREVIEW_LOBBY_MAGIC)
		return NULL;
	if (!p->time)
		p->time = now;
	if (p->step == 0)
	{
		/* (the main menu up with no game first: 10 seconds at most) */
		if (!main_menu_screen_is_active() || network_game_is_active())
			return now - p->time < 10000 ? p : (platform_log("showcase: the lobby wasn't made again"), oxbox_pages_free(p), NULL);
		main_set_multiplayer_map_name(p->key);
		player_ui_fast_setup_network_server();
		p->step = 1;
		p->time = now;
		return p;
	}
	if (now - p->time < 300)
		return p;
	if ((server = global_network_game_server_get()) != NULL && global_network_game_client_get())
	{
		network_game_server_change_map_name(server, p->key);
		player_ui_set_game_variant(&p->variant);
		player_ui_set_game_variant_options(&p->options);
		network_game_server_change_game_variant(server, &p->variant);
		for (k = 0; k < MAXIMUM_NUMBER_OF_LOCAL_PLAYERS; k++)
			if (p->joined[k])
			{
				struct player_profile profile;

				if (p->profiles[k] != NONE && player_profile_get(p->profiles[k], &profile))
					player_ui_set_active_player_profile(k, p->profiles[k], &profile);
				player_ui_local_player_joined_multiplayer_game(k);
			}
		/* (the map list opens on the last map used: the one previewed, to go on from it) */
		saved_game_file_remember_last_used_multiplayer_map(p->key);
		network_game_reset_to_pregame_ui();
		platform_log("showcase: back at the lobby's map list (%s)", p->key);
	}
	p->magic = 0;
	oxbox_pages_free(p);
	return NULL;
}
