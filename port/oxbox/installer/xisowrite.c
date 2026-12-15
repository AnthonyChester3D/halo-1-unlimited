/*
XISOWRITE.C

An Xbox disc image of a Halo 1 Unlimited install folder, written on the console (xisowrite.h): tools/mkxiso.py's writer
in C, the same image byte for byte (its docstring has the format; xiso.c reads it).

XDVDFS in short: 2048-byte sectors; sectors 0-31 zeros, sector 32 the volume descriptor ("MICROSOFT*XBOX*MEDIA" at its
start and at 0x7EC, the root table's sector at 0x14 and size at 0x18, the time at 0x1C). Each folder is a table: a
balanced binary tree of its entries sorted by name without case (upper case, as the kernel's search compares them),
written in preorder: left and right (u16, the entry's offset in 4-byte steps; 0 none), the sector (u32) and size (u32),
the attributes (0x10 a folder, 0x20 a file), the name's length and the name, the next entry 4-byte aligned (0xFF
padding); an entry never crosses a sector (0xFF to the sector's end). Layout, from sector 33: every table (a folder's,
then its subfolders' in name order, depth first), then every file in one run of sectors (tables' order, each table's
files in name order; an empty file takes a sector too), zeros to each sector's end.

Two passes: the folder tree is listed into memory (names in one block, a few dozen bytes an entry: about 0.4 MB for
5,000 files, 1.6 MB for 20,000), every sector placed, then the image written in order, a MB at a time (the console's
disk is slow with small writes), files read a MB at a time into the same buffer. FATX can't hold a file of 4 GiB, so a bigger image is
written in parts (XISO_SPLIT_SIZE).
*/

#include "xisowrite.h"
#include "text.h"

#include <windows.h>

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#define SECTOR 2048
/* (the writes, and the file reads that fill them: a MB) */
#define BUFFER_SIZE (1ul << 20)
/* (sector 32 is the volume descriptor; the tables start after it) */
#define FIRST_SECTOR 33
/* 2001-11-15 00:00 UTC (Halo's and the Xbox's launch day) as a FILETIME: the volume's time (mkxiso.py's default --time),
so the same folder gives the same image */
#define LAUNCH_FILETIME ((1005782400ull + 11644473600ull) * 10000000ull)
#define NOT_FOLDER (-1L)
/* (the room a drive needs beyond the image: a cluster or so per part) */
#define ROOM_MARGIN (1ull << 20)

/* What isn't put on a disc: this console's own files (its logs, caches, what the installer keeps for itself) and
half-written ones. THE SAME LISTS ARE IN tools/mkxiso.py (LEFT_OUT, LEFT_OUT_INSIDE, LEFT_OUT_ENDS): change both
together. Names are compared without case; a name here is left out whether it's a file or a folder. Place "" is the
folder imaged; "updater" and "maps" are its updater\ and maps\ (only those, not folders of that name deeper down). */
static struct
{
	char const *place, *name;
} const left_out[] =
{
	{"", "oxbox_log.txt"},
	{"", "oxbox_log_previous.txt"},
	{"", "debug.txt"},
	{"", "opence_bot_log.txt"},
	{"", "maps_scan.bin"},
	{"", "links_scan.bin"},
	{"", "browse_tags.bin"},
	{"", "level_triangles.bin"},
	{"", "hmp_pictures.bin"},
	{"", "map_check.txt"},
	{"", "default_old.xbe"},
	{"", "h1u_building.txt"},
	{"", "perf"},
	{"", "screenshots"},
	{"updater", "installer.txt"},
	{"updater", "auto_update.txt"},
	{"updater", "update_continue.txt"},
	{"updater", "installer_log.txt"},
	{"updater", "scan_cache.bin"},
	{"updater", "installer_settings.txt"},
	{"updater", "installer_last.txt"},
	{"updater", "opence_download.oxpk"},
	{"updater", "opence_old.oxpk"},
	{"updater", "installer_old.xbe"},
	{"updater", "library_pictures.bin"},
	{"updater", "library_pictures.idx"},
	{"updater", "install_here.txt"},
	{"maps", "~visit"},
	{"maps", "hmp_write.tmp"},
};
/* and anywhere: a name holding one of these (a map's X.hmp_dl, X.hmp_old, X.hmp_prev), or ending in one of those */
static char const *const left_out_inside[] = {".hmp_"};
static char const *const left_out_ends[] = {".tmp", ".new"};

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

struct entry
{
	unsigned long name;      /* its name's offset in names */
	unsigned long size;      /* a file's bytes */
	unsigned long sector;    /* a file's first sector */
	unsigned long at;        /* its offset in its folder's table */
	long folder;             /* the folder it is, or NOT_FOLDER */
	unsigned char length;    /* its name's */
};

struct folder
{
	long parent;             /* -1: the folder imaged */
	unsigned long name;      /* (in names) */
	unsigned char length;
	char const *place;       /* its rules in left_out ("" the top, "updater", "maps"), or NULL: only the anywhere rules */
	unsigned long first, count;   /* its entries, sorted (left out and empty folders dropped) */
	unsigned long sector, size;   /* its table's */
};

struct image
{
	char top[MAX_PATH];      /* the folder imaged, no backslash at the end */
	struct entry *entries;
	unsigned long entry_count, entry_room;
	struct folder *folders;
	unsigned long folder_count, folder_room;
	char *names;
	unsigned long names_used, names_room;
	long *order;             /* the folders, in the order their tables are written */
	unsigned long order_count;
	unsigned long files;
	unsigned long table_most;   /* the biggest table's bytes */
	unsigned long long sectors; /* the image's */
	char *error;
	int error_size;
};

struct writer
{
	struct image *m;
	char const *base;
	unsigned char *buffer;
	unsigned long used;
	HANDLE file;
	int part, parts;              /* the part being written (from 0) and how many there are */
	unsigned long long part_left; /* what the part being written has still to take */
	unsigned long long done, total;
	xiso_write_progress progress;
	void *context;
	int cancelled;
};

static int lower(int c)
{
	return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static int upper(int c)
{
	return c >= 'a' && c <= 'z' ? c - 32 : c;
}

/* (a and b the same without case) */
static int same_name(char const *a, char const *b)
{
	for (; *a && *b; a++, b++)
	{
		if (lower((unsigned char)*a) != lower((unsigned char)*b))
			return 0;
	}
	return !*a && !*b;
}

static int holds(char const *name, char const *part)
{
	size_t n = strlen(part), i;
	for (; *name; name++)
	{
		for (i = 0; i < n && name[i] && lower((unsigned char)name[i]) == lower((unsigned char)part[i]); i++)
			;
		if (i == n)
			return 1;
	}
	return 0;
}

static int is_left_out(char const *place, char const *name)
{
	size_t n = strlen(name), k, i;
	if (place)
	{
		for (i = 0; i < COUNT(left_out); i++)
		{
			if (same_name(left_out[i].place, place) && same_name(left_out[i].name, name))
				return 1;
		}
	}
	for (i = 0; i < COUNT(left_out_inside); i++)
	{
		if (holds(name, left_out_inside[i]))
			return 1;
	}
	for (i = 0; i < COUNT(left_out_ends); i++)
	{
		k = strlen(left_out_ends[i]);
		if (n >= k && same_name(name + n - k, left_out_ends[i]))
			return 1;
	}
	return 0;
}

/* the place in left_out a folder in the top one has (name "updater": "updater"), or NULL */
static char const *place_named(char const *name)
{
	size_t i;
	for (i = 0; i < COUNT(left_out); i++)
	{
		if (left_out[i].place[0] && same_name(left_out[i].place, name))
			return left_out[i].place;
	}
	return NULL;
}

static int fail(struct image *m, char const *format, ...)
{
	va_list list;
	if (m->error && m->error_size > 0)
	{
		va_start(list, format);
		text_vprint(m->error, (size_t)m->error_size, format, list);
		va_end(list);
	}
	return 0;
}

/* *block with room for need things of each bytes (twice the room it had, or more): 1 if so */
static int grow(void **block, unsigned long *room, unsigned long need, size_t each)
{
	unsigned long more = *room ? *room : 64;
	void *p;
	if (need <= *room)
		return 1;
	while (more < need)
		more *= 2;
	if (!(p = realloc(*block, (size_t)more * each)))
		return 0;
	*block = p;
	*room = more;
	return 1;
}

static unsigned long long sectors_of(unsigned long long size)
{
	return (size + SECTOR - 1) / SECTOR;
}

/* folder f's path (top\a\b), in to (size bytes): its length, or -1 if it doesn't fit */
static int folder_path(struct image const *m, long f, char *to, size_t size)
{
	size_t n = strlen(m->top), at;
	long g;
	for (g = f; g > 0; g = m->folders[g].parent)
		n += 1 + m->folders[g].length;
	if (n + 1 > size)
		return -1;
	to[n] = 0;
	at = n;
	for (g = f; g > 0; g = m->folders[g].parent)
	{
		at -= m->folders[g].length;
		memcpy(to + at, m->names + m->folders[g].name, m->folders[g].length);
		to[--at] = '\\';
	}
	memcpy(to, m->top, strlen(m->top));
	return (int)n;
}

static char const *sorting_names;

/* (the kernel's order: names in upper case, byte by byte, a shorter name before a longer one it starts) */
static int by_name(void const *a, void const *b)
{
	struct entry const *x = (struct entry const *)a, *y = (struct entry const *)b;
	unsigned char const *p = (unsigned char const *)sorting_names + x->name;
	unsigned char const *q = (unsigned char const *)sorting_names + y->name;
	unsigned n = x->length < y->length ? x->length : y->length, i;
	for (i = 0; i < n; i++)
	{
		if (upper(p[i]) != upper(q[i]))
			return upper(p[i]) - upper(q[i]);
	}
	return (int)x->length - (int)y->length;
}

/* folder f's entries listed (what's left out isn't), sorted, its subfolders added to the folders to list: 1 if so */
static int list_folder(struct image *m, long f)
{
	WIN32_FIND_DATAA found;
	char path[MAX_PATH], pattern[MAX_PATH];
	HANDLE find;
	unsigned long first = m->entry_count, i;
	DWORD why;
	int n = folder_path(m, f, path, sizeof(path)), ok = 1;
	m->folders[f].first = first;
	m->folders[f].count = 0;
	if (n < 0 || (size_t)n + 2 >= sizeof(pattern))
		return fail(m, "A folder's path is too long: %s", n < 0 ? m->top : path);
	text_print(pattern, sizeof(pattern), "%s\\*", path);
	find = FindFirstFileA(pattern, &found);
	if (find == INVALID_HANDLE_VALUE)
	{
		/* (nothing in it: left out, as an empty folder can't be on the disc) */
		why = GetLastError();
		if (why == ERROR_FILE_NOT_FOUND || why == ERROR_NO_MORE_FILES)
			return 1;
		return fail(m, "Couldn't look in %s (error %lu).", path, (unsigned long)why);
	}
	do
	{
		char const *name = found.cFileName;
		size_t length = strlen(name), k;
		struct entry *e;
		if (!strcmp(name, ".") || !strcmp(name, "..") || is_left_out(m->folders[f].place, name))
			continue;
		for (k = 0; k < length && (unsigned char)name[k] < 0x80; k++)
			;
		if (k < length || length > 255)
		{
			ok = fail(m, "%s\\%s: a name on a disc must be plain letters (ASCII), at most 255 of them.", path, name);
			break;
		}
		if ((size_t)n + 1 + length >= MAX_PATH)
		{
			ok = fail(m, "A path is too long: %s\\%s", path, name);
			break;
		}
		if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && found.nFileSizeHigh)
		{
			ok = fail(m, "%s\\%s is 4 GB or more: a disc's files can't be.", path, name);
			break;
		}
		if (!grow((void **)&m->entries, &m->entry_room, m->entry_count + 1, sizeof(struct entry)) ||
			!grow((void **)&m->names, &m->names_room, m->names_used + (unsigned long)length + 1, 1))
		{
			ok = fail(m, "Not enough memory to list %s.", path);
			break;
		}
		e = &m->entries[m->entry_count++];
		memset(e, 0, sizeof(*e));
		e->name = m->names_used;
		e->length = (unsigned char)length;
		e->size = found.nFileSizeLow;
		/* (a folder's own record is made once its entries are sorted) */
		e->folder = (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? 0 : NOT_FOLDER;
		memcpy(m->names + m->names_used, name, length + 1);
		m->names_used += (unsigned long)length + 1;
	} while (FindNextFileA(find, &found));
	if (ok && (why = GetLastError()) != ERROR_NO_MORE_FILES)
		ok = fail(m, "Couldn't look through %s (error %lu).", path, (unsigned long)why);
	FindClose(find);
	if (!ok)
		return 0;
	m->folders[f].count = m->entry_count - first;
	sorting_names = m->names;
	qsort(m->entries + first, m->folders[f].count, sizeof(struct entry), by_name);
	for (i = first; i < m->entry_count; i++)
	{
		struct folder *d;
		if (m->entries[i].folder == NOT_FOLDER)
			continue;
		if (!grow((void **)&m->folders, &m->folder_room, m->folder_count + 1, sizeof(struct folder)))
			return fail(m, "Not enough memory to list %s.", path);
		d = &m->folders[m->folder_count];
		memset(d, 0, sizeof(*d));
		d->parent = f;
		d->name = m->entries[i].name;
		d->length = m->entries[i].length;
		d->place = f == 0 ? place_named(m->names + d->name) : NULL;
		m->entries[i].folder = (long)m->folder_count++;
	}
	return 1;
}

/* the entries lo..hi of folder d placed in its table from *at (preorder: the middle one, then those before it, then
those after; none across a sector): 1 if so */
static int place_entries(struct image *m, struct folder const *d, long lo, long hi, unsigned long *at)
{
	struct entry *e;
	unsigned long size;
	long mid;
	if (lo > hi)
		return 1;
	mid = (lo + hi) / 2;
	e = &m->entries[d->first + (unsigned long)mid];
	size = (14ul + e->length + 3) & ~3ul;
	if (*at / SECTOR != (*at + size - 1) / SECTOR)
		*at = (*at / SECTOR + 1) * SECTOR;
	if (*at / 4 > 0xFFFF)
		return 0;   /* (the links are 16-bit: a table of 256 KB at most) */
	e->at = *at;
	*at += size;
	return place_entries(m, d, lo, mid - 1, at) && place_entries(m, d, mid + 1, hi, at);
}

static void put16(unsigned char *p, unsigned long v)
{
	p[0] = (unsigned char)v;
	p[1] = (unsigned char)(v >> 8);
}

static void put32(unsigned char *p, unsigned long v)
{
	put16(p, v & 0xFFFF);
	put16(p + 2, v >> 16);
}

/* the entries lo..hi of folder d written in its table (0xFF where nothing is) */
static void table_fill(struct image const *m, struct folder const *d, long lo, long hi, unsigned char *table)
{
	struct entry const *e;
	unsigned char *p;
	long mid, left, right;
	if (lo > hi)
		return;
	mid = (lo + hi) / 2;
	left = lo <= mid - 1 ? (lo + mid - 1) / 2 : -1;
	right = mid + 1 <= hi ? (mid + 1 + hi) / 2 : -1;
	e = &m->entries[d->first + (unsigned long)mid];
	p = table + e->at;
	put16(p, left < 0 ? 0 : m->entries[d->first + (unsigned long)left].at / 4);
	put16(p + 2, right < 0 ? 0 : m->entries[d->first + (unsigned long)right].at / 4);
	if (e->folder != NOT_FOLDER)
	{
		put32(p + 4, m->folders[e->folder].sector);
		put32(p + 8, m->folders[e->folder].size);
		p[12] = 0x10;
	}
	else
	{
		put32(p + 4, e->sector);
		put32(p + 8, e->size);
		p[12] = 0x20;
	}
	p[13] = e->length;
	memcpy(p + 14, m->names + e->name, e->length);
	table_fill(m, d, lo, mid - 1, table);
	table_fill(m, d, mid + 1, hi, table);
}

static void image_free(struct image *m)
{
	free(m->entries);
	free(m->folders);
	free(m->names);
	free(m->order);
	m->entries = NULL;
	m->folders = NULL;
	m->names = NULL;
	m->order = NULL;
}

/* folder listed and every table and file placed in m: 1 if so (else m is freed and why is in m->error) */
static int image_read(struct image *m, char const *folder, char *error, int error_size)
{
	unsigned long long next = FIRST_SECTOR;
	unsigned long i, k, depth = 0;
	long *stack = NULL, f;
	DWORD attributes;
	size_t n;
	memset(m, 0, sizeof(*m));
	m->error = error;
	m->error_size = error_size;
	if (error && error_size > 0)
		error[0] = 0;
	n = strlen(folder);
	while (n && (folder[n - 1] == '\\' || folder[n - 1] == '/'))
		n--;
	if (!n || n >= sizeof(m->top))
		return fail(m, "That folder's path can't be used: %s", folder);
	memcpy(m->top, folder, n);
	m->top[n] = 0;
	attributes = GetFileAttributesA(m->top);
	if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY))
		return fail(m, "There's no folder %s.", m->top);

	/* every folder listed (the top first, then each folder's subfolders as they're found) */
	if (!grow((void **)&m->folders, &m->folder_room, 1, sizeof(struct folder)))
	{
		image_free(m);
		return fail(m, "Not enough memory.");
	}
	memset(&m->folders[0], 0, sizeof(m->folders[0]));
	m->folders[0].parent = -1;
	m->folders[0].place = "";
	m->folder_count = 1;
	for (f = 0; (unsigned long)f < m->folder_count; f++)
	{
		if (!list_folder(m, f))
		{
			image_free(m);
			return 0;
		}
	}
	/* folders with nothing in them dropped (XDVDFS has no empty folder), the deepest first, so one holding only
	empty ones goes too: a folder's subfolders always come after it */
	for (f = (long)m->folder_count; f-- > 0; )
	{
		struct folder *d = &m->folders[f];
		unsigned long kept = 0;
		for (i = 0; i < d->count; i++)
		{
			struct entry *e = &m->entries[d->first + i];
			if (e->folder != NOT_FOLDER && !m->folders[e->folder].count)
				continue;
			m->entries[d->first + kept++] = *e;
		}
		d->count = kept;
	}
	if (!m->folders[0].count)
	{
		image_free(m);
		return fail(m, "There's nothing in %s to put on a disc.", m->top);
	}
	for (i = 0; i < m->folders[0].count; i++)
	{
		struct entry const *e = &m->entries[m->folders[0].first + i];
		if (e->folder == NOT_FOLDER && same_name(m->names + e->name, "default.xbe"))
			break;
	}
	if (i == m->folders[0].count)
	{
		image_free(m);
		return fail(m, "There's no default.xbe in %s: a console would start nothing from its disc.", m->top);
	}

	/* the tables' order: a folder, then each of its subfolders' (with theirs) in name order */
	m->order = (long *)malloc(m->folder_count * sizeof(long));
	stack = (long *)malloc(m->folder_count * sizeof(long));
	if (!m->order || !stack)
	{
		free(stack);
		image_free(m);
		return fail(m, "Not enough memory.");
	}
	stack[depth++] = 0;
	while (depth)
	{
		struct folder const *d;
		f = stack[--depth];
		d = &m->folders[f];
		m->order[m->order_count++] = f;
		/* (pushed last to first: the first is taken next, with all of its own before the second) */
		for (i = d->count; i-- > 0; )
		{
			if (m->entries[d->first + i].folder != NOT_FOLDER)
				stack[depth++] = m->entries[d->first + i].folder;
		}
	}
	free(stack);

	/* the tables' sectors, then the files' */
	for (k = 0; k < m->order_count; k++)
	{
		struct folder *d = &m->folders[m->order[k]];
		unsigned long at = 0;
		char path[MAX_PATH];
		if (!place_entries(m, d, 0, (long)d->count - 1, &at))
		{
			folder_path(m, m->order[k], path, sizeof(path));
			image_free(m);
			return fail(m, "%s has too many files for a disc's folder.", path);
		}
		d->size = (unsigned long)sectors_of(at) * SECTOR;
		d->sector = (unsigned long)next;
		next += d->size / SECTOR;
		if (d->size > m->table_most)
			m->table_most = d->size;
	}
	for (k = 0; k < m->order_count; k++)
	{
		struct folder const *d = &m->folders[m->order[k]];
		for (i = 0; i < d->count; i++)
		{
			struct entry *e = &m->entries[d->first + i];
			unsigned long long used;
			if (e->folder != NOT_FOLDER)
				continue;
			e->sector = (unsigned long)next;
			used = sectors_of(e->size);
			next += used ? used : 1;   /* (an empty file takes a sector too) */
			m->files++;
			if (next > 0xFFFFFFFFull)
			{
				image_free(m);
				return fail(m, "%s is too big for a disc image.", m->top);
			}
		}
	}
	m->sectors = next;
	return 1;
}

int xiso_write_measure(char const *folder, unsigned long long *total, unsigned long *files, char *error, int error_size)
{
	struct image m;
	if (!image_read(&m, folder, error, error_size))
		return XISO_WRITE_FAILED;
	*total = m.sectors * SECTOR;
	if (files)
		*files = m.files;
	image_free(&m);
	return 0;
}

/* part i's name (temporary: with ".tmp" after it) */
static void part_name(struct writer const *w, int i, int temporary, char *to, size_t size)
{
	if (w->parts == 1)
		text_print(to, size, "%s.iso%s", w->base, temporary ? ".tmp" : "");
	else
		text_print(to, size, "%s.%d.iso%s", w->base, i + 1, temporary ? ".tmp" : "");
}

static int open_part(struct writer *w)
{
	char name[MAX_PATH];
	part_name(w, w->part, 1, name, sizeof(name));
	w->file = CreateFileA(name, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (w->file == INVALID_HANDLE_VALUE)
		return fail(w->m, "Couldn't make %s (error %lu).", name, (unsigned long)GetLastError());
	w->part_left = w->part < w->parts - 1 ? XISO_SPLIT_SIZE : w->total - XISO_SPLIT_SIZE * (unsigned long long)(w->parts - 1);
	return 1;
}

/* the buffer written out (final: all of it; else what's left at a part's end stays, to make whole MB writes in the next
part), then the progress told: 1 if so */
static int flush(struct writer *w, int final)
{
	char name[MAX_PATH];
	DWORD put;
	unsigned long n;
	while (w->used)
	{
		if (w->file == INVALID_HANDLE_VALUE && !open_part(w))
			return 0;
		n = w->used;
		if (n > w->part_left)
			n = (unsigned long)w->part_left;
		if (!WriteFile(w->file, w->buffer, n, &put, NULL) || put != n)
		{
			part_name(w, w->part, 1, name, sizeof(name));
			return fail(w->m, "Couldn't write %s (error %lu): is the drive full?", name, (unsigned long)GetLastError());
		}
		w->done += n;
		w->part_left -= n;
		if (!w->part_left)
		{
			CloseHandle(w->file);
			w->file = INVALID_HANDLE_VALUE;
			w->part++;
		}
		if (n < w->used)
		{
			memmove(w->buffer, w->buffer + n, w->used - n);
			w->used -= n;
			if (!final)
				break;
		}
		else
			w->used = 0;
	}
	if (w->progress && w->progress(w->context, w->done, w->total))
	{
		w->cancelled = 1;
		return fail(w->m, "Cancelled.");
	}
	return 1;
}

/* size bytes put in the image: from data, or of fill when data is NULL */
static int emit(struct writer *w, void const *data, int fill, unsigned long size)
{
	unsigned char const *from = (unsigned char const *)data;
	while (size)
	{
		unsigned long n = BUFFER_SIZE - w->used;
		if (n > size)
			n = size;
		if (from)
		{
			memcpy(w->buffer + w->used, from, n);
			from += n;
		}
		else
			memset(w->buffer + w->used, fill, n);
		w->used += n;
		size -= n;
		if (w->used == BUFFER_SIZE && !flush(w, 0))
			return 0;
	}
	return 1;
}

/* a file put in the image (size bytes, as it was listed) */
static int emit_file(struct writer *w, char const *path, unsigned long size)
{
	HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	DWORD high = 0, got;
	if (file == INVALID_HANDLE_VALUE)
		return fail(w->m, "Couldn't open %s (error %lu).", path, (unsigned long)GetLastError());
	if (GetFileSize(file, &high) != size || high)
	{
		CloseHandle(file);
		return fail(w->m, "%s changed while the image was being written: start it again.", path);
	}
	while (size)
	{
		unsigned long n = BUFFER_SIZE - w->used;
		if (n > size)
			n = size;
		if (!ReadFile(file, w->buffer + w->used, n, &got, NULL) || got != n)
		{
			CloseHandle(file);
			return fail(w->m, "Couldn't read %s (error %lu).", path, (unsigned long)GetLastError());
		}
		w->used += n;
		size -= n;
		if (w->used == BUFFER_SIZE && !flush(w, 0))
		{
			CloseHandle(file);
			return 0;
		}
	}
	CloseHandle(file);
	return 1;
}

/* the whole image written through w: 1 if so */
static int write_image(struct writer *w, unsigned char *scratch)
{
	struct image *m = w->m;
	char path[MAX_PATH], file[MAX_PATH];
	unsigned long i, k;
	unsigned long long time = LAUNCH_FILETIME;
	if (w->progress && w->progress(w->context, 0, w->total))
	{
		w->cancelled = 1;
		return fail(m, "Cancelled.");
	}
	if (!emit(w, NULL, 0, 32ul * SECTOR))
		return 0;
	memset(scratch, 0, SECTOR);
	memcpy(scratch, "MICROSOFT*XBOX*MEDIA", 20);
	put32(scratch + 0x14, m->folders[0].sector);
	put32(scratch + 0x18, m->folders[0].size);
	put32(scratch + 0x1C, (unsigned long)(time & 0xFFFFFFFFul));
	put32(scratch + 0x20, (unsigned long)(time >> 32));
	memcpy(scratch + 0x7EC, "MICROSOFT*XBOX*MEDIA", 20);
	if (!emit(w, scratch, 0, SECTOR))
		return 0;
	for (k = 0; k < m->order_count; k++)
	{
		struct folder const *d = &m->folders[m->order[k]];
		memset(scratch, 0xFF, d->size);
		table_fill(m, d, 0, (long)d->count - 1, scratch);
		if (!emit(w, scratch, 0, d->size))
			return 0;
	}
	for (k = 0; k < m->order_count; k++)
	{
		struct folder const *d = &m->folders[m->order[k]];
		folder_path(m, m->order[k], path, sizeof(path));
		for (i = 0; i < d->count; i++)
		{
			struct entry const *e = &m->entries[d->first + i];
			unsigned long long room;
			if (e->folder != NOT_FOLDER)
				continue;
			text_print(file, sizeof(file), "%s\\%s", path, m->names + e->name);
			room = sectors_of(e->size) * SECTOR;
			if (!room)
				room = SECTOR;
			if (!emit_file(w, file, e->size) || !emit(w, NULL, 0, (unsigned long)(room - e->size)))
				return 0;
		}
	}
	if (!flush(w, 1))
		return 0;
	if (w->done != w->total || w->part != w->parts)
		return fail(m, "The image came out the wrong size (%llu bytes of %llu).", w->done, w->total);
	return 1;
}

int xiso_write(char const *folder, char const *out_base, xiso_write_progress progress, void *context, char *error,
	int error_size)
{
	struct image m;
	struct writer w;
	char name[MAX_PATH], temporary[MAX_PATH];
	unsigned char *scratch = NULL;
	size_t n;
	int i, ok;
	if (!image_read(&m, folder, error, error_size))
		return XISO_WRITE_FAILED;
	memset(&w, 0, sizeof(w));
	w.m = &m;
	w.base = out_base;
	w.file = INVALID_HANDLE_VALUE;
	w.progress = progress;
	w.context = context;
	w.total = m.sectors * SECTOR;
	w.parts = w.total > XISO_SPLIT_SIZE ? (int)((w.total + XISO_SPLIT_SIZE - 1) / XISO_SPLIT_SIZE) : 1;
	n = strlen(m.top);
	ok = 1;
	if (strlen(out_base) + 16 >= MAX_PATH)
		ok = fail(&m, "The image's name is too long: %s", out_base);
	else if (strlen(out_base) > n && (out_base[n] == '\\' || out_base[n] == '/'))
	{
		/* (the image can't go inside the folder it's made of: the next image would hold this one) */
		char head[MAX_PATH];
		memcpy(head, out_base, n);
		head[n] = 0;
		if (same_name(head, m.top))
			ok = fail(&m, "The image can't be written inside the folder it's made of (%s).", m.top);
	}
	if (ok && out_base[0] && out_base[1] == ':')
	{
		ULARGE_INTEGER available, total, free_total;
		char root[4];
		root[0] = out_base[0], root[1] = ':', root[2] = '\\', root[3] = 0;
		if (GetDiskFreeSpaceExA(root, &available, &total, &free_total) && available.QuadPart < w.total + ROOM_MARGIN)
		{
			ok = fail(&m, "The image needs %lu MB free on %c:, which has %lu MB.",
				(unsigned long)((w.total + ROOM_MARGIN) >> 20), out_base[0], (unsigned long)(available.QuadPart >> 20));
		}
	}
	if (ok)
	{
		w.buffer = (unsigned char *)malloc(BUFFER_SIZE);
		scratch = (unsigned char *)malloc(m.table_most > SECTOR ? m.table_most : SECTOR);
		if (!w.buffer || !scratch)
			ok = fail(&m, "Not enough memory to write the image.");
	}
	if (ok)
		ok = write_image(&w, scratch);
	if (w.file != INVALID_HANDLE_VALUE)
		CloseHandle(w.file);
	free(w.buffer);
	free(scratch);
	if (ok)
	{
		/* the parts take their names (an older image of that name goes) */
		for (i = 0; i < w.parts && ok; i++)
		{
			part_name(&w, i, 0, name, sizeof(name));
			part_name(&w, i, 1, temporary, sizeof(temporary));
			DeleteFileA(name);
			if (!MoveFileA(temporary, name))
				ok = fail(&m, "Couldn't rename %s (error %lu).", temporary, (unsigned long)GetLastError());
		}
		if (!ok)
		{
			while (i-- > 0)
			{
				part_name(&w, i, 0, name, sizeof(name));
				DeleteFileA(name);
			}
		}
	}
	if (!ok)
	{
		for (i = 0; i < w.parts; i++)
		{
			part_name(&w, i, 1, temporary, sizeof(temporary));
			DeleteFileA(temporary);
		}
		image_free(&m);
		return w.cancelled ? XISO_WRITE_CANCELLED : XISO_WRITE_FAILED;
	}
	/* an older image's parts this one doesn't have (a whole <base>.iso when this one is split, <base>.N.iso beyond
	this one's parts): a loader shouldn't find the old next to the new */
	if (w.parts > 1)
	{
		text_print(name, sizeof(name), "%s.iso", out_base);
		DeleteFileA(name);
	}
	for (i = w.parts > 1 ? w.parts + 1 : 1; ; i++)
	{
		int gone;
		text_print(name, sizeof(name), "%s.%d.iso", out_base, i);
		gone = DeleteFileA(name);
		text_print(name, sizeof(name), "%s.%d.iso.tmp", out_base, i);
		gone |= DeleteFileA(name);
		if (!gone)
			break;
	}
	image_free(&m);
	return 0;
}
