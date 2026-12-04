#ifndef HEADER_GUI_OUTPUT_H
#define HEADER_GUI_OUTPUT_H

/* Output: the tools' log, coloured by logcolor.h (A§Output). It keeps
 * every run, each after a header, until Clear.
 */

#include <stdbool.h>
#include <stddef.h>
#include <windows.h>

#include "actions.h"
#include "drivelist.h"

/* Makes the log: a read-only RichEdit, showing a hint while empty. */
HWND output_create(HWND parent, int id);

/* Lines at the end of the log, split at '\n'. */
void output_append(const char *text);

/* "──── Check capacity · Disk 7 (K:) · 18:39 ────", before a run. */
void output_header(enum action a, const struct drive *d);

/* Colours the log again, after the theme changes. */
void output_recolor(void);

bool output_empty(void);
void output_clear(void);

/* Copy log: the whole log to the clipboard. */
bool output_copy(HWND owner);

/* Save log...: asks where, then writes the log as UTF-8; the file's name
 * goes in name. Returns 1 when saved, 0 when cancelled, -1 on failure.
 */
int output_save(HWND owner, wchar_t *name, size_t n);

#endif	/* HEADER_GUI_OUTPUT_H */
