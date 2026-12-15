/*
OXBOX_ENTRY.C

The proof of concept's entry point and log. The XBE is the retail Halo XBE with OpenCE's game code added in a new
section: the retail startup (mainXapiStartup) initializes XAPI, the C runtime and the libraries as usual, then
calls oxbox_entry where it called the retail main; oxbox_entry runs OpenCE's main (source/shell/shell_xbox.c).
*/

#include "platform.h"

#include <stdarg.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include "oxbox_overlay.h"
#define OXBOX_QUIESCE_DEFINE
#include "net/oxbox_quiesce.h"
#include "oxbox_perf.h"

int main(void);
int halo_linux_vsnprintf(char *buffer, size_t count, const char *format, va_list arguments);
BOOL WINAPI FlushFileBuffers(HANDLE file);

/* ---------- the log: oxbox_log.txt beside the XBE, and a ring in memory (readable with a debugger)

The game thread (and the network's threads) only append to the ring: a writer thread of its own copies what's new
to the file every 100 ms and has the drive write it out every 2 seconds. (It used to write and flush from the
game thread, and a flush took the hard drive 20 to 50 ms on a real Xbox: a dropped frame or two every few seconds
of play, the perf log's "input" and "network" steps.) A crash loses at most the last 2 seconds, as before. */

char oxbox_log_ring[0x4000];   /* (a power of two) */
unsigned long oxbox_log_ring_position;   /* (the head: all that was ever logged; the ring keeps the last 16 KB) */
char oxbox_debug_ring[0x1000];           /* (debug.txt's last lines, for a debugger: they have their own file) */
unsigned long oxbox_debug_ring_position;
static unsigned long log_ring_tail;      /* (what the writer has written out) */
static unsigned long log_lost;           /* (bytes the ring dropped before the writer got to them) */
/* (the kernel's critical section: the retail XBE's import table hasn't it, so from the kernel's exports: 291, 277
and 294 are RtlInitializeCriticalSection, RtlEnterCriticalSection and RtlLeaveCriticalSection) */
typedef void (__stdcall *log_lock_proc)(RTL_CRITICAL_SECTION *section);
static RTL_CRITICAL_SECTION log_lock;
static log_lock_proc log_lock_enter, log_lock_leave;
static int log_lock_ready;
void *oxbox_kernel_export(unsigned long ordinal);
static HANDLE log_file = INVALID_HANDLE_VALUE;
static int log_opened;
static HANDLE log_writer;
unsigned long oxbox_stage;   /* how far start-up got (a debugger reads it) */

/* a byte to the debug serial port (COM1, 0x3F8: xemu's isa-serial when started with one). A real Xbox has no
UART there: its line status register reads 0xFF, and then the port is left alone. */
static int serial_state;   /* 0 = not checked, 1 = present, 2 = absent */

static void serial_put(char c)
{
	unsigned char status;
	int tries = 1000;

	if (!serial_state)
	{
		__asm__ volatile ("inb %w1, %0" : "=a"(status) : "Nd"(0x3FD));
		serial_state = status != 0xFF && (status & 0x60) == 0x60 ? 1 : 2;
	}
	if (serial_state != 1)
		return;
	do
		__asm__ volatile ("inb %w1, %0" : "=a"(status) : "Nd"(0x3FD));
	while (!(status & 0x20) && --tries);
	__asm__ volatile ("outb %0, %w1" : : "a"(c), "Nd"(0x3F8));
}

static void log_open(void)
{
	if (log_opened)
		return;
	log_opened = 1;
	/* d:, else (D: can't be written, as a disc or an ISO) T:, the game's title data on the hard drive, E:\TDATA\4c4a4855.
	The last boot's log is kept beside it: after a crash it's the one that tells, and Send logs sends it too */
	{
		static char path[] = "d:\\oxbox_log.txt", previous[] = "d:\\oxbox_log_previous.txt";
		int k;

		for (k = 0; k < 2 && log_file == INVALID_HANDLE_VALUE; k++)
		{
			path[0] = previous[0] = "dT"[k];
			DeleteFileA(previous);
			MoveFileA(path, previous);
			log_file = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		}
		if (k == 2 && log_file != INVALID_HANDLE_VALUE)
		{
			static const char note[] = "oxbox: D: can't be written: this log is on T: (E:\\TDATA\\4c4a4855)\r\n";
			unsigned long done;

			WriteFile(log_file, note, sizeof(note) - 1, &done, NULL);
		}
	}
	if (log_file == INVALID_HANDLE_VALUE)
	{
		char note[64];
		unsigned long error = GetLastError(), i, n = 0;
		const char *prefix = "oxbox: d:\\oxbox_log.txt: error ";

		for (i = 0; prefix[i]; i++) note[n++] = prefix[i];
		for (i = 1000000000; i; i /= 10) if (error >= i || i == 1) note[n++] = (char)('0' + error / i % 10);
		note[n++] = '\r'; note[n++] = '\n';
		for (i = 0; i < n; i++) serial_put(note[i]);
	}
}

/* what the ring has past the tail, to the file (from the writer thread, or the crashing one); flush: and to the
disk */
static void log_write_out(int flush)
{
	static char batch[2048];
	unsigned long written;

	for (;;)
	{
		unsigned long head, tail, count, index;

		if (log_lock_ready)
			log_lock_enter(&log_lock);
		head = oxbox_log_ring_position;
		tail = log_ring_tail;
		if (head - tail > sizeof(oxbox_log_ring))
		{
			/* (the writer fell behind: the oldest of what's not written is gone) */
			log_lost += head - tail - sizeof(oxbox_log_ring);
			tail = head - sizeof(oxbox_log_ring);
		}
		count = head - tail;
		if (count > sizeof(batch))
			count = sizeof(batch);
		for (index = 0; index < count; index++)
			batch[index] = oxbox_log_ring[(tail + index) & (sizeof(oxbox_log_ring) - 1)];
		log_ring_tail = tail + count;
		if (log_lock_ready)
			log_lock_leave(&log_lock);
		if (!count)
			break;
		log_open();
		if (log_file == INVALID_HANDLE_VALUE)
			return;
		WriteFile(log_file, batch, count, &written, NULL);
	}
	if (flush && log_file != INVALID_HANDLE_VALUE)
		FlushFileBuffers(log_file);
}

static unsigned long __stdcall log_writer_thread(void *unused)
{
	unsigned long last_flush = GetTickCount();

	(void)unused;
	for (;;)
	{
		unsigned long now;

		Sleep(100);
		{
			extern volatile unsigned long oxbox_writer_heartbeat;   /* (oxbox_sdk.c: the boot's watch) */

			oxbox_writer_heartbeat++;
		}
		now = GetTickCount();
		log_write_out(now - last_flush >= 2000);
		if (now - last_flush >= 2000)
			last_flush = now;
	}
	return 0;
}

static void log_write(const char *text, unsigned long length)
{
	unsigned long index;

	for (index = 0; index < length; index++)
		serial_put(text[index]);

	if (!log_lock_ready)
	{
		log_lock_proc initialize = (log_lock_proc)oxbox_kernel_export(291);

		log_lock_enter = (log_lock_proc)oxbox_kernel_export(277);
		log_lock_leave = (log_lock_proc)oxbox_kernel_export(294);
		if (initialize && log_lock_enter && log_lock_leave)
		{
			initialize(&log_lock);
			log_lock_ready = 1;
		}
	}
	if (log_lock_ready)
		log_lock_enter(&log_lock);
	for (index = 0; index < length; index++)
		oxbox_log_ring[(oxbox_log_ring_position++) & (sizeof(oxbox_log_ring) - 1)] = text[index];
	if (log_lock_ready)
		log_lock_leave(&log_lock);
	/* (until the writer thread runs, from start-up: written straight out, as before) */
	if (!log_writer)
		log_write_out(0);
}

/* everything logged so far written out and flushed to the disk now (a crash's report, a halt's) */
void oxbox_log_flush(void)
{
	log_write_out(1);
}

/* the writer thread, once the kernel's services are up (oxbox_entry) */
static void log_start_writer(void)
{
	log_write_out(0);
	log_writer = CreateThread(NULL, 0x4000, log_writer_thread, NULL, 0, NULL);
	/* (at the game's own priority: below it, the thread starved while the game had the processor to itself, and
	the log stopped) */
	if (!log_writer)
		platform_log("the log has no writer thread: written from the game thread instead");
}

/* debug.txt's lines: the serial port and their own ring (their file is Halo's) */
void oxbox_log_text(const char *text, unsigned long length)
{
	unsigned long index;

	for (index = 0; index < length; index++)
		serial_put(text[index]);

	for (index = 0; index < length; index++)
		oxbox_debug_ring[(oxbox_debug_ring_position++) & (sizeof(oxbox_debug_ring) - 1)] = text[index];
}

void platform_log(const char *format, ...)
{
	char line[1024];
	va_list arguments;
	int length;

	strcpy(line, "oxbox: ");
	va_start(arguments, format);
	length = halo_linux_vsnprintf(line + 7, sizeof(line) - 9, format, arguments);
	va_end(arguments);
	if (length < 0) length = 0;
	length = (int)strlen(line);
	if (length > (int)sizeof(line) - 2) length = sizeof(line) - 2;
	line[length++] = '\r';
	line[length++] = '\n';
	log_write(line, length);
}

void platform_unimplemented(const char *name)
{
	static const char *reported[256];
	static int count;
	int index;

	for (index = 0; index < count; index++)
		if (reported[index] == name)
			return;
	if (count < 256)
		reported[count++] = name;
	platform_log("not provided: %s", name);
}

/* ---------- the kernel's exports

The retail XBE's own kernel imports are in its thunk table (the start of .rdata, the same on all three discs), which
the kernel's loader filled with their addresses: those are taken from there, as the loader found them. The others, from
the kernel's export table: found through the kernel's PE header at 0x80010000, as retail kernels have it; failing that
(a BIOS whose kernel has no readable header there: a Stellar console's, 2026-12-11, gave every export as none), found
in the kernel's memory as the table whose entries give the imports' addresses (exports_find). */

#define OXBOX_THUNKS ((const unsigned long *)0x1d6620)
/* the thunk table's ordinals, in its order (port/oxbox/tools: the retail XBE header's kernel thunk table, XOR
0x5B6D40B6, entries 0x80000000 | ordinal) */
static const unsigned short oxbox_thunk_ordinals[] =
{
	294, 277, 250, 143, 246, 259, 224, 302, 238, 258, 255, 187, 189, 16, 289, 225, 186, 192, 221, 234,
	235, 99, 305, 128, 156, 304, 184, 199, 217, 181, 308, 113, 14, 149, 97, 145, 159, 161, 129, 107,
	65, 74, 301, 226, 178, 165, 164, 171, 49, 215, 203, 236, 219, 190, 211, 172, 202, 167, 210, 207,
	233, 218, 198, 232, 200, 196, 166, 180, 182, 179, 40, 67, 336, 335, 337, 323, 325, 24, 356, 269,
	291, 322, 125, 360, 83, 87, 81, 17, 359, 358, 44, 160, 47, 98, 109, 151, 279, 327, 328, 173,
	175, 119, 176, 1, 2, 3, 4, 8, 100, 168, 23, 15, 137, 153, 142, 139, 252, 253, 158, 339,
	338, 150, 349, 347, 346, 340, 345, 353, 42, 41, 95, 312, 126, 127,
};
#define OXBOX_THUNK_COUNT (sizeof(oxbox_thunk_ordinals) / sizeof(oxbox_thunk_ordinals[0]))

/* the kernel's export address table (RVAs from its base, ordinal 1 first) and its length; how it was found (0 not
looked yet, 1 its header, 2 found in memory, 3 not found: the imports alone) */
static const unsigned long *exports_table;
static unsigned long exports_base, exports_count;
int oxbox_exports_how;
/* (for the log, when the header didn't give it: the header's first bytes and its export fields, the pages searched) */
static unsigned long exports_header[16], exports_header_facts[6], exports_pages_searched;

/* an import's address as the loader resolved it (0: not one of them) */
static unsigned long thunk_address(unsigned long ordinal)
{
	unsigned long index;

	for (index = 0; index < OXBOX_THUNK_COUNT; index++)
		if (oxbox_thunk_ordinals[index] == ordinal)
			return OXBOX_THUNKS[index];
	return 0;
}

/* an import's address as the table is matched against it (lab -DOXBOX_TEST_HOOKED_IMPORTS: NtClose and PhyGetLinkState
as if a BIOS had sent them to its own code) */
static unsigned long exports_match_address(unsigned long index)
{
#if defined(OXBOX_TEST_HOOKED_IMPORTS)
	if (oxbox_thunk_ordinals[index] == 187 || oxbox_thunk_ordinals[index] == 252)
		return OXBOX_THUNKS[index] + 0x40000000;
#endif
	return OXBOX_THUNKS[index];
}

static unsigned long exports_match_ordinal(unsigned long ordinal)
{
	unsigned long index;

	for (index = 0; index < OXBOX_THUNK_COUNT; index++)
		if (oxbox_thunk_ordinals[index] == ordinal)
			return exports_match_address(index);
	return 0;
}

/* whether a page holds an import the loader resolved (or is the kernel's first page): a page known to be mapped.
v1.299 searched the kernel's first 2 MB whole: a Stellar BIOS console stopped dead in it (an unmapped page) */
static int exports_page_known(unsigned long page)
{
	unsigned long index;

	if (page == 0x80010000)
		return 1;
	for (index = 0; index < OXBOX_THUNK_COUNT; index++)
		if ((OXBOX_THUNKS[index] & ~0xFFFUL) == page)
			return 1;
	return 0;
}

/* whether bytes from an address are all in pages known to be mapped */
static int exports_span_known(unsigned long address, unsigned long bytes)
{
	unsigned long page;

	for (page = address & ~0xFFFUL; page < address + bytes; page += 0x1000)
		if (!exports_page_known(page))
			return 0;
	return 1;
}

/* how many of the imports a table and base give as the loader resolved them (of `compared`, those the table has).
A BIOS may send some imports to its own code (the Stellar console's: one at c10d66f2): most must agree, not all */
static unsigned long exports_agreeing(const unsigned long *table, unsigned long base, unsigned long count,
	unsigned long *compared)
{
	unsigned long index, agree = 0;

	*compared = 0;
	for (index = 0; index < OXBOX_THUNK_COUNT; index++)
	{
		unsigned long ordinal = oxbox_thunk_ordinals[index];

		if (ordinal - 1 >= count)
			continue;
		(*compared)++;
		if (base + table[ordinal - 1] == exports_match_address(index))
			agree++;
	}
	return agree;
}

static int exports_agree(const unsigned long *table, unsigned long base, unsigned long count)
{
	unsigned long compared, agree = exports_agreeing(table, base, count, &compared);

	return agree >= 64 && agree * 4 >= compared * 3;
}

/* the largest ordinal the imports use (the table's words a match reads) */
#define EXPORTS_READ 360

/* whether a page may be read: one known to be mapped, or one the kernel (MmQueryAddressProtect, 179: an import) says is
mapped readable, not a guard page */
static int exports_page_readable(unsigned long page)
{
	unsigned long (__stdcall *protect)(unsigned long) = (unsigned long (__stdcall *)(unsigned long))thunk_address(179);
	unsigned long how;

	if (exports_page_known(page))
		return 1;
	if (!protect)
		return 0;
	how = protect(page);
	return (how & 0xEE) && !(how & 0x100);
}

/* the table looked for in a page: a run of entries whose differences are two imports' address differences (a few pairs,
as a BIOS may send one to its own code), then most imports agree. Entries RVAs from a base in the kernel's first 4 MB,
or (base 0) addresses. Logged and written out before the read */
static int exports_search_page(unsigned long page)
{
	static const unsigned short pairs[4][2] = { { 187, 252 }, { 219, 202 }, { 15, 17 }, { 184, 199 } };
	const unsigned long *word = (const unsigned long *)page, *end = (const unsigned long *)(page + 0x1000);
	unsigned long pair;

	exports_pages_searched++;
	if (log_writer)
	{
		platform_log("kernel: reading %08lx", page);
		oxbox_log_flush();
	}
	if (!exports_page_readable(page + 0x1000))
		end -= EXPORTS_READ;
	for (; word < end; word++)
		for (pair = 0; pair < 4; pair++)
		{
			unsigned long first = exports_match_ordinal(pairs[pair][0]);
			unsigned long second = exports_match_ordinal(pairs[pair][1]);
			unsigned long kernel_base = first - word[pairs[pair][0] - 1];

			if (word[pairs[pair][1] - 1] - word[pairs[pair][0] - 1] == second - first &&
				(!kernel_base || (kernel_base >= 0x80000000 && kernel_base < 0x80400000)) &&
				exports_agree(word, kernel_base, EXPORTS_READ))
			{
				exports_table = word;
				exports_base = kernel_base;
				exports_count = EXPORTS_READ;
				/* (as long as its entries stay inside the kernel's first 4 MB, and their pages may be read) */
				while (exports_count < 1024 &&
					exports_page_readable((unsigned long)(word + exports_count) & ~0xFFFUL) &&
					word[exports_count] && word[exports_count] + kernel_base - 0x80000000 < 0x400000)
					exports_count++;
				oxbox_exports_how = 2;
				return 1;
			}
		}
	return 0;
}

static void exports_find(void)
{
	const unsigned char *base = (const unsigned char *)0x80010000;
	unsigned long pe = *(const unsigned long *)(base + 0x3C);
	unsigned long index;

	oxbox_exports_how = 3;
	/* (the header's way: retail kernels. Each read in a page known to be mapped) */
	if (pe + 0x7C <= 0x1000)
	{
		unsigned long export_rva = *(const unsigned long *)(base + pe + 0x78);

		exports_header_facts[0] = *(const unsigned long *)(base + pe);
		exports_header_facts[1] = export_rva;
		if (export_rva && export_rva < 0x400000 && exports_span_known(0x80010000 + export_rva, 0x20))
		{
			const unsigned long *directory = (const unsigned long *)(base + export_rva);
			const unsigned long *table = (const unsigned long *)(base + directory[7]);

			exports_header_facts[2] = directory[4];
			exports_header_facts[3] = directory[5];
			exports_header_facts[4] = directory[7];
			if (directory[4] == 1 && directory[5] >= EXPORTS_READ && directory[5] < 1024 &&
				directory[7] < 0x400000 && exports_span_known((unsigned long)table, directory[5] * 4))
			{
				unsigned long compared;

				exports_header_facts[5] = exports_agreeing(table, (unsigned long)base, directory[5], &compared);
#if !defined(OXBOX_TEST_NO_KERNEL_HEADER)
				if (exports_agree(table, (unsigned long)base, directory[5]))
				{
					exports_table = table;
					exports_base = (unsigned long)base;
					exports_count = directory[5];
					oxbox_exports_how = 1;
					return;
				}
#endif
			}
		}
	}
	for (index = 0; index < 16; index++)
		exports_header[index] = ((const unsigned long *)base)[index];
	/* (a console whose kernel stops a read here would end its log on the page being read: each line written out
	before it. Only once the log has its writer; never on a kernel whose header gives the table) */
	if (log_writer)
	{
		platform_log("kernel: header %08lx %08lx %08lx %08lx, 3c %lx, PE %lx, exports %lx: %lu %lu %lx, %lu agree: searching",
			exports_header[0],
			exports_header[1], exports_header[2], exports_header[3], exports_header[15], exports_header_facts[0],
			exports_header_facts[1], exports_header_facts[2], exports_header_facts[3], exports_header_facts[4],
			exports_header_facts[5]);
		oxbox_log_flush();
	}
	/* (else the table itself: first in the pages known to be mapped, then (v1.302: the Stellar console's wasn't in
	those 26) in every page the kernel says may be read, from its first to 256 KB past its last import) */
	{
		unsigned long page, top = 0x80010000;

#if !defined(OXBOX_TEST_WIDE_SEARCH)
		for (index = 0; index <= OXBOX_THUNK_COUNT; index++)
		{
			page = index < OXBOX_THUNK_COUNT ? OXBOX_THUNKS[index] & ~0xFFFUL : 0x80010000;
			if (page < 0x80000000 || page >= 0x84000000)
				continue;
			{
				unsigned long earlier;

				/* (each page once) */
				for (earlier = 0; earlier < index && (OXBOX_THUNKS[earlier] & ~0xFFFUL) != page; earlier++)
					;
				if (earlier < index)
					continue;
			}
			if (exports_search_page(page))
				return;
		}
#endif
		for (index = 0; index < OXBOX_THUNK_COUNT; index++)
			if (OXBOX_THUNKS[index] >= top && OXBOX_THUNKS[index] < 0x80400000)
				top = OXBOX_THUNKS[index];
		top = (top & ~0xFFFUL) + 0x40000;
#if defined(OXBOX_TEST_WIDE_SEARCH)
		{
			unsigned long (__stdcall *protect)(unsigned long) = (unsigned long (__stdcall *)(unsigned long))thunk_address(179);
			unsigned long readable = 0, unknown = 0;

			for (page = 0x80010000; page < top; page += 0x1000)
				if (!exports_page_known(page))
				{
					unknown++;
					if (exports_page_readable(page))
					{
						volatile const unsigned long *word = (volatile const unsigned long *)page;
						unsigned long n, sum = 0;

						/* (every word read: what MmQueryAddressProtect calls readable must be) */
						for (n = 0; n < 1024; n++)
							sum += word[n];
						readable += 1 + (sum & 0);
					}
				}
			platform_log("kernel lab: up to %08lx, %lu pages not known, %lu readable (MmQueryAddressProtect %p: first page %lx)",
				top, unknown, readable, protect, protect ? protect(0x80010000) : 0);
		}
#endif
		for (page = 0x80010000; page < top; page += 0x1000)
		{
#if !defined(OXBOX_TEST_WIDE_SEARCH)
			if (exports_page_known(page))
				continue;
#endif
			if (exports_page_readable(page) && exports_search_page(page))
				return;
		}
	}
}

void *oxbox_kernel_export(unsigned long ordinal)
{
	unsigned long address = thunk_address(ordinal);

	if (address)
		return (void *)address;
#if defined(OXBOX_TEST_NO_EXPORTS)
	/* (lab: as the Stellar console's kernel, no table: every fallback taken, but for D: set from the XBE's path, which a
	dashboard sets and xemu's test disks, booting it as the dashboard, don't) */
	if (ordinal != 326 && ordinal != 69)
		return NULL;
#endif
#if defined(OXBOX_TEST_NO_IMAGE_NAME)
	/* (lab: no XeImageFileName either, as the Stellar console's kernel: started by the installer, whose launch sets D:) */
	if (ordinal == 326)
		return NULL;
#endif
	if (!oxbox_exports_how)
		exports_find();
	if (!exports_table || ordinal < 1 || ordinal - 1 >= exports_count || !exports_table[ordinal - 1])
		return NULL;
	return (void *)(exports_base + exports_table[ordinal - 1]);
}

/* ---------- D: is the XBE's own folder

A dashboard maps D: to the folder of the XBE it launches; booted by the kernel as the dashboard itself
(C:\\xboxdash.xbe, as the xemu test disks do), D: stays the DVD drive, and the game finds no d:\\maps. So D: is
pointed at the folder in the kernel's XeImageFileName, as XAPI's XapiMapLetterToDirectory does. */

typedef struct { unsigned short length, maximum_length; char *buffer; } oxbox_object_string;

/* d:\ and the XBE's own file name; the path the kernel loaded it from (oxbox_sdk.c's launches and the perf sweep's
restart start the game's installer, updater or itself from its folder) */
static char oxbox_image_name[64] = "d:\\";
char oxbox_image_path[260];

static void map_d_to_image_folder(void)
{
	oxbox_object_string *image = oxbox_kernel_export(326);   /* XeImageFileName */
	LONG (WINAPI *create_link)(oxbox_object_string *, oxbox_object_string *) = oxbox_kernel_export(67);
	LONG (WINAPI *delete_link)(oxbox_object_string *) = oxbox_kernel_export(69);
	static char folder[260];
	static char link_name[] = "\\??\\D:";
	oxbox_object_string link = { sizeof(link_name) - 1, sizeof(link_name), link_name }, target;
	int length, last_slash = -1, i;
	LONG status;

	if (!image || !image->buffer || !create_link || !delete_link)
	{
		/* (D: as the launcher set it: an install's XBE is default.xbe, in the folder D:'s link names. v1.303: a Stellar
		console's kernel gives no XeImageFileName, and OPTIONS > INSTALLER/SEND LOGS and the update's A did nothing.
		NtOpenSymbolicLinkObject, NtQuerySymbolicLinkObject and NtClose are Halo's own imports) */
		LONG (WINAPI *open_link)(void **, void *) = oxbox_kernel_export(203);
		LONG (WINAPI *query_link)(void *, oxbox_object_string *, unsigned long *) = oxbox_kernel_export(215);
		LONG (WINAPI *close_handle)(void *) = oxbox_kernel_export(187);
		struct { void *root; oxbox_object_string *name; unsigned long attributes; } attributes = { NULL, &link, 0x40 };
		void *handle;
		unsigned long returned;

		strcpy(oxbox_image_name, "d:\\default.xbe");
		target.length = 0;
		target.maximum_length = sizeof(oxbox_image_path) - 16;
		target.buffer = oxbox_image_path;
		if (open_link && query_link && close_handle && open_link(&handle, &attributes) >= 0)
		{
			if (query_link(handle, &target, &returned) < 0 || !target.length)
				oxbox_image_path[0] = 0;
			else
				strcpy(oxbox_image_path + target.length - (oxbox_image_path[target.length - 1] == '\\'), "\\default.xbe");
			close_handle(handle);
		}
		platform_log("D: as set: %s", oxbox_image_path);
		return;
	}
	length = image->length < sizeof(folder) - 2 ? image->length : sizeof(folder) - 2;
	for (i = 0; i < length; i++)
	{
		folder[i] = image->buffer[i];
		if (folder[i] == '\\')
			last_slash = i;
	}
	if (last_slash < 0)
		return;
	folder[last_slash + 1] = 0;
	target.length = (unsigned short)(last_slash + 1);
	target.maximum_length = target.length + 1;
	target.buffer = folder;
	/* (its file name, for oxbox_effects_image) */
	for (i = last_slash + 1; i < length && i - last_slash < (int)sizeof(oxbox_image_name) - 3; i++)
		oxbox_image_name[3 + i - last_slash - 1] = image->buffer[i];
	/* (and its whole path, read without D: if d:\<name> can't be: own_xbe_open) */
	for (i = 0; i < length && i < (int)sizeof(oxbox_image_path) - 1; i++)
		oxbox_image_path[i] = image->buffer[i];
	oxbox_image_path[i] = 0;
	delete_link(&link);
	status = create_link(&link, &target);
	platform_log("D: is %s (status %08lx); the XBE: %s", folder, (unsigned long)status, oxbox_image_path);
}

/* ---------- the game on a disc (v1.307): a DVD the player burned of their install, or an ISO loader's image of it,
which D: can't write. What the game keeps then goes on the hard drive: small files in T: (its storage, E:\TDATA\
4c4a4855), the maps the player adds (the library, map sharing) in a folder of its own, oxbox_disc_home. An update can't
change the disc either: the installer builds it into T:\update (default.xbe, opence_release.txt, its own copy in
updater\), and the disc's XBE starts it as a retail game starts its title update from TDATA; that XBE then points D: at
the disc. oxbox_disc: 0 the game's folder is on a hard drive; 1 started from a disc; 2 the update, started from T:\update,
with the disc as D: */
int oxbox_disc;
char oxbox_disc_home[64];   /* (with its last backslash: "F:\Halo 1 Unlimited disc\"; "" off a disc) */

#ifndef OXBOX_BUILD_NUMBER
#define OXBOX_BUILD_NUMBER 0
#endif
#define DISC_UPDATE_DEVICE "\\Device\\Harddisk0\\Partition1\\TDATA\\4c4a4855\\update\\"
#define DISC_DRIVE_DEVICE "\\Device\\CdRom0\\"
#define DISC_UPDATE_TRIES 2   /* (an update that didn't reach the menus this many times running: the disc's own is played) */
#ifndef INVALID_FILE_ATTRIBUTES
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)
#endif
int halo_linux_snprintf(char *buffer, size_t count, const char *format, ...);

/* a file's "word N" number (opence_release.txt's "build 307", "data 1"): `otherwise` when the file or the word isn't
there; *present: whether the file is */
static unsigned long release_number(char const *path, char const *word, unsigned long otherwise, int *present)
{
	HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	char text[512], *at;
	unsigned long got = 0, n = strlen(word);

	if (present)
		*present = file != INVALID_HANDLE_VALUE;
	if (file == INVALID_HANDLE_VALUE)
		return otherwise;
	if (!ReadFile(file, text, sizeof(text) - 1, &got, NULL))
		got = 0;
	CloseHandle(file);
	text[got] = 0;
	for (at = text; (at = strstr(at, word)) != NULL; at += n)
		if ((at == text || at[-1] == '\n') && at[n] == ' ')
			return strtoul(at + n + 1, NULL, 10);
	return otherwise;
}

/* D: pointed at another folder (a device path with its last backslash) */
static LONG relink_d(char *target)
{
	LONG (WINAPI *create_link)(oxbox_object_string *, oxbox_object_string *) = oxbox_kernel_export(67);
	LONG (WINAPI *delete_link)(oxbox_object_string *) = oxbox_kernel_export(69);
	static char link_name[] = "\\??\\D:";
	oxbox_object_string link = { sizeof(link_name) - 1, sizeof(link_name), link_name };
	oxbox_object_string to = { (unsigned short)strlen(target), (unsigned short)(strlen(target) + 1), target };

	if (!create_link || !delete_link)
		return -1;
	delete_link(&link);
	return create_link(&link, &to);
}

/* where the game was started from: a disc, the update a disc's XBE started (then D: becomes the disc, when it's a Halo
1 Unlimited disc), or a hard drive */
static void disc_detect(void)
{
	static char disc[] = DISC_DRIVE_DEVICE, update[] = DISC_UPDATE_DEVICE;
	int _strnicmp(const char *a, const char *b, size_t count);

	if (!_strnicmp(oxbox_image_path, "\\Device\\CdRom", 13))
	{
		oxbox_disc = 1;
		platform_log("disc: started from a disc: what the game keeps goes on the hard drive");
		return;
	}
	if (_strnicmp(oxbox_image_path, update, sizeof(update) - 1))
		return;
	/* (the update: the disc in the drive as D:, if it's Halo 1 Unlimited's; its own file read through T:) */
	if (relink_d(disc) >= 0 && GetFileAttributesA("d:\\default_retail.xbe") != INVALID_FILE_ATTRIBUTES &&
		GetFileAttributesA("d:\\maps\\ui.map") != INVALID_FILE_ATTRIBUTES)
	{
		oxbox_disc = 2;
		strcpy(oxbox_image_name, "T:\\update\\default.xbe");
		platform_log("disc: the update in T:\\update, with the disc as D:");
		return;
	}
	relink_d(update);
	platform_log("disc: started from T:\\update, but the drive has no Halo 1 Unlimited disc in it");
}

/* the hard drive's folder for the maps the player adds to a disc's game: T:\disc_home.txt's, else F: or G:, whichever
has the most room (2 GB at least), else the game's storage on E: (room there is precious: Halo's own saves and cache
share it); the installer uses the same folder (it reads disc_home.txt) */
static void disc_home_choose(void)
{
	static char const drives[2] = { 'F', 'G' };
	char home[64], line[80];
	HANDLE file = CreateFileA("T:\\disc_home.txt", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
		NULL);
	unsigned long got = 0, attributes, best = 0;
	int k, said = 0;

	home[0] = 0;
	if (file != INVALID_HANDLE_VALUE)
	{
		if (!ReadFile(file, home, sizeof(home) - 1, &got, NULL))
			got = 0;
		CloseHandle(file);
		home[got] = 0;
		home[strcspn(home, "\r\n")] = 0;
		attributes = home[0] ? GetFileAttributesA(home) : INVALID_FILE_ATTRIBUTES;
		if (strlen(home) < 4 || strlen(home) > 40 || home[1] != ':' || attributes == INVALID_FILE_ATTRIBUTES ||
			!(attributes & FILE_ATTRIBUTE_DIRECTORY))
			home[0] = 0;
	}
	if (!home[0])
	{
		for (k = 0; k < 2; k++)
		{
			ULARGE_INTEGER avail, total, free_total;
			char root[4] = { drives[k], ':', '\\', 0 };
			unsigned long mb;

			if (!GetDiskFreeSpaceExA(root, &avail, &total, &free_total))
				continue;
			mb = (unsigned long)(free_total.QuadPart >> 20);
			if (mb >= 2048 && mb > best)
			{
				best = mb;
				strcpy(home, "F:\\Halo 1 Unlimited disc");
				home[0] = drives[k];
			}
		}
		if (!home[0] || (!CreateDirectoryA(home, NULL) && GetFileAttributesA(home) == INVALID_FILE_ATTRIBUTES))
			strcpy(home, "E:\\TDATA\\4c4a4855");
		file = CreateFileA("T:\\disc_home.txt", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		if (file != INVALID_HANDLE_VALUE)
		{
			unsigned long put;

			strcpy(line, home);
			strcat(line, "\r\n");
			WriteFile(file, line, strlen(line), &put, NULL);
			CloseHandle(file);
		}
		said = 1;
	}
	strcpy(oxbox_disc_home, home);
	strcat(oxbox_disc_home, "\\");
	strcpy(line, oxbox_disc_home);
	strcat(line, "maps");
	CreateDirectoryA(line, NULL);
	platform_log("disc: the maps added to it are in %s%s", line, said ? " (chosen now)" : "");
}

/* started from the disc: its update in T:\update when there's one newer than the disc's own XBE, made for this disc's
data (opence_release.txt's "data N": the stock maps' kind, 1 when it's not said), and not failing; returns only when
the disc's own is played */
static void disc_update_handover(void)
{
	void oxbox_launch_title(char const *launch);
	unsigned long build, data, disc_data, tries;
	int present;
	HANDLE file;
	char text[16];

	build = release_number("T:\\update\\opence_release.txt", "build", 0, &present);
	if (!present)
		return;
	data = release_number("T:\\update\\opence_release.txt", "data", 1, NULL);
	disc_data = release_number("d:\\opence_release.txt", "data", 1, NULL);
	if (build <= OXBOX_BUILD_NUMBER)
	{
		platform_log("disc: T:\\update has v1.%lu, no newer than this disc's v1.%d: the disc's is played", build,
			OXBOX_BUILD_NUMBER);
		return;
	}
	if (data > disc_data)
	{
		platform_log("disc: T:\\update's v1.%lu needs a disc made by a newer installer (data %lu, this disc's %lu)", build,
			data, disc_data);
		return;
	}
	if (GetFileAttributesA("T:\\update\\default.xbe") == INVALID_FILE_ATTRIBUTES)
	{
		platform_log("disc: T:\\update has no default.xbe");
		return;
	}
	tries = release_number("T:\\update\\starting.txt", "tries", 0, NULL);
	if (tries >= DISC_UPDATE_TRIES)
	{
		platform_log("disc: T:\\update's v1.%lu didn't reach the menus %lu times running: this disc's v1.%d is played "
			"(the installer's Update tries it again)", build, tries, OXBOX_BUILD_NUMBER);
		return;
	}
	file = CreateFileA("T:\\update\\starting.txt", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file != INVALID_HANDLE_VALUE)
	{
		unsigned long put;
		int n = halo_linux_snprintf(text, sizeof(text), "tries %lu\r\n", tries + 1);

		WriteFile(file, text, (unsigned long)n, &put, NULL);
		CloseHandle(file);
	}
	platform_log("disc: starting the update in T:\\update (v1.%lu; this disc's v1.%d)", build, OXBOX_BUILD_NUMBER);
	oxbox_launch_title("\\Device\\Harddisk0\\Partition1\\TDATA\\4c4a4855\\update;default.xbe");
	platform_log("disc: the update didn't start: this disc's is played");
}

/* the update reached the menus: it's not counted as failing (oxbox_sdk.c's boot release) */
void oxbox_disc_update_started(void)
{
	if (oxbox_disc == 2)
		DeleteFileA("T:\\update\\starting.txt");
}

/* E:, F: and G: are the hard drive's partitions (1, 6 and 7), as the dashboards and the installer name them: a map
pack the installer imported is played where it is, from another Halo's folder on one of them (port/linux/game/
hmp_maps.c's map.link). A letter already there is left as it is */
static void map_hard_drive_letters(void)
{
	LONG (WINAPI *create_link)(oxbox_object_string *, oxbox_object_string *) = oxbox_kernel_export(67);
	static char names[3][7] = {"\\??\\E:", "\\??\\F:", "\\??\\G:"};
	static char targets[3][30] = {"\\Device\\Harddisk0\\Partition1\\", "\\Device\\Harddisk0\\Partition6\\",
		"\\Device\\Harddisk0\\Partition7\\"};
	int k;

	if (!create_link)
		return;
	for (k = 0; k < 3; k++)
	{
		oxbox_object_string link = { 6, 7, names[k] };
		oxbox_object_string target = { (unsigned short)strlen(targets[k]), (unsigned short)(strlen(targets[k]) + 1),
			targets[k] };
		create_link(&link, &target);
	}
	/* (v1.252) each partition's size, for testers' hard drives (Send logs): E: is 4.9 GB on a stock drive; F:/G: only
	on bigger ones */
	{
		static char const roots[3][4] = { "E:\\", "F:\\", "G:\\" };
		unsigned long mb[3][2];

		for (k = 0; k < 3; k++)
		{
			ULARGE_INTEGER avail, total, free_total;

			mb[k][0] = mb[k][1] = 0;
			if (GetDiskFreeSpaceExA(roots[k], &avail, &total, &free_total))
			{
				mb[k][0] = (unsigned long)(total.QuadPart >> 20);
				mb[k][1] = (unsigned long)(free_total.QuadPart >> 20);
			}
		}
		platform_log("disk: E: %lu MB (%lu free), F: %lu (%lu), G: %lu (%lu)", mb[0][0], mb[0][1], mb[1][0], mb[1][1],
			mb[2][0], mb[2][1]);
	}
}

/* whether the game is on the hard drive's E: (Partition1), where room is precious (map sharing's KEEP DOWNLOADS UNDER:
hmp_share.c) */
int oxbox_installed_on_e(void)
{
	int _strnicmp(const char *a, const char *b, size_t count);

	/* (on a disc: where the maps it downloads go, oxbox_disc_home) */
	if (oxbox_disc)
		return oxbox_disc_home[0] == 'E' || oxbox_disc_home[0] == 'e';
	return !_strnicmp(oxbox_image_path, "\\Device\\Harddisk0\\Partition1\\", 29);
}

/* ---------- reading the XBE's own file (the effects image, the pictures): by d:\<its name>, or else by the
path the kernel loaded it from (a launcher or BIOS that starts it in a way that leaves d:\<name> elsewhere) */

typedef struct { void *root; oxbox_object_string *name; unsigned long attributes; } oxbox_object_attributes;
typedef struct { LONG status; unsigned long information; } oxbox_io_status;

/* offset, size: read into buffer; TRUE when all of it was read */
static int own_xbe_read(unsigned long offset, void *buffer, unsigned long size)
{
	FILE *file = fopen(oxbox_image_name, "rb");
	static int reported;

	if (file)
	{
		int ok = fseek(file, (long)offset, SEEK_SET) == 0 && fread(buffer, 1, size, file) == size;

		fclose(file);
		return ok;
	}
	{
		LONG (WINAPI *nt_open)(HANDLE *, unsigned long, oxbox_object_attributes *, oxbox_io_status *, unsigned long,
			unsigned long) = oxbox_kernel_export(202);   /* NtOpenFile */
		LONG (WINAPI *nt_read)(HANDLE, HANDLE, void *, void *, oxbox_io_status *, void *, unsigned long,
			LARGE_INTEGER *) = oxbox_kernel_export(219);   /* NtReadFile */
		LONG (WINAPI *nt_close)(HANDLE) = oxbox_kernel_export(187);   /* NtClose */
		oxbox_object_string name;
		oxbox_object_attributes attributes;
		oxbox_io_status io;
		LARGE_INTEGER position;
		HANDLE handle;
		LONG status = -1;
		int ok = 0;

		if (nt_open && nt_read && nt_close && oxbox_image_path[0])
		{
			name.length = (unsigned short)strlen(oxbox_image_path);
			name.maximum_length = (unsigned short)(name.length + 1);
			name.buffer = oxbox_image_path;
			attributes.root = NULL;
			attributes.name = &name;
			attributes.attributes = 0x40;   /* OBJ_CASE_INSENSITIVE */
			/* (GENERIC_READ | SYNCHRONIZE, FILE_SHARE_READ, FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE) */
			status = nt_open(&handle, 0x80100000, &attributes, &io, 1, 0x60);
			if (status >= 0)
			{
				position.QuadPart = offset;
				status = nt_read(handle, NULL, NULL, NULL, &io, buffer, size, &position);
				ok = status >= 0 && io.information == size;
				nt_close(handle);
			}
		}
		if (!reported)
		{
			reported = 1;
			platform_log("XBE file %s not opened; kernel path %s: %s (%08lx)",
				oxbox_image_name, oxbox_image_path, ok ? "read" : "failed", (unsigned long)status);
		}
		return ok;
	}
}

/* ---------- what the console runs: the kernel's version and the hardware's revisions. (Builds 24 and 25 also read
the BIOS flash, to log the BIOS's name and a checksum: real consoles hung there, on a black screen right after the
memory line, though xemu didn't. The flash is left alone.) */

unsigned short oxbox_kernel_build;

/* the CPU's clock: its cycles over a tenth of a second of the kernel's millisecond count (733 MHz on a stock Xbox,
1.0 or 1.4 GHz with an upgraded CPU); 0 when the count doesn't move */
static unsigned long cpu_mhz(void)
{
	unsigned long low0, high0, low1, high1, t0, t1, guard = 0;
	unsigned long long cycles;

	t0 = GetTickCount();
	while (GetTickCount() == t0 && ++guard < 100000000ul) ;
	t0 = GetTickCount();
	__asm__ __volatile__("rdtsc" : "=a"(low0), "=d"(high0));
	guard = 0;
	while ((t1 = GetTickCount()) - t0 < 100 && ++guard < 400000000ul) ;
	__asm__ __volatile__("rdtsc" : "=a"(low1), "=d"(high1));
	if (t1 == t0)
		return 0;
	cycles = (((unsigned long long)high1 << 32) | low1) - (((unsigned long long)high0 << 32) | low0);
	return (unsigned long)(cycles / ((unsigned long long)(t1 - t0) * 1000ull));
}

static void cpuid(unsigned long leaf, unsigned long *a, unsigned long *b, unsigned long *c, unsigned long *d)
{
	__asm__ __volatile__("cpuid" : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d) : "a"(leaf), "c"(0));
}

/* the hardware, for the log: the CPU (its clock, which one), the RAM, the GPU's clock (the NV2A's core PLL: a
crystal of 16.667 MHz times N, over M and 2^P; 233 MHz stock), so testers' upgraded consoles (128 MB, a 1.4 GHz
CPU, an overclocked GPU) show in their logs */
static void report_hardware(unsigned long total_kb)
{
	unsigned long a, b, c, d, family, model, stepping, l2 = 0, mhz = cpu_mhz();
	unsigned long nvpll = *(volatile unsigned long *)0xFD680500;
	unsigned long n = nvpll >> 8 & 0xFF, m = nvpll & 0xFF, p = nvpll >> 16 & 7;
	unsigned long gpu = m ? (unsigned long)(16666667ull * n / m >> p) / 1000000ul : 0;
	char vendor[13];

	cpuid(0, &a, &b, &c, &d);
	memcpy(vendor, &b, 4);
	memcpy(vendor + 4, &d, 4);
	memcpy(vendor + 8, &c, 4);
	vendor[12] = 0;
	cpuid(1, &a, &b, &c, &d);
	family = a >> 8 & 15;
	model = a >> 4 & 15;
	stepping = a & 15;
	cpuid(0x80000000ul, &a, &b, &c, &d);
	if (a >= 0x80000006ul)
	{
		cpuid(0x80000006ul, &a, &b, &c, &d);
		l2 = c >> 16;
	}
	{
		char cache[24];

		cache[0] = 0;
		if (l2)
			snprintf(cache, sizeof(cache), ", %lu KB L2", l2);
		/* (an emulator's clock is its own: xemu says about 900 MHz) */
		platform_log("hardware: CPU %lu MHz (%s family %lu model %lu stepping %lu%s%s); RAM %lu MB; GPU %lu MHz "
			"(NVPLL %08lx)", mhz, vendor, family, model, stepping,
			family == 6 && model == 8 ? ", Coppermine (stock)" : family == 6 && model == 11 ?
			", Tualatin (upgraded)" : "", cache, (total_kb + 1023) / 1024, gpu, nvpll);
	}
}

static void report_system(void)
{
	const unsigned short *version = oxbox_kernel_export(324);   /* XboxKrnlVersion */
	const unsigned char *hardware = oxbox_kernel_export(322);   /* XboxHardwareInfo: flags, GPU and MCP revisions */

	if (version)
		oxbox_kernel_build = version[2];
#if defined(OXBOX_TEST_NO_KERNEL_HEADER)
	{
		const unsigned char *base = (const unsigned char *)0x80010000;
		const unsigned long *directory = (const unsigned long *)(base +
			*(const unsigned long *)(base + *(const unsigned long *)(base + 0x3C) + 0x78));
		const unsigned long *table = (const unsigned long *)(base + directory[7]);
		unsigned long ordinal, differ = 0;

		for (ordinal = 1; ordinal <= directory[5]; ordinal++)
		{
			if (oxbox_kernel_export(ordinal) != (table[ordinal - 1] ? (void *)(base + table[ordinal - 1]) : NULL))
				differ++;
		}
		platform_log("kernel exports lab: found %s at %p, base %08lx, %lu long; header %lu long, %lu differ",
			oxbox_exports_how == 2 ? "in memory" : "not", exports_table, exports_base, exports_count, directory[5], differ);
	}
#endif
	platform_log("console: kernel %u.%u.%u.%u, hardware flags %08lx, GPU %02x, MCP %02x%s",
		version ? version[0] : 0, version ? version[1] : 0, version ? version[2] : 0, version ? version[3] : 0,
		hardware ? *(const unsigned long *)hardware : 0, hardware ? hardware[4] : 0, hardware ? hardware[5] : 0,
		oxbox_exports_how == 2 ? " (exports: searched)" : oxbox_exports_how == 3 ? " (exports: imports only)" : "");
	if (oxbox_exports_how > 1)
	{
		unsigned long low = 0xFFFFFFFF, high = 0, index;

		for (index = 0; index < OXBOX_THUNK_COUNT; index++)
		{
			if (OXBOX_THUNKS[index] < low)
				low = OXBOX_THUNKS[index];
			if (OXBOX_THUNKS[index] > high)
				high = OXBOX_THUNKS[index];
		}
		platform_log("kernel: imports %lx-%lx, %lu pages searched, table %p", low, high, exports_pages_searched,
			exports_table);
		/* (the imports a BIOS sent elsewhere: those the table found, or the kernel's first 4 MB, doesn't hold) */
		{
			char text[200];
			int length = 0, shown = 0;

			for (index = 0; index < OXBOX_THUNK_COUNT && shown < 8 && length < (int)sizeof(text) - 24; index++)
			{
				unsigned long ordinal = oxbox_thunk_ordinals[index];
				int elsewhere = exports_table ? (ordinal - 1 < exports_count &&
					exports_base + exports_table[ordinal - 1] != OXBOX_THUNKS[index]) :
					(OXBOX_THUNKS[index] < 0x80010000 || OXBOX_THUNKS[index] >= 0x80400000);

				if (elsewhere)
				{
					length += snprintf(text + length, sizeof(text) - length, " %lu@%08lx", ordinal, OXBOX_THUNKS[index]);
					shown++;
				}
			}
			text[length] = 0;
			platform_log("kernel: elsewhere:%s", shown ? text : " none");
		}
	}
}

/* ---------- opence.ini (test build 24): settings a player can change without another XBE, read at start-up from the
XBE's folder (D:\opence.ini), then from the game's own save space (T:\opence.ini), whose settings win. Lines
"name = value"; anything else is ignored (so a line starting with # is a comment).
Every setting, its default and what it does: port/oxbox/opence.ini. A new setting goes in there too:
tools/check_opence_ini.py (build.sh runs it) stops the build while one read here or in oxbox_perf.c isn't. */
int oxbox_setting_audio_effects = 1;
int oxbox_setting_bot_log = 0;
int oxbox_setting_perf_log = 0;   /* (read by oxbox_perf.c too, v1.218) */
int oxbox_setting_perf_sweep = 0;   /* (the perf sweep: oxbox_perf.c, played by showcase.c) */
int oxbox_setting_show_campaign_parts;   /* (v1.250: a split level's later parts in the level lists, hmp_maps.c) */
int oxbox_setting_ram_cache = 1;         /* (a 128 MB console's RAM cache: oxbox_ram.c; 0 = off) */
extern unsigned char display_framerate;   /* (main.c's, a boolean) */

/* a whole file written beside the logs (the XBE's folder, else T:); FALSE when neither could be written */
int oxbox_write_log_file(const char *name, const void *data, unsigned long size)
{
	static const char *const folders[] = { "d:\\", "T:\\" };
	unsigned i;

	for (i = 0; i < sizeof(folders) / sizeof(folders[0]); i++)
	{
		char path[128];
		HANDLE file;
		unsigned long written = 0, n = 0, k;

		for (k = 0; folders[i][k] && n < sizeof(path) - 1; k++)
			path[n++] = folders[i][k];
		for (k = 0; name[k] && n < sizeof(path) - 1; k++)
			path[n++] = name[k];
		path[n] = 0;
		file = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		if (file == INVALID_HANDLE_VALUE)
			continue;
		WriteFile(file, data, size, &written, NULL);
		CloseHandle(file);
		return written == size;
	}
	return 0;
}

/* a small data file read whole (at most size bytes): how many bytes, or -1 when it isn't there (port/linux/game/bots.c's
learned links) */
long oxbox_read_data_file(const char *path, void *data, unsigned long size)
{
	HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	unsigned long got = 0;

	if (file == INVALID_HANDLE_VALUE)
		return -1;
	if (!ReadFile(file, data, size, &got, NULL))
		got = 0;
	CloseHandle(file);
	return (long)got;
}

/* ... and written whole: TRUE when it was */
int oxbox_write_data_file(const char *path, const void *data, unsigned long size)
{
	HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	unsigned long written = 0;

	if (file == INVALID_HANDLE_VALUE)
		return 0;
	WriteFile(file, data, size, &written, NULL);
	CloseHandle(file);
	return written == size;
}

/* (a byte loop: the compiler makes strcmp against a constant into bcmp, which this build has no copy of) */
static int same_text(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return *(volatile const char *)a == *b;
}

static void read_settings(const char *path)
{
#if defined(OXBOX_NET_P2P)
	/* (an opence.ini with the online settings and their comments runs past 1 KB: its lines past it were ignored) */
	char text[8192], *p, *e;
#else
	char text[1024], *p, *e;
#endif
	unsigned long got = 0;
	HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);

	if (h == INVALID_HANDLE_VALUE)
		return;
	if (!ReadFile(h, text, sizeof(text) - 1, &got, NULL))
		got = 0;
	CloseHandle(h);
	text[got] = 0;
	for (p = text; *p; p = e)
	{
		char name[32];
		int n = 0, value = 0, digits = 0;

		for (e = p; *e && *e != '\n'; e++) ;
		if (*e)
			*e++ = 0;
		while (*p == ' ' || *p == '\t')
			p++;
		while (*p && *p != '=' && *p != ' ' && *p != '\t' && n < (int)sizeof(name) - 1)
			name[n++] = (char)(*p >= 'A' && *p <= 'Z' ? *p + 32 : *p), p++;
		name[n] = 0;
		while (*p == ' ' || *p == '\t')
			p++;
		if (*p++ != '=')
			continue;
		while (*p == ' ' || *p == '\t')
			p++;
#if defined(OXBOX_NET_P2P) && defined(OXBOX_COOP_TEST)
		/* (the co-op test build: "debug.<name> = <value>" lines set the PC's config.toml debug settings, e.g.
		port/linux/game/network_test.c's debug.network_test = host:levels\b30\b30:coop) */
		if (!strncmp(name, "debug.", 6))
		{
			extern void oxbox_config_set(const char *name, const char *value);
			static char names[6][48];
			static int used;
			char text[192];
			int length = 0;

			if (used < 6)
			{
				while (*p && *p != '\r' && *p != '\n' && length < (int)sizeof(text) - 3)
					text[length++] = *p++;
				while (length && (text[length - 1] == ' ' || text[length - 1] == '\t'))
					length--;
				text[length] = 0;
				strncpy(names[used], name, sizeof(names[used]) - 1);
				oxbox_config_set(names[used++], text);
				platform_log("settings: %s = %s from %s", name, text, path);
			}
			continue;
		}
#endif
#if defined(OXBOX_NET_P2P)
		/* (internet play's lists: host:port, host:port ...; port/oxbox/net/p2p/oxbox_p2p_glue.c, port/linux/src/p2p.c) */
		if (same_text(name, "online_brokers") || same_text(name, "online_stun"))
		{
			extern char oxbox_online_brokers[256];
			extern void oxbox_config_set(const char *name, const char *value);
			char list[192];
			int length = 0;

			while (*p && *p != '\r' && length < (int)sizeof(list) - 3)
				list[length++] = *p++;
			while (length && (list[length - 1] == ' ' || list[length - 1] == '\t'))
				length--;
			list[length] = 0;
			if (same_text(name, "online_brokers"))
			{
				memcpy(oxbox_online_brokers, list, (size_t)length + 1);
			}
			else
			{
				char quoted[194];

				quoted[0] = '"';
				memcpy(quoted + 1, list, (size_t)length);
				quoted[length + 1] = '"';
				quoted[length + 2] = 0;
				oxbox_config_set("network.stun_servers", quoted);
			}
			platform_log("settings: %s = %s from %s", name, list, path);
			continue;
		}
#endif
		for (; *p >= '0' && *p <= '9' && digits < 6; p++, digits++)
			value = value * 10 + (*p - '0');
		if (!digits)
			continue;
		if (same_text(name, "audio_effects"))
			oxbox_setting_audio_effects = value != 0;
		else if (same_text(name, "fps_counter"))
			display_framerate = value != 0;
		else if (same_text(name, "bot_log"))
			oxbox_setting_bot_log = value != 0;
		else if (same_text(name, "perf_log"))
			oxbox_setting_perf_log = value != 0;
		else if (same_text(name, "perf_sweep"))
			oxbox_setting_perf_sweep = value != 0;
		else if (same_text(name, "show_campaign_parts"))
			oxbox_setting_show_campaign_parts = value != 0;
		else if (same_text(name, "ram_cache"))
			oxbox_setting_ram_cache = value;
		else if (same_text(name, "log_pools"))
		{
			extern int oxbox_setting_log_pools;   /* (oxbox_diagnostics.c) */
			oxbox_setting_log_pools = value != 0;
		}
		else if (same_text(name, "map_check"))
		{
			extern int oxbox_setting_map_check;
			oxbox_setting_map_check = value != 0;
		}
		else if (same_text(name, "update_check"))
		{
			extern int oxbox_setting_update_check;
			oxbox_setting_update_check = value;
		}
#if defined(OXBOX_SHOWCASE)
		/* (the showcase screensaver: port/linux/game/showcase.c) */
		else if (same_text(name, "showcase"))
		{
			extern int oxbox_setting_showcase;
			oxbox_setting_showcase = value != 0;
		}
		else if (same_text(name, "showcase_seconds"))
		{
			extern int oxbox_setting_showcase_seconds;
			oxbox_setting_showcase_seconds = value;
		}
		else if (same_text(name, "showcase_bots"))
		{
			extern int oxbox_setting_showcase_bots;
			oxbox_setting_showcase_bots = value;
		}
		else if (same_text(name, "showcase_min_fps"))
		{
			extern int oxbox_setting_showcase_min_fps;
			oxbox_setting_showcase_min_fps = value;
		}
		else if (same_text(name, "showcase_train"))
		{
			extern int oxbox_setting_showcase_train;
			oxbox_setting_showcase_train = value != 0;
		}
		else if (same_text(name, "showcase_train_minutes"))
		{
			extern int oxbox_setting_showcase_train_minutes;
			oxbox_setting_showcase_train_minutes = value < 1 ? 1 : value > 240 ? 240 : value;
		}
		else if (same_text(name, "showcase_map_seconds"))
		{
			extern int oxbox_setting_showcase_map_seconds;
			oxbox_setting_showcase_map_seconds = value <= 0 ? 0 : value < 15 ? 15 : value > 3600 ? 3600 : value;
		}
#endif
#if defined(OXBOX_NET_P2P)
		else if (same_text(name, "online"))
		{
			extern int oxbox_online;
			oxbox_online = value != 0;
		}
		else if (same_text(name, "online_upnp"))
		{
			extern int oxbox_online_upnp;
			oxbox_online_upnp = value != 0;
		}
#if defined(OXBOX_CROSSPLAY)
		else if (same_text(name, "crossplay"))
		{
			extern int oxbox_crossplay;
			oxbox_crossplay = value != 0;
		}
#endif
		else if (same_text(name, "online_tunnel_port"))
		{
			extern void oxbox_config_set(const char *name, const char *value);
			char number[8];
			int length = 0, rest = value;

			do
				number[length++] = (char)('0' + rest % 10), rest /= 10;
			while (rest && length < 6);
			/* (the digits the other way round) */
			{
				int index;

				for (index = 0; index < length / 2; index++)
				{
					char swap = number[index];

					number[index] = number[length - 1 - index];
					number[length - 1 - index] = swap;
				}
			}
			number[length] = 0;
			oxbox_config_set("network.tunnel_port", number);
		}
#endif
		else
			continue;
		platform_log("settings: %s from %s", name, path);
	}
}

/* ---------- start-up */

extern char __oxbox_image_start[], __oxbox_image_end[], __oxbox_bss_start[], __oxbox_bss_end[];
extern char __ovlz0_start[], __ovlz0_end[], __ovlz1_start[], __ovlz1_end[], __ovlz2_start[], __ovlz2_end[],
	__ovlz3_start[], __ovlz3_end[], __ovlz4_start[], __ovlz4_end[], __ovlz5_start[], __ovlz5_end[],
	__ovlz6_start[], __ovlz6_end[], __ovlz7_start[], __ovlz7_end[], __ovlz8_start[], __ovlz8_end[],
	__ovlz9_start[], __ovlz9_end[], __ovlz10_start[], __ovlz10_end[], __ovlz11_start[], __ovlz11_end[],
	__ovlz12_start[], __ovlz12_end[], __ovlz13_start[], __ovlz13_end[], __ovlz14_start[], __ovlz14_end[],
	__ovlz15_start[], __ovlz15_end[];
static char *const oxbox_overlay_zero[16][2] = {
	{ __ovlz0_start, __ovlz0_end }, { __ovlz1_start, __ovlz1_end }, { __ovlz2_start, __ovlz2_end },
	{ __ovlz3_start, __ovlz3_end }, { __ovlz4_start, __ovlz4_end }, { __ovlz5_start, __ovlz5_end },
	{ __ovlz6_start, __ovlz6_end }, { __ovlz7_start, __ovlz7_end }, { __ovlz8_start, __ovlz8_end },
	{ __ovlz9_start, __ovlz9_end }, { __ovlz10_start, __ovlz10_end }, { __ovlz11_start, __ovlz11_end },
	{ __ovlz12_start, __ovlz12_end }, { __ovlz13_start, __ovlz13_end }, { __ovlz14_start, __ovlz14_end },
	{ __ovlz15_start, __ovlz15_end },
};

/* ---------- a crash's report

The game's thread runs inside an exception handler of ours, the outermost of the code's own (an x86 exception
registration on the stack, at fs:[0], as a compiler's __try makes one). A crash that nothing handles (an access
violation, an illegal instruction, a division by zero) reaches it before the kernel stops the console: it writes
"crash:" lines (what happened, where, the registers and the game's code addresses on the stack, the call chain to
look up in the build's oxbox.elf) and flushes the log, then lets the crash go on as before. */

struct oxbox_exception_registration
{
	struct oxbox_exception_registration *next;
	int (__cdecl *handler)(unsigned long *, void *, unsigned char *, void *);
};

void oxbox_sweep_fatal(char const *why);

static int __cdecl oxbox_crash_handler(unsigned long *record, void *frame, unsigned char *context, void *dispatcher)
{
	static int reported;
	unsigned long code = record[0], flags = record[1], local;
	void oxbox_log_stack(char const *why, unsigned long const *start);
	(void)frame;
	(void)dispatcher;

	/* (not on the way back up, a debugger's breakpoints and steps, or twice) */
	if ((flags & 0x66) || code == 0x80000003 || code == 0x80000004 || reported)
		return 1;
	reported = 1;
	platform_log("crash: exception %08lx at %08lx%s%08lx", code, record[3],
		code == 0xC0000005 && record[4] >= 2 ? (record[5] ? ", writing " : ", reading ") : ", ",
		code == 0xC0000005 && record[4] >= 2 ? record[6] : 0UL);
	if (context)
	{
		/* (the Xbox's CONTEXT: its registers after the 516-byte floating point save area) */
		unsigned long const *r = (unsigned long const *)(context + 4 + 516);
		platform_log("crash: eip %08lx esp %08lx ebp %08lx eax %08lx ebx %08lx ecx %08lx edx %08lx esi %08lx edi %08lx",
			r[7], r[10], r[6], r[5], r[2], r[4], r[3], r[1], r[0]);
		if (r[10] > 0x10000)
			oxbox_log_stack("crash", (unsigned long const *)r[10]);
	}
	else
		oxbox_log_stack("crash", &local);
	platform_log("crash: (look the addresses up in this build's oxbox.elf)");
	oxbox_log_flush();
	oxbox_sweep_fatal("crash");
	return 1;   /* (ExceptionContinueSearch) */
}

/* the game crashed (above) or halted (main.c), its report written: the perf sweep restarts H1U and goes on, rather than
the console stopped till someone comes (oxbox_perf.c sweep_fatal); returns when there's no sweep */
void oxbox_sweep_fatal(char const *why)
{
	if (oxbox_perf && oxbox_perf->sweep_fatal)
		oxbox_perf->sweep_fatal(why);
}

int oxbox_entry(int argc, char **argv, char **envp)
{
	int result;
	MEMORYSTATUS memory;
	unsigned i;

	/* (v1.171: the network card and USB stopped first: a program that quick-rebooted into this one may have left them
	writing into this one's memory, net/oxbox_quiesce.h) */
	oxbox_quiesce_devices();
	/* OpenCE's larger globals live over the retail game's code and globals, which nothing runs or reads: zero
	them before anything uses them (they are .bss) */
	/* (only the .bss parts: the rest of the regions holds OpenCE code and data the XBE loaded there,
	mine/gen_overlay.py) */
	for (i = 0; i < sizeof(oxbox_overlay_zero) / sizeof(oxbox_overlay_zero[0]); i++)
		if (oxbox_overlay_zero[i][1] > oxbox_overlay_zero[i][0])
			memset(oxbox_overlay_zero[i][0], 0, oxbox_overlay_zero[i][1] - oxbox_overlay_zero[i][0]);
	oxbox_stage = 1;
	/* (the game state and the tag cache, at their fixed addresses, before anything else takes memory, the log's
	writer thread's stack and the file system's buffers among them: cache/physical_memory_map.c. Its lines wait in
	the log's ring until the writer starts) */
	{
		void physical_memory_reserve_fixed(void);

		physical_memory_reserve_fixed();
	}
	log_start_writer();
	{
		void oxbox_boot_watch_start(void);   /* (oxbox_sdk.c: a boot that stops is logged) */

		oxbox_boot_watch_start();
	}
#if defined(OXBOX_MEMPROF)
	{
		void oxbox_memprof_initialize(void);
		oxbox_memprof_initialize();
	}
#endif
	map_d_to_image_folder();
	map_hard_drive_letters();
	disc_detect();
	if (oxbox_disc)
	{
		disc_home_choose();
		if (oxbox_disc == 1)
			disc_update_handover();
	}
	GlobalMemoryStatus(&memory);
	platform_log("OpenCE on the Xbox (proof of concept): image %p-%p, bss %p-%p",
		__oxbox_image_start, __oxbox_image_end, __oxbox_bss_start, __oxbox_bss_end);
	platform_log("memory: %lu KB total, %lu KB free", memory.dwTotalPhys / 1024, memory.dwAvailPhys / 1024);
	report_system();
	report_hardware(memory.dwTotalPhys / 1024);
	read_settings("D:\\opence.ini");
	read_settings("T:\\opence.ini");
#if defined(OXBOX_DENSE_PERF)
	/* (a lab build made for the dense perf log: on whatever opence.ini says, so a missed copy of the test's ini can't
	leave it silent) */
	if (!oxbox_setting_perf_log)
		platform_log("settings: perf_log on (a dense perf log build)");
	oxbox_setting_perf_log = 1;
#endif
	if (!oxbox_setting_audio_effects)
		platform_log("settings: no DirectSound effects image (audio_effects = 0)");
	/* (the developers' perf log: its section loaded and started only with perf_log = 1, or perf_sweep = 1, oxbox_sdk.c) */
	/* (v1.156: loaded when the intro has ended: oxbox_boot_frame, oxbox_sdk.c; its 168 KB left the intro too little) */
	if (oxbox_setting_perf_log || oxbox_setting_perf_sweep)
	{
		extern int oxbox_boot_perf_wanted;

		oxbox_boot_perf_wanted = 1;
	}
	oxbox_stage = 2;
	/* (a crash in the game's thread reported before the kernel stops: oxbox_crash_handler) */
	{
		struct oxbox_exception_registration registration;

		registration.handler = oxbox_crash_handler;
		__asm__ volatile ("movl %%fs:0, %0" : "=r"(registration.next));
		__asm__ volatile ("movl %0, %%fs:0" : : "r"(&registration) : "memory");
		result = main();
		__asm__ volatile ("movl %0, %%fs:0" : : "r"(registration.next) : "memory");
	}
	platform_log("main returned %d", result);
	oxbox_stage = 3;
	return result;
}

/* ---------- DirectSound's effects image, from the XBE's file

mine/mkxbe.py puts it after the sections (the loader leaves it on the disc) and its offset and size in this
marker; sound_dsound_xbox.c reads it for IDirectSound_DownloadEffectsImage, which copies it to the audio
processor, and frees it: 15 KB that a game no longer carries. */
static volatile struct { char magic[8]; unsigned long offset, size; } oxbox_effects_marker = { "OXFXIMG1", 0, 0 };

void *oxbox_effects_image(unsigned long *size)
{
	void *image;

	*size = 0;
	if (!oxbox_effects_marker.size)
	{
		platform_log("effects image: not in %s", oxbox_image_name);
		return NULL;
	}
	image = malloc(oxbox_effects_marker.size);
	if (image && !own_xbe_read(oxbox_effects_marker.offset, image, oxbox_effects_marker.size))
	{
		free(image);
		image = NULL;
	}
	if (!image)
	{
		platform_log("effects image: could not read %lu bytes at %lu of %s", oxbox_effects_marker.size,
			oxbox_effects_marker.offset, oxbox_image_name);
		return NULL;
	}
	*size = oxbox_effects_marker.size;
	return image;
}

void oxbox_effects_image_free(void *image)
{
	free(image);
}

/* OpenCE's pictures (16 KB each: the main menu's OPTIONS and PROFILES words, normal and highlighted, then the
postgame's 5 gametype pictures), after the effects image in the file (mine/mkxbe.py): picture `index` read into
buffer (a texture's memory) when it's loaded; nothing of them in memory otherwise. TRUE when read */
static volatile struct { char magic[8]; unsigned long offset, size; } oxbox_words_marker = { "OXWORDS1", 0, 0 };

#if defined(OXBOX_NET_P2P)
/* the online test builds' ONLINE GAMES header (32 KB, DXT3 512 x 64: installer/pictures.c), the same way, after the
pictures (port/linux/game/hmp_online.c). TRUE when read */
static volatile struct { char magic[8]; unsigned long offset, size; } oxbox_online_marker = { "OXONLIN1", 0, 0 };

int oxbox_xbe_online_header_read(void *buffer, unsigned long size)
{
	if (!oxbox_online_marker.offset || size != oxbox_online_marker.size)
	{
		platform_log("pictures: the ONLINE GAMES header isn't in %s", oxbox_image_name);
		return 0;
	}
	return own_xbe_read(oxbox_online_marker.offset, buffer, size);
}
#endif

/* the gametype editor's VEHICLE OPTIONS header and the main menu's OPTIONS screen's (32 KB each, DXT3 512 x 64:
installer/pictures.c), the same way, after the others (oxbox_menus.c, hmp_maps.c's menu_word_read): header 0
VEHICLE OPTIONS, 1 OPTIONS, 2 SELECT CAMPAIGN. TRUE when read; present: TRUE when the file has it (not blank) */
static volatile struct { char magic[8]; unsigned long offset, size; } oxbox_vehicle_marker = { "OXVEHIC1", 0, 0 };
static volatile struct { char magic[8]; unsigned long offset, size; } oxbox_options_marker = { "OXOPTNS1", 0, 0 };
/* (header 2: the campaign picker's SELECT CAMPAIGN, after OPTIONS; an installer before 42 fills it with OPTIONS') */
static volatile struct { char magic[8]; unsigned long offset, size; } oxbox_campaign_marker = { "OXCAMPN1", 0, 0 };

static void oxbox_menu_header(int which, unsigned long *offset, unsigned long *size)
{
	*offset = which == 2 ? oxbox_campaign_marker.offset : which ? oxbox_options_marker.offset : oxbox_vehicle_marker.offset;
	*size = which == 2 ? oxbox_campaign_marker.size : which ? oxbox_options_marker.size : oxbox_vehicle_marker.size;
}

int oxbox_xbe_menu_header_read(int which, void *buffer, unsigned long size)
{
	unsigned long offset, have;

	oxbox_menu_header(which, &offset, &have);
	if (!offset || size != have)
		return 0;
	return own_xbe_read(offset, buffer, size);
}

int oxbox_xbe_menu_header_present(int which)
{
	unsigned char first[16];
	unsigned long offset, size;
	int index;

	/* (the block at the first letter's middle: the header's top left is clear even when it's there) */
	oxbox_menu_header(which, &offset, &size);
	if (!offset || size < (8 * 128 + 11) * 16 || !own_xbe_read(offset + (8 * 128 + 10) * 16, first, sizeof(first)))
		return 0;
	for (index = 0; index < (int)sizeof(first); index++)
		if (first[index])
			break;
	if (index == (int)sizeof(first))
		return 0;
	/* (SELECT CAMPAIGN the same as OPTIONS there: an installer before 42 copied OPTIONS into its place) */
	if (which == 2)
	{
		unsigned char options[16];

		oxbox_menu_header(1, &offset, &size);
		if (offset && size >= (8 * 128 + 11) * 16 && own_xbe_read(offset + (8 * 128 + 10) * 16, options, sizeof(options)) &&
			!memcmp(first, options, sizeof(first)))
			return 0;
	}
	return 1;
}

int oxbox_picture_read(long index, void *buffer, unsigned long size)
{
	int ok;

	if (index < 0 || size != 16384 || (unsigned long)(index + 1) * size > oxbox_words_marker.size)
	{
		platform_log("pictures: picture %ld isn't in %s", index, oxbox_image_name);
		return 0;
	}
	ok = own_xbe_read(oxbox_words_marker.offset + (unsigned long)index * size, buffer, size);
	if (!ok)
		platform_log("pictures: could not read picture %ld of %s", index, oxbox_image_name);
	return ok;
}
