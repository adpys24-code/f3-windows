/* The Drive dropdown: which drives it lists, and how. */

#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <stdlib.h>
#include <time.h>
#include <wchar.h>

#include "../check.h"
#include "wcheck.h"
#include "gui/ctl.h"
#include "gui/drivelist.h"
#include "gui/drives.h"
#include "gui/store.h"
#include "gui/theme.h"

/* STORAGE_BUS_TYPE values, from winioctl.h. */
enum {
	SBT_UNKNOWN = 0, SBT_SCSI = 1, SBT_ATAPI = 2, SBT_ATA = 3,
	SBT_USB = 7, SBT_RAID = 8, SBT_SATA = 11, SBT_SD = 12, SBT_MMC = 13,
	SBT_VIRTUAL = 14, SBT_FILE_VIRTUAL = 15, SBT_SPACES = 16,
	SBT_NVME = 17,
};

static struct drive make(int disk, enum bus bus, uint64_t size,
	const wchar_t *letters, const wchar_t *model)
{
	struct drive d;

	memset(&d, 0, sizeof(d));
	d.disk = disk;
	d.bus = bus;
	d.size = size;
	wcscpy(d.letters, letters);
	wcscpy(d.model, model);
	swprintf(d.serial, 64, L"SN%d", disk);
	return d;
}

static struct drive flash(void)
{
	struct drive d = make(7, BUS_USB, 16357785600ull, L"K",
		L"VendorCo ProductCode");

	d.removable = true;
	return d;
}

/* Noon, local time, on 15 June 2026. */
static int64_t noon(int days_before)
{
	struct tm tm;

	memset(&tm, 0, sizeof(tm));
	tm.tm_year = 2026 - 1900;
	tm.tm_mon = 5;
	tm.tm_mday = 15 - days_before;
	tm.tm_hour = 12;
	tm.tm_isdst = -1;
	return (int64_t)mktime(&tm);
}

static struct history_row row(enum action a, const char *verdict,
	int64_t when, uint64_t usable)
{
	struct history_row r;

	memset(&r, 0, sizeof(r));
	strcpy(r.key, "key");
	r.when = when;
	r.action = a;
	strcpy(r.verdict, verdict);
	r.usable = usable;
	r.announced = 67108864000ull;
	return r;
}

static void test_bus(void)
{
	CHECK(drive_bus_from(SBT_USB) == BUS_USB);
	CHECK(drive_bus_from(SBT_SD) == BUS_SD);
	CHECK(drive_bus_from(SBT_MMC) == BUS_SD);
	CHECK(drive_bus_from(SBT_SATA) == BUS_SATA);
	CHECK(drive_bus_from(SBT_ATA) == BUS_SATA);
	CHECK(drive_bus_from(SBT_NVME) == BUS_NVME);
	CHECK(drive_bus_from(SBT_VIRTUAL) == BUS_VIRTUAL);
	CHECK(drive_bus_from(SBT_FILE_VIRTUAL) == BUS_VIRTUAL);
	CHECK(drive_bus_from(SBT_SCSI) == BUS_OTHER);
	CHECK(drive_bus_from(SBT_RAID) == BUS_OTHER);
	CHECK(drive_bus_from(SBT_SPACES) == BUS_OTHER);
	CHECK(drive_bus_from(SBT_UNKNOWN) == BUS_OTHER);
	CHECK(drive_bus_from(-1) == BUS_OTHER);
	CHECK(drive_bus_from(1000) == BUS_OTHER);
}

static void test_listed(void)
{
	struct drive usb = flash();
	struct drive usb_hdd = make(10, BUS_USB, 2000398934016ull, L"N",
		L"WD Elements");
	struct drive sd = make(9, BUS_SD, 32010928128ull, L"M", L"SD card");
	struct drive sata = make(1, BUS_SATA, 2000398934016ull, L"D",
		L"Seagate ST2000DM");
	struct drive nvme = make(2, BUS_NVME, 500107862016ull, L"E", L"SSD");
	struct drive virt = make(11, BUS_VIRTUAL, 1073741824ull, L"V",
		L"Virtual disk");
	struct drive sys = make(0, BUS_NVME, 500107862016ull, L"C",
		L"Samsung SSD 970");
	struct drive sys_usb = flash();
	struct drive other = make(12, BUS_OTHER, 1073741824ull, L"", L"Reader");

	usb_hdd.seek_penalty = true;
	sd.removable = true;
	sys.is_system = true;
	sys_usb.is_system = true;

	CHECK(drive_listed(&usb, false) && drive_listed(&usb, true));
	CHECK(drive_listed(&usb_hdd, false));
	CHECK(drive_listed(&sd, false) && drive_listed(&sd, true));
	CHECK(!drive_listed(&sata, false) && drive_listed(&sata, true));
	CHECK(!drive_listed(&nvme, false) && drive_listed(&nvme, true));
	CHECK(!drive_listed(&virt, false) && drive_listed(&virt, true));
	CHECK(!drive_listed(&sys, false) && drive_listed(&sys, true));
	CHECK(!drive_listed(&sys_usb, false) && drive_listed(&sys_usb, true));
	CHECK(!drive_listed(&other, false) && drive_listed(&other, true));
	other.removable = true;
	CHECK(drive_listed(&other, false));

	CHECK(drive_enabled(&usb) && drive_enabled(&sata));
	CHECK(drive_enabled(&virt));
	CHECK(!drive_enabled(&sys) && !drive_enabled(&sys_usb));
}

static void tag_is(const struct drive *d, const struct history_row *last,
	const wchar_t *want, enum role want_color)
{
	wchar_t buf[64];
	enum role color = R_COUNT;

	drive_tag(d, last, noon(0), buf, 64, &color);
	CHECK_WSTR(buf, want);
	CHECK(color == want_color);
}

static void test_tag(void)
{
	struct drive usb = flash(), hdd = flash(), virt, sys;
	struct history_row good = row(ACT_CHECK, "good", noon(0) - 3 * 3600,
		16357785600ull);
	struct history_row fake = row(ACT_CHECK, "bad", noon(0) - 60,
		7600799744ull);
	struct history_row r;

	virt = make(11, BUS_VIRTUAL, 1073741824ull, L"V", L"Virtual disk");
	sys = make(0, BUS_NVME, 500107862016ull, L"C", L"Samsung SSD 970");
	sys.is_system = true;
	hdd.seek_penalty = true;

	tag_is(&usb, NULL, L"Not checked", R_FG2);
	tag_is(&hdd, NULL, L"Hard drive", R_WARN);
	tag_is(&virt, NULL, L"Virtual", R_FG2);
	tag_is(&sys, NULL, L"Windows is on this disk", R_FG2);

	tag_is(&usb, &good, L"Real, checked today", R_GOOD);
	tag_is(&usb, &fake, L"Fake, 7.60 GB real", R_BAD);
	r = row(ACT_CHECK, "good", noon(1), 1);
	tag_is(&usb, &r, L"Real, checked yesterday", R_GOOD);
	r = row(ACT_CHECK, "good", noon(1) + 11 * 3600 + 59 * 60, 1);
	tag_is(&usb, &r, L"Real, checked yesterday", R_GOOD);
	r = row(ACT_CHECK, "good", noon(5), 1);
	tag_is(&usb, &r, L"Real, checked 5 days ago", R_GOOD);
	r = row(ACT_CHECK, "good", noon(0) - 12 * 3600, 1);
	tag_is(&usb, &r, L"Real, checked today", R_GOOD);
	/* A clock set back: not in the future. */
	r = row(ACT_CHECK, "good", noon(-3), 1);
	tag_is(&usb, &r, L"Real, checked today", R_GOOD);

	r = row(ACT_CHECK, "limbo", noon(2), 1073741824ull);
	tag_is(&usb, &r, L"Fake, 1.07 GB real", R_BAD);
	r = row(ACT_CHECK, "wraparound", noon(2), 0);
	tag_is(&usb, &r, L"Fake, 0.00 GB real", R_BAD);
	r = row(ACT_FILL, "good", noon(0), 1);
	tag_is(&usb, &r, L"Real, checked today", R_GOOD);
	r = row(ACT_FILL, "bad", noon(0), 7600799744ull);
	tag_is(&usb, &r, L"Fake, 7.60 GB real", R_BAD);

	/* What the drive is comes before what's known of it. */
	tag_is(&hdd, &good, L"Real, checked today", R_GOOD);
	tag_is(&virt, &fake, L"Fake, 7.60 GB real", R_BAD);
	tag_is(&sys, &good, L"Windows is on this disk", R_FG2);
}

static void test_last_verdict(void)
{
	struct history_row rows[6];

	rows[0] = row(ACT_SPEED, "good", noon(0), 0);
	rows[1] = row(ACT_FIX, "good", noon(1), 0);
	rows[2] = row(ACT_CHECK, "stopped", noon(2), 0);
	rows[3] = row(ACT_CHECK, "failed", noon(3), 0);
	rows[4] = row(ACT_CHECK, "good", noon(4), 0);
	rows[5] = row(ACT_CHECK, "bad", noon(5), 0);

	CHECK(drive_last_verdict(rows, 6) == &rows[4]);
	CHECK(drive_last_verdict(rows, 4) == NULL);
	CHECK(drive_last_verdict(rows + 5, 1) == &rows[5]);
	CHECK(drive_last_verdict(rows, 0) == NULL);
	CHECK(drive_last_verdict(NULL, 0) == NULL);

	rows[1] = row(ACT_FILL, "bad", noon(1), 0);
	CHECK(drive_last_verdict(rows, 6) == &rows[1]);
	rows[1] = row(ACT_FILL, "stopped", noon(1), 0);
	CHECK(drive_last_verdict(rows, 6) == &rows[4]);
	rows[4] = row(ACT_CHECK, "", noon(4), 0);
	CHECK(drive_last_verdict(rows, 6) == &rows[5]);
	rows[5] = row(ACT_CHECK, "chain", noon(5), 0);
	CHECK(drive_last_verdict(rows, 6) == &rows[5]);
}

static void label_is(const struct drive *d, const wchar_t *want)
{
	wchar_t buf[128];

	drive_label(d, buf, 128);
	CHECK_WSTR(buf, want);
}

static void test_label(void)
{
	struct drive d = flash();
	wchar_t buf[10];

	label_is(&d, L"VendorCo ProductCode (K:) [16.36 GB] \u00b7 USB "
		L"\u00b7 Disk 7");
	wcscpy(d.letters, L"KL");
	label_is(&d, L"VendorCo ProductCode (K:, L:) [16.36 GB] \u00b7 USB "
		L"\u00b7 Disk 7");
	d.letters[0] = L'\0';
	label_is(&d, L"VendorCo ProductCode [16.36 GB] \u00b7 USB "
		L"\u00b7 Disk 7");
	d.model[0] = L'\0';
	label_is(&d, L"Unknown drive [16.36 GB] \u00b7 USB \u00b7 Disk 7");

	d = make(9, BUS_SD, 32010928128ull, L"M", L"SD card");
	label_is(&d, L"SD card (M:) [32.01 GB] \u00b7 Card reader "
		L"\u00b7 Disk 9");
	d = make(1, BUS_SATA, 2000398934016ull, L"D", L"Seagate ST2000DM");
	label_is(&d, L"Seagate ST2000DM (D:) [2.00 TB] \u00b7 SATA "
		L"\u00b7 Disk 1");
	d = make(0, BUS_NVME, 500107862016ull, L"C", L"Samsung SSD 970");
	label_is(&d, L"Samsung SSD 970 (C:) [500.11 GB] \u00b7 NVMe "
		L"\u00b7 Disk 0");
	d = make(11, BUS_VIRTUAL, 1073741824ull, L"V", L"Virtual disk");
	label_is(&d, L"Virtual disk (V:) [1.07 GB] \u00b7 Disk 11");
	d = make(12, BUS_OTHER, 1073741824ull, L"", L"Reader");
	label_is(&d, L"Reader [1.07 GB] \u00b7 Disk 12");

	d = flash();
	wmemset(buf, L'#', 10);
	drive_label(&d, buf, 9);
	CHECK(wcslen(buf) == 8);
	CHECK(buf[9] == L'#');
}

static void test_find(void)
{
	struct drive list[3], want;

	list[0] = make(1, BUS_USB, 1000, L"E", L"A");
	list[1] = make(2, BUS_USB, 2000, L"F", L"B");
	list[2] = make(3, BUS_USB, 3000, L"G", L"C");

	want = list[1];
	CHECK(drive_find(list, 3, &want) == 1);
	/* Plugged into another port: a new number and letter. */
	want.disk = 9;
	wcscpy(want.letters, L"Z");
	CHECK(drive_find(list, 3, &want) == 1);
	want.size = 2001;
	CHECK(drive_find(list, 3, &want) == -1);
	want = list[1];
	wcscpy(want.serial, L"other");
	CHECK(drive_find(list, 3, &want) == -1);
	want = list[1];
	wcscpy(want.model, L"other");
	CHECK(drive_find(list, 3, &want) == -1);
	CHECK(drive_find(list, 0, &list[0]) == -1);
	CHECK(drive_find(list, 3, NULL) == -1);
}

/* Two drives alike, by serial number, model and size: the disk number
 * tells them apart while both are plugged in.
 */
static void test_twins(void)
{
	struct drive list[3], want;

	list[0] = make(6, BUS_USB, 1000, L"E", L"A");
	list[1] = make(7, BUS_USB, 1000, L"F", L"A");
	list[2] = make(8, BUS_USB, 3000, L"G", L"C");
	wcscpy(list[1].serial, list[0].serial);

	want = list[1];
	CHECK(drive_find(list, 3, &want) == 1);
	want = list[0];
	CHECK(drive_find(list, 3, &want) == 0);
	/* Replugged as disk 9: the first of them. */
	want.disk = 9;
	CHECK(drive_find(list, 3, &want) == 0);

	CHECK(drive_twins(list, 3, &list[0]) == 2);
	CHECK(drive_twins(list, 3, &list[1]) == 2);
	CHECK(drive_twins(list, 3, &list[2]) == 1);
	want = list[2];
	want.size++;
	CHECK(drive_twins(list, 3, &want) == 0);
	CHECK(drive_twins(list, 3, NULL) == 0);

	/* The same drive: alike and the same disk. */
	want = list[1];
	CHECK(drive_same(&want, &list[1]));
	wcscpy(want.letters, L"Z");
	CHECK(drive_same(&want, &list[1]));
	CHECK(!drive_same(&list[0], &list[1]));
	want.size++;
	CHECK(!drive_same(&want, &list[1]));
	CHECK(!drive_same(NULL, &list[1]) && !drive_same(&want, NULL));
}

static void test_parse(void)
{
	static const char text[] =
		"# comment\r\n"
		"\r\n"
		"disk=7 bus=usb size=16357785600 letters=KL serial=01AB "
		"removable usb=480 usb3 hub color=red model=VendorCo  Code \r\n"
		"no disk here\n"
		"disk=3 bus=sata size=1000 hdd internal system model="
		"\xd0\xa4\xd0\xbb\xd0\xb5\xd1\x88\xd0\xba\xd0\xb0\n"
		"disk=4 bus=nvme size=2000\n"
		"disk=5 size=3000 bus=floppy";
	struct drive d[4];

	memset(d, 0x55, sizeof(d));
	CHECK(drives_parse(text, d, 4) == 4);
	CHECK(d[0].disk == 7 && d[0].bus == BUS_USB);
	CHECK_U64(d[0].size, 16357785600ull);
	CHECK_WSTR(d[0].letters, L"KL");
	CHECK_WSTR(d[0].serial, L"01AB");
	CHECK_WSTR(d[0].model, L"VendorCo  Code");
	CHECK(d[0].removable && !d[0].seek_penalty && !d[0].is_system);
	CHECK(d[0].conn.known && d[0].conn.usb_mbps == 480);
	CHECK(d[0].conn.device_usb3 && d[0].conn.via_hub);
	CHECK(!d[0].conn.internal);

	CHECK(d[1].disk == 3 && d[1].bus == BUS_SATA);
	CHECK(d[1].seek_penalty && d[1].is_system && !d[1].removable);
	CHECK(d[1].conn.known && d[1].conn.internal);
	CHECK(d[1].conn.usb_mbps == 0);
	CHECK_WSTR(d[1].model, L"\u0424\u043b\u0435\u0448\u043a\u0430");
	CHECK_WSTR(d[1].letters, L"");
	CHECK_WSTR(d[1].serial, L"");

	CHECK(d[2].disk == 4 && d[2].bus == BUS_NVME);
	CHECK(!d[2].conn.known);
	CHECK(d[3].disk == 5 && d[3].bus == BUS_OTHER);

	CHECK(drives_parse(text, d, 2) == 2);
	CHECK(drives_parse("", d, 4) == 0);
	CHECK(drives_parse(NULL, d, 4) == 0);
	/* A size is needed. */
	CHECK(drives_parse("disk=1 bus=usb\n", d, 4) == 0);
	/* The partition table: not known unless given. */
	CHECK(d[0].table == TABLE_CURRENT);
	CHECK(drives_parse("disk=1 size=1 table=gpt\ndisk=2 size=1 table=mbr\n"
		"disk=3 size=1 table=zip\n", d, 4) == 3);
	CHECK(d[0].table == TABLE_GPT && d[1].table == TABLE_MBR);
	CHECK(d[2].table == TABLE_CURRENT);
	/* Fields too long are cut. */
	CHECK(drives_parse("disk=1 size=1 letters=ABCDEFGHIJ\n", d, 4) == 1);
	CHECK_WSTR(d[0].letters, L"ABCDEFG");
}

/* tests/gui/fake-drives.txt, next to this file. */
static void fake_path(wchar_t *path, size_t n)
{
	char dir[MAX_PATH];
	char *slash;

	strcpy(dir, __FILE__);
	slash = strrchr(dir, '/');
	if (!slash)
		slash = strrchr(dir, '\\');
	if (slash)
		slash[1] = '\0';
	else
		dir[0] = '\0';
	swprintf(path, n, L"%hsfake-drives.txt", dir);
}

static void test_enumerate_fake(void)
{
	struct drive d[16];
	wchar_t path[MAX_PATH];
	size_t n, i;

	fake_path(path, MAX_PATH);
	drives_set_fake(path);
	n = drives_enumerate(d, 16);
	CHECK(n == 7);
	for (i = 1; i < n; i++)
		CHECK(d[i - 1].disk < d[i].disk);
	CHECK(d[0].disk == 0 && d[0].is_system && d[0].bus == BUS_NVME);
	CHECK(d[2].disk == 7);
	CHECK_WSTR(d[2].model, L"VendorCo ProductCode");
	CHECK(drives_enumerate(d, 3) == 3);

	drives_set_fake(L"C:\\no such folder\\no such file.txt");
	CHECK(drives_enumerate(d, 16) == 0);
	drives_set_fake(NULL);
}

/* The disk that holds the Windows folder, from the real drives. */
static int system_disk(const struct drive *d, size_t n)
{
	size_t i;

	for (i = 0; i < n; i++)
		if (d[i].is_system)
			return d[i].disk;
	return -1;
}

static void test_enumerate_real(void)
{
	struct drive d[32];
	wchar_t windir[MAX_PATH];
	size_t n, i;
	int sys;
	bool letter = false;

	GetSystemWindowsDirectoryW(windir, MAX_PATH);
	n = drives_enumerate(d, 32);
	CHECK(n >= 1);
	sys = system_disk(d, n);
	CHECK(sys >= 0);
	for (i = 0; i < n; i++) {
		CHECK(d[i].size > 0);
		if (i > 0)
			CHECK(d[i - 1].disk < d[i].disk);
		if (d[i].disk == sys && wcschr(d[i].letters, windir[0]))
			letter = true;
		/* Windows boots from a partition. */
		if (d[i].disk == sys)
			CHECK(d[i].table == TABLE_MBR || d[i].table == TABLE_GPT);
	}
	CHECK(letter);
	printf("  %u drives; Windows is on disk %d\n", (unsigned int)n, sys);
}

static void test_folder_on_disk(void)
{
	struct drive d[32];
	wchar_t windir[MAX_PATH], path[MAX_PATH], temp[MAX_PATH];
	wchar_t subst[] = L"?:";
	DWORD used = GetLogicalDrives();
	int sys, i;

	GetSystemWindowsDirectoryW(windir, MAX_PATH);
	sys = system_disk(d, drives_enumerate(d, 32));

	CHECK(folder_on_disk(windir, sys));
	CHECK(!folder_on_disk(windir, 99));
	swprintf(path, MAX_PATH, L"%ls\\no such folder", windir);
	CHECK(folder_on_disk(path, sys));
	swprintf(path, MAX_PATH, L"%lc:\\", windir[0]);
	CHECK(folder_on_disk(path, sys));
	CHECK(!folder_on_disk(L"", sys));
	CHECK(!folder_on_disk(NULL, sys));

	/* A subst drive: on the disk of the folder it stands for. */
	for (i = 25; i >= 3 && (used & 1u << i); i--)
		;
	CHECK(i >= 3);
	subst[0] = (wchar_t)(L'A' + i);
	CHECK(DefineDosDeviceW(0, subst, windir));
	swprintf(path, MAX_PATH, L"%ls\\System32", subst);
	CHECK(folder_on_disk(path, sys));
	CHECK(!folder_on_disk(path, 99));
	DefineDosDeviceW(DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE,
		subst, windir);

	/* A folder whose name isn't ASCII. */
	GetTempPathW(MAX_PATH, temp);
	swprintf(path, MAX_PATH, L"%lsf3 \u0442\u0435\u0441\u0442", temp);
	CreateDirectoryW(path, NULL);
	if (towupper(temp[0]) == towupper(windir[0]))
		CHECK(folder_on_disk(path, sys));
	CHECK(!folder_on_disk(path, 99));
	RemoveDirectoryW(path);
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

static void item_is(HWND drop, int i, const struct drive *d)
{
	wchar_t text[256], want[256];

	SendMessageW(drop, CB_GETLBTEXT, (WPARAM)i, (LPARAM)text);
	drive_label(d, want, 256);
	CHECK_WSTR(text, want);
}

static void test_fill(void)
{
	struct drive d[16], keep;
	wchar_t path[MAX_PATH], dir[MAX_PATH];
	struct history_row r;
	HWND parent, drop;
	int map[16];
	size_t n;
	int sel, i;
	enum role role;
	bool disabled;
	const wchar_t *tag;

	/* A history of its own. */
	GetTempPathW(MAX_PATH, dir);
	wcscat(dir, L"f3-test-drivelist");
	CreateDirectoryW(dir, NULL);
	store_set_dir(dir);

	fake_path(path, MAX_PATH);
	drives_set_fake(path);
	n = drives_enumerate(d, 16);
	drives_set_fake(NULL);
	CHECK(n == 7);

	/* Disk 8 was found fake. */
	memset(&r, 0, sizeof(r));
	store_drive_key(d[3].serial, d[3].model, d[3].size, r.key,
		sizeof(r.key));
	r.when = (int64_t)time(NULL);
	r.action = ACT_CHECK;
	strcpy(r.verdict, "bad");
	r.usable = 7600799744ull;
	r.announced = d[3].size;
	CHECK(d[3].disk == 8);
	CHECK(store_add_history(&r));

	parent = make_parent();
	drop = ctl_create(parent, 1, LOOK_DROP, NULL);

	/* USB drives and the card. */
	sel = drives_fill(drop, d, n, false, NULL, (int64_t)time(NULL), map);
	CHECK(SendMessageW(drop, CB_GETCOUNT, 0, 0) == 4);
	CHECK(sel == 0);
	CHECK(SendMessageW(drop, CB_GETCURSEL, 0, 0) == 0);
	CHECK(map[0] == 2 && map[1] == 3 && map[2] == 4 && map[3] == 5);
	for (i = 0; i < 4; i++)
		item_is(drop, i, &d[map[i]]);
	tag = ctl_drop_item(drop, 1, &role, &disabled);
	CHECK_WSTR(tag, L"Fake, 7.60 GB real");
	CHECK(role == R_BAD && !disabled);
	tag = ctl_drop_item(drop, 0, &role, &disabled);
	CHECK_WSTR(tag, L"Not checked");
	tag = ctl_drop_item(drop, 3, &role, &disabled);
	CHECK_WSTR(tag, L"Hard drive");
	CHECK(role == R_WARN);

	/* The selection is kept, by serial number, model and size. */
	keep = d[4];
	keep.disk = 42;
	sel = drives_fill(drop, d, n, false, &keep, (int64_t)time(NULL), map);
	CHECK(sel == 2 && map[sel] == 4);
	CHECK(SendMessageW(drop, CB_GETCURSEL, 0, 0) == 2);

	/* Show all drives: the others after them, Windows's last. */
	sel = drives_fill(drop, d, n, true, &keep, (int64_t)time(NULL), map);
	CHECK(SendMessageW(drop, CB_GETCOUNT, 0, 0) == 7);
	CHECK(sel == 2);
	CHECK(map[4] == 1 && map[5] == 6 && map[6] == 0);
	for (i = 0; i < 7; i++)
		item_is(drop, i, &d[map[i]]);
	tag = ctl_drop_item(drop, 6, &role, &disabled);
	CHECK_WSTR(tag, L"Windows is on this disk");
	CHECK(disabled);
	tag = ctl_drop_item(drop, 5, &role, &disabled);
	CHECK_WSTR(tag, L"Virtual");
	CHECK(!disabled);

	/* The Windows disk is never selected, and nothing else is in its
	 * place.
	 */
	sel = drives_fill(drop, d, n, true, &d[0], (int64_t)time(NULL), map);
	CHECK(sel == -1);
	CHECK(SendMessageW(drop, CB_GETCURSEL, 0, 0) == CB_ERR);
	/* The drive is gone: no other drive takes its place. */
	keep = d[4];
	keep.size++;
	sel = drives_fill(drop, d, n, false, &keep, (int64_t)time(NULL), map);
	CHECK(sel == -1);
	CHECK(SendMessageW(drop, CB_GETCURSEL, 0, 0) == CB_ERR);
	/* None was selected: the first one. */
	sel = drives_fill(drop, d, n, false, NULL, (int64_t)time(NULL), map);
	CHECK(sel == 0);

	/* Nothing to list. */
	sel = drives_fill(drop, d, 1, false, NULL, (int64_t)time(NULL), map);
	CHECK(sel == -1);
	CHECK(SendMessageW(drop, CB_GETCOUNT, 0, 0) == 0);
	CHECK(SendMessageW(drop, CB_GETCURSEL, 0, 0) == CB_ERR);
	sel = drives_fill(drop, d, 1, true, NULL, (int64_t)time(NULL), map);
	CHECK(sel == -1);
	CHECK(SendMessageW(drop, CB_GETCOUNT, 0, 0) == 1);
	CHECK(ctl_drop_item(drop, 1, &role, &disabled) == NULL);

	DestroyWindow(parent);
	swprintf(path, MAX_PATH, L"%ls\\history.tsv", dir);
	DeleteFileW(path);
	RemoveDirectoryW(dir);
}

int main(void)
{
	printf("test_drivelist\n");
	test_bus();
	test_listed();
	test_tag();
	test_last_verdict();
	test_label();
	test_find();
	test_twins();
	test_parse();
	test_enumerate_fake();
	test_enumerate_real();
	test_folder_on_disk();
	test_fill();
	return check_report();
}
