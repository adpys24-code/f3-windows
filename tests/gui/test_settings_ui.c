/* The settings column: what it shows, and what it reads back. */

#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <stdlib.h>
#include <wchar.h>

#include "../check.h"
#include "wcheck.h"
#include "gui/ctl.h"
#include "gui/settings_ui.h"
#include "gui/theme.h"

static HWND parent;
static struct drive drive;
static struct settings_view view;

static LRESULT CALLBACK parent_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
	LRESULT res;

	if (ctl_parent_proc(w, msg, wp, lp, &res))
		return res;
	return DefWindowProcW(w, msg, wp, lp);
}

static void make_parent(void)
{
	WNDCLASSEXW wc;

	memset(&wc, 0, sizeof(wc));
	wc.cbSize = sizeof(wc);
	wc.lpfnWndProc = parent_proc;
	wc.hInstance = GetModuleHandleW(NULL);
	wc.lpszClassName = L"F3TestParent";
	RegisterClassExW(&wc);
	parent = CreateWindowExW(0, L"F3TestParent", L"", WS_OVERLAPPEDWINDOW,
		0, 0, 600, 900, NULL, NULL, wc.hInstance, NULL);
}

/* Disk 7, K:, a 16 GB USB flash drive. */
static void usb_drive(void)
{
	memset(&drive, 0, sizeof(drive));
	drive.disk = 7;
	drive.bus = BUS_USB;
	drive.size = 16357785600ull;
	wcscpy(drive.letters, L"K");
	memset(&view, 0, sizeof(view));
	view.drive = &drive;
}

static void show(enum action a, const struct app_settings *s)
{
	RECT col = {21, 0, 250, 2000};

	settings_ui_show(parent, a, s, &view);
	settings_ui_place(&col);
}

static HWND find(const wchar_t *label)
{
	HWND c = settings_ui_find(label);

	CHECK(c != NULL);
	return c;
}

static void type(const wchar_t *label, const wchar_t *text)
{
	SetWindowTextW(find(label), text);
}

static void tick(const wchar_t *label, bool on)
{
	SendMessageW(find(label), BM_SETCHECK, on ? BST_CHECKED :
		BST_UNCHECKED, 0);
}

static bool ticked(const wchar_t *label)
{
	return SendMessageW(find(label), BM_GETCHECK, 0, 0) == BST_CHECKED;
}

static void text_is(const wchar_t *label, const wchar_t *want)
{
	wchar_t got[256];

	GetWindowTextW(find(label), got, 256);
	CHECK_WSTR(got, want);
}

/* A dropdown's selected item. */
static void picked_is(const wchar_t *label, const wchar_t *want)
{
	HWND c = find(label);
	wchar_t got[256] = L"";
	LRESULT i = SendMessageW(c, CB_GETCURSEL, 0, 0);

	if (i >= 0)
		SendMessageW(c, CB_GETLBTEXT, (WPARAM)i, (LPARAM)got);
	CHECK_WSTR(got, want);
}

static void pick(const wchar_t *label, const wchar_t *item)
{
	HWND c = find(label);
	LRESULT i = SendMessageW(c, CB_FINDSTRINGEXACT, (WPARAM)-1,
		(LPARAM)item);

	CHECK(i >= 0);
	SendMessageW(c, CB_SETCURSEL, (WPARAM)i, 0);
}

static bool item_off(const wchar_t *label, const wchar_t *item)
{
	HWND c = find(label);
	LRESULT i = SendMessageW(c, CB_FINDSTRINGEXACT, (WPARAM)-1,
		(LPARAM)item);
	bool off = false;

	CHECK(i >= 0);
	ctl_drop_item(c, (int)i, NULL, &off);
	return off;
}

static void test_check(void)
{
	struct app_settings s, back;

	settings_defaults(&s);
	show(ACT_CHECK, &s);
	CHECK(ticked(L"Keep my files") && !ticked(L"Use less memory"));
	CHECK(ticked(L"Time reads and writes") && ticked(L"Detailed log"));
	text_is(L"Max read speed", L"");
	back = s;
	CHECK(settings_ui_read(&back) == NULL);
	CHECK(!memcmp(&back.check, &s.check, sizeof(s.check)));

	tick(L"Keep my files", false);
	tick(L"Use less memory", true);
	type(L"Max read speed", L"2048");
	type(L"Max write speed", L" 512 ");
	tick(L"Detailed log", false);
	CHECK(settings_ui_read(&back) == NULL);
	CHECK(!back.check.keep_files && back.check.min_memory);
	CHECK(back.check.max_read_rate == 2048);
	CHECK(back.check.max_write_rate == 512);
	CHECK(back.check.time_ops && !back.check.verbose);
	/* Only the action's own settings change. */
	CHECK(!memcmp(&back.fill, &s.fill, sizeof(s.fill)));

	/* And they come back the same. */
	show(ACT_CHECK, &back);
	text_is(L"Max write speed", L"512");
	CHECK(!ticked(L"Keep my files"));

	type(L"Max read speed", L"12a");
	CHECK_STR(settings_ui_read(&back),
		"Max read speed: whole numbers only.");
	type(L"Max read speed", L"-5");
	CHECK_STR(settings_ui_read(&back),
		"Max read speed: whole numbers only.");
	type(L"Max read speed", L"99999999999999999999");
	CHECK_STR(settings_ui_read(&back),
		"Max read speed: whole numbers only.");
	type(L"Max read speed", L"");
	CHECK(settings_ui_read(&back) == NULL);
	CHECK(back.check.max_read_rate == NUM_EMPTY);
}

/* The x of the first pixel in colour c on the first line of a
 * checkbox.
 */
static int first_x(HWND c, COLORREF want)
{
	BITMAPINFO bi;
	uint32_t *px;
	HDC dc = CreateCompatibleDC(NULL);
	HBITMAP bmp, old;
	RECT r;
	int x, y, found = -1;

	GetClientRect(c, &r);
	memset(&bi, 0, sizeof(bi));
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
	bi.bmiHeader.biWidth = r.right;
	bi.bmiHeader.biHeight = -r.bottom;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	bi.bmiHeader.biCompression = BI_RGB;
	bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&px, NULL, 0);
	old = SelectObject(dc, bmp);
	SendMessageW(c, WM_PRINTCLIENT, (WPARAM)dc, PRF_CLIENT);
	GdiFlush();
	for (x = 0; x < r.right && found < 0; x++)
		for (y = 0; y < 15 && y < r.bottom; y++) {
			uint32_t p = px[y * r.right + x];

			if (RGB(p >> 16 & 0xff, p >> 8 & 0xff, p & 0xff) ==
					want) {
				found = x;
				break;
			}
		}
	SelectObject(dc, old);
	DeleteObject(bmp);
	DeleteDC(dc);
	return found;
}

static void test_fill(void)
{
	struct app_settings s, back;
	int wx, rx;

	settings_defaults(&s);
	show(ACT_FILL, &s);
	CHECK(ticked(L"Write files") && ticked(L"Read files"));
	CHECK(ticked(L"Delete the test files"));
	/* The drive's root, kept as "". */
	text_is(L"Folder", L"K:\\");
	back = s;
	CHECK(settings_ui_read(&back) == NULL);
	CHECK(!memcmp(&back.fill, &s.fill, sizeof(s.fill)));

	/* The tool tags line up. */
	wx = first_x(find(L"Write files"), theme_color(R_FG2));
	rx = first_x(find(L"Read files"), theme_color(R_FG2));
	CHECK(wx > 0 && wx == rx);
	CHECK(find(L"On its own, re-checks files written earlier") ==
		find(L"Read files"));

	type(L"Folder", L"K:\\f3 tests");
	type(L"First file", L"2");
	type(L"Last file", L"4");
	type(L"Max write speed", L"2048");
	tick(L"Write files", false);
	CHECK(settings_ui_read(&back) == NULL);
	CHECK_STR(back.fill.folder, "K:\\f3 tests");
	CHECK(back.fill.first_file == 2 && back.fill.last_file == 4);
	CHECK(back.fill.max_write_rate == 2048);
	CHECK(back.fill.max_read_rate == NUM_EMPTY);
	CHECK(!back.fill.write && back.fill.read);

	type(L"Folder", L"k:\\");
	CHECK(settings_ui_read(&back) == NULL);
	CHECK_STR(back.fill.folder, "");
	type(L"Folder", L"K:");
	CHECK(settings_ui_read(&back) == NULL);
	CHECK_STR(back.fill.folder, "");

	/* Browse... */
	{
		HWND b = find(L"Folder");
		HWND browse = GetWindow(b, GW_HWNDNEXT);
		int id = GetDlgCtrlID(browse);

		CHECK(settings_ui_is_browse(id));
		CHECK(!settings_ui_is_browse(GetDlgCtrlID(b)));
		CHECK(settings_ui_owns(id) && !settings_ui_owns(99));
		settings_ui_set_folder(L"K:\\\u0442\u0435\u0441\u0442");
		CHECK(settings_ui_read(&back) == NULL);
		CHECK_STR(back.fill.folder,
			"K:\\\xd1\x82\xd0\xb5\xd1\x81\xd1\x82");
	}
}

static void test_speed(void)
{
	struct app_settings s, back;

	settings_defaults(&s);
	view.free_bytes = 3ull << 30;
	show(ACT_SPEED, &s);
	picked_is(L"Test size", L"1 GiB");
	picked_is(L"Block size", L"1 MiB");
	text_is(L"Seconds for each", L"");
	CHECK(!ticked(L"Also 32 requests at once"));
	CHECK(ticked(L"Delete the test file"));
	back = s;
	CHECK(settings_ui_read(&back) == NULL);
	CHECK(!memcmp(&back.speed, &s.speed, sizeof(s.speed)));

	/* Larger than the free space: disabled. */
	CHECK(!item_off(L"Test size", L"2 GiB"));
	CHECK(item_off(L"Test size", L"4 GiB"));
	CHECK(!item_off(L"Test size", L"All free space"));
	{
		HWND c = find(L"Test size");
		LRESULT i = SendMessageW(c, CB_FINDSTRINGEXACT, (WPARAM)-1,
			(LPARAM)L"4 GiB");

		CHECK_WSTR(ctl_drop_item(c, (int)i, NULL, NULL),
			L"more than the free space");
	}

	pick(L"Test size", L"All free space");
	pick(L"Block size", L"4 KiB");
	type(L"Seconds for each", L"10");
	tick(L"Also 32 requests at once", true);
	tick(L"Delete the test file", false);
	CHECK(settings_ui_read(&back) == NULL);
	CHECK(back.speed.size == 0 && back.speed.block == 4096);
	CHECK(back.speed.random_time == 10);
	CHECK(back.speed.queue32 && !back.speed.delete_file);

	show(ACT_SPEED, &back);
	picked_is(L"Test size", L"All free space");
	picked_is(L"Block size", L"4 KiB");
	view.free_bytes = 0;
}

static void test_fix(void)
{
	struct app_settings s, back;
	HWND label, quick;

	settings_defaults(&s);
	drive.table = TABLE_GPT;
	drive.size = 67108864000ull;
	show(ACT_FIX, &s);
	picked_is(L"Table type", L"GPT");
	/* Above 32 GiB, exfat. */
	picked_is(L"File system", L"exfat");
	CHECK(!ticked(L"Bootable"));
	text_is(L"First sector", L"");
	text_is(L"Last sector", L"");
	CHECK(find(L"Run Check capacity first") == find(L"Last sector"));
	CHECK(ticked(L"Format after fixing") && ticked(L"Quick format"));
	text_is(L"Volume label", L"FLASH");
	back = s;
	CHECK(settings_ui_read(&back) == NULL);
	CHECK(!memcmp(&back.fix, &s.fix, sizeof(s.fix)));

	/* The drive's own type and the size's own system stay "current". */
	pick(L"Table type", L"MBR");
	pick(L"File system", L"ntfs");
	CHECK(settings_ui_read(&back) == NULL);
	CHECK(back.fix.table == TABLE_MBR);
	CHECK_STR(back.fix.fs, "ntfs");
	pick(L"Table type", L"GPT");
	pick(L"File system", L"exfat");
	CHECK(settings_ui_read(&back) == NULL);
	CHECK(back.fix.table == TABLE_CURRENT);
	CHECK_STR(back.fix.fs, "");

	/* What decides is the partition's size. */
	s.fix.last_sec = 14845439;
	view.last_from_check = true;
	show(ACT_FIX, &s);
	picked_is(L"File system", L"fat32");
	text_is(L"Last sector", L"14845439");
	CHECK(find(L"From the last check") == find(L"Last sector"));
	CHECK(settings_ui_find(L"Run Check capacity first") == NULL);
	view.last_from_check = false;

	/* Without formatting, no label and no quick format. */
	label = find(L"Volume label");
	quick = find(L"Quick format");
	CHECK(IsWindowEnabled(label) && IsWindowEnabled(quick));
	tick(L"Format after fixing", false);
	CHECK(settings_ui_read(&back) == NULL);
	CHECK(!back.fix.format);
	CHECK(!IsWindowEnabled(label) && !IsWindowEnabled(quick));
	settings_ui_enable(false);
	CHECK(!IsWindowEnabled(find(L"Bootable")));
	settings_ui_enable(true);
	CHECK(IsWindowEnabled(find(L"Bootable")));
	CHECK(!IsWindowEnabled(label));

	type(L"Volume label", L"\u00c9T\u00c9");
	tick(L"Format after fixing", true);
	CHECK(settings_ui_read(&back) == NULL);
	CHECK_STR(back.fix.label, "\xc3\x89T\xc3\x89");
	drive.table = TABLE_CURRENT;
	drive.size = 16357785600ull;
}

static void test_brew(void)
{
	struct app_settings s, back;

	settings_defaults(&s);
	show(ACT_BREW, &s);
	picked_is(L"Reset between", L"Ask to replug");
	CHECK(ticked(L"Write blocks") && ticked(L"Read blocks"));
	CHECK(ticked(L"Suggest an f3fix command"));
	back = s;
	CHECK(settings_ui_read(&back) == NULL);
	CHECK(!memcmp(&back.brew, &s.brew, sizeof(s.brew)));
	pick(L"Reset between", L"Reset USB port");
	type(L"First block", L"10");
	type(L"Last block", L"20");
	CHECK(settings_ui_read(&back) == NULL);
	CHECK(back.brew.reset == RESET_USB);
	CHECK(back.brew.first_block == 10 && back.brew.last_block == 20);

	/* Off USB: only No reset, and the choice for USB drives is kept. */
	drive.bus = BUS_SATA;
	show(ACT_BREW, &back);
	picked_is(L"Reset between", L"No reset");
	CHECK(item_off(L"Reset between", L"Ask to replug"));
	CHECK(item_off(L"Reset between", L"Reset USB port"));
	CHECK(!item_off(L"Reset between", L"No reset"));
	CHECK(find(L"Only \"No reset\" works on this drive") ==
		find(L"Reset between"));
	CHECK(settings_ui_read(&back) == NULL);
	CHECK(back.brew.reset == RESET_USB);
	drive.bus = BUS_USB;
}

static void test_heights(void)
{
	struct app_settings s;
	RECT col = {21, 30, 250, 2000};
	enum action a;
	int dpi = ctl_dpi(parent);

	settings_defaults(&s);
	for (a = 0; a < ACT_COUNT; a++) {
		int h = settings_ui_height(parent, a, 229);

		settings_ui_show(parent, a, &s, &view);
		CHECK(h > ctl_scale(100, dpi) && h < ctl_scale(700, dpi));
		CHECK(settings_ui_place(&col) == 30 + h);
	}
	/* Nothing found: */
	CHECK(settings_ui_find(L"No such label") == NULL);
}

int main(void)
{
	printf("test_settings_ui\n");
	theme_set(THEME_DARK, NULL);
	make_parent();
	usb_drive();
	test_check();
	test_fill();
	test_speed();
	test_fix();
	test_brew();
	test_heights();
	DestroyWindow(parent);
	return check_report();
}
