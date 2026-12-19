/*
OXBOX_COLLISION_LAB.C

Lab builds only (-DOXBOX_COLLISION_PROFILE): who calls the collision tests, and what they cost. Every entry point of
the collision code (collisions.c's tests and moves, collision_bsp.c's BSP vector and sphere tests, bsp3d.c's point
lookup) is wrapped where it's defined; only the outermost call is recorded (the tests it makes inside count toward
it), keyed by the test, its caller and its caller's caller (return addresses: tools/collision_lab.py names them),
with calls and processor cycles. Every 10 seconds (oxbox_input.c's memory report) the log gets "collisions 10 s:"
with the ticks run, the cycles spent in all, and the most costly keys.
*/

#if defined(OXBOX_COLLISION_PROFILE)

int snprintf(char *, unsigned int, char const *, ...);
void platform_log(char const *, ...);
void *memset(void *, int, unsigned int);
long game_time_get(void);

enum { CP_SLOTS = 4096, CP_KINDS = 13, CP_SHOWN = 40 };

static char const *const cp_names[CP_KINDS] = { "test_vector", "features_in_sphere", "test_sphere", "test_point",
	"test_pill", "move_sphere", "move_point", "move_pill", "objects_in_sphere", "fix_pill", "bsp_test_vector",
	"bsp_test_sphere", "bsp3d_test_point" };

static struct cp_slot
{
	unsigned long kind, caller, caller2, calls;
	unsigned long long cycles;
} cp_table[CP_SLOTS];

int oxbox_cp_depth;
/* (inside the features gathered: [0] for a biped's move (collision_move_pill), [1] the rest. Cycles in the level's
BSP sphere test, its features, the objects' loop; objects in the clusters, objects whose features were gathered;
features found in the level; the move through them (cycles, moves); gathers, leaves, radius in thousandths; features
in all) */
unsigned long long oxbox_cp_parts[2][12];
unsigned long long oxbox_cp_bsp[16];   /* (collision_bsp.c: inside the BSP sphere tests) */
/* (collisions.c: the objects gathered by type, [0] biped moves [1] the rest: gathered, cycles, those that added a
feature; collision_fix_pill's parts: calls, cycles, the gather's cycles, features, candidates, their point tests'
cycles, the nudges' point tests, the nudges' cycles, -, the largest call) */
unsigned long long oxbox_cp_types[2][16][3];
unsigned long long oxbox_cp_fix[10];
#if defined(OXBOX_COLLISION_CHECK)
unsigned long long oxbox_kept_check[4];
#endif
#if defined(OXBOX_GATHER_REPEAT)
unsigned long long oxbox_gr[16];
#endif
#if defined(OXBOX_VECTOR_SPLIT)
unsigned long long oxbox_vs[24][18];
unsigned long oxbox_vs_generation;
#endif
#if defined(OXBOX_NEIGHBOUR_CHECK)
extern unsigned long long oxbox_neighbour_check[4];
#endif
int oxbox_cp_in_move;
static unsigned long long cp_kind_cycles[CP_KINDS], cp_window_start;
static unsigned long cp_kind_calls[CP_KINDS], cp_lost;
static long cp_ticks_start;

void oxbox_cp_note(int kind, unsigned long caller, unsigned long caller2, unsigned long long cycles)
{
	unsigned long slot = ((caller * 2654435761u) ^ (caller2 * 40503u) ^ (unsigned long)kind * 97u) & (CP_SLOTS - 1);
	long k;

	cp_kind_cycles[kind] += cycles;
	cp_kind_calls[kind]++;
	for (k = 0; k < CP_SLOTS; k++, slot = (slot + 1) & (CP_SLOTS - 1))
	{
		struct cp_slot *s = &cp_table[slot];

		if (s->calls && s->kind == (unsigned long)kind && s->caller == caller && s->caller2 == caller2)
		{
			s->calls++;
			s->cycles += cycles;
			return;
		}
		if (!s->calls)
		{
			s->kind = (unsigned long)kind;
			s->caller = caller;
			s->caller2 = caller2;
			s->calls = 1;
			s->cycles = cycles;
			return;
		}
	}
	cp_lost++;
}

void oxbox_cp_dump(void)
{
	unsigned long long now = __builtin_ia32_rdtsc(), total = 0;
	long ticks = game_time_get(), k, n;
	char line[900];
	int used;

	for (k = 0; k < CP_KINDS; k++)
		total += cp_kind_cycles[k];
	if (cp_window_start && total)
	{
		used = snprintf(line, sizeof(line), "collisions 10 s: %ld ticks, wall %lu Kc, collision %lu Kc (%lu lost); by test:",
			ticks - cp_ticks_start, (unsigned long)((now - cp_window_start) / 1000), (unsigned long)(total / 1000), cp_lost);
		for (k = 0; k < CP_KINDS; k++)
		{
			if (cp_kind_calls[k] && used < (int)sizeof(line) - 60)
				used += snprintf(line + used, sizeof(line) - used, " %s %lu/%lu Kc", cp_names[k], cp_kind_calls[k],
					(unsigned long)(cp_kind_cycles[k] / 1000));
		}
		platform_log("%s", line);
		for (k = 0; k < 2; k++)
		{
			unsigned long long *q = oxbox_cp_parts[k];

			if (q[8])
				platform_log("collision parts (%s): %lu gathers: bsp sphere %lu Kc, bsp features %lu Kc, objects %lu Kc "
					"(%lu in the clusters, %lu gathered); %lu leaves, radius %lu mm, %lu level features, %lu features in "
					"all a gather on average; the moves: %lu, %lu Kc", k ? "the rest" : "biped moves", (unsigned long)q[8],
					(unsigned long)(q[0] / 1000), (unsigned long)(q[1] / 1000), (unsigned long)(q[2] / 1000),
					(unsigned long)q[3], (unsigned long)q[4], (unsigned long)(q[9] / q[8]), (unsigned long)(q[10] / q[8]),
					(unsigned long)(q[5] / q[8]), (unsigned long)(q[11] / q[8]), (unsigned long)q[7],
					(unsigned long)(q[6] / 1000));
		}
		if (oxbox_cp_bsp[0])
		{
			unsigned long long *b = oxbox_cp_bsp, c = b[0];

			platform_log("collision bsp spheres: %lu calls; a call: %lu.%lu 3D nodes, %lu.%lu leaves, %lu.%lu 2D references "
				"(%lu.%lu walked), %lu.%lu 2D nodes, %lu.%lu surface tests (%lu.%lu again); 2D walks %lu Kc in all, surface "
				"tests %lu Kc", (unsigned long)c, (unsigned long)(b[1] / c), (unsigned long)(b[1] * 10 / c % 10),
				(unsigned long)(b[2] / c), (unsigned long)(b[2] * 10 / c % 10), (unsigned long)(b[3] / c),
				(unsigned long)(b[3] * 10 / c % 10), (unsigned long)(b[4] / c), (unsigned long)(b[4] * 10 / c % 10),
				(unsigned long)(b[5] / c), (unsigned long)(b[5] * 10 / c % 10), (unsigned long)(b[6] / c),
				(unsigned long)(b[6] * 10 / c % 10), (unsigned long)(b[7] / c), (unsigned long)(b[7] * 10 / c % 10),
				(unsigned long)(b[8] / 1000), (unsigned long)(b[9] / 1000));
			platform_log("collision bsp spheres kept: %lu handed back (of %lu calls); different from a walk %lu",
				(unsigned long)b[13], (unsigned long)c, (unsigned long)b[12]);
#if defined(OXBOX_COLLISION_CHECK)
			platform_log("collision check: surfaces passed over that would have added %lu; objects passed over by "
				"the copy: vectors %lu (hit anyway %lu), gathers %lu (features anyway %lu)",
				(unsigned long)(b[10] & 0xFFFF), (unsigned long)(b[11] >> 32), (unsigned long)(b[11] & 0xFFFFFFFF),
				(unsigned long)(b[10] >> 32), (unsigned long)((b[10] >> 16) & 0xFFFF));
			platform_log("collision check: kept lists read %lu (different from a walk now %lu); their objects passed "
				"over %lu (hit anyway %lu)", (unsigned long)oxbox_kept_check[0], (unsigned long)oxbox_kept_check[1],
				(unsigned long)oxbox_kept_check[2], (unsigned long)oxbox_kept_check[3]);
			memset(oxbox_kept_check, 0, sizeof(oxbox_kept_check));
#endif
		}
		{
			static char const *type_names[16] = { "biped", "vehicle", "weapon", "equipment", "garbage", "projectile",
				"scenery", "machine", "control", "light fixture", "placeholder", "sound scenery", "?", "?", "?", "?" };

			for (k = 0; k < 2; k++)
			{
				int at = snprintf(line, sizeof(line), "collision gathered (%s):", k ? "the rest" : "biped moves");

				for (n = 0; n < 16; n++)
				{
					unsigned long long *t = oxbox_cp_types[k][n];

					if (t[0] && at < (int)sizeof(line) - 80)
						at += snprintf(line + at, sizeof(line) - at, " %s %lu (%lu Kc, %lu with features)", type_names[n],
							(unsigned long)t[0], (unsigned long)(t[1] / 1000), (unsigned long)t[2]);
				}
				if (at > 30)
					platform_log("%s", line);
			}
			if (oxbox_cp_fix[0])
				platform_log("collision fix pill: %lu calls, %lu Kc (largest %lu Kc): the gather %lu Kc (%lu features a call), "
					"%lu candidates (%lu Kc in their point tests), %lu nudge point tests (%lu Kc)",
					(unsigned long)oxbox_cp_fix[0], (unsigned long)(oxbox_cp_fix[1] / 1000),
					(unsigned long)(oxbox_cp_fix[9] / 1000), (unsigned long)(oxbox_cp_fix[2] / 1000),
					(unsigned long)(oxbox_cp_fix[3] / oxbox_cp_fix[0]), (unsigned long)oxbox_cp_fix[4],
					(unsigned long)(oxbox_cp_fix[5] / 1000), (unsigned long)oxbox_cp_fix[6],
					(unsigned long)(oxbox_cp_fix[7] / 1000));
#if defined(OXBOX_NEIGHBOUR_CHECK)
			platform_log("collision neighbours check: %lu lists used, %lu objects passed over, %lu of them the test would "
				"have looked at, %lu lists out of order", (unsigned long)oxbox_neighbour_check[0],
				(unsigned long)oxbox_neighbour_check[1], (unsigned long)oxbox_neighbour_check[2],
				(unsigned long)oxbox_neighbour_check[3]);
#endif
		}
#if defined(OXBOX_GATHER_REPEAT)
		if (oxbox_gr[0])
		{
			unsigned long long *g = oxbox_gr;

			platform_log("collision biped gathers: %lu; vs the biped's last: same %lu (%lu Kc), inside it grown 1 mm %lu "
				"(%lu Kc), 1 cm %lu (%lu Kc), 5 cm %lu (%lu Kc), 10 cm %lu (%lu Kc), 25 cm %lu (%lu Kc), farther %lu (%lu Kc)",
				(unsigned long)g[0], (unsigned long)g[1], (unsigned long)(g[9] / 1000), (unsigned long)g[2],
				(unsigned long)(g[10] / 1000), (unsigned long)g[3], (unsigned long)(g[11] / 1000), (unsigned long)g[4],
				(unsigned long)(g[12] / 1000), (unsigned long)g[5], (unsigned long)(g[13] / 1000), (unsigned long)g[6],
				(unsigned long)(g[14] / 1000), (unsigned long)g[7], (unsigned long)(g[15] / 1000));
			memset(oxbox_gr, 0, sizeof(oxbox_gr));
		}
#endif
#if defined(OXBOX_VECTOR_SPLIT)
		{
			extern unsigned long long oxbox_vs[24][18];

			if (oxbox_vs[23][5])
			{
				unsigned long long *v = oxbox_vs[23];

				platform_log("collision gathers' cluster walks: %lu, objects walked %lu (passed over %lu); walks again "
					"unchanged %lu (%lu objects)", (unsigned long)v[5], (unsigned long)v[6], (unsigned long)v[7],
					(unsigned long)v[16], (unsigned long)v[17]);
			}
			for (k = 0; k < 23; k++)
			{
				unsigned long long *v = oxbox_vs[k], c = v[0];

				if (!c)
					continue;
				platform_log("collision vectors (user %ld): %lu calls, %lu Kc; a call: %lu c, level %lu c (%lu%% hit), %lu.%lu "
					"leaves, %lu.%lu clusters, %lu.%lu m; objects walked %lu.%lu (%lu.%lu of a tested type), passed over %lu.%lu, "
					"tested %lu.%lu (%lu c), loop %lu c (in %lu%% of calls), hit an object %lu%%; cluster walks from kept lists "
					"%lu of %lu (%lu objects of %lu)", k, (unsigned long)c,
					(unsigned long)(v[1] / 1000), (unsigned long)(v[1] / c), (unsigned long)(v[2] / c),
					(unsigned long)(v[3] * 100 / c), (unsigned long)(v[4] / c), (unsigned long)(v[4] * 10 / c % 10),
					(unsigned long)(v[5] / c), (unsigned long)(v[5] * 10 / c % 10), (unsigned long)(v[11] / c / 1000),
					(unsigned long)(v[11] / c / 100 % 10), (unsigned long)(v[6] / c), (unsigned long)(v[6] * 10 / c % 10),
					(unsigned long)(v[12] / c), (unsigned long)(v[12] * 10 / c % 10), (unsigned long)(v[7] / c),
					(unsigned long)(v[7] * 10 / c % 10), (unsigned long)(v[8] / c), (unsigned long)(v[8] * 10 / c % 10),
					(unsigned long)(v[15] / c), (unsigned long)(v[10] / c), (unsigned long)(v[14] * 100 / c),
					(unsigned long)(v[9] * 100 / c), (unsigned long)v[16], (unsigned long)v[5], (unsigned long)v[17],
					(unsigned long)v[6]);
			}
			memset(oxbox_vs, 0, sizeof(oxbox_vs));
		}
#endif
		for (n = 0; n < CP_SHOWN; n++)
		{
			long best = -1;

			for (k = 0; k < CP_SLOTS; k++)
				if (cp_table[k].calls && (best < 0 || cp_table[k].cycles > cp_table[best].cycles))
					best = k;
			if (best < 0)
				break;
			platform_log("collision caller: %s %lx %lx: %lu calls, %lu Kc", cp_names[cp_table[best].kind],
				cp_table[best].caller, cp_table[best].caller2, cp_table[best].calls,
				(unsigned long)(cp_table[best].cycles / 1000));
			cp_table[best].cycles = 0;
			cp_table[best].calls = 0;
		}
	}
	for (k = 0; k < CP_SLOTS; k++)
		cp_table[k].calls = 0;
	for (k = 0; k < CP_KINDS; k++)
	{
		cp_kind_cycles[k] = 0;
		cp_kind_calls[k] = 0;
	}
	cp_lost = 0;
	for (k = 0; k < 2; k++)
		for (n = 0; n < 12; n++)
			oxbox_cp_parts[k][n] = 0;
	for (n = 0; n < 16; n++)
		oxbox_cp_bsp[n] = 0;
	memset(oxbox_cp_types, 0, sizeof(oxbox_cp_types));
	memset(oxbox_cp_fix, 0, sizeof(oxbox_cp_fix));
	cp_window_start = __builtin_ia32_rdtsc();
	cp_ticks_start = ticks;
}

#endif
