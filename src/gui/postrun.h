#ifndef HEADER_GUI_POSTRUN_H
#define HEADER_GUI_POSTRUN_H

/* The app's own steps after the tools (A§Actions, A§Inside): Fill and
 * verify's test files deleted; after f3fix, the new volume waited for,
 * then formatted.
 */

#include <stdbool.h>
#include <stdint.h>
#include <wchar.h>
#include <windows.h>

#include "actions.h"
#include "cmdline.h"
#include "drivelist.h"

/* Deletes folder's NUM.h2w files with first <= NUM <= last; last < 0 is
 * no end. Returns how many were deleted.
 */
int postrun_delete_files(const wchar_t *folder, int64_t first, int64_t last);

/* A volume, as Windows places it: on how many disks, the first of them,
 * and where on it, in bytes.
 */
struct postrun_volume {
	int		disks;
	int		disk;
	uint64_t	offset, length;
};

enum { VOL_OK, VOL_WAIT, VOL_TWIN };

/* Whether to format volume v, with list the drives present: it must be
 * the partition f3fix wrote, sectors first to last of sector bytes, on
 * the drive alike d (serial number, model and size). VOL_WAIT: not yet,
 * or not this one. VOL_TWIN: another drive alike is plugged in, so which
 * one is d can't be told.
 */
int postrun_check_volume(const struct drive *d, const struct drive *list,
	size_t n, const struct postrun_volume *v, int64_t first, int64_t last,
	unsigned int sector);

/* Where Windows places the volume at letter; false when there's none. */
bool postrun_volume_place(wchar_t letter, struct postrun_volume *v);

/* The bytes per sector of disk number disk; 0 when it can't be read. */
unsigned int postrun_sector_size(int disk);

/* Formats the volume at root ("K:\") as fs ("fat32", "exfat", "ntfs" or
 * "fat16"), with no console window; progress, if not NULL, gets 0..100.
 * Returns NULL when done, else why not.
 */
const char *postrun_format(const wchar_t *root, const char *fs,
	const wchar_t *label, bool quick, bool removable,
	void (*progress)(unsigned int pct));

/* The steps after a run, on a thread of their own, telling notify with
 * WM_APP_POSTRUN: wParam is a PR_*, lParam as below.
 */
#define WM_APP_POSTRUN	(WM_APP + 4)
enum {
	PR_STEP,	/* lParam: the step's id, "delete-files" or "format" */
	PR_REPLUG,	/* lParam: 1 asks for a replug, 0 no longer */
	PR_LOCK,	/* lParam: 1 while Stop can't stop it (a format) */
	PR_PROGRESS,	/* lParam: 0..1000 */
	PR_LOG,		/* lParam: a line for the log, malloc'd; free it */
	PR_DONE,	/* lParam: a PR_* outcome */
};
enum { PR_OK, PR_FAILED, PR_STOPPED };

/* Whether the plan has steps after its tools, given how they ended. */
bool postrun_due(const struct run_plan *p, int code);

/* Starts p's steps after the tools on drive d; false when it can't. */
bool postrun_start(HWND notify, const struct run_plan *p,
	const struct drive *d);

/* Stop: the steps end at the next safe point; a format runs to its end. */
void postrun_stop(void);

/* After PR_DONE: the thread is waited for and closed. */
void postrun_finish(void);

#endif	/* HEADER_GUI_POSTRUN_H */
