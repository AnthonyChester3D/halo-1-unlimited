/*
XISO.C

Halo kept as an Xbox disc image (an "xiso"), read in place (installer 83; xiso.h says what's served). Many players keep
their games as images with a launcher (an "attacher" default.xbe made by Repackinator and the like) beside them, which
their BIOS mounts as the disc: those consoles had no Halo the installer could see.

XDVDFS: 2048-byte sectors; the volume descriptor is sector 32 of the image's game partition ("MICROSOFT*XBOX*MEDIA" at its
start and at 0x7EC, the root directory's sector at 0x14 and size at 0x18, the time at 0x1C). A trimmed image (what
extract-xiso and Repackinator make) starts with the game partition; a whole disc's (a redump) has it at 0x18300000 (XGD1;
0xFD90000 XGD2, 0x2080000 XGD3). A directory is a tree of entries, each: left and right (u16, in 4-byte steps; 0xFFFF:
the sector's padding from here), the file's sector (u32) and size (u32), its attributes (0x10 a directory), its name's
length and the name, the next one 4-byte aligned; an entry never crosses a sector. Each file is in one piece, so a read
inside the image is one seek. Images over 4 GB (split .1.iso/.2.iso) and Cerbios's compressed .cci aren't read.
*/

#define OXBOX_XISO_INSIDE
#include "xiso.h"

#include <stdlib.h>
#include <string.h>

#define SECTOR 2048
#define XISO_IMAGES 8
#define XISO_FILES 32
#define XISO_FINDS 8
/* (the handles given out: odd numbers, which no real handle is) */
#define FILE_HANDLE_BASE 0x7FFF0001ul
#define FIND_HANDLE_BASE 0x7FFE0001ul
#define HALO_TITLE 0x4D530004ul

struct image
{
	char path[200];
	unsigned long long base;   /* the game partition's start in the file */
	unsigned long root_sector, root_size;
	FILETIME time;
};

struct entry
{
	unsigned long sector, size;
	int directory;
	char name[256];
};

static struct image images[XISO_IMAGES];
static int image_count;

static struct
{
	int used;
	HANDLE file;
	unsigned long long start;
	unsigned long size, position;
} files[XISO_FILES];

static struct
{
	int used;
	unsigned char *dir;
	unsigned long size, at;
	char mask[64];
	struct image const *image;
} finds[XISO_FINDS];

static unsigned long u32(unsigned char const *p)
{
	return p[0] | (unsigned long)p[1] << 8 | (unsigned long)p[2] << 16 | (unsigned long)p[3] << 24;
}

static int lower(int c)
{
	return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static int same_text(char const *a, char const *b, size_t n)
{
	for (; n; n--, a++, b++)
	{
		if (lower((unsigned char)*a) != lower((unsigned char)*b))
			return 0;
		if (!*a)
			return 1;
	}
	return 1;
}

/* a name against a mask of * and ? (any case; "*.*" is every name, as Windows has it) */
static int matches(char const *mask, char const *name)
{
	if (!strcmp(mask, "*.*"))
		return 1;
	for (; *mask; mask++, name++)
	{
		if (*mask == '*')
		{
			for (mask++; ; name++)
			{
				if (matches(mask, name))
					return 1;
				if (!*name)
					return 0;
			}
		}
		if (!*name || (*mask != '?' && lower((unsigned char)*mask) != lower((unsigned char)*name)))
			return 0;
	}
	return !*name;
}

static int read_at(HANDLE file, unsigned long long at, void *to, unsigned long size)
{
	LONG high = (LONG)(at >> 32);
	DWORD got = 0;
	SetLastError(0);
	if (SetFilePointer(file, (LONG)(unsigned long)at, &high, FILE_BEGIN) == 0xFFFFFFFFul && GetLastError())
		return 0;
	return ReadFile(file, to, size, &got, NULL) && got == size;
}

/* the image whose path starts path (inner: the rest, "" for the image itself), or NULL */
static struct image *image_of(char const *path, char const **inner)
{
	int i;
	for (i = 0; i < image_count; i++)
	{
		size_t n = strlen(images[i].path);
		if (same_text(path, images[i].path, n) && (!path[n] || path[n] == '\\' || path[n] == '/'))
		{
			*inner = path[n] ? path + n + 1 : path + n;
			return &images[i];
		}
	}
	return NULL;
}

/* a directory's bytes (free them), or NULL */
static unsigned char *dir_load(HANDLE file, struct image const *image, unsigned long sector, unsigned long size)
{
	unsigned char *dir;
	if (!size || size > (4u << 20) || !(dir = malloc(size)))
		return NULL;
	if (!read_at(file, image->base + (unsigned long long)sector * SECTOR, dir, size))
	{
		free(dir);
		return NULL;
	}
	return dir;
}

/* the directory's next entry from *at: 1 with it */
static int dir_next(unsigned char const *dir, unsigned long size, unsigned long *at, struct entry *e)
{
	while (*at + 14 <= size)
	{
		unsigned long o = *at, length = dir[o + 13];
		if ((dir[o] == 0xFF && dir[o + 1] == 0xFF) || !length)
		{
			*at = (o / SECTOR + 1) * SECTOR;   /* (the rest of the sector is padding) */
			continue;
		}
		if (o + 14 + length > size)
			return 0;
		e->sector = u32(dir + o + 4);
		e->size = u32(dir + o + 8);
		e->directory = (dir[o + 12] & 0x10) != 0;
		memcpy(e->name, dir + o + 14, length);
		e->name[length] = 0;
		*at = (o + 14 + length + 3) & ~3ul;
		return 1;
	}
	return 0;
}

/* inner's entry in the image ("" the root directory): 1 with it */
static int resolve(HANDLE file, struct image const *image, char const *inner, struct entry *out)
{
	out->sector = image->root_sector;
	out->size = image->root_size;
	out->directory = 1;
	out->name[0] = 0;
	while (*inner)
	{
		char part[256];
		size_t n = 0;
		unsigned char *dir;
		unsigned long at = 0;
		int found = 0;
		struct entry e;
		while (inner[n] && inner[n] != '\\' && inner[n] != '/' && n < sizeof(part) - 1)
		{
			part[n] = inner[n];
			n++;
		}
		part[n] = 0;
		inner += n;
		while (*inner == '\\' || *inner == '/')
			inner++;
		if (!n)
			continue;
		if (!out->directory || !(dir = dir_load(file, image, out->sector, out->size)))
			return 0;
		while (!found && dir_next(dir, out->size, &at, &e))
			found = same_text(e.name, part, sizeof(part));
		free(dir);
		if (!found)
			return 0;
		*out = e;
	}
	return 1;
}

/* the game partition and root of the image open as file: 1 with them in image */
static int volume(HANDLE file, struct image *image)
{
	static unsigned long long const bases[] = { 0, 0x18300000ull, 0xFD90000ull, 0x2080000ull };
	unsigned char *sector = malloc(SECTOR);
	int i, ok = 0;
	if (!sector)
		return 0;
	for (i = 0; i < 4 && !ok; i++)
	{
		if (!read_at(file, bases[i] + 32ull * SECTOR, sector, SECTOR) || memcmp(sector, "MICROSOFT*XBOX*MEDIA", 20) ||
			memcmp(sector + 0x7EC, "MICROSOFT*XBOX*MEDIA", 20))
		{
			continue;
		}
		image->base = bases[i];
		image->root_sector = u32(sector + 0x14);
		image->root_size = u32(sector + 0x18);
		image->time.dwLowDateTime = u32(sector + 0x1C);
		image->time.dwHighDateTime = u32(sector + 0x20);
		ok = image->root_size > 0;
	}
	free(sector);
	return ok;
}

int xiso_is_image(char const *path)
{
	char const *inner;
	return image_of(path, &inner) && !*inner;
}

int xiso_halo_image(char const *path)
{
	struct image image;
	struct entry xbe;
	unsigned char *head;
	unsigned long base, cert;
	HANDLE file;
	int halo = 0;
	if (xiso_is_image(path))
		return 1;
	if (strlen(path) >= sizeof(image.path) || image_count >= XISO_IMAGES)
		return 0;
	file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_HANDLE_VALUE)
		return 0;
	memset(&image, 0, sizeof(image));
	strcpy(image.path, path);
	if (volume(file, &image) && resolve(file, &image, "default.xbe", &xbe) && !xbe.directory && xbe.size >= 0x1000 &&
		(head = malloc(0x1000)) != NULL)
	{
		/* (the certificate's title ID, as main.c's read_head reads it) */
		if (read_at(file, image.base + (unsigned long long)xbe.sector * SECTOR, head, 0x1000) && !memcmp(head, "XBEH", 4))
		{
			base = u32(head + 0x104);
			cert = u32(head + 0x118) - base;
			halo = cert + 12 <= 0x1000 && u32(head + cert + 8) == HALO_TITLE;
		}
		free(head);
	}
	CloseHandle(file);
	if (halo)
		images[image_count++] = image;
	return halo;
}

static int file_index(HANDLE handle)
{
	unsigned long v = (unsigned long)handle - FILE_HANDLE_BASE;
	return v < 2 * XISO_FILES && !(v & 1) && files[v / 2].used ? (int)(v / 2) : -1;
}

static int find_index(HANDLE handle)
{
	unsigned long v = (unsigned long)handle - FIND_HANDLE_BASE;
	return v < 2 * XISO_FINDS && !(v & 1) && finds[v / 2].used ? (int)(v / 2) : -1;
}

HANDLE xiso_CreateFileA(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES security, DWORD disposition,
	DWORD flags, HANDLE template_file)
{
	char const *inner;
	struct image *image = image_of(name, &inner);
	struct entry e;
	HANDLE file;
	int i;
	if (!image)
		return CreateFileA(name, access, share, security, disposition, flags, template_file);
	if (!*inner || (access & GENERIC_WRITE) || disposition != OPEN_EXISTING)
	{
		SetLastError(ERROR_ACCESS_DENIED);   /* (a disc image is read only) */
		return INVALID_HANDLE_VALUE;
	}
	for (i = 0; i < XISO_FILES && files[i].used; i++)
		;
	file = CreateFileA(image->path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (i == XISO_FILES || file == INVALID_HANDLE_VALUE || !resolve(file, image, inner, &e) || e.directory)
	{
		if (file != INVALID_HANDLE_VALUE)
			CloseHandle(file);
		SetLastError(i == XISO_FILES ? ERROR_TOO_MANY_OPEN_FILES : ERROR_FILE_NOT_FOUND);
		return INVALID_HANDLE_VALUE;
	}
	files[i].used = 1;
	files[i].file = file;
	files[i].start = image->base + (unsigned long long)e.sector * SECTOR;
	files[i].size = e.size;
	files[i].position = 0;
	return (HANDLE)(FILE_HANDLE_BASE + 2ul * (unsigned long)i);
}

BOOL xiso_ReadFile(HANDLE file, LPVOID buffer, DWORD size, LPDWORD got, LPOVERLAPPED overlapped)
{
	int i = file_index(file);
	DWORD n, read = 0;
	LONG high;
	if (i < 0)
		return ReadFile(file, buffer, size, got, overlapped);
	n = files[i].position < files[i].size ? files[i].size - files[i].position : 0;
	if (n > size)
		n = size;
	if (n)
	{
		unsigned long long at = files[i].start + files[i].position;
		high = (LONG)(at >> 32);
		SetLastError(0);
		if ((SetFilePointer(files[i].file, (LONG)(unsigned long)at, &high, FILE_BEGIN) == 0xFFFFFFFFul && GetLastError()) ||
			!ReadFile(files[i].file, buffer, n, &read, NULL))
		{
			if (got)
				*got = 0;
			return FALSE;
		}
		files[i].position += read;
	}
	if (got)
		*got = read;
	return TRUE;
}

DWORD xiso_SetFilePointer(HANDLE file, LONG distance, PLONG distance_high, DWORD method)
{
	int i = file_index(file);
	long long target;
	if (i < 0)
		return SetFilePointer(file, distance, distance_high, method);
	target = distance_high ? ((long long)*distance_high << 32 | (unsigned long)distance) : (long long)distance;
	target += method == FILE_CURRENT ? (long long)files[i].position : method == FILE_END ? (long long)files[i].size : 0;
	if (target < 0 || target > 0xFFFFFFFFll)
	{
		SetLastError(ERROR_NEGATIVE_SEEK);
		return 0xFFFFFFFFul;
	}
	files[i].position = (unsigned long)target;
	if (distance_high)
		*distance_high = 0;
	SetLastError(0);
	return files[i].position;
}

DWORD xiso_GetFileSize(HANDLE file, LPDWORD size_high)
{
	int i = file_index(file);
	if (i < 0)
		return GetFileSize(file, size_high);
	if (size_high)
		*size_high = 0;
	return files[i].size;
}

BOOL xiso_CloseHandle(HANDLE object)
{
	int i = file_index(object);
	if (i < 0)
		return CloseHandle(object);
	CloseHandle(files[i].file);
	files[i].used = 0;
	return TRUE;
}

static void found_fill(struct image const *image, struct entry const *e, LPWIN32_FIND_DATAA found)
{
	memset(found, 0, sizeof(*found));
	found->dwFileAttributes = e->directory ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_READONLY;
	found->ftCreationTime = found->ftLastAccessTime = found->ftLastWriteTime = image->time;
	found->nFileSizeLow = e->directory ? 0 : e->size;
	strncpy(found->cFileName, e->name, sizeof(found->cFileName) - 1);
}

static BOOL find_next(int i, LPWIN32_FIND_DATAA found)
{
	struct entry e;
	while (dir_next(finds[i].dir, finds[i].size, &finds[i].at, &e))
	{
		if (matches(finds[i].mask, e.name))
		{
			found_fill(finds[i].image, &e, found);
			return TRUE;
		}
	}
	SetLastError(ERROR_NO_MORE_FILES);
	return FALSE;
}

HANDLE xiso_FindFirstFileA(LPCSTR pattern, LPWIN32_FIND_DATAA found)
{
	char folder[260];
	char const *slash = strrchr(pattern, '\\'), *inner;
	struct image *image;
	struct entry e;
	HANDLE file;
	int i;
	if (!slash || (size_t)(slash - pattern) >= sizeof(folder))
		return FindFirstFileA(pattern, found);
	memcpy(folder, pattern, (size_t)(slash - pattern));
	folder[slash - pattern] = 0;
	if (!(image = image_of(folder, &inner)))
		return FindFirstFileA(pattern, found);
	for (i = 0; i < XISO_FINDS && finds[i].used; i++)
		;
	file = CreateFileA(image->path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (i == XISO_FINDS || file == INVALID_HANDLE_VALUE || strlen(slash + 1) >= sizeof(finds[i].mask) ||
		!resolve(file, image, inner, &e) || !e.directory || !(finds[i].dir = dir_load(file, image, e.sector, e.size)))
	{
		if (file != INVALID_HANDLE_VALUE)
			CloseHandle(file);
		SetLastError(ERROR_FILE_NOT_FOUND);
		return INVALID_HANDLE_VALUE;
	}
	CloseHandle(file);
	finds[i].used = 1;
	finds[i].size = e.size;
	finds[i].at = 0;
	finds[i].image = image;
	strcpy(finds[i].mask, slash + 1);
	if (!find_next(i, found))
	{
		free(finds[i].dir);
		finds[i].used = 0;
		SetLastError(ERROR_FILE_NOT_FOUND);
		return INVALID_HANDLE_VALUE;
	}
	return (HANDLE)(FIND_HANDLE_BASE + 2ul * (unsigned long)i);
}

BOOL xiso_FindNextFileA(HANDLE find, LPWIN32_FIND_DATAA found)
{
	int i = find_index(find);
	return i < 0 ? FindNextFileA(find, found) : find_next(i, found);
}

BOOL xiso_FindClose(HANDLE find)
{
	int i = find_index(find);
	if (i < 0)
		return FindClose(find);
	free(finds[i].dir);
	finds[i].used = 0;
	return TRUE;
}

/* inner's entry in image: 1 with it ("" the image itself, a folder) */
static int entry_of(struct image const *image, char const *inner, struct entry *e)
{
	HANDLE file;
	int ok;
	if (!*inner)
	{
		e->directory = 1;
		e->size = 0;
		return 1;
	}
	file = CreateFileA(image->path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_HANDLE_VALUE)
		return 0;
	ok = resolve(file, image, inner, e);
	CloseHandle(file);
	return ok;
}

DWORD xiso_GetFileAttributesA(LPCSTR name)
{
	char const *inner;
	struct image *image = image_of(name, &inner);
	struct entry e;
	if (!image)
		return GetFileAttributesA(name);
	if (!entry_of(image, inner, &e))
	{
		SetLastError(ERROR_FILE_NOT_FOUND);
		return INVALID_FILE_ATTRIBUTES;
	}
	return e.directory ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_READONLY;
}

BOOL xiso_GetFileAttributesExA(LPCSTR name, GET_FILEEX_INFO_LEVELS level, LPVOID information)
{
	char const *inner;
	struct image *image = image_of(name, &inner);
	WIN32_FILE_ATTRIBUTE_DATA *data = (WIN32_FILE_ATTRIBUTE_DATA *)information;
	struct entry e;
	if (!image)
		return GetFileAttributesExA(name, level, information);
	if (!entry_of(image, inner, &e))
	{
		SetLastError(ERROR_FILE_NOT_FOUND);
		return FALSE;
	}
	memset(data, 0, sizeof(*data));
	data->dwFileAttributes = e.directory ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_READONLY;
	data->ftCreationTime = data->ftLastAccessTime = data->ftLastWriteTime = image->time;
	data->nFileSizeLow = e.directory ? 0 : e.size;
	return TRUE;
}
