/*
BIPED_LIMP_NOODLE.C

symbols in this file:
0018ED80 0010:
	_biped_limp_noodle_get_max_relaxation_iterations (0000)
0018ED90 04e0:
	_biped_limp_noodle_valid_joint_rotation (0000)
0018F270 07b0:
	_biped_limp_noodle_move_relax_and_constrain_positions (0000)
0018FA20 01f0:
	_validate_real_vector3d_axes3 (0000)
0018FC10 02c0:
	_biped_limp_noodle_adjust_orientations (0000)
0018FED0 0100:
	_biped_limp_noodle_relax_nodes_onto_environment (0000)
002A3030 0045:
	??_C@_0EF@HHBJMIJE@realcmp?$CIplane3d_distance_to_poin@ (0000)
002A3078 0029:
	??_C@_0CJ@FPDJGKOB@c?3?2halo?2SOURCE?2units?2biped_limp_@ (0000)
002A30A4 0004:
	__real@3d8f5c29 (0000)
002A30A8 0004:
	__real@3f83d70a (0000)
002A30AC 0004:
	__real@bd036d41 (0000)
004C1C08 af08:
	_features (0000)
	_last_positions (ac08)
*/

/* ---------- headers */

#include <stdlib.h>

#include "cseries.h"
#include "cseries/errors.h"
#include "math/real_math.h"
#include "models/model_animation_definitions.h"
#include "models/model_definitions.h"
#include "objects/objects.h"
#include "game/game.h"
#include "scenario/scenario.h"
#include "physics/collision_features.h"
#include "physics/collision_usage.h"
#include "physics/collisions.h"
#include "units/biped_definitions.h"
#include "units/biped_limp_noodle.h"
#include "units/bipeds.h"

#if defined(OXBOX_CORPSE_COUNT)
/* lab: what a limp body's relaxation spends its time on (objects.c logs it with the corpses: lines):
0 features gathered, 1 sphere tests, 2 ray tests, 3 point moves, 4 orientations, 5 the whole relaxation; 6 ray hits;
limp_features: spheres, cylinders, prisms gathered */
unsigned long long limp_cycles[8];
unsigned long limp_calls[8];
unsigned long limp_features[3];
#define LIMP_TIME(kind, expression) ({ unsigned long long limp_t0_ = __builtin_ia32_rdtsc(); \
	__typeof__(expression) limp_r_ = (expression); limp_cycles[kind] += __builtin_ia32_rdtsc() - limp_t0_; \
	limp_calls[kind]++; limp_r_; })
#define collision_get_features_in_sphere(...) LIMP_TIME(0, (collision_get_features_in_sphere)(__VA_ARGS__))
#define collision_test_sphere(...) LIMP_TIME(1, (collision_test_sphere)(__VA_ARGS__))
#define collision_test_vector(...) ({ boolean limp_hit_ = LIMP_TIME(2, (collision_test_vector)(__VA_ARGS__)); \
	if (limp_hit_) limp_calls[6]++; limp_hit_; })
#define collision_move_point(...) LIMP_TIME(3, (collision_move_point)(__VA_ARGS__))
#define LIMP_GATHER(expression) LIMP_TIME(7, expression)
#else
#define LIMP_GATHER(expression) (expression)
#endif

/* ---------- constants */

enum
{
	_joint_type_ball_and_socket = 0,
	_joint_type_hinge,
	_joint_type_no_movement,
	NUMBER_OF_NODE_BLOCK_FLAGS,
};

/* ---------- macros */



/* ---------- structures */

struct animation_graph_node
{
	char name[TAG_STRING_LENGTH + 1];
	short next_sibling_node_index;
	short first_child_node_index;
	short parent_node_index;
	word pad;
	unsigned long flags;
	real_vector3d base_vector;
	real range;
	long pad1;
};

/* ---------- prototypes */

static boolean biped_limp_noodle_valid_joint_rotation(
	long biped_index,
	long node_index,
	real_matrix4x3 *node_matrices,
	real_point3d *current_world_position,
	real_point3d const *new_world_position,
	unsigned long *moved_node_flags);
static void biped_limp_noodle_move_relax_and_constrain_positions(
	long biped_index,
	real_matrix4x3 *node_matrices);
static void biped_limp_noodle_adjust_orientations(
	long biped_index,
	real_matrix4x3 *node_matrices,
	long node_count,
	real_point3d const *last_positions);
static boolean biped_limp_noodle_nodes_valid(
	long biped_index,
	struct animation_graph const *animation_graph);
/* ---------- globals */

static struct collision_feature_list features;
static real_point3d last_positions[MAXIMUM_NODES_PER_ANIMATION];

/* ---------- public code */

long biped_limp_noodle_get_max_relaxation_iterations(
	long biped_index)
{
	return 20;
}

/* ---------- private code */

static boolean biped_limp_noodle_valid_joint_rotation(
	long biped_index,
	long node_index,
	real_matrix4x3 *node_matrices,
	real_point3d *current_world_position,
	real_point3d const *new_world_position,
	unsigned long *moved_node_flags)
{
	boolean moved = FALSE;
	struct biped_datum *biped = biped_get(biped_index);
	struct biped_definition *definition = biped_definition_get(biped->definition_index);
	struct animation_graph *animation_graph = animation_graph_definition_get(
		definition->object.animation_graph.index);
	struct animation_graph_node *node = TAG_BLOCK_GET_ELEMENT(
		&animation_graph->nodes,
		node_index,
		struct animation_graph_node);
	struct animation_graph_node *parent_node = TAG_BLOCK_GET_ELEMENT(
		&animation_graph->nodes,
		node->parent_node_index,
		struct animation_graph_node);
	real collision_radius = animation_graph->limp_body_node_collision_radius;

	if (realcmp(collision_radius, 0.f) ||
		collision_radius < 0.f ||
		collision_radius > 0.07f)
	{
		collision_radius = 0.03f;
	}

	if (node->parent_node_index &&
		!TEST_FLAG(parent_node->flags, _joint_type_no_movement))
	{
		real_vector3d current_direction;
		real_vector3d desired_direction;
		real_vector3d rotation_axis;
		real rotation_cosine;

		vector_from_points3d(
			&node_matrices[node->parent_node_index].position,
			&node_matrices[node_index].position,
			&current_direction);
		vector_from_points3d(
			&node_matrices[node->parent_node_index].position,
			new_world_position,
			&desired_direction);
		normalize3d(&current_direction);
		normalize3d(&desired_direction);
		cross_product3d(&current_direction, &desired_direction, &rotation_axis);
		normalize3d(&rotation_axis);
		rotation_cosine = dot_product3d(&current_direction, &desired_direction);

		if (!realcmp(rotation_cosine, 1.f))
		{
			real rotation_angle = arccosine(rotation_cosine);
			real_matrix4x3 parent_inverse;
			real_matrix4x3 grandparent_inverse;
			real_vector3d local_rotation_axis;
			real_vector3d parent_axis;

			matrix4x3_inverse(&node_matrices[node->parent_node_index], &parent_inverse);
			matrix4x3_inverse(
				&node_matrices[parent_node->parent_node_index],
				&grandparent_inverse);
			matrix4x3_transform_vector(
				&parent_inverse,
				&rotation_axis,
				&local_rotation_axis);
			parent_axis = node_matrices[node->parent_node_index].forward;
			matrix4x3_transform_vector(
				&grandparent_inverse,
				&parent_axis,
				&parent_axis);

			if (TEST_FLAG(parent_node->flags, _joint_type_hinge))
			{
				real_vector3d plane_normal = node_matrices[node->parent_node_index].up;
				real_plane3d plane;
				real projection_distance;
				real_point3d rotate_to_position;
				real_vector3d rotate_to_direction;
				real_vector3d local_rotate_to_direction;

				plane3d_from_point_and_normal(
					&plane,
					&node_matrices[node->parent_node_index].position,
					&plane_normal);
				projection_distance =
					plane3d_distance_to_point(&plane, new_world_position) * -1.f;
				point_from_line3d(
					new_world_position,
					&plane_normal,
					projection_distance,
					&rotate_to_position);

				vector_from_points3d(
					&node_matrices[node->parent_node_index].position,
					&rotate_to_position,
					&rotate_to_direction);
				normalize3d(&rotate_to_direction);
				matrix4x3_transform_vector(
					&parent_inverse,
					&rotate_to_direction,
					&local_rotate_to_direction);

				if (!realcmp(dot_product3d(&parent_node->base_vector, &local_rotate_to_direction), 1.f))
				{
					BIT_VECTOR_SET_FLAG(moved_node_flags, node_index, TRUE);
					if (current_world_position->z >= rotate_to_position.z &&
						!collision_test_sphere(
							&rotate_to_position,
							collision_radius,
							biped_index))
					{
						*current_world_position = rotate_to_position;
					}
					moved = TRUE;
				}
			}
			else
			{
				real constraint_cosine;

				rotate_vector_about_axis(
					&parent_axis,
					&local_rotation_axis,
					sine(rotation_angle),
					rotation_cosine);
				constraint_cosine = dot_product3d(&parent_node->base_vector, &parent_axis);
				if (!realcmp(constraint_cosine, 1.f) &&
					fabs(arccosine(constraint_cosine)) < parent_node->range &&
					current_world_position->z > new_world_position->z)
				{
					BIT_VECTOR_SET_FLAG(moved_node_flags, node_index, TRUE);
					moved = TRUE;
					*current_world_position = *new_world_position;
				}
			}
		}
	}

	if ((TEST_FLAG(parent_node->flags, _joint_type_no_movement) || !moved) &&
		BIT_VECTOR_TEST_FLAG(moved_node_flags, node->parent_node_index) &&
		current_world_position->z > new_world_position->z)
	{
		BIT_VECTOR_SET_FLAG(moved_node_flags, node_index, TRUE);
		*current_world_position = *new_world_position;
		moved = TRUE;
	}

	return moved;
}

#if defined(HALO_XBOX_TARGET)
/* oxbox (v1.198): a relaxing limp body's rays (one along each bone, 4 passes a tick) each went through the cluster's
whole object list (collision_test_vector), while it can only hit scenery and machines and almost never does: ~30
kcycles a ray, 70% of a draping body's cost (xemu, 24-player Blood Gulch: every body, weapon and player in the
cluster visited 72 times a tick). Once a tick the objects it could hit near the body are gathered
(collisions.c collision_objects_in_sphere); a ray inside that sphere that reaches none of their bounding spheres (the
same test the object loop makes first: fast_vector_intersects_sphere) is tested against the level alone, which gives
the same result: the object loop would have hit nothing. Any other ray is tested in full. */
enum
{
	DRAPE_NEAR_OBJECTS = 32
};

static struct
{
	short count;   /* NONE: every ray tested in full */
	real radius;
	real_point3d center;
	long objects[DRAPE_NEAR_OBJECTS];
} drape_near = { NONE };

/* (v1.293) a drape step's fall and push, in ticks' fractions (drape_step); 0: a tick's own */
static struct
{
	real fall;
	real push;
} drape_step_override;

#if defined(OXBOX_CORPSE_COUNT)
unsigned long drape_lab[12];   /* lab: rays in full / level only / outside; mismatches; up/level/down rays and hits; gathers NONE */
#endif

#if defined(OXBOX_DRAPE_CLUSTERS)
/* oxbox (v1.292): the clusters about a draping body, kept for its drape. Nearly all of drape_near_gather's time was the
level's test for the leaves its sphere is in (xemu, 24 players on Hiatus: 215-295 kcycles a gather, the objects 20),
every relaxation tick; the body barely moves while it drapes. The clusters of a sphere half a unit bigger are kept
while the gather's sphere stays inside it (the level is fixed; a new map's game time starts again and a new BSP has
its own collision BSP, so either drops them), and the objects come from them by the gather's own distance test. Those
clusters hold every cluster the gather's own leaves are in, so it finds the same objects, or one more where an
object's sphere reaches the gather's from a cluster only the bigger sphere's leaves are in: then that ray is tested
in full, as it would be with an object there.
(v1.293) Off unless OXBOX_DRAPE_CLUSTERS: with the drape in steps (drape_step) the gather runs one tick in five and this
saved little, and 3 of 20 xemu lab runs with it froze the emulator (0 of 7 without; unexplained, maybe xemu). */
enum
{
	DRAPE_CLUSTER_BODIES = 6,   /* (6: 1-3 drape at once; a 7th works its clusters out again; 8 spilled the resident image into a page) */
	DRAPE_CLUSTERS = 16
};
#define DRAPE_CLUSTER_MARGIN 0.5f

static struct drape_clusters
{
	long biped_index;
	void const *bsp;
	long used_time;
	real_point3d center;
	real radius;
	short count;   /* NONE: too many: gathered as before */
	short clusters[DRAPE_CLUSTERS];
} *drape_clusters;   /* (DRAPE_CLUSTER_BODIES, from the game's heap at the first drape: no room in the resident image) */

static struct drape_clusters *drape_clusters_for(
	long biped_index,
	real_point3d const *center,
	real radius)
{
	void const *bsp = global_collision_bsp_get();
	long now = game_time_get();
	struct drape_clusters *oldest;
	short k;

	if (!drape_clusters)
	{
		drape_clusters = malloc(sizeof(*drape_clusters) * DRAPE_CLUSTER_BODIES);
		if (!drape_clusters)
			return NULL;
		for (k = 0; k < DRAPE_CLUSTER_BODIES; k++)
		{
			drape_clusters[k].biped_index = NONE;
			drape_clusters[k].used_time = -1;
		}
	}
	oldest = &drape_clusters[0];
	for (k = 0; k < DRAPE_CLUSTER_BODIES; k++)
	{
		struct drape_clusters *kept = &drape_clusters[k];
		real room = kept->radius - radius;

		if (kept->biped_index == biped_index && kept->bsp == bsp && kept->used_time <= now &&
			now - kept->used_time < 30 * 30 && room >= 0.f &&
			distance_squared3d(center, &kept->center) <= room * room)
		{
			kept->used_time = now;
			return kept;
		}
		if (kept->used_time < oldest->used_time || kept->used_time > now)
			oldest = kept;
	}
	oldest->biped_index = biped_index;
	oldest->bsp = bsp;
	oldest->used_time = now;
	oldest->center = *center;
	oldest->radius = radius + DRAPE_CLUSTER_MARGIN;
	oldest->count = collision_clusters_in_sphere(center, oldest->radius, oldest->clusters, DRAPE_CLUSTERS);
	return oldest;
}

#endif

static void drape_near_gather(
	long biped_index,
	unsigned long flags)
{
	struct object_datum const *object = object_get(biped_index);
#if defined(OXBOX_DRAPE_CLUSTERS)
	struct drape_clusters *kept;
#endif

	drape_near.center = object->object.bounding_sphere_center;
	drape_near.radius = object->object.bounding_sphere_radius + 0.5f;
#if defined(OXBOX_DRAPE_CLUSTERS)
	kept = LIMP_GATHER(drape_clusters_for(biped_index, &drape_near.center, drape_near.radius));
	if (kept && kept->count != NONE)
	{
		drape_near.count = LIMP_GATHER(collision_objects_in_clusters(
			flags,
			&drape_near.center,
			drape_near.radius,
			biped_index,
			kept->clusters,
			kept->count,
			drape_near.objects,
			DRAPE_NEAR_OBJECTS));
#if defined(OXBOX_DRAPE_CHECK)
		/* (lab: the gather as before: a different set is counted; drape_lab[10] one more found, [3] other) */
		{
			long before[DRAPE_NEAR_OBJECTS];
			short before_count = (collision_objects_in_sphere)(flags, &drape_near.center, drape_near.radius, biped_index,
				before, DRAPE_NEAR_OBJECTS);
			short i, j, missing = 0;

			for (i = 0; i < before_count; i++)
			{
				for (j = 0; j < drape_near.count && drape_near.objects[j] != before[i]; j++)
					;
				if (drape_near.count == NONE || j == drape_near.count)
					missing++;
			}
			if (missing || before_count == NONE || drape_near.count == NONE)
				drape_lab[3] += (missing || (before_count == NONE) != (drape_near.count == NONE)) ? 1 : 0;
			else if (drape_near.count != before_count)
				drape_lab[10]++;
		}
#endif
	}
	else
#endif
		drape_near.count = LIMP_GATHER(collision_objects_in_sphere(
			flags,
			&drape_near.center,
			drape_near.radius,
			biped_index,
			drape_near.objects,
			DRAPE_NEAR_OBJECTS));
#if defined(OXBOX_CORPSE_COUNT)
	if (drape_near.count == NONE)
		drape_lab[11]++;
#endif
}

static boolean drape_test_vector(
	unsigned long flags,
	real_point3d const *point,
	real_vector3d const *vector,
	long ignore_object_index,
	struct collision_result *collision)
{
	boolean level_only = FALSE;
	boolean hit;

	if (drape_near.count != NONE)
	{
		real inside = drape_near.radius - 0.0625f;
		real_point3d end;

		add_vectors3d((real_vector3d const *)point, vector, (real_vector3d *)&end);
		if (distance_squared3d(point, &drape_near.center) < inside * inside &&
			distance_squared3d(&end, &drape_near.center) < inside * inside)
		{
			short near_index;

			level_only = TRUE;
			for (near_index = 0; near_index < drape_near.count; near_index++)
			{
				struct object_datum const *near_object = object_get(drape_near.objects[near_index]);

				if (fast_vector_intersects_sphere(
					point,
					vector,
					&near_object->object.bounding_sphere_center,
					near_object->object.bounding_sphere_radius))
				{
					level_only = FALSE;
					break;
				}
			}
		}
#if defined(OXBOX_CORPSE_COUNT)
		else
		{
			drape_lab[2]++;
		}
#endif
	}

	hit = collision_test_vector(
		level_only ? flags & ~FLAG(_collision_test_objects_bit) : flags,
		point,
		vector,
		ignore_object_index,
		collision);
#if defined(OXBOX_CORPSE_COUNT)
	drape_lab[level_only ? 1 : 0]++;
	{
		real length = magnitude3d(vector);
		int way = length > 0.f && vector->k > 0.7f * length ? 0 : length > 0.f && vector->k < -0.7f * length ? 2 : 1;

		drape_lab[4 + way]++;
		if (hit)
			drape_lab[7 + way]++;
	}
#if defined(OXBOX_DRAPE_CHECK)
	/* (lab: the full test as well: a level-only ray must give the same answer) */
	if (level_only)
	{
		struct collision_result full;
		boolean full_hit = (collision_test_vector)(flags, point, vector, ignore_object_index, &full);

		if (full_hit != hit ||
			full.type != collision->type ||
			full.t != collision->t ||
			full.point.x != collision->point.x || full.point.y != collision->point.y || full.point.z != collision->point.z ||
			full.location.leaf_index != collision->location.leaf_index ||
			full.location.cluster_index != collision->location.cluster_index ||
			full.start_location.leaf_index != collision->start_location.leaf_index ||
			hit && (full.plane.n.i != collision->plane.n.i || full.plane.n.j != collision->plane.n.j ||
				full.plane.n.k != collision->plane.n.k || full.plane.d != collision->plane.d ||
				full.surface_index != collision->surface_index))
		{
			drape_lab[3]++;
		}
	}
#endif
#endif

	return hit;
}
#endif

static void biped_limp_noodle_move_relax_and_constrain_positions(
	long biped_index,
	real_matrix4x3 *node_matrices)
{
	struct biped_datum *biped = biped_get(biped_index);
	struct biped_definition *definition = biped_definition_get(biped->definition_index);
	struct animation_graph *animation_graph = animation_graph_definition_get(
		definition->object.animation_graph.index);
	real collision_radius = animation_graph->limp_body_node_collision_radius;
	byte total_iterations;
	byte current_iteration;
	real relaxation_fraction;
	real fall_fraction;
	real push_fraction;
	unsigned long moved_node_flags[BIT_VECTOR_SIZE_IN_LONGS(MAXIMUM_NODES_PER_ANIMATION)];
	short node_queue[MAXIMUM_NODES_PER_ANIMATION];
	real_vector3d velocity;
	struct collision_plane collision_planes[10];
	long iteration;
#if defined(HALO_XBOX_TARGET)
	struct collision_neighbours neighbours;
	boolean neighbours_begun = FALSE;
#endif

	match_assert(
		"c:\\halo\\SOURCE\\units\\biped_limp_noodle.c",
		319,
		global_current_collision_user_depth < MAXIMUM_COLLISION_USER_STACK_DEPTH);
	global_current_collision_users[global_current_collision_user_depth++] =
		_collision_user_limp_body_physics;

	if (realcmp(collision_radius, 0.f) ||
		collision_radius < 0.f ||
		collision_radius > 0.07f)
	{
		collision_radius = 0.03f;
	}

	total_iterations = biped->biped.limp_body_max_relaxation_iterations;
	if (total_iterations <= 0 || total_iterations >= 30)
		return;

	current_iteration = biped->biped.limp_body_current_relaxation_iterations;
	relaxation_fraction =
		(real)(current_iteration + 1) /
		(real)total_iterations;
	if (realcmp(relaxation_fraction, 0.f))
		return;
	if (current_iteration >= total_iterations)
		goto collision_user_end;
	fall_fraction = relaxation_fraction;
	push_fraction = relaxation_fraction;
#if defined(HALO_XBOX_TARGET)
	/* (v1.293: a step of several ticks at once: drape_step) */
	if (drape_step_override.fall > 0.f)
	{
		fall_fraction = drape_step_override.fall;
		push_fraction = drape_step_override.push;
	}
#endif

#if defined(HALO_XBOX_TARGET) && !defined(OXBOX_LAB_DRAPE_NO_NEIGHBOURS)
	/* oxbox (v1.292): a draping body walked the objects of its clusters (every body, weapon and player there) at least
	twice a tick, once for its features and once for drape_near_gather, and again for each ray tested in full: now
	once, into lists of the objects within reach of a sphere holding all of its gathers and rays (collisions.c's
	neighbours, as vehicles' mass points use since v1.225: the same objects in the same order, so the same answers).
	The sphere: the features' (its position, its bounding radius and two 1/16ths) and drape_near's (its bounding
	sphere and 0.5, plus the 1/16 collision_objects_in_sphere allows) */
	{
		real around = distance3d(&biped->object.bounding_sphere_center, &biped->object.position) +
			biped->object.bounding_sphere_radius + 0.125f;
		real near = biped->object.bounding_sphere_radius + 0.5f + 0.0625f;

		collision_neighbours_begin(&neighbours, &biped->object.bounding_sphere_center, MAX(around, near));
		neighbours_begun = TRUE;
	}
#endif
	collision_get_features_in_sphere(
		_collision_test_for_bipeds_dead_flags |
			FLAG(_collision_test_ignore_invisible_surfaces_bit),
		&biped->object.position,
		biped->object.bounding_sphere_radius + 0.0625f,
		0.f,
		collision_radius,
		biped_index,
		&features);
#if defined(HALO_XBOX_TARGET)
	drape_near_gather(
		biped_index,
		_collision_test_for_bipeds_dead_flags |
			FLAG(_collision_test_ignore_invisible_surfaces_bit));
#endif
	csmemset(moved_node_flags, 0, sizeof(moved_node_flags));

	for (iteration = 0; iteration < 4; iteration++)
	{
		short queue_head = 0;
		short queue_tail = 1;

		node_queue[0] = 0;
		do
		{
			short node_index = node_queue[queue_head++];
			struct animation_graph_node *node = TAG_BLOCK_GET_ELEMENT(
				&animation_graph->nodes,
				node_index,
				struct animation_graph_node);

			if (node_index)
			{
				real_point3d *position;
				real_point3d *parent_position;
				real_vector3d segment;

				set_real_vector3d(
					&velocity,
					0.f,
					0.f,
					fall_fraction * -0.032086615f);
				position = &node_matrices[node_index].position;
				parent_position = &node_matrices[node->parent_node_index].position;
				vector_from_points3d(parent_position, position, &segment);

				if (!iteration &&
					!collision_test_sphere(
						position,
						collision_radius,
						biped_index))
				{
					real_point3d moved_position;
					real_vector3d moved_velocity;

					collision_move_point(
						position,
						&velocity,
						&features,
						&moved_position,
						&moved_velocity,
						3,
						collision_planes);
					if (realcmp(moved_velocity.i, 0.f) &&
						realcmp(moved_velocity.j, 0.f))
					{
						biped_limp_noodle_valid_joint_rotation(
							biped_index,
							node_index,
							node_matrices,
							position,
							&moved_position,
							moved_node_flags);
					}
				}

				{
					real_point3d ray_origin;
					struct collision_result collision;

					vector_from_points3d(parent_position, position, &segment);
					point_from_line3d(parent_position, &segment, -0.015f, &ray_origin);
					scale_vector3d(&segment, 1.03f, &segment);

#if defined(HALO_XBOX_TARGET)
					if (drape_test_vector(
#else
					if (collision_test_vector(
#endif
						_collision_test_for_bipeds_dead_flags |
							FLAG(_collision_test_ignore_invisible_surfaces_bit),
						&ray_origin,
						&segment,
						biped_index,
						&collision))
					{
						boolean embedded[2];
						real push_distance[2];
						long endpoint_index;
						long embedded_count;

						embedded[0] = collision_test_sphere(
							position,
							0.03f,
							biped_index);
						embedded[1] = collision_test_sphere(
							parent_position,
							0.03f,
							biped_index);
						embedded_count = embedded[0] + embedded[1];

						if (embedded_count)
						{
							if (embedded_count == 2)
							{
								for (endpoint_index = 0; endpoint_index < 2; endpoint_index++)
								{
									push_distance[endpoint_index] = vector_intersect_plane3d(
										endpoint_index == 0 ? position : parent_position,
										&collision.plane.n,
										&collision.plane);
									if (push_distance[endpoint_index] != 0.f)
									{
										push_distance[endpoint_index] +=
											collision_radius * 2.5f;
									}
								}
							}
							else
							{
								for (endpoint_index = 0; endpoint_index < 2; endpoint_index++)
								{
									if (embedded[endpoint_index])
									{
										push_distance[endpoint_index] = vector_intersect_plane3d(
											endpoint_index == 0 ? position : parent_position,
											&collision.plane.n,
											&collision.plane);
										if (push_distance[endpoint_index] != 0.f)
										{
											push_distance[endpoint_index] +=
												collision_radius * 2.5f;
										}
									}
									else
									{
										push_distance[endpoint_index] = 0.f;
									}
								}
							}

							for (endpoint_index = 0; endpoint_index < 2; endpoint_index++)
							{
								if (!realcmp(push_distance[endpoint_index], 0.f))
								{
									point_from_line3d(
										endpoint_index == 0 ? position : parent_position,
										&collision.plane.n,
										push_fraction * push_distance[endpoint_index],
										endpoint_index == 0 ? position : parent_position);
								}
							}
						}
					}
				}

				vector_from_points3d(parent_position, position, &segment);
				{
					struct model *model = model_definition_get(
						definition->object.model.index);
					struct model_node *model_node = TAG_BLOCK_GET_ELEMENT(
						&model->nodes,
						node_index,
						struct model_node);
					real rest_distance = model_node->node_distance_from_parent;
					real distance = distance3d(position, parent_position);

					if (!(rest_distance <= 0.f || rest_distance > 10.f) &&
						distance >= 0.f &&
						distance < 20.f &&
						!realcmp(distance, 0.f))
					{
						if (!realcmp(rest_distance, 0.f) &&
							rest_distance != distance &&
							!realcmp(distance, 0.f))
						{
							real correction = (rest_distance - distance) / distance;

							if (node->parent_node_index)
							{
								real half_correction = correction * 0.5f;

								scale_vector3d(&segment, -half_correction, &velocity);
								collision_move_point(
									parent_position,
									&velocity,
									&features,
									parent_position,
									&velocity,
									3,
									collision_planes);
								scale_vector3d(&segment, half_correction, &velocity);
								collision_move_point(
									position,
									&velocity,
									&features,
									position,
									&velocity,
									3,
									collision_planes);
							}
							else
							{
								scale_vector3d(&segment, correction, &velocity);
								if (collision_test_sphere(
									position,
									collision_radius,
									biped_index))
								{
									goto next_node;
								}
								collision_move_point(
									position,
									&velocity,
									&features,
									position,
									&velocity,
									3,
									collision_planes);
							}
						}
					}
					else
					{
						/* port: no more than node_queue holds (a map's links,
						which could go in a loop) */
						if (node->next_sibling_node_index != NONE && queue_tail < (short)NUMBEROF(node_queue))
							node_queue[queue_tail++] = node->next_sibling_node_index;
						if (node->first_child_node_index != NONE && queue_tail < (short)NUMBEROF(node_queue))
							node_queue[queue_tail++] = node->first_child_node_index;
						continue;
					}
				}
			}

next_node:
			/* port: no more than node_queue holds (a map's links, which could
			go in a loop) */
			if (node->next_sibling_node_index != NONE && queue_tail < (short)NUMBEROF(node_queue))
				node_queue[queue_tail++] = node->next_sibling_node_index;
			if (node->first_child_node_index != NONE && queue_tail < (short)NUMBEROF(node_queue))
				node_queue[queue_tail++] = node->first_child_node_index;
		}
		while (queue_head != queue_tail);
	}

collision_user_end:
#if defined(HALO_XBOX_TARGET)
	drape_near.count = NONE;
	if (neighbours_begun)
		collision_neighbours_end(&neighbours);
#endif
	match_assert(
		"c:\\halo\\SOURCE\\units\\biped_limp_noodle.c",
		530,
		global_current_collision_user_depth > 1);
	--global_current_collision_user_depth;

	return;
}

void validate_real_vector3d_axes3(
	real_vector3d *forward,
	real_vector3d *left,
	real_vector3d *up)
{
	match_assert("c:\\halo\\SOURCE\\units\\biped_limp_noodle.c", 535, forward);
	match_assert("c:\\halo\\SOURCE\\units\\biped_limp_noodle.c", 535, left);
	match_assert("c:\\halo\\SOURCE\\units\\biped_limp_noodle.c", 535, up);

	if (normalize3d(forward) == 0.f)
		*forward = *global_forward3d;
	if (normalize3d(up) == 0.f)
		*up = *global_up3d;

	cross_product3d(up, forward, left);
	if (normalize3d(left) == 0.f)
		*left = *global_left3d;

	cross_product3d(forward, left, up);
	if (normalize3d(up) == 0.f)
		*up = *global_up3d;

	cross_product3d(up, forward, left);
	if (normalize3d(left) == 0.f)
		*left = *global_left3d;

	return;
}

static void biped_limp_noodle_adjust_orientations(
	long biped_index,
	real_matrix4x3 *node_matrices,
	long node_count,
	real_point3d const *last_positions)
{
	struct biped_datum *biped = biped_get(biped_index);
	struct biped_definition *definition = biped_definition_get(biped->definition_index);
	struct animation_graph *animation_graph = animation_graph_definition_get(
		definition->object.animation_graph.index);
	long node_index;

	for (node_index = 0; node_index < animation_graph->nodes.count; node_index++)
	{
		struct animation_graph_node *node;
		struct animation_graph_node *parent_node;
		real_vector3d last_direction;
		real_vector3d current_direction;
		real_vector3d rotation_axis;
		real rotation_cosine;
		real rotation_angle;

		if (!node_index)
			continue;

		node = TAG_BLOCK_GET_ELEMENT(
			&animation_graph->nodes,
			node_index,
			struct animation_graph_node);
		parent_node = TAG_BLOCK_GET_ELEMENT(
			&animation_graph->nodes,
			node->parent_node_index,
			struct animation_graph_node);
		if (TEST_FLAG(parent_node->flags, _joint_type_no_movement))
			continue;

		vector_from_points3d(
			&last_positions[node->parent_node_index],
			&last_positions[node_index],
			&last_direction);
		vector_from_points3d(
			&node_matrices[node->parent_node_index].position,
			&node_matrices[node_index].position,
			&current_direction);
		normalize3d(&last_direction);
		normalize3d(&current_direction);
		cross_product3d(&last_direction, &current_direction, &rotation_axis);
		normalize3d(&rotation_axis);
		rotation_cosine = dot_product3d(&current_direction, &last_direction);
		if (fabs(rotation_cosine - 1.f) < _real_epsilon)
			continue;

		rotation_angle = arccosine(rotation_cosine);
		if (fabs(rotation_angle) < _real_epsilon ||
			!(fabs(rotation_angle) < 0.78539819f))
		{
			continue;
		}

		if (!valid_real_vector3d_axes3(
			&node_matrices[node->parent_node_index].forward,
			&node_matrices[node->parent_node_index].left,
			&node_matrices[node->parent_node_index].up))
		{
			validate_real_vector3d_axes3(
				&node_matrices[node->parent_node_index].forward,
				&node_matrices[node->parent_node_index].left,
				&node_matrices[node->parent_node_index].up);
		}

		rotate_vector_about_axis(
			&node_matrices[node->parent_node_index].forward,
			&rotation_axis,
			sine(rotation_angle),
			rotation_cosine);
		rotate_vector_about_axis(
			&node_matrices[node->parent_node_index].up,
			&rotation_axis,
			sine(rotation_angle),
			rotation_cosine);
		normalize3d(&node_matrices[node->parent_node_index].forward);
		normalize3d(&node_matrices[node->parent_node_index].up);
		cross_product3d(
			&node_matrices[node->parent_node_index].up,
			&node_matrices[node->parent_node_index].forward,
			&node_matrices[node->parent_node_index].left);
		normalize3d(&node_matrices[node->parent_node_index].left);

		if (!valid_real_vector3d_axes3(
			&node_matrices[node->parent_node_index].forward,
			&node_matrices[node->parent_node_index].left,
			&node_matrices[node->parent_node_index].up))
		{
			validate_real_vector3d_axes3(
				&node_matrices[node->parent_node_index].forward,
				&node_matrices[node->parent_node_index].left,
				&node_matrices[node->parent_node_index].up);
		}
	}

	return;
}

#if defined(OXBOX_CORPSE_COUNT)
/* lab (v1.276): relaxations started flat [0] and tall [1] (objects.c logs them) */
unsigned long relax_start_lab[2];
#endif

#if defined(HALO_XBOX_TARGET)
/* oxbox (v1.293, Llama: "measure once how far the drape needs to go and then just lerp"): a drape's 20 ticks each
lowered every node a little (the tick's fraction of 0.032) and tested it, and each bone, against the level: about
0.9 ms a draping body a tick on a console, 2.0-2.8 ms a tick of dead bodies' work on Tryhard with 32 players. Now
it works out DRAPE_STEP_TICKS ticks at once (its nodes lowered by those ticks' fractions together, a bone's push out
of the level by them too, at most a whole push) and the nodes move to that pose in a straight line, a slice a tick,
turning as they go (biped_limp_noodle_adjust_orientations, as each tick did): 4 tests of the level a drape, not 20.
A body not drawn on the tick before, or pushed (its drape starting again), starts a new step. Bodies are cosmetic
(nothing collides with their nodes); the lab build OXBOX_DRAPE_COMPARE measures how far its nodes end from the old
drape's. DRAPE_STEP_TICKS 1: as before */
#if !defined(DRAPE_STEP_TICKS)
#define DRAPE_STEP_TICKS 5
#endif
enum
{
	DRAPE_STEP_BODIES = 6
};

struct drape_step_body
{
	long biped_index;
	long last_tick;
	short step_start;
	short step_end;
	real_point3d target[MAXIMUM_NODES_PER_ANIMATION];
#if defined(OXBOX_DRAPE_COMPARE)
	boolean compared;
	real_point3d old_drape[MAXIMUM_NODES_PER_ANIMATION];
#endif
};

static struct drape_step_body *drape_steps;   /* (DRAPE_STEP_BODIES, from the game's heap at the first drape) */

#if defined(OXBOX_DRAPE_COMPARE)
unsigned long drape_compare_lab[4];   /* lab: drapes compared, sum of their nodes' mean differences and the largest (1/1000 wu) */
#endif

static boolean drape_step(
	long biped_index,
	struct biped_datum *biped,
	real_matrix4x3 *node_matrices,
	long node_count)
{
	long now = game_time_get();
	short tick = biped->biped.limp_body_current_relaxation_iterations;
	short total = biped->biped.limp_body_max_relaxation_iterations;
	struct drape_step_body *body = NULL;
	struct drape_step_body *oldest;
	long node_index;
	short k;

	if (DRAPE_STEP_TICKS <= 1 || total <= 0 || total >= 30 || tick >= total)
		return FALSE;
	if (!drape_steps)
	{
		drape_steps = malloc(sizeof(*drape_steps) * DRAPE_STEP_BODIES);
		if (!drape_steps)
			return FALSE;
		for (k = 0; k < DRAPE_STEP_BODIES; k++)
		{
			drape_steps[k].biped_index = NONE;
			drape_steps[k].last_tick = -1;
		}
	}
	oldest = &drape_steps[0];
	for (k = 0; k < DRAPE_STEP_BODIES; k++)
	{
		if (drape_steps[k].biped_index == biped_index)
		{
			body = &drape_steps[k];
			break;
		}
		if (drape_steps[k].last_tick < oldest->last_tick || drape_steps[k].last_tick > now)
			oldest = &drape_steps[k];
	}
	for (node_index = 0; node_index < node_count; node_index++)
		last_positions[node_index] = node_matrices[node_index].position;
	if (!body || body->last_tick != now - 1 || tick < body->step_start || tick >= body->step_end)
	{
		short ticks = (short)MIN(DRAPE_STEP_TICKS, total - tick);
		real fall = 0.f;
		short covered;

		if (!body)
			body = oldest;
#if defined(OXBOX_DRAPE_COMPARE)
		/* (lab: the old drape, its 20 ticks one by one, on a copy, from this drape's start) */
		if (tick == 0)
		{
			real_matrix4x3 copy[MAXIMUM_NODES_PER_ANIMATION];
			real_point3d before[MAXIMUM_NODES_PER_ANIMATION];

			csmemcpy(copy, node_matrices, sizeof(real_matrix4x3) * node_count);
			for (covered = 0; covered < total; covered++)
			{
				for (node_index = 0; node_index < node_count; node_index++)
					before[node_index] = copy[node_index].position;
				drape_step_override.fall = drape_step_override.push = (real)(covered + 1) / (real)total;
				biped_limp_noodle_move_relax_and_constrain_positions(biped_index, copy);
				biped_limp_noodle_adjust_orientations(biped_index, copy, node_count, before);
			}
			drape_step_override.fall = 0.f;
			for (node_index = 0; node_index < node_count; node_index++)
				body->old_drape[node_index] = copy[node_index].position;
			body->compared = TRUE;
		}
		else if (body->biped_index != biped_index)
			body->compared = FALSE;
#endif
		for (covered = tick; covered < tick + ticks; covered++)
			fall += (real)(covered + 1) / (real)total;
		drape_step_override.fall = fall;
		drape_step_override.push = MIN(fall, 1.f);
		biped_limp_noodle_move_relax_and_constrain_positions(biped_index, node_matrices);
		drape_step_override.fall = 0.f;
		body->biped_index = biped_index;
		body->step_start = tick;
		body->step_end = (short)(tick + ticks);
		for (node_index = 0; node_index < node_count; node_index++)
		{
			body->target[node_index] = node_matrices[node_index].position;
			node_matrices[node_index].position = last_positions[node_index];
		}
	}
	body->last_tick = now;
	{
		real slice = 1.f / (real)(body->step_end - tick);

		for (node_index = 0; node_index < node_count; node_index++)
		{
			real_point3d *position = &node_matrices[node_index].position;

			position->x += (body->target[node_index].x - position->x) * slice;
			position->y += (body->target[node_index].y - position->y) * slice;
			position->z += (body->target[node_index].z - position->z) * slice;
		}
	}
	biped_limp_noodle_adjust_orientations(biped_index, node_matrices, node_count, last_positions);
#if defined(OXBOX_DRAPE_COMPARE)
	if (tick == total - 1 && body->compared)
	{
		real sum = 0.f, most = 0.f;

		for (node_index = 0; node_index < node_count; node_index++)
		{
			real d = distance3d(&node_matrices[node_index].position, &body->old_drape[node_index]);

			sum += d;
			most = MAX(most, d);
		}
		drape_compare_lab[0]++;
		drape_compare_lab[1] += (unsigned long)(1000.f * sum / (real)node_count);
		drape_compare_lab[2] = MAX(drape_compare_lab[2], (unsigned long)(1000.f * most));
		drape_compare_lab[3] += (unsigned long)(1000.f * most);
		body->compared = FALSE;
	}
#endif
	return TRUE;
}
#endif

boolean biped_limp_noodle_relax_nodes_onto_environment(
	long biped_index)
{
	struct biped_datum *biped = biped_get(biped_index);
	struct biped_definition *definition = biped_definition_get(biped->definition_index);
	struct animation_graph *animation_graph = animation_graph_definition_get(
		definition->object.animation_graph.index);
	struct object_datum *object = object_get(biped_index);
	real_matrix4x3 *node_matrices = (real_matrix4x3 *)object_header_block_get(
		biped_index,
		&object->object.node_matrices);
	boolean relaxation_complete =
		biped->biped.limp_body_current_relaxation_iterations >=
		biped->biped.limp_body_max_relaxation_iterations;

	/* port: a graph whose nodes don't fit the biped is done relaxing (a
	map's counts and links) */
	if (!relaxation_complete &&
		!biped_limp_noodle_nodes_valid(biped_index, animation_graph))
	{
		relaxation_complete = TRUE;
	}

	if (!relaxation_complete)
	{
		long node_index;
		/* port: the limp body poses the graph's nodes, in the biped's node
		matrices, which are its model's. A Custom Edition map's graph may
		have more nodes than its model (beavercreek_rev_beta's cyborg's has
		20, its model 19), which Halo PC's engine posed past the matrices:
		such a body is posed in a copy of them with the graph's every node,
		the extra ones where their parents are, and the model's taken back */
		long matrix_count = object->object.node_matrices.size / (long)sizeof(real_matrix4x3);
		real_matrix4x3 padded_matrices[MAXIMUM_NODES_PER_ANIMATION];
		real_matrix4x3 *limp_matrices = node_matrices;

		if (animation_graph->nodes.count > matrix_count)
		{
			csmemcpy(padded_matrices, node_matrices, matrix_count * sizeof(real_matrix4x3));
			for (node_index = matrix_count; node_index < animation_graph->nodes.count; node_index++)
			{
				short parent_index = TAG_BLOCK_GET_ELEMENT(&animation_graph->nodes, node_index,
					struct animation_graph_node)->parent_node_index;

				padded_matrices[node_index] = padded_matrices[parent_index >= 0 && parent_index < node_index ?
					parent_index : 0];
			}
			limp_matrices = padded_matrices;
		}
#if defined(OXBOX_CORPSE_COUNT)
		unsigned long long whole_t0 = __builtin_ia32_rdtsc();
		unsigned long long turn_t0;

		/* lab (v1.276): the pose a relaxation starts from: its nodes' height from lowest to highest, flat (lying) or
		tall (kneeling, standing: v1.275's bodies that jumped to their death animation's end kept the pose before) */
		if (biped->biped.limp_body_current_relaxation_iterations == 0)
		{
			real lowest = node_matrices[0].position.z, highest = lowest;

			for (node_index = 1; node_index < animation_graph->nodes.count; node_index++)
			{
				if (node_matrices[node_index].position.z < lowest)
					lowest = node_matrices[node_index].position.z;
				if (node_matrices[node_index].position.z > highest)
					highest = node_matrices[node_index].position.z;
			}
			relax_start_lab[highest - lowest > 0.45f ? 1 : 0]++;
		}
#endif

#if defined(HALO_XBOX_TARGET)
		if (drape_step(biped_index, biped, node_matrices, animation_graph->nodes.count))
		{
#if defined(OXBOX_CORPSE_COUNT)
			turn_t0 = __builtin_ia32_rdtsc();
#endif
		}
		else
#endif
		{
		for (node_index = 0; node_index < animation_graph->nodes.count; node_index++)
		{
			last_positions[node_index] =
				limp_matrices[node_index].position;
		}

		biped_limp_noodle_move_relax_and_constrain_positions(biped_index, limp_matrices);
#if defined(OXBOX_CORPSE_COUNT)
		turn_t0 = __builtin_ia32_rdtsc();
		limp_features[0] += features.count[0];
		limp_features[1] += features.count[1];
		limp_features[2] += features.count[2];
#endif
		biped_limp_noodle_adjust_orientations(
			biped_index,
			limp_matrices,
			animation_graph->nodes.count,
			last_positions);
		if (limp_matrices != node_matrices)
			csmemcpy(node_matrices, padded_matrices, matrix_count * sizeof(real_matrix4x3));
		}
#if defined(OXBOX_CORPSE_COUNT)
		limp_cycles[4] += __builtin_ia32_rdtsc() - turn_t0;
		limp_calls[4]++;
		limp_cycles[5] += __builtin_ia32_rdtsc() - whole_t0;
		limp_calls[5]++;
#endif

		if (biped->biped.limp_body_current_relaxation_iterations < CHAR_MAX)
			biped->biped.limp_body_current_relaxation_iterations++;
	}

	return relaxation_complete;
}

/* port: TRUE when the graph's nodes fit last_positions and node_queue, the
biped has node matrices, and every link names one of the nodes (a map's
counts and indices). The relaxation walks them without checking. Released
bipeds have at most 41 nodes, as many as their models, and no bad links; a
Custom Edition map's graph may have more nodes than its model, which are
posed in a copy of the matrices (biped_limp_noodle_relax_nodes_onto_environment) */
static boolean biped_limp_noodle_nodes_valid(
	long biped_index,
	struct animation_graph const *animation_graph)
{
	static boolean reported = FALSE;
	struct object_datum *object = object_get(biped_index);
	long node_count = animation_graph->nodes.count;
	boolean valid = node_count > 0 &&
		node_count <= MAXIMUM_NODES_PER_ANIMATION &&
		/* (port: more nodes than its matrices are posed in a copy) */
		object->object.node_matrices.size >= (long)sizeof(real_matrix4x3);
	long node_index;

	for (node_index = 0; valid && node_index < node_count; node_index++)
	{
		struct animation_graph_node *node = TAG_BLOCK_GET_ELEMENT(
			&animation_graph->nodes,
			node_index,
			struct animation_graph_node);

		if ((node->next_sibling_node_index != NONE && !VALID_INDEX(node->next_sibling_node_index, node_count)) ||
			(node->first_child_node_index != NONE && !VALID_INDEX(node->first_child_node_index, node_count)) ||
			(node_index && !VALID_INDEX(node->parent_node_index, node_count)))
		{
			valid = FALSE;
		}
	}

	if (!valid && !reported)
	{
		reported = TRUE;
		error_where(_error_silent, "### ERROR %s has %ld animation nodes or a bad node link; its body doesn't relax",
			tag_get_name(object->definition_index), node_count);
	}

	return valid;
}

#if defined(HALO_XBOX_TARGET)
/* oxbox (v1.197): TRUE when a dead biped has nothing left to settle: it doesn't use limp body physics, or its
relaxation onto the ground is over (units.c unit_corpse_still: a body left alone before that froze mid-relaxation,
v1.196: its death animation ends, the limp body starts at rest, and relaxing takes
biped_limp_noodle_get_max_relaxation_iterations ticks). One whose limp body hasn't started yet isn't settled. */
boolean biped_limp_body_settled(
	long biped_index)
{
	extern boolean debug_biped_limp_body_disable;
	struct biped_datum *biped = biped_get(biped_index);
	struct biped_definition *definition = biped_definition_get(biped->definition_index);

	if (debug_biped_limp_body_disable ||
		!TEST_FLAG(definition->biped.flags, _biped_uses_limp_body_physics_bit))
	{
		return TRUE;
	}
	if (!TEST_FLAG(biped->biped.flags, _biped_limp_body_physics_active_bit))
		return FALSE;
	if (biped->biped.limp_body_current_relaxation_iterations >= biped->biped.limp_body_max_relaxation_iterations)
		return TRUE;

	return !biped_limp_noodle_nodes_valid(
		biped_index,
		animation_graph_definition_get(definition->object.animation_graph.index));
}
#endif
