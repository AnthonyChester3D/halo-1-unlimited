/*
OXBOX_LIBRARY.INC (included by oxbox_update.c: it's OXUPD's too, loaded while ONLINE PLAY's games list is up)

The map library in ONLINE PLAY (v1.224; docs/map_library.md, "Catalog format 2"): a PC game (a dedicated server's, an
OpenCE PC host's) on a Custom Edition or MCC map this Xbox has no port of is listed anyway when the library has that
map's port (its catalog's link: lines, Halo Map Porter's .h1ulink), and choosing it gets the port first, then joins.

- The catalog (catalog2.oxlb, signed with the library's key, pinned here as the installer's library_keys.txt has it)
  is fetched on the masters' thread before their lists, once a load of OXUPD (the list opened). Only the maps with a
  link are kept, with their packs' shared parts: a table on the game's heap, freed when OXUPD unloads.
- The games list asks it through three hooks of the game's image (hmp_links.c), set while OXUPD is loaded: whether a
  listing's map is the library's (listed), what a row says ("JOINING... 45%", "(failed) "), and A on a row
  (the map got first: the row says how far, then joined as if A had been pressed again).
- The download is the installer's (installer/library.c): the zip beside the map's folder, its size and SHA-256 checked
  against the signed catalog, unpacked into <folder>.hmp_dl\ (each file's CRC-32 checked, nothing outside the folder),
  the library's mark written, then swapped in. A pack's map brings its pack's shared part when it isn't here. The game
  skips .hmp_ folders, so a cut-off download is never half a map in the list; the installer tidies what it leaves.
- One TLS connection at a time: the download waits for the masters' thread.
- (v1.257) The library first in a lobby: a console joining a game on a folder map it hasn't asks the library for the
  host's map by its identity (map sharing's: hmp_share.c; the catalog's share: line) before the host. OXUPD is loaded
  for it alone (oxbox_sdk.c), the catalog read for that one map and its pack (a table of a few entries), and the zip
  unpacked into the host's folder for it, where map sharing would have put it (the library's mark only where the
  library itself puts it). Not there, or anything in the way, and the host sends it as before.
- (v1.260) Pictures: a listed game's map this Xbox hasn't shows the library's picture of it in the games list's panel.
  The pictures file is the installer's copy (<install>\updater\library_pictures.bin: the catalog's pictures: file,
  its size and SHA-256 checked as the catalog is read); missing or not the catalog's, it's got after the masters'
  lists, on their thread. The table: each map's picture by its library folder ("+Library/<item>", "+<pack>/<item>",
  else its folder's name alone) and its PC map (its links). The texture cache reads the picture from the file
  (hmp_maps.c), so nothing of it is in OXUPD when it unloads.
- opence.ini library_url = <address> asks a test library's catalog instead; library_unsigned = 1 takes it unsigned.
*/

/* ---------- the calls it makes into the game's image */

unsigned long hmp_links_hash(char const *name, int kind);
int hmp_links_kind(char const *name);
int hmp_links_have(char const *map);
int oxbox_online_stock_map(char const *map);
void hmp_maps_scan(void);
extern int (*oxbox_library_listed)(char const *map);
extern int (*oxbox_library_join)(char const *map, unsigned char const *identifier);
extern int (*oxbox_library_row)(unsigned char const *identifier, char const *map, unsigned short *name, int size);
extern int (*oxbox_library_picture)(char const *map, int *changed);

#define INVALID_HANDLE_VALUE_OX ((HANDLE)-1)
HANDLE NTAPI CreateFileA(const char *name, DWORD access, DWORD share, PVOID security, DWORD disposition, DWORD flags, HANDLE templ);
int NTAPI ReadFile(HANDLE file, PVOID buffer, DWORD size, DWORD *got, PVOID overlapped);
int NTAPI WriteFile(HANDLE file, const void *buffer, DWORD size, DWORD *put, PVOID overlapped);
DWORD NTAPI SetFilePointer(HANDLE file, LONG distance, LONG *high, DWORD method);
DWORD NTAPI GetFileSize(HANDLE file, DWORD *high);
HANDLE NTAPI FindFirstFileA(const char *pattern, PVOID data);
int NTAPI FindNextFileA(HANDLE handle, PVOID data);
int NTAPI DeleteFileA(const char *name);
int NTAPI MoveFileA(const char *from, const char *to);
int NTAPI CreateDirectoryA(const char *name, PVOID security);
int NTAPI RemoveDirectoryA(const char *name);
DWORD NTAPI GetFileAttributesA(const char *name);
int NTAPI GetDiskFreeSpaceExA(const char *root, LARGE_INTEGER *available, LARGE_INTEGER *total, LARGE_INTEGER *free);

#define LIB_GENERIC_READ 0x80000000ul
#define LIB_GENERIC_WRITE 0x40000000ul
#define LIB_FILE_SHARE_READ 1
#define LIB_OPEN_EXISTING 3
#define LIB_CREATE_ALWAYS 2
#define LIB_FILE_ATTRIBUTE_NORMAL 0x80
#define LIB_FILE_ATTRIBUTE_DIRECTORY 0x10
#define LIB_NO_ATTRIBUTES 0xFFFFFFFFul
/* (WIN32_FIND_DATA on the Xbox: the attributes at 0, the name at 0x2c, as oxbox_ftp.c reads it) */
#define LIB_FIND_SIZE 0x200
#define LIB_FIND_ATTRIBUTES(f) (*(DWORD *)((f) + 0x00))
#define LIB_FIND_NAME(f) ((char *)((f) + 0x2c))

#define Z_PREFIX
#include "../../third_party/zlib/zlib.h"

/* ---------- constants */

#define LIBRARY_DEFAULT_URL "https://github.com/h1u-librarian/map-library/releases/latest/download/catalog2.oxlb"
#define LIBRARY_SIGNED_PREFIX "Halo 1 Unlimited map library, signed\n"
/* (the library's key: installer/library_keys.txt's "library c611a9717069945a c4718d4f...") */
#define LIBRARY_KEY_ID "c611a9717069945a"
#define LIBRARY_KEY "c4718d4f5bbb57202108d77d4715f5a54dfdccf3cd6b5a8320fbb73d6856151c"
/* (v1.307: a disc's game: the hard drive's folder for the maps added to it, oxbox_disc_home's maps; its pictures in T:) */
extern int oxbox_disc;
extern char oxbox_disc_home[];
static char const *library_maps(void)
{
	static char path[80];

	if (!oxbox_disc)
		return "D:\\maps";
	if (!path[0])
		halo_linux_snprintf(path, sizeof(path), "%smaps", oxbox_disc_home);
	return path;
}
#define LIBRARY_MARK "library.oxl"
#define LIBRARY_PACK_MARK "library_pack.oxl"
#define LIBRARY_PICTURES_FOLDER (oxbox_disc ? "T:" : "D:\\updater")
#define LIBRARY_PICTURES (oxbox_disc ? "T:\\library_pictures.bin" : "D:\\updater\\library_pictures.bin")
#define LIBRARY_PICTURES_DOWNLOAD (oxbox_disc ? "T:\\library_pictures.bin.hmp_dl" : "D:\\updater\\library_pictures.bin.hmp_dl")
/* (v1.260: which folder maps it has pictures of, kept beside it for the games lists without this section: system
link's, and ONLINE PLAY's before the catalog is in. oxbox_menus.c reads it: "OXLI", u32 1, u32 the pictures file's
size, u32 count, then count x {u32 folder hash, item hash, cut folder hash, picture}: struct library_picture's) */
#define LIBRARY_PICTURES_INDEX (oxbox_disc ? "T:\\library_pictures.idx" : "D:\\updater\\library_pictures.idx")
#define LIBRARY_PICTURES_INDEX_NEW (oxbox_disc ? "T:\\library_pictures.idx.new" : "D:\\updater\\library_pictures.idx.new")

enum
{
	LIBRARY_MOST_CATALOG = 768 * 1024,
	LIBRARY_MOST_MAPS = 192,
	LIBRARY_MOST_LINKS = 256,
	LIBRARY_PIECE = 32 * 1024,
	LIBRARY_MOST_NAME = 84,
	LIBRARY_MOST_PICTURES = 1024,
	LIBRARY_ADVERT_KEY = 18,         /* (a linked game's "+folder" in a dedicated server's games list advert, cut to this:
	                                    halo_port_limits.h's HALO_PORT_ADVERTISED_LINKED_KEY_SIZE) */
	LIBRARY_MOST_PICTURES_FILE = 1024 * 16384 + 12
};

/* (v1.260: the pictures file: 0 not looked at; 1 the catalog's, here; 2 to get (after the masters' lists); 3 not
this load) */
enum { PICTURES_UNKNOWN, PICTURES_HERE, PICTURES_TO_GET, PICTURES_NOT };

enum { LIB_NONE, LIB_RUNNING, LIB_DONE, LIB_FAILED, LIB_NOT_THERE };
enum { LIBRARY_LOBBY_MAPS = 4 };

/* ---------- structures */

struct library_map
{
	char name[49];
	char item[32];
	char pack[32];               /* (a pack's map: its pack's folder; a pack itself: "") */
	char file[200];
	unsigned long size, unpacked;
	unsigned char sha256[32];
	char shared_file[48];        /* (a pack: its .shared file's name) */
	short pack_index;            /* (a pack's map: its pack's entry here, -1 none) */
	char is_pack;
	char has_share;              /* (v1.257) share: its map sharing identity (hmp_share.c's: size, checksum) */
	unsigned long share_size, share_chk;
	short picture;               /* (v1.260) its picture in the pictures file, -1 none */
};

/* (v1.260) a map's picture by its library folder: "library/<item>" or "<pack>/<item>", and its item alone (lower case,
hashed) */
struct library_picture
{
	unsigned long key_hash, leaf_hash, cut_hash;   /* (cut: its first LIBRARY_ADVERT_KEY - 1 characters) */
	short picture;
};

struct library_link
{
	short kind;                  /* (hmp_links.c's: 1 a Custom Edition map, 2 an MCC map) */
	short map;
	unsigned long name_hash, leaf_hash;
};

/* ---------- globals (OXUPD's) */

static struct
{
	int fetched;                     /* (0 not yet; 1 the table's in; 2 couldn't: not asked again this load) */
#if defined(OXBOX_LIBRARY_TEST)
	char test_get[160];              /* (lab: opence.ini library_test_get = <PC map name>: got once the list's in) */
#endif
	char url[512];
	int allow_unsigned;
	char base[512];
	struct library_map *maps;
	long map_count;
	struct library_link *links;
	long link_count;
	/* (v1.260) the pictures */
	struct library_picture *pictures;
	long picture_count;
	char pictures_file[64];
	unsigned long pictures_size;
	unsigned char pictures_sha256[32];
	int pictures_state, pictures_changed;
	/* the download: one at a time */
	HANDLE thread;
	volatile long state, stop;
	volatile unsigned long done, total;
	long map;
	unsigned char identifier[6];
	int joined;
	char error[128];
	char reply[8193];
	char where[2048];
	/* (v1.257) a lobby's map: 1 its map looked for (by identity), 2 its pack; dest: the folder it goes in ("" the
	library's own) */
	int lobby;
	unsigned long want_size, want_chk;
	char want_pack[32];
	char dest[64];
} library;

static int library_join_hook(char const *map, unsigned char const *identifier);
static void library_pictures_look(void);

/* ---------- opence.ini (a test library) */

static void library_settings(void)
{
	HANDLE file = CreateFileA("D:\\opence.ini", LIB_GENERIC_READ, LIB_FILE_SHARE_READ, NULL, LIB_OPEN_EXISTING, 0, NULL);
	char text[4096], *line, *end;
	DWORD got = 0;

	strcpy(library.url, LIBRARY_DEFAULT_URL);
	library.allow_unsigned = 0;
	if (file == INVALID_HANDLE_VALUE_OX)
		return;
	if (!ReadFile(file, text, sizeof(text) - 1, &got, NULL))
		got = 0;
	CloseHandle(file);
	text[got] = 0;
	for (line = text; *line; line = end)
	{
		char *value;
		size_t length;

		end = line + strcspn(line, "\r\n");
		length = (size_t)(end - line);
		end += strspn(end, "\r\n");
		while (*line == ' ' || *line == '\t')
			line++, length--;
		if (length > 11 && !strncmp(line, "library_url", 11) && (value = memchr(line, '=', length)) != NULL)
		{
			size_t n;

			for (value++; *value == ' '; value++)
				;
			n = (size_t)(line + length - value);
			while (n && (value[n - 1] == ' ' || value[n - 1] == '\t'))
				n--;
			if (n && n < sizeof(library.url))
			{
				memcpy(library.url, value, n);
				library.url[n] = 0;
			}
		}
		else if (length > 16 && !strncmp(line, "library_unsigned", 16) && (value = memchr(line, '=', length)) != NULL)
		{
			for (value++; *value == ' '; value++)
				;
			library.allow_unsigned = *value == '1';
		}
#if defined(OXBOX_LIBRARY_TEST)
		else if (length > 16 && !strncmp(line, "library_test_get", 16) && (value = memchr(line, '=', length)) != NULL)
		{
			size_t n;

			for (value++; *value == ' '; value++)
				;
			n = (size_t)(line + length - value);
			if (n < sizeof(library.test_get))
			{
				memcpy(library.test_get, value, n);
				library.test_get[n] = 0;
			}
		}
#endif
	}
}

/* ---------- HTTP: a GET, its body to put (HTTP/1.0: no chunks), following redirects */

static int library_get_url(char const *url, int (*put)(void *context, unsigned char const *data, unsigned long size),
	void *context, unsigned long most, volatile long *stop)
{
	int redirects;

	if (strlen(url) >= sizeof(library.where))
		return 1;
	strcpy(library.where, url);
	for (redirects = 0; redirects < UPDATE_MOST_REDIRECTS; redirects++)
	{
		struct update_connection c;
		char host[256], *path, *slash, request[2560], *end;
		unsigned short port = 443;
		int tls, size = 0, n, status;
		char const *rest;
		unsigned long length = 0, got = 0;
		char *said_length;

		if (!strncmp(library.where, "https://", 8))
			tls = 1, rest = library.where + 8;
		else if (!strncmp(library.where, "http://", 7))
			tls = 0, port = 80, rest = library.where + 7;
		else
			return 1;
		slash = strchr(rest, '/');
		n = slash ? (int)(slash - rest) : (int)strlen(rest);
		if (n <= 0 || n >= (int)sizeof(host))
			return 1;
		memcpy(host, rest, (size_t)n);
		host[n] = 0;
		path = slash ? slash : "/";
		{
			char *colon = strchr(host, ':');

			if (colon)
			{
				*colon = 0;
				port = (unsigned short)strtoul(colon + 1, NULL, 10);
			}
		}
		if (update_open(&c, host, port, tls, stop))
			return 1;
		n = halo_linux_snprintf(request, sizeof(request),
			"GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: Halo1Unlimited\r\nAccept: */*\r\nConnection: close\r\n\r\n", path, host);
		if (n <= 0 || n >= (int)sizeof(request) || update_write(&c, request, (unsigned long)n))
		{
			update_close(&c);
			return 1;
		}
		for (;;)
		{
			n = update_read(&c, (unsigned char *)library.reply + size, sizeof(library.reply) - 1 - size);
			if (n <= 0)
				break;
			size += n;
			library.reply[size] = 0;
			if (strstr(library.reply, "\r\n\r\n") || size >= (int)sizeof(library.reply) - 1)
				break;
		}
		library.reply[size] = 0;
		end = strstr(library.reply, "\r\n\r\n");
		if (!end || strncmp(library.reply, "HTTP/1.", 7) || size < 12)
		{
			update_close(&c);
			return 1;
		}
		status = (int)strtoul(library.reply + 9, NULL, 10);
		*end = 0;
		if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308)
		{
			char *location = update_header(library.reply, "location:");
			char next[sizeof(library.where)];

			update_close(&c);
			if (!location || strlen(location) + 16 + strlen(host) >= sizeof(next))
				return 1;
			if (location[0] == '/')
				halo_linux_snprintf(next, sizeof(next), "%s://%s%s", tls ? "https" : "http", host, location);
			else
				strcpy(next, location);
			strcpy(library.where, next);
			continue;
		}
		if (status != 200)
		{
			platform_log("library: %s says %d", host, status);
			update_close(&c);
			return 1;
		}
		said_length = update_header(library.reply, "content-length:");
		if (said_length)
			length = strtoul(said_length, NULL, 10);
		if (length > most)
		{
			update_close(&c);
			return 1;
		}
		{
			int body_at = (int)(end + 4 - library.reply), have = size - body_at;

			if (have > 0)
			{
				if (put(context, (unsigned char const *)library.reply + body_at, (unsigned long)have))
				{
					update_close(&c);
					return 1;
				}
				got += (unsigned long)have;
			}
			for (;;)
			{
				if (*stop)
				{
					update_close(&c);
					return 1;
				}
				n = update_read(&c, (unsigned char *)library.reply, sizeof(library.reply) - 1);
				if (n < 0)
				{
					update_close(&c);
					return 1;
				}
				if (!n)
					break;
				if (got + (unsigned long)n > most || put(context, (unsigned char const *)library.reply, (unsigned long)n))
				{
					update_close(&c);
					return 1;
				}
				got += (unsigned long)n;
				if (length && got >= length)
					break;
			}
		}
		update_close(&c);
		return length && got != length;
	}
	return 1;
}

/* ---------- the catalog */

struct library_grow
{
	unsigned char *data;
	unsigned long size, room;
};

static int library_grow_put(void *context, unsigned char const *data, unsigned long size)
{
	struct library_grow *g = (struct library_grow *)context;

	if (g->size + size > g->room)
	{
		unsigned long room = g->room ? g->room * 2 : 64 * 1024;
		unsigned char *more;

		while (room < g->size + size)
			room *= 2;
		if (room > LIBRARY_MOST_CATALOG + sizeof(LIBRARY_SIGNED_PREFIX))
			return 1;
		more = (unsigned char *)realloc(g->data, room);
		if (!more)
			return 1;
		g->data = more;
		g->room = room;
	}
	memcpy(g->data + g->size, data, size);
	g->size += size;
	return 0;
}

static int library_hex(int c)
{
	return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

static int library_digest(char const *text, int length, unsigned char *digest)
{
	int k;

	if (length != 64)
		return 0;
	for (k = 0; k < 64; k++)
	{
		int v = library_hex(text[k]);

		if (v < 0)
			return 0;
		digest[k / 2] = (unsigned char)(k & 1 ? digest[k / 2] | v : v << 4);
	}
	return 1;
}

static void library_copy(char *to, int size, char const *value, int length)
{
	if (length > size - 1)
		length = size - 1;
	memcpy(to, value, (size_t)length);
	to[length] = 0;
}

/* a value's nth word (from 0): its length, 0 none */
static int library_word(char const *value, int length, int nth, char const **word)
{
	int at = 0, start;

	for (;;)
	{
		while (at < length && value[at] == ' ')
			at++;
		if (at >= length)
			return 0;
		start = at;
		while (at < length && value[at] != ' ')
			at++;
		if (!nth--)
		{
			*word = value + start;
			return at - start;
		}
	}
}

/* one item's lines (from item: to before the next) made a map (with its links) or a pack; FALSE: the table's full */
/* (v1.260) a folder's name hashed for the pictures' table: lower case, '\\' as '/', length characters (-1: all) */
static unsigned long library_name_hash(unsigned long hash, char const *name, int length)
{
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

static int library_take(char const *lines, char const *end)
{
	struct library_map entry;
	char const *line;
	int is_pack = 0, has_link = 0;
	long k;

	memset(&entry, 0, sizeof(entry));
	entry.pack_index = -1;
	entry.picture = -1;
	for (line = lines; line < end;)
	{
		char const *next = memchr(line, '\n', (size_t)(end - line)), *colon, *value;
		int key_length, length;

		if (!next)
			next = end;
		colon = memchr(line, ':', (size_t)(next - line));
		if (colon)
		{
			key_length = (int)(colon - line);
			for (value = colon + 1; value < next && *value == ' '; value++)
				;
			length = (int)(next - value);
			while (length && (value[length - 1] == '\r' || value[length - 1] == ' '))
				length--;
			if (key_length == 4 && !strncmp(line, "item", 4))
				library_copy(entry.item, sizeof(entry.item), value, length);
			else if (key_length == 4 && !strncmp(line, "name", 4))
				library_copy(entry.name, sizeof(entry.name), value, length);
			else if (key_length == 4 && !strncmp(line, "pack", 4))
				library_copy(entry.pack, sizeof(entry.pack), value, length);
			else if (key_length == 4 && !strncmp(line, "kind", 4))
				is_pack = length == 4 && !strncmp(value, "pack", 4);
			else if (key_length == 4 && !strncmp(line, "file", 4))
				library_copy(entry.file, sizeof(entry.file), value, length);
			else if (key_length == 4 && !strncmp(line, "size", 4))
				entry.size = strtoul(value, NULL, 10);
			else if (key_length == 8 && !strncmp(line, "unpacked", 8))
				entry.unpacked = strtoul(value, NULL, 10);
			else if (key_length == 6 && !strncmp(line, "sha256", 6))
				library_digest(value, length, entry.sha256);
			else if (key_length == 6 && !strncmp(line, "shared", 6))
			{
				char const *w;
				int n;

				if ((n = library_word(value, length, 0, &w)) != 0)
					library_copy(entry.file, sizeof(entry.file), w, n);
				if (library_word(value, length, 1, &w))
					entry.size = strtoul(w, NULL, 10);
				if (library_word(value, length, 2, &w))
					entry.unpacked = strtoul(w, NULL, 10);
				if ((n = library_word(value, length, 3, &w)) != 0)
					library_digest(w, n, entry.sha256);
			}
			else if (key_length == 10 && !strncmp(line, "sharedfile", 10) && !entry.shared_file[0])
				library_copy(entry.shared_file, sizeof(entry.shared_file), value, length);
			else if (key_length == 4 && !strncmp(line, "link", 4))
				has_link = 1;
			else if (key_length == 7 && !strncmp(line, "picture", 7) && length > 0)
				entry.picture = (short)strtoul(value, NULL, 10);
			else if (key_length == 5 && !strncmp(line, "share", 5))
			{
				char const *w;

				if (library_word(value, length, 0, &w))
					entry.share_size = strtoul(w, NULL, 10);
				if (library_word(value, length, 1, &w))
					entry.share_chk = strtoul(w, NULL, 16);
				entry.has_share = entry.share_size != 0;
			}
		}
		line = next + 1;
	}
	if (!entry.item[0] || strchr(entry.item, '\\') || strchr(entry.item, '/') || strstr(entry.item, "..") ||
		strchr(entry.pack, '\\') || strchr(entry.pack, '/') || strstr(entry.pack, "..") || strstr(entry.file, ".."))
	{
		return 1;
	}
	/* (v1.260: every map's picture, linked or not: a folder map's game on an Xbox or an H1U server names it so) */
	if (!library.lobby && !is_pack && library.pictures && entry.picture >= 0 && entry.picture < LIBRARY_MOST_PICTURES &&
		library.picture_count < LIBRARY_MOST_PICTURES)
	{
		struct library_picture *picture = &library.pictures[library.picture_count++];
		char folder[80];

		halo_linux_snprintf(folder, sizeof(folder), "%s/%s", entry.pack[0] ? entry.pack : "library", entry.item);
		picture->key_hash = library_name_hash(2166136261ul, folder, -1);
		picture->cut_hash = library_name_hash(2166136261ul, folder, LIBRARY_ADVERT_KEY - 1);
		picture->leaf_hash = library_name_hash(2166136261ul, entry.item, -1);
		picture->picture = entry.picture;
	}
	if (library.lobby == 1)
	{
		/* (a lobby's: only the map whose identity is the host's) */
		if (is_pack || !entry.has_share || entry.share_size != library.want_size || entry.share_chk != library.want_chk ||
			!entry.file[0] || !entry.size)
			return 1;
		strcpy(library.want_pack, entry.pack);
	}
	else if (library.lobby == 2)
	{
		if (!is_pack || strcmp(entry.item, library.want_pack))
			return 1;                  /* (...then its pack alone) */
	}
	else if (!is_pack && (!has_link || !entry.file[0] || !entry.size))
		return 1;                      /* (a map no PC game plays as: not this table's) */
	if (library.map_count >= LIBRARY_MOST_MAPS)
		return 0;
	if (!entry.name[0])
		strcpy(entry.name, entry.item);
	entry.is_pack = (char)is_pack;
	if (is_pack)
		entry.pack[0] = 0;
	k = library.map_count++;
	library.maps[k] = entry;
	/* (its links: each ce / mcc line, its PC map's name hashed as hmp_links.c hashes a link's) */
	for (line = lines; !is_pack && !library.lobby && line < end;)
	{
		char const *next = memchr(line, '\n', (size_t)(end - line)), *value, *w;
		int length, n;
		char name[160];

		if (!next)
			next = end;
		if (next - line > 6 && !strncmp(line, "link: ", 6) && library.link_count < LIBRARY_MOST_LINKS)
		{
			value = line + 6;
			length = (int)(next - value);
			while (length && (value[length - 1] == '\r' || value[length - 1] == ' '))
				length--;
			if ((n = library_word(value, length, 1, &w)) != 0 && n < (int)sizeof(name))
			{
				struct library_link *link = &library.links[library.link_count];
				int kind;

				memcpy(name, w, (size_t)n);
				name[n] = 0;
				kind = hmp_links_kind(name);
				if (kind == 1 || kind == 2)
				{
					link->kind = (short)kind;
					link->map = (short)k;
					link->name_hash = hmp_links_hash(name, kind);
					link->leaf_hash = hmp_links_hash(name, 2);
					library.link_count++;
				}
			}
		}
		line = next + 1;
	}
	return 1;
}

static void library_free(void)
{
	if (library.maps)
		free(library.maps);
	if (library.links)
		free(library.links);
	if (library.pictures)
		free(library.pictures);
	library.maps = NULL;
	library.links = NULL;
	library.pictures = NULL;
	library.map_count = library.link_count = library.picture_count = 0;
}

/* the catalog fetched, checked and its linked maps taken (on the masters' thread) */
static void library_fetch(volatile long *stop)
{
	struct library_grow g = {NULL, 0, 0};
	unsigned long prefix = sizeof(LIBRARY_SIGNED_PREFIX) - 1, text_size, at, count, k;
	unsigned char *data;
	int good = 0;
	unsigned long start = GetTickCount();
	char *text, *end, *line, *item_at = NULL;

	library_settings();
	library.fetched = 2;
	{
		char const *slash = strrchr(library.url, '/');
		size_t n = slash ? (size_t)(slash - library.url) + 1 : 0;

		memcpy(library.base, library.url, n);
		library.base[n] = 0;
	}
	/* (the prefix the signature covers goes first: the catalog read in after it) */
	if (library_grow_put(&g, (unsigned char const *)LIBRARY_SIGNED_PREFIX, prefix) ||
		library_get_url(library.url, library_grow_put, &g, LIBRARY_MOST_CATALOG, stop))
	{
		platform_log("library: no list from %s", library.url);
		free(g.data);
		return;
	}
	data = g.data + prefix;
	if (g.size - prefix < 12 || memcmp(data, "OXLB", 4) || update_u32(data + 4) != 2 ||
		(text_size = update_u32(data + 8)) > g.size - prefix - 12)
	{
		platform_log("library: what %s sent isn't a library list this reads", library.url);
		free(g.data);
		return;
	}
	at = 12 + text_size;
	if (g.size - prefix >= at + 8 && !memcmp(data + at, "OXSG", 4) && (count = update_u32(data + at + 4)) <= 8 &&
		g.size - prefix == at + 8 + count * 72)
	{
		unsigned char key[32], id[8];

		for (k = 0; k < 32; k++)
			key[k] = (unsigned char)(library_hex(LIBRARY_KEY[2 * k]) << 4 | library_hex(LIBRARY_KEY[2 * k + 1]));
		for (k = 0; k < 8; k++)
			id[k] = (unsigned char)(library_hex(LIBRARY_KEY_ID[2 * k]) << 4 | library_hex(LIBRARY_KEY_ID[2 * k + 1]));
		for (k = 0; k < count && !good; k++)
		{
			unsigned char const *s = data + at + 8 + k * 72;

			if (!memcmp(s, id, 8) && p2p_ed25519_verify(key, g.data, (int)(prefix + at), s + 8))
				good = 1;
		}
	}
	if (!good && !library.allow_unsigned)
	{
		platform_log("library: the list from %s isn't signed by the library's key: not taken", library.url);
		free(g.data);
		return;
	}
	library.maps = (struct library_map *)malloc((library.lobby ? LIBRARY_LOBBY_MAPS : LIBRARY_MOST_MAPS) *
		sizeof(struct library_map));
	library.links = (struct library_link *)malloc((library.lobby ? 1 : LIBRARY_MOST_LINKS) * sizeof(struct library_link));
	if (!library.lobby)
		library.pictures = (struct library_picture *)malloc(LIBRARY_MOST_PICTURES * sizeof(struct library_picture));
	if (!library.maps || !library.links)
	{
		library_free();
		free(g.data);
		return;
	}
	text = (char *)data + 12;
	end = text + text_size;
	library.want_pack[0] = 0;
	/* (v1.260: the catalog's pictures file, a line before its items: "pictures: <file> <bytes> <SHA-256>") */
	library.pictures_file[0] = 0;
	for (line = text; !library.lobby && line < end;)
	{
		char *next = memchr(line, '\n', (size_t)(end - line));
		char const *w;
		int length, n;

		if (!next)
			next = end;
		length = (int)(next - line);
		while (length && (line[length - 1] == '\r' || line[length - 1] == ' '))
			length--;
		if (length >= 6 && !strncmp(line, "item: ", 6))
			break;
		if (length > 10 && !strncmp(line, "pictures: ", 10) &&
			(n = library_word(line + 10, length - 10, 0, &w)) != 0 && n < (int)sizeof(library.pictures_file))
		{
			char const *size_word, *sha_word;
			int sha_length;

			library_copy(library.pictures_file, sizeof(library.pictures_file), w, n);
			if (strchr(library.pictures_file, '/') || strchr(library.pictures_file, '\\') ||
				strstr(library.pictures_file, "..") || !library_word(line + 10, length - 10, 1, &size_word) ||
				(sha_length = library_word(line + 10, length - 10, 2, &sha_word)) != 64 ||
				!library_digest(sha_word, sha_length, library.pictures_sha256))
				library.pictures_file[0] = 0;
			else
				library.pictures_size = strtoul(size_word, NULL, 10);
		}
		line = next + 1;
	}
lobby_pack:
	item_at = NULL;
	for (line = text; line <= end;)
	{
		char *next = line < end ? memchr(line, '\n', (size_t)(end - line)) : NULL;

		if (!next)
			next = end;
		if (line == end || (next - line >= 6 && !strncmp(line, "item: ", 6)))
		{
			if (item_at && !library_take(item_at, line))
				break;
			item_at = line == end ? NULL : line;
		}
		if (line == end)
			break;
		line = next + 1;
		if (line > end)
			line = end;
	}
	/* (a lobby's map in a pack: the pack's entry too, a second pass) */
	if (library.lobby == 1 && library.map_count && library.want_pack[0])
	{
		library.lobby = 2;
		goto lobby_pack;
	}
	free(g.data);
	/* (each pack's map to its pack: one whose pack isn't here can't be got) */
	for (k = 0; k < (unsigned long)library.map_count; k++)
	{
		struct library_map *m = &library.maps[k];
		long p;

		if (!m->pack[0])
			continue;
		for (p = 0; p < library.map_count; p++)
			if (library.maps[p].is_pack && !strcmp(library.maps[p].item, m->pack))
				m->pack_index = (short)p;
	}
	library.fetched = 1;
	library_pictures_look();
	platform_log("library: %ld maps PC games play as, %ld links, %ld pictures (%s), in %lu ms", library.map_count,
		library.link_count, library.pictures_state == PICTURES_HERE ? library.picture_count : 0,
		good ? "signed" : "NOT signed: a test library", GetTickCount() - start);
#if defined(OXBOX_LIBRARY_TEST)
	{
		static unsigned char const nobody[6] = {0x4c, 0x41, 0x42, 0, 0, 1};

		if (library.test_get[0])
			platform_log("library: lab: getting %s: %d", library.test_get, library_join_hook(library.test_get, nobody));
	}
#endif
}

/* the library's map for a PC game's map name (an online listing's: its last part alone; a game's settings': whole),
-1 none */
static long library_find(char const *map)
{
	int kind;
	unsigned long hash;
	long k;

	if (library.fetched != 1 || !map || !map[0] || map[0] == '+')
		return -1;
	kind = hmp_links_kind(map);
	hash = hmp_links_hash(map, kind ? kind : 2);
	for (k = 0; k < library.link_count; k++)
	{
		struct library_link const *link = &library.links[k];
		struct library_map const *m = &library.maps[link->map];

		if (m->pack[0] && m->pack_index < 0)
			continue;
		if (kind ? link->kind == kind && link->name_hash == hash : link->leaf_hash == hash)
			return link->map;
	}
	return -1;
}

/* ---------- the download (installer/library.c's, in the game) */

static voidpf library_zalloc(voidpf opaque, uInt items, uInt size)
{
	void *p = malloc((size_t)items * size);

	(void)opaque;
	if (p)
		memset(p, 0, (size_t)items * size);
	return p;
}

static void library_zfree(voidpf opaque, voidpf address)
{
	(void)opaque;
	free(address);
}

static int library_read_at(HANDLE file, unsigned long at, void *buffer, unsigned long size)
{
	LONG high = 0;
	DWORD got = 0;

	SetFilePointer(file, (LONG)at, &high, 0);
	return ReadFile(file, buffer, size, &got, NULL) && got == size;
}

static int library_is_folder(char const *path)
{
	DWORD a = GetFileAttributesA(path);

	return a != LIB_NO_ATTRIBUTES && (a & LIB_FILE_ATTRIBUTE_DIRECTORY);
}

static void library_delete_tree(char const *folder, int depth)
{
	char pattern[320], path[320];
	unsigned char *find = (unsigned char *)malloc(LIB_FIND_SIZE);
	HANDLE handle;

	if (!find)
		return;
	halo_linux_snprintf(pattern, sizeof(pattern), "%s\\*", folder);
	handle = FindFirstFileA(pattern, find);
	if (handle != INVALID_HANDLE_VALUE_OX)
	{
		do
		{
			char const *name = LIB_FIND_NAME(find);

			if (!strcmp(name, ".") || !strcmp(name, ".."))
				continue;
			halo_linux_snprintf(path, sizeof(path), "%s\\%s", folder, name);
			if (LIB_FIND_ATTRIBUTES(find) & LIB_FILE_ATTRIBUTE_DIRECTORY)
			{
				if (depth > 0)
					library_delete_tree(path, depth - 1);
			}
			else
				DeleteFileA(path);
		}
		while (FindNextFileA(handle, find));
		CloseHandle(handle);
	}
	free(find);
	RemoveDirectoryA(folder);
}

/* a name in the zip: a file of the folder's, or of one folder in it ("x/y") */
static int library_zip_name_ok(char const *name)
{
	char const *slash = strchr(name, '/'), *p;
	size_t n = strlen(name);

	if (!n || n > LIBRARY_MOST_NAME || name[0] == '/' || name[n - 1] == '/' || strchr(name, '\\') || strstr(name, ".."))
		return 0;
	if (slash && strchr(slash + 1, '/'))
		return 0;
	for (p = name; *p; p++)
		if (*p < 32 || *p > 126 || strchr("<>:\"|?*", *p))
			return 0;
	return strlen(slash ? slash + 1 : name) <= 42 && (!slash || slash - name <= 42);
}

static int library_unzip(char const *zip, char const *folder, unsigned long total)
{
	HANDLE file = CreateFileA(zip, LIB_GENERIC_READ, LIB_FILE_SHARE_READ, NULL, LIB_OPEN_EXISTING, LIB_FILE_ATTRIBUTE_NORMAL, NULL);
	unsigned char tail[22], *directory = NULL, *in = NULL, *out = NULL;
	unsigned long size, entries, directory_size, directory_at, k, at, sum = 0;
	int result = 1;

	if (file == INVALID_HANDLE_VALUE_OX)
		return 1;
	size = GetFileSize(file, NULL);
	if (size < 22 || !library_read_at(file, size - 22, tail, 22) || update_u32(tail) != 0x06054b50ul)
		goto done;
	entries = (unsigned long)(tail[10] | tail[11] << 8);
	directory_size = update_u32(tail + 12);
	directory_at = update_u32(tail + 16);
	if (directory_at + directory_size > size - 22 || directory_size > (256ul << 10) ||
		!(directory = (unsigned char *)malloc(directory_size)) || !(in = (unsigned char *)malloc(LIBRARY_PIECE)) ||
		!(out = (unsigned char *)malloc(LIBRARY_PIECE)) || !library_read_at(file, directory_at, directory, directory_size))
		goto done;
	if (!CreateDirectoryA(folder, NULL) && !library_is_folder(folder))
		goto done;
	for (k = 0, at = 0; k < entries; k++)
	{
		unsigned char const *e = directory + at;
		unsigned char local[30];
		unsigned long method, crc, packed, unpacked, name_length, offset, data_at, left, crc_now = z_crc32(0, NULL, 0);
		char name[LIBRARY_MOST_NAME + 1], path[400], *p;
		HANDLE target;
		z_stream z;
		int inflating = 0, ok = 1;

		if (at + 46 > directory_size || update_u32(e) != 0x02014b50ul)
			break;
		method = (unsigned long)(e[10] | e[11] << 8);
		crc = update_u32(e + 16);
		packed = update_u32(e + 20);
		unpacked = update_u32(e + 24);
		name_length = (unsigned long)(e[28] | e[29] << 8);
		offset = update_u32(e + 42);
		if (at + 46 + name_length > directory_size || name_length > LIBRARY_MOST_NAME)
			break;
		memcpy(name, e + 46, name_length);
		name[name_length] = 0;
		at += 46 + name_length + (unsigned long)(e[30] | e[31] << 8) + (unsigned long)(e[32] | e[33] << 8);
		sum += unpacked;
		if ((e[8] & 1) || (method != 0 && method != 8) || !library_zip_name_ok(name) || sum > total ||
			(method == 0 && packed != unpacked))
			goto done;
		if (!library_read_at(file, offset, local, 30) || update_u32(local) != 0x04034b50ul)
			goto done;
		data_at = offset + 30 + (unsigned long)(local[26] | local[27] << 8) + (unsigned long)(local[28] | local[29] << 8);
		if (data_at + packed > directory_at)
			goto done;
		halo_linux_snprintf(path, sizeof(path), "%s\\%s", folder, name);
		for (p = path + strlen(folder) + 1; *p; p++)
			if (*p == '/')
			{
				*p = 0;
				CreateDirectoryA(path, NULL);
				*p = '\\';
			}
		target = CreateFileA(path, LIB_GENERIC_WRITE, 0, NULL, LIB_CREATE_ALWAYS, LIB_FILE_ATTRIBUTE_NORMAL, NULL);
		if (target == INVALID_HANDLE_VALUE_OX)
			goto done;
		if (method == 8)
		{
			memset(&z, 0, sizeof(z));
			z.zalloc = library_zalloc;
			z.zfree = library_zfree;
			inflating = z_inflateInit2_(&z, -15, ZLIB_VERSION, (int)sizeof(z_stream)) == Z_OK;
			ok = inflating;
		}
		{
			LONG high = 0;

			SetFilePointer(file, (LONG)data_at, &high, 0);
		}
		for (left = packed; ok && (left || inflating) && !library.stop;)
		{
			unsigned long piece = left < LIBRARY_PIECE ? left : LIBRARY_PIECE;
			DWORD got = 0, wrote = 0;

			if (piece && (!ReadFile(file, in, piece, &got, NULL) || got != piece))
			{
				ok = 0;
				break;
			}
			left -= piece;
			if (!inflating)
			{
				crc_now = z_crc32(crc_now, in, piece);
				ok = WriteFile(target, in, piece, &wrote, NULL) && wrote == piece;
			}
			else
			{
				int status;

				z.next_in = in;
				z.avail_in = piece;
				do
				{
					unsigned long made;

					z.next_out = out;
					z.avail_out = LIBRARY_PIECE;
					status = z_inflate(&z, Z_NO_FLUSH);
					made = LIBRARY_PIECE - z.avail_out;
					if (status != Z_OK && status != Z_STREAM_END && !(status == Z_BUF_ERROR && !made))
					{
						ok = 0;
						break;
					}
					crc_now = z_crc32(crc_now, out, made);
					if (made && (!WriteFile(target, out, made, &wrote, NULL) || wrote != made))
						ok = 0;
				}
				while (ok && status != Z_STREAM_END && (z.avail_in || !z.avail_out));
				if (status == Z_STREAM_END)
				{
					z_inflateEnd(&z);
					inflating = 0;
					if (left)
						ok = 0;
				}
				else if (!left && !z.avail_in)
					ok = 0;
			}
		}
		if (inflating)
			z_inflateEnd(&z);
		CloseHandle(target);
		if (!ok || library.stop || crc_now != crc)
			goto done;
	}
	if (k == entries)
		result = 0;
done:
	if (directory)
		free(directory);
	if (in)
		free(in);
	if (out)
		free(out);
	CloseHandle(file);
	return result;
}

struct library_writer
{
	HANDLE file;
	mbedtls_sha256_context sha;
	unsigned long done;
	int counted;                     /* (a map's download: library.done counts it for its row) */
};

static int library_write_put(void *context, unsigned char const *data, unsigned long size)
{
	struct library_writer *w = (struct library_writer *)context;
	DWORD wrote = 0;

	if (!WriteFile(w->file, data, size, &wrote, NULL) || wrote != size)
		return 1;
	mbedtls_sha256_update(&w->sha, data, size);
	w->done += size;
	if (w->counted)
		library.done += size;
	return 0;
}

/* one of the library's files (a name beside the catalog, or an address) downloaded to path, its size and SHA-256 the
catalog's: 0; 1 couldn't write, 2 stopped, 3 not the library's file */
static int library_fetch_file(char const *file, unsigned long size, unsigned char const *sha256, char const *path,
	volatile long *stop, int counted)
{
	char url[720];
	unsigned char digest[32];
	struct library_writer w;
	int failed;

	if (!strncmp(file, "http://", 7) || !strncmp(file, "https://", 8))
		halo_linux_snprintf(url, sizeof(url), "%s", file);
	else
		halo_linux_snprintf(url, sizeof(url), "%s%s", library.base, file);
	memset(&w, 0, sizeof(w));
	w.counted = counted;
	w.file = CreateFileA(path, LIB_GENERIC_WRITE, 0, NULL, LIB_CREATE_ALWAYS, LIB_FILE_ATTRIBUTE_NORMAL, NULL);
	if (w.file == INVALID_HANDLE_VALUE_OX)
		return 1;
	mbedtls_sha256_init(&w.sha);
	mbedtls_sha256_starts(&w.sha, 0);
	failed = library_get_url(url, library_write_put, &w, size, stop);
	mbedtls_sha256_finish(&w.sha, digest);
	mbedtls_sha256_free(&w.sha);
	CloseHandle(w.file);
	if (failed || w.done != size || memcmp(digest, sha256, 32))
	{
		DeleteFileA(path);
		return failed ? 2 : 3;
	}
	return 0;
}

/* one zip (an entry's file) downloaded to zip, its size and SHA-256 the catalog's: 0 */
static int library_fetch_zip(struct library_map const *m, char const *zip)
{
	int failed = library_fetch_file(m->file, m->size, m->sha256, zip, &library.stop, 1);

	if (failed)
		strcpy(library.error, failed == 1 ? "couldn't write in the maps folder" : failed == 2 ? "the download stopped" :
			"the download isn't the library's file");
	return failed != 0;
}

/* ---------- (v1.260) the pictures */

/* whether the kept pictures file (the installer's, or one got before) is the catalog's: its size and SHA-256 */
static int library_pictures_kept(void)
{
	HANDLE file = CreateFileA(LIBRARY_PICTURES, LIB_GENERIC_READ, LIB_FILE_SHARE_READ, NULL, LIB_OPEN_EXISTING, 0, NULL);
	mbedtls_sha256_context sha;
	unsigned char digest[32], *piece;
	unsigned long total = 0;
	DWORD got = 0;
	int ok = 0;

	if (file == INVALID_HANDLE_VALUE_OX)
		return 0;
	if (GetFileSize(file, NULL) == library.pictures_size && (piece = (unsigned char *)malloc(LIBRARY_PIECE)) != NULL)
	{
		mbedtls_sha256_init(&sha);
		mbedtls_sha256_starts(&sha, 0);
		while (ReadFile(file, piece, LIBRARY_PIECE, &got, NULL) && got)
		{
			mbedtls_sha256_update(&sha, piece, got);
			total += got;
		}
		mbedtls_sha256_finish(&sha, digest);
		mbedtls_sha256_free(&sha);
		free(piece);
		ok = total == library.pictures_size && !memcmp(digest, library.pictures_sha256, 32);
	}
	CloseHandle(file);
	return ok;
}

/* the pictures here: the index of the folder maps they're of, for oxbox_menus.c */
static void library_pictures_index(void)
{
	HANDLE file = CreateFileA(LIBRARY_PICTURES_INDEX_NEW, LIB_GENERIC_WRITE, 0, NULL, LIB_CREATE_ALWAYS,
		LIB_FILE_ATTRIBUTE_NORMAL, NULL);
	unsigned long words[4];
	DWORD wrote = 0;
	long k;
	int good;

	if (file == INVALID_HANDLE_VALUE_OX)
		return;
	memcpy(words, "OXLI", 4);
	words[1] = 1;
	words[2] = library.pictures_size;
	words[3] = (unsigned long)library.picture_count;
	good = WriteFile(file, words, sizeof(words), &wrote, NULL) && wrote == sizeof(words);
	for (k = 0; good && k < library.picture_count; k++)
	{
		words[0] = library.pictures[k].key_hash;
		words[1] = library.pictures[k].leaf_hash;
		words[2] = library.pictures[k].cut_hash;
		words[3] = (unsigned long)(long)library.pictures[k].picture;
		good = WriteFile(file, words, sizeof(words), &wrote, NULL) && wrote == sizeof(words);
	}
	CloseHandle(file);
	DeleteFileA(LIBRARY_PICTURES_INDEX);
	if (!good || !MoveFileA(LIBRARY_PICTURES_INDEX_NEW, LIBRARY_PICTURES_INDEX))
		DeleteFileA(LIBRARY_PICTURES_INDEX_NEW);
}

/* the catalog read: its pictures file looked for (here: the pictures shown at once; else got after the masters') */
static void library_pictures_look(void)
{
	library.pictures_state = PICTURES_NOT;
	if (library.lobby || !library.pictures_file[0] || !library.picture_count || library.pictures_size < 12 ||
		library.pictures_size > LIBRARY_MOST_PICTURES_FILE)
		return;
	if (!library_pictures_kept())
	{
		library.pictures_state = PICTURES_TO_GET;
		return;
	}
	/* (the pictures the game kept from a load before may be an older file's: forgotten once) */
	library.pictures_changed = 1;
	library.pictures_state = PICTURES_HERE;
	library_pictures_index();
}

/* (the masters' thread, after their lists) the pictures file got when it wasn't here: beside it first, then in place */
static void library_pictures_get(volatile long *stop)
{
	unsigned long start = GetTickCount();
	int failed;

	if (library.pictures_state != PICTURES_TO_GET)
		return;
	library.pictures_state = PICTURES_NOT;
	CreateDirectoryA(LIBRARY_PICTURES_FOLDER, NULL);
	failed = library_fetch_file(library.pictures_file, library.pictures_size, library.pictures_sha256,
		LIBRARY_PICTURES_DOWNLOAD, stop, 0);
	if (!failed)
	{
		DeleteFileA(LIBRARY_PICTURES);
		failed = MoveFileA(LIBRARY_PICTURES_DOWNLOAD, LIBRARY_PICTURES) ? 0 : 1;
		if (failed)
			DeleteFileA(LIBRARY_PICTURES_DOWNLOAD);
	}
	if (failed)
	{
		platform_log("library: the maps' pictures: %s", failed == 1 ? "couldn't write them" : failed == 2 ?
			"the download stopped" : "not the library's file");
		return;
	}
	library.pictures_changed = 1;
	library.pictures_state = PICTURES_HERE;
	library_pictures_index();
	platform_log("library: the maps' pictures got (%lu KB, %lu ms)", library.pictures_size / 1024, GetTickCount() - start);
}

/* the library's picture of a game's map, -1 none */
static int library_picture_find(char const *map)
{
	char const *leaf = map;
	unsigned long hash;
	long k;

	if (map[0] == '+')
	{
		/* (a folder map's: by its folder, "+Library/<item>" or "+<pack>/<item>", as the library puts it) */
		hash = library_name_hash(2166136261ul, map + 1, -1);
		for (k = 0; k < library.picture_count; k++)
			if (library.pictures[k].key_hash == hash)
				return library.pictures[k].picture;
		/* (a dedicated server's linked game: its key cut in the advert) */
		for (k = 0; strlen(map) == LIBRARY_ADVERT_KEY && k < library.picture_count; k++)
			if (library.pictures[k].cut_hash == hash)
				return library.pictures[k].picture;
	}
	else if ((k = library_find(map)) >= 0 && library.maps[k].picture >= 0)
		return library.maps[k].picture;            /* (a PC game's: by the library map's links) */
	/* (else by the folder's name alone: the same map in another pack's folder, or a game named by it) */
	for (; *map; map++)
		if (*map == '/' || *map == '\\')
			leaf = map + 1;
	if (*leaf == '+')
		leaf++;
	hash = library_name_hash(2166136261ul, leaf, -1);
	for (k = 0; k < library.picture_count; k++)
		if (library.pictures[k].leaf_hash == hash)
			return library.pictures[k].picture;
	return -1;
}

/* the games list's panel (hmp_maps.c, the main thread): the library's picture of a game's map; -1 the library
hasn't one (its host may be asked), -2 wait: the catalog's on its way, or the library has one and its pictures file
isn't here yet (Llama: from the host only when the library hasn't it), -3 no catalog this time (it couldn't be
got): oxbox_menus.c's index of the last one says */
static int library_picture_hook(char const *map, int *changed)
{
	int picture;

	if (!library.fetched)
		return -2;
	if (library.fetched != 1 || !library.pictures || !map || !map[0])
		return -3;
	if ((picture = library_picture_find(map)) < 0)
		return -1;
	if (library.pictures_state != PICTURES_HERE)
		return -2;
	if (library.pictures_changed)
	{
		*changed = 1;
		library.pictures_changed = 0;
	}
	return picture;
}

static void library_write_mark(char const *path, struct library_map const *m)
{
	HANDLE file = CreateFileA(path, LIB_GENERIC_WRITE, 0, NULL, LIB_CREATE_ALWAYS, LIB_FILE_ATTRIBUTE_NORMAL, NULL);
	char text[512];
	int n, k;
	DWORD wrote;

	if (file == INVALID_HANDLE_VALUE_OX)
		return;
	n = halo_linux_snprintf(text, sizeof(text), "From the map library: %s\nfile: %s\ngroup: \nsha256: ", m->name, m->file);
	for (k = 0; k < 32 && n > 0 && n < (int)sizeof(text) - 3; k++)
		n += halo_linux_snprintf(text + n, sizeof(text) - n, "%02x", m->sha256[k]);
	if (n > 0 && n < (int)sizeof(text) - 1)
		text[n++] = '\n';
	WriteFile(file, text, (DWORD)n, &wrote, NULL);
	CloseHandle(file);
}

/* a pack's shared part in D:\maps\<pack>\ (its .shared file's there: the library's, or come by map sharing) */
static int library_shared_here(struct library_map const *pack, char const *folder_name)
{
	char path[320];

	if (!pack->file[0])
		return 1;
	if (pack->shared_file[0])
	{
		halo_linux_snprintf(path, sizeof(path), "%s\\%s\\%s", library_maps(), folder_name, pack->shared_file);
		return GetFileAttributesA(path) != LIB_NO_ATTRIBUTES;
	}
	halo_linux_snprintf(path, sizeof(path), "%s\\%s\\" LIBRARY_PACK_MARK, library_maps(), folder_name);
	return GetFileAttributesA(path) != LIB_NO_ATTRIBUTES;
}

/* (folder_name: the pack's folder in maps: the library's own, its item; a lobby's, the host's) */
static int library_get_shared(struct library_map const *pack, char const *folder_name)
{
	char folder[320], zip[340], fresh[340], pattern[350], from[420], to[420], mark[350];
	unsigned char *find;
	HANDLE handle;
	int failed = 0;

	halo_linux_snprintf(folder, sizeof(folder), "%s\\%s", library_maps(), folder_name);
	CreateDirectoryA(folder, NULL);
	halo_linux_snprintf(zip, sizeof(zip), "%s\\shared.hmp_dl.zip", folder);
	halo_linux_snprintf(fresh, sizeof(fresh), "%s\\shared.hmp_dl", folder);
	library_delete_tree(fresh, 2);
	if (library_fetch_zip(pack, zip))
		return 1;
	if (library_unzip(zip, fresh, pack->unpacked))
	{
		DeleteFileA(zip);
		library_delete_tree(fresh, 2);
		strcpy(library.error, "its pack's shared files didn't unpack right");
		return 1;
	}
	DeleteFileA(zip);
	find = (unsigned char *)malloc(LIB_FIND_SIZE);
	halo_linux_snprintf(pattern, sizeof(pattern), "%s\\*", fresh);
	handle = find ? FindFirstFileA(pattern, find) : INVALID_HANDLE_VALUE_OX;
	if (handle != INVALID_HANDLE_VALUE_OX)
	{
		do
		{
			if (LIB_FIND_ATTRIBUTES(find) & LIB_FILE_ATTRIBUTE_DIRECTORY)
				continue;
			halo_linux_snprintf(from, sizeof(from), "%s\\%s", fresh, LIB_FIND_NAME(find));
			halo_linux_snprintf(to, sizeof(to), "%s\\%s", folder, LIB_FIND_NAME(find));
			DeleteFileA(to);
			if (!MoveFileA(from, to))
				failed = 1;
		}
		while (FindNextFileA(handle, find));
		CloseHandle(handle);
	}
	if (find)
		free(find);
	library_delete_tree(fresh, 2);
	if (failed)
	{
		strcpy(library.error, "couldn't put its pack's shared files in place");
		return 1;
	}
	if (!library.dest[0])
	{
		halo_linux_snprintf(mark, sizeof(mark), "%s\\" LIBRARY_PACK_MARK, folder);
		library_write_mark(mark, pack);
	}
	return 0;
}

static DWORD NTAPI library_download_thread(PVOID parameter)
{
	struct library_map const *m = &library.maps[library.map];
	struct library_map const *pack = m->pack_index >= 0 ? &library.maps[m->pack_index] : NULL;
	char final[320], zip[340], fresh[340], old[340], mark[360], parent[320], pack_folder[40];
	LARGE_INTEGER available, total, free_bytes;
	unsigned long need;
	int k, shared_here;

	(void)parameter;
	/* (one TLS connection at a time: the masters' turn first) */
	while ((masters.running || update.running) && !library.stop)
		Sleep(100);
	pack_folder[0] = 0;
	if (library.dest[0])
	{
		/* (v1.257: a lobby's, where map sharing would have put it: "pack/folder" or "folder") */
		char const *slash = strchr(library.dest, '/');

		halo_linux_snprintf(final, sizeof(final), "%s\\%s", library_maps(), library.dest);
		for (k = 0; final[k]; k++)
			if (final[k] == '/')
				final[k] = '\\';
		halo_linux_snprintf(parent, sizeof(parent), "%s\\%.*s", library_maps(), slash ? (int)(slash - library.dest) : 0,
			library.dest);
		if (!slash)
			strcpy(parent, library_maps());
		strcpy(pack_folder, slash ? parent + strlen(library_maps()) + 1 : "");
	}
	else if (pack)
	{
		halo_linux_snprintf(parent, sizeof(parent), "%s\\%s", library_maps(), pack->item);
		halo_linux_snprintf(final, sizeof(final), "%s\\%s", parent, m->item);
	}
	else
	{
		halo_linux_snprintf(parent, sizeof(parent), "%s\\Library", library_maps());
		halo_linux_snprintf(final, sizeof(final), "%s\\%s", parent, m->item);
	}
	if (!library.dest[0] && pack)
		strcpy(pack_folder, pack->item);
	if (pack && !pack_folder[0])
	{
		strcpy(library.error, "a pack's map, not in a pack's folder there");
		goto failed;
	}
	shared_here = !pack || library_shared_here(pack, pack_folder);
	need = (m->size >> 20) + (m->unpacked >> 20) + 2 + (!shared_here ? (pack->size >> 20) + (pack->unpacked >> 20) : 0);
	library.total = m->size + (!shared_here ? pack->size : 0);
	library.done = 0;
	k = 0;
	{
		char drive[4] = { library_maps()[0], ':', '\\', 0 };   /* (D:, or a disc's hard drive folder's) */

		if (GetDiskFreeSpaceExA(drive, &available, &total, &free_bytes) && (unsigned long)(available.QuadPart >> 20) < need)
			k = -1;
	}
	if (k == -1)
	{
		halo_linux_snprintf(library.error, sizeof(library.error), "%c: needs %lu MB free for it", library_maps()[0], need);
		goto failed;
	}
	if (!shared_here && library_get_shared(pack, pack_folder))
		goto failed;
	CreateDirectoryA(parent, NULL);
	halo_linux_snprintf(zip, sizeof(zip), "%s.hmp_dl.zip", final);
	halo_linux_snprintf(fresh, sizeof(fresh), "%s.hmp_dl", final);
	halo_linux_snprintf(old, sizeof(old), "%s.hmp_old", final);
	library_delete_tree(fresh, 2);
	if (library_fetch_zip(m, zip))
		goto failed;
	if (library_unzip(zip, fresh, m->unpacked))
	{
		DeleteFileA(zip);
		library_delete_tree(fresh, 2);
		strcpy(library.error, "it didn't unpack right");
		goto failed;
	}
	DeleteFileA(zip);
	if (!library.dest[0])
	{
		halo_linux_snprintf(mark, sizeof(mark), "%s\\" LIBRARY_MARK, fresh);
		library_write_mark(mark, m);
	}
	if (library_is_folder(final) && !MoveFileA(final, old))
	{
		library_delete_tree(fresh, 2);
		strcpy(library.error, "couldn't move the copy there now aside");
		goto failed;
	}
	if (!MoveFileA(fresh, final))
	{
		MoveFileA(old, final);
		library_delete_tree(fresh, 2);
		strcpy(library.error, "couldn't put it in place");
		goto failed;
	}
	if (library_is_folder(old))
		library_delete_tree(old, 2);
	platform_log("library: %s is in (%s, %lu KB)", m->name, final, (m->size + 1023) / 1024);
	library.state = LIB_DONE;
	return 0;
failed:
	platform_log("library: %s: %s", m->name, library.error);
	library.state = LIB_FAILED;
	return 0;
}

/* ---------- the games list's hooks (set while OXUPD is loaded) */

static int library_listed_hook(char const *map)
{
	return library_find(map) >= 0;
}

/* the row's name: prefix + what it says now (16 characters at most) */
static void library_row_name(unsigned short *name, int size, char const *prefix, int keep)
{
	unsigned short kept[32];
	int k = 0, n = 0;

	while (keep && name[k] && k < 31)
		kept[k] = name[k], k++;
	kept[k] = 0;
	while (*prefix && n < size - 1)
		name[n++] = (unsigned short)(unsigned char)*prefix++;
	for (k = 0; keep && kept[k] && n < size - 1; k++)
		name[n++] = kept[k];
	name[n] = 0;
}

static int library_row_hook(unsigned char const *identifier, char const *map, unsigned short *name, int size)
{
	int ours = library.map >= 0 && !memcmp(identifier, library.identifier, sizeof(library.identifier));
	char text[24];

	if (ours && library.state == LIB_RUNNING)
	{
		unsigned long percent = library.total ? (unsigned long)((unsigned long long)library.done * 100 / library.total) : 0;

		/* (v1.256: the same JOINING... every join shows, with how far the map is: Llama, a PC server looks like any other) */
		halo_linux_snprintf(text, sizeof(text), "JOINING... %lu%%", percent > 99 ? 99 : percent);
		library_row_name(name, size, text, 0);
		return 1;
	}
	if (ours && library.state == LIB_DONE && !library.joined)
	{
		/* (in: the map list made again, so its link is found, then joined) */
		library.joined = 1;
		hmp_maps_scan();
		library_row_name(name, size, "JOINING...", 0);
		return 2;
	}
	if (ours && library.state == LIB_FAILED)
	{
		library_row_name(name, size, "(failed) ", 1);
		return 1;
	}
	return 0;                           /* (v1.256: no "[GET] ": the row keeps the game's own name) */
}

/* A on a PC game's row: its map got first when the library has it and this Xbox doesn't (TRUE: not joined now) */
static int library_join_hook(char const *map, unsigned char const *identifier)
{
	long index;

	if (library.state == LIB_RUNNING)
		return 1;                       /* (one join at a time, as v1.255: A on any row waits for this one) */
	if (oxbox_online_stock_map(map) || hmp_links_have(map))
		return 0;
	if ((index = library_find(map)) < 0)
		return 0;
	if (library.thread)
	{
		CloseHandle(library.thread);
		library.thread = NULL;
	}
	library.map = index;
	library.dest[0] = 0;
	memcpy(library.identifier, identifier, sizeof(library.identifier));
	library.joined = 0;
	library.stop = 0;
	library.error[0] = 0;
	library.state = LIB_RUNNING;
	library.thread = CreateThread(NULL, UPDATE_STACK, (PVOID)library_download_thread, NULL, 0, NULL);
	if (!library.thread)
	{
		library.state = LIB_FAILED;
		strcpy(library.error, "no thread for it");
		return 1;
	}
	platform_log("library: getting %s for %s", library.maps[index].name, map);
	return 1;
}

/* OXUPD loaded: the hooks on (the table comes on the masters' first run) */
static void library_on(void)
{
	if (oxbox_library_listed == library_listed_hook)
		return;
	library.map = -1;
	library.state = LIB_NONE;
	oxbox_library_listed = library_listed_hook;
	oxbox_library_row = library_row_hook;
	oxbox_library_join = library_join_hook;
	oxbox_library_picture = library_picture_hook;
}

static int library_fetched_already(void)
{
	return library.fetched != 0;
}

static int library_downloading(void)
{
	return library.state == LIB_RUNNING;
}

/* the download told to stop (the list closed, a map loading) */
static void library_stop(void)
{
	library.stop = 1;
}

/* before OXUPD unloads: the hooks off, the table freed */
static void library_off(void)
{
	oxbox_library_listed = NULL;
	oxbox_library_row = NULL;
	oxbox_library_join = NULL;
	oxbox_library_picture = NULL;
	library.pictures_state = PICTURES_UNKNOWN;
	if (library.thread)
	{
		CloseHandle(library.thread);
		library.thread = NULL;
	}
	library_free();
	library.fetched = 0;
	library.state = LIB_NONE;
	library.map = -1;
	library.lobby = 0;
	library.dest[0] = 0;
}

/* ---------- (v1.257) a lobby's map (oxbox_sdk.c, while OXUPD is loaded for it) */

static DWORD NTAPI library_lobby_thread(PVOID parameter)
{
	(void)parameter;
	while ((masters.running || update.running) && !library.stop)
		Sleep(100);
	if (!library.stop)
		library_fetch(&library.stop);
	if (library.stop || library.fetched != 1 || !library.map_count)
	{
		platform_log("library: %08lx (%lu bytes) %s", library.want_chk, library.want_size,
			library.stop ? "stopped" : library.fetched != 1 ? "unasked: no list" : "isn't in the library");
		library.state = library.stop || library.fetched != 1 ? LIB_FAILED : LIB_NOT_THERE;
		return 0;
	}
	library.map = 0;
	platform_log("library: %s is the host's map: getting it into %s", library.maps[0].name, library.dest);
	return library_download_thread(NULL);
}

/* the library asked for the map whose identity is (size, chk), into maps\<folder> ("pack/folder"): 1 under way */
int oxbox_library_lobby_start(char const *folder, unsigned long size, unsigned long chk)
{
	if (library.state == LIB_RUNNING || !folder || strlen(folder) >= sizeof(library.dest) || strstr(folder, ".."))
		return 0;
	if (library.thread)
	{
		CloseHandle(library.thread);
		library.thread = NULL;
	}
	library_free();
	library.fetched = 0;
	library.lobby = 1;
	library.want_size = size;
	library.want_chk = chk;
	strcpy(library.dest, folder);
	library.map = -1;
	library.done = library.total = 0;
	library.stop = 0;
	library.error[0] = 0;
	library.state = LIB_RUNNING;
	library.thread = CreateThread(NULL, UPDATE_STACK, (PVOID)library_lobby_thread, NULL, 0, NULL);
	if (!library.thread)
	{
		library.state = LIB_FAILED;
		return 0;
	}
	return 1;
}

/* how it is: 2 under way, 3 in, 4 couldn't, 5 not in the library; how far (bytes) */
int oxbox_library_lobby_status(unsigned long *done, unsigned long *total)
{
	*done = library.done;
	*total = library.total;
	return library.state == LIB_RUNNING ? 2 : library.state == LIB_DONE ? 3 : library.state == LIB_NOT_THERE ? 5 : 4;
}

