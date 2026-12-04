/* Free space and sector size of the volume holding a path. */

#define WIN32_LEAN_AND_MEAN

#include <assert.h>
#include <errno.h>
#include <stdlib.h>
#include <wchar.h>
#include <windows.h>
#include <err.h>

#include "compat.h"

/* The root of the volume holding @path, for example L"K:\\". */
static void volume_root(const char *path, wchar_t *root, DWORD len)
{
	wchar_t *wpath = win_wide(path);
	wchar_t full[MAX_PATH];

	if (!wpath)
		err(errno, "Can't convert path %s", path);
	if (!GetFullPathNameW(wpath, MAX_PATH, full, NULL) ||
			!GetVolumePathNameW(full, root, len)) {
		errno = win_errno(GetLastError());
		err(errno, "Can't find the volume of %s", path);
	}
	free(wpath);
}

unsigned int win_sector_order(const char *path)
{
	wchar_t root[MAX_PATH];
	DWORD spc, bps, nfree, total;
	unsigned int order = 0;

	volume_root(path, root, MAX_PATH);
	if (!GetDiskFreeSpaceW(root, &spc, &bps, &nfree, &total)) {
		errno = win_errno(GetLastError());
		err(errno, "Can't read the sector size of %s", path);
	}
	assert(bps > 0 && (bps & (bps - 1)) == 0);
	while ((1UL << order) < bps)
		order++;
	return order;
}

uint64_t win_free_bytes(const char *path)
{
	wchar_t root[MAX_PATH];
	ULARGE_INTEGER avail;

	volume_root(path, root, MAX_PATH);
	if (!GetDiskFreeSpaceExW(root, &avail, NULL, NULL)) {
		errno = win_errno(GetLastError());
		err(errno, "Can't read the free space of %s", path);
	}
	return avail.QuadPart;
}

uint64_t win_max_file_bytes(const char *path)
{
	wchar_t root[MAX_PATH], fs[MAX_PATH + 1];

	volume_root(path, root, MAX_PATH);
	if (!GetVolumeInformationW(root, NULL, 0, NULL, NULL, NULL, fs,
			MAX_PATH + 1))
		return 0;
	return !wcscmp(fs, L"FAT32") || !wcscmp(fs, L"FAT")
		? 0xFFFFFFFFULL : 0;
}
