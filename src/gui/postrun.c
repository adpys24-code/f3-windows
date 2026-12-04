/* The app's own steps after the tools (A§Actions, A§Inside). */

#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <process.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <winioctl.h>

#include "drives.h"
#include "postrun.h"
#include "store.h"

/* In ms: how often the new volume is looked for. */
#define POLL_MS		500
/* In s: how long it's waited for before a replug is asked for. */
#define VOLUME_WAIT	30
#define MAX_DRIVES	64
#define PATH_W		1024

/* Deleting */

/* f3's own test file names: digits, then ".h2w". */
static bool test_file(const wchar_t *name, int64_t *num)
{
	int64_t n = 0;
	int digits = 0;

	for (; *name >= L'0' && *name <= L'9'; name++, digits++) {
		if (digits >= 18)
			return false;
		n = n * 10 + (*name - L'0');
	}
	if (!digits || wcscmp(name, L".h2w"))
		return false;
	*num = n;
	return true;
}

/* The test files in range: deleted, or only counted. */
static int walk(const wchar_t *folder, int64_t first, int64_t last, bool del)
{
	wchar_t pattern[PATH_W], path[PATH_W];
	WIN32_FIND_DATAW fd;
	HANDLE h;
	size_t len = wcslen(folder);
	const wchar_t *sep = len && (folder[len - 1] == L'\\' ||
		folder[len - 1] == L'/') ? L"" : L"\\";
	int64_t num;
	int n = 0;

	swprintf(pattern, PATH_W, L"%ls%ls*.h2w", folder, sep);
	h = FindFirstFileW(pattern, &fd);
	if (h == INVALID_HANDLE_VALUE)
		return 0;
	do {
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ||
				!test_file(fd.cFileName, &num) || num < first ||
				(last >= 0 && num > last))
			continue;
		swprintf(path, PATH_W, L"%ls%ls%ls", folder, sep, fd.cFileName);
		if (!del || DeleteFileW(path))
			n++;
	} while (FindNextFileW(h, &fd));
	FindClose(h);
	return n;
}

int postrun_delete_files(const wchar_t *folder, int64_t first, int64_t last)
{
	return walk(folder, first, last, true);
}

/* Waiting for the volume */

int postrun_check_volume(const struct drive *d, const struct drive *list,
	size_t n, const struct postrun_volume *v, int64_t first, int64_t last,
	unsigned int sector)
{
	const struct drive *on = NULL;
	size_t i;

	if (drive_twins(list, n, d) > 1)
		return VOL_TWIN;
	if (v->disks != 1 || first < 0 || last < first || !sector)
		return VOL_WAIT;
	for (i = 0; i < n; i++)
		if (list[i].disk == v->disk)
			on = &list[i];
	if (!on || drive_twins(on, 1, d) != 1)
		return VOL_WAIT;
	/* Not the old volume, before Windows reads the new table. */
	if (v->offset != (uint64_t)first * sector ||
			v->length != (uint64_t)(last - first + 1) * sector)
		return VOL_WAIT;
	return VOL_OK;
}

/* Where the volume at letter: lies. */
bool postrun_volume_place(wchar_t letter, struct postrun_volume *v)
{
	wchar_t dev[] = L"\\\\.\\?:";
	union {
		VOLUME_DISK_EXTENTS	extents;
		char			buf[sizeof(VOLUME_DISK_EXTENTS) +
			31 * sizeof(DISK_EXTENT)];
	} u;
	HANDLE h;
	DWORD bytes;
	BOOL ok;

	dev[4] = letter;
	h = CreateFileW(dev, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
		OPEN_EXISTING, 0, NULL);
	if (h == INVALID_HANDLE_VALUE)
		return false;
	ok = DeviceIoControl(h, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, NULL, 0,
		&u, sizeof(u), &bytes, NULL);
	CloseHandle(h);
	if (!ok || !u.extents.NumberOfDiskExtents)
		return false;
	v->disks = (int)u.extents.NumberOfDiskExtents;
	v->disk = (int)u.extents.Extents[0].DiskNumber;
	v->offset = (uint64_t)u.extents.Extents[0].StartingOffset.QuadPart;
	v->length = (uint64_t)u.extents.Extents[0].ExtentLength.QuadPart;
	return true;
}

/* The sector size f3fix counted in: the disk's own. With no access
 * rights, only the geometry can be read, not the length.
 */
unsigned int postrun_sector_size(int disk)
{
	char name[32];
	DISK_GEOMETRY geometry;
	DWORD bytes;
	BOOL ok;
	HANDLE h;

	snprintf(name, sizeof(name), "\\\\.\\PhysicalDrive%d", disk);
	h = CreateFileA(name, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
		OPEN_EXISTING, 0, NULL);
	if (h == INVALID_HANDLE_VALUE)
		return 0;
	ok = DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_GEOMETRY, NULL, 0,
		&geometry, sizeof(geometry), &bytes, NULL);
	CloseHandle(h);
	return ok ? geometry.BytesPerSector : 0;
}

/* Formatting: FormatEx from fmifs.dll, as Explorer's own Format does. It
 * runs in this process, so there's no console window.
 */

/* FormatEx's callback commands. */
enum {
	FCC_PROGRESS = 0,
	FCC_INCOMPATIBLE_FILE_SYSTEM = 3,
	FCC_ACCESS_DENIED = 6,
	FCC_MEDIA_WRITE_PROTECTED = 7,
	FCC_VOLUME_IN_USE = 8,
	FCC_CANT_QUICK_FORMAT = 9,
	FCC_DONE = 11,
	FCC_BAD_LABEL = 12,
	FCC_CLUSTER_SIZE_TOO_SMALL = 16,
	FCC_CLUSTER_SIZE_TOO_BIG = 17,
	FCC_VOLUME_TOO_SMALL = 18,
	FCC_VOLUME_TOO_BIG = 19,
	FCC_NO_MEDIA_IN_DRIVE = 20,
	FCC_DEVICE_NOT_READY = 24,
};
/* Its media types: MEDIA_TYPE's RemovableMedia and FixedMedia. */
#define MEDIA_REMOVABLE	11
#define MEDIA_FIXED	12

typedef BOOLEAN (__stdcall *format_cb)(int cmd, DWORD sub, PVOID info);
typedef VOID (__stdcall *format_ex)(PWCHAR root, DWORD media, PWCHAR fs,
	PWCHAR label, BOOL quick, DWORD cluster, format_cb cb);

/* One format at a time: the callback has no context. */
static struct {
	void		(*progress)(unsigned int pct);
	bool		done, ok;
	const char	*why;
} F;

static BOOLEAN __stdcall format_progress(int cmd, DWORD sub, PVOID info)
{
	(void)sub;
	switch (cmd) {
	case FCC_PROGRESS:
		if (F.progress && info)
			F.progress((unsigned int)*(DWORD *)info);
		break;
	case FCC_DONE:
		F.done = true;
		F.ok = info && *(BOOLEAN *)info;
		break;
	case FCC_INCOMPATIBLE_FILE_SYSTEM:
		F.why = "Windows can't use that file system on this drive.";
		break;
	case FCC_ACCESS_DENIED:
		F.why = "Access denied.";
		break;
	case FCC_MEDIA_WRITE_PROTECTED:
		F.why = "The drive is write-protected.";
		break;
	case FCC_VOLUME_IN_USE:
		F.why = "The drive is in use by another program.";
		break;
	case FCC_CANT_QUICK_FORMAT:
		F.why = "A quick format isn't possible here.";
		break;
	case FCC_BAD_LABEL:
		F.why = "Windows didn't accept the volume label.";
		break;
	case FCC_CLUSTER_SIZE_TOO_SMALL:
	case FCC_CLUSTER_SIZE_TOO_BIG:
	case FCC_VOLUME_TOO_SMALL:
	case FCC_VOLUME_TOO_BIG:
		F.why = "The drive's size doesn't suit that file system.";
		break;
	case FCC_NO_MEDIA_IN_DRIVE:
	case FCC_DEVICE_NOT_READY:
		F.why = "The drive isn't ready.";
		break;
	}
	return TRUE;
}

/* The name FormatEx takes for a file system, or NULL. */
static const wchar_t *format_name(const char *fs)
{
	static const struct { const char *fs; const wchar_t *name; } names[] = {
		{ "fat32", L"FAT32" }, { "exfat", L"exFAT" },
		{ "ntfs", L"NTFS" }, { "fat16", L"FAT" },
	};
	size_t i;

	for (i = 0; i < sizeof(names) / sizeof(names[0]); i++)
		if (!strcmp(fs, names[i].fs))
			return names[i].name;
	return NULL;
}

const char *postrun_format(const wchar_t *root, const char *fs,
	const wchar_t *label, bool quick, bool removable,
	void (*progress)(unsigned int pct))
{
	wchar_t r[8], name[8], lab[64];
	const wchar_t *n = format_name(fs);
	HMODULE dll;
	/* A function from GetProcAddress, as the type it has. */
	union {
		FARPROC		proc;
		format_ex	fx;
	} u = { NULL };
	format_ex fx;

	if (!n)
		return "Windows can't format that file system.";
	dll = LoadLibraryExW(L"fmifs.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
	if (dll)
		u.proc = GetProcAddress(dll, "FormatEx");
	fx = u.fx;
	if (!fx) {
		if (dll)
			FreeLibrary(dll);
		return "Windows' formatting isn't available.";
	}
	swprintf(r, 8, L"%ls", root);
	swprintf(name, 8, L"%ls", n);
	swprintf(lab, 64, L"%ls", label ? label : L"");
	memset(&F, 0, sizeof(F));
	F.progress = progress;
	fx(r, removable ? MEDIA_REMOVABLE : MEDIA_FIXED, name, lab, quick, 0,
		format_progress);
	FreeLibrary(dll);
	if (F.done && F.ok)
		return NULL;
	return F.why ? F.why : "Windows couldn't format the drive.";
}

/* The thread */

static struct {
	HANDLE		thread;
	HWND		notify;
	volatile LONG	cancel;
	enum run_post	post;
	wchar_t		folder[STORE_PATH_MAX];
	int64_t		first, last;
	struct drive	drive;
	int64_t		fix_first, fix_last;
	char		fs[16];
	wchar_t		label[64];
	bool		quick;
} J;

static void say(WPARAM what, LPARAM v)
{
	PostMessageW(J.notify, WM_APP_POSTRUN, what, v);
}

static void log_line(const char *fmt, ...)
	__attribute__((format(printf, 1, 2)));

static void log_line(const char *fmt, ...)
{
	char *line = malloc(512);
	va_list ap;

	if (!line)
		return;
	va_start(ap, fmt);
	vsnprintf(line, 512, fmt, ap);
	va_end(ap);
	if (!PostMessageW(J.notify, WM_APP_POSTRUN, PR_LOG, (LPARAM)line))
		free(line);
}

static void format_percent(unsigned int pct)
{
	say(PR_PROGRESS, (LPARAM)(pct > 100 ? 1000 : pct * 10));
}

static int delete_files(void)
{
	int deleted, left;

	say(PR_STEP, (LPARAM)"delete-files");
	deleted = postrun_delete_files(J.folder, J.first, J.last);
	left = walk(J.folder, J.first, J.last, false);
	log_line("Deleted %d .h2w test file%s.", deleted,
		deleted == 1 ? "" : "s");
	if (!left)
		return PR_OK;
	log_line("Couldn't delete %d .h2w test file%s.", left,
		left == 1 ? "" : "s");
	return PR_FAILED;
}

/* A line of UTF-16 for the log. */
static void utf8(const wchar_t *w, char *buf, int n)
{
	if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, buf, n, NULL, NULL))
		buf[0] = '\0';
}

/* Waits up to timeout_s seconds, or with timeout_s < 0 until Stop, for
 * the partition f3fix wrote to show with a letter, on the one drive alike
 * the fixed one: VOL_OK with *letter, VOL_TWIN, or VOL_WAIT when it didn't.
 */
static int find_volume(int timeout_s, wchar_t *letter)
{
	ULONGLONG end = GetTickCount64() + (ULONGLONG)(timeout_s > 0 ?
		timeout_s : 0) * 1000;
	struct drive *list = calloc(MAX_DRIVES, sizeof(*list));
	struct postrun_volume v;
	int got = VOL_WAIT;
	size_t n;
	DWORD used;
	wchar_t l;

	if (!list)
		return VOL_WAIT;
	for (;;) {
		n = drives_enumerate(list, MAX_DRIVES);
		used = GetLogicalDrives();
		got = drive_twins(list, n, &J.drive) > 1 ? VOL_TWIN : VOL_WAIT;
		for (l = L'A'; got == VOL_WAIT && l <= L'Z'; l++) {
			if (!(used & 1u << (l - L'A')) || !postrun_volume_place(l, &v))
				continue;
			got = postrun_check_volume(&J.drive, list, n, &v,
				J.fix_first, J.fix_last, postrun_sector_size(v.disk));
			if (got == VOL_OK)
				*letter = l;
		}
		if (got != VOL_WAIT || J.cancel ||
				(timeout_s >= 0 && GetTickCount64() >= end))
			break;
		Sleep(POLL_MS);
	}
	free(list);
	return got;
}

static int format(void)
{
	wchar_t letter, root[] = L"?:\\";
	char label[200], fs[16];
	const wchar_t *fs_name = format_name(J.fs);
	const char *why;
	int got;

	say(PR_STEP, (LPARAM)"format");
	log_line("Waiting for the drive's new volume...");
	got = find_volume(VOLUME_WAIT, &letter);
	if (got == VOL_WAIT && !J.cancel) {
		say(PR_REPLUG, 1);
		log_line("The drive didn't come back. Unplug it, then plug "
			"it back in.");
		got = find_volume(-1, &letter);
		if (got != VOL_WAIT)
			say(PR_REPLUG, 0);
	}
	if (J.cancel)
		return PR_STOPPED;
	if (got == VOL_TWIN) {
		log_line("Another drive like this one is plugged in, so which "
			"one to format can't be told. Nothing was formatted.");
		return PR_FAILED;
	}
	if (got != VOL_OK)
		return PR_STOPPED;

	root[0] = letter;
	utf8(J.label, label, sizeof(label));
	utf8(fs_name ? fs_name : L"", fs, sizeof(fs));
	log_line("Formatting %lc: as %s%s%s%s...", (wint_t)letter, fs,
		label[0] ? ", labelled " : "", label,
		J.quick ? " (quick)" : "");
	say(PR_LOCK, 1);
	why = postrun_format(root, J.fs, J.label, J.quick, J.drive.removable,
		format_percent);
	say(PR_LOCK, 0);
	if (why) {
		log_line("Couldn't format %lc:. %s", (wint_t)letter, why);
		return PR_FAILED;
	}
	log_line("Formatted %lc:.", (wint_t)letter);
	return PR_OK;
}

static unsigned __stdcall run(void *unused)
{
	int out = PR_OK;

	(void)unused;
	if (J.post == POST_DELETE_FILES)
		out = delete_files();
	else if (J.post == POST_FORMAT)
		out = format();
	say(PR_DONE, out);
	return 0;
}

bool postrun_due(const struct run_plan *p, int code)
{
	switch (p->post) {
	case POST_DELETE_FILES:
		/* After the run, and after a stop too. */
		return code >= 0;
	case POST_FORMAT:
		return code == 0;
	default:
		return false;
	}
}

bool postrun_start(HWND notify, const struct run_plan *p,
	const struct drive *d)
{
	if (J.thread || !d)
		return false;
	memset(&J, 0, sizeof(J));
	J.notify = notify;
	J.post = p->post;
	if (!MultiByteToWideChar(CP_UTF8, 0, p->folder, -1, J.folder,
			STORE_PATH_MAX))
		J.folder[0] = L'\0';
	J.first = p->first_file;
	J.last = p->last_file;
	J.drive = *d;
	J.fix_first = p->fix_first;
	J.fix_last = p->fix_last;
	snprintf(J.fs, sizeof(J.fs), "%s", p->format_fs);
	if (!MultiByteToWideChar(CP_UTF8, 0, p->format_label, -1, J.label,
			64))
		J.label[0] = L'\0';
	J.quick = p->format_quick;
	if (p->post == POST_DELETE_FILES && !J.folder[0])
		return false;
	J.thread = (HANDLE)_beginthreadex(NULL, 0, run, NULL, 0, NULL);
	return J.thread != NULL;
}

void postrun_stop(void)
{
	InterlockedExchange(&J.cancel, 1);
}

void postrun_finish(void)
{
	if (!J.thread)
		return;
	WaitForSingleObject(J.thread, INFINITE);
	CloseHandle(J.thread);
	J.thread = NULL;
}
