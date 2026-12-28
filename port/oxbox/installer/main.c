/* main.c: the Halo 1 Unlimited installer, an XBE of its own (nxdk; port/oxbox/installer/README.md). It makes OpenCE
from the player's own retail Halo XBE, with the package beside it (opence.oxpk: tools/mkpackage.py) and the pictures
from the game's own ui.map (pictures.c), keeping the retail XBE as default_retail.xbe. Nothing of Microsoft's code or
of Halo's art is in the installer or the package.

A player sees menus climbed with A and B: Install (choose your Halo, then it runs to the end with no questions) or,
installed, Play, Check for updates / Update, Map Packs and More (the original Halo back, About), each item explained
in a panel under the menu; an operation shows a few plain lines, its details going to installer_log.txt. With
developer.ini beside the installer ("developer = 1"; "update_url = <address>" and "allow_unsigned = 1" for a test
update location), a Developer item opens the list below, as the installer was.

The Developer list shows every Halo it finds: the ones it can install to first, in green; the others in grey.
	A      install (or update) OpenCE in the folder chosen
	X      put the retail Halo back (from default_retail.xbe), and its stock maps (stockmaps.c)
	Y      look online for a newer package (download.c: the project's latest release)
	START  play what's in the folder (green ones only)
	WHITE  import a map pack's maps into Halo 1 Unlimited (another Halo's folder: packs.c), or take them out
	B      back to the dashboard
	LT/RT  a page up or down
A package signed by a key it trusts that carries a newer installer (tools/mkpackage.py --installer) offers to update
the installer itself.

A test update location (update_url.txt: download.h) points Y, and the game's updater, at another address, a PC's or a
NAS's; with an allow_unsigned line in it, the test packages there (not signed) are used as signed ones are. */
#include <hal/video.h>
#include <hal/xbox.h>
#include <nxdk/mount.h>
#include <SDL.h>
#include <windows.h>
#include <xboxkrnl/xboxkrnl.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "download.h"
#include "library.h"
#include "logs.h"
#include "package.h"
#include "packart.h"
#include "packs.h"
#include "pictures.h"
#include "scancache.h"
#include "screen.h"
#include "sha256.h"
#include "stockmaps.h"
#include "consolidate.h"
#include "text.h"
#include "xiso.h" /* (installer 83: a Halo kept as a disc image, read in place: its file calls) */
#include "xisowrite.h" /* (installer 89: More..., Make a disc image) */

#include "keys.h"
#include "notices.h"
/* (v1.171, installer 64: the network card and USB stopped before it starts anything: a quick reboot left them writing
into the next program's memory) */
#define OXBOX_QUIESCE_DEFINE
#include "../net/oxbox_quiesce.h"

#define TITLE "Halo 1 Unlimited installer"
/* the installer's version: a package carrying a higher one can update it (tools/mkpackage.py reads it from the mark) */
#ifndef INSTALLER_VERSION
#define INSTALLER_VERSION 90
#endif
__attribute__((used)) static struct
{
	char mark[8];
	unsigned long version;
} const installer_mark = {{'O', 'X', 'I', 'N', 'S', 'T', 'V', '1'}, INSTALLER_VERSION};
/* its own folder's files: D:'s, or H:'s when D: isn't its folder (own_folder: the game's updater) */
static char own_drive = 'D';
static char const *own_path(char const *name);
#define PACKAGE_PATH own_path("opence.oxpk")
#define OLD_PACKAGE_PATH own_path("opence_old.oxpk") /* (the package a download replaced) */
#define DOWNLOAD_PATH own_path("opence_download.oxpk")
#define SCAN_CACHE_PATH own_path("scan_cache.bin") /* (what was found in the Halo folders and packs: scancache.h) */
#define URL_PATH own_path("update_url.txt") /* (a test update location: download.h) */
#define OLD_URL_PATH own_path("installer_url.txt") /* (its earlier name) */
#define OLD_INSTALLER_PATH own_path("installer_old.xbe") /* (the installer an update replaced) */
#define NOTICES_PATH own_path("THIRD_PARTY.txt")
#define LOG_PATH own_path("installer_log.txt")
/* what the installer fills in a build (package.c): its pictures and each header. All of them are left out of its hash
when it's checked (installer 42 has 5: before, 4 fitted, and the fifth, SELECT CAMPAIGN, failed every check) */
#define GENERATED_REGIONS (1 + HEADER_COUNT)
#define LAST_PATH own_path("installer_last.txt") /* the folder of the last install that worked, first in the list next time */
/* the updater: this installer's copy in each Halo folder it installs to (<Halo>\updater\default.xbe), and the note the
game leaves beside it (the game's offer of a newer release: port/oxbox/oxbox_sdk.c) to have it update that folder and
start the game again, with no buttons pressed */
#define UPDATER_FOLDER "updater"
#define AUTO_PATH own_path("auto_update.txt")
#define SETTINGS_PATH own_path("installer_settings.txt") /* "update = always": updates installed without asking */
#define CONTINUE_PATH own_path("update_continue.txt") /* (the installer an update carried goes on with the update) */
static int auto_mode;
static int developer;              /* (developer.ini beside the installer says developer = 1: the Developer screen) */
static char developer_url[512];    /* (its update_url: a test update location, as update_url.txt's) */
static int developer_unsigned;     /* (its allow_unsigned = 1) */
static char developer_library[512]; /* (its library_url: a test map library's catalog; allow_unsigned counts for it too) */
static char developer_logs[512];    /* (its logs_url: where Send logs sends them, for testing) */
static int developer_autoplay;      /* (installer 80, its autoplay = 1: the game started at once, asking nothing: the bot
	trainer's consoles, which nobody presses) */
static int quiet;                  /* (a player's screen runs an operation: its details only in the log: say_in) */
static char task_title[80];        /* (what that screen says it's doing: heading) */
static int stepping;               /* (step: a line for the player, shown under the title) */
static int task_problem;           /* (a warning or a problem in this task: its result waits for a button) */
#define HALO_TITLE_ID 0x4D530004ul
/* Halo 1 Unlimited's own title ID ('LJ' 'HU', 0x4C4A4855: tools/mkxbe.py), so its own save folder (E:\UDATA\4c4a4855)
and storage (E:\TDATA\4c4a4855): its profiles and gametypes are its own, starting empty, and retail Halo's are never
read or written. (v1.53 alone had 'OC' 0002, 4f430002) */
#define OWN_TITLE_FOLDER "4c4a4855"
#define V153_TITLE_FOLDER "4f430002"
#define HALO_TITLE_FOLDER "4d530004"
#define MAX_XBE (16 * 1024 * 1024)
static struct package package;
static int package_ok, package_missing, signature;
static int test_unsigned;          /* (update_url.txt's allow_unsigned: a test location's unsigned packages are used) */
static char updater_halo[260];     /* (the game's updater: the Halo folder it's in, whose update_url.txt counts too) */

/* a package it uses: signed by a key it trusts, or, with a test location that allows it, not signed at all */
static int trusted(int sig)
{
	return sig == PACKAGE_SIGNED || (sig == PACKAGE_UNSIGNED && test_unsigned);
}
static char const *signer;
static char package_error[256];

static unsigned long u32(unsigned char const *p)
{
	return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned long)p[3] << 24);
}

/* ---- the log: the screen below the heading while working, and installer_log.txt ---- */

#define LOG_TOP 5
#define LOG_ROWS (SCREEN_ROWS - LOG_TOP)
#define LOG_COLUMNS (SCREEN_COLUMNS - SCREEN_SPINNER_COLUMNS - 1) /* (beside the spinner's corner) */
static char log_lines[LOG_ROWS][SCREEN_COLUMNS + 1];
static unsigned long log_colours[LOG_ROWS];
static int log_count;

/* (installer 87: started from a disc, its folder can't be written: its lines kept here until it has a folder on the
hard drive, disc_home) */
static char log_pending[8192];

static void log_file(char const *text)
{
	FILE *file = fopen(LOG_PATH, "a");
	if (file)
	{
		fprintf(file, "%s\n", text);
		fclose(file);
	}
	else if (strlen(log_pending) + strlen(text) + 2 < sizeof(log_pending))
	{
		strcat(log_pending, text);
		strcat(log_pending, "\n");
	}
}

static void log_clear(void)
{
	memset(log_lines, 0, sizeof(log_lines));
	log_count = 0;
}

static void say_line(unsigned long colour, char const *text, int length)
{
	if (log_count == LOG_ROWS)
	{
		memmove(log_lines[0], log_lines[1], sizeof(log_lines[0]) * (LOG_ROWS - 1));
		memmove(&log_colours[0], &log_colours[1], sizeof(log_colours[0]) * (LOG_ROWS - 1));
		log_count--;
	}
	text_print(log_lines[log_count], sizeof(log_lines[0]), "%.*s", length, text);
	log_colours[log_count++] = colour;
}

/* ---- a task's receipt: what a player's screen shows under its title. Its steps (done as the next starts), the maps
by name as they're made, grouped (Multiplayer maps, Campaign), a later pass over them as a count, and its result ---- */

enum { RECEIPT_ACTION, RECEIPT_RESULT, RECEIPT_GROUP, RECEIPT_PROBLEM, RECEIPT_STATUS, RECEIPT_BLANK };
#define RECEIPT_MOST 24
static struct receipt_entry
{
	int kind, done, n, m;
	unsigned long colour;               /* (a problem's) */
	char text[200];
	char names[480];                    /* (a group's maps, ", " between) */
	char right[24];                     /* (beside it, in place of "n of m": "12 of 40 MB") */
} receipt[RECEIPT_MOST];
static int receipt_count, receipt_plan;  /* (receipt_plan: entry 0 is the task's plan, until a step takes its place) */
static int receipt_last_n;              /* (the map a pass is on: a lower one starts the next pass) */
static int receipt_pass;
static int receipt_later_total;         /* (a later pass's maps, when not all of them: Halo's 13 without the campaign) */
static int receipt_batch;               /* (Consolidate all: one line a pack, its maps counted on it; its steps in the log) */

/* Halo's maps, as the game calls them (the first 13 multiplayer, then the campaign) */
static struct { char const *file, *name; } const receipt_stock[] = {
	{"beavercreek", "Battle Creek"}, {"bloodgulch", "Blood Gulch"}, {"boardingaction", "Boarding Action"},
	{"carousel", "Derelict"}, {"chillout", "Chill Out"}, {"damnation", "Damnation"}, {"hangemhigh", "Hang 'Em High"},
	{"longest", "Longest"}, {"prisoner", "Prisoner"}, {"putput", "Chiron TL-34"}, {"ratrace", "Rat Race"},
	{"sidewinder", "Sidewinder"}, {"wizard", "Wizard"},
	{"a10", "The Pillar of Autumn"}, {"a30", "Halo"}, {"a50", "The Truth and Reconciliation"},
	{"b30", "The Silent Cartographer"}, {"b40", "Assault on the Control Room"}, {"c10", "343 Guilty Spark"},
	{"c20", "The Library"}, {"c40", "Two Betrayals"}, {"d20", "Keyes"}, {"d40", "The Maw"}};
#define RECEIPT_STOCK_MP 13
#define RECEIPT_STOCK (int)(sizeof(receipt_stock) / sizeof(receipt_stock[0]))

static void receipt_clear(void)
{
	receipt_count = receipt_plan = receipt_last_n = receipt_pass = receipt_later_total = 0;
}

/* a new entry: everything before it is done; a group: the groups before it (a status line goes) */
static struct receipt_entry *receipt_add(int kind)
{
	struct receipt_entry *e;
	int i;
	if (receipt_count && receipt[receipt_count - 1].kind == RECEIPT_STATUS)
		receipt_count--;
	if (kind != RECEIPT_STATUS && kind != RECEIPT_PROBLEM && kind != RECEIPT_BLANK)
		for (i = 0; i < receipt_count; i++)
			if (kind != RECEIPT_GROUP || receipt[i].kind == RECEIPT_GROUP)
				receipt[i].done = 1;
	if (receipt_count == RECEIPT_MOST)
	{
		memmove(&receipt[0], &receipt[1], sizeof(receipt[0]) * (RECEIPT_MOST - 1));
		receipt_count--;
		receipt_plan = 0;
	}
	e = &receipt[receipt_count++];
	memset(e, 0, sizeof(*e));
	e->kind = kind;
	return e;
}

/* the entry running now (a group under its step, else the step), or NULL */
static struct receipt_entry *receipt_running(void)
{
	int i;
	for (i = receipt_count - 1; i >= 0; i--)
		if ((receipt[i].kind == RECEIPT_ACTION || receipt[i].kind == RECEIPT_GROUP) && !receipt[i].done)
			return &receipt[i];
		else if (receipt[i].kind == RECEIPT_ACTION || receipt[i].kind == RECEIPT_RESULT)
			return NULL;
	return NULL;
}

/* a step for the player: "...." at its end: an action (done when the next comes), else a result */
static void receipt_step(char const *text)
{
	int length = (int)strlen(text);
	int action = length > 3 && !strcmp(text + length - 3, "...");
	struct receipt_entry *e;
	if (action && receipt_plan && receipt_count == 1)
		receipt_count = 0;               /* (the plan said it: the steps say it better) */
	receipt_plan = 0;
	if (!action && receipt_count)
		receipt_add(RECEIPT_BLANK);      /* (a line between the steps and the result) */
	e = receipt_add(action ? RECEIPT_ACTION : RECEIPT_RESULT);
	text_print(e->text, sizeof(e->text), "%s", text);
	receipt_last_n = receipt_pass = 0;
}

/* a map made ("name (3 of 23): making it small...", "Converting 3 of 14: x.map"): its name in the receipt, under its
group; a later pass over them, a count. 0: no such line */
static int receipt_progress(char const *text)
{
	char const *of = strstr(text, " of "), *open, *close;
	char name[64];
	int n, m, k, length;
	struct receipt_entry *e = NULL;
	if (!of || of == text || of[-1] < '0' || of[-1] > '9' || of[4] < '0' || of[4] > '9')
		return 0;
	if (receipt_batch)
	{
		/* (all the packs: beside the pack, which pass over its maps and how far: "shrinking 5 of 14") */
		static char const *const words[][2] = {{"Measuring", "measuring"}, {"Reading", "measuring"},
			{"Converting", "shrinking"}, {"Checking", "checking"}, {"Shrinking", "shrinking"}};
		int w;
		if ((e = receipt_running()) == NULL)
			return 1;
		for (w = 0; w < 5 && strncmp(text, words[w][0], strlen(words[w][0])); w++)
			;
		for (open = of; open > text && open[-1] >= '0' && open[-1] <= '9'; open--)
			;
		n = atoi(open);
		text_print(e->right, sizeof(e->right), "%s%s%d of %d", w < 5 ? words[w][1] : "", w < 5 ? " " : "", n,
			atoi(of + 4));
		return 1;
	}
	open = strstr(text, " (");
	close = strstr(of, "):");
	if (open && open < of && close)
	{
		/* "name (n of m): what" */
		n = atoi(open + 2);
		m = atoi(of + 4);
		text_print(name, sizeof(name), "%.*s", (int)(open - text), text);
	}
	else if (!strncmp(text, "Converting ", 11) && (close = strstr(of, ": ")) != NULL)
	{
		n = atoi(text + 11);
		m = atoi(of + 4);
		text_print(name, sizeof(name), "%s", close + 2);
	}
	else
	{
		/* (another "how far along" line: under the step, in place of the last) */
		if (!receipt_count || receipt[receipt_count - 1].kind != RECEIPT_STATUS)
			e = receipt_add(RECEIPT_STATUS);
		else
			e = &receipt[receipt_count - 1];
		text_print(e->text, sizeof(e->text), "%s", text);
		return 1;
	}
	length = (int)strlen(name);
	if (length > 4 && !_stricmp(name + length - 4, ".map"))
		name[length - 4] = 0;
	if (n == receipt_last_n)
		return 1;                        /* (the same map, its next part) */
	if (n < receipt_last_n)
	{
		/* (a later pass over them: one line under the step, counted) */
		receipt_pass++;
		e = receipt_add(RECEIPT_GROUP);
		text_print(e->text, sizeof(e->text), strstr(text, "putting the small map") ? "Putting them in place" :
			"Checking them");
	}
	receipt_last_n = n;
	if (receipt_pass)
	{
		e = receipt_running();
		if (e)
		{
			e->n++;
			e->m = receipt_later_total ? receipt_later_total : m;
		}
		return 1;
	}
	/* (the first pass: its name, under its group) */
	for (k = 0; k < RECEIPT_STOCK && _stricmp(receipt_stock[k].file, name); k++)
		;
	{
		char const *title = k == RECEIPT_STOCK ? "" : k < RECEIPT_STOCK_MP ? "Multiplayer maps" :
			receipt_later_total && receipt_later_total <= RECEIPT_STOCK_MP ? "Campaign (its textures and sounds only)" :
			"Campaign";
		int total = k == RECEIPT_STOCK ? m : k < RECEIPT_STOCK_MP ? RECEIPT_STOCK_MP : RECEIPT_STOCK - RECEIPT_STOCK_MP;
		e = receipt_running();
		if (!e || e->kind != RECEIPT_GROUP || strcmp(e->text, title))
		{
			e = receipt_add(RECEIPT_GROUP);
			text_print(e->text, sizeof(e->text), "%s", title);
			e->m = total;
		}
		e->n++;
		length = (int)strlen(e->names);
		text_print(e->names + length, sizeof(e->names) - length, "%s%s", length ? ", " : "",
			k == RECEIPT_STOCK ? name : receipt_stock[k].name);
	}
	return 1;
}

/* a problem or warning: in the receipt as it's said */
static void receipt_problem(unsigned long colour, char const *text)
{
	struct receipt_entry *e = receipt_add(RECEIPT_PROBLEM);
	e->colour = colour;
	text_print(e->text, sizeof(e->text), "%s", text);
}

/* (lines of the receipt, as drawn) */
#define RECEIPT_TOP (LOG_TOP - 1)
#define RECEIPT_ROWS (SCREEN_ROWS - 1 - RECEIPT_TOP)  /* (the last row: task_wait's buttons) */
static struct receipt_line
{
	unsigned long colour, right_colour;
	int column;
	char text[SCREEN_COLUMNS + 1];
	char right[24];
} receipt_lines[RECEIPT_ROWS * 4];
static int receipt_line_count;

static struct receipt_line *receipt_line(int column, unsigned long colour)
{
	struct receipt_line *l;
	if (receipt_line_count == (int)(sizeof(receipt_lines) / sizeof(receipt_lines[0])))
	{
		memmove(&receipt_lines[0], &receipt_lines[1], sizeof(receipt_lines[0]) * (receipt_line_count - 1));
		receipt_line_count--;
	}
	l = &receipt_lines[receipt_line_count++];
	memset(l, 0, sizeof(*l));
	l->column = column;
	l->colour = colour;
	return l;
}

/* text wrapped at its spaces from column to LOG_COLUMNS (a list: between its names, after their ", ") */
static void receipt_wrap(int column, unsigned long colour, char const *text, int list)
{
	int width = LOG_COLUMNS - column;
	for (;;)
	{
		int length = (int)strlen(text), cut = length;
		if (length > width)
		{
			for (cut = width; cut > width / 3 && (text[cut] != ' ' || (list && text[cut - 1] != ',')); cut--)
				;
			if (cut == width / 3)
				for (cut = width; cut > width / 2 && text[cut] != ' '; cut--)
					;
			if (text[cut] != ' ')
				cut = width;
		}
		text_print(receipt_line(column, colour)->text, SCREEN_COLUMNS + 1, "%.*s", cut, text);
		text += cut;
		while (*text == ' ')
			text++;
		if (!*text)
			return;
	}
}

static void receipt_show(void)
{
	int i, first, r;
	receipt_line_count = 0;
	for (i = 0; i < receipt_count; i++)
	{
		struct receipt_entry const *e = &receipt[i];
		struct receipt_line *l;
		char label[200];
		int length;
		switch (e->kind)
		{
		case RECEIPT_ACTION:
		case RECEIPT_GROUP:
			text_print(label, sizeof(label), "%s", e->text);
			if (e->done)
			{
				/* (done: without its "..." and "(about 5 minutes)") */
				char *note;
				length = (int)strlen(label);
				if (length > 3 && !strcmp(label + length - 3, "..."))
					label[length -= 3] = 0;
				if (length && label[length - 1] == ')' && (note = strrchr(label, '(')) != NULL && note > label &&
					note[-1] == ' ')
					note[-1] = 0;
			}
			if (e->kind == RECEIPT_GROUP && !label[0] && !e->names[0])
				break;
			l = receipt_line(e->kind == RECEIPT_GROUP ? 4 : 2, e->done ? COLOUR_GREY : COLOUR_WHITE);
			text_print(l->text, sizeof(l->text), "%s", label);
			if (e->done)
			{
				text_print(l->right, sizeof(l->right), "%s", e->right[0] ? e->right : "done");
				l->right_colour = COLOUR_GREEN;
			}
			else if (e->right[0])
				text_print(l->right, sizeof(l->right), "%s", e->right);
			else if (e->m)
				text_print(l->right, sizeof(l->right), "%d of %d", e->n, e->m);
			if (!l->right_colour)
				l->right_colour = COLOUR_GREY;
			if (e->kind == RECEIPT_GROUP && e->names[0])
			{
				if (!label[0])
				{
					/* (no group name: the names in its place, the count on the step's line) */
					receipt_line_count--;
					if (receipt_line_count && !e->done)
					{
						struct receipt_line *step_line = &receipt_lines[receipt_line_count - 1];
						text_print(step_line->right, sizeof(step_line->right), "%d of %d", e->n, e->m);
						step_line->right_colour = COLOUR_GREY;
					}
				}
				receipt_wrap(6, COLOUR_DIM, e->names, 1);
			}
			break;
		case RECEIPT_RESULT:
			receipt_wrap(2, COLOUR_WHITE, e->text, 0);
			break;
		case RECEIPT_PROBLEM:
			receipt_wrap(2, e->colour, e->text, 0);
			break;
		case RECEIPT_STATUS:
			receipt_wrap(4, COLOUR_DIM, e->text, 0);
			break;
		case RECEIPT_BLANK:
			receipt_line(0, COLOUR_DIM);
			break;
		}
	}
	/* (too many lines: its last ones) */
	first = receipt_line_count > RECEIPT_ROWS ? receipt_line_count - RECEIPT_ROWS : 0;
	for (r = 0; r < RECEIPT_ROWS; r++)
	{
		struct receipt_line const *l = first + r < receipt_line_count ? &receipt_lines[first + r] : NULL;
		screen_row(RECEIPT_TOP + r, COLOUR_BLACK);
		if (!l)
			continue;
		if (l->right[0])
		{
			int at = LOG_COLUMNS - (int)strlen(l->right);
			screen_text(RECEIPT_TOP + r, l->column, l->colour, "%.*s", at - 1 - l->column, l->text);
			screen_text(RECEIPT_TOP + r, at, l->right_colour, "%s", l->right);
		}
		else
			screen_text(RECEIPT_TOP + r, l->column, l->colour, "%.*s", LOG_COLUMNS - l->column, l->text);
	}
	screen_show();
}

/* (the old name: a task's screen drawn again) */
static void task_line_show(void)
{
	receipt_show();
}

static void say_in(unsigned long colour, char const *format, ...)
{
	char text[256], *at;
	va_list list;
	int r, indent = 0;
	va_start(list, format);
	text_vprint(text, sizeof(text), format, list);
	va_end(list);
	log_file(text);
	/* (a player's screen: the details only in the log, the latest on one dim line under the title; a warning or a
	problem shows below as it does) */
	if (quiet && colour != COLOUR_RED && colour != COLOUR_YELLOW)
	{
		for (at = text; *at == ' ' || *at == '('; at++)
			;
		/* (only what's for the player: a step, or how far along it is; the rest is in the log) */
		if (stepping)
		{
			if (receipt_batch)
				return;
			receipt_step(at);
		}
		else if (!receipt_progress(at))
			return;
		receipt_show();
		return;
	}
	if (quiet)
	{
		task_problem = 1;
		for (at = text; *at == ' '; at++)
			;
		receipt_problem(colour, at);
		receipt_show();
		return;
	}
	/* (a long line wrapped at a space, the rest indented as it was) */
	while (text[indent] == ' ')
		indent++;
	for (at = text; (int)strlen(at) > LOG_COLUMNS;)
	{
		int cut = LOG_COLUMNS;
		while (cut > LOG_COLUMNS / 2 && at[cut] != ' ')
			cut--;
		if (at[cut] != ' ')
			cut = LOG_COLUMNS;
		say_line(colour, at, cut);
		at += cut;
		while (*at == ' ')
			at++;
		if (indent + 2 < LOG_COLUMNS / 2)
		{
			at -= indent + 2;
			memset(at, ' ', (size_t)(indent + 2));
		}
	}
	say_line(colour, at, (int)strlen(at));
	for (r = 0; r < LOG_ROWS; r++)
	{
		screen_row(LOG_TOP + r, COLOUR_BLACK);
		screen_text(LOG_TOP + r, 0, log_colours[r], "%s", log_lines[r]);
	}
	screen_show();
}

#define say(...) say_in(COLOUR_WHITE, __VA_ARGS__)

/* a line for the player (on a task's screen, under its title; else as say) */
static void step(char const *format, ...)
{
	char text[256];
	va_list list;
	va_start(list, format);
	text_vprint(text, sizeof(text), format, list);
	va_end(list);
	stepping = 1;
	say_in(COLOUR_WHITE, "%s", text);
	stepping = 0;
}

static void pictures_step(char const *step)
{
	say("  %s", step);
}

/* the package's signature, as the heading says it */
static char const *signature_text(unsigned long *colour)
{
	static char text[48];
	*colour = signature == PACKAGE_SIGNED ? COLOUR_GREEN : COLOUR_YELLOW;
	if (signature == PACKAGE_SIGNED)
		text_print(text, sizeof(text), "signed (%s)", signer);
	else
		text_print(text, sizeof(text), "%s", signature == PACKAGE_UNKNOWN_KEY ? "signed by a key it doesn't know" :
			"not signed");
	return text;
}

static void player_heading(char const *title);

static void task_line_show(void);

static void heading(char const *what)
{
	if (quiet)
	{
		/* (an operation's own heading on a player's screen: the screen's title stays, and its line) */
		player_heading(task_title);
		task_line_show();
		return;
	}
	screen_clear();
	screen_text(0, 0, COLOUR_YELLOW, "%s, version %d", TITLE, INSTALLER_VERSION);
	if (package_ok)
	{
		unsigned long colour;
		char const *said = signature_text(&colour);
		screen_text(0, SCREEN_COLUMNS - (int)strlen(said), colour, "%s", said);
	}
	screen_text(1, 0, COLOUR_GREY, "Package: ");
	if (package_ok && package.release)
		screen_text(1, 9, COLOUR_WHITE, "%s (release %lu)", package.name, package.release);
	else
		screen_text(1, 9, COLOUR_WHITE, "%s", package_ok ? package.name : "none");
	screen_text(2, 0, COLOUR_DIM, "------------------------------------------------------------------------");
	if (what)
		screen_text(3, 0, COLOUR_WHITE, "%s", what);
	screen_show();
}

/* ---- the controllers: every pad, d-pad or left stick (held: repeats), triggers a page ---- */

enum { NONE, UP, DOWN, PAGE_UP, PAGE_DOWN, A, B, X, Y, START, WHITE, REFRESH };

/* (the background update check's state: a menu watching it is drawn again when it changes: wait_input's REFRESH) */
enum { CHECK_FAILED, CHECK_RUNNING, CHECK_NEWER, CHECK_NEWEST };
static volatile int check_state = CHECK_FAILED;
static int menu_watches_check, check_seen = -1;

static unsigned held_buttons = ~0u; /* (none counts as pressed until it's been seen up) */
static int held_direction;
static DWORD held_since, last_repeat;

/* the pads as last read (pads_main): buttons held (1 << A...), and the direction held */
static volatile unsigned pad_buttons;
static volatile int pad_direction;

/* the pads read every 16 ms on a thread of their own, from the start to the end, whatever else the installer is doing
(a menu, looking round the drives, installing): the dashboard's own back-to-the-dashboard buttons work only while
something reads the pads. Every SDL call is made here */
static DWORD WINAPI pads_main(LPVOID unused)
{
	SDL_GameController *pads[4] = {NULL, NULL, NULL, NULL};
	(void)unused;
	SDL_Init(SDL_INIT_GAMECONTROLLER);
	for (;;)
	{
		SDL_Event e;
		unsigned buttons = 0;
		int direction = NONE, i;
		while (SDL_PollEvent(&e))
		{
			if (e.type == SDL_CONTROLLERDEVICEADDED)
			{
				for (i = 0; i < 4 && pads[i]; i++)
					;
				if (i < 4)
					pads[i] = SDL_GameControllerOpen(e.cdevice.which);
			}
			else if (e.type == SDL_CONTROLLERDEVICEREMOVED)
			{
				for (i = 0; i < 4; i++)
				{
					if (pads[i] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pads[i])) == e.cdevice.which)
					{
						SDL_GameControllerClose(pads[i]);
						pads[i] = NULL;
					}
				}
			}
		}
		for (i = 0; i < 4; i++)
		{
			SDL_GameController *p = pads[i];
			int y;
			if (!p)
				continue;
			buttons |= SDL_GameControllerGetButton(p, SDL_CONTROLLER_BUTTON_A) << A;
			buttons |= (SDL_GameControllerGetButton(p, SDL_CONTROLLER_BUTTON_B) |
				SDL_GameControllerGetButton(p, SDL_CONTROLLER_BUTTON_BACK)) << B;
			buttons |= SDL_GameControllerGetButton(p, SDL_CONTROLLER_BUTTON_X) << X;
			buttons |= SDL_GameControllerGetButton(p, SDL_CONTROLLER_BUTTON_Y) << Y;
			buttons |= SDL_GameControllerGetButton(p, SDL_CONTROLLER_BUTTON_START) << START;
			buttons |= SDL_GameControllerGetButton(p, SDL_CONTROLLER_BUTTON_LEFTSHOULDER) << WHITE; /* (nxdk's White) */
			y = SDL_GameControllerGetAxis(p, SDL_CONTROLLER_AXIS_LEFTY);
			if (SDL_GameControllerGetButton(p, SDL_CONTROLLER_BUTTON_DPAD_UP) || y < -16000)
				direction = UP;
			else if (SDL_GameControllerGetButton(p, SDL_CONTROLLER_BUTTON_DPAD_DOWN) || y > 16000)
				direction = DOWN;
			else if (SDL_GameControllerGetAxis(p, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 16000)
				direction = PAGE_UP;
			else if (SDL_GameControllerGetAxis(p, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000)
				direction = PAGE_DOWN;
		}
		pad_buttons = buttons;
		pad_direction = direction;
		Sleep(16);
	}
	return 0;
}

static void pads_start(void)
{
	HANDLE thread = CreateThread(NULL, 0, pads_main, NULL, 0, NULL);
	if (thread)
	{
		SetThreadPriority(thread, THREAD_PRIORITY_ABOVE_NORMAL); /* (it's never kept waiting by the work) */
		CloseHandle(thread);
	}
}

/* a button pressed since the last look (or a direction, repeating while held); NONE: none */
static int poll_input(void)
{
	unsigned buttons = pad_buttons, pressed;
	int direction = pad_direction, i;
	DWORD now;
	pressed = buttons & ~held_buttons;
	held_buttons = buttons;
	for (i = A; i <= WHITE; i++)
	{
		if (pressed & (1u << i))
			return i;
	}
	now = GetTickCount();
	if (direction != held_direction)
	{
		held_direction = direction;
		held_since = last_repeat = now;
		return direction;
	}
	if (direction != NONE && now - held_since > 400 && now - last_repeat > 90)
	{
		last_repeat = now;
		return direction;
	}
	return NONE;
}

static int library_watch_state(void);
static int library_watch_seen;

/* (the spinner stops while it waits for a button: nothing is being done; and moves again after it, unless spin is 0:
wait_input_then) */
static int wait_input_then(int spin)
{
	int b;
	screen_spinner(0);
	while ((b = poll_input()) == NONE)
	{
		if (menu_watches_check && check_state != check_seen)
		{
			check_seen = check_state;
			b = REFRESH;
			break;
		}
		if (menu_watches_check && library_watch_state() != library_watch_seen)
		{
			library_watch_seen = library_watch_state();
			b = REFRESH;
			break;
		}
		Sleep(16);
	}
	screen_spinner(spin);
	return b;
}

static int wait_input(void)
{
	return wait_input_then(1);
}

/* ---- files ---- */

static int exists(char const *path)
{
	return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
}

/* a whole file (up to MAX_XBE bytes), or NULL */
static unsigned char *read_whole(char const *path, unsigned long *size)
{
	HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	unsigned char *data;
	DWORD got;
	if (file == INVALID_HANDLE_VALUE)
		return NULL;
	*size = GetFileSize(file, NULL);
	if (*size == INVALID_FILE_SIZE || *size > MAX_XBE || !(data = malloc(*size ? *size : 1)))
	{
		CloseHandle(file);
		return NULL;
	}
	if (!ReadFile(file, data, *size, &got, NULL) || got != *size)
	{
		free(data);
		data = NULL;
	}
	CloseHandle(file);
	return data;
}

/* the file's SHA-256 with some of it read as zeros (a build's pictures), as written on the disk; 0 when read */
static int file_sha256(char const *path, unsigned long const *zero_at, unsigned long const *zero_size, int zeros,
	unsigned char *digest, unsigned long *size)
{
	HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	static unsigned char buffer[65536];
	struct sha256 s;
	unsigned long at = 0;
	DWORD got;
	int z;
	if (file == INVALID_HANDLE_VALUE)
		return 1;
	sha256_start(&s);
	while (ReadFile(file, buffer, sizeof(buffer), &got, NULL) && got)
	{
		for (z = 0; z < zeros; z++)
		{
			unsigned long from = zero_at[z] > at ? zero_at[z] : at;
			unsigned long to = zero_at[z] + zero_size[z] < at + got ? zero_at[z] + zero_size[z] : at + got;
			if (from < to)
				memset(buffer + (from - at), 0, to - from);
		}
		sha256_add(&s, buffer, got);
		at += got;
	}
	CloseHandle(file);
	sha256_end(&s, digest);
	*size = at;
	return 0;
}

struct writer
{
	HANDLE file;
};

static int write_part(void *context, unsigned char const *data, unsigned long size)
{
	DWORD put;
	return !WriteFile(((struct writer *)context)->file, data, size, &put, NULL) || put != size;
}

/* (package_make's parts, about 25,000 of them, most a few bytes to a few KB: gathered and written a megabyte at a time.
Each WriteFile is a trip through the kernel and FATX: one a part took ~14 s of an install in xemu. Installer 65) */
#define GATHER_SIZE (1024 * 1024)

struct gatherer
{
	struct writer w;
	unsigned char *buffer;
	unsigned long held;
};

static int gather_flush(struct gatherer *g)
{
	unsigned long held = g->held;
	g->held = 0;
	return held && write_part(&g->w, g->buffer, held);
}

static int gather_part(void *context, unsigned char const *data, unsigned long size)
{
	struct gatherer *g = context;
	while (size)
	{
		unsigned long n = GATHER_SIZE - g->held < size ? GATHER_SIZE - g->held : size;
		memcpy(g->buffer + g->held, data, n);
		g->held += n, data += n, size -= n;
		if (g->held == GATHER_SIZE && gather_flush(g))
			return 1;
	}
	return 0;
}

static HANDLE create(char const *path)
{
	DeleteFileA(path);
	return CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
}

/* (written to the disk before it's closed) */
static int finish(HANDLE file)
{
	IO_STATUS_BLOCK status;
	int ok = NT_SUCCESS(NtFlushBuffersFile(file, &status));
	return CloseHandle(file) && ok;
}

/* ---- XBEs ---- */

/* what an XBE's headers say */
struct xbe_head
{
	int present, halo, opence;
	unsigned long size;
};

static void read_head(char const *path, struct xbe_head *head)
{
	HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	static unsigned char h[16384];
	unsigned long base, cert, count, sections, i;
	DWORD got = 0;
	memset(head, 0, sizeof(*head));
	if (file == INVALID_HANDLE_VALUE)
		return;
	head->present = 1;
	head->size = GetFileSize(file, NULL);
	ReadFile(file, h, sizeof(h), &got, NULL);
	CloseHandle(file);
	if (got < 0x180 || memcmp(h, "XBEH", 4))
		return;
	base = u32(h + 0x104);
	cert = u32(h + 0x118) - base;
	head->halo = cert + 12 <= got && u32(h + cert + 8) == HALO_TITLE_ID;
	/* (an OpenCE build: the perf log's section, OXPERF, which mkxbe.py adds) */
	count = u32(h + 0x11c);
	sections = u32(h + 0x120) - base;
	for (i = 0; i < count && i < 64 && sections + (i + 1) * 0x38 <= got; i++)
	{
		unsigned long name = u32(h + sections + i * 0x38 + 0x14) - base;
		if (name + 7 <= got && !memcmp(h + name, "OXPERF", 7))
			head->opence = 1;
	}
}

static int retail_size(unsigned long size)
{
	int i;
	for (i = 0; package_ok && i < package.count; i++)
	{
		if (package.xbes[i].retail_size == size)
			return 1;
	}
	return 0;
}

/* a retail XBE read whole, and the package's build for it (package_match: its data is the disc's while it's
matched as a patched copy; retail_original() puts the copy's own bytes back) */
struct retail
{
	unsigned char *data;
	unsigned long size;
	struct package_patch patch;
	struct package_xbe const *xbe;
};

static void retail_original(struct retail *r)
{
	package_unpatch(r->data, &r->patch);
}

/* reads path as a retail XBE; r->xbe NULL if the package doesn't know it */
static int retail_read(char const *path, struct retail *r)
{
	memset(r, 0, sizeof(*r));
	r->data = read_whole(path, &r->size);
	if (!r->data)
		return 1;
	if (package_ok)
		r->xbe = package_match(&package, r->data, r->size, &r->patch);
	return 0;
}

static void retail_free(struct retail *r)
{
	free(r->data);
	r->data = NULL;
}

/* ---- the Halo folders ---- */

enum
{
	RETAIL,    /* default.xbe is a retail Halo the package knows */
	INSTALLED, /* default.xbe is OpenCE, and default_retail.xbe a retail Halo the package knows */
	OTHER,     /* default.xbe is another XBE, and default_retail.xbe a retail Halo */
	MISSING,   /* no default.xbe, and default_retail.xbe a retail Halo */
	UNKNOWN    /* no retail Halo the package knows (or default_retail.xbe is in the way) */
};

struct halo
{
	char path[160];   /* "E:\Games\Halo" */
	char device[200]; /* "\Device\Harddisk0\Partition1\Games\Halo" */
	int state;
	struct package_xbe const *retail; /* (the package's build for its retail XBE) */
	int patched;                      /* that retail XBE is a disc's patched for media or regions */
	int backup_in_the_way;            /* default_retail.xbe is there and isn't a retail Halo it knows */
	int opence, up_to_date;
	struct stockmaps_look stock;      /* its 13 multiplayer maps: retail, or small ones drawing on stock.shared */
	int unfinished;                   /* (Halo 1 Unlimited's own folder being built: BUILDING_MARK in it) */
	int iso;                          /* (installer 83) a disc image read in place (xiso.c): read only, never changed */
	/* (installer 89) a game disc's (game_disc): where what the installer writes for it goes, its update in the game's
	storage ("E:\TDATA\4c4a4855\update"), and the hard drive's folder for the maps added to it; "" otherwise */
	char store[48], maps_home[48];
	char note[40];
	char detail[2][SCREEN_COLUMNS + 1];
};

#define MAX_HALOS 128
static struct halo halos[MAX_HALOS];
static int halo_count;
static char last_install[160]; /* (LAST_PATH's folder: "E:\Games\Halo"; empty when none) */

#define BUILDING_MARK "h1u_building.txt" /* (in Halo 1 Unlimited's own folder while it's built: own_install) */

/* ---- (installer 89) the game on a disc: a disc the player made of their install (Make a disc image), burned or in an
ISO loader, in the drive, and this installer the disc's own (its updater folder) or the copy the game's storage keeps.
The disc can't be written: Halo 1 Unlimited's update goes in E:\TDATA\4c4a4855\update (the disc's XBE starts it, as a
retail game starts its title update from its storage), the maps the player adds in the hard drive's folder for them
(disc_home.txt there: the game's choice, or this one's: F: or G: with the most room, else the storage), and this
installer's own files in update\updater. Halo isn't needed: the disc has default_retail.xbe and its maps ---- */
static int game_disc;
#define GAME_DISC_DRIVE "R:"
#define GAME_DISC_DEVICE "\\Device\\CdRom0"
#define GAME_DISC_STORE "E:\\TDATA\\" OWN_TITLE_FOLDER "\\update"
#define GAME_DISC_HOME_NOTE "E:\\TDATA\\" OWN_TITLE_FOLDER "\\disc_home.txt"
#define INSTALL_DATA 1   /* (opence_release.txt's "data N": the kind of stock maps this installer makes, which its game reads) */

/* where an install's own files are written: its folder, or a game disc's update folder */
static char const *write_root(struct halo const *h) { return h->store[0] ? h->store : h->path; }
/* the folder whose maps\ the maps added to an install go in: its own, or a game disc's hard drive folder */
static char const *added_root(struct halo const *h) { return h->maps_home[0] ? h->maps_home : h->path; }

/* a file's "word N" (opence_release.txt's "build 307"): otherwise when it isn't there */
static unsigned long release_word(char const *path, char const *word, unsigned long otherwise)
{
	char text[512], *at;
	size_t n, length = strlen(word);
	FILE *file = fopen(path, "r");
	if (!file)
		return otherwise;
	n = fread(text, 1, sizeof(text) - 1, file);
	fclose(file);
	text[n] = 0;
	for (at = text; (at = strstr(at, word)) != NULL; at += length)
		if ((at == text || at[-1] == '\n') && at[length] == ' ')
			return strtoul(at + length + 1, NULL, 10);
	return otherwise;
}

/* the update in the game's storage is newer than the disc's own game: it's what's installed */
static int game_disc_update_newer(void)
{
	return exists(GAME_DISC_STORE "\\default.xbe") && release_word(GAME_DISC_STORE "\\opence_release.txt", "build", 0) >
		release_word(GAME_DISC_DRIVE "\\opence_release.txt", "build", 0);
}

static int ready(struct halo const *h)
{
	return h->state != UNKNOWN;
}

static char const *const partitions[] = {"E:\\Partition1", "F:\\Partition6", "G:\\Partition7"};

static void to_device(char const *path, char *device, size_t size)
{
	int i;
	for (i = 0; i < 3; i++)
	{
		if (path[0] == partitions[i][0])
		{
			text_print(device, size, "\\Device\\Harddisk0\\%s%s", partitions[i] + 3, path + 2);
			return;
		}
	}
	text_print(device, size, "%s", path);
}

/* "E:\..." from a device path on a partition this has mounted, or 0 */
/* this XBE's own path, as a device's ("\\Device\\Harddisk0\\Partition6\\games\\Halo\\updater\\default.xbe"). A title
started with XLaunchNewImage("D:\\updater\\default.xbe") (the game starting its updater) is given its launcher's D: and
the rest after a ';' ("...\\games\\Halo;\\updater\\default.xbe"): joined here as one path */
static void kernel_image(char *own, int size)
{
	char *semicolon;
	text_print(own, size, "%.*s", XeImageFileName->Length, XeImageFileName->Buffer);
	if ((semicolon = strchr(own, ';')) != NULL)
	{
		char rest[260];
		text_print(rest, sizeof(rest), "%s", semicolon + 1);
		*semicolon = 0;
		if (semicolon > own && semicolon[-1] == '\\')
			semicolon[-1] = 0;
		text_print(own + strlen(own), size - (int)strlen(own), "%s%s", rest[0] == '\\' ? "" : "\\", rest);
	}
}

/* where a drive letter points ("\\Device\\Harddisk0\\Partition6\\games\\Halo\\"), or "" */
static void drive_target(char letter, char *out, int size)
{
	ANSI_STRING name, target;
	OBJECT_ATTRIBUTES attributes;
	HANDLE handle;
	char buffer[260], link[8];
	ULONG length = 0;
	out[0] = 0;
	text_print(link, sizeof(link), "\\??\\%c:", letter);
	RtlInitAnsiString(&name, link);
	InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE, NULL, NULL);
	if (!NT_SUCCESS(NtOpenSymbolicLinkObject(&handle, &attributes)))
		return;
	target.Buffer = buffer;
	target.Length = 0;
	target.MaximumLength = sizeof(buffer) - 1;
	if (NT_SUCCESS(NtQuerySymbolicLinkObject(handle, &target, &length)))
		text_print(out, size, "%.*s", target.Length, target.Buffer);
	NtClose(handle);
}

/* a file of its own folder (own_folder): up to 4 of these at once */
static char const *own_path(char const *name)
{
	static char paths[4][64];
	static int next;
	char *path = paths[next++ & 3];
	text_print(path, sizeof(paths[0]), "%c:\\%s", own_drive, name);
	return path;
}

static int same_folder(char const *a, char const *b)
{
	size_t n = strlen(a), m = strlen(b);
	if (n && a[n - 1] == '\\') n--;
	if (m && b[m - 1] == '\\') m--;
	return n == m && !_strnicmp(a, b, n);
}

/* its own folder as H: (its files are then H:'s: own_path) */
static void own_drive_mount(char const *folder)
{
	char path[300];
	text_print(path, sizeof(path), "%s%s", folder, folder[0] && folder[strlen(folder) - 1] == '\\' ? "" : "\\");
	if (nxIsDriveMounted('H'))
		nxUnmountDrive('H');
	if (nxMountDrive('H', path))
		own_drive = 'H';
}

/* how it was started, for the screen when it has no package (and the log) */
static char started_as[2][200];

/* its own folder. D: is, as nxdk or the kernel made it, when it's started from a dashboard or as one; but the game's
updater was given the game's D:, the Halo folder (XLaunchNewImage("D:\\updater\\default.xbe"), up to v1.74), and its
own path, joined at the launch path's ';', can name another folder than D:'s. Then its own folder is mounted as H:
and its files are read there: D: itself is never changed (a remount of D: hung the installer started from C:). D:
having an updater folder with the game's note in it, and none of its own, says it's the updater given the Halo
folder */
static void own_folder(void)
{
	char own[260], d[260], line[400];
	kernel_image(own, sizeof(own));
	drive_target('D', d, sizeof(d));
	text_print(started_as[0], sizeof(started_as[0]), "Started as %.*s", XeImageFileName->Length,
		XeImageFileName->Buffer);
	text_print(started_as[1], sizeof(started_as[1]), "with D: as %s", d[0] ? d : "(none)");
	if (!_strnicmp(own, "\\Device\\", 8))
	{
		char *slash = strrchr(own, '\\');
		slash[1] = 0;
		if (!same_folder(own, d))
			own_drive_mount(own);
	}
	if (own_drive == 'D' && d[0] && !exists("D:\\auto_update.txt") &&
		exists("D:\\" UPDATER_FOLDER "\\auto_update.txt") && exists("D:\\" UPDATER_FOLDER "\\default.xbe"))
	{
		char updater[300];
		text_print(updater, sizeof(updater), "%s%s" UPDATER_FOLDER "\\", d, d[strlen(d) - 1] == '\\' ? "" : "\\");
		own_drive_mount(updater);
	}
	drive_target(own_drive, d, sizeof(d));
	text_print(line, sizeof(line), "(%s, %s; its folder, %c:, is %s)", started_as[0], started_as[1], own_drive, d);
	log_file(line);
}

/* this XBE's own path as a device's: its own folder (own_folder) and its file's name */
static void own_image(char *own, int size)
{
	char image[260], *name;
	kernel_image(image, sizeof(image));
	name = strrchr(image, '\\');
	drive_target(own_drive, own, size);
	if (!own[0])
	{
		text_print(own, size, "%s", image);
		return;
	}
	text_print(own + strlen(own), size - (int)strlen(own), "%s%s", own[strlen(own) - 1] == '\\' ? "" : "\\",
		name ? name + 1 : "default.xbe");
}

static int from_device(char const *device, char *path, size_t size)
{
	int i;
	/* (C:, the dashboard's partition, which isn't mounted: an installer started from there, as a dashboard, is read
	through D:, its own folder, so it still copies itself into the game as its updater. Not a drive Halo folders are
	looked for on) */
	static char const system_prefix[] = "\\Device\\Harddisk0\\Partition2\\";
	if (!_strnicmp(device, system_prefix, sizeof(system_prefix) - 1))
	{
		char const *name = strrchr(device, '\\');
		text_print(path, size, "%c:\\%s", own_drive, name + 1);
		return 1;
	}
	for (i = 0; i < 3; i++)
	{
		char prefix[64];
		size_t n;
		text_print(prefix, sizeof(prefix), "\\Device\\Harddisk0\\%s\\", partitions[i] + 3);
		n = strlen(prefix);
		if (!_strnicmp(device, prefix, n))
		{
			text_print(path, size, "%c:\\%s", partitions[i][0], device + n);
			return 1;
		}
	}
	return 0;
}

/* the folder's stock maps are small ones this can put back */
static int stock_maps_back(struct halo const *h)
{
	return h->stock.small && h->stock.restorable;
}

/* X does something here: the retail XBE, the retail stock maps, or both */
static int can_restore(struct halo const *h)
{
	return h->state == INSTALLED || h->state == OTHER || h->state == MISSING || stock_maps_back(h);
}

/* what examine looks at, and finds, of a Halo folder (examine_measure: its XBEs read, its stock maps' headers) */
static void examine_measure(struct halo *h)
{
	{
		char mark[220];
		text_print(mark, sizeof(mark), "%s\\" BUILDING_MARK, h->path);
		h->unfinished = GetFileAttributesA(mark) != INVALID_FILE_ATTRIBUTES;
	}
	char main[200], backup[200];
	struct xbe_head main_head, backup_head;
	struct retail r;
	struct package_xbe const *main_retail = NULL, *backup_retail = NULL;
	int main_patched = 0, backup_patched = 0;

	/* (installer 89: a game disc's game is its update in the storage, when that's newer than the disc's own) */
	text_print(main, sizeof(main), "%s\\default.xbe", h->store[0] && game_disc_update_newer() ? h->store : h->path);
	text_print(backup, sizeof(backup), "%s\\default_retail.xbe", h->path);
	read_head(main, &main_head);
	read_head(backup, &backup_head);
	if (main_head.halo && retail_size(main_head.size) && !retail_read(main, &r))
	{
		main_retail = r.xbe, main_patched = r.patch.patched;
		retail_free(&r);
	}
	if (backup_head.present && retail_size(backup_head.size) && !retail_read(backup, &r))
	{
		backup_retail = r.xbe, backup_patched = r.patch.patched;
		retail_free(&r);
	}
	stockmaps_examine(h->path, &h->stock);
	h->opence = main_head.opence;
	h->up_to_date = 0;
	h->backup_in_the_way = backup_head.present && !backup_retail;
	if (main_retail && !h->backup_in_the_way)
	{
		h->state = RETAIL;
		h->retail = main_retail, h->patched = main_patched;
	}
	else if (backup_retail)
	{
		h->state = !main_head.present ? MISSING : h->opence ? INSTALLED : OTHER;
		h->retail = backup_retail, h->patched = backup_patched;
		if (h->state == INSTALLED)
		{
			unsigned long at[GENERATED_REGIONS], size[GENERATED_REGIONS], made;
			unsigned char digest[32];
			int zeros = package_pictures(&package, h->retail, at, size, GENERATED_REGIONS);
			h->up_to_date = !file_sha256(main, at, size, zeros, digest, &made) && made == h->retail->build_size &&
				!memcmp(digest, h->retail->build_sha256, 32);
			/* (installer 89: a game disc's update that didn't reach the game's menus twice running isn't started by the
			disc: Update offered again, which puts it in afresh) */
			if (h->store[0] && release_word(GAME_DISC_STORE "\\starting.txt", "tries", 0) >= 2)
				h->up_to_date = 0;
		}
	}
	else
	{
		h->state = UNKNOWN;
		h->retail = NULL;
	}
}

/* its note and lines, as the lists show them */
static void examine_describe(struct halo *h)
{
	switch (h->state)
	{
	case RETAIL:
		text_print(h->note, sizeof(h->note), "retail Halo: ready to install");
		text_print(h->detail[0], sizeof(h->detail[0]), "default.xbe: retail %s%s.", h->retail->name,
			h->patched ? ", region/media patched" : "");
		text_print(h->detail[1], sizeof(h->detail[1]), "A installs OpenCE (keeping it as default_retail.xbe).");
		if (stock_maps_back(h))
		{
			text_print(h->note, sizeof(h->note), "retail Halo, small stock maps");
			text_print(h->detail[1], sizeof(h->detail[1]), "X puts the retail stock maps back: retail Halo needs them.");
		}
		break;
	case INSTALLED:
		text_print(h->note, sizeof(h->note), h->up_to_date ? "OpenCE (this package's)" : "OpenCE (another build)");
		text_print(h->detail[0], sizeof(h->detail[0]), "default.xbe: OpenCE (%s). Kept: %s.",
			h->up_to_date ? "this package's" : "another build", h->retail->name);
		text_print(h->detail[1], sizeof(h->detail[1]), "%s", h->up_to_date ?
			"A installs it again; X puts the retail Halo back." : "A updates it to this package's; X: retail Halo.");
		break;
	case OTHER:
		text_print(h->note, sizeof(h->note), "another XBE (retail kept)");
		text_print(h->detail[0], sizeof(h->detail[0]), "default.xbe: another XBE. Kept: retail %s.", h->retail->name);
		text_print(h->detail[1], sizeof(h->detail[1]), "A installs OpenCE (keeping that XBE as default_old.xbe).");
		break;
	case MISSING:
		text_print(h->note, sizeof(h->note), "no default.xbe (retail kept)");
		text_print(h->detail[0], sizeof(h->detail[0]), "No default.xbe. Kept: retail %s.", h->retail->name);
		text_print(h->detail[1], sizeof(h->detail[1]), "A installs OpenCE; X puts the retail Halo back.");
		break;
	default:
		if (h->backup_in_the_way)
		{
			text_print(h->note, sizeof(h->note), "default_retail.xbe in the way");
			text_print(h->detail[0], sizeof(h->detail[0]),
				"default_retail.xbe is here, but isn't a retail Halo XBE this package knows.");
			text_print(h->detail[1], sizeof(h->detail[1]), "Move it out of the folder, then start the installer again.");
		}
		else
		{
			text_print(h->note, sizeof(h->note), h->opence ? "OpenCE, but no retail kept" : "modified or unknown XBE");
			text_print(h->detail[0], sizeof(h->detail[0]), "%s",
				!package_ok ? "There's no package to install." :
				"default.xbe isn't a retail Halo XBE this package knows (from a disc).");
			text_print(h->detail[1], sizeof(h->detail[1]),
				"To install here, copy your disc's default.xbe in as default_retail.xbe.");
			if (stock_maps_back(h))
				text_print(h->detail[1], sizeof(h->detail[1]), "X puts the retail stock maps back.");
		}
	}
}

/* v1.142: what examine_measure found, kept between runs (scancache.h) by the folder's key: its two XBEs' sizes and
write times, its maps folder's listing (names, sizes, write times: an unfinished swap's temporary files change it, so
the power-cut recovery runs) and the package's build. Nothing of an unchanged folder is read: before, every Halo
folder's XBEs were read whole and hashed, and its 23 stock maps' headers read, at every start. A folder the installer
has just changed is looked at afresh (examine_fresh) */
struct halo_facts
{
	long state, patched, backup_in_the_way, opence, up_to_date, has_retail;
	unsigned char retail_sha256[32];
	struct stockmaps_look stock;
};
static int examine_fresh;

static unsigned long examine_key(char const *path)
{
	static char const *const xbes[] = {"default.xbe", "default_retail.xbe"};
	WIN32_FIND_DATAA found;
	char pattern[240];
	HANDLE find;
	unsigned long key = 0;
	int i;
	for (i = 0; i < 2; i++)
	{
		text_print(pattern, sizeof(pattern), "%s\\%s", path, xbes[i]);
		find = FindFirstFileA(pattern, &found);
		if (find == INVALID_HANDLE_VALUE)
			key = scan_cache_hash(key, "-", 1);
		else
		{
			key = scan_cache_hash(key, &found.nFileSizeLow, 4);
			key = scan_cache_hash(key, &found.ftLastWriteTime, sizeof(found.ftLastWriteTime));
			FindClose(find);
		}
	}
	text_print(pattern, sizeof(pattern), "%s\\maps\\*", path);
	find = FindFirstFileA(pattern, &found);
	if (find != INVALID_HANDLE_VALUE)
	{
		do
		{
			char name[MAX_PATH];
			int n;
			for (n = 0; found.cFileName[n] && n < MAX_PATH - 1; n++)
				name[n] = (char)(found.cFileName[n] >= 'A' && found.cFileName[n] <= 'Z' ? found.cFileName[n] + 32 :
					found.cFileName[n]);
			key = scan_cache_hash(key, name, (unsigned long)n);
			key = scan_cache_hash(key, &found.nFileSizeLow, 4);
			key = scan_cache_hash(key, &found.ftLastWriteTime, sizeof(found.ftLastWriteTime));
		} while (FindNextFileA(find, &found));
		FindClose(find);
	}
	key = scan_cache_hash(key, &package.build, sizeof(package.build));
	key = scan_cache_hash(key, &package_ok, sizeof(package_ok));
	return key;
}

static void examine(struct halo *h)
{
	struct halo_facts facts;
	unsigned long key = examine_key(h->path);
	char mark[220];
	if (!examine_fresh && !h->store[0] && scan_cache_get(h->path, key, &facts, sizeof(facts)) &&
		(!facts.has_retail || (package_ok && package_find(&package, facts.retail_sha256))))
	{
		h->state = (int)facts.state;
		h->patched = (int)facts.patched;
		h->backup_in_the_way = (int)facts.backup_in_the_way;
		h->opence = (int)facts.opence;
		h->up_to_date = (int)facts.up_to_date;
		h->retail = facts.has_retail ? package_find(&package, facts.retail_sha256) : NULL;
		h->stock = facts.stock;
		text_print(mark, sizeof(mark), "%s\\" BUILDING_MARK, h->path);
		h->unfinished = GetFileAttributesA(mark) != INVALID_FILE_ATTRIBUTES;
	}
	else
	{
		examine_measure(h);
		memset(&facts, 0, sizeof(facts));
		facts.state = h->state;
		facts.patched = h->patched;
		facts.backup_in_the_way = h->backup_in_the_way;
		facts.opence = h->opence;
		facts.up_to_date = h->up_to_date;
		facts.has_retail = h->retail != NULL;
		if (h->retail)
			memcpy(facts.retail_sha256, h->retail->retail_sha256, 32);
		facts.stock = h->stock;
		scan_cache_put(h->path, examine_key(h->path), &facts, sizeof(facts));   /* (after the recovery's changes) */
	}
	examine_describe(h);
}

static int skipped_folder(char const *name)
{
	static char const *const skip[] = {"TDATA", "UDATA", "CACHE", "$RECYCLE.BIN", "System Volume Information"};
	size_t i;
	if (name[0] == '.')
		return 1;
	for (i = 0; i < sizeof(skip) / sizeof(*skip); i++)
	{
		if (!_stricmp(name, skip[i]))
			return 1;
	}
	return 0;
}

static int looking;                          /* (find_halos is looking round the drives: shown on screen) */

static void scan_note(char const *folder)
{
	if (!looking)
		return;
	screen_row(5, COLOUR_BLACK);
	screen_text(4, 0, COLOUR_WHITE, "Looking for Halo: %d found", halo_count);
	screen_text(5, 0, COLOUR_DIM, "%.72s", folder);
	screen_show();
}

/* 1 when folder has a Halo XBE in it (as default.xbe, or default_retail.xbe); *has_main: 1 if it has a default.xbe */
static int halo_in(char const *folder, int *has_main)
{
	char path[200];
	struct xbe_head head;
	text_print(path, sizeof(path), "%s\\default.xbe", folder);
	read_head(path, &head);
	*has_main = head.present;
	if (head.halo)
		return 1;
	text_print(path, sizeof(path), "%s\\default_retail.xbe", folder);
	read_head(path, &head);
	return head.halo;
}

/* folder, if it has a Halo XBE in it (as default.xbe, or default_retail.xbe alone); 1 if it has a default.xbe */
static int add_halo(char const *folder);

/* (installer 83) a disc image's name: Halo kept as an .iso, usually with a launcher (an "attacher" default.xbe) beside it */
static int image_name(char const *name)
{
	size_t n = strlen(name);
	return n > 4 && !_stricmp(name + n - 4, ".iso");
}

/* the disc images in a folder that hold Halo, each added as a Halo of its own (read in place: xiso.c) */
static void add_halo_images(char const *folder)
{
	WIN32_FIND_DATAA found;
	char pattern[220], path[220];
	HANDLE find;
	text_print(pattern, sizeof(pattern), "%s\\*", folder);
	find = FindFirstFileA(pattern, &found);
	if (find == INVALID_HANDLE_VALUE)
		return;
	do
	{
		if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && image_name(found.cFileName) &&
			strlen(folder) + strlen(found.cFileName) + 2 < sizeof(halos[0].path))
		{
			text_print(path, sizeof(path), "%s\\%s", folder, found.cFileName);
			if (xiso_halo_image(path))
				add_halo(path);
		}
	} while (FindNextFileA(find, &found));
	FindClose(find);
}

static int add_halo(char const *folder)
{
	int i, has_main;
	if (!halo_in(folder, &has_main))
		return has_main;
	/* (a Halo's folder may hold its disc image too: an attacher's does) */
	if (!xiso_is_image(folder))
		add_halo_images(folder);
	for (i = 0; i < halo_count; i++)
	{
		if (!_stricmp(halos[i].path, folder))
			return has_main;
	}
	if (halo_count == MAX_HALOS)
		return has_main;
	scan_note(folder);
	text_print(halos[halo_count].path, sizeof(halos[halo_count].path), "%s", folder);
	to_device(folder, halos[halo_count].device, sizeof(halos[halo_count].device));
	halos[halo_count].iso = xiso_is_image(folder);
	examine(&halos[halo_count]);
	halo_count++;
	return 1;
}

/* the folders in this one: each with a Halo is added; one without any XBE is looked in too, `depth` more levels
(E:\Games, E:\Games\Halo mods) */
static void scan(char const *folder, int depth)
{
	WIN32_FIND_DATAA found;
	char pattern[200], path[200];
	HANDLE find;
	text_print(pattern, sizeof(pattern), "%s\\*", folder);
	find = FindFirstFileA(pattern, &found);
	if (find == INVALID_HANDLE_VALUE)
		return;
	do
	{
		if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !skipped_folder(found.cFileName))
		{
			text_print(path, sizeof(path), "%s\\%s", folder, found.cFileName);
			if (!add_halo(path) && depth > 0)
				scan(path, depth - 1);
		}
		else if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && image_name(found.cFileName))
		{
			/* (installer 83: a disc image holding Halo, with no launcher beside it) */
			text_print(path, sizeof(path), "%s\\%s", folder, found.cFileName);
			if (strlen(path) < sizeof(halos[0].path) && xiso_halo_image(path))
				add_halo(path);
		}
	} while (FindNextFileA(find, &found));
	FindClose(find);
}

static void flush_drive(char const *path);

static int is_last_install(struct halo const *h)
{
	return last_install[0] && !_stricmp(h->path, last_install);
}

/* the folder of the last install that worked, from LAST_PATH (none: empty) */
static void last_install_read(void)
{
	FILE *file = fopen(LAST_PATH, "r");
	size_t n;
	last_install[0] = 0;
	if (!file)
		return;
	if (!fgets(last_install, sizeof(last_install), file))
		last_install[0] = 0;
	fclose(file);
	n = strlen(last_install);
	while (n && (last_install[n - 1] == '\n' || last_install[n - 1] == '\r' || last_install[n - 1] == ' '))
		last_install[--n] = 0;
	/* (only a folder on a drive it looks on) */
	if (n < 3 || last_install[1] != ':' || last_install[2] != '\\')
		last_install[0] = 0;
}

/* the drive the installer is on, written out as an install's is */
static void flush_own_drive(void)
{
	char own[260], *slash, drive[260];
	own_image(own, sizeof(own));
	if ((slash = strrchr(own, '\\')) != NULL)
		*slash = 0;
	if (from_device(own, drive, sizeof(drive)))
		flush_drive(drive);
}

/* an install worked: its folder goes first in the list from now on (LAST_PATH, beside the installer, written out) */
static void last_install_write(char const *path)
{
	FILE *file = fopen(LAST_PATH, "w");
	text_print(last_install, sizeof(last_install), "%s", path);
	if (!file)
		return;
	fprintf(file, "%s\n", path);
	fclose(file);
	flush_own_drive();
}

/* the last install's folder at the very top, then the ones it can install to, then the rest (each group as found) */
static void sort_halos(void)
{
	static struct halo sorted[MAX_HALOS];
	int i, n = 0;
	for (i = 0; i < halo_count; i++)
	{
		if (is_last_install(&halos[i]))
			sorted[n++] = halos[i];
	}
	for (i = 0; i < halo_count; i++)
	{
		if (ready(&halos[i]) && !is_last_install(&halos[i]))
			sorted[n++] = halos[i];
	}
	for (i = 0; i < halo_count; i++)
	{
		if (!ready(&halos[i]) && !is_last_install(&halos[i]))
			sorted[n++] = halos[i];
	}
	memcpy(halos, sorted, sizeof(halos[0]) * halo_count);
}

static int packs_listed;                     /* (Map Packs' list is up to date: halo_changed clears it) */

/* the drives looked round for Halo folders, ONCE a run: nothing but the installer changes them while it runs, so from
then on the list is kept, and what the installer changes is looked at again by halo_changed */
static struct halo *player_install(void);

/* (installer 83) the package the Halo folders were looked at with (its build; 0 none; -1 not looked at): a retail Halo
is known by the package's tables, so on a fresh install, where the drives were looked round before the package was
downloaded, every Halo read as unknown and Install said there was none until the installer was started again
(five testers' first runs) */
static long halos_package = -1;

static long package_now(void)
{
	return package_ok ? (long)package.build : 0;
}

/* each Halo folder's state in the log (what a player's Install screen will offer) */
static void halos_log(void)
{
	static char const *const states[] = {"retail", "Halo 1 Unlimited", "another XBE", "no default.xbe", "unknown"};
	char line[260];
	int i;
	for (i = 0; i < halo_count; i++)
	{
		text_print(line, sizeof(line), "halo: %s: %s%s%s", halos[i].path,
			halos[i].state >= 0 && halos[i].state <= UNKNOWN ? states[halos[i].state] : "?", halos[i].note[0] ? ", " : "",
			halos[i].note);
		log_file(line);
	}
}

/* the Halo folders looked at again when the package isn't the one they were looked at with */
static void halos_recheck(void)
{
	int i;
	if (halos_package == package_now() || halos_package < 0)
		return;
	halos_package = package_now();
	for (i = 0; i < halo_count; i++)
		examine(&halos[i]);
	sort_halos();
	scan_cache_save(SCAN_CACHE_PATH);
	log_file("halos: looked at again with the package");
	halos_log();
}

static int write_checked(char const *path, unsigned char const *data, unsigned long size);
static unsigned long long drive_free(char drive);

/* (installer 89) the game disc as an install (it's the one there is: player_install), added to the list when it isn't in
it; NULL if the list is full */
static struct halo *game_disc_halo(void)
{
	struct halo *h;
	FILE *file;
	int i;
	for (i = 0; i < halo_count; i++)
		if (halos[i].store[0])
			return &halos[i];
	if (halo_count >= MAX_HALOS)
		return NULL;
	h = &halos[halo_count];
	memset(h, 0, sizeof(*h));
	text_print(h->path, sizeof(h->path), GAME_DISC_DRIVE);
	text_print(h->device, sizeof(h->device), GAME_DISC_DEVICE);
	text_print(h->store, sizeof(h->store), GAME_DISC_STORE);
	/* (the hard drive's folder for the maps added: the game's choice, else F: or G: with the most room, else the
	storage; made, and written down for the game) */
	if ((file = fopen(GAME_DISC_HOME_NOTE, "r")) != NULL)
	{
		if (!fgets(h->maps_home, sizeof(h->maps_home), file))
			h->maps_home[0] = 0;
		fclose(file);
		h->maps_home[strcspn(h->maps_home, "\r\n")] = 0;
		if (strlen(h->maps_home) < 4 || h->maps_home[1] != ':' || !(GetFileAttributesA(h->maps_home) & FILE_ATTRIBUTE_DIRECTORY) ||
			GetFileAttributesA(h->maps_home) == INVALID_FILE_ATTRIBUTES)
			h->maps_home[0] = 0;
	}
	if (!h->maps_home[0])
	{
		static char const drives[2] = {'F', 'G'};
		unsigned long long best = 0;
		char line[64];
		int d;
		for (d = 0; d < 2; d++)
		{
			unsigned long long room = drive_free(drives[d]);
			if (room >= (2048ull << 20) && room > best)
			{
				best = room;
				text_print(h->maps_home, sizeof(h->maps_home), "%c:\\Halo 1 Unlimited disc", drives[d]);
			}
		}
		if (!h->maps_home[0] || (!CreateDirectoryA(h->maps_home, NULL) && !exists(h->maps_home)))
			text_print(h->maps_home, sizeof(h->maps_home), "E:\\TDATA\\" OWN_TITLE_FOLDER);
		text_print(line, sizeof(line), "%s\n", h->maps_home);
		write_checked(GAME_DISC_HOME_NOTE, (unsigned char const *)line, (unsigned long)strlen(line));
	}
	{
		char maps[80];
		text_print(maps, sizeof(maps), "%s\\maps", h->maps_home);
		CreateDirectoryA(maps, NULL);
	}
	examine(h);
	halo_count++;
	return h;
}

static void find_halos(void)
{
	static int looked;
	char own[260], *slash, path[260];
	unsigned long started = GetTickCount();
	int i;
	if (looked)
	{
		halos_recheck();
		return;
	}
	looked = looking = 1;
	halo_count = 0;
	heading(NULL);
	/* the folder the installer is in, if it's in Halo's (E:\Games\Halo\OpenCE installer: E:\Games\Halo) */
	own_image(own, sizeof(own));
	for (i = 0; i < 2 && (slash = strrchr(own, '\\')); i++)
		*slash = 0;
	if (from_device(own, path, sizeof(path)))
		add_halo(path);
	/* (the last install's folder, even one deeper than the look round goes) */
	if (last_install[0])
		add_halo(last_install);
	for (i = 0; i < 3; i++)
	{
		char root[4] = {partitions[i][0], ':', 0};
		scan(root, 2);
	}
	looking = 0;
	sort_halos();
	scan_cache_save(SCAN_CACHE_PATH);
	halos_package = package_now();
	halos_log();
	{
		unsigned long hits, misses;
		char line[160];
		scan_cache_counts(&hits, &misses);
		text_print(line, sizeof(line), "time: looked round the drives: %d Halo folders in %lu ms (kept facts so far: %lu used, "
			"%lu looked at)", halo_count, GetTickCount() - started, hits, misses);
		log_file(line);
	}
}

/* v1.142: only what the main menu and an update need, at the start: the installer's own folder's Halo and the last
install's (each checked: still there, still Halo 1 Unlimited). The drives are looked round (find_halos) only when a
screen needs every Halo folder (Install, Map Packs, More, Developer), or when there's no install where the last one
was */
static void find_install(void)
{
	char own[260], *slash, path[260];
	unsigned long started = GetTickCount();
	int i;
	if (game_disc)
	{
		game_disc_halo();                /* (installer 89: the disc is the install) */
		return;
	}
	if (halo_count)
	{
		halos_recheck();
		return;
	}
	own_image(own, sizeof(own));
	for (i = 0; i < 2 && (slash = strrchr(own, '\\')); i++)
		*slash = 0;
	if (from_device(own, path, sizeof(path)))
		add_halo(path);
	if (last_install[0])
		add_halo(last_install);
	sort_halos();
	halos_package = package_now();
	{
		char line[160];
		text_print(line, sizeof(line), "time: the install looked at: %d Halo folders in %lu ms", halo_count,
			GetTickCount() - started);
		log_file(line);
	}
	if (!player_install())
		find_halos();
	scan_cache_save(SCAN_CACHE_PATH);
}

/* the installer has changed this Halo folder (NULL: any of them): it's looked at again, added when it's new, dropped
when it's gone; packs: Map Packs' list too (else only what changed in it is looked at again there). The drives aren't
looked round again */
static void halo_changed(char const *changed, int packs)
{
	char folder[160];
	int i, n = 0, has_main, added = 0;
	if (changed)
	{
		text_print(folder, sizeof(folder), "%s", changed);   /* (it may be a path in the list, which moves) */
		for (i = 0; i < halo_count && _stricmp(halos[i].path, folder); i++)
			;
		if (i == halo_count)
		{
			add_halo(folder);
			added = 1;
		}
	}
	for (i = 0; i < halo_count; i++)
	{
		if (!changed || !_stricmp(halos[i].path, folder))
		{
			if (!halo_in(halos[i].path, &has_main))
				continue;                  /* (gone) */
			if (!added)
			{
				examine_fresh = 1;
				examine(&halos[i]);
				examine_fresh = 0;
			}
		}
		if (n != i)
			halos[n] = halos[i];
		n++;
	}
	halo_count = n;
	sort_halos();
	if (packs)
		packs_listed = 0;
	packs_forget();
	scan_cache_save(SCAN_CACHE_PATH);
}

/* ---- installing ---- */

/* everything the drive's driver is holding back written now: the folder's changes (a file deleted, renamed) as well
as the files' contents. (FATX keeps them for a while, so a console switched off just after could lose them) */
static void flush_drive(char const *path)
{
	char device[64];
	ANSI_STRING name;
	OBJECT_ATTRIBUTES attributes;
	IO_STATUS_BLOCK status;
	HANDLE volume;
	NTSTATUS result;
	int i;
	for (i = 0; i < 3 && path[0] != partitions[i][0]; i++)
		;
	if (i == 3)
		return;
	text_print(device, sizeof(device), "\\Device\\Harddisk0\\%s", partitions[i] + 3);
	RtlInitAnsiString(&name, device);
	InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE, NULL, NULL);
	result = NtOpenFile(&volume, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &attributes, &status,
		FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_NONALERT);
	if (NT_SUCCESS(result))
	{
		result = NtFlushBuffersFile(volume, &status);
		NtClose(volume);
	}
	if (!NT_SUCCESS(result))
	{
		char text[96];
		text_print(text, sizeof(text), "(couldn't flush %s: %08lx)", device, (unsigned long)result);
		log_file(text);
	}
}

static unsigned char pictures[PICTURES_SIZE], header[HEADER_COUNT * HEADER_SIZE];

static int free_space(char const *path, unsigned long long need)
{
	ULARGE_INTEGER available, total, free_total;
	char root[4] = {path[0], ':', '\\', 0};
	if (!GetDiskFreeSpaceExA(root, &available, &total, &free_total))
		return 1;
	return available.QuadPart >= need;
}

/* writes data to path (through path.new, checked as written), replacing what's there */
static int write_checked(char const *path, unsigned char const *data, unsigned long size)
{
	char temp[220];
	unsigned char want[32], got[32];
	unsigned long got_size;
	struct writer w;
	text_print(temp, sizeof(temp), "%s.new", path);
	w.file = create(temp);
	if (w.file == INVALID_HANDLE_VALUE)
		return 1;
	if (write_part(&w, data, size))
	{
		CloseHandle(w.file);
		return 1;
	}
	if (!finish(w.file))
		return 1;
	sha256(data, size, want);
	if (file_sha256(temp, NULL, NULL, 0, got, &got_size) || got_size != size || memcmp(want, got, 32))
		return 1;
	DeleteFileA(path);
	return !MoveFileA(temp, path);
}

/* the old default.xbe out of the way: an XBE this didn't make is kept (default_old.xbe, default_old2.xbe...) */
static int set_aside(struct halo *h, char const *main)
{
	char old[220];
	int n;
	if (!exists(main))
		return 0;
	if (h->state != OTHER)
		return !DeleteFileA(main);
	for (n = 1; n < 100; n++)
	{
		if (n == 1)
			text_print(old, sizeof(old), "%s\\default_old.xbe", h->path);
		else
			text_print(old, sizeof(old), "%s\\default_old%d.xbe", h->path, n);
		if (!exists(old))
		{
			say("Kept the XBE that was there as %s", strrchr(old, '\\') + 1);
			return !MoveFileA(main, old);
		}
	}
	return 1;
}

/* the stock maps' showcase files the package carries, as maps\showcase\<name>.txt, the player's choices kept. The
installer remembers what it wrote (<Halo>\opence_showcase.txt: each file's name and the SHA-256 of what it wrote):
- a file it wrote that's still exactly as written: replaced by the package's when that differs (an update);
- a file it wrote that the player changed: never touched again;
- a file it wrote that the player deleted: never written again;
- a file it never wrote: written if it isn't there; one that's there (the player's own, or written before the
  installer remembered) is left be, unless it's already the package's, which it then remembers.
Not being able to write one doesn't stop anything */
#define SHOWCASE_RECORD_MAX 64
struct showcase_record
{
	char name[32];
	unsigned char sha[32];
};

static int hex_value(int c)
{
	return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/* (installer 82: the bot files' records are kept the same way, in opence_bots.txt: kind is "showcase" or "bots") */
static int showcase_records_read(struct halo *h, char const *kind, struct showcase_record *records)
{
	char path[220], line[160];
	FILE *file;
	int count = 0;
	text_print(path, sizeof(path), "%s\\opence_%s.txt", h->path, kind);
	file = fopen(path, "r");
	if (!file)
		return 0;
	while (count < SHOWCASE_RECORD_MAX && fgets(line, sizeof(line), file))
	{
		char *space = strchr(line, ' ');
		int k, ok = 1;
		if (!space || space - line >= 32 || strlen(space + 1) < 64)
			continue;
		*space = 0;
		for (k = 0; k < 32 && ok; k++)
		{
			int high = hex_value(space[1 + 2 * k]), low = hex_value(space[2 + 2 * k]);
			ok = high >= 0 && low >= 0;
			records[count].sha[k] = (unsigned char)(high << 4 | low);
		}
		if (!ok)
			continue;
		text_print(records[count].name, sizeof(records[count].name), "%s", line);
		count++;
	}
	fclose(file);
	return count;
}

static void showcase_records_write(struct halo *h, char const *kind, struct showcase_record const *records, int count)
{
	char path[220];
	FILE *file;
	int i, k;
	text_print(path, sizeof(path), "%s\\opence_%s.txt", h->path, kind);
	file = fopen(path, "w");
	if (!file)
	{
		say_in(COLOUR_YELLOW, "  couldn't write opence_%s.txt: those files won't be updated", kind);
		return;
	}
	for (i = 0; i < count; i++)
	{
		fprintf(file, "%s ", records[i].name);
		for (k = 0; k < 32; k++)
			fprintf(file, "%02x", records[i].sha[k]);
		fprintf(file, "\n");
	}
	fclose(file);
}

/* the stock maps' files of a kind the package carries ("showcase": maps\showcase\<name>.txt; (installer 82) "bots":
maps\bots\<name>.txt, the bots' waypoints), by the rules above */
static void install_stock_files(struct halo *h, char const *kind, unsigned long files,
	void (*file_of)(struct package const *, unsigned long, char *, unsigned char const **, unsigned long *))
{
	static struct showcase_record records[SHOWCASE_RECORD_MAX];
	char path[220], name[32];
	unsigned char const *data;
	unsigned char want[32], got[32];
	unsigned long n, size, got_size, wrote = 0, updated = 0;
	int count, i, changed = 0;
	if (!files)
		return;
	count = showcase_records_read(h, kind, records);
	text_print(path, sizeof(path), "%s\\maps\\%s", h->path, kind);
	CreateDirectoryA(path, NULL);
	for (n = 0; n < files; n++)
	{
		struct showcase_record *record = NULL;
		int there, same_as_package;
		file_of(&package, n, name, &data, &size);
		sha256(data, size, want);
		for (i = 0; i < count; i++)
			if (!_stricmp(records[i].name, name))
				record = &records[i];
		text_print(path, sizeof(path), "%s\\maps\\%s\\%s", h->path, kind, name);
		there = exists(path) && !file_sha256(path, NULL, NULL, 0, got, &got_size);
		same_as_package = there && got_size == size && !memcmp(got, want, 32);
		if (record)
		{
			/* (deleted, changed by the player, or already this package's: left be) */
			if (!there || memcmp(got, record->sha, 32) || same_as_package)
				continue;
			if (write_checked(path, data, size))
				say_in(COLOUR_YELLOW, "  couldn't update maps\\%s\\%s", kind, name);
			else
			{
				memcpy(record->sha, want, 32);
				updated++;
				changed = 1;
			}
			continue;
		}
		if (count == SHOWCASE_RECORD_MAX)
			continue;
		if (there && !same_as_package)
			continue;                  /* (the player's own) */
		if (!there && write_checked(path, data, size))
		{
			say_in(COLOUR_YELLOW, "  couldn't write maps\\%s\\%s", kind, name);
			continue;
		}
		if (!there)
			wrote++;
		text_print(records[count].name, sizeof(records[count].name), "%s", name);
		memcpy(records[count].sha, want, 32);
		count++;
		changed = 1;
	}
	if (changed)
		showcase_records_write(h, kind, records, count);
	if (wrote || updated)
		say("Stock maps' %s files (maps\\%s): %lu added, %lu updated (ones you changed or deleted are kept as you left them)",
			kind, kind, wrote, updated);
}

/* updater\installer.txt: this installer's place, the game's way back to it (OPTIONS > INSTALLER and SEND LOGS start
the installer it names). Installer 73 wrote it at Play; installer 86 at every install and update too: a player who
starts the game from the dashboard (the Stellar console's tester, 2026-12-11) never pressed Play, so the game's
OPTIONS had no installer to start. Never the install's own updater copy: it has no package beside it, and can't tell
the install from another */
static void note_installer(struct halo *h)
{
	char own[260], note[260];
	if (h->store[0])
		return;                          /* (installer 89: a game disc's game starts the newest installer it has) */
	own_image(own, sizeof(own));
	text_print(note, sizeof(note), "%s\\" UPDATER_FOLDER "\\", h->device);
	if (!own[0] || !_strnicmp(own, note, strlen(note)) || !_strnicmp(own, "\\Device\\CdRom", 14))
		return;                          /* (installer 87: nor a disc, which may not be in the drive next time) */
	text_print(note, sizeof(note), "%s\\" UPDATER_FOLDER "\\installer.txt", h->path);
	log_file(write_checked(note, (unsigned char const *)own, (unsigned long)strlen(own)) ?
		"couldn't write updater\\installer.txt (the game's way back to this installer)" :
		"updater\\installer.txt: this installer (the game's OPTIONS > INSTALLER starts it)");
}

/* what the game reads of what's installed (<Halo>\opence_release.txt: the package's release and network version, for
its look for a newer release; installer 87: its build too, so a disc's older package never replaces a newer game),
and this installer's copy as the folder's updater (<Halo>\updater\default.xbe), which the game starts to update it.
Installer 87: with the package beside it (updater\opence.oxpk), so the copy is a whole installer: the game's OPTIONS >
INSTALLER and SEND LOGS start it when the installer that made the install is gone, or was a disc. Neither is needed to
play: a failure is only said */
static int copy_file(char const *from, char const *to);

static void install_updater(struct halo *h)
{
	char path[220], own[260], own_file[260];
	FILE *file;
	unsigned char *data;
	unsigned long size;

	text_print(path, sizeof(path), "%s\\opence_release.txt", write_root(h));
	file = fopen(path, "w");
	if (file)
	{
		/* (installer 89: "data N", the kind of stock maps the game reads, for a game disc's update) */
		fprintf(file, "release %lu\nnetwork %lu\nbuild %lu\ndata %d\n%s\n", package.release, package.network, package.build,
			INSTALL_DATA, package.name);
		fclose(file);
	}
	else
		say_in(COLOUR_YELLOW, "  (couldn't write opence_release.txt: the game won't look for updates)");
	own_image(own, sizeof(own));
	text_print(path, sizeof(path), "%s\\" UPDATER_FOLDER "\\default.xbe", write_root(h));
	if (!from_device(own, own_file, sizeof(own_file)))
	{
		say_in(COLOUR_YELLOW, "  (this installer isn't on the hard drive: no updater copied)");
		return;
	}
	if (!_stricmp(own_file, path))
		return;                        /* (this is that folder's updater) */
	data = read_whole(own_file, &size);
	text_print(path, sizeof(path), "%s\\" UPDATER_FOLDER, write_root(h));
	CreateDirectoryA(path, NULL);
	text_print(path, sizeof(path), "%s\\" UPDATER_FOLDER "\\default.xbe", write_root(h));
	if (!data || write_checked(path, data, size))
		say_in(COLOUR_YELLOW, "  (couldn't copy the installer to updater\\default.xbe: the game can't update itself)");
	else
		say("Copied this installer to updater\\default.xbe (the game's updater)");
	free(data);
	text_print(path, sizeof(path), "%s\\" UPDATER_FOLDER "\\opence.oxpk", write_root(h));
	if (copy_file(PACKAGE_PATH, path))
		say_in(COLOUR_YELLOW, "  (couldn't copy the package to updater\\opence.oxpk: the game's updater can only update)");
	else
		log_file("Copied the package to updater\\opence.oxpk (the updater is a whole installer)");
	note_installer(h);
}

/* the game's own files and folders in a title's storage (E:\TDATA\<title>) */
static char const *const own_files[] = {"hmp_stats.txt", "hmp_good_maps.txt", "hmp_bad_maps.txt", "mapshare.txt",
	"map_check.txt", "opence.ini", "opence_settings.txt", "maps", "perf"};

/* the game's own storage (E:\TDATA\4c4a4855): its own files (map stats and favourites, map lists, T:\maps, its
settings) moved there from where earlier builds kept them, Halo's storage (4d530004: release 1 and the test builds
before v1.53) and v1.53's (4f430002), when they aren't there yet. Moved, never copied: a rename on the same drive,
which takes no room. Nothing of the player's saves is copied or touched: the game's save folder starts empty, its own.
('OC' 0001, which the first test builds used, is Open Crossing's: never touched here.) */
static void own_title_folders(void)
{
	static char const *const earlier[] = {V153_TITLE_FOLDER, HALO_TITLE_FOLDER};
	char from[200], to[200];
	int moved = 0, failed = 0;
	unsigned i, k;

	for (k = 0; k < 2; k++)
	{
		for (i = 0; i < sizeof(own_files) / sizeof(own_files[0]); i++)
		{
			text_print(from, sizeof(from), "E:\\TDATA\\%s\\%s", earlier[k], own_files[i]);
			text_print(to, sizeof(to), "E:\\TDATA\\" OWN_TITLE_FOLDER "\\%s", own_files[i]);
			if (!exists(from) || exists(to))
				continue;
			CreateDirectoryA("E:\\TDATA", NULL);
			CreateDirectoryA("E:\\TDATA\\" OWN_TITLE_FOLDER, NULL);
			if (MoveFileA(from, to))
				moved++;
			else
				failed++;
		}
	}
	/* (v1.53's storage, if that emptied it) */
	RemoveDirectoryA("E:\\TDATA\\" V153_TITLE_FOLDER);
	if (moved || failed)
	{
		say("Moved %d of its own files (map stats, map lists, settings) to its own storage, E:\\TDATA\\" OWN_TITLE_FOLDER,
			moved);
		if (failed)
			say_in(COLOUR_YELLOW, "  (%d couldn't be moved)", failed);
		flush_drive("E:\\");
	}
}

/* map sharing's KEEP DOWNLOADS UNDER (the game's OPTIONS), set once, when the game is installed on E:, where room is
precious: the biggest of 2 GB, 1 GB, 600 MB and 300 MB under half the room free there (else 300 MB), as downloads=<MB>
in the game's settings. Never changed once the settings have one (the player's choice, or an earlier install's). On
another drive: no limit, which the game takes when there's none */
static void downloads_default(struct halo const *h)
{
	static unsigned long const sizes[4] = {2048, 1024, 600, 300};
	char const *path = "E:\\TDATA\\" OWN_TITLE_FOLDER "\\opence_settings.txt";
	char text[600], line[40];
	ULARGE_INTEGER available, total, free_total;
	unsigned long free_mb, got = 0, put = 0;
	HANDLE file;
	int k;

	if ((h->path[0] | 0x20) != 'e' || !GetDiskFreeSpaceExA("E:\\", &available, &total, &free_total))
		return;
	file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file != INVALID_HANDLE_VALUE)
	{
		if (!ReadFile(file, text, sizeof(text) - 1, &got, NULL))
			got = 0;
		CloseHandle(file);
	}
	text[got] = 0;
	if (strstr(text, "downloads="))
		return;
	free_mb = (unsigned long)(available.QuadPart >> 20);
	for (k = 0; k < 3 && sizes[k] > free_mb / 2; k++)
		;
	CreateDirectoryA("E:\\TDATA", NULL);
	CreateDirectoryA("E:\\TDATA\\" OWN_TITLE_FOLDER, NULL);
	file = CreateFileA(path, GENERIC_WRITE, 0, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_HANDLE_VALUE)
		return;
	SetFilePointer(file, 0, NULL, FILE_END);
	text_print(line, sizeof(line), "%sdownloads=%lu\r\n", got && text[got - 1] != '\n' ? "\r\n" : "", sizes[k]);
	WriteFile(file, line, (unsigned long)strlen(line), &put, NULL);
	CloseHandle(file);
	say("Downloaded maps kept under %lu MB (%lu MB free on E:; OPTIONS in the game changes it).", sizes[k], free_mb);
	flush_drive("E:\\");
}

/* ---- the pictures kept (installer 65): what pictures_make made from an install's ui.map, kept in its updater folder
(updater\pictures.bin), so an update doesn't read ui.map and make them again. Used only when made by the same picture
code (pictures_code) from the same ui.map (its size, write time and first 2048 bytes), and its own SHA-256 reads
right; else they're made again, and kept. (The player's own art, as the XBE beside it is: it never leaves the Xbox) ---- */

#define KEPT_PICTURES_MAGIC 0x4350584Ful   /* "OXPC" */
#define KEPT_PICTURES_SIZE (PICTURES_SIZE + HEADER_COUNT * HEADER_SIZE)

struct kept_pictures
{
	unsigned long magic, code, pictures_size, header_size, ui_size, ui_time_low, ui_time_high;
	unsigned char ui_head[32];
	unsigned char sha[32];            /* (of what follows: the pictures, then the headers) */
};

/* what the kept pictures must have been made from; 0 when it reads (1: none can be used) */
static int kept_pictures_key(char const *ui_map, struct kept_pictures *key)
{
	WIN32_FILE_ATTRIBUTE_DATA data;
	unsigned char head[2048];
	FILE *file;
	int got;
	memset(key, 0, sizeof(*key));
	if (!pictures_code || !GetFileAttributesExA(ui_map, GetFileExInfoStandard, &data) || data.nFileSizeHigh ||
		!(file = fopen(ui_map, "rb")))
		return 1;
	got = fread(head, 1, sizeof(head), file) == sizeof(head);
	fclose(file);
	if (!got)
		return 1;
	key->magic = KEPT_PICTURES_MAGIC;
	key->code = pictures_code;
	key->pictures_size = PICTURES_SIZE;
	key->header_size = HEADER_COUNT * HEADER_SIZE;
	key->ui_size = data.nFileSizeLow;
	key->ui_time_low = data.ftLastWriteTime.dwLowDateTime;
	key->ui_time_high = data.ftLastWriteTime.dwHighDateTime;
	sha256(head, sizeof(head), key->ui_head);
	return 0;
}

/* the kept pictures into pictures[] and header[]; 0 when they were there and right */
static int kept_pictures_read(struct halo *h, struct kept_pictures const *key)
{
	char path[220];
	unsigned char *data, sha[32];
	unsigned long size;
	int right;
	text_print(path, sizeof(path), "%s\\" UPDATER_FOLDER "\\pictures.bin", write_root(h));
	if (!(data = read_whole(path, &size)))
		return 1;
	right = size == sizeof(*key) + KEPT_PICTURES_SIZE && !memcmp(data, key, offsetof(struct kept_pictures, sha));
	if (right)
	{
		sha256(data + sizeof(*key), KEPT_PICTURES_SIZE, sha);
		right = !memcmp(sha, ((struct kept_pictures const *)data)->sha, 32);
	}
	if (right)
	{
		memcpy(pictures, data + sizeof(*key), PICTURES_SIZE);
		memcpy(header, data + sizeof(*key) + PICTURES_SIZE, HEADER_COUNT * HEADER_SIZE);
	}
	free(data);
	return !right;
}

/* pictures[] and header[] kept for the next time (nothing said if it can't: they're made again then) */
static void kept_pictures_write(struct halo *h, struct kept_pictures const *key)
{
	char path[220];
	unsigned char *data = malloc(sizeof(*key) + KEPT_PICTURES_SIZE);
	struct kept_pictures *kept = (struct kept_pictures *)data;
	if (!data)
		return;
	*kept = *key;
	memcpy(data + sizeof(*key), pictures, PICTURES_SIZE);
	memcpy(data + sizeof(*key) + PICTURES_SIZE, header, HEADER_COUNT * HEADER_SIZE);
	sha256(data + sizeof(*key), KEPT_PICTURES_SIZE, kept->sha);
	text_print(path, sizeof(path), "%s\\" UPDATER_FOLDER, write_root(h));
	CreateDirectoryA(path, NULL);
	text_print(path, sizeof(path), "%s\\" UPDATER_FOLDER "\\pictures.bin", write_root(h));
	log_file(write_checked(path, data, sizeof(*key) + KEPT_PICTURES_SIZE) ? "pictures: couldn't keep them in updater\\pictures.bin" :
		"pictures: kept in updater\\pictures.bin");
	free(data);
}

static int install(struct halo *h)
{
	char main[200], backup[200], temp[220], ui_map[200], error[256], line[SCREEN_COLUMNS + 8];
	unsigned long zero_at[GENERATED_REGIONS], zero_size[GENERATED_REGIONS], made_size;
	unsigned char digest[32];
	int zeros, have_pictures, kept, failed;
	struct retail r;
	struct gatherer g;
	struct kept_pictures key;
	unsigned long started = GetTickCount(), retail_ms, pictures_ms, written_ms, checked_ms;

	/* (installer 89: a game disc's update is written in the game's storage; what it's made from, read from the disc) */
	text_print(main, sizeof(main), "%s\\default.xbe", write_root(h));
	text_print(backup, sizeof(backup), "%s\\default_retail.xbe", h->path);
	text_print(temp, sizeof(temp), "%s\\default.xbe.new", write_root(h));
	text_print(ui_map, sizeof(ui_map), "%s\\maps\\ui.map", h->path);
	if (h->store[0])
	{
		CreateDirectoryA("E:\\TDATA", NULL);
		CreateDirectoryA("E:\\TDATA\\" OWN_TITLE_FOLDER, NULL);
		CreateDirectoryA(h->store, NULL);
	}
	text_print(line, sizeof(line), "Installing OpenCE in %s", h->path);
	heading(line);
	log_clear();
	{
		unsigned long colour;
		char const *said = signature_text(&colour);
		say("Installing %s", package.name);
		if (!quiet)
			say_in(colour, "  (release %lu, %s)", package.release, said);
		else
			log_file(said);
		say("in %s", h->path);
	}
	/* the retail XBE, checked again */
	if (retail_read(h->state == RETAIL ? main : backup, &r) || r.xbe != h->retail)
	{
		say_in(COLOUR_RED, "The retail XBE couldn't be read, or changed: look again.");
		retail_free(&r);
		return 1;
	}
	/* (installer 89: a game disc made by an installer whose stock maps this one's game can't read: a new disc is needed) */
	if (h->store[0])
	{
		char release[40];
		unsigned long disc_data;
		text_print(release, sizeof(release), "%s\\opence_release.txt", h->path);
		disc_data = release_word(release, "data", 1);
		if (disc_data < INSTALL_DATA)
		{
			say_in(COLOUR_RED, "This version needs a disc made with it: make a new disc from an install on a hard drive "
				"(More..., Make a disc image).");
			retail_free(&r);
			return 1;
		}
	}
	if (!free_space(write_root(h), (unsigned long long)h->retail->build_size + r.size + 1024 * 1024))
	{
		say_in(COLOUR_RED, "Not enough room on the drive (%lu KB needed).", (h->retail->build_size + r.size) / 1024 + 1024);
		retail_free(&r);
		return 1;
	}
	retail_ms = GetTickCount() - started;
	/* the pictures, from the game's own ui.map: the ones made last time when they're right (installer 65) */
	kept = !kept_pictures_key(ui_map, &key) && !kept_pictures_read(h, &key);
	if (kept)
	{
		say("Menu pictures: the ones made last time (updater\\pictures.bin)");
		have_pictures = 1;
	}
	else
	{
		say("Making the pictures from maps\\ui.map:");
		pictures_progress = pictures_step;
		have_pictures = !pictures_make(ui_map, pictures, header, error);
		if (!have_pictures)
			say_in(COLOUR_YELLOW, "  no pictures (%s): they'll be blank", error);
		else if (key.magic)
			kept_pictures_write(h, &key);
	}
	pictures_ms = GetTickCount() - started;
	/* the build, beside the old XBE (from the disc's bytes) */
	say("Making OpenCE from %s%s...", h->retail->name, r.patch.patched ? " (region/media patched)" : "");
	g.held = 0;
	g.buffer = malloc(GATHER_SIZE);
	g.w.file = g.buffer ? create(temp) : INVALID_HANDLE_VALUE;
	if (g.w.file == INVALID_HANDLE_VALUE)
	{
		free(g.buffer);
		say_in(COLOUR_RED, "Couldn't create default.xbe.new.");
		retail_free(&r);
		return 1;
	}
	failed = package_make(&package, h->retail, r.data, have_pictures ? pictures : NULL, have_pictures ? header : NULL,
		gather_part, &g, error);
	if (!failed && gather_flush(&g))
	{
		failed = 1;
		text_print(error, sizeof(error), "couldn't write the new XBE");
	}
	free(g.buffer);
	if (failed)
	{
		CloseHandle(g.w.file);
		DeleteFileA(temp);
		say_in(COLOUR_RED, "%s", error);
		retail_free(&r);
		return 1;
	}
	if (!finish(g.w.file))
	{
		DeleteFileA(temp);
		say_in(COLOUR_RED, "Couldn't finish writing default.xbe.new.");
		retail_free(&r);
		return 1;
	}
	written_ms = GetTickCount() - started;
	zeros = package_pictures(&package, h->retail, zero_at, zero_size, GENERATED_REGIONS);
	if (file_sha256(temp, zero_at, zero_size, zeros, digest, &made_size) || made_size != h->retail->build_size ||
		memcmp(digest, h->retail->build_sha256, 32))
	{
		DeleteFileA(temp);
		say_in(COLOUR_RED, "default.xbe.new didn't read back right: nothing changed.");
		retail_free(&r);
		return 1;
	}
	say("  written and checked (%lu KB)", made_size / 1024);
	checked_ms = GetTickCount() - started;
	/* the retail XBE kept, as it was */
	if (h->state == RETAIL && !exists(backup))
	{
		retail_original(&r);
		if (write_checked(backup, r.data, r.size))
		{
			DeleteFileA(temp);
			say_in(COLOUR_RED, "Couldn't keep the retail XBE: nothing changed.");
			retail_free(&r);
			return 1;
		}
		say("Kept the retail XBE as default_retail.xbe");
	}
	retail_free(&r);
	/* and the new one in its place */
	if (set_aside(h, main) || !MoveFileA(temp, main))
	{
		say_in(COLOUR_RED, "Couldn't put default.xbe.new in place of default.xbe.");
		say("(The retail XBE is safe in default_retail.xbe.)");
		return 1;
	}
	if (!h->store[0])
	{
		install_stock_files(h, "showcase", package.showcase_count, package_showcase_file);
		install_stock_files(h, "bots", package.bots_count, package_bots_file);
	}
	else
	{
		/* (a game disc: its stock maps' showcase and bot files stay the disc's; the update starts afresh, not counted as
		failing before) */
		char note[80];
		text_print(note, sizeof(note), "%s\\starting.txt", h->store);
		DeleteFileA(note);
		log_file("game disc: the update is in the game's storage; the disc's showcase and bot files stay as they are");
	}
	install_updater(h);
	own_title_folders();
	downloads_default(h);
	{
		char times[160];
		unsigned long all_ms = GetTickCount() - started;
		text_print(times, sizeof(times), "time: installed in %lu ms: retail XBE read %lu, pictures %lu (%s), XBE written %lu, "
			"checked %lu, the rest %lu", all_ms, retail_ms, pictures_ms - retail_ms, kept ? "kept" : "made",
			written_ms - pictures_ms, checked_ms - written_ms, all_ms - checked_ms);
		log_file(times);
	}
	say_in(COLOUR_GREEN, h->store[0] ? "Done: the disc's update is in the game's storage." :
		"Done: OpenCE is this folder's default.xbe.");
	return 0;
}

/* ---- the stock maps (stockmaps.c): the package is let go while it works, for its 17 MB of a map's tags and more ---- */

static void package_read(void);

static void stock_maps_say(int warning, char const *text)
{
	say_in(warning ? COLOUR_YELLOW : COLOUR_WHITE, "%s", text);
}

/* (for the log: what it has to work with) */
static void log_memory(void)
{
	MM_STATISTICS statistics;
	char line[64];
	statistics.Length = sizeof(statistics);
	if (NT_SUCCESS(MmQueryStatistics(&statistics)))
	{
		text_print(line, sizeof(line), "(memory free: %lu KB)", statistics.AvailablePages * 4);
		log_file(line);
	}
}

/* ---- the cache drives X, Y and Z (partitions 3-5): the stock maps swap makes its small maps there (stockmaps.h). They're
the installer's to use while it runs (nothing else can run then): a game that finds its cache gone makes it again ---- */

static char const *const cache_letters[STOCKMAPS_CACHES] = {"X:", "Y:", "Z:"};

static unsigned long long cache_free(int i)
{
	ULARGE_INTEGER available, total, free_total;
	char root[4] = {cache_letters[i][0], ':', '\\', 0};
	return GetDiskFreeSpaceExA(root, &available, &total, &free_total) ? available.QuadPart : 0;
}

/* mounted, and those whose room reads (formatted) given to the swap; what a swap left there goes */
static void cache_drives(void)
{
	char line[160];
	int i, n = 0;
	n += text_print(line, sizeof(line), "cache drives:");
	for (i = 0; i < STOCKMAPS_CACHES; i++)
	{
		char device[40];
		ULARGE_INTEGER available, total, free_total;
		char root[4] = {cache_letters[i][0], ':', '\\', 0};
		text_print(device, sizeof(device), "\\Device\\Harddisk0\\Partition%d\\", 3 + i);
		if (nxMountDrive(cache_letters[i][0], device) && GetDiskFreeSpaceExA(root, &available, &total, &free_total))
		{
			stockmaps_cache[i] = cache_letters[i];
			n += text_print(line + n, sizeof(line) - (size_t)n, " %s %lu of %lu MB free", cache_letters[i],
				(unsigned long)(available.QuadPart >> 20), (unsigned long)(total.QuadPart >> 20));
		}
		else
			n += text_print(line + n, sizeof(line) - (size_t)n, " %s not there", cache_letters[i]);
	}
	log_file(line);
	stockmaps_cache_clear();
}

/* everything in a folder deleted, folders and all (to a depth of 16) */
static void delete_tree(char const *folder, int depth)
{
	WIN32_FIND_DATAA found;
	char pattern[240], path[240];
	HANDLE find;
	text_print(pattern, sizeof(pattern), "%s\\*", folder);
	find = FindFirstFileA(pattern, &found);
	if (find == INVALID_HANDLE_VALUE)
		return;
	do
	{
		if (!strcmp(found.cFileName, ".") || !strcmp(found.cFileName, ".."))
			continue;
		text_print(path, sizeof(path), "%s\\%s", folder, found.cFileName);
		SetFileAttributesA(path, FILE_ATTRIBUTE_NORMAL);
		if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
		{
			if (depth < 16)
			{
				delete_tree(path, depth + 1);
				RemoveDirectoryA(path);
			}
		}
		else
			DeleteFileA(path);
	} while (FindNextFileA(find, &found));
	FindClose(find);
}

/* room on the cache drives for the swap's small maps: if they haven't enough between them, they're emptied, the fullest
first, until they have (without it the swap reads each retail map twice: it takes longer, but works the same) */
static void cache_make_room(char const *halo)
{
	unsigned long long need = stockmaps_cache_need(halo), have = 0;
	int i, emptied[STOCKMAPS_CACHES] = {0};
	char line[160];
	if (!need)
	{
		log_file("cache drives: not needed (the small maps are made in the maps folder: its drive has the room)");
		return;
	}
	for (;;)
	{
		unsigned long long least = ~0ull;
		int fullest = -1;
		have = 0;
		for (i = 0; i < STOCKMAPS_CACHES; i++)
		{
			unsigned long long room;
			if (!stockmaps_cache[i])
				continue;
			room = cache_free(i);
			have += room;
			if (!emptied[i] && room < least)
				least = room, fullest = i;
		}
		if (have >= need || fullest < 0)
			break;
		text_print(line, sizeof(line), "cache drives: %lu MB free, the swap's small maps need %lu: emptying %s",
			(unsigned long)(have >> 20), (unsigned long)(need >> 20), cache_letters[fullest]);
		log_file(line);
		delete_tree(cache_letters[fullest], 0);
		emptied[fullest] = 1;
	}
	text_print(line, sizeof(line), "cache drives: %lu MB free for the swap's small maps (they need %lu)", (unsigned long)(have >> 20),
		(unsigned long)(need >> 20));
	log_file(line);
}

/* how long the spinner spent drawing since `since` (screen_spinner_busy_ms), for the log after a swap or restore's time lines */
static void log_spinner(unsigned long since)
{
	char line[96];
	unsigned long ms = screen_spinner_busy_ms() - since;
	text_print(line, sizeof(line), "time: the spinner drew for %lu.%lu s of it", ms / 1000u, ms / 100u % 10u);
	log_file(line);
}

static int stock_maps_restore(struct halo *h)
{
	char error[256];
	int failed, b;
	unsigned long spun;
	say("This puts the retail maps back too: it takes about half an hour, and needs room for them (about 1.2 GB free).");
	say_in(COLOUR_GREY, "(A map pack that draws on stock.shared needs it: installing here again remakes it.)");
	say_in(COLOUR_YELLOW, "A: go on   B: leave everything as it is");
	while ((b = wait_input()) != A && b != B)
		;
	if (b == B)
	{
		say("Nothing changed.");
		return 1;
	}
	stockmaps_flush_drive = flush_drive;
	stockmaps_log = log_file;
	package_free(&package);
	log_memory();
	spun = screen_spinner_busy_ms();
	failed = stockmaps_restore(h->path, stock_maps_say, error);
	log_spinner(spun);
	package_read();
	if (failed)
	{
		say_in(COLOUR_RED, "%s", error);
		say("The retail XBE wasn't put back: this folder still plays Halo 1 Unlimited.");
		return 1;
	}
	say("  maps back, each checked against the original's size and CRC");
	return 0;
}

/* after an install, by hand (the game's updater never asks): the retail stock maps swapped for small ones, if the
player wants. A failure changes nothing: the retail maps play as they did */
static void offer_stock_maps(struct halo *h)
{
	char error[256];
	int b, failed;
	unsigned long spun;
	stockmaps_examine(h->path, &h->stock);
	/* (all 23 there, each retail or small: some small is a swap that stopped, to go on with) */
	if (h->stock.small == STOCK_MAPS || h->stock.small + h->stock.retail_sized != STOCK_MAPS)
		return;
	if (h->stock.small)
		say("The maps here were being made small: %d of %d are done. Finish it? It saves more room as it goes.", h->stock.small,
			STOCK_MAPS);
	else
	{
		say("Save about 800 MB? The 23 multiplayer and campaign maps can share one file, stock.shared, for their textures and "
			"sounds.");
		say("It takes about five minutes, and needs about 350 MB free while it works.");
	}
	say("Retail Halo can't play them that way: X in this installer puts the exact originals back.");
	if (quiet)
		b = A;                         /* (a player's install: always, with no question) */
	else
	{
		say_in(COLOUR_YELLOW, "A: do it   B: not now");
		while ((b = wait_input()) != A && b != B)
			;
	}
	if (b == B)
		return;
	stockmaps_flush_drive = flush_drive;
	stockmaps_log = log_file;
	package_free(&package);
	log_memory();
	cache_make_room(h->path);
	spun = screen_spinner_busy_ms();
	failed = stockmaps_convert(h->path, stock_maps_say, error);
	log_spinner(spun);
	if (failed)
		say_in(COLOUR_YELLOW, "%s", error);
	else
		say_in(COLOUR_GREEN, "Done: the maps are small now (stock.shared holds what they share).");
	package_read();
}

static int restore(struct halo *h)
{
	char main[200], backup[200], line[SCREEN_COLUMNS + 8];
	struct retail r;
	text_print(main, sizeof(main), "%s\\default.xbe", h->path);
	text_print(backup, sizeof(backup), "%s\\default_retail.xbe", h->path);
	text_print(line, sizeof(line), "Putting the retail Halo back in %s", h->path);
	heading(line);
	log_clear();
	say("Putting the retail Halo back in %s", h->path);
	/* the stock maps first: if they can't come back, the game that plays them stays */
	if (stock_maps_back(h) && stock_maps_restore(h))
		return 1;
	if (h->stock.small && !h->stock.restorable)
		say_in(COLOUR_YELLOW, "(The stock maps draw on stock.shared, with no restore table: they stay as they are.)");
	if (h->state != INSTALLED && h->state != OTHER && h->state != MISSING)
	{
		say_in(COLOUR_GREEN, "Done: the retail stock maps are back.");
		return 0;
	}
	if (retail_read(backup, &r) || r.xbe != h->retail)
	{
		say_in(COLOUR_RED, "default_retail.xbe couldn't be read, or changed: look again.");
		retail_free(&r);
		return 1;
	}
	retail_original(&r);
	if (h->state == OTHER && set_aside(h, main))
	{
		say_in(COLOUR_RED, "Couldn't move the XBE that's there out of the way.");
		retail_free(&r);
		return 1;
	}
	if (write_checked(main, r.data, r.size))
	{
		say_in(COLOUR_RED, "Couldn't write default.xbe: try again.");
		retail_free(&r);
		return 1;
	}
	retail_free(&r);
	say_in(COLOUR_GREEN, "Done: the retail Halo is back (default_retail.xbe is kept).");
	return 0;
}

static void launch(char const *device)
{
	screen_spinner(0);
	screen_hand_over();
	oxbox_quiesce_devices();
	XLaunchXBE(device);
	/* (only if the path didn't convert) */
	screen_init();
	heading("Couldn't start it.");
}

static void launch_halo(struct halo *h)
{
	char device[240];
	text_print(device, sizeof(device), "%s\\default.xbe", h->device);
	note_installer(h);
	log_file("starting");
	log_file(device);
	launch(device);
}

/* ---- the package, read (at the start, and after a download) ---- */

static void package_read(void)
{
	unsigned long colour;
	package_free(&package);
	package_ok = !package_load(PACKAGE_PATH, &package, package_error);
	package_missing = !package_ok && GetFileAttributesA(PACKAGE_PATH) == INVALID_FILE_ATTRIBUTES;
	signature = PACKAGE_UNSIGNED;
	signer = NULL;
	log_file(package_ok ? package.name : package_error);
	if (!package_ok)
		return;
	signature = package_verify(&package, trusted_keys, trusted_key_count, &signer);
	if (signature == PACKAGE_BAD)
	{
		package_ok = 0;
		text_print(package_error, sizeof(package_error),
			"opence.oxpk was changed after it was signed: it can't be installed.");
	}
	log_file(package_ok ? signature_text(&colour) : package_error);
	if (package_ok && package.installer_version)
	{
		char line[96];
		text_print(line, sizeof(line), "(it carries installer version %lu)", package.installer_version);
		log_file(line);
	}
}

/* THIRD_PARTY.txt beside the installer: the notices of the code in it (notices.h, from the THIRD_PARTY.txt it was
built with), written when what's there differs, as after the installer updated itself */
static void notices_write(void)
{
	unsigned long size;
	unsigned char *there = read_whole(NOTICES_PATH, &size);
	int same = there && size == sizeof(notices) && !memcmp(there, notices, size);
	free(there);
	if (!same)
	{
		HANDLE file = create(NOTICES_PATH);
		DWORD put;
		if (file != INVALID_HANDLE_VALUE)
		{
			int ok = WriteFile(file, notices, sizeof(notices), &put, NULL) && put == sizeof(notices);
			log_file(finish(file) && ok ? "wrote THIRD_PARTY.txt" : "(couldn't write THIRD_PARTY.txt)");
		}
	}
}

/* ---- updates: the installer itself, from a package that carries a newer one ---- */

static void update_installer(void)
{
	char own[260], name[64], path[80], temp[96], *slash;
	unsigned char want[32], got[32];
	unsigned long got_size;
	struct writer w;

	own_image(own, sizeof(own));
	slash = strrchr(own, '\\');
	text_print(name, sizeof(name), "%s", slash ? slash + 1 : own);
	text_print(path, sizeof(path), "%c:\\%s", own_drive, name);
	text_print(temp, sizeof(temp), "%c:\\%s.new", own_drive, name);
	heading("Updating the installer");
	log_clear();
	say("Writing installer version %lu beside this one (%s)...", package.installer_version, name);
	w.file = create(temp);
	if (w.file == INVALID_HANDLE_VALUE)
	{
		say_in(COLOUR_RED, "Couldn't write beside the installer: nothing changed.");
		return;
	}
	if (write_part(&w, package.body + package.installer_offset, package.installer_size))
	{
		CloseHandle(w.file);
		DeleteFileA(temp);
		say_in(COLOUR_RED, "Couldn't write the new installer (is the drive full?): nothing changed.");
		return;
	}
	sha256(package.body + package.installer_offset, package.installer_size, want);
	if (!finish(w.file) || file_sha256(temp, NULL, NULL, 0, got, &got_size) || got_size != package.installer_size ||
		memcmp(want, got, 32))
	{
		DeleteFileA(temp);
		say_in(COLOUR_RED, "The new installer didn't read back right: nothing changed.");
		return;
	}
	say("  written and checked (%lu KB)", got_size / 1024);
	/* this one kept as installer_old.xbe, the new one in its place */
	DeleteFileA(OLD_INSTALLER_PATH);
	if (!MoveFileA(path, OLD_INSTALLER_PATH))
	{
		DeleteFileA(temp);
		say_in(COLOUR_RED, "Couldn't move this installer aside: nothing changed.");
		return;
	}
	if (!MoveFileA(temp, path))
	{
		MoveFileA(OLD_INSTALLER_PATH, path);
		DeleteFileA(temp);
		say_in(COLOUR_RED, "Couldn't put the new installer in place: this one is kept.");
		return;
	}
	flush_own_drive();
	say_in(COLOUR_GREEN, "Done: the installer is version %lu (this one is kept as installer_old.xbe).",
		package.installer_version);
	say("Starting it...");
	Sleep(1500);
	log_file("starting the new installer");
	launch(own);
}

/* when the package (signed by a key it trusts) carries a newer installer: asks, then updates */
static void offer_installer_update(void)
{
	int b;
	if (!package_ok || package.installer_version <= INSTALLER_VERSION)
		return;
	if (!trusted(signature))
	{
		log_file("(the package's installer isn't used: the package isn't signed by a key this installer trusts)");
		return;
	}
	heading("A newer installer");
	log_clear();
	say("opence.oxpk carries installer version %lu. This installer is version %d.", package.installer_version,
		INSTALLER_VERSION);
	say("Updating puts it in place of this one (kept as installer_old.xbe), then starts it.");
	if (auto_mode)
		b = A;
	else
	{
		say_in(COLOUR_YELLOW, "A: update the installer now   B: not now");
		while ((b = wait_input()) != A && b != B)
			;
	}
	if (b == A)
		update_installer();
	else
		log_file("installer update: not now");
}

/* ---- updates: a newer package, downloaded (download.c) ---- */

static void update_step(void *context, char const *text)
{
	(void)context;
	say("%s", text);
}

static void update_progress(void *context, unsigned long done, unsigned long total)
{
	(void)context;
	if (quiet)
	{
		struct receipt_entry *e = receipt_running();
		if (!e)
		{
			e = receipt_add(RECEIPT_ACTION);
			text_print(e->text, sizeof(e->text), "Downloading...");
		}
		if (total)
		{
			/* (a bar on the row's left, the MB on its right) */
			int bar = (int)((unsigned long long)done * 30 / total), i;
			for (i = 0; i < 30; i++)
				e->text[i] = i < bar ? '#' : '.';
			e->text[30] = 0;
			/* (tenths of a MB for a small one: a 3 MB update isn't "0 of 3" for a while) */
			if (total < (100ul << 20))
				text_print(e->right, sizeof(e->right), "%lu.%lu of %lu.%lu MB", done >> 20, (done % (1ul << 20)) * 10 >> 20,
					total >> 20, (total % (1ul << 20)) * 10 >> 20);
			else
				text_print(e->right, sizeof(e->right), "%lu of %lu MB", (done + 524288) >> 20, (total + 524288) >> 20);
		}
		else
			text_print(e->right, sizeof(e->right), "%lu MB", (done + 524288) >> 20);
		receipt_show();
		return;
	}
	screen_row(4, COLOUR_BLACK);
	if (total)
	{
		int bar = (int)((unsigned long long)done * 40 / total), i;
		char line[41];
		for (i = 0; i < 40; i++)
			line[i] = i < bar ? '#' : '.';
		line[40] = 0;
		screen_text(4, 0, COLOUR_WHITE, "[%s] %lu of %lu KB", line, done / 1024, total / 1024);
	}
	else
		screen_text(4, 0, COLOUR_WHITE, "%lu KB", done / 1024);
	screen_show();
}

/* one place's update_url.txt: 1 with its address in url (its first http:// or https:// line), allow_unsigned noted */
static int url_file(char const *path, char *url, int size)
{
	FILE *file = fopen(path, "r");
	char line[512];
	int found = 0;
	if (!file)
		return 0;
	while (fgets(line, sizeof(line), file))
	{
		char *at = line;
		size_t n = strlen(line);
		while (n && (line[n - 1] == '\n' || line[n - 1] == '\r' || line[n - 1] == ' ' || line[n - 1] == '\t'))
			line[--n] = 0;
		while (*at == ' ' || *at == '\t')
			at++;
		if (!found && (!_strnicmp(at, "https://", 8) || !_strnicmp(at, "http://", 7)))
		{
			text_print(url, size, "%s", at);
			found = 1;
		}
		else if (!_stricmp(at, "allow_unsigned"))
			test_unsigned = 1;
	}
	fclose(file);
	return found;
}

/* where updates come from: update_url.txt beside the installer (or installer_url.txt, its earlier name), or, for the
game's updater, the Halo folder's; else the project's latest release */
static void update_url(char *url, int size)
{
	char path[300];
	test_unsigned = 0;
	if (developer && developer_url[0])
	{
		/* (developer.ini's test location) */
		text_print(url, size, "%s", developer_url);
		test_unsigned = developer_unsigned;
		return;
	}
	if (url_file(URL_PATH, url, size) || url_file(OLD_URL_PATH, url, size))
		return;
	test_unsigned = 0;
	if (updater_halo[0])
	{
		text_print(path, sizeof(path), "%s\\update_url.txt", updater_halo);
		if (url_file(path, url, size))
			return;
	}
	test_unsigned = 0;
	text_print(url, size, "%s", DOWNLOAD_DEFAULT_URL);
}

/* ---- the update check at start: in the background, the newest package's first 128 bytes, its header (its release at
116, its build at 124), as the game's own check takes them (net/oxbox_update.c); downloaded whole only when Update is
chosen (check_updates). The network isn't used by two at once: check_wait first ---- */

static volatile unsigned long check_release, check_build;
static unsigned char check_head[128];

/* a package newer than the one beside the installer (none: any is). A test build (release 0) is replaced only by a
newer test build, from a test location: a release is older code, as the game's own check holds (it doesn't look at
all in a test build) */
static int newer_package(unsigned long release, unsigned long build)
{
	if (!package_ok)
		return 1;
	if (!package.release && release)
		return 0;
	return release > package.release || (release == package.release && build > package.build);
}

/* the version the check found, as said to a player: "v1.126", or a release's name ("Halo 1 Unlimited, release 2") */
static char const *check_version(void)
{
	static char text[72];
	if (check_build)
		text_print(text, sizeof(text), "v1.%lu", check_build);
	else
		text_print(text, sizeof(text), "%.64s", (char const *)check_head + 48);
	return text;
}
static unsigned long check_got;
static HANDLE check_thread;

static int check_put(void *context, unsigned char const *data, unsigned long size)
{
	unsigned long n = size < sizeof(check_head) - check_got ? size : sizeof(check_head) - check_got;
	(void)context;
	memcpy(check_head + check_got, data, n);
	check_got += n;
	return check_got >= sizeof(check_head);    /* (enough: the rest isn't fetched) */
}

static void library_background_fetch(void);

static DWORD WINAPI check_main(LPVOID unused)
{
	char url[512], address[32], error[256];
	unsigned long size;
	(void)unused;
	update_url(url, sizeof(url));
	check_got = 0;
	if (download_network(NULL, address, error))
	{
		check_state = CHECK_FAILED;
		return 0;
	}
	/* (a limit above any package's size: download refuses a longer one before reading; check_put stops it at 128) */
	download(url, 256ul << 20, check_put, NULL, NULL, &size, error);
	if (check_got < sizeof(check_head) || memcmp(check_head, "OXPK", 4))
	{
		check_state = CHECK_FAILED;
		return 0;
	}
	check_release = u32(check_head + 116);
	check_build = u32(check_head + 124);
	check_state = newer_package(check_release, check_build) ? CHECK_NEWER : CHECK_NEWEST;
	library_background_fetch();        /* (installer 78: the main menu says how many maps have updates) */
	return 0;
}

static void check_wait(void)
{
	if (!check_thread)
		return;
	WaitForSingleObject(check_thread, INFINITE);
	CloseHandle(check_thread);
	check_thread = NULL;
}

static void check_start(void)
{
	check_wait();
	check_state = CHECK_RUNNING;
	check_thread = CreateThread(NULL, 0, check_main, NULL, 0, NULL);
	if (!check_thread)
		check_state = CHECK_FAILED;
}

/* ---- the update downloaded while it's asked about (update_prompt): on a thread of its own, into DOWNLOAD_PATH, as
check_updates would; Yes (or Always) takes what it got (check_updates waits for the rest, its progress shown), No stops
it and deletes it. Nothing is checked or put in place until the answer: that's check_updates', as before ---- */

static HANDLE fetch_thread;
static volatile int fetch_stop, fetch_result;           /* (0 still going, 1 all in, 2 failed or stopped) */
static volatile unsigned long fetch_done, fetch_total;
static unsigned long fetch_size;
static char fetch_error[256];

static int fetch_put(void *context, unsigned char const *data, unsigned long size)
{
	return fetch_stop || write_part(context, data, size);
}

static void fetch_step(void *context, char const *text)
{
	(void)context;
	(void)text;
}

static void fetch_progress(void *context, unsigned long done, unsigned long total)
{
	(void)context;
	fetch_done = done;
	fetch_total = total;
}

static DWORD WINAPI fetch_main(LPVOID unused)
{
	static struct writer w;
	struct download_report report = {fetch_step, fetch_progress, NULL};
	char url[512], address[32];
	(void)unused;
	update_url(url, sizeof(url));
	if (download_network(NULL, address, fetch_error))
	{
		fetch_result = 2;
		return 0;
	}
	w.file = create(DOWNLOAD_PATH);
	if (w.file == INVALID_HANDLE_VALUE)
	{
		text_print(fetch_error, sizeof(fetch_error), "couldn't write beside the installer");
		fetch_result = 2;
		return 0;
	}
	if (download(url, 64ul * 1024 * 1024, fetch_put, &w, &report, &fetch_size, fetch_error) || fetch_stop)
	{
		CloseHandle(w.file);
		DeleteFileA(DOWNLOAD_PATH);
		if (fetch_stop)
			text_print(fetch_error, sizeof(fetch_error), "stopped");
		fetch_result = 2;
		return 0;
	}
	if (!finish(w.file))
	{
		DeleteFileA(DOWNLOAD_PATH);
		text_print(fetch_error, sizeof(fetch_error), "couldn't finish writing it");
		fetch_result = 2;
		return 0;
	}
	fetch_result = 1;
	return 0;
}

static void fetch_start(void)
{
	check_wait();
	fetch_stop = 0;
	fetch_result = 0;
	fetch_done = fetch_total = 0;
	fetch_error[0] = 0;
	fetch_thread = CreateThread(NULL, 0, fetch_main, NULL, 0, NULL);
	if (!fetch_thread)
		fetch_result = 2;
	log_file("updates: downloading while asked");
}

/* (No: stopped, and what it got deleted) */
static void fetch_cancel(void)
{
	if (!fetch_thread)
		return;
	fetch_stop = 1;
	WaitForSingleObject(fetch_thread, INFINITE);
	CloseHandle(fetch_thread);
	fetch_thread = NULL;
	DeleteFileA(DOWNLOAD_PATH);
	log_file("updates: the download stopped (No)");
}

/* (Yes: the rest waited for, its progress shown; 1 when it's all in DOWNLOAD_PATH, its size in *size) */
static int fetch_finish(unsigned long *size)
{
	if (!fetch_thread)
		return 0;
	while (!fetch_result)
	{
		update_progress(NULL, fetch_done, fetch_total);
		Sleep(100);
	}
	WaitForSingleObject(fetch_thread, INFINITE);
	CloseHandle(fetch_thread);
	fetch_thread = NULL;
	if (fetch_result != 1)
	{
		say_in(COLOUR_YELLOW, "The download didn't finish (%s): trying again.", fetch_error);
		return 0;
	}
	update_progress(NULL, fetch_size, fetch_size);
	*size = fetch_size;
	return 1;
}

/* looks for a newer package online; 1 when opence.oxpk was replaced */
static int check_updates(void)
{
	static struct package fresh;
	char url[512], address[32], error[256], value[200];
	struct download_report report = {update_step, update_progress, NULL};
	struct writer w;
	unsigned long size;
	char const *fresh_signer;
	int b, changed = 0;

	check_wait();
	heading("Looking online for a newer package");
	log_clear();
	update_url(url, sizeof(url));
	say("From %s", url);
	/* (downloaded while the update was asked about: the rest waited for) */
	if (fetch_finish(&size))
		goto downloaded;
	if (download_network(&report, address, error))
	{
		say_in(COLOUR_RED, "No network: %s.", error);
		goto back;
	}
	say("The Xbox's address: %s", address);
	w.file = create(DOWNLOAD_PATH);
	if (w.file == INVALID_HANDLE_VALUE)
	{
		say_in(COLOUR_RED, "Couldn't write beside the installer.");
		goto back;
	}
	if (download(url, 64ul * 1024 * 1024, write_part, &w, &report, &size, error))
	{
		CloseHandle(w.file);
		DeleteFileA(DOWNLOAD_PATH);
		say_in(COLOUR_RED, "Couldn't download it: %s.", error);
		goto back;
	}
	if (!finish(w.file))
	{
		DeleteFileA(DOWNLOAD_PATH);
		say_in(COLOUR_RED, "Couldn't finish writing what was downloaded.");
		goto back;
	}
downloaded:
	say("  %lu KB downloaded", size / 1024);
	if (package_load(DOWNLOAD_PATH, &fresh, error))
	{
		DeleteFileA(DOWNLOAD_PATH);
		say_in(COLOUR_RED, "What came isn't a package that reads: %s", error);
		goto back;
	}
	say("Found: %s (release %lu)", fresh.name, fresh.release);
	if (fresh.build)
		say("  build v1.%02lu", fresh.build);
	package_manifest_value(&fresh, "date", value, sizeof(value));
	if (value[0])
		say("  made %s", value);
	package_manifest_value(&fresh, "notes", value, sizeof(value));
	if (value[0])
		say("  %s", value);
	/* only a package signed by a key it trusts, and not older than the one it has */
	b = package_verify(&fresh, trusted_keys, trusted_key_count, &fresh_signer);
	if (!trusted(b))
	{
		say_in(COLOUR_RED, "It isn't signed by a key this installer trusts, so it isn't used.");
		goto discard;
	}
	if (b == PACKAGE_SIGNED)
		say_in(COLOUR_GREEN, "  signed (%s)", fresh_signer);
	else
		say_in(COLOUR_YELLOW, "  not signed: used because update_url.txt says allow_unsigned (a test location)");
	if (package_ok && package_same(&fresh, &package))
	{
		say_in(COLOUR_GREEN, "That's the package you have: it's up to date.");
		goto discard;
	}
	if (package_ok && trusted(signature) && !newer_package(fresh.release, fresh.build))
	{
		say_in(COLOUR_YELLOW, !package.release && fresh.release ? "That's a release, older than your test build (%s), "
			"so yours is kept." : "That's older than yours (%s), so yours is kept.", package.name);
		goto discard;
	}
	if (fresh.installer_version > INSTALLER_VERSION)
		say("  It carries installer version %lu (this one is %d).", fresh.installer_version, INSTALLER_VERSION);
	if (auto_mode)
		b = A;
	else
	{
		say_in(COLOUR_YELLOW, package_ok ? "A: use it in place of yours   B: keep yours" : "A: use it   B: back");
		while ((b = wait_input()) != A && b != B)
			;
	}
	if (b == B)
		goto discard;
	package_free(&fresh);
	/* the old package kept as opence_old.oxpk, the new one in its place */
	DeleteFileA(OLD_PACKAGE_PATH);
	if (exists(PACKAGE_PATH) && !MoveFileA(PACKAGE_PATH, OLD_PACKAGE_PATH))
	{
		DeleteFileA(DOWNLOAD_PATH);
		say_in(COLOUR_RED, "Couldn't move the old package aside: nothing changed.");
		goto back;
	}
	if (!MoveFileA(DOWNLOAD_PATH, PACKAGE_PATH))
	{
		MoveFileA(OLD_PACKAGE_PATH, PACKAGE_PATH);
		DeleteFileA(DOWNLOAD_PATH);
		say_in(COLOUR_RED, "Couldn't put the new package in place: yours is kept.");
		goto back;
	}
	flush_own_drive();
	package_read();
	say_in(COLOUR_GREEN, "Done: it's opence.oxpk now (the old one is kept as opence_old.oxpk).");
	changed = 1;
	goto back;
discard:
	package_free(&fresh);
	DeleteFileA(DOWNLOAD_PATH);
back:
	if (auto_mode)
	{
		Sleep(1000);
		return changed;
	}
	say_in(COLOUR_YELLOW, "B: back");
	while (wait_input() != B)
		;
	return changed;
}

/* ---- the list ---- */

/* ---- map packs (packs.c): another Halo's maps imported into Halo 1 Unlimited ---- */

/* a folder whose maps can be imported: not an install of the game (its maps are the game's own) */
static int can_import(struct halo const *h)
{
	return !h->iso && h->state != INSTALLED && !is_last_install(h);
}

static void packs_say(int warning, char const *text)
{
	say_in(warning ? COLOUR_YELLOW : COLOUR_WHITE, "%s", text);
}

/* the maps folder of an install of the game (the last, else any): Halo's own maps, to tell a pack's from */
static void stock_maps_folder(char *out, int size)
{
	int i, found = -1;
	for (i = 0; i < halo_count && found < 0; i++)
		found = is_last_install(&halos[i]) ? i : -1;
	for (i = 0; i < halo_count && found < 0; i++)
		found = halos[i].state == INSTALLED ? i : -1;
	if (found < 0)
		out[0] = 0;
	else
		text_print(out, size, "%s\\maps", halos[found].path);
}

/* ---- Consolidate packs: what it would save (consolidate.c: it only reads) ---- */

#define CONSOLIDATE_MAPS 256
static char consolidate_paths[CONSOLIDATE_MAPS][220];
static char const *consolidate_list[CONSOLIDATE_MAPS];

/* the first .map in a folder, as the game takes it: its path in out[220]; 0 when it has one */
static int folder_map(char const *folder, char *out)
{
	WIN32_FIND_DATAA found;
	char pattern[220];
	HANDLE find;
	text_print(pattern, sizeof(pattern), "%s\\*.map", folder);
	find = FindFirstFileA(pattern, &found);
	if (find == INVALID_HANDLE_VALUE)
		return 1;
	text_print(out, 220, "%s\\%s", folder, found.cFileName);
	FindClose(find);
	return 0;
}

/* where the measuring is, on the bottom row (a big pack takes minutes) */
static void consolidate_progress(int warning, char const *text)
{
	/* (a player's screen: how far along, in its receipt; a map's own warning is summed up at the end) */
	if (quiet)
	{
		if (!warning && receipt_progress(text))
			receipt_show();
		return;
	}
	screen_row(SCREEN_ROWS - 1, COLOUR_BLACK);
	screen_text(SCREEN_ROWS - 1, 0, COLOUR_GREY, "%.70s", text);
	screen_show();
}

/* one group of maps measured and said */
static void consolidate_say_group(char const *stock_index, char const *name, int count, unsigned long long *before,
	unsigned long long *after)
{
	struct consolidate_measure m;
	char error[256];
	int k;
	for (k = 0; k < count; k++)
		consolidate_list[k] = consolidate_paths[k];
	consolidate_progress(0, name);
	if (consolidate_measure(stock_index, consolidate_list, count, consolidate_progress, &m, error))
	{
		say_in(COLOUR_RED, "%s: %s", name, error);
		return;
	}
	if (m.maps)
		say_in(COLOUR_GREEN, "%s: %lu MB, about %lu MB consolidated", name, (unsigned long)(m.before >> 20), (unsigned long)(m.after >> 20));
	else
		say("%s: nothing to measure", name);
	if (m.already)
		say_in(COLOUR_GREY, "  %d already on shared files: left as they are", m.already);
	if (m.unreadable)
		say_in(COLOUR_YELLOW, "  %d can't be read: left as they are", m.unreadable);
	*before += m.before;
	*after += m.after;
}

/* every pack in this Halo's maps folder: a folder without a .map, whose folders each hold one; then the maps loose in it (a
modded Halo's) and its own folder maps, Halo's own left out. It writes and changes nothing */
static void consolidate_show(struct halo *h, struct pack_scan const *scan, char const *stock_folder)
{
	WIN32_FIND_DATAA found;
	char stock_index[220], pattern[220], folder[220];
	unsigned long long before = 0, after = 0;
	HANDLE find;
	int count = 0, k;

	text_print(stock_index, sizeof(stock_index), "%s\\stock.index", stock_folder);
	package_free(&package);
	log_memory();
	/* the packs */
	text_print(pattern, sizeof(pattern), "%s\\maps\\*", h->path);
	find = FindFirstFileA(pattern, &found);
	if (find != INVALID_HANDLE_VALUE)
	{
		do
		{
			WIN32_FIND_DATAA inner;
			char inner_pattern[220];
			HANDLE find_inner;
			char pack_name[64];
			if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || found.cFileName[0] == '.' ||
				strstr(found.cFileName, ".hmp_") || !_stricmp(found.cFileName, "showcase"))
				continue;
			text_print(folder, sizeof(folder), "%s\\maps\\%s", h->path, found.cFileName);
			/* (a folder map on its own: with the loose ones, below) */
			if (!folder_map(folder, consolidate_paths[0]))
				continue;
			count = 0;
			text_print(pack_name, sizeof(pack_name), "%.60s", found.cFileName);
			text_print(inner_pattern, sizeof(inner_pattern), "%s\\*", folder);
			find_inner = FindFirstFileA(inner_pattern, &inner);
			if (find_inner == INVALID_HANDLE_VALUE)
				continue;
			do
			{
				char map_folder[220];
				if (!(inner.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || inner.cFileName[0] == '.' ||
					strstr(inner.cFileName, ".hmp_") || count == CONSOLIDATE_MAPS)
					continue;
				text_print(map_folder, sizeof(map_folder), "%s\\%s", folder, inner.cFileName);
				if (!folder_map(map_folder, consolidate_paths[count]))
					count++;
			} while (FindNextFileA(find_inner, &inner));
			FindClose(find_inner);
			if (count)
				consolidate_say_group(stock_index, pack_name, count, &before, &after);
		} while (FindNextFileA(find, &found));
		FindClose(find);
	}
	/* the rest: loose maps that aren't Halo's own, and folder maps */
	count = 0;
	for (k = 0; k < scan->count && count < CONSOLIDATE_MAPS; k++)
	{
		if (!scan->maps[k].halos && !scan->maps[k].small)
			text_print(consolidate_paths[count++], 220, "%s\\maps\\%s.map", h->path, scan->maps[k].name);
	}
	find = FindFirstFileA(pattern, &found);
	if (find != INVALID_HANDLE_VALUE)
	{
		do
		{
			if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || found.cFileName[0] == '.' ||
				strstr(found.cFileName, ".hmp_") || !_stricmp(found.cFileName, "showcase") || count == CONSOLIDATE_MAPS)
				continue;
			text_print(folder, sizeof(folder), "%s\\maps\\%s", h->path, found.cFileName);
			if (!folder_map(folder, consolidate_paths[count]))
				count++;
		} while (FindNextFileA(find, &found));
		FindClose(find);
	}
	if (count)
		consolidate_say_group(stock_index, "Other maps", count, &before, &after);
	if (before)
		say_in(COLOUR_GREEN, "In all: %lu MB now, about %lu MB consolidated. Nothing was changed.", (unsigned long)(before >> 20),
			(unsigned long)(after >> 20));
	else
		say("Nothing here to consolidate. Nothing was changed.");
	screen_row(SCREEN_ROWS - 1, COLOUR_BLACK);
	package_read();
}

/* a pack's multiplayer maps and modded campaign imported, then made small against the install's stock.shared
(consolidate.c): their small maps beside their links in the starred install's maps folder (a level's too: a folder map
the campaign picker plays), the blocks two or more use in the pack's shared file. The pack's own folder is left as it is */
/* the maps made small (-1: it failed), and their MB before and after */
static int consolidate_pack(struct halo *h, struct pack_scan *scan, char const *stock_folder, unsigned long *before_mb,
	unsigned long *after_mb)
{
	static char folders[CONSOLIDATE_MAPS][220];
	static char const *folder_list[CONSOLIDATE_MAPS];
	struct consolidate_result r;
	char error[256], pack_folder[220], link[240];
	int k, count = 0;
	DWORD started;
	int made = -1;

	*before_mb = *after_mb = 0;
	step(scan->campaign ? "Importing its maps and campaign..." : "Importing its maps...");
	if (packs_import(scan, 1, scan->campaign != 0, packs_say, error))
	{
		say_in(COLOUR_RED, "%s", error);
		return -1;
	}
	text_print(pack_folder, sizeof(pack_folder), "%s\\maps\\%s", packs_storage, scan->key);
	for (k = 0; k < scan->count && count < CONSOLIDATE_MAPS; k++)
	{
		struct pack_map const *m = &scan->maps[k];
		if ((m->type != 1 && (m->type != 0 || !scan->campaign)) || m->halos || m->small)
			continue;
		text_print(folders[count], 220, "%s\\%s", pack_folder, m->name);
		text_print(link, sizeof(link), "%s\\map.link", folders[count]);
		/* (one the import skipped isn't in the list) */
		if (GetFileAttributesA(link) == INVALID_FILE_ATTRIBUTES)
			continue;
		text_print(consolidate_paths[count], 220, "%s\\maps\\%s.map", h->path, m->name);
		consolidate_list[count] = consolidate_paths[count];
		folder_list[count] = folders[count];
		count++;
	}
	step("Making %d maps small (some minutes)...", count);
	package_free(&package);
	log_memory();
	started = GetTickCount();
	if (consolidate_convert(stock_folder, pack_folder, scan->key, consolidate_list, folder_list, count, consolidate_progress,
		&r, error))
		say_in(COLOUR_RED, "%s", error);
	else
	{
		made = r.converted;
		*before_mb = (unsigned long)(r.before >> 20);
		*after_mb = (unsigned long)((r.after + (1 << 20) - 1) >> 20);
		if (r.converted)
			say_in(COLOUR_GREEN, "Done: %d maps, %lu MB as they were, %lu MB small%s%s%s.", r.converted,
				(unsigned long)(r.before >> 20), (unsigned long)((r.after + (1 << 20) - 1) >> 20),
				r.shared[0] ? " (with " : "", r.shared, r.shared[0] ? ".shared)" : "");
		if (r.converted)
			step("Done: %d maps went from %lu MB to %lu MB.", r.converted, (unsigned long)(r.before >> 20),
				(unsigned long)((r.after + (1 << 20) - 1) >> 20));
		else
			step("No map was made small.");
		if (r.already)
			say_in(COLOUR_GREY, "  %d already draw on shared files: left as they are.", r.already);
		if (r.unreadable)
			say_in(COLOUR_YELLOW, "  %d can't be read: left as they are.", r.unreadable);
		if (r.too_big)
			say_in(COLOUR_YELLOW, r.too_big == 1 ? "  1 map is too big to shrink: it stays full size, and plays as it is." :
				"  %d maps are too big to shrink: they stay full size, and play as they are.", r.too_big);
		if (r.failed)
			say_in(COLOUR_YELLOW, "  %d didn't read back right: left as they are.", r.failed);
		say_in(COLOUR_GREY, "The game plays the small ones. %s\\maps is left as it is.", h->path);
		/* (developer.ini: what it saved and took, a line for packs_known.txt, in pack_results.txt beside the installer) */
		if (developer && r.converted)
		{
			FILE *file = fopen(own_path("pack_results.txt"), "a");
			if (file)
			{
				fprintf(file, "%08lx  %4d  %5lu  %5lu  %5lu  %s (installer %d)\n", scan->fingerprint, scan->count,
					(unsigned long)(scan->size >> 20), (unsigned long)((r.after + (1 << 20) - 1) >> 20),
					(unsigned long)((GetTickCount() - started) / 1000), scan->path, INSTALLER_VERSION);
				fclose(file);
				flush_own_drive();
			}
		}
	}
	screen_row(SCREEN_ROWS - 1, COLOUR_BLACK);
	package_read();
	return made;
}

/* ---- Shrink maps: full-size maps that a pack's file here was made from (its list names them: consolidate_shrink) ---- */

#define SHRINK_PACKS 32
static struct shrink_pack
{
	char path[220];                 /* the pack's file */
	char name[32];
	int first, count;               /* its maps, in consolidate_paths */
} shrink_packs[SHRINK_PACKS];
static int shrink_pack_count, shrink_count;
#define MAP_HEADER 2048
static unsigned long long shrink_before, shrink_after;
static struct consolidate_member shrink_members[CONSOLIDATE_MAPS];

/* a file's first size bytes: 1 when read */
static int read_head_bytes(char const *path, unsigned char *to, unsigned long size)
{
	HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	DWORD got = 0;
	int ok;
	if (file == INVALID_HANDLE_VALUE)
		return 0;
	ok = ReadFile(file, to, size, &got, NULL) && got == size;
	CloseHandle(file);
	return ok;
}

/* a shrink cut short put right: a <name>.map.big with no <name>.map goes back; one beside it, and a .map.new, go */
static void shrink_tidy(char const *folder)
{
	static char const *const kinds[] = {"*.map.big", "*.map.new"};
	WIN32_FIND_DATAA found;
	char pattern[240], path[240], map[240];
	HANDLE find;
	int k;
	for (k = 0; k < 2; k++)
	{
		text_print(pattern, sizeof(pattern), "%s\\%s", folder, kinds[k]);
		find = FindFirstFileA(pattern, &found);
		if (find == INVALID_HANDLE_VALUE)
			continue;
		do
		{
			text_print(path, sizeof(path), "%s\\%s", folder, found.cFileName);
			text_print(map, sizeof(map), "%s", path);
			map[strlen(map) - 4] = 0;
			if (!k && GetFileAttributesA(map) == INVALID_FILE_ATTRIBUTES)
				MoveFileA(path, map);
			else
				DeleteFileA(path);
		} while (FindNextFileA(find, &found));
		FindClose(find);
	}
}

/* a folder's map, if it's full size and one of the members (count of them): added to the pack's */
static void shrink_consider(char const *folder, struct shrink_pack *p, int members)
{
	unsigned char head[MAP_HEADER];
	char path[220];
	uint32_t size, crc_head, crc_tail;
	unsigned long length;
	int k;
	shrink_tidy(folder);
	if (folder_map(folder, path) || shrink_count >= CONSOLIDATE_MAPS)
		return;
	for (k = 0; k < shrink_count; k++)
	{
		if (!_stricmp(consolidate_paths[k], path))
			return;
	}
	if (!read_head_bytes(path, head, sizeof(head)) || u32(head + 0x700) == 0x73687264ul || !u32(head + 8))
		return;
	if (consolidate_identity(path, &size, &crc_head, &crc_tail))
		return;
	for (k = 0; k < members; k++)
	{
		struct consolidate_member const *m = &shrink_members[k];
		if (m->size != size || m->head != crc_head || m->tail != crc_tail)
			continue;
		length = u32(head + 8);
		text_print(consolidate_paths[shrink_count++], 220, "%s", path);
		p->count++;
		shrink_before += size;
		/* (its small map packed about as well as it does) */
		shrink_after += (unsigned long long)m->small_length * size / length;
		return;
	}
}

/* the packs' files in a maps folder (in it and in its folders), each with the full-size maps it was made from where the game
would find it for them: in its folder, and in that folder's folders */
static void shrink_scan(char const *root)
{
	WIN32_FIND_DATAA found, file;
	char folder[220], pattern[240], inner[240];
	HANDLE find, files;
	int level;
	for (level = 0; level < 2; level++)
	{
		text_print(pattern, sizeof(pattern), "%s\\*", root);
		find = level ? FindFirstFileA(pattern, &found) : INVALID_HANDLE_VALUE;
		if (level && find == INVALID_HANDLE_VALUE)
			return;
		do
		{
			if (level)
			{
				if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || found.cFileName[0] == '.' ||
					strstr(found.cFileName, ".hmp_"))
					continue;
				text_print(folder, sizeof(folder), "%s\\%s", root, found.cFileName);
			}
			else
				text_print(folder, sizeof(folder), "%s", root);
			text_print(pattern, sizeof(pattern), "%s\\*.shared", folder);
			files = FindFirstFileA(pattern, &file);
			if (files == INVALID_HANDLE_VALUE)
				continue;
			do
			{
				struct shrink_pack *p;
				int members;
				if (!_stricmp(file.cFileName, "stock.shared") || shrink_pack_count == SHRINK_PACKS)
					continue;
				p = &shrink_packs[shrink_pack_count];
				text_print(p->path, sizeof(p->path), "%s\\%s", folder, file.cFileName);
				if (consolidate_members(p->path, shrink_members, CONSOLIDATE_MAPS, &members, p->name))
					continue;
				p->first = shrink_count;
				p->count = 0;
				shrink_consider(folder, p, members);
				text_print(inner, sizeof(inner), "%s\\*", folder);
				{
					WIN32_FIND_DATAA sub;
					HANDLE subs = FindFirstFileA(inner, &sub);
					if (subs != INVALID_HANDLE_VALUE)
					{
						do
						{
							char map_folder[220];
							if (!(sub.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || sub.cFileName[0] == '.' ||
								strstr(sub.cFileName, ".hmp_"))
								continue;
							text_print(map_folder, sizeof(map_folder), "%s\\%s", folder, sub.cFileName);
							shrink_consider(map_folder, p, members);
						} while (FindNextFileA(subs, &sub));
						FindClose(subs);
					}
				}
				if (p->count)
					shrink_pack_count++;
			} while (FindNextFileA(files, &file));
			FindClose(files);
		} while (level && FindNextFileA(find, &found));
		if (level)
			FindClose(find);
	}
}

/* this install's maps folder, the starred install's and E:'s old storage looked at for maps to shrink */
static void shrink_look(struct halo const *h)
{
	char root[200];
	shrink_pack_count = shrink_count = 0;
	shrink_before = shrink_after = 0;
	text_print(root, sizeof(root), "%s\\maps", h->path);
	shrink_scan(root);
	/* (the packs imported into the starred install, and into E:'s storage by installers before 41) */
	if (packs_storage[0] && _stricmp(packs_storage, h->path))
	{
		text_print(root, sizeof(root), "%s\\maps", packs_storage);
		shrink_scan(root);
	}
	shrink_scan("E:\\TDATA\\" OWN_TITLE_FOLDER "\\maps");
}

/* shrinking: where it is on the bottom row, and why a map was left in the log */
static void shrink_say(int warning, char const *text)
{
	if (warning)
		say_in(COLOUR_YELLOW, "  %s", text);
	else
		consolidate_progress(0, text);
}

/* each pack's file's full-size maps made small against it */
static void shrink_maps(char const *stock_folder)
{
	struct consolidate_result r;
	char error[256];
	unsigned long long before = 0, after = 0;
	int k, i, done = 0, left = 0;
	package_free(&package);
	log_memory();
	for (k = 0; k < shrink_pack_count; k++)
	{
		struct shrink_pack const *p = &shrink_packs[k];
		for (i = 0; i < p->count; i++)
			consolidate_list[i] = consolidate_paths[p->first + i];
		say("%s: %d map%s...", p->name, p->count, p->count == 1 ? "" : "s");
		if (consolidate_shrink(stock_folder, p->path, consolidate_list, p->count, shrink_say, &r, error))
		{
			say_in(COLOUR_RED, "  %s", error);
			left += p->count;
			continue;
		}
		done += r.converted;
		left += p->count - r.converted;
		before += r.before;
		after += r.after;
	}
	if (done)
		say_in(COLOUR_GREEN, "Done: %d map%s shrunk, %lu MB as they were, %lu MB now.", done, done == 1 ? "" : "s",
			(unsigned long)(before >> 20), (unsigned long)((after + (1 << 20) - 1) >> 20));
	if (left)
		say_in(COLOUR_YELLOW, "%d didn't come out as their pack's file says: left as they were.", left);
	screen_row(SCREEN_ROWS - 1, COLOUR_BLACK);
	package_read();
}

static void map_pack(struct halo *h)
{
	enum { BOTH, MULTIPLAYER, CAMPAIGN, REMOVE, MEASURE, CONSOLIDATE, SHRINK, BACK };
	static struct pack_scan scan;
	char stock[200], error[256], line[SCREEN_COLUMNS + 8], stock_index[220], shrink_label[64];
	int choices[8], count = 0, chosen = 0, b, k;

	text_print(line, sizeof(line), "Maps: %s", h->path);
	heading(line);
	log_clear();
	say("Looking at the maps in %s\\maps...", h->path);
	stock_maps_folder(stock, sizeof(stock));
	/* (what's imported goes in that install's own folder, the starred one: never E:'s storage) */
	text_print(packs_storage, sizeof(packs_storage), "%.*s", stock[0] ? (int)strlen(stock) - 5 : 0, stock);
	if (game_disc && game_disc_halo())
		text_print(packs_storage, sizeof(packs_storage), "%s", game_disc_halo()->maps_home);   /* (installer 89: the disc can't be written) */
	packs_scan(h->path, stock, &scan);
	if (can_import(h) && !packs_storage[0])
	{
		say_in(COLOUR_YELLOW, "Install Halo 1 Unlimited first: a pack's maps are imported into its folder.");
		scan.multiplayer = scan.campaign = scan.multiplayer_imported = scan.campaign_imported = 0;
	}
	else if (can_import(h))
	{
		say("Multiplayer: %d maps Halo 1 Unlimited doesn't have%s.", scan.multiplayer,
			scan.multiplayer_imported ? " (imported)" : "");
		if (scan.campaign)
			say("Campaign: %d level%s, modded%s.", scan.campaign, scan.campaign == 1 ? "" : "s",
				scan.campaign_imported ? " (imported)" : "");
		else
			say("Campaign: none that isn't Halo's own.");
		say_in(COLOUR_GREY, "Nothing is copied: the game plays them from this folder, which is left as it is. They go in "
			"the map list as the pack \"%s\", and the campaign under the folder's name (in %s).", scan.key, packs_storage);
	}
	else
	{
		/* (an install of the game: its maps are the game's own, nothing to import) */
		say("This is an install of the game: the packs in its maps folder can be measured.");
		scan.multiplayer = scan.campaign = scan.multiplayer_imported = scan.campaign_imported = 0;
	}
	text_print(stock_index, sizeof(stock_index), "%s\\stock.index", stock);
	/* (an install's full-size maps, downloaded or put there, that a pack's file beside them was made from) */
	shrink_pack_count = shrink_count = 0;
	if (!can_import(h) && stock[0] && GetFileAttributesA(stock_index) != INVALID_FILE_ATTRIBUTES)
	{
		shrink_look(h);
		if (shrink_count)
			say_in(COLOUR_GREEN, "You have %d map%s that can be shrunk to save space.", shrink_count,
				shrink_count == 1 ? "" : "s");
	}
	text_print(shrink_label, sizeof(shrink_label), "Shrink maps (saves about %lu MB)",
		(unsigned long)((shrink_before - (shrink_after < shrink_before ? shrink_after : shrink_before)) >> 20));
	if (scan.multiplayer && scan.campaign)
		choices[count++] = BOTH;
	if (scan.multiplayer)
		choices[count++] = MULTIPLAYER;
	if (scan.campaign)
		choices[count++] = CAMPAIGN;
	if (scan.multiplayer_imported || scan.campaign_imported)
		choices[count++] = REMOVE;
	if (shrink_count)
		choices[count++] = SHRINK;
	/* (with the install's stock.shared to measure against) */
	if (stock[0])
		choices[count++] = MEASURE;
	if (stock[0] && (scan.multiplayer || scan.campaign) && GetFileAttributesA(stock_index) != INVALID_FILE_ATTRIBUTES)
		choices[count++] = CONSOLIDATE;
	choices[count++] = BACK;
	for (;;)
	{
		char const *const labels[] = {"Import multiplayer and campaign", "Import multiplayer maps only",
			"Import the campaign only", "Take out what's imported", "See what consolidating would save",
			"Make its maps small (consolidate)", shrink_label, "Back"};
		for (k = 0; k < count; k++)
		{
			int r = SCREEN_ROWS - 2 - count + k, at;
			int again = (choices[k] == BOTH && scan.multiplayer_imported && scan.campaign_imported) ||
				(choices[k] == MULTIPLAYER && scan.multiplayer_imported) ||
				(choices[k] == CAMPAIGN && scan.campaign_imported);
			screen_row(r, k == chosen ? COLOUR_BAR : COLOUR_BLACK);
			at = screen_text(r, 2, choices[k] == BACK ? COLOUR_GREY : COLOUR_GREEN, "%s", labels[choices[k]]);
			if (again)
				screen_text(r, at, COLOUR_GREY, " (again: replaces what's imported)");
		}
		screen_row(SCREEN_ROWS - 1, COLOUR_BLACK);
		screen_text(SCREEN_ROWS - 1, 0, COLOUR_YELLOW, "A: choose   B: back");
		screen_show();
		b = wait_input();
		if (b == UP && chosen > 0)
			chosen--;
		else if (b == DOWN && chosen + 1 < count)
			chosen++;
		else if (b == B || (b == A && choices[chosen] == BACK))
			return;
		else if (b == A)
			break;
	}
	heading(line);
	log_clear();
	if (choices[chosen] == MEASURE)
		consolidate_show(h, &scan, stock);
	else if (choices[chosen] == CONSOLIDATE)
	{
		unsigned long before, after;
		consolidate_pack(h, &scan, stock, &before, &after);
	}
	else if (choices[chosen] == SHRINK)
		shrink_maps(stock);
	else if (choices[chosen] == REMOVE)
	{
		packs_remove(&scan, 1, 1, packs_say);
		say_in(COLOUR_GREEN, "Done. The pack's own folder wasn't touched.");
	}
	else if (packs_import(&scan, choices[chosen] != CAMPAIGN, choices[chosen] != MULTIPLAYER, packs_say, error))
		say_in(COLOUR_RED, "%s", error);
	else
		say_in(COLOUR_GREEN, "Done: they're in the game's folder, %s.", packs_storage);
	flush_drive("E:\\");
	if (packs_storage[0] && packs_storage[0] != 'E')
		flush_drive(packs_storage);
	say_in(COLOUR_YELLOW, "B: back");
	while (wait_input() != B)
		;
}

#define LIST_TOP 3
#define LIST_ROWS 16
static int selected, first_shown;

static void show_list(void)
{
	int i, ready_count = 0, row;
	heading(NULL);
	for (i = 0; i < halo_count; i++)
		ready_count += ready(&halos[i]);
	if (!package_ok)
	{
		screen_text(LIST_TOP, 0, COLOUR_RED, "%s", package_error);
		if (package_missing)
			screen_text(LIST_TOP + 1, 0, COLOUR_WHITE, "Put opence.oxpk beside this installer, or press Y to download it.");
		if (package_missing)
		{
			screen_text(LIST_TOP + 3, 0, COLOUR_GREY, "%.70s", started_as[0]);
			screen_text(LIST_TOP + 4, 0, COLOUR_GREY, "%.70s", started_as[1]);
		}
	}
	else if (!halo_count)
	{
		screen_text(LIST_TOP, 0, COLOUR_WHITE, "No Halo found in E:, F: or G: (in their folders, or Games folders).");
	}
	if (selected < first_shown)
		first_shown = selected;
	if (selected >= first_shown + LIST_ROWS)
		first_shown = selected - LIST_ROWS + 1;
	for (row = 0; package_ok && row < LIST_ROWS && first_shown + row < halo_count; row++)
	{
		struct halo *h = &halos[first_shown + row];
		int r = LIST_TOP + row, is_selected = first_shown + row == selected;
		unsigned long colour = ready(h) ? COLOUR_GREEN : COLOUR_GREY;
		size_t n = strlen(h->path);
		screen_row(r, is_selected ? COLOUR_BAR : COLOUR_BLACK);
		if (is_last_install(h))
			screen_text(r, 0, COLOUR_YELLOW, "*");
		if (n > 40)
			screen_text(r, 1, colour, "...%s", h->path + n - 37);
		else
			screen_text(r, 1, colour, "%s", h->path);
		screen_text(r, 42, colour, "%.30s", h->note);
	}
	if (halo_count > LIST_ROWS)
		screen_text(LIST_TOP + LIST_ROWS, 1, COLOUR_DIM, "%d Halo found, %d ready: %d-%d shown (LT/RT: a page)%s",
			halo_count, ready_count, first_shown + 1, first_shown + row, is_last_install(&halos[0]) ? "  * last" : "");
	else if (halo_count)
		screen_text(LIST_TOP + LIST_ROWS, 1, COLOUR_DIM, "%d Halo found, %d ready%s", halo_count, ready_count,
			is_last_install(&halos[0]) ? "   * your last install" : "");
	if (halo_count && package_ok)
	{
		struct halo *h = &halos[selected];
		char actions[SCREEN_COLUMNS + 1];
		int at = 0;
		screen_text(21, 0, COLOUR_WHITE, "%s", h->detail[0]);
		screen_text(22, 0, COLOUR_WHITE, "%s", h->detail[1]);
		actions[0] = 0;
		if (ready(h))
			at += text_print(actions + at, sizeof(actions) - at, "A: %s   ", h->state == INSTALLED ?
				(h->up_to_date ? "install again" : "update") : "install");
		if (can_restore(h))
			at += text_print(actions + at, sizeof(actions) - at, h->state == INSTALLED || h->state == OTHER ||
				h->state == MISSING ? "X: retail Halo back   " : "X: maps back   ");
		if (ready(h) && h->state != MISSING)
			at += text_print(actions + at, sizeof(actions) - at, "START: play   ");
		at += text_print(actions + at, sizeof(actions) - at, "WHITE: maps   ");
		text_print(actions + at, sizeof(actions) - at, "B: dashboard");
		screen_text(24, 0, COLOUR_YELLOW, "%s", actions);
	}
	else
		screen_text(24, 0, COLOUR_YELLOW, "B: dashboard");
	screen_text(23, 0, COLOUR_DIM, "Y: look online for a newer package");
	screen_show();
}

/* after an install or a restore: the folder looked at again, the list kept on it */
static void look_again(struct halo *h)
{
	char path[160];
	int i;
	flush_drive(h->path);
	examine_fresh = 1;
	examine(h);
	examine_fresh = 0;
	packs_forget();
	scan_cache_save(SCAN_CACHE_PATH);
	text_print(path, sizeof(path), "%s", h->path);
	sort_halos();
	for (i = 0; i < halo_count; i++)
	{
		if (!strcmp(halos[i].path, path))
			selected = i;
	}
}

/* the game's updater (AUTO_PATH beside it): this folder's Halo (the one above <Halo>\updater) updated to the latest
signed package, then started, with no buttons pressed unless something goes wrong */
static int lab_install;   /* (installer 90: auto_update for the console lab link) */

static void auto_update(void)
{
	char own[260], folder[260], *slash;
	struct halo *h = NULL;
	int failed = 1;

	auto_mode = 1;
	log_file("auto update (the game's updater)");
	if (game_disc)
	{
		/* (installer 89: the game on a disc: its update goes in the game's storage) */
		h = game_disc_halo();
		goto found;
	}
	/* (its folder: own_folder's, as a file in it) */
	drive_target(own_drive, own, sizeof(own));
	if (own[0] && own[strlen(own) - 1] != '\\')
		text_print(own + strlen(own), (int)(sizeof(own) - strlen(own)), "\\");
	text_print(own + strlen(own), (int)(sizeof(own) - strlen(own)), "default.xbe");
	if (from_device(own, folder, sizeof(folder)) && (slash = strrchr(folder, '\\')) != NULL)
	{
		*slash = 0;
		slash = strrchr(folder, '\\');
		if (slash && !_stricmp(slash + 1, UPDATER_FOLDER))
		{
			*slash = 0;
			halo_count = 0;
			add_halo(folder);
			h = halo_count ? &halos[0] : NULL;
			text_print(updater_halo, sizeof(updater_halo), "%s", folder);
		}
	}
found:
	if (!h)
	{
		heading("Updating Halo 1 Unlimited");
		say_in(COLOUR_RED, "This updater isn't in a Halo folder's updater folder: nothing to update.");
		goto done;
	}
	/* (installer 90: the console lab link's install, tools/console_lab.py: its note says so, and with developer.ini's
	developer = 1 beside this updater the test package it put here, not signed, is installed as a signed one is) */
	{
		FILE *note = fopen(AUTO_PATH, "r");
		char line[160] = "";
		if (note)
		{
			if (!fgets(line, sizeof(line), note))
				line[0] = 0;
			fclose(note);
		}
		lab_install = developer && strstr(line, "console lab") != NULL;
		if (lab_install)
			log_file("auto update: the console lab link's (developer.ini: developer = 1)");
	}
	/* (a newer package; and the installer it carries, which starts again and goes on from here) */
	if (!lab_install && check_updates())
		offer_installer_update();
	if (!package_ok || (!trusted(signature) && !(lab_install && signature == PACKAGE_UNSIGNED)))
	{
		heading("Updating Halo 1 Unlimited");
		say_in(COLOUR_RED, "There's no package signed by a key this updater trusts: nothing changed.");
		goto done;
	}
	examine(h);
	if (h->state == INSTALLED && h->up_to_date && !lab_install)   /* (the lab link's: installed again, a lab build of the same number) */
	{
		heading("Updating Halo 1 Unlimited");
		say_in(COLOUR_GREEN, "%s is up to date (%s).", h->path, package.name);
		failed = 0;
		goto done;
	}
	if (!ready(h) || h->state == UNKNOWN)
	{
		heading("Updating Halo 1 Unlimited");
		say_in(COLOUR_RED, "%s can't be updated here: start the installer itself to see why.", h->path);
		goto done;
	}
	failed = install(h);
done:
	DeleteFileA(AUTO_PATH);
	flush_own_drive();
	if (failed)
	{
		say_in(COLOUR_YELLOW, "A or B: back to the game (as it was)");
		{
			int b;
			while ((b = wait_input()) != A && b != B)
				;
		}
	}
	else
		Sleep(1500);
	auto_mode = 0;
	if (h)
		launch_halo(h);
	launch(NULL);
}

/* ---- the Developer screen (developer.ini: developer = 1): every Halo folder in a list, and what can be done to each, as
the installer was before its player's screens ---- */

static void developer_screen(void)
{
	find_halos();
	selected = first_shown = 0;
	for (;;)
	{
		struct halo *h = halo_count ? &halos[selected] : NULL;
		int b;
		show_list();
		b = wait_input();
		if (b == UP && selected > 0)
			selected--;
		else if (b == DOWN && selected + 1 < halo_count)
			selected++;
		else if (b == PAGE_UP)
			selected = selected > LIST_ROWS ? selected - LIST_ROWS : 0;
		else if (b == PAGE_DOWN && halo_count)
			selected = selected + LIST_ROWS < halo_count ? selected + LIST_ROWS : halo_count - 1;
		else if (b == B)
			return;
		else if (h && package_ok && b == A && ready(h))
		{
			int failed = install(h);
			if (!failed)
			{
				last_install_write(h->path);
				offer_stock_maps(h);
			}
			look_again(h);
			say_in(COLOUR_YELLOW, failed ? "B: back" : "START: play it   B: back");
			while ((b = wait_input()) != B && !(b == START && !failed))
				;
			if (b == START)
				launch_halo(&halos[selected]);
		}
		else if (h && b == X && can_restore(h))
		{
			restore(h);
			look_again(h);
			say_in(COLOUR_YELLOW, "B: back");
			while (wait_input() != B)
				;
		}
		else if (h && b == START && ready(h) && h->state != MISSING)
			launch_halo(h);
		else if (h && b == WHITE)
			map_pack(h);
		else if (b == Y && check_updates())
		{
			offer_installer_update();
			halo_changed(NULL, 1);
			selected = first_shown = 0;
		}
	}
}

/* ---- the player's screens: menus climbed with A (choose) and B (back), what the highlighted item does in a panel under
them, an operation's progress in a few plain lines (its details in installer_log.txt) ---- */

#define MENU_TOP 5
#define MENU_MOST 12
#define PANEL_TOP 19
#define PANEL_ROWS 5

struct menu_item
{
	char text[64];
	char const *about;
	int disabled;
};

/* text wrapped at spaces into width columns from (row, column), at most rows lines: how many it took */
static int wrapped(int row, int column, int width, int rows, unsigned long colour, char const *text)
{
	int used = 0;
	while (*text && used < rows)
	{
		int n = (int)strlen(text), cut = n;
		if (n > width)
		{
			for (cut = width; cut > width / 2 && text[cut] != ' '; cut--)
				;
			if (text[cut] != ' ')
				cut = width;
		}
		for (n = 0; n < cut && text[n] != '\n'; n++)
			;
		screen_text(row + used++, column, colour, "%.*s", n, text);
		text += n;
		while (*text == ' ' || *text == '\n')
			text++;
	}
	return used;
}

static void player_heading(char const *title)
{
	screen_clear();
	screen_text(0, 1, COLOUR_YELLOW, "HALO 1 UNLIMITED");
	if (package_ok && package.build)
		screen_text(0, SCREEN_COLUMNS - 8, COLOUR_DIM, "v1.%lu", package.build);
	screen_text(1, 0, COLOUR_DIM, "------------------------------------------------------------------------");
	if (title)
		screen_text(3, 1, COLOUR_WHITE, "%s", title);
	screen_show();
}

/* (menu_steps: lines between a menu's intro and its items, the answers so far and the question they answer; the items
indented under them) */
static char const *const *menu_lines;
static unsigned long const *menu_line_colours;
static int menu_line_count, menu_indent;

/* a menu: the item chosen (A), or -1 (B). intro: a line or two above it (NULL: none) */
static int menu(char const *title, char const *intro, struct menu_item const *items, int count, int chosen)
{
	int top = MENU_TOP, k, b, l;
	if (chosen < 0 || chosen >= count)
		chosen = 0;
	for (;;)
	{
		player_heading(title);
		top = MENU_TOP;
		if (intro)
			top += wrapped(MENU_TOP, 1, SCREEN_COLUMNS - 2, 4, COLOUR_GREY, intro) + 1;
		for (l = 0; l < menu_line_count; l++)
			screen_text(top++, 3, menu_line_colours[l], "%s", menu_lines[l]);
		{
			/* (a long list scrolls: the chosen item shown, with what's above and below it marked) */
			int rows = PANEL_TOP - 1 - top, first = 0, r;
			if (rows > MENU_MOST)
				rows = MENU_MOST;
			if (chosen >= rows)
				first = chosen - rows + 1;
			for (r = 0; r < rows && first + r < count; r++)
			{
				k = first + r;
				screen_row(top + r, k == chosen ? COLOUR_BAR : COLOUR_BLACK);
				screen_text(top + r, 3 + menu_indent, items[k].disabled ? COLOUR_DIM : k == chosen ? COLOUR_WHITE :
					COLOUR_GREEN, "%s", items[k].text);
			}
			if (first)
				screen_text(top, 1, COLOUR_DIM, "^");
			if (first + rows < count)
				screen_text(top + rows - 1, 1, COLOUR_DIM, "v");
		}
		if (items[chosen].about)
			wrapped(PANEL_TOP, 3, SCREEN_COLUMNS - 6, PANEL_ROWS, COLOUR_GREY, items[chosen].about);
		screen_text(SCREEN_ROWS - 1, SCREEN_COLUMNS - 22, COLOUR_DIM, "B: back    A: select");
		screen_show();
		b = wait_input();
		if (b == REFRESH)
			return -2;                 /* (the update check answered: the caller makes its items again) */
		if (b == UP && chosen > 0)
			chosen--;
		else if (b == DOWN && chosen + 1 < count)
			chosen++;
		else if (b == B)
			return -1;
		else if (b == A && !items[chosen].disabled)
			return chosen;
	}
}

/* a menu under a question: lines, the answers chosen so far (the first locked of them, in grey) and then the question
(in white), its items indented under it: as menu() */
static int menu_steps(char const *title, char const *intro, char const *const *lines, int line_count, int locked,
	struct menu_item const *items, int count, int chosen)
{
	unsigned long colours[8];
	int k;
	if (line_count > 8)
		line_count = 8;
	for (k = 0; k < line_count; k++)
		colours[k] = k < locked ? COLOUR_GREY : COLOUR_WHITE;
	menu_lines = lines;
	menu_line_colours = colours;
	menu_line_count = line_count;
	menu_indent = 2;
	k = menu(title, intro, items, count, chosen);
	menu_lines = NULL;
	menu_line_colours = NULL;
	menu_line_count = menu_indent = 0;
	return k;
}

/* a page of text, read until A or B, with what they do along the bottom: the button pressed */
static int page_keys(char const *title, char const *text, char const *keys)
{
	int b;
	player_heading(title);
	wrapped(MENU_TOP, 1, SCREEN_COLUMNS - 2, SCREEN_ROWS - MENU_TOP - 2, COLOUR_WHITE, text);
	screen_text(SCREEN_ROWS - 1, SCREEN_COLUMNS - (int)strlen(keys), COLOUR_DIM, keys);
	screen_show();
	while ((b = wait_input()) != A && b != B)
		;
	return b;
}

/* a page of text, read until A or B */
static void page(char const *title, char const *text)
{
	page_keys(title, text, "B: back    A: continue");
}

/* an operation on a player's screen: its title, a plain line of what it does; its details go to the log */
static void task_begin(char const *title, char const *plan)
{
	text_print(task_title, sizeof(task_title), "%s", title);
	quiet = 1;
	task_problem = 0;
	log_clear();
	player_heading(title);
	if (plan)
		log_file(plan);
	receipt_clear();
	if (plan)
	{
		/* (the plan: the first step, until the steps say it) */
		text_print(receipt_add(RECEIPT_ACTION)->text, sizeof(receipt[0].text), "%s", plan);
		receipt_plan = 1;
	}
	receipt_show();
}

static void task_end(void)
{
	quiet = 0;
}

/* after an operation's result: it went well, its last line shown a moment; a warning or a problem, B (or A) */
static void task_wait(void)
{
	int b;
	if (!task_problem)
	{
		Sleep(1500);
		return;
	}
	screen_text(SCREEN_ROWS - 1, SCREEN_COLUMNS - 22, COLOUR_DIM, "B: back    A: continue");
	screen_show();
	while ((b = wait_input()) != A && b != B)
		;
}

/* ---- the Map Library (library.c): maps to download, from the library's catalog (LIBRARY_DEFAULT_URL, or developer.ini's
library_url), into the install's maps folder */

static unsigned long library_started;

static void library_progress(void *context, unsigned long done, unsigned long total)
{
	char const *what = context;
	int bar = total ? (int)((unsigned long long)done * 40 / total) : 0, i;
	char line[41];
	for (i = 0; i < 40; i++)
		line[i] = i < bar ? '#' : '.';
	line[40] = 0;
	screen_row(MENU_TOP + 2, COLOUR_BLACK);
	screen_text(MENU_TOP + 2, 1, COLOUR_WHITE, "%-12s [%s] %lu.%lu of %lu.%lu MB", what, line, done >> 20,
		(done % (1ul << 20)) * 10 >> 20, total >> 20, (total % (1ul << 20)) * 10 >> 20);
	screen_show();
}

static void library_step(void *context, char const *text)
{
	(void)context;
	log_file(text);
}

static struct library library;          /* (the library's catalog: fetched once a run, again when its address changes) */
static char library_cache[300];            /* (the pictures file: the install's updater\library_pictures.bin) */
static int library_pictures_ok;
static char library_loaded_from[512];

/* (installer 78) the catalog's address (developer.ini's library_url, else the library's), and its format 2 one beside
it: "catalog.oxlb" -> "catalog2.oxlb" (an address naming another file is used as it is) */
static void library_urls(char *url, char *url2, int size)
{
	size_t n;
	text_print(url, size, "%s", developer_library[0] ? developer_library : LIBRARY_DEFAULT_URL);
	text_print(url2, size, "%s", url);
	n = strlen(url);
	if (n >= 12 && !_stricmp(url + n - 12, "catalog.oxlb"))
		text_print(url2 + n - 12, size - (int)(n - 12), "%s", LIBRARY_CATALOG2);
}

/* the catalog fetched: format 2's first, format 1's when there's no format 2 one; 0 when it's in library */
static int library_fetch_any(struct library *into, char *error)
{
	char url[512], url2[512];
	int i, unsigned_ok = developer_library[0] && developer_unsigned;
	library_urls(url, url2, sizeof(url));
	i = library_fetch(url2, unsigned_ok, into, error);
	if (i && strcmp(url, url2))
	{
		char seen[300];
		text_print(seen, sizeof(seen), "library: %s: %s (the format 1 list instead)", url2, error);
		log_file(seen);
		i = library_fetch(url, unsigned_ok, into, error);
	}
	return i;
}

/* (installer 78) the catalog fetched once on the update check's thread after its own answer (check_main): Download New
Maps' updates said on the main menu; 2 once it's done (library_background_result: 0 it's in) */
static struct library library_background;
static volatile int library_background_state, library_background_result;
static int library_note_updates = -1;

static int library_watch_state(void)
{
	return library_background_state;
}

static void library_background_fetch(void)
{
	char address[32], error[256];
	if (!(library_ready() || developer_library[0]))
		return;
	library_background_state = 1;
	library_background_result = download_network(NULL, address, error) ? 1 : library_fetch_any(&library_background, error);
	library_background_state = 2;
}

/* the pictures file kept beside the install (its updater folder) */
/* (installer 89) the library's states: a game disc's maps (read only) and the hard drive's folder's for the ones added */
static void library_states_here(struct halo const *h, struct library *from, char const *maps)
{
	char disc[48];
	if (!h || !h->maps_home[0])
	{
		library_states(from, maps);
		return;
	}
	text_print(disc, sizeof(disc), "%s\\maps", h->path);
	library_states_both(from, maps, disc);
}

static void library_pictures_load(struct halo *h)
{
	char folder[300], error[256];
	struct download_report report = {library_step, library_progress, "Pictures"};
	library_pictures_ok = 0;
	if (!h || library.format < 2 || !library.pictures_file[0])
		return;
	/* (installer 89: a game disc's game reads them from its storage, T:) */
	text_print(folder, sizeof(folder), h->store[0] ? "E:\\TDATA\\" OWN_TITLE_FOLDER : "%s\\updater", h->path);
	CreateDirectoryA(folder, NULL);
	text_print(library_cache, sizeof(library_cache), "%s\\library_pictures.bin", folder);
	player_heading("Download New Maps");
	screen_text(MENU_TOP, 1, COLOUR_GREY, "Getting the maps' pictures...");
	screen_show();
	library_pictures_ok = !library_pictures(&library, library_cache, &report, error);
	if (!library_pictures_ok)
	{
		char line[320];
		text_print(line, sizeof(line), "library: the pictures: %s", error);
		log_file(line);
	}
}

/* the library's catalog here: 0 when it is (else the player was told why not) */
static int library_load(struct halo *h)
{
	char url[512], url2[512], error[256], address[32];
	int i;
	library_urls(url, url2, sizeof(url));
	check_wait();                      /* (one download at a time: the update check's is done) */
	if (library.items && !strcmp(library_loaded_from, url))
	{
		if (!library_pictures_ok)
			library_pictures_load(h);
		return 0;
	}
	library_free(&library);
	/* (the start's own fetch, when it got it: no second one) */
	if (library_background_state == 2 && !library_background_result && library_background.items)
	{
		library = library_background;
		memset(&library_background, 0, sizeof(library_background));
		library_background_state = 0;
		text_print(library_loaded_from, sizeof(library_loaded_from), "%s", url);
		library_pictures_load(h);
		return 0;
	}
	player_heading("Download New Maps");
	screen_text(MENU_TOP, 1, COLOUR_GREY, "Looking at the map library...");
	screen_show();
	library_started = GetTickCount();
	if ((i = download_network(NULL, address, error) ? 1 : library_fetch_any(&library, error)) != 0)
	{
		char text[400];
		log_file(error);
		text_print(text, sizeof(text), "Couldn't get the map library's list: %s.%s", error, i == 1 ?
			" Is the Xbox connected to the internet?" : "");
		page("Download New Maps", text);
		library_free(&library);
		return 1;
	}
	text_print(library_loaded_from, sizeof(library_loaded_from), "%s", url);
	{
		char line[200];
		text_print(line, sizeof(line), "library: %d items (format %d, serial %lu, %s) from %s in %lu ms", library.count,
			library.format, library.serial, library.signer[0] ? library.signer : "not signed", url,
			GetTickCount() - library_started);
		log_file(line);
	}
	library_pictures_load(h);
	return 0;
}

/* ---- the library's shelves (installer 78, catalog format 2: docs/map_library.md): H1U's Picks, Multiplayer Maps,
Campaigns (whole packs) and Map Packs, each a list sorted as the game's map list sorts (X: the next sort; LT / RT jump
between its groups), its items' pictures beside it. A marks an item, Y marks the rest of a map's pack, START gets what's
marked: the queue (shelf_run), one download after another, a failure not stopping the rest, a receipt at the end ---- */

enum { SHELF_PICKS, SHELF_MULTIPLAYER, SHELF_CAMPAIGNS, SHELF_PACKS, SHELF_COUNT };
static char const *const shelf_titles[SHELF_COUNT] = {"H1U's Picks", "Multiplayer Maps", "Campaigns", "Map Packs"};

enum { SORT_NAME, SORT_POPULAR, SORT_NEWEST, SORT_SIZE, SORT_PLAYERS, SORT_GAMETYPES, SORT_GENRES, SORT_PACKS, SORT_COUNT };
static char const *const shelf_sort_titles[SORT_COUNT] = {"Name", "Popular", "Newest", "Size", "Players", "Gametypes",
	"Genres", "Packs"};


/* (the picture beside a list: an item's 256x128 map picture's shown part, Halo's 140x114, at twice its size) */
#define SHELF_PICTURE_WIDTH 280
#define SHELF_PICTURE_HEIGHT 228
#define SHELF_PICTURE_ROW 3
#define SHELF_PICTURE_COLUMN 37
#define SHELF_LIST_TOP 5
#define SHELF_LIST_ROWS 19
#define SHELF_DETAIL_TOP 18
#define SHELF_DETAIL_ROWS 7
static unsigned long shelf_pixels[SHELF_PICTURE_WIDTH * SHELF_PICTURE_HEIGHT];

/* a map picture (preview.bin's 16 KB) as the pixels beside the list; 0 when it isn't one */
static int picture_pixels_from(unsigned char const *raw)
{
	struct art_frame frame = {256, 128, 14, 0, 0, LIBRARY_PICTURE_SIZE};
	unsigned char *rgba = art_decode(&frame, raw);
	int x, y;
	if (!rgba)
		return 0;
	for (y = 0; y < SHELF_PICTURE_HEIGHT; y++)
		for (x = 0; x < SHELF_PICTURE_WIDTH; x++)
		{
			unsigned char const *s = rgba + ((size_t)(y / 2) * 256 + x / 2) * 4;
			shelf_pixels[y * SHELF_PICTURE_WIDTH + x] = (unsigned long)s[0] << 16 | (unsigned long)s[1] << 8 | s[2];
		}
	free(rgba);
	return 1;
}

/* no picture: a dark frame where it goes */
static void picture_pixels_none(void)
{
	int x, y;
	for (y = 0; y < SHELF_PICTURE_HEIGHT; y++)
		for (x = 0; x < SHELF_PICTURE_WIDTH; x++)
			shelf_pixels[y * SHELF_PICTURE_WIDTH + x] = x == 0 || y == 0 || x == SHELF_PICTURE_WIDTH - 1 ||
				y == SHELF_PICTURE_HEIGHT - 1 ? COLOUR_BAR : 0x0A1220;
}

static void picture_show(void)
{
	screen_picture(SHELF_PICTURE_ROW, SHELF_PICTURE_COLUMN, SHELF_PICTURE_WIDTH, SHELF_PICTURE_HEIGHT, shelf_pixels);
}

/* a size as a player reads it: "12 MB", "1.4 GB" */
static char const *size_text(unsigned long long bytes, char *out, int size)
{
	unsigned long mb = (unsigned long)((bytes + 524288) >> 20);
	if (mb >= 1024)
		text_print(out, size, "%lu.%lu GB", mb / 1024, mb % 1024 * 10 / 1024);
	else
		text_print(out, size, "%lu MB", mb ? mb : 1);
	return out;
}

static int shelf_has(struct library_item const *it, int shelf)
{
	switch (shelf)
	{
	case SHELF_PICKS:
		return it->pick && !(it->pack_of[0] && it->play == LIBRARY_PLAY_CAMPAIGN);
	case SHELF_MULTIPLAYER:
		return !it->pack && it->play != LIBRARY_PLAY_CAMPAIGN;
	case SHELF_CAMPAIGNS:
		return it->pack && it->play == LIBRARY_PLAY_CAMPAIGN;
	default:
		return it->pack && it->play != LIBRARY_PLAY_CAMPAIGN;
	}
}

static int shelf_count(int shelf)
{
	int i, n = 0;
	for (i = 0; i < library.count; i++)
		n += shelf_has(&library.items[i], shelf);
	return n;
}

/* the sorts a shelf has: the maps' all of them, the packs' (and the Picks', both together) fewer */
static int shelf_sort_ok(int shelf, int sort)
{
	if (shelf == SHELF_MULTIPLAYER)
		return 1;
	return sort == SORT_NAME || sort == SORT_POPULAR || sort == SORT_NEWEST || sort == SORT_SIZE;
}

/* an item's whole download: a format 2 pack's shared part and its maps not here, else its own zip */
static unsigned long long item_bytes(int index, int all)
{
	struct library_item const *it = &library.items[index];
	unsigned long long bytes = 0;
	int k;
	if (!(it->pack && library.format >= 2))
		return it->size;
	if (all || !it->shared_in)
		bytes += it->size;
	for (k = 0; k < library.count; k++)
		if (library.items[k].pack_index == index && (all || library.items[k].state != LIBRARY_INSTALLED))
			bytes += library.items[k].size;
	return bytes;
}

/* ---- the queue: what's marked, made jobs (a pack: its shared part, then its maps not here) ---- */

static int *queue_jobs;
static int queue_count;

static void queue_add(int index, char *seen)
{
	if (seen[index])
		return;
	seen[index] = 1;
	queue_jobs[queue_count++] = index;
}

/* the jobs for what's marked: how many; bytes: their downloads (a pack's shared part once), room: what they take on
the drive with the biggest zip beside them */
static int queue_make(unsigned long long *bytes, unsigned long long *room)
{
	char *seen = calloc(library.count ? library.count : 1, 1), *shared_counted = calloc(library.count ? library.count : 1, 1);
	unsigned long biggest = 0;
	int i, k;
	free(queue_jobs);
	queue_jobs = malloc((library.count ? library.count : 1) * sizeof(*queue_jobs));
	queue_count = 0;
	*bytes = *room = 0;
	if (!seen || !shared_counted || !queue_jobs)
	{
		free(seen);
		free(shared_counted);
		return 0;
	}
	for (i = 0; i < library.count; i++)
	{
		struct library_item const *it = &library.items[i];
		if (!it->marked)
			continue;
		if (it->pack && library.format >= 2)
		{
			if (!it->shared_in && it->file[0])
				queue_add(i, seen);
			for (k = 0; k < library.count; k++)
				if (library.items[k].pack_index == i && library.items[k].state != LIBRARY_INSTALLED)
					queue_add(k, seen);
		}
		else if (it->state != LIBRARY_INSTALLED)
			queue_add(i, seen);
	}
	for (i = 0; i < queue_count; i++)
	{
		struct library_item const *it = &library.items[queue_jobs[i]];
		int pack = it->pack && library.format >= 2 ? queue_jobs[i] : it->pack_index;
		/* (a pack's map brings its pack's shared part when it isn't here: counted once) */
		if (pack >= 0 && !library.items[pack].shared_in && !shared_counted[pack])
		{
			shared_counted[pack] = 1;
			*bytes += library.items[pack].size;
			*room += library.items[pack].unpacked;
			if (library.items[pack].size > biggest)
				biggest = library.items[pack].size;
			if (pack == queue_jobs[i])
				continue;
		}
		else if (pack == queue_jobs[i])
			continue;
		*bytes += it->size;
		*room += it->unpacked;
		if (it->size > biggest)
			biggest = it->size;
	}
	*room += biggest + (2ul << 20);
	free(seen);
	free(shared_counted);
	return queue_count;
}

/* how many items the library has a newer one of than this Xbox (a map of a pack come by map sharing, of another
version, counts: the library's replaces it), and their downloads */
static int library_updates(unsigned long long *bytes)
{
	int i, n = 0;
	*bytes = 0;
	for (i = 0; i < library.count; i++)
	{
		struct library_item const *it = &library.items[i];
		if (it->pack && library.format >= 2)
			continue;
		if (it->state == LIBRARY_UPDATE || (it->pack_of[0] && it->state == LIBRARY_OTHER))
		{
			n++;
			*bytes += it->size;
		}
	}
	return n;
}

static void marks_clear(void)
{
	int i;
	for (i = 0; i < library.count; i++)
		library.items[i].marked = 0;
}

static void library_progress(void *context, unsigned long done, unsigned long total);
static void library_step(void *context, char const *text);

/* what's marked downloaded, after a player's Yes: 1 when anything came in */
static int shelf_run(struct halo *h, char const *title)
{
	char maps[200], line[400], room_text[24], bytes_text[24], free_text[24], *results, error[256];
	unsigned long long bytes, room;
	ULARGE_INTEGER available, total, free_bytes;
	char root[4];
	int jobs, i, got = 0, failed = 0, used = 0;
	struct menu_item sure[2] = {{"Start downloading", NULL, 0}, {"Back", NULL, 0}};
	text_print(maps, sizeof(maps), "%s\\maps", added_root(h));
	library_states_here(h, &library, maps);
	jobs = queue_make(&bytes, &room);
	if (!jobs)
	{
		page(title, "Nothing marked needs downloading: it's all on this Xbox already.");
		return 0;
	}
	root[0] = maps[0], root[1] = ':', root[2] = '\\', root[3] = 0;
	if (GetDiskFreeSpaceExA(root, &available, &total, &free_bytes) && available.QuadPart < room)
	{
		text_print(line, sizeof(line), "%d downloads (%s) need %s free on %c:, which has %s. Unmark some, or make room "
			"in Manage Installed Maps.", jobs, size_text(bytes, bytes_text, sizeof(bytes_text)),
			size_text(room, room_text, sizeof(room_text)), maps[0],
			size_text(available.QuadPart, free_text, sizeof(free_text)));
		page(title, line);
		return 0;
	}
	text_print(line, sizeof(line), "%d downloads, %s in all. They go in %s, ready in the game's map list.", jobs,
		size_text(bytes, bytes_text, sizeof(bytes_text)), maps);
	if (menu(title, line, sure, 2, 0) != 0)
		return 0;
	results = malloc(4096);
	if (results)
		results[0] = 0;
	for (i = 0; i < queue_count; i++)
	{
		struct library_item const *it = &library.items[queue_jobs[i]];
		struct download_report report = {library_step, library_progress, "Downloading"};
		char heading[80], text[300];
		unsigned long started = GetTickCount();
		text_print(heading, sizeof(heading), "Downloading %d of %d", i + 1, queue_count);
		player_heading(heading);
		screen_text(MENU_TOP, 1, COLOUR_WHITE, "%s%s", it->name, it->pack && library.format >= 2 ? " (its pack's shared files)" :
			"");
		if (it->pack_of[0])
			screen_text(MENU_TOP + 4, 1, COLOUR_GREY, "Part of %s", library.items[it->pack_index].name);
		screen_text(SCREEN_ROWS - 1, 1, COLOUR_DIM, "%d done, %d couldn't be got", got, failed);
		screen_show();
		if (library_get(&library, it, maps, &report, error))
		{
			failed++;
			text_print(text, sizeof(text), "library: %s: %s", it->item, error);
			log_file(text);
			if (results && used < 3600)
			{
				text_print(results + used, 4096 - used, "- %s: %s\n", it->name, error);
				used += (int)strlen(results + used);
			}
		}
		else
		{
			got++;
			text_print(text, sizeof(text), "library: %s: in (%lu MB, %lu ms)", it->item, it->size >> 20,
				GetTickCount() - started);
			log_file(text);
		}
	}
	library_states_here(h, &library, maps);
	for (i = 0; i < library.count; i++)
		if (library.items[i].state == LIBRARY_INSTALLED)
			library.items[i].marked = 0;
	if (!failed)
		text_print(line, sizeof(line), "All %d downloaded: they're in Halo 1 Unlimited's map list.", got);
	else
		text_print(line, sizeof(line), "%d downloaded, %d couldn't be got (they're still marked: START tries them again):\n\n%s",
			got, failed, results ? results : "");
	page(title, line);
	free(results);
	return got > 0;
}

/* ---- a shelf's list: its items in groups as the sort makes them (a map can be in several: gametypes, genres) ---- */

struct shelf_entry
{
	int item;
	int order;               /* (the group's place) */
	long key;                /* (inside the group) */
	char label[36];          /* (the group's heading) */
};

struct shelf_row
{
	int item;                /* the library's item; -1 a group's heading, -2 the Picks' "Get all" */
	char label[36];
};

static struct shelf_entry *shelf_entries;
static int shelf_entry_count, shelf_entry_most;
static struct shelf_row *shelf_rows;
static int shelf_row_count;

static int entry_compare(void const *a, void const *b)
{
	struct shelf_entry const *x = a, *y = b;
	int c;
	if (x->order != y->order)
		return x->order < y->order ? -1 : 1;
	if ((c = _stricmp(x->label, y->label)) != 0)
		return c;
	if (x->key != y->key)
		return x->key < y->key ? -1 : 1;
	return _stricmp(library.items[x->item].name, library.items[y->item].name);
}

static void entry_add(int item, int order, long key, char const *label)
{
	struct shelf_entry *e;
	if (shelf_entry_count >= shelf_entry_most)
		return;
	e = &shelf_entries[shelf_entry_count++];
	e->item = item;
	e->order = order;
	e->key = key;
	text_print(e->label, sizeof(e->label), "%s", label);
}

/* "4-16" -> 16 (its biggest number), 0 none */
static int players_most(char const *text)
{
	int most = 0;
	while (*text)
	{
		if (*text >= '0' && *text <= '9')
		{
			int n = (int)strtoul(text, (char **)&text, 10);
			if (n > most)
				most = n;
		}
		else
			text++;
	}
	return most;
}

/* each of a comma list's words a group of its own (gametypes, genres); none: the "not given" group */
static void entry_split(int item, char const *list, char const *none)
{
	char word[36];
	int n = 0;
	while (*list)
	{
		int k = 0;
		while (*list == ' ' || *list == ',')
			list++;
		while (*list && *list != ',' && k < (int)sizeof(word) - 1)
			word[k++] = *list++;
		while (k && word[k - 1] == ' ')
			k--;
		word[k] = 0;
		if (k)
		{
			entry_add(item, 0, 0, word);
			n++;
		}
		while (*list && *list != ',')
			list++;
	}
	if (!n)
		entry_add(item, 1, 0, none);
}

static void shelf_build(int shelf, int sort)
{
	int i, k;
	free(shelf_entries);
	free(shelf_rows);
	shelf_entry_most = library.count * 6 + 1;
	shelf_entries = malloc(shelf_entry_most * sizeof(*shelf_entries));
	shelf_entry_count = 0;
	for (i = 0; shelf_entries && i < library.count; i++)
	{
		struct library_item const *it = &library.items[i];
		char label[36];
		unsigned long long bytes;
		if (!shelf_has(it, shelf))
			continue;
		bytes = item_bytes(i, 1);
		switch (sort)
		{
		case SORT_NAME:
		{
			char c = it->name[0];
			if (c >= 'a' && c <= 'z')
				c = (char)(c - 32);
			text_print(label, sizeof(label), "%c", c >= 'A' && c <= 'Z' ? c : '#');
			entry_add(i, c >= 'A' && c <= 'Z' ? 1 : 0, 0, label);
			break;
		}
		case SORT_POPULAR:
			entry_add(i, it->popular >= 1000 ? 0 : it->popular >= 100 ? 1 : it->popular ? 2 : 3, -(long)it->popular,
				it->popular >= 1000 ? "Played a lot online" : it->popular >= 100 ? "Played online" : it->popular ?
				"Played a little online" : "Not seen online");
			break;
		case SORT_NEWEST:
		{
			long day = strtol(it->added, NULL, 10) * 10000 + (it->added[4] ? strtol(it->added + 5, NULL, 10) * 100 : 0) +
				(it->added[7] ? strtol(it->added + 8, NULL, 10) : 0);
			text_print(label, sizeof(label), it->added[0] ? "Added %.7s" : "Added before", it->added);
			entry_add(i, it->added[0] ? -(int)(day / 100) : 0x7FFF, -day, label);
			break;
		}
		case SORT_SIZE:
		{
			unsigned long mb = (unsigned long)(bytes >> 20);
			entry_add(i, mb < 10 ? 0 : mb < 50 ? 1 : mb < 100 ? 2 : 3, (long)mb, mb < 10 ? "Under 10 MB" : mb < 50 ?
				"10 to 50 MB" : mb < 100 ? "50 to 100 MB" : "100 MB and up");
			break;
		}
		case SORT_PLAYERS:
		{
			int most = players_most(it->players);
			entry_add(i, !most ? 9 : most <= 4 ? 0 : most <= 8 ? 1 : most <= 12 ? 2 : most <= 16 ? 3 : 4, most, !most ?
				"Players not given" : most <= 4 ? "Up to 4 players" : most <= 8 ? "Up to 8 players" : most <= 12 ?
				"Up to 12 players" : most <= 16 ? "Up to 16 players" : "More than 16 players");
			break;
		}
		case SORT_GAMETYPES:
			entry_split(i, it->gametypes, "Gametypes not given");
			break;
		case SORT_GENRES:
			entry_split(i, it->genres, "No genre given");
			break;
		default:
			entry_add(i, it->pack_of[0] ? 0 : 1, 0, it->pack_of[0] ? library.items[it->pack_index].name : "Single maps");
			break;
		}
	}
	if (shelf_entries)
		qsort(shelf_entries, shelf_entry_count, sizeof(*shelf_entries), entry_compare);
	shelf_rows = malloc((shelf_entry_count * 2 + 2) * sizeof(*shelf_rows));
	shelf_row_count = 0;
	if (!shelf_rows)
		return;
	if (shelf == SHELF_PICKS && shelf_entry_count)
	{
		shelf_rows[0].item = -2;
		shelf_rows[0].label[0] = 0;
		shelf_row_count = 1;
	}
	for (k = 0; k < shelf_entry_count; k++)
	{
		if (!k || _stricmp(shelf_entries[k].label, shelf_entries[k - 1].label) || shelf_entries[k].order != shelf_entries[k - 1].order)
		{
			shelf_rows[shelf_row_count].item = -1;
			text_print(shelf_rows[shelf_row_count++].label, sizeof(shelf_rows[0].label), "%s", shelf_entries[k].label);
		}
		shelf_rows[shelf_row_count].item = shelf_entries[k].item;
		shelf_rows[shelf_row_count++].label[0] = 0;
	}
}

static char const *state_short(struct library_item const *it, char *out, int size)
{
	switch (it->state)
	{
	case LIBRARY_INSTALLED:
		return "have";
	case LIBRARY_UPDATE:
		return "update";
	case LIBRARY_OTHER:
	case LIBRARY_SWAP:
		return "other";
	case LIBRARY_PARTIAL:
		text_print(out, size, "%d/%d", it->members_in, it->members);
		return out;
	}
	return "";
}

/* the Picks not here (all of a pack Pick's), marked */
static void picks_mark(void)
{
	int i;
	for (i = 0; i < library.count; i++)
		if (shelf_has(&library.items[i], SHELF_PICKS) && library.items[i].state != LIBRARY_INSTALLED)
			library.items[i].marked = 1;
}

static void shelf_details(int index)
{
	struct library_item const *it = &library.items[index];
	char text[700], extra[200], sizes[24];
	int row = SHELF_DETAIL_TOP, used = 0;
	screen_text(row++, SHELF_PICTURE_COLUMN, COLOUR_WHITE, "%.35s", it->name);
	extra[0] = 0;
	if (it->pack_of[0] && it->pack_index >= 0)
	{
		struct library_item const *pack = &library.items[it->pack_index];
		int rest = pack->members - pack->members_in;
		if (rest > 0 && !(rest == 1 && it->state == LIBRARY_NEW))
			text_print(extra, sizeof(extra), "Part of %s: %d of its %d maps are here. Y: get the rest (%s).", pack->name,
				pack->members_in, pack->members, size_text(item_bytes(it->pack_index, 0), sizes, sizeof(sizes)));
		else
			text_print(extra, sizeof(extra), "Part of %s (%d maps).", pack->name, pack->members);
	}
	else if (it->pack && library.format >= 2)
		text_print(extra, sizeof(extra), "%d maps, %d of them here. %s for all of it.", it->members, it->members_in,
			size_text(item_bytes(index, 1), sizes, sizeof(sizes)));
	{
		/* (Halo Map Porter's descriptions say the players and gametypes already: not twice) */
		int say_players = it->players[0] && !strstr(it->about, "Players:");
		int say_gametypes = it->gametypes[0] && !strstr(it->about, "Gametypes:");
		unsigned long hours = (it->popular + 5) / 10;
		used = text_print(text, sizeof(text), "%s", extra);
		if (say_players)
			used += text_print(text + used, sizeof(text) - used, "%sPlayers: %s.", used ? " " : "", it->players);
		if (say_gametypes)
			used += text_print(text + used, sizeof(text) - used, "%s%s.", used ? " " : "", it->gametypes);
		if (hours)
			used += text_print(text + used, sizeof(text) - used, "%sPlayed online %lu hour%s lately.", used ? " " : "",
				hours, hours == 1 ? "" : "s");
		text_print(text + used, sizeof(text) - used, "%s%s", used ? " " : "", it->about);
	}
	wrapped(row, SHELF_PICTURE_COLUMN, SCREEN_COLUMNS - SHELF_PICTURE_COLUMN, SHELF_DETAIL_ROWS - 1, COLOUR_GREY, text);
}

/* a shelf: the list, the picture and the details of the chosen item; B back to Download New Maps */
static void player_shelf(struct halo *h, int shelf)
{
	char maps[200];
	int sort = SORT_NAME, chosen = 0, first = 0, picture_of = -3, rebuild = 1;
	text_print(maps, sizeof(maps), "%s\\maps", added_root(h));
	for (;;)
	{
		int r, b, marked = 0, row;
		unsigned long long bytes = 0, room = 0;
		char sizes[24], state[12], line[100];
		if (rebuild)
		{
			library_states_here(h, &library, maps);
			shelf_build(shelf, sort);
			rebuild = 0;
			if (chosen >= shelf_row_count)
				chosen = shelf_row_count - 1;
			while (chosen >= 0 && chosen < shelf_row_count && shelf_rows[chosen].item == -1)
				chosen++;
			picture_of = -3;
		}
		if (!shelf_row_count)
		{
			page(shelf_titles[shelf], "Nothing here yet.");
			return;
		}
		player_heading(NULL);
		screen_text(3, 1, COLOUR_WHITE, "%s", shelf_titles[shelf]);
		screen_text(3, SHELF_PICTURE_COLUMN - 1 - (int)strlen(shelf_sort_titles[sort]) - 4, COLOUR_DIM, "by %s",
			shelf_sort_titles[sort]);
		/* (the list scrolls to keep the chosen row in sight, a heading above it shown when there's room) */
		if (chosen < first + 1)
			first = chosen > 0 ? chosen - 1 : 0;
		if (chosen >= first + SHELF_LIST_ROWS)
			first = chosen - SHELF_LIST_ROWS + 1;
		for (r = 0; r < SHELF_LIST_ROWS && first + r < shelf_row_count; r++)
		{
			struct shelf_row const *sr = &shelf_rows[first + r];
			row = SHELF_LIST_TOP + r;
			if (sr->item == -1)
			{
				screen_text(row, 2, COLOUR_YELLOW, "%.33s", sr->label);
				continue;
			}
			if (sr->item == -2)
			{
				int k, n = 0;
				unsigned long long all = 0;
				for (k = 0; k < library.count; k++)
					if (shelf_has(&library.items[k], SHELF_PICKS) && library.items[k].state != LIBRARY_INSTALLED)
						n++, all += item_bytes(k, 0);
				screen_text(row, 2, first + r == chosen ? COLOUR_WHITE : COLOUR_GREEN, n ? "Get all Picks (%d, %s)" :
					"You have all the Picks", n, size_text(all, sizes, sizeof(sizes)));
				if (first + r == chosen)
					screen_shade(row, 0, SHELF_PICTURE_COLUMN - 1, COLOUR_BAR);
				continue;
			}
			{
				struct library_item const *it = &library.items[sr->item];
				/* ('*' marked; '+' its pack marked: it comes with it) */
				screen_text(row, 1, COLOUR_YELLOW, "%c", it->marked ? '*' : it->pack_index >= 0 &&
					library.items[it->pack_index].marked && it->state != LIBRARY_INSTALLED ? '+' : ' ');
				screen_text(row, 3, first + r == chosen ? COLOUR_WHITE : it->state == LIBRARY_INSTALLED ? COLOUR_GREY :
					COLOUR_GREEN, "%-20.20s %7s %s", it->name, size_text(item_bytes(sr->item, 0) ? item_bytes(sr->item, 0) :
					item_bytes(sr->item, 1), sizes, sizeof(sizes)), state_short(it, state, sizeof(state)));
				if (first + r == chosen)
					screen_shade(row, 0, SHELF_PICTURE_COLUMN - 1, COLOUR_BAR);
			}
		}
		if (first)
			screen_text(SHELF_LIST_TOP, 0, COLOUR_DIM, "^");
		if (first + SHELF_LIST_ROWS < shelf_row_count)
			screen_text(SHELF_LIST_TOP + SHELF_LIST_ROWS - 1, 0, COLOUR_DIM, "v");
		/* (the picture and details of the chosen item; the Picks' "Get all" shows the first Pick's) */
		{
			int index = shelf_rows[chosen].item;
			if (index == -2)
				index = shelf_row_count > 2 ? shelf_rows[2].item : -1;
			if (index != picture_of)
			{
				unsigned char *raw = malloc(LIBRARY_PICTURE_SIZE);
				picture_of = index;
				if (!(index >= 0 && raw && library_pictures_ok && !library_picture(library_cache, &library.items[index], raw) &&
					picture_pixels_from(raw)))
					picture_pixels_none();
				free(raw);
			}
			picture_show();
			if (index >= 0)
				shelf_details(index);
		}
		for (r = 0; r < library.count; r++)
			marked += library.items[r].marked;
		if (marked && queue_make(&bytes, &room))
			screen_text(SCREEN_ROWS - 2, 1, COLOUR_YELLOW, "Marked: %d (%d downloads, %s). START: get them.", marked,
				queue_count, size_text(bytes, sizes, sizeof(sizes)));
		else if (marked)
			screen_text(SCREEN_ROWS - 2, 1, COLOUR_YELLOW, "Marked: %d (all here already)", marked);
		text_print(line, sizeof(line), "A mark  Y its pack  X sort  LT/RT jump  START get  B back");
		screen_text(SCREEN_ROWS - 1, SCREEN_COLUMNS - (int)strlen(line), COLOUR_DIM, "%s", line);
		screen_show();
		/* (installer 81: browsing, map to map, is quick: no spinner after a press, whose corner drew over the picture;
		START's downloads have it) */
		b = wait_input_then(0);
		if (b == START)
			screen_spinner(1);
		if (b == UP || b == DOWN)
		{
			int step = b == UP ? -1 : 1, k = chosen + step;
			while (k >= 0 && k < shelf_row_count && shelf_rows[k].item == -1)
				k += step;
			if (k >= 0 && k < shelf_row_count)
				chosen = k;
		}
		else if (b == PAGE_UP || b == PAGE_DOWN)
		{
			/* (to the previous or next group's first item) */
			int k = chosen;
			if (b == PAGE_DOWN)
			{
				for (k = chosen + 1; k < shelf_row_count && shelf_rows[k].item != -1; k++)
					;
				if (k < shelf_row_count)
					chosen = k + 1 < shelf_row_count ? k + 1 : chosen;
			}
			else
			{
				for (k = chosen - 1; k >= 0 && shelf_rows[k].item != -1; k--)
					;
				/* (k: this group's heading; the one before it starts the previous group) */
				for (k = k - 1; k >= 0 && shelf_rows[k].item != -1; k--)
					;
				chosen = k >= 0 ? k + 1 : (shelf_rows[0].item == -1 ? 1 : 0);
			}
		}
		else if (b == X)
		{
			do
				sort = (sort + 1) % SORT_COUNT;
			while (!shelf_sort_ok(shelf, sort));
			chosen = 0;
			first = 0;
			rebuild = 1;
		}
		else if (b == A || b == Y)
		{
			int index = shelf_rows[chosen].item;
			if (index == -2)
			{
				picks_mark();
				shelf_run(h, "H1U's Picks");
				rebuild = 1;
			}
			else if (index >= 0)
			{
				struct library_item *it = &library.items[index];
				if (b == Y && it->pack_of[0] && it->pack_index >= 0)
					library.items[it->pack_index].marked = library.items[it->pack_index].state != LIBRARY_INSTALLED;
				else if (it->state == LIBRARY_INSTALLED)
					page(it->name, "This is on your Xbox, as the library has it. To take it off, use Manage Installed Maps "
						"on the main menu.");
				else
					it->marked = !it->marked;
			}
		}
		else if (b == START)
		{
			shelf_run(h, shelf_titles[shelf]);
			rebuild = 1;
		}
		else if (b == B)
			return;
	}
}

/* (the main menu's) how many items the library has newer versions of on this Xbox: -1 not known (yet) */
static int library_main_note(struct halo *h)
{
	char maps[200];
	unsigned long long bytes;
	struct library *from;
	if (library_note_updates >= 0)
		return library_note_updates;
	if (library.items)
		from = &library;
	else if (library_background_state == 2 && !library_background_result && library_background.items)
		from = &library_background;
	else
		return -1;
	text_print(maps, sizeof(maps), "%s\\maps", added_root(h));
	library_states_here(h, from, maps);
	{
		/* (library_updates counts the list in use: the start's own fetch is counted as it would be) */
		struct library keep = library;
		library = *from;
		library_note_updates = library_updates(&bytes);
		*from = library;
		library = keep;
	}
	return library_note_updates;
}

/* Download New Maps: the shelves, Update all and what's marked */
static void player_download(struct halo *h)
{
	int k = 0;
	char maps[200];
	if (!h || library_load(h))
		return;
	if (!library.count)
	{
		page("Download New Maps", "The map library has nothing in it yet.");
		return;
	}
	text_print(maps, sizeof(maps), "%s\\maps", added_root(h));
	library_settle(&library, maps);
	for (;;)
	{
		struct menu_item items[SHELF_COUNT + 3];
		int actions[SHELF_COUNT + 3], n = 0, s, updates, marked = 0, i;
		unsigned long long bytes, room;
		char sizes[24];
		enum { UPDATE_ALL = SHELF_COUNT, MARKED, BACK };
		static char const *const abouts[SHELF_COUNT] = {
			"Our favourite maps and packs: what Halo 1 Unlimited's own servers play.",
			"Maps for system link, online and split screen, each one on its own.",
			"Custom campaigns, each a whole pack of levels.",
			"Whole map packs: or get a pack's maps one at a time from Multiplayer Maps."};
		library_states_here(h, &library, maps);
		memset(items, 0, sizeof(items));
		for (s = 0; s < SHELF_COUNT; s++)
		{
			int c = shelf_count(s);
			text_print(items[n].text, sizeof(items[n].text), c ? "%s (%d)" : "%s (none yet)", shelf_titles[s], c);
			items[n].about = abouts[s];
			items[n].disabled = !c;
			actions[n++] = s;
		}
		updates = library_updates(&bytes);
		if (updates)
		{
			text_print(items[n].text, sizeof(items[n].text), "Update all (%d, %s)", updates, size_text(bytes, sizes, sizeof(sizes)));
			items[n].about = "Maps on this Xbox the library has a newer version of: each is downloaded and takes the old "
				"one's place.";
			actions[n++] = UPDATE_ALL;
		}
		for (i = 0; i < library.count; i++)
			marked += library.items[i].marked;
		if (marked && queue_make(&bytes, &room))
		{
			text_print(items[n].text, sizeof(items[n].text), "Download what's marked (%d, %s)", queue_count,
				size_text(bytes, sizes, sizeof(sizes)));
			items[n].about = "Everything you marked on the lists, one download after another.";
			actions[n++] = MARKED;
		}
		text_print(items[n].text, sizeof(items[n].text), "Back");
		actions[n++] = BACK;
		if (k >= n)
			k = 0;
		k = menu("Download New Maps", NULL, items, n, k);
		if (k < 0 || actions[k] == BACK)
			return;
		if (actions[k] < SHELF_COUNT)
			player_shelf(h, actions[k]);
		else if (actions[k] == UPDATE_ALL)
		{
			marks_clear();
			for (i = 0; i < library.count; i++)
			{
				struct library_item *it = &library.items[i];
				if (!(it->pack && library.format >= 2) && (it->state == LIBRARY_UPDATE ||
					(it->pack_of[0] && it->state == LIBRARY_OTHER)))
					it->marked = 1;
			}
			shelf_run(h, "Update all");
		}
		else if (actions[k] == MARKED)
			shelf_run(h, "Download New Maps");
	}
}

/* ---- Manage Installed Maps: every map in the install's maps folder (Halo's own aside: they're files, not folders),
with its size and when it was last played (the game's T:\hmp_stats.txt); A marks, Y marks its pack's, START deletes
what's marked. A pack's own files (its .shared) go with its last map ---- */

struct installed
{
	char folder[96];         /* in the maps folder: "Precipice", "Library\Coldsnap", "CEX\Abyss" */
	char pack[48];           /* "" (a map of its own), "Library", or its pack's folder */
	char name[49];
	unsigned long long bytes;
	unsigned long plays, order; /* (the game's stats: plays, and when it was last played as a count) */
	int marked;
	int on_disc;             /* (installer 89) on a game disc: listed, not deleted */
};

static struct installed *installed;
static int installed_count, installed_most;

static unsigned long long folder_bytes(char const *folder, int depth)
{
	WIN32_FIND_DATAA found;
	char pattern[300], path[300];
	unsigned long long total = 0;
	HANDLE find;
	text_print(pattern, sizeof(pattern), "%s\\*", folder);
	find = FindFirstFileA(pattern, &found);
	if (find == INVALID_HANDLE_VALUE)
		return 0;
	do
	{
		if (!strcmp(found.cFileName, ".") || !strcmp(found.cFileName, ".."))
			continue;
		if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
		{
			if (depth > 0)
			{
				text_print(path, sizeof(path), "%s\\%s", folder, found.cFileName);
				total += folder_bytes(path, depth - 1);
			}
		}
		else
			total += ((unsigned long long)found.nFileSizeHigh << 32) | found.nFileSizeLow;
	} while (FindNextFileA(find, &found));
	FindClose(find);
	return total;
}

/* a folder a map's: a .map in it, or the map.link of a linked pack's map */
static int map_folder(char const *folder)
{
	WIN32_FIND_DATAA found;
	char pattern[300];
	HANDLE find;
	int is = 0;
	text_print(pattern, sizeof(pattern), "%s\\*", folder);
	find = FindFirstFileA(pattern, &found);
	if (find == INVALID_HANDLE_VALUE)
		return 0;
	do
	{
		size_t n = strlen(found.cFileName);
		if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && ((n > 4 && !_stricmp(found.cFileName + n - 4, ".map")) ||
			!_stricmp(found.cFileName, "map.link")))
			is = 1;
	} while (!is && FindNextFileA(find, &found));
	FindClose(find);
	return is;
}

static void installed_add(char const *maps, char const *folder, char const *pack, int on_disc)
{
	struct installed *e;
	char path[300], info[300], line[100];
	FILE *file;
	if (installed_count >= installed_most)
	{
		struct installed *grown = realloc(installed, (installed_most + 256) * sizeof(*installed));
		if (!grown)
			return;
		installed = grown;
		installed_most += 256;
	}
	e = &installed[installed_count++];
	memset(e, 0, sizeof(*e));
	text_print(e->folder, sizeof(e->folder), "%s", folder);
	text_print(e->pack, sizeof(e->pack), "%s", pack);
	e->on_disc = on_disc;
	text_print(path, sizeof(path), "%s\\%s", maps, folder);
	e->bytes = folder_bytes(path, 1);
	text_print(e->name, sizeof(e->name), "%s", strrchr(folder, '\\') ? strrchr(folder, '\\') + 1 : folder);
	text_print(info, sizeof(info), "%s\\info.txt", path);
	if ((file = fopen(info, "r")) != NULL)
	{
		if (fgets(line, sizeof(line), file))
		{
			int n = (int)strlen(line);
			unsigned char *u = (unsigned char *)line;
			while (n && (line[n - 1] == '\n' || line[n - 1] == '\r' || line[n - 1] == ' '))
				line[--n] = 0;
			/* (a UTF-8 mark at its start skipped; other text not ASCII shown as '?') */
			if (u[0] == 0xEF && u[1] == 0xBB && u[2] == 0xBF)
				memmove(line, line + 3, strlen(line + 3) + 1);
			for (n = 0; line[n]; n++)
				if ((unsigned char)line[n] < 32 || (unsigned char)line[n] > 126)
					line[n] = '?';
			if (line[0])
				text_print(e->name, sizeof(e->name), "%s", line);
		}
		fclose(file);
	}
}

/* the game's play stats (E:\TDATA\4c4a4855\hmp_stats.txt: "CEX\Abyss  plays=14  last=...  order=37") */
static void installed_stats(void)
{
	FILE *file = fopen("E:\\TDATA\\4c4a4855\\hmp_stats.txt", "r");
	char line[300];
	if (!file)
		return;
	while (fgets(line, sizeof(line), file))
	{
		char *end = line, *p;
		int i;
		if (line[0] == '#' || line[0] == '*')
			continue;
		while (*end && *end != ' ' && *end != '\t' && *end != '\n')
			end++;
		if (*end == 0)
			continue;
		*end++ = 0;
		for (i = 0; i < installed_count; i++)
		{
			if (_stricmp(installed[i].folder, line))
				continue;
			if ((p = strstr(end, "plays=")) != NULL)
				installed[i].plays = strtoul(p + 6, NULL, 10);
			if ((p = strstr(end, "order=")) != NULL)
				installed[i].order = strtoul(p + 6, NULL, 10);
		}
	}
	fclose(file);
}

/* (on_disc: a game disc's maps, added to the hard drive's folder's) */
static void installed_scan(char const *maps, int on_disc)
{
	WIN32_FIND_DATAA found, inner;
	char pattern[300], path[300], sub[300], folder[200];
	HANDLE find, inside;
	if (!on_disc)
		installed_count = 0;
	text_print(pattern, sizeof(pattern), "%s\\*", maps);
	find = FindFirstFileA(pattern, &found);
	if (find == INVALID_HANDLE_VALUE)
		return;
	do
	{
		if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !strcmp(found.cFileName, ".") ||
			!strcmp(found.cFileName, "..") || strstr(found.cFileName, ".hmp_"))
			continue;
		text_print(path, sizeof(path), "%s\\%s", maps, found.cFileName);
		if (map_folder(path))
		{
			installed_add(maps, found.cFileName, "", on_disc);
			continue;
		}
		/* (a pack's folder, Library's too: its maps' folders) */
		text_print(sub, sizeof(sub), "%s\\*", path);
		inside = FindFirstFileA(sub, &inner);
		if (inside == INVALID_HANDLE_VALUE)
			continue;
		do
		{
			char map[300];
			if (!(inner.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !strcmp(inner.cFileName, ".") ||
				!strcmp(inner.cFileName, "..") || strstr(inner.cFileName, ".hmp_"))
				continue;
			text_print(map, sizeof(map), "%s\\%s", path, inner.cFileName);
			if (!map_folder(map))
				continue;
			text_print(folder, sizeof(folder), "%s\\%s", found.cFileName, inner.cFileName);
			installed_add(maps, folder, found.cFileName, on_disc);
		} while (FindNextFileA(inside, &inner));
		FindClose(inside);
	} while (FindNextFileA(find, &found));
	FindClose(find);
	installed_stats();
}

enum { KEEP_NAME, KEEP_SIZE, KEEP_PACKS, KEEP_PLAYED, KEEP_COUNT };
static char const *const keep_titles[KEEP_COUNT] = {"Name", "Size", "Packs", "Least played"};
static int keep_sort;

static int installed_compare(void const *a, void const *b)
{
	struct installed const *x = a, *y = b;
	switch (keep_sort)
	{
	case KEEP_SIZE:
		if (x->bytes != y->bytes)
			return x->bytes > y->bytes ? -1 : 1;
		break;
	case KEEP_PACKS:
	{
		int c = _stricmp(x->pack[0] ? x->pack : "~", y->pack[0] ? y->pack : "~");
		if (c)
			return c;
		break;
	}
	case KEEP_PLAYED:
		/* (never played first, then the longest since) */
		if ((x->order == 0) != (y->order == 0))
			return x->order == 0 ? -1 : 1;
		if (x->order != y->order)
			return x->order < y->order ? -1 : 1;
		break;
	}
	return _stricmp(x->name, y->name);
}

/* a group heading for an installed map in the sort ("" none) */
static void keep_group(struct installed const *e, char *out, int size)
{
	unsigned long mb = (unsigned long)(e->bytes >> 20);
	switch (keep_sort)
	{
	case KEEP_NAME:
		text_print(out, size, "%c", e->name[0] >= 'a' && e->name[0] <= 'z' ? e->name[0] - 32 : e->name[0] >= 'A' &&
			e->name[0] <= 'Z' ? e->name[0] : '#');
		break;
	case KEEP_SIZE:
		text_print(out, size, "%s", mb >= 100 ? "100 MB and up" : mb >= 50 ? "50 to 100 MB" : mb >= 10 ? "10 to 50 MB" :
			"Under 10 MB");
		break;
	case KEEP_PACKS:
		text_print(out, size, "%s", e->pack[0] ? e->pack : "Single maps");
		break;
	default:
		text_print(out, size, "%s", !e->order ? "Never played" : e->plays == 1 ? "Played once" : "Played");
		break;
	}
}

static void installed_delete(char const *install)
{
	char maps[200];
	int i, k;
	text_print(maps, sizeof(maps), "%s\\maps", install);
	for (i = 0; i < installed_count; i++)
	{
		char path[300];
		if (!installed[i].marked)
			continue;
		text_print(path, sizeof(path), "%s\\%s", maps, installed[i].folder);
		delete_tree(path, 0);
		RemoveDirectoryA(path);
		text_print(path, sizeof(path), "manage: deleted %s", installed[i].folder);
		log_file(path);
	}
	/* (a pack none of whose maps are left: its folder, its own files with it, and its campaign's folder) */
	for (i = 0; i < installed_count; i++)
	{
		char path[300];
		int left = 0;
		if (!installed[i].marked || !installed[i].pack[0])
			continue;
		for (k = 0; k < installed_count; k++)
			if (!installed[k].marked && !_stricmp(installed[k].pack, installed[i].pack))
				left = 1;
		if (left)
			continue;
		text_print(path, sizeof(path), "%s\\%s", maps, installed[i].pack);
		if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES)
		{
			delete_tree(path, 0);
			RemoveDirectoryA(path);
			text_print(path, sizeof(path), "%s\\campaigns\\%s", install, installed[i].pack);
			delete_tree(path, 0);
			RemoveDirectoryA(path);
			text_print(path, sizeof(path), "manage: deleted the pack %s (its last map gone)", installed[i].pack);
			log_file(path);
		}
	}
}

static void player_manage(struct halo *h)
{
	char maps[200], line[100], sizes[24], group[40], last[40];
	int chosen = 0, first = 0, picture_of = -3, rescan = 1, *rows = NULL, row_count = 0;
	if (!h)
		return;
	char disc_maps[48];
	text_print(maps, sizeof(maps), "%s\\maps", added_root(h));
	text_print(disc_maps, sizeof(disc_maps), "%s\\maps", h->path);
	for (;;)
	{
		int r, b, k, marked = 0;
		unsigned long long marked_bytes = 0;
		if (rescan)
		{
			player_heading("Manage Installed Maps");
			screen_text(MENU_TOP, 1, COLOUR_GREY, "Looking at the maps on this Xbox...");
			screen_show();
			installed_scan(maps, 0);
			if (h->maps_home[0])
				installed_scan(disc_maps, 1);   /* (installer 89: a game disc's own maps: listed, not deleted) */
			rescan = 0;
			chosen = first = 0;
			picture_of = -3;
		}
		if (!installed_count)
		{
			free(rows);
			page("Manage Installed Maps", "There are no maps in Halo 1 Unlimited's maps folder besides Halo's own.");
			return;
		}
		/* (the rows: each map, a heading where the sort's group changes; -1 a heading) */
		qsort(installed, installed_count, sizeof(*installed), installed_compare);
		free(rows);
		rows = malloc((installed_count * 2 + 1) * sizeof(*rows));
		if (!rows)
			return;
		row_count = 0;
		last[0] = 0;
		for (k = 0; k < installed_count; k++)
		{
			keep_group(&installed[k], group, sizeof(group));
			if (!k || strcmp(group, last))
			{
				rows[row_count++] = -1 - k;      /* (a heading: its group is its next map's) */
				text_print(last, sizeof(last), "%s", group);
			}
			rows[row_count++] = k;
			marked += installed[k].marked;
			if (installed[k].marked)
				marked_bytes += installed[k].bytes;
		}
		if (chosen >= row_count)
			chosen = row_count - 1;
		while (chosen < row_count - 1 && rows[chosen] < 0)
			chosen++;
		player_heading(NULL);
		screen_text(3, 1, COLOUR_WHITE, "Manage Installed Maps");
		screen_text(3, SHELF_PICTURE_COLUMN - 5 - (int)strlen(keep_titles[keep_sort]), COLOUR_DIM, "by %s",
			keep_titles[keep_sort]);
		if (chosen < first + 1)
			first = chosen > 0 ? chosen - 1 : 0;
		if (chosen >= first + SHELF_LIST_ROWS)
			first = chosen - SHELF_LIST_ROWS + 1;
		for (r = 0; r < SHELF_LIST_ROWS && first + r < row_count; r++)
		{
			int row = SHELF_LIST_TOP + r, at = rows[first + r];
			if (at < 0)
			{
				keep_group(&installed[-1 - at], group, sizeof(group));
				screen_text(row, 2, COLOUR_YELLOW, "%.33s", group);
				continue;
			}
			screen_text(row, 1, COLOUR_RED, "%c", installed[at].marked ? 'x' : ' ');
			screen_text(row, 3, first + r == chosen ? COLOUR_WHITE : installed[at].on_disc ? COLOUR_GREY : COLOUR_GREEN,
				"%-24.24s %7s", installed[at].name, installed[at].on_disc ? "disc" : size_text(installed[at].bytes, sizes,
				sizeof(sizes)));
			if (first + r == chosen)
				screen_shade(row, 0, SHELF_PICTURE_COLUMN - 1, COLOUR_BAR);
		}
		if (first)
			screen_text(SHELF_LIST_TOP, 0, COLOUR_DIM, "^");
		if (first + SHELF_LIST_ROWS < row_count)
			screen_text(SHELF_LIST_TOP + SHELF_LIST_ROWS - 1, 0, COLOUR_DIM, "v");
		/* (the chosen map's own picture, its preview.bin) */
		{
			int at = rows[chosen];
			if (at >= 0)
			{
				struct installed const *e = &installed[at];
				char text[300];
				if (at != picture_of)
				{
					char path[300];
					unsigned char *raw = malloc(LIBRARY_PICTURE_SIZE);
					HANDLE file;
					DWORD got = 0;
					int ok = 0;
					picture_of = at;
					text_print(path, sizeof(path), "%s\\%s\\preview.bin", e->on_disc ? disc_maps : maps, e->folder);
					file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
					if (raw && file != INVALID_HANDLE_VALUE)
						ok = ReadFile(file, raw, LIBRARY_PICTURE_SIZE, &got, NULL) && got == LIBRARY_PICTURE_SIZE &&
							picture_pixels_from(raw);
					if (file != INVALID_HANDLE_VALUE)
						CloseHandle(file);
					if (!ok)
						picture_pixels_none();
					free(raw);
				}
				picture_show();
				screen_text(SHELF_DETAIL_TOP, SHELF_PICTURE_COLUMN, COLOUR_WHITE, "%.35s", e->name);
				text_print(text, sizeof(text), "%s%s%s. %s. %s", e->pack[0] ? "In " : "A map of its own", e->pack,
					e->pack[0] && _stricmp(e->pack, LIBRARY_PACK) ? "" : e->pack[0] ? " (the map library's)" : "",
					size_text(e->bytes, sizes, sizeof(sizes)), !e->order ? "Never played on this Xbox." : "");
				if (e->order)
					text_print(text + strlen(text), sizeof(text) - strlen(text), "Played %lu time%s.", e->plays,
						e->plays == 1 ? "" : "s");
				wrapped(SHELF_DETAIL_TOP + 1, SHELF_PICTURE_COLUMN, SCREEN_COLUMNS - SHELF_PICTURE_COLUMN, 4, COLOUR_GREY,
					text);
			}
		}
		if (marked)
			screen_text(SCREEN_ROWS - 2, 1, COLOUR_RED, "To delete: %d (%s). START: delete them.", marked,
				size_text(marked_bytes, sizes, sizeof(sizes)));
		text_print(line, sizeof(line), "A mark  Y its pack  X sort  LT/RT jump  START delete  B back");
		screen_text(SCREEN_ROWS - 1, SCREEN_COLUMNS - (int)strlen(line), COLOUR_DIM, "%s", line);
		screen_show();
		/* (installer 81: as the shelves: no spinner while browsing, over the picture; START's deleting has it) */
		b = wait_input_then(0);
		if (b == START)
			screen_spinner(1);
		if (b == UP || b == DOWN)
		{
			int step = b == UP ? -1 : 1, n = chosen + step;
			while (n >= 0 && n < row_count && rows[n] < 0)
				n += step;
			if (n >= 0 && n < row_count)
				chosen = n;
		}
		else if (b == PAGE_DOWN)
		{
			for (k = chosen + 1; k < row_count && rows[k] >= 0; k++)
				;
			if (k + 1 < row_count)
				chosen = k + 1;
		}
		else if (b == PAGE_UP)
		{
			for (k = chosen - 1; k >= 0 && rows[k] >= 0; k--)
				;
			for (k = k - 1; k >= 0 && rows[k] >= 0; k--)
				;
			chosen = k + 1;
		}
		else if (b == X)
		{
			keep_sort = (keep_sort + 1) % KEEP_COUNT;
			chosen = first = 0;
			picture_of = -3;
		}
		else if (b == A && rows[chosen] >= 0 && installed[rows[chosen]].on_disc)
			page("Manage Installed Maps", "That map is on the disc: it can't be deleted. Maps you add go on the hard drive, "
				"and those can.");
		else if (b == A && rows[chosen] >= 0)
			installed[rows[chosen]].marked = !installed[rows[chosen]].marked;
		else if (b == Y && rows[chosen] >= 0 && installed[rows[chosen]].pack[0])
		{
			char const *pack = installed[rows[chosen]].pack;
			int all = 1;
			for (k = 0; k < installed_count; k++)
				if (!_stricmp(installed[k].pack, pack) && !installed[k].marked && !installed[k].on_disc)
					all = 0;
			for (k = 0; k < installed_count; k++)
				if (!_stricmp(installed[k].pack, pack) && !installed[k].on_disc)
					installed[k].marked = !all;
		}
		else if (b == START && marked)
		{
			struct menu_item sure[2] = {{"Delete them", NULL, 0}, {"Back", NULL, 0}};
			char text[300];
			text_print(text, sizeof(text), "%d maps (%s) come off this Xbox: their folders are deleted. Maps from the map "
				"library can be downloaded again; others can't be got back here.", marked,
				size_text(marked_bytes, sizes, sizeof(sizes)));
			if (menu("Manage Installed Maps", text, sure, 2, 1) == 0)
			{
				player_heading("Manage Installed Maps");
				screen_text(MENU_TOP, 1, COLOUR_GREY, "Deleting...");
				screen_show();
				installed_delete(added_root(h));
				rescan = 1;
			}
		}
		else if (b == B)
		{
			free(rows);
			return;
		}
	}
}

/* Halo 1 Unlimited as installed: the last install that worked (installer_last.txt), else the first found; NULL: none */
static struct halo *player_install(void)
{
	int i;
	if (game_disc)
		return game_disc_halo();         /* (installer 89: the disc in the drive is the game) */
	for (i = 0; i < halo_count; i++)
		if (is_last_install(&halos[i]) && halos[i].state == INSTALLED && !halos[i].unfinished)
			return &halos[i];
	for (i = 0; i < halo_count; i++)
		if (halos[i].state == INSTALLED && !halos[i].unfinished)
			return &halos[i];
	return NULL;
}

/* "F:\Games\Halo" as a player reads it: "Halo on F: (Games\Halo)" */
static void place_name(char const *path, char *out, int size)
{
	char const *last = strrchr(path, '\\');
	text_print(out, size, "%s on %c: (%s)", last ? last + 1 : path, path[0], path[1] && path[2] ? path + 3 : path);
}

static void what_is_it(void)
{
	page("What is Halo 1 Unlimited?",
		"Halo 1 Unlimited is Halo: Combat Evolved for your Xbox, made from your own copy of Halo, with more to play:\n\n"
		"- 16-player games over system link and online, with bots\n"
		"- thousands of community maps, and map packs you already have\n"
		"- the campaign in split-screen co-op, and custom campaigns\n\n"
		"It's built from the Halo on your hard drive, which keeps working as it was. Nothing of Halo's is "
		"downloaded: only Halo 1 Unlimited's own parts.");
}

/* ---- the player's install: Halo 1 Unlimited in a folder of its own (own_install), built from their Halo, which isn't
changed: its XBE, ui.map and intro movie copied, the maps built (stockmaps_build: the small maps, stock.shared and its
tables; the levels' small maps only with the campaign), then the game's XBE made there as an install makes it
(install). BUILDING_MARK is in the folder until it's done: a folder with it is unfinished, never played or built from,
and is emptied when it's installed again ---- */

static int copy_file(char const *from, char const *to)
{
	HANDLE in = CreateFileA(from, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL), out;
	unsigned char *buffer;
	DWORD got, put;
	int failed = 0;
	if (in == INVALID_HANDLE_VALUE)
		return 1;
	out = create(to);
	buffer = malloc(1024 * 1024);
	if (out == INVALID_HANDLE_VALUE || !buffer)
		failed = 1;
	while (!failed && ReadFile(in, buffer, 1024 * 1024, &got, NULL) && got)
		failed = !WriteFile(out, buffer, got, &put, NULL) || put != got;
	CloseHandle(in);
	free(buffer);
	if (out != INVALID_HANDLE_VALUE && !finish(out))
		failed = 1;
	if (failed)
		DeleteFileA(to);
	return failed;
}

static int write_file(char const *path, unsigned char const *data, unsigned long size)
{
	HANDLE file = create(path);
	DWORD put;
	int failed = file == INVALID_HANDLE_VALUE || !WriteFile(file, data, size, &put, NULL) || put != size;
	if (file != INVALID_HANDLE_VALUE && !finish(file))
		failed = 1;
	return failed;
}

/* the files in folder matching pattern ("*.map") deleted */
static void delete_matching_files(char const *folder, char const *pattern)
{
	WIN32_FIND_DATAA found;
	char path[260];
	HANDLE find;
	text_print(path, sizeof(path), "%s\\%s", folder, pattern);
	if ((find = FindFirstFileA(path, &found)) == INVALID_HANDLE_VALUE)
		return;
	do
	{
		if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			continue;
		text_print(path, sizeof(path), "%s\\%s", folder, found.cFileName);
		SetFileAttributesA(path, FILE_ATTRIBUTE_NORMAL);
		DeleteFileA(path);
	} while (FindNextFileA(find, &found));
	FindClose(find);
}

static unsigned long long size_of(char const *path)
{
	WIN32_FILE_ATTRIBUTE_DATA data;
	if (!GetFileAttributesExA(path, GetFileExInfoStandard, &data))
		return 0;
	return (unsigned long long)data.nFileSizeHigh << 32 | data.nFileSizeLow;
}

static unsigned long long drive_free(char drive)
{
	ULARGE_INTEGER available, total, free_total;
	char root[4] = {drive, ':', '\\', 0};
	return GetDiskFreeSpaceExA(root, &available, &total, &free_total) ? available.QuadPart : 0;
}

/* the movies it takes (intro, and the credits with the campaign: the attract ones are the Showcase's now; Halo plays on
without any): what pattern, in bink\ */
static int movie_wanted(char const *name, int campaign)
{
	return !_strnicmp(name, "intro", 5) || (campaign && !_strnicmp(name, "credits", 7));
}

static unsigned long long movies_size(char const *halo, int campaign)
{
	WIN32_FIND_DATAA found;
	char pattern[240];
	HANDLE find;
	unsigned long long n = 0;
	text_print(pattern, sizeof(pattern), "%s\\bink\\*.bik", halo);
	if ((find = FindFirstFileA(pattern, &found)) == INVALID_HANDLE_VALUE)
		return 0;
	do
		if (movie_wanted(found.cFileName, campaign))
			n += found.nFileSizeLow;
	while (FindNextFileA(find, &found));
	FindClose(find);
	return n;
}

static void movies_copy(char const *halo, char const *folder, int campaign)
{
	WIN32_FIND_DATAA found;
	char pattern[240], from[240], to[240];
	HANDLE find;
	text_print(pattern, sizeof(pattern), "%s\\bink\\*.bik", halo);
	if ((find = FindFirstFileA(pattern, &found)) == INVALID_HANDLE_VALUE)
		return;
	text_print(to, sizeof(to), "%s\\bink", folder);
	CreateDirectoryA(to, NULL);
	do
	{
		if (!movie_wanted(found.cFileName, campaign))
			continue;
		text_print(from, sizeof(from), "%s\\bink\\%s", halo, found.cFileName);
		text_print(to, sizeof(to), "%s\\bink\\%s", folder, found.cFileName);
		if (copy_file(from, to))
			say_in(COLOUR_YELLOW, "The movie %s couldn't be copied: Halo plays on without it.", found.cFileName);
	} while (FindNextFileA(find, &found));
	FindClose(find);
}

/* what the install takes on the drive */
static unsigned long long own_need(struct halo const *source, int campaign)
{
	char path[240];
	text_print(path, sizeof(path), "%s\\maps\\ui.map", source->path);
	return stockmaps_build_need(campaign) + size_of(path) + movies_size(source->path, campaign) +
		(source->retail ? 2ull * source->retail->build_size : 16ull << 20) + (16ull << 20);
}

/* where on drive it goes: <drive>:\Games\Halo 1 Unlimited when the drive has a Games folder; else beside the Halo it's
built from, in the same folders on this drive (Llama, 2026-11-26: a Halo in F:\HaloCE\Halo1Retail -> F:\HaloCE\Halo 1
Unlimited, on G: G:\HaloCE\Halo 1 Unlimited; a Halo in a root folder, F:\Halo -> F:\Halo 1 Unlimited); a folder of
that name that isn't Halo 1 Unlimited's: "Halo 1 Unlimited 2", and so on */
static void own_folder_on(char drive, char const *source, char *out, int size)
{
	char base[200], mark[260], xbe[260];
	char const *slash;
	int n;
	text_print(base, sizeof(base), "%c:\\Games", drive);
	if (GetFileAttributesA(base) == INVALID_FILE_ATTRIBUTES)
	{
		/* (the folders the Halo is in, below its drive, its own name left off: "F:\HaloCE\Halo1Retail" -> "\HaloCE"; a
		disc image's folder's: "F:\HaloCE\Halo\Halo.iso" -> "\HaloCE") */
		char folder[200];
		text_print(folder, sizeof(folder), "%s", source ? source : "");
		if (xiso_is_image(folder) && strrchr(folder, '\\'))
			*strrchr(folder, '\\') = 0;
		source = folder;
		slash = source[0] && source[1] == ':' ? strrchr(source, '\\') : NULL;
		if (slash && slash > source + 2)
			text_print(base, sizeof(base), "%c:%.*s", drive, (int)(slash - (source + 2)), source + 2);
		else
			text_print(base, sizeof(base), "%c:", drive);
	}
	for (n = 1; n < 10; n++)
	{
		if (n == 1)
			text_print(out, size, "%s\\Halo 1 Unlimited", base);
		else
			text_print(out, size, "%s\\Halo 1 Unlimited %d", base, n);
		text_print(mark, sizeof(mark), "%s\\" BUILDING_MARK, out);
		text_print(xbe, sizeof(xbe), "%s\\default.xbe", out);
		if (GetFileAttributesA(out) == INVALID_FILE_ATTRIBUTES || GetFileAttributesA(mark) != INVALID_FILE_ATTRIBUTES ||
			GetFileAttributesA(xbe) == INVALID_FILE_ATTRIBUTES)
			return;
	}
}

/* ---- installer 88: installed in place ----

The installer's own folder (the zip's "Halo 1 Unlimited" folder, copied where the player keeps games) becomes the game:
one folder, one dashboard entry, the installer inside it (updater\, a whole installer: OPTIONS > INSTALLER). Testers
were lost between an Applications folder and the Games folder the install made (Llama, 2026-12-11). The running XBE
can't replace itself, so it hands over: its copy, package and settings into <folder>\updater, a note there
(install_here.txt: the Halo, the campaign), then that copy is started (in_place_main), which builds into the folder
above it. The folder's default.xbe stays this installer till the game's takes its place (a power cut leaves it
startable); a build that fails takes away only what it made (in_place_clear). */

#define HERE_NOTE "install_here.txt"
static char here_folder[200];   /* (this installer's folder when Halo 1 Unlimited can be built in it; "" when not) */
static int in_place;            /* (own_install: building in that folder, from its updater copy) */

/* E:'s, F:'s or G:'s path as a device's ("E:\Halo 1 Unlimited" -> "\Device\Harddisk0\Partition1\Halo 1 Unlimited") */
static int device_of(char const *path, char *device, int size)
{
	int i;
	for (i = 0; i < 3; i++)
	{
		if ((path[0] == partitions[i][0] || path[0] == partitions[i][0] + 32) && path[1] == ':')
		{
			text_print(device, size, "\\Device\\Harddisk0\\%s%s", partitions[i] + 3, path + 2);
			return 1;
		}
	}
	return 0;
}

/* here_folder: this installer's folder, on E:, F: or G: (not a drive's root, not a disc, not an install's updater
folder), when it isn't a Halo's (no maps\ui.map, no default_retail.xbe; an in-place build cut short is) */
static void here_look(void)
{
	char own[260], path[220], probe[260], *slash;
	here_folder[0] = 0;
	own_image(own, sizeof(own));
	if (!from_device(own, path, sizeof(path)) || (slash = strrchr(path, '\\')) == NULL)
		return;
	*slash = 0;
	if (!strchr("EFGefg", path[0]) || path[1] != ':' || strlen(path) < 4 ||
		!_stricmp(strrchr(path, '\\') + 1, UPDATER_FOLDER))
		return;
	text_print(probe, sizeof(probe), "%s\\" BUILDING_MARK, path);
	if (!exists(probe))
	{
		text_print(probe, sizeof(probe), "%s\\default_retail.xbe", path);
		if (exists(probe))
			return;
		text_print(probe, sizeof(probe), "%s\\maps\\ui.map", path);
		if (exists(probe))
			return;
	}
	text_print(here_folder, sizeof(here_folder), "%s", path);
}

/* what an in-place build made, taken away (the installer's own files and updater\ stay) */
static void in_place_clear(char const *folder)
{
	static char const *const made[] = {"default_retail.xbe", "default.xbe.new", "opence_release.txt",
		"opence_showcase.txt", "opence_bots.txt", BUILDING_MARK};
	static char const *const trees[] = {"maps", "bink"};
	char path[260];
	int k;
	for (k = 0; k < 2; k++)
	{
		text_print(path, sizeof(path), "%s\\%s", folder, trees[k]);
		delete_tree(path, 0);
		RemoveDirectoryA(path);
	}
	for (k = 0; k < (int)(sizeof(made) / sizeof(made[0])); k++)
	{
		text_print(path, sizeof(path), "%s\\%s", folder, made[k]);
		DeleteFileA(path);
	}
}

/* after an in-place build: the installer's files the folder needn't keep (its copy and package are in updater\; the
log, README and notices stay) */
static void in_place_tidy(char const *folder)
{
	static char const *const gone[] = {"opence.oxpk", "opence_old.oxpk", "opence_download.oxpk", "installer_old.xbe",
		"scan_cache.bin", "installer_last.txt", "installer_settings.txt", "update_continue.txt"};
	char path[260], copy[260];
	int k;
	for (k = 0; k < (int)(sizeof(gone) / sizeof(gone[0])); k++)
	{
		text_print(path, sizeof(path), "%s\\%s", folder, gone[k]);
		DeleteFileA(path);
	}
	/* (the installer install() set aside as default_old.xbe: the same as updater\default.xbe) */
	text_print(path, sizeof(path), "%s\\default_old.xbe", folder);
	text_print(copy, sizeof(copy), "%s\\" UPDATER_FOLDER "\\default.xbe", folder);
	if (exists(path) && size_of(path) == size_of(copy))
		DeleteFileA(path);
	log_file("in place: the installer's leftovers tidied (it's in updater\\)");
}

/* the hand-over: this installer's copy, package and settings into here_folder\updater, the note, then that copy
started. Returns only when it couldn't be */
static int in_place_handoff(struct halo *source, int campaign)
{
	static char const *const settings[] = {"developer.ini", "update_url.txt", "installer_settings.txt"};
	char updater[240], from[260], to[300], device[300], note[400], own[260];
	int k;
	text_print(updater, sizeof(updater), "%s\\" UPDATER_FOLDER, here_folder);
	CreateDirectoryA(updater, NULL);
	own_image(own, sizeof(own));
	text_print(to, sizeof(to), "%s\\default.xbe", updater);
	if (!from_device(own, from, sizeof(from)) || copy_file(from, to))
		goto failed;
	text_print(to, sizeof(to), "%s\\opence.oxpk", updater);
	if (copy_file(PACKAGE_PATH, to))
		goto failed;
	for (k = 0; k < (int)(sizeof(settings) / sizeof(settings[0])); k++)
	{
		if (!exists(own_path(settings[k])))
			continue;
		text_print(to, sizeof(to), "%s\\%s", updater, settings[k]);
		copy_file(own_path(settings[k]), to);
	}
	text_print(note, sizeof(note), "source %s\r\ncampaign %d\r\n", source->path, campaign);
	text_print(to, sizeof(to), "%s\\" HERE_NOTE, updater);
	if (write_checked(to, (unsigned char const *)note, (unsigned long)strlen(note)))
		goto failed;
	flush_drive(here_folder);
	text_print(to, sizeof(to), "%s\\default.xbe", updater);
	if (!device_of(to, device, sizeof(device)))
		goto failed;
	text_print(note, sizeof(note), "in place: building in %s from %s (campaign %d): handing over to %s", here_folder,
		source->path, campaign, device);
	log_file(note);
	launch(device);                    /* (returns only when it couldn't start it) */
	return 1;
failed:
	text_print(note, sizeof(note), "Couldn't write in %s. Is the drive full?", updater);
	page("Install Halo 1 Unlimited", note);
	return 1;
}

static int install_and_done(struct halo *source, char const *folder, int campaign);
static int buildable(struct halo *h);

/* the updater copy started by the hand-over: the build, into the folder above it */
static void in_place_main(void)
{
	char own[260], folder[220], source[200] = "", text[400], *slash, *at;
	unsigned long size;
	unsigned char *note = read_whole(own_path(HERE_NOTE), &size);
	int campaign = 1, i;
	struct halo *h = NULL;
	DeleteFileA(own_path(HERE_NOTE));    /* (once: a build cut short is started again from the folder's installer) */
	flush_drive(own_path(HERE_NOTE));
	if (note)
	{
		note = realloc(note, size + 1);
		note[size] = 0;
		if ((at = strstr((char *)note, "source ")) != NULL)
		{
			text_print(source, sizeof(source), "%s", at + 7);
			source[strcspn(source, "\r\n")] = 0;
		}
		if ((at = strstr((char *)note, "campaign ")) != NULL)
			campaign = atoi(at + 9) != 0;
		free(note);
	}
	own_image(own, sizeof(own));
	if (!source[0] || !from_device(own, folder, sizeof(folder)))
		return;
	for (i = 0; i < 2 && (slash = strrchr(folder, '\\')) != NULL; i++)
		*slash = 0;                      /* ("...\Halo 1 Unlimited\updater\default.xbe" -> "...\Halo 1 Unlimited") */
	text_print(text, sizeof(text), "in place: building in %s from %s (campaign %d)", folder, source, campaign);
	log_file(text);
	add_halo(source);
	for (i = 0; i < halo_count; i++)
		if (!_stricmp(halos[i].path, source))
			h = &halos[i];
	if (!h || !buildable(h))
	{
		text_print(text, sizeof(text), "The Halo to build from (%s) can't be read now. Start Halo 1 Unlimited's folder "
			"again to try again.", source);
		page("Install Halo 1 Unlimited", text);
		return;
	}
	in_place = 1;
	install_and_done(h, folder, campaign);
	in_place = 0;
}

/* the build: 0 when Halo 1 Unlimited is in folder */
static int own_install(struct halo *source, char const *folder, int campaign)
{
	char path[260], to[260], error[256];
	unsigned long spun;
	int failed, i;
	struct halo *h = NULL;
	/* (an unfinished one: emptied) */
	text_print(path, sizeof(path), "%s\\" BUILDING_MARK, folder);
	if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES)
	{
		if (in_place)
			in_place_clear(folder);      /* (installer 88: only what an earlier build made; never the installer's own) */
		else
			delete_tree(folder, 0);
	}
	/* (the folders above it too, when they aren't there: own_folder_on's G:\HaloCE for a Halo in F:\HaloCE\...) */
	for (i = 3; folder[i]; i++)
	{
		if (folder[i] == '\\')
		{
			text_print(to, sizeof(to), "%.*s", i, folder);
			CreateDirectoryA(to, NULL);
		}
	}
	CreateDirectoryA(folder, NULL);
	text_print(to, sizeof(to), "%s\\maps", folder);
	CreateDirectoryA(to, NULL);
	if (write_file(path, (unsigned char const *)"Halo 1 Unlimited is being built here.\r\n", 39))
	{
		say_in(COLOUR_RED, "Couldn't write in %s. Is the drive full, or failing?", folder);
		return 1;
	}
	step("Copying Halo's game and menus...");
	text_print(path, sizeof(path), "%s\\default.xbe", source->path);
	/* (in place: the folder's default.xbe stays the installer, which a power cut leaves startable, till the game's
	takes its place: install() makes it from default_retail.xbe and keeps the installer's as default_old.xbe) */
	text_print(to, sizeof(to), in_place ? "%s\\default_retail.xbe" : "%s\\default.xbe", folder);
	failed = copy_file(path, to);
	text_print(path, sizeof(path), "%s\\maps\\ui.map", source->path);
	text_print(to, sizeof(to), "%s\\maps\\ui.map", folder);
	if (!failed)
		failed = copy_file(path, to);
	if (failed)
	{
		say_in(COLOUR_RED, "Couldn't copy Halo's files from %s. Is the drive full?", source->path);
		goto stop;
	}
	movies_copy(source->path, folder, campaign);
	/* the maps */
	step("Building the maps (about 5 minutes)...");
	receipt_later_total = campaign ? 0 : RECEIPT_STOCK_MP;
	stockmaps_flush_drive = flush_drive;
	stockmaps_log = log_file;
	package_free(&package);
	log_memory();
	spun = screen_spinner_busy_ms();
	failed = stockmaps_build(source->path, folder, campaign, stock_maps_say, error);
	log_spinner(spun);
	package_read();
	if (failed)
	{
		say_in(COLOUR_RED, "%s", error);
		goto stop;
	}
	/* the game */
	add_halo(folder);
	for (i = 0; i < halo_count; i++)
		if (!_stricmp(halos[i].path, folder))
			h = &halos[i];
	if (h)
		step("Making the game...");
	if (!h || install(h))
	{
		if (!h)
			say_in(COLOUR_RED, "The copied Halo in %s doesn't read as one.", folder);
		goto stop;
	}
	text_print(path, sizeof(path), "%s\\" BUILDING_MARK, folder);
	DeleteFileA(path);
	if (in_place)
		in_place_tidy(folder);
	flush_drive(folder);
	last_install_write(folder);
	return 0;
stop:
	if (in_place)
	{
		/* (what was built goes; the installer, and its copy in updater\, stay) */
		in_place_clear(folder);
		flush_drive(folder);
		return 1;
	}
	/* (what was built goes: the room's given back, and their Halo is as it was) */
	delete_tree(folder, 0);
	RemoveDirectoryA(folder);
	flush_drive(folder);
	return 1;
}

/* the room their Halo's game, maps and movies take (what remove_original deletes) */
static unsigned long long original_size(struct halo const *source)
{
	static char const *const patterns[] = {"maps\\*.map", "bink\\*.bik", "default.xbe"};
	WIN32_FIND_DATAA found;
	char path[260];
	HANDLE find;
	unsigned long long n = 0;
	int k;
	for (k = 0; k < 3; k++)
	{
		text_print(path, sizeof(path), "%s\\%s", source->path, patterns[k]);
		if ((find = FindFirstFileA(path, &found)) == INVALID_HANDLE_VALUE)
			continue;
		do
			n += found.nFileSizeLow;
		while (FindNextFileA(find, &found));
		FindClose(find);
	}
	return n;
}

/* their Halo, as Halo 1 Unlimited was built from it: deleted (its XBE, maps and movies; anything else in it stays) */
static void remove_original(struct halo *source)
{
	static char const *const parts[] = {"maps", "bink"};
	char path[260];
	int k;
	for (k = 0; k < 2; k++)
	{
		text_print(path, sizeof(path), "%s\\%s", source->path, parts[k]);
		delete_matching_files(path, k ? "*.bik" : "*.map");
		RemoveDirectoryA(path);
	}
	text_print(path, sizeof(path), "%s\\default.xbe", source->path);
	DeleteFileA(path);
	RemoveDirectoryA(source->path);
	flush_drive(source->path);
}

/* a Halo it can be built from: a retail Halo with all 23 of Halo's maps as they came */
static int buildable(struct halo *h)
{
	if (!ready(h) || h->state != RETAIL || h->unfinished)
		return 0;
	stockmaps_examine(h->path, &h->stock);
	return h->stock.retail_sized == STOCK_MAPS && !h->stock.small;
}

static void player_map_packs(void);
static int packs_look(char *stock, int size);
static unsigned long packs_saving(void);

/* room on a drive as people read it: "686 GB", "795 MB" (two at a time) */
static char const *space_text(unsigned long long bytes)
{
	static char text[2][24];
	static int next;
	char *t = text[next++ & 1];
	unsigned long mb = (unsigned long)(bytes >> 20);
	if (mb >= 10240)
		text_print(t, sizeof(text[0]), "%lu GB", mb / 1024);
	else
		text_print(t, sizeof(text[0]), "%lu MB", mb);
	return t;
}

static int player_install_flow(void)
{
	struct menu_item items[MENU_MOST];
	struct halo *choice[MENU_MOST];
	char line[160], folder[200], source_path[160];
	int n = 0, i, k, campaign = 1, d, drive = -1, stage = 0;
	static char const drives[3] = {'F', 'G', 'E'};   /* (E: last: it's the console's smallest) */
	/* (installer 88: HERE, this installer's own folder, built in place: the first choice when it can be) */
	enum { HERE = 3 };
#define DRIVE_LETTER(d) ((d) == HERE ? here_folder[0] : drives[d])
	for (i = 0; i < halo_count && n < MENU_MOST; i++)
	{
		if (!ready(&halos[i]) || halos[i].state != RETAIL || halos[i].unfinished)
			continue;
		place_name(halos[i].path, items[n].text, sizeof(items[n].text));
		items[n].disabled = !buildable(&halos[i]);
		items[n].about = items[n].disabled ? "Some of this Halo's maps are missing or changed: Halo 1 Unlimited needs all "
			"of Halo's maps to build from. Copy Halo from its disc again." :
			"Halo 1 Unlimited is built from this Halo. This Halo isn't changed: it plays as it always has.";
		choice[n++] = &halos[i];
	}
	if (!n)
	{
		/* (installer 83: the Halo folders it found but can't build from, named: a modified XBE, or a disc image's
		launcher) */
		char text[900];
		size_t used;
		int shown = 0;
		text_print(text, sizeof(text), "No copy of Halo that Halo 1 Unlimited can be built from was found on your Xbox's "
			"hard drive.\n\n");
		for (i = 0; i < halo_count && shown < 3; i++)
		{
			if (halos[i].state != UNKNOWN && halos[i].state != OTHER)
				continue;
			used = strlen(text);
			text_print(text + used, sizeof(text) - used, "%s  %s\n", shown++ ? "" : "Found, but not a retail Halo:\n",
				halos[i].path);
		}
		used = strlen(text);
		text_print(text + used, sizeof(text) - used, "%sCopy Halo from its disc to E:, F: or G: (in a folder of its own, "
			"or in a Games folder), then start this installer again.",
			shown ? "(a changed default.xbe, or a launcher for a disc image)\n\n" : "");
		page("Install Halo 1 Unlimited", text);
		return 1;
	}
	/* one question at a time, each answer locked in (in grey) as the next is asked; B goes back a step: the Halo, the
	drive, the campaign, then Start */
	for (k = 0; k < n && items[k].disabled; k++)
		;
	if (k >= n)
		k = 0;
	for (;;)
	{
		unsigned long long with, without;
		char intro[240], drive_line[80], campaign_line[80];
		char const *lines[3];
		struct menu_item go[4];
		int r, count = 0, map[4];
		if (stage == 0)
		{
			r = menu("Choose your Halo", "Halo 1 Unlimited is built from a copy of Halo on your hard drive.", items, n, k);
			if (r == -2)
				continue;
			if (r < 0)
				return 1;
			k = r;
			text_print(source_path, sizeof(source_path), "%s", choice[k]->path);
			drive = -1;
			stage = 1;
			continue;
		}
		with = own_need(choice[k], 1);
		without = own_need(choice[k], 0);
		place_name(source_path, line, sizeof(line));
		text_print(intro, sizeof(intro), "Halo 1 Unlimited will be built from %s.", line);
		if (drive < 0)
		{
			/* (the one picked first: here, when it can be; else the first with room for it all, F: and G: before E:) */
			here_look();
			if (here_folder[0] && drive_free(here_folder[0]) >= without)
				drive = HERE;
			for (d = 0; d < 3 && drive < 0; d++)
				if (drive_free(drives[d]) >= with)
					drive = d;
			for (d = 0; d < 3 && drive < 0; d++)
				if (drive_free(drives[d]) >= without)
					drive = d;
			campaign = drive >= 0 && drive_free(DRIVE_LETTER(drive)) >= with;
		}
		if (drive == HERE)
			text_print(drive_line, sizeof(drive_line), "Install to: here (%s free)", space_text(drive_free(here_folder[0])));
		else if (drive >= 0)
			text_print(drive_line, sizeof(drive_line), "Install to: %c: (%s free)", drives[drive],
				space_text(drive_free(drives[drive])));
		text_print(campaign_line, sizeof(campaign_line), campaign ? "Campaign: Included (+%s)" :
			"Campaign: Not included (saves %s)", space_text(with - without));
		if (stage == 1)
		{
			/* the drive: here first (installer 88), then E:, F: and G: as they're there */
			static char const order[3] = {'E', 'F', 'G'};
			int chosen = 0, dd;
			if (here_folder[0])
			{
				static char here_about[300];
				text_print(go[count].text, sizeof(go[count].text), "Here, in this folder (%s free)",
					space_text(drive_free(here_folder[0])));
				go[count].disabled = drive_free(here_folder[0]) < without;
				text_print(here_about, sizeof(here_about), go[count].disabled ? "There isn't room for Halo 1 Unlimited on "
					"this drive." : "Halo 1 Unlimited is built into this folder (%s): from then on, starting it starts the "
					"game, and its installer is in Options.", here_folder);
				go[count].about = here_about;
				if (drive == HERE)
					chosen = count;
				map[count++] = HERE;
			}
			for (dd = 0; dd < 3; dd++)
			{
				int at;
				ULARGE_INTEGER available, total, free_total;
				char root[4] = {order[dd], ':', '\\', 0};
				if (!GetDiskFreeSpaceExA(root, &available, &total, &free_total))
					continue;
				for (at = 0; at < 3 && drives[at] != order[dd]; at++)
					;
				text_print(go[count].text, sizeof(go[count].text), "%c: (%s free)", order[dd],
					space_text(available.QuadPart));
				go[count].disabled = available.QuadPart < without;
				go[count].about = go[count].disabled ? "There isn't room for Halo 1 Unlimited on this drive." :
					"Halo 1 Unlimited goes in a folder of its own on this drive.";
				if (at == drive)
					chosen = count;
				map[count++] = at;
			}
			if (!count)
			{
				page("Install Halo 1 Unlimited", "No drive was found to install to.");
				return 1;
			}
			lines[0] = "Install to:";
			r = menu_steps("Install Halo 1 Unlimited", intro, lines, 1, 0, go, count, chosen);
			if (r == -2)
				continue;
			if (r < 0)
			{
				stage = 0;
				continue;
			}
			drive = map[r];
			if (drive_free(DRIVE_LETTER(drive)) < with)
				campaign = 0;
			stage = 2;
			continue;
		}
		if (stage == 2)
		{
			char question[80];
			int room = drive_free(DRIVE_LETTER(drive)) >= with;
			text_print(question, sizeof(question), "Campaign: Included? (+%s)", space_text(with - without));
			text_print(go[0].text, sizeof(go[0].text), "Yes");
			go[0].about = room ? "Halo's campaign is installed too." :
				"There isn't room on this drive for the campaign too: leave it out, or go back and pick another drive.";
			go[0].disabled = !room;
			text_print(go[1].text, sizeof(go[1].text), "No");
			go[1].about = "Only multiplayer: Halo's campaign can't be played in Halo 1 Unlimited.";
			go[1].disabled = 0;
			lines[0] = drive_line;
			lines[1] = question;
			r = menu_steps("Install Halo 1 Unlimited", intro, lines, 2, 1, go, 2, campaign && room ? 0 : 1);
			if (r == -2)
				continue;
			if (r < 0)
			{
				stage = 1;
				continue;
			}
			campaign = r == 0;
			stage = 3;
			continue;
		}
		/* Start */
		{
			static char summary[300];
			unsigned long long need = campaign ? with : without;
			if (drive == HERE)
				text_print(folder, sizeof(folder), "%s", here_folder);
			else
				own_folder_on(drives[drive], choice[k]->path, folder, sizeof(folder));
			text_print(go[0].text, sizeof(go[0].text), "Start install (about 6 minutes, needs %s)", space_text(need));
			text_print(summary, sizeof(summary), drive == HERE ? "Builds Halo 1 Unlimited here, in %s: this folder "
				"becomes the game. It will use %s." : "Installs Halo 1 Unlimited to %s. It will use %s.", folder,
				space_text(need));
			go[0].about = summary;
			go[0].disabled = drive_free(DRIVE_LETTER(drive)) < need;
			lines[0] = drive_line;
			lines[1] = campaign_line;
			r = menu_steps("Install Halo 1 Unlimited", intro, lines, 2, 2, go, 1, 0);
			if (r == -2)
				continue;
			if (r < 0)
			{
				stage = 2;
				continue;
			}
			break;
		}
	}
	if (drive == HERE)
		return in_place_handoff(choice[k], campaign);   /* (returns only when the hand-over couldn't happen) */
#undef DRIVE_LETTER
	own_folder_on(drives[drive], choice[k]->path, folder, sizeof(folder));
	return install_and_done(choice[k], folder, campaign);
}

/* the build, then the done screen (Play now, Remove your original Halo, map packs); the build in place (installer
88) too */
static int install_and_done(struct halo *source, char const *folder, int campaign)
{
	char source_path[160];
	int failed, i, k;
	text_print(source_path, sizeof(source_path), "%s", source->path);
	task_begin("Installing Halo 1 Unlimited", "Building Halo 1 Unlimited from your Halo...");
	failed = own_install(source, folder, campaign);
	task_end();
	halo_changed(folder, 1);
	if (failed)
	{
		task_wait();
		return 1;
	}
	for (;;)
	{
		struct menu_item done[4];
		enum { DONE_PLAY, DONE_REMOVE, DONE_PACKS, DONE_BACK };
		int actions[4], count = 0, packs = 0;
		struct halo *h1u = player_install(), *original = NULL;
		static char about[300];
		for (i = 0; i < halo_count; i++)
		{
			if (!_stricmp(halos[i].path, source_path))
				original = &halos[i];
			else if (can_import(&halos[i]) && !halos[i].unfinished)
				packs++;
		}
		text_print(done[count].text, sizeof(done[count].text), "Play now");
		done[count].about = NULL;
		done[count].disabled = 0;
		actions[count++] = DONE_PLAY;
		if (original && !original->iso)   /* (a disc image is the player's own to keep or delete) */
		{
			text_print(done[count].text, sizeof(done[count].text), "Remove your original Halo");
			text_print(about, sizeof(about), "Frees about %lu MB. Halo 1 Unlimited can rebuild it exactly any time "
				"(More..., Rebuild original Halo).%s", (unsigned long)(original_size(original) >> 20), campaign ? "" :
				" Its campaign can't be: it wasn't installed.");
			done[count].about = about;
			done[count].disabled = 0;
			actions[count++] = DONE_REMOVE;
		}
		if (packs)
		{
			text_print(done[count].text, sizeof(done[count].text), "We found %d map pack%s on your Xbox: set %s up",
				packs, packs == 1 ? "" : "s", packs == 1 ? "it" : "them");
			static char packs_about[400];
			char stock[200], saving[32];
			unsigned long saved = packs_look(stock, sizeof(stock)) ? packs_saving() : 0;
			if (saved >= 1000)
				text_print(saving, sizeof(saving), "%lu.%lu GB", saved / 1024, saved % 1024 * 10 / 1024);
			else
				text_print(saving, sizeof(saving), "%lu MB", saved);
			text_print(packs_about, sizeof(packs_about), "Consolidate them: they're shrunk to fit in Halo 1 Unlimited and "
				"use a lot less space%s%s%s. Or link them to Halo 1 Unlimited and leave your map packs as they are. "
				"Either way, you can play them online in Halo 1 Unlimited.", saved ? " (around " : "",
				saved ? saving : "", saved ? " less, once you delete the originals" : "");
			done[count].about = packs_about;
			done[count].disabled = 0;
			actions[count++] = DONE_PACKS;
		}
		text_print(done[count].text, sizeof(done[count].text), "Back to the menu");
		done[count].about = NULL;
		done[count].disabled = 0;
		actions[count++] = DONE_BACK;
		k = menu("Halo 1 Unlimited is installed", "Everything's ready.", done, count, 0);
		if (k < 0 || actions[k] == DONE_BACK)
			return 0;
		if (actions[k] == DONE_PLAY && h1u)
			launch_halo(h1u);
		if (actions[k] == DONE_PACKS)
		{
			player_map_packs();
			continue;
		}
		if (actions[k] != DONE_REMOVE)
			return 0;
		{
			struct menu_item sure[2] = {{"Remove it", NULL, 0}, {"Keep it", NULL, 0}};
			if (menu("Remove your original Halo?", campaign ? "Its game, maps and movies are deleted. Halo 1 Unlimited "
				"can rebuild it exactly any time." : "Its game, maps and movies are deleted. Halo 1 Unlimited can rebuild "
				"its multiplayer maps, but NOT its campaign: the campaign wasn't installed.", sure, 2, 1) != 0)
				continue;
			char gone[160];
			text_print(gone, sizeof(gone), "%s", original->path);
			task_begin("Removing your original Halo", "Deleting its game, maps and movies...");
			remove_original(original);
			task_end();
			halo_changed(gone, 1);
			return 0;
		}
	}
}

/* Update: a newer version online, installed (the game's updater's way: no questions) */
static void player_update(struct halo *h)
{
	int changed;
	if (h->up_to_date)
	{
		task_begin("Checking for updates", "Looking online for a newer Halo 1 Unlimited...");
		auto_mode = 1;
		changed = check_updates();
		if (changed)
			offer_installer_update();      /* (a newer installer: it starts, and Update is offered there) */
		auto_mode = 0;
		if (!changed)
			step("Halo 1 Unlimited is up to date.");
		task_end();
		halo_changed(h->path, 0);        /* (the package beside the installer is newer: is it the one installed?) */
		if (!changed)
		{
			task_wait();
			return;
		}
		h = player_install();
		if (!h)
			return;
		if (h->up_to_date)
		{
			/* (the new package's game is the one installed) */
			check_state = CHECK_NEWEST;
			page("Halo 1 Unlimited is up to date", "Halo 1 Unlimited is the newest version.");
			return;
		}
	}
	/* (the package beside the installer is installed: the online check's answer stands against it) */
	if (check_state == CHECK_NEWER && package_ok && !newer_package(check_release, check_build))
		check_state = CHECK_NEWEST;
	text_print(task_title, sizeof(task_title), "Updating Halo 1 Unlimited");
	task_begin("Updating Halo 1 Unlimited", "Updating Halo 1 Unlimited (about a minute)...");
	if (!install(h))
	{
		step("Done: Halo 1 Unlimited v1.%lu is installed.", package.build);
		offer_stock_maps(h);
	}
	task_end();
	look_again(h);
	task_wait();
}

/* ---- the update asked about first thing: "There's a new update available. Update now?" Yes / No / Always
(installer_settings.txt "update = always": from then on no question) ---- */

static int update_asked;

static int update_always(void)
{
	char line[80];
	FILE *file = fopen(SETTINGS_PATH, "r");
	int always = 0;
	if (!file)
		return 0;
	while (fgets(line, sizeof(line), file))
	{
		char *at = line;
		while (*at == ' ' || *at == '\t')
			at++;
		if (!_strnicmp(at, "update", 6) && strstr(at, "=") && strstr(at, "always"))
			always = 1;
	}
	fclose(file);
	return always;
}

static void update_always_set(void)
{
	static char const text[] = "update = always\r\n";
	write_file(SETTINGS_PATH, (unsigned char const *)text, sizeof(text) - 1);
	flush_own_drive();
	log_file("updates: always");
}

/* Halo 1 Unlimited's game brought up to the package beside the installer (after a download) */
static void update_installed(void)
{
	struct halo *h;
	find_install();                      /* (v1.142: the last install, not the drives looked round) */
	h = player_install();
	check_state = CHECK_NEWEST;
	if (!h || h->up_to_date)
		return;                            /* (nothing installed: Install uses the new package) */
	task_begin("Updating Halo 1 Unlimited", "Updating Halo 1 Unlimited (about a minute)...");
	if (!install(h))
	{
		step("Done: Halo 1 Unlimited v1.%lu is installed.", package.build);
		offer_stock_maps(h);
	}
	task_end();
	look_again(h);
	task_wait();
}

/* the newer package downloaded; the newer installer it carries put in place and started (it goes on with the update:
CONTINUE_PATH); then Halo 1 Unlimited updated */
static void update_go(void)
{
	int changed;
	task_begin("Updating Halo 1 Unlimited", "Updating...");
	auto_mode = 1;
	changed = check_updates();
	if (changed && package_ok && package.installer_version > INSTALLER_VERSION && trusted(signature))
	{
		static char const text[] = "update\r\n";
		write_file(CONTINUE_PATH, (unsigned char const *)text, sizeof(text) - 1);
		flush_own_drive();
		offer_installer_update();          /* (the new installer starts: it doesn't come back here) */
		DeleteFileA(CONTINUE_PATH);        /* (it didn't) */
	}
	auto_mode = 0;
	task_end();
	if (!changed)
	{
		task_wait();
		return;
	}
	update_installed();
}

/* a newer version online: asked about (once a run), or with "always" just installed */
static void update_prompt(void)
{
	struct menu_item items[3] = {
		{"Yes", "Updates Halo 1 Unlimited now (a minute or two).", 0},
		{"No", "Not now: the main menu offers it.", 0},
		{"Always", "Yes, and from now on updates are installed without asking.", 0}};
	char intro[160];
	int k;
	update_asked = 1;
	if (!update_always())
	{
		text_print(intro, sizeof(intro), "There's a new update available (%s). Update now?", check_version());
		fetch_start();                   /* (downloading while it's asked about) */
		k = menu("A new update is available", intro, items, 3, 0);
		if (k == 2)
			update_always_set();
		else if (k != 0)
		{
			fetch_cancel();
			return;
		}
	}
	update_go();
}

/* first thing at the start: online for a newer version (up to 15 s waited for, B skips: a slower answer is asked
about at the main menu), before Halo folders are looked for */
static void startup_update_check(void)
{
	DWORD start = GetTickCount();
	check_start();
	player_heading("Checking for updates");
	screen_text(MENU_TOP, 1, COLOUR_GREY, "Looking online for a newer Halo 1 Unlimited...");
	screen_text(MENU_TOP + 2, 1, COLOUR_DIM, "B: skip");
	screen_show();
	while (check_state == CHECK_RUNNING && GetTickCount() - start < 15000)
	{
		if (poll_input() == B)
			break;
		Sleep(16);
	}
	if (check_state == CHECK_NEWER)
		update_prompt();
}

/* ---- Map Packs: the modded Halos' folders on the drives (the other Halo folders), each one's status and what can be done:
Consolidate (recommended: its maps made small in Halo 1 Unlimited's folder, drawing on stock.shared; the ones map sharing
sends), Link (its maps played where they are), take it out again, and, consolidated, its own folder deleted. Known
packs (packs_known.h) show what consolidating saved and took on a console; others an estimate ---- */

#define MOST_PACKS 64
static struct pack_scan *pack_scans;        /* (MOST_PACKS: the packs found, kept while packs_listed) */
static int pack_count;

static int unshrunk_small(struct pack_scan const *scan, char *missing, int *small);

/* 1 when it's consolidated: its maps' small copies there (a pack's shared file in its folder, or a small copy beside a
map's link: a pack of one map, or whose maps share nothing, has no shared file) */
static int consolidated(struct pack_scan const *scan)
{
	char pattern[240], missing[40];
	WIN32_FIND_DATAA found;
	HANDLE find;
	int small;
	text_print(pattern, sizeof(pattern), "%s\\maps\\%s\\*.shared", packs_storage, scan->key);
	if ((find = FindFirstFileA(pattern, &found)) != INVALID_HANDLE_VALUE)
	{
		FindClose(find);
		return 1;
	}
	unshrunk_small(scan, missing, &small);
	return small > 0;
}

/* an imported map with no small copy beside its link (its name in missing[40]): 0 when every one has one */
static int unshrunk(struct pack_scan const *scan, char *missing)
{
	int small;
	return unshrunk_small(scan, missing, &small);
}

/* (and how many have one: small) */
static int unshrunk_small(struct pack_scan const *scan, char *missing, int *small)
{
	WIN32_FIND_DATAA found, inner;
	char pattern[240], path[260];
	HANDLE find, maps;
	int n = 0;
	missing[0] = 0;
	*small = 0;
	text_print(pattern, sizeof(pattern), "%s\\maps\\%s\\*", packs_storage, scan->key);
	if ((find = FindFirstFileA(pattern, &found)) == INVALID_HANDLE_VALUE)
		return 0;
	do
	{
		if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || found.cFileName[0] == '.')
			continue;
		text_print(path, sizeof(path), "%s\\maps\\%s\\%s\\map.link", packs_storage, scan->key, found.cFileName);
		if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES)
			continue;
		text_print(path, sizeof(path), "%s\\maps\\%s\\%s\\*.map", packs_storage, scan->key, found.cFileName);
		if ((maps = FindFirstFileA(path, &inner)) != INVALID_HANDLE_VALUE)
		{
			FindClose(maps);
			(*small)++;
			continue;
		}
		if (!n++)
			text_print(missing, 40, "%s", found.cFileName);
	} while (FindNextFileA(find, &found));
	FindClose(find);
	return n;
}

/* what consolidating it saves and takes: a known pack's numbers, or an estimate ("about"): a quarter of its size (a
third with a campaign: levels share less), 0.7 s a MB on a console */
static void pack_numbers(struct pack_scan const *scan, unsigned long *after_mb, unsigned long *minutes, int *known)
{
	struct pack_known const *k = packs_known(scan->fingerprint);
	unsigned long mb = (unsigned long)(scan->size >> 20);
	*known = k != NULL;
	*after_mb = k ? k->after_mb : scan->campaign ? mb / 3 : mb / 4;
	*minutes = k && k->seconds ? (k->seconds + 59) / 60 : (mb * 7 / 10 + 59) / 60;
	if (!*minutes)
		*minutes = 1;
}

static void player_pack(struct halo *h, struct pack_scan *scan, char const *stock)
{
	for (;;)
	{
		struct menu_item items[6];
		int actions[6], n = 0, k, imported = scan->multiplayer_imported || scan->campaign_imported, known, is_small;
		unsigned long after, minutes, mb = (unsigned long)(scan->size >> 20);
		char intro[300], stock_index[220], consolidate_about[300], name[64], missing[40], kinds[64];
		enum { PACK_CONSOLIDATE, PACK_LINK, PACK_REMOVE, PACK_DELETE, PACK_BACK };
		text_print(name, sizeof(name), "%s", strrchr(scan->path, '\\') ? strrchr(scan->path, '\\') + 1 : scan->path);
		pack_numbers(scan, &after, &minutes, &known);
		is_small = consolidated(scan);
		text_print(stock_index, sizeof(stock_index), "%s\\stock.index", stock);
		if (scan->multiplayer)
			text_print(kinds, sizeof(kinds), "%d multiplayer map%s%s", scan->multiplayer, scan->multiplayer == 1 ? "" :
				"s", scan->campaign ? " and a campaign" : "");
		else
			text_print(kinds, sizeof(kinds), scan->campaign ? "A campaign" : "No maps");
		text_print(intro, sizeof(intro), "%s, %lu MB. %s", kinds, mb, is_small ?
			"It's consolidated: its maps are small in Halo 1 Unlimited." : imported ?
			"It's linked: Halo 1 Unlimited plays its maps where they are." : "It isn't in Halo 1 Unlimited yet.");
		if (!is_small && (scan->multiplayer || scan->campaign))
		{
			text_print(items[n].text, sizeof(items[n].text), "Consolidate (recommended)");
			text_print(consolidate_about, sizeof(consolidate_about), "Shrinks %s from %s%lu MB to %s%lu MB (%s%lu "
				"minute%s). Small maps are quicker to send to other players online. The pack's own folder isn't "
				"changed.", name, "", mb, known ? "" : "about ", after, known ? "" : "about ", minutes,
				minutes == 1 ? "" : "s");
			items[n].about = consolidate_about;
			items[n].disabled = GetFileAttributesA(stock_index) == INVALID_FILE_ATTRIBUTES;
			if (items[n].disabled)
				items[n].about = "Halo 1 Unlimited's own maps need to be made small first: install it again.";
			actions[n++] = PACK_CONSOLIDATE;
		}
		if (!imported && (scan->multiplayer || scan->campaign))
		{
			text_print(items[n].text, sizeof(items[n].text), "Link");
			items[n].about = "Keeps your pack as it is: Halo 1 Unlimited plays its maps from its own folder. Adds less "
				"than 1 MB.";
			items[n].disabled = 0;
			actions[n++] = PACK_LINK;
		}
		if (imported)
		{
			text_print(items[n].text, sizeof(items[n].text), "Take it out of Halo 1 Unlimited");
			items[n].about = is_small ? "Its small maps are deleted from Halo 1 Unlimited. The pack's own folder isn't "
				"changed." : "Its maps leave Halo 1 Unlimited's map list. The pack's own folder isn't changed.";
			items[n].disabled = 0;
			actions[n++] = PACK_REMOVE;
		}
		if (is_small)
		{
			int left = unshrunk(scan, missing);
			static char delete_about[300];
			text_print(items[n].text, sizeof(items[n].text), "Delete the pack's own folder");
			if (left)
				text_print(delete_about, sizeof(delete_about), "%d of its maps (%s%s) have no small copy in Halo 1 "
					"Unlimited: they'd go with the folder. Consolidate it again first.", left, missing,
					left > 1 ? " and more" : "");
			else
				text_print(delete_about, sizeof(delete_about), "Frees %lu MB. Halo 1 Unlimited keeps its small maps. The "
					"pack's own folder can't be rebuilt: its game and menus aren't kept.", mb);
			items[n].about = delete_about;
			items[n].disabled = left != 0;
			actions[n++] = PACK_DELETE;
		}
		text_print(items[n].text, sizeof(items[n].text), "Back");
		items[n].about = NULL;
		items[n].disabled = 0;
		actions[n++] = PACK_BACK;
		k = menu(name, intro, items, n, 0);
		if (k < 0 || actions[k] == PACK_BACK)
			return;
		if (actions[k] == PACK_CONSOLIDATE)
		{
			char title[80];
			text_print(title, sizeof(title), "Consolidating %s", name);
			unsigned long before, after;
			task_begin(title, "Making its maps small...");
			consolidate_pack(h, scan, stock, &before, &after);
			task_end();
			task_wait();
		}
		else if (actions[k] == PACK_LINK)
		{
			char error[256];
			task_begin("Linking the pack", "Adding its maps to Halo 1 Unlimited's map list...");
			if (packs_import(scan, 1, scan->campaign != 0, packs_say, error))
				say_in(COLOUR_RED, "%s", error);
			else
				step("Done: its maps are in Halo 1 Unlimited's map list.");
			task_end();
			task_wait();
		}
		else if (actions[k] == PACK_REMOVE)
		{
			task_begin("Taking the pack out", NULL);
			packs_remove(scan, 1, 1, packs_say);
			task_end();
		}
		else if (actions[k] == PACK_DELETE)
		{
			struct menu_item sure[2] = {{"Delete it", NULL, 0}, {"Keep it", NULL, 0}};
			char warn[300];
			text_print(warn, sizeof(warn), "%s and everything in it is deleted. Halo 1 Unlimited keeps the pack's small "
				"maps, but the folder itself (its own game and menus) can't be rebuilt.", scan->path);
			if (menu("Delete the pack's own folder?", warn, sure, 2, 1) != 0)
				continue;
			task_begin("Deleting the pack's folder", NULL);
			delete_tree(scan->path, 0);
			RemoveDirectoryA(scan->path);
			flush_drive(scan->path);
			task_end();
			halo_changed(scan->path, 0);      /* (off the Halo folders' list; Map Packs drops it) */
			return;
		}
		packs_scan(h->path, stock, scan);
	}
}

/* the Halo folder in the list at path; NULL: none (its folder was deleted) */
static struct halo *halo_at(char const *path)
{
	int i;
	for (i = 0; i < halo_count; i++)
		if (!_stricmp(halos[i].path, path))
			return &halos[i];
	return NULL;
}

/* the packs, looked at (once: then only the one chosen, after what was done to it); stock: stock.index's path. 0: no
room for the list */
static int packs_look(char *stock, int size)
{
	int i;
	if (!pack_scans)
		pack_scans = malloc(MOST_PACKS * sizeof(*pack_scans));
	if (!pack_scans)
		return 0;
	stock_maps_folder(stock, size);
	text_print(packs_storage, sizeof(packs_storage), "%.*s", stock[0] ? (int)strlen(stock) - 5 : 0, stock);
	if (game_disc && game_disc_halo())
		text_print(packs_storage, sizeof(packs_storage), "%s", game_disc_halo()->maps_home);   /* (installer 89: the disc can't be written) */
	if (packs_listed)
		return 1;
	{
		unsigned long started = GetTickCount(), hits, misses;
		char line[160];
		for (i = 0, pack_count = 0; i < halo_count && pack_count < MOST_PACKS; i++)
		{
			struct pack_scan *scan = &pack_scans[pack_count];
			if (!can_import(&halos[i]) || halos[i].unfinished)
				continue;
			packs_scan(halos[i].path, stock, scan);
			if (scan->multiplayer || scan->campaign || scan->multiplayer_imported || scan->campaign_imported)
				pack_count++;
		}
		scan_cache_save(SCAN_CACHE_PATH);
		scan_cache_counts(&hits, &misses);
		text_print(line, sizeof(line), "time: Map Packs looked at: %d packs in %lu ms (kept facts so far: %lu used, %lu "
			"looked at)", pack_count, GetTickCount() - started, hits, misses);
		log_file(line);
	}
	packs_listed = 1;
	return 1;
}

/* what consolidating every pack that isn't yet would save, in MB (known packs' numbers, else estimates) */
static unsigned long packs_saving(void)
{
	unsigned long saved = 0, after, minutes;
	int n, known;
	for (n = 0; n < pack_count; n++)
	{
		unsigned long mb = (unsigned long)(pack_scans[n].size >> 20);
		if (consolidated(&pack_scans[n]))
			continue;
		pack_numbers(&pack_scans[n], &after, &minutes, &known);
		if (mb > after)
			saved += mb - after;
	}
	return saved;
}

/* "1 h 20 min", "45 min" */
static void say_minutes(char *out, int size, unsigned long minutes)
{
	if (minutes >= 60)
		text_print(out, size, "%lu h %lu min", minutes / 60, minutes % 60);
	else
		text_print(out, size, "%lu min", minutes ? minutes : 1);
}

/* the packs Consolidate all does (all = 1: not consolidated yet) or Link all does (all = 0: not in it at all) */
static int pack_wanted(struct pack_scan const *scan, int consolidating)
{
	int linked = scan->multiplayer_imported || scan->campaign_imported;
	if (!scan->multiplayer && !scan->campaign)
		return 0;
	return consolidating ? !consolidated(scan) : !linked && !consolidated(scan);
}

/* Consolidate all / Link all: every such pack in turn, one line each on the screen (its maps counted, then what it went
from and to), with nothing to answer: started, it can be left to run. A pack that fails is said and passed. The end waits
for a button, so what was done is there to read */
static void packs_all(int consolidating, char const *stock)
{
	unsigned long total_before = 0, total_after = 0;
	int n, done = 0, failed = 0, wanted = 0;
	DWORD started = GetTickCount();
	char took[32];
	for (n = 0; n < pack_count; n++)
		wanted += pack_wanted(&pack_scans[n], consolidating);
	task_begin(consolidating ? "Consolidating all your map packs" : "Linking all your map packs", NULL);
	log_file(consolidating ? "Consolidate all:" : "Link all:");
	for (n = 0; n < pack_count; n++)
	{
		struct pack_scan *scan = &pack_scans[n];
		struct halo *h = halo_at(scan->path);
		struct receipt_entry *e;
		char const *name = strrchr(scan->path, '\\') ? strrchr(scan->path, '\\') + 1 : scan->path;
		unsigned long before = 0, after = 0;
		int made;
		if (!h || !pack_wanted(scan, consolidating))
			continue;
		receipt_batch = 0;
		e = receipt_add(RECEIPT_ACTION);
		text_print(e->text, sizeof(e->text), "%s", name);
		/* (the title says which pack of them) */
		text_print(task_title, sizeof(task_title), "%s (%d of %d)", consolidating ? "Consolidating all your map packs" :
			"Linking all your map packs", done + failed + 1, wanted);
		player_heading(task_title);
		receipt_show();
		receipt_batch = 1;
		if (consolidating)
		{
			char title[300];
			text_print(title, sizeof(title), "Consolidating %s", scan->path);
			log_file(title);
			made = consolidate_pack(h, scan, stock, &before, &after);
		}
		else
		{
			char error[256];
			made = packs_import(scan, 1, scan->campaign != 0, packs_say, error) ? -1 : 1;
			if (made < 0)
				say_in(COLOUR_RED, "%s", error);
		}
		receipt_batch = 0;
		/* (its line: what it went from and to; it's marked done by the next) */
		for (e = &receipt[receipt_count - 1]; e > receipt && e->kind != RECEIPT_ACTION; e--)
			;
		if (made < 0)
		{
			failed++;
			text_print(e->right, sizeof(e->right), "failed");
		}
		else
		{
			done++;
			total_before += before;
			total_after += after;
			if (consolidating)
				text_print(e->right, sizeof(e->right), made ? "%lu -> %lu MB" : "nothing to shrink", before, after);
			else
				text_print(e->right, sizeof(e->right), "linked");
		}
		e->done = 1;
		packs_scan(h->path, stock, scan);
		receipt_show();
	}
	say_minutes(took, sizeof(took), (GetTickCount() - started + 30000) / 60000);
	if (consolidating)
		step("Done: %d pack%s consolidated, %lu MB -> %lu MB, in %s.%s", done, done == 1 ? "" : "s", total_before,
			total_after, took, failed ? "" : " Your map packs' own folders are left as they are.");
	else
		step("Done: %d pack%s linked.", done, done == 1 ? "" : "s");
	if (failed)
		say_in(COLOUR_YELLOW, "%d didn't work: installer_log.txt says why.", failed);
	task_end();
	task_problem = 1;                    /* (it was left to run: the end waits to be read) */
	task_wait();
}

static void player_map_packs(void)
{
	struct menu_item *items;
	char stock[200];
	char (*abouts)[240];
	static char consolidate_all_about[300], link_all_about[200];
	int n, k = 0, first, to_consolidate, to_link, all_consolidate, all_link, pack_k = -1;
	items = malloc((MOST_PACKS + 2) * sizeof(*items));
	abouts = malloc(MOST_PACKS * sizeof(*abouts));
	if (!items || !abouts)
	{
		free(items);
		free(abouts);
		return;
	}
	for (;;)
	{
		if (!packs_listed)
		{
			player_heading("Classic Map Packs");
			screen_text(MENU_TOP, 1, COLOUR_GREY, "Looking at your map packs...");
			screen_show();
		}
		if (!packs_look(stock, sizeof(stock)))
			break;
		/* (first: Consolidate all and Link all, when there's a pack for them) */
		{
			unsigned long minutes = 0, saved = 0, after, each;
			char stock_index[220], took[32];
			int known;
			to_consolidate = to_link = 0;
			for (n = 0; n < pack_count; n++)
			{
				if (pack_wanted(&pack_scans[n], 1))
				{
					to_consolidate++;
					pack_numbers(&pack_scans[n], &after, &each, &known);
					minutes += each;
					if ((unsigned long)(pack_scans[n].size >> 20) > after)
						saved += (unsigned long)(pack_scans[n].size >> 20) - after;
				}
				to_link += pack_wanted(&pack_scans[n], 0);
			}
			first = 0;
			all_consolidate = all_link = -1;
			if (to_consolidate > 1)
			{
				text_print(stock_index, sizeof(stock_index), "%s\\stock.index", stock);
				say_minutes(took, sizeof(took), minutes);
				text_print(items[first].text, sizeof(items[first].text), "Consolidate all (%d packs, about %s)",
					to_consolidate, took);
				text_print(consolidate_all_about, sizeof(consolidate_all_about), "Every pack that isn't consolidated yet, "
					"one after another: about %s, nothing to answer, so you can leave it running. Saves around %lu MB once "
					"you delete the originals. The packs' own folders aren't changed.", took, saved);
				items[first].about = consolidate_all_about;
				items[first].disabled = GetFileAttributesA(stock_index) == INVALID_FILE_ATTRIBUTES;
				all_consolidate = first++;
			}
			if (to_link > 1)
			{
				text_print(items[first].text, sizeof(items[first].text), "Link all (%d packs)", to_link);
				text_print(link_all_about, sizeof(link_all_about), "Every pack that isn't in Halo 1 Unlimited yet goes "
					"in its map list as it is. Quick: a minute or so.");
				items[first].about = link_all_about;
				items[first].disabled = 0;
				all_link = first++;
			}
		}
		for (n = 0; n < pack_count; n++)
		{
			struct pack_scan *scan = &pack_scans[n];
			unsigned long after, minutes;
			int known;
			char const *last;
			int small = consolidated(scan), linked = scan->multiplayer_imported || scan->campaign_imported;
			unsigned long mb = (unsigned long)(scan->size >> 20);
			last = strrchr(scan->path, '\\') ? strrchr(scan->path, '\\') + 1 : scan->path;
			pack_numbers(scan, &after, &minutes, &known);
			text_print(items[first + n].text, sizeof(items[0].text), "%-36.36s %5lu MB  %s", last, mb,
				small ? "Consolidated" : linked ? "Linked" : "Not added");
			/* (what it is now, and what choosing it can do) */
			if (small)
				text_print(abouts[n], sizeof(abouts[n]), "It's in Halo 1 Unlimited, consolidated: its maps are small "
					"and ready to play.");
			else if (linked)
				text_print(abouts[n], sizeof(abouts[n]), "It's in Halo 1 Unlimited, linked: its maps play from where "
					"they are. Consolidate it to shrink it from %lu MB to %s%lu MB.", mb, known ? "" : "about ", after);
			else
				text_print(abouts[n], sizeof(abouts[n]), "It isn't in Halo 1 Unlimited yet. Consolidate it to shrink "
					"it from %lu MB to %s%lu MB, or link it as it is.", mb, known ? "" : "about ", after);
			items[first + n].about = abouts[n];
			items[first + n].disabled = 0;
		}
		if (!n)
		{
			page("Classic Map Packs", "No map packs were found on your hard drive.\n\nA map pack is a modded Halo's folder (its "
				"default.xbe and maps) on E:, F: or G:.");
			break;
		}
		if (pack_k >= 0)
			k = first + pack_k;         /* (the pack chosen last, wherever the rows above it went) */
		pack_k = -1;
		if ((k = menu("Classic Map Packs", "The map packs on your Xbox:", items, first + n, k)) < 0)
			break;
		if (k == all_consolidate || k == all_link)
		{
			struct menu_item sure[2] = {{"Start", NULL, 0}, {"Back", NULL, 0}};
			char line[300];
			if (k == all_consolidate)
				text_print(line, sizeof(line), "%d packs are made small, one after another. It takes a while: you can leave "
					"it running. Your packs' own folders aren't changed.", to_consolidate);
			else
				text_print(line, sizeof(line), "%d packs go in Halo 1 Unlimited's map list as they are.", to_link);
			if (menu(k == all_consolidate ? "Consolidate all your map packs?" : "Link all your map packs?", line, sure, 2,
				0) == 0)
				packs_all(k == all_consolidate, stock);
			continue;
		}
		k -= first;
		if (!halo_at(pack_scans[k].path))
			packs_listed = 0;
		else
			player_pack(halo_at(pack_scans[k].path), &pack_scans[k], stock);
		if (!halo_at(pack_scans[k].path) && packs_listed)
		{
			/* (its folder was deleted: off the list) */
			memmove(&pack_scans[k], &pack_scans[k + 1], (pack_count - k - 1) * sizeof(*pack_scans));
			pack_count--;
			k = k < pack_count ? k : pack_count - 1;
		}
		pack_k = k;
	}
	free(items);
	free(abouts);
}

/* Rebuild original Halo: their Halo made again from Halo 1 Unlimited (stockmaps_rebuild: each map exact), in a folder
of its own beside it: <drive>:\Games\Halo (or "Halo 2"... when that's taken) */
static void rebuild_original(struct halo *h)
{
	char folder[200], base[64], path[260], to[260], error[256], mark[240];
	int n, failed;
	unsigned long spun;
	text_print(base, sizeof(base), "%c:\\Games", h->path[0]);
	if (GetFileAttributesA(base) == INVALID_FILE_ATTRIBUTES)
		text_print(base, sizeof(base), "%c:", h->path[0]);
	/* (a free name, or one a rebuild was stopped in: BUILDING_MARK still there) */
	for (n = 1; n < 10; n++)
	{
		if (n == 1)
			text_print(folder, sizeof(folder), "%s\\Halo", base);
		else
			text_print(folder, sizeof(folder), "%s\\Halo %d", base, n);
		text_print(mark, sizeof(mark), "%s\\" BUILDING_MARK, folder);
		if (GetFileAttributesA(folder) == INVALID_FILE_ATTRIBUTES || GetFileAttributesA(mark) != INVALID_FILE_ATTRIBUTES)
			break;
	}
	task_begin("Rebuilding your original Halo", "Rebuilding Halo's maps exactly as they came (about half an hour)...");
	/* (BUILDING_MARK in it until it's done: stopped halfway (the dashboard's buttons, a power cut), it's no Halo to
	play, and the next rebuild empties it and starts again) */
	if (GetFileAttributesA(mark) != INVALID_FILE_ATTRIBUTES)
		delete_tree(folder, 0);
	CreateDirectoryA(folder, NULL);
	text_print(to, sizeof(to), "%s\\maps", folder);
	CreateDirectoryA(to, NULL);
	if (write_file(mark, (unsigned char const *)"Halo is being rebuilt here.\r\n", 29))
	{
		say_in(COLOUR_RED, "Couldn't write in %s. Is the drive full, or failing?", folder);
		task_end();
		task_wait();
		return;
	}
	flush_drive(folder);
	text_print(path, sizeof(path), "%s\\maps\\ui.map", h->path);
	text_print(to, sizeof(to), "%s\\maps\\ui.map", folder);
	failed = copy_file(path, to);
	stockmaps_flush_drive = flush_drive;
	stockmaps_log = log_file;
	package_free(&package);
	spun = screen_spinner_busy_ms();
	if (!failed)
		failed = stockmaps_rebuild(h->path, folder, stock_maps_say, error);
	else
		text_print(error, sizeof(error), "Couldn't copy Halo's menus (ui.map). Is the drive full?");
	log_spinner(spun);
	package_read();
	if (!failed)
		movies_copy(h->path, folder, 1);
	text_print(path, sizeof(path), "%s\\default_retail.xbe", h->path);
	text_print(to, sizeof(to), "%s\\default.xbe", folder);
	if (!failed && copy_file(path, to))
	{
		failed = 1;
		text_print(error, sizeof(error), "Couldn't copy Halo's game (default_retail.xbe). Is the drive full?");
	}
	if (failed)
	{
		/* (what was rebuilt goes: the room's given back) */
		say_in(COLOUR_RED, "%s", error);
		delete_tree(folder, 0);
		RemoveDirectoryA(folder);
	}
	else
	{
		flush_drive(folder);       /* (everything in it written before the mark goes) */
		DeleteFileA(mark);
		step("Done: your original Halo is in %s.", folder);
	}
	flush_drive(folder);
	task_end();
	halo_changed(folder, 1);
	if (!failed)
		page("Your original Halo is back", "Halo is rebuilt exactly as it came, in its own folder. Halo 1 Unlimited "
			"is as it was.");
	else
		task_wait();
}

/* ---- Send logs (logs.c; docs/log_uploads.md): the player's choice, each time ---- */

static char const *logs_url(void)
{
	return developer_logs[0] ? developer_logs : LOGS_DEFAULT_URL;
}

/* (ask: the player's More... item, which asks first; 0: the game's OPTIONS > SEND LOGS, whose row says what's sent:
then the pages say A goes back to the game and B to the dashboard (installer 85, Llama)). The button that ended its
last page */
#define GAME_LOGS_TEXT "\n\nPress A to go back to the game, or B for the dashboard."
#define GAME_LOGS_KEYS "B: dashboard    A: back to the game"

static int send_logs(struct halo *h, int ask)
{
	struct menu_item sure[2] = {{"Send them", NULL, 0}, {"Back", NULL, 0}};
	struct download_report report = {library_step, library_progress, "Sending"};
	char code[9], error[256], text[400];
	unsigned long kilobytes;
	int files, removed, left, stuck;
	if (ask && menu("Send your logs?", "Sends Halo 1 Unlimited's logs to its developers, so they can see what went wrong: what "
		"the game and this installer did, the maps played and the profile names in them (internet addresses are hidden). "
		"Nothing else on your Xbox is sent, and they're deleted after 30 days.", sure, 2, 0) != 0)
		return B;
	check_wait();                      /* (one connection at a time: the update check's is done) */
	player_heading("Sending your logs");
	screen_text(MENU_TOP, 1, COLOUR_GREY, "Packing the logs and sending them...");
	screen_show();
	if (logs_send(logs_url(), h ? (h->store[0] ? "E:\\TDATA\\" OWN_TITLE_FOLDER : h->path) : NULL, LOG_PATH, package_ok ? package.build : 0, INSTALLER_VERSION, developer,
		code, &files, &kilobytes, &removed, &left, &stuck, &report, error))
	{
		text_print(text, sizeof(text), "logs: not sent: %s", error);
		log_file(text);
		text_print(text, sizeof(text), "They couldn't be sent: %s. Is the Xbox connected to the internet?%s", error,
			ask ? "" : GAME_LOGS_TEXT);
		return page_keys("Your logs weren't sent", text, ask ? "B: back    A: continue" : GAME_LOGS_KEYS);
	}
	text_print(text, sizeof(text), "logs: sent, code %s (%d files, %lu KB; per-map perf logs sent and deleted %d, left %d, "
		"can't be sent %d)", code, files, kilobytes, removed, left, stuck);
	log_file(text);
	/* (installer 74: no file count or size on the screen, Llama: they only raise questions; the log keeps them.
	Installer 77, developer mode: what happened to perf\logs\) */
	text_print(text, sizeof(text), "Your code is %.4s-%.4s\n\nTell the Halo 1 Unlimited developers this code, and they'll "
		"find your logs with it.", code, code + 4);
	if (developer && (removed || left || stuck))
	{
		text_print(text + strlen(text), sizeof(text) - strlen(text), "\n\n%d per-map perf logs were sent and deleted.",
			removed);
		if (left)
			text_print(text + strlen(text), sizeof(text) - strlen(text), " %d more didn't fit: Send logs again for them.",
				left);
		/* (installer 84: these never go, however often it's sent: said so, not "again") */
		if (stuck)
			text_print(text + strlen(text), sizeof(text) - strlen(text), " %d can't be sent (unreadable, or too big): "
				"they stay in perf\\logs.", stuck);
	}
	if (!ask)
		text_print(text + strlen(text), sizeof(text) - strlen(text), GAME_LOGS_TEXT);
	return page_keys("Your logs were sent", text, ask ? "B: back    A: continue" : GAME_LOGS_KEYS);
}

/* installer 79: the game's OPTIONS > SEND LOGS (v1.226) starts this installer with "H1U send logs" in its launch
data (oxbox_sdk.c's oxbox_launch_title; a cold boot clears the page): read once, then cleared */
#define GAME_SEND_LOGS "H1U send logs"

static int game_asked_for_logs(void)
{
	unsigned long type;
	const unsigned char *data;

	if (XGetLaunchInfo(&type, &data) || type != LDT_TITLE || !data ||
		memcmp(data, GAME_SEND_LOGS, sizeof(GAME_SEND_LOGS)))
		return 0;
	memset((unsigned char *)data, 0, sizeof(GAME_SEND_LOGS));
	return 1;
}

/* ---- (installer 89) Make a disc image: the install as an Xbox disc image (xisowrite.c: this console's own files left out),
to burn to a DVD or load with a disc image loader. The game on it (v1.307 and later) keeps what it adds on the hard
drive, and the installer on it takes updates into the game's storage (game_disc) ---- */

static int image_progress(void *context, unsigned long long done, unsigned long long total)
{
	int bar = total ? (int)(done * 40 / total) : 0, i;
	char line[41];
	(void)context;
	for (i = 0; i < 40; i++)
		line[i] = i < bar ? '#' : '.';
	line[40] = 0;
	screen_row(MENU_TOP + 2, COLOUR_BLACK);
	screen_text(MENU_TOP + 2, 1, COLOUR_WHITE, "[%s] %lu of %lu MB", line, (unsigned long)(done >> 20),
		(unsigned long)(total >> 20));
	screen_show();
	return poll_input() == B;
}

static void player_disc_image(struct halo *h)
{
	static char const drives[3] = {'F', 'G', 'E'};
	struct menu_item sure[2] = {{"Make it", NULL, 0}, {"Back", NULL, 0}};
	unsigned long long total, room, best = 0;
	unsigned long files, started;
	char error[256], text[1000], base[64], line[300];
	int d, drive = -1, result;
	if (!h || h->store[0])
		return;
	if (!h->up_to_date || !package_ok)
	{
		page("Make a disc image", "Update Halo 1 Unlimited first: the disc image is made of this installer's version, whose "
			"game can play from a disc.");
		return;
	}
	player_heading("Make a disc image");
	screen_text(MENU_TOP, 1, COLOUR_GREY, "Looking at Halo 1 Unlimited's files...");
	screen_show();
	/* (the disc's installer is this one, with its package: the game on the disc starts it for updates and the rest) */
	quiet = 1;
	install_updater(h);
	quiet = 0;
	if (xiso_write_measure(h->path, &total, &files, error, sizeof(error)))
	{
		text_print(line, sizeof(line), "disc image: %s", error);
		log_file(line);
		text_print(text, sizeof(text), "It can't be made: %s.", error);
		page("Make a disc image", text);
		return;
	}
	for (d = 0; d < 3; d++)
	{
		room = drive_free(drives[d]);
		if (room >= total + (64ull << 20) && room > best)
		{
			best = room;
			drive = d;
		}
	}
	if (drive < 0)
	{
		text_print(text, sizeof(text), "There isn't room for it: the disc image is %s, and needs that much free on E:, F: "
			"or G:.", space_text(total));
		page("Make a disc image", text);
		return;
	}
	text_print(base, sizeof(base), "%c:\\Halo 1 Unlimited", drives[drive]);
	/* (too big for a single-layer DVD, or for one file on the hard drive: said first, on a page of its own) */
	if (total > 4480ull * 1048576ull)
	{
		text_print(text, sizeof(text), "The disc image would be %s: bigger than a single-layer DVD (4.3 GB). It needs a "
			"dual-layer disc, or a disc image loader.%s", space_text(total), total > XISO_SPLIT_SIZE ? "\n\nIt's written in "
			"two parts, .1.iso and .2.iso: the hard drive can't hold a file that big in one piece." : "");
		if (page_keys("Make a disc image", text, "B: back    A: continue") != A)
			return;
	}
	text_print(text, sizeof(text), "Halo 1 Unlimited (%lu files, %s) as %s%s on %c:: burn it to a DVD, or load it with a "
		"disc image loader. From the disc, the game keeps the maps you add and its updates on the hard drive.", files,
		space_text(total), base + 3, total > XISO_SPLIT_SIZE ? ".1.iso and .2.iso" : ".iso", drives[drive]);
	if (menu("Make a disc image?", text, sure, 2, 0) != 0)
		return;
	player_heading("Making a disc image");
	screen_text(MENU_TOP, 1, COLOUR_GREY, "Writing %s.iso (B: stop)...", base);
	screen_show();
	text_print(line, sizeof(line), "disc image: %s (%lu files, %lu MB) into %s", h->path, files, (unsigned long)(total >> 20),
		base);
	log_file(line);
	started = GetTickCount();
	result = xiso_write(h->path, base, image_progress, NULL, error, sizeof(error));
	flush_drive(base);
	text_print(line, sizeof(line), "disc image: %s in %lu s%s%s", result == XISO_WRITE_CANCELLED ? "stopped" : result ?
		"failed" : "made", (GetTickCount() - started) / 1000, result && result != XISO_WRITE_CANCELLED ? ": " : "",
		result && result != XISO_WRITE_CANCELLED ? error : "");
	log_file(line);
	if (result == XISO_WRITE_CANCELLED)
		page("Make a disc image", "Stopped: nothing was left on the hard drive.");
	else if (result)
	{
		text_print(text, sizeof(text), "It couldn't be made: %s.", error);
		page("Make a disc image", text);
	}
	else
	{
		text_print(text, sizeof(text), "Done: %s%s is on %c:.\n\nCopy it to a PC (FTP) to burn it, or load it with your "
			"disc image loader.", base + 3, total > XISO_SPLIT_SIZE ? ".1.iso and .2.iso" : ".iso", drives[drive]);
		page("Make a disc image", text);
	}
}

static void player_more(struct halo *h)
{
	/* (Send logs first: a player pressing A over and over lands on it, which asks first, not on Rebuild) */
	static struct menu_item const all[5] = {
		{"Send logs", "Something went wrong? Send Halo 1 Unlimited's logs to its developers (you choose each time: "
			"nothing is ever sent otherwise).", 0},
		{"Make a disc image", "Halo 1 Unlimited as an Xbox disc image, to burn to a DVD or load with a disc image loader.", 0},
		{"Rebuild original Halo", "Your original Halo, made again exactly as it came from Halo 1 Unlimited's maps, in a "
			"folder of its own (about half an hour). Halo 1 Unlimited isn't changed.", 0},
		{"About", NULL, 0},
		{"Back", NULL, 0}};
	enum { LOGS, IMAGE, REBUILD, ABOUT, BACK };
	struct menu_item items[5];
	int actions[5], k, i, original = 0, count = 0;
	char about[400];
	for (i = 0; i < 5; i++)
	{
		if (i == LOGS && !logs_url()[0])
			continue;              /* (no address for them yet: no item) */
		if (i == IMAGE && (!h || game_disc))
			continue;              /* (installer 89: of an install on the hard drive) */
		items[count] = all[i];
		items[count].disabled = i == REBUILD && (!h || game_disc);   /* (installer 89: not from a game disc) */
		actions[count++] = i;
	}
	while ((k = menu("More", NULL, items, count, 0)) >= 0 && actions[k] != BACK)
	{
		if (actions[k] == LOGS)
			send_logs(h, 1);
		else if (actions[k] == IMAGE)
			player_disc_image(h);
		else if (actions[k] == REBUILD && h)
		{
			struct menu_item sure[2] = {{"Rebuild it", NULL, 0}, {"Back", NULL, 0}};
			/* (only now are the drives looked round: is the original Halo still there? The list is made again, so h with
			it) */
			find_halos();
			h = player_install();
			for (i = 0, original = 0; i < halo_count; i++)
				if (halos[i].state == RETAIL && !halos[i].unfinished)
					original = 1;
			if (!h)
				return;
			if (original)
			{
				page("Rebuild original Halo", "Your original Halo is still on your Xbox: there's nothing to rebuild.");
				continue;
			}
			if (menu("Rebuild your original Halo?", "Halo is made again exactly as it came, in a folder of its own. It "
				"takes about half an hour, and about 1.7 GB.", sure, 2, 1) == 0)
			{
				rebuild_original(h);
				return;
			}
		}
		else if (actions[k] == ABOUT)
		{
			text_print(about, sizeof(about), "%s\n\nInstaller version %d.\n%s%s", package_ok ? package.name :
				"No Halo 1 Unlimited package is beside this installer.", INSTALLER_VERSION, h ? h->path : "",
				game_disc && h ? " (Halo 1 Unlimited's disc; what's added is on the hard drive)" : "");
			page("About", about);
		}
	}
}

/* the main screen */
static void player_main(void)
{
	int chosen = 0, pointed_at_update = 0;
	for (;;)
	{
		struct menu_item items[8];
		int n = 0, k, actions[8];
		struct halo *h;
		if (check_state == CHECK_NEWER && !update_asked)
			update_prompt();               /* (the answer came after the start's wait) */
		h = player_install();
		enum { INSTALL, WHAT, PLAY, UPDATE, PACKS, LIBRARY, MANAGE, MORE, DEVELOPER };
		if (!h)
		{
			text_print(items[n].text, sizeof(items[n].text), "Install Halo 1 Unlimited");
			items[n].about = "Builds Halo 1 Unlimited from the Halo on your hard drive (about 6 minutes).";
			items[n].disabled = !package_ok;
			actions[n++] = INSTALL;
			text_print(items[n].text, sizeof(items[n].text), "What is Halo 1 Unlimited?");
			items[n].about = "What it is, and what it does to your Xbox.";
			items[n].disabled = 0;
			actions[n++] = WHAT;
		}
		else
		{
			text_print(items[n].text, sizeof(items[n].text), "Play Halo 1 Unlimited");
			items[n].about = NULL;
			items[n].disabled = 0;
			actions[n++] = PLAY;
			items[n].disabled = 0;
			if (!h->up_to_date && package_ok)
			{
				text_print(items[n].text, sizeof(items[n].text), "Update Halo 1 Unlimited (v1.%lu)", package.build);
				items[n].about = "A newer version is ready to install (about a minute).";
			}
			else if (check_state == CHECK_RUNNING)
			{
				text_print(items[n].text, sizeof(items[n].text), "Checking for updates...");
				items[n].about = "Looking online for a newer Halo 1 Unlimited.";
				items[n].disabled = 1;
			}
			else if (check_state == CHECK_NEWER)
			{
				text_print(items[n].text, sizeof(items[n].text), "Update Halo 1 Unlimited (%s)", check_version());
				items[n].about = "A newer Halo 1 Unlimited is online: it's downloaded and installed (a minute or two).";
			}
			else if (check_state == CHECK_NEWEST)
			{
				text_print(items[n].text, sizeof(items[n].text), "Already up to date!");
				items[n].about = "This is the newest Halo 1 Unlimited.";
				items[n].disabled = 1;
			}
			else
			{
				text_print(items[n].text, sizeof(items[n].text), "Check for updates");
				items[n].about = "Couldn't look online (is the Xbox connected?). Press A to try again.";
			}
			actions[n++] = UPDATE;
			if (library_ready() || developer_library[0])
			{
				int updates = library_main_note(h);
				if (updates > 0)
					text_print(items[n].text, sizeof(items[n].text), "Download New Maps (%d update%s)", updates,
						updates == 1 ? "" : "s");
				else
					text_print(items[n].text, sizeof(items[n].text), "Download New Maps");
				items[n].about = updates > 0 ? "Download new maps for Halo 1 Unlimited. The library has newer versions of "
					"maps you have: Update all gets them." : "Download new maps for Halo 1 Unlimited.";
				items[n].disabled = 0;
				actions[n++] = LIBRARY;
			}
			text_print(items[n].text, sizeof(items[n].text), "Manage Installed Maps");
			items[n].about = "Every map on this Xbox: how big it is, when you last played it. Delete the ones you don't need.";
			items[n].disabled = 0;
			actions[n++] = MANAGE;
			text_print(items[n].text, sizeof(items[n].text), "Manage Classic Map Packs");
			items[n].about = "Add the map packs on your Xbox to Halo 1 Unlimited's map list.";
			items[n].disabled = 0;
			actions[n++] = PACKS;
			text_print(items[n].text, sizeof(items[n].text), "More...");
			items[n].about = logs_url()[0] ? "Rebuild your original Halo, send your logs, and about this installer." :
				"Rebuild your original Halo, and about this installer.";
			items[n].disabled = 0;
			actions[n++] = MORE;
		}
		if (developer)
		{
			text_print(items[n].text, sizeof(items[n].text), "Developer");
			items[n].about = "Every Halo folder, and everything the installer can do to each (developer.ini).";
			items[n].disabled = 0;
			actions[n++] = DEVELOPER;
		}
		/* (an update ready: the menu starts on it, once) */
		if (h && !pointed_at_update && (check_state == CHECK_NEWER || (!h->up_to_date && package_ok)))
		{
			for (k = 0; k < n; k++)
				if (actions[k] == UPDATE && !items[k].disabled)
					chosen = k;
			pointed_at_update = 1;
		}
		menu_watches_check = 1;            /* (the check's answer shown, and asked about, as it comes) */
		k = menu(h ? "Main menu" : "Welcome", package_ok ? NULL :
			"This installer needs its opence.oxpk beside it to install. Put it there and start the installer again.",
			items, n, chosen);
		menu_watches_check = 0;
		if (k == -2)
			continue;
		if (k < 0)
		{
			log_file("to the dashboard");
			launch(NULL);
		}
		chosen = k;
		/* (v1.142: these need every Halo folder: the drives looked round now, once a run; the list is made again. More
		looks round only when Rebuild original Halo is picked: player_more) */
		if (actions[k] == INSTALL || actions[k] == PACKS)
		{
			find_halos();
			h = player_install();
		}
		switch (actions[k])
		{
		case INSTALL:
			player_install_flow();
			break;
		case WHAT:
			what_is_it();
			break;
		case PLAY:
			launch_halo(h);
			break;
		case UPDATE:
			if (h->up_to_date && check_state == CHECK_FAILED)
				check_start();             /* (try again: the item shows it checking) */
			else
				player_update(h);
			break;
		case PACKS:
			player_map_packs();
			break;
		case LIBRARY:
			player_download(h);
			library_note_updates = -1;     /* (counted again: an update may be in now) */
			break;
		case MANAGE:
			player_manage(h);
			library_note_updates = -1;
			break;
		case MORE:
			player_more(h);
			break;
		case DEVELOPER:
			developer_screen();
			halo_changed(NULL, 1);           /* (it can do anything to any of them) */
			break;
		}
	}
}

/* developer.ini beside the installer: "developer = 1" shows the Developer screen; "update_url = <address>" and
"allow_unsigned = 1" are a test update location's (as update_url.txt's) */
static void developer_read(void)
{
	FILE *file = fopen(own_path("developer.ini"), "r");
	char line[600];
	developer = 0;
	if (!file)
		return;
	while (fgets(line, sizeof(line), file))
	{
		char *key = line, *value, *end;
		while (*key == ' ' || *key == '\t')
			key++;
		if (!(value = strchr(key, '=')))
			continue;
		for (end = value; end > key && (end[-1] == ' ' || end[-1] == '\t'); end--)
			;
		*end = 0;
		for (value++; *value == ' ' || *value == '\t'; value++)
			;
		for (end = value + strlen(value); end > value && (end[-1] == '\n' || end[-1] == '\r' || end[-1] == ' '); end--)
			;
		*end = 0;
		if (!_stricmp(key, "developer"))
			developer = atoi(value) != 0;
		else if (!_stricmp(key, "update_url"))
			text_print(developer_url, sizeof(developer_url), "%s", value);
		else if (!_stricmp(key, "allow_unsigned"))
			developer_unsigned = atoi(value) != 0;
		else if (!_stricmp(key, "library_url"))
			text_print(developer_library, sizeof(developer_library), "%s", value);
		else if (!_stricmp(key, "logs_url"))
			text_print(developer_logs, sizeof(developer_logs), "%s", value);
		else if (!_stricmp(key, "autoplay"))
			developer_autoplay = atoi(value) != 0;
	}
	fclose(file);
	log_file(developer ? "developer.ini: developer = 1" : "developer.ini: no developer = 1");
}

/* ---- installer 87: started from a disc ----

A disc image in xemu's Load Disc, or a BIOS's ISO loader (StellarOS, Cerbios): the installer is on the disc drive,
where nothing can be written. Players who play that way press as little as they can, so it asks nothing:
- Halo 1 Unlimited on the hard drive: brought up to this disc's package when that's newer (never to an older one),
  then started.
- None: one screen, A, and it's built (the first drive with room, F: and G: before E:; the campaign when there's room)
  from a Halo on the hard drive, or else from the Halo disc the player loads next (xemu: Machine > Load Disc); then
  started.
Its own copy and package go into the install's updater folder first, its own folder from then on (the disc can leave
the drive, and the build reads the package again after the maps): the game's way back to a whole installer. A disc
swapped while it runs is read once the old disc's volume is let go (IoDismountVolumeByName, after the tray's state
changes: without it the kernel kept the first disc's folders, xemu, 2026-12-11) */

#define DISC_DRIVE_DEVICE "\\Device\\CdRom0"
#define DISC_SOURCE "R:"                  /* (the disc drive as a Halo to build from) */

static int disc_started(void)
{
	char image[260];
	kernel_image(image, sizeof(image));
	return !_strnicmp(image, "\\Device\\CdRom", 13);
}


/* the install's updater folder made the installer's own: this disc's XBE and package copied there, then mounted as
its folder (own_drive_mount); 0 when it is */
static int disc_home(char const *folder)
{
	char updater[260], device[300], to[300], image[260], *name;
	FILE *file;
	text_print(updater, sizeof(updater), "%s\\" UPDATER_FOLDER, folder);
	CreateDirectoryA(folder, NULL);
	CreateDirectoryA(updater, NULL);
	kernel_image(image, sizeof(image));
	name = strrchr(image, '\\');
	text_print(to, sizeof(to), "%s\\default.xbe", updater);
	if (!name || copy_file(own_path(name + 1), to))
		return 1;
	text_print(to, sizeof(to), "%s\\opence.oxpk", updater);
	if (copy_file(PACKAGE_PATH, to) || !device_of(updater, device, sizeof(device)))
		return 1;
	if (exists(own_path("developer.ini")))
	{
		/* (a test disc's: its unsigned package stays usable from the updater folder) */
		text_print(to, sizeof(to), "%s\\developer.ini", updater);
		copy_file(own_path("developer.ini"), to);
	}
	own_drive_mount(device);
	if (own_drive != 'H')
		return 1;
	flush_drive(folder);
	if (log_pending[0] && (file = fopen(LOG_PATH, "a")) != NULL)
	{
		fputs(log_pending, file);
		fclose(file);
	}
	log_pending[0] = 0;
	text_print(to, sizeof(to), "(from a disc: its copy and package in %s, its folder from now)", updater);
	log_file(to);
	return 0;
}

/* the release and build installed (opence_release.txt; installers before 87 wrote no build line: the name's "v1.N",
else 0) */
static void disc_installed(struct halo const *h, unsigned long *release, unsigned long *build)
{
	char path[240], text[512], *at;
	FILE *file;
	size_t n;
	*release = *build = 0;
	text_print(path, sizeof(path), "%s\\opence_release.txt", h->path);
	if ((file = fopen(path, "r")) == NULL)
		return;
	n = fread(text, 1, sizeof(text) - 1, file);
	fclose(file);
	text[n] = 0;
	if ((at = strstr(text, "release ")) != NULL)
		*release = strtoul(at + 8, NULL, 10);
	if ((at = strstr(text, "build ")) != NULL)
		*build = strtoul(at + 6, NULL, 10);
	else if ((at = strstr(text, " v1.")) != NULL)
		*build = strtoul(at + 4, NULL, 10);
}

/* this disc's package is newer than what's installed */
static int disc_newer(struct halo const *h)
{
	unsigned long release, build;
	if (h->up_to_date)
		return 0;
	disc_installed(h, &release, &build);
	if (package.release && release && package.release != release)
		return package.release > release;
	return package.build > build;
}

/* the Halo disc, once the player has loaded it (NULL: B) */
static struct halo *disc_wait_halo(void)
{
	static char cdrom[] = DISC_DRIVE_DEVICE;
	ANSI_STRING name = {sizeof(cdrom) - 1, sizeof(cdrom), cdrom};
	ULONG tray = 0, changes = 0, seen = 0;
	char const *note = NULL, *shown = "";
	int i, first = 1;
	nxMountDrive(DISC_SOURCE[0], DISC_DRIVE_DEVICE "\\");
	HalReadSMCTrayState(&tray, &seen);
	log_file("waiting for the Halo disc");
	screen_spinner(0);                 /* (it waits for the player: nothing's being worked on; and "B: cancel" shows) */
	for (;;)
	{
		if (poll_input() == B)
		{
			log_file("the Halo disc: B");
			screen_spinner(1);
			return NULL;
		}
		HalReadSMCTrayState(&tray, &changes);
		if ((tray & 0x70) == 0x60 && (first || changes != seen))
		{
			int moved = !first;
			char line[200];
			first = 0;
			seen = changes;
			IoDismountVolumeByName(&name);
			halo_changed(DISC_SOURCE, 0);
			for (i = 0; i < halo_count && _stricmp(halos[i].path, DISC_SOURCE); i++)
				;
			text_print(line, sizeof(line), "the disc drive (tray %lu, %lu changes): %s", tray, changes,
				i == halo_count ? "not Halo" : buildable(&halos[i]) ? "a retail Halo" : "a Halo it can't build from");
			log_file(line);
			if (i < halo_count && buildable(&halos[i]))
			{
				screen_spinner(1);
				return &halos[i];
			}
			if (moved)
				note = i < halo_count ? "That's Halo, but not a retail Halo with all of its maps as they came. Load "
					"another copy." : "That disc isn't Halo. Load your Halo disc.";
		}
		if (note != shown)
		{
			char text[700];
			shown = note;
			text_print(text, sizeof(text), "Now load your Halo disc.\n\nIn xemu: Machine > Load Disc..., then pick your "
				"Halo disc image.\nOn an Xbox: put your Halo disc in the drive.\n\nHalo 1 Unlimited is built from it onto "
				"the hard drive (about 6 minutes). After that, the Halo disc isn't needed.%s%s", note ? "\n\n" : "",
				note ? note : "");
			player_heading("Install Halo 1 Unlimited");
			wrapped(MENU_TOP, 1, SCREEN_COLUMNS - 2, SCREEN_ROWS - MENU_TOP - 2, COLOUR_WHITE, text);
			screen_text(SCREEN_ROWS - 1, SCREEN_COLUMNS - 9, COLOUR_DIM, "B: cancel");
			screen_show();
		}
		Sleep(250);
	}
}

/* started from a disc: returns only when it didn't start the game (B, or a problem: the installer's menus then) */
static void disc_main(void)
{
	static char const drives[3] = {'F', 'G', 'E'};   /* (E: last: it's the console's smallest) */
	unsigned long long need_all = stockmaps_build_need(1) + (200ull << 20), need_some = stockmaps_build_need(0) + (120ull << 20);
	struct halo *h, *source = NULL;
	char folder[200], text[400];
	int i, d, drive = -1, campaign, failed;
	log_file("started from a disc: no questions (installer 87)");
	heading("Looking for Halo 1 Unlimited and Halo on the hard drive...");
	find_halos();
	if ((h = player_install()) != NULL)
	{
		if (disc_newer(h))
		{
			if (disc_home(h->path))
			{
				text_print(text, sizeof(text), "Couldn't write in %s. Is the drive full?", h->path);
				page("Updating Halo 1 Unlimited", text);
				return;
			}
			task_begin("Updating Halo 1 Unlimited", "Updating Halo 1 Unlimited from the disc (about a minute)...");
			failed = install(h);
			if (!failed)
				step("Done: Halo 1 Unlimited v1.%lu is installed.", package.build);
			task_end();
			look_again(h);
			if (failed)
			{
				task_wait();
				return;
			}
		}
		launch_halo(h);
		return;
	}
	if (page_keys("Install Halo 1 Unlimited", "Halo 1 Unlimited isn't on this Xbox's hard drive yet.\n\nIt's built from your "
		"own Halo, onto the hard drive, in about 6 minutes, and then it starts. Your Halo isn't changed.\n\nPress A to "
		"install it.", "B: the installer's menu    A: install") != A)
		return;
	for (i = 0; i < halo_count && !source; i++)
		if (halos[i].state == RETAIL && buildable(&halos[i]))
			source = &halos[i];
	for (d = 0; d < 3 && drive < 0; d++)
		if (drive_free(drives[d]) >= need_all)
			drive = d;
	for (d = 0; d < 3 && drive < 0; d++)
		if (drive_free(drives[d]) >= need_some)
			drive = d;
	if (drive < 0)
	{
		text_print(text, sizeof(text), "There isn't room on the hard drive for Halo 1 Unlimited: it needs about %s "
			"(%s with the campaign) on E:, F: or G:.", space_text(need_some), space_text(need_all));
		page("Install Halo 1 Unlimited", text);
		return;
	}
	own_folder_on(drives[drive], source ? source->path : DISC_SOURCE, folder, sizeof(folder));
	if (disc_home(folder))
	{
		text_print(text, sizeof(text), "Couldn't write in %s. Is the drive full?", folder);
		page("Install Halo 1 Unlimited", text);
		return;
	}
	if (!source && (source = disc_wait_halo()) == NULL)
	{
		/* (B: nothing left behind) */
		own_drive = 'D';
		delete_tree(folder, 0);
		RemoveDirectoryA(folder);
		flush_drive(folder);
		return;
	}
	campaign = drive_free(drives[drive]) >= own_need(source, 1);
	text_print(text, sizeof(text), "from a disc: building from %s into %s (campaign %s)", source->path, folder,
		campaign ? "included" : "left out: no room");
	log_file(text);
	task_begin("Installing Halo 1 Unlimited", "Building Halo 1 Unlimited from your Halo...");
	failed = own_install(source, folder, campaign);
	task_end();
	if (failed)
		own_drive = 'D';                 /* (own_install took the folder away, its updater with it) */
	halo_changed(folder, 1);
	if (failed || (h = player_install()) == NULL)
	{
		task_wait();
		return;
	}
	launch_halo(h);
}

/* (installer 89) a package's release and build, from its header (0 when it can't be read) */
static void package_peek(char const *path, unsigned long *release, unsigned long *build)
{
	unsigned char head[128];
	FILE *file = fopen(path, "rb");
	*release = *build = 0;
	if (!file)
		return;
	if (fread(head, 1, sizeof(head), file) == sizeof(head) && !memcmp(head, "OXPK", 4) && u32(head + 4) >= 2)
	{
		*release = u32(head + 116);
		*build = u32(head + 124);
	}
	fclose(file);
}

/* (installer 89) started from a game disc's updater folder, or from the copy of it in the game's storage with the disc in
the drive: game_disc set, and that copy made the newest installer there is (this one copied there when it's newer; the
newer one there started instead, unless the game asked for the logs), and its folder this one's own (its log, settings,
package). 0: not a game disc (an installer's disc, or no disc in the drive) */
#define GAME_DISC_UPDATER_DEVICE "\\Device\\Harddisk0\\Partition1\\TDATA\\" OWN_TITLE_FOLDER "\\update\\updater"
static int game_disc_start(int game_logs)
{
	char own[260], to[200], line[300], *name;
	int own_is_store;
	FILE *file;
	kernel_image(own, sizeof(own));
	own_is_store = !_strnicmp(own, GAME_DISC_UPDATER_DEVICE "\\", sizeof(GAME_DISC_UPDATER_DEVICE));
	if (!own_is_store && _strnicmp(own, "\\Device\\CdRom", 13))
		return 0;
	nxMountDrive(GAME_DISC_DRIVE[0], GAME_DISC_DEVICE "\\");
	if (!exists(GAME_DISC_DRIVE "\\maps\\ui.map") || !exists(GAME_DISC_DRIVE "\\default_retail.xbe") ||
		!exists(GAME_DISC_DRIVE "\\default.xbe"))
	{
		if (own_is_store)
			log_file("game disc: started from the game's storage, but no Halo 1 Unlimited disc is in the drive");
		return 0;
	}
	game_disc = 1;
	log_file("game disc: Halo 1 Unlimited's disc is in the drive: the game's update and what's added go on the hard drive");
	CreateDirectoryA("E:\\TDATA", NULL);
	CreateDirectoryA("E:\\TDATA\\" OWN_TITLE_FOLDER, NULL);
	CreateDirectoryA(GAME_DISC_STORE, NULL);
	CreateDirectoryA(GAME_DISC_STORE "\\updater", NULL);
	if (!own_is_store && (name = strrchr(own, '\\')) != NULL)
	{
		unsigned long own_release, own_build, there_release, there_build;
		package_peek(PACKAGE_PATH, &own_release, &own_build);
		package_peek(GAME_DISC_STORE "\\updater\\opence.oxpk", &there_release, &there_build);
		if (exists(GAME_DISC_STORE "\\updater\\default.xbe") && (there_release > own_release ||
			(there_release == own_release && there_build > own_build)))
		{
			if (!game_logs)
			{
				text_print(line, sizeof(line), "game disc: the storage's installer is newer (build %lu, this disc's %lu): "
					"starting it", there_build, own_build);
				log_file(line);
				launch(GAME_DISC_UPDATER_DEVICE "\\default.xbe");
			}
		}
		else
		{
			/* (this one, the newest: copied there, its package and developer.ini with it) */
			text_print(to, sizeof(to), "%s\\updater\\default.xbe", GAME_DISC_STORE);
			if (copy_file(own_path(name + 1), to))
				log_file("game disc: couldn't copy this installer to the game's storage");
			text_print(to, sizeof(to), "%s\\updater\\opence.oxpk", GAME_DISC_STORE);
			if (package_ok && copy_file(PACKAGE_PATH, to))
				log_file("game disc: couldn't copy the package to the game's storage");
			if (exists(own_path("developer.ini")))
			{
				text_print(to, sizeof(to), "%s\\updater\\developer.ini", GAME_DISC_STORE);
				copy_file(own_path("developer.ini"), to);
			}
		}
		own_drive_mount(GAME_DISC_UPDATER_DEVICE);
	}
	flush_drive("E:\\");
	if (log_pending[0] && (file = fopen(LOG_PATH, "a")) != NULL)
	{
		fputs(log_pending, file);
		fclose(file);
	}
	log_pending[0] = 0;
	text_print(line, sizeof(line), "game disc: this installer's folder is %c: (the game's storage's update\\updater)", own_drive);
	log_file(line);
	return 1;
}

int main(void)
{
	int game_logs;
	own_folder();
	nxMountDrive('E', "\\Device\\Harddisk0\\Partition1\\");
	nxMountDrive('F', "\\Device\\Harddisk0\\Partition6\\");
	nxMountDrive('G', "\\Device\\Harddisk0\\Partition7\\");
	screen_init();
	screen_spinner(1);                 /* (something moves at once: the reading and the rest take a while) */
	pads_start();
	heading("Reading the package...");
	{
		char line[96];
		text_print(line, sizeof(line), "---- %s, version %d", TITLE, INSTALLER_VERSION);
		log_file(line);
	}
	consolidate_log = log_file; /* (the map packs' "time:" lines) */
	developer_read();
	cache_drives();
	notices_write();
	package_read();
	game_logs = game_asked_for_logs();
	game_disc_start(game_logs);          /* (installer 89: a game disc's, its update and maps on the hard drive) */
	if (!game_disc && exists(own_path(HERE_NOTE)))
	{
		/* (installer 88: an install in place handed over to this copy: built now, into the folder above it) */
		in_place_main();
		last_install_read();
		scan_cache_load(SCAN_CACHE_PATH);
		find_install();
		player_main();
		return 0;
	}
	if (!game_disc && disc_started())
	{
		/* (installer 87: from a disc, no questions; back here only when the game wasn't started) */
		if (package_ok)
			disc_main();
		last_install_read();
		scan_cache_load(SCAN_CACHE_PATH);
		find_install();
		player_main();
		return 0;
	}
	if (exists(AUTO_PATH))
		auto_update();
	{
		char url[512];
		update_url(url, sizeof(url)); /* (update_url.txt's allow_unsigned, for the installer the package carries) */
	}
	if (!game_logs && !developer_autoplay)
		offer_installer_update();   /* (asked for the logs, or autoplay: nothing is asked; the next start offers it) */
	last_install_read();
	if (last_install[0])
	{
		char line[200];
		text_print(line, sizeof(line), "last install: %s", last_install);
		log_file(line);
	}
	scan_cache_load(SCAN_CACHE_PATH);
	if (game_logs && logs_url()[0])
	{
		/* (the game's OPTIONS > SEND LOGS: sent at once, their code shown, then A starts the game again and B goes to
		the dashboard; no install found, or the game not started: the menus as always) */
		struct halo *h;
		log_file("the game's OPTIONS > SEND LOGS asked for the logs");
		find_install();
		h = player_install();
		if (send_logs(h, 0) == B)
		{
			log_file("to the dashboard");
			launch(NULL);
		}
		if (h)
			launch_halo(h);
	}
	if (developer_autoplay && !exists(CONTINUE_PATH))
	{
		/* (developer.ini's autoplay: the install started at once, no update check: the bot trainer's consoles) */
		struct halo *h;
		log_file("developer.ini: autoplay");
		find_install();
		if ((h = player_install()) != NULL)
			launch_halo(h);
	}
	if (exists(CONTINUE_PATH))
	{
		/* (started by the update it came with: Halo 1 Unlimited updated from the new package) */
		DeleteFileA(CONTINUE_PATH);
		flush_own_drive();
		log_file("going on with the update");
		update_asked = 1;
		update_installed();
	}
	else
		startup_update_check();
	find_install();                      /* (v1.142: the drives looked round only when a screen needs them) */
	{
		/* (installer 86: started at all, it's the game's way back: a player who starts the game from the dashboard has
		an INSTALLER and a SEND LOGS that work once this installer has run) */
		struct halo *h = player_install();
		if (h)
			note_installer(h);
	}
	player_main();
	return 0;
}
