/* Runs: the commands the action runs, coloured (A§Runs). */

#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <richedit.h>
#include <stdlib.h>
#include <string.h>

#include "ctl.h"
#include "runs.h"

static size_t span(struct runs_span *out, size_t max, size_t n,
	size_t start, size_t len, enum role role, bool bold)
{
	if (!len || n >= max)
		return n;
	out[n].start = start;
	out[n].len = len;
	out[n].role = role;
	out[n].bold = bold;
	out[n].italic = false;
	return n + 1;
}

/* A token after the first: an option, perhaps with a value, or the
 * drive or folder.
 */
static size_t token(const char *line, size_t at, size_t len,
	struct runs_span *out, size_t max, size_t n)
{
	const char *t = line + at;
	const char *sep;

	if (len > 2 && t[0] == '-' && t[1] == '-') {
		sep = memchr(t, '=', len);
		if (!sep)
			return span(out, max, n, at, len, R_KFLAG, false);
	} else if (len > 1 && t[0] == '/') {
		sep = memchr(t, ':', len);
		if (!sep)
			return span(out, max, n, at, len, R_KFLAG, false);
	} else {
		return span(out, max, n, at, len, R_KDEV, false);
	}
	n = span(out, max, n, at, sep - t, R_KFLAG, false);
	n = span(out, max, n, at + (sep - t), 1, R_FG, false);
	return span(out, max, n, at + (sep - t) + 1, len - (sep - t) - 1,
		R_KVAL, false);
}

size_t runs_spans(const char *line, struct runs_span *out, size_t max)
{
	size_t len = strlen(line), at = 0, n = 0, end;
	bool first = true;

	if (!strncmp(line, "then ", 5) || !strncmp(line, "Windows can", 11)) {
		n = span(out, max, 0, 0, len, R_KNOTE, false);
		if (n)
			out[0].italic = true;
		return n;
	}
	while (at < len) {
		if (line[at] == ' ') {
			for (end = at; end < len && line[end] == ' '; end++)
				;
			n = span(out, max, n, at, end - at, R_FG, false);
			at = end;
			continue;
		}
		if (line[at] == '"') {
			const char *close = strchr(line + at + 1, '"');

			end = close ? (size_t)(close - line) + 1 : len;
		} else {
			for (end = at; end < len && line[end] != ' '; end++)
				;
		}
		if (first)
			n = span(out, max, n, at, end - at, R_KTOOL, true);
		else
			n = token(line, at, end - at, out, max, n);
		first = false;
		at = end;
	}
	return n;
}

HWND runs_create(HWND parent, int id)
{
	static bool loaded;
	HWND c;

	if (!loaded) {
		LoadLibraryW(L"Msftedit.dll");
		loaded = true;
	}
	c = CreateWindowExW(0, MSFTEDIT_CLASS, L"", WS_CHILD | WS_VISIBLE |
		WS_TABSTOP | ES_MULTILINE | ES_READONLY | ES_NOHIDESEL,
		0, 0, 0, 0, parent, (HMENU)(INT_PTR)id,
		GetModuleHandleW(NULL), NULL);
	if (!c)
		return NULL;
	SendMessageW(c, EM_SETTEXTMODE, TM_RICHTEXT, 0);
	SendMessageW(c, EM_SETEVENTMASK, 0, 0);
	return c;
}

/* Appends text in a colour, at the end. */
static void append(HWND c, const char *text, size_t len,
	const struct runs_span *sp, int dpi)
{
	CHARFORMAT2W cf;
	wchar_t *w;
	int n;

	n = MultiByteToWideChar(CP_UTF8, 0, text, (int)len, NULL, 0);
	w = calloc((size_t)n + 1, sizeof(*w));
	if (!w)
		return;
	MultiByteToWideChar(CP_UTF8, 0, text, (int)len, w, n);

	memset(&cf, 0, sizeof(cf));
	cf.cbSize = sizeof(cf);
	cf.dwMask = CFM_COLOR | CFM_BOLD | CFM_ITALIC | CFM_FACE | CFM_SIZE;
	cf.crTextColor = theme_color(sp->role);
	cf.dwEffects = (sp->bold ? CFE_BOLD : 0) |
		(sp->italic ? CFE_ITALIC : 0);
	wcscpy(cf.szFaceName, L"Consolas");
	/* 8 pt, in twips. */
	cf.yHeight = 8 * 20;
	(void)dpi;

	SendMessageW(c, EM_SETSEL, (WPARAM)-1, -1);
	SendMessageW(c, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
	SendMessageW(c, EM_REPLACESEL, FALSE, (LPARAM)w);
	free(w);
}

void runs_show(HWND c, const struct run_plan *p)
{
	char text[4096];
	struct runs_span sp[64], plain = {0, 0, R_FG2, false, false};
	const char *line = text;
	size_t i, n;
	int dpi = ctl_dpi(c);

	SendMessageW(c, WM_SETREDRAW, FALSE, 0);
	SetWindowTextW(c, L"");
	SendMessageW(c, EM_SETBKGNDCOLOR, 0, (LPARAM)theme_color(R_CMD));
	cmdline_display(p, text, sizeof(text));
	if (!text[0]) {
		append(c, "Nothing to run", 14, &plain, dpi);
	} else {
		while (*line) {
			const char *end = strchr(line, '\n');
			char *copy;
			size_t len = end ? (size_t)(end - line) : strlen(line);

			copy = malloc(len + 1);
			if (!copy)
				break;
			memcpy(copy, line, len);
			copy[len] = '\0';
			n = runs_spans(copy, sp, 64);
			for (i = 0; i < n; i++)
				append(c, copy + sp[i].start, sp[i].len, &sp[i],
					dpi);
			free(copy);
			if (!end)
				break;
			append(c, "\r", 1, &plain, dpi);
			line = end + 1;
		}
	}
	SendMessageW(c, EM_SETSEL, 0, 0);
	SendMessageW(c, WM_SETREDRAW, TRUE, 0);
	InvalidateRect(c, NULL, TRUE);
}
