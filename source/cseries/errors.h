/*
ERRORS.H
*/

#ifndef __ERRORS_H
#define __ERRORS_H
#pragma once

/* ---------- constants */

enum
{
	_error_immediate = 0,
	_error_delayed,
	_error_silent,
	_error_log,
	NUMBER_OF_ERROR_MESSAGE_PRIORITIES,
};

enum
{
	ERROR_MESSAGE_BUFFER_MAXIMUM_SIZE = 2048,
};

/* ---------- structures */

struct error_global_data
{
	boolean delayed;
	boolean output_to_debug_file;
	boolean display_state;
	boolean recursion_lock;
	boolean overflow_suppression;
	boolean suppress_all;
	short message_buffer_size;
	char message_buffer[ERROR_MESSAGE_BUFFER_MAXIMUM_SIZE];
};

/* ---------- prototypes/ERRORS.C */

void errors_initialize(
	void);
void errors_dispose(
	void);
void errors_output_to_debug_file(
	boolean output_to_debug_file);
void errors_overflow_suppression_enable(
	boolean overflow_suppression);
char *error_get(
	void);
boolean errors_handle(
	void);
void errors_clear(
	void);
void error(
	short priority,
	const char *format,
	...);

void write_to_error_file(
	char *string,
	boolean date);

#if defined(HALO_XBOX_TARGET)
/* oxbox (v1.314): a message never seen in a console's debug.txt is written as where it is, its code's address (the
build's oxbox.elf names the function): the text and what it reports aren't in the image. Other builds write it all */
void error_at_site(
	short priority);
#define error_where(priority, ...) error_at_site(priority)
/* oxbox (v1.314): a map is starting: how many lines each flooding place left out in the last one */
void error_sites_new_map(
	void);
/* oxbox (v1.314): network_event's caller and format, so its lines count by where they come from */
void error_site_next(
	void const *site,
	char const *format);
#else
#define error_where error
#endif

/* ---------- globals */

extern struct error_global_data error_globals;

/* ---------- public code */



#endif // __ERRORS_H
