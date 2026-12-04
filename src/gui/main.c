/* The window (A§Window), and the entry point. */

#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS

#include <windows.h>
#include <dbt.h>
#include <richedit.h>
#include <shobjidl.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "autoplay.h"
#include "cmdline.h"
#include "ctl.h"
#include "drives.h"
#include "layout.h"
#include "mrparse.h"
#include "output.h"
#include "postrun.h"
#include "panel.h"
#include "runner.h"
#include "runs.h"
#include "settings_ui.h"
#include "store.h"
#include "theme.h"
#include "toolmode.h"

#define APP_TITLE	L"F3 · Flash drive checker"
#define MAIN_CLASS	L"F3WindowsMain"

#define MAX_DRIVES	64
#define HISTORY_ROWS	256
/* Runs is at least this many lines tall. */
#define RUNS_MIN_LINES	6
/* Sizes at 96 dpi: the text's room inside Runs and the log, the title
 * before Runs, the dark mode switch, and the window at first.
 */
#define RUNS_PAD_X	5
#define RUNS_PAD_Y	3
#define LOG_PAD_X	6
#define LOG_PAD_Y	4
#define TITLE_TOP	12
#define TITLE_BOTTOM	4
#define MODE_W		22
#define MODE_H		18
#define FIRST_W		980
/* An open dropdown at the top shows this many drives or actions. */
#define TOP_ITEMS	12
/* In ms: drives settle after a plug; settings are saved after a change. */
#define DEVICE_WAIT	700
#define SAVE_WAIT	1000
/* The exit code of a stopped tool. */
#define STOPPED		130
/* In ms: how long the tool may take to stop when Windows ends the session
 * anyway.
 */
#define END_SESSION_WAIT	30000
/* --screenshot waits this long in ms for the window to settle. */
#define SHOT_WAIT	500

enum {
	ID_DRIVE_LABEL = 100, ID_DRIVE, ID_REFRESH, ID_SHOW_ALL,
	ID_ACTION_LABEL, ID_ACTION, ID_START,
	ID_RUNS_TITLE, ID_RUNS,
	ID_OUT_TITLE, ID_COPY, ID_SAVE, ID_CLEAR, ID_LOG,
	ID_STATUS, ID_DISK, ID_MODE, ID_PANEL,
};

enum { TIMER_DEVICES = 1, TIMER_SAVE, TIMER_SHOT };

/* The Action dropdown's tool tags, in the order of enum action
 * (A§Actions).
 */
static const wchar_t *const action_tags[ACT_COUNT] = {
	L"f3probe", L"f3write + f3read", L"f3speed", L"f3fix + format",
	L"f3brew",
};
static const wchar_t *const out_buttons[3] = {
	L"Copy log", L"Save log...", L"Clear",
};

static struct app_settings settings;

static struct {
	HWND		hwnd;
	HWND		drive_label, drive, refresh, show_all;
	HWND		action_label, action, start;
	HWND		runs_title, runs;
	HWND		out_title, out_button[3], log;
	HWND		status, disk, mode;
	HWND		panel;

	struct drive	drives[MAX_DRIVES];
	size_t		ndrives;
	int		map[MAX_DRIVES];
	/* The drive picked, in drives; -1 for none. */
	int		sel;
	/* Fix capacity's Last sector came from its last check. */
	bool		last_from_check;
	/* The settings are being made: their changes aren't the user's. */
	bool		showing;
	/* The right panel shows the last run's results. */
	bool		results;

	struct run_plan	plan;
	struct layout	lay;
	/* Runs' box, its border included. */
	RECT		runs_box;

	/* A run is going on; Stop was pressed; the window closes after it;
	 * the drives changed during it, or while Start asked to go on.
	 */
	bool		running, stopping, closing, devices_changed;
	bool		confirming;
	/* The tool's step, from its "@f3 step" lines, or the app's own. */
	char		step[16];
	/* The run's plan has steps after the tools (A§Actions); they're
	 * going on, with the tools' exit code; a format can't be stopped.
	 */
	bool		run_post, post, post_locked;
	int		post_code;
	ITaskbarList3	*taskbar;
	/* --replay <file> [--replay-speed=<n>], run at start. */
	char		*replay, *replay_speed;
	/* --fake-drives: the drives are made up. */
	bool		fake_drives;
	/* --screenshot <file.bmp>: saved when the replay ends, or soon
	 * after the start without one.
	 */
	char		*screenshot;
} app = { .sel = -1 };

static const struct drive *current_drive(void)
{
	return app.sel >= 0 && (size_t)app.sel < app.ndrives ?
		&app.drives[app.sel] : NULL;
}

/* Text */

static int text_w(HDC dc, const wchar_t *s)
{
	SIZE sz = { 0, 0 };

	GetTextExtentPoint32W(dc, s, (int)wcslen(s), &sz);
	return sz.cx;
}

static int font_h(HDC dc, enum ctl_font f, int dpi)
{
	TEXTMETRICW tm;

	SelectObject(dc, ctl_font(f, dpi));
	GetTextMetricsW(dc, &tm);
	return tm.tmHeight;
}

static void set_status(const char *utf8)
{
	wchar_t buf[200];

	if (!utf8 || !MultiByteToWideChar(CP_UTF8, 0, utf8, -1, buf, 200))
		wcscpy(buf, L"Ready");
	SetWindowTextW(app.status, buf);
}

/* The run's status: "Checking capacity: 45%", "Done: the drive is real". */
static void show_run_status(void)
{
	wchar_t buf[REPORT_TEXT];

	report_status(panel_report(), buf, REPORT_TEXT);
	SetWindowTextW(app.status, buf);
}

/* "Disk 7 · K:" */
static void show_disk(void)
{
	const struct drive *d = current_drive();
	wchar_t buf[32] = L"";

	if (d && d->letters[0])
		swprintf(buf, 32, L"Disk %d · %lc:", d->disk,
			(wint_t)d->letters[0]);
	else if (d)
		swprintf(buf, 32, L"Disk %d", d->disk);
	SetWindowTextW(app.disk, buf);
}

/* Layout */

static void measure(struct layout_in *in)
{
	int dpi = ctl_dpi(app.hwnd), b = ctl_border(dpi);
	int m = ctl_scale(CTL_MARGIN, dpi);
	int left_w = ctl_scale(LAYOUT_LEFT_W, dpi) - b - 2 * m;
	HDC dc = CreateCompatibleDC(NULL);
	HGDIOBJ old = SelectObject(dc, ctl_font(FONT_UI, dpi));
	int bold_h, mono_h, most = 0, a, i;
	wchar_t disk[32];

	memset(in, 0, sizeof(*in));
	in->dpi = dpi;
	in->text_h = font_h(dc, FONT_UI, dpi);
	in->label_w = max(text_w(dc, L"Drive:"), text_w(dc, L"Action:"));
	in->button_w = max(ctl_scale(LAYOUT_TOP_BUTTON_W, dpi),
		max(ctl_button_width(dc, dpi, L"Refresh"),
		max(ctl_button_width(dc, dpi, L"Start"),
		ctl_button_width(dc, dpi, L"Stop"))));
	in->show_all_w = ctl_scale(CTL_CHECK_BOX + CTL_CHECK_GAP, dpi) +
		text_w(dc, L"Show all drives") + ctl_scale(2, dpi);
	for (i = 0; i < 3; i++)
		in->out_button_w[i] = ctl_button_width(dc, dpi,
			out_buttons[i]);
	GetWindowTextW(app.disk, disk, 32);
	in->disk_w = text_w(dc, disk);
	in->mode_w = ctl_scale(MODE_W, dpi);
	in->mode_h = ctl_scale(MODE_H, dpi);
	in->status_h = b + 2 * ctl_scale(3, dpi) + max(in->text_h,
		in->mode_h);

	bold_h = font_h(dc, FONT_BOLD, dpi);
	in->out_title_w = text_w(dc, L"Output");
	mono_h = font_h(dc, FONT_MONO, dpi);
	SelectObject(dc, old);
	DeleteDC(dc);

	/* The tallest action's settings, then Runs. */
	for (a = 0; a < ACT_COUNT; a++)
		most = max(most, settings_ui_height(app.hwnd, a, left_w));
	in->page_h = b + most + ctl_scale(TITLE_TOP + TITLE_BOTTOM, dpi) +
		bold_h + RUNS_MIN_LINES * mono_h +
		2 * ctl_scale(RUNS_PAD_Y, dpi) + 2 * b + m + b;
}

static void put(HWND c, const RECT *r)
{
	SetWindowPos(c, NULL, r->left, r->top, r->right - r->left,
		r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
}

/* A dropdown's rectangle is its open list's. */
static void put_drop(HWND c, const RECT *r, int dpi)
{
	RECT o = *r;

	o.bottom += TOP_ITEMS * ctl_scale(22, dpi) + 2 * ctl_border(dpi);
	put(c, &o);
}

/* A RichEdit in a box: inside its border, its text inset. */
static void put_rich(HWND c, const RECT *box, int dpi, int pad_x, int pad_y)
{
	int b = ctl_border(dpi);
	RECT r = *box, t;

	InflateRect(&r, -b, -b);
	put(c, &r);
	t = (RECT){ ctl_scale(pad_x, dpi), ctl_scale(pad_y, dpi),
		r.right - r.left - ctl_scale(pad_x, dpi),
		r.bottom - r.top - ctl_scale(pad_y, dpi) };
	SendMessageW(c, EM_SETRECT, 0, (LPARAM)&t);
}

static void relayout(void)
{
	struct layout_in in;
	struct layout *l = &app.lay;
	int dpi = ctl_dpi(app.hwnd), y, bold_h, i;
	HDC dc;
	RECT client, r;

	if (!app.runs)
		return;
	GetClientRect(app.hwnd, &client);
	measure(&in);
	layout_compute(client.right, client.bottom, &in, l);
	dc = CreateCompatibleDC(NULL);
	bold_h = font_h(dc, FONT_BOLD, dpi);
	DeleteDC(dc);

	put(app.drive_label, &l->drive_label);
	put_drop(app.drive, &l->drive, dpi);
	put(app.refresh, &l->refresh);
	put(app.show_all, &l->show_all);
	put(app.action_label, &l->action_label);
	put_drop(app.action, &l->action, dpi);
	put(app.start, &l->start);

	/* The settings, then Runs down to the bottom of the column. */
	y = settings_ui_place(&l->left) + ctl_scale(TITLE_TOP, dpi);
	r = (RECT){ l->left.left, y, l->left.right, y + bold_h };
	put(app.runs_title, &r);
	app.runs_box = (RECT){ l->left.left, r.bottom +
		ctl_scale(TITLE_BOTTOM, dpi), l->left.right, l->left.bottom };
	put_rich(app.runs, &app.runs_box, dpi, RUNS_PAD_X, RUNS_PAD_Y);

	/* Output's title runs into its line, beside its buttons. */
	r = (RECT){ l->out_title.left, l->out_button[0].top,
		l->out_line.right, l->out_button[0].bottom };
	put(app.out_title, &r);
	for (i = 0; i < 3; i++)
		put(app.out_button[i], &l->out_button[i]);
	put_rich(app.log, &l->log, dpi, LOG_PAD_X, LOG_PAD_Y);

	put(app.panel, &l->right);

	put(app.status, &l->status_text);
	put(app.disk, &l->status_disk);
	put(app.mode, &l->mode);
	InvalidateRect(app.hwnd, NULL, TRUE);
}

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

/* What isn't a control: the main panel, its line, the boxes' borders and
 * the status bar's line.
 */
static void paint(HDC dc)
{
	int b = ctl_border(ctl_dpi(app.hwnd));
	const struct layout *l = &app.lay;
	RECT r;

	FillRect(dc, &l->page, theme_brush(R_PANEL));
	frame(dc, &l->page, b, R_LINE);
	FillRect(dc, &l->divider, theme_brush(R_LINE));
	frame(dc, &app.runs_box, b, R_LINE);
	frame(dc, &l->log, b, R_BD);
	r = l->status;
	r.bottom = r.top + b;
	FillRect(dc, &r, theme_brush(R_LINE));
}

/* Settings and Runs */

/* Fix capacity's Last sector, from the drive's newest check: the last
 * sector of its usable space.
 */
static bool last_sector_of(const struct drive *d, int64_t *out)
{
	struct history_row *rows;
	char key[256];
	size_t n, i;
	bool found = false;

	/* With a drive alike plugged in, the history can be either's. */
	if (!d || drive_twins(app.drives, app.ndrives, d) > 1)
		return false;
	rows = malloc(HISTORY_ROWS * sizeof(*rows));
	if (!rows)
		return false;
	store_drive_key(d->serial, d->model, d->size, key, sizeof(key));
	n = store_history_for(key, rows, HISTORY_ROWS);
	for (i = 0; i < n && !found; i++) {
		if (rows[i].action != ACT_CHECK ||
				drive_last_verdict(&rows[i], 1) != &rows[i])
			continue;
		if (rows[i].usable >= CMDLINE_SECTOR) {
			*out = (int64_t)(rows[i].usable / CMDLINE_SECTOR) - 1;
			found = true;
		}
		break;
	}
	free(rows);
	return found;
}

/* A new drive: its own Last sector, never another drive's. */
static void drive_changed(void)
{
	int64_t last;

	app.last_from_check = last_sector_of(current_drive(), &last);
	settings.fix.last_sec = app.last_from_check ? last : NUM_EMPTY;
	app.results = false;
}

/* The folder the action writes to, wide, or the drive's root. */
static void action_folder(const struct drive *d, wchar_t *buf, size_t n)
{
	const char *f = settings.last_action == ACT_SPEED ?
		settings.speed.folder : settings.fill.folder;

	buf[0] = L'\0';
	if (*f) {
		if (!MultiByteToWideChar(CP_UTF8, 0, f, -1, buf, (int)n))
			buf[0] = L'\0';
	} else if (d && d->letters[0]) {
		swprintf(buf, n, L"%lc:\\", (wint_t)d->letters[0]);
	}
}

static uint64_t free_space(const struct drive *d)
{
	wchar_t folder[STORE_PATH_MAX];
	ULARGE_INTEGER avail;

	if (!d || settings.last_action != ACT_SPEED)
		return 0;
	action_folder(d, folder, STORE_PATH_MAX);
	if (!folder[0] || !GetDiskFreeSpaceExW(folder, &avail, NULL, NULL))
		return 0;
	return avail.QuadPart;
}

static bool folder_ok(const struct drive *d)
{
	wchar_t folder[STORE_PATH_MAX];
	const char *f = settings.last_action == ACT_SPEED ?
		settings.speed.folder : settings.fill.folder;

	if (!d || !*f || (settings.last_action != ACT_FILL &&
			settings.last_action != ACT_SPEED))
		return true;
	action_folder(d, folder, STORE_PATH_MAX);
	return folder_on_disk(folder, d->disk);
}

static void schedule_save(void)
{
	SetTimer(app.hwnd, TIMER_SAVE, SAVE_WAIT, NULL);
}

/* Reads the settings, then shows their commands in Runs; Start only when
 * there's something to run.
 */
static void update_runs(void)
{
	const struct drive *d = current_drive();
	const char *err = settings_ui_read(&settings);

	cmdline_free(&app.plan);
	memset(&app.plan, 0, sizeof(app.plan));
	if (!err)
		err = cmdline_build(&settings, d, folder_ok(d), &app.plan);
	if (err) {
		cmdline_free(&app.plan);
		memset(&app.plan, 0, sizeof(app.plan));
	}
	runs_show(app.runs, &app.plan);
	if (app.running)
		return;
	EnableWindow(app.start, !err && app.plan.n > 0);
	/* A run's results stay until the drive or the action changes. */
	if (!app.results)
		panel_before(settings.last_action, d, app.plan.erases);
	if (err && strcmp(err, "Nothing to run"))
		set_status(err);
	else if (app.results)
		show_run_status();
	else
		set_status(NULL);
}

static void show_settings(void)
{
	struct settings_view v = {
		.drive = current_drive(),
		.free_bytes = free_space(current_drive()),
		.last_from_check = app.last_from_check,
	};

	app.showing = true;
	settings_ui_show(app.hwnd, settings.last_action, &settings, &v);
	app.showing = false;
	relayout();
	update_runs();
}

static void refresh_drives(void)
{
	const struct drive *cur = current_drive();
	struct drive keep;
	int item;

	memset(&keep, 0, sizeof(keep));
	if (cur)
		keep = *cur;
	settings_ui_read(&settings);
	app.ndrives = drives_enumerate(app.drives, MAX_DRIVES);
	item = drives_fill(app.drive, app.drives, app.ndrives,
		settings.show_all, cur ? &keep : NULL, (int64_t)time(NULL),
		app.map);
	app.sel = item >= 0 ? app.map[item] : -1;
	if (!cur || app.sel < 0 || drive_find(&app.drives[app.sel], 1,
			&keep) != 0)
		drive_changed();
	show_disk();
	show_settings();
}

static void pick_drive(void)
{
	int item = (int)SendMessageW(app.drive, CB_GETCURSEL, 0, 0);

	settings_ui_read(&settings);
	app.sel = item >= 0 && item < MAX_DRIVES ? app.map[item] : -1;
	drive_changed();
	show_disk();
	show_settings();
}

static void pick_action(void)
{
	int a = (int)SendMessageW(app.action, CB_GETCURSEL, 0, 0);

	if (a < 0 || a >= ACT_COUNT)
		return;
	settings_ui_read(&settings);
	settings.last_action = (enum action)a;
	app.results = false;
	show_settings();
	schedule_save();
}

/* Fix capacity... and Check capacity... after a run: that action, with
 * Last sector from the check just made.
 */
static void switch_action(enum action a)
{
	if (app.running)
		return;
	settings_ui_read(&settings);
	drive_changed();
	SendMessageW(app.action, CB_SETCURSEL, (WPARAM)a, 0);
	SetFocus(app.action);
	pick_action();
}

/* Browse...: a folder, starting from the one in the box. */
static void pick_folder(void)
{
	const struct drive *d = current_drive();
	wchar_t start[STORE_PATH_MAX];
	IFileOpenDialog *dlg = NULL;
	IShellItem *item = NULL;
	FILEOPENDIALOGOPTIONS opts;
	wchar_t *path = NULL;

	settings_ui_read(&settings);
	if (FAILED(CoCreateInstance(&CLSID_FileOpenDialog, NULL,
			CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog,
			(void **)&dlg)))
		return;
	if (SUCCEEDED(IFileOpenDialog_GetOptions(dlg, &opts)))
		IFileOpenDialog_SetOptions(dlg, opts | FOS_PICKFOLDERS |
			FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
	action_folder(d, start, STORE_PATH_MAX);
	if (start[0] && SUCCEEDED(SHCreateItemFromParsingName(start, NULL,
			&IID_IShellItem, (void **)&item))) {
		IFileOpenDialog_SetFolder(dlg, item);
		IShellItem_Release(item);
		item = NULL;
	}
	if (SUCCEEDED(IFileOpenDialog_Show(dlg, app.hwnd)) &&
			SUCCEEDED(IFileOpenDialog_GetResult(dlg, &item)) &&
			SUCCEEDED(IShellItem_GetDisplayName(item,
			SIGDN_FILESYSPATH, &path))) {
		settings_ui_set_folder(path);
		CoTaskMemFree(path);
		update_runs();
		schedule_save();
	}
	if (item)
		IShellItem_Release(item);
	IFileOpenDialog_Release(dlg);
}

/* The theme */

/* The switch is ticked in dark mode; the choice is saved at once. */
static void switch_theme(void)
{
	bool dark = SendMessageW(app.mode, BM_GETCHECK, 0, 0) == BST_CHECKED;

	settings.theme = dark ? THEME_DARK : THEME_LIGHT;
	theme_set(settings.theme, app.hwnd);
	runs_show(app.runs, &app.plan);
	output_recolor();
	settings_ui_read(&settings);
	store_save_settings(&settings);
}

/* A run (A§During a run) */

/* The taskbar button's progress; done and total only for TBPF_NORMAL. */
static void taskbar(TBPFLAG state, uint64_t done, uint64_t total)
{
	if (!app.taskbar) {
		if (FAILED(CoCreateInstance(&CLSID_TaskbarList, NULL,
				CLSCTX_INPROC_SERVER, &IID_ITaskbarList3,
				(void **)&app.taskbar)))
			app.taskbar = NULL;
		else if (FAILED(ITaskbarList3_HrInit(app.taskbar))) {
			ITaskbarList3_Release(app.taskbar);
			app.taskbar = NULL;
		}
		if (!app.taskbar)
			return;
	}
	ITaskbarList3_SetProgressState(app.taskbar, app.hwnd, state);
	if (state == TBPF_NORMAL)
		ITaskbarList3_SetProgressValue(app.taskbar, app.hwnd, done,
			total);
}

static void show_stopping(void)
{
	set_status(strcmp(app.step, "restore") ? "Stopping..." :
		"Putting your files back.");
}

/* Stop, while the tool can stop safely: not while a partition table is
 * being written or the drive formatted.
 */
static void enable_stop(void)
{
	EnableWindow(app.start, !app.stopping && strcmp(app.step, "table") &&
		!app.post_locked);
}

static void on_event(const struct ev_line *ev)
{
	const char *id;

	panel_event(ev);
	if (!strcmp(ev->event, "step") && (id = ev_get(ev, "id"))) {
		snprintf(app.step, sizeof(app.step), "%s", id);
		enable_stop();
		if (app.stopping)
			show_stopping();
	}
}

/* A batch of the tool's lines: its "@f3" lines are read, the others go to
 * the log, all at once.
 */
static void on_lines(const struct runner_lines *b)
{
	struct ev_line ev;
	size_t i, n, len = 1, at = 0, lines = 0;
	bool events = false;
	char *text;

	for (i = 0; i < b->n; i++)
		len += strlen(b->line[i]) + 1;
	text = malloc(len);
	for (i = 0; i < b->n; i++) {
		if (ev_parse(b->line[i], &ev)) {
			on_event(&ev);
			events = true;
		} else if (text) {
			/* Blank lines too. */
			if (lines++)
				text[at++] = '\n';
			n = strlen(b->line[i]);
			memcpy(text + at, b->line[i], n);
			at += n;
			text[at] = '\0';
		}
	}
	if (text && lines)
		output_append(text);
	free(text);
	/* The panel, the status bar and the taskbar, once a batch. */
	if (events && app.running) {
		panel_update();
		taskbar(TBPF_NORMAL, (uint64_t)report_permille(panel_report()),
			1000);
		if (!app.stopping)
			show_run_status();
	}
}

/* Clear: not while a run goes on, nor with nothing to clear. */
static void enable_clear(void)
{
	EnableWindow(app.out_button[ID_CLEAR - ID_COPY], !app.running &&
		!output_empty());
}

/* Locks what a run mustn't change, and turns Start into Stop; or back. */
static void set_running(bool on)
{
	app.running = on;
	app.stopping = false;
	app.step[0] = '\0';
	EnableWindow(app.drive, !on);
	EnableWindow(app.action, !on);
	EnableWindow(app.refresh, !on);
	EnableWindow(app.show_all, !on);
	enable_clear();
	settings_ui_enable(!on);
	ctl_set_look(app.start, on ? LOOK_STOP : LOOK_GO);
	SetWindowTextW(app.start, on ? L"Stop" : L"Start");
	EnableWindow(app.start, TRUE);
	/* The PC stays awake; the screen may turn off. */
	SetThreadExecutionState(on ? ES_CONTINUOUS | ES_SYSTEM_REQUIRED :
		ES_CONTINUOUS);
	taskbar(on ? TBPF_INDETERMINATE : TBPF_NOPROGRESS, 0, 0);
}

/* Runs that erase data ask first, with Cancel as the default. */
static bool confirm_erase(void)
{
	const struct drive *d = current_drive();
	wchar_t label[200] = L"the drive", text[400];

	if (d)
		drive_label(d, label, 200);
	swprintf(text, 400, L"%ls erases the data on %ls.\n\nStart anyway?",
		action_name(settings.last_action), label);
	return MessageBoxW(app.hwnd, text, APP_TITLE, MB_OKCANCEL |
		MB_ICONWARNING | MB_DEFBUTTON2) == IDOK;
}

static void start_run(const struct run_plan *p)
{
	if (!runner_start(app.hwnd, p)) {
		set_status("Couldn't start the run.");
		return;
	}
	output_header(settings.last_action, current_drive());
	panel_run(settings.last_action, p);
	app.results = false;
	/* A replay's plan is made up: nothing after it, no prompts closed. */
	app.run_post = p == &app.plan && p->post != POST_NONE;
	if (!app.replay && current_drive())
		autoplay_begin(app.hwnd, current_drive()->disk);
	set_running(true);
	show_run_status();
}

/* The run starts on the drive the box named, or not at all: the drives
 * are read again after it, and the drive must still be there, as the same
 * disk.
 */
static void start_clicked(void)
{
	const struct drive *d;
	struct drive named;
	bool ok;

	update_runs();
	if (!app.plan.n)
		return;
	if (!app.plan.erases) {
		start_run(&app.plan);
		return;
	}
	d = current_drive();
	if (!d)
		return;
	named = *d;
	app.confirming = true;
	ok = confirm_erase();
	app.confirming = false;
	app.devices_changed = false;
	refresh_drives();
	if (!ok)
		return;
	if (!drive_same(current_drive(), &named)) {
		set_status("The drives changed. Check the drive, then press "
			"Start again.");
		return;
	}
	update_runs();
	if (app.plan.n && app.plan.erases)
		start_run(&app.plan);
}

static void stop_run(void)
{
	if (!app.running || app.stopping)
		return;
	app.stopping = true;
	if (app.post)
		postrun_stop();
	else
		runner_stop();
	if (GetFocus() == app.start)
		SetFocus(app.log);
	enable_stop();
	show_stopping();
}

/* Windows ends the session anyway: the tool gets what time Windows
 * gives to stop safely. A format can't be stopped.
 */
static void end_session(void)
{
	HANDLE tool = runner_process();

	if (app.post)
		return;
	runner_stop();
	if (tool)
		WaitForSingleObject(tool, END_SESSION_WAIT);
}

/* Each run adds a row to the drive's history; a replay only on made-up
 * drives.
 */
static void add_history(int code)
{
	const struct drive *d = current_drive();
	struct history_row row;

	if (!d || code < 0 || (app.replay && !app.fake_drives))
		return;
	report_history(panel_report(), (int64_t)time(NULL), &row);
	store_drive_key(d->serial, d->model, d->size, row.key,
		sizeof(row.key));
	store_add_history(&row);
}

/* The drives are read again: their tags show the new history. */
static void finish_run(int code)
{
	ShutdownBlockReasonDestroy(app.hwnd);
	autoplay_end();
	panel_after(code);
	add_history(code);
	app.results = true;
	app.devices_changed = false;
	set_running(false);
	refresh_drives();
	show_run_status();
	if (app.closing)
		PostMessageW(app.hwnd, WM_CLOSE, 0, 0);
	else if (app.screenshot)
		SetTimer(app.hwnd, TIMER_SHOT, SHOT_WAIT, NULL);
}

/* The tools are done: the app's own steps, if any, then the end. */
static void run_ended(int code)
{
	if (app.run_post && postrun_due(&app.plan, code) &&
			postrun_start(app.hwnd, &app.plan, current_drive())) {
		app.post = true;
		app.post_code = code;
		app.step[0] = '\0';
		enable_stop();
		return;
	}
	finish_run(code);
}

/* A made-up "@f3" line for the panel: the app's own steps say how they
 * go the way the tools do.
 */
static void panel_line(const char *fmt, ...)
	__attribute__((format(printf, 1, 2)));

static void panel_line(const char *fmt, ...)
{
	char line[128];
	struct ev_line ev;
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	if (ev_parse(line, &ev))
		panel_event(&ev);
}

/* What the steps after the tools tell (postrun.h). */
static void on_postrun(WPARAM what, LPARAM v)
{
	switch (what) {
	case PR_STEP:
		snprintf(app.step, sizeof(app.step), "%s", (const char *)v);
		panel_step((const char *)v);
		break;
	case PR_REPLUG:
		panel_line("@f3 wait what=%s", v ? "replug" : "none");
		break;
	case PR_LOCK:
		app.post_locked = v != 0;
		enable_stop();
		break;
	case PR_PROGRESS:
		panel_line("@f3 progress done=%d total=1000", (int)v);
		taskbar(TBPF_NORMAL, (uint64_t)report_permille(panel_report()),
			1000);
		break;
	case PR_LOG:
		output_append((const char *)v);
		free((void *)v);
		return;
	case PR_DONE:
		postrun_finish();
		app.post = app.post_locked = false;
		if (v == PR_FAILED)
			panel_post_failed();
		finish_run(v == PR_STOPPED && !app.post_code ? STOPPED :
			app.post_code);
		return;
	}
	panel_update();
	if (!app.stopping)
		show_run_status();
}

/* A run going on asks first, then stops safely; the window closes when
 * it ends.
 */
static bool may_close(void)
{
	if (!app.running)
		return true;
	if (!app.closing && MessageBoxW(app.hwnd,
			L"A run is going on. Stop it safely and close?",
			APP_TITLE, MB_OKCANCEL | MB_ICONWARNING |
			MB_DEFBUTTON2) == IDOK) {
		app.closing = true;
		stop_run();
	}
	return false;
}

/* --replay: a saved run, through the same path as a real one. */
static void start_replay(void)
{
	struct run_plan p;

	memset(&p, 0, sizeof(p));
	p.n = 1;
	snprintf(p.steps[0].tool, sizeof(p.steps[0].tool), "replay");
	p.steps[0].argv[p.steps[0].argc++] = app.replay;
	if (app.replay_speed)
		p.steps[0].argv[p.steps[0].argc++] = app.replay_speed;
	start_run(&p);
}

/* Making */

static HWND make(int id, enum ctl_look look, const wchar_t *text)
{
	return ctl_create(app.hwnd, id, look, text);
}

static void create_controls(void)
{
	int a, i;

	app.drive_label = make(ID_DRIVE_LABEL, LOOK_LABEL, L"Drive:");
	app.drive = make(ID_DRIVE, LOOK_DROP, NULL);
	SetWindowTextW(app.drive, L"Drive");
	app.refresh = make(ID_REFRESH, LOOK_BUTTON, L"Refresh");
	app.show_all = make(ID_SHOW_ALL, LOOK_CHECK, L"Show all drives");
	SendMessageW(app.show_all, BM_SETCHECK, settings.show_all ?
		BST_CHECKED : BST_UNCHECKED, 0);
	app.action_label = make(ID_ACTION_LABEL, LOOK_LABEL, L"Action:");
	app.action = make(ID_ACTION, LOOK_DROP, NULL);
	SetWindowTextW(app.action, L"Action");
	for (a = 0; a < ACT_COUNT; a++)
		ctl_drop_add(app.action, action_name(a), action_tags[a],
			R_FG2, false);
	SendMessageW(app.action, CB_SETCURSEL, (WPARAM)settings.last_action,
		0);
	app.start = make(ID_START, LOOK_GO, L"Start");

	app.runs_title = make(ID_RUNS_TITLE, LOOK_TITLE, L"Runs");
	ctl_set_bg(app.runs_title, R_PANEL);
	app.runs = runs_create(app.hwnd, ID_RUNS);

	app.out_title = make(ID_OUT_TITLE, LOOK_TITLE, L"Output");
	for (i = 0; i < 3; i++)
		app.out_button[i] = make(ID_COPY + i, LOOK_BUTTON,
			out_buttons[i]);
	app.log = output_create(app.hwnd, ID_LOG);
	enable_clear();

	app.panel = panel_create(app.hwnd, ID_PANEL);
	panel_set_graph(settings.graph);

	app.status = make(ID_STATUS, LOOK_LABEL, L"Ready");
	ctl_set_fg(app.status, R_FG2);
	app.disk = make(ID_DISK, LOOK_LABEL, L"");
	ctl_set_fg(app.disk, R_FG2);
	app.mode = make(ID_MODE, LOOK_MODE, L"Dark mode");
	SendMessageW(app.mode, BM_SETCHECK, settings.theme == THEME_DARK ?
		BST_CHECKED : BST_UNCHECKED, 0);
}

/* Copy log, Save log... and Clear (A§Output). */
static void log_button(int id)
{
	wchar_t name[MAX_PATH], text[MAX_PATH + 40];
	int saved;

	if (id != ID_CLEAR && output_empty()) {
		set_status("The log is empty.");
		return;
	}
	switch (id) {
	case ID_COPY:
		set_status(output_copy(app.hwnd) ?
			"Log copied to the clipboard" :
			"Couldn't copy the log.");
		break;
	case ID_SAVE:
		saved = output_save(app.hwnd, name, MAX_PATH);
		if (saved > 0) {
			swprintf(text, MAX_PATH + 40, L"Log saved to %ls",
				name);
			SetWindowTextW(app.status, text);
		} else if (saved < 0) {
			set_status("Couldn't save the log.");
		}
		break;
	case ID_CLEAR:
		output_clear();
		enable_clear();
		SetFocus(app.log);
		update_runs();
		break;
	}
}

/* The window */

static void on_command(int id, int code)
{
	if (settings_ui_owns(id)) {
		if (settings_ui_is_browse(id)) {
			if (code == BN_CLICKED)
				pick_folder();
		} else if (!app.showing && (code == EN_CHANGE ||
				code == BN_CLICKED || code == CBN_SELCHANGE)) {
			update_runs();
			schedule_save();
		}
		return;
	}
	switch (id) {
	case ID_DRIVE:
		if (code == CBN_SELCHANGE)
			pick_drive();
		break;
	case ID_ACTION:
		if (code == CBN_SELCHANGE)
			pick_action();
		break;
	case ID_START:
		if (code != BN_CLICKED)
			break;
		if (app.running)
			stop_run();
		else
			start_clicked();
		break;
	case ID_REFRESH:
		if (code == BN_CLICKED) {
			refresh_drives();
			set_status("Drive list refreshed");
		}
		break;
	case ID_SHOW_ALL:
		if (code == BN_CLICKED) {
			settings.show_all = SendMessageW(app.show_all,
				BM_GETCHECK, 0, 0) == BST_CHECKED;
			refresh_drives();
			schedule_save();
		}
		break;
	case ID_MODE:
		if (code == BN_CLICKED)
			switch_theme();
		break;
	case ID_COPY:
	case ID_SAVE:
	case ID_CLEAR:
		if (code == BN_CLICKED)
			log_button(id);
		break;
	case PANEL_ID_GRAPH:
		if (code == BN_CLICKED) {
			settings.graph = !settings.graph;
			panel_set_graph(settings.graph);
			schedule_save();
		}
		break;
	case PANEL_ID_FIX:
		if (code == BN_CLICKED)
			switch_action(ACT_FIX);
		break;
	case PANEL_ID_CHECK:
		if (code == BN_CLICKED)
			switch_action(ACT_CHECK);
		break;
	}
}

/* The window as it shows, PrintWindow's PW_RENDERFULLCONTENT, saved as
 * a 24-bit BMP.
 */
static bool save_window(HWND hwnd, const wchar_t *path)
{
	BITMAPINFOHEADER bi;
	BITMAPFILEHEADER bf;
	HDC screen, dc = NULL;
	HBITMAP bmp = NULL;
	HGDIOBJ old;
	void *bits = NULL;
	RECT r;
	int w, h;
	DWORD size;
	FILE *f;
	bool ok = false;

	GetWindowRect(hwnd, &r);
	w = r.right - r.left;
	h = r.bottom - r.top;
	if (w <= 0 || h <= 0)
		return false;
	memset(&bi, 0, sizeof(bi));
	bi.biSize = sizeof(bi);
	bi.biWidth = w;
	bi.biHeight = h;
	bi.biPlanes = 1;
	bi.biBitCount = 24;
	bi.biCompression = BI_RGB;
	size = (DWORD)(((w * 3 + 3) & ~3) * h);
	screen = GetDC(NULL);
	if (screen) {
		dc = CreateCompatibleDC(screen);
		bmp = CreateCompatibleBitmap(screen, w, h);
	}
	bits = malloc(size);
	if (!dc || !bmp || !bits)
		goto out;
	old = SelectObject(dc, bmp);
	ok = PrintWindow(hwnd, dc, PW_RENDERFULLCONTENT);
	SelectObject(dc, old);
	ok = ok && GetDIBits(dc, bmp, 0, (UINT)h, bits, (BITMAPINFO *)&bi,
		DIB_RGB_COLORS) == h;
	f = ok ? _wfopen(path, L"wb") : NULL;
	if (!f) {
		ok = false;
		goto out;
	}
	memset(&bf, 0, sizeof(bf));
	bf.bfType = 0x4d42;
	bf.bfOffBits = sizeof(bf) + sizeof(bi);
	bf.bfSize = bf.bfOffBits + size;
	ok = fwrite(&bf, sizeof(bf), 1, f) == 1 &&
		fwrite(&bi, sizeof(bi), 1, f) == 1 &&
		fwrite(bits, size, 1, f) == 1;
	ok = !fclose(f) && ok;
out:
	free(bits);
	if (bmp)
		DeleteObject(bmp);
	if (dc)
		DeleteDC(dc);
	if (screen)
		ReleaseDC(NULL, screen);
	return ok;
}

/* --screenshot: everything painted, saved, then the window closes. */
static void take_screenshot(void)
{
	wchar_t path[MAX_PATH];

	RedrawWindow(app.hwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW |
		RDW_ALLCHILDREN);
	if (!MultiByteToWideChar(CP_UTF8, 0, app.screenshot, -1, path,
			MAX_PATH) || !save_window(app.hwnd, path))
		fprintf(stderr, "f3-windows: couldn't save %s\n",
			app.screenshot);
	PostMessageW(app.hwnd, WM_CLOSE, 0, 0);
}

static void save_placement(void)
{
	WINDOWPLACEMENT wp = { .length = sizeof(wp) };

	if (!GetWindowPlacement(app.hwnd, &wp))
		return;
	settings.window.x = wp.rcNormalPosition.left;
	settings.window.y = wp.rcNormalPosition.top;
	settings.window.w = wp.rcNormalPosition.right -
		wp.rcNormalPosition.left;
	settings.window.h = wp.rcNormalPosition.bottom -
		wp.rcNormalPosition.top;
	settings.window.maximized = wp.showCmd == SW_SHOWMAXIMIZED ||
		IsZoomed(app.hwnd);
}

/* The screen's room, without the taskbar. */
static RECT work_area(HWND hwnd)
{
	MONITORINFO mi = { .cbSize = sizeof(mi) };

	GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST),
		&mi);
	return mi.rcWork;
}

/* The least window for the layout's least client area; on a screen too
 * short for it, the screen, and the log gives way.
 */
static void min_size(MINMAXINFO *mm)
{
	struct layout_in in;
	struct layout l;
	int dpi = ctl_dpi(app.hwnd);
	RECT r, work = work_area(app.hwnd);

	if (!app.runs)
		return;
	measure(&in);
	layout_compute(0, 0, &in, &l);
	r = (RECT){ 0, 0, l.min_w, l.min_h };
	AdjustWindowRectExForDpi(&r, (DWORD)GetWindowLongPtrW(app.hwnd,
		GWL_STYLE), FALSE, (DWORD)GetWindowLongPtrW(app.hwnd,
		GWL_EXSTYLE), (UINT)dpi);
	mm->ptMinTrackSize.x = min(r.right - r.left, work.right - work.left);
	mm->ptMinTrackSize.y = min(r.bottom - r.top, work.bottom - work.top);
}

static LRESULT CALLBACK main_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
	PAINTSTRUCT ps;
	LRESULT res;
	RECT r, *s;

	if (ctl_parent_proc(hwnd, msg, wp, lp, &res) ||
			autoplay_message(msg, wp, &res))
		return res;
	switch (msg) {
	case WM_CREATE:
		app.hwnd = hwnd;
		create_controls();
		refresh_drives();
		return 0;
	case WM_SIZE:
		relayout();
		return 0;
	case WM_GETMINMAXINFO:
		min_size((MINMAXINFO *)lp);
		return 0;
	case WM_ERASEBKGND:
		GetClientRect(hwnd, &r);
		FillRect((HDC)wp, &r, theme_brush(R_BG));
		return 1;
	case WM_PAINT:
		BeginPaint(hwnd, &ps);
		paint(ps.hdc);
		EndPaint(hwnd, &ps);
		return 0;
	case WM_COMMAND:
		on_command(LOWORD(wp), HIWORD(wp));
		return 0;
	case WM_DEVICECHANGE:
		if (wp == DBT_DEVICEARRIVAL || wp == DBT_DEVICEREMOVECOMPLETE ||
				wp == DBT_DEVNODES_CHANGED)
			SetTimer(hwnd, TIMER_DEVICES, DEVICE_WAIT, NULL);
		return TRUE;
	case WM_TIMER:
		KillTimer(hwnd, wp);
		/* The drive list stays as it is during a run, and while
		 * Start asks to go on.
		 */
		if (wp == TIMER_DEVICES && (app.running || app.confirming))
			app.devices_changed = true;
		else if (wp == TIMER_DEVICES)
			refresh_drives();
		else if (wp == TIMER_SAVE)
			store_save_settings(&settings);
		else if (wp == TIMER_SHOT)
			take_screenshot();
		return 0;
	case WM_DPICHANGED:
		settings_ui_read(&settings);
		ctl_update_dpi(hwnd);
		s = (RECT *)lp;
		SetWindowPos(hwnd, NULL, s->left, s->top, s->right - s->left,
			s->bottom - s->top, SWP_NOZORDER | SWP_NOACTIVATE);
		show_settings();
		panel_update();
		return 0;
	case WM_APP_LINES:
		on_lines((struct runner_lines *)lp);
		runner_free_lines((struct runner_lines *)lp);
		return 0;
	case WM_APP_STEP_END:
		/* The next step starts with Stop back. */
		app.step[0] = '\0';
		if (app.running)
			enable_stop();
		return 0;
	case WM_APP_RUN_END:
		run_ended((int)lp);
		return 0;
	case WM_APP_POSTRUN:
		on_postrun(wp, lp);
		return 0;
	case WM_QUERYENDSESSION:
		/* Shutting down or signing out mid-run: the run stops safely
		 * first (f3probe puts the blocks back), then Windows can go on.
		 */
		if (!app.running)
			return TRUE;
		ShutdownBlockReasonCreate(hwnd,
			L"Stopping the run safely, so the drive keeps its data.");
		stop_run();
		return FALSE;
	case WM_ENDSESSION:
		if (wp && app.running)
			end_session();
		return 0;
	case WM_CLOSE:
		if (!may_close())
			return 0;
		settings_ui_read(&settings);
		save_placement();
		KillTimer(hwnd, TIMER_SAVE);
		store_save_settings(&settings);
		DestroyWindow(hwnd);
		return 0;
	case WM_DESTROY:
		cmdline_free(&app.plan);
		if (app.taskbar)
			ITaskbarList3_Release(app.taskbar);
		app.taskbar = NULL;
		PostQuitMessage(0);
		return 0;
	}
	return DefWindowProcW(hwnd, msg, wp, lp);
}

/* Where the window was, or a size that fits the layout. */
static void place_window(HWND hwnd)
{
	WINDOWPLACEMENT wp = { .length = sizeof(wp) };
	MINMAXINFO mm;
	RECT work;
	int w, h;

	if (settings.window.w > 0 && settings.window.h > 0) {
		wp.rcNormalPosition = (RECT){ settings.window.x,
			settings.window.y,
			settings.window.x + settings.window.w,
			settings.window.y + settings.window.h };
		wp.showCmd = settings.window.maximized ? SW_SHOWMAXIMIZED :
			SW_SHOWNORMAL;
		SetWindowPlacement(hwnd, &wp);
		return;
	}
	/* The first time: as small as fits, in the middle of the screen. */
	memset(&mm, 0, sizeof(mm));
	min_size(&mm);
	work = work_area(hwnd);
	w = min(max(mm.ptMinTrackSize.x, ctl_scale(FIRST_W, ctl_dpi(hwnd))),
		work.right - work.left);
	h = mm.ptMinTrackSize.y;
	SetWindowPos(hwnd, NULL, work.left + (work.right - work.left - w) / 2,
		work.top + (work.bottom - work.top - h) / 2, w, h,
		SWP_NOZORDER | SWP_NOACTIVATE);
	ShowWindow(hwnd, SW_SHOWDEFAULT);
}

static int gui_main(void)
{
	HINSTANCE inst = GetModuleHandleW(NULL);
	WNDCLASSEXW wc;
	HWND hwnd;
	MSG msg;
	bool loaded;

	/* No "insert a disk" boxes for empty card readers. */
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
	CoInitializeEx(NULL, COINIT_APARTMENTTHREADED |
		COINIT_DISABLE_OLE1DDE);
	loaded = store_load_settings(&settings);
	settings.theme = theme_at_start(loaded, settings.theme);
	if ((unsigned int)settings.last_action >= ACT_COUNT)
		settings.last_action = ACT_CHECK;
	theme_set(settings.theme, NULL);

	memset(&wc, 0, sizeof(wc));
	wc.cbSize = sizeof(wc);
	wc.lpfnWndProc = main_proc;
	wc.hInstance = inst;
	wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
	wc.lpszClassName = MAIN_CLASS;
	if (!RegisterClassExW(&wc))
		return 1;

	hwnd = CreateWindowExW(0, MAIN_CLASS, APP_TITLE, WS_OVERLAPPEDWINDOW |
		WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 1000, 700, NULL,
		NULL, inst, NULL);
	if (!hwnd)
		return 1;
	/* The title bar and scroll bars, before the window shows. */
	theme_set(settings.theme, hwnd);
	place_window(hwnd);
	UpdateWindow(hwnd);
	if (app.replay)
		start_replay();
	else if (app.screenshot)
		SetTimer(hwnd, TIMER_SHOT, SHOT_WAIT, NULL);

	while (GetMessageW(&msg, NULL, 0, 0) > 0) {
		/* Enter never starts a run, even on Start. */
		if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN &&
				msg.hwnd == app.start)
			continue;
		if (IsDialogMessageW(hwnd, &msg))
			continue;
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}
	CoUninitialize();
	return (int)msg.wParam;
}

/* One exe: the window, or with --tool, one of the tools (see toolmode.h).
 * MinGW-w64 calls main() in a GUI exe too, with UTF-8 arguments thanks to
 * the manifest. For trying the window out: --replay <file>
 * [--replay-speed=<n>] runs a saved run's lines through it, n lines a
 * second, and --screenshot <file.bmp> saves the window when the replay
 * ends, or soon after the start without one, then closes it. In
 * f3-windows-test.exe only, --fake-drives <file> shows the drives in a
 * file instead of the real ones: Start would run the tools on them.
 */
int main(int argc, char **argv)
{
#ifdef F3_TEST_SWITCHES
	wchar_t path[MAX_PATH];
#endif
	int i;

	if (argc > 1 && !strcmp(argv[1], "--tool"))
		return toolmode_main(argc, argv);
	for (i = 1; i < argc; i++) {
		if (0) {
#ifdef F3_TEST_SWITCHES
		} else if (!strcmp(argv[i], "--fake-drives") && i + 1 < argc) {
			if (MultiByteToWideChar(CP_UTF8, 0, argv[++i], -1,
					path, MAX_PATH)) {
				drives_set_fake(path);
				app.fake_drives = true;
			}
#endif
		} else if (!strcmp(argv[i], "--replay") && i + 1 < argc) {
			app.replay = argv[++i];
		} else if (!strncmp(argv[i], "--replay-speed=", 15)) {
			app.replay_speed = argv[i];
		} else if (!strcmp(argv[i], "--screenshot") && i + 1 < argc) {
			app.screenshot = argv[++i];
		}
	}
	return gui_main();
}
