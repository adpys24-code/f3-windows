/* The speed graph. Drawn with GDI in the theme's colours; with more
 * readings than pixels, each pixel column draws its lowest-to-highest
 * range.
 */

#define UNICODE
#define _UNICODE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "ctl.h"
#include "graph.h"
#include "theme.h"

/* At 96 dpi: room for the axis labels left and below, for the legend
 * above, and for the latest value to the right; the least room between
 * time labels; lines, dots and the legend's swatches.
 */
#define MARGIN_L	34
#define MARGIN_R	60
#define MARGIN_T	27
#define MARGIN_B	22
#define TICK_GAP	46
#define LINE_W		2
#define DOT_R		4
#define SWATCH_W	14
#define LEGEND_GAP	12
#define TIP_PAD		6
#define TIP_H		20
/* How strong the fill under a line is, in percent of its colour. */
#define FILL_PCT	10
/* Pause labels sit this far up the graph, in percent. */
#define PAUSE_PCT	42
/* At most this many horizontal lines. */
#define Y_LINES		5
/* Clock labels up to this time; minutes after it. */
#define CLOCK_UNTIL_S	600

#define MAX_PAUSES	16
#define MB		1000000ULL

struct plot {
	RECT		area;
	uint64_t	tmax_ms, ymax;
	int		dpi;
};

static uint64_t rate_of(const struct speed_sample *s)
{
	return s->t1_ms > s->t0_ms ?
		s->bytes * 1000 / (s->t1_ms - s->t0_ms) : 0;
}

void graph_columns(const struct speed_sample *s, size_t n, uint64_t t0_ms,
	uint64_t t1_ms, int width, uint64_t *mins, uint64_t *maxs, bool *has)
{
	uint64_t mid, rate;
	size_t i;
	int c;

	for (c = 0; c < width; c++) {
		has[c] = false;
		mins[c] = UINT64_MAX;
		maxs[c] = 0;
	}
	if (width <= 0 || t1_ms <= t0_ms)
		return;
	for (i = 0; i < n; i++) {
		if (s[i].t1_ms <= s[i].t0_ms)
			continue;
		mid = s[i].t0_ms + (s[i].t1_ms - s[i].t0_ms) / 2;
		if (mid < t0_ms || mid >= t1_ms)
			continue;
		c = (int)((mid - t0_ms) * (uint64_t)width / (t1_ms - t0_ms));
		rate = rate_of(&s[i]);
		has[c] = true;
		if (rate < mins[c])
			mins[c] = rate;
		if (rate > maxs[c])
			maxs[c] = rate;
	}
}

static int px(const struct plot *p, int v)
{
	return ctl_scale(v, p->dpi);
}

static int x_of(const struct plot *p, uint64_t t_ms)
{
	return p->area.left + (int)((p->area.right - p->area.left) *
		(t_ms > p->tmax_ms ? p->tmax_ms : t_ms) / p->tmax_ms);
}

static int y_of(const struct plot *p, uint64_t rate)
{
	int h = p->area.bottom - p->area.top;

	if (rate > p->ymax)
		rate = p->ymax;
	return p->area.bottom - (int)(h * rate / p->ymax);
}

static HPEN line_pen(COLORREF c, int w)
{
	LOGBRUSH lb = { BS_SOLID, c, 0 };

	return ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND |
		PS_JOIN_ROUND, (DWORD)w, &lb, 0, NULL);
}

static void text_at(HDC dc, int x, int y, UINT align, const wchar_t *s,
	enum role role)
{
	SetTextColor(dc, theme_color(role));
	SetTextAlign(dc, align);
	TextOutW(dc, x, y, s, (int)wcslen(s));
}

static int text_w(HDC dc, const wchar_t *s)
{
	SIZE sz = { 0, 0 };

	GetTextExtentPoint32W(dc, s, (int)wcslen(s), &sz);
	return sz.cx;
}

static void hline(HDC dc, int x0, int x1, int y, enum role role)
{
	RECT r = { x0, y, x1, y + 1 };

	FillRect(dc, &r, theme_brush(role));
}

static uint64_t last_t1(const struct speed_sample *s, size_t n)
{
	return n ? s[n - 1].t1_ms : 0;
}

static uint64_t top_rate(const struct speed_sample *s, size_t n)
{
	uint64_t top = 0;
	size_t i;

	for (i = 0; i < n; i++)
		if (rate_of(&s[i]) > top)
			top = rate_of(&s[i]);
	return top;
}

/* The MB/s between lines: 1, 2 or 5 times a power of ten. */
static uint64_t y_step(uint64_t top)
{
	static const uint64_t mult[] = { 1, 2, 5 };
	uint64_t pow = 1;
	int i;

	for (;;) {
		for (i = 0; i < 3; i++)
			if (top / (mult[i] * pow * MB) < Y_LINES)
				return mult[i] * pow * MB;
		pow *= 10;
	}
}

/* Seconds between time labels: the least that leaves them room. */
static uint64_t t_step(uint64_t end_s, int width, int gap)
{
	static const uint64_t steps[] = {
		5, 10, 15, 30, 60, 120, 300, 600, 1200, 1800, 3600, 7200,
		14400, 28800,
	};
	size_t i;

	/* end_s / step + 2 labels at most, each gap wide. */
	for (i = 0; i < sizeof(steps) / sizeof(steps[0]); i++)
		if ((uint64_t)width >= (uint64_t)gap * (end_s / steps[i] + 2))
			return steps[i];
	return steps[sizeof(steps) / sizeof(steps[0]) - 1];
}

static void time_label(uint64_t s, bool minutes, wchar_t *buf, size_t n)
{
	if (minutes)
		swprintf(buf, n, L"%llu min", (unsigned long long)(s / 60));
	else
		swprintf(buf, n, L"%llu:%02llu", (unsigned long long)(s / 60),
			(unsigned long long)(s % 60));
}

static void axes(HDC dc, const struct plot *p, const RECT *r, bool minutes,
	uint64_t step_s, uint64_t ystep)
{
	wchar_t buf[32];
	uint64_t v, t;
	int y;

	for (v = 0; v <= p->ymax; v += ystep) {
		y = y_of(p, v);
		hline(dc, p->area.left, p->area.right, y, R_LINE);
		swprintf(buf, 32, L"%llu", (unsigned long long)(v / MB));
		text_at(dc, p->area.left - px(p, 5), y - px(p, 7),
			TA_RIGHT | TA_TOP, buf, R_FG2);
	}
	text_at(dc, r->left + px(p, 2), r->top + px(p, 2), TA_LEFT | TA_TOP,
		L"MB/s", R_FG2);
	for (t = 0; t * 1000 <= p->tmax_ms; t += step_s) {
		time_label(t, minutes, buf, 32);
		text_at(dc, x_of(p, t * 1000), r->bottom - px(p, 16),
			(t ? TA_CENTER : TA_LEFT) | TA_TOP, buf, R_FG2);
	}
}

static void fill_under(HDC dc, const struct plot *p, const uint64_t *mins,
	const uint64_t *maxs, const bool *has, int width, enum role role)
{
	POINT *pt = malloc(((size_t)width + 2) * sizeof(*pt));
	HBRUSH brush;
	HGDIOBJ old_pen, old_brush;
	int c, n = 0;

	if (!pt)
		return;
	for (c = 0; c < width; c++) {
		if (!has[c])
			continue;
		if (!n)
			pt[n++] = (POINT){ p->area.left + c, p->area.bottom };
		pt[n++] = (POINT){ p->area.left + c,
			y_of(p, mins[c] / 2 + maxs[c] / 2) };
	}
	if (n > 1) {
		pt[n] = (POINT){ pt[n - 1].x, p->area.bottom };
		n++;
		brush = CreateSolidBrush(theme_blend(role, R_PANEL,
			FILL_PCT));
		old_brush = SelectObject(dc, brush);
		old_pen = SelectObject(dc, GetStockObject(NULL_PEN));
		Polygon(dc, pt, n);
		SelectObject(dc, old_pen);
		SelectObject(dc, old_brush);
		DeleteObject(brush);
	}
	free(pt);
}

static void draw_line(HDC dc, const struct plot *p, const uint64_t *mins,
	const uint64_t *maxs, const bool *has, int width, enum role role)
{
	HPEN pen = line_pen(theme_color(role), px(p, LINE_W));
	HGDIOBJ old = SelectObject(dc, pen);
	bool started = false;
	int c, x;

	for (c = 0; c < width; c++) {
		if (!has[c])
			continue;
		x = p->area.left + c;
		if (maxs[c] != mins[c]) {
			MoveToEx(dc, x, y_of(p, maxs[c]), NULL);
			LineTo(dc, x, y_of(p, mins[c]));
		}
		if (started)
			LineTo(dc, x, y_of(p, mins[c] / 2 + maxs[c] / 2));
		else
			MoveToEx(dc, x, y_of(p, mins[c] / 2 + maxs[c] / 2),
				NULL);
		/* A lone reading still shows. */
		if (!started)
			LineTo(dc, x, y_of(p, mins[c] / 2 + maxs[c] / 2));
		started = true;
	}
	SelectObject(dc, old);
	DeleteObject(pen);
}

static void series(HDC dc, const struct plot *p,
	const struct speed_sample *s, size_t n, enum role role, bool line)
{
	int width = p->area.right - p->area.left;
	uint64_t *mins, *maxs;
	bool *has;

	if (!n || width <= 0)
		return;
	mins = malloc((size_t)width * sizeof(*mins));
	maxs = malloc((size_t)width * sizeof(*maxs));
	has = malloc((size_t)width * sizeof(*has));
	if (mins && maxs && has) {
		graph_columns(s, n, 0, p->tmax_ms + 1, width, mins, maxs, has);
		if (line)
			draw_line(dc, p, mins, maxs, has, width, role);
		else
			fill_under(dc, p, mins, maxs, has, width, role);
	}
	free(mins);
	free(maxs);
	free(has);
}

static void pauses(HDC dc, const struct plot *p,
	const struct speed_sample *s, size_t n)
{
	struct speed_pause found[MAX_PAUSES];
	struct speed_summary sum;
	wchar_t buf[32];
	size_t i, k;
	int x, y;

	if (!n)
		return;
	speed_summarize(s, n, &sum);
	k = speed_pauses(s, n, sum.median, found, MAX_PAUSES);
	y = y_of(p, p->ymax * PAUSE_PCT / 100);
	for (i = 0; i < k; i++) {
		x = x_of(p, found[i].t0_ms / 2 + found[i].t1_ms / 2);
		MoveToEx(dc, x, y + px(p, 3), NULL);
		LineTo(dc, x, p->area.bottom - px(p, 3));
		swprintf(buf, 32, L"Paused %llu s", (unsigned long long)
			((found[i].t1_ms - found[i].t0_ms + 500) / 1000));
		text_at(dc, x, y - px(p, 12), TA_CENTER | TA_TOP, buf, R_FG2);
	}
}

static void legend(HDC dc, const struct plot *p, const RECT *r)
{
	static const struct { const wchar_t *name; enum role role; } item[] = {
		{ L"Write", R_SW }, { L"Read", R_SR },
	};
	int x = r->right, y = r->top + px(p, 8), i;
	HPEN pen;
	HGDIOBJ old;

	for (i = 1; i >= 0; i--) {
		x -= text_w(dc, item[i].name);
		text_at(dc, x, y - px(p, 7), TA_LEFT | TA_TOP, item[i].name,
			R_FG2);
		x -= px(p, 4) + px(p, SWATCH_W);
		pen = line_pen(theme_color(item[i].role), px(p, LINE_W));
		old = SelectObject(dc, pen);
		MoveToEx(dc, x, y, NULL);
		LineTo(dc, x + px(p, SWATCH_W), y);
		SelectObject(dc, old);
		DeleteObject(pen);
		x -= px(p, LEGEND_GAP);
	}
}

static void dot(HDC dc, const struct plot *p, int x, int y, enum role role)
{
	HBRUSH brush = CreateSolidBrush(theme_color(role));
	HPEN pen = CreatePen(PS_SOLID, px(p, 2), theme_color(R_PANEL));
	HGDIOBJ ob = SelectObject(dc, brush), op = SelectObject(dc, pen);
	int d = px(p, DOT_R);

	Ellipse(dc, x - d, y - d, x + d + 1, y + d + 1);
	SelectObject(dc, op);
	SelectObject(dc, ob);
	DeleteObject(pen);
	DeleteObject(brush);
}

static void mbps(uint64_t rate, wchar_t *buf, size_t n)
{
	char s[32];

	speed_fmt_mbps(rate, s, sizeof(s));
	swprintf(buf, n, L"%hs", s);
}

/* The latest reading: a dot and its speed. */
static void latest(HDC dc, const struct plot *p,
	const struct speed_sample *w, size_t nw,
	const struct speed_sample *rd, size_t nr)
{
	const struct speed_sample *s;
	enum role role;
	wchar_t buf[32];
	int x, y;

	if (nr && (!nw || last_t1(rd, nr) >= last_t1(w, nw))) {
		s = &rd[nr - 1];
		role = R_SR;
	} else if (nw) {
		s = &w[nw - 1];
		role = R_SW;
	} else {
		return;
	}
	x = x_of(p, s->t0_ms / 2 + s->t1_ms / 2);
	y = y_of(p, rate_of(s));
	dot(dc, p, x, y, role);
	mbps(rate_of(s), buf, 32);
	text_at(dc, x + px(p, 8), y - px(p, 7), TA_LEFT | TA_TOP, buf, R_FG);
}

/* The reading nearest to t_ms in s, or NULL. */
static const struct speed_sample *nearest(const struct speed_sample *s,
	size_t n, uint64_t t_ms, uint64_t *dist)
{
	const struct speed_sample *best = NULL;
	uint64_t mid, d;
	size_t i;

	for (i = 0; i < n; i++) {
		mid = s[i].t0_ms / 2 + s[i].t1_ms / 2;
		d = mid > t_ms ? mid - t_ms : t_ms - mid;
		if (!best || d < *dist) {
			best = &s[i];
			*dist = d;
		}
	}
	return best;
}

/* Under the mouse: a line, the reading's dot, and its time, direction
 * and speed.
 */
static void hovered(HDC dc, const struct plot *p,
	const struct speed_sample *w, size_t nw,
	const struct speed_sample *rd, size_t nr, POINT at)
{
	const struct speed_sample *s, *sw, *sr;
	uint64_t t, dw = 0, dr = 0, mid;
	wchar_t speed[32], when[16], buf[80];
	enum role role;
	RECT tip;
	int x, y, tw;
	HPEN pen;
	HGDIOBJ old;

	if (at.x < p->area.left || at.x > p->area.right ||
			at.y < p->area.top || at.y > p->area.bottom)
		return;
	t = (uint64_t)(at.x - p->area.left) * p->tmax_ms /
		(uint64_t)(p->area.right - p->area.left);
	sw = nearest(w, nw, t, &dw);
	sr = nearest(rd, nr, t, &dr);
	if (!sw && !sr)
		return;
	s = sw && (!sr || dw <= dr) ? sw : sr;
	role = s == sw ? R_SW : R_SR;
	mid = s->t0_ms / 2 + s->t1_ms / 2;
	x = x_of(p, mid);
	y = y_of(p, rate_of(s));

	pen = CreatePen(PS_SOLID, 1, theme_color(R_FG2));
	old = SelectObject(dc, pen);
	MoveToEx(dc, x, p->area.top, NULL);
	LineTo(dc, x, p->area.bottom);
	SelectObject(dc, old);
	DeleteObject(pen);
	dot(dc, p, x, y, role);

	mbps(rate_of(s), speed, 32);
	time_label(mid / 1000, false, when, 16);
	swprintf(buf, 80, L"%ls · %ls · %ls", when,
		s == sw ? L"Write" : L"Read", speed);
	tw = text_w(dc, buf) + 2 * px(p, TIP_PAD);
	tip.left = x + px(p, 10);
	if (tip.left + tw > p->area.right + px(p, MARGIN_R))
		tip.left = x - px(p, 10) - tw;
	tip.top = y - px(p, TIP_H) - px(p, 6);
	if (tip.top < p->area.top)
		tip.top = y + px(p, 6);
	tip.right = tip.left + tw;
	tip.bottom = tip.top + px(p, TIP_H);
	FillRect(dc, &tip, theme_brush(R_CTL));
	FrameRect(dc, &tip, theme_brush(R_BD));
	text_at(dc, tip.left + px(p, TIP_PAD), tip.top + px(p, 3),
		TA_LEFT | TA_TOP, buf, R_FG);
}

void graph_paint(HDC dc, RECT r, int dpi, const struct speed_sample *w,
	size_t nw, const struct speed_sample *rd, size_t nr, bool live,
	POINT hover)
{
	struct plot p;
	uint64_t end_s, step_s, ystep, top;
	HGDIOBJ old_font;
	HPEN pen;
	HGDIOBJ old_pen;
	bool minutes;

	p.dpi = dpi;
	p.area = r;
	p.area.left += px(&p, MARGIN_L);
	p.area.right -= px(&p, MARGIN_R);
	p.area.top += px(&p, MARGIN_T);
	p.area.bottom -= px(&p, MARGIN_B);
	if (p.area.right - p.area.left < px(&p, 40) ||
			p.area.bottom <= p.area.top)
		return;

	end_s = (max(last_t1(w, nw), last_t1(rd, nr)) + 999) / 1000;
	minutes = end_s > CLOCK_UNTIL_S;
	step_s = t_step(end_s, p.area.right - p.area.left, px(&p, TICK_GAP));
	if (minutes && step_s < 60)
		step_s = 60;
	p.tmax_ms = ((end_s + step_s - 1) / step_s) * step_s * 1000;
	if (!p.tmax_ms)
		p.tmax_ms = step_s * 1000;
	top = max(top_rate(w, nw), top_rate(rd, nr));
	ystep = y_step(top);
	p.ymax = (top / ystep + 1) * ystep;

	SetBkMode(dc, TRANSPARENT);
	old_font = SelectObject(dc, ctl_font(FONT_SMALL, dpi));
	series(dc, &p, w, nw, R_SW, false);
	series(dc, &p, rd, nr, R_SR, false);
	axes(dc, &p, &r, minutes, step_s, ystep);
	series(dc, &p, w, nw, R_SW, true);
	series(dc, &p, rd, nr, R_SR, true);

	pen = CreatePen(PS_SOLID, 1, theme_color(R_FG2));
	old_pen = SelectObject(dc, pen);
	pauses(dc, &p, w, nw);
	pauses(dc, &p, rd, nr);
	SelectObject(dc, old_pen);
	DeleteObject(pen);

	legend(dc, &p, &r);
	if (live)
		latest(dc, &p, w, nw, rd, nr);
	if (hover.x >= 0)
		hovered(dc, &p, w, nw, rd, nr, hover);
	SelectObject(dc, old_font);
	SetTextAlign(dc, TA_LEFT | TA_TOP);
}
