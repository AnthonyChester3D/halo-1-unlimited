/*
PHYSICAL_MEMORY_MAP.C

symbols in this file:
001AD660 00f0:
	_physical_memory_allocate (0000)
001AD750 00a0:
	_physical_memory_verify (0000)
001AD7F0 0040:
	_physical_memory_free (0000)
001AD830 0010:
	_physical_memory_get_game_state_base_address (0000)
001AD840 0010:
	_physical_memory_get_tag_cache_base_address (0000)
001AD850 0010:
	_physical_memory_get_texture_cache_base_address (0000)
001AD860 0010:
	_physical_memory_get_sound_cache_base_address (0000)
002A76A0 0035:
	??_C@_0DF@JIMKNOMI@physical_memory_map_globals?4soun@ (0000)
002A76D8 0037:
	??_C@_0DH@HFDEEEDC@physical_memory_map_globals?4text@ (0000)
002A7710 005a:
	??_C@_0FK@BLCIEIND@?$CIunsigned?5long?$CJphysical_memory_m@ (0000)
002A7770 005c:
	??_C@_0FM@EHFFGLDK@?$CIunsigned?5long?$CJphysical_memory_m@ (0000)
002A77CC 002b:
	??_C@_0CL@BKHLOEEB@c?3?2halo?2SOURCE?2cache?2physical_me@ (0000)
002A77F8 001e:
	??_C@_0BO@DKDCAKMK@page_status?5?$DN?$DN?5PAGE_READWRITE?$AA@ (0000)
004D1074 0010:
	_physical_memory_map_globals (0000)
*/

/* ---------- headers */

#include "cseries.h"
#include "cseries_windows.h"
#include "cache/physical_memory_map.h"

/* ---------- constants */

/* the native builds' larger game state, placed above the tag cache
(halo_port_capacity.h); the verified part is the CPU part, as on the Xbox */
#define GAME_STATE_BASE_ADDRESS HALO_PORT_GAME_STATE_BASE_ADDRESS
#define GAME_STATE_SIZE HALO_PORT_GAME_STATE_SIZE
#define GAME_STATE_VERIFY_SIZE HALO_PORT_GAME_STATE_CPU_SIZE
#define TAG_CACHE_BASE_ADDRESS 0x803A6000
/* port: the native builds' larger texture cache (halo_port_capacity.h) */
#define TEXTURE_CACHE_SIZE HALO_PORT_TEXTURE_CACHE_SIZE
/* port: and their larger sound cache (halo_port_capacity.h) */
#define SOUND_CACHE_SIZE HALO_PORT_SOUND_CACHE_SIZE

/* ---------- macros */

/* ---------- structures */

struct physical_memory_map_globals
{
	void *game_state_base_address;
	void *tag_cache_base_address;
	void *texture_cache_base_address;
	void *sound_cache_base_address;
};

/* ---------- prototypes */

/* ---------- globals */

static struct physical_memory_map_globals physical_memory_map_globals;

/* port: the caches' sizes (oxbox: chosen at start-up, physical_memory_allocate) */
static long physical_memory_texture_cache_size = TEXTURE_CACHE_SIZE;
static long physical_memory_sound_cache_size = SOUND_CACHE_SIZE;

#if defined(HALO_XBOX_TARGET)
/* oxbox: the texture cache taken at start-up right after the tag cache (physical_memory_reserve_fixed), NULL when
that memory was taken: then anywhere, as before (physical_memory_allocate). Right after it, the cache's first pages
can serve a map whose tag data and structure bsps want more than the tag cache's 22 MB */
static void *physical_memory_texture_cache_after_tags;
#endif

#if defined(HALO_XBOX_TARGET)
/* oxbox: the game state and the tag cache have to be at fixed addresses (a map's tag data points into the tag cache
at 0x803A6000). Once in xemu (2026-11-05) a page in the tag cache's range was taken at start-up: the allocation
failed and the game crashed as the menus loaded. So both are taken first thing (oxbox_entry.c, before a file is
opened or a thread started), and one that fails is tried again for up to 2 seconds; the 64 KB blocks found taken
are logged. */
LPVOID WINAPI retail_XPhysicalAlloc(SIZE_T size, ULONG_PTR address, ULONG_PTR alignment, DWORD protect);
void platform_log(char const *format, ...);

static void *physical_memory_fixed_alloc(
	char const *what,
	unsigned long size,
	unsigned long address)
{
	void *result = NULL;
	int attempt;

#if defined(OXBOX_TEST_FIXED_ALLOC)
	/* (a test: a block of the tag cache's taken for its first three tries) */
	void *test_hold = what[0] == 't' ? retail_XPhysicalAlloc(0x10000, (address + 0x100000) & 0x7FFFFFFF, 0, PAGE_READWRITE) : NULL;
#endif

	for (attempt = 0; attempt < 100; attempt++)
	{
#if defined(OXBOX_TEST_FIXED_ALLOC)
		if (attempt == 3 && test_hold)
			XPhysicalFree(test_hold);
#endif
		result = retail_XPhysicalAlloc(size, address & 0x7FFFFFFF, 0, PAGE_READWRITE);
		if (result == (void *)address)
			break;
		if (result)
			XPhysicalFree(result);
		result = NULL;
		if (attempt == 0)
		{
			unsigned long block;
			int taken = 0;

			for (block = address; block < address + size; block += 0x10000)
			{
				void *probe = retail_XPhysicalAlloc(0x10000, block & 0x7FFFFFFF, 0, PAGE_READWRITE);

				if (probe == (void *)block)
					XPhysicalFree(probe);
				else
				{
					if (probe)
						XPhysicalFree(probe);
					if (taken++ < 8)
						platform_log("memory: the %s's block at %08lx is taken", what, block);
				}
			}
			platform_log("memory: no %s (%lu KB at %08lx): %d 64 KB blocks taken; again",
				what, size / 1024, address, taken);
		}
		Sleep(20);
	}
	if (attempt)
		platform_log("memory: the %s at %08lx: %s after %d tries", what, address, result ? "had" : "NOT had", attempt + 1);
	return result;
}

void physical_memory_reserve_fixed(
	void)
{
	if (!physical_memory_map_globals.game_state_base_address)
		physical_memory_map_globals.game_state_base_address =
			physical_memory_fixed_alloc("game state", GAME_STATE_SIZE, GAME_STATE_BASE_ADDRESS);
	if (!physical_memory_map_globals.tag_cache_base_address)
	{
		physical_memory_map_globals.tag_cache_base_address =
			physical_memory_fixed_alloc("tag cache", TAG_CACHE_SIZE, TAG_CACHE_BASE_ADDRESS);
		platform_log("memory: game state %lu KB at %p, tag cache %lu KB at %p (fixed)", (unsigned long)GAME_STATE_SIZE / 1024,
			physical_memory_map_globals.game_state_base_address, (unsigned long)TAG_CACHE_SIZE / 1024,
			physical_memory_map_globals.tag_cache_base_address);
		/* (the texture cache next, right after it: one try, no waiting) */
		{
			unsigned long after = TAG_CACHE_BASE_ADDRESS + TAG_CACHE_SIZE;
			void *cache = retail_XPhysicalAlloc(TEXTURE_CACHE_SIZE, after & 0x7FFFFFFF, 0, PAGE_READWRITE | PAGE_WRITECOMBINE);

			if (cache != (void *)after)
			{
				if (cache)
					XPhysicalFree(cache);
				cache = NULL;
			}
			physical_memory_texture_cache_after_tags = cache;
			if (!cache)
				platform_log("memory: no texture cache right after the tag cache (%08lx): it goes elsewhere", after);
		}
#if defined(OXBOX_TAG_EXTENSION_PROBE)
		/* (lab: is the memory right after the tag cache free this early? 64 KB blocks to 8 MB past its end, then
		the 5 MB at once; and where the kernel put this XBE's own pages) */
		{
			void *oxbox_kernel_export(unsigned long ordinal);
			unsigned long (__stdcall *physical)(void *) = (unsigned long (__stdcall *)(void *))oxbox_kernel_export(173);
			unsigned long block, end = TAG_CACHE_BASE_ADDRESS + TAG_CACHE_SIZE;
			int taken = 0;
			void *whole;

			for (block = end; block < end + 0x800000; block += 0x10000)
			{
				void *probe = retail_XPhysicalAlloc(0x10000, block & 0x7FFFFFFF, 0, PAGE_READWRITE);

				if (probe != (void *)block)
				{
					if (taken++ < 16)
						platform_log("tag extension probe: block %08lx taken (got %p)", block, probe);
				}
				if (probe)
					XPhysicalFree(probe);
			}
			whole = retail_XPhysicalAlloc(0x500000, end & 0x7FFFFFFF, 0, PAGE_READWRITE);
			platform_log("tag extension probe: %d of 128 blocks after %08lx taken; 5 MB at once: %p", taken, end, whole);
			if (whole)
				XPhysicalFree(whole);
			if (physical)
			{
				unsigned long a;

				for (a = 0x10000; a < 0x600000; a += 0x80000)
					platform_log("tag extension probe: image %08lx -> physical %08lx", a, physical((void *)a));
			}
		}
#endif
	}
}
#endif

/* ---------- public code */

void physical_memory_allocate(
	void)
{
#if defined(HALO_XBOX_TARGET)
	/* oxbox: taken at start-up (physical_memory_reserve_fixed) */
	physical_memory_reserve_fixed();
#else
	physical_memory_map_globals.game_state_base_address = XPhysicalAlloc(GAME_STATE_SIZE, GAME_STATE_BASE_ADDRESS & 0x7FFFFFFF, 0, PAGE_READWRITE);
#endif
#line 46 "c:\\halo\\SOURCE\\cache\\physical_memory_map.c"
	match_assert(__FILE__, __LINE__, (unsigned long)physical_memory_map_globals.game_state_base_address==GAME_STATE_BASE_ADDRESS);

#if !defined(HALO_XBOX_TARGET)
	/* port (v1.338): the native builds' tag cache is the whole tag space a map may want (TAG_SPACE_MOST): the game state
	is above it (halo_port_capacity.h) */
	physical_memory_map_globals.tag_cache_base_address = XPhysicalAlloc(TAG_SPACE_MOST, TAG_CACHE_BASE_ADDRESS & 0x7FFFFFFF, 0, PAGE_READWRITE);
#endif
#line 50 "c:\\halo\\SOURCE\\cache\\physical_memory_map.c"
	match_assert(__FILE__, __LINE__, (unsigned long)physical_memory_map_globals.tag_cache_base_address==TAG_CACHE_BASE_ADDRESS);

#if defined(HALO_XBOX_TARGET)
	/* oxbox: a console with 128 MB (a devkit, or an upgraded and modded retail Xbox) gives the texture cache
	most of its extra 64 MB and the sound cache 8 MB; a stock 64 MB console keeps the sizes the build was made
	for (halo_port_capacity.h). The cache needs one contiguous block: the largest that the console has, of
	60 MB down to 32 MB, 4 MB at a time (the top of memory holds the graphics chip's own tables) */
	{
		MEMORYSTATUS status;
		void platform_log(char const *format, ...);

		GlobalMemoryStatus(&status);
#if defined(OXBOX_TEST_TEXTURE_CACHE_KB)
		/* (test builds only: a smaller cache, the sizes' plumbing checked on a 64 MB console) */
		physical_memory_texture_cache_size = OXBOX_TEST_TEXTURE_CACHE_KB * 1024L;
#endif
#if defined(OXBOX_TEST_AS_128MB)
		/* (test builds only: the 128 MB attempts on a 64 MB console, which fail, and fall back) */
		status.dwTotalPhys = 128UL << 20;
#endif
		if (status.dwTotalPhys >= 100UL << 20)
		{
			/* (the bigger caches only from the top 64 MB: MmAllocateContiguousMemoryEx's lowest address. A Cerbios
			128 MB console (v1.206, Llama's friend's logs) gave contiguous blocks only below 64 MB: the 36 MB cache
			took the last of it, the graphics device was refused 480p (out of memory) and the sound cache had none,
			and the game never reached its menu. No room up there: a 64 MB console's sizes, below; the rest of the
			RAM still serves the heap) */
			void *oxbox_kernel_export(unsigned long ordinal);
			void *(__stdcall *contiguous)(unsigned long size, unsigned long lowest, unsigned long highest,
				unsigned long alignment, unsigned long protect) = (void *(__stdcall *)(unsigned long, unsigned long,
				unsigned long, unsigned long, unsigned long))oxbox_kernel_export(166); /* MmAllocateContiguousMemoryEx */
			long size;

			for (size = 0x3C00000; contiguous && size >= 0x2000000 &&
				!physical_memory_map_globals.texture_cache_base_address; size -= 0x400000)
			{
				physical_memory_map_globals.texture_cache_base_address =
					contiguous(size, 0x4000000, 0xFFFFFFFF, 0x1000, PAGE_READWRITE | PAGE_WRITECOMBINE);
				if (physical_memory_map_globals.texture_cache_base_address)
					physical_memory_texture_cache_size = size;
			}
			if (contiguous)
			{
				physical_memory_map_globals.sound_cache_base_address =
					contiguous(0x800000, 0x4000000, 0xFFFFFFFF, 0x1000, PAGE_READWRITE);
			}
			if (physical_memory_map_globals.sound_cache_base_address)
				physical_memory_sound_cache_size = 0x800000;
			platform_log("memory: the top 64 MB: texture cache %p, sound cache %p",
				physical_memory_map_globals.texture_cache_base_address,
				physical_memory_map_globals.sound_cache_base_address);
		}
		/* (the one taken at start-up, right after the tag cache, unless the top 64 MB gave a bigger one or a test
		wants another size) */
		if (physical_memory_texture_cache_after_tags)
		{
			if (physical_memory_map_globals.texture_cache_base_address ||
				physical_memory_texture_cache_size != TEXTURE_CACHE_SIZE)
			{
				XPhysicalFree(physical_memory_texture_cache_after_tags);
			}
			else
				physical_memory_map_globals.texture_cache_base_address = physical_memory_texture_cache_after_tags;
			physical_memory_texture_cache_after_tags = NULL;
		}
		if (!physical_memory_map_globals.texture_cache_base_address)
		{
			physical_memory_map_globals.texture_cache_base_address =
				XPhysicalAlloc(physical_memory_texture_cache_size, -1, 0, PAGE_READWRITE | PAGE_WRITECOMBINE);
		}
		if (!physical_memory_map_globals.sound_cache_base_address)
		{
			physical_memory_map_globals.sound_cache_base_address =
				XPhysicalAlloc(physical_memory_sound_cache_size, -1, 0, PAGE_READWRITE);
		}
#if defined(OXBOX_MEM128_PROBE)
		/* (lab: ordinary memory on a 128 MB console: VirtualAlloc 4 MB pieces till it fails, each piece's
		physical address (MmGetPhysicalAddress, kernel 173) logged, then all freed) */
		{
			void *oxbox_kernel_export(unsigned long ordinal);
			long (__stdcall *allocate)(void **, unsigned long, unsigned long *, unsigned long, unsigned long) =
				(long (__stdcall *)(void **, unsigned long, unsigned long *, unsigned long, unsigned long))
				oxbox_kernel_export(184); /* NtAllocateVirtualMemory */
			long (__stdcall *release)(void **, unsigned long *, unsigned long) =
				(long (__stdcall *)(void **, unsigned long *, unsigned long))oxbox_kernel_export(199); /* NtFreeVirtualMemory */
			unsigned long (__stdcall *physical)(void *) = (unsigned long (__stdcall *)(void *))oxbox_kernel_export(173);
			void *pieces[32];
			long count = 0, k, high = 0;

			while (count < 32)
			{
				unsigned long size = 0x400000;

				pieces[count] = NULL;
				if (allocate(&pieces[count], 0, &size, 0x3000 /* commit, reserve */, PAGE_READWRITE) < 0 || !pieces[count])
					break;
				{
				unsigned long first, last;

				((volatile char *)pieces[count])[0] = 1;
				((volatile char *)pieces[count])[0x3FFFFF] = 1;
				first = physical(pieces[count]);
				last = physical((char *)pieces[count] + 0x3FF000);
				high += first >= 0x4000000 && last >= 0x4000000;
				platform_log("mem128 probe: piece %ld at %p: physical %08lx .. %08lx", count, pieces[count], first, last);
				count++;
				}
			}
			GlobalMemoryStatus(&status);
			platform_log("mem128 probe: %ld pieces of 4 MB (%ld wholly above 64 MB), %lu KB free with them", count, high,
				status.dwAvailPhys >> 10);
			/* (the pages' own runs: physically contiguous stretches above 64 MB, the longest kept; and whether the kernel's
			window for contiguous memory, 0x80000000 + physical, covers them: MmIsAddressValid (174) before any read) */
			{
				unsigned char (__stdcall *valid)(void *) = (unsigned char (__stdcall *)(void *))oxbox_kernel_export(174);
				unsigned long run_start = 0, run_length = 0, best_start = 0, best_length = 0, previous = 0, runs4 = 0;
				long piece, page;

				for (piece = 0; piece < count; piece++)
				{
					for (page = 0; page < 1024; page++)
					{
						unsigned long here = physical((char *)pieces[piece] + page * 0x1000);

						if (here >= 0x4000000 && run_length && here == previous + 0x1000)
							run_length++;
						else
						{
							if (run_length >= 1024)
								runs4++;
							if (run_length > best_length) { best_length = run_length; best_start = run_start; }
							run_start = here;
							run_length = here >= 0x4000000;
						}
						previous = here;
					}
				}
				if (run_length >= 1024)
					runs4++;
				if (run_length > best_length) { best_length = run_length; best_start = run_start; }
				platform_log("mem128 probe: longest contiguous run above 64 MB: %lu KB at %08lx; %lu runs of 4 MB or more",
					best_length * 4, best_start, runs4);
				for (piece = 0; piece < count; piece++)
				{
					unsigned long here = physical(pieces[piece]);
					void *window = (void *)(0x80000000ul | here);

					if (here < 0x4000000)
						continue;
					((volatile unsigned long *)pieces[piece])[0] = 0x5A17C0DEu ^ here;
					if (!valid(window))
						platform_log("mem128 probe: window %p (physical %08lx) isn't mapped", window, here);
					else
						platform_log("mem128 probe: window %p (physical %08lx) is mapped: it reads %s", window, here,
							*(volatile unsigned long *)window == (0x5A17C0DEu ^ here) ? "the same" : "something else");
					break;
				}
			}
			for (k = 0; k < count; k++)
			{
				unsigned long size = 0;

				release(&pieces[k], &size, 0x8000 /* release */);
			}
			/* (the kernel's own contiguous memory above 64 MB, what the graphics chip would need: MmAllocateContiguousMemoryEx
			(166) from 0x4000000 up, sizes 4 MB down to 16 KB, with and without write-combining; MmFreeContiguousMemory (171)) */
			{
				void *(__stdcall *contiguous)(unsigned long, unsigned long, unsigned long, unsigned long, unsigned long) =
					(void *(__stdcall *)(unsigned long, unsigned long, unsigned long, unsigned long, unsigned long))
					oxbox_kernel_export(166);
				void (__stdcall *contiguous_free)(void *) = (void (__stdcall *)(void *))oxbox_kernel_export(171);
				static const unsigned long sizes[] = { 0x400000, 0x100000, 0x10000, 0x4000 };
				long s, wc;

				for (wc = 0; wc < 2 && contiguous; wc++)
				{
					for (s = 0; s < 4; s++)
					{
						void *block = contiguous(sizes[s], 0x4000000, 0x7FFFFFF, 0x1000,
							wc ? (PAGE_READWRITE | PAGE_WRITECOMBINE) : PAGE_READWRITE);

						if (!block)
						{
							platform_log("mem128 probe: contiguous %lu KB above 64 MB%s: refused", sizes[s] >> 10,
								wc ? " (write-combined)" : "");
							continue;
						}
						platform_log("mem128 probe: contiguous %lu KB above 64 MB%s: %p, physical %08lx", sizes[s] >> 10,
							wc ? " (write-combined)" : "", block, physical(block));
						if (contiguous_free)
							contiguous_free(block);
					}
				}
			}
		}
#endif
		GlobalMemoryStatus(&status);
#if defined(OXBOX_TAG_EXTENSION_PROBE)
		platform_log("tag extension probe: texture cache %p, sound cache %p", physical_memory_map_globals.texture_cache_base_address,
			physical_memory_map_globals.sound_cache_base_address);
#endif
		platform_log("memory: %lu MB console: texture cache %ld KB at %p, sound cache %ld KB, %lu KB free",
			(status.dwTotalPhys + (1UL << 20) - 1) >> 20, physical_memory_texture_cache_size >> 10,
			physical_memory_map_globals.texture_cache_base_address,
			physical_memory_sound_cache_size >> 10, status.dwAvailPhys >> 10);
	}
#else
	physical_memory_map_globals.texture_cache_base_address = XPhysicalAlloc(physical_memory_texture_cache_size, -1, 0, PAGE_READWRITE | PAGE_WRITECOMBINE);
#endif
#line 55 "c:\\halo\\SOURCE\\cache\\physical_memory_map.c"
	match_assert(__FILE__, __LINE__, physical_memory_map_globals.texture_cache_base_address);

#if !defined(HALO_XBOX_TARGET)
	physical_memory_map_globals.sound_cache_base_address = XPhysicalAlloc(physical_memory_sound_cache_size, -1, 0, PAGE_READWRITE);
#endif
#line 58 "c:\\halo\\SOURCE\\cache\\physical_memory_map.c"
	match_assert(__FILE__, __LINE__, physical_memory_map_globals.sound_cache_base_address);

	return;
}

void physical_memory_verify(
	void)
{
	byte *address;
	unsigned long page_status;

	for (address = physical_memory_map_globals.tag_cache_base_address;
		address < (byte *)physical_memory_map_globals.tag_cache_base_address + TAG_CACHE_SIZE;
		address += 0x1000)
	{
		page_status = XQueryMemoryProtect(address);
#line 77 "c:\\halo\\SOURCE\\cache\\physical_memory_map.c"
		match_assert(__FILE__, __LINE__, page_status == PAGE_READWRITE);
	}

	for (address = physical_memory_map_globals.game_state_base_address;
		address < (byte *)physical_memory_map_globals.game_state_base_address + GAME_STATE_VERIFY_SIZE;
		address += 0x1000)
	{
		page_status = XQueryMemoryProtect(address);
#line 86 "c:\\halo\\SOURCE\\cache\\physical_memory_map.c"
		match_assert(__FILE__, __LINE__, page_status == PAGE_READWRITE);
	}

	return;
}

void physical_memory_free(
	void)
{
	if (physical_memory_map_globals.game_state_base_address)
		XPhysicalFree(physical_memory_map_globals.game_state_base_address);
	if (physical_memory_map_globals.tag_cache_base_address)
		XPhysicalFree(physical_memory_map_globals.tag_cache_base_address);
	if (physical_memory_map_globals.texture_cache_base_address)
		XPhysicalFree(physical_memory_map_globals.texture_cache_base_address);
	if (physical_memory_map_globals.sound_cache_base_address)
		XPhysicalFree(physical_memory_map_globals.sound_cache_base_address);

	return;
}

/* port (v1.338): the most tag space a map may have: TAG_SPACE_MOST when the texture cache was had right after the tag
cache and can spare it (keeping 8 MB of its own), else the tag cache alone */
long physical_memory_get_tag_space_most(
	void)
{
#if defined(HALO_XBOX_TARGET)
	if (physical_memory_map_globals.tag_cache_base_address && physical_memory_map_globals.texture_cache_base_address ==
		(byte *)physical_memory_map_globals.tag_cache_base_address + TAG_CACHE_SIZE &&
		physical_memory_texture_cache_size - (TAG_SPACE_MOST - TAG_CACHE_SIZE) >= 0x800000)
	{
		return TAG_SPACE_MOST;
	}
	return TAG_CACHE_SIZE;
#else
	return physical_memory_map_globals.tag_cache_base_address ? TAG_SPACE_MOST : TAG_CACHE_SIZE;
#endif
}

long physical_memory_get_texture_cache_size(
	void)
{
	return physical_memory_texture_cache_size;
}

long physical_memory_get_sound_cache_size(
	void)
{
	return physical_memory_sound_cache_size;
}

void *physical_memory_get_game_state_base_address(
	void)
{
	return physical_memory_map_globals.game_state_base_address;
}

void *physical_memory_get_tag_cache_base_address(
	void)
{
	return physical_memory_map_globals.tag_cache_base_address;
}

void *physical_memory_get_texture_cache_base_address(
	void)
{
	return physical_memory_map_globals.texture_cache_base_address;
}

void *physical_memory_get_sound_cache_base_address(
	void)
{
	return physical_memory_map_globals.sound_cache_base_address;
}

/* ---------- private code */
