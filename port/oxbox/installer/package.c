/* package.c: an OpenCE package (package.h; port/oxbox/tools/mkpackage.py has its format) */
#include "package.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "monocypher-ed25519.h"
#include "pictures.h"
#include "sha256.h"
#include "text.h"

#define FORMAT 2
#define HEADER_BYTES 128
/* (what a signature covers: this, then the header and the manifest; tools/oxsign.py) */
#define SIGNED_PREFIX "Halo 1 Unlimited package, signed\n"
enum { END, COPY, POOL, ZERO, PICTURES, HEADER };

static unsigned long u32(unsigned char const *p)
{
	return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned long)p[3] << 24);
}

/* (zlib built without its own allocator on the Xbox: nxdk's Z_SOLO) */
static voidpf z_alloc(voidpf opaque, uInt items, uInt size)
{
	(void)opaque;
	return calloc(items, size);
}

static void z_free(voidpf opaque, voidpf address)
{
	(void)opaque;
	free(address);
}

static void text(char *to, unsigned char const *from, int size)
{
	int i;
	for (i = 0; i < size && from[i]; i++)
		to[i] = from[i] >= 32 && from[i] < 127 ? (char)from[i] : '?';
	to[i] = 0;
}

/* (the manifest: its lines kept) */
static void text_lines(char *to, unsigned char const *from, int size)
{
	int i;
	for (i = 0; i < size && from[i]; i++)
		to[i] = (from[i] >= 32 && from[i] < 127) || from[i] == '\n' ? (char)from[i] : '?';
	to[i] = 0;
}

/* walks an XBE's steps, checking each; its size made, or 0 if they're bad */
static unsigned long steps_check(struct package const *package, struct package_xbe const *xbe)
{
	unsigned char const *p = package->body + xbe->steps, *end = p + xbe->steps_size;
	unsigned long made = 0;
	for (;;)
	{
		unsigned long offset, size;
		int op;
		if (p >= end)
			return 0;
		op = *p++;
		if (op == END)
			return p == end ? made : 0;
		if (op == COPY || op == POOL)
		{
			if (end - p < 8)
				return 0;
			offset = u32(p), size = u32(p + 4);
			p += 8;
			if (offset > (op == COPY ? xbe->retail_size : package->body_size) ||
				size > (op == COPY ? xbe->retail_size : package->body_size) - offset)
				return 0;
		}
		else if (op == ZERO || op == PICTURES || op == HEADER)
		{
			if (end - p < 4)
				return 0;
			size = u32(p);
			p += 4;
			if ((op == PICTURES && size != PICTURES_SIZE) || (op == HEADER && size != HEADER_SIZE))
				return 0;
		}
		else
			return 0;
		if (size > xbe->build_size - made)
			return 0;
		made += size;
	}
}

/* a section of named text files (the stock maps' showcase or bot files, mkpackage.py): "<kind> size" bytes ending
"before" bytes from the body's end, "<kind> files" of them, each named safely ("bloodgulch.txt"). 0: fine (or none) */
static int files_section(struct package *package, char const *kind, unsigned long before, unsigned long *offset,
	unsigned long *count, unsigned long *section_size)
{
	char key[32], value[80];
	unsigned long size, at, n, k, end, room;

	*offset = *count = *section_size = 0;
	text_print(key, sizeof(key), "%s size", kind);
	package_manifest_value(package, key, value, sizeof(value));
	if (!value[0])
		return 0;
	size = strtoul(value, NULL, 10);
	room = package->body_size - (4 + 112ul * package->count);
	text_print(key, sizeof(key), "%s files", kind);
	package_manifest_value(package, key, value, sizeof(value));
	n = strtoul(value, NULL, 10);
	if (before > room || size < 4 || size > room - before || n < 1 || n > 64 ||
		u32(package->body + package->body_size - before - size) != n)
	{
		return 1;
	}
	at = package->body_size - before - size;
	end = at + size;
	*offset = at;
	for (at += 4, k = 0; k < n; k++)
	{
		char const *name = (char const *)package->body + at;
		int c, length = 0, ok = 1;
		if (end - at < 36 || u32(package->body + at + 32) > 64 * 1024 || u32(package->body + at + 32) > end - at - 36)
			ok = 0;
		while (ok && length < 32 && name[length])
		{
			c = name[length++];
			ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
		}
		if (!ok || length < 5 || length > 31 || strcmp(name + length - 4, ".txt") || strchr(name, '.') != name + length - 4)
			return 1;
		at += 36 + u32(package->body + at + 32);
	}
	if (at != end)
		return 1;
	*count = n;
	*section_size = size;
	return 0;
}

int package_load(char const *path, struct package *package, char *error)
{
	FILE *file = fopen(path, "rb");
	unsigned char header[HEADER_BYTES], digest[32], *packed = NULL, tail[8];
	unsigned long packed_size, manifest_size = 0, prefix = sizeof(SIGNED_PREFIX) - 1;
	z_stream z;
	int i, result = 1;

	memset(package, 0, sizeof(*package));
	if (!file)
	{
		text_print(error, 256, "can't open %s", path);
		return 1;
	}
	if (fread(header, 1, HEADER_BYTES, file) != HEADER_BYTES || memcmp(header, "OXPK", 4))
	{
		text_print(error, 256, "%s isn't an OpenCE package", path);
		goto done;
	}
	package->format = (int)u32(header + 4);
	if (package->format < 1 || package->format > FORMAT)
	{
		text_print(error, 256, "%s is a newer package (format %lu): this installer reads formats 1 to %d", path,
			u32(header + 4), FORMAT);
		goto done;
	}
	packed_size = u32(header + 8);
	package->body_size = u32(header + 12);
	text(package->name, header + 48, 64);
	if (package->format >= 2)
	{
		manifest_size = u32(header + 112);
		package->release = u32(header + 116);
		package->network = u32(header + 120);
		package->build = u32(header + 124);
	}
	if (packed_size > 64 * 1024 * 1024 || package->body_size > 64 * 1024 * 1024 || package->body_size < 4 ||
		manifest_size > PACKAGE_MAX_MANIFEST)
	{
		text_print(error, 256, "%s's sizes don't read", path);
		goto done;
	}
	/* what a signature covers, the manifest among it */
	package->signed_size = prefix + HEADER_BYTES + manifest_size;
	package->signed_part = malloc(package->signed_size);
	if (!package->signed_part)
	{
		text_print(error, 256, "out of memory");
		goto done;
	}
	memcpy(package->signed_part, SIGNED_PREFIX, prefix);
	memcpy(package->signed_part + prefix, header, HEADER_BYTES);
	if (fread(package->signed_part + prefix + HEADER_BYTES, 1, manifest_size, file) != manifest_size)
	{
		text_print(error, 256, "%s is cut short", path);
		goto done;
	}
	text_lines(package->manifest, package->signed_part + prefix + HEADER_BYTES, (int)manifest_size);
	packed = malloc(packed_size);
	package->body = malloc(package->body_size);
	if (!packed || !package->body)
	{
		text_print(error, 256, "out of memory");
		goto done;
	}
	if (fread(packed, 1, packed_size, file) != packed_size)
	{
		text_print(error, 256, "%s is cut short", path);
		goto done;
	}
	sha256(packed, packed_size, digest);
	if (memcmp(digest, header + 16, 32))
	{
		text_print(error, 256, "%s is damaged (its contents don't match its SHA-256)", path);
		goto done;
	}
	/* the signatures, after the body ("OXSG", a count, then each key's id and signature) */
	if (package->format >= 2 && fread(tail, 1, 8, file) == 8)
	{
		unsigned long count = u32(tail + 4);
		if (memcmp(tail, "OXSG", 4) || count > PACKAGE_MAX_SIGNATURES)
		{
			text_print(error, 256, "%s's signatures don't read", path);
			goto done;
		}
		for (package->signatures = 0; package->signatures < (int)count; package->signatures++)
		{
			if (fread(package->signature_ids[package->signatures], 1, 8, file) != 8 ||
				fread(package->signature[package->signatures], 1, 64, file) != 64)
			{
				text_print(error, 256, "%s's signatures are cut short", path);
				goto done;
			}
		}
	}
	memset(&z, 0, sizeof(z));
	z.zalloc = z_alloc;
	z.zfree = z_free;
	if (inflateInit(&z) != Z_OK)
	{
		text_print(error, 256, "out of memory");
		goto done;
	}
	z.next_in = packed;
	z.avail_in = packed_size;
	z.next_out = package->body;
	z.avail_out = package->body_size;
	i = inflate(&z, Z_FINISH);
	inflateEnd(&z);
	if (i != Z_STREAM_END || z.avail_out || z.avail_in)
	{
		text_print(error, 256, "%s doesn't unpack", path);
		goto done;
	}
	package->count = (int)u32(package->body);
	if (package->count < 1 || package->count > PACKAGE_MAX_XBES || package->body_size < 4 + 112ul * package->count)
	{
		text_print(error, 256, "%s's table doesn't read", path);
		goto done;
	}
	for (i = 0; i < package->count; i++)
	{
		unsigned char const *t = package->body + 4 + 112 * i;
		struct package_xbe *xbe = &package->xbes[i];
		memcpy(xbe->retail_sha256, t, 32);
		xbe->retail_size = u32(t + 32);
		xbe->build_size = u32(t + 36);
		memcpy(xbe->build_sha256, t + 40, 32);
		xbe->steps = u32(t + 72);
		xbe->steps_size = u32(t + 76);
		text(xbe->name, t + 80, 32);
		if (xbe->steps > package->body_size || xbe->steps_size > package->body_size - xbe->steps ||
			steps_check(package, xbe) != xbe->build_size)
		{
			text_print(error, 256, "%s's steps for %s don't read", path, xbe->name);
			goto done;
		}
	}
	/* the installer it carries: the body's last bytes, as the manifest says */
	{
		char value[80];
		package_manifest_value(package, "installer", value, sizeof(value));
		if (value[0])
		{
			unsigned char want[32];
			int k;
			package->installer_version = strtoul(value, NULL, 10);
			package_manifest_value(package, "installer size", value, sizeof(value));
			package->installer_size = strtoul(value, NULL, 10);
			package_manifest_value(package, "installer sha256", value, sizeof(value));
			for (k = 0; k < 32 && value[2 * k] && value[2 * k + 1]; k++)
			{
				char hex[3] = {value[2 * k], value[2 * k + 1], 0};
				want[k] = (unsigned char)strtoul(hex, NULL, 16);
			}
			if (!package->installer_version || package->installer_size < 4096 ||
				package->installer_size > package->body_size - (4 + 112ul * package->count) || k != 32)
			{
				text_print(error, 256, "%s's installer doesn't read", path);
				goto done;
			}
			package->installer_offset = package->body_size - package->installer_size;
			sha256(package->body + package->installer_offset, package->installer_size, digest);
			if (memcmp(digest, want, 32) || memcmp(package->body + package->installer_offset, "XBEH", 4))
			{
				text_print(error, 256, "%s's installer is damaged (its SHA-256 differs)", path);
				goto done;
			}
		}
	}
	/* the showcase files: just before the installer (or the body's last bytes), each named safely; (installer 82) the
	bot files just before them, the same way */
	if (files_section(package, "showcase", package->installer_size, &package->showcase_offset, &package->showcase_count,
		&package->showcase_size) ||
		files_section(package, "bots", package->installer_size + package->showcase_size, &package->bots_offset,
		&package->bots_count, &package->bots_size))
	{
		text_print(error, 256, "%s's stock map files don't read", path);
		goto done;
	}
	result = 0;
done:
	free(packed);
	if (result)
		package_free(package);
	fclose(file);
	return result;
}

void package_free(struct package *package)
{
	free(package->body);
	free(package->signed_part);
	package->body = NULL;
	package->signed_part = NULL;
	package->count = 0;
}

int package_same(struct package const *a, struct package const *b)
{
	return a->signed_size == b->signed_size && !memcmp(a->signed_part, b->signed_part, a->signed_size);
}

static void section_file(unsigned char const *body, unsigned long offset, unsigned long n, char *name,
	unsigned char const **data, unsigned long *size)
{
	unsigned long at = offset + 4;
	while (n--)
		at += 36 + u32(body + at + 32);
	memcpy(name, body + at, 32);
	name[31] = 0;
	*size = u32(body + at + 32);
	*data = body + at + 36;
}

void package_bots_file(struct package const *package, unsigned long n, char *name, unsigned char const **data,
	unsigned long *size)
{
	section_file(package->body, package->bots_offset, n, name, data, size);
}

void package_showcase_file(struct package const *package, unsigned long n, char *name, unsigned char const **data,
	unsigned long *size)
{
	unsigned long at = package->showcase_offset + 4;
	while (n--)
		at += 36 + u32(package->body + at + 32);
	memcpy(name, package->body + at, 32);
	name[31] = 0;
	*size = u32(package->body + at + 32);
	*data = package->body + at + 36;
}

void package_manifest_value(struct package const *package, char const *key, char *value, int size)
{
	char const *line = package->manifest;
	size_t n = strlen(key);
	value[0] = 0;
	while (*line)
	{
		char const *end = strchr(line, '\n');
		if (!end)
			end = line + strlen(line);
		if (!strncmp(line, key, n) && line[n] == ':' && line[n + 1] == ' ')
		{
			int length = (int)(end - (line + n + 2));
			if (length > size - 1)
				length = size - 1;
			memcpy(value, line + n + 2, (size_t)length);
			value[length] = 0;
			return;
		}
		line = *end ? end + 1 : end;
	}
}

int package_verify(struct package const *package, struct package_key const *keys, int count, char const **signer)
{
	int s, k, known = 0;
	*signer = NULL;
	if (!package->signatures)
		return PACKAGE_UNSIGNED;
	for (s = 0; s < package->signatures; s++)
	{
		for (k = 0; k < count; k++)
		{
			if (memcmp(package->signature_ids[s], keys[k].id, 8))
				continue;
			known = 1;
			if (crypto_ed25519_check(package->signature[s], keys[k].key, package->signed_part, package->signed_size))
				return PACKAGE_BAD;
			if (!*signer)
				*signer = keys[k].name;
		}
	}
	return *signer ? PACKAGE_SIGNED : known ? PACKAGE_BAD : PACKAGE_UNKNOWN_KEY;
}

struct package_xbe const *package_find(struct package const *package, unsigned char const *retail_sha256)
{
	int i;
	for (i = 0; i < package->count; i++)
	{
		if (!memcmp(package->xbes[i].retail_sha256, retail_sha256, 32))
			return &package->xbes[i];
	}
	return NULL;
}

static void put32(unsigned char *p, unsigned long v)
{
	p[0] = (unsigned char)v, p[1] = (unsigned char)(v >> 8), p[2] = (unsigned char)(v >> 16);
	p[3] = (unsigned char)(v >> 24);
}

void package_unpatch(unsigned char *data, struct package_patch const *patch)
{
	if (patch->patched)
		put32(data + patch->cert + 0x9c, patch->media), put32(data + patch->cert + 0xa0, patch->regions);
}

void package_repatch(unsigned char *data, struct package_patch const *patch)
{
	if (patch->patched)
		put32(data + patch->cert + 0x9c, PACKAGE_DISC_MEDIA), put32(data + patch->cert + 0xa0, PACKAGE_DISC_REGIONS);
}

struct package_xbe const *package_match(struct package const *package, unsigned char *data, unsigned long size,
	struct package_patch *patch)
{
	struct package_xbe const *xbe;
	unsigned char digest[32];
	memset(patch, 0, sizeof(*patch));
	sha256(data, size, digest);
	xbe = package_find(package, digest);
	if (xbe || size < 0x200)
		return xbe;
	patch->cert = u32(data + 0x118) - u32(data + 0x104);
	if (patch->cert > size - 0xa4)
		return NULL;
	patch->media = u32(data + patch->cert + 0x9c);
	patch->regions = u32(data + patch->cert + 0xa0);
	if (patch->media == PACKAGE_DISC_MEDIA && patch->regions == PACKAGE_DISC_REGIONS)
		return NULL;
	patch->patched = 1;
	package_repatch(data, patch);
	sha256(data, size, digest);
	xbe = package_find(package, digest);
	if (!xbe)
	{
		package_unpatch(data, patch);
		patch->patched = 0;
	}
	return xbe;
}

/* (the build goes out in parts this big) */
#define CHUNK 65536

int package_make(struct package const *package, struct package_xbe const *xbe, unsigned char const *retail,
	unsigned char const *pictures, unsigned char const *header, package_write_t write, void *context, char *error)
{
	unsigned char const *p = package->body + xbe->steps;
	static unsigned char zeros[CHUNK];
	unsigned char digest[32];
	struct sha256 s;
	int headers = 0;

	sha256_start(&s);
	for (;;)
	{
		int op = *p++;
		unsigned char const *from;
		unsigned long size, at;
		if (op == END)
			break;
		if (op == COPY || op == POOL)
		{
			from = (op == COPY ? retail : package->body) + u32(p);
			size = u32(p + 4);
			p += 8;
			sha256_add(&s, from, size);
		}
		else
		{
			size = u32(p);
			p += 4;
			/* (the headers in order: ONLINE GAMES, VEHICLE OPTIONS, OPTIONS, SELECT CAMPAIGN; an older package has fewer) */
			from = op == PICTURES ? pictures : op == HEADER && header ?
				header + HEADER_SIZE * (headers < HEADER_COUNT ? headers : HEADER_COUNT - 1) : NULL;
			if (op == HEADER)
				headers++;
			sha256_add_zeros(&s, size);
		}
		for (at = 0; at < size; at += CHUNK)
		{
			unsigned long n = size - at < CHUNK ? size - at : CHUNK;
			if (write(context, from ? from + at : zeros, n))
			{
				text_print(error, 256, "couldn't write the new XBE");
				return 1;
			}
		}
	}
	sha256_end(&s, digest);
	if (memcmp(digest, xbe->build_sha256, 32))
	{
		text_print(error, 256, "the XBE made isn't the package's (its SHA-256 differs)");
		return 1;
	}
	return 0;
}

int package_pictures(struct package const *package, struct package_xbe const *xbe, unsigned long *offsets,
	unsigned long *sizes, int most)
{
	unsigned char const *p = package->body + xbe->steps;
	unsigned long made = 0;
	int count = 0;
	for (;;)
	{
		int op = *p++;
		unsigned long size;
		if (op == END)
			return count;
		size = u32(op == COPY || op == POOL ? p + 4 : p);
		p += op == COPY || op == POOL ? 8 : 4;
		if ((op == PICTURES || op == HEADER) && count < most)
		{
			offsets[count] = made;
			sizes[count] = size;
			count++;
		}
		made += size;
	}
}
