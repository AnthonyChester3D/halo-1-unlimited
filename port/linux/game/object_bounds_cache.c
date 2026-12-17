/*
OBJECT_BOUNDS_CACHE.C

The objects' bounding spheres packed by absolute index, so collision's object
loops (collisions.c) pass over the objects of a crowded cluster that are far
from a sphere, or that a vector misses, without reading each one. Written by
their only writer (object_compute_node_matrices); an entry counts only for its
datum index and until the game state is next replaced (game_state.c). The
same tests on the same values: what the loops find does not change. (Kept out
of the game state, whose layout the saved games share.) v1.214: the Xbox has
it too, its copy in memory the AI's pools leave unused on the map.
*/

#include "cseries.h"
#include "math/real_math.h"
#include "objects/objects.h"

#if defined(HALO_XBOX_TARGET)
#include <string.h>

/* oxbox (v1.214): the copy lives in the room the AI's pools leave on a map that doesn't need it (cache_files.c, after
the host's damage checks: object_bounds_cache_memory), 20 bytes an object (40 KB). v1.319: a map whose AI leaves no
room (a campaign level) gets 40 KB of pages of its own while at least OBJECT_BOUNDS_LEAST_FREE_KB stays free, given
back when the map closes (the console's a50/b30 fights: a moving body's gather tested ~110 far scenery objects in
full, ~8% of the processor); with neither, every object is read as before. No epoch: invalidating fills the entries
with NONE */
struct object_bounds
{
	long object_index;
	real_point3d center;
	real radius;
};

static struct object_bounds *object_bounds;
static void *object_bounds_pages;

void *oxbox_pages_take(unsigned long bytes);
void oxbox_pages_free(void *base);
unsigned long oxbox_free_kb(void);

#define OBJECT_BOUNDS_LEAST_FREE_KB 512

void object_bounds_cache_map_closing(
	void)
{
	object_bounds = NULL;
	if (object_bounds_pages)
	{
		oxbox_pages_free(object_bounds_pages);
		object_bounds_pages = NULL;
	}
}

void object_bounds_cache_invalidate(
	void)
{
	if (object_bounds)
		memset(object_bounds, 0xFF, MAXIMUM_OBJECTS_PER_MAP * sizeof(struct object_bounds));
}

void object_bounds_cache_memory(
	void **idle,
	long *idle_size)
{
	long size = (long)((MAXIMUM_OBJECTS_PER_MAP * sizeof(struct object_bounds) + 0xFFF) & ~0xFFFUL);

	object_bounds_cache_map_closing();
	if (idle && *idle && *idle_size >= size)
	{
		object_bounds = (struct object_bounds *)*idle;
		*idle = (byte *)*idle + size;
		*idle_size -= size;
	}
#if !defined(OXBOX_LAB_NO_BOUNDS_PAGES)   /* (lab: v1.318's rule, for a before-and-after) */
	else if (idle && oxbox_free_kb() >= OBJECT_BOUNDS_LEAST_FREE_KB + (unsigned long)size / 1024)
	{
		object_bounds = (struct object_bounds *)(object_bounds_pages = oxbox_pages_take((unsigned long)size));
	}
#endif
	object_bounds_cache_invalidate();
}

void object_bounds_cache_update(
	long object_index,
	real_point3d const *center,
	real radius)
{
	struct object_bounds *bounds;

	if (!object_bounds)
		return;
	bounds = &object_bounds[DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index)];
	bounds->object_index = object_index;
	bounds->center = *center;
	bounds->radius = radius;
}

boolean object_bounds_cache_out_of_reach(
	long object_index,
	real_point3d const *point,
	real radius)
{
	struct object_bounds const *bounds;

	if (!object_bounds)
		return FALSE;
	bounds = &object_bounds[DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index)];
	return bounds->object_index == object_index && !point_in_sphere(point, &bounds->center, bounds->radius + radius);
}

/* whether the vector is known to miss the object's bounding sphere (object_test_vector's own first test, on the
copy); FALSE when it is not known */
boolean object_bounds_cache_missed_by_vector(
	long object_index,
	real_point3d const *point,
	real_vector3d const *vector)
{
	struct object_bounds const *bounds;

	if (!object_bounds)
		return FALSE;
	bounds = &object_bounds[DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index)];
	return bounds->object_index == object_index &&
		!fast_vector_intersects_sphere(point, vector, &bounds->center, bounds->radius);
}
#else
struct object_bounds
{
	long object_index;
	long epoch;
	real_point3d center;
	real radius;
};

static struct object_bounds object_bounds[MAXIMUM_OBJECTS_PER_MAP];
static long object_bounds_epoch = 1;

void object_bounds_cache_update(
	long object_index,
	real_point3d const *center,
	real radius)
{
	struct object_bounds *bounds = &object_bounds[DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index)];

	bounds->object_index = object_index;
	bounds->epoch = object_bounds_epoch;
	bounds->center = *center;
	bounds->radius = radius;
}

void object_bounds_cache_invalidate(
	void)
{
	object_bounds_epoch++;
}

/* whether the object's bounding sphere is known to be out of the reach of
the point (collision's own test on the copy); FALSE when it is not known */
boolean object_bounds_cache_out_of_reach(
	long object_index,
	real_point3d const *point,
	real radius)
{
	struct object_bounds const *bounds = &object_bounds[DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index)];

	return bounds->object_index == object_index && bounds->epoch == object_bounds_epoch &&
		!point_in_sphere(point, &bounds->center, bounds->radius + radius);
}

/* whether the vector from the point is known to miss the object's bounding
sphere (collision's own test on the copy); FALSE when it is not known */
boolean object_bounds_cache_missed_by_vector(
	long object_index,
	real_point3d const *point,
	real_vector3d const *vector)
{
	struct object_bounds const *bounds = &object_bounds[DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index)];

	return bounds->object_index == object_index && bounds->epoch == object_bounds_epoch &&
		!fast_vector_intersects_sphere(point, vector, &bounds->center, bounds->radius);
}
#endif
