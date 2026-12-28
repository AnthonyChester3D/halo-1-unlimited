/*
OXBOX_SDK.C

The SDK functions the game calls that the retail XBE does not contain (the January build had them; retail
Halo did not link them), or that need care here:
- a few Win32 calls, written over the ones the retail XAPI has,
- D3DX's matrix helpers (D3DX is mostly static code the retail game left out),
- the debug monitor (XBDM) and debug keyboard, which a retail console does not have,
- the input calls, which must not see the debug keyboard's device type (the retail input library has no debug
  keyboard: XInitDevices and the rest get only the types it knows),
- Bink's summary calls (debug statistics).
*/

#include "platform.h"

#include <stdlib.h>
#include <string.h>

int halo_linux_snprintf(char *buffer, size_t count, const char *format, ...);

/* ---------- Win32 */

BOOL WINAPI GetFileSizeEx(HANDLE file, PLARGE_INTEGER size);

DWORD WINAPI GetFileSize(HANDLE file, LPDWORD high)
{
	LARGE_INTEGER size;

	if (!GetFileSizeEx(file, &size))
	{
		if (high)
			*high = 0;
		return 0xFFFFFFFF;
	}
	if (high)
		*high = (DWORD)size.HighPart;
	return size.LowPart;
}

LONG WINAPI CompareFileTime(const FILETIME *a, const FILETIME *b)
{
	unsigned long long x = ((unsigned long long)a->dwHighDateTime << 32) | a->dwLowDateTime;
	unsigned long long y = ((unsigned long long)b->dwHighDateTime << 32) | b->dwLowDateTime;

	return x < y ? -1 : x > y ? 1 : 0;
}

/* MmQueryAddressProtect, through the retail XBE's kernel import (ordinal 179) */
DWORD WINAPI XQueryMemoryProtect(LPVOID address)
{
	return (*(DWORD (WINAPI **)(LPVOID))0x1d6734)(address);
}

/* the code protection shell_xbox.c changes after a debug monitor walk, which a retail console never gets to */
BOOL WINAPI VirtualProtect(LPVOID address, DWORD size, DWORD protection, PDWORD old_protection)
{
	if (old_protection)
		*old_protection = PAGE_EXECUTE_READWRITE;
	return TRUE;
}

/* the dashboard's language (ExQueryNonVolatileSetting XC_LANGUAGE, 7); English if unset */
LONG WINAPI ExQueryNonVolatileSetting(DWORD index, DWORD *type, void *value, DWORD size, DWORD *result_size);

DWORD WINAPI XGetLanguage(void)
{
	DWORD type, language = 0, got = 0;

	if (ExQueryNonVolatileSetting(7, &type, &language, sizeof(language), &got) < 0 ||
		language < XC_LANGUAGE_ENGLISH || language > 9)
		language = XC_LANGUAGE_ENGLISH;
	return language;
}

/* whether the dashboard is set to widescreen (ExQueryNonVolatileSetting
XC_VIDEO, 8: XC_VIDEO_FLAGS_WIDESCREEN 0x10000), read once: Halo Universal's
Hor+ view (render_cameras.c, render_objects.c) */
int oxbox_dashboard_widescreen(void);

/* the screen shape the game uses: OpenCE's OPTIONS (T:\\opence_settings.txt), else the dashboard's */
int oxbox_widescreen(void)
{
	extern int hmp_settings_aspect(void);
	int aspect = hmp_settings_aspect();

	return aspect >= 0 ? aspect : oxbox_dashboard_widescreen();
}

int oxbox_dashboard_widescreen(void)
{
	static int known = 0, widescreen = 0;

	if (!known)
	{
		DWORD type, flags = 0, got = 0;

		known = 1;
		widescreen = ExQueryNonVolatileSetting(8, &type, &flags, sizeof(flags), &got) >= 0 &&
			(flags & 0x10000) != 0;
	}
	return widescreen;
}

/* ---------- D3DX */

D3DXMATRIX *WINAPI D3DXMatrixOrthoLH(D3DXMATRIX *out, float width, float height, float near_z, float far_z)
{
	memset(out, 0, sizeof(*out));
	out->_11 = 2.0f / width;
	out->_22 = 2.0f / height;
	out->_33 = 1.0f / (far_z - near_z);
	out->_43 = near_z / (near_z - far_z);
	out->_44 = 1.0f;
	return out;
}

D3DXMATRIX *WINAPI D3DXMatrixPerspectiveLH(D3DXMATRIX *out, float width, float height, float near_z, float far_z)
{
	memset(out, 0, sizeof(*out));
	out->_11 = 2.0f * near_z / width;
	out->_22 = 2.0f * near_z / height;
	out->_33 = far_z / (far_z - near_z);
	out->_34 = 1.0f;
	out->_43 = near_z * far_z / (near_z - far_z);
	return out;
}

D3DXVECTOR4 *WINAPI D3DXVec4Transform(D3DXVECTOR4 *out, const D3DXVECTOR4 *v, const D3DXMATRIX *m)
{
	D3DXVECTOR4 r;

	r.x = v->x * m->_11 + v->y * m->_21 + v->z * m->_31 + v->w * m->_41;
	r.y = v->x * m->_12 + v->y * m->_22 + v->z * m->_32 + v->w * m->_42;
	r.z = v->x * m->_13 + v->y * m->_23 + v->z * m->_33 + v->w * m->_43;
	r.w = v->x * m->_14 + v->y * m->_24 + v->z * m->_34 + v->w * m->_44;
	*out = r;
	return out;
}

/* the retail D3D library has no callbacks in the push buffer at 3911's level the profiler used; profiling only */
void WINAPI D3DDevice_InsertCallback(D3DCALLBACKTYPE type, D3DCALLBACK callback, DWORD context)
{
	PLATFORM_UNIMPLEMENTED();
}

/* ---------- the debug monitor: absent on a retail console */

HRESULT WINAPI DmWalkLoadedModules(PDM_WALK_MODULES *walk, PDMN_MODLOAD module)
{
	return XBDM_ENDOFLIST;
}

HRESULT WINAPI DmWalkModuleSections(PDM_WALK_MODSECT *walk, const char *module_name, PDMN_SECTIONLOAD section)
{
	return XBDM_ENDOFLIST;
}

HRESULT WINAPI DmCloseModuleSections(PDM_WALK_MODSECT walk)
{
	return XBDM_NOERR;
}

/* ---------- input: the retail library's device types only */

XPP_DEVICE_TYPE XDEVICE_TYPE_DEBUG_KEYBOARD_TABLE;
unsigned long oxbox_virtual_pad_insertions(void);
HANDLE oxbox_virtual_pad_open(DWORD port);

void WINAPI retail_XInitDevices(DWORD count, PXDEVICE_PREALLOC_TYPE types);
BOOL WINAPI retail_XGetDeviceChanges(PXPP_DEVICE_TYPE type, PDWORD insertions, PDWORD removals);
HANDLE WINAPI retail_XInputOpen(PXPP_DEVICE_TYPE type, DWORD port, DWORD slot, PXINPUT_POLLING_PARAMETERS parameters);

void WINAPI XInitDevices(DWORD count, PXDEVICE_PREALLOC_TYPE types)
{
	XDEVICE_PREALLOC_TYPE known[8];
	DWORD index, kept = 0;

	for (index = 0; index < count && kept < 8; index++)
		if (types[index].DeviceType != &XDEVICE_TYPE_DEBUG_KEYBOARD_TABLE)
			known[kept++] = types[index];
	retail_XInitDevices(kept, known);
	platform_log("XInitDevices: %lu device types", kept);
}

BOOL WINAPI XGetDeviceChanges(PXPP_DEVICE_TYPE type, PDWORD insertions, PDWORD removals)
{
	if (type == &XDEVICE_TYPE_DEBUG_KEYBOARD_TABLE)
	{
		*insertions = *removals = 0;
		return FALSE;
	}
	{
		BOOL changed = retail_XGetDeviceChanges(type, insertions, removals);

		if (type == &XDEVICE_TYPE_GAMEPAD_TABLE)
		{
			unsigned long virtual_insertions = oxbox_virtual_pad_insertions();

			if (!changed)
				*insertions = *removals = 0;
			if (virtual_insertions)
			{
				*insertions |= virtual_insertions;
				changed = TRUE;
			}
		}

		/* (v1.314: only when something changed: it had a line every 10 s) */
		if (changed)
			platform_log("device changes (%s): inserted %08lx, removed %08lx",
				type == &XDEVICE_TYPE_GAMEPAD_TABLE ? "gamepad" : "other", *insertions, *removals);
		return changed;
	}
}

HANDLE WINAPI XInputOpen(PXPP_DEVICE_TYPE type, DWORD port, DWORD slot, PXINPUT_POLLING_PARAMETERS parameters)
{
	if (type == &XDEVICE_TYPE_DEBUG_KEYBOARD_TABLE)
		return NULL;
	{
		HANDLE handle = type == &XDEVICE_TYPE_GAMEPAD_TABLE ? oxbox_virtual_pad_open(port) : NULL;

		if (!handle)
			handle = retail_XInputOpen(type, port, slot, parameters);

		platform_log("XInputOpen(port %lu) = %p (error %lu)", port, handle, handle ? 0 : GetLastError());
		return handle;
	}
}

DWORD WINAPI XInputDebugInitKeyboardQueue(PXINPUT_DEBUG_KEYQUEUE_PARAMETERS parameters)
{
	return ERROR_SUCCESS;
}

DWORD WINAPI XInputDebugGetKeystroke(PXINPUT_DEBUG_KEYSTROKE keystroke)
{
	return ERROR_HANDLE_EOF;
}

/* ---------- Bink: statistics the retail Bink library leaves out */

void WINAPI BinkGetSummary(void *bink, void *summary)
{
	PLATFORM_UNIMPLEMENTED();
}

void WINAPI BinkGetRealtime(void *bink, void *realtime, DWORD frames)
{
	PLATFORM_UNIMPLEMENTED();
}

/* ---------- physical memory, logged: the proof of concept's tightest budget */

LPVOID WINAPI retail_XPhysicalAlloc(SIZE_T size, ULONG_PTR address, ULONG_PTR alignment, DWORD protect);

static unsigned long free_kb(void)
{
	MEMORYSTATUS memory;

	GlobalMemoryStatus(&memory);
	return memory.dwAvailPhys / 1024;
}

LPVOID WINAPI XPhysicalAlloc(SIZE_T size, ULONG_PTR address, ULONG_PTR alignment, DWORD protect)
{
	LPVOID result = retail_XPhysicalAlloc(size, address, alignment, protect);

	platform_log("XPhysicalAlloc(%lu KB at %08lx) = %p, %lu KB free", (unsigned long)size / 1024,
		(unsigned long)address, result, free_kb());
	return result;
}

void oxbox_log_allocation_failure(unsigned long size)
{
	platform_log("malloc(%lu) failed: %lu KB free", size, free_kb());
}

HGLOBAL WINAPI retail_GlobalAlloc(UINT flags, SIZE_T size);

HGLOBAL WINAPI GlobalAlloc(UINT flags, SIZE_T size)
{
	HGLOBAL result = retail_GlobalAlloc(flags, size);

	static unsigned long total, count;
	if (!result)
		oxbox_log_allocation_failure(size);
	else
	{
		total += size;
		count++;
		if (size >= 0x10000)
			platform_log("GlobalAlloc(%lu KB) = %p by %p, %lu KB free (all: %lu KB in %lu)", (unsigned long)size / 1024,
				result, __builtin_return_address(0), free_kb(), total / 1024, count);
	}
	return result;
}

/* ---------- thread priorities, logged */

BOOL WINAPI retail_SetThreadPriority(HANDLE thread, int priority);

BOOL WINAPI SetThreadPriority(HANDLE thread, int priority)
{
	BOOL result = retail_SetThreadPriority(thread, priority);

	platform_log("SetThreadPriority(%p, %d) = %d", thread, priority, result);
	return result;
}

/* ---------- the Bink player's sections, loaded only while a movie plays

The XBE's BINK* sections (Bink's code, ~100 KB, and BINKDATA) are marked not to load at boot (mkxbe.py), so a
game doesn't carry them: bink_playback.c loads them before a movie and unloads them after, with the kernel's
XeLoadSection / XeUnloadSection (exports 327 and 328; retail Halo never imported them, so they are looked up in the
kernel's export table). */

typedef LONG (WINAPI *oxbox_section_proc)(void *section);

/* (oxbox_entry.c's: the retail XBE's imports as the loader resolved them, else the kernel's export table) */
void *oxbox_kernel_export(unsigned long ordinal);

static int oxbox_bink_loaded;

/* v1.169: when a movie stops, the player's code goes BINK_UNLOAD_DELAY_MS later (oxbox_bink_unload_later, then
oxbox_boot_frame each frame), not at once. Bink plays its sound through DirectSound, which goes on with the movie's
last sound for a moment after BinkClose, partly where nothing can catch a fault: a console froze dead, nothing in the
log after "player unloaded", just after its intro was skipped with Start. Retail Halo kept Bink's code in memory for
good; this keeps it a few seconds more. A movie started meanwhile keeps it */
#define BINK_UNLOAD_DELAY_MS 3000
static unsigned long oxbox_bink_unload_at;     /* (GetTickCount then; 0: none due) */

/* load (TRUE) or unload (FALSE) the BINK* sections; FALSE if they couldn't be loaded */
int oxbox_bink_sections(int load)
{
	static oxbox_section_proc load_section, unload_section;
	const unsigned char *header = (const unsigned char *)0x10000;
	unsigned long count = *(const unsigned long *)(header + 0x11C);
	unsigned char *sections = *(unsigned char *const *)(header + 0x120);
	unsigned long index;
	int ok = 1;

	oxbox_bink_unload_at = 0;
	if (load == oxbox_bink_loaded)
		return 1;
	if (!load_section)
	{
		load_section = (oxbox_section_proc)oxbox_kernel_export(327);
		unload_section = (oxbox_section_proc)oxbox_kernel_export(328);
		if (!load_section || !unload_section)
		{
			platform_log("bink: no XeLoadSection");
			load_section = unload_section = NULL;
			return 0;
		}
	}
	for (index = 0; index < count; index++)
	{
		unsigned char *section = sections + index * 0x38;
		const char *name = *(const char *const *)(section + 0x14);

		if (strncmp(name, "BINK", 4) || (*(unsigned long *)section & 2))
			continue;
		if (load)
		{
			LONG status = load_section(section);

			if (status < 0)
			{
				platform_log("bink: XeLoadSection(%s) failed (%08lx)", name, (unsigned long)status);
				ok = 0;
				break;
			}
		}
		else
			unload_section(section);
	}
	if (load && !ok)
	{
		/* (the ones loaded before it) */
		unsigned long undo;

		for (undo = 0; undo < index; undo++)
		{
			unsigned char *section = sections + undo * 0x38;
			const char *name = *(const char *const *)(section + 0x14);

			if (!strncmp(name, "BINK", 4) && !(*(unsigned long *)section & 2))
				unload_section(section);
		}
		return 0;
	}
	oxbox_bink_loaded = load;
	platform_log("bink: player %s (%lu KB free)", load ? "loaded" : "unloaded", free_kb());
	{
		extern char const *volatile oxbox_boot_step;   /* (the boot's watch, below) */

		oxbox_boot_step = load ? "a movie (the player loaded)" : "the movie is over (the player unloaded)";
	}
	return 1;
}

/* a movie stopped (bink_playback.c): the player's code goes in BINK_UNLOAD_DELAY_MS */
void oxbox_bink_unload_later(void)
{
	if (!oxbox_bink_loaded)
		return;
	oxbox_bink_unload_at = (GetTickCount() + BINK_UNLOAD_DELAY_MS) | 1;
	platform_log("bink: movie stopped");
}

/* each frame (oxbox_boot_frame): the player's code unloaded once it's due */
static void oxbox_bink_unload_due(unsigned long now)
{
	if (oxbox_bink_unload_at && (long)(now - oxbox_bink_unload_at) >= 0)
		oxbox_bink_sections(0);
}

/* the free memory, in KB (bink_playback.c: whether a movie's sound has room) */
unsigned long oxbox_free_kb(void)
{
	return free_kb();
}

/* (v1.249) memory straight from the kernel for the map list's tables (hmp_maps.c, hmp_stats.c, hmp_links.c): address
space reserved once, pages committed as a table grows, all of it given back when it's let go. They grew by doubling
in the heap, and the heap kept each old copy's room: on Llama's 64 MB console with 890 folder maps the map list took
288 KB, a good part of it old copies (and the play stats' 120 KB file text was kept for good after a match's write).
oxbox_pages_reserve(most): NULL when there's no room; oxbox_pages_commit(base, bytes): the first bytes usable (FALSE:
no memory); oxbox_pages_take(bytes): both at once; oxbox_pages_free(base): all of it back */
static long (__stdcall *pages_allocate)(void **, unsigned long, unsigned long *, unsigned long, unsigned long);
void oxbox_pages_free(void *base);
#define PAGES_COMMIT 0x1000                  /* (MEM_COMMIT, MEM_RESERVE, MEM_RELEASE) */
#define PAGES_RESERVE 0x2000
#define PAGES_RELEASE 0x8000

void *oxbox_pages_reserve(unsigned long most)
{
	void *base = NULL;
	unsigned long size = most;

	if (!pages_allocate)
		pages_allocate = (long (__stdcall *)(void **, unsigned long, unsigned long *, unsigned long, unsigned long))
			oxbox_kernel_export(184);   /* NtAllocateVirtualMemory */
	return pages_allocate && size && pages_allocate(&base, 0, &size, PAGES_RESERVE, PAGE_READWRITE) >= 0 ? base : NULL;
}

int oxbox_pages_commit(void *base, unsigned long bytes)
{
	unsigned long size = bytes;

	return base && (!bytes || pages_allocate(&base, 0, &size, PAGES_COMMIT, PAGE_READWRITE) >= 0);
}

void *oxbox_pages_take(unsigned long bytes)
{
	void *base = oxbox_pages_reserve(bytes);

	if (base && !oxbox_pages_commit(base, bytes))
	{
		oxbox_pages_free(base);
		base = NULL;
	}
	return base;
}

void oxbox_pages_free(void *base)
{
	unsigned long size = 0;

	if (base)
		((long (__stdcall *)(void **, unsigned long *, unsigned long))oxbox_kernel_export(199))(&base, &size, PAGES_RELEASE);
}

/* ---------- the developers' perf log, in a section of its own

link.ld puts the perf log (oxbox_perf.c) in the XBE section OXPERF (mkxbe.py), which isn't loaded at boot: with
perf_log off it takes no memory, and the game's hooks (oxbox_perf.h) find oxbox_perf NULL. With perf_log = 1 in
opence.ini, start-up loads it here, once, and oxbox_perf points at its hooks. */

/* ---------- Halo 1 Unlimited's menu screens (oxbox_menus.c), in their own section, OXMENU: loaded when ui.map has
loaded (the menus: cache_files.c calls menu_tags_loaded with each map's name), unloaded before the next map loads
(menu_tags_unloaded), so a game never carries their code. The rest answer "not ours" while it isn't loaded. */

boolean oxbox_menus_loaded(void);
void oxbox_menus_unloaded(void);
boolean oxbox_menus_tag(long tag_index);
boolean oxbox_menus_function(void *widget, void *event, long function_index, boolean *widget_deleted);
short oxbox_menus_frame(long list_tag_index, short index);

static void *oxbox_menus_section;

static void *oxbox_section_named(char const *name)
{
	const unsigned char *header = (const unsigned char *)0x10000;
	unsigned long count = *(const unsigned long *)(header + 0x11C);
	unsigned char *sections = *(unsigned char *const *)(header + 0x120);
	unsigned long index;

	for (index = 0; index < count; index++)
		if (!strcmp(*(const char *const *)(sections + index * 0x38 + 0x14), name))
			return sections + index * 0x38;
	return NULL;
}

void menu_tags_loaded(char const *map_name)
{
	oxbox_section_proc load_section = (oxbox_section_proc)oxbox_kernel_export(327);
	oxbox_section_proc unload_section = (oxbox_section_proc)oxbox_kernel_export(328);
	void *section;

	if (oxbox_menus_section || !map_name || strcmp(map_name, "ui"))
		return;
	section = oxbox_section_named("OXMENU");
	if (!section || !load_section || !unload_section || load_section(section) < 0)
	{
		platform_log("menus: OXMENU didn't load: no H1U screens");
		return;
	}
	oxbox_menus_section = section;
	if (!oxbox_menus_loaded())
	{
		unload_section(section);
		oxbox_menus_section = NULL;
	}
}

void menu_tags_unloaded(void)
{
	oxbox_section_proc unload_section = (oxbox_section_proc)oxbox_kernel_export(328);

	if (!oxbox_menus_section)
		return;
	oxbox_menus_unloaded();
	if (unload_section)
		unload_section(oxbox_menus_section);
	oxbox_menus_section = NULL;
}

boolean pc_menu_tag(long tag_index)
{
	return oxbox_menus_section ? oxbox_menus_tag(tag_index) : FALSE;
}

boolean pc_menu_event_function_invoke(void *widget, void *event, long function_index, boolean *widget_deleted)
{
	return oxbox_menus_section ? oxbox_menus_function(widget, event, function_index, widget_deleted) : FALSE;
}

/* map sharing's room prompt (hmp_share.c, interface.c, ui_widget.c) and the map list's DOWNLOADED title (hmp_browse.c):
OXMENU's, menu work; without it, nothing offered, drawn or taken */
int oxbox_menus_room_choose(char const *key, unsigned long need_mb, unsigned long have_mb);
int oxbox_menus_room_lines(wchar_t lines[5][100]);
int oxbox_menus_room_button(int a, int b, int pressed);
void oxbox_menus_downloads_title(char *out, int size, long used_mb);

int oxbox_room_choose(char const *key, unsigned long need_mb, unsigned long have_mb)
{
	return oxbox_menus_section ? oxbox_menus_room_choose(key, need_mb, have_mb) : 0;
}

int hmp_share_room_prompt_lines(wchar_t lines[5][100])
{
	return oxbox_menus_section ? oxbox_menus_room_lines(lines) : 0;
}

int hmp_share_room_prompt_button(int a, int b, int pressed)
{
	return oxbox_menus_section ? oxbox_menus_room_button(a, b, pressed) : 0;
}

/* (v1.260) the games list's panel: a folder map's picture (OXMENU's; hmp_maps.c's frame): 0x10000 | the library's
picture by the last catalog's index (library_unread: the catalog isn't read now), else from its host: 1 it's in
d:\hmp_pictures.bin at the slot, 3 just got, 0 not (yet) */
int oxbox_menus_host_picture(void const *server, char const *map, long slot, int library_unread);

int oxbox_host_picture(void const *server, char const *map, long slot, int library_unread)
{
	return oxbox_menus_section ? oxbox_menus_host_picture(server, map, slot, library_unread) : 0;
}

/* (v1.270) White's map list preview from a system link lobby: the lobby kept (OXMENU's, in pages of their own) and made
again at its map list once the preview is over (showcase.c); without OXMENU, nothing kept */
void *oxbox_menus_preview_remember(char const *key);
void *oxbox_menus_preview_step(void *state);

void *oxbox_preview_remember(char const *key)
{
	return oxbox_menus_section ? oxbox_menus_preview_remember(key) : NULL;
}

void *oxbox_preview_step(void *state)
{
	return oxbox_menus_section ? oxbox_menus_preview_step(state) : state;
}

int oxbox_downloads_title(char *out, int size, long used_mb)
{
	if (!oxbox_menus_section)
		return 0;
	oxbox_menus_downloads_title(out, size, used_mb);
	return 1;
}

short oxbox_menus_description_frame(long list_tag_index, short index)
{
	return oxbox_menus_section ? oxbox_menus_frame(list_tag_index, index) : index;
}

#include "oxbox_perf.h"

struct oxbox_perf_hooks *oxbox_perf;

/* (v1.240) a big screenshot (showcase.c showcase_screenshot_taken, from main.c's screenshot_render): its code, with
zlib's deflate, in a section of its own, OXSHOT (port/oxbox/oxbox_shot.c), loaded for the shot and unloaded after it.
The perf log's hooks are off meanwhile: the tiles' drawing isn't the frame's. TRUE when the PNG was saved */
struct render_window;
int oxbox_shot_take(struct render_window *windows, const char *key);
/* (v1.246: a 128 MB console's RAM cache lends a big screenshot its picture's room: port/oxbox/oxbox_ram.c, NULL
elsewhere) */
unsigned char **(*oxbox_ram_lend)(unsigned long bytes, long *count);
void (*oxbox_ram_lend_back)(void);

int oxbox_big_screenshot(struct render_window *windows, const char *key)
{
	oxbox_section_proc load_section = (oxbox_section_proc)oxbox_kernel_export(327);
	oxbox_section_proc unload_section = (oxbox_section_proc)oxbox_kernel_export(328);
	void *section = oxbox_section_named("OXSHOT");
	struct oxbox_perf_hooks *perf = oxbox_perf;
	int saved;

	if (!load_section || !unload_section || !section || load_section(section) < 0)
	{
		platform_log("screenshot: OXSHOT didn't load (%lu KB free)", free_kb());
		return 0;
	}
	oxbox_perf = NULL;
	saved = oxbox_shot_take(windows, key);
	oxbox_perf = perf;
	unload_section(section);
	return saved;
}

void oxbox_perf_load_mark(long step, char const *name)
{
	if (oxbox_perf)
		oxbox_perf->load(step, name);
}

void oxbox_perf_load(void)
{
	struct oxbox_perf_hooks *oxbox_perf_start(void);
	oxbox_section_proc load_section = (oxbox_section_proc)oxbox_kernel_export(327);
	const unsigned char *header = (const unsigned char *)0x10000;
	unsigned long count = *(const unsigned long *)(header + 0x11C);
	unsigned char *sections = *(unsigned char *const *)(header + 0x120);
	unsigned long index;

	for (index = 0; index < count; index++)
	{
		unsigned char *section = sections + index * 0x38;
		LONG status;

		if (strcmp(*(const char *const *)(section + 0x14), "OXPERF"))
			continue;
		if (!load_section)
		{
			platform_log("perf: no XeLoadSection");
			return;
		}
		status = load_section(section);
		if (status < 0)
		{
			platform_log("perf: XeLoadSection(OXPERF) failed (%08lx)", (unsigned long)status);
			return;
		}
		oxbox_perf = oxbox_perf_start();
		return;
	}
	platform_log("perf: this XBE has no OXPERF section");
}

/* ---------- the console lab link (port/oxbox/net/oxbox_ftp.c, tools/console_lab.py), in the menus only

On only when the game's folder has lab_link.txt (its password): the FTP server's section, OXFTP, is loaded the first
time the menus are up, and the server runs while they are; it stops (its memory freed) while a map is loaded.
Without the file nothing of it is loaded. */

volatile long oxbox_ftp_maps_changed;   /* (the server: a file under maps\ written, deleted or renamed) */
char oxbox_ftp_status[64];              /* (the server: "FTP: 192.168.1.20 port 21" while it runs) */
long oxbox_ftp_writes;                  /* (changes seen: cache_files.c copies a folder map afresh after one) */
volatile long oxbox_ftp_action;         /* (the server's SITE RESTART 1, SITE UPDATE 2: done here, on Halo's thread) */

#define OXBOX_LAB_LINK "D:\\lab_link.txt"

void oxbox_ftp_frame(int menus)
{
	int oxbox_ftp_start(unsigned short port, char const *link);
	void oxbox_ftp_stop(void);
	void hmp_maps_scan(void);
	int hmp_browse_list_showing(void);
	static int state;                   /* (0 not looked, 1 on, 2 off) */
	static int on;
	static long seen_changes;
	static unsigned long next_try;
	unsigned long now = GetTickCount();

	if (state == 2)
		return;
	if (!state)
	{
		oxbox_section_proc load_section = (oxbox_section_proc)oxbox_kernel_export(327);
		const unsigned char *header = (const unsigned char *)0x10000;
		unsigned long count = *(const unsigned long *)(header + 0x11C);
		unsigned char *sections = *(unsigned char *const *)(header + 0x120);
		unsigned long index;

		state = 2;
		if (GetFileAttributesA(OXBOX_LAB_LINK) == 0xFFFFFFFFul)
			return;
		for (index = 0; index < count; index++)
			if (!strcmp(*(const char *const *)(sections + index * 0x38 + 0x14), "OXFTP"))
				break;
		if (index == count || !load_section || load_section(sections + index * 0x38) < 0)
		{
			platform_log("ftp: OXFTP couldn't be loaded");
			return;
		}
		state = 1;
	}
	if (menus && oxbox_ftp_action)
	{
		/* (SITE RESTART: this XBE again, "...\\folder;default.xbe"; SITE UPDATE: the updater) */
		extern char oxbox_image_path[];
		void oxbox_launch_title(char const *launch);
		char self[300], *slash;
		long action = oxbox_ftp_action;

		oxbox_ftp_action = 0;
		oxbox_ftp_stop();
		on = 0;
		strcpy(self, oxbox_image_path);
		if (!strchr(self, ';') && (slash = strrchr(self, '\\')) != NULL)
			*slash = ';';
		oxbox_launch_title(action == 2 ? NULL : self);
		platform_log("ftp: couldn't start %s", action == 2 ? "the updater" : self);
	}
	if (menus && !on && (long)(now - next_try) >= 0)
	{
		int started = oxbox_ftp_start(21, OXBOX_LAB_LINK);

		if (started > 0)
			on = 1;
		else if (started < 0)
			state = 2;
		else
			next_try = now + 5000;          /* (the network isn't up yet) */
	}
	else if (!menus && on)
	{
		oxbox_ftp_stop();
		on = 0;
	}
	/* (a change in the maps folder: the map list scanned again, on Halo's thread; folder maps copied afresh) */
	if (menus && oxbox_ftp_maps_changed != seen_changes && !hmp_browse_list_showing())   /* (not under an open map list) */
	{
		seen_changes = oxbox_ftp_maps_changed;
		oxbox_ftp_writes++;
		hmp_maps_scan();
	}
}

/* ---------- the boot's later work, after the intro movie (v1.156)

At boot the intro movie's player needs the free memory, and a console has little to spare (v1.150 crashed in it, v1.154
skipped it): the network stack, internet play, the network test, the developers' perf log and Halo Map Porter's
transfer thread wait until the intro has played (or been skipped) and its player's code is out, a map starts loading,
or 60 seconds have gone with no intro (2 minutes with one still playing, v1.170), then start (oxbox_boot_frame, every frame from map_share_update). The update check waits for it too, and for no movie
playing. A socket asked for in the meantime starts the stack at once (oxbox_lwip.c). */

int oxbox_boot_perf_wanted;
static int oxbox_boot_done, oxbox_boot_movie_seen;
static unsigned long oxbox_boot_first_frame;

int oxbox_boot_released(void)
{
	return oxbox_boot_done;
}

/* a movie started, or was asked for and not played (bink_playback.c) */
void oxbox_boot_movie_started(void)
{
	oxbox_boot_movie_seen = 1;
}

/* ---------- the boot's watch (v1.159): v1.157 froze once half a second into the intro on a console, buttons dead,
with nothing in the log after it. For the boot's first 150 seconds a thread above everything else's priority looks every
second whether the game's loop (oxbox_boot_frame, every frame; it reads the controllers too) and the log's writer
(oxbox_entry.c, a thread at the game's priority) are still running: the loop alone stopped is the game stuck, both
stopped is something above the game's priority holding the processor. One that has stood still for 4 seconds is
logged, with the last step the boot reached, and the log written to the disk at once */
volatile unsigned long oxbox_boot_heartbeat, oxbox_writer_heartbeat;
#if !defined(THREAD_PRIORITY_TIME_CRITICAL)
#define THREAD_PRIORITY_TIME_CRITICAL 15
#endif
char const *volatile oxbox_boot_step = "starting";
/* (v1.164: what the step is working on, when it says: the folder map being scanned) */
char const *volatile oxbox_boot_detail;

static DWORD WINAPI boot_watch_thread(void *unused)
{
	extern boolean bink_playback_in_progress(void);
	extern boolean progress_bar_is_active(void);
	void oxbox_log_flush(void);
	unsigned long seconds, last_main = 0, last_writer = 0, main_still = 0, writer_still = 0;

	(void)unused;
	for (seconds = 1; seconds <= 150; seconds++)
	{
		Sleep(1000);
		/* (v1.171: the log on the disk every second meanwhile: v1.168 and v1.170 froze dead just after a skipped
		intro, the watch itself silent, and the last lines before were never written) */
		oxbox_log_flush();
		main_still = oxbox_boot_heartbeat && oxbox_boot_heartbeat == last_main ? main_still + 1 : 0;
		writer_still = oxbox_writer_heartbeat && oxbox_writer_heartbeat == last_writer ? writer_still + 1 : 0;
		last_main = oxbox_boot_heartbeat;
		last_writer = oxbox_writer_heartbeat;
		/* (v1.164: v1.163 once stopped before its first frame, in the menus' setup, where the loop hadn't started:
		no frame yet at 20, 45 and 90 seconds is logged too) */
		if (!oxbox_boot_heartbeat && (seconds == 20 || seconds == 45 || seconds == 90))
		{
			char const *detail = oxbox_boot_detail;

			platform_log("boot watch: %lu s, no frame yet (log writer %lu s); step: %s%s%.64s",
				seconds, writer_still, oxbox_boot_step, detail ? ": " : "", detail ? detail : "");
			oxbox_log_flush();
		}
		if (main_still == 4 || main_still == 15 || writer_still == 4 || writer_still == 15)
		{
			platform_log("boot watch: %lu s, loop %lu s, writer %lu s; step %s; movie %s, "
				"loading %s; %lu KB free", seconds, main_still, writer_still, oxbox_boot_step,
				bink_playback_in_progress() ? "yes" : "no", progress_bar_is_active() ? "yes" : "no", free_kb());
			oxbox_log_flush();
		}
	}
	return 0;
}

void oxbox_boot_watch_start(void)
{
	HANDLE thread = CreateThread(NULL, 0x2000, boot_watch_thread, NULL, 0, NULL);

	if (thread)
	{
		SetThreadPriority(thread, THREAD_PRIORITY_TIME_CRITICAL);
		CloseHandle(thread);
	}
}

/* a 128 MB console's RAM cache (oxbox_ram.c), its own section, OXRAM: loaded once the boot's work is done, on a
console with 100 MB or more, unless opence.ini says ram_cache = 0 */
static void oxbox_ram_load(void)
{
	extern int oxbox_setting_ram_cache;
	int oxbox_ram_start(void);
	oxbox_section_proc load_section = (oxbox_section_proc)oxbox_kernel_export(327);
	oxbox_section_proc unload_section = (oxbox_section_proc)oxbox_kernel_export(328);
	MEMORYSTATUS memory;
	void *section;

	GlobalMemoryStatus(&memory);
	if (!oxbox_setting_ram_cache || memory.dwTotalPhys < 100UL << 20)
		return;
	section = oxbox_section_named("OXRAM");
	if (!section || !load_section || !unload_section || load_section(section) < 0)
		platform_log("ram cache: no OXRAM");
	else if (!oxbox_ram_start())
		unload_section(section);
}

void oxbox_boot_frame(int game_map)
{
	extern boolean bink_playback_in_progress(void);
	unsigned long now = GetTickCount();

	oxbox_boot_heartbeat++;
	oxbox_bink_unload_due(now);
#if defined(OXBOX_TEST_EAT_FREE_KB)
	/* lab: free memory taken down to OXBOX_TEST_EAT_FREE_KB once, 5 s after the boot's release, and kept (release 8's
	download freeze: Llama's 64 MB console had ~120-360 KB free in ONLINE PLAY when a map download began) */
	{
		static unsigned long eat_at;

		if (oxbox_boot_done && !eat_at)
			eat_at = now | 1;
		if (eat_at > 2 && now - eat_at >= 5000)
		{
			void *(__stdcall *allocate)(unsigned long) = (void *(__stdcall *)(unsigned long))oxbox_kernel_export(165);
			unsigned long pieces = 0;

			while (free_kb() > OXBOX_TEST_EAT_FREE_KB && allocate && allocate(4096))
				pieces++;
			platform_log("lab: took %lu KB: %lu KB free", pieces * 4, free_kb());
			eat_at = 2;
		}
	}
#endif
	if (oxbox_boot_done)
		return;
	if (!oxbox_boot_first_frame)
		oxbox_boot_first_frame = now | 1;
	/* (after the intro once its player's code is out too, v1.169: the rest want that memory; with no intro yet, 60
	seconds, with one still playing 2 minutes at most. v1.170: the time since the first frame is signed: the first
	frame's time is now | 1, a millisecond ahead when now was even, and unsigned that read as 49 days gone: since
	v1.156 about half the boots started the network, the perf log and the transfer thread just as the intro began) */
	if (!game_map && !(oxbox_boot_movie_seen && !bink_playback_in_progress() && !oxbox_bink_loaded) &&
		(long)(now - oxbox_boot_first_frame) < (oxbox_boot_movie_seen ? 120000L : 60000L))
		return;
	oxbox_boot_done = 1;
	platform_log("boot: %s: the network and the rest start now (%lu KB free)", game_map ? "a map is loading" :
		oxbox_boot_movie_seen ? "the intro is over" : "no intro in 60 seconds", free_kb());
	{
		void oxbox_disc_update_started(void);   /* (v1.307: a disc's update that got this far isn't failing) */

		oxbox_disc_update_started();
	}
	oxbox_ram_load();
	oxbox_boot_step = "the network starts";
	{
		void oxbox_lwip_release(void);

		oxbox_lwip_release();
	}
#if defined(OXBOX_NET_P2P)
	{
		void oxbox_internet_play_release(void);

		oxbox_internet_play_release();
	}
#endif
	if (oxbox_boot_perf_wanted)
	{
		void oxbox_perf_load(void);

		oxbox_boot_step = "the perf code loads";
		oxbox_perf_load();
	}
	oxbox_boot_step = "the menus (the boot's work started)";
#if defined(OXBOX_TEST_BOOT_SPIN)
	/* (lab only: the boot's watch tried, the game's loop held up 6 seconds) */
	{
		unsigned long start = GetTickCount();

		while (GetTickCount() - start < 6000)
			;
	}
#endif
}

/* ---------- the look for a newer release, and the offer to update

opence.ini update_check = 1 (the default; 0: never; 2: even on a test build, release 0, to try it): once a boot, in
the menus, the first 128 bytes of the project's latest package (its header: release and network version) are fetched
from GitHub by the XBE section OXUPD (net/oxbox_update.c, Mbed TLS: about 180 KB while it runs), which is
unloaded as soon as the answer is in, or when a map starts loading. The installed release is the installer's word in
D:\opence_release.txt. A newer one is offered on the main menu (interface.c draws it, ui_widget.c gives it the
buttons): A launches the updater, the installer's copy in D:\updater (it writes it there when it installs), with a
note, auto_update.txt, that has it update this folder and start the game again; B asks again next boot.

A test update location: D:\update_url.txt (the Halo folder's; installer/download.h), its first http:// or https:// line,
is asked instead of GitHub, even on a test build (release 0), and the updater fetches from it too. A package there is
newer when its release is, or, at the same release, its build (mkpackage.py --build) is above this one's. */

int oxbox_setting_update_check = 1;
volatile long oxbox_update_found_release = -1, oxbox_update_found_network = -1;   /* (OXUPD's answer) */
volatile long oxbox_update_found_build = 0;

#ifndef OXBOX_BUILD_NUMBER
#define OXBOX_BUILD_NUMBER 0
#endif

#define OXBOX_UPDATE_URL "https://github.com/AnthonyChester3D/halo-1-unlimited/releases/latest/download/opence.oxpk"
/* (v1.307: a disc's game: the update's word in T:\\update when that's what runs; the note for the updater in
T:\\update\\updater, the folder the installer started from a disc makes its own) */
extern int oxbox_disc;
#define OXBOX_RELEASE_PATH (oxbox_disc == 2 ? "T:\\update\\opence_release.txt" : "D:\\opence_release.txt")
#define OXBOX_UPDATER_PATH "D:\\updater\\default.xbe"
#define OXBOX_UPDATER_NOTE (oxbox_disc ? "T:\\update\\updater\\auto_update.txt" : "D:\\updater\\auto_update.txt")
#define OXBOX_TEST_URL_PATH "D:\\update_url.txt"

static struct
{
	int state;                         /* 0 not yet, 1 checking, 2 done (or not to be done) */
	long installed_release, installed_network;
	int offer, dismissed, updater_missing;
	char url[512];                     /* (GitHub's, or update_url.txt's) */
	unsigned long started, drawn, closed;
	void *section;
	int forced;                        /* (asked for now: the main menu's OPTIONS' CHECK FOR UPDATES) */
	int status;                        /* (that look's answer on the main menu: oxbox_update_status) */
	unsigned long status_at;
	int dialog;                        /* (v1.261: the offer in Bungie's box, OXMENU's: 1 open, 2 couldn't: our own box) */
} oxbox_update;

/* what a look asked for now says on the main menu (no newer release found is said; one found is offered) */
enum { _update_status_none, _update_status_looking, _update_status_newest, _update_status_unreached,
	_update_status_no_network, _update_status_failed };

static void oxbox_update_status(int status)
{
	oxbox_update.status = status;
	oxbox_update.status_at = GetTickCount();
}

/* the main menu's OPTIONS' CHECK FOR UPDATES (oxbox_menus.c): a look online now, whatever the startup's found or
skipped (a test build's too, release 0, and with update_check = 0 in opence.ini), so a new test package can be tried
without going back to the dashboard. Its answer, or the offer, shows on the main menu */
void oxbox_update_check_now(void)
{
	oxbox_update.forced = 1;
	oxbox_update.dismissed = 0;
	oxbox_update_status(_update_status_looking);
	if (oxbox_update.state == 2)
	{
		oxbox_update.state = 0;
		oxbox_update.offer = 0;
	}
	platform_log("update: CHECK FOR UPDATES: looking now");
}

/* update_url.txt's address (its first http:// or https:// line) in oxbox_update.url: 1, else GitHub's: 0 */
static int oxbox_update_read_url(void)
{
	HANDLE file = CreateFileA(OXBOX_TEST_URL_PATH, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	char text[1024];
	DWORD got = 0;
	char *line, *end;

	strcpy(oxbox_update.url, OXBOX_UPDATE_URL);
	if (file == INVALID_HANDLE_VALUE)
		return 0;
	if (!ReadFile(file, text, sizeof(text) - 1, &got, NULL))
		got = 0;
	CloseHandle(file);
	text[got] = 0;
	for (line = text; *line; line = end)
	{
		size_t length;

		end = line + strcspn(line, "\r\n");
		length = (size_t)(end - line);
		end += strspn(end, "\r\n");
		while (length && (line[length - 1] == ' ' || line[length - 1] == '\t'))
			length--;
		while (length && (*line == ' ' || *line == '\t'))
			line++, length--;
		if (length < sizeof(oxbox_update.url) && (!strncmp(line, "https://", 8) || !strncmp(line, "http://", 7)))
		{
			memcpy(oxbox_update.url, line, length);
			oxbox_update.url[length] = 0;
			return 1;
		}
	}
	return 0;
}

/* the installer's word on what's installed (D:\opence_release.txt: "release N", "network N"): 0 if it isn't there */
static void oxbox_update_read_installed(void)
{
	HANDLE file = CreateFileA(OXBOX_RELEASE_PATH, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	char text[256];
	DWORD got = 0;
	char *at;

	oxbox_update.installed_release = 0;
	oxbox_update.installed_network = 0;
	if (file == INVALID_HANDLE_VALUE)
		return;
	if (!ReadFile(file, text, sizeof(text) - 1, &got, NULL))
		got = 0;
	CloseHandle(file);
	text[got] = 0;
	if ((at = strstr(text, "release ")) != NULL)
		oxbox_update.installed_release = (long)strtoul(at + 8, NULL, 10);
	if ((at = strstr(text, "network ")) != NULL)
		oxbox_update.installed_network = (long)strtoul(at + 8, NULL, 10);
}

static void *oxbox_update_section(void)
{
	return oxbox_section_named("OXUPD");
}

#if defined(OXBOX_NET_P2P) && defined(OXBOX_CROSSPLAY)
#include "halo_port_limits.h"

/* the master servers' lists (net/oxbox_update.c, in OXUPD: OpenCE's dedicated servers list there, not with the
brokers): while ONLINE PLAY's games list is on the screen (hmp_online_list_shown) in the menus, OXUPD is loaded and
the masters are asked at once and every 30 seconds; the list closed, or a map loading, and it's stopped and unloaded
(the kernel counts the section's loads: the update check's and this one's are each their own). Not while the update
check runs (one TLS connection at a time: Mbed TLS isn't built for threads) */
static struct
{
	int loaded;
	unsigned long asked;               /* (when last asked: 0 none yet) */
} oxbox_masters;

/* (v1.257) the map library first in a lobby (hmp_share.c): a console joining a game on a folder map it hasn't gets it
from the library when the library has the host's exact build. OXUPD is loaded for it alone (not with the masters':
those are only for the games list, before a game's joined), and only with room for it */
#define LOBBY_LIBRARY_LEAST_KB 520
static struct
{
	volatile int state;                /* 0 none, 1 asked, 2 under way, 3 in, 4 couldn't, 5 not in the library */
	int cancel;
	char folder[64];
	unsigned long size, chk, done, total;
} oxbox_lobby_library;

int oxbox_library_lobby_possible(void)
{
	extern int oxbox_online;
	unsigned long address;
	int dhcp;
	int oxbox_lwip_address(unsigned long *address, int *dhcp);

	return oxbox_online && !oxbox_lobby_library.state && oxbox_update_section() && oxbox_lwip_address(&address, &dhcp) &&
		free_kb() >= LOBBY_LIBRARY_LEAST_KB;
}

int oxbox_library_lobby_ask(char const *folder, unsigned long size, unsigned long chk)
{
	if (!oxbox_library_lobby_possible() || strlen(folder) >= sizeof(oxbox_lobby_library.folder))
		return 0;
	strcpy(oxbox_lobby_library.folder, folder);
	oxbox_lobby_library.size = size;
	oxbox_lobby_library.chk = chk;
	oxbox_lobby_library.done = oxbox_lobby_library.total = 0;
	oxbox_lobby_library.cancel = 0;
	oxbox_lobby_library.state = 1;
	return 1;
}

/* 1 asked, 2 under way, 3 in, 4 couldn't, 5 not there (kept till oxbox_library_lobby_cancel), 0 none */
int oxbox_library_lobby_poll(unsigned long *done, unsigned long *total)
{
	*done = oxbox_lobby_library.done;
	*total = oxbox_lobby_library.total;
	return oxbox_lobby_library.state;
}

/* stopped, or its result taken */
void oxbox_library_lobby_cancel(void)
{
	if (oxbox_lobby_library.state == 2)
		oxbox_lobby_library.cancel = 1;
	else
		oxbox_lobby_library.state = 0;
}

/* (v1.191) the masters asked again at the next frame, not up to 30 s later: X on ONLINE PLAY's games list
(hmp_online_refresh) */
void oxbox_masters_refresh(void)
{
	oxbox_masters.asked = 0;
}

static void oxbox_masters_frame(int menus)
{
	int oxbox_masters_start(int network_version);
	int oxbox_masters_running(void);
	void oxbox_masters_stop(void);
	void oxbox_masters_done(void);
	int p2p_lobby_browsing(void);
	int hmp_online_list_shown(void);
	void hmp_online_browse_idle(void);
	int hmp_share_game_joined(void);
	extern int oxbox_online;
	int oxbox_library_lobby_start(char const *folder, unsigned long size, unsigned long chk);
	int oxbox_library_lobby_status(unsigned long *done, unsigned long *total);
	unsigned long now = GetTickCount();
	int wanted, lobby;

	hmp_online_browse_idle();
	/* (not once a game is joined or hosted: the list may still be drawn under the join's box, and OXUPD's ~200 KB
	and its lists' tables were what a joining console's map download and a host's lobby went without: release 8 on
	Llama's console stopped dead, the masters still fetching) */
	/* (v1.257: joined is hosting, or a game whose map has been named: Halo's game connection says "client", and its
	network client object is there, all the while its games lists are up, so v1.247's !game_connection() had kept the
	masters from ever being asked) */
	wanted = menus && oxbox_online && p2p_lobby_browsing() && hmp_online_list_shown() && !hmp_share_game_joined();
	lobby = (oxbox_lobby_library.state == 1 || oxbox_lobby_library.state == 2) && !oxbox_lobby_library.cancel;

	if (!oxbox_masters.loaded)
	{
		oxbox_section_proc load_section;
		void *section;
		unsigned long address;
		int dhcp;
		int oxbox_lwip_address(unsigned long *address, int *dhcp);

		if (!(wanted || lobby) || oxbox_update.state == 1 || !oxbox_lwip_address(&address, &dhcp))
		{
			if (oxbox_lobby_library.state == 1 || oxbox_lobby_library.state == 2)
				oxbox_lobby_library.state = oxbox_lobby_library.cancel ? 0 : 4;   /* (can't now: the host's turn) */
			oxbox_lobby_library.cancel = 0;
			return;
		}
		load_section = (oxbox_section_proc)oxbox_kernel_export(327);
		section = oxbox_update_section();
		if (!load_section || !section || load_section(section) < 0)
		{
			platform_log("masters: OXUPD didn't load");
			oxbox_masters.asked = now;
			return;
		}
		oxbox_masters.loaded = 1;
		oxbox_masters.asked = 0;
		platform_log(lobby ? "library: OXUPD loaded for a lobby's map (%lu KB free)" :
			"masters: OXUPD loaded for the online games list (%lu KB free)", free_kb());
	}
	if (lobby)
	{
		if (oxbox_lobby_library.state == 1 && !oxbox_masters_running())
			oxbox_lobby_library.state = oxbox_library_lobby_start(oxbox_lobby_library.folder, oxbox_lobby_library.size,
				oxbox_lobby_library.chk) ? 2 : 4;
		else if (oxbox_lobby_library.state == 2)
		{
			int state = oxbox_library_lobby_status(&oxbox_lobby_library.done, &oxbox_lobby_library.total);

			if (state != 2)
				oxbox_lobby_library.state = state;     /* (read by hmp_share.c; OXUPD unloads next frame) */
		}
		return;
	}
	if (wanted)
	{
		if (!oxbox_masters_running() && (!oxbox_masters.asked || now - oxbox_masters.asked >= 30000) &&
			oxbox_update.state != 1 && oxbox_masters_start(OXBOX_CROSSPLAY_VERSION))
		{
			oxbox_masters.asked = now ? now : 1;
		}
		return;
	}
	oxbox_masters_stop();
	if (oxbox_masters_running())
		return;
	if (oxbox_lobby_library.state == 2)                /* (cancelled: stopped now) */
		oxbox_lobby_library.state = 0;
	oxbox_lobby_library.cancel = 0;
	oxbox_masters_done();
	{
		oxbox_section_proc unload_section = (oxbox_section_proc)oxbox_kernel_export(328);
		void *section = oxbox_update_section();

		if (unload_section && section)
			unload_section(section);
	}
	oxbox_masters.loaded = 0;
	platform_log("masters: OXUPD unloaded (the online games list closed)");
}
#endif

int oxbox_menus_update_dialog(long found_release, long installed_release, long found_build, long build);
boolean main_menu_screen_is_active(void);

void oxbox_update_frame(int menus)
{
#if defined(OXBOX_NET_P2P) && defined(OXBOX_CROSSPLAY)
	oxbox_masters_frame(menus);
#endif
	/* (v1.261, Llama: the offer in one of Bungie's boxes, ATTENTION with B=CANCEL A=OK: once, at the main menu) */
	if (oxbox_update.offer && !oxbox_update.dismissed && !oxbox_update.updater_missing && !oxbox_update.dialog && menus &&
		oxbox_menus_section && main_menu_screen_is_active())
	{
		oxbox_update.dialog = oxbox_menus_update_dialog(oxbox_update_found_release, oxbox_update.installed_release,
			oxbox_update_found_build, OXBOX_BUILD_NUMBER) ? 1 : 2;
	}
#if defined(OXBOX_NET_P2P)
	int oxbox_update_check_start(char const *url);
	int oxbox_update_check_running(void);
	void oxbox_update_check_stop(void);
	void oxbox_update_check_done(void);
	unsigned long now = GetTickCount();

	if (oxbox_update.state == 0)
	{
		int oxbox_lwip_address(unsigned long *address, int *dhcp);
		oxbox_section_proc load_section;
		unsigned long address;
		int dhcp, test_location;

		if (!menus || (now < 8000 && !oxbox_update.forced))   /* (the boot's own work first) */
			return;
		{
			/* (v1.156: not before the boot's later work has started, nor while a movie plays: OXUPD is ~190 KB) */
			extern boolean bink_playback_in_progress(void);

			if (!oxbox_boot_done || bink_playback_in_progress())
				return;
		}
		oxbox_update_read_installed();
		test_location = oxbox_update_read_url();
		{
			extern void hmp_settings_ready(void);   /* (the main menu's OPTIONS' settings: hmp_game.c) */
			hmp_settings_ready();
		}
		if (!oxbox_update.forced && (!oxbox_setting_update_check ||
			(oxbox_update.installed_release == 0 && oxbox_setting_update_check != 2 && !test_location)))
		{
			platform_log("update: no check (%s)", oxbox_setting_update_check ? "a test build: release 0" :
				"update_check = 0 in opence.ini");
			oxbox_update.state = 2;
			return;
		}
		if (!oxbox_lwip_address(&address, &dhcp))
		{
			/* (no network yet: no section loaded for nothing; asked for now, said) */
			if (oxbox_update.forced)
			{
				platform_log("update: no network: no check");
				oxbox_update_status(_update_status_no_network);
				oxbox_update.forced = 0;
				oxbox_update.state = 2;
			}
			return;
		}
		load_section = (oxbox_section_proc)oxbox_kernel_export(327);
		oxbox_update.section = oxbox_update_section();
		if (!load_section || !oxbox_update.section || load_section(oxbox_update.section) < 0)
		{
			platform_log("update: the OXUPD section couldn't be loaded: no check");
			if (oxbox_update.forced)
				oxbox_update_status(_update_status_failed);
			oxbox_update.forced = 0;
			oxbox_update.state = 2;
			return;
		}
		oxbox_update.state = 1;
		oxbox_update.started = 0;
	}
	if (oxbox_update.state == 1)
	{
		if (!oxbox_update.started)
		{
			if (!menus)
				goto unload;
#if defined(OXBOX_CROSSPLAY)
			{
				/* (the masters' lists being asked for: after them, one connection at a time) */
				int oxbox_masters_running(void);

				if (oxbox_masters_running())
					return;
			}
#endif
			oxbox_update_found_release = -1;
			oxbox_update_found_network = -1;
			oxbox_update_found_build = 0;
			if (!oxbox_update_check_start(oxbox_update.url))
			{
				platform_log("update: the check couldn't start");
				goto unload;
			}
			oxbox_update.started = now;
			platform_log("update: looking for a newer release at %s (this is release %ld build %d)", oxbox_update.url,
				oxbox_update.installed_release, OXBOX_BUILD_NUMBER);
			return;
		}
		if (!menus)
			oxbox_update_check_stop();
		if (oxbox_update_check_running())
			return;
unload:
		if (oxbox_update.started)
			oxbox_update_check_done();
		{
			oxbox_section_proc unload_section = (oxbox_section_proc)oxbox_kernel_export(328);

			if (unload_section && oxbox_update.section)
				unload_section(oxbox_update.section);
		}
		oxbox_update.state = 2;
		if (oxbox_update_found_release > oxbox_update.installed_release ||
			(oxbox_update_found_release == oxbox_update.installed_release && oxbox_update_found_build > OXBOX_BUILD_NUMBER))
		{
			oxbox_update.offer = 1;
			oxbox_update.updater_missing = GetFileAttributesA(OXBOX_UPDATER_PATH) == 0xFFFFFFFF;
			platform_log("update: release %ld build %ld is newer (this: %ld build %d), offered%s", oxbox_update_found_release, oxbox_update_found_build, oxbox_update.installed_release,
				OXBOX_BUILD_NUMBER,
				oxbox_update.updater_missing ? " (no updater)" : "");
			oxbox_update_status(_update_status_none);
		}
		else if (oxbox_update.forced)
		{
			platform_log("update: CHECK FOR UPDATES: %s", oxbox_update_found_release < 0 ? "no answer" : "nothing newer");
			oxbox_update_status(oxbox_update_found_release < 0 ? _update_status_unreached : _update_status_newest);
		}
		oxbox_update.forced = 0;
	}
#else
	(void)menus;
#endif
}

char const *oxbox_launch_data;   /* (v1.226: a request for the title started, in its launch data: oxbox_menus.c's SEND LOGS) */

/* starts the updater, this folder's updater\\default.xbe, with its own folder as its D:, the way a dashboard starts a
title ("\\Device\\...\\Halo\\updater;default.xbe" in the launch data page, then a quick reboot). XLaunchNewImage
("D:\\updater\\default.xbe") gave it this game's D:, the Halo folder, so it worked on the game's files as its own. Returns
only when it couldn't. launch (v1.181, OPTIONS > INSTALLER: oxbox_menus.c): another XBE started that way instead,
"\\Device\\...\\folder;name.xbe". The game's own path: oxbox_entry.c's, the kernel's XeImageFileName or, when a
kernel doesn't give it (v1.303: a Stellar console's), D:'s folder: a launch named in full doesn't need it */
void oxbox_launch_title(char const *launch)
{
	extern char oxbox_image_path[];
	unsigned char **launch_page = (unsigned char **)oxbox_kernel_export(164);       /* LaunchDataPage */
	void *(WINAPI *allocate)(unsigned long) = (void *(WINAPI *)(unsigned long))oxbox_kernel_export(165);
	void (WINAPI *persist)(void *, unsigned long, int) = (void (WINAPI *)(void *, unsigned long, int))oxbox_kernel_export(178);
	void (WINAPI *reboot)(int) = (void (WINAPI *)(int))oxbox_kernel_export(49);   /* HalReturnToFirmware */
	const unsigned char *header = (const unsigned char *)0x10000;
	const unsigned char *certificate = *(const unsigned char *const *)(header + 0x118);
	char folder[300], *slash, *semicolon;
	unsigned char *page;

	if (!launch_page || !allocate || !persist || !reboot)
		return;
	strcpy(folder, oxbox_image_path);
	/* (a title a dashboard started: "...\\Halo;default.xbe") */
	if ((semicolon = strchr(folder, ';')) != NULL)
		*semicolon = '\\';
	slash = strrchr(folder, '\\');
	if (!launch && (strncmp(folder, "\\Device\\", 8) || !slash))
		return;
	if (slash)
		*slash = 0;
	if (!*launch_page && !(*launch_page = (unsigned char *)allocate(0x1000)))
		return;
	page = *launch_page;
	persist(page, 0x1000, 1);
	memset(page, 0, 0x1000);
	*(unsigned long *)(page + 4) = *(const unsigned long *)(certificate + 8);   /* (the title id: LDT_TITLE, 0) */
	if (halo_linux_snprintf((char *)page + 8, 520, launch ? "%s" : "%s\\updater;default.xbe", launch ? launch : folder) >= 520)
		return;
	if (oxbox_launch_data)
		halo_linux_snprintf((char *)page + 0x400, 64, "%s", oxbox_launch_data);   /* (LaunchData: after the 1 KB header) */
	platform_log("starting %s", (char *)page + 8);
	{
		void oxbox_quiesce_devices(void);   /* (oxbox_entry.c: the network card and USB stopped writing, v1.171) */
		void oxbox_log_flush(void);

		/* (v1.234: the log to the disk first: written out every 2 seconds, its last lines were lost when OPTIONS > SEND
		LOGS started the installer, and with them what had just gone wrong) */
		oxbox_log_flush();
		oxbox_quiesce_devices();
	}
	reboot(2);                                                                   /* (the quick reboot) */
}

/* the main menu's offer: its lines (up to 5, 100 characters each), or 0 when there's none to show */
int oxbox_update_prompt_lines(wchar_t lines[5][100])
{
	char text[5][100];
	int count = 0, line, index;

	if (!oxbox_update.offer || oxbox_update.dismissed)
	{
		/* (a look asked for now: looking, or its answer, until A or B, an answer gone by itself after 15 s) */
		if (oxbox_update.status != _update_status_looking && GetTickCount() - oxbox_update.status_at > 15000)
			oxbox_update.status = _update_status_none;
		switch (oxbox_update.status)
		{
		case _update_status_looking:
			halo_linux_snprintf(text[count++], 100, "Looking online for a newer release...");
			break;
		case _update_status_newest:
			halo_linux_snprintf(text[count++], 100, "You have the newest release (v1.%02d).", OXBOX_BUILD_NUMBER);
			break;
		case _update_status_unreached:
			halo_linux_snprintf(text[count++], 100, "Couldn't reach the update server.");
			halo_linux_snprintf(text[count++], 100, "Is the Xbox online? Try again in a while.");
			break;
		case _update_status_no_network:
			halo_linux_snprintf(text[count++], 100, "This Xbox isn't connected to a network.");
			break;
		case _update_status_failed:
			halo_linux_snprintf(text[count++], 100, "Couldn't look for a newer release right now.");
			break;
		default:
			return 0;
		}
		text[count++][0] = 0;
		halo_linux_snprintf(text[count++], 100, oxbox_update.status == _update_status_looking ?
			"B: hide (a newer release is still offered)" : "B: OK");
		goto widen;
	}
	if (oxbox_update.dialog == 1 || (!oxbox_update.dialog && !oxbox_update.updater_missing))
		return 0;                      /* (Bungie's box has it: v1.261) */
	if (oxbox_update_found_release == oxbox_update.installed_release)
		halo_linux_snprintf(text[count++], 100, "Halo 1 Unlimited update available: v1.%02d -> v1.%02ld",
			OXBOX_BUILD_NUMBER, oxbox_update_found_build);
	else
		halo_linux_snprintf(text[count++], 100, "Halo 1 Unlimited update available: V%ld -> V%ld",
			oxbox_update.installed_release, oxbox_update_found_release);
	if (oxbox_update_found_network > oxbox_update.installed_network && oxbox_update.installed_network)
		halo_linux_snprintf(text[count++], 100, "Online games need it.");
	text[count++][0] = 0;
	if (oxbox_update.updater_missing)
	{
		halo_linux_snprintf(text[count++], 100, "Update it with the installer (Y: look online).");
		halo_linux_snprintf(text[count++], 100, "B: OK");
	}
	else
	{
		halo_linux_snprintf(text[count++], 100, "A: download update");
		halo_linux_snprintf(text[count++], 100, "B: cancel");
	}
widen:
	for (line = 0; line < count; line++)
	{
		for (index = 0; text[line][index] && index < 99; index++)
			lines[line][index] = (wchar_t)(unsigned char)text[line][index];
		lines[line][index] = 0;
	}
	oxbox_update.drawn = GetTickCount();
	return count;
}

/* whether the offer is on the screen (drawn in the last half second): the showcase waits */
int oxbox_update_prompt_showing(void)
{
	return ((oxbox_update.offer && !oxbox_update.dismissed) || oxbox_update.status) &&
		GetTickCount() - oxbox_update.drawn < 500;
}

/* a button pressed (or held) while the offer may be on the screen: 1 when it's the offer's (the menu doesn't get
it); a is 1 for A, b 1 for B, pressed 1 for a press (not a hold) */
void oxbox_update_answer(int ok);

int oxbox_update_prompt_button(int a, int b, int pressed)
{
	unsigned long now = GetTickCount();

	if (oxbox_update.closed && now - oxbox_update.closed < 500 && (a || b) && !pressed)
		return 1;                      /* (still held from closing it) */
	/* (a look's status or answer: A or B closes it; the menu keeps every other button) */
	if ((!oxbox_update.offer || oxbox_update.dismissed) && oxbox_update.status && now - oxbox_update.drawn <= 500)
	{
		if (pressed && (a || b))
		{
			oxbox_update.status = _update_status_none;
			oxbox_update.closed = now;
		}
		return a || b;
	}
	if (!oxbox_update.offer || oxbox_update.dismissed || now - oxbox_update.drawn > 500)
		return 0;
	if (!pressed)
		return 1;
	if (b)
		oxbox_update_answer(0);
	else if (a)
		oxbox_update_answer(1);
	return 1;
}

/* (v1.261) the offer answered: B (0) later, A (1) the updater started; Bungie's box's (oxbox_confirm_answer) or ours */
void oxbox_update_answer(int ok)
{
	if (!ok)
	{
		oxbox_update.dismissed = 1;
		oxbox_update.closed = GetTickCount();
		platform_log("update: later (asked again next boot)");
	}
	else if (!oxbox_update.updater_missing)
	{
		HANDLE note = (oxbox_disc ? (CreateDirectoryA("T:\\update", NULL), CreateDirectoryA("T:\\update\\updater", NULL)) : 0,
			CreateFileA(OXBOX_UPDATER_NOTE, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL));
		char text[96];
		DWORD put = 0;
		int size = halo_linux_snprintf(text, sizeof(text), "update this Halo folder to release %ld, then start it\r\n",
			oxbox_update_found_release);

		if (note == INVALID_HANDLE_VALUE || !WriteFile(note, text, (DWORD)size, &put, NULL) || put != (DWORD)size)
		{
			if (note != INVALID_HANDLE_VALUE)
				CloseHandle(note);
			platform_log("update: couldn't write %s: not started", OXBOX_UPDATER_NOTE);
			oxbox_update.updater_missing = 1;
			return;
		}
		CloseHandle(note);
		platform_log("update: starting the updater");
		oxbox_launch_title(NULL);
		XLaunchNewImageA(OXBOX_UPDATER_PATH, NULL);   /* (if that couldn't: as before) */
		platform_log("update: the updater didn't start");
		DeleteFileA(OXBOX_UPDATER_NOTE);
		oxbox_update.updater_missing = 1;
	}
}

/* (v1.261) A (ok 1) or B in a Bungie box: 1 when it's OXMENU's (its question answered), 0 Bungie's own */
int oxbox_menus_confirm_answer(void *widget, int ok);

int oxbox_confirm_answer(void *widget, int ok)
{
	return oxbox_menus_section ? oxbox_menus_confirm_answer(widget, ok) : 0;
}

/* ---------- the video mode: 480p when the dashboard allows it

Halo asked D3D for no progressive scan, so it ran 480i on an HD cable (component, or an HDMI adapter reporting as one)
even with 480p turned on in the dashboard, while the installer (nxdk) and the dashboards ran 480p: the TV re-synced
at each switch. Now the game asks for 480p exactly when the installer gets it: an HDTV AV pack, NTSC, and the
dashboard's 480p on (the AV encoder's settings, AvSendTVEncoderOption VIDEO_ENC_GET_SETTINGS, as nxdk's
XVideoGetEncoderSettings reads them). Everything else stays 480i (or PAL) as it was; and if D3D won't make the
device progressive, rasterizer_xbox.c makes it again without (480i). The same 640x480 frame is drawn either way. */

#define OXBOX_PRESENT_PROGRESSIVE 0x00000040   /* (D3DPRESENTFLAG_PROGRESSIVE) */

unsigned long oxbox_video_present_flags(void)
{
	typedef void (WINAPI *encoder_option_proc)(void *base, ULONG option, ULONG parameter, ULONG *result);
	static int known;
	static unsigned long flags;

	if (!known)
	{
		encoder_option_proc encoder_option = (encoder_option_proc)oxbox_kernel_export(2);
		ULONG settings = 0;

		known = 1;
		if (encoder_option)
			encoder_option((void *)0xFD000000, 6, 0, &settings);
		if ((settings & 0xFF) == 4 && (settings & 0xFF00) != 0x300 && (settings & 0x80000))
			flags = OXBOX_PRESENT_PROGRESSIVE;
		platform_log("video: AV pack %lu, encoder settings %08lx: %s", (unsigned long)(settings & 0xFF),
			(unsigned long)settings, flags ? "480p (the dashboard's)" : "480i");
	}
	return flags;
}
