#ifndef HEADER_LIBMR_H
#define HEADER_LIBMR_H

/* Machine-readable progress: lines of the form "@f3 <event> key=value ...".
 * See doc/machine-readable.rst for the events and their keys.
 */

#include <stdbool.h>
#include <stdint.h>

/* Exit code of a tool stopped by the user. */
#define F3_EXIT_STOPPED	130

/* Long-only argp keys of the two options every tool takes. */
#define MR_OPT_MACHINE_READABLE	0x100
#define MR_OPT_STOP_FROM_STDIN	0x101

/* The argp entries of those options. */
#define MR_ARGP_OPTIONS							\
	{"machine-readable",	MR_OPT_MACHINE_READABLE, NULL,	0,	\
		"Print progress lines for front ends",		2},	\
	{"stop-from-stdin",	MR_OPT_STOP_FROM_STDIN,	NULL,	0,	\
		"Stop safely on a \"stop\" line or the end of stdin", 0}

/* Call first in main(); starts the millisecond clock. */
void mr_init(const char *tool);

/* Turn the machine lines on; prints the start event. */
void mr_enable(void);

bool mr_enabled(void);

/* Milliseconds since mr_init(). */
uint64_t mr_now_ms(void);

/* Print "@f3 <event> <fmt>" and flush; nothing when disabled. */
void mr_event(const char *event, const char *fmt, ...)
	__attribute__((format(printf, 2, 3)));

/* End the text line in progress when enabled, so the events that follow
 * start lines of their own.
 */
void mr_break_line(void);

/* Print an error event whose cause is derived from @err. */
void mr_error_errno(int err);

/* The same, with the count of blocks that couldn't be put back. */
void mr_error_unrestored(int err, uint64_t unrestored);

/* Print the end event; returns @code. */
int mr_exit(int code);

#endif	/* HEADER_LIBMR_H */
