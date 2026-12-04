#ifndef HEADER_GUI_RUNNER_H
#define HEADER_GUI_RUNNER_H

/* Runs a plan's steps one after the other, each as a copy of the app in
 * tool mode (A§Inside), and tells a window what they print and how they
 * end. One run at a time.
 */

#include <stdbool.h>
#include <stddef.h>
#include <windows.h>

#include "cmdline.h"

/* lp: a struct runner_lines *, which the window frees with
 * runner_free_lines(). Many lines come in one message.
 */
#define WM_APP_LINES	(WM_APP + 1)
/* A step ended: wp, its index; lp, its exit code (-1 when it couldn't
 * start). The next step starts only after an exit code of 0.
 */
#define WM_APP_STEP_END	(WM_APP + 2)
/* The run is over: lp, the last exit code; 130 when it was stopped
 * between steps. runner_busy() is false by then.
 */
#define WM_APP_RUN_END	(WM_APP + 3)

struct runner_lines {
	size_t	n;
	/* Without their line ends. */
	char	*line[];
};

/* Copies the plan and starts it; false when a run is going on, or it
 * can't.
 */
bool runner_start(HWND notify, const struct run_plan *p);

/* Writes "stop" to the step's stdin, and starts no other step. */
void runner_stop(void);

/* Closes the step's stdin, which stops it as a closed app would. */
void runner_abandon(void);

bool runner_busy(void);

void runner_free_lines(struct runner_lines *l);

/* For the tests: the exe the steps run, NULL for the app itself; and the
 * running step's process, or NULL.
 */
void runner_set_exe(const wchar_t *exe);
HANDLE runner_process(void);

#endif	/* HEADER_GUI_RUNNER_H */
