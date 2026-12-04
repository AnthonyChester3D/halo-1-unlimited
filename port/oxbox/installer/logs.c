/* logs.c: "Send logs" (logs.h; docs/log_uploads.md): the logs gathered, each file's last part when it's long, packed
(zlib) into one bundle with a code the player can quote, and POSTed to the log uploads' Worker.

The bundle (OXLG, version 1, little-endian): a 0x40-byte header ("OXLG", 1, the code's 8 characters, the source (2: the
installer), the game's build, the installer's version, the file count, the bundle's size, the CRC32 of all after the
header), then each file: its name (64 bytes, "H1U/perf/sweep_p4.csv"), its whole size, where the part kept starts, how
much is kept, how much that packs to, then the packed bytes. A settings file's password lines are blanked.

Installer 77: the game writes its per-map perf logs (perf_log = 1, one a map played) in perf\logs\. In developer mode
(developer.ini developer = 1) Send logs sends all of them, newest first, as one entry, "H1U/perf/logs.pack" (records:
the name's length (2 bytes), the name ("perf/logs/<file>"), the length (4 bytes), the bytes; one zlib stream, a sync
flush after each file, so the stream can stop after any of them), as many as the bundle has room for, and deletes
those once the server has said it has them; the rest wait for the next Send logs. Older games' per-map logs, straight
in perf\, count too. A player's Send logs still sends only the newest MOST_PERF_LOGS and deletes nothing. */
#include "logs.h"
#include "mapstream.h"
#include "sha256.h"
#include "text.h"

#include <windows.h>
#include <xboxkrnl/xboxkrnl.h>
#include <zlib.h>

#include <stdlib.h>
#include <string.h>

#define BUNDLE_HEADER 0x40u
#define ENTRY 80u
#define MOST_BUNDLE (7u * 1024u * 1024u)   /* (the Worker takes 8 MiB) */
#define MOST_KEPT (3u * 1024u * 1024u)   /* (a file's last part, at most) */
#define MOST_FILES 48
#define MOST_PERF_FILES 16      /* (the sweeps' files) */
#define MOST_PERF_LOGS 8        /* (the newest of the rest: perf_log = 1's, one a map, and a profile build's
                                   profile.bin; installer 75: 8, as 4 left out a10's after three games) */

#define MOST_PACKED 4096       /* (developer mode: per-map logs looked at for the pack, at most) */
#define PACK_RESERVE 16u       /* (the pack's ending: an empty last block and the Adler-32) */

static char const alphabet[] = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ";

struct pick
{
	char name[64];
	char path[260];
	unsigned long most;
};

static struct pick picks[MOST_FILES];
static int pick_count;

static void pick(char const *name, char const *path, unsigned long most)
{
	struct pick *p;
	if (pick_count >= MOST_FILES)
		return;
	p = &picks[pick_count++];
	text_print(p->name, sizeof(p->name), "%s", name);
	text_print(p->path, sizeof(p->path), "%s", path);
	p->most = most < MOST_KEPT ? most : MOST_KEPT;
}

static void pick_in(char const *folder, char const *file, unsigned long most)
{
	char name[64], path[260];
	text_print(name, sizeof(name), "H1U/%s", file);
	text_print(path, sizeof(path), "%s\\%s", folder, file);
	pick(name, path, most);
}

struct newest
{
	char name[64];
	FILETIME time;
};

/* a list kept newest first, at most `most` long: the oldest kept gives way */
static void newest_add(struct newest *list, int *count, int most, char const *name, FILETIME const *time)
{
	int k;
	for (k = *count < most ? (*count)++ : most; k > 0 && CompareFileTime(&list[k - 1].time, time) < 0; k--)
	{
		if (k < most)
			list[k] = list[k - 1];
	}
	if (k < most)
	{
		text_print(list[k].name, sizeof(list[k].name), "%s", name);
		list[k].time = *time;
	}
}

static voidpf logs_alloc(voidpf opaque, uInt items, uInt size)
{
	(void)opaque;
	return calloc(items, size);
}

static void logs_free(voidpf opaque, voidpf address)
{
	(void)opaque;
	free(address);
}

/* a settings file's "password" lines: their values blanked (the same length) */
static void blank_passwords(unsigned char *p, unsigned long size)
{
	unsigned long i = 0;
	while (i < size)
	{
		unsigned long end = i, k;
		int password = 0;
		while (end < size && p[end] != '\n')
			end++;
		for (k = i; k + 8 <= end; k++)
			if (!_strnicmp((char const *)p + k, "password", 8))
				password = 1;
		if (password)
		{
			for (k = i; k < end && p[k] != '='; k++)
				;
			for (k++; k < end && p[k] != '\r'; k++)
				p[k] = '*';
		}
		i = end + 1;
	}
}

/* installer 80 (Llama: send what's needed): a text log's internet addresses and network card addresses masked before
it's sent, in place (each the same length): a public IPv4 address keeps its first two numbers, its last two become
letters made from the whole address (the same address, the same letters: one machine can still be followed through
a log); a MAC address keeps its maker's half, the rest hex from a hash of it. Addresses that name nothing beyond the
home (10., 172.16-31., 192.168., 169.254., 127., 0., 100.64-127., multicast and broadcast) stay. */
static int is_digit(unsigned char c) { return c >= '0' && c <= '9'; }
static int is_hex(unsigned char c) { return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

static unsigned long mask_hash(unsigned char const *p, unsigned long n)
{
	unsigned long h = 2166136261u, k;
	for (k = 0; k < n; k++)
		h = (h ^ p[k]) * 16777619u;
	return h;
}

static int address_public(int const *o)
{
	return !(o[0] == 0 || o[0] == 10 || o[0] == 127 || o[0] >= 224 || (o[0] == 172 && o[1] >= 16 && o[1] <= 31) ||
		(o[0] == 192 && o[1] == 168) || (o[0] == 169 && o[1] == 254) || (o[0] == 100 && o[1] >= 64 && o[1] <= 127));
}

static void mask_addresses(unsigned char *p, unsigned long size)
{
	unsigned long i = 0;
	while (i < size)
	{
		int boundary = i == 0 || (!is_digit(p[i - 1]) && p[i - 1] != '.' && p[i - 1] != ':');
		/* (a MAC address: six hex pairs between colons or dashes) */
		if (boundary && i + 17 <= size && is_hex(p[i]))
		{
			unsigned long k;
			int mac = (i + 17 == size || (!is_hex(p[i + 17]) && p[i + 17] != ':' && p[i + 17] != '-'));
			for (k = 0; mac && k < 17; k++)
				mac = k % 3 == 2 ? (p[i + k] == ':' || p[i + k] == '-') && p[i + k] == p[i + 2] : is_hex(p[i + k]);
			if (mac)
			{
				unsigned long h = mask_hash(p + i, 17);
				for (k = 9; k < 17; k++)
					if (k % 3 != 2)
						p[i + k] = "0123456789abcdef"[(h >> ((k * 4) % 28)) & 15];
				i += 17;
				continue;
			}
		}
		/* (an IPv4 address: four numbers up to 255 between dots, not part of a longer run of them) */
		if (boundary && is_digit(p[i]))
		{
			unsigned long k = i, start[4], stop[4];
			int o[4], n;
			for (n = 0; n < 4; n++)
			{
				int digits = 0;
				o[n] = 0;
				start[n] = k;
				while (k < size && is_digit(p[k]) && digits < 4)
					o[n] = o[n] * 10 + (p[k++] - '0'), digits++;
				stop[n] = k;
				if (!digits || digits > 3 || o[n] > 255)
					break;
				if (n < 3)
				{
					if (k >= size || p[k] != '.')
						break;
					k++;
				}
			}
			if (n == 4 && (k >= size || (!is_digit(p[k]) && !(p[k] == '.' && k + 1 < size && is_digit(p[k + 1])))) &&
				address_public(o))
			{
				unsigned long h = mask_hash(p + i, k - i), j, letter = 0;
				for (j = start[2]; j < stop[3]; j++)
					if (p[j] != '.')
						p[j] = (unsigned char)('a' + (h >> (5 * (letter++ % 6))) % 26);
			}
			i = k > i ? k : i + 1;
			continue;
		}
		i++;
	}
}

/* one file's last part (most bytes) into the bundle at *size: 1 when it's in, 0 when it isn't there or there's no
room for it */
static int add(struct pick const *p, unsigned char *bundle, unsigned long *size, unsigned char *scratch)
{
	HANDLE file = CreateFileA(p->path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
		FILE_ATTRIBUTE_NORMAL, NULL);
	unsigned long whole, kept, from, n;
	unsigned char *entry = bundle + *size;
	DWORD got = 0;
	z_stream z;
	int ok;
	if (file == INVALID_HANDLE_VALUE)
		return 0;
	whole = GetFileSize(file, NULL);
	kept = whole > p->most ? p->most : whole;
	from = whole - kept;
	ok = whole != INVALID_FILE_SIZE && SetFilePointer(file, (LONG)from, NULL, FILE_BEGIN) == from &&
		(!kept || ReadFile(file, scratch, kept, &got, NULL));
	CloseHandle(file);
	if (!ok || MOST_BUNDLE - *size < ENTRY + 64)
		return 0;
	kept = got;
	n = (unsigned long)strlen(p->name);
	if (n > 4 && !_stricmp(p->name + n - 4, ".ini"))
		blank_passwords(scratch, kept);
	if (n > 4 && (!_stricmp(p->name + n - 4, ".txt") || !_stricmp(p->name + n - 4, ".ini") ||
		!_stricmp(p->name + n - 4, ".log")))
		mask_addresses(scratch, kept);
	memset(entry, 0, ENTRY);
	memcpy(entry, p->name, n < 63 ? n : 63);
	put32(entry + 64, whole);
	put32(entry + 68, from);
	put32(entry + 72, kept);
	memset(&z, 0, sizeof(z));
	z.zalloc = logs_alloc;
	z.zfree = logs_free;
	if (deflateInit(&z, 6) != Z_OK)
		return 0;
	z.next_in = scratch;
	z.avail_in = kept;
	z.next_out = entry + ENTRY;
	z.avail_out = MOST_BUNDLE - *size - ENTRY;
	ok = deflate(&z, Z_FINISH) == Z_STREAM_END;
	n = (unsigned long)z.total_out;
	deflateEnd(&z);
	if (!ok)
		return 0;
	put32(entry + 76, n);
	*size += ENTRY + n;
	return 1;
}

/* developer mode's per-map logs: found (perf\logs\*, and the older games' perf\<map>_<time>.csv), newest first */
struct log_file
{
	char path[260];
	char name[64];          /* ("perf/logs/<file>") */
	FILETIME time;
	int packed;             /* (1 in the pack; 2 can't be: unreadable, or too big for a whole bundle) */
};

static struct log_file *log_files;
static int log_file_count;

static int is_old_map_log(char const *name)
{
	size_t n = strlen(name);
	/* (perf\<map>_YYYYMMDD-HHMMSS.csv: a perf_log = 1 file from a game before v1.218) */
	return n > 20 && !_stricmp(name + n - 4, ".csv") && _strnicmp(name, "sweep", 5) && name[n - 11] == '-' &&
		name[n - 20] == '_';
}

static void log_files_find(char const *install)
{
	static char const *const folders[2] = {"perf\\logs", "perf"};
	int f;
	log_file_count = 0;
	if (!log_files && (log_files = malloc(MOST_PACKED * sizeof(*log_files))) == NULL)
		return;
	for (f = 0; f < 2; f++)
	{
		char pattern[260];
		WIN32_FIND_DATAA found;
		HANDLE find;
		text_print(pattern, sizeof(pattern), "%s\\%s\\*", install, folders[f]);
		find = FindFirstFileA(pattern, &found);
		if (find == INVALID_HANDLE_VALUE)
			continue;
		do
		{
			struct log_file *l;
			int k;
			if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || (f == 1 && !is_old_map_log(found.cFileName)))
				continue;
			if (log_file_count >= MOST_PACKED)
				break;
			/* (kept newest first) */
			for (k = log_file_count++; k > 0 && CompareFileTime(&log_files[k - 1].time, &found.ftLastWriteTime) < 0; k--)
				log_files[k] = log_files[k - 1];
			l = &log_files[k];
			text_print(l->path, sizeof(l->path), "%s\\%s\\%s", install, folders[f], found.cFileName);
			text_print(l->name, sizeof(l->name), "perf/logs/%s", found.cFileName);
			l->time = found.ftLastWriteTime;
			l->packed = 0;
		} while (FindNextFileA(find, &found));
		FindClose(find);
	}
}

/* as many of them as there's room for, into one entry at *size (1 when it's in); each one sent is marked packed */
static int add_pack(unsigned char *bundle, unsigned long *size, unsigned char *scratch)
{
	unsigned char *entry = bundle + *size, *out = entry + ENTRY;
	unsigned long room, done_out = 0, done_in = 0, adler = adler32(0, NULL, 0);
	int i, in = 0;
	z_stream z;
	if (!log_file_count || MOST_BUNDLE - *size < ENTRY + PACK_RESERVE + 4096)
		return 0;
	room = MOST_BUNDLE - *size - ENTRY - PACK_RESERVE;
	memset(&z, 0, sizeof(z));
	z.zalloc = logs_alloc;
	z.zfree = logs_free;
	if (deflateInit(&z, 6) != Z_OK)
		return 0;
	z.next_out = out;
	z.avail_out = room;
	for (i = 0; i < log_file_count; i++)
	{
		struct log_file *l = &log_files[i];
		HANDLE file = CreateFileA(l->path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
		unsigned char head[2 + 64 + 4];
		unsigned long length, n = (unsigned long)strlen(l->name), file_adler, at = 0;
		DWORD got = 0;
		int fits, unreadable;
		if (file == INVALID_HANDLE_VALUE)
		{
			l->packed = 2;
			continue;              /* (unreadable: left, not deleted) */
		}
		length = GetFileSize(file, NULL);
		head[0] = (unsigned char)n;
		head[1] = 0;
		memcpy(head + 2, l->name, n);
		head[2 + n] = (unsigned char)length;
		head[3 + n] = (unsigned char)(length >> 8);
		head[4 + n] = (unsigned char)(length >> 16);
		head[5 + n] = (unsigned char)(length >> 24);
		z.next_in = head;
		z.avail_in = 6 + n;
		unreadable = length == INVALID_FILE_SIZE;
		fits = !unreadable && deflate(&z, Z_NO_FLUSH) == Z_OK && z.avail_out;
		file_adler = adler32(adler, head, 6 + n);
		/* (installer 84: in pieces of the scratch's size, so a log bigger than it goes too: Llama's long games' logs,
		over 3 MB, had been left on every send) */
		while (fits && at < length)
		{
			unsigned long piece = length - at < MOST_KEPT ? length - at : MOST_KEPT;
			unreadable = !ReadFile(file, scratch, piece, &got, NULL) || got != piece;
			if (unreadable)
			{
				fits = 0;
				break;
			}
			z.next_in = scratch;
			z.avail_in = piece;
			at += piece;
			/* (the last piece with a sync flush: everything so far is out and the stream byte-aligned, so it can end
			here) */
			fits = deflate(&z, at == length ? Z_SYNC_FLUSH : Z_NO_FLUSH) == Z_OK && z.avail_out && !z.avail_in;
			file_adler = adler32(file_adler, scratch, piece);
		}
		if (fits && !length)
			fits = deflate(&z, Z_SYNC_FLUSH) == Z_OK && z.avail_out;
		CloseHandle(file);
		if (!fits && (unreadable || !in))
		{
			/* (unreadable, or too big for a whole bundle: left, and not counted as waiting for room. What of it went
			into the stream can't be taken out: the pack ends after the one before it, or, the first, starts again) */
			l->packed = 2;
			if (in)
				break;
			deflateReset(&z);
			z.next_out = out;
			z.avail_out = room;
			continue;
		}
		if (!fits)
			break;                 /* (no room for this one: the stream ends after the one before it) */
		adler = file_adler;
		done_out = (unsigned long)z.total_out;
		done_in += 6 + n + length;
		l->packed = 1;
		in++;
	}
	deflateEnd(&z);
	if (!in)
		return 0;
	/* its ending, after the last whole file: an empty last stored block, then the Adler-32 of all that came before */
	out[done_out + 0] = 0x01;
	out[done_out + 1] = 0x00;
	out[done_out + 2] = 0x00;
	out[done_out + 3] = 0xFF;
	out[done_out + 4] = 0xFF;
	out[done_out + 5] = (unsigned char)(adler >> 24);
	out[done_out + 6] = (unsigned char)(adler >> 16);
	out[done_out + 7] = (unsigned char)(adler >> 8);
	out[done_out + 8] = (unsigned char)adler;
	done_out += 9;
	memset(entry, 0, ENTRY);
	memcpy(entry, "H1U/perf/logs.pack", 18);
	put32(entry + 64, done_in);
	put32(entry + 68, 0);
	put32(entry + 72, done_in);
	put32(entry + 76, done_out);
	*size += ENTRY + done_out;
	return 1;
}

int logs_send(char const *url, char const *install, char const *own_log, unsigned long build, unsigned long installer_version,
	int developer, char *code, int *files, unsigned long *kilobytes, int *removed, int *left, int *stuck,
	struct download_report const *report, char *error)
{
	static char const *const top[] = {"oxbox_log.txt", "oxbox_log_previous.txt", "opence.ini", "opence_release.txt",
		"opence_showcase.txt", "stabbed.txt"};
	unsigned char *bundle = malloc(MOST_BUNDLE), *scratch = malloc(MOST_KEPT), digest[32];
	char address[64], answer[128], want[16];
	unsigned long size = BUNDLE_HEADER;
	uint64_t stamp[2];
	struct sha256 s;
	int i, result = 1;

	*files = 0;
	*kilobytes = 0;
	*removed = *left = *stuck = 0;
	log_file_count = 0;
	code[0] = 0;
	if (!bundle || !scratch)
	{
		text_print(error, 256, "not enough memory");
		goto done;
	}
	/* what's sent: the installer's log, the game's logs and settings, its perf files (most important first) */
	pick_count = 0;
	if (own_log)
		pick("installer/installer_log.txt", own_log, 2u * 1024u * 1024u);
	if (install)
	{
		char pattern[260];
		WIN32_FIND_DATAA found;
		HANDLE find;
		for (i = 0; i < (int)(sizeof(top) / sizeof(top[0])); i++)
			pick_in(install, top[i], i < 2 ? MOST_KEPT : 256u * 1024u);
		/* (installer 85: the sweep's own table and its marks always; before, the first MOST_PERF_FILES sweep_* files in
		the folder's order went, which left out the newest pass's table once old pass files piled up) */
		pick_in(install, "perf\\sweep.csv", 1024u * 1024u);
		pick_in(install, "perf\\sweep_marks.txt", 256u * 1024u);
		pick_in(install, "perf\\sweep_hangs.txt", 512u * 1024u);
		pick_in(install, "debug.txt", 1024u * 1024u);
		/* perf's files: the sweeps' (sweep_*: the newest MOST_PERF_FILES - 2 of the rest), and the newest
		MOST_PERF_LOGS of the others (installer 74: perf_log = 1 writes one a map played, which piled up; installer 77:
		those are in perf\logs\ now, and in developer mode they all go in the pack below, so here only the others) */
		static struct newest logs[MOST_PERF_LOGS], sweeps[MOST_PERF_FILES - 2];
		int count = 0, sweep_count = 0, k, f;
		for (f = 0; f < 2; f++)
		{
			text_print(pattern, sizeof(pattern), f ? "%s\\perf\\logs\\*" : "%s\\perf\\*", install);
			if (f && developer)
				break;
			find = FindFirstFileA(pattern, &found);
			if (find == INVALID_HANDLE_VALUE)
				continue;
			do
			{
				char name[64];
				if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || (!f && (!_stricmp(found.cFileName, "sweep.csv") ||
					!_stricmp(found.cFileName, "sweep_marks.txt") || !_stricmp(found.cFileName, "sweep_hangs.txt"))))
					continue;              /* (picked above) */
				text_print(name, sizeof(name), f ? "perf\\logs\\%s" : "perf\\%s", found.cFileName);
				if (!f && !_strnicmp(found.cFileName, "sweep", 5))
					newest_add(sweeps, &sweep_count, MOST_PERF_FILES - 2, name, &found.ftLastWriteTime);
				else if (!(!f && developer && is_old_map_log(found.cFileName)))   /* (those go in the pack) */
					newest_add(logs, &count, MOST_PERF_LOGS, name, &found.ftLastWriteTime);
			} while (FindNextFileA(find, &found));
			FindClose(find);
		}
		for (k = 0; k < sweep_count; k++)
			pick_in(install, sweeps[k].name, 1024u * 1024u);
		for (k = 0; k < count; k++)
			pick_in(install, logs[k].name, 1024u * 1024u);
		if (developer)
			log_files_find(install);
	}
	for (i = 0; i < pick_count; i++)
	{
		char *slash;
		while ((slash = strchr(picks[i].name, '\\')) != NULL)
			*slash = '/';
		*files += add(&picks[i], bundle, &size, scratch);
	}
	/* (developer mode: the per-map logs last, in the room that's left) */
	if (add_pack(bundle, &size, scratch))
		++*files;
	if (!*files)
	{
		text_print(error, 256, "there are no logs to send");
		goto done;
	}
	/* its code: from the clock's fine count and the bundle */
	stamp[0] = __builtin_ia32_rdtsc();
	stamp[1] = KeQueryPerformanceCounter();
	sha256_start(&s);
	sha256_add(&s, stamp, sizeof(stamp));
	sha256_add(&s, bundle + BUNDLE_HEADER, size - BUNDLE_HEADER);
	sha256_end(&s, digest);
	for (i = 0; i < 8; i++)
		code[i] = alphabet[digest[i] & 31];
	code[8] = 0;
	memset(bundle, 0, BUNDLE_HEADER);
	memcpy(bundle, "OXLG", 4);
	put32(bundle + 0x04, 1);
	memcpy(bundle + 0x08, code, 8);
	put32(bundle + 0x10, LOGS_SOURCE_INSTALLER);
	put32(bundle + 0x14, build);
	put32(bundle + 0x18, installer_version);
	put32(bundle + 0x1C, (uint32_t)*files);
	put32(bundle + 0x20, size);
	put32(bundle + 0x24, crc_add(crc_add(0, NULL, 0), bundle + BUNDLE_HEADER, size - BUNDLE_HEADER));
	*kilobytes = (size + 1023) / 1024;
	if (download_network(report, address, error) ||
		download_post(url, bundle, size, answer, sizeof(answer), report, error))
		goto done;
	text_print(want, sizeof(want), "ok %s", code);
	if (strcmp(answer, want))
	{
		text_print(error, 256, "the server's answer was \"%.60s\"", answer);
		goto done;
	}
	result = 0;
	/* the server has them: the per-map logs sent are deleted (developer mode), the rest wait for the next time */
	for (i = 0; i < log_file_count; i++)
	{
		if (log_files[i].packed == 1 && DeleteFileA(log_files[i].path))
			++*removed;
		else if (log_files[i].packed)
			++*stuck;              /* (installer 84: one that can't go however often it's sent, said apart) */
		else
			++*left;
	}
done:
	free(bundle);
	free(scratch);
	if (result)
		code[0] = 0;
	return result;
}
