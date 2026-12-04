/* After a run (A§Actions): Fill and verify's test files deleted. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "../check.h"
#include "gui/postrun.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static wchar_t dir[MAX_PATH];

static void touch(const wchar_t *name)
{
	wchar_t path[MAX_PATH];
	FILE *f;

	swprintf(path, MAX_PATH, L"%ls\\%ls", dir, name);
	f = _wfopen(path, L"wb");
	CHECK(f != NULL);
	if (f)
		fclose(f);
}

static bool exists(const wchar_t *name)
{
	wchar_t path[MAX_PATH];

	swprintf(path, MAX_PATH, L"%ls\\%ls", dir, name);
	return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

/* An empty folder of its own in %TEMP%. */
static void make_dir(void)
{
	wchar_t tmp[MAX_PATH];

	GetTempPathW(MAX_PATH, tmp);
	swprintf(dir, MAX_PATH, L"%lsf3-test-postrun-%lu", tmp,
		GetCurrentProcessId());
	CHECK(CreateDirectoryW(dir, NULL));
}

static void remove_dir(void)
{
	static const wchar_t *const left[] = {
		L"1.h2w", L"2.h2w", L"3.h2w", L"10.h2w", L"notes.txt",
		L"2x.h2w", L"x.h2w", L"5.h2w.txt",
	};
	wchar_t path[MAX_PATH];
	size_t i;

	for (i = 0; i < sizeof(left) / sizeof(left[0]); i++) {
		swprintf(path, MAX_PATH, L"%ls\\%ls", dir, left[i]);
		DeleteFileW(path);
	}
	swprintf(path, MAX_PATH, L"%ls\\4.h2w", dir);
	RemoveDirectoryW(path);
	CHECK(RemoveDirectoryW(dir));
}

/* The brief's case: 2-3 of 1-3, beside a file of the user's. */
static void test_range(void)
{
	make_dir();
	touch(L"1.h2w");
	touch(L"2.h2w");
	touch(L"3.h2w");
	touch(L"notes.txt");
	CHECK(postrun_delete_files(dir, 2, 3) == 2);
	CHECK(exists(L"1.h2w"));
	CHECK(!exists(L"2.h2w") && !exists(L"3.h2w"));
	CHECK(exists(L"notes.txt"));
	remove_dir();
}

/* No end: every NUM.h2w from first on; nothing that only looks like one. */
static void test_no_end(void)
{
	wchar_t sub[MAX_PATH];

	make_dir();
	touch(L"1.h2w");
	touch(L"2.h2w");
	touch(L"10.h2w");
	touch(L"2x.h2w");
	touch(L"x.h2w");
	touch(L"5.h2w.txt");
	swprintf(sub, MAX_PATH, L"%ls\\4.h2w", dir);
	CHECK(CreateDirectoryW(sub, NULL));
	CHECK(postrun_delete_files(dir, 2, -1) == 2);
	CHECK(exists(L"1.h2w") && !exists(L"2.h2w") && !exists(L"10.h2w"));
	CHECK(exists(L"2x.h2w") && exists(L"x.h2w") &&
		exists(L"5.h2w.txt") && exists(L"4.h2w"));
	remove_dir();
}

/* A drive's root, written as "K:\". */
static void test_trailing_slash(void)
{
	wchar_t slash[MAX_PATH];

	make_dir();
	touch(L"1.h2w");
	swprintf(slash, MAX_PATH, L"%ls\\", dir);
	CHECK(postrun_delete_files(slash, 1, -1) == 1);
	CHECK(!exists(L"1.h2w"));
	remove_dir();
}

static void test_missing(void)
{
	CHECK(postrun_delete_files(L"Z:\\no\\such\\folder", 1, -1) == 0);
}

/* Fill and verify deletes after the run and after a stop; Fix capacity
 * formats only after f3fix did its work.
 */
/* The format step formats only the partition f3fix wrote, on the one
 * drive alike the fixed one.
 */
static struct drive alike(int disk, const wchar_t *serial)
{
	struct drive d;

	memset(&d, 0, sizeof(d));
	d.disk = disk;
	d.size = 67108864000ull;
	wcscpy(d.model, L"Generic Flash Disk");
	wcscpy(d.serial, serial);
	return d;
}

static void test_check_volume(void)
{
	struct drive fixed = alike(8, L"FAKE0008"), list[3];
	/* f3fix --first-sec=2048 --last-sec=14845311, 512-byte sectors. */
	struct postrun_volume v = {1, 8, 2048ull * 512,
		(14845311ull - 2048 + 1) * 512};

	list[0] = alike(7, L"OTHER");
	list[1] = fixed;
	CHECK(postrun_check_volume(&fixed, list, 2, &v, 2048, 14845311,
		512) == VOL_OK);
	/* 4096-byte sectors. */
	v.offset = 2048ull * 4096;
	v.length = (14845311ull - 2048 + 1) * 4096;
	CHECK(postrun_check_volume(&fixed, list, 2, &v, 2048, 14845311,
		4096) == VOL_OK);
	CHECK(postrun_check_volume(&fixed, list, 2, &v, 2048, 14845311,
		512) == VOL_WAIT);

	/* The old volume, before Windows reads the new table: the whole
	 * announced size.
	 */
	v.offset = 2048ull * 512;
	v.length = fixed.size - 2048ull * 512;
	CHECK(postrun_check_volume(&fixed, list, 2, &v, 2048, 14845311,
		512) == VOL_WAIT);
	v.length = (14845311ull - 2048 + 1) * 512;
	v.offset = 4096ull * 512;
	CHECK(postrun_check_volume(&fixed, list, 2, &v, 2048, 14845311,
		512) == VOL_WAIT);
	v.offset = 2048ull * 512;

	/* Another drive's volume, or one across two disks. */
	v.disk = 7;
	CHECK(postrun_check_volume(&fixed, list, 2, &v, 2048, 14845311,
		512) == VOL_WAIT);
	v.disk = 8;
	v.disks = 2;
	CHECK(postrun_check_volume(&fixed, list, 2, &v, 2048, 14845311,
		512) == VOL_WAIT);
	v.disks = 1;
	/* The drive is gone, or replugged as another disk. */
	CHECK(postrun_check_volume(&fixed, list, 1, &v, 2048, 14845311,
		512) == VOL_WAIT);
	list[0] = alike(9, L"FAKE0008");
	v.disk = 9;
	CHECK(postrun_check_volume(&fixed, list, 1, &v, 2048, 14845311,
		512) == VOL_OK);

	/* A drive alike is plugged in too: neither is formatted. */
	list[1] = fixed;
	list[2] = alike(5, L"OTHER");
	CHECK(postrun_check_volume(&fixed, list, 3, &v, 2048, 14845311,
		512) == VOL_TWIN);
	v.disk = 8;
	CHECK(postrun_check_volume(&fixed, list, 3, &v, 2048, 14845311,
		512) == VOL_TWIN);
}

/* Windows' own volume and disk, read with no access rights, as the
 * format step reads the drive's new volume.
 */
static void test_real_volume(void)
{
	wchar_t win[MAX_PATH];
	struct postrun_volume v;
	unsigned int sector;

	memset(&v, 0, sizeof(v));
	CHECK(GetWindowsDirectoryW(win, MAX_PATH) > 0);
	CHECK(postrun_volume_place(win[0], &v));
	CHECK(v.disks >= 1 && v.disk >= 0 && v.length > 0);
	sector = postrun_sector_size(v.disk);
	CHECK(sector == 512 || sector == 4096);
	CHECK(postrun_sector_size(9999) == 0);
}

static void test_due(void)
{
	struct run_plan p = { 0 };

	p.post = POST_DELETE_FILES;
	CHECK(postrun_due(&p, 0) && postrun_due(&p, 130) &&
		postrun_due(&p, 1) && !postrun_due(&p, -1));
	p.post = POST_FORMAT;
	CHECK(postrun_due(&p, 0) && !postrun_due(&p, 1) &&
		!postrun_due(&p, 130));
	p.post = POST_NONE;
	CHECK(!postrun_due(&p, 0));
}

/* What the thread told, in order. */
static struct {
	WPARAM	what[16];
	char	step[16], log[2][128];
	int	n, nlog;
	LPARAM	done;
} told;

static LRESULT CALLBACK hear(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
	if (msg != WM_APP_POSTRUN)
		return DefWindowProcW(w, msg, wp, lp);
	if (told.n < 16)
		told.what[told.n++] = wp;
	if (wp == PR_STEP)
		snprintf(told.step, sizeof(told.step), "%s", (const char *)lp);
	if (wp == PR_LOG) {
		if (told.nlog < 2)
			snprintf(told.log[told.nlog++], 128, "%s",
				(const char *)lp);
		free((void *)lp);
	}
	if (wp == PR_DONE)
		told.done = lp;
	return 0;
}

/* The steps on their thread: the step, a line for the log, the end. */
static void test_thread(void)
{
	WNDCLASSW wc = { 0 };
	struct run_plan p = { 0 };
	struct drive d = { 0 };
	HWND w;
	MSG m;

	wc.lpfnWndProc = hear;
	wc.hInstance = GetModuleHandleW(NULL);
	wc.lpszClassName = L"F3TestPostrun";
	RegisterClassW(&wc);
	w = CreateWindowW(wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE,
		NULL, wc.hInstance, NULL);
	CHECK(w != NULL);

	make_dir();
	touch(L"1.h2w");
	touch(L"2.h2w");
	p.post = POST_DELETE_FILES;
	WideCharToMultiByte(CP_UTF8, 0, dir, -1, p.folder, sizeof(p.folder),
		NULL, NULL);
	p.first_file = 1;
	p.last_file = -1;
	CHECK(postrun_start(w, &p, &d));
	/* One at a time. */
	CHECK(!postrun_start(w, &p, &d));
	while (!told.n || told.what[told.n - 1] != PR_DONE) {
		if (GetMessageW(&m, NULL, 0, 0) <= 0)
			break;
		DispatchMessageW(&m);
	}
	postrun_finish();
	CHECK(told.n == 3 && told.what[0] == PR_STEP &&
		told.what[1] == PR_LOG && told.what[2] == PR_DONE);
	CHECK(!strcmp(told.step, "delete-files"));
	CHECK(!strcmp(told.log[0], "Deleted 2 .h2w test files."));
	CHECK(told.done == PR_OK);
	CHECK(!exists(L"1.h2w") && !exists(L"2.h2w"));
	remove_dir();

	/* And again, once the last is finished. */
	make_dir();
	memset(&told, 0, sizeof(told));
	CHECK(postrun_start(w, &p, &d));
	while (!told.n || told.what[told.n - 1] != PR_DONE) {
		if (GetMessageW(&m, NULL, 0, 0) <= 0)
			break;
		DispatchMessageW(&m);
	}
	postrun_finish();
	CHECK(!strcmp(told.log[0], "Deleted 0 .h2w test files."));
	remove_dir();
	DestroyWindow(w);
}

int main(void)
{
	printf("test_postrun\n");
	test_range();
	test_no_end();
	test_trailing_slash();
	test_missing();
	test_check_volume();
	test_real_volume();
	test_due();
	test_thread();
	return check_report();
}
