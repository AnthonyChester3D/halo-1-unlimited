/*
PHYSICAL_MEMORY_MAP.H

header included in hcex build.
*/

#ifndef __PHYSICAL_MEMORY_MAP_H
#define __PHYSICAL_MEMORY_MAP_H
#pragma once

/* ---------- constants */

/* port: the tag cache's size, which the loader checks a map's tag data and
structure bsps against (cache_files.c) */
#define TAG_CACHE_SIZE 0x1600000
/* port (v1.338): the most a map's tag data and structure bsps may take when the texture cache lies right after the
tag cache (an Xbox): 5 MB more, taken from the texture cache's first pages while that map is loaded (cache_files.c
cache_file_tag_space_set). Older builds refuse a map that uses it */
#define TAG_SPACE_MOST 0x1B00000

/* ---------- macros */

/* ---------- structures */

/* ---------- prototypes/PHYSICAL_MEMORY_MAP.C */

void physical_memory_allocate(void);
void physical_memory_verify(void);
void physical_memory_free(void);

void *physical_memory_get_game_state_base_address(void);
void *physical_memory_get_tag_cache_base_address(void);
long physical_memory_get_tag_space_most(void);
void *physical_memory_get_texture_cache_base_address(void);
void *physical_memory_get_sound_cache_base_address(void);
/* port: the texture and sound caches' sizes (oxbox: larger on a console with 128 MB, chosen at start-up by
physical_memory_allocate) */
long physical_memory_get_texture_cache_size(void);
long physical_memory_get_sound_cache_size(void);

/* ---------- globals */

/* ---------- public code */

#endif // __PHYSICAL_MEMORY_MAP_H
