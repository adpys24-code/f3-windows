#ifndef HEADER_GUI_LAYOUT_H
#define HEADER_GUI_LAYOUT_H

/* Where everything goes in the window (A§Window, A§Sizes). */

#include <windows.h>

/* The column of settings, and the least of the rest, at 96 dpi. */
#define LAYOUT_LEFT_W		250
#define LAYOUT_RIGHT_MIN_W	400
#define LAYOUT_DROP_MIN_W	300
#define LAYOUT_LOG_MIN_H	264
/* The log on a screen too short for LAYOUT_LOG_MIN_H. */
#define LAYOUT_LOG_FLOOR_H	60
#define LAYOUT_TOP_BUTTON_W	84

/* What the window measures: widths and heights in pixels at its dpi. */
struct layout_in {
	int	dpi;
	/* A line of text in Segoe UI 9 pt. */
	int	text_h;
	/* The wider of "Drive:" and "Action:". */
	int	label_w;
	/* The widest of Refresh, Start and Stop; at least 84 at 96 dpi. */
	int	button_w;
	int	show_all_w;
	/* The main panel, borders included: the left column's tallest
	 * content.
	 */
	int	page_h;
	int	out_title_w;
	/* Copy log, Save log... and Clear. */
	int	out_button_w[3];
	/* The status bar, its line included. */
	int	status_h;
	int	disk_w;
	int	mode_w, mode_h;
};

struct layout {
	RECT	drive_label, drive, refresh, show_all;
	RECT	action_label, action, start;
	/* The main panel, with its border. */
	RECT	page;
	/* Inside it: the column of settings and Runs, the line after it,
	 * and the right column's content.
	 */
	RECT	left, divider, right;
	RECT	out_title, out_line, out_button[3];
	RECT	log;
	/* The status bar from its line down; its text, the disk and the
	 * dark mode switch.
	 */
	RECT	status, status_text, status_disk, mode;
	/* The least the client area can be. */
	int	min_w, min_h;
};

void layout_compute(int w, int h, const struct layout_in *in,
	struct layout *out);

#endif	/* HEADER_GUI_LAYOUT_H */
