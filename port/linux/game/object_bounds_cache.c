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
#include <stddef.h>

/* oxbox (v1.214): the copy lives in the room the AI's pools leave on a map that doesn't need it (cache_files.c, after
the host's damage checks: object_bounds_cache_memory), 20 bytes an object (40 KB). v1.319: a map whose AI leaves no
room (a campaign level) gets pages of its own (60 KB with v1.322's kept lists) while at least
OBJECT_BOUNDS_LEAST_FREE_KB stays free, given back when the map closes (the console's a50/b30 fights: a moving body's gather tested ~110 far scenery objects in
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

/* oxbox (v1.322): the objects of a cluster as a vector test last walked them (collisions.c), each with its entry
here, kept after the copy until anything changes: an object's bounding sphere (object_bounds_cache_update), an
object joining or leaving a cluster's list (cluster_partitions.c: object_bounds_cache_moved) or the game state
(invalidate). The AI's lines of sight (the console's a50/b30 fights: ~100 K cycles a ray, most of it walking the
clusters' ~60 objects) cross the same clusters with nothing moved between them ~95% of the time, the sounds'
obstruction ~75%: the second walk keeps the list, the rest read it. The same objects in the same order with the
same spheres: what the test finds does not change */
#define CLUSTER_LISTS_SLOTS 16
#define CLUSTER_LISTS_BYTES 0x5000

struct cluster_list_slot
{
	short cluster_index;
	short count;   /* (-1 walked once, -2 being written or no room) */
	short first;
	short unused;
};

struct cluster_lists
{
	unsigned long generation;
	short slots_used;
	short entries_used;
	short recording;   /* (the slot being written, NONE) */
	short unused;
	struct cluster_list_slot slots[CLUSTER_LISTS_SLOTS];
	struct object_bounds entries[1];
};

#define CLUSTER_LISTS_ENTRIES \
	((short)((CLUSTER_LISTS_BYTES - offsetof(struct cluster_lists, entries)) / sizeof(struct object_bounds)))

static struct cluster_lists *cluster_lists;
static unsigned long objects_generation;

void *oxbox_pages_take(unsigned long bytes);
void oxbox_pages_free(void *base);
unsigned long oxbox_free_kb(void);

#define OBJECT_BOUNDS_LEAST_FREE_KB 512

void object_bounds_cache_map_closing(
	void)
{
	object_bounds = NULL;
	cluster_lists = NULL;
	if (object_bounds_pages)
	{
		oxbox_pages_free(object_bounds_pages);
		object_bounds_pages = NULL;
	}
}

void object_bounds_cache_moved(
	void)
{
	objects_generation++;
}

void object_bounds_cache_invalidate(
	void)
{
	objects_generation++;
	if (object_bounds)
		memset(object_bounds, 0xFF, MAXIMUM_OBJECTS_PER_MAP * sizeof(struct object_bounds));
}

void object_bounds_cache_memory(
	void **idle,
	long *idle_size)
{
	long bounds_size = (long)((MAXIMUM_OBJECTS_PER_MAP * sizeof(struct object_bounds) + 0xFFF) & ~0xFFFUL);
	long size = bounds_size + CLUSTER_LISTS_BYTES;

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
#if !defined(OXBOX_LAB_NO_CLUSTER_LISTS)   /* (lab: every vector test walks, as v1.321) */
	if (object_bounds)
	{
		cluster_lists = (struct cluster_lists *)((byte *)object_bounds + bounds_size);
		cluster_lists->generation = objects_generation - 1;
		cluster_lists->recording = NONE;
	}
#endif
	object_bounds_cache_invalidate();
}

/* the cluster's kept list and its count; NULL when there's none, and then *count 1 asks the caller to write this
walk's objects into one (object_bounds_cache_cluster_list_add each, then _end), 0 not */
struct object_bounds const *object_bounds_cache_cluster_list(
	short cluster_index,
	short *count)
{
	struct cluster_lists *lists = cluster_lists;
	struct cluster_list_slot *slot;
	short k;

	*count = 0;
	if (!lists)
		return NULL;
	if (lists->generation != objects_generation)
	{
		lists->generation = objects_generation;
		lists->slots_used = 0;
		lists->entries_used = 0;
	}
	lists->recording = NONE;
	for (k = 0; k < lists->slots_used; k++)
	{
		slot = &lists->slots[k];
		if (slot->cluster_index == cluster_index)
		{
			if (slot->count >= 0)
			{
				*count = slot->count;
				return &lists->entries[slot->first];
			}
			if (slot->count == -1)
			{
				slot->count = -2;
				slot->first = lists->entries_used;
				lists->recording = k;
				*count = 1;
			}
			return NULL;
		}
	}
	if (lists->slots_used < CLUSTER_LISTS_SLOTS)
	{
		slot = &lists->slots[lists->slots_used++];
		slot->cluster_index = cluster_index;
		slot->count = -1;
	}
	return NULL;
}

void object_bounds_cache_cluster_list_add(
	long object_index)
{
	struct cluster_lists *lists = cluster_lists;
	struct object_bounds *entry;

	if (lists->recording == NONE)
		return;
	if (lists->entries_used >= CLUSTER_LISTS_ENTRIES)
	{
		lists->recording = NONE;
		return;
	}
	entry = &lists->entries[lists->entries_used++];
	*entry = object_bounds[DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index)];
	if (entry->object_index != object_index)
	{
		/* (not in the copy: tested in full each time, as the walk does) */
		entry->object_index = object_index;
		entry->radius = -1.0f;
	}
}

void object_bounds_cache_cluster_list_end(
	void)
{
	struct cluster_lists *lists = cluster_lists;

	if (lists && lists->recording != NONE)
	{
		if (lists->generation == objects_generation)
		{
			struct cluster_list_slot *slot = &lists->slots[lists->recording];

			slot->count = lists->entries_used - slot->first;
		}
		lists->recording = NONE;
	}
}

void object_bounds_cache_update(
	long object_index,
	real_point3d const *center,
	real radius)
{
	struct object_bounds *bounds;

#if defined(OXBOX_VECTOR_SPLIT)
	{
		extern unsigned long oxbox_vs_generation;

		oxbox_vs_generation++;
	}
#endif
	objects_generation++;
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

/* port (v1.322): every object's sphere copied in again once a game state is loaded (a checkpoint gone back to, a saved
moment), from the objects themselves: the load cleared the copy (its entries were the game state before), and an
object that doesn't move (most scenery) never writes its entry again, so until the next map the loops read each of
them in full (v1.319's console test of the saved fights measured the copy so: nearly empty) */
void object_bounds_cache_refill(
	void)
{
	struct object_iterator iterator;
	struct object_datum *object;

#if defined(HALO_XBOX_TARGET)
	if (!object_bounds)
		return;
#endif
	object_iterator_new(&iterator, 0xFFFFFFFFUL, 0);
	while ((object = (struct object_datum *)object_iterator_next(&iterator)) != NULL)
	{
		object_bounds_cache_update(iterator.index, &object->object.bounding_sphere_center,
			object->object.bounding_sphere_radius);
	}
}
