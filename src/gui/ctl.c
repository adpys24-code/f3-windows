/* The controls the app draws itself (A§Sizes). They're standard Windows
 * controls whose painting the app takes over: buttons and checkboxes
 * through NM_CUSTOMDRAW, dropdowns, text boxes and titles by subclassing.
 */

#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <commctrl.h>
#include <math.h>
#include <stdlib.h>
#include <wchar.h>

#include "ctl.h"

#define INFO_PROP	L"f3.ctl"
#define TEXT_MAX	512
/* An open dropdown's items: 3 px above and below a line. */
#define ITEM_H		22
/* Between a checkbox's box and its text. */
/* A dropdown's text: from the left; the chevron's part, on the right. */
#define DROP_PAD	6
#define DROP_CHEV	18

/* What the app keeps for each of its controls. */
struct info {
	enum ctl_look	look;
	enum role	bg, fg;
	wchar_t		*tag;
	enum role	tag_role;
	int		tag_x;
	wchar_t		*hint;
	/* Dropdowns: under the mouse. */
	bool		hot;
	/* Dropdowns: the item selected before the user changed it. */
	int		sel;
	/* Its font, when not its look's: an enum ctl_font, or -1. */
	int		font;
};

/* A dropdown item's tag, and whether it can be selected. */
#define ITEM_MAGIC	0x66336974u
struct item {
	unsigned int	magic;
	wchar_t		*tag;
	enum role	tag_role;
	bool		disabled;
};

int ctl_dpi(HWND w)
{
	UINT dpi = w ? GetDpiForWindow(w) : 0;

	return dpi ? (int)dpi : 96;
}

int ctl_scale(int px, int dpi)
{
	return MulDiv(px, dpi, 96);
}

int ctl_border(int dpi)
{
	return dpi >= 192 ? dpi / 96 : 1;
}

struct font_set {
	int	dpi;
	HFONT	f[FONT_COUNT];
};

static struct font_set *fonts;
static size_t n_fonts;

static HFONT make_font(enum ctl_font f, int dpi)
{
	LOGFONTW lf;

	memset(&lf, 0, sizeof(lf));
	lf.lfHeight = -MulDiv(f == FONT_TITLE ? 11 : f == FONT_UI ||
		f == FONT_BOLD ? 9 : 8, dpi, 72);
	lf.lfWeight = f == FONT_BOLD ? FW_SEMIBOLD : FW_NORMAL;
	lf.lfCharSet = DEFAULT_CHARSET;
	lf.lfQuality = CLEARTYPE_QUALITY;
	wcscpy(lf.lfFaceName, f == FONT_MONO ? L"Consolas" :
		f == FONT_BOLD ? L"Segoe UI Semibold" : L"Segoe UI");
	return CreateFontIndirectW(&lf);
}

HFONT ctl_font(enum ctl_font f, int dpi)
{
	struct font_set *more;
	size_t i;

	if ((unsigned int)f >= FONT_COUNT)
		f = FONT_UI;
	if (dpi <= 0)
		dpi = 96;
	for (i = 0; i < n_fonts; i++)
		if (fonts[i].dpi == dpi)
			break;
	if (i == n_fonts) {
		more = realloc(fonts, (n_fonts + 1) * sizeof(*fonts));
		if (!more)
			return GetStockObject(DEFAULT_GUI_FONT);
		fonts = more;
		memset(&fonts[i], 0, sizeof(fonts[i]));
		fonts[i].dpi = dpi;
		n_fonts++;
	}
	if (!fonts[i].f[f])
		fonts[i].f[f] = make_font(f, dpi);
	return fonts[i].f[f];
}

static void metrics(HDC dc, enum ctl_font f, int dpi, TEXTMETRICW *tm)
{
	HFONT old = SelectObject(dc, ctl_font(f, dpi));

	GetTextMetricsW(dc, tm);
	SelectObject(dc, old);
}

static int text_width(HDC dc, const wchar_t *s, enum ctl_font f, int dpi)
{
	SIZE sz = { 0, 0 };
	HFONT old;

	if (!s || !*s)
		return 0;
	old = SelectObject(dc, ctl_font(f, dpi));
	GetTextExtentPoint32W(dc, s, (int)wcslen(s), &sz);
	SelectObject(dc, old);
	return sz.cx;
}

int ctl_button_width(HDC dc, int dpi, const wchar_t *text)
{
	SIZE sz = { 0, 0 };
	int w;

	if (text && *text)
		GetTextExtentPoint32W(dc, text, (int)wcslen(text), &sz);
	w = sz.cx + 2 * (ctl_scale(CTL_BUTTON_PAD, dpi) + ctl_border(dpi));
	return max(w, ctl_scale(CTL_BUTTON_W, dpi));
}

/* Painting */

static void fill(HDC dc, const RECT *r, enum role role)
{
	FillRect(dc, r, theme_brush(role));
}

/* A frame b px wide, inside r. */
static void frame(HDC dc, const RECT *r, int b, enum role role)
{
	HBRUSH br = theme_brush(role);
	RECT e;

	e = *r;
	e.bottom = e.top + b;
	FillRect(dc, &e, br);
	e = *r;
	e.top = e.bottom - b;
	FillRect(dc, &e, br);
	e = *r;
	e.right = e.left + b;
	FillRect(dc, &e, br);
	e = *r;
	e.left = e.right - b;
	FillRect(dc, &e, br);
}

static void draw_text(HDC dc, const wchar_t *s, RECT *r, enum ctl_font f,
	int dpi, enum role fg, UINT flags)
{
	HFONT old;

	if (!s || !*s || r->right <= r->left)
		return;
	old = SelectObject(dc, ctl_font(f, dpi));
	SetBkMode(dc, TRANSPARENT);
	SetTextColor(dc, theme_color(fg));
	DrawTextW(dc, s, -1, r, flags | DT_NOPREFIX);
	SelectObject(dc, old);
}

/* A line of text in t, vertically centred, then its tag CTL_TAG_GAP after
 * it on the same baseline; the text gives way to the tag.
 */
static void text_and_tag(HDC dc, const RECT *t, int dpi, const wchar_t *text,
	enum role fg, const wchar_t *tag, enum role tag_role)
{
	TEXTMETRICW ui, small;
	int gap = ctl_scale(CTL_TAG_GAP, dpi);
	int tw = text_width(dc, text, FONT_UI, dpi);
	int gw = text_width(dc, tag, FONT_SMALL, dpi);
	int top, room;
	RECT a, g;

	metrics(dc, FONT_UI, dpi, &ui);
	metrics(dc, FONT_SMALL, dpi, &small);
	top = t->top + (t->bottom - t->top - ui.tmHeight) / 2;
	room = t->right - t->left;
	if (gw)
		room = max(0, room - gw - gap);
	a = *t;
	a.top = top;
	a.right = a.left + min(tw, room);
	draw_text(dc, text, &a, FONT_UI, dpi, fg,
		DT_SINGLELINE | DT_END_ELLIPSIS);
	if (gw) {
		g = *t;
		g.left = tw ? a.right + gap : a.left;
		g.top = top + ui.tmAscent - small.tmAscent;
		draw_text(dc, tag, &g, FONT_SMALL, dpi, tag_role,
			DT_SINGLELINE | DT_END_ELLIPSIS);
	}
}

static void paint_button(HDC dc, const RECT *r, int dpi, enum ctl_look look,
	const struct ctl_view *v, unsigned int st)
{
	enum role bg = R_CTL, bd = R_BD, fg = R_FG;
	enum ctl_font font = FONT_UI;
	int b = ctl_border(dpi);
	bool ring = look == LOOK_PRIMARY || (st & CTL_FOCUS);
	RECT t = *r;

	if (look == LOOK_GO || look == LOOK_STOP)
		font = FONT_BOLD;
	if (st & CTL_DISABLED) {
		bg = R_DBG;
		bd = R_DBD;
		fg = R_DIS;
		ring = false;
	} else if (look == LOOK_GO) {
		bg = bd = st & (CTL_HOT | CTL_PRESSED) ? R_GOH : R_GO;
		fg = R_GOFG;
	} else if (look == LOOK_STOP) {
		bg = bd = R_STOP;
		fg = R_STOPFG;
	} else if (st & CTL_PRESSED) {
		bg = R_CTLP;
		bd = R_ACC;
	} else if (st & CTL_HOT) {
		bg = R_CTLH;
		bd = R_ACC;
	}

	fill(dc, r, bg);
	frame(dc, r, b, ring ? R_ACC : bd);
	if (ring) {
		RECT in = *r;

		InflateRect(&in, -b, -b);
		frame(dc, &in, b, R_ACC);
	}
	draw_text(dc, v->text, &t, font, dpi, fg,
		DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

static HPEN make_pen(int width, enum role role)
{
	LOGBRUSH lb = { BS_SOLID, theme_color(role), 0 };

	return ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND |
		PS_JOIN_ROUND, width, &lb, 0, NULL);
}

/* The tick of a checked box. */
static void tick(HDC dc, const RECT *bx, int dpi, enum role role)
{
	int w = bx->right - bx->left;
	POINT p[3] = {
		{ bx->left + w * 3 / 13, bx->top + w * 6 / 13 },
		{ bx->left + w * 5 / 13, bx->top + w * 9 / 13 },
		{ bx->left + w * 10 / 13, bx->top + w * 4 / 13 },
	};
	HPEN pen = make_pen(max(2, ctl_scale(2, dpi)), role);
	HGDIOBJ old = SelectObject(dc, pen);

	Polyline(dc, p, 3);
	SelectObject(dc, old);
	DeleteObject(pen);
}

static void paint_check(HDC dc, const RECT *r, int dpi,
	const struct ctl_view *v, unsigned int st)
{
	bool off = st & CTL_DISABLED, on = st & CTL_CHECKED;
	int b = ctl_border(dpi), box = ctl_scale(CTL_CHECK_BOX, dpi);
	enum role bd, in, fg = off ? R_DIS : R_FG;
	TEXTMETRICW ui, small;
	RECT bx, t;
	int lx, tw;

	metrics(dc, FONT_UI, dpi, &ui);
	metrics(dc, FONT_SMALL, dpi, &small);
	fill(dc, r, v->bg);

	bx.left = r->left;
	bx.top = r->top + (ui.tmHeight - box) / 2;
	bx.right = bx.left + box;
	bx.bottom = bx.top + box;
	if (off) {
		bd = R_DBD;
		in = on ? R_DBD : R_DBG;
	} else if (on) {
		bd = in = R_ACC;
	} else {
		bd = st & (CTL_HOT | CTL_PRESSED) ? R_ACC : R_BD;
		in = R_FLD;
	}
	fill(dc, &bx, in);
	frame(dc, &bx, b, bd);
	if (on)
		tick(dc, &bx, dpi, off ? R_DIS : R_FLD);

	lx = bx.right + ctl_scale(CTL_CHECK_GAP, dpi);
	tw = text_width(dc, v->text, FONT_UI, dpi);
	t = (RECT){ lx, r->top, r->right, r->top + ui.tmHeight };
	draw_text(dc, v->text, &t, FONT_UI, dpi, fg,
		DT_SINGLELINE | DT_END_ELLIPSIS);
	if (st & CTL_FOCUS) {
		RECT f = { lx - 2 * b, r->top, min(lx + tw + 2 * b, r->right),
			r->top + ui.tmHeight };

		frame(dc, &f, b, R_ACC);
	}

	if (v->tag && *v->tag) {
		t.left = v->tag_x ? r->left + v->tag_x :
			lx + tw + ctl_scale(CTL_TAG_GAP, dpi);
		t.top = r->top + ui.tmAscent - small.tmAscent;
		draw_text(dc, v->tag, &t, FONT_SMALL, dpi,
			off ? R_DIS : v->tag_role, DT_SINGLELINE);
	}
	if (v->hint && *v->hint) {
		t = (RECT){ lx, r->top + ui.tmHeight, r->right, r->bottom };
		draw_text(dc, v->hint, &t, FONT_SMALL, dpi,
			off ? R_DIS : R_FG2, DT_WORDBREAK);
	}
}

/* The mode switch's icons, drawn on a 24-unit grid like the mockup's. */
struct grid {
	double	x, y, k;
};

static POINT gp(const struct grid *g, double x, double y)
{
	POINT p = { (LONG)lround(g->x + (x - 12) * g->k),
		(LONG)lround(g->y + (y - 12) * g->k) };

	return p;
}

static void sun(HDC dc, const struct grid *g)
{
	static const double rays[8][4] = {
		{ 12, 2, 12, 4 }, { 12, 20, 12, 22 },
		{ 4.9, 4.9, 6.3, 6.3 }, { 17.7, 17.7, 19.1, 19.1 },
		{ 2, 12, 4, 12 }, { 20, 12, 22, 12 },
		{ 4.9, 19.1, 6.3, 17.7 }, { 17.7, 6.3, 19.1, 4.9 },
	};
	POINT a = gp(g, 8, 8), b = gp(g, 16, 16);
	int i;

	Ellipse(dc, a.x, a.y, b.x + 1, b.y + 1);
	for (i = 0; i < 8; i++) {
		a = gp(g, rays[i][0], rays[i][1]);
		b = gp(g, rays[i][2], rays[i][3]);
		MoveToEx(dc, a.x, a.y, NULL);
		LineTo(dc, b.x, b.y);
	}
}

/* A crescent: the outer circle's long arc, then the inner one's. */
static void moon(HDC dc, const struct grid *g)
{
	POINT s = gp(g, 9.5, 4), e = gp(g, 20, 14.5);
	POINT a = gp(g, 3.6, 3.6), b = gp(g, 20.4, 20.4);
	POINT c = gp(g, 8.85, -0.86), d = gp(g, 24.85, 15.14);

	Arc(dc, a.x, a.y, b.x + 1, b.y + 1, s.x, s.y, e.x, e.y);
	Arc(dc, c.x, c.y, d.x + 1, d.y + 1, s.x, s.y, e.x, e.y);
}

static void paint_mode(HDC dc, const RECT *r, int dpi,
	const struct ctl_view *v, unsigned int st)
{
	enum role bg = v->bg, bd = v->bg, ink = R_FG2;
	int b = ctl_border(dpi);
	struct grid g;
	HPEN pen;
	HGDIOBJ old_pen, old_brush;

	if (st & CTL_DISABLED) {
		ink = R_DIS;
	} else if (st & (CTL_HOT | CTL_PRESSED)) {
		bg = R_CTLH;
		bd = R_BD;
		ink = R_FG;
	}
	fill(dc, r, bg);
	frame(dc, r, b, st & CTL_FOCUS ? R_ACC : bd);

	g.x = (r->left + r->right - 1) / 2.0;
	g.y = (r->top + r->bottom - 1) / 2.0;
	g.k = ctl_scale(13, dpi) / 24.0;
	pen = make_pen(max(1, (int)lround(2.6 * g.k)), ink);
	old_pen = SelectObject(dc, pen);
	old_brush = SelectObject(dc, GetStockObject(NULL_BRUSH));
	/* Dark shows the moon; light, the sun. */
	if (st & CTL_CHECKED)
		moon(dc, &g);
	else
		sun(dc, &g);
	SelectObject(dc, old_brush);
	SelectObject(dc, old_pen);
	DeleteObject(pen);
}

/* The dropdown's ▼, centred in its part on the right. */
static void chevron(HDC dc, const RECT *r, int dpi, enum role role)
{
	int cx = r->right - ctl_scale(DROP_CHEV, dpi) / 2;
	int cy = (r->top + r->bottom) / 2;
	int w = ctl_scale(3, dpi), h = ctl_scale(2, dpi);
	POINT p[3] = { { cx - w, cy - h }, { cx + w, cy - h }, { cx, cy + h } };
	HPEN pen = CreatePen(PS_SOLID, 1, theme_color(role));
	HGDIOBJ old_pen = SelectObject(dc, pen);
	HGDIOBJ old_brush = SelectObject(dc, theme_brush(role));

	Polygon(dc, p, 3);
	SelectObject(dc, old_brush);
	SelectObject(dc, old_pen);
	DeleteObject(pen);
}

static void paint_drop(HDC dc, const RECT *r, int dpi,
	const struct ctl_view *v, unsigned int st)
{
	enum role bg = R_CTL, bd = R_BD, fg = R_FG, ch = R_FG2;
	enum role tag = v->tag_role;
	int b = ctl_border(dpi);
	RECT t;

	if (st & CTL_DISABLED) {
		bg = R_DBG;
		bd = R_DBD;
		fg = ch = tag = R_DIS;
	} else if (st & (CTL_HOT | CTL_PRESSED)) {
		bg = R_CTLH;
		bd = R_ACC;
	}
	fill(dc, r, bg);
	frame(dc, r, b, bd);
	if ((st & CTL_FOCUS) && !(st & CTL_DISABLED)) {
		RECT in = *r;

		frame(dc, r, b, R_ACC);
		InflateRect(&in, -b, -b);
		frame(dc, &in, b, R_ACC);
	}
	chevron(dc, r, dpi, ch);

	t = *r;
	t.left += ctl_scale(DROP_PAD, dpi);
	t.right -= ctl_scale(DROP_CHEV, dpi) + ctl_scale(4, dpi);
	text_and_tag(dc, &t, dpi, v->text, fg, v->tag, tag);
}

static void paint_number(HDC dc, const RECT *r, int dpi, unsigned int st)
{
	bool off = st & CTL_DISABLED;

	fill(dc, r, off ? R_DBG : R_FLD);
	frame(dc, r, ctl_border(dpi), off ? R_DBD :
		st & CTL_FOCUS ? R_ACC : R_BD);
}

static void paint_title(HDC dc, const RECT *r, int dpi,
	const struct ctl_view *v)
{
	int tw = text_width(dc, v->text, FONT_BOLD, dpi);
	int x = r->left + tw + ctl_scale(8, dpi);
	int y = (r->top + r->bottom) / 2;
	RECT t = *r;

	fill(dc, r, v->bg);
	draw_text(dc, v->text, &t, FONT_BOLD, dpi, R_FG,
		DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
	if (x < r->right) {
		RECT l = { x, y, r->right, y + ctl_border(dpi) };

		fill(dc, &l, R_LINE);
	}
}

void ctl_paint(HDC dc, const RECT *r, int dpi, enum ctl_look look,
	const struct ctl_view *v, unsigned int state)
{
	static const struct ctl_view none;
	RECT t;

	if (!v)
		v = &none;
	switch (look) {
	case LOOK_CHECK:
		paint_check(dc, r, dpi, v, state);
		break;
	case LOOK_MODE:
		paint_mode(dc, r, dpi, v, state);
		break;
	case LOOK_DROP:
		paint_drop(dc, r, dpi, v, state);
		break;
	case LOOK_NUMBER:
		paint_number(dc, r, dpi, state);
		break;
	case LOOK_TITLE:
		paint_title(dc, r, dpi, v);
		break;
	case LOOK_LABEL:
		fill(dc, r, v->bg);
		t = *r;
		draw_text(dc, v->text, &t, FONT_UI, dpi,
			state & CTL_DISABLED ? R_DIS : R_FG, DT_WORDBREAK);
		break;
	default:
		paint_button(dc, r, dpi, look, v, state);
		break;
	}
}

void ctl_paint_item(HDC dc, const RECT *r, int dpi, const struct ctl_view *v,
	unsigned int state)
{
	bool off = state & CTL_DISABLED;
	enum role bg = R_PANEL;
	RECT t;

	if (!off && (state & CTL_HOT))
		bg = R_SELH;
	else if (state & CTL_SELECTED)
		bg = R_SEL;
	fill(dc, r, bg);
	t = *r;
	t.left += ctl_scale(DROP_PAD, dpi);
	t.right -= ctl_scale(DROP_PAD, dpi);
	text_and_tag(dc, &t, dpi, v->text, off ? R_DIS : R_FG, v->tag,
		off ? R_DIS : v->tag_role);
}

/* The controls */

static struct info *info_of(HWND c)
{
	return c ? GetPropW(c, INFO_PROP) : NULL;
}

static wchar_t *wdup(const wchar_t *s)
{
	return s && *s ? _wcsdup(s) : NULL;
}

static bool is_button(enum ctl_look look)
{
	return look == LOOK_BUTTON || look == LOOK_PRIMARY ||
		look == LOOK_GO || look == LOOK_STOP || look == LOOK_CHECK ||
		look == LOOK_MODE;
}

/* Focus shows once the keyboard's been used, as in Windows. */
static bool cues(HWND c)
{
	return !(SendMessageW(c, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS);
}

static struct item *item_of(HWND c, int i)
{
	LRESULT d = SendMessageW(c, CB_GETITEMDATA, (WPARAM)i, 0);
	struct item *it = d == CB_ERR ? NULL : (struct item *)d;

	return it && it->magic == ITEM_MAGIC ? it : NULL;
}

static bool item_disabled(HWND c, int i)
{
	struct item *it = item_of(c, i);

	return it && it->disabled;
}

static void free_item(struct item *it)
{
	if (it && it->magic == ITEM_MAGIC) {
		it->magic = 0;
		free(it->tag);
		free(it);
	}
}

static int get_text(HWND c, wchar_t *buf)
{
	buf[0] = L'\0';
	return GetWindowTextW(c, buf, TEXT_MAX);
}

static void paint_drop_window(HWND c, struct info *in, HDC dc)
{
	struct ctl_view v = { .bg = in->bg };
	wchar_t text[TEXT_MAX] = L"";
	int i = (int)SendMessageW(c, CB_GETCURSEL, 0, 0);
	unsigned int st = 0;
	struct item *it;
	RECT r;

	if (i >= 0 && SendMessageW(c, CB_GETLBTEXTLEN, (WPARAM)i, 0) <
			TEXT_MAX) {
		SendMessageW(c, CB_GETLBTEXT, (WPARAM)i, (LPARAM)text);
		it = item_of(c, i);
		if (it) {
			v.tag = it->tag;
			v.tag_role = it->tag_role;
		}
	}
	v.text = text;
	if (!IsWindowEnabled(c))
		st |= CTL_DISABLED;
	if (in->hot || SendMessageW(c, CB_GETDROPPEDSTATE, 0, 0))
		st |= CTL_HOT;
	if (GetFocus() == c && cues(c))
		st |= CTL_FOCUS;
	GetClientRect(c, &r);
	ctl_paint(dc, &r, ctl_dpi(c), LOOK_DROP, &v, st);
}

static void track_leave(HWND c)
{
	TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, c, 0 };

	TrackMouseEvent(&tme);
}

static LRESULT drop_proc(HWND c, struct info *in, UINT msg, WPARAM wp,
	LPARAM lp)
{
	PAINTSTRUCT ps;
	LRESULT res;

	switch (msg) {
	case WM_PAINT:
		BeginPaint(c, &ps);
		paint_drop_window(c, in, ps.hdc);
		EndPaint(c, &ps);
		return 0;
	case WM_PRINTCLIENT:
		paint_drop_window(c, in, (HDC)wp);
		return 0;
	case WM_ERASEBKGND:
		return 1;
	case WM_MOUSEMOVE:
		if (!in->hot) {
			in->hot = true;
			track_leave(c);
			InvalidateRect(c, NULL, FALSE);
		}
		break;
	case WM_MOUSELEAVE:
		in->hot = false;
		InvalidateRect(c, NULL, FALSE);
		break;
	case CB_SETCURSEL:
		res = DefSubclassProc(c, msg, wp, lp);
		in->sel = (int)SendMessageW(c, CB_GETCURSEL, 0, 0);
		InvalidateRect(c, NULL, FALSE);
		return res;
	case WM_SETFOCUS:
	case WM_KILLFOCUS:
	case WM_ENABLE:
	case WM_UPDATEUISTATE:
		res = DefSubclassProc(c, msg, wp, lp);
		InvalidateRect(c, NULL, FALSE);
		return res;
	case WM_DESTROY:
		/* Free the items while their owner still knows them. */
		SendMessageW(c, CB_RESETCONTENT, 0, 0);
		break;
	}
	return DefSubclassProc(c, msg, wp, lp);
}

/* A text box's frame: its border, and room above and below its line of
 * text so the text sits in the middle.
 */
static void number_insets(HWND c, RECT *r)
{
	int b = ctl_border(ctl_dpi(c));
	HFONT f = (HFONT)SendMessageW(c, WM_GETFONT, 0, 0);
	HDC dc = GetDC(c);
	HGDIOBJ old = SelectObject(dc, f ? f : GetStockObject(DEFAULT_GUI_FONT));
	TEXTMETRICW tm;
	int h, top;

	GetTextMetricsW(dc, &tm);
	SelectObject(dc, old);
	ReleaseDC(c, dc);

	InflateRect(r, -b, -b);
	h = r->bottom - r->top;
	if (h > tm.tmHeight) {
		top = (h - tm.tmHeight) / 2;
		r->top += top;
		r->bottom = r->top + tm.tmHeight;
	}
	if (r->bottom < r->top)
		r->bottom = r->top;
	if (r->right < r->left)
		r->right = r->left;
}

static unsigned int number_state(HWND c)
{
	unsigned int st = 0;

	if (!IsWindowEnabled(c))
		st |= CTL_DISABLED;
	if (GetFocus() == c)
		st |= CTL_FOCUS;
	return st;
}

/* The window's and the client's rectangles, in window coordinates. */
static void window_rects(HWND c, RECT *wr, RECT *cr)
{
	RECT w;
	POINT o = { 0, 0 };

	GetWindowRect(c, &w);
	ClientToScreen(c, &o);
	GetClientRect(c, cr);
	OffsetRect(cr, o.x - w.left, o.y - w.top);
	*wr = (RECT){ 0, 0, w.right - w.left, w.bottom - w.top };
}

static void paint_number_frame(HWND c, HDC dc)
{
	RECT wr, cr;
	int saved = SaveDC(dc);

	window_rects(c, &wr, &cr);
	ExcludeClipRect(dc, cr.left, cr.top, cr.right, cr.bottom);
	ctl_paint(dc, &wr, ctl_dpi(c), LOOK_NUMBER, NULL, number_state(c));
	RestoreDC(dc, saved);
}

static LRESULT number_proc(HWND c, UINT msg, WPARAM wp, LPARAM lp)
{
	LRESULT res;
	RECT wr, cr;
	POINT org;
	HDC dc;

	switch (msg) {
	case WM_NCCALCSIZE:
		res = DefSubclassProc(c, msg, wp, lp);
		number_insets(c, wp ? &((NCCALCSIZE_PARAMS *)lp)->rgrc[0] :
			(RECT *)lp);
		return res;
	case WM_NCPAINT:
		dc = GetWindowDC(c);
		paint_number_frame(c, dc);
		ReleaseDC(c, dc);
		return 0;
	case WM_PRINT:
		dc = (HDC)wp;
		if (lp & PRF_NONCLIENT)
			paint_number_frame(c, dc);
		if (lp & PRF_CLIENT) {
			window_rects(c, &wr, &cr);
			SetViewportOrgEx(dc, cr.left, cr.top, &org);
			if (lp & PRF_ERASEBKGND) {
				GetClientRect(c, &cr);
				fill(dc, &cr, IsWindowEnabled(c) ? R_FLD :
					R_DBG);
			}
			SendMessageW(c, WM_PRINTCLIENT, wp,
				lp & ~(PRF_NONCLIENT | PRF_ERASEBKGND));
			SetViewportOrgEx(dc, org.x, org.y, NULL);
		}
		return 0;
	case WM_SETFOCUS:
	case WM_KILLFOCUS:
	case WM_ENABLE:
		res = DefSubclassProc(c, msg, wp, lp);
		RedrawWindow(c, NULL, NULL, RDW_FRAME | RDW_INVALIDATE);
		return res;
	case WM_SETFONT:
		res = DefSubclassProc(c, msg, wp, lp);
		SetWindowPos(c, NULL, 0, 0, 0, 0, SWP_FRAMECHANGED |
			SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
			SWP_NOACTIVATE);
		return res;
	}
	return DefSubclassProc(c, msg, wp, lp);
}

static void paint_static(HWND c, struct info *in, HDC dc)
{
	wchar_t text[TEXT_MAX];
	struct ctl_view v = { .text = text, .bg = in->bg };
	RECT r;

	get_text(c, text);
	GetClientRect(c, &r);
	ctl_paint(dc, &r, ctl_dpi(c), in->look, &v,
		IsWindowEnabled(c) ? 0 : CTL_DISABLED);
}

static LRESULT title_proc(HWND c, struct info *in, UINT msg, WPARAM wp,
	LPARAM lp)
{
	PAINTSTRUCT ps;
	LRESULT res;

	switch (msg) {
	case WM_PAINT:
		BeginPaint(c, &ps);
		paint_static(c, in, ps.hdc);
		EndPaint(c, &ps);
		return 0;
	case WM_PRINTCLIENT:
		paint_static(c, in, (HDC)wp);
		return 0;
	case WM_ERASEBKGND:
		return 1;
	case WM_SETTEXT:
		res = DefSubclassProc(c, msg, wp, lp);
		InvalidateRect(c, NULL, FALSE);
		return res;
	}
	return DefSubclassProc(c, msg, wp, lp);
}

static LRESULT CALLBACK subclass_proc(HWND c, UINT msg, WPARAM wp,
	LPARAM lp, UINT_PTR id, DWORD_PTR ref)
{
	struct info *in = info_of(c);
	LRESULT res;

	(void)ref;
	if (!in)
		return DefSubclassProc(c, msg, wp, lp);
	if (msg == WM_NCDESTROY) {
		res = DefSubclassProc(c, msg, wp, lp);
		RemoveWindowSubclass(c, subclass_proc, id);
		RemovePropW(c, INFO_PROP);
		free(in->tag);
		free(in->hint);
		free(in);
		return res;
	}
	switch (in->look) {
	case LOOK_DROP:
		return drop_proc(c, in, msg, wp, lp);
	case LOOK_NUMBER:
		return number_proc(c, msg, wp, lp);
	case LOOK_TITLE:
		return title_proc(c, in, msg, wp, lp);
	default:
		return DefSubclassProc(c, msg, wp, lp);
	}
}

static void init_controls(void)
{
	static bool done;
	INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_STANDARD_CLASSES };

	if (!done) {
		InitCommonControlsEx(&icc);
		done = true;
	}
}

/* A closed dropdown is as tall as its selection field plus a frame the
 * control decides: measure the frame, then size the field around it.
 */
static void size_drop(HWND c, int dpi)
{
	int field = (int)SendMessageW(c, CB_GETITEMHEIGHT, (WPARAM)-1, 0);
	RECT wr;

	GetWindowRect(c, &wr);
	field += ctl_scale(CTL_DROP_H, dpi) - (wr.bottom - wr.top);
	if (field > 0)
		SendMessageW(c, CB_SETITEMHEIGHT, (WPARAM)-1, field);
	SendMessageW(c, CB_SETITEMHEIGHT, 0, ctl_scale(ITEM_H, dpi));
}

HWND ctl_create(HWND parent, int id, enum ctl_look look, const wchar_t *text)
{
	const wchar_t *cls = WC_BUTTONW;
	DWORD style = WS_CHILD | WS_VISIBLE | WS_TABSTOP;
	int dpi = ctl_dpi(parent);
	struct info *in;
	HWND c;

	init_controls();
	switch (look) {
	case LOOK_CHECK:
		style |= BS_AUTOCHECKBOX;
		break;
	case LOOK_MODE:
		style |= BS_AUTOCHECKBOX | BS_PUSHLIKE;
		break;
	case LOOK_DROP:
		cls = WC_COMBOBOXW;
		style |= CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED |
			CBS_HASSTRINGS | WS_VSCROLL;
		break;
	case LOOK_NUMBER:
		cls = WC_EDITW;
		style |= ES_AUTOHSCROLL;
		break;
	case LOOK_TITLE:
	case LOOK_LABEL:
		cls = WC_STATICW;
		style = WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX;
		break;
	default:
		look = is_button(look) ? look : LOOK_BUTTON;
		style |= BS_PUSHBUTTON;
		break;
	}

	in = calloc(1, sizeof(*in));
	if (!in)
		return NULL;
	in->look = look;
	in->bg = R_BG;
	in->fg = R_FG;
	in->tag_role = R_FG2;
	in->sel = -1;
	in->font = -1;

	c = CreateWindowExW(0, cls, text ? text : L"", style, 0, 0, 0, 0,
		parent, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
	if (!c) {
		free(in);
		return NULL;
	}
	SetPropW(c, INFO_PROP, in);
	SetWindowSubclass(c, subclass_proc, 0, 0);
	SendMessageW(c, WM_SETFONT, (WPARAM)ctl_font(look == LOOK_TITLE ?
		FONT_BOLD : FONT_UI, dpi), FALSE);

	if (look == LOOK_NUMBER) {
		SendMessageW(c, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
			MAKELPARAM(ctl_scale(3, dpi), ctl_scale(3, dpi)));
	} else if (look == LOOK_DROP) {
		size_drop(c, dpi);
	}
	return c;
}

static void redraw(HWND c)
{
	InvalidateRect(c, NULL, TRUE);
}

static enum ctl_font font_of(const struct info *in)
{
	if (in->font >= 0)
		return (enum ctl_font)in->font;
	return in->look == LOOK_TITLE ? FONT_BOLD : FONT_UI;
}

void ctl_set_font(HWND c, enum ctl_font f)
{
	struct info *in = info_of(c);

	if (!in || (unsigned int)f >= FONT_COUNT)
		return;
	in->font = (int)f;
	SendMessageW(c, WM_SETFONT, (WPARAM)ctl_font(f, ctl_dpi(c)), TRUE);
}

static BOOL CALLBACK refont(HWND c, LPARAM lp)
{
	struct info *in = info_of(c);
	int dpi;

	(void)lp;
	if (!in)
		return TRUE;
	dpi = ctl_dpi(c);
	SendMessageW(c, WM_SETFONT, (WPARAM)ctl_font(font_of(in), dpi), TRUE);
	if (in->look == LOOK_NUMBER)
		SendMessageW(c, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
			MAKELPARAM(ctl_scale(3, dpi), ctl_scale(3, dpi)));
	else if (in->look == LOOK_DROP)
		size_drop(c, dpi);
	return TRUE;
}

void ctl_update_dpi(HWND parent)
{
	EnumChildWindows(parent, refont, 0);
}

void ctl_set_look(HWND c, enum ctl_look look)
{
	struct info *in = info_of(c);

	if (in && is_button(in->look) && is_button(look)) {
		in->look = look;
		redraw(c);
	}
}

void ctl_set_bg(HWND c, enum role bg)
{
	struct info *in = info_of(c);

	if (in && (unsigned int)bg < R_COUNT) {
		in->bg = bg;
		redraw(c);
	}
}

void ctl_set_fg(HWND c, enum role fg)
{
	struct info *in = info_of(c);

	if (in && (unsigned int)fg < R_COUNT) {
		in->fg = fg;
		redraw(c);
	}
}

void ctl_set_tag(HWND c, const wchar_t *tag, enum role role, int tag_x)
{
	struct info *in = info_of(c);

	if (!in)
		return;
	free(in->tag);
	in->tag = wdup(tag);
	in->tag_role = (unsigned int)role < R_COUNT ? role : R_FG2;
	in->tag_x = tag_x;
	redraw(c);
}

void ctl_set_hint(HWND c, const wchar_t *hint)
{
	struct info *in = info_of(c);

	if (!in)
		return;
	free(in->hint);
	in->hint = wdup(hint);
	redraw(c);
}

int ctl_drop_add(HWND c, const wchar_t *text, const wchar_t *tag,
	enum role tag_role, bool disabled)
{
	struct item *it = calloc(1, sizeof(*it));
	int i;

	if (!it)
		return -1;
	it->magic = ITEM_MAGIC;
	it->tag = wdup(tag);
	it->tag_role = (unsigned int)tag_role < R_COUNT ? tag_role : R_FG2;
	it->disabled = disabled;
	i = (int)SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)(text ? text : L""));
	if (i < 0) {
		free_item(it);
		return -1;
	}
	SendMessageW(c, CB_SETITEMDATA, (WPARAM)i, (LPARAM)it);
	return i;
}

void ctl_drop_clear(HWND c)
{
	struct info *in = info_of(c);

	SendMessageW(c, CB_RESETCONTENT, 0, 0);
	if (in)
		in->sel = -1;
	redraw(c);
}

const wchar_t *ctl_drop_item(HWND c, int i, enum role *role, bool *disabled)
{
	struct item *it = i >= 0 ? item_of(c, i) : NULL;

	if (role)
		*role = it ? it->tag_role : R_FG2;
	if (disabled)
		*disabled = it && it->disabled;
	return it ? it->tag : NULL;
}

/* The user moved onto a disabled item: go on past it the same way, or stay
 * where they were.
 */
static void skip_disabled(HWND c, struct info *in)
{
	int n = (int)SendMessageW(c, CB_GETCOUNT, 0, 0);
	int i = (int)SendMessageW(c, CB_GETCURSEL, 0, 0);
	int dir, j;

	if (i < 0 || !item_disabled(c, i)) {
		in->sel = i;
		return;
	}
	dir = i >= in->sel ? 1 : -1;
	for (j = i + dir; j >= 0 && j < n && item_disabled(c, j); j += dir)
		;
	if (j < 0 || j >= n)
		j = in->sel;
	SendMessageW(c, CB_SETCURSEL, (WPARAM)j, 0);
}

static LRESULT button_draw(NMCUSTOMDRAW *cd, struct info *in)
{
	HWND c = cd->hdr.hwndFrom;
	wchar_t text[TEXT_MAX];
	struct ctl_view v;
	unsigned int st = 0;

	if (cd->dwDrawStage != CDDS_PREPAINT)
		return CDRF_DODEFAULT;
	if (cd->uItemState & CDIS_HOT)
		st |= CTL_HOT;
	if (cd->uItemState & CDIS_SELECTED)
		st |= CTL_PRESSED;
	if (cd->uItemState & CDIS_DISABLED)
		st |= CTL_DISABLED;
	if ((cd->uItemState & CDIS_FOCUS) && cues(c))
		st |= CTL_FOCUS;
	if ((in->look == LOOK_CHECK || in->look == LOOK_MODE) &&
			SendMessageW(c, BM_GETCHECK, 0, 0) == BST_CHECKED)
		st |= CTL_CHECKED;
	get_text(c, text);
	v = (struct ctl_view){ text, in->tag, in->tag_role, in->tag_x,
		in->hint, in->bg };
	ctl_paint(cd->hdc, &cd->rc, ctl_dpi(c), in->look, &v, st);
	return CDRF_SKIPDEFAULT;
}

static void draw_drop_item(DRAWITEMSTRUCT *d, struct info *in)
{
	struct ctl_view v = { .bg = R_PANEL };
	wchar_t text[TEXT_MAX] = L"";
	unsigned int st = 0;
	struct item *it;

	/* The closed box, which the control draws now and then itself. */
	if (d->itemState & ODS_COMBOBOXEDIT) {
		paint_drop_window(d->hwndItem, in, d->hDC);
		return;
	}
	if ((int)d->itemID < 0) {
		fill(d->hDC, &d->rcItem, R_PANEL);
		return;
	}
	if (SendMessageW(d->hwndItem, CB_GETLBTEXTLEN, d->itemID, 0) <
			TEXT_MAX)
		SendMessageW(d->hwndItem, CB_GETLBTEXT, d->itemID,
			(LPARAM)text);
	v.text = text;
	it = item_of(d->hwndItem, (int)d->itemID);
	if (it) {
		v.tag = it->tag;
		v.tag_role = it->tag_role;
		if (it->disabled)
			st |= CTL_DISABLED;
	}
	if (d->itemState & ODS_SELECTED)
		st |= CTL_HOT;
	if ((int)d->itemID == in->sel)
		st |= CTL_SELECTED;
	ctl_paint_item(d->hDC, &d->rcItem, ctl_dpi(d->hwndItem), &v, st);
}

static bool colours(HDC dc, enum role fg, enum role bg, LRESULT *res)
{
	SetTextColor(dc, theme_color(fg));
	SetBkColor(dc, theme_color(bg));
	*res = (LRESULT)theme_brush(bg);
	return true;
}

bool ctl_parent_proc(HWND parent, UINT msg, WPARAM wp, LPARAM lp,
	LRESULT *res)
{
	struct info *in;
	NMHDR *h;
	DRAWITEMSTRUCT *d;
	MEASUREITEMSTRUCT *m;
	DELETEITEMSTRUCT *del;

	switch (msg) {
	case WM_NOTIFY:
		h = (NMHDR *)lp;
		if (h->code != NM_CUSTOMDRAW)
			return false;
		in = info_of(h->hwndFrom);
		if (!in || !is_button(in->look))
			return false;
		*res = button_draw((NMCUSTOMDRAW *)lp, in);
		return true;

	case WM_CTLCOLOREDIT:
		if (!info_of((HWND)lp))
			return false;
		return colours((HDC)wp, R_FG, R_FLD, res);

	case WM_CTLCOLORSTATIC:
		/* Labels, titles, and text boxes that are disabled. */
		in = info_of((HWND)lp);
		if (!in)
			return false;
		if (in->look == LOOK_NUMBER)
			return colours((HDC)wp, R_DIS, R_DBG, res);
		return colours((HDC)wp, IsWindowEnabled((HWND)lp) ? in->fg :
			R_DIS, in->bg, res);

	case WM_CTLCOLORBTN:
		in = info_of((HWND)lp);
		if (!in)
			return false;
		return colours((HDC)wp, R_FG, in->bg, res);

	case WM_CTLCOLORLISTBOX:
		/* An open dropdown's list. */
		return colours((HDC)wp, R_FG, R_PANEL, res);

	case WM_DRAWITEM:
		d = (DRAWITEMSTRUCT *)lp;
		if (d->CtlType != ODT_COMBOBOX)
			return false;
		in = info_of(d->hwndItem);
		if (!in)
			return false;
		draw_drop_item(d, in);
		*res = TRUE;
		return true;

	case WM_MEASUREITEM:
		m = (MEASUREITEMSTRUCT *)lp;
		if (m->CtlType != ODT_COMBOBOX)
			return false;
		if (m->itemID != (UINT)-1)
			m->itemHeight = ctl_scale(ITEM_H, ctl_dpi(parent));
		*res = TRUE;
		return true;

	case WM_DELETEITEM:
		del = (DELETEITEMSTRUCT *)lp;
		if (del->CtlType != ODT_COMBOBOX)
			return false;
		free_item((struct item *)del->itemData);
		*res = TRUE;
		return true;

	case WM_COMMAND:
		/* The app sees the change too, once it's been corrected. */
		if (HIWORD(wp) == CBN_SELCHANGE) {
			in = info_of((HWND)lp);
			if (in && in->look == LOOK_DROP)
				skip_disabled((HWND)lp, in);
		}
		return false;
	}
	return false;
}
