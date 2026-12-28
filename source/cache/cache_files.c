/*
CACHE_FILES.C

symbols in this file:
001A9180 00f0:
	_cache_files_map_directory (0000)
001A9270 0030:
	_scenario_tags_unload (0000)
001A92A0 0010:
	_tag_files_open (0000)
001A92B0 0010:
	_tag_files_close (0000)
001A92C0 0040:
	_tag_groups_checksum (0000)
001A9300 0010:
	_cache_files_get_checksum (0000)
001A9310 00b0:
	_tag_loaded (0000)
001A93C0 0020:
	_cache_files_enable_writes (0000)
001A93E0 0090:
	_cache_files_disable_writes (0000)
001A9470 0020:
	_tag_block_resize (0000)
001A9490 0020:
	_tag_data_resize (0000)
001A94B0 0020:
	_tag_block_add_element (0000)
001A94D0 0010:
	_tag_block_delete_element (0000)
001A94E0 0020:
	_tag_load (0000)
001A9500 0010:
	_tag_unload (0000)
001A9510 0020:
	_tag_file_get_path (0000)
001A9530 0010:
	_tag_reference_set (0000)
001A9540 0020:
	_tag_iterator_new (0000)
001A9560 0070:
	_tag_iterator_next (0000)
001A95D0 00f0:
	_cache_get_tag_instance (0000)
001A96C0 0100:
	_cache_file_header_verify (0000)
001A97C0 0090:
	_cache_files_give_time_to_precache (0000)
001A9850 0130:
	_scenario_tags_load (0000)
001A9980 0120:
	_scenario_structure_bsp_load (0000)
001A9AA0 0080:
	_scenario_structure_bsp_unload (0000)
001A9B20 00b0:
	_tag_get (0000)
001A9BD0 0020:
	_tag_get_name (0000)
001A9BF0 0020:
	_tag_get_group_tag (0000)
002A62D8 0009:
	??_C@_08NDLPNBDL@d?3?2maps?2?$AA@ (0000)
002A62E4 000c:
	??_C@_0M@KPLLEAGM@d?3?2maps_it?2?$AA@ (0000)
002A62F0 000c:
	??_C@_0M@OACCOJFB@d?3?2maps_es?2?$AA@ (0000)
002A62FC 000c:
	??_C@_0M@PDFFCMII@d?3?2maps_fr?2?$AA@ (0000)
002A6308 000c:
	??_C@_0M@EADFFBPG@d?3?2maps_de?2?$AA@ (0000)
002A6314 001e:
	??_C@_0BO@JHMCCGLN@no?5valid?5map?5directory?5exists?$AA@ (0000)
002A6334 0023:
	??_C@_0CD@DIDKODIK@c?3?2halo?2SOURCE?2cache?2cache_files@ (0000)
002A6358 001f:
	??_C@_0BP@GJKOKCFG@cache_file_globals?4tags_loaded?$AA@ (0000)
002A6378 0015:
	??_C@_0BF@KAIMLJJI@global_tag_instances?$AA@ (0000)
002A6390 003d:
	??_C@_0DN@EPHHKDMF@tag_block_resize?$CI?$CJ?5is?5not?5suppor@ (0000)
002A63D0 003c:
	??_C@_0DM@FNPDMPEA@tag_data_resize?$CI?$CJ?5is?5not?5support@ (0000)
002A6410 0042:
	??_C@_0EC@MOKCAFPK@tag_block_add_element?$CI?$CJ?5is?5not?5s@ (0000)
002A6458 0045:
	??_C@_0EF@NIGPCFB@tag_block_delete_element?$CI?$CJ?5is?5no@ (0000)
002A64A0 0035:
	??_C@_0DF@IIJGOBIP@tag_load?$CI?$CJ?5is?5not?5supported?5with@ (0000)
002A64D8 0037:
	??_C@_0DH@OJBEKPBJ@tag_unload?$CI?$CJ?5is?5not?5supported?5wi@ (0000)
002A6510 003e:
	??_C@_0DO@CMGIBDCM@tag_file_get_path?$CI?$CJ?5is?5not?5suppo@ (0000)
002A6550 003e:
	??_C@_0DO@PNBFAACM@tag_reference_set?$CI?$CJ?5is?5not?5suppo@ (0000)
002A6590 0022:
	??_C@_0CC@JDEMIPEM@i?5don?8t?5think?5?$CF08x?5is?5a?5tag?5inde@ (0000)
002A65B4 0028:
	??_C@_0CI@MCDCHEHF@?8?$CFs?8?5does?5not?5appear?5to?5be?5a?5cac@ (0000)
002A65DC 0036:
	??_C@_0DG@MBMNLMG@the?5cache?5file?5?8?$CFs?8?5belongs?5to?5a@ (0000)
002A6614 0026:
	??_C@_0CG@GAKJDLAF@the?5cache?5file?5?8?$CFs?8?5is?5an?5old?5ve@ (0000)
002A663C 002e:
	??_C@_0CO@BLPPGPI@signature?5is?5?8?$CFc?$CFc?$CFc?$CFc?8?0?5should?5@ (0000)
002A666C 002b:
	??_C@_0CL@BCHNHKGI@tag_instance?9?$DOgroup_tag?$DN?$DNSTRUCTU@ (0000)
002A6698 001c:
	??_C@_0BM@EFCFDCHK@?$CBtag_instance?9?$DObase_address?$AA@ (0000)
002A66B8 005e:
	??_C@_0FO@FEJCGGNA@cache_file_globals?4structure_bsp@ (0000)
002A6718 001b:
	??_C@_0BL@OICFEJJN@tag_instance?9?$DObase_address?$AA@ (0000)
002A6734 0027:
	??_C@_0CH@HHANGOKG@can?8t?5get?$CI?$CJ?5a?5tag?5with?5a?5base?5ad@ (0000)
002A675C 002e:
	??_C@_0CO@IDEKIPEG@expected?5tag?5group?5?8?$CFs?8?5but?5got?5@ (0000)
00316820 0018:
	_data_00316820 (0000)
004CCB20 080c:
	_bss_004ccb20 (0000)
*/

/* ---------- headers */

#include "cseries.h"
#include "cseries_windows.h"
#include "errors.h"
#include "tag_files/tag_groups.h"
#include "tag_files/files.h"
#include "cache_files.h"
#include "physical_memory_map.h"
#include "sound_cache.h"
#include "texture_cache.h"
#include "interface/ui_widget.h"
#include "scenario/scenario_definitions.h"
#include "sound/sound_manager.h"
#include "tag_schema.h"
#include "custom_edition_cache.h" /* port: port/linux/game/custom_edition_cache.c */
#include "cache_file_formats.h" /* port: CUSTOM_EDITION_TAG_CACHE_BYTES */
#include "map_share.h" /* port: port/linux/game/map_share.c */
#ifdef HALO_ANDROID
/* port: geometry the map holds and does not write, drawn on Android from
GL buffers of its own (port/linux/src/d3d8_gl.c) */
void xgpu_static_buffers_add(const void *buffers, long count, unsigned long stride, int indices, const void *end);
void xgpu_static_buffers_remove(const void *buffers, long count, unsigned long stride, int indices);
void xgpu_static_range_add(const void *start, unsigned long size, int indices);
void xgpu_static_range_remove(const void *start, int indices);
#endif
#if defined(HALO_XBOX_TARGET)
#include "oxbox_perf.h" /* (a map load's steps timed for the perf log, v1.178) */

#else
#define OXBOX_PERF_LOAD(step)
#endif

#if defined(HALO_XBOX_TARGET)
static void tag_loaded_forget(void);                   /* (tag_loaded's answers kept, v1.185: below) */
#else
#define tag_loaded_forget()
#endif

/* (Halo Universal's folder maps and map sharing: port/linux/game/hmp_maps.c, hmp_share.c; in the native builds
map_share_xbox.c, for a dedicated server's folder maps) */
boolean hmp_map_file_path(char const *level_name, char *path, long size);
long hmp_maps_find(char const *level_name);
unsigned long hmp_share_map_version(char const *level_name);

/* ---------- constants */

enum
{
	/* port: a vertex or index buffer in a cache file (a D3DResource: Common,
	Data, Lock), as cache_files_disable_writes counts them */
	CACHE_FILE_BUFFER_SIZE = 12,
	/* port: what cache_file_read rounds a read's size up to a multiple of
	(cache_files_windows.c) */
	CACHE_FILE_SECTOR_SIZE = 512,
};

/* ---------- macros */

#define STRUCTURE_BSP_TAG 'sbsp'
#define CACHE_FILE_TAG_HEADER_SIGNATURE 'tags'
#define CACHE_FILE_STRUCTURE_BSP_HEADER_SIGNATURE 'sbsp'
#define CACHE_FILE_HEADER_SIGNATURE 'head'
#define CACHE_FILE_FOOTER_SIGNATURE 'foot'

/* ---------- structures */

struct cache_file_tag_instance
{
	long group_tag;
	long parent_group_tags[2];
	long tag_index;
	char *name;
	void *base_address;
	unsigned long unused[2];
};

struct cache_file_tag_header
{
	struct cache_file_tag_instance *tag_instances;
	long scenario_tag_index;
	unsigned long checksum;
	long tag_count;
	long vertex_buffer_count;
	void *vertex_buffers;
	long index_buffer_count;
	void *index_buffers;
	unsigned long signature;
};

struct cache_file_structure_bsp_header
{
	void *base_address;
	long vertex_buffer_count;
	void *vertex_buffers;
	long index_buffer_count;
	void *index_buffers;
	unsigned long signature;
};

struct cache_file_header
{
	unsigned long header_signature;
	long version;
	long file_length;
	byte reservedC[4];
	long tag_data_offset;
	long tag_data_size;
	byte reserved18[8];
	char name[0x20];
	char build[0x20];
	byte reserved60[4];
	unsigned long checksum;
	byte reserved68[0x794];
	unsigned long footer_signature;
};

struct cache_file_globals
{
	boolean tags_loaded;
	byte pad1[3];
	struct cache_file_header header;
	struct cache_file_tag_header *tag_header;
	struct cache_file_structure_bsp_header *structure_bsp_header;
};

typedef char verify_cache_file_tag_instance_size[
	sizeof(struct cache_file_tag_instance) == 0x20 ? 1 : -1];

typedef char verify_cache_file_tag_header_count_offset[
	offsetof(struct cache_file_tag_header, tag_count) == 0xC ? 1 : -1];

typedef char verify_cache_file_globals_size[
	sizeof(struct cache_file_globals) == 0x80C ? 1 : -1];
typedef char verify_cache_file_header_size[
	sizeof(struct cache_file_header) == 0x800 ? 1 : -1];

/* ---------- prototypes */

static struct cache_file_tag_instance *cache_get_tag_instance(
	long tag_index);
static struct cache_file_tag_instance *cache_empty_tag_instance(
	long tag_index);
static boolean cache_file_region_contains(
	void const *region,
	unsigned long region_size,
	void const *address,
	long count,
	long element_size);
static boolean cache_file_tag_header_verify(
	struct cache_file_tag_header *tag_header,
	long tag_data_size,
	char const *scenario_name);
static boolean cache_file_structure_bsp_reference_verify(
	struct scenario_structure_bsp_reference *reference);
static boolean cache_file_structure_bsp_tag_valid(
	struct scenario_structure_bsp_reference const *reference);

/* ---------- globals */

#if defined(HALO_XBOX_TARGET)
/* oxbox: not static: the perf log reads the map's header (port/oxbox/oxbox_perf.c) */
struct cache_file_globals cache_file_globals = { 0 };
#else
static struct cache_file_globals cache_file_globals = { 0 };
#endif
/* port: the name the map loaded last was loaded by (scenario_tags_load) */
static char cache_file_loaded_name[64];
extern struct cache_file_tag_instance *global_tag_instances;
/* port: global_tag_instances' count. The menus add their tags to a copy of
the table (port/linux/game/menu_tags.c); the map's tag header keeps its own,
which a Custom Edition map's loader goes on reading. */
static long global_tag_count;
static char const *data_00316820[] =
{
	"d:\\maps_de\\",
	"d:\\maps_fr\\",
	"d:\\maps_es\\",
	"d:\\maps_it\\",
	"d:\\maps\\",
	NULL
};

/* ---------- private code */

static struct cache_file_tag_instance *cache_get_tag_instance(
	long tag_index)
{
	short absolute_index;
	struct cache_file_tag_instance *tag_instance;

	match_assert(
		"c:\\halo\\SOURCE\\cache\\cache_files.c",
		518,
		cache_file_globals.tags_loaded);
	match_assert(
		"c:\\halo\\SOURCE\\cache\\cache_files.c",
		519,
		global_tag_instances);

	absolute_index = (short)tag_index;
	match_vassert(
		"c:\\halo\\SOURCE\\cache\\cache_files.c",
		522,
		absolute_index >= 0 && absolute_index < global_tag_count,
		csprintf(temporary, "i don't think %08x is a tag index", tag_index));
	/* port: an index that is not a tag (NONE, or one a map's data gave
	that nothing checked) is the empty tag, not whatever lies around the
	tag table */
	if (!cache_file_globals.tags_loaded || !global_tag_instances ||
		absolute_index < 0 || absolute_index >= global_tag_count)
	{
		return cache_empty_tag_instance(tag_index);
	}

	tag_instance = &global_tag_instances[absolute_index];
	match_vassert(
		"c:\\halo\\SOURCE\\cache\\cache_files.c",
		526,
		!(tag_index & 0xFFFF0000) || tag_instance->tag_index == tag_index,
		csprintf(temporary, "i don't think %08x is a tag index", tag_index));
	if ((tag_index & 0xFFFF0000) && tag_instance->tag_index != tag_index)
		return cache_empty_tag_instance(tag_index);

	return tag_instance;
}

/* port: the tag that a tag index that is not one gets (cache_get_tag_instance,
tag_get): no group, no name, and data that is all zeros, which whatever
reads it reads as an empty tag of its group (no elements in its blocks,
no tags referenced), and whatever writes it writes nowhere that matters.
It is zeroed again each time it is given. Logged once */
static struct cache_file_tag_instance *cache_empty_tag_instance(
	long tag_index)
{
	static struct cache_file_tag_instance empty_tag_instance;
	static boolean logged = FALSE;

	if (!logged)
	{
		logged = TRUE;
		error(_error_silent, "%08lx is not a tag index: an empty tag is used", (unsigned long)tag_index);
	}
	csmemset(&empty_tag_instance, 0, sizeof(empty_tag_instance));
	empty_tag_instance.tag_index = NONE;
	empty_tag_instance.group_tag = NONE;
	empty_tag_instance.parent_group_tags[0] = NONE;
	empty_tag_instance.parent_group_tags[1] = NONE;
	empty_tag_instance.name = "";
	empty_tag_instance.base_address = tag_empty_data();

	return &empty_tag_instance;
}

/* port: whether count elements of element_size bytes at address all lie in
the region_size bytes at region (no elements always do): a map's pointers
and counts are checked so before anything follows them */
static boolean cache_file_region_contains(
	void const *region,
	unsigned long region_size,
	void const *address,
	long count,
	long element_size)
{
	unsigned long offset = (unsigned long)address - (unsigned long)region;

	if (count == 0)
		return TRUE;

	return count > 0 &&
		(unsigned long)address >= (unsigned long)region &&
		offset <= region_size &&
		(unsigned long)count <= (region_size - offset) / (unsigned long)element_size;
}

/* port (v1.338): the tag space the loaded map has: the tag cache's 22 MB, or more for a map whose tag data and
structure bsps want it (up to TAG_SPACE_MOST on an Xbox whose texture cache lies right after the tag cache: that
much of the texture cache's start is given to it while the map is loaded, xbox_texture_cache.c). Every check of a
map's tag data and bsps against the tag cache is against this */
static long cache_file_tag_space_size = TAG_CACHE_SIZE;

long cache_file_tag_space(
	void)
{
	return cache_file_tag_space_size;
}

/* the tag space made size bytes (whole 16 KB pages, at least the tag cache's): FALSE when this console can't give it */
static boolean cache_file_tag_space_set(
	long size)
{
	size = (size + 0x3FFF) & ~0x3FFF;
	if (size < TAG_CACHE_SIZE)
		size = TAG_CACHE_SIZE;
	if (size > physical_memory_get_tag_space_most())
		return FALSE;
#if defined(HALO_XBOX_TARGET)
	{
		extern boolean texture_cache_give_tag_space(long bytes);

		if (!texture_cache_give_tag_space(size - TAG_CACHE_SIZE))
			return FALSE;
	}
#endif
	cache_file_tag_space_size = size;
	return TRUE;
}

/* port: whether size bytes at address lie in the tag cache the loaded map's
tags are in: this build's, or a Custom Edition map's own
(port/linux/game/custom_edition_cache.c) */
boolean cache_file_tag_cache_contains(
	void const *address,
	long size)
{
	void const *tag_cache = physical_memory_get_tag_cache_base_address();
	unsigned long tag_cache_size = cache_file_tag_space();

	if (custom_edition_cache_tags_loaded())
	{
		tag_cache = halo_custom_edition_tag_cache();
		tag_cache_size = CUSTOM_EDITION_TAG_CACHE_BYTES;
	}

	return tag_cache && size > 0 && cache_file_region_contains(tag_cache, tag_cache_size, address, 1, size);
}

/* port: whether the tag header of the tags just read (tag_data_size bytes
at the tag cache's base) can be trusted, as everything after trusts it:
its tag table and vertex and index buffers lie in the tag data, its tags'
count fits a tag index's absolute index, and it names a scenario tag */
static boolean cache_file_tag_header_verify(
	struct cache_file_tag_header *tag_header,
	long tag_data_size,
	char const *scenario_name)
{
	char const *problem = NULL;

	if (tag_header->signature != CACHE_FILE_TAG_HEADER_SIGNATURE)
	{
		problem = "signature";
	}
	else if (tag_header->tag_count <= 0 || tag_header->tag_count > UNSIGNED_SHORT_MAX)
	{
		problem = "tag count";
	}
	else if (!cache_file_region_contains(
		tag_header,
		tag_data_size,
		tag_header->tag_instances,
		tag_header->tag_count,
		sizeof(struct cache_file_tag_instance)))
	{
		problem = "tag table";
	}
	else if (!cache_file_region_contains(
		tag_header,
		tag_data_size,
		tag_header->vertex_buffers,
		tag_header->vertex_buffer_count,
		CACHE_FILE_BUFFER_SIZE))
	{
		problem = "vertex buffers";
	}
	else if (!cache_file_region_contains(
		tag_header,
		tag_data_size,
		tag_header->index_buffers,
		tag_header->index_buffer_count,
		CACHE_FILE_BUFFER_SIZE))
	{
		problem = "index buffers";
	}
	else
	{
		long scenario_absolute_index = DATUM_INDEX_TO_ABSOLUTE_INDEX(tag_header->scenario_tag_index);
		long absolute_index;

		if (scenario_absolute_index >= tag_header->tag_count ||
			tag_header->tag_instances[scenario_absolute_index].tag_index != tag_header->scenario_tag_index ||
			tag_header->tag_instances[scenario_absolute_index].group_tag != SCENARIO_TAG)
		{
			problem = "scenario tag";
		}

		/* port: each tag's data lies in the tag cache, or there is none yet
		(a structure bsp's, set as it loads). Every tag_get goes by these.
		The port's own tags (menu_tags.c) are added after this, and may lie
		elsewhere */
		for (absolute_index = 0;
			!problem && absolute_index < tag_header->tag_count;
			absolute_index++)
		{
			void const *base_address = tag_header->tag_instances[absolute_index].base_address;

			/* port: a structure bsp's is the bsp's own, set as it loads (stock
			maps leave 0, which scenario_structure_bsp_load asserts; retail
			wrote over whatever was there). Old modding tools left other values
			(HM1's maps: a size or offset): it is cleared, as stock */
			if (tag_header->tag_instances[absolute_index].group_tag == STRUCTURE_BSP_TAG)
			{
				tag_header->tag_instances[absolute_index].base_address = NULL;
				continue;
			}
			if (base_address &&
				!cache_file_region_contains(tag_header, cache_file_tag_space(), base_address, 1, 1))
			{
				problem = "tag data address";
			}
		}
	}

	if (problem)
	{
		error_where(_error_silent, "the cache file '%s' is damaged: its tag header's %s is wrong", scenario_name, problem);

		return FALSE;
	}

	return TRUE;
}

/* port: whether the tag a structure bsp reference names is a structure bsp
of the map's */
static boolean cache_file_structure_bsp_tag_valid(
	struct scenario_structure_bsp_reference const *reference)
{
	long absolute_index = DATUM_INDEX_TO_ABSOLUTE_INDEX(reference->structure_bsp.index);

	return reference->structure_bsp.index != NONE &&
		absolute_index < global_tag_count &&
		global_tag_instances[absolute_index].tag_index == reference->structure_bsp.index &&
		global_tag_instances[absolute_index].group_tag == STRUCTURE_BSP_TAG;
}

/* port: whether a structure bsp reference (the scenario's) may be loaded:
its bytes lie in the map and fit the tag cache after the tag data, where
they are read to (rounded up to whole sectors, as the read is), and it
names a structure bsp tag */
static boolean cache_file_structure_bsp_reference_verify(
	struct scenario_structure_bsp_reference *reference)
{
	byte *tag_cache_base_address = physical_memory_get_tag_cache_base_address();
	long tag_data_size = cache_file_globals.header.tag_data_size;
	long read_size;

	if (reference->file_offset < 0 ||
		reference->file_size < (long)sizeof(struct cache_file_structure_bsp_header) ||
		reference->file_size > cache_file_tag_space() ||
		reference->file_offset > cache_file_globals.header.file_length - reference->file_size)
	{
		error_where(
			_error_silent,
			"a structure bsp is damaged: %08x bytes at %08x, in %08x bytes",
			reference->file_size,
			reference->file_offset,
			cache_file_globals.header.file_length);

		return FALSE;
	}

	read_size = (reference->file_size + CACHE_FILE_SECTOR_SIZE - 1) & ~(CACHE_FILE_SECTOR_SIZE - 1);
	if (!cache_file_region_contains(
		tag_cache_base_address + tag_data_size,
		cache_file_tag_space() - tag_data_size,
		reference->base_address,
		read_size,
		1))
	{
		error_where(
			_error_silent,
			"a structure bsp is damaged: its %08x bytes at %08x would load to %08lx, outside the tag cache",
			reference->file_size,
			reference->file_offset,
			(unsigned long)reference->base_address);

		return FALSE;
	}

	if (!cache_file_structure_bsp_tag_valid(reference))
	{
		error_where(
			_error_silent,
			"a structure bsp is damaged: %08x is not a structure bsp tag",
			reference->structure_bsp.index);

		return FALSE;
	}

	return TRUE;
}

/* ---------- public code */

char const *cache_files_map_directory(
	void)
{
	char const *map_directory;
	struct file_reference reference;
	long directory_index;

	switch (XGetLanguage())
	{
	case XC_LANGUAGE_GERMAN:
		map_directory = "d:\\maps_de\\";
		break;
	case XC_LANGUAGE_FRENCH:
		map_directory = "d:\\maps_fr\\";
		break;
	case XC_LANGUAGE_SPANISH:
		map_directory = "d:\\maps_es\\";
		break;
	case XC_LANGUAGE_ITALIAN:
		map_directory = "d:\\maps_it\\";
		break;
	default:
		map_directory = "d:\\maps\\";
		break;
	}

	if (!file_exists(file_reference_create_from_path(&reference, map_directory, TRUE)))
	{
		for (directory_index = 0; data_00316820[directory_index]; directory_index++)
		{
			if (file_exists(file_reference_create_from_path(
				&reference,
				data_00316820[directory_index],
				TRUE)))
			{
				map_directory = data_00316820[directory_index];
				break;
			}
		}

		match_vassert(
			"c:\\halo\\SOURCE\\cache\\cache_files.c",
			60,
			data_00316820[directory_index],
			"no valid map directory exists");
	}

	return map_directory;
}

void scenario_tags_unload(
	void)
{
	/* port: the high-res HUD forgets this map's bitmaps (port/linux/game/hud_hires_tags.c) */
	{
		extern void hud_hires_tags_unloaded(void);

		hud_hires_tags_unloaded();
	}
	sound_cache_close();
	texture_cache_close();
	/* port: the mods' tags go, after the sound and texture caches that held
	their sounds and bitmaps (port/linux/game/mods.c) */
	{
		extern void mods_tags_unloaded(void);

		mods_tags_unloaded();
	}
	/* port (v1.338): the tag space back to the tag cache's own: the texture cache's first pages its again */
	if (!cache_file_tag_space_set(TAG_CACHE_SIZE))
		error_where(_error_silent, "the tag space wasn't given back to the texture cache");
#if defined(HALO_XBOX_TARGET)
	/* oxbox (v1.265): the level triangles' room given back (it was the AI's idle memory) and a map that went over the
	cap remembered (source/structures/structure_render.c) */
	{
		extern void structure_level_triangles_map_closing(void);

		structure_level_triangles_map_closing();
	}
	/* oxbox (v1.319): and collision's copy of the objects' bounding spheres lets go of its own pages, if it took any
	(port/linux/game/object_bounds_cache.c) */
	{
		extern void object_bounds_cache_map_closing(void);

		object_bounds_cache_map_closing();
	}
#endif
	/* port: the menus' tags go, and the map's own table comes back
	(port/linux/game/menu_tags.c): after the texture cache, which writes to
	the bitmaps it has loaded as it closes, theirs among them */
	{
		extern void menu_tags_unloaded(void);

		menu_tags_unloaded();
	}
	cache_file_close();
	/* port: a Halo Custom Edition map has no Xbox vertex or index buffers
	(port/linux/game/custom_edition_cache.c) */
	if (custom_edition_cache_tags_loaded())
		custom_edition_cache_tags_unload();
	else
	{
#ifdef HALO_ANDROID
		struct cache_file_tag_header *tags = cache_file_globals.tag_header;

		xgpu_static_buffers_remove(tags->vertex_buffers, tags->vertex_buffer_count, CACHE_FILE_BUFFER_SIZE, 0);
		xgpu_static_buffers_remove(tags->index_buffers, tags->index_buffer_count, CACHE_FILE_BUFFER_SIZE, 1);
#endif
		tags_header_deregister_vertex_and_index_buffers(cache_file_globals.tag_header);
	}
	cache_file_globals.tags_loaded = FALSE;
	global_tag_instances = NULL;
	global_tag_count = 0;
	tag_loaded_forget();

	return;
}

/* port: the loaded tags' table, and its tags' count, for the menus' tags
(port/linux/game/menu_tags.c), which a copy with theirs added replaces */
void *cache_files_tag_instances(
	long *count)
{
	*count = cache_file_globals.tags_loaded ? global_tag_count : 0;
	return cache_file_globals.tags_loaded ? global_tag_instances : NULL;
}

void cache_files_set_tag_instances(
	void *instances,
	long count)
{
	global_tag_instances = instances;
	global_tag_count = count;
}

void tag_files_open(
	void)
{
	cache_files_initialize();

	return;
}

void tag_files_close(
	void)
{
	cache_files_dispose();

	return;
}

unsigned long cache_files_get_checksum(
	void)
{
	return cache_file_globals.header.checksum;
}

unsigned long tag_groups_checksum(
	void)
{
	match_assert(
		"c:\\halo\\SOURCE\\cache\\cache_files.c",
		327,
		cache_file_globals.tags_loaded);

	return cache_file_globals.tag_header->checksum;
}

#if defined(HALO_XBOX_TARGET)
/* oxbox (v1.185): tag_loaded's answers kept while the tags stay the same. The HUD's and the multiplayer score's
drawing look tags up by name every frame (slayer_engine_display_score, multiplayer_message_internal, ...), and each
lookup walks every tag (thousands, one cache miss each): ~2% of the processor in an online game on the console. An
answer is kept only for its exact group and name (the name copied: a caller's buffer may change), and all are
forgotten when tags load or unload, or the table's place or count changes (the menus add tags to a loaded map) */
enum { TAG_LOADED_KEPT = 32, TAG_LOADED_NAME = 64 };
static struct tag_loaded_kept
{
	long group_tag;
	long result;
	char name[TAG_LOADED_NAME];
} tag_loaded_kept[TAG_LOADED_KEPT];
static void const *tag_loaded_kept_instances;
static long tag_loaded_kept_count;

static void tag_loaded_forget(
	void)
{
	extern void tag_block_bad_sites_forget(void);
	short k;

	tag_block_bad_sites_forget();                     /* (v1.190: bad element sites said again a map) */

	for (k = 0; k < TAG_LOADED_KEPT; k++)
	{
		tag_loaded_kept[k].group_tag = 0;
		tag_loaded_kept[k].name[0] = 0;
	}
	tag_loaded_kept_instances = global_tag_instances;
	tag_loaded_kept_count = global_tag_count;
}
#endif

long tag_loaded(
	long group_tag,
	char const *name)
{
	/* port: a long, as the tags' count is (a short wrapped on a count past
	0x7FFF, and the walk never ended) */
	long absolute_index;
	long result = NONE;
#if defined(HALO_XBOX_TARGET)
	struct tag_loaded_kept *kept = NULL;
	unsigned long length = 0;
#endif

	/* port (v1.205): no name, no tag. A map's empty references have no name (NULL), and v1.185's kept answers read it
	before anything else (Precipice's vehicle HUD: a crash reading address 0) */
	if (!name)
		return NONE;
#if defined(HALO_XBOX_TARGET)
	if (cache_file_globals.tags_loaded && group_tag && name[0])
	{
		unsigned long hash = (unsigned long)group_tag * 2654435761u;

		while (name[length] && length < TAG_LOADED_NAME)
			hash = (hash ^ (unsigned char)name[length++]) * 16777619u;
		if (length < TAG_LOADED_NAME)
		{
			if (tag_loaded_kept_instances != global_tag_instances || tag_loaded_kept_count != global_tag_count)
				tag_loaded_forget();
			kept = &tag_loaded_kept[hash >> 27];
			if (kept->group_tag == group_tag && !strcmp(kept->name, name))
				return kept->result;
		}
	}
#endif

#if defined(OXBOX_CALL_COUNT)
	{
		extern void oxbox_count_call(int kind, unsigned long caller);

		oxbox_count_call(4, (unsigned long)__builtin_return_address(0));
	}
#endif
	if (cache_file_globals.tags_loaded)
	{
		match_assert(
			"c:\\halo\\SOURCE\\cache\\cache_files.c",
			346,
			global_tag_instances);

		for (absolute_index = 0;
			absolute_index < global_tag_count;
			absolute_index++)
		{
			if (group_tag == global_tag_instances[absolute_index].group_tag &&
				!_stricmp(name, global_tag_instances[absolute_index].name))
			{
				result = global_tag_instances[absolute_index].tag_index;
				break;
			}
		}
	}
#if defined(HALO_XBOX_TARGET)
	if (kept)
	{
		kept->group_tag = group_tag;
		kept->result = result;
		memcpy(kept->name, name, length + 1);
	}
#endif

	return result;
}

void cache_files_enable_writes(
	void)
{
	XPhysicalProtect((void *)0x803A6000, cache_file_tag_space(), PAGE_READWRITE);

	return;
}

void cache_files_disable_writes(
	void)
{
	XPhysicalProtect((void *)0x803A6000, cache_file_tag_space(), PAGE_READONLY);
	XPhysicalProtect(
		cache_file_globals.tag_header->vertex_buffers,
		cache_file_globals.tag_header->vertex_buffer_count * 12,
		PAGE_READWRITE);
	XPhysicalProtect(
		cache_file_globals.tag_header->index_buffers,
		cache_file_globals.tag_header->index_buffer_count * 12,
		PAGE_READWRITE);

	if (cache_file_globals.structure_bsp_header)
	{
		XPhysicalProtect(
			cache_file_globals.structure_bsp_header->vertex_buffers,
			cache_file_globals.structure_bsp_header->vertex_buffer_count * 12,
			PAGE_READWRITE);
		XPhysicalProtect(
			cache_file_globals.structure_bsp_header->index_buffers,
			cache_file_globals.structure_bsp_header->index_buffer_count * 12,
			PAGE_READWRITE);
	}

	return;
}

boolean tag_block_resize(
	struct tag_block *block,
	long count)
{
	error_where(_error_silent, "tag_block_resize() is not supported with a cache file active");

	return FALSE;
}

boolean tag_data_resize(
	struct tag_data *data,
	long size)
{
	error_where(_error_silent, "tag_data_resize() is not supported with a cache file active");

	return FALSE;
}

long tag_block_add_element(
	struct tag_block *block)
{
	error_where(_error_silent, "tag_block_add_element() is not supported with a cache file active");

	return NONE;
}

void tag_block_delete_element(
	struct tag_block *block,
	long element_index)
{
	error_where(_error_silent, "tag_block_delete_element() is not supported with a cache file active");

	return;
}

long tag_load(
	long group_tag,
	char const *name,
	unsigned long flags)
{
	error_where(_error_silent, "tag_load() is not supported with a cache file active");

	return NONE;
}

void tag_unload(
	long tag_index)
{
	error_where(_error_silent, "tag_unload() is not supported with a cache file active");

	return;
}

void tag_file_get_path(
	long group_tag,
	char const *name,
	char *path)
{
	error_where(_error_silent, "tag_file_get_path() is not supported with a cache file active");
	path[0] = 0;

	return;
}

void tag_reference_set(
	struct tag_reference *reference,
	unsigned long group_tag,
	char const *name)
{
	error_where(_error_silent, "tag_reference_set() is not supported with a cache file active");

	return;
}

void tag_iterator_new(
	struct tag_iterator *iterator,
	long group_tag)
{
	iterator->absolute_index = 0;
	iterator->group_tag = group_tag;

	return;
}

long tag_iterator_next(
	struct tag_iterator *iterator)
{
	long result = NONE;

	while (iterator->absolute_index < global_tag_count)
	{
		struct cache_file_tag_instance *tag_instance =
			&global_tag_instances[iterator->absolute_index++];

		if (tag_instance &&
			(iterator->group_tag == NONE ||
			iterator->group_tag == tag_instance->group_tag ||
			iterator->group_tag == tag_instance->parent_group_tags[0] ||
			iterator->group_tag == tag_instance->parent_group_tags[1]))
		{
			result = tag_instance->tag_index;
			break;
		}
	}

	return result;
}

/* port: the name the map loaded (or being loaded) was loaded by: its file's,
<file>@ce and the like for the families past the Xbox's */
char const *cache_file_loaded_map_name(
	void)
{
	return cache_file_loaded_name;
}

boolean cache_file_header_verify(
	struct cache_file_header *header,
	char const *scenario_name,
	boolean fatal)
{
	/* port: a Halo Custom Edition cache that reached this loader (Custom
	Edition maps are turned off, or its own loader refused it) is named and
	refused, not taken for an old version of this build's caches
	(port/linux/game/custom_edition_cache.c) */
	if (custom_edition_cache_refuse(header, header->build, scenario_name))
		return FALSE;
	if (header->header_signature != CACHE_FILE_HEADER_SIGNATURE ||
		header->footer_signature != CACHE_FILE_FOOTER_SIGNATURE ||
		header->file_length < 0 ||
		header->file_length > 0x11600000 ||
		/* port: its name ends within its field (csstrlen read on past it) */
		!memchr(header->name, 0, sizeof(header->name)))
	{
		if (fatal)
		{
			match_vassert(
				"c:\\halo\\SOURCE\\cache\\cache_files.c",
				544,
				FALSE,
				csprintf(temporary, "'%s' does not appear to be a cache file", scenario_name));
		}

		return FALSE;
	}

	/* port: a cache of another version (an MCC map, say) that is to be
	loaded is refused with its version named, not stopped on: the game goes
	back to its menus */
	if (header->version != 5)
	{
		if (fatal)
		{
			error(_error_silent, "'%.96s' is a version %ld cache: this build runs Xbox (5) and Custom Edition (609) caches",
				scenario_name, (long)header->version);
		}

		return FALSE;
	}

	/* port: the map holds at least its header, and its tag data lies in it
	and fits the tag cache, which it is read into whole (a size rounded up
	to whole sectors still fits, the cache being whole sectors). Checked
	without overflow: the offset and size are each checked first */
	/* (format 4 revision 2, reference version 4: the tag area is the map's last part and isn't stored, so only its start
	is in the map) */
	if (header->file_length < (long)sizeof(struct cache_file_header) ||
		header->tag_data_offset < 0 ||
		header->tag_data_size < 0 ||
		header->tag_data_size > physical_memory_get_tag_space_most() ||
		header->tag_data_offset > header->file_length - (((unsigned long const *)((byte const *)header + 0x700))[0] == 'shrd' &&
			((unsigned long const *)((byte const *)header + 0x700))[1] == 4 ? 0 : header->tag_data_size))
	{
		error_where(
			_error_silent,
			"the cache file '%s' is damaged: %08x bytes of tag data at %08x, in %08x bytes",
			scenario_name,
			header->tag_data_size,
			header->tag_data_offset,
			header->file_length);

		return FALSE;
	}

	return TRUE;
}

/* port: the builds of the released maps, by region. Any build here plays
multiplayer with the others; a map of another build may differ in what
machines send each other, so its players cannot open the multiplayer menu
(ui_widget.c, ui_widget_launch_widget). A PAL build's maps are played as the
NTSC maps are (port/linux/game/pal_tags.c) */
static struct
{
	char const *build;
	char const *region;
} const cache_file_builds[] =
{
	{ "01.01.14.2342", "PAL" },
	{ "01.10.12.2276", "NTSC" },
	{ "01.08.15.1749", "NTSC" },
};

/* the region of a build's maps ("PAL" or "NTSC") if it is listed above, else
NULL; build is a cache file header's (which need not end it) */
char const *cache_files_build_region(
	char const *build)
{
	short index;

	for (index = 0; index < NUMBEROF(cache_file_builds); index++)
	{
		if (!csstrncmp(build, cache_file_builds[index].build, sizeof(cache_file_globals.header.build)))
			return cache_file_builds[index].region;
	}

	return NULL;
}

/* the region of the loaded map's build if it plays multiplayer, else NULL;
build gets the build */
char const *cache_files_multiplayer_region(
	char build[0x20])
{
	csstrncpy(build, cache_file_globals.header.build, 0x20);
	build[0x1F] = 0;

	return cache_files_build_region(cache_file_globals.header.build);
}

/* whether the named map plays multiplayer with the others: FALSE only for
a map whose header is of a build not listed above (a map whose header cannot
be read is left to precaching, which tells of a missing map); build gets the
map's build, empty if unread. The multiplayer menus check the loaded map's
(ui.map's) build; this checks a multiplayer map's own, which may be of
another build: the object and damage messages name definitions by tag
index, which differs between builds */
boolean cache_files_map_plays_multiplayer(
	char const *map_name,
	char build[0x20])
{
	struct cache_file_header header;
	char path[256];
	HANDLE file;
	boolean result = TRUE;

	build[0] = 0;
	if (!map_name || !map_name[0])
		return TRUE;
	/* port: a Halo Custom Edition map (custom_maps\<name>) is converted for
	this build as it loads (port/linux/game/custom_edition_cache.c): its
	header's build is Halo PC's, not one to check */
	if (custom_edition_level_name(map_name))
		return TRUE;
	/* oxbox: a folder map plays whatever its header's build string (Halo Universal's "any build string": a ported
	map's is often not a retail build's); host and clients play the same file, matched by its size and checksum */
	if (map_name[0] == '+')
		return TRUE;
	/* oxbox: a folder map's file is in its folder (port/linux/game/hmp_maps.c, map_share_xbox.c) */
	if (!hmp_map_file_path(map_name, path, sizeof(path)))
	snprintf(path, sizeof(path), "%s%s.map", cache_files_map_directory(), tag_name_strip_path(map_name));
#ifdef HALO_XBOX_TARGET
	/* oxbox: shared (see cache_files_map_present) */
	file = CreateFileA(path, GENERIC_READ, 1 /* FILE_SHARE_READ */, NULL, OPEN_EXISTING, 0, NULL);
#else
	file = CreateFileA(path, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
#endif
	if (file != INVALID_HANDLE_VALUE)
	{
		unsigned long bytes_read;

		if (ReadFile(file, &header, sizeof(header), &bytes_read, NULL) &&
			bytes_read == sizeof(header) &&
			cache_file_header_verify(&header, path, FALSE))
		{
			csstrncpy(build, header.build, 0x20);
			build[0x1F] = 0;
			result = cache_files_build_region(header.build) != NULL;
		}
		CloseHandle(file);
	}

	return result;
}

/* tells the player that maps of a build (a cache file header's) do not play
multiplayer: map_name the map's, or NULL for the player's maps */
void cache_files_show_multiplayer_unavailable(
	char const *map_name,
	char const *build)
{
	void platform_log(char const *format, ...);
	void platform_show_message(char const *title, char const *message);
	char message[320];

	if (map_name)
	{
		platform_log("multiplayer is unavailable: the map %s is of build %s, which is not supported", map_name, build);
		snprintf(
			message,
			sizeof(message),
			"The map %s (build %s) isn't supported for multiplayer yet.\n\nAsk in the Discord to get it added.",
			tag_name_strip_path(map_name),
			build);
	}
	else
	{
		platform_log("multiplayer is unavailable: maps of build %s are not supported", build);
		snprintf(
			message,
			sizeof(message),
			"Your maps (build %s) aren't supported for multiplayer yet.\n\nAsk in the Discord to get them added.",
			build);
	}
	platform_show_message("Halo: multiplayer unavailable", message);

	return;
}

/* port: the version of the map a network game is on, which the host sends
in its game record (network_game_map's version, which the Xbox's left 0):
a Custom Edition map's hash's first 32 bits (port/linux/game/map_share.h),
which differ between versions of it, a client playing its file of that
version whatever its name. 0, which a client checks nothing for, for the
game's own maps, whose builds of other regions play together. */
unsigned long cache_files_map_version(
	char const *map_name)
{
	/* oxbox: a folder map's build (its size and Halo Map Porter's checksum: port/linux/game/hmp_share.c,
	map_share_xbox.c) */
	if (map_name && map_name[0] == '+')
		return hmp_share_map_version(map_name);
	return custom_edition_level_name(map_name) ? custom_edition_map_version(map_name) : 0;
}

#ifdef HALO_XBOX_TARGET
/* oxbox: the loaded map's name (its header's: a folder map's key), NULL when none is */
char const *cache_files_loaded_map_name(
	void)
{
	return cache_file_globals.tags_loaded ? cache_file_globals.header.name : NULL;
}
#endif

/* port: whether this machine has the map a network game is on (a client
joining it: network_client_manager.c); when not, tells the player which map
is missing and where to copy it, in the error the main menu shows next,
rather than the damaged disc error that precaching a map that is not there
gives (cache_files_give_time_to_precache).
A Halo Custom Edition map (custom_maps\<name>) is looked for in the Custom
Edition maps folders (port/linux/game/custom_edition_cache.c), and must be
the host's version (`version`, cache_files_map_version's on the host); any
other map in the game's own. One this machine lacks (or whose resource maps
it lacks) is asked of the host instead, if it may be (map sharing:
port/linux/game/map_share.c): it is taken as present, and downloaded before
it is precached. */
boolean cache_files_map_present(
	char const *map_name,
	unsigned long version)
{
	void platform_log(char const *format, ...);
	wchar_t error_text[512];
	char const *name = tag_name_strip_path(map_name);
	char message[512];
	short index;

	if (!map_name || !map_name[0])
		return TRUE;
	if (custom_edition_level_name(map_name))
	{
		if (custom_edition_cache_present(map_name, version, message, sizeof(message)) ||
			map_share_download_begin(map_name, version, message))
		{
			return TRUE;
		}
	}
	else
	{
		char path[256];
		HANDLE file;

		/* oxbox: a folder map of the host's build (cache_files_map_version), else asked of the host (map sharing:
		port/linux/game/hmp_share.c; the native builds play one they have of that build) */
		if (map_name[0] == '+')
		{
			if (hmp_maps_find(map_name) != NONE && (!version || hmp_share_map_version(map_name) == version))
				return TRUE;
#ifdef HALO_XBOX_TARGET
			if (map_share_download_begin(map_name, version, NULL))
				return TRUE;
#else
			snprintf(message, sizeof(message), hmp_maps_find(map_name) != NONE ?
				"Your copy of the host's map %.64s is another build of it." :
				"You don't have the host's map %.64s, a folder map (Halo 1 Unlimited's Xboxes download it).",
				map_name + 1);
			goto missing;
#endif
		}
		if (cache_files_precache_map_loaded(map_name))
			return TRUE;
		if (!hmp_map_file_path(map_name, path, sizeof(path)))
		snprintf(path, sizeof(path), "%s%s.map", cache_files_map_directory(), name);
#ifdef HALO_XBOX_TARGET
		/* oxbox: by its attributes, as the map may be open already (precaching opens it exclusively, and the
		Xbox, unlike the native ports' platform layer, enforces that) */
		if (GetFileAttributesA(path) != 0xFFFFFFFF)
			return TRUE;
		file = INVALID_HANDLE_VALUE;
#else
		file = CreateFileA(path, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
#endif
		if (file != INVALID_HANDLE_VALUE)
		{
			CloseHandle(file);
			return TRUE;
		}
		/* (a host of another version of this port, which names a Custom
		Edition map as the game's own maps are named) */
		if (custom_edition_map_file_present(name))
		{
			snprintf(message, sizeof(message),
				"The host's map %.64s is a Custom Edition map named for another version of this game.", name);
		}
		else
		{
			snprintf(message, sizeof(message), "You don't have the map %.64s.map. If you have it, copy it into maps.",
				name);
		}
	}
#ifndef HALO_XBOX_TARGET
missing:
#endif
	platform_log("map missing: %s", message);
	for (index = 0; message[index] && index < NUMBEROF(error_text) - 1; index++)
		error_text[index] = (wchar_t)(unsigned char)message[index];
	error_text[index] = 0;
	display_error_text_when_main_menu_loaded(error_text);

	return FALSE;
}

#ifdef HALO_XBOX_TARGET
/* oxbox: a folder map that couldn't be copied into the cache twice (damaged, incomplete, or gone): instead of the
damaged disc error, which ends the game for everyone in the lobby, this console says so in a dialog and doesn't
load it. The host chooses another map; a client leaves the lobby (its host's game couldn't start with it in) */
char cache_files_failed_map[64];

static void cache_files_map_failed(
	char const *map_name)
{
	extern struct network_game_client *global_network_game_client_get(void);
	extern struct network_game_server *global_network_game_server_get(void);
	extern void network_game_client_all_local_players_have_quit(void);
	static wchar_t text[256];
	char message[256];
	char const *name = map_name + 1;
	char const *slash;
	long index;
	boolean client = global_network_game_client_get() && !global_network_game_server_get();

	extern void hmp_maps_forget_good(char const *key);
	extern void hmp_maps_mark_failed(char const *key);

	if (cache_files_precache_in_progress())
		cache_files_precache_map_end();
	hmp_maps_forget_good(map_name);
	hmp_maps_mark_failed(map_name);
	strncpy(cache_files_failed_map, map_name, sizeof(cache_files_failed_map) - 1);
	cache_files_failed_map[sizeof(cache_files_failed_map) - 1] = 0;
	if ((slash = strrchr(name, '/')) != NULL)
		name = slash + 1;
	error(_error_silent, "map '%s' failed to load twice: %s", map_name,
		client ? "leaving the lobby" : "choose another map");
	snprintf(message, sizeof(message), client ?
		"The map %.40s\r\nfailed to load on this\r\nXbox: its file may be\r\ndamaged or incomplete.\r\nLeft the lobby." :
		"The map %.40s\r\nfailed to load: its file\r\nmay be damaged or\r\nincomplete. Choose\r\nanother map.", name);
	for (index = 0; message[index] && index < NUMBEROF(text) - 1; index++)
		text[index] = (wchar_t)(unsigned char)message[index];
	text[index] = 0;
	if (client)
	{
		network_game_client_all_local_players_have_quit();
		display_error_text_when_main_menu_loaded(text);
	}
	else
		display_error_text_deferred(text, NONE);
}
#endif

boolean cache_files_give_time_to_precache(
	char const *map_name)
{
	boolean result = FALSE;

	/* port: no map named yet is nothing to precache. A client joining over
	the internet asks for its multiplayer map (network_game_client_update_precache_status)
	before the host's settings name it: an empty name, which matched a cache
	file slot not yet used, and once all six hold maps (two campaign levels,
	the main menu and three multiplayer maps played) matched none, so was
	taken for a map missing from the disc (the damaged disc error) */
	if (!map_name || !map_name[0])
		return FALSE;
	/* port: a map being downloaded (port/linux/game/map_share.c) is not
	there yet: precached once it is */
	if (map_share_downloading(map_name))
		return FALSE;
#ifdef HALO_XBOX_TARGET
	/* oxbox: after a change in the maps folder through the console lab link's FTP (oxbox_sdk.c), a folder map is
	copied into the map cache afresh the first time it's asked for: a new version put there is what's played, never
	the cache's older copy. Nothing changes without such a change */
	{
		extern long oxbox_ftp_writes;
		extern boolean cache_files_forget_cached_map(char const *map_name);
		static char fresh_map[64];
		static long fresh_writes;

		if (oxbox_ftp_writes && map_name[0] == '+' &&
			(strncmp(fresh_map, map_name, sizeof(fresh_map) - 1) || fresh_writes != oxbox_ftp_writes))
		{
			boolean loaded = cache_files_precache_map_loaded(map_name);

			if (!loaded || !cache_files_precache_in_progress())
			{
				if (loaded && cache_files_forget_cached_map(map_name))
					error(_error_silent, "ftp: map '%s' copied into the map cache afresh", map_name);
				strncpy(fresh_map, map_name, sizeof(fresh_map) - 1);
				fresh_map[sizeof(fresh_map) - 1] = 0;
				fresh_writes = oxbox_ftp_writes;
			}
		}
	}
	/* oxbox: a client's folder map that isn't on this Xbox: nothing to precache. Map sharing asks the host for it once
	the host's settings name it (cache_files_map_present); until then, a lobby rejoined after a download was cut off
	(the main menu's map name still the host's) was precached at once, before the settings came, and failed:
	"failed to load", out of the lobby, the download never resumed (v1.81) */
	{
		extern struct network_game_client *global_network_game_client_get(void);
		extern struct network_game_server *global_network_game_server_get(void);

		if (map_name[0] == '+' && hmp_maps_find(map_name) == NONE && global_network_game_client_get() &&
			!global_network_game_server_get())
		{
			return FALSE;
		}
	}
	/* oxbox: a folder map that failed to load here (cache_files_map_failed): not tried again while it's the map
	asked for; another map asked for clears it */
	if (cache_files_failed_map[0])
	{
		if (!strcmp(cache_files_failed_map, map_name))
			return FALSE;
		cache_files_failed_map[0] = 0;
	}
#endif
	if (cache_files_precache_map_loaded(map_name))
	{
		result = TRUE;
#ifdef HALO_XBOX_TARGET
		/* oxbox: a folder map that loaded: known to load, so map sharing may send it (hmp_maps.c's map checks) */
		{
			extern void hmp_maps_mark_good(char const *key);
			static char marked[64];

			if (map_name[0] == '+' && strncmp(marked, map_name, sizeof(marked) - 1) != 0)
			{
				strncpy(marked, map_name, sizeof(marked) - 1);
				marked[sizeof(marked) - 1] = 0;
				hmp_maps_mark_good(map_name);
			}
		}
#endif
	}
	else
	{
		/* oxbox: a map that draws on a shared file not cached yet: that's precached first (docs/shared_maps.md) */
		char const *wanted_name = map_name;
#ifdef HALO_XBOX_TARGET
		char shared_key[32];
		extern boolean cache_files_shared_wanted(const char *map_name, char *key);

		if (cache_files_shared_wanted(map_name, shared_key))
			wanted_name = shared_key;
#endif
		if (cache_files_precache_in_progress() &&
			!cache_files_precache_is_copying_map(wanted_name))
		{
			cache_files_precache_map_end();
		}

		if (cache_files_precache_in_progress())
		{
			real progress;
			short status = cache_files_precache_map_status(&progress);

			if (status == 2)
			{
#ifdef HALO_XBOX_TARGET
				/* oxbox: a failed copy of a folder map (a read that failed, the copy cut off when a lobby closed
				under it) is tried again once from the start before the damaged disc error, which ends the game;
				the log says which map */
				static char retried[64];

				error(_error_silent, "precaching map '%s' failed", map_name);
				if (map_name[0] == '+' && strncmp(retried, map_name, sizeof(retried) - 1) != 0)
				{
					strncpy(retried, map_name, sizeof(retried) - 1);
					retried[sizeof(retried) - 1] = 0;
					cache_files_precache_map_end();
					error(_error_silent, "trying map '%s' again", map_name);
					return FALSE;
				}
				retried[0] = 0;
				if (map_name[0] == '+')
				{
					cache_files_map_failed(map_name);
					return FALSE;
				}
#endif
				display_error_damaged_media();
			}
			else if (status == 1)
				cache_files_precache_map_end();
		}
		else
		{
			cache_files_precache_set_priority(0);
			if (!cache_files_precache_map_begin(wanted_name, FALSE))
			{
#ifdef HALO_XBOX_TARGET
				/* oxbox: a folder map that couldn't be started (deleted, renamed, not a map, too big for a cache
				file): the dialog, not the damaged disc error (v1.44: a lobby still on a map deleted from the map
				list ended the game) */
				if (map_name[0] == '+')
				{
					cache_files_map_failed(map_name);
					return FALSE;
				}
#endif
				display_error_damaged_media();
			}
		}
	}

	return result;
}

/* port (v1.338): as much tag space as the loaded map's structure bsps' places want, up to the end of the highest: past
the tag cache's own only where it can be had, else the bsp is refused as it loads */
static void cache_file_tag_space_for_bsps(
	struct scenario *scenario)
{
	byte *tag_cache = physical_memory_get_tag_cache_base_address();
	long most = cache_file_tag_space(), index;

	for (index = 0; index < scenario->structure_bsp_references.count; index++)
	{
		struct scenario_structure_bsp_reference *reference = TAG_BLOCK_GET_ELEMENT(
			&scenario->structure_bsp_references, index, struct scenario_structure_bsp_reference);
		long bsp_end = (long)((byte *)reference->base_address - tag_cache) + reference->file_size;

		if (bsp_end > most && bsp_end <= TAG_SPACE_MOST)
			most = bsp_end;
	}
	if (most > cache_file_tag_space() && !cache_file_tag_space_set(most))   /* (whole pages: past any sector) */
		error_where(_error_silent, "the structure bsps want %ld KB of tag space: this console has less", most / 1024);
}

#if defined(HALO_XBOX_TARGET)
/* oxbox: the tag cache holds a map's tag data at its start and its structure bsps at its end, each where the map
says (stock multiplayer maps: about 7 MB and 1 MB of 22 MB). What lies between them is free while the map is
loaded: lent to the texture cache, in whole pages of its (texture_cache_lend), until the map closes. A bsp is
read to its own place and only there; the ones of a level that has several all lie above the lowest. */
static void cache_file_lend_free_tag_memory(
	char const *level_name)
{
	byte *tag_cache = physical_memory_get_tag_cache_base_address();
	byte *start = tag_cache + ((cache_file_globals.header.tag_data_size + 0x3FFF) & ~0x3FFF);
	byte *end = tag_cache + cache_file_tag_space();
	struct cache_file_tag_header *tag_header = cache_file_globals.tag_header;
	struct scenario *scenario;
	long index;
	void *idle = NULL;
	long idle_size = 0;
	extern void network_damage_check_memory(void **idle, long *idle_size);

	extern void object_bounds_cache_memory(void **idle, long *idle_size);

	/* (the host's damage checks get none of it unless they're given it below: port/linux/game/network_damage.c) */
	network_damage_check_memory(NULL, NULL);
	/* (nor collision's copy of the objects' bounding spheres: port/linux/game/object_bounds_cache.c) */
	object_bounds_cache_memory(NULL, NULL);
#if defined(OXBOX_CROSSPLAY)
	{
		extern void hmp_links_memory(void **idle, long *idle_size);

		/* (nor a linked game's tables: port/linux/game/hmp_links.c) */
		hmp_links_memory(NULL, NULL);
	}
#endif
	if (!tag_header || tag_header->scenario_tag_index == NONE)
		return;
	scenario = tag_get(SCENARIO_TAG, tag_header->scenario_tag_index);
	if (!scenario)
		return;
	/* (v1.338: first, as much tag space as the structure bsps' places want) */
	cache_file_tag_space_for_bsps(scenario);
	end = tag_cache + cache_file_tag_space();
	/* (and the game state's the AI's pools leave on a map that doesn't need their room: saved games/game_state.c) */
	{
		extern void game_state_ai_pools_lay_out(struct scenario const *scenario, void **idle, long *idle_size);

		game_state_ai_pools_lay_out(scenario, &idle, &idle_size);
		/* (a network game's host takes the start of it for its damage checks) */
		network_damage_check_memory(&idle, &idle_size);
		/* (and every game, 40 KB of it for collision's copy of the objects' bounding spheres, v1.214, and 20 KB for its
		kept lists of the clusters' objects, v1.322; with no room, its own pages, v1.319) */
		object_bounds_cache_memory(&idle, &idle_size);
#if defined(OXBOX_CROSSPLAY)
		/* (a client in someone else's PC game on a linked map, for its tag tables: port/linux/game/hmp_links.c) */
		{
			extern void hmp_links_memory(void **idle, long *idle_size);

			hmp_links_memory(&idle, &idle_size);
		}
#endif
		/* (and a map whose views want more than 16,384 level triangles, 288 KB for room for 32,768, v1.265:
		source/structures/structure_render.c) */
		{
			extern void structure_level_triangles_memory(char const *level_name, void const *map_header,
				long map_header_size, void **idle, long *idle_size);

			structure_level_triangles_memory(level_name, &cache_file_globals.header,
				(long)sizeof(cache_file_globals.header), &idle, &idle_size);
		}
		if (idle_size < 0x10000)
			idle = NULL, idle_size = 0;
	}
	for (index = 0; index < scenario->structure_bsp_references.count; index++)
	{
		struct scenario_structure_bsp_reference *reference = TAG_BLOCK_GET_ELEMENT(
			&scenario->structure_bsp_references,
			index,
			struct scenario_structure_bsp_reference);
		byte *bsp = (byte *)reference->base_address;

		/* (one that would load over the tag data, or outside the cache, is refused when it loads: none of the tag
		cache is lent) */
		if (bsp < start || bsp >= tag_cache + cache_file_tag_space())
		{
			if (idle)
				texture_cache_lend(NULL, 0, idle, idle_size);
			return;
		}
		if (bsp < end)
			end = bsp;
	}
	end = (byte *)((unsigned long)end & ~0x3FFFUL);
	if (end - start >= 0x100000)
		texture_cache_lend(start, (long)(end - start), idle, idle_size);
	else if (idle)
		texture_cache_lend(NULL, 0, idle, idle_size);
}
#endif

long scenario_tags_load(
	char const *scenario_name)
{
	long result;
	char const *stripped_scenario_name;
	void *tag_cache_base_address;
	boolean read_complete;

	stripped_scenario_name = tag_name_strip_path(scenario_name);
	result = NONE;
	/* port: the map being loaded, by its name (cache_file_loaded_map_name) */
	csstrncpy(cache_file_loaded_name, stripped_scenario_name, sizeof(cache_file_loaded_name) - 1);
	cache_file_loaded_name[sizeof(cache_file_loaded_name) - 1] = 0;
	texture_cache_open();
	sound_cache_open();
	/* port: a Halo Custom Edition map (custom_maps\<name>) is read in place
	into a tag cache of its own, converted for this build and checked as its
	own maps are (port/linux/game/custom_edition_cache.c). It has no Xbox
	vertex or index buffers. It is never the game's own map of that file
	name: a Custom Edition map that cannot load is not played at all. */
	if (custom_edition_level_name(scenario_name))
	{
		/* port: a protected map's structure bsp names the groups of tags
		whose own are scrambled (port/linux/game/tag_validate.c) */
		custom_edition_structure_bsp_proc_set(tag_validate_custom_edition_note_structure_bsp);
		cache_file_globals.tag_header = custom_edition_cache_tags_load(
			stripped_scenario_name,
			&cache_file_globals.header);
		if (cache_file_globals.tag_header)
		{
			global_tag_instances = cache_file_globals.tag_header->tag_instances;
			global_tag_count = cache_file_globals.tag_header->tag_count;
			cache_file_globals.tags_loaded = TRUE;
			tag_loaded_forget();
			/* (the menus' tags, as for this build's maps below) */
			{
				extern void menu_tags_loaded(char const *map_name);

				menu_tags_loaded(cache_file_globals.header.name);
				OXBOX_PERF_LOAD(_oxbox_perf_load_menus)
			}
			/* port: register CE HUD bitmaps before mods replace their tags
			(port/linux/game/hud_hires_tags.c), as for Xbox maps below. */
			{
				extern void hud_hires_tags_loaded(long scenario_index);

				hud_hires_tags_loaded(cache_file_globals.tag_header->scenario_tag_index);
			}
			/* (and the mods' tags, as below) */
			{
				extern void mods_tags_loaded(char const *map_name);

				mods_tags_loaded(stripped_scenario_name);
			}
			result = cache_file_globals.tag_header->scenario_tag_index;
		}

		return result;
	}
	if (cache_file_open(stripped_scenario_name, &cache_file_globals.header))
	{
		/* port: format 4 (docs/shared_maps.md): a map whose tag data has a recipe (its shared reference version 3); in
		revision 2 (version 4) the tag area isn't in the map at all, the recipe writes every word of it */
		unsigned long const *reference = (unsigned long const *)((byte const *)&cache_file_globals.header + 0x700);
		boolean recipe = reference[0] == 'shrd' && (reference[1] == 3 || reference[1] == 4) && reference[0x6C / 4];
		boolean stored = !recipe || reference[1] == 3;

		tag_cache_base_address = physical_memory_get_tag_cache_base_address();
		if (cache_file_header_verify(&cache_file_globals.header, scenario_name, TRUE))
		{
			/* port: tags that end the file (within its last sector) are read to its end. Old modding tools wrote a
			tag data size a little short of their last tags (Halo 1 Maps Collection's maps: 2 to ~400 bytes), and
			those bytes were never read (retail's were whatever the memory held) */
			{
				long rest = cache_file_globals.header.file_length -
					(cache_file_globals.header.tag_data_offset + cache_file_globals.header.tag_data_size);

				if (rest > 0 && rest < 0x800 && !recipe)
				{
					cache_file_globals.header.tag_data_size += rest;
					if (cache_file_globals.header.tag_data_size > physical_memory_get_tag_space_most())
						cache_file_globals.header.tag_data_size = physical_memory_get_tag_space_most();
				}
			}
			/* (v1.338: the tag space the tag data wants, with the rebuild's scratch at its top for a recipe: more than the
			tag cache's own only on a console that can give it; the bsps may want more, once their places are known) */
			if (!cache_file_tag_space_set(cache_file_globals.header.tag_data_size + (recipe ? 0x10000 : 0)))
			{
				error_where(_error_silent, "the cache file '%s' needs %ld KB of tag space: this console has %ld KB", scenario_name,
					(long)((cache_file_globals.header.tag_data_size + (recipe ? 0x10000 : 0)) / 1024),
					physical_memory_get_tag_space_most() / 1024);
				cache_file_close();

				return NONE;
			}
			/* (a version 4 map's recipe writes every word: no fill to look for) */
			if (stored)
				csmemset(tag_cache_base_address, 0xCD, cache_file_tag_space());
			if (stored)
				cache_file_read(
					NONE,
					cache_file_globals.header.tag_data_offset,
					cache_file_globals.header.tag_data_size,
					tag_cache_base_address,
					&read_complete,
					TRUE);
			else
				read_complete = TRUE;
			while (!read_complete)
			{
				SwitchToThread();
			}

			/* port: tags that did not all read, or whose header cannot be
			trusted, are not loaded: the map is refused, as one whose header
			is wrong is, and closed for the next to open */
			if (read_complete != TRUE)
			{
				error_where(_error_silent, "the cache file '%s' could not be read", scenario_name);
				cache_file_close();

				return NONE;
			}
			OXBOX_PERF_LOAD(_oxbox_perf_load_tags_read)
			/* port: format 4: the words the recipe names written over the zeros the map holds there, from the stock
			tag pool (stocktags.shared), before anything reads the tags (cache_files_windows.c) */
			if (recipe)
			{
				/* ((v1.235) every build: a dedicated server too) */
				extern boolean cache_file_tags_rebuild(struct cache_file_header const *header, char const *scenario_name,
					byte *tags, long tag_size);

				if (!cache_file_tags_rebuild(&cache_file_globals.header, scenario_name, tag_cache_base_address,
					cache_file_globals.header.tag_data_size))
				{
					error_where(_error_silent, "the cache file '%s''s tag data couldn't be rebuilt from the stock tag pool",
						scenario_name);
					cache_file_close();

					return NONE;
				}
				OXBOX_PERF_LOAD(_oxbox_perf_load_tags_rebuilt)
			}
			if (!cache_file_tag_header_verify(
				tag_cache_base_address,
				cache_file_globals.header.tag_data_size,
				scenario_name))
			{
				cache_file_close();

				return NONE;
			}
			/* port: and every tag checked against its group's schema before
			anything reads it (port/linux/game/tag_validate.c): a map whose
			tags' pointers cannot be trusted is refused; what can be
			corrected is */
			if (!tag_validate_tags(
				tag_cache_base_address,
				cache_file_globals.header.tag_data_size,
				cache_file_globals.header.file_length,
				scenario_name))
			{
				cache_file_close();

				return NONE;
			}
			OXBOX_PERF_LOAD(_oxbox_perf_load_tags_validated)

			cache_file_globals.tag_header = tag_cache_base_address;
			match_vassert(
				"c:\\halo\\SOURCE\\cache\\cache_files.c",
				0x94,
				cache_file_globals.tag_header->signature == CACHE_FILE_TAG_HEADER_SIGNATURE,
				csprintf(
					temporary,
					"signature is '%c%c%c%c', should be '%c%c%c%c'",
					((char *)&cache_file_globals.tag_header->signature)[3],
					((char *)&cache_file_globals.tag_header->signature)[2],
					((char *)&cache_file_globals.tag_header->signature)[1],
					((char *)&cache_file_globals.tag_header->signature)[0],
					't',
					'a',
					'g',
					's'));
			global_tag_instances = cache_file_globals.tag_header->tag_instances;
			global_tag_count = cache_file_globals.tag_header->tag_count;
			tags_header_register_vertex_and_index_buffers(cache_file_globals.tag_header);
#ifdef HALO_ANDROID
			/* port: (an Xbox map's model vertices and indices, in its tags
			from the first buffer to their end) */
			{
				struct cache_file_tag_header *tags = cache_file_globals.tag_header;
				const void *end = (const byte *)tag_cache_base_address + cache_file_globals.header.tag_data_size;

				xgpu_static_buffers_add(tags->vertex_buffers, tags->vertex_buffer_count, CACHE_FILE_BUFFER_SIZE, 0, end);
				xgpu_static_buffers_add(tags->index_buffers, tags->index_buffer_count, CACHE_FILE_BUFFER_SIZE, 1, end);
			}
#endif
			cache_file_globals.tags_loaded = TRUE;
			tag_loaded_forget();
			/* port: a PAL map played as the NTSC maps are (port/linux/game/pal_tags.c) */
			{
				extern void pal_tags_loaded(char const *build);

				pal_tags_loaded(cache_file_globals.header.build);
			}
			/* port: the powerups' render spheres, grown to hold their meshes
			(port/linux/game/powerup_render_bounds.c) */
			{
				extern void powerup_render_bounds_tags_loaded(void);

				powerup_render_bounds_tags_loaded();
			}
			/* port: the menus' tags, added to the map's (port/linux/game/menu_tags.c) */
			{
				extern void menu_tags_loaded(char const *map_name);

				menu_tags_loaded(cache_file_globals.header.name);
				OXBOX_PERF_LOAD(_oxbox_perf_load_menus)
			}
			/* port: the bitmaps the high-res HUD stands for (port/linux/game/hud_hires_tags.c) */
			{
				extern void hud_hires_tags_loaded(long scenario_index);

				hud_hires_tags_loaded(cache_file_globals.tag_header->scenario_tag_index);
			}
			/* port: the mods' sounds, bitmaps, text and models played over
			the map's, last, over the menus' tags too, and with the high-res
			HUD standing for the map's bitmaps, not a mod's (the main menu's
			Mods: port/linux/game/mods.c) */
			{
				extern void mods_tags_loaded(char const *map_name);

				mods_tags_loaded(stripped_scenario_name);
			}
#if defined(HALO_XBOX_TARGET)
			/* oxbox: the tag cache's memory this map leaves free lent to the texture cache (not the menus'); its bsps'
			tag space first (v1.338) */
			if (_stricmp(cache_file_globals.header.name, "ui"))
				cache_file_lend_free_tag_memory(scenario_name);
#else
			/* port (v1.338): the tag space its structure bsps want */
			if (cache_file_globals.tag_header->scenario_tag_index != NONE)
				cache_file_tag_space_for_bsps(tag_get(SCENARIO_TAG, cache_file_globals.tag_header->scenario_tag_index));
#endif
			OXBOX_PERF_LOAD(_oxbox_perf_load_tags_checked)
			result = cache_file_globals.tag_header->scenario_tag_index;
		}
		/* port: a map refused is closed for the next to open */
		else
		{
			cache_file_close();
		}
	}

	return result;
}

boolean scenario_structure_bsp_load(
	struct scenario_structure_bsp_reference *reference)
{
	struct cache_file_tag_instance *tag_instance;
	byte *tag_cache_base_address;
	/* port: the bsp's header, once read and checked */
	struct cache_file_structure_bsp_header *structure_bsp_header;

	/* port: the tag data's size was checked as the map loaded
	(cache_file_header_verify); the bsp's reference is the map's, and is
	checked before anything is read where it says (a Custom Edition map's
	by its own loader: its bsps load to the top of its own tag cache) */
	if (custom_edition_cache_tags_loaded())
	{
		if (!custom_edition_structure_bsp_reference_valid(reference))
			return FALSE;
		if (!cache_file_structure_bsp_tag_valid(reference))
		{
			error_where(_error_silent, "a structure bsp is damaged: %08x is not a structure bsp tag",
				reference->structure_bsp.index);
			return FALSE;
		}
	}
	else if (cache_file_globals.header.tag_data_size < 0 ||
		cache_file_globals.header.tag_data_size > cache_file_tag_space() ||
		!cache_file_structure_bsp_reference_verify(reference))
	{
		return FALSE;
	}

	tag_cache_base_address = physical_memory_get_tag_cache_base_address();
	if (!custom_edition_cache_tags_loaded())
	{
		byte *fill = tag_cache_base_address + cache_file_globals.header.tag_data_size;

#if defined(HALO_XBOX_TARGET)
		/* oxbox: not the memory lent to the texture cache: its textures are there */
		{
			byte *lent_end = texture_cache_lent_end();

			if (lent_end && lent_end > fill)
				fill = lent_end;
		}
#endif
		csmemset(
			fill,
			0xCD,
			tag_cache_base_address + cache_file_tag_space() - fill);
	}
	{
		boolean read_complete;

		cache_file_read(
			NONE,
			reference->file_offset,
			reference->file_size,
			reference->base_address,
			&read_complete,
			TRUE);
		while (!read_complete)
		{
			SwitchToThread();
			if (system_milliseconds() - sound_render_time() > 33)
			{
				sound_idle();
			}
		}

		/* port: a bsp that did not all read, or whose header's pointers
		leave what was read, is not loaded */
		structure_bsp_header = reference->base_address;
		if (read_complete != TRUE ||
			structure_bsp_header->signature != CACHE_FILE_STRUCTURE_BSP_HEADER_SIGNATURE ||
			!cache_file_region_contains(
				reference->base_address,
				reference->file_size,
				structure_bsp_header->base_address,
				1,
				1) ||
			!cache_file_region_contains(
				reference->base_address,
				reference->file_size,
				structure_bsp_header->vertex_buffers,
				structure_bsp_header->vertex_buffer_count,
				CACHE_FILE_BUFFER_SIZE) ||
			!cache_file_region_contains(
				reference->base_address,
				reference->file_size,
				structure_bsp_header->index_buffers,
				structure_bsp_header->index_buffer_count,
				CACHE_FILE_BUFFER_SIZE))
		{
			error_where(
				_error_silent,
				"a structure bsp is damaged: its %08x bytes at %08x %s",
				reference->file_size,
				reference->file_offset,
				read_complete != TRUE ? "could not be read" : "have a wrong header");

			return FALSE;
		}
	}

	/* port: and checked against its schema, as the map's tags were
	(port/linux/game/tag_validate.c; a Custom Edition map's too) */
	if (!tag_validate_structure_bsp(
		reference->structure_bsp.index,
		reference->base_address,
		reference->file_size))
	{
		return FALSE;
	}
	/* port: a Halo Custom Edition bsp has no Xbox vertex buffers: its
	materials' vertices, as checked, are compressed and given buffers
	(port/linux/game/custom_edition_geometry.c) */
	if (custom_edition_cache_tags_loaded() && !custom_edition_structure_bsp_load(structure_bsp_header->base_address))
		return FALSE;

	cache_file_globals.structure_bsp_header = structure_bsp_header;
	match_assert(
		"c:\\halo\\SOURCE\\cache\\cache_files.c",
		0xE0,
		cache_file_globals.structure_bsp_header->signature==CACHE_FILE_STRUCTURE_BSP_HEADER_SIGNATURE);
	structure_bsp_header_register_vertex_buffers(cache_file_globals.structure_bsp_header);
#ifdef HALO_ANDROID
	/* port: (an Xbox bsp's vertices and lightmap vertices, from the first
	buffer to the bsp's end, and the indices its surfaces draw: a Custom
	Edition bsp's too, whose vertices custom_edition_geometry.c gave buffers) */
	{
		const void *end = (const byte *)reference->base_address + reference->file_size;

		xgpu_static_buffers_add(structure_bsp_header->vertex_buffers, structure_bsp_header->vertex_buffer_count,
			CACHE_FILE_BUFFER_SIZE, 0, end);
		xgpu_static_buffers_add(structure_bsp_header->index_buffers, structure_bsp_header->index_buffer_count,
			CACHE_FILE_BUFFER_SIZE, 0, end);
		xgpu_static_range_add(reference->base_address, (unsigned long)reference->file_size, 1);
	}
#endif
	tag_instance = cache_get_tag_instance(reference->structure_bsp.index);
	match_assert(
		"c:\\halo\\SOURCE\\cache\\cache_files.c",
		0xEA,
		!tag_instance->base_address);
	match_assert(
		"c:\\halo\\SOURCE\\cache\\cache_files.c",
		0xEB,
		tag_instance->group_tag==STRUCTURE_BSP_TAG);
	tag_instance->base_address = cache_file_globals.structure_bsp_header->base_address;

	return TRUE;
}

void scenario_structure_bsp_unload(
	struct scenario_structure_bsp_reference *reference)
{
	struct cache_file_tag_instance *tag_instance;

#ifdef HALO_ANDROID
	{
		struct cache_file_structure_bsp_header *bsp = cache_file_globals.structure_bsp_header;

		xgpu_static_buffers_remove(bsp->vertex_buffers, bsp->vertex_buffer_count, CACHE_FILE_BUFFER_SIZE, 0);
		xgpu_static_buffers_remove(bsp->index_buffers, bsp->index_buffer_count, CACHE_FILE_BUFFER_SIZE, 0);
		xgpu_static_range_remove(reference->base_address, 1);
	}
#endif
	structure_bsp_header_deregister_vertex_buffers(cache_file_globals.structure_bsp_header);
	/* port: the buffers a Halo Custom Edition bsp was given
	(port/linux/game/custom_edition_geometry.c) */
	if (custom_edition_cache_tags_loaded())
		custom_edition_structure_bsp_unload();
	tag_instance = cache_get_tag_instance(reference->structure_bsp.index);
	match_assert(
		"c:\\halo\\SOURCE\\cache\\cache_files.c",
		256,
		tag_instance->base_address);
	match_assert(
		"c:\\halo\\SOURCE\\cache\\cache_files.c",
		257,
		tag_instance->group_tag==STRUCTURE_BSP_TAG);
	tag_instance->base_address = NULL;
	cache_file_globals.structure_bsp_header = NULL;

	return;
}

#if defined(HALO_XBOX_TARGET) && !defined(OXBOX_NO_FAST_LOOKUPS)
static __attribute__((noinline)) void *tag_get_checked(
	long group_tag,
	long tag_index);

/* oxbox (v1.137): a loaded tag of the group asked for, its data, without the checks' stack frame (tag_get is called
thousands of times a tick); anything else as before (tag_get_checked: its checks, its messages, the empty tag) */
void *tag_get(
	long group_tag,
	long tag_index)
{
	short absolute_index = (short)tag_index;

#if defined(OXBOX_CALL_COUNT)
	{
		extern void oxbox_count_call(int kind, unsigned long caller);

		oxbox_count_call(3, (unsigned long)__builtin_return_address(0));
	}
#endif
	if (cache_file_globals.tags_loaded && global_tag_instances && absolute_index >= 0 &&
		absolute_index < global_tag_count)
	{
		struct cache_file_tag_instance *tag_instance = &global_tag_instances[absolute_index];

		if ((!(tag_index & 0xFFFF0000) || tag_instance->tag_index == tag_index) && tag_instance->base_address &&
			(tag_instance->group_tag == group_tag || tag_instance->parent_group_tags[0] == group_tag ||
				tag_instance->parent_group_tags[1] == group_tag))
			return tag_instance->base_address;
	}
	return tag_get_checked(group_tag, tag_index);
}

static void *tag_get_checked(
#else
void *tag_get(
#endif
	long group_tag,
	long tag_index)
{
	char expected_group[16];
	char returned_group[16];

	struct cache_file_tag_instance *tag_instance = cache_get_tag_instance(tag_index);
	match_vassert(
		"c:\\halo\\SOURCE\\cache\\cache_files.c",
		298,
		tag_instance->group_tag == group_tag ||
		tag_instance->parent_group_tags[0] == group_tag ||
		tag_instance->parent_group_tags[1] == group_tag,
		csprintf(
			temporary,
			"expected tag group '%s' but got '%s' for %08x",
			tag_to_string(group_tag, expected_group),
			tag_to_string(tag_instance->group_tag, returned_group),
			tag_index)
	);
	match_vassert(
		"c:\\halo\\SOURCE\\cache\\cache_files.c",
		302,
		tag_instance->base_address,
		csprintf(temporary, "can't get() a tag with a base address!")
	);
	/* port: a tag of another group (one a map's data named, which nothing
	checked) is not read as this one: the empty tag's data is given, as
	for an index that is not a tag; nor is a tag with no data (a structure
	bsp not loaded) */
	if ((tag_instance->group_tag != group_tag &&
			tag_instance->parent_group_tags[0] != group_tag &&
			tag_instance->parent_group_tags[1] != group_tag) ||
		!tag_instance->base_address)
	{
		return cache_empty_tag_instance(tag_index)->base_address;
	}
	
	return tag_instance->base_address;
}

/* whether the index is a loaded tag of the group (or a group it inherits
from): the distributed netcode names tags another machine sent
(port/linux/game/network_damage.c), which tag_get would only assert on */
boolean tag_index_is_group(
	long tag_index,
	long group_tag)
{
	short absolute_index = (short)tag_index;
	struct cache_file_tag_instance *tag_instance;

	if (tag_index == NONE || !cache_file_globals.tags_loaded || !global_tag_instances ||
		absolute_index < 0 || absolute_index >= global_tag_count)
	{
		return FALSE;
	}
	tag_instance = &global_tag_instances[absolute_index];
	return tag_instance->tag_index == tag_index && tag_instance->base_address &&
		(tag_instance->group_tag == group_tag || tag_instance->parent_group_tags[0] == group_tag ||
			tag_instance->parent_group_tags[1] == group_tag);
}

char *tag_get_name(
	long tag_index)
{
	return cache_get_tag_instance(tag_index)->name;
}

/* port: the loaded map's tag's name, NULL when the ID is none of its tags (no assert: port/linux/game/hmp_links.c
checks a link's tags against the map) */
char const *cache_file_tag_name_if_any(
	long tag_index)
{
	long absolute_index = tag_index & 0xFFFF;

	if (!cache_file_globals.tags_loaded || !global_tag_instances || tag_index == NONE ||
		absolute_index >= global_tag_count || global_tag_instances[absolute_index].tag_index != tag_index)
	{
		return NULL;
	}
	return global_tag_instances[absolute_index].name;
}

unsigned long tag_get_group_tag(
	long tag_index)
{
	return cache_get_tag_instance(tag_index)->group_tag;
}
