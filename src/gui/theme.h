#ifndef HEADER_GUI_THEME_H
#define HEADER_GUI_THEME_H

/* GitHub Dark and GitHub Light (A§Theme). theme.c holds every colour the
 * app draws with; drawing code asks for a role, never a colour.
 */

#include <stdbool.h>
#include <windows.h>

#include "store.h"	/* enum theme */

enum role {
	R_BG,		/* window */
	R_TB,		/* title bar, outer border */
	R_PANEL,	/* main panel, open lists */
	R_CTL,		/* button, dropdown */
	R_CTLH,		/* ... hovered */
	R_CTLP,		/* ... pressed */
	R_FLD,		/* text boxes, log, lists */
	R_CMD,		/* Runs box */
	R_BD,		/* control borders */
	R_LINE,		/* dividers */
	R_FG,		/* text */
	R_FG2,		/* secondary text */
	R_DIS,		/* disabled text */
	R_DBG,		/* disabled background */
	R_DBD,		/* disabled border */
	R_ACC,		/* focus ring, hover border, tick */
	R_GO,		/* Start */
	R_GOH,		/* Start, hovered */
	R_GOFG,		/* Start's text */
	R_STOP,		/* Stop */
	R_STOPFG,	/* Stop's text */
	R_SEL,		/* selected list item */
	R_SELH,		/* hovered list item */
	R_OKBG,		/* "real" band */
	R_OKFG,
	R_BADBG,	/* "fake" band */
	R_BADFG,
	R_GOOD,		/* status colours */
	R_BAD,
	R_WARN,
	R_KTOOL,	/* Runs: tool, option, value, drive, note */
	R_KFLAG,
	R_KVAL,
	R_KDEV,
	R_KNOTE,
	R_KHEAD,	/* log: header, ##, dimmed, label, percent */
	R_KSECT,
	R_KDIM,
	R_KLABEL,
	R_KPCT,
	R_SW,		/* graph: write */
	R_SR,		/* graph: read */
	R_COUNT
};

/* A role's colour in the current theme. */
COLORREF theme_color(enum role r);

/* Role a over role b at pct percent, such as the graph's faint fill. */
COLORREF theme_blend(enum role a, enum role b, int pct);

/* A role's colour in a theme; CLR_INVALID for a role or theme it lacks. */
COLORREF theme_color_of(enum theme t, enum role r);

/* A solid brush of a role's colour in the current theme. The theme keeps
 * it: don't delete it.
 */
HBRUSH theme_brush(enum role r);

enum theme theme_current(void);

/* Switches the theme. With a top-level window: its title bar follows the
 * theme, its children's scroll bars turn dark or light, and it repaints.
 */
void theme_set(enum theme t, HWND top);

/* Windows' app mode: AppsUseLightTheme, dark when it's missing. */
enum theme theme_from_windows(void);

/* The theme at start: Windows' on the first start (no settings yet), then
 * the one saved.
 */
enum theme theme_at_start(bool settings_loaded, enum theme saved);

#endif	/* HEADER_GUI_THEME_H */
