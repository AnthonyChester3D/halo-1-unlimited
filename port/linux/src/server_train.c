/*
SERVER_TRAIN.C

The bot trainer (Halo 1 Unlimited, v1.262): one map's bots trained by as many of this program's dedicated servers as
the computer has cores to spare, then what they learned written as the map's bots.txt. Halo Map Porter's "Train
bots" runs it; so can anyone:

    halo --train-map <map folder> --stock <folder with ui.map and stocktags.shared> [--minutes 10] [--servers N]
        [--out <file>] [--gametypes slayer,team_slayer,ctf,king,oddball] [--work <folder>] [--keep-work]
        [--no-early-stop]

The map folder is a folder map's, as Halo Map Porter's output has it (<group>\<map>\: its .map, info .txt, bots.txt;
the group's pack files, *.shared, in the folder above). The map plays as "+<group>/<map>".

- A work folder (--work, else the temporary one) gets a data root: maps\ with ui.map, stocktags.shared, the group's
  .shared files and the map's folder (copies). The map's bots.txt there starts as its own (without a trained line).
- Each server (a copy of this program, under whatever name it has: --server, on its own loopback address
  127.a.b.10+n (a, b from the run's process id), LAN only, unlisted, no web page, server.bot_training on) plays the map with bots alone, a tick a frame as fast as its core goes, at low
  priority; its learned file is saved in its own folder (bots.c). One that stops is started again; a map that stops
  servers at once, three times, ends the run (it doesn't load on a server).
- Every half minute the learned files are merged with the map's own bots.txt (nodes by place, links by their two
  ends: walked beats unusable, the rest of the flags add up) into the work map folder's bots.txt, which each server
  reads again at its next game (bots.c: server.bot_training makes a new game a new map), so none of them learns what
  another already has; and a line is printed:
      train: elapsed=<s> servers=<n> bot_seconds=<s> nodes=<n> links=<n> links_last_bot_hour=<n>
- It stops at --minutes, or before when the map has stopped learning (no more than one new link in 500 over the last
  bot-hour, after three; links counted are those bots have walked: --no-early-stop keeps it going), merges a last
  time and writes --out (else the map folder's
  bots.txt) whole: the old file's comments, a line saying so, "trained <bot-seconds> <games> <facts>" (the old file's
  and this run's), every node, the links as "l <from> <to> [flags]" (node numbers: bots.c), the ladders. Then:
      train: done: <file>: nodes=<n> links=<n> bot_seconds=<s>
  or, when it couldn't:
      train: error: <what>
      train: why: <the server's reason, when it gave one: a map that can't load says what's wrong in it>
  Exit code 0 when written.
- The servers end by themselves when the trainer does (closed, killed): it writes alive.txt every two seconds, and a
  training server that sees it unwritten for half a minute stops (server_mode.c). At the end the trainer writes
  "stop" in it: each server saves what its bots learned and ends (on Windows as on Linux), then the last merge.
- SDL3 does the processes and files, so the same code runs on Linux and Windows.
*/

#include "posix.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------- constants */

enum
{
	TRAIN_MOST_SERVERS = 16,
	TRAIN_MOST_NODES = 8192,
	TRAIN_MOST_LINKS = 65536,
	TRAIN_MOST_LADDERS = 64,
	TRAIN_MOST_COMMENTS = 32,
	TRAIN_MERGE_MS = 30000,
	TRAIN_LOOK_MS = 2000,
	TRAIN_QUICK_STOP_MS = 20000,           /* a server that stops this soon after starting: the map didn't load */
	TRAIN_NOTHING_MS = 120000,             /* no training counted after this long: the servers aren't playing */
	TRAIN_STALL_MS = 120000,               /* a server that hasn't started a game this long after starting: stalled */
	TRAIN_QUICK_STOPS = 3,
	TRAIN_HISTORY = 512,
	TRAIN_MOST_GAMETYPES = 16,
};

/* the trainer's own gametype files (gametypes\train_<name>.toml in the work folder): each built-in gametype asked for
with the map's own vehicles, all of them (Halo's built-in Slayer has Warthogs alone, and bots learn each vehicle's
routes only by driving it) */
#define TRAIN_GAMETYPE_PREFIX "train_"
#define TRAIN_DEFAULT_GAMETYPES "slayer,team_slayer,ctf,king,oddball"
#define TRAIN_TIME_LIMIT_MINUTES 10   /* (game time: ~30-40 s of a training server's) */

enum
{
	LINK_GOOD = 1, LINK_BAD = 2, LINK_JUMP = 4, LINK_JUMP_FAILED = 8, LINK_CLIMB = 16
};

/* ---------- structures */

struct train_node { float x, y, z; };
struct train_link { int from, to; unsigned char flags, vehicles; };
struct train_ladder { float values[8]; };

struct train_model
{
	struct train_node *nodes;
	int node_count;
	int *node_hash;                         /* (open addressing: a node's place rounded to 0.01) */
	struct train_link *links;
	int link_count;
	int *link_hash;
	struct train_ladder ladders[TRAIN_MOST_LADDERS];
	int ladder_count;
	long trained_seconds, trained_games, trained_facts;
};

struct train_server
{
	SDL_Process *process;
	Uint64 started;
	Sint64 log_start;                       /* (its out.log's size when it was started: what it has logged since) */
	int playing;                            /* (it has started a game since it was started) */
	char folder[1024];
	char learned[1100];
};

/* ---------- globals */

static struct
{
	char map_folder[1024], stock[1024], out[1100], work[1024], gametypes[256];
	char group[256], name[256], key[600];
	char data_maps[1100], work_map[1100], work_bots[1200], exe[1100], alive[1100];
	int minutes, server_count, keep_work, early_stop;
	struct train_server servers[TRAIN_MOST_SERVERS];
	char *seed_text;                        /* (the map's own bots.txt as it was) */
	size_t seed_size;
	char comments[TRAIN_MOST_COMMENTS][256];
	int comment_count;
	int quick_stops;
	long history_seconds[TRAIN_HISTORY], history_links[TRAIN_HISTORY];
	int history_count;
} train;

/* ---------- the model: nodes, links, ladders */

static unsigned int place_hash(long x, long y, long z)
{
	return ((unsigned int)x * 73856093u) ^ ((unsigned int)y * 19349663u) ^ ((unsigned int)z * 83492791u);
}

static long rounded(float value)
{
	return (long)floor(value * 100.0f + 0.5f);
}

static int model_make(struct train_model *model)
{
	memset(model, 0, sizeof(*model));
	model->nodes = (struct train_node *)malloc(TRAIN_MOST_NODES * sizeof(struct train_node));
	model->node_hash = (int *)malloc(2 * TRAIN_MOST_NODES * sizeof(int));
	model->links = (struct train_link *)malloc(TRAIN_MOST_LINKS * sizeof(struct train_link));
	model->link_hash = (int *)malloc(2 * TRAIN_MOST_LINKS * sizeof(int));
	if (!model->nodes || !model->node_hash || !model->links || !model->link_hash)
		return 0;
	memset(model->node_hash, 0xff, 2 * TRAIN_MOST_NODES * sizeof(int));
	memset(model->link_hash, 0xff, 2 * TRAIN_MOST_LINKS * sizeof(int));
	return 1;
}

static void model_free(struct train_model *model)
{
	free(model->nodes);
	free(model->node_hash);
	free(model->links);
	free(model->link_hash);
	memset(model, 0, sizeof(*model));
}

/* a node's number (added when it's new), -1 when there's no room */
static int model_node(struct train_model *model, float x, float y, float z)
{
	long rx = rounded(x), ry = rounded(y), rz = rounded(z);
	unsigned int slot = place_hash(rx, ry, rz) & (2 * TRAIN_MOST_NODES - 1);

	for (;;)
	{
		int index = model->node_hash[slot];

		if (index < 0)
			break;
		if (rounded(model->nodes[index].x) == rx && rounded(model->nodes[index].y) == ry &&
			rounded(model->nodes[index].z) == rz)
			return index;
		slot = (slot + 1) & (2 * TRAIN_MOST_NODES - 1);
	}
	if (model->node_count >= TRAIN_MOST_NODES)
		return -1;
	model->nodes[model->node_count].x = x;
	model->nodes[model->node_count].y = y;
	model->nodes[model->node_count].z = z;
	model->node_hash[slot] = model->node_count;
	return model->node_count++;
}

static void model_link(struct train_model *model, int from, int to, unsigned char flags, unsigned char vehicles)
{
	unsigned int slot = ((unsigned int)from * 2654435761u ^ (unsigned int)to * 40503u) & (2 * TRAIN_MOST_LINKS - 1);

	if (from < 0 || to < 0 || from == to)
		return;
	for (;;)
	{
		int index = model->link_hash[slot];

		if (index < 0)
			break;
		if (model->links[index].from == from && model->links[index].to == to)
		{
			model->links[index].flags |= flags;
			model->links[index].vehicles |= vehicles;
			return;
		}
		slot = (slot + 1) & (2 * TRAIN_MOST_LINKS - 1);
	}
	if (model->link_count >= TRAIN_MOST_LINKS)
		return;
	model->links[model->link_count].from = from;
	model->links[model->link_count].to = to;
	model->links[model->link_count].flags = flags;
	model->links[model->link_count].vehicles = vehicles;
	model->link_hash[slot] = model->link_count++;
}

static void model_ladder(struct train_model *model, float const *values)
{
	int index;

	for (index = 0; index < model->ladder_count; index++)
	{
		struct train_ladder const *ladder = &model->ladders[index];
		int k, same = 1;

		for (k = 0; k < 6 && same; k++)
			same = rounded(ladder->values[k]) == rounded(values[k]);
		if (same)
			return;
	}
	if (model->ladder_count < TRAIN_MOST_LADDERS)
		memcpy(model->ladders[model->ladder_count++].values, values, sizeof(model->ladders[0].values));
}

/* ---------- reading a bot file (bots.c's lines: node, link, l, ladder, trained) */

static char const *skip_spaces(char const *c)
{
	while (*c == ' ' || *c == '\t')
		c++;
	return c;
}

static int read_numbers(char const **text, float *numbers, int count)
{
	int k;

	for (k = 0; k < count; k++)
	{
		char *end;
		double value;

		*text = skip_spaces(*text);
		value = strtod(*text, &end);
		if (end == *text)
			return k;
		numbers[k] = (float)value;
		*text = end;
	}
	return k;
}

static void read_flags(char const *c, char const *end, unsigned char *flags, unsigned char *vehicles)
{
	*flags = 0;
	*vehicles = 0;
	for (; c < end; c++)
	{
		if (*c == 'g') *flags |= LINK_GOOD;
		else if (*c == 'b') *flags |= LINK_BAD;
		else if (*c == 'j') *flags |= LINK_JUMP;
		else if (*c == 'J') *flags |= LINK_JUMP_FAILED;
		else if (*c == 'c') *flags |= LINK_CLIMB;
		else if (*c == 'v')
		{
			unsigned int value = 0;

			for (c++; c < end && ((*c >= '0' && *c <= '9') || (*c >= 'a' && *c <= 'f')); c++)
				value = value * 16 + (unsigned int)(*c <= '9' ? *c - '0' : *c - 'a' + 10);
			*vehicles |= (unsigned char)value;
			c--;
		}
	}
}

/* whether the line [c, end) holds the text (strstr would look on past the line's end, through the rest of the file) */
static int line_has(char const *c, char const *end, char const *text)
{
	size_t length = strlen(text);

	for (; c + length <= end; c++)
		if (!strncmp(c, text, length))
			return 1;
	return 0;
}

/* a file's lines into the model; its own trained line added up when count_trained; its comment lines kept when
comments (the map's own file) */
static void model_read(struct train_model *model, char const *text, size_t size, int count_trained, int comments)
{
	char const *c = text, *limit = text + size;
	int *file_nodes = (int *)malloc(TRAIN_MOST_NODES * sizeof(int));
	int file_node_count = 0;

	if (!file_nodes)
		return;
	while (c < limit && *c)
	{
		char const *end = c;
		float numbers[8];

		while (end < limit && *end && *end != '\n')
			end++;
		if (!strncmp(c, "node", 4))
		{
			char const *at = c + 4;

			if (read_numbers(&at, numbers, 3) == 3 && file_node_count < TRAIN_MOST_NODES)
				file_nodes[file_node_count++] = model_node(model, numbers[0], numbers[1], numbers[2]);
		}
		else if (!strncmp(c, "link", 4))
		{
			char const *at = c + 4;
			unsigned char flags, vehicles;

			if (read_numbers(&at, numbers, 6) == 6)
			{
				read_flags(at, end, &flags, &vehicles);
				model_link(model, model_node(model, numbers[0], numbers[1], numbers[2]),
					model_node(model, numbers[3], numbers[4], numbers[5]), flags, vehicles);
			}
		}
		else if (c[0] == 'l' && c[1] == ' ')
		{
			char const *at = c + 1;
			unsigned char flags, vehicles;

			if (read_numbers(&at, numbers, 2) == 2 && numbers[0] >= 0.f && numbers[1] >= 0.f &&
				numbers[0] < (float)file_node_count && numbers[1] < (float)file_node_count)
			{
				read_flags(at, end, &flags, &vehicles);
				model_link(model, file_nodes[(int)numbers[0]], file_nodes[(int)numbers[1]], flags, vehicles);
			}
		}
		else if (!strncmp(c, "ladder", 6))
		{
			char const *at = c + 6;

			if (read_numbers(&at, numbers, 8) == 8)
				model_ladder(model, numbers);
		}
		else if (!strncmp(c, "trained", 7))
		{
			char const *at = c + 7;

			if (count_trained && read_numbers(&at, numbers, 3) == 3)
			{
				model->trained_seconds += (long)numbers[0];
				model->trained_games += (long)numbers[1];
				model->trained_facts += (long)numbers[2];
			}
		}
		else if (comments && c[0] == '#' && train.comment_count < TRAIN_MOST_COMMENTS &&
			!line_has(c, end, "trained by Halo 1 Unlimited") && (size_t)(end - c) < sizeof(train.comments[0]))
		{
			size_t length = (size_t)(end - c);

			while (length && (c[length - 1] == '\r' || c[length - 1] == ' '))
				length--;
			memcpy(train.comments[train.comment_count], c, length);
			train.comments[train.comment_count++][length] = 0;
		}
		c = end < limit && *end ? end + 1 : end;
	}
	free(file_nodes);
}

/* ---------- writing one */

static int write_whole(char const *path, char const *text, size_t size)
{
	char part[1300];
	SDL_IOStream *file;
	int written;

	SDL_snprintf(part, sizeof(part), "%s.part", path);
	file = SDL_IOFromFile(part, "wb");
	if (!file)
		return 0;
	written = SDL_WriteIO(file, text, size) == size;
	written = SDL_CloseIO(file) && written;
	if (!written)
	{
		SDL_RemovePath(part);
		return 0;
	}
	/* (in its place: a server reading it at that moment can make that fail on Windows; the next merge tries again) */
	if (!SDL_RenamePath(part, path))
	{
		SDL_RemovePath(part);
		return 0;
	}
	return 1;
}

static void append(char **text, size_t *size, size_t *room, char const *format, ...)
{
	va_list arguments;
	int n;

	if (!*text)
		return;
	for (;;)
	{
		va_start(arguments, format);
		n = SDL_vsnprintf(*text + *size, *room - *size, format, arguments);
		va_end(arguments);
		if (n < 0)
			return;
		if (*size + (size_t)n < *room)
			break;
		{
			char *bigger = (char *)realloc(*text, *room * 2);

			if (!bigger)
			{
				free(*text);
				*text = NULL;
				return;
			}
			*text = bigger;
			*room *= 2;
		}
	}
	*size += (size_t)n;
}

/* the links' order in the file: by node, those that make a link first (walked, jumps, climbs), then those that only mark
one (unusable, vehicle misfits): a waypoint holds 8 links, and the game keeps the first that fit (bots.c) */
static struct train_model const *sorting;

static int link_rank(struct train_link const *link)
{
	return link->flags & (LINK_GOOD | LINK_JUMP | LINK_CLIMB) ? 0 : 1;
}

static int SDLCALL link_order(void const *a, void const *b)
{
	struct train_link const *x = &sorting->links[*(int const *)a], *y = &sorting->links[*(int const *)b];

	if (x->from != y->from)
		return x->from < y->from ? -1 : 1;
	if (link_rank(x) != link_rank(y))
		return link_rank(x) - link_rank(y);
	return *(int const *)a - *(int const *)b;
}

/* the model as a bot file: nodes, l lines, ladders; with final, the comments and the trained line */
static int model_write(struct train_model const *model, char const *path, int final, long seconds, long games,
	long facts)
{
	size_t size = 0, room = 256 * 1024;
	char *text = (char *)malloc(room);
	int *order = (int *)malloc((size_t)(model->link_count + 1) * sizeof(int));
	int index, written;

	if (!text || !order)
	{
		free(text);
		free(order);
		return 0;
	}
	for (index = 0; index < model->link_count; index++)
		order[index] = index;
	sorting = model;
	SDL_qsort(order, (size_t)model->link_count, sizeof(int), link_order);
	text[0] = 0;
	if (final)
	{
		for (index = 0; index < train.comment_count; index++)
			append(&text, &size, &room, "%s\r\n", train.comments[index]);
		append(&text, &size, &room, "# Bots trained by Halo 1 Unlimited's server (halo --train-map): %.1f bot-hours in all; "
			"l <from> <to>: links by node number\r\ntrained %ld %ld %ld\r\n", (double)seconds / 3600.0, seconds, games,
			facts);
	}
	else
		append(&text, &size, &room, "# The bot trainer's merge (server_train.c): what every server learned so far\r\n");
	for (index = 0; index < model->node_count; index++)
		append(&text, &size, &room, "node %.2f %.2f %.2f\r\n", model->nodes[index].x, model->nodes[index].y,
			model->nodes[index].z);
	for (index = 0; index < model->link_count; index++)
	{
		struct train_link const *link = &model->links[order[index]];
		unsigned char flags = link->flags;

		if (flags & LINK_GOOD)
			flags &= (unsigned char)~LINK_BAD;   /* (walked beats unusable) */
		if (!flags && !link->vehicles)
			continue;
		append(&text, &size, &room, "l %d %d%s%s%s%s%s", link->from, link->to, flags & LINK_GOOD ? " g" : "",
			flags & LINK_BAD ? " b" : "", flags & LINK_JUMP ? " j" : "", flags & LINK_JUMP_FAILED ? " J" : "",
			flags & LINK_CLIMB ? " c" : "");
		if (link->vehicles)
			append(&text, &size, &room, " v%x", (unsigned int)link->vehicles);
		append(&text, &size, &room, "\r\n");
	}
	for (index = 0; index < model->ladder_count; index++)
	{
		float const *v = model->ladders[index].values;

		append(&text, &size, &room, "ladder %.2f %.2f %.2f %.2f %.2f %.2f %.3f %.3f\r\n", v[0], v[1], v[2], v[3], v[4],
			v[5], v[6], v[7]);
	}
	free(order);
	if (!text)
		return 0;
	written = write_whole(path, text, size);
	free(text);
	return written;
}

/* ---------- the merge: the map's own file and every server's learned one, into what the run has learned so far (a
union: a server drops links as it reloads a merge with more than a waypoint's 8, and nothing it learned is lost by that) */

static int merge(struct train_model *model, long *seconds, long *games, long *facts)
{
	int index;

	if (!model->nodes)
	{
		if (!model_make(model))
			return 0;
		if (train.seed_text)
			model_read(model, train.seed_text, train.seed_size, 0, 0);
	}
	*seconds = *games = *facts = 0;
	for (index = 0; index < train.server_count; index++)
	{
		size_t size = 0;
		char *text = (char *)SDL_LoadFile(train.servers[index].learned, &size);

		if (text)
		{
			/* (its trained line: the server's own count, from nothing at the run's start) */
			long before_seconds = model->trained_seconds, before_games = model->trained_games,
				before_facts = model->trained_facts;

			model_read(model, text, size, 1, 0);
			*seconds += model->trained_seconds - before_seconds;
			*games += model->trained_games - before_games;
			*facts += model->trained_facts - before_facts;
			model->trained_seconds = before_seconds;
			model->trained_games = before_games;
			model->trained_facts = before_facts;
			SDL_free(text);
		}
	}
	return 1;
}

/* what the run measures learning by: the links bots have walked (it only grows) */
static long links_walked(struct train_model const *model)
{
	long index, count = 0;

	for (index = 0; index < model->link_count; index++)
		count += model->links[index].flags & LINK_GOOD ? 1 : 0;
	return count;
}

/* ---------- files and folders */

static void join(char *out, size_t size, char const *folder, char const *name)
{
	size_t length = strlen(folder);

	SDL_snprintf(out, size, "%s%s%s", folder, length && (folder[length - 1] == '/' || folder[length - 1] == '\\') ? "" :
#if defined(_WIN32)
		"\\",
#else
		"/",
#endif
		name);
}

/* (posix_stat, not SDL_GetPathInfo: SDL_PathInfo has 64-bit members, laid out otherwise under the game's ABI) */
static int is_folder(char const *path)
{
	struct posix_file_information info;

	return posix_stat(path, &info) == 0 && (info.flags & _posix_file_is_directory);
}

static int is_file(char const *path)
{
	struct posix_file_information info;

	return posix_stat(path, &info) == 0 && !(info.flags & _posix_file_is_directory);
}

static int ends_with(char const *text, char const *end)
{
	size_t a = strlen(text), b = strlen(end);

	return a >= b && !SDL_strcasecmp(text + a - b, end);
}

struct copy_context { char const *from, *to; int shared_only, failed, maps; };

static SDL_EnumerationResult SDLCALL copy_entry(void *data, char const *folder, char const *name)
{
	struct copy_context *context = (struct copy_context *)data;
	char from[1300], to[1300];

	(void)folder;
	join(from, sizeof(from), context->from, name);
	join(to, sizeof(to), context->to, name);
	if (!is_file(from))
		return SDL_ENUM_CONTINUE;
	if (context->shared_only ? !ends_with(name, ".shared") :
		(!SDL_strcasecmp(name, "bots_learned.txt") || ends_with(name, ".part")))
		return SDL_ENUM_CONTINUE;
	if (!SDL_CopyFile(from, to))
		context->failed = 1;
	if (ends_with(name, ".map"))
		context->maps++;
	return SDL_ENUM_CONTINUE;
}

static SDL_EnumerationResult SDLCALL remove_entry(void *data, char const *folder, char const *name)
{
	char path[1300];

	(void)data;
	join(path, sizeof(path), folder, name);
	if (is_folder(path))
	{
		SDL_EnumerateDirectory(path, remove_entry, NULL);
	}
	SDL_RemovePath(path);
	return SDL_ENUM_CONTINUE;
}

static void remove_tree(char const *path)
{
	if (is_folder(path))
		SDL_EnumerateDirectory(path, remove_entry, NULL);
	SDL_RemovePath(path);
}

/* the last part of a path (a folder's name), and the folder it's in */
static void split_path(char const *path, char *parent, size_t parent_size, char *leaf, size_t leaf_size)
{
	char copy[1024];
	size_t length;
	char *cut;

	SDL_strlcpy(copy, path, sizeof(copy));
	length = strlen(copy);
	while (length > 1 && (copy[length - 1] == '/' || copy[length - 1] == '\\'))
		copy[--length] = 0;
	cut = strrchr(copy, '/');
	{
		char *back = strrchr(copy, '\\');

		if (back && (!cut || back > cut))
			cut = back;
	}
	if (cut)
	{
		SDL_strlcpy(leaf, cut + 1, leaf_size);
		*cut = 0;
		SDL_strlcpy(parent, copy, parent_size);
	}
	else
	{
		SDL_strlcpy(leaf, copy, leaf_size);
		SDL_strlcpy(parent, ".", parent_size);
	}
}

static int fail(char const *why)
{
	fprintf(stdout, "train: error: %s\n", why);
	fflush(stdout);
	return 2;
}

/* ---------- the servers */

static int server_start(int index)
{
	struct train_server *server = &train.servers[index];
	SDL_PropertiesID properties = SDL_CreateProperties();
	SDL_Environment *environment = SDL_CreateEnvironment(true);
	char config[1300], log[1300], saves[1300], address[32], rotation[1024], value[64];
	char const *arguments[5];
	SDL_IOStream *output;
	char const *gametype;
	char gametypes[256];
	size_t length = 0;

	if (!properties || !environment)
		return 0;
	join(config, sizeof(config), server->folder, "config.toml");
	join(log, sizeof(log), server->folder, "out.log");
	join(saves, sizeof(saves), server->folder, "save");
	/* (127.<a>.<b>.<10+n>, a and b from this run's process id: two runs on one computer, or servers on 127.0.0.x,
	don't take each other's ports) */
	SDL_snprintf(address, sizeof(address), "127.%lu.%lu.%d", 1 + (unsigned long)posix_process_id() % 250,
		(unsigned long)posix_process_id() / 250 % 250, 10 + index);
	/* (the rotation: the map in each gametype asked for, as the trainer's own gametype files (gametypes_write: the
	map's own vehicles), each server starting at its own one, so all are played at once) */
	rotation[0] = 0;
	{
		char const *names[TRAIN_MOST_GAMETYPES];
		int count = 0, at;

		SDL_strlcpy(gametypes, train.gametypes, sizeof(gametypes));
		for (gametype = strtok(gametypes, ", "); gametype && count < TRAIN_MOST_GAMETYPES; gametype = strtok(NULL, ", "))
			names[count++] = gametype;
		for (at = 0; at < count; at++)
		{
			SDL_snprintf(rotation + length, sizeof(rotation) - length, "%s%s:" TRAIN_GAMETYPE_PREFIX "%s",
				length ? ", " : "", train.key, names[(index + at) % count]);
			length = strlen(rotation);
		}
	}
	SDL_SetEnvironmentVariable(environment, "HALO_SERVER", "1", true);
	SDL_SetEnvironmentVariable(environment, "HALO_DATA_ROOT", train.work, true);
	SDL_SetEnvironmentVariable(environment, "HALO_SAVE_ROOT", saves, true);
	SDL_SetEnvironmentVariable(environment, "HALO_LOG_ROOT", server->folder, true);
	SDL_SetEnvironmentVariable(environment, "HALO_NET_ONLINE", "false", true);
	SDL_SetEnvironmentVariable(environment, "HALO_NET_ADDRESS", address, true);
	/* (and its ports moved up, 10000-39999 from the process id: a real server on this computer listens on 5150 and 5152
	on every address, which takes them on these too, xnet.c) */
	SDL_snprintf(value, sizeof(value), "%lu", 10000 + (unsigned long)posix_process_id() % 30000);
	SDL_SetEnvironmentVariable(environment, "HALO_TRAIN_PORT_SHIFT", value, true);
	SDL_SetEnvironmentVariable(environment, "HALO_SERVER_PUBLIC", "false", true);
	SDL_SetEnvironmentVariable(environment, "HALO_SERVER_MASTER_PUBLISH", "false", true);
	SDL_SetEnvironmentVariable(environment, "HALO_SERVER_AUTO_UPDATE", "off", true);
	SDL_SetEnvironmentVariable(environment, "HALO_SERVER_WEB_PORT", "0", true);
	SDL_SetEnvironmentVariable(environment, "HALO_SERVER_BOT_TRAINING", "true", true);
	SDL_SetEnvironmentVariable(environment, "HALO_SERVER_BOTS", "fill 16", true);
	SDL_SetEnvironmentVariable(environment, "HALO_SERVER_ROTATION", rotation, true);
	SDL_SetEnvironmentVariable(environment, "HALO_SERVER_PLAYLIST", "rotation", true);
	SDL_SetEnvironmentVariable(environment, "HALO_SERVER_LOBBY_SECONDS", "2", true);
	SDL_SetEnvironmentVariable(environment, "HALO_SERVER_POSTGAME_SECONDS", "2", true);
	SDL_SetEnvironmentVariable(environment, "HALO_SERVER_ROTATION_FALLBACK", "false", true);
	SDL_snprintf(value, sizeof(value), "%d", index);
	SDL_SetEnvironmentVariable(environment, "HALO_TRAIN_SERVER", value, true);
	SDL_SetEnvironmentVariable(environment, "HALO_TRAIN_ALIVE", train.alive, true);
	arguments[0] = train.exe;
	arguments[1] = "--server";
	arguments[2] = "--config";
	arguments[3] = config;
	arguments[4] = NULL;
	output = SDL_IOFromFile(log, "ab");
	server->log_start = output ? SDL_GetIOSize(output) : 0;
	server->playing = 0;
	SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)arguments);
	SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, environment);
	SDL_SetStringProperty(properties, SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING, server->folder);
	SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
	if (output)
	{
		SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_REDIRECT);
		SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_STDOUT_POINTER, output);
		SDL_SetBooleanProperty(properties, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
	}
	else
		SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_NULL);
	/* (not SDL's "background": on Linux that leaves the process no longer this one's child, to wait for or end; the
	servers share the trainer's console, which Halo Map Porter's is none) */
	server->process = SDL_CreateProcessWithProperties(properties);
	server->started = SDL_GetTicks();
	if (output)
		SDL_CloseIO(output);
	SDL_DestroyEnvironment(environment);
	SDL_DestroyProperties(properties);
	return server->process != NULL;
}

/* every server stopped: asked through the heartbeat file ("stop": each saves what its bots learned and ends,
server_mode.c), then, any still running after 15 seconds, ended */
static void servers_stop(void)
{
	Uint64 until = SDL_GetTicks() + 15000;
	int index, running = 1, code;

	SDL_SaveFile(train.alive, "stop", 4);
	while (running && SDL_GetTicks() < until)
	{
		running = 0;
		for (index = 0; index < train.server_count; index++)
		{
			struct train_server *server = &train.servers[index];

			if (!server->process)
				continue;
			if (SDL_WaitProcess(server->process, false, &code))
			{
				SDL_DestroyProcess(server->process);
				server->process = NULL;
			}
			else
				running = 1;
		}
		if (running)
			SDL_Delay(200);
	}
	for (index = 0; index < train.server_count; index++)
	{
		struct train_server *server = &train.servers[index];

		if (!server->process)
			continue;
		SDL_KillProcess(server->process, true);
		SDL_WaitProcess(server->process, true, &code);
		SDL_DestroyProcess(server->process);
		server->process = NULL;
	}
}

/* the reason a server gave for stopping or not playing (its log's "cannot be played" line, else its last error line,
else its last warning): printed as "train: why: ..." */
static void print_why(char const *folder)
{
	char path[1300];
	size_t size = 0;
	char *text, *line, *best = NULL, *last_error = NULL, *last_warning = NULL;

	join(path, sizeof(path), folder, "out.log");
	text = (char *)SDL_LoadFile(path, &size);
	if (!text)
		return;
	for (line = text; line && *line; )
	{
		char *end = strchr(line, '\n');

		if (end)
			*end = 0;
		if (strstr(line, " ERROR ") && strlen(line) > 40)
		{
			if (strstr(line, "cannot be played") && !best)
				best = line;
			last_error = line;
		}
		else if (strstr(line, " WARN ") && strlen(line) > 40)
			last_warning = line;
		line = end ? end + 1 : NULL;
	}
	if (best || last_error || last_warning)
	{
		char const *why = best ? best : last_error ? last_error : last_warning, *fatal = strstr(why, "fatal: ");

		fprintf(stdout, "train: why: %s\n", fatal ? fatal + 7 : why);
	}
	SDL_free(text);
}

/* the trainer's gametype files (TRAIN_GAMETYPE_PREFIX): the data root's gametypes folder, which the servers read
(their config.toml's folder has none); 0 if one couldn't be written or a name isn't a gametype file's. Each game ends
after TRAIN_TIME_LIMIT_MINUTES of game time: CTF has no time limit of its own, and bots alone on a big map can play one
game for hours, so a server that started on CTF would learn only CTF's routes the whole session. */
static int gametypes_write(void)
{
	char folder[1300], path[1400], names[256], text[512], leaf[128];
	char const *name;

	join(folder, sizeof(folder), train.work, "gametypes");
	if (!SDL_CreateDirectory(folder))
		return 0;
	SDL_strlcpy(names, train.gametypes, sizeof(names));
	for (name = strtok(names, ", "); name; name = strtok(NULL, ", "))
	{
		char const *c;

		for (c = name; *c; c++)
		{
			if (!((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '_' || *c == '-'))
				return 0;
		}
		SDL_snprintf(text, sizeof(text), "# Halo 1 Unlimited's bot trainer (halo --train-map): %s with every vehicle the "
			"map places\nbase = \"%s\"\n\n[universal]\nvehicle_set = \"default\"\n\n[options]\ntime_limit = %d\n"
			"team_vehicles = \"pc\"\n", name, name, TRAIN_TIME_LIMIT_MINUTES);
		SDL_snprintf(leaf, sizeof(leaf), TRAIN_GAMETYPE_PREFIX "%s.toml", name);
		join(path, sizeof(path), folder, leaf);
		if (!SDL_SaveFile(path, text, strlen(text)))
			return 0;
	}
	return 1;
}

/* whether the server has started a game since it was started (its out.log's "game: started" line) */
static int server_playing(struct train_server *server)
{
	char path[1300];
	size_t size = 0;
	char *text;
	int found = 0;

	join(path, sizeof(path), server->folder, "out.log");
	text = (char *)SDL_LoadFile(path, &size);
	if (!text)
		return 0;
	if (server->log_start >= 0 && (size_t)server->log_start < size)
		found = strstr(text + server->log_start, "INFO game: started") != NULL;
	SDL_free(text);
	return found;
}

/* no server's learned file counts any training: an error, with the first server's reason */
static int fail_nothing_learned(void)
{
	char text[1500];
	int result;

	SDL_snprintf(text, sizeof(text), "the servers learned nothing: they aren't playing the map; see %s%cout.log (the work "
		"folder is kept)", train.servers[0].folder,
#if defined(_WIN32)
		'\\'
#else
		'/'
#endif
	);
	result = fail(text);
	print_why(train.servers[0].folder);
	return result;
}

/* ---------- the run */

static void read_arguments(int first)
{
	char argument[1024], value[1024];
	int index;

	train.minutes = 10;
	train.early_stop = 1;
	SDL_strlcpy(train.gametypes, TRAIN_DEFAULT_GAMETYPES, sizeof(train.gametypes));
	for (index = first; posix_command_line_argument(index, argument, sizeof(argument)); index++)
	{
		int has_value = posix_command_line_argument(index + 1, value, sizeof(value));

		if (!strcmp(argument, "--train-map") && has_value)
			SDL_strlcpy(train.map_folder, value, sizeof(train.map_folder)), index++;
		else if (!strcmp(argument, "--stock") && has_value)
			SDL_strlcpy(train.stock, value, sizeof(train.stock)), index++;
		else if (!strcmp(argument, "--out") && has_value)
			SDL_strlcpy(train.out, value, sizeof(train.out)), index++;
		else if (!strcmp(argument, "--work") && has_value)
			SDL_strlcpy(train.work, value, sizeof(train.work)), index++;
		else if (!strcmp(argument, "--gametypes") && has_value)
			SDL_strlcpy(train.gametypes, value, sizeof(train.gametypes)), index++;
		else if (!strcmp(argument, "--minutes") && has_value)
			train.minutes = atoi(value), index++;
		else if (!strcmp(argument, "--servers") && has_value)
			train.server_count = atoi(value), index++;
		else if (!strcmp(argument, "--keep-work"))
			train.keep_work = 1;
		else if (!strcmp(argument, "--no-early-stop"))
			train.early_stop = 0;
	}
}

/* a path given relative to the current folder made whole: the servers run in folders of their own, so a relative
--work had them looking for their maps in the wrong place */
static void make_absolute(char *path, size_t size)
{
	char *current;
	char whole[1024];

	if (!path[0] || path[0] == '/' || path[0] == '\\' || (path[1] == ':' && path[0] != '\0'))
		return;
	current = SDL_GetCurrentDirectory();
	if (!current)
		return;
	SDL_snprintf(whole, sizeof(whole), "%s%s", current, path);
	SDL_free(current);
	SDL_strlcpy(path, whole, size);
}

/* this program's path (the servers are copies of it) */
static void find_executable(void)
{
	char argument0[1024], parent[1024], leaf[256];
	char const *base = SDL_GetBasePath();

	if (!posix_command_line_argument(0, argument0, sizeof(argument0)))
		SDL_strlcpy(argument0, "halo", sizeof(argument0));
	split_path(argument0, parent, sizeof(parent), leaf, sizeof(leaf));
#if defined(_WIN32)
	if (!ends_with(leaf, ".exe"))
		SDL_strlcat(leaf, ".exe", sizeof(leaf));
#endif
	if (base)
		join(train.exe, sizeof(train.exe), base, leaf);
	else
		SDL_strlcpy(train.exe, argument0, sizeof(train.exe));
}

/* whether the map has stopped learning: no more than one new link in 500 over the last bot-hour, after three */
static int learning_stopped(long seconds, long links)
{
	int index;

	if (train.history_count < TRAIN_HISTORY)
	{
		train.history_seconds[train.history_count] = seconds;
		train.history_links[train.history_count++] = links;
	}
	if (!train.early_stop || seconds < 3 * 3600)
		return 0;
	for (index = train.history_count - 1; index >= 0; index--)
	{
		if (seconds - train.history_seconds[index] >= 3600)
			return links - train.history_links[index] <= (links / 500 > 1 ? links / 500 : 1);
	}
	return 0;
}

static long links_last_bot_hour(long seconds, long links)
{
	int index;

	for (index = train.history_count - 1; index >= 0; index--)
	{
		if (seconds - train.history_seconds[index] >= 3600)
			return links - train.history_links[index];
	}
	return train.history_count ? links - train.history_links[0] : 0;
}

int server_train_main(int first_argument)
{
	char parent[1024], text[1300], learned_name[512];
	struct copy_context copy;
	struct train_model model;
	Uint64 started, last_merge, deadline;
	int index, stopping = 0, result = 0;
	long seconds = 0, games = 0, facts = 0, links = 0;
	struct train_model seed_trained;

	/* (unbuffered: each progress line reaches Halo Map Porter at once. Not _IOLBF: Microsoft's C library has no line
	buffering (it buffers fully) and calls a size of 0 a bad argument, which ended the program) */
	setvbuf(stdout, NULL, _IONBF, 0);
	read_arguments(first_argument);
	make_absolute(train.map_folder, sizeof(train.map_folder));
	make_absolute(train.stock, sizeof(train.stock));
	make_absolute(train.out, sizeof(train.out));
	make_absolute(train.work, sizeof(train.work));
	if (!train.map_folder[0] || !is_folder(train.map_folder))
		return fail("give the map's folder: --train-map <folder> (Halo Map Porter's output: <group>\\<map>)");
	if (!train.stock[0] || !is_folder(train.stock))
		return fail("give the folder with ui.map and stocktags.shared: --stock <folder>");
	split_path(train.map_folder, parent, sizeof(parent), train.name, sizeof(train.name));
	{
		char grandparent[1024];

		split_path(parent, grandparent, sizeof(grandparent), train.group, sizeof(train.group));
	}
	SDL_snprintf(train.key, sizeof(train.key), "+%s/%s", train.group, train.name);
	if (!train.out[0])
		join(train.out, sizeof(train.out), train.map_folder, "bots.txt");
	if (train.minutes < 1)
		train.minutes = 1;
	if (train.server_count < 1)
	{
		train.server_count = SDL_GetNumLogicalCPUCores() - 1;
		if (train.server_count < 1)
			train.server_count = 1;
	}
	if (train.server_count > TRAIN_MOST_SERVERS)
		train.server_count = TRAIN_MOST_SERVERS;
	find_executable();
	/* the work folder: a data root of its own */
	if (!train.work[0])
	{
		char const *temporary = SDL_getenv("TEMP");

		if (!temporary || !*temporary)
			temporary = SDL_getenv("TMPDIR");
		if (!temporary || !*temporary)
			temporary = ".";
		SDL_snprintf(text, sizeof(text), "h1u_train_%lu", (unsigned long)posix_process_id());
		join(train.work, sizeof(train.work), temporary, text);
	}
	remove_tree(train.work);
	join(train.data_maps, sizeof(train.data_maps), train.work, "maps");
	join(text, sizeof(text), train.data_maps, train.group);
	join(train.work_map, sizeof(train.work_map), text, train.name);
	if (!SDL_CreateDirectory(train.work_map))
		return fail("couldn't make the work folder");
	join(train.work_bots, sizeof(train.work_bots), train.work_map, "bots.txt");
	if (!gametypes_write())
		return fail("couldn't write the gametype files (--gametypes: built-in gametypes' names, a-z, 0-9, _ and -)");
	/* (written every two seconds: the servers end when it isn't, server_mode.c) */
	join(train.alive, sizeof(train.alive), train.work, "alive.txt");
	SDL_SaveFile(train.alive, "alive", 5);
	{
		static char const *const stock_files[2] = {"ui.map", "stocktags.shared"};

		for (index = 0; index < 2; index++)
		{
			char from[1300], to[1300];

			join(from, sizeof(from), train.stock, stock_files[index]);
			join(to, sizeof(to), train.data_maps, stock_files[index]);
			if (!is_file(from))
			{
				SDL_snprintf(text, sizeof(text), "%s isn't in %s", stock_files[index], train.stock);
				return fail(text);
			}
			if (!SDL_CopyFile(from, to))
				return fail("couldn't copy the stock files into the work folder");
		}
	}
	memset(&copy, 0, sizeof(copy));
	copy.from = parent;
	join(text, sizeof(text), train.data_maps, train.group);
	copy.to = text;
	copy.shared_only = 1;
	SDL_EnumerateDirectory(parent, copy_entry, &copy);
	copy.from = train.map_folder;
	copy.to = train.work_map;
	copy.shared_only = 0;
	SDL_EnumerateDirectory(train.map_folder, copy_entry, &copy);
	if (copy.failed)
		return fail("couldn't copy the map into the work folder");
	if (!copy.maps)
		return fail("the map's folder has no .map");
	/* the map's own bots.txt: kept as it was (its comments and trained line for the end), the work copy without its
	trained line (each server counts its own from nothing) */
	{
		char own[1300];

		join(own, sizeof(own), train.map_folder, "bots.txt");
		train.seed_text = (char *)SDL_LoadFile(own, &train.seed_size);
	}
	if (!model_make(&seed_trained))
		return fail("no memory");
	if (train.seed_text)
		model_read(&seed_trained, train.seed_text, train.seed_size, 1, 1);
	SDL_RemovePath(train.work_bots);
	if (!model_write(&seed_trained, train.work_bots, 0, 0, 0, 0))
		return fail("couldn't write the work folder's bots.txt");
	/* the servers */
	SDL_strlcpy(learned_name, "bots_", sizeof(learned_name));
	{
		size_t at = strlen(learned_name);
		char const *c;

		for (c = train.key + 1; *c && at < sizeof(learned_name) - 5; c++)
			learned_name[at++] = (*c == '/' || *c == '\\' || *c == ':' || *c == ' ') ? '_' : *c;
		learned_name[at] = 0;
		SDL_strlcat(learned_name, ".txt", sizeof(learned_name));
	}
	for (index = 0; index < train.server_count; index++)
	{
		struct train_server *server = &train.servers[index];
		char saves[1300], t[1300];

		SDL_snprintf(text, sizeof(text), "server%d", index);
		join(server->folder, sizeof(server->folder), train.work, text);
		join(saves, sizeof(saves), server->folder, "save");
		join(t, sizeof(t), saves, "t");
		SDL_CreateDirectory(t);
		join(server->learned, sizeof(server->learned), t, learned_name);
		if (!server_start(index))
		{
			SDL_snprintf(text, sizeof(text), "couldn't start a server (%s): %s", train.exe, SDL_GetError());
			return fail(text);
		}
	}
	fprintf(stdout, "train: started: %s with %d servers, up to %d minutes; work folder %s\n", train.key,
		train.server_count, train.minutes, train.work);
	memset(&model, 0, sizeof(model));
	started = last_merge = SDL_GetTicks();
	deadline = started + (Uint64)train.minutes * 60000;
	while (!stopping)
	{
		Uint64 now;

		SDL_Delay(TRAIN_LOOK_MS);
		now = SDL_GetTicks();
		SDL_SaveFile(train.alive, "alive", 5);
		/* (a server that stopped: started again; stopping at once, three times: the map doesn't load) */
		for (index = 0; index < train.server_count; index++)
		{
			struct train_server *server = &train.servers[index];
			int code;

			/* (one that hasn't started a game in two minutes stalled starting up (seen once in six starts here, at
			the user interface map's precaching): ended and started again) */
			if (server->process && !server->playing && now - server->started >= TRAIN_STALL_MS)
			{
				server->playing = server_playing(server);
				if (!server->playing)
				{
					fprintf(stdout, "train: note: server %d stalled starting up: started again\n", index);
					SDL_KillProcess(server->process, true);
					SDL_WaitProcess(server->process, true, &code);
					SDL_DestroyProcess(server->process);
					server->process = NULL;
					server_start(index);
					continue;
				}
			}
			if (!server->process || !SDL_WaitProcess(server->process, false, &code))
				continue;
			SDL_DestroyProcess(server->process);
			server->process = NULL;
			if (now - server->started < TRAIN_QUICK_STOP_MS && ++train.quick_stops >= TRAIN_QUICK_STOPS)
			{
				SDL_snprintf(text, sizeof(text), "the servers stop at once (exit code %d): the map doesn't load on a "
					"server; see %s%cout.log", code, server->folder,
#if defined(_WIN32)
					'\\'
#else
					'/'
#endif
				);
				result = fail(text);
				print_why(server->folder);
				stopping = 2;
				break;
			}
			server_start(index);
		}
		if (stopping)
			break;
		if (now - last_merge >= TRAIN_MERGE_MS || now >= deadline)
		{
			last_merge = now;
			if (merge(&model, &seconds, &games, &facts))
			{
				links = links_walked(&model);
				model_write(&model, train.work_bots, 0, 0, 0, 0);
				fprintf(stdout, "train: elapsed=%lu servers=%d bot_seconds=%ld nodes=%d links=%ld links_last_bot_hour=%ld\n",
					(unsigned long)((now - started) / 1000), train.server_count, seconds, model.node_count, links,
					links_last_bot_hour(seconds, links));
				/* (servers that play learn within a minute: none counted after two = they aren't playing, and the
				work folder is kept for their logs) */
				if (!seconds && now - started >= TRAIN_NOTHING_MS)
				{
					result = fail_nothing_learned();
					stopping = 2;
				}
				else if (learning_stopped(seconds, links))
				{
					fprintf(stdout, "train: the map has stopped learning\n");
					stopping = 1;
				}
			}
			if (now >= deadline && !stopping)
				stopping = 1;
		}
	}
	servers_stop();
	if (stopping == 1 && !seconds && merge(&model, &seconds, &games, &facts) && !seconds)
	{
		result = fail_nothing_learned();
		stopping = 2;
	}
	if (stopping == 1)
	{
		if (!merge(&model, &seconds, &games, &facts))
			result = fail("no memory");
		else
		{
			long total = seed_trained.trained_seconds + seconds;

			links = links_walked(&model);
			if (model_write(&model, train.out, 1, total, seed_trained.trained_games + games,
				seed_trained.trained_facts + facts))
			{
				struct posix_file_information info;

				fprintf(stdout, "train: done: %s: nodes=%d links=%ld bot_seconds=%ld\n", train.out, model.node_count, links,
					total);
				/* (an Xbox reads 64 KB of a bots.txt, bots.c: past it, what follows is left out there) */
				if (posix_stat(train.out, &info) == 0 && info.size_low > 60 * 1024)
					fprintf(stdout, "train: warning: %s is %lu KB: an Xbox reads 64 KB of a bots.txt\n", train.out,
						(unsigned long)info.size_low / 1024);
			}
			else
				result = fail("couldn't write the bots.txt");
		}
	}
	if (model.nodes)
		model_free(&model);
	model_free(&seed_trained);
	if (train.seed_text)
		SDL_free(train.seed_text);
	if (!train.keep_work && result == 0)
		remove_tree(train.work);
	fflush(stdout);
	return result;
}
