/* The theme's colours and the controls the app draws itself. */

#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <commctrl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#include "../check.h"
#include "gui/ctl.h"
#include "gui/theme.h"

/* A§Theme writes colours as #rrggbb. */
#define HEX(x)	RGB((x) >> 16 & 0xff, (x) >> 8 & 0xff, (x) & 0xff)

/* What a bitmap starts as, to see what a paint leaves out: no role has
 * it.
 */
#define UNPAINTED	RGB(0xff, 0x00, 0xff)

#define PERSONALIZE \
	L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"

struct canvas {
	HDC		dc;
	HBITMAP		bmp, old;
	uint32_t	*px;
	int		w, h;
};

static void canvas_clear(struct canvas *c)
{
	int i;

	GdiFlush();
	for (i = 0; i < c->w * c->h; i++)
		c->px[i] = 0x00ff00ff;
}

static void canvas_open(struct canvas *c, int w, int h)
{
	BITMAPINFO bi;

	memset(&bi, 0, sizeof(bi));
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
	bi.bmiHeader.biWidth = w;
	bi.bmiHeader.biHeight = -h;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	bi.bmiHeader.biCompression = BI_RGB;
	c->dc = CreateCompatibleDC(NULL);
	c->bmp = CreateDIBSection(c->dc, &bi, DIB_RGB_COLORS,
		(void **)&c->px, NULL, 0);
	c->old = SelectObject(c->dc, c->bmp);
	c->w = w;
	c->h = h;
	canvas_clear(c);
}

static void canvas_close(struct canvas *c)
{
	SelectObject(c->dc, c->old);
	DeleteObject(c->bmp);
	DeleteDC(c->dc);
}

static COLORREF at(const struct canvas *c, int x, int y)
{
	uint32_t p;

	GdiFlush();
	p = c->px[y * c->w + x];
	return RGB(p >> 16 & 0xff, p >> 8 & 0xff, p & 0xff);
}

/* Each channel within 48: text is smoothed, so few of its pixels are
 * exactly its colour.
 */
static bool close_to(COLORREF a, COLORREF b)
{
	return abs(GetRValue(a) - GetRValue(b)) <= 48 &&
		abs(GetGValue(a) - GetGValue(b)) <= 48 &&
		abs(GetBValue(a) - GetBValue(b)) <= 48;
}

/* Pixels in [x0, x1) x [y0, y1) of a colour, exactly or nearly. */
static int count_in(const struct canvas *c, int x0, int y0, int x1, int y1,
	COLORREF col, bool nearly)
{
	int x, y, n = 0;

	for (y = y0; y < y1; y++)
		for (x = x0; x < x1; x++)
			if (nearly ? close_to(at(c, x, y), col) :
					at(c, x, y) == col)
				n++;
	return n;
}

static int count_all(const struct canvas *c, COLORREF col)
{
	return count_in(c, 0, 0, c->w, c->h, col, false);
}

#define C(role)	theme_color(role)

static void paint(struct canvas *c, enum ctl_look look,
	const struct ctl_view *v, unsigned int state)
{
	RECT r = { 0, 0, c->w, c->h };

	canvas_clear(c);
	ctl_paint(c->dc, &r, 96, look, v, state);
}

static int text_width(HDC dc, enum ctl_font f, int dpi, const wchar_t *s)
{
	HFONT old = SelectObject(dc, ctl_font(f, dpi));
	SIZE sz = { 0, 0 };

	GetTextExtentPoint32W(dc, s, (int)wcslen(s), &sz);
	SelectObject(dc, old);
	return sz.cx;
}

/* The height of a line of Segoe UI 9 pt: a checkbox's first line. */
static int ui_line(HDC dc, int dpi)
{
	HFONT old = SelectObject(dc, ctl_font(FONT_UI, dpi));
	TEXTMETRICW tm;

	GetTextMetricsW(dc, &tm);
	SelectObject(dc, old);
	return tm.tmHeight;
}

static void test_colours(void)
{
	LOGBRUSH lb;
	int t, r, unset = 0;

	theme_set(THEME_DARK, NULL);
	CHECK(theme_current() == THEME_DARK);
	CHECK(C(R_BG) == HEX(0x1f2428));
	CHECK(C(R_GO) == HEX(0x238636));
	CHECK(C(R_SW) == HEX(0x2188ff));
	CHECK(C(R_SR) == HEX(0xe36209));
	CHECK(C(R_CTLP) == HEX(0x0e3a6e));
	CHECK(C(R_KPCT) == HEX(0x79b8ff));

	theme_set(THEME_LIGHT, NULL);
	CHECK(theme_current() == THEME_LIGHT);
	CHECK(C(R_BG) == HEX(0xf6f8fa));
	CHECK(C(R_GO) == HEX(0x1f883d));
	CHECK(C(R_SW) == HEX(0x0969da));
	CHECK(C(R_SR) == HEX(0xbc4c00));
	CHECK(C(R_CTLP) == HEX(0xddf4ff));
	CHECK(C(R_KPCT) == HEX(0x0550ae));

	/* Every role, in both themes. */
	for (t = 0; t < THEME_COUNT; t++)
		for (r = 0; r < R_COUNT; r++)
			if (theme_color_of(t, r) == CLR_INVALID) {
				unset++;
				fprintf(stderr, "    theme %d lacks role %d\n",
					t, r);
			}
	CHECK(unset == 0);
	CHECK(theme_color_of(THEME_COUNT, R_BG) == CLR_INVALID);
	CHECK(theme_color_of(THEME_DARK, R_COUNT) == CLR_INVALID);

	/* Brushes follow the theme. */
	CHECK(GetObjectW(theme_brush(R_PANEL), sizeof(lb), &lb) &&
		lb.lbColor == HEX(0xffffff));
	theme_set(THEME_DARK, NULL);
	CHECK(GetObjectW(theme_brush(R_PANEL), sizeof(lb), &lb) &&
		lb.lbColor == HEX(0x24292e));
}

static void test_from_windows(void)
{
	DWORD v = 0, n = sizeof(v);
	LSTATUS e = RegGetValueW(HKEY_CURRENT_USER, PERSONALIZE,
		L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &v, &n);

	CHECK(theme_from_windows() ==
		(e == ERROR_SUCCESS && v ? THEME_LIGHT : THEME_DARK));

	/* The first start follows Windows; after that, the saved choice. */
	CHECK(theme_at_start(true, THEME_LIGHT) == THEME_LIGHT);
	CHECK(theme_at_start(true, THEME_DARK) == THEME_DARK);
	CHECK(theme_at_start(false, THEME_LIGHT) == theme_from_windows());
	CHECK(theme_at_start(false, THEME_DARK) == theme_from_windows());
}

static bool font_is(HFONT f, const wchar_t *face, int height)
{
	LOGFONTW lf;

	return f && GetObjectW(f, sizeof(lf), &lf) &&
		!wcscmp(lf.lfFaceName, face) && lf.lfHeight == height;
}

static void test_sizes(void)
{
	CHECK(ctl_scale(75, 96) == 75);
	CHECK(ctl_scale(75, 144) == 113);
	CHECK(ctl_scale(10, 192) == 20);
	CHECK(ctl_border(96) == 1 && ctl_border(144) == 1 &&
		ctl_border(192) == 2);

	CHECK(font_is(ctl_font(FONT_UI, 96), L"Segoe UI", -12));
	CHECK(font_is(ctl_font(FONT_UI, 144), L"Segoe UI", -18));
	CHECK(font_is(ctl_font(FONT_SMALL, 96), L"Segoe UI", -11));
	CHECK(font_is(ctl_font(FONT_MONO, 96), L"Consolas", -11));
	CHECK(ctl_font(FONT_BOLD, 96) != ctl_font(FONT_UI, 96));
	CHECK(ctl_font(FONT_UI, 96) == ctl_font(FONT_UI, 96));
}

static void test_button_width(void)
{
	static const int dpis[] = { 96, 144, 192 };
	static const wchar_t lng[] = L"Copy the command lines to the clipboard";
	HDC dc = CreateCompatibleDC(NULL);
	size_t i;

	for (i = 0; i < sizeof(dpis) / sizeof(dpis[0]); i++) {
		int dpi = dpis[i];
		int pad = 2 * (ctl_scale(CTL_BUTTON_PAD, dpi) +
			ctl_border(dpi));
		HFONT old = SelectObject(dc, ctl_font(FONT_UI, dpi));
		int w = ctl_button_width(dc, dpi, L"Save log...");

		CHECK(w >= ctl_scale(CTL_BUTTON_W, dpi));
		CHECK(w >= text_width(dc, FONT_UI, dpi, L"Save log...") + pad);
		CHECK(ctl_button_width(dc, dpi, lng) ==
			text_width(dc, FONT_UI, dpi, lng) + pad);
		CHECK(ctl_button_width(dc, dpi, L"OK") ==
			ctl_scale(CTL_BUTTON_W, dpi));
		SelectObject(dc, old);
	}
	DeleteDC(dc);
}

static void test_paint_buttons(void)
{
	struct ctl_view v = { .text = L"Save log..." };
	struct canvas c;

	theme_set(THEME_DARK, NULL);
	canvas_open(&c, 80, 23);

	paint(&c, LOOK_BUTTON, &v, 0);
	CHECK(count_all(&c, UNPAINTED) == 0);
	CHECK(at(&c, 0, 0) == C(R_BD) && at(&c, 79, 22) == C(R_BD));
	CHECK(at(&c, 1, 1) == C(R_CTL) && at(&c, 3, 3) == C(R_CTL));
	/* Its text, in the middle. */
	CHECK(count_in(&c, 8, 3, 72, 20, C(R_FG), true) > 0);

	paint(&c, LOOK_BUTTON, &v, CTL_HOT);
	CHECK(at(&c, 0, 0) == C(R_ACC) && at(&c, 3, 3) == C(R_CTLH));
	paint(&c, LOOK_BUTTON, &v, CTL_HOT | CTL_PRESSED);
	CHECK(at(&c, 0, 0) == C(R_ACC) && at(&c, 3, 3) == C(R_CTLP));

	paint(&c, LOOK_BUTTON, &v, CTL_DISABLED | CTL_HOT);
	CHECK(at(&c, 0, 0) == C(R_DBD) && at(&c, 3, 3) == C(R_DBG));
	CHECK(count_in(&c, 8, 3, 72, 20, C(R_DIS), true) > 0);
	CHECK(count_in(&c, 8, 3, 72, 20, C(R_FG), true) == 0);

	/* The focus ring, and the next button to press. */
	paint(&c, LOOK_BUTTON, &v, CTL_FOCUS);
	CHECK(at(&c, 0, 0) == C(R_ACC) && at(&c, 1, 1) == C(R_ACC) &&
		at(&c, 3, 3) == C(R_CTL));
	paint(&c, LOOK_PRIMARY, &v, 0);
	CHECK(at(&c, 0, 0) == C(R_ACC) && at(&c, 1, 1) == C(R_ACC) &&
		at(&c, 3, 3) == C(R_CTL));
	paint(&c, LOOK_PRIMARY, &v, CTL_DISABLED);
	CHECK(at(&c, 0, 0) == C(R_DBD) && at(&c, 1, 1) == C(R_DBG));

	/* Start and Stop. */
	v.text = L"Start";
	paint(&c, LOOK_GO, &v, 0);
	CHECK(at(&c, 0, 0) == C(R_GO) && at(&c, 3, 3) == C(R_GO));
	CHECK(count_in(&c, 8, 3, 72, 20, C(R_GOFG), true) > 0);
	paint(&c, LOOK_GO, &v, CTL_HOT);
	CHECK(at(&c, 0, 0) == C(R_GOH) && at(&c, 3, 3) == C(R_GOH));
	v.text = L"Stop";
	paint(&c, LOOK_STOP, &v, CTL_HOT);
	CHECK(at(&c, 0, 0) == C(R_STOP) && at(&c, 3, 3) == C(R_STOP));
	CHECK(count_in(&c, 8, 3, 72, 20, C(R_STOPFG), true) > 0);

	canvas_close(&c);
}

static void test_paint_check(void)
{
	struct ctl_view v = { .text = L"Keep files", .bg = R_PANEL };
	struct canvas c;
	int line, top, mid, lx;

	theme_set(THEME_DARK, NULL);
	canvas_open(&c, 200, 40);
	line = ui_line(c.dc, 96);
	/* The box is centred on the first line; the text follows it. */
	top = (line - CTL_CHECK_BOX) / 2;
	mid = top + CTL_CHECK_BOX / 2;
	lx = CTL_CHECK_BOX + 6;

	paint(&c, LOOK_CHECK, &v, 0);
	CHECK(count_all(&c, UNPAINTED) == 0);
	CHECK(at(&c, 199, 0) == C(R_PANEL) && at(&c, 199, 39) == C(R_PANEL));
	CHECK(at(&c, 0, mid) == C(R_BD) && at(&c, 6, mid) == C(R_FLD));
	CHECK(count_in(&c, lx, 0, 100, line, C(R_FG), true) > 0);

	paint(&c, LOOK_CHECK, &v, CTL_CHECKED);
	CHECK(at(&c, 0, mid) == C(R_ACC) && at(&c, 2, top + 2) == C(R_ACC));
	/* The tick. */
	CHECK(count_in(&c, 1, top + 1, CTL_CHECK_BOX - 1,
		top + CTL_CHECK_BOX - 1, C(R_FLD), false) > 0);

	paint(&c, LOOK_CHECK, &v, CTL_HOT);
	CHECK(at(&c, 0, mid) == C(R_ACC) && at(&c, 6, mid) == C(R_FLD));

	paint(&c, LOOK_CHECK, &v, CTL_DISABLED);
	CHECK(at(&c, 0, mid) == C(R_DBD) && at(&c, 6, mid) == C(R_DBG));
	CHECK(count_in(&c, lx, 0, 100, line, C(R_DIS), true) > 0);
	CHECK(count_in(&c, lx, 0, 100, line, C(R_FG), true) == 0);
	paint(&c, LOOK_CHECK, &v, CTL_DISABLED | CTL_CHECKED);
	CHECK(at(&c, 2, top + 2) == C(R_DBD));

	paint(&c, LOOK_CHECK, &v, CTL_FOCUS);
	CHECK(at(&c, lx - 2, mid) == C(R_ACC));

	/* A tool's name lines up where it's told; nothing there without
	 * one.
	 */
	CHECK(count_in(&c, 120, 0, 200, line, C(R_PANEL), false) ==
		80 * line);
	v.tag = L"f3write";
	v.tag_role = R_FG2;
	v.tag_x = 120;
	paint(&c, LOOK_CHECK, &v, 0);
	CHECK(count_in(&c, 120, 0, 200, line, C(R_FG2), true) > 0);
	CHECK(count_in(&c, 100, 0, 120, line, C(R_PANEL), false) ==
		20 * line);

	/* A hint, under the text. */
	CHECK(count_in(&c, lx, line, 200, 40, C(R_PANEL), false) ==
		(200 - lx) * (40 - line));
	v.hint = L"Then deletes them";
	paint(&c, LOOK_CHECK, &v, 0);
	CHECK(count_in(&c, lx, line, 200, 40, C(R_FG2), true) > 0);

	theme_set(THEME_LIGHT, NULL);
	paint(&c, LOOK_CHECK, &v, 0);
	CHECK(at(&c, 199, 0) == HEX(0xffffff));
	theme_set(THEME_DARK, NULL);
	canvas_close(&c);
}

static void test_paint_mode(void)
{
	struct ctl_view v = { .text = L"Dark mode", .bg = R_BG };
	struct canvas c;
	uint32_t moon[22 * 18];

	theme_set(THEME_DARK, NULL);
	canvas_open(&c, 22, 18);

	/* Dark: the moon. */
	paint(&c, LOOK_MODE, &v, CTL_CHECKED);
	CHECK(count_all(&c, UNPAINTED) == 0);
	CHECK(at(&c, 0, 0) == C(R_BG) && at(&c, 21, 17) == C(R_BG));
	CHECK(count_all(&c, C(R_FG2)) > 0);
	memcpy(moon, c.px, sizeof(moon));

	/* Light: the sun. */
	paint(&c, LOOK_MODE, &v, 0);
	CHECK(count_all(&c, C(R_FG2)) > 0);
	CHECK(memcmp(moon, c.px, sizeof(moon)) != 0);

	paint(&c, LOOK_MODE, &v, CTL_CHECKED | CTL_HOT);
	CHECK(at(&c, 0, 0) == C(R_BD) && at(&c, 1, 1) == C(R_CTLH));
	CHECK(count_all(&c, C(R_FG)) > 0);

	canvas_close(&c);
}

static void test_paint_drop(void)
{
	struct ctl_view v = {
		.text = L"Check capacity",
		.tag = L"f3probe",
		.tag_role = R_FG2,
	};
	struct canvas c;
	int chev;

	theme_set(THEME_DARK, NULL);
	canvas_open(&c, 112, 23);
	/* The chevron's part. */
	chev = 112 - 18;

	paint(&c, LOOK_DROP, &v, 0);
	CHECK(count_all(&c, UNPAINTED) == 0);
	CHECK(at(&c, 0, 0) == C(R_BD) && at(&c, 111, 22) == C(R_BD));
	CHECK(at(&c, 3, 3) == C(R_CTL) && at(&c, 1, 1) == C(R_CTL));
	CHECK(count_in(&c, chev, 1, 111, 22, C(R_FG2), false) > 0);
	CHECK(count_in(&c, 6, 3, 60, 20, C(R_FG), true) > 0);

	paint(&c, LOOK_DROP, &v, CTL_HOT);
	CHECK(at(&c, 0, 0) == C(R_ACC) && at(&c, 3, 3) == C(R_CTLH));
	paint(&c, LOOK_DROP, &v, CTL_FOCUS);
	CHECK(at(&c, 0, 0) == C(R_ACC) && at(&c, 1, 1) == C(R_ACC));

	paint(&c, LOOK_DROP, &v, CTL_DISABLED);
	CHECK(at(&c, 0, 0) == C(R_DBD) && at(&c, 3, 3) == C(R_DBG));
	CHECK(count_in(&c, chev, 1, 111, 22, C(R_DIS), false) > 0);
	CHECK(count_in(&c, chev, 1, 111, 22, C(R_FG2), false) == 0);

	/* Long text stops short of the chevron. */
	v.text = L"VendorCo ProductCode USB Device (K:) [16.36 GB]";
	v.tag = NULL;
	paint(&c, LOOK_DROP, &v, 0);
	CHECK(count_in(&c, chev - 4, 1, chev, 22, C(R_CTL), false) ==
		4 * 21);

	canvas_close(&c);
}

static void test_paint_others(void)
{
	struct ctl_view v = { .text = L"Runs", .bg = R_PANEL };
	struct canvas c;
	int tw;

	theme_set(THEME_DARK, NULL);

	/* Text boxes. */
	canvas_open(&c, 52, 21);
	paint(&c, LOOK_NUMBER, &v, 0);
	CHECK(at(&c, 0, 0) == C(R_BD) && at(&c, 51, 20) == C(R_BD));
	CHECK(at(&c, 3, 3) == C(R_FLD));
	paint(&c, LOOK_NUMBER, &v, CTL_FOCUS);
	CHECK(at(&c, 0, 0) == C(R_ACC) && at(&c, 3, 3) == C(R_FLD));
	paint(&c, LOOK_NUMBER, &v, CTL_DISABLED);
	CHECK(at(&c, 0, 0) == C(R_DBD) && at(&c, 3, 3) == C(R_DBG));
	canvas_close(&c);

	/* A group's title, then its line. */
	canvas_open(&c, 230, 18);
	tw = text_width(c.dc, FONT_BOLD, 96, L"Runs");
	paint(&c, LOOK_TITLE, &v, 0);
	CHECK(count_all(&c, UNPAINTED) == 0);
	CHECK(at(&c, 229, 9) == C(R_LINE) && at(&c, 229, 0) == C(R_PANEL));
	CHECK(at(&c, tw + 4, 9) == C(R_PANEL));
	CHECK(count_in(&c, 0, 0, tw, 18, C(R_FG), true) > 0);
	canvas_close(&c);

	/* The items of an open dropdown. */
	canvas_open(&c, 300, 22);
	v.text = L"VendorCo (K:) [16.36 GB]";
	v.tag = L"Real, checked today";
	v.tag_role = R_GOOD;
	v.bg = R_BG;
	canvas_clear(&c);
	ctl_paint_item(c.dc, &(RECT){ 0, 0, 300, 22 }, 96, &v, 0);
	CHECK(count_all(&c, UNPAINTED) == 0);
	CHECK(at(&c, 0, 0) == C(R_PANEL));
	CHECK(count_in(&c, 0, 0, 300, 22, C(R_GOOD), true) > 0);
	ctl_paint_item(c.dc, &(RECT){ 0, 0, 300, 22 }, 96, &v, CTL_HOT);
	CHECK(at(&c, 0, 0) == C(R_SELH));
	ctl_paint_item(c.dc, &(RECT){ 0, 0, 300, 22 }, 96, &v, CTL_SELECTED);
	CHECK(at(&c, 0, 0) == C(R_SEL));
	ctl_paint_item(c.dc, &(RECT){ 0, 0, 300, 22 }, 96, &v,
		CTL_SELECTED | CTL_HOT);
	CHECK(at(&c, 0, 0) == C(R_SELH));
	ctl_paint_item(c.dc, &(RECT){ 0, 0, 300, 22 }, 96, &v,
		CTL_DISABLED | CTL_HOT);
	CHECK(at(&c, 0, 0) == C(R_PANEL));
	CHECK(count_in(&c, 0, 0, 300, 22, C(R_DIS), true) > 0);
	CHECK(count_in(&c, 0, 0, 300, 22, C(R_GOOD), true) == 0);
	canvas_close(&c);
}

static LRESULT CALLBACK parent_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
	LRESULT res;

	if (ctl_parent_proc(w, msg, wp, lp, &res))
		return res;
	return DefWindowProcW(w, msg, wp, lp);
}

static HWND make_parent(void)
{
	WNDCLASSEXW wc;

	memset(&wc, 0, sizeof(wc));
	wc.cbSize = sizeof(wc);
	wc.lpfnWndProc = parent_proc;
	wc.hInstance = GetModuleHandleW(NULL);
	wc.lpszClassName = L"F3TestParent";
	RegisterClassExW(&wc);
	/* Never shown. */
	return CreateWindowExW(0, L"F3TestParent", L"", WS_OVERLAPPEDWINDOW,
		0, 0, 400, 300, NULL, NULL, wc.hInstance, NULL);
}

static void print_client(HWND c, struct canvas *cv)
{
	canvas_clear(cv);
	SendMessageW(c, WM_PRINTCLIENT, (WPARAM)cv->dc,
		PRF_CLIENT | PRF_ERASEBKGND);
}

static LONG style_of(HWND c)
{
	return GetWindowLongW(c, GWL_STYLE);
}

static bool class_is(HWND c, const wchar_t *name)
{
	wchar_t cls[64];

	return GetClassNameW(c, cls, 64) && !_wcsicmp(cls, name);
}

static COLORREF brush_color(HBRUSH b)
{
	LOGBRUSH lb;

	return b && GetObjectW(b, sizeof(lb), &lb) ? lb.lbColor : CLR_INVALID;
}

static void test_controls(void)
{
	HWND p, b, go, k, m, e, d, t, l;
	struct canvas cv;
	RECT wr;
	int dpi, line, top;
	HBRUSH br;

	theme_set(THEME_DARK, NULL);
	p = make_parent();
	CHECK(p != NULL);
	dpi = ctl_dpi(p);

	/* A button stays a button, for the keyboard and screen readers. */
	b = ctl_create(p, 101, LOOK_BUTTON, L"Save log...");
	CHECK(b && class_is(b, WC_BUTTONW) &&
		(style_of(b) & BS_TYPEMASK) == BS_PUSHBUTTON);
	CHECK(GetDlgCtrlID(b) == 101 && GetParent(b) == p);
	CHECK((HFONT)SendMessageW(b, WM_GETFONT, 0, 0) ==
		ctl_font(FONT_UI, dpi));
	SetWindowPos(b, NULL, 0, 0, 80, 23, SWP_NOZORDER);
	canvas_open(&cv, 80, 23);
	print_client(b, &cv);
	CHECK(count_all(&cv, UNPAINTED) == 0);
	CHECK(at(&cv, 0, 0) == C(R_BD) && at(&cv, 3, 3) == C(R_CTL));

	/* Start turns into Stop. */
	go = ctl_create(p, 102, LOOK_GO, L"Start");
	SetWindowPos(go, NULL, 0, 0, 80, 23, SWP_NOZORDER);
	print_client(go, &cv);
	CHECK(at(&cv, 3, 3) == C(R_GO));
	ctl_set_look(go, LOOK_STOP);
	SetWindowTextW(go, L"Stop");
	print_client(go, &cv);
	CHECK(at(&cv, 3, 3) == C(R_STOP));
	canvas_close(&cv);

	/* A checkbox stays a checkbox, and ticks. */
	k = ctl_create(p, 103, LOOK_CHECK, L"Keep files");
	CHECK(k && class_is(k, WC_BUTTONW) &&
		(style_of(k) & BS_TYPEMASK) == BS_AUTOCHECKBOX);
	ctl_set_bg(k, R_PANEL);
	SetWindowPos(k, NULL, 0, 0, 200, 20, SWP_NOZORDER);
	SendMessageW(k, BM_CLICK, 0, 0);
	CHECK(SendMessageW(k, BM_GETCHECK, 0, 0) == BST_CHECKED);
	canvas_open(&cv, 200, 20);
	line = ui_line(cv.dc, dpi);
	top = (line - ctl_scale(CTL_CHECK_BOX, dpi)) / 2;
	print_client(k, &cv);
	CHECK(count_all(&cv, UNPAINTED) == 0);
	CHECK(at(&cv, 199, 0) == C(R_PANEL) && at(&cv, 2, top + 2) == C(R_ACC));
	canvas_close(&cv);

	/* The dark mode switch is a checkbox too: ticked is dark. */
	m = ctl_create(p, 104, LOOK_MODE, L"Dark mode");
	CHECK(m && (style_of(m) & BS_TYPEMASK) == BS_AUTOCHECKBOX &&
		(style_of(m) & BS_PUSHLIKE));

	/* Text boxes: field colours, and greyed when disabled. */
	e = ctl_create(p, 105, LOOK_NUMBER, L"");
	CHECK(e && class_is(e, WC_EDITW));
	SetWindowPos(e, NULL, 0, 0, 52, 21, SWP_NOZORDER);
	canvas_open(&cv, 52, 21);
	br = (HBRUSH)SendMessageW(p, WM_CTLCOLOREDIT, (WPARAM)cv.dc,
		(LPARAM)e);
	CHECK(brush_color(br) == C(R_FLD) && GetTextColor(cv.dc) == C(R_FG) &&
		GetBkColor(cv.dc) == C(R_FLD));
	EnableWindow(e, FALSE);
	br = (HBRUSH)SendMessageW(p, WM_CTLCOLORSTATIC, (WPARAM)cv.dc,
		(LPARAM)e);
	CHECK(brush_color(br) == C(R_DBG) && GetTextColor(cv.dc) == C(R_DIS));
	EnableWindow(e, TRUE);
	/* Its border. */
	canvas_clear(&cv);
	SendMessageW(e, WM_PRINT, (WPARAM)cv.dc,
		PRF_NONCLIENT | PRF_CLIENT | PRF_ERASEBKGND);
	CHECK(count_all(&cv, UNPAINTED) == 0);
	CHECK(at(&cv, 0, 0) == C(R_BD) && at(&cv, 51, 20) == C(R_BD));
	CHECK(at(&cv, 1, 1) == C(R_FLD));
	canvas_close(&cv);

	/* Dropdowns: 23 px tall, and disabled items are skipped. */
	d = ctl_create(p, 106, LOOK_DROP, L"");
	CHECK(d && class_is(d, WC_COMBOBOXW) &&
		(style_of(d) & 3) == CBS_DROPDOWNLIST);
	SetWindowPos(d, NULL, 0, 0, 112, 200, SWP_NOZORDER);
	GetWindowRect(d, &wr);
	CHECK(wr.bottom - wr.top == ctl_scale(CTL_DROP_H, dpi));
	CHECK(ctl_drop_add(d, L"Check capacity", L"f3probe", R_FG2, false) == 0);
	CHECK(ctl_drop_add(d, L"Windows disk", NULL, R_FG2, true) == 1);
	CHECK(ctl_drop_add(d, L"Speed test", L"f3speed", R_GOOD, false) == 2);
	{
		enum role role = R_COUNT;
		bool off = true;

		CHECK(!wcscmp(ctl_drop_item(d, 2, &role, &off), L"f3speed"));
		CHECK(role == R_GOOD && !off);
		CHECK(ctl_drop_item(d, 1, &role, &off) == NULL);
		CHECK(off);
		CHECK(ctl_drop_item(d, 3, &role, &off) == NULL);
		CHECK(!off);
		CHECK(ctl_drop_item(d, 0, NULL, NULL) != NULL);
	}
	SendMessageW(d, CB_SETCURSEL, 0, 0);
	SendMessageW(d, WM_KEYDOWN, VK_DOWN, 0);
	CHECK(SendMessageW(d, CB_GETCURSEL, 0, 0) == 2);
	SendMessageW(d, WM_KEYDOWN, VK_UP, 0);
	CHECK(SendMessageW(d, CB_GETCURSEL, 0, 0) == 0);
	canvas_open(&cv, 112, 23);
	print_client(d, &cv);
	CHECK(count_all(&cv, UNPAINTED) == 0);
	CHECK(at(&cv, 0, 0) == C(R_BD) && at(&cv, 3, 3) == C(R_CTL));
	CHECK(count_in(&cv, 6, 3, 70, 20, C(R_FG), true) > 0);
	canvas_close(&cv);
	ctl_drop_clear(d);
	CHECK(SendMessageW(d, CB_GETCOUNT, 0, 0) == 0);

	/* A group's title. */
	t = ctl_create(p, 107, LOOK_TITLE, L"Runs");
	CHECK(t && class_is(t, WC_STATICW));
	ctl_set_bg(t, R_PANEL);
	SetWindowPos(t, NULL, 0, 0, 230, 18, SWP_NOZORDER);
	canvas_open(&cv, 230, 18);
	print_client(t, &cv);
	CHECK(count_all(&cv, UNPAINTED) == 0);
	CHECK(at(&cv, 229, 9) == C(R_LINE) && at(&cv, 229, 0) == C(R_PANEL));
	canvas_close(&cv);

	/* Labels take the colours they're given. */
	l = ctl_create(p, 108, LOOK_LABEL, L"Drive:");
	CHECK(l && class_is(l, WC_STATICW));
	canvas_open(&cv, 40, 20);
	br = (HBRUSH)SendMessageW(p, WM_CTLCOLORSTATIC, (WPARAM)cv.dc,
		(LPARAM)l);
	CHECK(brush_color(br) == C(R_BG) && GetTextColor(cv.dc) == C(R_FG));
	ctl_set_bg(l, R_PANEL);
	ctl_set_fg(l, R_FG2);
	br = (HBRUSH)SendMessageW(p, WM_CTLCOLORSTATIC, (WPARAM)cv.dc,
		(LPARAM)l);
	CHECK(brush_color(br) == C(R_PANEL) && GetTextColor(cv.dc) == C(R_FG2));
	canvas_close(&cv);

	/* Fonts: each look's own, or the one set; kept when the dpi
	 * changes.
	 */
	CHECK((HFONT)SendMessageW(l, WM_GETFONT, 0, 0) ==
		ctl_font(FONT_UI, dpi));
	CHECK((HFONT)SendMessageW(t, WM_GETFONT, 0, 0) ==
		ctl_font(FONT_BOLD, dpi));
	ctl_set_font(l, FONT_SMALL);
	CHECK((HFONT)SendMessageW(l, WM_GETFONT, 0, 0) ==
		ctl_font(FONT_SMALL, dpi));
	SendMessageW(l, WM_SETFONT, (WPARAM)ctl_font(FONT_MONO, dpi), 0);
	SendMessageW(t, WM_SETFONT, (WPARAM)ctl_font(FONT_MONO, dpi), 0);
	SendMessageW(b, WM_SETFONT, (WPARAM)ctl_font(FONT_MONO, dpi), 0);
	ctl_update_dpi(p);
	CHECK((HFONT)SendMessageW(l, WM_GETFONT, 0, 0) ==
		ctl_font(FONT_SMALL, dpi));
	CHECK((HFONT)SendMessageW(t, WM_GETFONT, 0, 0) ==
		ctl_font(FONT_BOLD, dpi));
	CHECK((HFONT)SendMessageW(b, WM_GETFONT, 0, 0) ==
		ctl_font(FONT_UI, dpi));
	GetWindowRect(d, &wr);
	CHECK(wr.bottom - wr.top == ctl_scale(CTL_DROP_H, dpi));

	DestroyWindow(p);
}

int main(void)
{
	test_colours();
	test_from_windows();
	test_sizes();
	test_button_width();
	test_paint_buttons();
	test_paint_check();
	test_paint_mode();
	test_paint_drop();
	test_paint_others();
	test_controls();
	return check_report();
}
