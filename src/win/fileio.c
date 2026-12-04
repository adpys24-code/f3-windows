/* Windows side of libfileio.h: reads bypass the cache with
 * FILE_FLAG_NO_BUFFERING, and writes are flushed with FlushFileBuffers().
 */

#define WIN32_LEAN_AND_MEAN

#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdint.h>
#include <stdlib.h>
#include <windows.h>

#include "../libfileio.h"
#include "compat.h"

/* Requests larger than this are split; ReadFile() takes a DWORD length. */
#define FIO_MAX_REQUEST	(1UL << 30)

static HANDLE fd_handle(int fd)
{
	return (HANDLE)_get_osfhandle(fd);
}

int fio_open_read(const char *path)
{
	wchar_t *wpath = win_wide(path);
	HANDLE h;
	int fd;

	if (!wpath)
		return -1;
	h = CreateFileW(wpath, GENERIC_READ,
		FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
		FILE_FLAG_NO_BUFFERING | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
	free(wpath);
	if (h == INVALID_HANDLE_VALUE) {
		errno = win_errno(GetLastError());
		return -1;
	}
	fd = _open_osfhandle((intptr_t)h, _O_RDONLY | _O_BINARY);
	if (fd < 0)
		CloseHandle(h);
	return fd;
}

ssize_t fio_read(int fd, void *buf, size_t len)
{
	DWORD got;

	if (len > FIO_MAX_REQUEST)
		len = FIO_MAX_REQUEST;
	if (!ReadFile(fd_handle(fd), buf, (DWORD)len, &got, NULL)) {
		DWORD e = GetLastError();
		if (e == ERROR_HANDLE_EOF)
			return 0;
		errno = win_errno(e);
		return -1;
	}
	return got;
}

ssize_t fio_write(int fd, const void *buf, size_t len)
{
	DWORD done;

	if (len > FIO_MAX_REQUEST)
		len = FIO_MAX_REQUEST;
	if (!WriteFile(fd_handle(fd), buf, (DWORD)len, &done, NULL)) {
		errno = win_errno(GetLastError());
		return -1;
	}
	return done;
}

int fio_flush_written(int fd)
{
	if (!FlushFileBuffers(fd_handle(fd)))
		return win_errno(GetLastError());
	return 0;
}
