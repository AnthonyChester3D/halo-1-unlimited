/*
COLLISIONS.C

symbols in this file:
0013D2D0 0030:
	_collision_model_get_material_type (0000)
0013D300 0060:
	_collision_test_sphere (0000)
0013D360 0120:
	_object_test_point (0000)
0013D480 00b0:
	_collision_test_point (0000)
0013D530 0290:
	_object_test_vector (0000)
0013D7C0 06d0:
	_collision_test_vector (0000)
0013DE90 0190:
	_collision_test_vector_exit (0000)
0013E020 0170:
	_collision_test_pill (0000)
0013E190 00d0:
	_collision_test_pill_new (0000)
0013E260 0220:
	_object_get_features_in_sphere (0000)
0013E480 0200:
	_collision_get_features_in_sphere (0000)
0013E680 0040:
	_clip_position_to_plane (0000)
0013E6C0 0040:
	_clip_velocity_to_plane (0000)
0013E700 0080:
	_clip_position_to_line (0000)
0013E780 0050:
	_clip_velocity_to_line (0000)
0013E7D0 00a0:
	_collision_fix_pill_nudge_collision (0000)
0013E870 02a0:
	_collision_fix_pill (0000)
0013EB10 1290:
	_collision_move_point (0000)
0013FDA0 0180:
	_collision_move_pill (0000)
0013FF20 0040:
	_collision_move_sphere (0000)
0028BAB8 0008:
	__real@3fa0000000000000 (0000)
0028BAC0 0008:
	__real@3f30000000000000 (0000)
0028BAC8 0004:
	__real@3d000000 (0000)
0028BACC 0004:
	__real@3f441b7d (0000)
0028BAD0 0024:
	??_C@_0CE@BAGBGBHP@c?3?2halo?2SOURCE?2physics?2collision@ (0000)
0028BAF4 000d:
	??_C@_0N@LANGNGIH@new_velocity?$AA@ (0000)
0028BB04 000c:
	??_C@_0M@HGHPBCFN@?$CGclip_plane?$AA@ (0000)
0028BB10 000c:
	??_C@_0M@KHLCGDHC@?$CGclip_point?$AA@ (0000)
0028BB1C 0012:
	??_C@_0BC@GFMKCLPO@?$CGclip_line_vector?$AA@ (0000)
0028BB30 0011:
	??_C@_0BB@IPCKNOKM@?$CGclip_line_point?$AA@ (0000)
0028BB44 000d:
	??_C@_0N@HNOBANOD@clip_count?$DM3?$AA@ (0000)
0028BB54 002f:
	??_C@_0CP@BCIJNMNG@?$CFs?3?5assert_valid_real_plane3d?$CI?$CFf@ (0000)
0028BB84 0012:
	??_C@_0BC@KMBJNJFM@?$CGcollision?9?$DOplane?$AA@ (0000)
0028BB98 000a:
	??_C@_09MFIJNMKH@?$CGvelocity?$AA@ (0000)
0028BBA4 000a:
	??_C@_09KHKMDFEK@?$CGposition?$AA@ (0000)
0028BBB0 0012:
	??_C@_0BC@JCEJOAFB@?$CGclipped_velocity?$AA@ (0000)
0028BBC4 0012:
	??_C@_0BC@PAGMAJLM@?$CGclipped_position?$AA@ (0000)
0028BBD8 0028:
	??_C@_0CI@OLDCDOIO@collision_count?$DMmaximum_collisio@ (0000)
0028BC00 000d:
	??_C@_0N@MHPNJHFJ@old_velocity?$AA@ (0000)
0028BC10 000d:
	??_C@_0N@KFNIHOLE@old_position?$AA@ (0000)
0030CDE8 00cc:
	_data_0030cde8 (0000)
0045E000 001a:
	_bss_0045e000 (0000)
	_debug_collision_skip_objects (0018)
	_debug_collision_skip_vectors (0019)
*/

/* ---------- headers */

#define REAL_MATH_EXTERNAL_POINT_FROM_LINE3D
#include "cseries.h"
#include "cseries/errors.h" /* port: error */
#include "collisions.h"

#include "breakable_surfaces.h"
#include "bsp3d.h"
#include "collision_bsp.h"
#include "collision_features.h"
#include "collision_model_definitions.h"
#include "collision_models.h"
#include "collision_usage.h"
#include "physics.h"
#include "objects/object_types.h"
#include "objects/objects.h"
#include "game/game_globals.h"
#include "math/real_math_planes.h"
#include "scenario/fog_definitions.h"
#include "scenario/scenario.h"
#include "structures/structure_bsp_definitions.h"
#include "units/bipeds.h"

#if defined(OXBOX_COLLISION_PROFILE)
/* lab: the collision tests wrapped, by who calls them (port/oxbox/oxbox_collision_lab.c): the definitions below
become the inner ones, wrapped at the end of the file; this file's own calls go straight to them */
#define collision_test_vector cp_inner_collision_test_vector
#define collision_get_features_in_sphere cp_inner_collision_get_features_in_sphere
#define collision_test_sphere cp_inner_collision_test_sphere
#define collision_test_point cp_inner_collision_test_point
#define collision_test_pill cp_inner_collision_test_pill
#define collision_move_sphere cp_inner_collision_move_sphere
#define collision_move_point cp_inner_collision_move_point
#define collision_move_pill cp_inner_collision_move_pill
#define collision_objects_in_sphere cp_inner_collision_objects_in_sphere
#define collision_fix_pill cp_inner_collision_fix_pill
boolean cp_inner_collision_test_vector(unsigned long flags, real_point3d const *point, real_vector3d const *vector, long ignore_object_index, struct collision_result *collision);
boolean cp_inner_collision_get_features_in_sphere(unsigned long flags, real_point3d const *center, real radius, real height, real width, long ignore_object_index, struct collision_feature_list *features);
boolean cp_inner_collision_test_sphere(real_point3d const *center, real radius, long ignore_object_index);
boolean cp_inner_collision_test_point(unsigned long flags, real_point3d const *point, long ignore_object_index);
boolean cp_inner_collision_test_pill(unsigned long flags, real_point3d const *point, real_vector3d const *vector, real radius, long ignore_object_index, struct collision_result *collision);
short cp_inner_collision_move_sphere(unsigned long flags, real_point3d const *position, real_vector3d const *velocity, real radius, long ignore_object_index, real_point3d *clipped_position, real_vector3d *clipped_velocity, short maximum_collision_count, struct collision_plane *collisions);
short cp_inner_collision_move_point(real_point3d const *old_position, real_vector3d const *old_velocity, struct collision_feature_list const *features, real_point3d *new_position, real_vector3d *new_velocity, short maximum_collision_count, struct collision_plane *collisions);
short cp_inner_collision_move_pill(unsigned long flags, real_point3d const *position, real_vector3d const *velocity, real height, real radius, long ignore_object_index, real_point3d *clipped_position, real_vector3d *clipped_velocity, short maximum_collision_count, struct collision_plane *collisions);
short cp_inner_collision_objects_in_sphere(unsigned long flags, real_point3d const *center, real radius, long ignore_object_index, long *object_indices, short maximum_count);
boolean cp_inner_collision_fix_pill(unsigned long flags, real_point3d const *old_position, real distance, real height, real width, long ignore_object_index, real_point3d *new_position);
#endif
/* port: object_bounds_cache.c's */
boolean object_bounds_cache_out_of_reach(long object_index, real_point3d const *point, real radius);
boolean object_bounds_cache_missed_by_vector(long object_index, real_point3d const *point, real_vector3d const *vector);
#if defined(HALO_XBOX_TARGET)
/* (its entries' layout: an object, its bounding sphere; radius -1 when it isn't in the copy) */
struct object_bounds
{
	long object_index;
	real_point3d center;
	real radius;
};
struct object_bounds const *object_bounds_cache_cluster_list(short cluster_index, short *count);
#endif

#if defined(HALO_XBOX_TARGET)
/* oxbox (v1.225): the neighbours of the physics object whose mass points are being tested (collision_neighbours_begin,
physics.c), or NULL. A sphere gathered, or a vector tested, that lies inside their sphere walks their lists for its
clusters instead of the clusters' whole lists: an object left out has a bounding sphere (its copy) out of the reach
of all of their sphere plus a margin, so the test's own first check would pass it over too; the others come in the
cluster's order. A cluster they have no list for is walked whole. Vehicles' mass points were the most of the game's
collision time with 15 bots on open maps (Zanzibar Classic, Solitude: each of some 30-60 a tick walked all the
objects of the one big cluster). */
#define COLLISION_NEIGHBOUR_MARGIN 0.05f

static struct collision_neighbours *collision_neighbours_active;

/* oxbox (v1.317): the leaf of the last gather's center in the level's BSP (collision_bsp_sphere_center_leaf), or
COLLISION_BSP_LEAF_UNKNOWN: a vehicle's mass point's location comes from its ground's gather (physics.c) */
long collision_features_center_leaf;

void collision_neighbours_begin(
	struct collision_neighbours *neighbours,
	real_point3d const *center,
	real radius)
{
	neighbours->center = *center;
	neighbours->radius = radius;
	neighbours->reach = radius + COLLISION_NEIGHBOUR_MARGIN;
	neighbours->cluster_count = 0;
	neighbours->object_count = 0;
	neighbours->first[0] = 0;
	collision_neighbours_active = neighbours;
}

void collision_neighbours_end(
	struct collision_neighbours *neighbours)
{
	if (collision_neighbours_active == neighbours)
		collision_neighbours_active = NULL;
}

/* the neighbours when the sphere lies inside theirs, else NULL */
static struct collision_neighbours *collision_neighbours_for_sphere(
	real_point3d const *center,
	real radius)
{
	struct collision_neighbours *neighbours = collision_neighbours_active;
	real room;

	if (!neighbours)
		return NULL;
	room = neighbours->radius - radius;
	return room >= 0.0f && distance_squared3d(center, &neighbours->center) <= room * room ? neighbours : NULL;
}

/* the neighbours when the vector lies inside their sphere (both its ends: a sphere holds the line between), else NULL */
static struct collision_neighbours *collision_neighbours_for_vector(
	real_point3d const *point,
	real_vector3d const *vector)
{
	struct collision_neighbours *neighbours = collision_neighbours_active;
	real_point3d end;
	real limit;

	if (!neighbours)
		return NULL;
	end.x = point->x + vector->i;
	end.y = point->y + vector->j;
	end.z = point->z + vector->k;
	limit = neighbours->radius * neighbours->radius;
	return distance_squared3d(point, &neighbours->center) <= limit && distance_squared3d(&end, &neighbours->center) <= limit ?
		neighbours : NULL;
}

/* the cluster's collideable objects in their order, less the ones whose bounding spheres are out of the neighbours'
reach; NULL (walk the cluster whole) when they don't fit */
static long const *collision_neighbours_in_cluster(
	struct collision_neighbours *neighbours,
	long cluster_index,
	short *count)
{
	long reference_index;
	long object_index;
	short first;
	short k;

	for (k = 0; k < neighbours->cluster_count; k++)
	{
		if (neighbours->clusters[k] == cluster_index)
		{
			*count = neighbours->first[k + 1] - neighbours->first[k];
			return neighbours->objects + neighbours->first[k];
		}
	}
	if (neighbours->cluster_count == COLLISION_NEIGHBOUR_CLUSTERS)
		return NULL;
	first = neighbours->object_count;
	for (object_index = cluster_get_first_collideable_object(&reference_index, (short)cluster_index);
		object_index != NONE;
		object_index = cluster_get_next_collideable_object(&reference_index))
	{
		if (object_bounds_cache_out_of_reach(object_index, &neighbours->center, neighbours->reach))
			continue;
		if (neighbours->object_count == COLLISION_NEIGHBOUR_OBJECTS)
		{
			neighbours->object_count = first;
			return NULL;
		}
		neighbours->objects[neighbours->object_count++] = object_index;
	}
	neighbours->clusters[neighbours->cluster_count++] = (short)cluster_index;
	neighbours->first[neighbours->cluster_count] = neighbours->object_count;
	*count = neighbours->object_count - first;
	return neighbours->objects + first;
}

#if defined(OXBOX_NEIGHBOUR_CHECK)
/* lab: each neighbours' list used, against the cluster's whole list now: lists used, objects passed over, passed over
that the test would have looked at (point and vector: a vector test's; radius alone: a gather's), lists that aren't
the whole list's order (any but the first and third counts are a difference) */
unsigned long long oxbox_neighbour_check[4];

static void collision_neighbours_check(
	long const *listed,
	short listed_count,
	long cluster_index,
	real_point3d const *point,
	real_vector3d const *vector,
	real radius)
{
	long reference_index;
	long object_index;
	short k = 0;

	oxbox_neighbour_check[0]++;
	for (object_index = cluster_get_first_collideable_object(&reference_index, (short)cluster_index);
		object_index != NONE;
		object_index = cluster_get_next_collideable_object(&reference_index))
	{
		if (k < listed_count && listed[k] == object_index)
		{
			k++;
			continue;
		}
		oxbox_neighbour_check[1]++;
		if (vector ? !object_bounds_cache_missed_by_vector(object_index, point, vector) :
			!object_bounds_cache_out_of_reach(object_index, point, radius))
		{
			oxbox_neighbour_check[2]++;
		}
	}
	if (k != listed_count)
		oxbox_neighbour_check[3]++;
}
#endif

/* a cluster's objects to visit: its neighbours' list (listed) or its whole list (listed NULL) */
#define COLLISION_CLUSTER_FIRST(listed, listed_count, k, reference_index, cluster_index) \
	((listed) ? ((k) = 0, (listed_count) > 0 ? (listed)[0] : NONE) : \
		cluster_get_first_collideable_object(&(reference_index), (short)(cluster_index)))
#define COLLISION_CLUSTER_NEXT(listed, listed_count, k, reference_index) \
	((listed) ? (++(k) < (listed_count) ? (listed)[k] : NONE) : cluster_get_next_collideable_object(&(reference_index)))
#endif

#if defined(HALO_XBOX_TARGET) && defined(OXBOX_COLLISION_CHECK)
/* lab: a kept list (object_bounds_cache.c) against the cluster's list walked now and its objects' spheres:
oxbox_kept_check[0] lists read, [1] different */
static void collision_kept_check(
	struct object_bounds const *kept,
	short kept_count,
	short cluster_index)
{
	extern unsigned long long oxbox_kept_check[4];
	long reference_index;
	long check_index = cluster_get_first_collideable_object(&reference_index, cluster_index);
	short check_count = 0;
	boolean same = TRUE;

	for (; check_index != NONE; check_index = cluster_get_next_collideable_object(&reference_index), check_count++)
	{
		struct object_datum const *check_object;

		if (check_count >= kept_count || kept[check_count].object_index != check_index)
		{
			same = FALSE;
			continue;
		}
		check_object = object_get(check_index);
		if (kept[check_count].radius >= 0.0f &&
			(kept[check_count].radius != check_object->object.bounding_sphere_radius ||
				kept[check_count].center.x != check_object->object.bounding_sphere_center.x ||
				kept[check_count].center.y != check_object->object.bounding_sphere_center.y ||
				kept[check_count].center.z != check_object->object.bounding_sphere_center.z))
		{
			same = FALSE;
		}
	}
	oxbox_kept_check[0]++;
	oxbox_kept_check[1] += !same || check_count != kept_count;
}
#endif

#undef REAL_MATH_EXTERNAL_POINT_FROM_LINE3D

/* ---------- constants */

/* ---------- macros */

/* Preserve January's in-TU scalar expansion without selecting the external
 * point_from_line3d COMDAT for this object. */
#define COLLISION_POINT_FROM_LINE3D(point, vector, distance, result) \
	do \
	{ \
		real_point3d *line_result = (result); \
		real line_distance = (distance); \
		real_vector3d const *line_vector = (vector); \
		real_point3d const *line_point = (point); \
		line_result->x = line_vector->i * line_distance + line_point->x; \
		line_result->y = line_vector->j * line_distance + line_point->y; \
		line_result->z = line_vector->k * line_distance + line_point->z; \
	} while (0)

/* ---------- structures */

struct collision_usage_times
{
	LARGE_INTEGER features;
	LARGE_INTEGER vector_objects;
	LARGE_INTEGER vector_structure;
};

/* ---------- prototypes */

static boolean object_test_point(
	long object_index,
	unsigned long flags,
	real_point3d const *point,
	long ignore_object_index);
static boolean object_test_vector(
	long object_index,
	unsigned long flags,
	unsigned long bsp_flags,
	real_point3d const *point,
	real_vector3d const *vector,
	long ignore_object_index,
	struct collision_result *collision);
boolean collision_test_vector_exit(
	struct collision_result const *previous_collision,
	real_point3d const *point,
	real_vector3d const *vector,
	struct collision_result *exit_collision);
static void object_get_features_in_sphere(
	unsigned long flags,
	long object_index,
	real_point3d const *center,
	real radius,
	real height,
	real width,
	long ignore_object_index,
	struct collision_feature_list *features);
static void collision_fix_pill_nudge_collision(
	unsigned long flags,
	real_point3d const *point,
	real_vector3d const *vector,
	long ignore_object_index,
	struct collision_plane *collision);
static void collision_material_type_report(
	short material_index,
	long material_type);
static long collision_cluster_index_from_leaf(
	long leaf_index);
static long collision_structure_material_type(
	struct structure_bsp const *structure_bsp,
	short material_index);
static boolean collision_cluster_fog_plane(
	struct structure_bsp const *structure_bsp,
	long cluster_index,
	struct structure_fog_plane const **fog_plane,
	struct fog_definition const **fog);
/* ---------- globals */

static struct collision_usage_times collision_usage_times;
boolean debug_collision_skip_objects = FALSE;
boolean debug_collision_skip_vectors = FALSE;
/* port: whether a map's malformed collision data was reported (once each) */
static boolean warned_about_collision_materials;
static boolean warned_about_collision_leaves;
static boolean warned_about_collision_fog;

/* ---------- public code */

long collision_model_get_material_type(
	struct collision_model const *model,
	short material_index)
{
	long material_type;

	/* port: a material (from the map) that is no material of the model, or
	whose type is no material type (the retail ones are at most 32), is
	none */
	if (material_index == NONE)
	{
		material_type = NONE;
	}
	else if (material_index < 0 || material_index >= model->resistance.materials.count)
	{
		collision_material_type_report(material_index, NONE);
		material_type = NONE;
	}
	else
	{
		material_type = TAG_BLOCK_GET_ELEMENT(
			&model->resistance.materials,
			material_index,
			struct damage_resistance_material)->material_type;
		if (material_type != NONE &&
			(material_type < 0 || material_type >= NUMBER_OF_MATERIAL_TYPES))
		{
			collision_material_type_report(material_index, material_type);
			material_type = NONE;
		}
	}

	return material_type;
}

/* port: a collision material (from the map) that is not one, or whose type
is not one, reported once */
static void collision_material_type_report(
	short material_index,
	long material_type)
{
	if (!warned_about_collision_materials)
	{
		error_where(_error_silent, "collision material #%d (type %ld) is not one of the model's or bsp's",
			material_index,
			material_type);
		warned_about_collision_materials = TRUE;
	}

	return;
}

/* port: the cluster of a collision bsp leaf (from the map), NONE if it is
no leaf of the structure bsp (whose leaves the collision bsp's are: the
retail ones have as many) */
static long collision_cluster_index_from_leaf(
	long leaf_index)
{
	struct structure_bsp *structure_bsp = global_structure_bsp_get();

	if (leaf_index == NONE)
	{
		return NONE;
	}
	if ((leaf_index & LONG_MAX) >= structure_bsp->leaves.count)
	{
		if (!warned_about_collision_leaves)
		{
			error_where(_error_silent, "collision leaf #%ld is not one of the structure bsp's %ld",
				leaf_index & LONG_MAX,
				structure_bsp->leaves.count);
			warned_about_collision_leaves = TRUE;
		}
		return NONE;
	}

	return TAG_BLOCK_GET_ELEMENT(
		&structure_bsp->leaves,
		leaf_index & LONG_MAX,
		struct structure_leaf)->cluster_index;
}

/* port: the material type of a structure bsp's collision material (from
the map), NONE if it is no material of the bsp or its type is no material
type (the retail ones are at most 31) */
static long collision_structure_material_type(
	struct structure_bsp const *structure_bsp,
	short material_index)
{
	long material_type = NONE;

	if (material_index == NONE)
	{
		return NONE;
	}
	if (material_index < 0 || material_index >= structure_bsp->collision_materials.count)
	{
		collision_material_type_report(material_index, NONE);
		return NONE;
	}
	material_type = TAG_BLOCK_GET_ELEMENT(
		&structure_bsp->collision_materials,
		material_index,
		struct structure_collision_material)->runtime_physics_material_type;
	if (material_type != NONE &&
		(material_type < 0 || material_type >= NUMBER_OF_MATERIAL_TYPES))
	{
		collision_material_type_report(material_index, material_type);
		material_type = NONE;
	}

	return material_type;
}

/* port: TRUE with a cluster's fog plane and its fog when the cluster
(from the map) has a fog plane of a material, as collision_test_vector
read them; FALSE, reported once, when a link of the chain (cluster, fog
plane, region, palette entry, fog) names nothing of the bsp's (the retail
chains are all whole) */
static boolean collision_cluster_fog_plane(
	struct structure_bsp const *structure_bsp,
	long cluster_index,
	struct structure_fog_plane const **fog_plane,
	struct fog_definition const **fog)
{
	short fog_reference;
	struct structure_fog_region const *fog_region;
	struct structure_fog_palette_entry const *fog_palette_entry;

	if (cluster_index < 0 || cluster_index >= structure_bsp->clusters.count)
	{
		goto malformed;
	}
	fog_reference = TAG_BLOCK_GET_ELEMENT(
		&structure_bsp->clusters,
		cluster_index,
		struct structure_cluster)->fog_reference;
	if (fog_reference == NONE || !TEST_FLAG((word)fog_reference, 15))
	{
		return FALSE;
	}
	if ((fog_reference & SHORT_MAX) >= structure_bsp->fog_planes.count)
	{
		goto malformed;
	}
	*fog_plane = TAG_BLOCK_GET_ELEMENT(
		&structure_bsp->fog_planes,
		fog_reference & SHORT_MAX,
		struct structure_fog_plane);
	if ((*fog_plane)->runtime_material_type == NONE)
	{
		return FALSE;
	}
	if ((*fog_plane)->region_index < 0 ||
		(*fog_plane)->region_index >= structure_bsp->fog_regions.count)
	{
		goto malformed;
	}
	fog_region = TAG_BLOCK_GET_ELEMENT(
		&structure_bsp->fog_regions,
		(*fog_plane)->region_index,
		struct structure_fog_region);
	if (fog_region->fog_palette_index < 0 ||
		fog_region->fog_palette_index >= structure_bsp->fog_palette.count)
	{
		goto malformed;
	}
	fog_palette_entry = TAG_BLOCK_GET_ELEMENT(
		&structure_bsp->fog_palette,
		fog_region->fog_palette_index,
		struct structure_fog_palette_entry);
	if (fog_palette_entry->fog.index == NONE)
	{
		goto malformed;
	}
	*fog = fog_definition_get(fog_palette_entry->fog.index);

	return TRUE;

malformed:
	if (!warned_about_collision_fog)
	{
		error_where(_error_silent, "cluster #%ld's fog plane, region, palette entry or fog is not the bsp's",
			cluster_index);
		warned_about_collision_fog = TRUE;
	}

	return FALSE;
}

boolean collision_test_sphere(
	real_point3d const *center,
	real radius,
	long ignore_object_index)
{
	boolean result;
	struct collision_bsp_test_sphere_result sphere_result;

	if (bsp3d_test_point(global_bsp3d_get(), 0, center) != NONE)
	{
		result = collision_bsp_test_sphere(
			global_collision_bsp_get(),
			MAXIMUM_BREAKABLE_SURFACES_PER_MAP,
			breakable_surface_flags_get(),
			center,
			radius,
			&sphere_result);
		if (!result)
		{
			return result;
		}
	}

	return TRUE;
}

boolean collision_test_point(
	unsigned long flags,
	real_point3d const *point,
	long ignore_object_index)
{
	long leaf_index;
	long reference_index;
	boolean test_objects;

	if (!(flags & _collision_test_environment_flags))
	{
		goto no_collision;
	}

	leaf_index = bsp3d_test_point(global_bsp3d_get(), 0, point);
	test_objects = TEST_FLAG(flags, _collision_test_objects_bit);
	if (debug_collision_skip_objects)
	{
		test_objects = FALSE;
	}

	if (leaf_index == NONE)
	{
		goto collision;
	}

	if (!test_objects)
	{
		goto no_collision;
	}

	{
		/* port: (collision_cluster_index_from_leaf) */
		short cluster_index = (short)collision_cluster_index_from_leaf(leaf_index);
		long object_index;

		for (object_index = cluster_get_first_collideable_object(&reference_index, cluster_index);
			object_index != NONE;
			object_index = cluster_get_next_collideable_object(&reference_index))
		{
			if (object_test_point(object_index, flags, point, ignore_object_index))
			{
				goto collision;
			}
		}
	}

no_collision:
	return FALSE;

collision:
	return TRUE;
}

#if defined(OXBOX_CORPSE_COUNT)
/* lab: the whole game's vector tests: calls, cycles, cycles in the object loop, objects visited, objects whose type the
flags test; the features gathered: calls, cycles, cycles in its object loop, objects visited */
unsigned long long collision_lab[10];
#endif

boolean collision_test_vector(
	unsigned long flags,
	real_point3d const *point,
	real_vector3d const *vector,
	long ignore_object_index,
	struct collision_result *collision)
#if defined(OXBOX_CORPSE_COUNT)
{
	boolean collision_test_vector_counted(unsigned long, real_point3d const *, real_vector3d const *, long,
		struct collision_result *);
	unsigned long long t0 = __builtin_ia32_rdtsc();
	boolean result = collision_test_vector_counted(flags, point, vector, ignore_object_index, collision);

	collision_lab[1] += __builtin_ia32_rdtsc() - t0;
	collision_lab[0]++;
	return result;
}

boolean collision_test_vector_counted(
	unsigned long flags,
	real_point3d const *point,
	real_vector3d const *vector,
	long ignore_object_index,
	struct collision_result *collision)
#endif
{
	boolean hit = FALSE;
#if defined(OXBOX_CALL_COUNT)
	{
		extern void oxbox_count_call(int kind, unsigned long caller);

		oxbox_count_call(5, (unsigned long)__builtin_return_address(0));
	}
#endif
	boolean test_environment = TEST_FLAG(flags, _collision_test_structure_bit) ||
		TEST_FLAG(flags, _collision_test_media_bit) ||
		TEST_FLAG(flags, _collision_test_objects_bit);

	if (debug_collision_skip_vectors)
	{
		test_environment = FALSE;
	}

	collision->type = NONE;
	collision->start_location.leaf_index = NONE;
	collision->start_location.cluster_index = NONE;
	collision->location.leaf_index = NONE;
	collision->location.cluster_index = NONE;
	collision->t = 1.0f;
#if defined(OXBOX_VECTOR_SPLIT)
	/* (lab: the vector tests by their user (collision_usage.h): calls, cycles, the level's part and its hits, leaves,
	clusters, objects walked, passed over by the copy, tested, hits on objects, the object loop's cycles, length in mm,
	walked of a type the flags test, the object tests' cycles, calls that walked objects) */
	extern unsigned long long oxbox_vs[24][18];
	unsigned long long *vs = oxbox_vs[global_current_collision_user_depth > 0 &&
		global_current_collision_users[global_current_collision_user_depth - 1] < 24 ?
		global_current_collision_users[global_current_collision_user_depth - 1] : 0];
	unsigned long long vs_t0 = __builtin_ia32_rdtsc();

	vs[0]++;
	vs[11] += (unsigned long long)(magnitude3d(vector) * 1000.0f);
#endif

	if (test_environment)
	{
		struct structure_bsp *structure_bsp = global_structure_bsp_get();
		boolean test_objects = TEST_FLAG(flags, _collision_test_objects_bit);
		unsigned long bsp_flags;
		struct collision_bsp_test_vector_result bsp_result;

		if (debug_collision_skip_objects)
		{
			test_objects = FALSE;
		}

		if (!(flags & (FLAG(_collision_test_front_facing_surfaces_bit) | FLAG(_collision_test_back_facing_surfaces_bit))))
		{
			flags |= FLAG(_collision_test_front_facing_surfaces_bit) | FLAG(_collision_test_back_facing_surfaces_bit);
		}

		bsp_flags = 0;
		SET_FLAG(bsp_flags, _collision_test_front_facing_surfaces_bit, TEST_FLAG(flags, _collision_test_front_facing_surfaces_bit));
		SET_FLAG(bsp_flags, _collision_test_back_facing_surfaces_bit, TEST_FLAG(flags, _collision_test_back_facing_surfaces_bit));
		SET_FLAG(bsp_flags, _collision_test_ignore_two_sided_surfaces_bit, TEST_FLAG(flags, _collision_test_ignore_two_sided_surfaces_bit));
		SET_FLAG(bsp_flags, _collision_test_ignore_invisible_surfaces_bit, TEST_FLAG(flags, _collision_test_ignore_invisible_surfaces_bit));
		SET_FLAG(bsp_flags, _collision_test_ignore_breakable_surfaces_bit, TEST_FLAG(flags, _collision_test_ignore_breakable_surfaces_bit));

		collision_log_usage(_collision_function_vector_structure);
		collision_log_start_time(&collision_usage_times.vector_structure);
#if defined(OXBOX_VECTOR_SPLIT)
		unsigned long long vs_b0 = __builtin_ia32_rdtsc();
		boolean vs_bsp = collision_bsp_test_vector(
			bsp_flags,
			global_collision_bsp_get(),
			MAXIMUM_BREAKABLE_SURFACES_PER_MAP,
			breakable_surface_flags_get(),
			point,
			vector,
			REAL_MAX,
			&bsp_result);

		vs[2] += __builtin_ia32_rdtsc() - vs_b0;
		vs[3] += vs_bsp;
		vs[4] += bsp_result.leaf_count;
		if (vs_bsp &&
#else
		if (collision_bsp_test_vector(
			bsp_flags,
			global_collision_bsp_get(),
			MAXIMUM_BREAKABLE_SURFACES_PER_MAP,
			breakable_surface_flags_get(),
			point,
			vector,
			REAL_MAX,
			&bsp_result) &&
#endif
			TEST_FLAG(flags, _collision_test_structure_bit))
		{
			long material_type;

			collision->t = bsp_result.t;
			collision->type = _collision_result_structure;
			collision->plane = *bsp_result.plane;
			if (bsp_result.plane_designator & LONG_MIN)
			{
				plane3d_negate(&collision->plane, &collision->plane);
			}

			/* port: (collision_structure_material_type) */
			material_type = collision_structure_material_type(
				structure_bsp,
				bsp_result.material_index);

			collision->material_type = (short)material_type;
			collision->surface_index = bsp_result.surface_index;
			collision->plane_designator = bsp_result.plane_designator;
			collision->flags = bsp_result.flags;
			collision->breakable_surface_index = bsp_result.breakable_surface_index;
			collision->material_index = bsp_result.material_index;
			hit = TRUE;
		}

		if (bsp_result.leaf_count > 0)
		{
			long leaf_index = bsp_result.leaf_indices[0];
			long cluster_index;

			/* port: (collision_cluster_index_from_leaf) */
			collision->start_location.leaf_index = leaf_index;
			cluster_index = collision_cluster_index_from_leaf(leaf_index);
			collision->start_location.cluster_index = cluster_index;

			leaf_index = bsp_result.leaf_indices[bsp_result.leaf_count - 1];
			collision->location.leaf_index = leaf_index;
			cluster_index = collision_cluster_index_from_leaf(leaf_index);
			collision->location.cluster_index = cluster_index;
		}
		collision_log_end_time(
			_collision_function_vector_structure,
			collision_usage_times.vector_structure.QuadPart);

		/* oxbox (v1.317): only whether anything is hit, from a caller that reads nothing else (the sounds' obstruction
		ray): once the structure is, the media and objects are passed over, and the answer is the same */
		if (hit && TEST_FLAG(flags, _collision_test_any_hit_bit))
		{
			goto any_hit_known;
		}

		if (TEST_FLAG(flags, _collision_test_media_bit) &&
			collision->location.cluster_index != NONE)
		{
			struct structure_fog_plane const *fog_plane;
			struct fog_definition const *fog;

			/* port: (collision_cluster_fog_plane) */
			if (collision_cluster_fog_plane(
				structure_bsp,
				collision->location.cluster_index,
				&fog_plane,
				&fog))
			{
				{
					real_plane3d plane;
					real point_distance;
					real vector_dot;

					plane = fog_plane->plane;
					plane.d -= fog->plane_distance;
					point_distance = plane3d_distance_to_point(&plane, point);
					vector_dot = dot_product3d(&plane.n, vector);

					if ((point_distance > 0.0f) != (vector_dot > 0.0f) &&
						fabs(point_distance) < fabs(vector_dot) &&
						fabs(vector_dot) >= _real_epsilon)
					{
						real t = -(point_distance / vector_dot);

						if (t < collision->t)
						{
							boolean negate = point_distance < 0.0f;
							long material_type;

							collision->t = t;
							collision->plane = plane;
							collision->type = _collision_result_media;
							if (negate)
							{
								plane3d_negate(&collision->plane, &collision->plane);
								material_type = _material_water;
							}
							else
							{
								material_type = fog_plane->runtime_material_type;
								/* port: a type (from the map) that is no material
								type is none (the retail ones are at most 28) */
								if (material_type < 0 || material_type >= NUMBER_OF_MATERIAL_TYPES)
								{
									material_type = NONE;
								}
							}
							collision->material_type = (short)material_type;
							hit = TRUE;
						}
					}
				}
			}
		}

		if (test_objects && bsp_result.leaf_count > 0)
		{
			long leaf_index;

			collision_log_usage(_collision_function_vector_objects);
			collision_log_start_time(&collision_usage_times.vector_objects);
#if defined(OXBOX_CORPSE_COUNT)
			unsigned long long objects_t0 = __builtin_ia32_rdtsc();
#endif
#if defined(OXBOX_VECTOR_SPLIT)
			unsigned long long vs_o0 = __builtin_ia32_rdtsc();
			boolean vs_hit_before = hit;

			vs[14]++;
#endif
			if (!(flags & _collision_test_objects_all_types_flags))
			{
				flags |= _collision_test_objects_all_types_flags;
			}

#if defined(HALO_XBOX_TARGET)
			struct collision_neighbours *neighbours = collision_neighbours_for_vector(point, vector);
#endif

			structure_cluster_marker_begin();
			object_marker_begin();
			for (leaf_index = 0; leaf_index < bsp_result.leaf_count; leaf_index++)
			{
				long leaf = bsp_result.leaf_indices[leaf_index];
				/* port: (collision_cluster_index_from_leaf) */
				long cluster_index = collision_cluster_index_from_leaf(leaf);

				if (structure_cluster_mark(cluster_index))
				{
					long reference_index;
					long object_index;
#if defined(OXBOX_VECTOR_SPLIT)
					vs[5]++;
#endif
#if defined(HALO_XBOX_TARGET)
					/* oxbox (v1.225): a physics object's neighbours in this cluster, when the vector stays among them */
					short listed_count = 0;
					short listed_index = 0;
					long const *listed = neighbours ?
						collision_neighbours_in_cluster(neighbours, cluster_index, &listed_count) : NULL;

#if defined(OXBOX_NEIGHBOUR_CHECK)
					if (listed)
						collision_neighbours_check(listed, listed_count, cluster_index, point, vector, 0.0f);
#endif
					/* oxbox (v1.322): the cluster's objects as an earlier test walked them, when nothing has moved since
					(object_bounds_cache.c: the AI's lines of sight cross the same clusters many times a tick); the
					same objects in the same order, passed over on the same spheres */
					short kept_count = 0;
					struct object_bounds const *kept = listed ? NULL :
						object_bounds_cache_cluster_list((short)cluster_index, &kept_count);

					if (kept)
					{
						short kept_index;

#if defined(OXBOX_VECTOR_SPLIT)
						vs[16]++;
#endif
#if defined(OXBOX_COLLISION_CHECK)
						collision_kept_check(kept, kept_count, (short)cluster_index);
#endif

						for (kept_index = 0; kept_index < kept_count; kept_index++)
						{
							struct object_bounds const *entry = &kept[kept_index];

#if defined(OXBOX_VECTOR_SPLIT)
							vs[6]++;
							vs[17]++;
#endif
							if (entry->radius >= 0.0f &&
								!fast_vector_intersects_sphere(point, vector, &entry->center, entry->radius))
							{
#if defined(OXBOX_VECTOR_SPLIT)
								vs[7]++;
#endif
#if defined(OXBOX_COLLISION_CHECK)
								{
									/* (lab: passed over, tested anyway: a hit there is a difference) */
									extern unsigned long long oxbox_kept_check[4];
									struct collision_result check = *collision;

									oxbox_kept_check[2]++;
									if (object_test_vector(entry->object_index, flags, bsp_flags, point, vector,
										ignore_object_index, &check))
									{
										oxbox_kept_check[3]++;
									}
								}
#endif
								continue;
							}
#if defined(OXBOX_VECTOR_SPLIT)
							vs[8]++;
#endif
							if (object_mark_function(entry->object_index) &&
								object_test_vector(entry->object_index, flags, bsp_flags, point, vector,
									ignore_object_index, collision))
							{
								hit = TRUE;
							}
						}
						continue;
					}
					for (object_index = COLLISION_CLUSTER_FIRST(listed, listed_count, listed_index, reference_index,
							cluster_index);
						object_index != NONE;
						object_index = COLLISION_CLUSTER_NEXT(listed, listed_count, listed_index, reference_index))
#else
					for (object_index = cluster_get_first_collideable_object(&reference_index, cluster_index);
						object_index != NONE;
						object_index = cluster_get_next_collideable_object(&reference_index))
#endif
					{
#if defined(OXBOX_CORPSE_COUNT)
						collision_lab[3]++;
						if (TEST_FLAG(flags, object_get(object_index)->object.type + _collision_test_objects_first_type_bit))
							collision_lab[4]++;
#endif
#if defined(OXBOX_COLLISION_CHECK)
						/* (lab: a passed-over object tested anyway: a hit there is a difference) */
						if (object_bounds_cache_missed_by_vector(object_index, point, vector))
						{
							extern unsigned long long oxbox_cp_bsp[16];
							struct collision_result check = *collision;

							oxbox_cp_bsp[11] += 1ULL << 32;
							if (object_test_vector(object_index, flags, bsp_flags, point, vector, ignore_object_index,
								&check))
							{
								oxbox_cp_bsp[11]++;
							}
						}
#endif
#if defined(OXBOX_VECTOR_SPLIT)
						vs[6]++;
						if (TEST_FLAG(flags, object_get(object_index)->object.type + _collision_test_objects_first_type_bit))
							vs[12]++;
						if (object_bounds_cache_missed_by_vector(object_index, point, vector))
						{
							vs[7]++;
							continue;
						}
						if (object_mark_function(object_index))
						{
							unsigned long long vs_t1 = __builtin_ia32_rdtsc();

							vs[8]++;
							if (object_test_vector(object_index, flags, bsp_flags, point, vector, ignore_object_index,
								collision))
							{
								hit = TRUE;
							}
							vs[15] += __builtin_ia32_rdtsc() - vs_t1;
						}
						continue;
#endif
						/* port: (the ones the vector misses passed over on a
						packed copy of their bounding spheres, before they
						are marked, which reads them: object_bounds_cache.c) */
						if (!object_bounds_cache_missed_by_vector(object_index, point, vector) &&
							object_mark_function(object_index) &&
							object_test_vector(
								object_index,
								flags,
								bsp_flags,
								point,
								vector,
								ignore_object_index,
								collision))
						{
							hit = TRUE;
						}
					}
				}
			}
			object_marker_end();
			structure_cluster_marker_end();
#if defined(OXBOX_VECTOR_SPLIT)
			vs[10] += __builtin_ia32_rdtsc() - vs_o0;
			vs[9] += hit && collision->type == _collision_result_object;
			(void)vs_hit_before;
#endif
#if defined(OXBOX_CORPSE_COUNT)
			collision_lab[2] += __builtin_ia32_rdtsc() - objects_t0;
#endif
			collision_log_end_time(
				_collision_function_vector_objects,
				collision_usage_times.vector_objects.QuadPart);
		}

	any_hit_known:
		if (!hit)
		{
			collision->t = 1.0f;
		}

		COLLISION_POINT_FROM_LINE3D(point, vector, collision->t, &collision->point);
		if (TEST_FLAG(flags, _collision_test_try_to_keep_location_valid_bit) &&
			hit &&
			collision->location.leaf_index != NONE &&
			scenario_leaf_index_from_point(&collision->point) != collision->location.leaf_index)
		{
			point_from_line3d(&collision->point, &collision->plane.n, 0.00024414062f, &collision->point);
			scenario_location_from_point(&collision->location, &collision->point);
			if (collision->location.leaf_index == NONE)
			{
				real vector_dot = dot_product3d(vector, &collision->plane.n);
				real step = (vector_dot != 0.0f) ? 0.00024414062f / fabs(vector_dot) : 0.03125f;

				do
				{
					collision->t = MAX(collision->t - step, 0.0f);
					COLLISION_POINT_FROM_LINE3D(point, vector, collision->t, &collision->point);
					scenario_location_from_point(&collision->location, &collision->point);
					if (collision->t <= 0.0f)
					{
						break;
					}
				}
				while (collision->location.leaf_index == NONE);
			}
		}
	}
	else
	{
		collision->t = 1.0f;
		add_vectors3d(
			(real_vector3d const *)point,
			vector,
			(real_vector3d *)&collision->point);
		scenario_location_from_point(&collision->location, &collision->point);
	}
#if defined(OXBOX_VECTOR_SPLIT)
	vs[1] += __builtin_ia32_rdtsc() - vs_t0;
#endif

	return hit;
}

boolean collision_test_pill(
	unsigned long flags,
	real_point3d const *point,
	real_vector3d const *vector,
	real radius,
	long ignore_object_index,
	struct collision_result *collision)
{
	boolean hit = FALSE;
	struct collision_bsp_test_pill_result bsp_result;

	collision->type = NONE;
	collision->t = REAL_MAX;

	if (collision_bsp_test_pill(
		global_collision_bsp_get(),
		point,
		vector,
		radius,
		REAL_MAX,
		&bsp_result))
	{
		collision->t = bsp_result.t;
		if (flags & FLAG(_collision_test_structure_bit))
		{
			collision->plane = bsp_result.plane;
			collision->flags = 0;
			collision->breakable_surface_index = 0;
			collision->type = 2;
			collision->material_type = bsp_result.material_index;
			collision->surface_index = bsp_result.surface_index;
			collision->plane_designator = NONE;
			collision->material_index = bsp_result.material_index;
			hit = TRUE;
		}
	}

	if (bsp_result.leaf_count > 0)
	{
		long leaf_index = bsp_result.leaf_indices[0];
		long cluster_index;

		/* port: (collision_cluster_index_from_leaf) */
		collision->start_location.leaf_index = leaf_index;
		cluster_index = collision_cluster_index_from_leaf(leaf_index);
		collision->start_location.cluster_index = cluster_index;

		leaf_index = bsp_result.leaf_indices[bsp_result.leaf_count - 1];
		collision->location.leaf_index = leaf_index;
		cluster_index = collision_cluster_index_from_leaf(leaf_index);
		collision->location.cluster_index = cluster_index;
	}

	if (!hit)
	{
		collision->t = 1.0f;
	}

	COLLISION_POINT_FROM_LINE3D(point, vector, collision->t, &collision->point);
	scenario_location_from_point(&collision->location, &collision->point);

	return hit;
}

boolean collision_test_vector_exit(
	struct collision_result const *previous_collision,
	real_point3d const *point,
	real_vector3d const *vector,
	struct collision_result *exit_collision)
{
	boolean found = FALSE;

	exit_collision->type = NONE;
	exit_collision->t = REAL_MAX;

	if (previous_collision->type == _collision_result_object)
	{
		real_point3d reverse_origin;
		real_vector3d reverse_vector;

		set_real_point3d(
			&reverse_origin,
			vector->i + point->x,
			(vector->j) + point->y,
			vector->k + point->z);
		negate_vector3d(vector, &reverse_vector);

		{
			struct collision_model_instance instance;

			if (collision_model_instance_new(&instance, previous_collision->object_index))
			{
				struct collision_model_test_vector_result result;

				if (collision_model_test_vector(
					&instance,
					FLAG(_collision_test_front_facing_surfaces_bit),
					&reverse_origin,
					&reverse_vector,
					&result))
				{
					exit_collision->type = _collision_result_object;
					exit_collision->t = 1.0f - result.bsp_result.t;
					matrix4x3_transform_plane(
						&instance.matrices[result.node_index],
						result.bsp_result.plane,
						&exit_collision->plane);
					if (result.bsp_result.plane_designator & LONG_MIN)
					{
						plane3d_negate(&exit_collision->plane, &exit_collision->plane);
					}

					exit_collision->material_type = collision_model_get_material_type(
						instance.model,
						result.bsp_result.material_index);
					exit_collision->object_index = previous_collision->object_index;
					exit_collision->region_index = result.region_index;
					exit_collision->node_index = result.node_index;
					exit_collision->bsp_index = result.bsp_index;
					exit_collision->surface_index = result.bsp_result.surface_index;
					exit_collision->plane_designator = result.bsp_result.plane_designator;
					exit_collision->flags = result.bsp_result.flags;
					exit_collision->breakable_surface_index = result.bsp_result.breakable_surface_index;
					exit_collision->material_index = result.bsp_result.material_index;
					found = TRUE;
				}
			}
		}
	}

	if (found)
	{
		COLLISION_POINT_FROM_LINE3D(point, vector, exit_collision->t, &exit_collision->point);
	}

	return found;
}

boolean collision_get_features_in_sphere(
	unsigned long flags,
	real_point3d const *center,
	real radius,
	real height,
	real width,
	long ignore_object_index,
	struct collision_feature_list *features)
{
	unsigned long structure_flags;

	collision_features_new(features);
#if defined(HALO_XBOX_TARGET)
	collision_features_center_leaf = COLLISION_BSP_LEAF_UNKNOWN;
#endif
	structure_flags = flags & FLAG(_collision_test_structure_bit);
	if (structure_flags ||
		(flags & (FLAG(_collision_test_media_bit) | FLAG(_collision_test_objects_bit))))
	{
		struct structure_bsp const *structure_bsp = global_structure_bsp_get();
		struct collision_bsp const *collision_bsp = global_collision_bsp_get();
		boolean objects = TEST_FLAG(flags, _collision_test_objects_bit);
		struct collision_bsp_test_sphere_result result;

		if (debug_collision_skip_objects)
		{
			objects = FALSE;
		}

		collision_log_usage(_collision_function_vector_bounds_object);
		collision_log_start_time(&collision_usage_times.features);
		radius += 0.0625f;
#if defined(OXBOX_COLLISION_PROFILE)
		extern unsigned long long oxbox_cp_parts[2][12];
		extern int oxbox_cp_in_move;
		unsigned long long *cp = oxbox_cp_parts[oxbox_cp_in_move ? 0 : 1];
		unsigned long long cp_t = __builtin_ia32_rdtsc(), cp_u;

		cp[8]++;
		cp[10] += (unsigned long long)(radius * 1000.0f);
#endif

		boolean bsp_found = collision_bsp_test_sphere(
			collision_bsp,
			MAXIMUM_BREAKABLE_SURFACES_PER_MAP,
			breakable_surface_flags_get(),
			center,
			radius,
			&result);

#if defined(HALO_XBOX_TARGET)
		collision_features_center_leaf = collision_bsp_sphere_center_leaf();
#endif
		if (bsp_found && structure_flags)
		{
#if defined(OXBOX_COLLISION_PROFILE)
			cp_u = __builtin_ia32_rdtsc(); cp[0] += cp_u - cp_t; cp_t = cp_u;
#endif
			collision_bsp_get_features_in_sphere(
				collision_bsp,
				&result,
				NULL,
				height,
				width,
				NONE,
				features);
#if defined(OXBOX_COLLISION_PROFILE)
			cp_u = __builtin_ia32_rdtsc(); cp[1] += cp_u - cp_t; cp_t = cp_u;
			cp[5] += features->count[0] + features->count[1] + features->count[2];
#endif
		}
#if defined(OXBOX_COLLISION_PROFILE)
		else
		{
			cp_u = __builtin_ia32_rdtsc(); cp[0] += cp_u - cp_t; cp_t = cp_u;
		}
		cp[9] += result.leaf_count;
#endif

		if (objects && result.leaf_count > 0)
		{
			short leaf_reference_index;

			if (!(flags & _collision_test_objects_all_types_flags))
			{
				flags |= _collision_test_objects_all_types_flags;
			}

#if defined(HALO_XBOX_TARGET)
			struct collision_neighbours *neighbours = collision_neighbours_for_sphere(center, radius);
#endif

			structure_cluster_marker_begin();
			object_marker_begin();
			for (leaf_reference_index = 0;
				leaf_reference_index < result.leaf_count;
				leaf_reference_index++)
			{
				long leaf_index = result.leaf_indices[leaf_reference_index];
				/* port: (collision_cluster_index_from_leaf) */
				short cluster_index = (short)collision_cluster_index_from_leaf(leaf_index);

				if (structure_cluster_mark(cluster_index))
				{
					long reference_index;
					long object_index;
#if defined(OXBOX_VECTOR_SPLIT)
					/* (lab: the gathers' cluster walks under "user 23": [5] walks, [6] objects, [16] walks again
					unchanged, [17] their objects; [0] gathers that walked) */
					extern unsigned long oxbox_vs_generation;
					extern unsigned long long oxbox_vs[24][18];
					static struct { long cluster; unsigned long generation; } gs_walked[64];
					static int gs_walked_next;
					boolean gs_repeat = FALSE;
					int gs_k;

					oxbox_vs[23][5]++;
					for (gs_k = 0; gs_k < 64; gs_k++)
					{
						if (gs_walked[gs_k].cluster == cluster_index + 1 &&
							gs_walked[gs_k].generation == oxbox_vs_generation)
						{
							gs_repeat = TRUE;
							break;
						}
					}
					if (gs_repeat)
						oxbox_vs[23][16]++;
					else
					{
						gs_walked[gs_walked_next].cluster = cluster_index + 1;
						gs_walked[gs_walked_next].generation = oxbox_vs_generation;
						gs_walked_next = (gs_walked_next + 1) & 63;
					}
#endif
#if defined(HALO_XBOX_TARGET)
					/* oxbox (v1.225): a physics object's neighbours in this cluster, when the sphere is among them */
					short listed_count = 0;
					short listed_index = 0;
					long const *listed = neighbours ?
						collision_neighbours_in_cluster(neighbours, cluster_index, &listed_count) : NULL;

#if defined(OXBOX_NEIGHBOUR_CHECK)
					if (listed)
						collision_neighbours_check(listed, listed_count, cluster_index, center, NULL, radius);
#endif
					/* oxbox (v1.323): the cluster's objects kept (object_bounds_cache.c), read in order with their spheres
					as the walk below reads them: the same objects passed over, the same gathered, in the same order */
					short kept_count = 0;
					struct object_bounds const *kept = listed ? NULL :
						object_bounds_cache_cluster_list((short)cluster_index, &kept_count);

					if (kept)
					{
						short kept_index;

#if defined(OXBOX_COLLISION_CHECK)
						collision_kept_check(kept, kept_count, (short)cluster_index);
#endif
						for (kept_index = 0; kept_index < kept_count; kept_index++)
						{
							struct object_bounds const *entry = &kept[kept_index];

#if defined(OXBOX_COLLISION_PROFILE)
							cp[3]++;
#endif
#if defined(OXBOX_VECTOR_SPLIT)
							oxbox_vs[23][6]++;
							oxbox_vs[23][16] += !kept_index;
							oxbox_vs[23][17]++;
#endif
							/* (object_bounds_cache_out_of_reach, on the kept copy) */
							if (entry->radius >= 0.0f &&
								!point_in_sphere(center, &entry->center, entry->radius + radius))
							{
#if defined(OXBOX_COLLISION_CHECK)
								{
									/* (lab: gathered anyway, into the list and taken back: a feature there is a
									difference) */
									extern unsigned long long oxbox_cp_bsp[16];
									short counts[NUMBER_OF_COLLISION_FEATURE_TYPES];

									memcpy(counts, features->count, sizeof(counts));
									oxbox_cp_bsp[10] += 1ULL << 32;
									object_get_features_in_sphere(flags, entry->object_index, center, radius, height,
										width, ignore_object_index, features);
									if (memcmp(counts, features->count, sizeof(counts)))
										oxbox_cp_bsp[10] += 1ULL << 16;
									memcpy(features->count, counts, sizeof(counts));
								}
#endif
								continue;
							}
							if (object_mark_function(entry->object_index))
							{
#if defined(OXBOX_COLLISION_PROFILE)
								cp[4]++;
#endif
								object_get_features_in_sphere(
									flags,
									entry->object_index,
									center,
									radius,
									height,
									width,
									ignore_object_index,
									features);
							}
						}
						continue;
					}
					for (object_index = COLLISION_CLUSTER_FIRST(listed, listed_count, listed_index, reference_index,
							cluster_index);
						object_index != NONE;
						object_index = COLLISION_CLUSTER_NEXT(listed, listed_count, listed_index, reference_index))
#else
					for (object_index = cluster_get_first_collideable_object(
							&reference_index,
							cluster_index);
						object_index != NONE;
						object_index = cluster_get_next_collideable_object(&reference_index))
#endif
					{
#if defined(OXBOX_COLLISION_PROFILE)
						cp[3]++;
#endif
#if defined(OXBOX_VECTOR_SPLIT)
						oxbox_vs[23][6]++;
						oxbox_vs[23][17] += gs_repeat;
						if (object_bounds_cache_out_of_reach(object_index, center, radius))
							oxbox_vs[23][7]++;
#endif
#if defined(OXBOX_COLLISION_CHECK)
						/* (lab: a passed-over object gathered anyway, into the list and taken back: a feature there is a
						difference) */
						if (object_bounds_cache_out_of_reach(object_index, center, radius))
						{
							extern unsigned long long oxbox_cp_bsp[16];
							short counts[NUMBER_OF_COLLISION_FEATURE_TYPES];

							memcpy(counts, features->count, sizeof(counts));
							oxbox_cp_bsp[10] += 1ULL << 32;
							object_get_features_in_sphere(flags, object_index, center, radius, height, width,
								ignore_object_index, features);
							if (memcmp(counts, features->count, sizeof(counts)))
								oxbox_cp_bsp[10] += 1ULL << 16;
							memcpy(features->count, counts, sizeof(counts));
						}
#endif
						/* port: (the far ones passed over on a packed copy
						of their bounding spheres: object_bounds_cache.c;
						before they are marked, which reads them: one met
						again in another cluster is passed over again) */
						if (!object_bounds_cache_out_of_reach(object_index, center, radius) &&
							object_mark_function(object_index))
						{
#if defined(OXBOX_COLLISION_PROFILE)
							extern unsigned long long oxbox_cp_types[2][16][3];
							short cp_counts[NUMBER_OF_COLLISION_FEATURE_TYPES];
							unsigned long long cp_o = __builtin_ia32_rdtsc();
							unsigned long long *cp_type =
								oxbox_cp_types[oxbox_cp_in_move ? 0 : 1][object_get(object_index)->object.type & 15];

							memcpy(cp_counts, features->count, sizeof(cp_counts));
							cp[4]++;
#endif
							object_get_features_in_sphere(
								flags,
								object_index,
								center,
								radius,
								height,
								width,
								ignore_object_index,
								features);
#if defined(OXBOX_COLLISION_PROFILE)
							/* (lab: by the object's type: gathered, cycles, those that added a feature) */
							cp_type[0]++;
							cp_type[1] += __builtin_ia32_rdtsc() - cp_o;
							cp_type[2] += memcmp(cp_counts, features->count, sizeof(cp_counts)) != 0;
#endif
						}
					}
				}
			}
			object_marker_end();
			structure_cluster_marker_end();
		}
#if defined(OXBOX_COLLISION_PROFILE)
		cp[2] += __builtin_ia32_rdtsc() - cp_t;
		cp[11] += features->count[0] + features->count[1] + features->count[2];
#endif

		collision_log_end_time(
			_collision_function_vector_bounds_object,
			collision_usage_times.features.QuadPart);
	}

	return features->count[_collision_feature_sphere] != 0 ||
		features->count[_collision_feature_cylinder] != 0 ||
		features->count[_collision_feature_prism] != 0;
}

#if defined(HALO_XBOX_TARGET)
/* oxbox (v1.198): the objects a vector test with these flags could hit while the vector stays inside the sphere:
those in the clusters of the sphere's leaves (the vector's leaves are among them), visible, of a type the flags test,
not the ignored one, whose bounding sphere comes within the sphere (collision_test_vector's object loop tests a
vector only against objects whose bounding sphere it reaches: object_test_vector; an object's children only through
it). NONE when they don't fit, or the sphere touches more leaves than a test result holds: test every vector in full.
Lets a caller with many short vectors in one place (a limp body relaxing: biped_limp_noodle.c) skip the cluster's
whole object list for each when nothing near could be hit. */
#if defined(OXBOX_DRAPE_CLUSTERS)
short collision_clusters_in_sphere(
	real_point3d const *center,
	real radius,
	short *clusters,
	short maximum_count)
{
	struct collision_bsp_test_sphere_result result;
	short count = 0;
	long leaf_reference_index;

	collision_bsp_test_sphere(
		global_collision_bsp_get(),
		MAXIMUM_BREAKABLE_SURFACES_PER_MAP,
		breakable_surface_flags_get(),
		center,
		radius,
		&result);
	if (result.leaf_count >= (long)NUMBEROF(result.leaf_indices))
		return NONE;
	for (leaf_reference_index = 0; leaf_reference_index < result.leaf_count; leaf_reference_index++)
	{
		short cluster_index = (short)collision_cluster_index_from_leaf(result.leaf_indices[leaf_reference_index]);
		short k;

		for (k = 0; k < count && clusters[k] != cluster_index; k++)
			;
		if (k == count)
		{
			if (count == maximum_count)
				return NONE;
			clusters[count++] = cluster_index;
		}
	}
	return count;
}

short collision_objects_in_clusters(
	unsigned long flags,
	real_point3d const *center,
	real radius,
	long ignore_object_index,
	short const *clusters,
	short cluster_count,
	long *object_indices,
	short maximum_count)
{
	struct collision_neighbours *neighbours;
	short count = 0;
	short cluster_reference_index;

	if (!TEST_FLAG(flags, _collision_test_objects_bit) || debug_collision_skip_objects)
		return 0;
	if (!(flags & _collision_test_objects_all_types_flags))
		flags |= _collision_test_objects_all_types_flags;
	neighbours = collision_neighbours_for_sphere(center, radius + 0.0625f);
	object_marker_begin();
	for (cluster_reference_index = 0; cluster_reference_index < cluster_count && count != NONE; cluster_reference_index++)
	{
		long cluster_index = clusters[cluster_reference_index];
		long reference_index;
		long object_index;
		short listed_count = 0;
		short listed_index = 0;
		long const *listed = neighbours ?
			collision_neighbours_in_cluster(neighbours, cluster_index, &listed_count) : NULL;

		for (object_index = COLLISION_CLUSTER_FIRST(listed, listed_count, listed_index, reference_index, cluster_index);
			object_index != NONE;
			object_index = COLLISION_CLUSTER_NEXT(listed, listed_count, listed_index, reference_index))
		{
			if (object_mark_function(object_index))
			{
				struct object_datum const *object = object_get(object_index);
				real reach = radius + object->object.bounding_sphere_radius + 0.0625f;

				if (object_index != ignore_object_index &&
					!TEST_FLAG(object->object.flags, _object_invisible_bit) &&
					TEST_FLAG(flags, object->object.type + _collision_test_objects_first_type_bit) &&
					distance_squared3d(center, &object->object.bounding_sphere_center) < reach * reach)
				{
					if (count >= maximum_count)
					{
						count = NONE;
						break;
					}
					object_indices[count++] = object_index;
				}
			}
		}
	}
	object_marker_end();
	return count;
}

#endif

#if defined(OXBOX_CORPSE_COUNT)
unsigned long long ois_lab[4];   /* lab: level part cycles, objects part cycles, calls, calls with neighbours' lists */
#endif

short collision_objects_in_sphere(
	unsigned long flags,
	real_point3d const *center,
	real radius,
	long ignore_object_index,
	long *object_indices,
	short maximum_count)
{
	struct collision_bsp_test_sphere_result result;
	struct collision_neighbours *neighbours;
	short count = 0;
	long leaf_reference_index;

	if (!TEST_FLAG(flags, _collision_test_objects_bit) || debug_collision_skip_objects)
		return 0;
	if (!(flags & _collision_test_objects_all_types_flags))
		flags |= _collision_test_objects_all_types_flags;

#if defined(OXBOX_CORPSE_COUNT)
	unsigned long long ois_t0 = __builtin_ia32_rdtsc(), ois_t1;
#endif
	collision_bsp_test_sphere(
		global_collision_bsp_get(),
		MAXIMUM_BREAKABLE_SURFACES_PER_MAP,
		breakable_surface_flags_get(),
		center,
		radius,
		&result);
#if defined(OXBOX_CORPSE_COUNT)
	ois_t1 = __builtin_ia32_rdtsc();
	ois_lab[0] += ois_t1 - ois_t0;
	ois_lab[2]++;
#endif
	if (result.leaf_count >= (long)NUMBEROF(result.leaf_indices))
		return NONE;

	/* (v1.292) inside the neighbours' sphere (a draping body's tick: biped_limp_noodle.c), their lists; the sphere
	grown by the 1/16 the test below allows (more than their margin), so whatever it would take is listed */
	neighbours = collision_neighbours_for_sphere(center, radius + 0.0625f);
#if defined(OXBOX_CORPSE_COUNT)
	if (neighbours)
		ois_lab[3]++;
#endif
	structure_cluster_marker_begin();
	object_marker_begin();
	for (leaf_reference_index = 0; leaf_reference_index < result.leaf_count && count != NONE; leaf_reference_index++)
	{
		long cluster_index = collision_cluster_index_from_leaf(result.leaf_indices[leaf_reference_index]);

		if (structure_cluster_mark(cluster_index))
		{
			long reference_index;
			long object_index;
			short listed_count = 0;
			short listed_index = 0;
			long const *listed = neighbours ?
				collision_neighbours_in_cluster(neighbours, cluster_index, &listed_count) : NULL;

#if defined(OXBOX_NEIGHBOUR_CHECK)
			if (listed)
				collision_neighbours_check(listed, listed_count, cluster_index, center, NULL, radius + 0.0625f);
#endif
			for (object_index = COLLISION_CLUSTER_FIRST(listed, listed_count, listed_index, reference_index, cluster_index);
				object_index != NONE;
				object_index = COLLISION_CLUSTER_NEXT(listed, listed_count, listed_index, reference_index))
			{
				if (object_mark_function(object_index))
				{
					struct object_datum const *object = object_get(object_index);
					real reach = radius + object->object.bounding_sphere_radius + 0.0625f;

					if (object_index != ignore_object_index &&
						!TEST_FLAG(object->object.flags, _object_invisible_bit) &&
						TEST_FLAG(flags, object->object.type + _collision_test_objects_first_type_bit) &&
						distance_squared3d(center, &object->object.bounding_sphere_center) < reach * reach)
					{
						if (count >= maximum_count)
						{
							count = NONE;
							break;
						}
						object_indices[count++] = object_index;
					}
				}
			}
		}
	}
	object_marker_end();
	structure_cluster_marker_end();
#if defined(OXBOX_CORPSE_COUNT)
	ois_lab[1] += __builtin_ia32_rdtsc() - ois_t1;
#endif

	return count;
}
#endif

boolean collision_fix_pill(
	unsigned long flags,
	real_point3d const *old_position,
	real distance,
	real height,
	real width,
	long ignore_object_index,
	real_point3d *new_position)
{
	/* Name, type and function scope: PC demo and HCEX PDBs.
	 * January confirms the 204-byte array and this function as its sole user.
	 * The declaration's precise block position is not independently attested.
	 */
	static real_vector3d offsets[17] =
	{
		{ { -1.0f, 0.0f, 0.0f } },
		{ { 1.0f, 0.0f, 0.0f } },
		{ { 0.0f, -1.0f, 0.0f } },
		{ { 0.0f, 1.0f, 0.0f } },
		{ { -0.70710677f, -0.70710677f, 0.0f } },
		{ { 0.70710677f, 0.70710677f, 0.0f } },
		{ { 0.70710677f, -0.70710677f, 0.0f } },
		{ { -0.70710677f, 0.70710677f, 0.0f } },
		{ { 0.0f, 0.0f, 1.0f } },
		{ { -0.70710677f, 0.0f, 0.70710677f } },
		{ { 0.70710677f, 0.0f, 0.70710677f } },
		{ { 0.0f, -0.70710677f, 0.70710677f } },
		{ { 0.0f, 0.70710677f, 0.70710677f } },
		{ { -0.57735026f, -0.57735026f, 0.57735026f } },
		{ { 0.57735026f, 0.57735026f, 0.57735026f } },
		{ { 0.57735026f, -0.57735026f, 0.57735026f } },
		{ { -0.57735026f, 0.57735026f, 0.57735026f } },
	};
	boolean result = FALSE;
	struct collision_feature_list features;
	struct collision_plane first_collision;

	match_assert(
		"c:\\halo\\SOURCE\\physics\\collisions.c",
		0x4F8,
		global_current_collision_user_depth < MAXIMUM_COLLISION_USER_STACK_DEPTH);
	global_current_collision_users[global_current_collision_user_depth++] =
		_collision_user_bipeds;

#if defined(OXBOX_COLLISION_PROFILE)
	/* (lab: calls, cycles, in the gather, features gathered, candidates tried, cycles in their point tests, the nudges'
	point tests, cycles in the nudges, the largest call's cycles) */
	extern unsigned long long oxbox_cp_fix[10];
	unsigned long long cp_f0 = __builtin_ia32_rdtsc(), cp_f;

	oxbox_cp_fix[0]++;
#endif
	{
		real_point3d center;

		set_real_point3d(
			&center,
			old_position->x,
			old_position->y,
			height * 0.5f + old_position->z);
		collision_get_features_in_sphere(
			flags,
			&center,
			height * 0.5f + distance + width,
			height,
			width,
			ignore_object_index,
			&features);
	}
#if defined(OXBOX_COLLISION_PROFILE)
	cp_f = __builtin_ia32_rdtsc();
	oxbox_cp_fix[2] += cp_f - cp_f0;
	oxbox_cp_fix[3] += features.count[0] + features.count[1] + features.count[2];
#endif

	if (!collision_features_test_point(&features, old_position, &first_collision) &&
		!collision_test_point(flags, old_position, ignore_object_index))
	{
		*new_position = *old_position;
		result = TRUE;
	}
	else
	{
		struct collision_plane collision;
		real_point3d fallback;
		boolean have_fallback;
		short offset_index;

		have_fallback = FALSE;
		for (offset_index = 0;
			offset_index < NUMBEROF(offsets);
			offset_index++)
		{
			real_vector3d const *offset = &offsets[offset_index];
			real_point3d candidate;

			candidate.x = offset->i * distance + old_position->x;
			candidate.y = offset->j * distance + old_position->y;
			candidate.z = offset->k * distance + old_position->z;

#if defined(OXBOX_COLLISION_PROFILE)
			unsigned long long cp_c = __builtin_ia32_rdtsc();
			boolean cp_free;

			oxbox_cp_fix[4]++;
			cp_free = !collision_features_test_point(&features, &candidate, &collision) &&
				!collision_test_point(flags, &candidate, ignore_object_index);
			oxbox_cp_fix[5] += __builtin_ia32_rdtsc() - cp_c;
			if (cp_free)
#else
			if (!collision_features_test_point(&features, &candidate, &collision) &&
				!collision_test_point(flags, &candidate, ignore_object_index))
#endif
			{
				real_vector3d ground_vector;

				ground_vector.i = global_down3d->i * distance;
				ground_vector.j = global_down3d->j * distance;
				ground_vector.k = global_down3d->k * distance;
				if (collision_features_test_vector(
						&features,
						&candidate,
						&ground_vector,
						&collision) &&
					collision.plane.n.k > 0.76604444f)
				{
					collision_fix_pill_nudge_collision(
						flags,
						&candidate,
						&ground_vector,
						ignore_object_index,
						&collision);
					*new_position = collision.point;
					result = TRUE;
					break;
				}

				if (!have_fallback)
				{
					fallback = candidate;
					have_fallback = TRUE;
				}
			}
		}

		if (!result && have_fallback)
		{
			real_vector3d ground_vector;

			ground_vector.i = old_position->x - fallback.x;
			ground_vector.j = old_position->y - fallback.y;
			ground_vector.k = old_position->z - fallback.z;
			collision_features_test_vector(
				&features,
				&fallback,
				&ground_vector,
				&collision);
			collision_fix_pill_nudge_collision(
				flags,
				&fallback,
				&ground_vector,
				ignore_object_index,
				&collision);
			*new_position = collision.point;
			result = TRUE;
		}
	}

#if defined(OXBOX_COLLISION_PROFILE)
	cp_f = __builtin_ia32_rdtsc() - cp_f0;
	oxbox_cp_fix[1] += cp_f;
	if (cp_f > oxbox_cp_fix[9])
		oxbox_cp_fix[9] = cp_f;
#endif
	match_assert(
		"c:\\halo\\SOURCE\\physics\\collisions.c",
		0x562,
		global_current_collision_user_depth > 1);
	--global_current_collision_user_depth;

	return result;
}

boolean collision_test_pill_new(
	unsigned long flags,
	real_point3d const *point,
	real_vector3d const *vector,
	real radius,
	long ignore_object_index,
	struct collision_result *collision)
{
	boolean result = FALSE;
	real t;
	real_vector3d normal;

	collision->type = NONE;
	collision->start_location.leaf_index = NONE;
	collision->start_location.cluster_index = NONE;
	collision->location.leaf_index = NONE;
	collision->location.cluster_index = NONE;
	collision->t = 1.0f;

	if (collision_bsp_test_pill_new(
		global_collision_bsp_get(),
		0,
		NULL,
		point,
		vector,
		radius,
		&t,
		&normal))
	{
		collision->t = t;
		collision->plane.n = normal;
		collision->type = 2;
		collision->plane.d = REAL_MAX;
		collision->material_type = NONE;
		collision->surface_index = NONE;
		collision->plane_designator = NONE;
		collision->flags = 0;
		collision->breakable_surface_index = 0;
		collision->material_index = NONE;
		result = TRUE;
	}

	COLLISION_POINT_FROM_LINE3D(point, vector, collision->t, &collision->point);
	collision->plane.n.i = 0.0f;
	collision->plane.n.j = 0.0f;
	collision->plane.n.k = 0.0f;

	return result;
}

short collision_move_sphere(
	unsigned long flags,
	real_point3d const *position,
	real_vector3d const *velocity,
	real radius,
	long ignore_object_index,
	real_point3d *clipped_position,
	real_vector3d *clipped_velocity,
	short maximum_collision_count,
	struct collision_plane *collisions)
{
	return collision_move_pill(
		flags,
		position,
		velocity,
		0.0f,
		radius,
		ignore_object_index,
		clipped_position,
		clipped_velocity,
		maximum_collision_count,
		collisions);
}

static void clip_position_to_plane(
	real_point3d const *position,
	real_plane3d const *plane,
	real_point3d *clipped_position)
{
	COLLISION_POINT_FROM_LINE3D(
		position,
		&plane->n,
		-plane3d_distance_to_point(plane, position),
		clipped_position);

	return;
}

static void clip_velocity_to_plane(
	real_vector3d const *velocity,
	real_plane3d const *plane,
	real_vector3d *clipped_velocity)
{
	real distance = -dot_product3d(velocity, &plane->n);

	clipped_velocity->i = plane->n.i * distance + velocity->i;
	clipped_velocity->j = plane->n.j * distance + velocity->j;
	clipped_velocity->k = plane->n.k * distance + velocity->k;

	return;
}

static void clip_position_to_line(
	real_point3d const *position,
	real_point3d const *point,
	real_vector3d const *vector,
	real_point3d *clipped_position)
{
	real_vector3d offset;

	vector_from_points3d(point, position, &offset);
	COLLISION_POINT_FROM_LINE3D(
		point,
		vector,
		dot_product3d(&offset, vector) / magnitude_squared3d(vector),
		clipped_position);

	return;
}

static void clip_velocity_to_line(
	real_vector3d const *velocity,
	real_point3d const *point,
	real_vector3d const *vector,
	real_vector3d *clipped_velocity)
{
	scale_vector3d(
		vector,
		dot_product3d(velocity, vector) / magnitude_squared3d(vector),
		clipped_velocity);

	return;
}

short collision_move_point(
	real_point3d const *old_position,
	real_vector3d const *old_velocity,
	struct collision_feature_list const *features,
	real_point3d *new_position,
	real_vector3d *new_velocity,
	short maximum_collision_count,
	struct collision_plane *collisions)
{
	short collision_count = 0;
	real_point3d position;
	real_vector3d velocity = *old_velocity;
	real_point3d clipped_position = *old_position;
	real_vector3d clipped_velocity = *old_velocity;
	short clip_count = 0;
	short clip_indices[3];
	real_plane3d clip_plane;
	real_point3d clip_line_point;
	real_vector3d clip_line_vector;
	real_point3d clip_point;

	match_assert_valid_real_point3d("c:\\halo\\SOURCE\\physics\\collisions.c", 0x3AD, old_position);
	match_assert_valid_real_vector3d("c:\\halo\\SOURCE\\physics\\collisions.c", 0x3AE, old_velocity);
	match_assert("c:\\halo\\SOURCE\\physics\\collisions.c", 0x3AF, features->count[_collision_feature_sphere]<=MAXIMUM_COLLISION_FEATURES_PER_TEST);
	match_assert("c:\\halo\\SOURCE\\physics\\collisions.c", 0x3B0, features->count[_collision_feature_cylinder]<=MAXIMUM_COLLISION_FEATURES_PER_TEST);
	match_assert("c:\\halo\\SOURCE\\physics\\collisions.c", 0x3B1, features->count[_collision_feature_prism]<=MAXIMUM_COLLISION_FEATURES_PER_TEST);

	while (!(fabs(clipped_velocity.i) < _real_epsilon &&
		fabs(clipped_velocity.j) < _real_epsilon &&
		fabs(clipped_velocity.k) < _real_epsilon))
	{
		struct collision_plane *collision = &collisions[collision_count];

		match_assert("c:\\halo\\SOURCE\\physics\\collisions.c", 0x3BF, collision_count<maximum_collision_count);
		match_assert_valid_real_point3d("c:\\halo\\SOURCE\\physics\\collisions.c", 0x3C0, &clipped_position);
		match_assert_valid_real_vector3d("c:\\halo\\SOURCE\\physics\\collisions.c", 0x3C1, &clipped_velocity);

		if (collision_features_test_vector(features, &clipped_position, &clipped_velocity, collision))
		{
			short new_clip_indices[3];
			short new_clip_count;

			collision_count++;
			position = collision->point;
			scale_vector3d(&velocity, 1.0f - collision->t, &velocity);

			match_assert_valid_real_point3d("c:\\halo\\SOURCE\\physics\\collisions.c", 0x3CC, &position);
			match_assert_valid_real_vector3d("c:\\halo\\SOURCE\\physics\\collisions.c", 0x3CD, &velocity);
			match_vassert(
				"c:\\halo\\SOURCE\\physics\\collisions.c",
				0x3CE,
				valid_real_plane3d(&collision->plane),
				csprintf(
					temporary,
					"%s: assert_valid_real_plane3d(%f, %f, %f / %f)",
					"&collision->plane",
					collision->plane.n.i,
					collision->plane.n.j,
					collision->plane.n.k,
					collision->plane.d));
			match_assert("c:\\halo\\SOURCE\\physics\\collisions.c", 0x3D1, clip_count<3);

			new_clip_count = 1;
			new_clip_indices[0] = collision_count - 1;
			clip_plane = collisions[new_clip_indices[0]].plane;
			clip_velocity_to_plane(&velocity, &clip_plane, &clipped_velocity);
			clip_position_to_plane(&position, &clip_plane, &clipped_position);

			if (clip_count > 0)
			{
				if (dot_product3d(&clipped_velocity, &collisions[clip_indices[0]].plane.n) < -_real_epsilon &&
					line_from_planes3d(
						&collisions[new_clip_indices[0]].plane,
						&collisions[clip_indices[0]].plane,
						&clip_line_point,
						&clip_line_vector))
				{
					match_assert_valid_real_point3d("c:\\halo\\SOURCE\\physics\\collisions.c", 0x3E1, &clip_line_point);
					match_assert_valid_real_vector3d("c:\\halo\\SOURCE\\physics\\collisions.c", 0x3E2, &clip_line_vector);

					new_clip_count = 2;
					new_clip_indices[1] = clip_indices[0];
					clip_velocity_to_line(&velocity, &clip_line_point, &clip_line_vector, &clipped_velocity);
					clip_position_to_line(&position, &clip_line_point, &clip_line_vector, &clipped_position);

					if (clip_count > 1)
					{
						if (dot_product3d(&clipped_velocity, &collisions[clip_indices[1]].plane.n) < -_real_epsilon &&
							point_from_planes3d(
								&collisions[new_clip_indices[0]].plane,
								&collisions[new_clip_indices[1]].plane,
								&collisions[clip_indices[1]].plane,
								&clip_point))
						{
							match_assert_valid_real_point3d("c:\\halo\\SOURCE\\physics\\collisions.c", 0x3EE, &clip_point);

							new_clip_count = 3;
							new_clip_indices[2] = clip_indices[1];
							clipped_velocity.i = 0.0f;
							clipped_velocity.j = 0.0f;
							clipped_velocity.k = 0.0f;
							clipped_position = clip_point;
						}
					}
				}
				else if (clip_count > 1 &&
					dot_product3d(&clipped_velocity, &collisions[clip_indices[1]].plane.n) < -_real_epsilon &&
					line_from_planes3d(
						&collisions[new_clip_indices[0]].plane,
						&collisions[clip_indices[1]].plane,
						&clip_line_point,
						&clip_line_vector))
				{
					match_assert_valid_real_point3d("c:\\halo\\SOURCE\\physics\\collisions.c", 0x3FE, &clip_line_point);
					match_assert_valid_real_vector3d("c:\\halo\\SOURCE\\physics\\collisions.c", 0x3FF, &clip_line_vector);

					new_clip_count = 2;
					new_clip_indices[1] = clip_indices[1];
					clip_velocity_to_line(&velocity, &clip_line_point, &clip_line_vector, &clipped_velocity);
					clip_position_to_line(&position, &clip_line_point, &clip_line_vector, &clipped_position);
				}
			}

			match_assert_valid_real_point3d("c:\\halo\\SOURCE\\physics\\collisions.c", 0x40A, &clipped_position);
			match_assert_valid_real_vector3d("c:\\halo\\SOURCE\\physics\\collisions.c", 0x40B, &clipped_velocity);

			clip_count = new_clip_count;
			csmemcpy(clip_indices, new_clip_indices, clip_count * sizeof(short));
		}
		else
		{
			clipped_position = collision->point;
			match_assert_valid_real_point3d("c:\\halo\\SOURCE\\physics\\collisions.c", 0x418, &clipped_position);
			break;
		}

		if (collision_count >= maximum_collision_count)
		{
			break;
		}
	}

	*new_position = clipped_position;
	switch (clip_count)
	{
	case 0:
		*new_velocity = *old_velocity;
		break;

	case 1:
		match_vassert(
			"c:\\halo\\SOURCE\\physics\\collisions.c",
			0x428,
			valid_real_plane3d(&clip_plane),
			csprintf(
				temporary,
				"%s: assert_valid_real_plane3d(%f, %f, %f / %f)",
				"&clip_plane",
				clip_plane.n.i,
				clip_plane.n.j,
				clip_plane.n.k,
				clip_plane.d));
		clip_velocity_to_plane(old_velocity, &clip_plane, new_velocity);
		break;

	case 2:
		match_assert_valid_real_point3d("c:\\halo\\SOURCE\\physics\\collisions.c", 0x42D, &clip_line_point);
		match_assert_valid_real_vector3d("c:\\halo\\SOURCE\\physics\\collisions.c", 0x42E, &clip_line_vector);
		clip_velocity_to_line(old_velocity, &clip_line_point, &clip_line_vector, new_velocity);
		break;

	case 3:
		match_assert_valid_real_point3d("c:\\halo\\SOURCE\\physics\\collisions.c", 0x433, &clip_point);
		new_velocity->i = 0.0f;
		new_velocity->j = 0.0f;
		new_velocity->k = 0.0f;
		break;

	default:
		match_assert("c:\\halo\\SOURCE\\physics\\collisions.c", 0x438, !"unreachable");
	}

	match_assert_valid_real_point3d("c:\\halo\\SOURCE\\physics\\collisions.c", 0x43B, new_position);
	match_assert_valid_real_vector3d("c:\\halo\\SOURCE\\physics\\collisions.c", 0x43C, new_velocity);

	if (clip_count > 1 && collision_count < maximum_collision_count)
	{
		struct collision_plane *collision = &collisions[collision_count++];
		real minimum_k;
		short steepest_clip_index;
		short clip_index;

		collision->t = collisions[clip_indices[clip_count - 1]].t;
		collision->point = collisions[clip_indices[clip_count - 1]].point;
		collision->object_index = NONE;
		collision->surface_index = NONE;
		collision->flags = 0;
		collision->breakable_surface_index = 0;
		collision->material_index = NONE;

		minimum_k = 0.0f;
		steepest_clip_index = NONE;
		for (clip_index = 0; clip_index < clip_count; clip_index++)
		{
			struct collision_plane const *clip_collision = &collisions[clip_indices[clip_index]];

			if (clip_collision->plane.n.k < minimum_k)
			{
				minimum_k = clip_collision->plane.n.k;
				steepest_clip_index = clip_index;
			}
		}

		if (clip_count == 2)
		{
			if (steepest_clip_index != NONE)
			{
				struct collision_plane const *steepest = &collisions[clip_indices[steepest_clip_index]];

				if (steepest_clip_index == 0)
				{
					cross_product3d(&clip_line_vector, &steepest->plane.n, &collision->plane.n);
				}
				else
				{
					cross_product3d(&steepest->plane.n, &clip_line_vector, &collision->plane.n);
				}
			}
			else
			{
				COLLISION_POINT_FROM_LINE3D(
					(real_point3d const *)global_up3d,
					&clip_line_vector,
					-(clip_line_vector.k / magnitude_squared3d(&clip_line_vector)),
					(real_point3d *)&collision->plane.n);
			}

			if (normalize3d(&collision->plane.n) != 0.0f)
			{
				collision->plane.d = dot_product3d((real_vector3d *)&clip_line_point, &collision->plane.n);
			}
			else
			{
				collision_count--;
			}
		}
		else
		{
			if (steepest_clip_index != NONE)
			{
				struct collision_plane const *steepest = &collisions[clip_indices[steepest_clip_index]];

				COLLISION_POINT_FROM_LINE3D(
					(real_point3d const *)global_up3d,
					&steepest->plane.n,
					-steepest->plane.n.k,
					(real_point3d *)&collision->plane.n);
				if (normalize3d(&collision->plane.n) != 0.0f)
				{
					collision->plane.d = dot_product3d((real_vector3d *)&clip_point, &collision->plane.n);
				}
				else
				{
					collision_count--;
				}
			}
			else
			{
				collision->plane.n = *global_up3d;
				collision->plane.d = dot_product3d((real_vector3d *)&clip_point, &collision->plane.n);
			}
		}
	}

	match_assert_valid_real_point3d("c:\\halo\\SOURCE\\physics\\collisions.c", 0x497, new_position);
	match_assert_valid_real_vector3d("c:\\halo\\SOURCE\\physics\\collisions.c", 0x498, new_velocity);

	return collision_count;
}

short collision_move_pill(
	unsigned long flags,
	real_point3d const *position,
	real_vector3d const *velocity,
	real height,
	real radius,
	long ignore_object_index,
	real_point3d *clipped_position,
	real_vector3d *clipped_velocity,
	short maximum_collision_count,
	struct collision_plane *collisions)
{
	short result = FALSE;
	struct collision_feature_list features;
	real_point3d center;

	match_assert("c:\\halo\\SOURCE\\physics\\collisions.c", 1214, global_current_collision_user_depth < MAXIMUM_COLLISION_USER_STACK_DEPTH);
	global_current_collision_users[global_current_collision_user_depth++] = 7;

	center.x = position->x + velocity->i * 0.5f;
	center.y = position->y + velocity->j * 0.5f;
	center.z = height * 0.5f + (position->z + velocity->k * 0.5f);
#if defined(OXBOX_COLLISION_PROFILE)
	extern unsigned long long oxbox_cp_parts[2][12];
	extern int oxbox_cp_in_move;
	unsigned long long cp_t;

	oxbox_cp_in_move = 1;
#endif

#if defined(OXBOX_GATHER_REPEAT)
	/* (lab: a moving biped's gather sphere against the same biped's last one: oxbox_gr[0] gathers, [1] the same
	bits, [2..6] the new sphere inside the last grown by 1 mm, 1 cm, 5 cm, 10 cm, 25 cm, [7] farther or first, [8..15]
	the gathers' cycles in those groups) */
	extern unsigned long long oxbox_gr[16];
	static struct { long object_index; real_point3d center; real radius; } gr_last[64];
	unsigned long long gr_t0 = __builtin_ia32_rdtsc();
	int gr_group = 7;
	{
		real gr_radius = magnitude3d(velocity) * 0.5f + height * 0.5f + radius;
		int gr_slot = (int)(ignore_object_index & 63);

		if (gr_last[gr_slot].object_index == ignore_object_index)
		{
			if (gr_last[gr_slot].center.x == center.x && gr_last[gr_slot].center.y == center.y &&
				gr_last[gr_slot].center.z == center.z && gr_last[gr_slot].radius == gr_radius)
			{
				gr_group = 1;
			}
			else
			{
				real gr_reach = distance3d(&gr_last[gr_slot].center, &center) + gr_radius - gr_last[gr_slot].radius;

				gr_group = gr_reach <= 0.001f ? 2 : gr_reach <= 0.01f ? 3 : gr_reach <= 0.05f ? 4 :
					gr_reach <= 0.1f ? 5 : gr_reach <= 0.25f ? 6 : 7;
			}
		}
		gr_last[gr_slot].object_index = ignore_object_index;
		gr_last[gr_slot].center = center;
		gr_last[gr_slot].radius = gr_radius;
		oxbox_gr[0]++;
		oxbox_gr[gr_group]++;
	}
#define GR_DONE() oxbox_gr[8 + gr_group] += __builtin_ia32_rdtsc() - gr_t0;
#else
#define GR_DONE()
#endif
#if defined(HALO_XBOX_TARGET)
	/* oxbox (v1.323): the level's part of this gather kept for this object (collision_bsp.c): one that stands still
	asks the same sphere next tick */
	collision_bsp_sphere_kept_owner = ignore_object_index;
#endif
	if (collision_get_features_in_sphere(
		flags,
		&center,
		magnitude3d(velocity) * 0.5f + height * 0.5f + radius,
		height,
		radius,
		ignore_object_index,
		&features))
	{
#if defined(HALO_XBOX_TARGET)
		collision_bsp_sphere_kept_owner = NONE;
#endif
		GR_DONE()
#if defined(OXBOX_COLLISION_PROFILE)
		oxbox_cp_in_move = 0;
		cp_t = __builtin_ia32_rdtsc();
#endif
		result = collision_move_point(
			position,
			velocity,
			&features,
			clipped_position,
			clipped_velocity,
			maximum_collision_count,
			collisions);
#if defined(OXBOX_COLLISION_PROFILE)
		oxbox_cp_parts[0][6] += __builtin_ia32_rdtsc() - cp_t;
		oxbox_cp_parts[0][7]++;
#endif
	}
	else
	{
#if defined(HALO_XBOX_TARGET)
		collision_bsp_sphere_kept_owner = NONE;
#endif
		GR_DONE()
		add_vectors3d(
			(real_vector3d const *)position,
			velocity,
			(real_vector3d *)clipped_position);
		*clipped_velocity = *velocity;
	}

#if defined(OXBOX_COLLISION_PROFILE)
	oxbox_cp_in_move = 0;
#endif
	match_assert("c:\\halo\\SOURCE\\physics\\collisions.c", 1230, global_current_collision_user_depth > 1);
	--global_current_collision_user_depth;

	return result;
}

/* ---------- private code */

static boolean object_test_point(
	long object_index,
	unsigned long flags,
	real_point3d const *point,
	long ignore_object_index)
{
	do
	{
		struct object_datum const *object = object_get(object_index);

		if (object_index != ignore_object_index &&
			!(object->object.flags & FLAG(_object_invisible_bit)))
		{
			long object_type = object->object.type;

			if ((flags & FLAG(object_type + _collision_test_objects_first_type_bit)) &&
				point_in_sphere(point, &object->object.bounding_sphere_center, object->object.bounding_sphere_radius))
			{
				boolean hit;

				if (TEST_FLAG(_object_mask_vehicle, object_type) &&
					(flags & FLAG(_collision_test_use_vehicle_physics_bit)))
				{
					struct physics_instance instance;

					hit = physics_instance_new(&instance, object_index) &&
						physics_test_point(&instance, point);
				}
				else
				{
					struct collision_model_instance instance;

					hit = collision_model_instance_new(&instance, object_index) &&
						collision_model_test_point(&instance, point);
				}

				if (hit)
				{
					return TRUE;
				}

				if (object->object.first_child_object_index != NONE &&
					object_test_point(
						object->object.first_child_object_index,
						flags,
						point,
						ignore_object_index))
				{
					return TRUE;
				}
			}
		}

		object_index = object->object.next_object_index;
	}
	while (object_index != NONE);

	return FALSE;
}

static boolean object_test_vector(
	long object_index,
	unsigned long flags,
	unsigned long bsp_flags,
	real_point3d const *point,
	real_vector3d const *vector,
	long ignore_object_index,
	struct collision_result *collision)
{
	boolean hit = FALSE;

	do
	{
		struct object_datum const *object = object_get(object_index);

		if (object_index != ignore_object_index &&
			!TEST_FLAG(object->object.flags, _object_invisible_bit) &&
			TEST_FLAG(flags, object->object.type + _collision_test_objects_first_type_bit) &&
			fast_vector_intersects_sphere(
				point,
				vector,
				&object->object.bounding_sphere_center,
				(object->object.bounding_sphere_radius)))
		{
			if (TEST_FLAG(_object_mask_vehicle, object->object.type) &&
				TEST_FLAG(flags, _collision_test_use_vehicle_physics_bit))
			{
				struct physics_instance instance;
				struct physics_test_vector_result result;

				if (physics_instance_new(&instance, object_index) &&
					physics_test_vector(&instance, point, vector, &result) &&
					collision->t > result.t)
				{
					collision->type = _collision_result_object;
					collision->t = result.t;
					collision->plane = result.plane;
					collision->material_type = NONE;
					collision->object_index = object_index;
					collision->region_index = NONE;
					collision->node_index = NONE;
					collision->bsp_index = NONE;
					collision->surface_index = NONE;
					collision->plane_designator = NONE;
					collision->flags = 0;
					collision->breakable_surface_index = 0;
					collision->material_index = NONE;
					hit = TRUE;
				}
			}
			else
			{
				struct collision_model_instance instance;
				struct collision_model_test_vector_result result;

				if (collision_model_instance_new(&instance, object_index) &&
					collision_model_test_vector(&instance, bsp_flags, point, vector, &result) &&
					collision->t > result.bsp_result.t)
				{
					collision->type = _collision_result_object;
					collision->t = result.bsp_result.t;
					matrix4x3_transform_plane(
						&instance.matrices[result.node_index],
						result.bsp_result.plane,
						&collision->plane);
					if (result.bsp_result.plane_designator & LONG_MIN)
					{
						plane3d_negate(&collision->plane, &collision->plane);
					}

					collision->material_type = (short)collision_model_get_material_type(
						instance.model,
						result.bsp_result.material_index);
					collision->object_index = object_index;
					collision->region_index = result.region_index;
					collision->node_index = result.node_index;
					collision->bsp_index = result.bsp_index;
					collision->surface_index = result.bsp_result.surface_index;
					collision->plane_designator = result.bsp_result.plane_designator;
					collision->flags = result.bsp_result.flags;
					collision->breakable_surface_index = result.bsp_result.breakable_surface_index;
					collision->material_index = result.bsp_result.material_index;
					hit = TRUE;
				}
			}

			if (object->object.first_child_object_index != NONE &&
				object_test_vector(
					object->object.first_child_object_index,
					flags,
					bsp_flags,
					point,
					vector,
					ignore_object_index,
					collision))
			{
				hit = TRUE;
			}
		}

		object_index = object->object.next_object_index;
	}
	while (object_index != NONE);

	return hit;
}

static void object_get_features_in_sphere(
	unsigned long flags,
	long object_index,
	real_point3d const *center,
	real radius,
	real height,
	real width,
	long ignore_object_index,
	struct collision_feature_list *features)
{
	do
	{
		struct object_datum *object = object_get(object_index);

		if (object_index != ignore_object_index &&
			!TEST_FLAG(object->object.flags, _object_invisible_bit) &&
			!TEST_FLAG(object->object.flags, _object_no_collisions_bit) &&
			(!TEST_FLAG(object->object.damage_flags, _object_dead_bit) ||
				object->object.type != _object_type_biped))
		{
			real reach = object->object.bounding_sphere_radius;

			reach += radius;
			if (point_in_sphere(
				center,
				&object->object.bounding_sphere_center,
				reach))
			{
				if (TEST_FLAG(flags, object->object.type + _collision_test_objects_first_type_bit))
				{
					switch (object->object.type)
					{
					case _object_type_biped:
						{
							struct biped_datum *biped = (struct biped_datum *)object;

							if ((!TEST_FLAG(flags, _collision_test_skip_passthrough_bipeds_bit) ||
								!TEST_FLAG(biped->biped.flags, _biped_movement_passes_through_bipeds_bit)) &&
								/* port: (nor a player's, to a player in a co-op
								game without player collisions) */
								(!TEST_FLAG(flags, _collision_test_skip_player_bipeds_bit) ||
									biped->unit.player_index == NONE) &&
								(object->object.parent_object_index == NONE ||
									biped->unit.parent_seat_index == NONE))
							{
								real_point3d base;
								real pill_height;
								real pill_width;

								biped_get_physics_pill(
									object_index,
									&base,
									&pill_height,
									&pill_width);
								base.z += pill_height;
								collision_features_from_point(
									&base,
									pill_height + height,
									pill_width + width,
									object_index,
									NONE,
									0,
									(byte)NONE,
									NONE,
									features);
							}
						}
						break;

					case _object_type_vehicle:
					case _object_type_scenery:
					case _object_type_machine:
					case _object_type_control:
						if (TEST_FLAG(_object_mask_vehicle, object->object.type) &&
							TEST_FLAG(flags, _collision_test_use_vehicle_physics_bit))
						{
							struct physics_instance instance;

							if (physics_instance_new(&instance, object_index))
							{
								physics_get_features_in_sphere(
									&instance,
									center,
									radius,
									height,
									width,
									features);
							}
						}
						else
						{
							struct collision_model_instance instance;

							if (collision_model_instance_new(&instance, object_index))
							{
								collision_model_get_features_in_sphere(
									&instance,
									center,
									radius,
									height,
									width,
									features);
							}
						}
						break;
					}
				}

				if (object->object.first_child_object_index != NONE)
				{
					object_get_features_in_sphere(
						flags,
						object->object.first_child_object_index,
						center,
						radius,
						height,
						width,
						ignore_object_index,
						features);
				}
			}
		}

		object_index = object->object.next_object_index;
	}
	while (object_index != NONE);

	return;
}

static void collision_fix_pill_nudge_collision(
	unsigned long flags,
	real_point3d const *point,
	real_vector3d const *vector,
	long ignore_object_index,
	struct collision_plane *collision)
{
	if (collision->t > 0.0f)
	{
		real_point3d *contact = &collision->point;

#if defined(OXBOX_COLLISION_PROFILE)
		extern unsigned long long oxbox_cp_fix[10];
		unsigned long long cp_n = __builtin_ia32_rdtsc();
#endif
		do
		{
			real t;

#if defined(OXBOX_COLLISION_PROFILE)
			oxbox_cp_fix[6]++;
#endif
			if (!collision_test_point(flags, contact, ignore_object_index))
			{
				break;
			}

			t = collision->t - 0.03125f;
			collision->t = t;
			contact->x = vector->i * t + point->x;
			contact->y = vector->j * t + point->y;
			contact->z = vector->k * t + point->z;
		}
		while (collision->t > 0.0f);
#if defined(OXBOX_COLLISION_PROFILE)
		oxbox_cp_fix[7] += __builtin_ia32_rdtsc() - cp_n;
#endif
	}

	if (collision->t <= 0.0f)
	{
		collision->point = *point;
	}

	return;
}

#if defined(OXBOX_COLLISION_PROFILE)
extern int oxbox_cp_depth;
void oxbox_cp_note(int kind, unsigned long caller, unsigned long caller2, unsigned long long cycles);
#undef collision_test_vector
boolean cp_inner_collision_test_vector(unsigned long flags, real_point3d const *point, real_vector3d const *vector, long ignore_object_index, struct collision_result *collision);
boolean collision_test_vector(unsigned long flags, real_point3d const *point, real_vector3d const *vector, long ignore_object_index, struct collision_result *collision)
{
	unsigned long long t0 = __builtin_ia32_rdtsc();
	boolean cp_result;

	oxbox_cp_depth++;
	cp_result = cp_inner_collision_test_vector(flags, point, vector, ignore_object_index, collision);
	if (!--oxbox_cp_depth)
		oxbox_cp_note(0, (unsigned long)__builtin_return_address(0), (unsigned long)__builtin_return_address(1),
			__builtin_ia32_rdtsc() - t0);
	return cp_result;
}
#undef collision_get_features_in_sphere
boolean cp_inner_collision_get_features_in_sphere(unsigned long flags, real_point3d const *center, real radius, real height, real width, long ignore_object_index, struct collision_feature_list *features);
boolean collision_get_features_in_sphere(unsigned long flags, real_point3d const *center, real radius, real height, real width, long ignore_object_index, struct collision_feature_list *features)
{
	unsigned long long t0 = __builtin_ia32_rdtsc();
	boolean cp_result;

	oxbox_cp_depth++;
	cp_result = cp_inner_collision_get_features_in_sphere(flags, center, radius, height, width, ignore_object_index, features);
	if (!--oxbox_cp_depth)
		oxbox_cp_note(1, (unsigned long)__builtin_return_address(0), (unsigned long)__builtin_return_address(1),
			__builtin_ia32_rdtsc() - t0);
	return cp_result;
}
#undef collision_test_sphere
boolean cp_inner_collision_test_sphere(real_point3d const *center, real radius, long ignore_object_index);
boolean collision_test_sphere(real_point3d const *center, real radius, long ignore_object_index)
{
	unsigned long long t0 = __builtin_ia32_rdtsc();
	boolean cp_result;

	oxbox_cp_depth++;
	cp_result = cp_inner_collision_test_sphere(center, radius, ignore_object_index);
	if (!--oxbox_cp_depth)
		oxbox_cp_note(2, (unsigned long)__builtin_return_address(0), (unsigned long)__builtin_return_address(1),
			__builtin_ia32_rdtsc() - t0);
	return cp_result;
}
#undef collision_test_point
boolean cp_inner_collision_test_point(unsigned long flags, real_point3d const *point, long ignore_object_index);
boolean collision_test_point(unsigned long flags, real_point3d const *point, long ignore_object_index)
{
	unsigned long long t0 = __builtin_ia32_rdtsc();
	boolean cp_result;

	oxbox_cp_depth++;
	cp_result = cp_inner_collision_test_point(flags, point, ignore_object_index);
	if (!--oxbox_cp_depth)
		oxbox_cp_note(3, (unsigned long)__builtin_return_address(0), (unsigned long)__builtin_return_address(1),
			__builtin_ia32_rdtsc() - t0);
	return cp_result;
}
#undef collision_test_pill
boolean cp_inner_collision_test_pill(unsigned long flags, real_point3d const *point, real_vector3d const *vector, real radius, long ignore_object_index, struct collision_result *collision);
boolean collision_test_pill(unsigned long flags, real_point3d const *point, real_vector3d const *vector, real radius, long ignore_object_index, struct collision_result *collision)
{
	unsigned long long t0 = __builtin_ia32_rdtsc();
	boolean cp_result;

	oxbox_cp_depth++;
	cp_result = cp_inner_collision_test_pill(flags, point, vector, radius, ignore_object_index, collision);
	if (!--oxbox_cp_depth)
		oxbox_cp_note(4, (unsigned long)__builtin_return_address(0), (unsigned long)__builtin_return_address(1),
			__builtin_ia32_rdtsc() - t0);
	return cp_result;
}
#undef collision_move_sphere
short cp_inner_collision_move_sphere(unsigned long flags, real_point3d const *position, real_vector3d const *velocity, real radius, long ignore_object_index, real_point3d *clipped_position, real_vector3d *clipped_velocity, short maximum_collision_count, struct collision_plane *collisions);
short collision_move_sphere(unsigned long flags, real_point3d const *position, real_vector3d const *velocity, real radius, long ignore_object_index, real_point3d *clipped_position, real_vector3d *clipped_velocity, short maximum_collision_count, struct collision_plane *collisions)
{
	unsigned long long t0 = __builtin_ia32_rdtsc();
	short cp_result;

	oxbox_cp_depth++;
	cp_result = cp_inner_collision_move_sphere(flags, position, velocity, radius, ignore_object_index, clipped_position, clipped_velocity, maximum_collision_count, collisions);
	if (!--oxbox_cp_depth)
		oxbox_cp_note(5, (unsigned long)__builtin_return_address(0), (unsigned long)__builtin_return_address(1),
			__builtin_ia32_rdtsc() - t0);
	return cp_result;
}
#undef collision_move_point
short cp_inner_collision_move_point(real_point3d const *old_position, real_vector3d const *old_velocity, struct collision_feature_list const *features, real_point3d *new_position, real_vector3d *new_velocity, short maximum_collision_count, struct collision_plane *collisions);
short collision_move_point(real_point3d const *old_position, real_vector3d const *old_velocity, struct collision_feature_list const *features, real_point3d *new_position, real_vector3d *new_velocity, short maximum_collision_count, struct collision_plane *collisions)
{
	unsigned long long t0 = __builtin_ia32_rdtsc();
	short cp_result;

	oxbox_cp_depth++;
	cp_result = cp_inner_collision_move_point(old_position, old_velocity, features, new_position, new_velocity, maximum_collision_count, collisions);
	if (!--oxbox_cp_depth)
		oxbox_cp_note(6, (unsigned long)__builtin_return_address(0), (unsigned long)__builtin_return_address(1),
			__builtin_ia32_rdtsc() - t0);
	return cp_result;
}
#undef collision_move_pill
short cp_inner_collision_move_pill(unsigned long flags, real_point3d const *position, real_vector3d const *velocity, real height, real radius, long ignore_object_index, real_point3d *clipped_position, real_vector3d *clipped_velocity, short maximum_collision_count, struct collision_plane *collisions);
short collision_move_pill(unsigned long flags, real_point3d const *position, real_vector3d const *velocity, real height, real radius, long ignore_object_index, real_point3d *clipped_position, real_vector3d *clipped_velocity, short maximum_collision_count, struct collision_plane *collisions)
{
	unsigned long long t0 = __builtin_ia32_rdtsc();
	short cp_result;

	oxbox_cp_depth++;
	cp_result = cp_inner_collision_move_pill(flags, position, velocity, height, radius, ignore_object_index, clipped_position, clipped_velocity, maximum_collision_count, collisions);
	if (!--oxbox_cp_depth)
		oxbox_cp_note(7, (unsigned long)__builtin_return_address(0), (unsigned long)__builtin_return_address(1),
			__builtin_ia32_rdtsc() - t0);
	return cp_result;
}
#undef collision_objects_in_sphere
short cp_inner_collision_objects_in_sphere(unsigned long flags, real_point3d const *center, real radius, long ignore_object_index, long *object_indices, short maximum_count);
short collision_objects_in_sphere(unsigned long flags, real_point3d const *center, real radius, long ignore_object_index, long *object_indices, short maximum_count)
{
	unsigned long long t0 = __builtin_ia32_rdtsc();
	short cp_result;

	oxbox_cp_depth++;
	cp_result = cp_inner_collision_objects_in_sphere(flags, center, radius, ignore_object_index, object_indices, maximum_count);
	if (!--oxbox_cp_depth)
		oxbox_cp_note(8, (unsigned long)__builtin_return_address(0), (unsigned long)__builtin_return_address(1),
			__builtin_ia32_rdtsc() - t0);
	return cp_result;
}
#undef collision_fix_pill
boolean cp_inner_collision_fix_pill(unsigned long flags, real_point3d const *old_position, real distance, real height, real width, long ignore_object_index, real_point3d *new_position);
boolean collision_fix_pill(unsigned long flags, real_point3d const *old_position, real distance, real height, real width, long ignore_object_index, real_point3d *new_position)
{
	unsigned long long t0 = __builtin_ia32_rdtsc();
	boolean cp_result;

	oxbox_cp_depth++;
	cp_result = cp_inner_collision_fix_pill(flags, old_position, distance, height, width, ignore_object_index, new_position);
	if (!--oxbox_cp_depth)
		oxbox_cp_note(9, (unsigned long)__builtin_return_address(0), (unsigned long)__builtin_return_address(1),
			__builtin_ia32_rdtsc() - t0);
	return cp_result;
}
#endif
