/*
DEVICE_MACHINES.C

symbols in this file:
00084100 0010:
	_machines_initialize (0000)
00084110 0010:
	_machines_dispose (0000)
00084120 0010:
	_machines_initialize_for_new_map (0000)
00084130 0010:
	_machines_dispose_from_old_map (0000)
00084140 0080:
	_machine_place (0000)
000841C0 0080:
	_machine_new (0000)
00084240 0010:
	_machine_delete (0000)
00084250 0030:
	_machine_bumped (0000)
00084280 0050:
	_machine_try_to_open_with_damage (0000)
000842D0 0400:
	_machine_update (0000)
*/

/* ---------- headers */

#include "cseries.h"

#include "device_machines.h"
#include "game/game.h"
#include "game/game_allegiance.h"
#include "memory/data.h"
#include "units/bipeds.h"
#include "units/unit_definitions.h"

/* ---------- constants */

enum
{
	_machine_type_door = 0,
	_machine_type_platform = 2,
};

enum
{
	_device_position_changed_bit = 2,
};

enum
{
	_object_function2_active_bit = 2,
	_object_runtime_unit_cannot_open_doors_automatically_bit = 14,
};

/* ---------- macros */

/* ---------- structures */

struct device_group_datum
{
	short identifier;
	word pad;
	real actual_value;
};

/* ---------- prototypes */

/* ---------- globals */

/* ---------- public code */

void machines_initialize(
	void)
{
	return;
}

void machines_dispose(
	void)
{
	return;
}

void machines_initialize_for_new_map(
	void)
{
	return;
}

void machines_dispose_from_old_map(
	void)
{
	return;
}

void machine_place(
	long machine_index,
	struct scenario_machine_datum *scenario_machine)
{
	struct machine_datum *machine = machine_get(machine_index);

	device_add_scenario_information(machine_index, &scenario_machine->device);
	if (TEST_FLAG(scenario_machine->flags, _machine_does_not_operate_automatically_bit))
	{
		machine->machine.flags |= FLAG(_machine_does_not_operate_automatically_bit);
	}
	if (TEST_FLAG(scenario_machine->flags, _machine_one_sided_bit))
	{
		machine->machine.flags |= FLAG(_machine_one_sided_bit);
	}
	if (TEST_FLAG(scenario_machine->flags, _machine_never_appears_locked_bit))
	{
		machine->machine.flags |= FLAG(_machine_never_appears_locked_bit);
	}
	if (TEST_FLAG(scenario_machine->flags, _machine_opened_by_melee_attack_bit))
	{
		machine->machine.flags |= FLAG(_machine_opened_by_melee_attack_bit);
	}

	return;
}

boolean machine_new(
	long machine_index)
{
	struct machine_datum *machine = machine_get(machine_index);
	struct machine_definition *definition = machine_definition_get(machine->definition_index);

	machine->object.flags |= FLAG(13);
	if (TEST_FLAG(definition->machine.flags, _machine_is_elevator_bit))
	{
		machine->object.flags |= FLAG(14);
	}
	else
	{
		machine->object.flags &= ~FLAG(14);
	}

	if (TEST_FLAG(definition->machine.flags, _machine_is_elevator_bit))
	{
		machine->object.flags |= FLAG(15);
	}
	else
	{
		machine->object.flags &= ~FLAG(15);
	}

	return TRUE;
}

void machine_delete(
	long machine_index)
{
	return;
}

void machine_bumped(
	long machine_index,
	long biped_index)
{
	struct machine_datum *machine = machine_get(machine_index);

	machine_definition_get(machine->definition_index);

	return;
}

void machine_try_to_open_with_damage(
	long machine_index)
{
	struct machine_datum *machine = machine_get(machine_index);

	machine_definition_get(machine->definition_index);
	if (TEST_FLAG(machine->machine.flags, _machine_opened_by_melee_attack_bit))
	{
		device_set_actual_position(machine_index, 1.0f);
	}

	return;
}

/* an automatic door's look, every 4th tick, for a biped close enough to open it for (machine_update's, moved here
whole in v1.203: a resting machine, objects.c objects_update, still runs this alone) */
static void machine_automatic_door_update(
	long machine_index,
	struct machine_datum *machine,
	struct machine_definition *definition)
{
	boolean activate;
	long *object_index;
	short object_count;
	real_vector3d elevator_offset;
	long object_indices[16];
#if defined(OXBOX_ENGINE_COUNT)
	extern unsigned long long machine_lab[4];
	unsigned long long machine_t0 = __builtin_ia32_rdtsc();
#endif

	if (!TEST_FLAG(machine->machine.flags, _machine_does_not_operate_automatically_bit) &&
		definition->machine.type == _machine_type_door &&
		((game_time_get() + machine_index) & 3) == 0)
	{
		real automatic_activation_radius;

		activate = FALSE;
#if defined(OXBOX_ENGINE_COUNT)
		machine_lab[2]++;
#endif
		automatic_activation_radius = definition->device.automatic_activation_radius < _real_epsilon
			? machine->object.bounding_sphere_radius
			: definition->device.automatic_activation_radius;
		object_count = objects_in_sphere(
			_object_mask_biped,
			_object_mask_biped,
			&machine->object.location,
			&machine->object.bounding_sphere_center,
			automatic_activation_radius,
			object_indices,
			NUMBEROF(object_indices));
		if (object_count > 0)
		{
			long remaining_object_count;

			object_index = object_indices;
			remaining_object_count = (unsigned short)object_count;
			do
			{
				struct unit_datum *unit = unit_get(*object_index);
				struct unit_definition *unit_definition = unit_definition_get(unit->definition_index);
				boolean can_open = TRUE;

				if (TEST_FLAG(*((byte *)unit + 0xb6), _object_function2_active_bit) ||
					TEST_FLAG(*(unsigned long *)((byte *)unit_definition + 0x17c), _object_runtime_unit_cannot_open_doors_automatically_bit))
				{
					can_open = FALSE;
				}

				if (!(TEST_FLAG(machine->machine.flags, _machine_one_sided_bit) &&
					machine->device.position == 0.0f &&
					!game_team_is_enemy(_game_team_player, unit->object.owner_team_index) &&
					dot_product3d(
						vector_from_points3d(
							&machine->object.bounding_sphere_center,
							&unit->object.bounding_sphere_center,
							&elevator_offset),
						&machine->object.forward) > 0.0f))
				{
					if (can_open)
					{
						activate = TRUE;
					}
				}

				object_index++;
			}
			while (--remaining_object_count);
		}

#if defined(OXBOX_ENGINE_COUNT)
		machine_lab[3] += __builtin_ia32_rdtsc() - machine_t0;
#endif
		if (activate)
		{
			if (machine->device.position_group_index != NONE)
			{
				device_group_set_desired_value(machine->device.position_group_index, 1.0f);
			}
			machine->machine.door_open_ticks = -3;
		}
	}

}

boolean machine_update(
	long machine_index)
{
	struct machine_definition *definition;
	real_point3d *node_position;
	long *elevator_object_index;
	short object_count;
	real_vector3d elevator_offset;
	real_point3d new_position;
	long elevator_object_indices[2048];
	struct machine_datum *machine = machine_get(machine_index);
#if defined(OXBOX_ENGINE_COUNT)
	extern unsigned long long machine_lab[4];
	unsigned long long machine_t0 = __builtin_ia32_rdtsc();

	machine_lab[0]++;
#endif

	definition = machine_definition_get(machine->definition_index);
	if (definition->machine.type == _machine_type_platform)
	{
		machine->device.position +=
			(1.0f - machine->device.power) * definition->device.runtime_maximum_depowered_position_velocity +
			machine->device.power * definition->device.runtime_maximum_powered_position_velocity;
		if (machine->device.position >= 1.0f)
		{
			machine->device.position -= 1.0f;
		}
		machine->device.position_velocity = 0.0f;
		machine->device.flags |= FLAG(_device_position_changed_bit);
		if (machine->device.position_group_index != NONE)
		{
			struct device_group_datum *group = (struct device_group_datum *)datum_get(
				device_groups_data,
				machine->device.position_group_index);

			group->actual_value = machine->device.position;
		}
	}

	/* oxbox (v1.203): an automatic door's look for someone to open for, every 4th tick (machine_automatic_door_update,
	which objects.c's resting machines still run) */
	machine_automatic_door_update(machine_index, machine, definition);

	if (definition->machine.type == _machine_type_door)
	{
		if (machine->device.position == 1.0f)
		{
			machine->machine.door_open_ticks++;
			if (machine->machine.door_open_ticks > definition->machine.runtime_door_open_ticks &&
				machine->device.position_group_index != NONE)
			{
				device_group_set_desired_value(machine->device.position_group_index, 0.0f);
			}
		}
		else
		{
			machine->machine.door_open_ticks = 0;
		}
	}

#if !defined(OXBOX_CROSSPLAY)
	if (TEST_FLAG(definition->machine.flags, _machine_is_elevator_bit) &&
		definition->machine.elevator_node_index != NONE)
	{
		real_matrix4x3 *node_matrix = object_get_node_matrix(
			machine_index,
			(unsigned short)definition->machine.elevator_node_index);

		elevator_offset.i = node_matrix->position.x - machine->machine.elevator_position.x;
		node_position = &node_matrix->position;
		elevator_offset.j = node_position->y - machine->machine.elevator_position.y;
		elevator_offset.k = node_position->z - machine->machine.elevator_position.z;
		if (elevator_offset.i != 0.0f || elevator_offset.j != 0.0f || elevator_offset.k != 0.0f)
		{
			object_count = objects_in_sphere(
				_object_mask_biped,
				_object_mask_biped,
				&machine->object.location,
				&machine->object.bounding_sphere_center,
				machine->object.bounding_sphere_radius,
				elevator_object_indices,
				NUMBEROF(elevator_object_indices));
			if (object_count > 0)
			{
				long remaining_object_count;

				elevator_object_index = elevator_object_indices;
				remaining_object_count = (unsigned short)object_count;
				do
				{
					long biped_index = *elevator_object_index;
					struct biped_datum *biped = biped_get(biped_index);

					if (biped->biped.elevator_object_index == machine_index)
					{
						add_vectors3d(&elevator_offset, (real_vector3d const *)&biped->object.position, (real_vector3d *)&new_position);
						object_translate(biped_index, &new_position, NULL);
					}

					elevator_object_index++;
				}
				while (--remaining_object_count);
			}
		}
		machine->machine.elevator_position = *node_position;
	}
#else
	/* oxbox: the crossplay builds play OpenCE's rule from its network version 30 (OpenCE 1b038802 and 607da502,
	AGPL): the riders are carried after this tick's node matrices are computed (machine_move_elevator_riders, which
	object_update calls), not here by the last tick's movement, one tick late and the wrong way as an elevator
	reverses. The other builds keep the original's, which the Xboxes of other builds play by. */
#endif

	if (TEST_FLAG(machine->device.flags, _device_position_changed_bit))
	{
		object_translate(machine_index, &machine->object.position, NULL);
		machine->device.flags &= ~FLAG(_device_position_changed_bit);
	}
#if defined(OXBOX_ENGINE_COUNT)
	machine_lab[1] += __builtin_ia32_rdtsc() - machine_t0;
#endif

	return TRUE;
}

#if defined(HALO_XBOX_TARGET)
/* oxbox (v1.203): whether a machine would stay as it is in its update (objects.c objects_update's resting machines):
not a platform (always turning), a door shut with no open count running, and the device idle (devices.c
device_resting_idle). Precipice in xemu: 49 machines a tick at ~73 K cycles each, bones and lights worked out again
for doors that never moved */
boolean machine_resting_idle(
	long machine_index)
{
	boolean device_resting_idle(long device_index);
	struct machine_datum *machine = machine_get(machine_index);
	struct machine_definition *definition = machine_definition_get(machine->definition_index);

	if (definition->machine.type == _machine_type_platform)
		return FALSE;
	if (definition->machine.type == _machine_type_door &&
		(machine->device.position == 1.0f || machine->machine.door_open_ticks != 0))
	{
		return FALSE;
	}
	return device_resting_idle(machine_index);
}

/* ... and what a resting machine still does each tick: an automatic door's look for someone to open for */
void machine_resting_update(
	long machine_index)
{
	struct machine_datum *machine = machine_get(machine_index);

	machine_automatic_door_update(machine_index, machine, machine_definition_get(machine->definition_index));
}
#endif

#if defined(OXBOX_CROSSPLAY)
/* port: sample the floor around its node recomputation, rather than carrying
riders by the previous tick's movement (wrong when an elevator reverses). */
boolean machine_get_elevator_position(
	long machine_index,
	real_point3d *position)
{
	struct machine_datum *machine = machine_try_and_get(machine_index);
	struct machine_definition *definition;
	short node;

	if (!machine)
		return FALSE;
	definition = machine_definition_get(machine->definition_index);
	node = definition->machine.elevator_node_index;
	if (!TEST_FLAG(definition->machine.flags, _machine_is_elevator_bit) ||
		!VALID_INDEX(node, machine->object.node_matrices.size / sizeof(real_matrix4x3)))
		return FALSE;
	*position = object_get_node_matrix(machine_index, node)->position;
	return TRUE;
}

/* port: objects.c calls this after computing the new collision nodes. The
same displacement carries riders and moves their floor, including phase snaps. */
void platform_log(char const *format, ...);
#if defined(OXBOX_RIDER_CHECK)
unsigned long long oxbox_rider_check[2];   /* (lab: searches checked, bipeds they'd have carried; logged every 20000) */
#endif
#if defined(HALO_XBOX_TARGET)
/* oxbox (v1.216): whether a biped rides this machine now: its elevator object (bipeds.c sets it each update) is this
machine. A moving elevator searched every tick for the bipeds in its bounding sphere and carried those that ride it;
with none riding, the search found nothing to carry. On a level whose outdoor cluster borders many portals that search
walked them all a tick for each moving machine (DeathTrap: 73 machines, ~51 portals a search, xemu); only a machine
someone rides searches as before.
v1.218: the bipeds are listed once a tick (and again whenever an object has been made since: the object headers' next
identifier), not by a walk of every object header for each machine: on DeathTrap (~80 moving elevator updates a tick)
the walk cost 10-12 K cycles an update, the list 1.4-2 K (xemu, lab -DOXBOX_RIDER_COST). Each listed biped is asked as of now (a deleted one is passed over), so the answer is the same; with more bipeds than
the list holds, every header is walked as in v1.216 */
static long machine_rider_bipeds[128];
static short machine_rider_biped_count = NONE;
static short machine_rider_identifier;
static long machine_rider_time = NONE;

static boolean machine_has_riders(
	long machine_index)
{
	struct data_iterator iterator;
	struct object_header_datum *header;
	long now = game_time_get();
	short k;

	if (machine_rider_time != now || machine_rider_identifier != object_header_data->next_identifier)
	{
		machine_rider_time = now;
		machine_rider_identifier = object_header_data->next_identifier;
		machine_rider_biped_count = 0;
		data_iterator_new(&iterator, object_header_data);
		while ((header = (struct object_header_datum *)data_iterator_next(&iterator)) != NULL)
		{
			if (header->type != _object_type_biped)
				continue;
			if (machine_rider_biped_count >= (short)NUMBEROF(machine_rider_bipeds))
			{
				machine_rider_biped_count = NONE;
				break;
			}
			machine_rider_bipeds[machine_rider_biped_count++] = iterator.datum_index;
		}
	}
	if (machine_rider_biped_count == NONE)
	{
		data_iterator_new(&iterator, object_header_data);
		while ((header = (struct object_header_datum *)data_iterator_next(&iterator)) != NULL)
		{
			if (header->type == _object_type_biped &&
				((struct biped_datum *)header->datum)->biped.elevator_object_index == machine_index)
			{
				return TRUE;
			}
		}
		return FALSE;
	}
	for (k = 0; k < machine_rider_biped_count; k++)
	{
		header = (struct object_header_datum *)datum_try_and_get(object_header_data, machine_rider_bipeds[k]);
		if (header && header->type == _object_type_biped &&
			((struct biped_datum *)header->datum)->biped.elevator_object_index == machine_index)
		{
			return TRUE;
		}
	}
	return FALSE;
}
#endif

void machine_move_elevator_riders(
	long machine_index,
	real_point3d const *previous_position)
{
	struct machine_datum *machine = machine_get(machine_index);
	struct machine_definition *definition = machine_definition_get(machine->definition_index);
	real_point3d *node_position;
	long *elevator_object_index;
	short object_count;
	real_vector3d elevator_offset;
	real_point3d new_position;
	long elevator_object_indices[2048];

	if (TEST_FLAG(definition->machine.flags, _machine_is_elevator_bit) &&
		definition->machine.elevator_node_index != NONE)
	{
		real_matrix4x3 *node_matrix = object_get_node_matrix(
			machine_index,
			(unsigned short)definition->machine.elevator_node_index);

		elevator_offset.i = node_matrix->position.x - previous_position->x;
		node_position = &node_matrix->position;
		elevator_offset.j = node_position->y - previous_position->y;
		elevator_offset.k = node_position->z - previous_position->z;
#if defined(OXBOX_RIDER_COST)
		/* (lab: each way's cost for this machine, every moving elevator update: the search itself, v1.216's walk of every
		object header, the biped list; logged every 20000) */
		if (elevator_offset.i != 0.0f || elevator_offset.j != 0.0f || elevator_offset.k != 0.0f)
		{
			static unsigned long long cost[3], calls;
			unsigned long long t0 = __builtin_ia32_rdtsc(), t1, t2;
			struct data_iterator iterator;
			struct object_header_datum *header;
			boolean walked = FALSE, listed;

			objects_in_sphere(_object_mask_biped, _object_mask_biped, &machine->object.location,
				&machine->object.bounding_sphere_center, machine->object.bounding_sphere_radius, elevator_object_indices,
				NUMBEROF(elevator_object_indices));
			t1 = __builtin_ia32_rdtsc();
			data_iterator_new(&iterator, object_header_data);
			while ((header = (struct object_header_datum *)data_iterator_next(&iterator)) != NULL)
				if (header->type == _object_type_biped &&
					((struct biped_datum *)header->datum)->biped.elevator_object_index == machine_index)
					walked = TRUE;
			t2 = __builtin_ia32_rdtsc();
			listed = machine_has_riders(machine_index);
			cost[0] += t1 - t0;
			cost[1] += t2 - t1;
			cost[2] += __builtin_ia32_rdtsc() - t2;
			if (walked != listed)
				platform_log("rider cost: the list and the walk disagree for machine %lx", (unsigned long)machine_index);
			if (++calls % 20000 == 0)
				platform_log("rider cost: %lu moving elevator updates: search %lu c, every header %lu c, biped list %lu c each",
					(unsigned long)calls, (unsigned long)(cost[0] / calls), (unsigned long)(cost[1] / calls),
					(unsigned long)(cost[2] / calls));
		}
#endif
#if defined(OXBOX_RIDER_CHECK)
		/* (lab: a machine nobody rides searched anyway: a biped it would carry is a difference) */
		if ((elevator_offset.i != 0.0f || elevator_offset.j != 0.0f || elevator_offset.k != 0.0f) &&
			!machine_has_riders(machine_index))
		{
			extern unsigned long long oxbox_rider_check[2];
			short found = objects_in_sphere(_object_mask_biped, _object_mask_biped, &machine->object.location,
				&machine->object.bounding_sphere_center, machine->object.bounding_sphere_radius, elevator_object_indices,
				NUMBEROF(elevator_object_indices));
			short k;

			for (k = 0; k < found; k++)
				if (biped_get(elevator_object_indices[k])->biped.elevator_object_index == machine_index)
					oxbox_rider_check[1]++;
			if (++oxbox_rider_check[0] % 20000 == 0)
			{
				void platform_log(char const *format, ...);

				platform_log("rider check: %lu searches skipped, %lu riders they'd have carried",
					(unsigned long)oxbox_rider_check[0], (unsigned long)oxbox_rider_check[1]);
			}
		}
#endif
		if ((elevator_offset.i != 0.0f || elevator_offset.j != 0.0f || elevator_offset.k != 0.0f)
#if defined(HALO_XBOX_TARGET)
			&& machine_has_riders(machine_index)
#endif
			)
		{
			object_count = objects_in_sphere(
				_object_mask_biped,
				_object_mask_biped,
				&machine->object.location,
				&machine->object.bounding_sphere_center,
				machine->object.bounding_sphere_radius,
				elevator_object_indices,
				NUMBEROF(elevator_object_indices));
			if (object_count > 0)
			{
				long remaining_object_count;

				elevator_object_index = elevator_object_indices;
				remaining_object_count = (unsigned short)object_count;
				do
				{
					long biped_index = *elevator_object_index;
					struct biped_datum *biped = biped_get(biped_index);

					if (biped->biped.elevator_object_index == machine_index)
					{
						add_vectors3d(&elevator_offset, (real_vector3d const *)&biped->object.position, (real_vector3d *)&new_position);
						object_translate(biped_index, &new_position, NULL);
					}

					elevator_object_index++;
				}
				while (--remaining_object_count);
			}
		}
		machine->machine.elevator_position = *node_position;
	}
}
#endif

/* ---------- private code */
