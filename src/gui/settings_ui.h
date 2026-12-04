#ifndef HEADER_GUI_SETTINGS_UI_H
#define HEADER_GUI_SETTINGS_UI_H

/* The left column: the action's settings in titled groups (A§Settings). */

#include <stdbool.h>
#include <stdint.h>
#include <windows.h>

#include "drivelist.h"
#include "store.h"

/* The controls' ids. */
#define SETTINGS_ID_FIRST	1000
#define SETTINGS_ID_LAST	1999

/* What the settings show besides their values. */
struct settings_view {
	/* The drive: its size, partition table, and whether it's on USB.
	 * NULL when there is none.
	 */
	const struct drive	*drive;
	/* Free space in the action's folder; 0 when not known. */
	uint64_t		free_bytes;
	/* Fix capacity's Last sector came from the drive's last check. */
	bool			last_from_check;
};

/* Makes the controls of action a in parent, with s's values, in place of
 * the action's before. They stand on R_PANEL.
 */
void settings_ui_show(HWND parent, enum action a,
	const struct app_settings *s, const struct settings_view *v);

/* Puts them in the column r, from its top; returns where they end. */
int settings_ui_place(const RECT *r);

/* The height action a's settings take in a column w pixels wide. */
int settings_ui_height(HWND parent, enum action a, int w);

/* Reads the controls back into s: NULL, or what's wrong with them, such
 * as "Max read speed: whole numbers only."
 */
const char *settings_ui_read(struct app_settings *s);

/* The control is one of them. */
bool settings_ui_owns(int id);

/* The id is the Browse... button; settings_ui_set_folder() then puts the
 * folder chosen in the box.
 */
bool settings_ui_is_browse(int id);
void settings_ui_set_folder(const wchar_t *folder);

/* Locked during a run. */
void settings_ui_enable(bool on);

/* For the tests: the control whose label is label (the edit box or
 * dropdown of a row, not its label), or NULL.
 */
HWND settings_ui_find(const wchar_t *label);

#endif	/* HEADER_GUI_SETTINGS_UI_H */
