/* Output: the tools' log, coloured (A§Output). */

#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS

#include <windows.h>
#include <richedit.h>
#include <shobjidl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>

#include "logcolor.h"
#include "output.h"
#include "theme.h"

/* The log holds this many characters. */
#define LOG_LIMIT	(64 * 1024 * 1024)
/* A line has at most this many colours; the rest are the last one's. */
#define SPANS		64
/* Consolas 8 pt in half points; the hint is Segoe UI 9 pt in twips. */
#define LOG_HALF_PT	16
#define HINT_TWIPS	180

static const wchar_t hint[] = L"The tools’ output shows here and stays "
	L"after each run, until you clear it.";

/* Each log colour's theme role. */
static const enum role roles[LR_COUNT] = {
	[LR_PLAIN] = R_FG, [LR_HEAD] = R_KHEAD, [LR_SECT] = R_KSECT,
	[LR_DIM] = R_KDIM, [LR_WARN] = R_WARN, [LR_GOOD] = R_GOOD,
	[LR_BAD] = R_BAD, [LR_LABEL] = R_KLABEL, [LR_PCT] = R_KPCT,
};

/* The log's text, its lines split by '\n', with no '\n' at the end. */
static struct {
	HWND	hwnd;
	char	*text;
	size_t	len, cap;
} O;

/* Growing text */

struct buf {
	char	*p;
	size_t	len, cap;
	bool	bad;
};

static void put(struct buf *b, const char *s, size_t len)
{
	char *p;
	size_t cap;

	if (b->bad)
		return;
	if (b->len + len + 1 > b->cap) {
		cap = b->cap ? b->cap : 4096;
		while (b->len + len + 1 > cap)
			cap *= 2;
		p = realloc(b->p, cap);
		if (!p) {
			b->bad = true;
			return;
		}
		b->p = p;
		b->cap = cap;
	}
	memcpy(b->p + b->len, s, len);
	b->len += len;
	b->p[b->len] = '\0';
}

static void puts_(struct buf *b, const char *s)
{
	put(b, s, strlen(s));
}

/* RTF */

/* A line's bytes from..to as RTF text. */
static void rtf_text(struct buf *b, const char *s, size_t len)
{
	wchar_t *w;
	char esc[16];
	int n, i;

	n = MultiByteToWideChar(CP_UTF8, 0, s, (int)len, NULL, 0);
	w = n > 0 ? malloc((size_t)n * sizeof(*w)) : NULL;
	if (!w)
		return;
	MultiByteToWideChar(CP_UTF8, 0, s, (int)len, w, n);
	for (i = 0; i < n; i++) {
		wchar_t c = w[i];

		if (c == L'\\' || c == L'{' || c == L'}') {
			esc[0] = '\\';
			esc[1] = (char)c;
			put(b, esc, 2);
		} else if (c == L'\t') {
			puts_(b, "\\tab ");
		} else if (c < 0x20) {
			/* Backspaces and other controls: not shown. */
		} else if (c < 0x80) {
			esc[0] = (char)c;
			put(b, esc, 1);
		} else {
			snprintf(esc, sizeof(esc), "\\u%d?", (int)(short)c);
			puts_(b, esc);
		}
	}
	free(w);
}

/* One line, coloured. */
static void rtf_line(struct buf *b, const char *line)
{
	struct log_span sp[SPANS];
	char ctl[32];
	size_t i, n = log_classify(line, sp, SPANS);

	for (i = 0; i < n; i++) {
		snprintf(ctl, sizeof(ctl), "\\cf%d\\b%s ", (int)sp[i].role + 1,
			sp[i].bold ? "" : "0");
		puts_(b, ctl);
		rtf_text(b, line + sp[i].start, sp[i].len);
	}
}

/* Lines as an RTF document, each after a line break when after is set. */
static void rtf_lines(struct buf *b, const char *text, size_t len,
	bool after)
{
	char color[64];
	const char *line = text, *end = text + len, *nl;
	char *copy;
	int r;

	puts_(b, "{\\rtf1\\ansi\\deff0\\uc1{\\fonttbl{\\f0\\fmodern "
		"Consolas;}}{\\colortbl;");
	for (r = 0; r < LR_COUNT; r++) {
		COLORREF c = theme_color(roles[r]);

		snprintf(color, sizeof(color), "\\red%d\\green%d\\blue%d;",
			GetRValue(c), GetGValue(c), GetBValue(c));
		puts_(b, color);
	}
	snprintf(color, sizeof(color), "}\\f0\\fs%d ", LOG_HALF_PT);
	puts_(b, color);
	while (line <= end) {
		nl = memchr(line, '\n', (size_t)(end - line));
		if (!nl)
			nl = end;
		if (after)
			puts_(b, "\\par ");
		after = true;
		copy = malloc((size_t)(nl - line) + 1);
		if (copy) {
			memcpy(copy, line, (size_t)(nl - line));
			copy[nl - line] = '\0';
			rtf_line(b, copy);
			free(copy);
		}
		line = nl + 1;
	}
	puts_(b, "}");
}

struct stream {
	const char	*p;
	size_t		left;
};

static DWORD CALLBACK stream_out(DWORD_PTR cookie, LPBYTE to, LONG cb,
	LONG *done)
{
	struct stream *s = (struct stream *)cookie;
	size_t n = s->left < (size_t)cb ? s->left : (size_t)cb;

	memcpy(to, s->p, n);
	s->p += n;
	s->left -= n;
	*done = (LONG)n;
	return 0;
}

/* RTF over the selection, or over everything. */
static void stream_in(const struct buf *b, bool selection)
{
	struct stream s = { b->p, b->len };
	EDITSTREAM es = { (DWORD_PTR)&s, 0, stream_out };

	SendMessageW(O.hwnd, EM_STREAMIN, SF_RTF |
		(selection ? SFF_SELECTION : 0), (LPARAM)&es);
}

/* The control */

/* The background, and the text typed or set from now on. */
static void base_format(bool empty)
{
	CHARFORMAT2W cf;

	memset(&cf, 0, sizeof(cf));
	cf.cbSize = sizeof(cf);
	cf.dwMask = CFM_COLOR | CFM_FACE | CFM_SIZE | CFM_BOLD;
	cf.crTextColor = theme_color(empty ? R_FG2 : R_FG);
	cf.yHeight = empty ? HINT_TWIPS : LOG_HALF_PT * 10;
	wcscpy(cf.szFaceName, empty ? L"Segoe UI" : L"Consolas");
	SendMessageW(O.hwnd, EM_SETBKGNDCOLOR, 0, (LPARAM)theme_color(R_FLD));
	SendMessageW(O.hwnd, EM_SETCHARFORMAT, SCF_ALL, (LPARAM)&cf);
	SendMessageW(O.hwnd, EM_SETCHARFORMAT, SCF_DEFAULT, (LPARAM)&cf);
	/* The hint wraps; a log line is one line. */
	SendMessageW(O.hwnd, EM_SETTARGETDEVICE, 0, empty ? 0 : 1);
}

/* The whole log again, or the hint. */
static void fill(void)
{
	struct buf b = { 0 };

	base_format(!O.len);
	if (!O.len) {
		SetWindowTextW(O.hwnd, hint);
	} else {
		rtf_lines(&b, O.text, O.len, false);
		if (!b.bad)
			stream_in(&b, false);
		free(b.p);
	}
	SendMessageW(O.hwnd, WM_VSCROLL, SB_BOTTOM, 0);
}

HWND output_create(HWND parent, int id)
{
	LoadLibraryW(L"Msftedit.dll");
	O.hwnd = CreateWindowExW(0, MSFTEDIT_CLASS, L"", WS_CHILD |
		WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | WS_HSCROLL |
		ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | ES_AUTOHSCROLL |
		ES_NOHIDESEL, 0, 0, 0, 0, parent, (HMENU)(INT_PTR)id,
		GetModuleHandleW(NULL), NULL);
	if (!O.hwnd)
		return NULL;
	SendMessageW(O.hwnd, EM_SETTEXTMODE, TM_RICHTEXT, 0);
	SendMessageW(O.hwnd, EM_EXLIMITTEXT, 0, LOG_LIMIT);
	SendMessageW(O.hwnd, EM_SETEVENTMASK, 0, 0);
	fill();
	return O.hwnd;
}

void output_append(const char *text)
{
	struct buf b = { 0 }, keep = { O.text, O.len, O.cap, false };
	bool was_empty = !O.len;
	CHARRANGE sel, end;
	LONG last;

	if (!O.hwnd || !text)
		return;
	/* The text kept, for colouring again, copying and saving. */
	if (!was_empty)
		put(&keep, "\n", 1);
	puts_(&keep, text);
	/* Grown or not, the text is where keep says. */
	O.text = keep.p;
	O.cap = keep.cap;
	if (keep.bad)
		return;
	O.len = keep.len;
	if (was_empty) {
		fill();
		return;
	}

	rtf_lines(&b, text, strlen(text), true);
	if (b.bad) {
		free(b.p);
		return;
	}
	SendMessageW(O.hwnd, EM_EXGETSEL, 0, (LPARAM)&sel);
	last = GetWindowTextLengthW(O.hwnd);
	end = (CHARRANGE){ last, last };
	SendMessageW(O.hwnd, EM_EXSETSEL, 0, (LPARAM)&end);
	stream_in(&b, true);
	free(b.p);
	/* A selection stays; a caret at the end moves with it. */
	if (sel.cpMin != sel.cpMax || sel.cpMin < last)
		SendMessageW(O.hwnd, EM_EXSETSEL, 0, (LPARAM)&sel);
	SendMessageW(O.hwnd, WM_VSCROLL, SB_BOTTOM, 0);
}

void output_header(enum action a, const struct drive *d)
{
	wchar_t w[200], where[40] = L"";
	char line[600];
	time_t now = time(NULL);
	struct tm tm;

	if (d && d->letters[0])
		swprintf(where, 40, L" · Disk %d (%lc:)", d->disk,
			(wint_t)d->letters[0]);
	else if (d)
		swprintf(where, 40, L" · Disk %d", d->disk);
	localtime_s(&tm, &now);
	swprintf(w, 200, L"──── %ls%ls · %02d:%02d "
		L"────", action_name(a), where, tm.tm_hour,
		tm.tm_min);
	if (WideCharToMultiByte(CP_UTF8, 0, w, -1, line, sizeof(line), NULL,
			NULL))
		output_append(line);
}

void output_recolor(void)
{
	if (O.hwnd)
		fill();
}

bool output_empty(void)
{
	return !O.len;
}

void output_clear(void)
{
	free(O.text);
	O.text = NULL;
	O.len = O.cap = 0;
	if (O.hwnd)
		fill();
}

/* The log with Windows line breaks, and one at the end. */
static char *crlf_text(size_t *len)
{
	struct buf b = { 0 };
	const char *p = O.text, *end = O.text + O.len, *nl;

	while (p < end) {
		nl = memchr(p, '\n', (size_t)(end - p));
		if (!nl)
			nl = end;
		put(&b, p, (size_t)(nl - p));
		put(&b, "\r\n", 2);
		p = nl + 1;
	}
	if (b.bad) {
		free(b.p);
		return NULL;
	}
	*len = b.len;
	return b.p;
}

bool output_copy(HWND owner)
{
	size_t len = 0;
	char *text = crlf_text(&len);
	HGLOBAL mem = NULL;
	wchar_t *w;
	int n;
	bool ok = false;

	if (!text)
		return false;
	n = MultiByteToWideChar(CP_UTF8, 0, text, (int)len, NULL, 0);
	mem = GlobalAlloc(GMEM_MOVEABLE, ((size_t)n + 1) * sizeof(wchar_t));
	if (mem && (w = GlobalLock(mem))) {
		MultiByteToWideChar(CP_UTF8, 0, text, (int)len, w, n);
		w[n] = L'\0';
		GlobalUnlock(mem);
		if (OpenClipboard(owner)) {
			EmptyClipboard();
			ok = SetClipboardData(CF_UNICODETEXT, mem) != NULL;
			CloseClipboard();
		}
	}
	if (!ok && mem)
		GlobalFree(mem);
	free(text);
	return ok;
}

/* The path picked in a Save As window; NULL when cancelled. */
static wchar_t *save_path(HWND owner)
{
	static const COMDLG_FILTERSPEC types[] = {
		{ L"Text files (*.txt)", L"*.txt" },
		{ L"All files (*.*)", L"*.*" },
	};
	IFileSaveDialog *dlg = NULL;
	IShellItem *item = NULL;
	wchar_t name[40], *path = NULL, *copy = NULL;
	time_t now = time(NULL);
	struct tm tm;

	if (FAILED(CoCreateInstance(&CLSID_FileSaveDialog, NULL,
			CLSCTX_INPROC_SERVER, &IID_IFileSaveDialog,
			(void **)&dlg)))
		return NULL;
	localtime_s(&tm, &now);
	swprintf(name, 40, L"f3-log-%04d-%02d-%02d.txt", tm.tm_year + 1900,
		tm.tm_mon + 1, tm.tm_mday);
	IFileSaveDialog_SetFileTypes(dlg, 2, types);
	IFileSaveDialog_SetDefaultExtension(dlg, L"txt");
	IFileSaveDialog_SetFileName(dlg, name);
	if (SUCCEEDED(IFileSaveDialog_Show(dlg, owner)) &&
			SUCCEEDED(IFileSaveDialog_GetResult(dlg, &item)) &&
			SUCCEEDED(IShellItem_GetDisplayName(item,
			SIGDN_FILESYSPATH, &path))) {
		copy = _wcsdup(path);
		CoTaskMemFree(path);
	}
	if (item)
		IShellItem_Release(item);
	IFileSaveDialog_Release(dlg);
	return copy;
}

int output_save(HWND owner, wchar_t *name, size_t n)
{
	wchar_t *path = save_path(owner), *base;
	size_t len = 0;
	char *text;
	FILE *f;
	bool ok;

	if (!path)
		return 0;
	base = wcsrchr(path, L'\\');
	swprintf(name, n, L"%ls", base ? base + 1 : path);
	text = crlf_text(&len);
	f = text ? _wfopen(path, L"wb") : NULL;
	ok = f && fwrite(text, 1, len, f) == len;
	if (f && fclose(f))
		ok = false;
	free(text);
	free(path);
	return ok ? 1 : -1;
}
