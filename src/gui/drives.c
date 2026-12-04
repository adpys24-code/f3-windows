/* The drives Windows has, and the Drive dropdown. */

#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <winioctl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wctype.h>

#include "ctl.h"
#include "drives.h"
#include "store.h"
#include "win/windisk.h"

#define MAX_DISKS	128
/* Larger fake lists aren't ours. */
#define FAKE_MAX	(64 << 10)
/* The history rows looked at for a drive's tag. */
#define TAG_ROWS	256
/* Room for paths, whatever their length. */
#define PATH_N		32768

static wchar_t *fake_path;

void drives_set_fake(const wchar_t *path)
{
	free(fake_path);
	fake_path = path ? _wcsdup(path) : NULL;
}

static size_t read_fake(struct drive *out, size_t max)
{
	FILE *f = _wfopen(fake_path, L"rb");
	char *text;
	size_t len, n = 0;

	if (!f)
		return 0;
	text = malloc(FAKE_MAX + 1);
	if (text) {
		len = fread(text, 1, FAKE_MAX, f);
		text[len] = '\0';
		n = drives_parse(text, out, max);
		free(text);
	}
	fclose(f);
	return n;
}

/* The disks the volume at path lies on, at most max of them. */
static int volume_disks(const wchar_t *path, int *disks, int max)
{
	union {
		VOLUME_DISK_EXTENTS	extents;
		char			buf[sizeof(VOLUME_DISK_EXTENTS) +
			31 * sizeof(DISK_EXTENT)];
	} u;
	HANDLE v;
	DWORD bytes, i;
	BOOL ok;
	int n = 0;

	v = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
		OPEN_EXISTING, 0, NULL);
	if (v == INVALID_HANDLE_VALUE)
		return 0;
	ok = DeviceIoControl(v, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, NULL, 0,
		&u, sizeof(u), &bytes, NULL);
	CloseHandle(v);
	if (!ok)
		return 0;
	for (i = 0; i < u.extents.NumberOfDiskExtents && n < max; i++)
		disks[n++] = (int)u.extents.Extents[i].DiskNumber;
	return n;
}

static bool volume_on(const wchar_t *path, int disk)
{
	int disks[32];
	int i, n = volume_disks(path, disks, 32);

	for (i = 0; i < n; i++)
		if (disks[i] == disk)
			return true;
	return false;
}

/* A drive letter made by subst: what it stands for, without \??\. */
static bool subst_target(wchar_t letter, wchar_t *target, DWORD n)
{
	wchar_t dev[3] = {letter, L':', L'\0'};

	return QueryDosDeviceW(dev, target, n) &&
		!wcsncmp(target, L"\\??\\", 4);
}

static bool on_disk(const wchar_t *folder, int disk, int depth)
{
	wchar_t *full, *next;
	wchar_t mount[MAX_PATH + 1], guid[64], target[MAX_PATH];
	DWORD len;
	bool found = false;

	if (!folder[0] || depth > 8)
		return false;
	full = malloc(2 * PATH_N * sizeof(*full));
	if (!full)
		return false;
	next = full + PATH_N;

	len = GetFullPathNameW(folder, PATH_N, full, NULL);
	if (!len || len >= PATH_N)
		goto out;
	if (iswalpha(full[0]) && full[1] == L':' &&
			subst_target(full[0], target, MAX_PATH)) {
		swprintf(next, PATH_N, L"%ls%ls", target + 4, full + 2);
		found = on_disk(next, disk, depth + 1);
		goto out;
	}

	if (!GetVolumePathNameW(full, mount, MAX_PATH + 1) ||
			!GetVolumeNameForVolumeMountPointW(mount, guid, 64))
		goto out;
	/* Without its last backslash, the name opens the volume. */
	len = (DWORD)wcslen(guid);
	if (len && guid[len - 1] == L'\\')
		guid[len - 1] = L'\0';
	found = volume_on(guid, disk);
out:
	free(full);
	return found;
}

bool drives_letter_on(wchar_t letter, int disk)
{
	wchar_t dev[] = L"\\\\.\\?:";

	if (letter < L'A' || letter > L'Z' ||
			!(GetLogicalDrives() & 1u << (letter - L'A')))
		return false;
	dev[4] = letter;
	return volume_on(dev, disk);
}

bool folder_on_disk(const wchar_t *folder, int disk)
{
	return folder && on_disk(folder, disk, 0);
}

/* ANSI from the storage descriptor. */
static void wide(const char *s, wchar_t *dst, int n)
{
	if (!MultiByteToWideChar(CP_ACP, 0, s, -1, dst, n))
		dst[0] = L'\0';
	dst[n - 1] = L'\0';
}

static bool seek_penalty(HANDLE h)
{
	STORAGE_PROPERTY_QUERY q;
	DEVICE_SEEK_PENALTY_DESCRIPTOR sp;
	DWORD bytes;

	memset(&q, 0, sizeof(q));
	memset(&sp, 0, sizeof(sp));
	q.PropertyId = StorageDeviceSeekPenaltyProperty;
	q.QueryType = PropertyStandardQuery;
	return DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof(q),
		&sp, sizeof(sp), &bytes, NULL) && bytes >= sizeof(sp) &&
		sp.IncursSeekPenalty;
}

static enum table_type partition_table(HANDLE h)
{
	union {
		DRIVE_LAYOUT_INFORMATION_EX	layout;
		char	buf[sizeof(DRIVE_LAYOUT_INFORMATION_EX) +
			127 * sizeof(PARTITION_INFORMATION_EX)];
	} *u = malloc(sizeof(*u));
	enum table_type t = TABLE_CURRENT;
	DWORD bytes;

	if (u && DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_LAYOUT_EX, NULL, 0,
			u, sizeof(*u), &bytes, NULL)) {
		if (u->layout.PartitionStyle == PARTITION_STYLE_MBR)
			t = TABLE_MBR;
		else if (u->layout.PartitionStyle == PARTITION_STYLE_GPT)
			t = TABLE_GPT;
	}
	free(u);
	return t;
}

/* The disk's size, name and kind; false when it has no media. */
static bool read_drive(int number, struct drive *d)
{
	union {
		DISK_GEOMETRY_EX	geo;
		char			buf[256];
	} u;
	struct wd_identity id;
	wchar_t path[32], vendor[64], product[64];
	HANDLE h;
	DWORD bytes;
	BOOL ok;

	memset(d, 0, sizeof(*d));
	swprintf(path, 32, L"\\\\.\\PhysicalDrive%d", number);
	/* No access rights: the user needn't be an administrator. */
	h = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
		OPEN_EXISTING, 0, NULL);
	if (h == INVALID_HANDLE_VALUE)
		return false;
	ok = DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, NULL, 0,
		&u, sizeof(u), &bytes, NULL);
	if (!ok || u.geo.DiskSize.QuadPart <= 0) {
		CloseHandle(h);
		return false;
	}
	if (wd_get_identity(h, &id))
		memset(&id, 0, sizeof(id));
	d->seek_penalty = seek_penalty(h);
	d->table = partition_table(h);
	CloseHandle(h);

	d->disk = number;
	d->size = (uint64_t)u.geo.DiskSize.QuadPart;
	d->bus = drive_bus_from(id.bus_type);
	d->removable = id.removable_media;
	wide(id.vendor, vendor, 64);
	wide(id.product, product, 64);
	wide(id.serial, d->serial, 64);
	/* "Samsung" "Samsung SSD 970": the product says it all. */
	if (!vendor[0] || !wcsncmp(product, vendor, wcslen(vendor)))
		swprintf(d->model, 64, L"%ls", product);
	else if (!product[0])
		swprintf(d->model, 64, L"%ls", vendor);
	else
		swprintf(d->model, 64, L"%ls %ls", vendor, product);

	if (!conn_detect(number, &d->conn) && d->bus != BUS_USB &&
			d->bus != BUS_VIRTUAL &&
			(d->bus != BUS_OTHER || !d->removable))
		d->conn.known = d->conn.internal = true;
	return true;
}

static struct drive *drive_numbered(struct drive *d, size_t n, int disk)
{
	size_t i;

	for (i = 0; i < n; i++)
		if (d[i].disk == disk)
			return &d[i];
	return NULL;
}

/* The drive letters of each disk, and the disk Windows is on. */
static void add_volumes(struct drive *d, size_t n)
{
	DWORD used = GetLogicalDrives();
	wchar_t windir[MAX_PATH], target[MAX_PATH];
	int disks[32];
	int letter, i, count;

	for (letter = 0; letter < 26; letter++) {
		wchar_t root[] = L"?:\\", dev[] = L"\\\\.\\?:";
		UINT type;

		if (!(used & 1u << letter))
			continue;
		root[0] = dev[4] = (wchar_t)(L'A' + letter);
		type = GetDriveTypeW(root);
		if ((type != DRIVE_FIXED && type != DRIVE_REMOVABLE) ||
				subst_target(root[0], target, MAX_PATH))
			continue;
		count = volume_disks(dev, disks, 32);
		for (i = 0; i < count; i++) {
			struct drive *on = drive_numbered(d, n, disks[i]);
			size_t len = on ? wcslen(on->letters) : 7;

			if (len < 7) {
				on->letters[len] = root[0];
				on->letters[len + 1] = L'\0';
			}
		}
	}

	if (GetSystemWindowsDirectoryW(windir, MAX_PATH) >= 2 &&
			windir[1] == L':') {
		wchar_t dev[] = L"\\\\.\\?:";

		dev[4] = windir[0];
		count = volume_disks(dev, disks, 32);
		for (i = 0; i < count; i++) {
			struct drive *on = drive_numbered(d, n, disks[i]);

			if (on)
				on->is_system = true;
		}
	}
}

static int by_number(const void *a, const void *b)
{
	int x = *(const int *)a, y = *(const int *)b;

	return (x > y) - (x < y);
}

static int by_disk(const void *a, const void *b)
{
	return by_number(&((const struct drive *)a)->disk,
		&((const struct drive *)b)->disk);
}

size_t drives_enumerate(struct drive *out, size_t max)
{
	int numbers[MAX_DISKS];
	size_t count, i, n = 0;

	if (fake_path) {
		n = read_fake(out, max);
	} else {
		count = wd_list_disks(numbers, MAX_DISKS);
		if (count > MAX_DISKS)
			count = MAX_DISKS;
		qsort(numbers, count, sizeof(numbers[0]), by_number);
		for (i = 0; i < count && n < max; i++)
			if (read_drive(numbers[i], &out[n]))
				n++;
		add_volumes(out, n);
	}
	qsort(out, n, sizeof(*out), by_disk);
	return n;
}

/* The order of the dropdown: the drives it lists anyway, then the
 * others, then the one Windows is on.
 */
static int group(const struct drive *d)
{
	return d->is_system ? 2 : drive_listed(d, false) ? 0 : 1;
}

int drives_fill(HWND drop, const struct drive *d, size_t n, bool show_all,
	const struct drive *keep, int64_t now, int *map)
{
	struct history_row *rows = malloc(TAG_ROWS * sizeof(*rows));
	wchar_t label[256], tag[64];
	char key[256];
	int pass, item, sel = -1, first = -1;
	size_t i, found;
	enum role role;

	ctl_drop_clear(drop);
	for (pass = 0; pass < 3; pass++) {
		for (i = 0; i < n; i++) {
			if (group(&d[i]) != pass ||
					!drive_listed(&d[i], show_all))
				continue;
			store_drive_key(d[i].serial, d[i].model, d[i].size,
				key, sizeof(key));
			found = rows ? store_history_for(key, rows, TAG_ROWS) : 0;
			drive_tag(&d[i], drive_last_verdict(rows, found), now,
				tag, 64, &role);
			drive_label(&d[i], label, 256);
			item = ctl_drop_add(drop, label, tag, role,
				!drive_enabled(&d[i]));
			if (item < 0)
				continue;
			map[item] = (int)i;
			if (!drive_enabled(&d[i]))
				continue;
			if (first < 0)
				first = item;
			if (sel < 0 && drive_find(&d[i], 1, keep) == 0)
				sel = item;
		}
	}
	free(rows);

	/* A drive that's gone isn't replaced by another: the run can't
	 * start on a drive the user didn't pick.
	 */
	if (sel < 0 && !keep)
		sel = first;
	SendMessageW(drop, CB_SETCURSEL, (WPARAM)sel, 0);
	return sel;
}
