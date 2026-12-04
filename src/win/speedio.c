/* f3speed's file I/O on Windows: unbuffered, write-through and overlapped,
 * with one event per slot.
 */

#include <windows.h>
#include <assert.h>
#include <errno.h>
#include <stdlib.h>

#include "../libspeedio.h"
#include "compat.h"

struct sio_slot {
	OVERLAPPED	ov;
	LARGE_INTEGER	t0, t1;
	size_t		len;
	bool		busy;
	/* t1 was taken when the request was first seen done. */
	bool		stamped;
};

struct sio {
	HANDLE		handle;
	wchar_t		*wpath;
	unsigned int	depth;
	LARGE_INTEGER	freq;
	struct sio_slot	slot[SIO_MAX_DEPTH];
};

struct sio *sio_open(const char *path, unsigned int depth, int *err)
{
	struct sio *f;
	unsigned int i;

	assert(depth >= 1 && depth <= SIO_MAX_DEPTH);
	f = calloc(1, sizeof(*f));
	if (!f) {
		*err = ENOMEM;
		return NULL;
	}
	f->depth = depth;
	QueryPerformanceFrequency(&f->freq);

	f->wpath = win_wide(path);
	if (!f->wpath) {
		*err = errno;
		goto f;
	}

	f->handle = CreateFileW(f->wpath, GENERIC_READ | GENERIC_WRITE,
		FILE_SHARE_READ, NULL, CREATE_ALWAYS,
		FILE_ATTRIBUTE_NORMAL | FILE_FLAG_NO_BUFFERING |
		FILE_FLAG_WRITE_THROUGH | FILE_FLAG_OVERLAPPED, NULL);
	if (f->handle == INVALID_HANDLE_VALUE) {
		*err = win_errno(GetLastError());
		goto wpath;
	}

	for (i = 0; i < depth; i++) {
		f->slot[i].ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
		if (!f->slot[i].ov.hEvent) {
			*err = win_errno(GetLastError());
			goto events;
		}
	}
	return f;

events:
	while (i-- > 0)
		CloseHandle(f->slot[i].ov.hEvent);
	CloseHandle(f->handle);
	DeleteFileW(f->wpath);
wpath:
	free(f->wpath);
f:
	free(f);
	return NULL;
}

int sio_submit(struct sio *f, bool write, void *buf, size_t len,
	uint64_t off, unsigned int slot)
{
	struct sio_slot *s = &f->slot[slot];
	HANDLE event = s->ov.hEvent;
	BOOL ok;

	assert(slot < f->depth && !s->busy);
	memset(&s->ov, 0, sizeof(s->ov));
	s->ov.Offset = (DWORD)off;
	s->ov.OffsetHigh = (DWORD)(off >> 32);
	s->ov.hEvent = event;
	ResetEvent(event);
	s->len = len;
	s->stamped = false;

	QueryPerformanceCounter(&s->t0);
	ok = write
		? WriteFile(f->handle, buf, (DWORD)len, NULL, &s->ov)
		: ReadFile(f->handle, buf, (DWORD)len, NULL, &s->ov);
	if (!ok && GetLastError() != ERROR_IO_PENDING)
		return -win_errno(GetLastError());
	s->busy = true;
	return 0;
}

/* Stamp the end time of every finished request not stamped yet, so that
 * a request isn't charged for the time it waited to be noticed.
 */
static void stamp_done(struct sio *f)
{
	LARGE_INTEGER now;
	unsigned int i;

	QueryPerformanceCounter(&now);
	for (i = 0; i < f->depth; i++) {
		struct sio_slot *s = &f->slot[i];

		if (s->busy && !s->stamped && HasOverlappedIoCompleted(&s->ov)) {
			s->t1 = now;
			s->stamped = true;
		}
	}
}

int sio_wait(struct sio *f, unsigned int *slot, uint64_t *us)
{
	HANDLE events[SIO_MAX_DEPTH];
	unsigned int map[SIO_MAX_DEPTH];
	unsigned int i, n = 0;
	struct sio_slot *s;
	DWORD done, rc;
	BOOL ok;

	stamp_done(f);
	for (i = 0; i < f->depth; i++) {
		if (!f->slot[i].busy)
			continue;
		if (f->slot[i].stamped) {
			n = 0;
			map[0] = i;
			break;
		}
		events[n] = f->slot[i].ov.hEvent;
		map[n++] = i;
	}
	if (n > 0) {
		rc = WaitForMultipleObjects(n, events, FALSE, INFINITE);
		if (rc >= WAIT_OBJECT_0 + n)
			return -win_errno(GetLastError());
		stamp_done(f);
		map[0] = map[rc - WAIT_OBJECT_0];
	} else if (i == f->depth) {
		/* Nothing in flight. */
		return -EINVAL;
	}

	*slot = map[0];
	s = &f->slot[map[0]];
	ok = GetOverlappedResult(f->handle, &s->ov, &done, TRUE);
	if (!s->stamped)
		QueryPerformanceCounter(&s->t1);
	s->busy = false;
	*us = (uint64_t)(s->t1.QuadPart - s->t0.QuadPart) * 1000000 /
		f->freq.QuadPart;
	if (!ok)
		return -win_errno(GetLastError());
	return done == s->len ? 0 : -EIO;
}

int sio_flush(struct sio *f)
{
	return FlushFileBuffers(f->handle) ? 0 : -win_errno(GetLastError());
}

int sio_close(struct sio *f, bool remove)
{
	unsigned int i;
	int ret = 0;

	for (i = 0; i < f->depth; i++) {
		assert(!f->slot[i].busy);
		CloseHandle(f->slot[i].ov.hEvent);
	}
	if (!CloseHandle(f->handle))
		ret = -win_errno(GetLastError());
	if (remove && !DeleteFileW(f->wpath) && !ret)
		ret = -win_errno(GetLastError());
	free(f->wpath);
	free(f);
	return ret;
}

uint64_t sio_free_bytes(const char *folder)
{
	WIN32_FILE_ATTRIBUTE_DATA data;
	uint64_t free_bytes = win_free_bytes(folder);
	char *path = sio_test_path(folder);
	wchar_t *wpath = path ? win_wide(path) : NULL;

	if (wpath && GetFileAttributesExW(wpath, GetFileExInfoStandard, &data) &&
			!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
		free_bytes += (uint64_t)data.nFileSizeHigh << 32 |
			data.nFileSizeLow;
	free(wpath);
	free(path);
	return free_bytes;
}

uint64_t sio_max_file_bytes(const char *folder)
{
	return win_max_file_bytes(folder);
}
