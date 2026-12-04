/* Where everything goes in the window (A§Window, A§Sizes). */

#include "ctl.h"
#include "layout.h"

static RECT rect(int x, int y, int w, int h)
{
	RECT r = {x, y, x + w, y + h};

	return r;
}

static int max_of(int a, int b)
{
	return a > b ? a : b;
}

void layout_compute(int w, int h, const struct layout_in *in,
	struct layout *out)
{
	int dpi = in->dpi;
	int m = ctl_scale(CTL_MARGIN, dpi), b = ctl_border(dpi);
	int gap = ctl_scale(8, dpi), row_gap = ctl_scale(6, dpi);
	int row_h = ctl_scale(CTL_BUTTON_H, dpi);
	int drop_min = ctl_scale(LAYOUT_DROP_MIN_W, dpi);
	int col = ctl_scale(LAYOUT_LEFT_W, dpi);
	int log_min = ctl_scale(LAYOUT_LOG_MIN_H, dpi);
	int text_dy = (row_h - in->text_h) / 2;
	int x, y, drop_w, top_h, out_gap = ctl_scale(8, dpi), i;

	top_h = m + row_h + row_gap + row_h + ctl_scale(8, dpi);
	out->min_w = max_of(m + in->label_w + gap + drop_min + gap +
		in->button_w + gap + in->show_all_w + m,
		m + b + col + ctl_scale(LAYOUT_RIGHT_MIN_W, dpi) + b + m);
	out->min_h = top_h + in->page_h + out_gap + row_h +
		ctl_scale(5, dpi) + log_min + out_gap + in->status_h;
	/* Shorter than that, on a small screen, the log gives way first. */
	w = max_of(w, out->min_w);
	h = max_of(h, out->min_h - log_min +
		ctl_scale(LAYOUT_LOG_FLOOR_H, dpi));

	/* The top bar: labels, dropdowns, buttons, Show all drives. */
	drop_w = w - m - in->show_all_w - gap - in->button_w - gap -
		(m + in->label_w + gap);
	x = m + in->label_w + gap;
	for (i = 0; i < 2; i++) {
		y = m + i * (row_h + row_gap);
		*(i ? &out->action_label : &out->drive_label) =
			rect(m, y + text_dy, in->label_w, in->text_h);
		*(i ? &out->action : &out->drive) = rect(x, y, drop_w, row_h);
		*(i ? &out->start : &out->refresh) =
			rect(x + drop_w + gap, y, in->button_w, row_h);
	}
	out->show_all = rect(out->refresh.right + gap, m, in->show_all_w,
		row_h);

	/* The main panel: settings and Runs, a line, the right column. */
	out->page = rect(m, top_h, w - 2 * m, in->page_h);
	out->left = out->page;
	out->left.left += b + m;
	out->left.right = out->page.left + b + col - b - m;
	out->left.top += b;
	out->left.bottom -= b + m;
	out->divider = rect(out->page.left + b + col - b, out->page.top + b,
		b, in->page_h - 2 * b);
	out->right = out->page;
	out->right.left = out->page.left + b + col + ctl_scale(12, dpi);
	out->right.right -= b + ctl_scale(12, dpi);
	out->right.top += b + m;
	out->right.bottom -= b + ctl_scale(12, dpi);

	/* Output: its title, a line, its buttons; then the log. */
	y = out->page.bottom + out_gap;
	x = w - m;
	for (i = 2; i >= 0; i--) {
		out->out_button[i] = rect(x - in->out_button_w[i], y,
			in->out_button_w[i], row_h);
		x -= in->out_button_w[i] + row_gap;
	}
	out->out_title = rect(m, y + text_dy, in->out_title_w, in->text_h);
	out->out_line = rect(out->out_title.right + gap, y + row_h / 2,
		out->out_button[0].left - gap - (out->out_title.right + gap),
		b);
	out->log = rect(m, y + row_h + ctl_scale(5, dpi), w - 2 * m, 0);
	out->log.bottom = h - in->status_h - out_gap;

	/* The status bar. */
	out->status = rect(0, h - in->status_h, w, in->status_h);
	out->mode = rect(w - ctl_scale(6, dpi) - in->mode_w,
		h - ctl_scale(3, dpi) - in->mode_h, in->mode_w, in->mode_h);
	y = out->status.top + b + (in->status_h - b - in->text_h) / 2;
	out->status_disk = rect(out->mode.left - row_gap - in->disk_w, y,
		in->disk_w, in->text_h);
	out->status_text = rect(m, y, out->status_disk.left - gap - m,
		in->text_h);
}
