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

/* oxbox (v1.322, v1.323): a cluster's objects (collideable_object_cluster_partition's list for it, in its order) kept
here for collision's object loops (collisions.c), each with a copy of its entry above. v1.322 walked the list again
whenever anything moved; v1.323 follows every change to the list instead (cluster_partitions.c tells: an object put
first in it, object_bounds_cache_cluster_joined, or taken out, _left), so a kept list is the list, always, and only
the copies are made again (from the entries above, not by walking it: object_bounds_cache_cluster_list) once a
sphere has changed (objects_generation). A moving body's gather (~130 objects in an a50 fight's cluster) and the
bullets' tests read it then too, not only the AI's lines of sight. Same objects, same order, same spheres: what a
test finds does not change. KEPT_SLOTS clusters, the least recently used one given up for a new one; a cluster with
more objects than a slot holds isn't kept (count TOO_MANY until its slot is taken) */
enum
{
	KEPT_SLOTS = 8,
	KEPT_ENTRIES = 192,
	KEPT_EMPTY = -1,
	KEPT_TOO_MANY = -2
};

struct kept_slot
{
	short cluster_index;
	short count;   /* (KEPT_EMPTY, KEPT_TOO_MANY or the objects) */
	unsigned long generation;   /* (objects_generation when the copies were made) */
	unsigned long used;
	struct object_bounds entries[KEPT_ENTRIES];
};

#define CLUSTER_LISTS_BYTES ((long)((KEPT_SLOTS * sizeof(struct kept_slot) + 15) & ~15UL))

static struct kept_slot *kept_slots;
static unsigned long kept_clock;
static unsigned long objects_generation;

void *oxbox_pages_take(unsigned long bytes);
void oxbox_pages_free(void *base);
/* (collision_bsp.c, v1.323: the level's kept sphere tests live after the kept cluster lists) */
unsigned long collision_bsp_sphere_kept_bytes(void);
void collision_bsp_sphere_kept_room(void *room);
void collision_bsp_spheres_forget(void);
unsigned long oxbox_free_kb(void);

#define OBJECT_BOUNDS_LEAST_FREE_KB 512

void object_bounds_cache_map_closing(
	void)
{
	object_bounds = NULL;
	kept_slots = NULL;
	collision_bsp_sphere_kept_room(NULL);
	if (object_bounds_pages)
	{
		oxbox_pages_free(object_bounds_pages);
		object_bounds_pages = NULL;
	}
}


void object_bounds_cache_lists_forget(void);

void object_bounds_cache_invalidate(
	void)
{
	objects_generation++;
	/* (v1.323: a load or a new map: the level's kept sphere tests too) */
	collision_bsp_spheres_forget();
	if (object_bounds)
		memset(object_bounds, 0xFF, MAXIMUM_OBJECTS_PER_MAP * sizeof(struct object_bounds));
	/* (the clusters' lists were read or made anew: kept ones are made again when next asked) */
	object_bounds_cache_lists_forget();
}

/* (also cluster_partitions.c: the lists emptied for a new map or the map starting over) */
void object_bounds_cache_lists_forget(
	void)
{
	short k;

	if (kept_slots)
	{
		for (k = 0; k < KEPT_SLOTS; k++)
		{
			kept_slots[k].cluster_index = NONE;
			kept_slots[k].count = KEPT_EMPTY;
			kept_slots[k].used = 0;
		}
	}
}

void object_bounds_cache_memory(
	void **idle,
	long *idle_size)
{
	long bounds_size = (long)((MAXIMUM_OBJECTS_PER_MAP * sizeof(struct object_bounds) + 0xFFF) & ~0xFFFUL);
	long size = (long)(((unsigned long)bounds_size + CLUSTER_LISTS_BYTES +
		((collision_bsp_sphere_kept_bytes() + 15) & ~15UL) + 0xFFF) & ~0xFFFUL);
	/* (from the AI's idle room, whole 16 KB pages, as the host's damage checks take: what follows there is the texture
	cache's, its pages counted from the room's start, its textures needing the graphics chip's alignment, and the
	room made write-combined a whole processor page at a time. v1.323's first build took 99,424 bytes: every console
	hosting a multiplayer game then stopped at its first frame; xemu, which keeps neither, played on) */
	long idle_take = (long)(((unsigned long)size + 0x3FFF) & ~0x3FFFUL);

	object_bounds_cache_map_closing();
	if (idle && *idle && *idle_size >= idle_take)
	{
		object_bounds = (struct object_bounds *)*idle;
		*idle = (byte *)*idle + idle_take;
		*idle_size -= idle_take;
	}
#if !defined(OXBOX_LAB_NO_BOUNDS_PAGES)   /* (lab: v1.318's rule, for a before-and-after) */
	else if (idle && oxbox_free_kb() >= OBJECT_BOUNDS_LEAST_FREE_KB + (unsigned long)size / 1024)
	{
		object_bounds = (struct object_bounds *)(object_bounds_pages = oxbox_pages_take((unsigned long)size));
	}
#endif
	if (object_bounds)
		collision_bsp_sphere_kept_room((byte *)object_bounds + bounds_size + CLUSTER_LISTS_BYTES);
#if !defined(OXBOX_LAB_NO_CLUSTER_LISTS)   /* (lab: every object loop walks, as v1.321) */
	if (object_bounds)
		kept_slots = (struct kept_slot *)((byte *)object_bounds + bounds_size);
#endif
	object_bounds_cache_invalidate();
}

static struct kept_slot *kept_slot_find(
	short cluster_index)
{
	short k;

	for (k = 0; k < KEPT_SLOTS; k++)
	{
		if (kept_slots[k].cluster_index == cluster_index)
			return &kept_slots[k];
	}
	return NULL;
}

/* (an entry's copy, or radius -1: the object isn't in the copy, so it's tested in full each time, as the walk does) */
static void kept_entry_copy(
	struct object_bounds *entry,
	long object_index)
{
	struct object_bounds const *bounds = &object_bounds[DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index)];

	if (bounds->object_index == object_index)
	{
		*entry = *bounds;
	}
	else
	{
		entry->object_index = object_index;
		entry->radius = -1.0f;
	}
}

/* the cluster's objects in its list's order with their entries, and their count; NULL (count 0) when it isn't kept:
the caller walks the list */
struct object_bounds const *object_bounds_cache_cluster_list(
	short cluster_index,
	short *count)
{
	struct kept_slot *slot;
	short k;

	*count = 0;
	if (!kept_slots)
		return NULL;
	slot = kept_slot_find(cluster_index);
	if (!slot)
	{
		long reference_index;
		long object_index;

		/* (the least recently asked slot made this cluster's) */
		slot = &kept_slots[0];
		for (k = 1; k < KEPT_SLOTS; k++)
		{
			if (kept_slots[k].used < slot->used)
				slot = &kept_slots[k];
		}
		slot->cluster_index = cluster_index;
		slot->count = 0;
		for (object_index = cluster_get_first_collideable_object(&reference_index, cluster_index);
			object_index != NONE;
			object_index = cluster_get_next_collideable_object(&reference_index))
		{
			if (slot->count >= KEPT_ENTRIES)
			{
				slot->count = KEPT_TOO_MANY;
				break;
			}
			kept_entry_copy(&slot->entries[slot->count++], object_index);
		}
		slot->generation = objects_generation;
	}
	slot->used = ++kept_clock;
	if (slot->count < 0)
		return NULL;
	if (slot->generation != objects_generation)
	{
		for (k = 0; k < slot->count; k++)
			kept_entry_copy(&slot->entries[k], slot->entries[k].object_index);
		slot->generation = objects_generation;
	}
	*count = slot->count;
	return slot->entries;
}

/* cluster_partitions.c: the object put first in the cluster's list (reference_list_add) */
void object_bounds_cache_cluster_joined(
	short cluster_index,
	long object_index)
{
	struct kept_slot *slot;
	short k;

	if (!kept_slots || !(slot = kept_slot_find(cluster_index)) || slot->count < 0)
		return;
	if (slot->count >= KEPT_ENTRIES)
	{
		slot->count = KEPT_TOO_MANY;
		return;
	}
	for (k = slot->count; k > 0; k--)
		slot->entries[k] = slot->entries[k - 1];
	slot->count++;
	kept_entry_copy(&slot->entries[0], object_index);
}

/* cluster_partitions.c: the object taken out of the cluster's list (reference_list_remove) */
void object_bounds_cache_cluster_left(
	short cluster_index,
	long object_index)
{
	struct kept_slot *slot;
	short k;

	short found = NONE;

	if (!kept_slots || !(slot = kept_slot_find(cluster_index)) || slot->count < 0)
		return;
	for (k = 0; k < slot->count; k++)
	{
		if (slot->entries[k].object_index == object_index)
		{
			if (found != NONE)
			{
				/* (in the list twice: a full reference pool left one behind. Which went isn't known here: the
				list is read again when next asked) */
				slot->cluster_index = NONE;
				slot->count = KEPT_EMPTY;
				return;
			}
			found = k;
		}
	}
	if (found != NONE)
	{
		slot->count--;
		for (k = found; k < slot->count; k++)
			slot->entries[k] = slot->entries[k + 1];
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
	if (!object_bounds)
	{
		objects_generation++;
		return;
	}
	bounds = &object_bounds[DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index)];
	/* oxbox (v1.323): the same sphere written again (an object that didn't move: most scenery and still bodies each
	tick) changes no kept list */
	if (bounds->object_index == object_index && bounds->center.x == center->x && bounds->center.y == center->y &&
		bounds->center.z == center->z && bounds->radius == radius)
	{
		return;
	}
	objects_generation++;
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
