#ifndef HEADER_GUI_PANEL_H
#define HEADER_GUI_PANEL_H

/* The right panel (A§Right panel): before a run, what the action does and
 * the drive's history; during it, the steps, progress and figures; after
 * it, the results. A child window that draws itself; its buttons' clicks
 * go to its parent as WM_COMMAND.
 */

#include <stdbool.h>
#include <stdint.h>
#include <windows.h>

#include "actions.h"
#include "cmdline.h"
#include "drivelist.h"
#include "mrparse.h"
#include "report.h"

/* Its buttons: Show graph / Hide graph, Fix capacity..., Check
 * capacity...
 */
#define PANEL_ID_GRAPH	2000
#define PANEL_ID_FIX	2001
#define PANEL_ID_CHECK	2002

HWND panel_create(HWND parent, int id);

/* Before a run: action a on drive d, which may be NULL; erases when the
 * run would erase the files on the drive. The drive's history is read
 * again.
 */
void panel_before(enum action a, const struct drive *d, bool erases);

/* A run of plan p starts. */
void panel_run(enum action a, const struct run_plan *p);
void panel_event(const struct ev_line *l);
/* A step the app runs itself after the tools: "delete-files" or
 * "format".
 */
void panel_step(const char *id);
/* That step failed. */
void panel_post_failed(void);
/* Shows what came in since the last call. */
void panel_update(void);
/* The run ended. Its results stay until panel_before() or panel_run(). */
void panel_after(int exit_code);

/* The last run, during and after it. */
const struct report *panel_report(void);

/* The graph, shown or not. */
void panel_set_graph(bool on);

#endif	/* HEADER_GUI_PANEL_H */
