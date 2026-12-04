#ifndef HEADER_GUI_CTL_H
#define HEADER_GUI_CTL_H

/* The controls the app draws itself in the theme's colours (A§Sizes).
 * They stay standard Windows controls, so the keyboard and screen readers
 * keep working: the parent passes its messages to ctl_parent_proc() first.
 */

#include <stdbool.h>
#include <windows.h>

#include "theme.h"

/* Sizes in pixels at 96 dpi; ctl_scale() gives them at a window's dpi. */
#define CTL_MARGIN	10
#define CTL_BUTTON_H	23
#define CTL_BUTTON_W	75	/* the least; a button grows to fit its text */
#define CTL_BUTTON_PAD	12	/* each side of a button's text */
#define CTL_EDIT_H	21
#define CTL_DROP_H	23
#define CTL_DROP_W	112	/* in the settings */
#define CTL_SPEED_W	52
#define CTL_CHECK_BOX	13
#define CTL_CHECK_GAP	6	/* between a box and its text */
#define CTL_TAG_GAP	8

int ctl_dpi(HWND w);
int ctl_scale(int px, int dpi);

/* Borders and lines: 1 px up to 191 dpi, 2 px from 192. */
int ctl_border(int dpi);

/* Segoe UI 9 pt, its bold, Segoe UI 8 pt for tags and hints, and Consolas
 * 8 pt for the log and Runs. Kept for each dpi asked for; don't delete them.
 */
/* FONT_TITLE: the right panel's title, Segoe UI 11 pt. */
enum ctl_font {
	FONT_UI, FONT_BOLD, FONT_SMALL, FONT_MONO, FONT_TITLE, FONT_COUNT
};
HFONT ctl_font(enum ctl_font f, int dpi);

/* A button's width for its text, measured with the font selected in dc:
 * max(75, text + padding) at 96 dpi, scaled to dpi.
 */
int ctl_button_width(HDC dc, int dpi, const wchar_t *text);

enum ctl_look {
	LOOK_BUTTON,	/* push button */
	LOOK_PRIMARY,	/* the button to press next: an accent border */
	LOOK_GO,	/* Start */
	LOOK_STOP,	/* Stop */
	LOOK_CHECK,	/* checkbox, with a tool tag and a hint if set */
	LOOK_MODE,	/* the status bar's dark mode switch: moon or sun */
	LOOK_DROP,	/* dropdown */
	LOOK_NUMBER,	/* text box */
	LOOK_TITLE,	/* a group's title and its line */
	LOOK_LABEL,	/* plain text */
	LOOK_COUNT
};

/* States, as painted. */
#define CTL_HOT		0x01u
#define CTL_PRESSED	0x02u
#define CTL_FOCUS	0x04u
#define CTL_DISABLED	0x08u
#define CTL_CHECKED	0x10u
#define CTL_SELECTED	0x20u	/* list items */

/* What a control or a list item shows. */
struct ctl_view {
	const wchar_t	*text;
	/* After the text, smaller: a tool's name, or a drive's tag. */
	const wchar_t	*tag;
	enum role	tag_role;
	/* 0: CTL_TAG_GAP after the text; else this far from the left edge,
	 * so the tags of a group line up.
	 */
	int		tag_x;
	/* A second line, smaller, in secondary text. */
	const wchar_t	*hint;
	/* What it stands on: R_BG (the default) or R_PANEL. */
	enum role	bg;
};

/* Paints a control in the current theme; the tests paint on bitmaps. */
void ctl_paint(HDC dc, const RECT *r, int dpi, enum ctl_look look,
	const struct ctl_view *v, unsigned int state);

/* Paints an item of an open dropdown. */
void ctl_paint_item(HDC dc, const RECT *r, int dpi, const struct ctl_view *v,
	unsigned int state);

/* Makes a control of a look, as a child of parent with that id: a button,
 * a checkbox (LOOK_CHECK and LOOK_MODE), a dropdown list, an edit box or a
 * static text. Its font follows parent's dpi. Size and place it with
 * SetWindowPos; a dropdown's height there is its open list's.
 */
HWND ctl_create(HWND parent, int id, enum ctl_look look, const wchar_t *text);

/* A font other than its look's, such as FONT_SMALL for a hint. */
void ctl_set_font(HWND c, enum ctl_font f);

/* After the window moved to a screen of another dpi: each control of
 * parent gets its font at the new dpi, and dropdowns their height.
 */
void ctl_update_dpi(HWND parent);

/* Start becomes Stop, and back. */
void ctl_set_look(HWND c, enum ctl_look look);

/* What a control stands on (R_BG by default), and a label's text colour
 * (R_FG by default).
 */
void ctl_set_bg(HWND c, enum role bg);
void ctl_set_fg(HWND c, enum role fg);

/* The tag and hint a checkbox shows besides its text. The strings are
 * copied.
 */
void ctl_set_tag(HWND c, const wchar_t *tag, enum role role, int tag_x);
void ctl_set_hint(HWND c, const wchar_t *hint);

/* A dropdown's items; a disabled item can't be selected. Returns the
 * item's index, or -1.
 */
int ctl_drop_add(HWND c, const wchar_t *text, const wchar_t *tag,
	enum role tag_role, bool disabled);
void ctl_drop_clear(HWND c);

/* Item i's tag (NULL when it has none, or there is no item i), its colour
 * and whether it's disabled; role and disabled may be NULL.
 */
const wchar_t *ctl_drop_item(HWND c, int i, enum role *role, bool *disabled);

/* The parent's messages for its controls: painting, colours, hover.
 * Returns true, with *res set, when it handled msg.
 */
bool ctl_parent_proc(HWND parent, UINT msg, WPARAM wp, LPARAM lp,
	LRESULT *res);

#endif	/* HEADER_GUI_CTL_H */
