/* GitHub Dark and GitHub Light: the only colours the app draws with. */

#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <wchar.h>

#include "theme.h"

/* 0xrrggbb, as A§Theme writes it, to a COLORREF; SET marks the entry as
 * written, so a role left out shows up as CLR_INVALID.
 */
#define SET		0x01000000u
#define HEX(x)		(SET | ((x) >> 16 & 0xffu) | ((x) & 0xff00u) | \
			((x) & 0xffu) << 16)

static const COLORREF table[THEME_COUNT][R_COUNT] = {
	[THEME_DARK] = {
		[R_BG]		= HEX(0x1f2428),
		[R_TB]		= HEX(0x1b1f23),
		[R_PANEL]	= HEX(0x24292e),
		[R_CTL]		= HEX(0x2f363d),
		[R_CTLH]	= HEX(0x3a424b),
		[R_CTLP]	= HEX(0x0e3a6e),
		[R_FLD]		= HEX(0x1f2428),
		[R_CMD]		= HEX(0x1f2428),
		[R_BD]		= HEX(0x444d56),
		[R_LINE]	= HEX(0x353b42),
		[R_FG]		= HEX(0xe1e4e8),
		[R_FG2]		= HEX(0x959da5),
		[R_DIS]		= HEX(0x6a737d),
		[R_DBG]		= HEX(0x2a2f35),
		[R_DBD]		= HEX(0x353b42),
		[R_ACC]		= HEX(0x2188ff),
		[R_GO]		= HEX(0x238636),
		[R_GOH]		= HEX(0x2ea043),
		[R_GOFG]	= HEX(0xffffff),
		[R_STOP]	= HEX(0xb62324),
		[R_STOPFG]	= HEX(0xffffff),
		[R_SEL]		= HEX(0x044289),
		[R_SELH]	= HEX(0x0366d6),
		[R_OKBG]	= HEX(0x22362b),
		[R_OKFG]	= HEX(0x85e89d),
		[R_BADBG]	= HEX(0x3a262b),
		[R_BADFG]	= HEX(0xfdaeb7),
		[R_GOOD]	= HEX(0x85e89d),
		[R_BAD]		= HEX(0xf97583),
		[R_WARN]	= HEX(0xffab70),
		[R_KTOOL]	= HEX(0xb392f0),
		[R_KFLAG]	= HEX(0xf97583),
		[R_KVAL]	= HEX(0x79b8ff),
		[R_KDEV]	= HEX(0x9ecbff),
		[R_KNOTE]	= HEX(0x6a737d),
		[R_KHEAD]	= HEX(0xffffff),
		[R_KSECT]	= HEX(0x79b8ff),
		[R_KDIM]	= HEX(0x6a737d),
		[R_KLABEL]	= HEX(0x959da5),
		[R_KPCT]	= HEX(0x79b8ff),
		[R_SW]		= HEX(0x2188ff),
		[R_SR]		= HEX(0xe36209),
	},
	[THEME_LIGHT] = {
		[R_BG]		= HEX(0xf6f8fa),
		[R_TB]		= HEX(0xffffff),
		[R_PANEL]	= HEX(0xffffff),
		[R_CTL]		= HEX(0xf6f8fa),
		[R_CTLH]	= HEX(0xeaeef2),
		[R_CTLP]	= HEX(0xddf4ff),
		[R_FLD]		= HEX(0xffffff),
		[R_CMD]		= HEX(0xf6f8fa),
		[R_BD]		= HEX(0xd0d7de),
		[R_LINE]	= HEX(0xd8dee4),
		[R_FG]		= HEX(0x1f2328),
		[R_FG2]		= HEX(0x656d76),
		[R_DIS]		= HEX(0x8c959f),
		[R_DBG]		= HEX(0xeaeef2),
		[R_DBD]		= HEX(0xd8dee4),
		[R_ACC]		= HEX(0x0969da),
		[R_GO]		= HEX(0x1f883d),
		[R_GOH]		= HEX(0x1a7f37),
		[R_GOFG]	= HEX(0xffffff),
		[R_STOP]	= HEX(0xcf222e),
		[R_STOPFG]	= HEX(0xffffff),
		[R_SEL]		= HEX(0xddf4ff),
		[R_SELH]	= HEX(0xb6e3ff),
		[R_OKBG]	= HEX(0xdafbe1),
		[R_OKFG]	= HEX(0x116329),
		[R_BADBG]	= HEX(0xffebe9),
		[R_BADFG]	= HEX(0xa40e26),
		[R_GOOD]	= HEX(0x1a7f37),
		[R_BAD]		= HEX(0xcf222e),
		[R_WARN]	= HEX(0x9a6700),
		[R_KTOOL]	= HEX(0x8250df),
		[R_KFLAG]	= HEX(0xcf222e),
		[R_KVAL]	= HEX(0x0550ae),
		[R_KDEV]	= HEX(0x0a3069),
		[R_KNOTE]	= HEX(0x6e7781),
		[R_KHEAD]	= HEX(0x1f2328),
		[R_KSECT]	= HEX(0x0969da),
		[R_KDIM]	= HEX(0x6e7781),
		[R_KLABEL]	= HEX(0x656d76),
		[R_KPCT]	= HEX(0x0550ae),
		[R_SW]		= HEX(0x0969da),
		[R_SR]		= HEX(0xbc4c00),
	},
};

static enum theme current = THEME_DARK;
static HBRUSH brushes[R_COUNT];

COLORREF theme_color_of(enum theme t, enum role r)
{
	COLORREF c;

	if ((unsigned int)t >= THEME_COUNT || (unsigned int)r >= R_COUNT)
		return CLR_INVALID;
	c = table[t][r];
	return c & SET ? c & ~SET : CLR_INVALID;
}

COLORREF theme_color(enum role r)
{
	return theme_color_of(current, r);
}

COLORREF theme_blend(enum role a, enum role b, int pct)
{
	COLORREF c1 = theme_color(a), c2 = theme_color(b);

	return RGB((GetRValue(c1) * pct + GetRValue(c2) * (100 - pct)) / 100,
		(GetGValue(c1) * pct + GetGValue(c2) * (100 - pct)) / 100,
		(GetBValue(c1) * pct + GetBValue(c2) * (100 - pct)) / 100);
}

HBRUSH theme_brush(enum role r)
{
	if ((unsigned int)r >= R_COUNT)
		return NULL;
	if (!brushes[r])
		brushes[r] = CreateSolidBrush(theme_color(r));
	return brushes[r];
}

static void free_brushes(void)
{
	int r;

	for (r = 0; r < R_COUNT; r++)
		if (brushes[r]) {
			DeleteObject(brushes[r]);
			brushes[r] = NULL;
		}
}

enum theme theme_current(void)
{
	return current;
}

/* The undocumented "DarkMode_Explorer" theme gives standard controls dark
 * scroll bars; a dropdown's list is a window of its own.
 */
static BOOL CALLBACK set_scroll_bars(HWND w, LPARAM dark)
{
	const wchar_t *name = dark ? L"DarkMode_Explorer" : L"Explorer";
	wchar_t cls[32];
	COMBOBOXINFO ci;

	SetWindowTheme(w, name, NULL);
	if (GetClassNameW(w, cls, 32) && !_wcsicmp(cls, L"ComboBox")) {
		ci.cbSize = sizeof(ci);
		if (GetComboBoxInfo(w, &ci) && ci.hwndList)
			SetWindowTheme(ci.hwndList, name, NULL);
	}
	return TRUE;
}

/* DWMWA_USE_IMMERSIVE_DARK_MODE is 20, and 19 before Windows 10 20H1;
 * the title bar's colours are Windows 11's alone.
 */
#define DARK_MODE_ATTR		20
#define DARK_MODE_ATTR_OLD	19
#define BORDER_COLOR_ATTR	34
#define CAPTION_COLOR_ATTR	35
#define TEXT_COLOR_ATTR		36

static void set_title_bar(HWND top)
{
	BOOL dark = current == THEME_DARK;
	COLORREF tb = theme_color(R_TB), fg = theme_color(R_FG);

	if (FAILED(DwmSetWindowAttribute(top, DARK_MODE_ATTR, &dark,
			sizeof(dark))))
		DwmSetWindowAttribute(top, DARK_MODE_ATTR_OLD, &dark,
			sizeof(dark));
	DwmSetWindowAttribute(top, CAPTION_COLOR_ATTR, &tb, sizeof(tb));
	DwmSetWindowAttribute(top, BORDER_COLOR_ATTR, &tb, sizeof(tb));
	DwmSetWindowAttribute(top, TEXT_COLOR_ATTR, &fg, sizeof(fg));
}

void theme_set(enum theme t, HWND top)
{
	if ((unsigned int)t >= THEME_COUNT)
		t = THEME_DARK;
	if (t != current) {
		current = t;
		free_brushes();
	}
	if (!top)
		return;

	set_title_bar(top);
	EnumChildWindows(top, set_scroll_bars, current == THEME_DARK);
	/* Windows 10 repaints the title bar only when the window's
	 * activation changes: change it there and back.
	 */
	if (IsWindowVisible(top)) {
		BOOL active = GetActiveWindow() == top;

		SendMessageW(top, WM_NCACTIVATE, !active, 0);
		SendMessageW(top, WM_NCACTIVATE, active, 0);
	}
	RedrawWindow(top, NULL, NULL, RDW_INVALIDATE | RDW_ERASE |
		RDW_FRAME | RDW_ALLCHILDREN);
}

enum theme theme_from_windows(void)
{
	DWORD v = 0, n = sizeof(v);

	if (RegGetValueW(HKEY_CURRENT_USER,
			L"Software\\Microsoft\\Windows\\CurrentVersion\\"
			L"Themes\\Personalize", L"AppsUseLightTheme",
			RRF_RT_REG_DWORD, NULL, &v, &n) == ERROR_SUCCESS && v)
		return THEME_LIGHT;
	return THEME_DARK;
}

enum theme theme_at_start(bool settings_loaded, enum theme saved)
{
	if (!settings_loaded || (unsigned int)saved >= THEME_COUNT)
		return theme_from_windows();
	return saved;
}
