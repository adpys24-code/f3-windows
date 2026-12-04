/* The right panel (A§Right panel, A§Speed graph). One walk over its parts
 * both places its buttons and paints, so the two always agree.
 */

#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "ctl.h"
#include "graph.h"
#include "panel.h"
#include "store.h"
#include "theme.h"
#include "usbconn.h"

#define PANEL_CLASS	L"F3Panel"
#define HISTORY_SHOWN	5
#define FIGURES_MAX	4
#define COLS_MAX	4
#define TIMER_TICK	1
#define TICK_MS		1000

/* Sizes at 96 dpi, the mockup's. */
#define DESC_TOP	4
#define DESC_BOTTOM	8
#define KV_GAP		8	/* after a label */
#define KV_PAD_Y	1
#define HEAD_TOP	12
#define HEAD_BOTTOM	4
#define HEAD_GAP	8	/* between a section's title and its line */
#define CELL_PAD_X	6
#define HEAD_PAD_Y	3
#define CELL_PAD_Y	2
#define STEPS_TOP	6
#define STEPS_BOTTOM	2
#define STEP_GAP	12
#define BAR_TOP		6
#define BAR_H		15
#define FIGS_TOP	6
#define WARN_TOP	10
#define BAND_PAD_X	10
#define BAND_PAD_Y	8
#define BAND_GAP	8	/* after the icon */
#define BLOCK_TOP	8	/* a table, the graph or a note */
#define SUB_TOP		2
#define BUTTONS_TOP	10
#define ROW_GAP		8	/* between the figures and the graph button */

/* What each action does, how long it takes and what happens to the files
 * on the drive (A§Right panel).
 */
static const struct {
	const wchar_t	*what, *takes, *kept, *erased;
} idle[ACT_COUNT] = {
	{ L"Writes test data at spots across the drive, then reads it back to find its real size.",
	  L"15 min to 2 h", L"Kept", L"Erased" },
	{ L"Fills the free space with test files, then reads every byte back.",
	  L"About twice the fill time", L"Kept; needs free space",
	  L"Kept; needs free space" },
	{ L"Writes a test file into the free space and times large and small writes and reads, with Windows’ cache bypassed.",
	  L"2 to 10 min with the defaults",
	  L"Kept; needs free space for the test file",
	  L"Kept; needs free space for the test file" },
	{ L"Rewrites the partition table so Windows only uses the real part of the drive, then formats it.",
	  L"Under a minute", L"Erased", L"Erased" },
	{ L"Writes and reads every block in the range, then lists which are good, changed or lost.",
	  L"Depends on the range", L"Kept", L"Erased in the range" },
};

enum view { V_BEFORE, V_RUN, V_AFTER };
enum { B_GRAPH, B_FIX, B_CHECK, B_COUNT };

static struct {
	HWND			hwnd, button[B_COUNT];
	enum view		view;
	enum action		action;
	bool			has_drive, erases;
	struct drive		drive;
	struct history_row	hist[HISTORY_SHOWN];
	size_t			nhist;
	struct report		rep;
	bool			started;
	ULONGLONG		start;
	bool			graph;
	/* Where the graph is, and the mouse over it (x < 0: not there). */
	RECT			graph_rect;
	POINT			hover;
	bool			tracking;
} P = { .hover = { -1, -1 } };

/* A walk over the panel's parts: it measures, places the buttons
 * (place) or paints (draw).
 */
struct pctx {
	HDC	dc;
	bool	draw, place;
	int	dpi, x, w;
	bool	shown[B_COUNT];
};

/* A label and its value, with a warning under it. */
struct kv {
	const wchar_t	*label, *value, *warn;
};

/* Text in one font and colour; flow() breaks it at spaces. */
struct run {
	enum ctl_font	font;
	enum role	role;
	const wchar_t	*s;
};

/* A list with a header row: nrow rows of ncol cells, the header's
 * included.
 */
struct grid {
	int			ncol;
	size_t			nrow;
	const wchar_t *const	*cell;
	/* A bit for each column whose text goes on the right. */
	unsigned int		right;
	/* Shown in the one row of a list with nothing under its header. */
	const wchar_t		*empty;
};

static int S(const struct pctx *c, int px)
{
	return ctl_scale(px, c->dpi);
}

static int font_h(struct pctx *c, enum ctl_font f)
{
	TEXTMETRICW tm;

	SelectObject(c->dc, ctl_font(f, c->dpi));
	GetTextMetricsW(c->dc, &tm);
	return tm.tmHeight;
}

static int text_w(struct pctx *c, enum ctl_font f, const wchar_t *s, int len)
{
	SIZE sz = { 0, 0 };

	SelectObject(c->dc, ctl_font(f, c->dpi));
	GetTextExtentPoint32W(c->dc, s, len < 0 ? (int)wcslen(s) : len, &sz);
	return sz.cx;
}

static void text_at(struct pctx *c, int x, int y, enum ctl_font f,
	enum role role, const wchar_t *s, int len)
{
	if (!c->draw)
		return;
	SelectObject(c->dc, ctl_font(f, c->dpi));
	SetTextColor(c->dc, theme_color(role));
	TextOutW(c->dc, x, y, s, len < 0 ? (int)wcslen(s) : len);
}

static void fill(struct pctx *c, RECT r, enum role role)
{
	if (c->draw)
		FillRect(c->dc, &r, theme_brush(role));
}

static void frame(struct pctx *c, RECT r, enum role role)
{
	int b = ctl_border(c->dpi);

	fill(c, (RECT){ r.left, r.top, r.right, r.top + b }, role);
	fill(c, (RECT){ r.left, r.bottom - b, r.right, r.bottom }, role);
	fill(c, (RECT){ r.left, r.top, r.left + b, r.bottom }, role);
	fill(c, (RECT){ r.right - b, r.top, r.right, r.bottom }, role);
}

/* Text wrapped in w: its height. */
static int wrapped(struct pctx *c, int x, int y, int w, enum ctl_font f,
	enum role role, const wchar_t *s)
{
	const UINT how = DT_WORDBREAK | DT_NOPREFIX;
	RECT r = { x, y, x + w, y };

	if (!*s)
		return 0;
	SelectObject(c->dc, ctl_font(f, c->dpi));
	DrawTextW(c->dc, s, -1, &r, how | DT_CALCRECT);
	if (c->draw) {
		r.right = x + w;
		SetTextColor(c->dc, theme_color(role));
		DrawTextW(c->dc, s, -1, &r, how);
	}
	return r.bottom - r.top;
}

/* Runs of text flowed into w, a line broken at a space: their height. */
static int flow(struct pctx *c, int x, int y, int w, const struct run *runs,
	size_t n)
{
	int line_h = font_h(c, FONT_UI), space = text_w(c, FONT_UI, L" ", 1);
	int cx = 0, cy = 0, ww, len;
	const wchar_t *s, *end;
	bool first = true;
	size_t i;

	for (i = 0; i < n; i++) {
		for (s = runs[i].s; *s; s += len) {
			if (*s == L' ') {
				len = 1;
				continue;
			}
			end = wcschr(s, L' ');
			len = end ? (int)(end - s) : (int)wcslen(s);
			ww = text_w(c, runs[i].font, s, len);
			if (!first && cx + space + ww > w) {
				cx = 0;
				cy += line_h;
			} else if (!first) {
				cx += space;
			}
			text_at(c, x + cx, y + cy, runs[i].font, runs[i].role,
				s, len);
			cx += ww;
			first = false;
		}
	}
	return cy + line_h;
}

/* A button where the walk puts it. */
static void place(struct pctx *c, int b, int x, int y, int w, int h)
{
	c->shown[b] = true;
	if (c->place)
		SetWindowPos(P.button[b], NULL, x, y, w, h, SWP_NOZORDER |
			SWP_NOACTIVATE);
}

static int button_w(struct pctx *c, const wchar_t *text)
{
	SelectObject(c->dc, ctl_font(FONT_UI, c->dpi));
	return ctl_button_width(c->dc, c->dpi, text);
}

/* The parts */

static int title(struct pctx *c, int y, const wchar_t *s)
{
	text_at(c, c->x, y, FONT_TITLE, R_FG, s, -1);
	return font_h(c, FONT_TITLE);
}

/* Labels in secondary text, their values beside them. */
static int kv_table(struct pctx *c, int x, int w, int y, const struct kv *kv,
	size_t n)
{
	int col = 0, h, top = y;
	wchar_t warn[200];
	size_t i;

	for (i = 0; i < n; i++)
		col = max(col, text_w(c, FONT_UI, kv[i].label, -1));
	col += S(c, KV_GAP);
	for (i = 0; i < n; i++) {
		y += S(c, KV_PAD_Y);
		text_at(c, x, y, FONT_UI, R_FG2, kv[i].label, -1);
		h = wrapped(c, x + col, y, w - col, FONT_UI, R_FG,
			kv[i].value);
		if (!h)
			h = font_h(c, FONT_UI);
		if (kv[i].warn) {
			swprintf(warn, 200, L"⚠ %ls", kv[i].warn);
			h += wrapped(c, x + col, y + h, w - col, FONT_UI,
				R_WARN, warn);
		}
		y += h + S(c, KV_PAD_Y);
	}
	return y - top;
}

/* A section's bold title, and a line to the right edge. */
static int section(struct pctx *c, int y, const wchar_t *s)
{
	int h = font_h(c, FONT_BOLD), tw = text_w(c, FONT_BOLD, s, -1);
	int b = ctl_border(c->dpi), mid;

	y += S(c, HEAD_TOP);
	text_at(c, c->x, y, FONT_BOLD, R_FG, s, -1);
	mid = y + h / 2;
	fill(c, (RECT){ c->x + tw + S(c, HEAD_GAP), mid, c->x + c->w,
		mid + b }, R_LINE);
	return S(c, HEAD_TOP) + h + S(c, HEAD_BOTTOM);
}

static void cell_text(struct pctx *c, RECT r, const wchar_t *s,
	enum role role, bool right)
{
	if (!c->draw)
		return;
	SelectObject(c->dc, ctl_font(FONT_UI, c->dpi));
	SetTextColor(c->dc, theme_color(role));
	DrawTextW(c->dc, s, -1, &r, DT_SINGLELINE | DT_VCENTER |
		DT_END_ELLIPSIS | DT_NOPREFIX | (right ? DT_RIGHT : DT_LEFT));
}

/* Columns as wide as their text, the room left over shared out in
 * proportion; or, short of room, each narrowed in proportion.
 */
static void columns(struct pctx *c, const struct grid *g, int inner,
	int *w)
{
	int nat[COLS_MAX] = { 0 }, sum = 0, used = 0, i;
	size_t r;
	const wchar_t *s;

	for (i = 0; i < g->ncol; i++) {
		for (r = 0; r < g->nrow; r++) {
			s = g->cell[r * (size_t)g->ncol + (size_t)i];
			nat[i] = max(nat[i], text_w(c, FONT_UI, s, -1));
		}
		nat[i] += 2 * S(c, CELL_PAD_X);
		sum += nat[i];
	}
	for (i = 0; i < g->ncol; i++) {
		w[i] = sum ? (int)((long long)nat[i] * inner / sum) :
			inner / g->ncol;
		used += w[i];
	}
	w[g->ncol - 1] += inner - used;
}

static int grid(struct pctx *c, int y, const struct grid *g)
{
	int b = ctl_border(c->dpi), pad = S(c, CELL_PAD_X);
	int th = font_h(c, FONT_UI), head_h = th + 2 * S(c, HEAD_PAD_Y);
	int row_h = th + 2 * S(c, CELL_PAD_Y), w[COLS_MAX], x, i, top;
	size_t rows = g->nrow > 1 ? g->nrow - 1 : 1, r;
	int h = 2 * b + head_h + (int)rows * row_h;
	RECT box = { c->x, y, c->x + c->w, y + h }, cell;
	bool right;

	columns(c, g, c->w - 2 * b, w);
	fill(c, box, R_FLD);
	fill(c, (RECT){ box.left + b, y + b, box.right - b, y + b + head_h },
		R_CTL);
	fill(c, (RECT){ box.left + b, y + b + head_h - b, box.right - b,
		y + b + head_h }, R_LINE);
	x = box.left + b;
	for (i = 0; i < g->ncol; i++) {
		right = g->right & (1u << i);
		cell = (RECT){ x + pad, y + b, x + w[i] - pad,
			y + b + head_h - b };
		cell_text(c, cell, g->cell[i], R_FG, right);
		if (i < g->ncol - 1)
			fill(c, (RECT){ x + w[i] - b, y + b, x + w[i],
				y + b + head_h }, R_LINE);
		x += w[i];
	}
	top = y + b + head_h;
	if (g->nrow <= 1) {
		cell = (RECT){ box.left + b + pad, top, box.right - b - pad,
			top + row_h };
		cell_text(c, cell, g->empty ? g->empty : L"", R_FG2, false);
	}
	for (r = 1; r < g->nrow; r++, top += row_h) {
		x = box.left + b;
		for (i = 0; i < g->ncol; i++) {
			cell = (RECT){ x + pad, top, x + w[i] - pad,
				top + row_h };
			cell_text(c, cell, g->cell[r * (size_t)g->ncol +
				(size_t)i], R_FG, g->right & (1u << i));
			x += w[i];
		}
	}
	frame(c, box, R_BD);
	return h;
}

/* The result in a coloured box: ✓ or ✕, the bold start, the text. */
static int band(struct pctx *c, int y, enum band kind, const wchar_t *bold,
	const wchar_t *text)
{
	enum role bg = R_FLD, bd = R_BD, fg = R_FG;
	const wchar_t *icon = NULL;
	int b = ctl_border(c->dpi), px = S(c, BAND_PAD_X);
	int py = S(c, BAND_PAD_Y), iw = 0, ih = 0, th, inner, h, tx;
	struct run runs[2] = {
		{ FONT_BOLD, R_FG, bold }, { FONT_UI, R_FG, text },
	};
	bool draw = c->draw;

	if (kind == BAND_OK) {
		bg = R_OKBG, bd = R_GOOD, fg = R_OKFG, icon = L"✓";
	} else if (kind == BAND_BAD) {
		bg = R_BADBG, bd = R_BAD, fg = R_BADFG, icon = L"✕";
	}
	runs[0].role = runs[1].role = fg;
	if (icon) {
		iw = text_w(c, FONT_TITLE, icon, -1) + S(c, BAND_GAP);
		ih = font_h(c, FONT_TITLE);
	}
	tx = c->x + b + px + iw;
	c->draw = false;
	th = flow(c, tx, 0, c->x + c->w - b - px - tx, runs, 2);
	c->draw = draw;
	inner = max(th, ih);
	h = 2 * b + 2 * py + inner;
	fill(c, (RECT){ c->x, y, c->x + c->w, y + h }, bg);
	frame(c, (RECT){ c->x, y, c->x + c->w, y + h }, bd);
	if (icon)
		text_at(c, c->x + b + px, y + b + py + (inner - ih) / 2,
			FONT_TITLE, fg, icon, -1);
	flow(c, tx, y + b + py + (inner - th) / 2, c->x + c->w - b - px - tx,
		runs, 2);
	return h;
}

/* Done steps green with ✓, the current one bold with ▶, later ones grey. */
static int steps_line(struct pctx *c, int y)
{
	const struct report *r = &P.rep;
	int line_h = font_h(c, FONT_UI), gap = S(c, STEP_GAP);
	int cx = 0, cy = 0, ww, i;
	enum ctl_font f;
	enum role role;
	wchar_t item[64];

	if (!r->nsteps)
		return 0;
	for (i = 0; i < r->nsteps; i++) {
		f = FONT_UI;
		role = R_FG2;
		if (i < r->cur) {
			swprintf(item, 64, L"✓ %ls", r->step_name[i]);
			role = R_GOOD;
		} else if (i == r->cur) {
			swprintf(item, 64, L"▶ %ls", r->step_name[i]);
			f = FONT_BOLD;
			role = R_FG;
		} else {
			swprintf(item, 64, L"%ls", r->step_name[i]);
		}
		ww = text_w(c, f, item, -1);
		if (i && cx + gap + ww > c->w) {
			cx = 0;
			cy += line_h;
		} else if (i) {
			cx += gap;
		}
		text_at(c, c->x + cx, y + cy, f, role, item, -1);
		cx += ww;
	}
	return S(c, STEPS_TOP) + cy + line_h + S(c, STEPS_BOTTOM);
}

static int bar(struct pctx *c, int y, int permille)
{
	int b = ctl_border(c->dpi);
	RECT r = { c->x, y + S(c, BAR_TOP), c->x + c->w,
		y + S(c, BAR_TOP) + S(c, BAR_H) };
	RECT in = r;

	fill(c, r, R_CTL);
	frame(c, r, R_BD);
	InflateRect(&in, -b, -b);
	in.right = in.left + (int)((long long)(in.right - in.left) *
		permille / 1000);
	if (in.right > in.left)
		fill(c, in, R_GOOD);
	return S(c, BAR_TOP) + S(c, BAR_H);
}

static int graph_button_w(struct pctx *c)
{
	return max(button_w(c, L"Show graph"), button_w(c, L"Hide graph"));
}

/* The figures, and at the bottom right the graph button; then the graph
 * when it's shown.
 */
static int graph_row(struct pctx *c, int y, int gap, const struct kv *figs,
	size_t n)
{
	int bw = graph_button_w(c), bh = S(c, CTL_BUTTON_H), fh = 0, row_h;
	int left_w = c->w - bw - S(c, ROW_GAP), top = y;
	bool draw = c->draw;
	RECT g;

	y += S(c, gap);
	if (n) {
		c->draw = false;
		fh = S(c, FIGS_TOP) + kv_table(c, c->x, left_w, 0, figs, n);
		c->draw = draw;
	}
	row_h = max(fh, bh);
	if (n)
		kv_table(c, c->x, left_w, y + row_h - fh + S(c, FIGS_TOP),
			figs, n);
	place(c, B_GRAPH, c->x + c->w - bw, y + row_h - bh, bw, bh);
	y += row_h;
	if (!P.graph)
		return y - top;
	y += S(c, BLOCK_TOP);
	g = (RECT){ c->x, y, c->x + c->w, y + S(c, GRAPH_H) };
	if (c->place)
		P.graph_rect = g;
	if (c->draw)
		graph_paint(c->dc, g, c->dpi, P.rep.write.s, P.rep.write.n,
			P.rep.read.s, P.rep.read.n, P.view == V_RUN, P.hover);
	return g.bottom - top;
}

/* "⚠ Don't unplug the drive." */
static int warning(struct pctx *c, int y, const wchar_t *s)
{
	struct run runs[2] = {
		{ FONT_UI, R_WARN, L"⚠" }, { FONT_UI, R_FG, s },
	};

	return S(c, WARN_TOP) + flow(c, c->x, y + S(c, WARN_TOP), c->w, runs,
		2);
}

static int buttons(struct pctx *c, int y, int b, const wchar_t *text)
{
	int bw = button_w(c, text), bh = S(c, CTL_BUTTON_H);

	place(c, b, c->x + c->w - bw, y + S(c, BUTTONS_TOP), bw, bh);
	return S(c, BUTTONS_TOP) + bh;
}

/* Figures as label and value pairs, the labels with a colon. */
static size_t figures(uint64_t elapsed_ms, wchar_t label[][REPORT_CELL],
	struct report_row *rows, struct kv *kv)
{
	size_t n = report_figures(&P.rep, elapsed_ms, rows, FIGURES_MAX), i;

	for (i = 0; i < n; i++) {
		swprintf(label[i], REPORT_CELL, L"%ls:", rows[i].c[0]);
		kv[i] = (struct kv){ label[i], rows[i].c[1], NULL };
	}
	return n;
}

static bool graphed(void)
{
	return (P.rep.action == ACT_FILL || P.rep.action == ACT_SPEED) &&
		(P.rep.write.n || P.rep.read.n || P.view == V_RUN);
}

/* The views */

static void walk_before(struct pctx *c)
{
	const wchar_t *head[COLS_MAX] = {
		L"When", L"Action", L"Result", L"Took",
	};
	static wchar_t cells[HISTORY_SHOWN][COLS_MAX][REPORT_CELL];
	const wchar_t *cell[(HISTORY_SHOWN + 1) * COLS_MAX];
	wchar_t conn[160], warn[160];
	enum action a = P.action;
	int64_t now = (int64_t)time(NULL);
	struct kv kv[3];
	size_t n = 0, i;
	struct grid g;
	int y = 0, j;

	y += title(c, y, action_name(a));
	y += S(c, DESC_TOP);
	y += wrapped(c, c->x, y, c->w, FONT_UI, R_FG2, idle[a].what);
	y += S(c, DESC_BOTTOM);
	kv[n++] = (struct kv){ L"Takes:", idle[a].takes, NULL };
	kv[n++] = (struct kv){ L"Your files:", P.erases ? idle[a].erased :
		idle[a].kept, NULL };
	if (P.has_drive) {
		conn_describe(&P.drive.conn, P.drive.bus, conn, 160);
		kv[n++] = (struct kv){ L"Connection:", conn,
			conn_warning(&P.drive.conn, warn, 160) ? warn : NULL };
	}
	y += kv_table(c, c->x, c->w, y, kv, n);
	if (!P.has_drive)
		return;

	y += section(c, y, L"History of this drive");
	for (j = 0; j < COLS_MAX; j++)
		cell[j] = head[j];
	for (i = 0; i < P.nhist; i++) {
		report_when(P.hist[i].when, now, cells[i][0], REPORT_CELL);
		swprintf(cells[i][1], REPORT_CELL, L"%ls",
			action_name(P.hist[i].action));
		report_result_text(&P.hist[i], cells[i][2], REPORT_CELL);
		cells[i][3][0] = L'\0';
		if (P.hist[i].took_s > 0)
			report_duration((uint64_t)P.hist[i].took_s * 1000,
				cells[i][3], REPORT_CELL);
		for (j = 0; j < COLS_MAX; j++)
			cell[(i + 1) * COLS_MAX + (size_t)j] = cells[i][j];
	}
	g = (struct grid){ COLS_MAX, P.nhist + 1, cell, 0,
		L"Not checked yet" };
	grid(c, y, &g);
}

static void walk_run(struct pctx *c)
{
	wchar_t label[FIGURES_MAX][REPORT_CELL];
	struct report_row rows[FIGURES_MAX];
	struct kv kv[FIGURES_MAX];
	size_t n;
	int y = 0;

	y += title(c, y, report_title(&P.rep));
	y += steps_line(c, y);
	y += bar(c, y, report_permille(&P.rep));
	n = figures(GetTickCount64() - P.start, label, rows, kv);
	if (graphed()) {
		y += graph_row(c, y, 0, kv, n);
	} else if (n) {
		y += S(c, FIGS_TOP);
		y += kv_table(c, c->x, c->w, y, kv, n);
	}
	warning(c, y, P.rep.replug ?
		L"Unplug the drive, then plug it back in." :
		L"Don't unplug the drive.");
}

/* The speed test's title, and its line: "1 GiB test file in 1 MiB blocks
 * on K: · USB 2.0 (480 Mbit/s), direct to the PC".
 */
static int speed_title(struct pctx *c, int y)
{
	wchar_t sub[REPORT_TEXT], conn[160], line[REPORT_TEXT + 170];
	int top = y;

	report_subtitle(&P.rep, sub, REPORT_TEXT);
	if (P.has_drive) {
		conn_describe(&P.drive.conn, P.drive.bus, conn, 160);
		swprintf(line, REPORT_TEXT + 170, L"%ls · %ls", sub, conn);
	} else {
		swprintf(line, REPORT_TEXT + 170, L"%ls", sub);
	}
	y += title(c, y, L"Speed test results");
	y += S(c, SUB_TOP);
	y += wrapped(c, c->x, y, c->w, FONT_UI, R_FG2, line);
	return y - top;
}

static void walk_after(struct pctx *c)
{
	wchar_t bold[REPORT_TEXT], text[REPORT_TEXT], note[REPORT_TEXT];
	wchar_t label[FIGURES_MAX][REPORT_CELL];
	struct report_row rows[REPORT_ROWS], frows[FIGURES_MAX];
	const wchar_t *cell[REPORT_ROWS * 3];
	struct kv kv[FIGURES_MAX];
	enum band kind = report_band(&P.rep, bold, REPORT_TEXT, text,
		REPORT_TEXT);
	size_t nrows = 0, n, i;
	int ncol = report_table(&P.rep, rows, REPORT_ROWS, &nrows), y = 0, j;
	struct grid g;

	if (kind != BAND_NONE)
		y += band(c, y, kind, bold, text);
	if (P.rep.action == ACT_SPEED && ncol) {
		if (kind != BAND_NONE)
			y += S(c, BLOCK_TOP);
		y += speed_title(c, y);
	}
	if (graphed())
		y += graph_row(c, y, BLOCK_TOP, NULL, 0);
	if (ncol && nrows) {
		for (i = 0; i < nrows; i++)
			for (j = 0; j < ncol; j++)
				cell[i * (size_t)ncol + (size_t)j] =
					rows[i].c[j];
		/* Numbers go on the right, but in the Item and Value
		 * lists.
		 */
		g = (struct grid){ ncol, nrows, cell,
			ncol == 3 ? 6u : 0u, NULL };
		y += S(c, BLOCK_TOP);
		y += grid(c, y, &g);
	}
	n = figures(0, label, frows, kv);
	if (n) {
		y += S(c, FIGS_TOP);
		y += kv_table(c, c->x, c->w, y, kv, n);
	}
	report_note(&P.rep, note, REPORT_TEXT);
	if (*note) {
		y += S(c, BLOCK_TOP);
		y += wrapped(c, c->x, y, c->w, FONT_UI, R_FG2, note);
	}
	if (report_offers_fix(&P.rep))
		buttons(c, y, B_FIX, L"Fix capacity...");
	else if (report_offers_check(&P.rep))
		buttons(c, y, B_CHECK, L"Check capacity...");
}

static void walk(struct pctx *c)
{
	RECT r;

	GetClientRect(P.hwnd, &r);
	c->dpi = ctl_dpi(P.hwnd);
	c->x = 0;
	c->w = r.right;
	memset(c->shown, 0, sizeof(c->shown));
	SetBkMode(c->dc, TRANSPARENT);
	if (P.view == V_BEFORE)
		walk_before(c);
	else if (P.view == V_RUN)
		walk_run(c);
	else
		walk_after(c);
}

/* Places the buttons, shows the ones in use, and repaints. */
static void relayout(void)
{
	struct pctx c = { .place = true };
	HGDIOBJ old;
	int b;

	if (!P.hwnd)
		return;
	c.dc = CreateCompatibleDC(NULL);
	if (!c.dc)
		return;
	old = SelectObject(c.dc, GetStockObject(DEFAULT_GUI_FONT));
	SetRectEmpty(&P.graph_rect);
	walk(&c);
	SelectObject(c.dc, old);
	DeleteDC(c.dc);
	for (b = 0; b < B_COUNT; b++)
		ShowWindow(P.button[b], c.shown[b] ? SW_SHOWNA : SW_HIDE);
	InvalidateRect(P.hwnd, NULL, FALSE);
}

static void paint(HWND hwnd)
{
	struct pctx c = { .draw = true };
	PAINTSTRUCT ps;
	HBITMAP bmp;
	HGDIOBJ old_bmp, old_font;
	RECT r;
	HDC dc = BeginPaint(hwnd, &ps);

	GetClientRect(hwnd, &r);
	c.dc = CreateCompatibleDC(dc);
	bmp = c.dc ? CreateCompatibleBitmap(dc, max(r.right, 1),
		max(r.bottom, 1)) : NULL;
	if (!bmp) {
		if (c.dc)
			DeleteDC(c.dc);
		FillRect(dc, &r, theme_brush(R_PANEL));
		EndPaint(hwnd, &ps);
		return;
	}
	old_bmp = SelectObject(c.dc, bmp);
	old_font = SelectObject(c.dc, GetStockObject(DEFAULT_GUI_FONT));
	FillRect(c.dc, &r, theme_brush(R_PANEL));
	walk(&c);
	BitBlt(dc, 0, 0, r.right, r.bottom, c.dc, 0, 0, SRCCOPY);
	SelectObject(c.dc, old_font);
	SelectObject(c.dc, old_bmp);
	DeleteObject(bmp);
	DeleteDC(c.dc);
	EndPaint(hwnd, &ps);
}

/* The mouse over the graph: its reading in a tooltip. */
static void hover(POINT pt)
{
	TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, P.hwnd, 0 };
	POINT old = P.hover;

	if (!P.tracking && TrackMouseEvent(&tme))
		P.tracking = true;
	P.hover = PtInRect(&P.graph_rect, pt) ? pt : (POINT){ -1, -1 };
	if (old.x != P.hover.x || old.y != P.hover.y)
		InvalidateRect(P.hwnd, &P.graph_rect, FALSE);
}

static LRESULT CALLBACK panel_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
	LRESULT res;

	if (ctl_parent_proc(hwnd, msg, wp, lp, &res))
		return res;
	switch (msg) {
	case WM_SIZE:
		relayout();
		return 0;
	case WM_ERASEBKGND:
		return 1;
	case WM_PAINT:
		paint(hwnd);
		return 0;
	case WM_COMMAND:
		return SendMessageW(GetParent(hwnd), WM_COMMAND, wp, lp);
	case WM_TIMER:
		if (wp == TIMER_TICK)
			InvalidateRect(hwnd, NULL, FALSE);
		return 0;
	case WM_MOUSEMOVE:
		hover((POINT){ (short)LOWORD(lp), (short)HIWORD(lp) });
		return 0;
	case WM_MOUSELEAVE:
		P.tracking = false;
		if (P.hover.x >= 0) {
			P.hover = (POINT){ -1, -1 };
			InvalidateRect(hwnd, &P.graph_rect, FALSE);
		}
		return 0;
	}
	return DefWindowProcW(hwnd, msg, wp, lp);
}

HWND panel_create(HWND parent, int id)
{
	static const wchar_t *const text[B_COUNT] = {
		L"Show graph", L"Fix capacity...", L"Check capacity...",
	};
	static const enum ctl_look look[B_COUNT] = {
		LOOK_BUTTON, LOOK_PRIMARY, LOOK_PRIMARY,
	};
	HINSTANCE inst = GetModuleHandleW(NULL);
	WNDCLASSEXW wc;
	int b;

	memset(&wc, 0, sizeof(wc));
	wc.cbSize = sizeof(wc);
	wc.lpfnWndProc = panel_proc;
	wc.hInstance = inst;
	wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
	wc.lpszClassName = PANEL_CLASS;
	if (!RegisterClassExW(&wc) &&
			GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
		return NULL;
	P.hwnd = CreateWindowExW(WS_EX_CONTROLPARENT, PANEL_CLASS, L"",
		WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, 0, 0, parent,
		(HMENU)(INT_PTR)id, inst, NULL);
	if (!P.hwnd)
		return NULL;
	for (b = 0; b < B_COUNT; b++) {
		P.button[b] = ctl_create(P.hwnd, PANEL_ID_GRAPH + b, look[b],
			text[b]);
		ctl_set_bg(P.button[b], R_PANEL);
		ShowWindow(P.button[b], SW_HIDE);
	}
	return P.hwnd;
}

void panel_before(enum action a, const struct drive *d, bool erases)
{
	char key[256];

	P.view = V_BEFORE;
	P.action = (unsigned int)a < ACT_COUNT ? a : ACT_CHECK;
	P.erases = erases;
	P.has_drive = d != NULL;
	P.nhist = 0;
	if (d) {
		P.drive = *d;
		store_drive_key(d->serial, d->model, d->size, key,
			sizeof(key));
		P.nhist = store_history_for(key, P.hist, HISTORY_SHOWN);
	}
	KillTimer(P.hwnd, TIMER_TICK);
	relayout();
}

void panel_run(enum action a, const struct run_plan *p)
{
	if (P.started)
		report_free(&P.rep);
	report_start(&P.rep, a, p);
	P.started = true;
	P.view = V_RUN;
	P.start = GetTickCount64();
	P.hover = (POINT){ -1, -1 };
	SetTimer(P.hwnd, TIMER_TICK, TICK_MS, NULL);
	relayout();
}

void panel_event(const struct ev_line *l)
{
	if (P.started)
		report_event(&P.rep, l);
}

void panel_step(const char *id)
{
	if (P.started)
		report_step(&P.rep, id);
}

void panel_post_failed(void)
{
	if (P.started)
		report_post_failed(&P.rep);
}

void panel_update(void)
{
	relayout();
}

void panel_after(int exit_code)
{
	uint64_t took = P.rep.replay ? report_clock_ms(&P.rep) :
		GetTickCount64() - P.start;

	if (!P.started)
		return;
	report_end(&P.rep, exit_code, took);
	P.view = V_AFTER;
	KillTimer(P.hwnd, TIMER_TICK);
	relayout();
}

const struct report *panel_report(void)
{
	return &P.rep;
}

void panel_set_graph(bool on)
{
	P.graph = on;
	SetWindowTextW(P.button[B_GRAPH], on ? L"Hide graph" : L"Show graph");
	P.hover = (POINT){ -1, -1 };
	relayout();
}
