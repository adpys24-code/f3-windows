/* The left column: the action's settings in titled groups (A§Settings). */

#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <commctrl.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

#include "cmdline.h"
#include "ctl.h"
#include "settings_ui.h"

#define ARRAY_SIZE(a)	(sizeof(a) / sizeof((a)[0]))

/* Sizes at 96 dpi, as in the mockup. */
#define TITLE_TOP	12
#define TITLE_BOTTOM	4
#define ROW_PAD		3
#define LABEL_GAP	6	/* a row's label, then its box */
#define UNIT_GAP	4	/* a box, then its unit or Browse... */
#define NUMBER_W	80
#define FOLDER_W	56
#define DROP_ITEMS	15	/* an open dropdown shows this many */

#define MAX_TITLES	8
#define MAX_SLOTS	24

enum kind { K_CHECK, K_NUMBER, K_TEXT, K_DROP };

/* Rows that are more than a bool or a number. */
enum what { W_PLAIN, W_FOLDER, W_LABEL, W_SIZE, W_BLOCK, W_TABLE, W_FS,
	W_RESET, W_LAST_SEC };

struct row {
	enum kind	kind;
	const wchar_t	*label;
	const wchar_t	*hint;
	/* Checkboxes: the tool's name after the label. Number boxes: the
	 * placeholder; NULL is "no limit".
	 */
	const wchar_t	*extra;
	/* KiB/s after the box. */
	bool		unit;
	enum what	what;
	/* The bool, number or text in struct app_settings. */
	size_t		off;
};

#define OFF(m)	offsetof(struct app_settings, m)
#define ROW_CHECK(l, h, m)	{ K_CHECK, l, h, NULL, false, W_PLAIN, OFF(m) }
#define ROW_TOOL(l, h, t, m)	{ K_CHECK, l, h, t, false, W_PLAIN, OFF(m) }
#define ROW_NUM(l, ph, m)	{ K_NUMBER, l, NULL, ph, false, W_PLAIN, \
		OFF(m) }
#define ROW_RATE(l, m)		{ K_NUMBER, l, NULL, NULL, true, W_PLAIN, \
		OFF(m) }
#define ROW_TEXT(l, w, m)	{ K_TEXT, l, NULL, NULL, false, w, OFF(m) }
#define ROW_DROP(l, h, w)	{ K_DROP, l, h, NULL, false, w, 0 }

struct group {
	const wchar_t		*title;
	const struct row	*rows;
	size_t			n;
};

#define GROUP(t, r)	{ t, r, ARRAY_SIZE(r) }

static const struct row check_safety[] = {
	ROW_CHECK(L"Keep my files", L"Puts back every block it overwrites",
		check.keep_files),
};
static const struct row check_speed[] = {
	ROW_CHECK(L"Use less memory", L"Slower; for PCs with little RAM",
		check.min_memory),
	ROW_RATE(L"Max read speed", check.max_read_rate),
	ROW_RATE(L"Max write speed", check.max_write_rate),
};
static const struct row check_report[] = {
	ROW_CHECK(L"Time reads and writes", NULL, check.time_ops),
	ROW_CHECK(L"Detailed log", NULL, check.verbose),
};
static const struct group check_groups[] = {
	GROUP(L"Safety", check_safety),
	GROUP(L"Speed", check_speed),
	GROUP(L"Report", check_report),
};

static const struct row fill_steps[] = {
	ROW_TOOL(L"Write files", NULL, L"f3write", fill.write),
	ROW_TOOL(L"Read files", L"On its own, re-checks files written earlier",
		L"f3read", fill.read),
};
static const struct row fill_where[] = {
	ROW_TEXT(L"Folder", W_FOLDER, fill.folder),
};
static const struct row fill_files[] = {
	ROW_NUM(L"First file", L"1", fill.first_file),
	ROW_NUM(L"Last file", L"until full", fill.last_file),
};
static const struct row fill_speed[] = {
	ROW_RATE(L"Max write speed", fill.max_write_rate),
	ROW_RATE(L"Max read speed", fill.max_read_rate),
};
static const struct row fill_done[] = {
	ROW_CHECK(L"Delete the test files", L"Done by the app",
		fill.delete_files),
};
static const struct group fill_groups[] = {
	GROUP(L"Steps", fill_steps),
	GROUP(L"Where", fill_where),
	GROUP(L"Files", fill_files),
	GROUP(L"Speed", fill_speed),
	GROUP(L"When done", fill_done),
};

static const struct row speed_where[] = {
	ROW_TEXT(L"Folder", W_FOLDER, speed.folder),
};
static const struct row speed_large[] = {
	ROW_DROP(L"Test size", NULL, W_SIZE),
	ROW_DROP(L"Block size", L"Smaller is slower", W_BLOCK),
};
static const struct row speed_random[] = {
	ROW_NUM(L"Seconds for each", L"30", speed.random_time),
	ROW_CHECK(L"Also 32 requests at once",
		L"Only UAS drives take several at once", speed.queue32),
};
static const struct row speed_done[] = {
	ROW_CHECK(L"Delete the test file", NULL, speed.delete_file),
};
static const struct group speed_groups[] = {
	GROUP(L"Where", speed_where),
	GROUP(L"Large blocks", speed_large),
	GROUP(L"Random 4 KiB", speed_random),
	GROUP(L"When done", speed_done),
};

static const struct row fix_partition[] = {
	ROW_DROP(L"Table type", NULL, W_TABLE),
	ROW_DROP(L"File system", L"Also used to format", W_FS),
	ROW_CHECK(L"Bootable", NULL, fix.bootable),
};
static const struct row fix_size[] = {
	ROW_NUM(L"First sector", L"2048", fix.first_sec),
	{ K_NUMBER, L"Last sector", NULL, L"", false, W_LAST_SEC,
		OFF(fix.last_sec) },
};
static const struct row fix_format[] = {
	ROW_CHECK(L"Format after fixing", NULL, fix.format),
	ROW_TEXT(L"Volume label", W_LABEL, fix.label),
	ROW_CHECK(L"Quick format", NULL, fix.quick),
};
static const struct group fix_groups[] = {
	GROUP(L"Partition", fix_partition),
	GROUP(L"Size", fix_size),
	GROUP(L"Format", fix_format),
};

static const struct row brew_range[] = {
	ROW_NUM(L"First block", L"0", brew.first_block),
	ROW_NUM(L"Last block", L"last", brew.last_block),
};
static const struct row brew_steps[] = {
	ROW_CHECK(L"Write blocks", NULL, brew.write),
	ROW_CHECK(L"Read blocks", NULL, brew.read),
	ROW_CHECK(L"Suggest an f3fix command", NULL, brew.fix_cmd),
	ROW_DROP(L"Reset between", NULL, W_RESET),
};
static const struct row brew_speed[] = {
	ROW_RATE(L"Max read speed", brew.max_read_rate),
	ROW_RATE(L"Max write speed", brew.max_write_rate),
};
static const struct group brew_groups[] = {
	GROUP(L"Range", brew_range),
	GROUP(L"Steps", brew_steps),
	GROUP(L"Speed", brew_speed),
};

static const struct {
	const struct group	*g;
	size_t			n;
} actions[ACT_COUNT] = {
	{ check_groups, ARRAY_SIZE(check_groups) },
	{ fill_groups, ARRAY_SIZE(fill_groups) },
	{ speed_groups, ARRAY_SIZE(speed_groups) },
	{ fix_groups, ARRAY_SIZE(fix_groups) },
	{ brew_groups, ARRAY_SIZE(brew_groups) },
};

/* Test size: 64 MiB doubling to 256 GiB, then all the free space. */
static const wchar_t *const sizes[] = {
	L"64 MiB", L"128 MiB", L"256 MiB", L"512 MiB", L"1 GiB", L"2 GiB",
	L"4 GiB", L"8 GiB", L"16 GiB", L"32 GiB", L"64 GiB", L"128 GiB",
	L"256 GiB", L"All free space",
};
#define SIZE_ALL	(ARRAY_SIZE(sizes) - 1)
#define SIZE_DEFAULT	4	/* 1 GiB */

/* Block size: 4 KiB doubling to 64 MiB. */
static const wchar_t *const blocks[] = {
	L"4 KiB", L"8 KiB", L"16 KiB", L"32 KiB", L"64 KiB", L"128 KiB",
	L"256 KiB", L"512 KiB", L"1 MiB", L"2 MiB", L"4 MiB", L"8 MiB",
	L"16 MiB", L"32 MiB", L"64 MiB",
};
#define BLOCK_DEFAULT	8	/* 1 MiB */

static const wchar_t *const tables[] = { L"MBR", L"GPT" };

/* What f3fix's --fs-type takes. */
static const char *const file_systems[] = {
	"fat32", "exfat", "ntfs", "fat16", "ext4", "ext3", "ext2", "btrfs",
	"xfs", "hfs", "linux-swap",
};

/* In the order of enum reset_type. */
static const wchar_t *const resets[] = {
	L"Ask to replug", L"Reset USB port", L"No reset",
};

static uint64_t size_bytes(size_t i)
{
	return i < SIZE_ALL ? (64ull << 20) << i : 0;
}

static uint32_t block_bytes(size_t i)
{
	return 4096u << i;
}

/* The controls of one row. */
struct slot {
	const struct row	*row;
	HWND			label, hint, box, unit, browse;
	/* The hint it shows, if any. */
	const wchar_t		*hint_text;
};

static struct {
	bool		shown;
	enum action	a;
	/* What settings_ui_show() was given. */
	bool		has_drive;
	struct drive	drive;
	uint64_t	free_bytes;
	bool		last_from_check;
	bool		enabled;

	HWND		titles[MAX_TITLES];
	size_t		ntitles;
	struct slot	slots[MAX_SLOTS];
	size_t		n;
	int		browse_id;
} ui;

static char message[160];

/* Measuring */

struct metrics {
	int	dpi;
	HDC	dc;
	int	ui_h, bold_h;
};

static int font_height(HDC dc, enum ctl_font f, int dpi)
{
	TEXTMETRICW tm;
	HGDIOBJ old = SelectObject(dc, ctl_font(f, dpi));

	GetTextMetricsW(dc, &tm);
	SelectObject(dc, old);
	return tm.tmHeight;
}

static void metrics_open(struct metrics *m, HWND parent)
{
	m->dpi = ctl_dpi(parent);
	m->dc = CreateCompatibleDC(NULL);
	m->ui_h = font_height(m->dc, FONT_UI, m->dpi);
	m->bold_h = font_height(m->dc, FONT_BOLD, m->dpi);
}

static void metrics_close(struct metrics *m)
{
	DeleteDC(m->dc);
}

static int px(const struct metrics *m, int v)
{
	return ctl_scale(v, m->dpi);
}

static int text_w(const struct metrics *m, const wchar_t *s, enum ctl_font f)
{
	SIZE sz = { 0, 0 };
	HGDIOBJ old;

	if (!s || !*s)
		return 0;
	old = SelectObject(m->dc, ctl_font(f, m->dpi));
	GetTextExtentPoint32W(m->dc, s, (int)wcslen(s), &sz);
	SelectObject(m->dc, old);
	return sz.cx;
}

/* A hint's height, wrapped in w. */
static int hint_h(const struct metrics *m, const wchar_t *s, int w)
{
	RECT r = { 0, 0, w > 0 ? w : 1, 0 };
	HGDIOBJ old;

	if (!s || !*s)
		return 0;
	old = SelectObject(m->dc, ctl_font(FONT_SMALL, m->dpi));
	DrawTextW(m->dc, s, -1, &r, DT_CALCRECT | DT_WORDBREAK |
		DT_NOPREFIX);
	SelectObject(m->dc, old);
	return r.bottom - r.top;
}

static bool on_usb(void)
{
	return !ui.has_drive || cmdline_usb(&ui.drive);
}

static const wchar_t *hint_of(const struct row *r)
{
	if (r->what == W_LAST_SEC)
		return ui.last_from_check ? L"From the last check" :
			L"Run Check capacity first";
	if (r->what == W_RESET && !on_usb())
		return L"Only \"No reset\" works on this drive";
	return r->hint;
}

static int box_w(const struct metrics *m, const struct row *r)
{
	if (r->kind == K_DROP)
		return px(m, CTL_DROP_W);
	if (r->what == W_FOLDER)
		return px(m, FOLDER_W);
	return px(m, r->unit ? CTL_SPEED_W : NUMBER_W);
}

static int box_h(const struct metrics *m, const struct row *r)
{
	return px(m, r->kind == K_DROP ? CTL_DROP_H : CTL_EDIT_H);
}

static int browse_w(const struct metrics *m)
{
	return text_w(m, L"Browse...", FONT_UI) + 2 * px(m, CTL_BUTTON_PAD);
}

/* What stands after the box: KiB/s or Browse... */
static int after_w(const struct metrics *m, const struct row *r)
{
	if (r->unit)
		return px(m, UNIT_GAP) + text_w(m, L"KiB/s", FONT_UI);
	if (r->what == W_FOLDER)
		return px(m, UNIT_GAP) + browse_w(m);
	return 0;
}

/* Laying out */

static void put(HWND c, int x, int y, int w, int h)
{
	if (c)
		SetWindowPos(c, NULL, x, y, w, h, SWP_NOZORDER |
			SWP_NOACTIVATE);
}

static int check_row(const struct metrics *m, const struct row *r,
	const struct slot *s, int x, int y, int w)
{
	int lx = px(m, CTL_CHECK_BOX) + px(m, CTL_CHECK_GAP);
	int h = m->ui_h + hint_h(m, hint_of(r), w - lx);

	if (s)
		put(s->box, x, y, w, h);
	return h;
}

/* The label and its hint on the left; the box, and its unit or Browse...,
 * on the right.
 */
static int field_row(const struct metrics *m, const struct row *r,
	const struct slot *s, int x, int y, int w)
{
	int bw = box_w(m, r), bh = box_h(m, r), aw = after_w(m, r);
	int lw = w - bw - aw - px(m, LABEL_GAP);
	int hh = hint_h(m, hint_of(r), lw);
	int lh = m->ui_h + hh, ch = bh, h, bx;

	if (r->what == W_FOLDER)
		ch = max(ch, px(m, CTL_BUTTON_H));
	h = max(lh, ch);
	if (!s)
		return h;

	bx = x + w - aw - bw;
	put(s->label, x, y + (h - lh) / 2, max(lw, 0), m->ui_h);
	put(s->hint, x, y + (h - lh) / 2 + m->ui_h, max(lw, 0), hh);
	if (r->kind == K_DROP) {
		int n = (int)SendMessageW(s->box, CB_GETCOUNT, 0, 0);
		int item = (int)SendMessageW(s->box, CB_GETITEMHEIGHT, 0, 0);

		put(s->box, bx, y + (h - bh) / 2, bw, bh +
			min(n, DROP_ITEMS) * item + 2 * ctl_border(m->dpi));
	} else {
		put(s->box, bx, y + (h - bh) / 2, bw, bh);
	}
	put(s->unit, bx + bw + px(m, UNIT_GAP), y + (h - m->ui_h) / 2,
		aw - px(m, UNIT_GAP), m->ui_h);
	put(s->browse, bx + bw + px(m, UNIT_GAP),
		y + (h - px(m, CTL_BUTTON_H)) / 2, browse_w(m),
		px(m, CTL_BUTTON_H));
	return h;
}

/* Action a's groups in r from its top, the controls moved there when they
 * are shown; returns where they end.
 */
static int walk(const struct metrics *m, enum action a, const RECT *r,
	bool move)
{
	int x = r->left, y = r->top, w = r->right - r->left;
	size_t g, i, t = 0, k = 0;

	for (g = 0; g < actions[a].n; g++) {
		const struct group *gr = &actions[a].g[g];

		y += px(m, TITLE_TOP);
		if (move && t < ui.ntitles)
			put(ui.titles[t++], x, y, w, m->bold_h);
		y += m->bold_h + px(m, TITLE_BOTTOM);
		for (i = 0; i < gr->n; i++) {
			const struct row *row = &gr->rows[i];
			const struct slot *s = move && k < ui.n ?
				&ui.slots[k++] : NULL;

			y += px(m, ROW_PAD);
			y += row->kind == K_CHECK ?
				check_row(m, row, s, x, y, w) :
				field_row(m, row, s, x, y, w);
			y += px(m, ROW_PAD);
		}
	}
	return y;
}

int settings_ui_place(const RECT *r)
{
	struct metrics m;
	int end;

	if (!ui.shown || !ui.n)
		return r->top;
	metrics_open(&m, GetParent(ui.slots[0].box));
	end = walk(&m, ui.a, r, true);
	metrics_close(&m);
	return end;
}

int settings_ui_height(HWND parent, enum action a, int w)
{
	struct metrics m;
	RECT r = { 0, 0, w, 0 };
	int h;

	if ((unsigned int)a >= ACT_COUNT)
		return 0;
	metrics_open(&m, parent);
	h = walk(&m, a, &r, false);
	metrics_close(&m);
	return h;
}

/* Values */

static bool *bool_at(struct app_settings *s, size_t off)
{
	return (bool *)((char *)s + off);
}

static int64_t *num_at(struct app_settings *s, size_t off)
{
	return (int64_t *)((char *)s + off);
}

static char *text_at(struct app_settings *s, size_t off)
{
	return (char *)s + off;
}

static size_t text_size(const struct row *r)
{
	return r->what == W_FOLDER ? STORE_PATH_MAX :
		sizeof(((struct fix_settings *)0)->label);
}

/* The drive's root, "K:\", or "" with no letter. */
static void root_of(wchar_t root[4])
{
	root[0] = L'\0';
	if (ui.has_drive && ui.drive.letters[0])
		swprintf(root, 4, L"%lc:\\", ui.drive.letters[0]);
}

static bool is_root(const wchar_t *t)
{
	size_t n = wcslen(t);

	return ui.has_drive && ui.drive.letters[0] && (n == 2 || n == 3) &&
		towupper(t[0]) == towupper(ui.drive.letters[0]) &&
		t[1] == L':' && (n == 2 || t[2] == L'\\' || t[2] == L'/');
}

/* The table type the drive has, which TABLE_CURRENT stands for. */
static enum table_type own_table(void)
{
	return ui.has_drive && ui.drive.table == TABLE_GPT ? TABLE_GPT :
		TABLE_MBR;
}

/* The partition f3fix makes, in bytes: from its sectors, or the drive. */
static uint64_t partition_bytes(const struct fix_settings *f)
{
	int64_t first = f->first_sec != NUM_EMPTY ? f->first_sec :
		CMDLINE_FIRST_SEC;
	uint64_t n;

	if (f->last_sec != NUM_EMPTY) {
		if (f->last_sec < first)
			return 0;
		n = (uint64_t)(f->last_sec - first) + 1;
	} else {
		if (!ui.has_drive || (uint64_t)first >
				ui.drive.size / CMDLINE_SECTOR)
			return 0;
		n = ui.drive.size / CMDLINE_SECTOR - (uint64_t)first;
	}
	return n > UINT64_MAX / CMDLINE_SECTOR ? UINT64_MAX :
		n * CMDLINE_SECTOR;
}

static size_t fs_index(const char *fs)
{
	size_t i;

	for (i = 0; i < ARRAY_SIZE(file_systems); i++)
		if (!strcmp(file_systems[i], fs))
			return i;
	return 0;
}

static void select_item(HWND c, size_t i)
{
	SendMessageW(c, CB_SETCURSEL, (WPARAM)i, 0);
}

static void fill_drop(HWND c, const struct row *r, const struct app_settings *s)
{
	wchar_t name[16];
	size_t i, sel = 0;

	switch (r->what) {
	case W_SIZE:
		sel = SIZE_DEFAULT;
		for (i = 0; i < ARRAY_SIZE(sizes); i++) {
			bool big = ui.free_bytes && size_bytes(i) >
				ui.free_bytes;

			ctl_drop_add(c, sizes[i], big ?
				L"more than the free space" : NULL, R_FG2, big);
			if (size_bytes(i) == s->speed.size)
				sel = i;
		}
		break;
	case W_BLOCK:
		sel = BLOCK_DEFAULT;
		for (i = 0; i < ARRAY_SIZE(blocks); i++) {
			ctl_drop_add(c, blocks[i], NULL, R_FG2, false);
			if (block_bytes(i) == s->speed.block)
				sel = i;
		}
		break;
	case W_TABLE:
		for (i = 0; i < ARRAY_SIZE(tables); i++)
			ctl_drop_add(c, tables[i], NULL, R_FG2, false);
		sel = (s->fix.table == TABLE_CURRENT ? own_table() :
			s->fix.table) == TABLE_GPT;
		break;
	case W_FS:
		for (i = 0; i < ARRAY_SIZE(file_systems); i++) {
			swprintf(name, ARRAY_SIZE(name), L"%hs",
				file_systems[i]);
			ctl_drop_add(c, name, NULL, R_FG2, false);
		}
		sel = fs_index(s->fix.fs[0] ? s->fix.fs :
			cmdline_fs_default(partition_bytes(&s->fix)));
		break;
	case W_RESET:
		for (i = 0; i < ARRAY_SIZE(resets); i++)
			ctl_drop_add(c, resets[i], NULL, R_FG2,
				!on_usb() && i != RESET_NONE);
		sel = on_usb() && (unsigned int)s->brew.reset < RESET_COUNT ?
			(size_t)s->brew.reset : RESET_NONE;
		break;
	default:
		break;
	}
	SendMessageW(c, CB_SETMINVISIBLE, DROP_ITEMS, 0);
	select_item(c, sel);
}

static void show_value(const struct slot *sl, const struct app_settings *s)
{
	const struct row *r = sl->row;
	struct app_settings *v = (struct app_settings *)s;
	wchar_t buf[STORE_PATH_MAX], root[4];
	int64_t n;

	switch (r->kind) {
	case K_CHECK:
		SendMessageW(sl->box, BM_SETCHECK, *bool_at(v, r->off) ?
			BST_CHECKED : BST_UNCHECKED, 0);
		break;
	case K_NUMBER:
		n = *num_at(v, r->off);
		buf[0] = L'\0';
		if (n != NUM_EMPTY)
			swprintf(buf, ARRAY_SIZE(buf), L"%lld", (long long)n);
		SetWindowTextW(sl->box, buf);
		if (!r->extra || *r->extra)
			SendMessageW(sl->box, EM_SETCUEBANNER, TRUE,
				(LPARAM)(r->extra ? r->extra : L"no limit"));
		break;
	case K_TEXT:
		if (!MultiByteToWideChar(CP_UTF8, 0, text_at(v, r->off), -1,
				buf, ARRAY_SIZE(buf)))
			buf[0] = L'\0';
		if (r->what == W_FOLDER && !buf[0]) {
			root_of(root);
			wcscpy(buf, root);
		}
		SetWindowTextW(sl->box, buf);
		break;
	case K_DROP:
		fill_drop(sl->box, r, s);
		break;
	}
}

/* Making */

static HWND make(HWND parent, int *id, enum ctl_look look,
	const wchar_t *text)
{
	HWND c = ctl_create(parent, (*id)++, look, text);

	if (c)
		ctl_set_bg(c, R_PANEL);
	return c;
}

static void destroy(HWND *c)
{
	if (*c)
		DestroyWindow(*c);
	*c = NULL;
}

static void destroy_all(void)
{
	size_t i;

	for (i = 0; i < ui.ntitles; i++)
		destroy(&ui.titles[i]);
	for (i = 0; i < ui.n; i++) {
		struct slot *s = &ui.slots[i];

		destroy(&s->label);
		destroy(&s->hint);
		destroy(&s->box);
		destroy(&s->unit);
		destroy(&s->browse);
	}
	ui.ntitles = ui.n = 0;
	ui.browse_id = 0;
	ui.shown = false;
}

static const struct slot *slot_at(size_t off)
{
	size_t i;

	for (i = 0; i < ui.n; i++)
		if (ui.slots[i].row->kind != K_DROP &&
				ui.slots[i].row->off == off)
			return &ui.slots[i];
	return NULL;
}

static bool checked(HWND c)
{
	return SendMessageW(c, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

/* Run locks them all; without Format after fixing, no label and no quick
 * format.
 */
static void sync_enabled(void)
{
	const struct slot *fmt = slot_at(OFF(fix.format));
	const struct slot *label = slot_at(OFF(fix.label));
	const struct slot *quick = slot_at(OFF(fix.quick));
	bool on = !fmt || checked(fmt->box);
	size_t i;

	for (i = 0; i < ui.n; i++) {
		const struct slot *s = &ui.slots[i];
		bool en = ui.enabled;

		if (fmt && (s == label || s == quick))
			en = en && on;
		EnableWindow(s->box, en);
		if (s->browse)
			EnableWindow(s->browse, en);
	}
}

/* The x of the tool tags of a group, after its widest tagged label. */
static int tag_x(const struct metrics *m, const struct group *g)
{
	int w = 0;
	size_t i;

	for (i = 0; i < g->n; i++)
		if (g->rows[i].kind == K_CHECK && g->rows[i].extra)
			w = max(w, text_w(m, g->rows[i].label, FONT_UI));
	return px(m, CTL_CHECK_BOX) + px(m, CTL_CHECK_GAP) + w +
		px(m, CTL_TAG_GAP);
}

static void make_row(HWND parent, int *id, const struct metrics *m,
	const struct group *g, const struct row *r, struct slot *s)
{
	memset(s, 0, sizeof(*s));
	s->row = r;
	s->hint_text = hint_of(r);
	if (r->kind == K_CHECK) {
		s->box = make(parent, id, LOOK_CHECK, r->label);
		if (s->hint_text)
			ctl_set_hint(s->box, s->hint_text);
		if (r->extra)
			ctl_set_tag(s->box, r->extra, R_FG2, tag_x(m, g));
		return;
	}
	s->label = make(parent, id, LOOK_LABEL, r->label);
	if (s->hint_text) {
		s->hint = make(parent, id, LOOK_LABEL, s->hint_text);
		ctl_set_font(s->hint, FONT_SMALL);
		ctl_set_fg(s->hint, R_FG2);
	}
	s->box = make(parent, id, r->kind == K_DROP ? LOOK_DROP : LOOK_NUMBER,
		NULL);
	SetWindowTextW(s->box, L"");
	if (r->unit) {
		s->unit = make(parent, id, LOOK_LABEL, L"KiB/s");
		ctl_set_fg(s->unit, R_FG2);
	}
	if (r->what == W_FOLDER) {
		ui.browse_id = *id;
		s->browse = make(parent, id, LOOK_BUTTON, L"Browse...");
	}
}

void settings_ui_show(HWND parent, enum action a,
	const struct app_settings *s, const struct settings_view *v)
{
	struct metrics m;
	int id = SETTINGS_ID_FIRST;
	size_t g, i;

	destroy_all();
	if ((unsigned int)a >= ACT_COUNT || !s)
		return;
	ui.a = a;
	ui.has_drive = v && v->drive;
	if (ui.has_drive)
		ui.drive = *v->drive;
	else
		memset(&ui.drive, 0, sizeof(ui.drive));
	ui.free_bytes = v ? v->free_bytes : 0;
	ui.last_from_check = v && v->last_from_check;
	ui.enabled = true;

	metrics_open(&m, parent);
	for (g = 0; g < actions[a].n; g++) {
		const struct group *gr = &actions[a].g[g];

		if (ui.ntitles < MAX_TITLES)
			ui.titles[ui.ntitles++] = make(parent, &id, LOOK_TITLE,
				gr->title);
		for (i = 0; i < gr->n && ui.n < MAX_SLOTS; i++) {
			struct slot *sl = &ui.slots[ui.n++];

			make_row(parent, &id, &m, gr, &gr->rows[i], sl);
			show_value(sl, s);
		}
	}
	metrics_close(&m);
	ui.shown = true;
	sync_enabled();
}

/* Reading */

static const char *bad(const wchar_t *label, const char *what)
{
	char l[64];

	if (!WideCharToMultiByte(CP_UTF8, 0, label, -1, l, sizeof(l), NULL,
			NULL))
		l[0] = '\0';
	snprintf(message, sizeof(message), "%s: %s", l, what);
	return message;
}

/* The box's text without the spaces around it; false when it's too long
 * for buf.
 */
static bool box_text(HWND c, wchar_t *buf, size_t n)
{
	int len = GetWindowTextLengthW(c);
	wchar_t *p, *e;

	buf[0] = L'\0';
	if (len < 0 || (size_t)len >= n)
		return false;
	GetWindowTextW(c, buf, (int)n);
	for (p = buf; iswspace(*p); p++)
		;
	e = p + wcslen(p);
	while (e > p && iswspace(e[-1]))
		e--;
	*e = L'\0';
	memmove(buf, p, (size_t)(e - p + 1) * sizeof(*buf));
	return true;
}

/* Digits only, up to INT64_MAX; empty is NUM_EMPTY. */
static bool parse_number(const wchar_t *t, int64_t *out)
{
	uint64_t v = 0;

	if (!*t) {
		*out = NUM_EMPTY;
		return true;
	}
	for (; *t; t++) {
		unsigned int d = (unsigned int)(*t - L'0');

		if (*t < L'0' || *t > L'9' ||
				v > ((uint64_t)INT64_MAX - d) / 10)
			return false;
		v = v * 10 + d;
	}
	*out = (int64_t)v;
	return true;
}

static int picked(HWND c)
{
	return (int)SendMessageW(c, CB_GETCURSEL, 0, 0);
}

static const char *read_slot(const struct slot *sl, struct app_settings *t,
	int *fs)
{
	const struct row *r = sl->row;
	wchar_t buf[STORE_PATH_MAX];
	char *dst;
	int i;

	switch (r->kind) {
	case K_CHECK:
		*bool_at(t, r->off) = checked(sl->box);
		break;
	case K_NUMBER:
		if (!box_text(sl->box, buf, ARRAY_SIZE(buf)) ||
				!parse_number(buf, num_at(t, r->off)))
			return bad(r->label, "whole numbers only.");
		break;
	case K_TEXT:
		if (!box_text(sl->box, buf, ARRAY_SIZE(buf)))
			return bad(r->label, "too long.");
		if (r->what == W_FOLDER && is_root(buf))
			buf[0] = L'\0';
		dst = text_at(t, r->off);
		memset(dst, 0, text_size(r));
		if (!WideCharToMultiByte(CP_UTF8, 0, buf, -1, dst,
				(int)text_size(r), NULL, NULL)) {
			memset(dst, 0, text_size(r));
			return bad(r->label, "too long.");
		}
		break;
	case K_DROP:
		i = picked(sl->box);
		if (i < 0)
			break;
		if (r->what == W_SIZE && (size_t)i < ARRAY_SIZE(sizes))
			t->speed.size = size_bytes((size_t)i);
		else if (r->what == W_BLOCK && (size_t)i < ARRAY_SIZE(blocks))
			t->speed.block = block_bytes((size_t)i);
		else if (r->what == W_TABLE)
			t->fix.table = i ? TABLE_GPT : TABLE_MBR;
		else if (r->what == W_FS)
			*fs = i;
		else if (r->what == W_RESET && on_usb() && i < RESET_COUNT)
			t->brew.reset = (enum reset_type)i;
		break;
	}
	return NULL;
}

const char *settings_ui_read(struct app_settings *s)
{
	struct app_settings t;
	const char *err;
	int fs = -1;
	size_t i;

	if (!ui.shown || !s)
		return NULL;
	sync_enabled();
	t = *s;
	for (i = 0; i < ui.n; i++) {
		err = read_slot(&ui.slots[i], &t, &fs);
		if (err)
			return err;
	}
	if (ui.a == ACT_FIX) {
		/* What the drive and the size give by themselves, kept as
		 * such so it follows them.
		 */
		if (t.fix.table == own_table())
			t.fix.table = TABLE_CURRENT;
		memset(t.fix.fs, 0, sizeof(t.fix.fs));
		if (fs >= 0 && (size_t)fs < ARRAY_SIZE(file_systems) &&
				strcmp(file_systems[fs], cmdline_fs_default(
				partition_bytes(&t.fix))))
			snprintf(t.fix.fs, sizeof(t.fix.fs), "%s",
				file_systems[fs]);
	}
	*s = t;
	return NULL;
}

/* The rest */

bool settings_ui_owns(int id)
{
	return id >= SETTINGS_ID_FIRST && id <= SETTINGS_ID_LAST;
}

bool settings_ui_is_browse(int id)
{
	return ui.browse_id && id == ui.browse_id;
}

void settings_ui_set_folder(const wchar_t *folder)
{
	size_t i;

	for (i = 0; i < ui.n; i++)
		if (ui.slots[i].row->what == W_FOLDER)
			SetWindowTextW(ui.slots[i].box, folder ? folder : L"");
}

void settings_ui_enable(bool on)
{
	ui.enabled = on;
	sync_enabled();
}

HWND settings_ui_find(const wchar_t *label)
{
	size_t i;

	for (i = 0; label && i < ui.n; i++) {
		const struct slot *s = &ui.slots[i];

		if (!wcscmp(s->row->label, label) ||
				(s->hint_text && !wcscmp(s->hint_text, label)))
			return s->box;
	}
	return NULL;
}
