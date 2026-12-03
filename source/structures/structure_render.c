/*
STRUCTURE_RENDER.C

symbols in this file:
00184D30 0050:
	_structure_render_set_fog_offset (0000)
00184D80 0020:
	_compare_surface_indices (0000)
00184DA0 0100:
	_structure_render_dynamic_triangles_from_bitvector (0000)
00184EA0 0080:
	_structure_render_dynamic_triangles_from_indices (0000)
00184F20 00c0:
	_structure_render_build_dynamic_triangles (0000)
00184FE0 0260:
	_structure_render_pass (0000)
00185240 0120:
	_structure_render_preprocess (0000)
00185360 00b0:
	_structure_render_lightmaps (0000)
00185410 0080:
	_structure_render_diffuse_texture (0000)
00185490 0070:
	_structure_render_specular_lightmaps (0000)
00185500 0050:
	_structure_render_reflection_lightmap_masks (0000)
00185550 0040:
	_structure_render_reflection_mirrors (0000)
00185590 0080:
	_structure_render_reflections (0000)
00185610 0080:
	_structure_render_transparent_geometry (0000)
00185690 0080:
	_structure_render_fog (0000)
00185710 0070:
	_structure_render_fog_screen (0000)
00185780 0130:
	_structure_render_specular_light (0000)
001858B0 0130:
	_structure_render_diffuse_light (0000)
001859E0 0100:
	_structure_render_shadow (0000)
002A17E8 001e:
	??_C@_0BO@IFCJOOII@render_structure_shadows_draw?$AA@ (0000)
002A1808 0019:
	??_C@_0BJ@LHNNMHCN@render_structure_shadows?$AA@ (0000)
002A1824 0025:
	??_C@_0CF@BNBKIEIJ@render_structure_diffuse_lights_@ (0000)
002A184C 0020:
	??_C@_0CA@HHIKFCNA@render_structure_diffuse_lights?$AA@ (0000)
002A186C 0026:
	??_C@_0CG@DKGBAEP@render_structure_specular_lights@ (0000)
002A1894 0021:
	??_C@_0CB@HDMNCMAJ@render_structure_specular_lights@ (0000)
002A18B8 0015:
	??_C@_0BF@FGONPFDO@render_structure_fog?$AA@ (0000)
002A18D0 0026:
	??_C@_0CG@INKKMOOJ@render_structure_transparent_geo@ (0000)
002A18F8 001d:
	??_C@_0BN@HGHIIJ@render_structure_reflections?$AA@ (0000)
002A1918 0022:
	??_C@_0CC@GOLKDEIH@render_structure_diffuse_texture@ (0000)
002A193C 001b:
	??_C@_0BL@MIJLHPO@render_structure_lightmaps?$AA@ (0000)
002A1958 0027:
	??_C@_0CH@CNKEDOPG@render_structure_build_triangle_@ (0000)
002A1980 002b:
	??_C@_0CL@FLJBJLNG@?$CBstructure_render_globals?4fog_of@ (0000)
002A19AC 002d:
	??_C@_0CN@IJHJEMLI@c?3?2halo?2SOURCE?2structures?2struct@ (0000)
002A19DC 003c:
	??_C@_0DM@OPJNGOOB@surface_index_index?$DO?$DN0?5?$CG?$CG?5surfac@ (0000)
002A1A18 0030:
	??_C@_0DA@GELBPONP@unable?5to?5allocate?5dynamic?5struc@ (0000)
002A1A48 0044:
	??_C@_0EE@DHHGDPGL@there?5are?5more?5surfaces?5than?5mat@ (0000)
0030F340 47aa:
	_debug_leaf_index (0000)
	_debug_leaf_portal_index (0004)
004C0CD0 0018:
	_structure_render_globals (0000)
*/

/* ---------- headers */

#include "cseries.h"
#include "structure_render.h"

#include "bitmaps/bitmap_group_runtime.h"
#include "cseries/errors.h"
#include "cseries/profile.h"
#include "cseries/sort.h"
#include "physics/breakable_surfaces.h"
#include "rasterizer/rasterizer.h"
#include "rasterizer/rasterizer_environment.h"
#include "render/render.h"
#include "scenario/scenario.h"
#include "shaders/shader_definitions.h"
#include "shaders/shaders.h"
#include "structures/leaf_map.h"
#include "structures/structure_bsp_definitions.h"
#include "structures/structure_visibility.h"
#include "tag_files/tag_groups.h"

/* ---------- constants */

enum
{
	MAXIMUM_LOCALLY_RENDERED_SURFACES = 4096,
};

enum
{
	_structure_material_coplanar_bit = 0,
	_structure_material_fog_plane_bit,
};

/* ---------- macros */

/* ---------- structures */

struct structure_render_globals
{
	boolean environment_geometry_valid;
	long environment_triangles_index;
	boolean fog_offset_valid;
	real_vector3d fog_offset_vector;
};

typedef char verify_structure_render_environment_geometry_valid_offset[
	offsetof(
		struct structure_render_globals,
		environment_geometry_valid) == 0x0 ? 1 : -1];
typedef char verify_structure_render_environment_triangles_index_offset[
	offsetof(
		struct structure_render_globals,
		environment_triangles_index) == 0x4 ? 1 : -1];
typedef char verify_structure_render_fog_offset_valid_offset[
	offsetof(
		struct structure_render_globals,
		fog_offset_valid) == 0x8 ? 1 : -1];
typedef char verify_structure_render_fog_offset_vector_offset[
	offsetof(
		struct structure_render_globals,
		fog_offset_vector) == 0xC ? 1 : -1];
typedef char verify_structure_render_globals_size[
	sizeof(struct structure_render_globals) == 0x18 ? 1 : -1];

/* ---------- prototypes */

static boolean compare_surface_indices(
	long surface_index1,
	long surface_index2);
static void structure_render_dynamic_triangles_from_bitvector(
	long surface_count,
	long *surface_indices,
	unsigned long *surface_flags,
	short *triangles);
static void structure_render_dynamic_triangles_from_indices(
	long surface_count,
	long *surface_indices,
	short *triangles);
static long structure_render_build_dynamic_triangles(
	long *surface_indices,
	long surface_count,
	unsigned long *surface_flags);
static void structure_render_pass(
	long *surface_indices,
	long surface_count,
	long dynamic_triangles_index,
	void (*begin_lightmap)(struct bitmap_data const *lightmap_bitmap),
	void (*draw_triangles)(
		struct shader const *shader,
		short shader_permutation_index,
		long dynamic_triangle_buffer_index,
		long first_triangle_index,
		long triangle_count,
		struct vertex_buffer const *vertex_buffer),
	void (*end_lightmap)(void),
	void (*draw_transparent_triangles)(
		struct shader const *shader,
		short shader_permutation_index,
		struct bitmap_data const *lightmap,
		long dynamic_triangle_buffer_index,
		long first_triangle_index,
		long triangle_count,
		struct vertex_buffer const *vertex_buffers,
		real_point3d const *centroid,
		real_plane3d const *plane,
		real_vector3d const *offset,
		void const *lighting,
		unsigned long geometry_flags));

/* ---------- globals */

static struct structure_render_globals structure_render_globals;

long debug_leaf_index = NONE;
long debug_leaf_portal_index = NONE;

static struct profile_section render_structure_build_triangle_arrays_section =
	{ "render_structure_build_triangle_arrays", NONE, TRUE };
static struct profile_section render_structure_lightmaps_section =
	{ "render_structure_lightmaps", NONE, TRUE };
static struct profile_section render_structure_diffuse_textures_section =
	{ "render_structure_diffuse_textures", NONE, TRUE };
static struct profile_section render_structure_reflections_section =
	{ "render_structure_reflections", NONE, TRUE };
static struct profile_section render_structure_transparent_geometry_section =
	{ "render_structure_transparent_geometry", NONE, TRUE };
static struct profile_section render_structure_fog_section =
	{ "render_structure_fog", NONE, TRUE };
static struct profile_section render_structure_specular_lights_section =
	{ "render_structure_specular_lights", NONE, TRUE };
static struct profile_section render_structure_specular_lights_draw_section =
	{ "render_structure_specular_lights_draw", NONE, TRUE };
static struct profile_section render_structure_diffuse_lights_section =
	{ "render_structure_diffuse_lights", NONE, TRUE };
static struct profile_section render_structure_diffuse_lights_draw_section =
	{ "render_structure_diffuse_lights_draw", NONE, TRUE };
static struct profile_section render_structure_shadows_section =
	{ "render_structure_shadows", NONE, TRUE };
static struct profile_section render_structure_shadows_draw_section =
	{ "render_structure_shadows_draw", NONE, TRUE };

static short report_dynamic_structure_triangle_failure = TRUE;
boolean debug_leaf_portals;

/* ---------- public code */

void structure_render_set_fog_offset(
	real_vector3d *vector_offset)
{
	match_assert(
		"c:\\halo\\SOURCE\\structures\\structure_render.c",
		103,
		!structure_render_globals.fog_offset_valid);

	structure_render_globals.fog_offset_valid = TRUE;
	structure_render_globals.fog_offset_vector.i = vector_offset->i;
	structure_render_globals.fog_offset_vector.j = vector_offset->j;
	structure_render_globals.fog_offset_vector.k = vector_offset->k;

	return;
}

/* ---------- private code */

static boolean compare_surface_indices(
	long surface_index1,
	long surface_index2)
{
	if (surface_index1 < surface_index2)
	{
		return FALSE;
	}

	if (surface_index2 < surface_index1)
	{
		return TRUE;
	}

	return FALSE;
}

static void structure_render_dynamic_triangles_from_bitvector(
	long surface_count,
	long *surface_indices,
	unsigned long *surface_flags,
	short *triangles)
{
	struct structure_bsp *structure_bsp = global_structure_bsp_get();
	long surface_index_index = 0;
	long surface_index = 0;

#if defined(HALO_XBOX_TARGET)
	/* oxbox (v1.186): every frame, each visible surface's triangle into the frame's index buffer. Bungie's loop tested
	all 32 bits of each word with any set, one at a time, and checked the surfaces' block for each surface (~4% of the
	processor in a10's hangar shot, console profile); now straight to each set bit (BSF) and the block checked once.
	The same surfaces, in the same order, the same indices; and never more triangles than the buffer was made for */
	if (structure_bsp->surfaces.count > 0)
	{
		long const count = structure_bsp->surfaces.count;
		struct structure_surface const *surfaces = TAG_BLOCK_GET_ELEMENT(
			&structure_bsp->surfaces,
			0,
			struct structure_surface);

		for (surface_index = 0; surface_index < count; surface_index += LONG_BITS, surface_flags++)
		{
			unsigned long bits = *surface_flags;

			while (bits)
			{
				long const index = surface_index + __builtin_ctzl(bits);
				struct structure_surface const *surface;

				bits &= bits - 1;
				if (index >= count || surface_index_index >= surface_count)
					break;
				surface = &surfaces[index];
				*surface_indices++ = index;
				triangles[0] = surface->vertex_indices[0];
				triangles[1] = surface->vertex_indices[1];
				triangles[2] = surface->vertex_indices[2];
				triangles += NUMBER_OF_VERTICES_PER_TRIANGLE;
				surface_index_index++;
			}
		}
	}
	return;
#endif
	if (structure_bsp->surfaces.count > 0)
	{
		do
		{
			if (*surface_flags)
			{
				short bit_index;

				for (bit_index = 0;
					bit_index < LONG_BITS;
					bit_index++, surface_index++)
				{
					if (surface_index >= structure_bsp->surfaces.count)
					{
						break;
					}

					if (TEST_FLAG(*surface_flags, bit_index))
					{
						struct structure_surface *surface = TAG_BLOCK_GET_ELEMENT(
							&structure_bsp->surfaces,
							surface_index,
							struct structure_surface);

						match_assert(
							"c:\\halo\\SOURCE\\structures\\structure_render.c",
							421,
							surface_index_index>=0 && surface_index_index<surface_count);

						*surface_indices++ = surface_index;
						triangles[surface_index_index * NUMBER_OF_VERTICES_PER_TRIANGLE + 0] =
							surface->vertex_indices[0];
						triangles[surface_index_index * NUMBER_OF_VERTICES_PER_TRIANGLE + 1] =
							surface->vertex_indices[1];
						triangles[surface_index_index * NUMBER_OF_VERTICES_PER_TRIANGLE + 2] =
							surface->vertex_indices[2];
						surface_index_index++;
					}
				}
			}
			else
			{
				surface_index += LONG_BITS;
			}

			surface_flags++;
		}
		while (surface_index < structure_bsp->surfaces.count);
	}

	return;
}

/* port: the surface indices in ascending order, as qsort_4byte with
compare_surface_indices puts them, sorted by their bytes (a radix sort)
instead of by comparisons through a function: the sort took a twentieth of
the web build's frame */
static void structure_render_sort_surface_indices(
	long *surface_indices,
	long surface_count)
{
	static long *scratch = NULL;
	static long scratch_count = 0;
	unsigned long counts[256];
	unsigned long maximum = 0;
	long *source = surface_indices;
	long *destination;
	long index;
	short shift;

#if defined(HALO_XBOX_TARGET)
	/* oxbox (v1.216): already in order (the surface search's lists are: structure_visibility_build_surfaces): as it is,
	which is what this stable sort would leave */
	for (index = 1; index < surface_count && surface_indices[index - 1] <= surface_indices[index]; index++) ;
	if (index >= surface_count)
		return;
#endif
	for (index = 0; index < surface_count; index++)
	{
		if (surface_indices[index] < 0)
			break;
		if ((unsigned long)surface_indices[index] > maximum)
			maximum = (unsigned long)surface_indices[index];
	}
	if (index < surface_count || surface_count <= 32)
	{
		qsort_4byte(surface_indices, surface_count, compare_surface_indices);
		return;
	}
	if (scratch_count < surface_count)
	{
		long *grown = (long *)realloc(scratch, surface_count * sizeof(long));

		if (!grown)
		{
			qsort_4byte(surface_indices, surface_count, compare_surface_indices);
			return;
		}
		scratch = grown;
		scratch_count = surface_count;
	}
	destination = scratch;
	for (shift = 0; shift < 32 && (maximum >> shift); shift += 8)
	{
		unsigned long total = 0;
		long *swap;

		memset(counts, 0, sizeof(counts));
		for (index = 0; index < surface_count; index++)
			counts[((unsigned long)source[index] >> shift) & 0xff]++;
		for (index = 0; index < 256; index++)
		{
			unsigned long bucket = counts[index];

			counts[index] = total;
			total += bucket;
		}
		for (index = 0; index < surface_count; index++)
			destination[counts[((unsigned long)source[index] >> shift) & 0xff]++] = source[index];
		swap = source;
		source = destination;
		destination = swap;
	}
	if (source != surface_indices)
		memcpy(surface_indices, source, surface_count * sizeof(long));

	return;
}

static void structure_render_dynamic_triangles_from_indices(
	long surface_count,
	long *surface_indices,
	short *triangles)
{
	struct structure_bsp *structure_bsp = global_structure_bsp_get();
	long surface_index_index;

	structure_render_sort_surface_indices(surface_indices, surface_count); /* port: (not qsort_4byte) */

#if defined(HALO_XBOX_TARGET)
	/* oxbox (v1.237): each surface's three vertex indices with the surfaces' block found once (as the main view's
	build does: structure_render_dynamic_triangles_from_bitvector); a surface the block doesn't hold is asked of it as
	before */
	{
		long const count = structure_bsp->surfaces.count;
		struct structure_surface const *surfaces = count > 0
			? TAG_BLOCK_GET_ELEMENT(&structure_bsp->surfaces, 0, struct structure_surface)
			: NULL;

		for (surface_index_index = 0; surface_index_index < surface_count; surface_index_index++)
		{
			long const index = surface_indices[surface_index_index];
			struct structure_surface const *surface = surfaces && index >= 0 && index < count
				? &surfaces[index]
				: TAG_BLOCK_GET_ELEMENT(&structure_bsp->surfaces, index, struct structure_surface);

			triangles[0] = surface->vertex_indices[0];
			triangles[1] = surface->vertex_indices[1];
			triangles[2] = surface->vertex_indices[2];
			triangles += NUMBER_OF_VERTICES_PER_TRIANGLE;
		}
		return;
	}
#endif

	for (surface_index_index = 0;
		surface_index_index < surface_count;
		surface_index_index++)
	{
		struct structure_surface *surface = TAG_BLOCK_GET_ELEMENT(
			&structure_bsp->surfaces,
			*surface_indices,
			struct structure_surface);

		triangles[0] = surface->vertex_indices[0];
		triangles[1] = surface->vertex_indices[1];
		triangles[2] = surface->vertex_indices[2];

		surface_indices++;
		triangles += NUMBER_OF_VERTICES_PER_TRIANGLE;
	}

	return;
}

#if defined(OXBOX_LIGHT_CHECK)
unsigned long long oxbox_light_check[2];   /* (lab: searches whose order was checked, and differed: structure_visibility.c) */
#endif
#if defined(OXBOX_LIGHT_COUNT)
/* lab: the structure's triangle builds and surface searches by caller (0 the main view, 1 specular lights, 2 diffuse
lights, 3 shadows): calls, cycles, surfaces; the searches' cycles; logged every 300 frames by structure_render_preprocess */
static unsigned long long light_count_lab[4][4];
static unsigned long long light_draw_lab[4][2];   /* (each caller's draw passes: cycles, passes) */
/* (each class of structure_render_pass call, 0 the main view's passes, 1 specular lights, 2 diffuse lights, 3 shadows:
calls, cycles in all, cycles in its callbacks, lightmaps looked at, materials looked at, chunks, surfaces) */
static unsigned long long pass_lab[4][7];
static int pass_lab_class;
static unsigned long long pass_lab_cb;   /* (cycles in the passes' callbacks) */
unsigned long long oxbox_search_lab[3][4];
#define LIGHT_COUNT_BEGIN() unsigned long long light_count_t0 = __builtin_ia32_rdtsc()
#define LIGHT_COUNT_END(caller, slot) (light_count_lab[caller][slot] += __builtin_ia32_rdtsc() - light_count_t0)
#endif

#if defined(OXBOX_RUN_COUNT)
/* lab (v1.261, Llama: could the level's triangles be drawn straight from the BSP, saving the frame's index buffer?):
each built list's surfaces kept (the frame's, in list order), so each material's draw counts the runs of consecutive
surfaces it covers: the draws it would take from the BSP's own surface block. 'runs' lines every 300 frames */
void platform_log(char const *format, ...);
static long run_lab_surface[32768], run_lab_start[1024], run_lab_next, run_lab_last = -1;
static struct { unsigned long frames, draws, runs, triangles, draws_most, runs_most, frame_draws, frame_runs, frame_triangles,
	lists, frame_lists; } run_lab;

static void run_lab_frame_end(void)
{
	run_lab.frames++;
	run_lab.draws += run_lab.frame_draws;
	run_lab.runs += run_lab.frame_runs;
	run_lab.triangles += run_lab.frame_triangles;
	run_lab.lists += run_lab.frame_lists;
	if (run_lab.frame_draws > run_lab.draws_most) run_lab.draws_most = run_lab.frame_draws;
	if (run_lab.frame_runs > run_lab.runs_most) run_lab.runs_most = run_lab.frame_runs;
	run_lab.frame_draws = run_lab.frame_runs = run_lab.frame_triangles = run_lab.frame_lists = 0;
	if (run_lab.frames >= 300)
	{
		platform_log("runs %lu frames: level draws a frame %lu (most %lu), from the BSP they'd be %lu (most %lu); level "
			"triangles copied a frame %lu in %lu lists", run_lab.frames, run_lab.draws / run_lab.frames, run_lab.draws_most,
			run_lab.runs / run_lab.frames, run_lab.runs_most, run_lab.triangles / run_lab.frames, run_lab.lists / run_lab.frames);
		csmemset(&run_lab, 0, sizeof(run_lab));
	}
}

static void run_lab_record(long index, long *surface_indices, long surface_count, unsigned long *surface_flags,
	long structure_surface_count)
{
	long k, n = 0;

	if (index < 0 || index >= 1024)
		return;
	if (index <= run_lab_last)
	{
		run_lab_frame_end();
		run_lab_next = 0;
	}
	run_lab_last = index;
	run_lab_start[index] = run_lab_next;
	if (run_lab_next + surface_count > (long)NUMBEROF(run_lab_surface))
		return;
	if (surface_flags)
	{
		for (k = 0; k < structure_surface_count && n < surface_count; k++)
			if (surface_flags[k >> 5] >> (k & 31) & 1)
				run_lab_surface[run_lab_next + n++] = k;
	}
	else
		for (n = 0; n < surface_count; n++)
			run_lab_surface[run_lab_next + n] = surface_indices[n];
	run_lab_next += surface_count;
	run_lab.frame_triangles += (unsigned long)surface_count;
	run_lab.frame_lists++;
}

static void run_lab_draw(long index, long first, long count)
{
	long k, at;

	if (index < 0 || index >= 1024 || count <= 0)
		return;
	at = run_lab_start[index] + first;
	if (at < 0 || at + count > run_lab_next)
		return;
	run_lab.frame_draws++;
	run_lab.frame_runs++;
	for (k = 1; k < count; k++)
		if (run_lab_surface[at + k] != run_lab_surface[at + k - 1] + 1)
			run_lab.frame_runs++;
}
#endif

static long structure_render_build_dynamic_triangles(
	long *surface_indices,
	long surface_count,
	unsigned long *surface_flags)
{
	struct structure_bsp *structure_bsp = global_structure_bsp_get();
	long dynamic_triangles_index = NONE;

	if (surface_count > 0)
	{
		dynamic_triangles_index = rasterizer_dynamic_triangles_new(surface_count);

		if (dynamic_triangles_index != NONE)
		{
			short *triangles = rasterizer_dynamic_triangles_lock(dynamic_triangles_index);

			match_assert(
				"c:\\halo\\SOURCE\\structures\\structure_render.c",
				486,
				triangles);

			if (surface_flags)
			{
				structure_render_dynamic_triangles_from_bitvector(
					surface_count,
					surface_indices,
					surface_flags,
					triangles);
			}
			else
			{
				structure_render_dynamic_triangles_from_indices(
					surface_count,
					surface_indices,
					triangles);
			}

			rasterizer_dynamic_triangles_unlock(dynamic_triangles_index);
#if defined(OXBOX_RUN_COUNT)
			run_lab_record(dynamic_triangles_index, surface_indices, surface_count, surface_flags,
				structure_bsp->surfaces.count);
#endif
		}
		else if (report_dynamic_structure_triangle_failure)
		{
			error(_error_silent, "unable to allocate dynamic structure triangles.");
			report_dynamic_structure_triangle_failure = FALSE;
		}
	}

	return dynamic_triangles_index;
}

typedef void (*structure_pass_draw_proc)(
	struct shader const *shader,
	short shader_permutation_index,
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer);
typedef void (*structure_pass_draw_transparent_proc)(
	struct shader const *shader,
	short shader_permutation_index,
	struct bitmap_data const *lightmap,
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffers,
	real_point3d const *centroid,
	real_plane3d const *plane,
	real_vector3d const *offset,
	void const *lighting,
	unsigned long geometry_flags);

/* (one material's run of a pass's surfaces: drawn unless its breakable surface is gone, by draw_triangles, or by
draw_transparent_triangles for a transparent shader) */
static void structure_render_pass_chunk(
	struct structure_material *material,
	struct bitmap_data const *lightmap_bitmap,
	long dynamic_triangles_index,
	long first_triangle_index,
	long chunk_count,
	structure_pass_draw_proc draw_triangles,
	structure_pass_draw_transparent_proc draw_transparent_triangles)
{
#if defined(OXBOX_LIGHT_COUNT)
	unsigned long long cb_t0 = __builtin_ia32_rdtsc();
#endif
	if (breakable_surface_extant(material->breakable_surface_index))
	{
		struct shader *shader = shader_definition_get(material->shader.index);
#if defined(OXBOX_RUN_COUNT)
		run_lab_draw(dynamic_triangles_index, first_triangle_index, chunk_count);
#endif

		if (!shader_type_is_transparent(shader->base.type))
		{
			if (draw_triangles)
			{
				draw_triangles(
					shader,
					material->permutation_index,
					dynamic_triangles_index,
					first_triangle_index,
					chunk_count,
					&material->vertices);
			}
		}
		else if (draw_transparent_triangles)
		{
			draw_transparent_triangles(
				shader,
				material->permutation_index,
				lightmap_bitmap,
				dynamic_triangles_index,
				first_triangle_index,
				chunk_count,
				&material->vertices,
				&material->centroid,
				TEST_FLAG(material->flags, _structure_material_coplanar_bit)
					? &material->plane
					: NULL,
				TEST_FLAG(material->flags, _structure_material_fog_plane_bit)
					? &structure_render_globals.fog_offset_vector
					: global_zero_vector3d,
				&material->lighting,
				0);
		}
	}
#if defined(OXBOX_LIGHT_COUNT)
	pass_lab_cb += __builtin_ia32_rdtsc() - cb_t0;
#endif

	return;
}

#if defined(HALO_XBOX_TARGET)
/* oxbox (v1.237): the main view's passes (lightmaps, diffuse textures, specular lightmaps, the reflections' three,
transparent geometry, fog: ten a frame) each walked the frame's visible surfaces against every lightmap and material
up to the last surface, to cut them into one run (chunk) per material: xemu Precipice, 850 materials and 5,700 surfaces
looked at a pass for 110 chunks, a seventh of the frame's drawing; console profiles had that walk at up to 9% of the
whole frame (Desolation, Precipice, Promenade). The walk's answer is the same for each of them (the same surfaces, the
same triangles, the same materials), so the first pass of the frame keeps its chunks (lightmap, material, surfaces)
and the others go straight through them: the same calls, in the same order, with the same arguments; what may differ
between passes (a breakable surface, the shader, the lightmap's bitmap) is asked again at each. A list other than the
one kept (a light's, a shadow's), or more chunks than the record holds, walks as before. Forgotten by
structure_render_preprocess (a new list each frame, each split-screen view) */
enum
{
	PASS_RECORD_MOST = 1024,
};

struct pass_record_chunk
{
	short lightmap_index;
	short material_index;
	unsigned short surface_count;
};

static struct
{
	long *surface_indices;
	long surface_count;
	long triangles_index;
	boolean valid;
	boolean gates_ok;   /* (no chunk's material ends past its lightmap's last material's end: structure_render_pass_by_record) */
	short chunk_count;
	long materials_walked;   /* (the materials the kept walk looked at: worth going through the chunks when far more) */
	struct pass_record_chunk *chunks;   /* (PASS_RECORD_MOST, from the heap at first use) */
} pass_record;

#if defined(OXBOX_LIGHT_CHECK)
/* (lab: the walk done again, without drawing, against the chunks a pass drew: [0] replays checked, [1] replays that
differ, [2] light/shadow passes that walked anyway, [3] passes by the record checked, [4] those that differ) */
unsigned long long oxbox_pass_check[5];
static struct pass_record_chunk pass_check_walked[PASS_RECORD_MOST], pass_check_drawn[PASS_RECORD_MOST];
static short pass_check_drawn_count;

static short pass_check_walk(
	long *surface_indices,
	long surface_count)
{
	struct structure_bsp *structure_bsp = global_structure_bsp_get();
	long *cursor = surface_indices;
	long *end = surface_indices + surface_count;
	short found = 0;
	short lightmap_index;

	for (lightmap_index = 0; lightmap_index < structure_bsp->lightmaps.count && cursor < end; lightmap_index++)
	{
		struct structure_lightmap *lightmap = TAG_BLOCK_GET_ELEMENT(&structure_bsp->lightmaps, lightmap_index,
			struct structure_lightmap);
		struct structure_material *last_material;
		short material_index;

		if (lightmap->materials.count <= 0)
			continue;
		last_material = TAG_BLOCK_GET_ELEMENT(&lightmap->materials, lightmap->materials.count - 1,
			struct structure_material);
		if (*cursor >= last_material->first_surface_index + last_material->surface_count)
			continue;
		for (material_index = 0; material_index < lightmap->materials.count && cursor < end; material_index++)
		{
			struct structure_material *material = TAG_BLOCK_GET_ELEMENT(&lightmap->materials, material_index,
				struct structure_material);
			long *start;

			if (*cursor >= material->first_surface_index + material->surface_count)
				continue;
			start = cursor;
			do
				cursor++;
			while (cursor < end && *cursor < material->first_surface_index + material->surface_count);
			if (found < PASS_RECORD_MOST)
			{
				pass_check_walked[found].lightmap_index = lightmap_index;
				pass_check_walked[found].material_index = material_index;
				pass_check_walked[found].surface_count = (unsigned short)(cursor - start);
			}
			found++;
		}
	}

	return found;
}

static boolean pass_check_same(
	short walked_count,
	struct pass_record_chunk const *drawn,
	short drawn_count)
{
	short k;

	if (walked_count != drawn_count || walked_count > PASS_RECORD_MOST)
		return FALSE;
	for (k = 0; k < walked_count; k++)
	{
		if (pass_check_walked[k].lightmap_index != drawn[k].lightmap_index ||
			pass_check_walked[k].material_index != drawn[k].material_index ||
			pass_check_walked[k].surface_count != drawn[k].surface_count)
			return FALSE;
	}
	return TRUE;
}

static void pass_record_check(
	long *surface_indices,
	long surface_count)
{
	oxbox_pass_check[0]++;
	if (!pass_check_same(pass_check_walk(surface_indices, surface_count), pass_record.chunks, pass_record.chunk_count))
		oxbox_pass_check[1]++;
	return;
}

static void pass_check_compare(
	short walked_count)
{
	oxbox_pass_check[3]++;
	if (!pass_check_same(walked_count, pass_check_drawn, pass_check_drawn_count))
		oxbox_pass_check[4]++;
	return;
}
#endif

#if defined(OXBOX_LIGHT_COUNT)
#define REPLAY_CB(call) do { unsigned long long replay_t0 = __builtin_ia32_rdtsc(); call; pass_lab_cb += __builtin_ia32_rdtsc() - replay_t0; } while (0)
#else
#define REPLAY_CB(call) call
#endif
static void structure_render_pass_replay(
	long dynamic_triangles_index,
	void (*begin_lightmap)(struct bitmap_data const *lightmap_bitmap),
	structure_pass_draw_proc draw_triangles,
	void (*end_lightmap)(void),
	structure_pass_draw_transparent_proc draw_transparent_triangles)
{
	struct structure_bsp *structure_bsp = global_structure_bsp_get();
	struct structure_lightmap *lightmap = NULL;
	struct bitmap_data *lightmap_bitmap = NULL;
	short lightmap_index = NONE;
	long first_triangle_index = 0;
	short chunk_index;

	for (chunk_index = 0; chunk_index < pass_record.chunk_count; chunk_index++)
	{
		struct pass_record_chunk const *chunk = &pass_record.chunks[chunk_index];

		if (chunk->lightmap_index != lightmap_index)
		{
			if (lightmap_index != NONE && end_lightmap)
			{
				REPLAY_CB(end_lightmap());
			}
			lightmap_index = chunk->lightmap_index;
			lightmap = TAG_BLOCK_GET_ELEMENT(
				&structure_bsp->lightmaps,
				lightmap_index,
				struct structure_lightmap);
			lightmap_bitmap = structure_bsp->lightmap_group.index == NONE
				? NULL
				: bitmap_group_try_and_get_bitmap(structure_bsp->lightmap_group.index, lightmap->bitmap_index);
			if (begin_lightmap)
			{
				REPLAY_CB(begin_lightmap(lightmap_bitmap));
			}
		}
		structure_render_pass_chunk(
			TAG_BLOCK_GET_ELEMENT(&lightmap->materials, chunk->material_index, struct structure_material),
			lightmap_bitmap,
			dynamic_triangles_index,
			first_triangle_index,
			chunk->surface_count,
			draw_triangles,
			draw_transparent_triangles);
		first_triangle_index += chunk->surface_count;
	}
	if (lightmap_index != NONE && end_lightmap)
	{
		REPLAY_CB(end_lightmap());
	}

	return;
}
#undef REPLAY_CB

/* oxbox (v1.237): a light's or a shadow's pass (its own list of surfaces) through the frame's kept chunks rather than
every lightmap and material: a light pass looked at 700-900 materials (a 256-byte record each, far apart) for 10-90
chunks. Each surface those searches find is one the main view draws this frame (they keep only surfaces with their
bit in render.environment_surface_flags: structure_visibility_build_surfaces), and both lists go up. The walk puts
each of such a list's surfaces in the material the main view's walk put it in: the materials before that one were
passed by the main view's walk with a surface no later than it, so they end at or before it, and this walk passes
them too. The one exception is a lightmap's first test (its last material ends at or before the surface: all of it
passed), which could pass over a material that ends later than the lightmap's last: the record notes any such
material (gates_ok), and the pass then walks as before. Done in two steps: the chunks found first (each surface found
between the first and last surface of one of the main view's chunks, in order: a surface between the main view's
chunks, out of order, or a lightmap that should have a chunk and has none = walk as before, nothing drawn yet; a surface
of this list that isn't the main view's but lies inside a chunk's span still belongs to that chunk's material: the
materials before it end at or before the chunk's first surface, and the chunk's own ends past its last), then drawn:
the same calls, in the same order, as the walk's. Two reads of the main view's list a chunk (an earlier version matched
each surface against it and walked the whole list on a map like No Remorse, several times a frame) */
static boolean structure_render_pass_by_record(
	long *surface_indices,
	long surface_count,
	long dynamic_triangles_index,
	void (*begin_lightmap)(struct bitmap_data const *lightmap_bitmap),
	structure_pass_draw_proc draw_triangles,
	void (*end_lightmap)(void),
	structure_pass_draw_transparent_proc draw_transparent_triangles)
{
	struct structure_bsp *structure_bsp = global_structure_bsp_get();
	struct
	{
		short chunk_index;
		unsigned short surface_count;
	} found[PASS_RECORD_MOST];
	short found_count = 0;
	long const *main_surfaces = pass_record.surface_indices;
	long main_position = 0;
	long const *cursor = surface_indices;
	long const *end = surface_indices + surface_count;
	long previous = LONG_MIN;
	short lightmap_index = NONE;
	boolean lightmap_open = FALSE;
	boolean lightmap_found = FALSE;
	short chunk_index;

	for (chunk_index = 0; chunk_index < pass_record.chunk_count && cursor < end; chunk_index++)
	{
		struct pass_record_chunk const *chunk = &pass_record.chunks[chunk_index];
		long const main_end = main_position + chunk->surface_count;

		if (chunk->lightmap_index != lightmap_index)
		{
			struct structure_lightmap *lightmap;
			struct structure_material *last_material;

			if (lightmap_open && !lightmap_found)
			{
				return FALSE;
			}
			lightmap_index = chunk->lightmap_index;
			lightmap = TAG_BLOCK_GET_ELEMENT(&structure_bsp->lightmaps, lightmap_index, struct structure_lightmap);
			last_material = TAG_BLOCK_GET_ELEMENT(&lightmap->materials, lightmap->materials.count - 1,
				struct structure_material);
			lightmap_open = *cursor < last_material->first_surface_index + last_material->surface_count;
			lightmap_found = FALSE;
		}
		if (lightmap_open)
		{
			long const lowest = main_surfaces[main_position];
			long const highest = main_surfaces[main_end - 1];
			long taken = 0;

			/* (the chunk's surfaces lie between its first and last; one of this list's that lies between two chunks
			(none of the main view's) could belong to a material the main view's walk passed over: walked as before) */
			if (*cursor < lowest)
			{
				return FALSE;
			}
			while (cursor < end && *cursor <= highest)
			{
				if (*cursor <= previous)
				{
					return FALSE;
				}
				previous = *cursor++;
				taken++;
			}
			if (taken > 0)
			{
				found[found_count].chunk_index = chunk_index;
				found[found_count].surface_count = (unsigned short)taken;
				found_count++;
				lightmap_found = TRUE;
			}
		}
		main_position = main_end;
	}
	if (cursor < end || (lightmap_open && !lightmap_found))
	{
		return FALSE;
	}

	{
		struct structure_lightmap *lightmap = NULL;
		struct bitmap_data *lightmap_bitmap = NULL;
		long first_triangle_index = 0;
		short found_index;

		lightmap_index = NONE;
#if defined(OXBOX_LIGHT_CHECK)
		pass_check_drawn_count = 0;
#endif
		for (found_index = 0; found_index < found_count; found_index++)
		{
			struct pass_record_chunk const *chunk = &pass_record.chunks[found[found_index].chunk_index];
#if defined(OXBOX_LIGHT_CHECK)
			pass_check_drawn[found_index].lightmap_index = chunk->lightmap_index;
			pass_check_drawn[found_index].material_index = chunk->material_index;
			pass_check_drawn[found_index].surface_count = found[found_index].surface_count;
			pass_check_drawn_count = found_index + 1;
#endif

			if (chunk->lightmap_index != lightmap_index)
			{
				if (lightmap_index != NONE && end_lightmap)
				{
					end_lightmap();
				}
				lightmap_index = chunk->lightmap_index;
				lightmap = TAG_BLOCK_GET_ELEMENT(&structure_bsp->lightmaps, lightmap_index, struct structure_lightmap);
				lightmap_bitmap = structure_bsp->lightmap_group.index == NONE
					? NULL
					: bitmap_group_try_and_get_bitmap(structure_bsp->lightmap_group.index, lightmap->bitmap_index);
				if (begin_lightmap)
				{
					begin_lightmap(lightmap_bitmap);
				}
			}
			structure_render_pass_chunk(
				TAG_BLOCK_GET_ELEMENT(&lightmap->materials, chunk->material_index, struct structure_material),
				lightmap_bitmap,
				dynamic_triangles_index,
				first_triangle_index,
				found[found_index].surface_count,
				draw_triangles,
				draw_transparent_triangles);
			first_triangle_index += found[found_index].surface_count;
		}
		if (lightmap_index != NONE && end_lightmap)
		{
			end_lightmap();
		}
	}

	return TRUE;
}
#endif

static void structure_render_pass(
	long *surface_indices,
	long surface_count,
	long dynamic_triangles_index,
	void (*begin_lightmap)(struct bitmap_data const *lightmap_bitmap),
	void (*draw_triangles)(
		struct shader const *shader,
		short shader_permutation_index,
		long dynamic_triangle_buffer_index,
		long first_triangle_index,
		long triangle_count,
		struct vertex_buffer const *vertex_buffer),
	void (*end_lightmap)(void),
	void (*draw_transparent_triangles)(
		struct shader const *shader,
		short shader_permutation_index,
		struct bitmap_data const *lightmap,
		long dynamic_triangle_buffer_index,
		long first_triangle_index,
		long triangle_count,
		struct vertex_buffer const *vertex_buffers,
		real_point3d const *centroid,
		real_plane3d const *plane,
		real_vector3d const *offset,
		void const *lighting,
		unsigned long geometry_flags))
{
	struct structure_bsp *structure_bsp = global_structure_bsp_get();
	long *surface_index_cursor = surface_indices;
	long *surface_index_end = surface_indices + surface_count;
	long first_triangle_index = 0;
	short lightmap_index;
#if defined(HALO_XBOX_TARGET)
	boolean record = FALSE;
#endif
#if defined(OXBOX_LIGHT_COUNT)
	unsigned long long pass_t0 = __builtin_ia32_rdtsc(), pass_cb0 = pass_lab_cb, pass_t1;
	unsigned long long *lab = pass_lab[pass_lab_class];
#define PASS_CB_BEGIN() pass_t1 = __builtin_ia32_rdtsc()
#define PASS_CB_END() pass_lab_cb += __builtin_ia32_rdtsc() - pass_t1
	lab[0]++;
	lab[6] += surface_count;
#else
#define PASS_CB_BEGIN()
#define PASS_CB_END()
#endif

#if defined(HALO_XBOX_TARGET) && !defined(OXBOX_PASS_OLD)   /* (lab: OXBOX_PASS_OLD = every pass walks, as before v1.237) */
	if (surface_indices == render.environment_surface_indices &&
		dynamic_triangles_index == structure_render_globals.environment_triangles_index)
	{
		if (pass_record.valid && pass_record.surface_indices == surface_indices &&
			pass_record.surface_count == surface_count && pass_record.triangles_index == dynamic_triangles_index)
		{
#if defined(OXBOX_LIGHT_CHECK)
			pass_record_check(surface_indices, surface_count);
#endif
#if defined(OXBOX_LIGHT_COUNT)
			unsigned long long cb_before = pass_lab_cb;

			lab[5] += pass_record.chunk_count;
			pass_t0 = __builtin_ia32_rdtsc();   /* (the check's walk not counted) */
#endif
			structure_render_pass_replay(dynamic_triangles_index, begin_lightmap, draw_triangles, end_lightmap,
				draw_transparent_triangles);
#if defined(OXBOX_LIGHT_COUNT)
			lab[1] += __builtin_ia32_rdtsc() - pass_t0;
			lab[2] += pass_lab_cb - cb_before;
#endif
			return;
		}
		/* (not this frame's list, or not kept: walked, and kept) */
		static boolean allocated;

		if (!allocated)
		{
			pass_record.chunks = (struct pass_record_chunk *)malloc(PASS_RECORD_MOST * sizeof(struct pass_record_chunk));
			allocated = TRUE;
		}
		pass_record.valid = FALSE;
		pass_record.gates_ok = TRUE;
		pass_record.chunk_count = 0;
		pass_record.materials_walked = 0;
		record = pass_record.chunks != NULL;
	}
	/* (going through the chunks pays where the walk passes many materials with nothing to draw: Precipice's main view
	looked at ~850 materials for ~110 chunks; No Remorse's 182 for 155 and a tiny map's 2 for 2 walk as cheaply) */
	else if (pass_record.valid && pass_record.gates_ok && surface_count > 0 &&
		pass_record.materials_walked > 2 * (long)pass_record.chunk_count &&
		dynamic_triangles_index != structure_render_globals.environment_triangles_index)
	{
#if defined(OXBOX_LIGHT_CHECK)
		short checked_chunks = pass_check_walk(surface_indices, surface_count);
#endif
#if defined(OXBOX_LIGHT_COUNT)
		unsigned long long cb_before = pass_lab_cb;

		pass_t0 = __builtin_ia32_rdtsc();
#endif
		if (structure_render_pass_by_record(surface_indices, surface_count, dynamic_triangles_index, begin_lightmap,
			draw_triangles, end_lightmap, draw_transparent_triangles))
		{
#if defined(OXBOX_LIGHT_COUNT)
			lab[1] += __builtin_ia32_rdtsc() - pass_t0;
			lab[2] += pass_lab_cb - cb_before;
			lab[5]++;   /* (lab: passes by the record, in the chunks column) */
#endif
#if defined(OXBOX_LIGHT_CHECK)
			pass_check_compare(checked_chunks);
#endif
			return;
		}
#if defined(OXBOX_LIGHT_CHECK)
		oxbox_pass_check[2]++;
#endif
	}
#endif

	for (lightmap_index = 0;
		lightmap_index < structure_bsp->lightmaps.count;
		lightmap_index++)
	{
		struct structure_lightmap *lightmap;
		struct structure_material *last_material;
		struct bitmap_data *lightmap_bitmap;
		short material_index;

		if (surface_index_cursor >= surface_index_end)
		{
			break;
		}
#if defined(OXBOX_LIGHT_COUNT)
		lab[3]++;
#endif

		lightmap = TAG_BLOCK_GET_ELEMENT(
			&structure_bsp->lightmaps,
			lightmap_index,
			struct structure_lightmap);
		/* port (v1.188): a lightmap with no materials has no surfaces to draw. Bungie's BSPs always had one; a BSP cut
		down from a level (HMP's Boxfight rooms keep c20's lightmaps, the materials of those not in the room gone)
		has empty ones, and the last material below was element -1 of an empty block, asked in each of the four
		passes every frame (retail would read before the block). The port's answer (empty data) skipped it already;
		now it's skipped without the lookup */
		if (lightmap->materials.count <= 0)
		{
			continue;
		}
		last_material = TAG_BLOCK_GET_ELEMENT(
			&lightmap->materials,
			lightmap->materials.count - 1,
			struct structure_material);

		if (*surface_index_cursor >= last_material->first_surface_index + last_material->surface_count)
		{
			continue;
		}

		if (structure_bsp->lightmap_group.index == NONE)
		{
			lightmap_bitmap = NULL;
		}
		else
		{
			lightmap_bitmap = bitmap_group_try_and_get_bitmap(
				structure_bsp->lightmap_group.index,
				lightmap->bitmap_index);
		}

		PASS_CB_BEGIN();
		if (begin_lightmap)
		{
			begin_lightmap(lightmap_bitmap);
		}
		PASS_CB_END();

		for (material_index = 0;
			material_index < lightmap->materials.count;
			material_index++)
		{
			struct structure_material *material;
			long *chunk_start;
			long chunk_count;

			if (surface_index_cursor >= surface_index_end)
			{
				break;
			}
#if defined(OXBOX_LIGHT_COUNT)
			lab[4]++;
#endif
#if defined(HALO_XBOX_TARGET)
			if (record)
			{
				pass_record.materials_walked++;
			}
#endif

			material = TAG_BLOCK_GET_ELEMENT(
				&lightmap->materials,
				material_index,
				struct structure_material);

			if (*surface_index_cursor >= material->first_surface_index + material->surface_count)
			{
				continue;
			}

			chunk_start = surface_index_cursor;

			do
			{
				surface_index_cursor++;
			}
			while (surface_index_cursor < surface_index_end
				&& *surface_index_cursor < material->first_surface_index + material->surface_count);

			chunk_count = surface_index_cursor - chunk_start;
#if defined(OXBOX_LIGHT_COUNT)
			lab[5]++;
#endif

			structure_render_pass_chunk(material, lightmap_bitmap, dynamic_triangles_index, first_triangle_index,
				chunk_count, draw_triangles, draw_transparent_triangles);
#if defined(HALO_XBOX_TARGET)
			if (record)
			{
				if (material->first_surface_index + material->surface_count >
					last_material->first_surface_index + last_material->surface_count)
				{
					pass_record.gates_ok = FALSE;
				}
				if (pass_record.chunk_count < PASS_RECORD_MOST && chunk_count <= UNSIGNED_SHORT_MAX)
				{
					struct pass_record_chunk *recorded = &pass_record.chunks[pass_record.chunk_count++];

					recorded->lightmap_index = lightmap_index;
					recorded->material_index = material_index;
					recorded->surface_count = (unsigned short)chunk_count;
				}
				else
				{
					record = FALSE;
				}
			}
#endif

			first_triangle_index += chunk_count;
		}

		PASS_CB_BEGIN();
		if (end_lightmap)
		{
			end_lightmap();
		}
		PASS_CB_END();
	}

	match_vassert(
		"c:\\halo\\SOURCE\\structures\\structure_render.c",
		599,
		surface_index_cursor >= surface_index_end,
		"there are more surfaces than materials that reference them, stupid.");
#if defined(HALO_XBOX_TARGET)
	if (record)
	{
		pass_record.surface_indices = surface_indices;
		pass_record.surface_count = surface_count;
		pass_record.triangles_index = dynamic_triangles_index;
		pass_record.valid = TRUE;
	}
#endif
#if defined(OXBOX_LIGHT_COUNT)
	lab[1] += __builtin_ia32_rdtsc() - pass_t0;
	lab[2] += pass_lab_cb - pass_cb0;
#endif
#undef PASS_CB_BEGIN
#undef PASS_CB_END

	return;
}

/* ---------- public code */

#if defined(HALO_XBOX_TARGET)
/* oxbox (v1.265): levels whose views want more than the Xbox's 16,384 triangles. The console test (v1.264, four modes
on the maps that left pieces out) found drawing them all cheapest on the CPU, at a cost in memory, and back faces
culled on the CPU no lighter on the GPU (it discards them itself, D3DCULL_CCW). So, opence.ini level_triangles:
	1 (the default): a map that needs it borrows room for 32,768 at load, from the AI's idle memory, before the texture
	   cache gets the rest (structure_level_triangles_memory: 288 KB for the triangle buffer; the buffer's own 192 KB
	   holds the longer list meanwhile). It needs it when its folder's showcase.txt says so (Halo Map Porter writes
	   "# h1u level_triangles <its busiest view's count>"; over LEVEL_TRIANGLES_HINT) or when it went over on this
	   console before (d:\level_triangles.bin, written as the map closes). Without the room, a frame that wants more
	   drops the triangles facing away (opaque environment shaders), then if still more the farthest (8 world-unit
	   rings from the camera); with it, the same past 32,768
	2: every map borrows the room when there's enough (lab)
	0: as retail: the first 16,384 in the level's own order (structure_visibility's gather stops there)
The perf sweep logs a run's counts and writes each run's busiest view to perf\sweep_triangles.txt (oxbox_perf.c) */
int oxbox_setting_level_triangles = 1;
struct structure_level_triangle_counts structure_level_triangles;
long structure_level_gather_limit = MAXIMUM_RENDERED_ENVIRONMENT_SURFACES;
static long level_indices_storage[MAXIMUM_RENDERED_ENVIRONMENT_SURFACES];

/* walks a level's materials in order, for the material a surface is in */
struct level_material_cursor
{
	struct structure_bsp *structure;
	short lightmap, material;
	long first, end;
	struct structure_material *m;
};

static struct structure_material *level_material_for(
	struct level_material_cursor *c,
	long index)
{
	short restarts = 0;

	for (;;)
	{
		struct structure_lightmap *lightmap;

		if (c->m && index >= c->first && index < c->end)
			return c->m;
		if ((c->m && index < c->first) || c->lightmap >= c->structure->lightmaps.count)
		{
			/* (behind the cursor, or past the last: from the start again, once) */
			if (restarts++)
				return NULL;
			c->lightmap = 0;
			c->material = -1;
			c->m = NULL;
			if (!c->structure->lightmaps.count)
				return NULL;
		}
		lightmap = TAG_BLOCK_GET_ELEMENT(&c->structure->lightmaps, c->lightmap, struct structure_lightmap);
		if (++c->material >= lightmap->materials.count)
		{
			c->lightmap++;
			c->material = -1;
			c->m = NULL;
			continue;
		}
		c->m = TAG_BLOCK_GET_ELEMENT(&lightmap->materials, c->material, struct structure_material);
		c->first = c->m->first_surface_index;
		c->end = c->first + c->m->surface_count;
	}
}

/* a surface's corners (the material's compressed vertices: the position first), FALSE if one is past them */
static boolean level_triangle_corners(
	struct structure_material const *m,
	struct structure_surface const *surface,
	real_point3d const **corners)
{
	long limit = m->compressed_vertex_data.size / 0x20;
	short k;

	for (k = 0; k < NUMBER_OF_VERTICES_PER_TRIANGLE; k++)
	{
		if ((long)surface->vertex_indices[k] >= limit)
			return FALSE;
		corners[k] = (real_point3d const *)((byte const *)m->compressed_vertex_data.address +
			(long)surface->vertex_indices[k] * 0x20);
	}
	return TRUE;
}

static long level_triangle_ring(
	real_point3d const **corners)
{
	real_point3d const *camera = &render.camera.position;
	real x = (corners[0]->x + corners[1]->x + corners[2]->x) * (1.0f / 3.0f) - camera->x;
	real y = (corners[0]->y + corners[1]->y + corners[2]->y) * (1.0f / 3.0f) - camera->y;
	real z = (corners[0]->z + corners[1]->z + corners[2]->z) * (1.0f / 3.0f) - camera->z;
	long ring = (long)(__builtin_sqrtf(x * x + y * y + z * z) * 0.125f);

	return ring < 31 ? ring : 31;
}

/* a frame over the cap: the visible surfaces facing away dropped, then the farthest past the cap;
render.environment_surface_count left as what's drawn */
static void level_triangles_filter(
	struct structure_bsp *structure,
	long const cap)
{
	unsigned long *flags = render.environment_surface_flags;
	long const count = structure->surfaces.count;
	struct structure_surface const *surfaces;
	struct level_material_cursor cursor;
	long base, back = 0, front, rings[32], ring, kept, keep_in_ring;

	if (count <= 0)
		return;
	surfaces = TAG_BLOCK_GET_ELEMENT(&structure->surfaces, 0, struct structure_surface);
	csmemset(&cursor, 0, sizeof(cursor));
	cursor.structure = structure;
	cursor.material = -1;
	for (base = 0; base < count; base += LONG_BITS)
	{
		unsigned long bits = flags[base / LONG_BITS];

		while (bits)
		{
			long const index = base + __builtin_ctzl(bits);
			struct structure_material *m;
			real_point3d const *p[NUMBER_OF_VERTICES_PER_TRIANGLE];

			bits &= bits - 1;
			if (index >= count)
				break;
			m = level_material_for(&cursor, index);
			if (m && m->shader.group_tag == 0x73656E76UL /* 'senv' */ && level_triangle_corners(m, &surfaces[index], p))
			{
				real ax = p[1]->x - p[0]->x, ay = p[1]->y - p[0]->y, az = p[1]->z - p[0]->z;
				real bx = p[2]->x - p[0]->x, by = p[2]->y - p[0]->y, bz = p[2]->z - p[0]->z;
				real_point3d const *camera = &render.camera.position;

				if ((ay * bz - az * by) * (camera->x - p[0]->x) + (az * bx - ax * bz) * (camera->y - p[0]->y) +
					(ax * by - ay * bx) * (camera->z - p[0]->z) > 0.0f)
				{
					flags[base / LONG_BITS] &= ~(1ul << (index - base));
					back++;
				}
			}
		}
	}
	front = render.environment_surface_count - back;
	structure_level_triangles.back = back;
	render.environment_surface_count = front;
	if (front <= cap)
		return;
	/* (still over: the rings' counts, then the farthest dropped: whole rings past the one the cap falls in, and the
	last of that one's in the level's order) */
	csmemset(rings, 0, sizeof(rings));
	csmemset(&cursor, 0, sizeof(cursor));
	cursor.structure = structure;
	cursor.material = -1;
	for (base = 0; base < count; base += LONG_BITS)
	{
		unsigned long bits = flags[base / LONG_BITS];

		while (bits)
		{
			long const index = base + __builtin_ctzl(bits);
			struct structure_material *m;
			real_point3d const *p[NUMBER_OF_VERTICES_PER_TRIANGLE];

			bits &= bits - 1;
			if (index >= count)
				break;
			m = level_material_for(&cursor, index);
			rings[m && level_triangle_corners(m, &surfaces[index], p) ? level_triangle_ring(p) : 31]++;
		}
	}
	for (ring = 0, kept = 0; ring < 31 && kept + rings[ring] <= cap; ring++)
		kept += rings[ring];
	keep_in_ring = cap - kept;
	csmemset(&cursor, 0, sizeof(cursor));
	cursor.structure = structure;
	cursor.material = -1;
	for (base = 0; base < count; base += LONG_BITS)
	{
		unsigned long bits = flags[base / LONG_BITS];

		while (bits)
		{
			long const index = base + __builtin_ctzl(bits);
			struct structure_material *m;
			real_point3d const *p[NUMBER_OF_VERTICES_PER_TRIANGLE];
			long this_ring;

			bits &= bits - 1;
			if (index >= count)
				break;
			m = level_material_for(&cursor, index);
			this_ring = m && level_triangle_corners(m, &surfaces[index], p) ? level_triangle_ring(p) : 31;
			if (this_ring < ring || (this_ring == ring && keep_in_ring-- > 0))
				continue;
			flags[base / LONG_BITS] &= ~(1ul << (index - base));
		}
	}
	structure_level_triangles.dropped = front - cap;
	render.environment_surface_count = cap;
}

/* the map's room for 32,768 (structure_level_triangles_memory) */
static struct
{
	boolean lent;           /* (the room borrowed for this map) */
	boolean went_over;      /* (a frame wanted more than the cap without it: remembered as the map closes) */
	boolean listed;         /* (in d:\level_triangles.bin already) */
	unsigned long identity; /* (FNV-1a of the map's header) */
} level_room;

#define LEVEL_TRIANGLES_HINT 16384          /* (a showcase.txt count over this borrows. HMP 1.252 counts as the gather does, over
                                               every spot and direction a player has, so its count is the most a view wants; until
                                               then the hint was HMP's level views and could come in under the console, hence 12000) */
/* (port/linux/game/hmp_maps.c: the folder's showcase.txt hint, and d:\level_triangles.bin) */
extern long hmp_maps_level_triangles_hint(char const *level_name);
extern boolean hmp_maps_level_triangles_listed(unsigned long identity);
extern void hmp_maps_level_triangles_remember(unsigned long identity);

/* as a map loads (cache_files.c, before the texture cache is lent the AI's idle memory): the room for 32,768 when the
map needs it; idle NULL (a map closing, or nothing idle) gives the buffers their own back */
void structure_level_triangles_memory(
	char const *level_name,
	void const *map_header,
	long map_header_size,
	void **idle,
	long *idle_size)
{
	extern void *rasterizer_dynamic_triangles_room_lend(void *memory);
	extern long rasterizer_dynamic_triangles_room_bytes(void);
	long size = (rasterizer_dynamic_triangles_room_bytes() + 0xFFF) & ~0xFFFL;
	byte const *header = (byte const *)map_header;
	long k, hint = 0;
	void *own;

	if (level_room.lent)
		rasterizer_dynamic_triangles_room_lend(NULL);
	render.environment_surface_indices = level_indices_storage;
	level_room.lent = level_room.went_over = level_room.listed = FALSE;
	if (!idle || !*idle || !oxbox_setting_level_triangles)
		return;
	level_room.identity = 2166136261UL;
	for (k = 0; k < map_header_size; k++)
		level_room.identity = (level_room.identity ^ header[k]) * 16777619UL;
	level_room.listed = hmp_maps_level_triangles_listed(level_room.identity);
	if (oxbox_setting_level_triangles != 2 && !level_room.listed &&
		(hint = hmp_maps_level_triangles_hint(level_name)) <= LEVEL_TRIANGLES_HINT)
	{
		return;
	}
	if (*idle_size < size)
	{
		error(_error_silent, "level triangles: %s wants room for 32768 but the AI leaves %ld KB", level_name,
			*idle_size / 1024);
		return;
	}
	own = rasterizer_dynamic_triangles_room_lend(*idle);
	if (!own)
		return;
	/* (the buffer's own memory, 192 KB, holds the 32,768-long list while it's lent) */
	render.environment_surface_indices = (long *)own;
	level_room.lent = TRUE;
	*idle = (byte *)*idle + size;
	*idle_size -= size;
	error(_error_silent, "level triangles: room for 32768 (%s)", level_room.listed ? "it went over before" :
		hint ? "its showcase.txt" : "every map");
}

/* as a map closes (cache_files.c): the buffers their own back, and a map that went over remembered */
void structure_level_triangles_map_closing(
	void)
{
	boolean remember = level_room.went_over && !level_room.listed && !level_room.lent;
	unsigned long identity = level_room.identity;

	structure_level_triangles_memory(NULL, NULL, 0, NULL, NULL);
	if (remember)
		hmp_maps_level_triangles_remember(identity);
}

/* each frame, before the level's triangles are built: the gather's limit for the next frame, and the filter for a
frame that wants more than the cap */
static void structure_level_triangles_prepare(
	struct structure_bsp *structure)
{
	long cap = level_room.lent ? LEVEL_TRIANGLES_BIG : MAXIMUM_RENDERED_ENVIRONMENT_SURFACES;

	if (!render.environment_surface_indices)
		render.environment_surface_indices = level_indices_storage;
	structure_level_triangles.wanted = render.environment_surface_count;
	structure_level_triangles.back = structure_level_triangles.dropped = 0;
	structure_level_triangles.at_cap = render.environment_surface_count >= structure_level_gather_limit;
	structure_level_triangles.lent = level_room.lent;
	if (!oxbox_setting_level_triangles)
	{
		structure_level_gather_limit = MAXIMUM_RENDERED_ENVIRONMENT_SURFACES;
		return;
	}
	if (render.environment_surface_count > cap)
	{
		if (!level_room.lent)
			level_room.went_over = TRUE;
		level_triangles_filter(structure, cap);
	}
	structure_level_gather_limit = MAXIMUM_SURFACES_PER_STRUCTURE;
}
#endif

void structure_render_preprocess(
	void)
{
	struct structure_bsp *structure_bsp = global_structure_bsp_get();

	profile_enter(render_structure_build_triangle_arrays_section);
#if defined(HALO_XBOX_TARGET)
	structure_level_triangles_prepare(structure_bsp);
#endif
#if defined(OXBOX_LIGHT_COUNT)
	{
		static long frames;
		LIGHT_COUNT_BEGIN();

		structure_render_globals.environment_triangles_index =
			structure_render_build_dynamic_triangles(
				render.environment_surface_indices,
				render.environment_surface_count,
				render.environment_surface_flags);
		LIGHT_COUNT_END(0, 1);
		light_count_lab[0][0]++;
		light_count_lab[0][2] += render.environment_surface_count;
		if (++frames >= 300)
		{
			void platform_log(char const *format, ...);
			static char const *const names[4] = { "main view", "specular lights", "diffuse lights", "shadows" };
			int k;

			for (k = 0; k < 4; k++)
				platform_log("light count: %s: %lu builds a frame, %lu Kc a frame building, %lu Kc searching, %lu surfaces a build; "
					"%lu Kc drawing (%lu passes a frame)",
					names[k], (unsigned long)(light_count_lab[k][0] / frames), (unsigned long)(light_count_lab[k][1] / frames / 1000),
					(unsigned long)(light_count_lab[k][3] / frames / 1000),
					(unsigned long)(light_count_lab[k][0] ? light_count_lab[k][2] / light_count_lab[k][0] : 0),
					(unsigned long)(light_draw_lab[k][0] / frames / 1000), (unsigned long)(light_draw_lab[k][1] / frames));
			{
				static char const *const classes[4] = { "main view", "specular lights", "diffuse lights", "shadows" };

				for (k = 0; k < 4; k++)
				{
					unsigned long long calls = pass_lab[k][0] ? pass_lab[k][0] : 1;

					platform_log("light count: passes, %s: %lu a frame, %lu Kc a frame (%lu Kc in draws), a pass: %lu lightmaps, "
						"%lu materials, %lu chunks, %lu surfaces", classes[k], (unsigned long)(pass_lab[k][0] / frames),
						(unsigned long)(pass_lab[k][1] / frames / 1000), (unsigned long)(pass_lab[k][2] / frames / 1000),
						(unsigned long)(pass_lab[k][3] / calls), (unsigned long)(pass_lab[k][4] / calls),
						(unsigned long)(pass_lab[k][5] / calls), (unsigned long)(pass_lab[k][6] / calls));
				}
				platform_log("light count: searches: small spheres %lu a frame, %lu Kc a frame, %lu nodes and %lu leaves a search; "
					"light clusters %lu a frame, %lu Kc a frame, %lu clusters a search",
					(unsigned long)(oxbox_search_lab[0][0] / frames), (unsigned long)(oxbox_search_lab[0][1] / frames / 1000),
					(unsigned long)(oxbox_search_lab[0][0] ? oxbox_search_lab[0][2] / oxbox_search_lab[0][0] : 0),
					(unsigned long)(oxbox_search_lab[0][0] ? oxbox_search_lab[0][3] / oxbox_search_lab[0][0] : 0),
					(unsigned long)(oxbox_search_lab[1][0] / frames), (unsigned long)(oxbox_search_lab[1][1] / frames / 1000),
					(unsigned long)(oxbox_search_lab[1][0] ? oxbox_search_lab[1][2] / oxbox_search_lab[1][0] : 0));
				platform_log("light count: searches' work: %lu subclusters looked at a frame, %lu in the box, %lu surfaces of "
					"theirs looked at; %lu leaf surface references looked at",
					(unsigned long)(oxbox_search_lab[2][0] / frames), (unsigned long)(oxbox_search_lab[2][1] / frames),
					(unsigned long)(oxbox_search_lab[2][2] / frames), (unsigned long)(oxbox_search_lab[2][3] / frames));
				for (k = 0; k < 28; k++)
					pass_lab[k / 7][k % 7] = 0;
				for (k = 0; k < 12; k++)
					oxbox_search_lab[k / 4][k % 4] = 0;
			}
#if defined(OXBOX_LIGHT_CHECK)
			{
				extern unsigned long long oxbox_light_check[2];

				platform_log("light check: %lu searches put in order, %lu differ from the old sort",
					(unsigned long)oxbox_light_check[0], (unsigned long)oxbox_light_check[1]);
				platform_log("light check: %lu passes replayed, %lu differ from the walk; %lu light/shadow passes by the "
					"record, %lu differ from the walk, %lu walked anyway",
					(unsigned long)oxbox_pass_check[0], (unsigned long)oxbox_pass_check[1],
					(unsigned long)oxbox_pass_check[3], (unsigned long)oxbox_pass_check[4],
					(unsigned long)oxbox_pass_check[2]);
			}
#endif
			frames = 0;
			for (k = 0; k < 16; k++)
				light_count_lab[k / 4][k % 4] = 0;
			for (k = 0; k < 8; k++)
				light_draw_lab[k / 2][k % 2] = 0;
		}
	}
#else
	structure_render_globals.environment_triangles_index =
		structure_render_build_dynamic_triangles(
			render.environment_surface_indices,
			render.environment_surface_count,
			render.environment_surface_flags);
#endif

	profile_exit(render_structure_build_triangle_arrays_section);
#if defined(HALO_XBOX_TARGET)
	pass_record.valid = FALSE;
#endif

	structure_render_globals.environment_geometry_valid =
		structure_render_globals.environment_triangles_index != NONE;

	if (debug_leaf_index >= 0 && debug_leaf_index < structure_bsp->leaf_map.leaves.count)
	{
		render_debug_leaf_portals(&structure_bsp->leaf_map, debug_leaf_index);
	}

	if (debug_leaf_portal_index >= 0 && debug_leaf_portal_index < structure_bsp->leaf_map.portals.count)
	{
		render_debug_leaf_portal(&structure_bsp->leaf_map, debug_leaf_portal_index);
	}

	if (debug_leaf_portals)
	{
		long portal_designator_index;

		for (portal_designator_index = 0;
			portal_designator_index < structure_bsp->leaf_map.portals.count;
			portal_designator_index++)
		{
			struct leaf_portal *portal = TAG_BLOCK_GET_ELEMENT(
				&structure_bsp->leaf_map.portals,
				portal_designator_index,
				struct leaf_portal);

			render_debug_leaf_portal(&structure_bsp->leaf_map, portal_designator_index);
		}
	}

	structure_render_globals.fog_offset_valid = FALSE;
	structure_render_globals.fog_offset_vector = *global_zero_vector3d;

	return;
}

void structure_render_lightmaps(
	void)
{
	profile_enter(render_structure_lightmaps_section);

	if (structure_render_globals.environment_geometry_valid)
	{
		short saved_lightmap_mode = rasterizer_globals.lightmap_mode;

		if (global_structure_bsp_get()->lightmap_group.index == NONE
			&& !rasterizer_globals.lightmap_mode)
		{
			rasterizer_globals.lightmap_mode = _rasterizer_lightmap_mode_no_lightmap;
		}

		rasterizer_environment_lightmaps_begin();

		structure_render_pass(
			render.environment_surface_indices,
			render.environment_surface_count,
			structure_render_globals.environment_triangles_index,
			rasterizer_environment_lightmap_begin,
			rasterizer_environment_lightmap_draw,
			rasterizer_environment_lightmap_end,
			NULL);

		rasterizer_environment_lightmaps_end();

		rasterizer_globals.lightmap_mode = saved_lightmap_mode;
	}

	profile_exit(render_structure_lightmaps_section);

	return;
}

void structure_render_diffuse_texture(
	void)
{
	profile_enter(render_structure_diffuse_textures_section);

	if (structure_render_globals.environment_geometry_valid)
	{
		rasterizer_environment_diffuse_textures_begin();

		structure_render_pass(
			render.environment_surface_indices,
			render.environment_surface_count,
			structure_render_globals.environment_triangles_index,
			NULL,
			rasterizer_environment_diffuse_texture_draw,
			NULL,
			NULL);

		rasterizer_environment_diffuse_textures_end();
	}

	profile_exit(render_structure_diffuse_textures_section);

	return;
}

void structure_render_specular_lightmaps(
	void)
{
	if (structure_render_globals.environment_geometry_valid)
	{
		short saved_lightmap_mode = rasterizer_globals.lightmap_mode;

		if (global_structure_bsp_get()->lightmap_group.index == NONE
			&& !rasterizer_globals.lightmap_mode)
		{
			rasterizer_globals.lightmap_mode = _rasterizer_lightmap_mode_no_lightmap;
		}

		rasterizer_environment_specular_lightmaps_begin();

		structure_render_pass(
			render.environment_surface_indices,
			render.environment_surface_count,
			structure_render_globals.environment_triangles_index,
			rasterizer_environment_specular_lightmap_begin,
			rasterizer_environment_specular_lightmap_draw,
			rasterizer_environment_specular_lightmap_end,
			NULL);

		rasterizer_environment_specular_lightmaps_end();

		rasterizer_globals.lightmap_mode = saved_lightmap_mode;
	}

	return;
}

void structure_render_reflection_lightmap_masks(
	void)
{
	if (structure_render_globals.environment_geometry_valid)
	{
		rasterizer_environment_reflection_lightmap_masks_begin();

		structure_render_pass(
			render.environment_surface_indices,
			render.environment_surface_count,
			structure_render_globals.environment_triangles_index,
			rasterizer_environment_reflection_lightmap_mask_begin,
			rasterizer_environment_reflection_lightmap_mask_draw,
			rasterizer_environment_reflection_lightmap_mask_end,
			NULL);

		rasterizer_environment_reflection_lightmap_masks_end();
	}

	return;
}

void structure_render_reflection_mirrors(
	void)
{
	if (structure_render_globals.environment_geometry_valid)
	{
		rasterizer_environment_reflection_mirrors_begin();

		structure_render_pass(
			render.environment_surface_indices,
			render.environment_surface_count,
			structure_render_globals.environment_triangles_index,
			NULL,
			rasterizer_environment_reflection_mirror_draw,
			NULL,
			NULL);

		rasterizer_environment_reflection_mirrors_end();
	}

	return;
}

void structure_render_reflections(
	void)
{
	profile_enter(render_structure_reflections_section);

	if (structure_render_globals.environment_geometry_valid)
	{
		rasterizer_environment_reflections_begin();

		structure_render_pass(
			render.environment_surface_indices,
			render.environment_surface_count,
			structure_render_globals.environment_triangles_index,
			NULL,
			rasterizer_environment_reflection_draw,
			NULL,
			NULL);

		rasterizer_environment_reflections_end();
	}

	profile_exit(render_structure_reflections_section);

	return;
}

void structure_render_transparent_geometry(
	void)
{
	profile_enter(render_structure_transparent_geometry_section);

	if (structure_render_globals.environment_geometry_valid)
	{
		rasterizer_environment_transparent_geometry_begin();

		structure_render_pass(
			render.environment_surface_indices,
			render.environment_surface_count,
			structure_render_globals.environment_triangles_index,
			NULL,
			NULL,
			NULL,
			rasterizer_environment_transparent_geometry_submit);

		rasterizer_environment_transparent_geometry_end();
	}

	profile_exit(render_structure_transparent_geometry_section);

	return;
}

void structure_render_fog(
	void)
{
	profile_enter(render_structure_fog_section);

	if (structure_render_globals.environment_geometry_valid)
	{
		rasterizer_environment_fog_begin();

		structure_render_pass(
			render.environment_surface_indices,
			render.environment_surface_count,
			structure_render_globals.environment_triangles_index,
			NULL,
			rasterizer_environment_fog_draw,
			NULL,
			NULL);

		rasterizer_environment_fog_end();
	}

	profile_exit(render_structure_fog_section);

	return;
}

void structure_render_fog_screen(
	void)
{
	if (structure_render_globals.environment_geometry_valid)
	{
		rasterizer_environment_fog_screen_begin(FALSE);

		structure_render_pass(
			render.environment_surface_indices,
			render.environment_surface_count,
			structure_render_globals.environment_triangles_index,
			NULL,
			rasterizer_environment_fog_screen_draw,
			NULL,
			NULL);

		rasterizer_environment_fog_screen_end();

		rasterizer_environment_fog_screen_begin(TRUE);

		structure_render_pass(
			render.environment_surface_indices,
			render.environment_surface_count,
			structure_render_globals.environment_triangles_index,
			NULL,
			rasterizer_environment_fog_screen_draw,
			NULL,
			NULL);

		rasterizer_environment_fog_screen_end();
	}

	return;
}

void structure_render_specular_light(
	long rasterizer_light_index,
	real_point3d const *bounding_sphere_center,
	real bounding_sphere_radius,
	short cluster_count,
	short *cluster_indices)
{
	long surface_indices[MAXIMUM_LOCALLY_RENDERED_SURFACES];
	long *environment_surface_indices = surface_indices;
	long environment_surface_count;
	long environment_triangles_index;

	profile_enter(render_structure_specular_lights_section);

	if (cluster_indices)
	{
#if defined(OXBOX_LIGHT_COUNT)
		{
			LIGHT_COUNT_BEGIN();
#endif
		environment_surface_count = structure_visibility_build_surfaces(
			surface_indices,
			MAXIMUM_LOCALLY_RENDERED_SURFACES,
			bounding_sphere_center,
			bounding_sphere_radius,
			NULL,
			0,
			NULL,
			cluster_count,
			cluster_indices);
#if defined(OXBOX_LIGHT_COUNT)
		LIGHT_COUNT_END(1, 3);
		light_count_t0 = __builtin_ia32_rdtsc();
#endif
		environment_triangles_index = structure_render_build_dynamic_triangles(
			surface_indices,
			environment_surface_count,
			NULL);
#if defined(OXBOX_LIGHT_COUNT)
			LIGHT_COUNT_END(1, 1);
			light_count_lab[1][0]++;
			light_count_lab[1][2] += environment_surface_count;
		}
#endif
	}
	else
	{
		environment_triangles_index = structure_render_globals.environment_triangles_index;
		environment_surface_count = render.environment_surface_count;
		environment_surface_indices = render.environment_surface_indices;
	}

	if (environment_triangles_index != NONE)
	{
		profile_enter(render_structure_specular_lights_draw_section);
#if defined(OXBOX_LIGHT_COUNT)
		{
		LIGHT_COUNT_BEGIN();
#endif

		rasterizer_environment_specular_light_begin(rasterizer_light_index);

#if defined(OXBOX_LIGHT_COUNT)
		pass_lab_class = 1;
#endif
		structure_render_pass(
			environment_surface_indices,
			environment_surface_count,
			environment_triangles_index,
			NULL,
			rasterizer_environment_specular_light_draw,
			NULL,
			NULL);
#if defined(OXBOX_LIGHT_COUNT)
		pass_lab_class = 0;
#endif

		rasterizer_environment_specular_light_end();
#if defined(OXBOX_LIGHT_COUNT)
		light_draw_lab[1][0] += __builtin_ia32_rdtsc() - light_count_t0;
		light_draw_lab[1][1]++;
		}
#endif

		if (cluster_indices)
		{
			rasterizer_dynamic_triangles_delete(environment_triangles_index);
		}

		profile_exit(render_structure_specular_lights_draw_section);
	}

	profile_exit(render_structure_specular_lights_section);

	return;
}

void structure_render_diffuse_light(
	long rasterizer_light_index,
	real_point3d const *bounding_sphere_center,
	real bounding_sphere_radius,
	short cluster_count,
	short *cluster_indices)
{
	long surface_indices[MAXIMUM_LOCALLY_RENDERED_SURFACES];
	long *environment_surface_indices = surface_indices;
	long environment_surface_count;
	long environment_triangles_index;

	profile_enter(render_structure_diffuse_lights_section);

	if (cluster_indices)
	{
#if defined(OXBOX_LIGHT_COUNT)
		{
			LIGHT_COUNT_BEGIN();
#endif
		environment_surface_count = structure_visibility_build_surfaces(
			surface_indices,
			MAXIMUM_LOCALLY_RENDERED_SURFACES,
			bounding_sphere_center,
			bounding_sphere_radius,
			NULL,
			0,
			NULL,
			cluster_count,
			cluster_indices);
#if defined(OXBOX_LIGHT_COUNT)
		LIGHT_COUNT_END(2, 3);
		light_count_t0 = __builtin_ia32_rdtsc();
#endif
		environment_triangles_index = structure_render_build_dynamic_triangles(
			surface_indices,
			environment_surface_count,
			NULL);
#if defined(OXBOX_LIGHT_COUNT)
			LIGHT_COUNT_END(2, 1);
			light_count_lab[2][0]++;
			light_count_lab[2][2] += environment_surface_count;
		}
#endif
	}
	else
	{
		environment_triangles_index = structure_render_globals.environment_triangles_index;
		environment_surface_count = render.environment_surface_count;
		environment_surface_indices = render.environment_surface_indices;
	}

	if (environment_triangles_index != NONE)
	{
		profile_enter(render_structure_diffuse_lights_draw_section);
#if defined(OXBOX_LIGHT_COUNT)
		{
		LIGHT_COUNT_BEGIN();
#endif

		rasterizer_environment_diffuse_light_begin(rasterizer_light_index);

#if defined(OXBOX_LIGHT_COUNT)
		pass_lab_class = 2;
#endif
		structure_render_pass(
			environment_surface_indices,
			environment_surface_count,
			environment_triangles_index,
			NULL,
			rasterizer_environment_diffuse_light_draw,
			NULL,
			NULL);
#if defined(OXBOX_LIGHT_COUNT)
		pass_lab_class = 0;
#endif

		if (cluster_indices)
		{
			rasterizer_dynamic_triangles_delete(environment_triangles_index);
		}

		rasterizer_environment_diffuse_light_end();
#if defined(OXBOX_LIGHT_COUNT)
		light_draw_lab[2][0] += __builtin_ia32_rdtsc() - light_count_t0;
		light_draw_lab[2][1]++;
		}
#endif

		profile_exit(render_structure_diffuse_lights_draw_section);
	}

	profile_exit(render_structure_diffuse_lights_section);

	return;
}

void structure_render_shadow(
	real_point3d const *bounding_sphere_center,
	real bounding_sphere_radius,
	real_rectangle3d const *bounding_box,
	short bounding_surface_count,
	real_plane3d const *bounding_surfaces)
{
	long surface_indices[MAXIMUM_LOCALLY_RENDERED_SURFACES];
	long surface_count;
	long dynamic_triangles_index;

	profile_enter(render_structure_shadows_section);

	surface_count = structure_visibility_build_surfaces(
		surface_indices,
		MAXIMUM_LOCALLY_RENDERED_SURFACES,
		bounding_sphere_center,
		bounding_sphere_radius,
		bounding_box,
		bounding_surface_count,
		bounding_surfaces,
		0,
		NULL);

	dynamic_triangles_index = structure_render_build_dynamic_triangles(
		surface_indices,
		surface_count,
		NULL);

	if (dynamic_triangles_index != NONE)
	{
		profile_enter(render_structure_shadows_draw_section);

#if defined(OXBOX_LIGHT_COUNT)
		pass_lab_class = 3;
#endif
		structure_render_pass(
			surface_indices,
			surface_count,
			dynamic_triangles_index,
			NULL,
			rasterizer_environment_shadow_draw,
			NULL,
			NULL);
#if defined(OXBOX_LIGHT_COUNT)
		pass_lab_class = 0;
#endif

		rasterizer_dynamic_triangles_delete(dynamic_triangles_index);

		profile_exit(render_structure_shadows_draw_section);
	}

	profile_exit(render_structure_shadows_section);

	return;
}
