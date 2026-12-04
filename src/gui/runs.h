#ifndef HEADER_GUI_RUNS_H
#define HEADER_GUI_RUNS_H

/* Runs: the commands the action runs, coloured (A§Runs). */

#include <stdbool.h>
#include <stddef.h>
#include <windows.h>

#include "cmdline.h"
#include "theme.h"

struct runs_span {
	size_t		start, len;
	enum role	role;
	bool		bold, italic;
};

/* A line's pieces, in order: the tool, options, values and the drive,
 * with the spaces and = between them in R_FG; a note line is all
 * R_KNOTE. Returns how many.
 */
size_t runs_spans(const char *line, struct runs_span *out, size_t max);

/* Makes the Runs box: a read-only RichEdit. */
HWND runs_create(HWND parent, int id);

/* Shows the plan's lines, coloured, or "Nothing to run" when it has none.
 * Call again when the theme changes.
 */
void runs_show(HWND runs, const struct run_plan *p);

#endif	/* HEADER_GUI_RUNS_H */
