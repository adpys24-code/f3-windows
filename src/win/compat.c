#define WIN32_LEAN_AND_MEAN

#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <errno.h>
#include <stdarg.h>
#include <windows.h>
#include <err.h>

#include "compat.h"

static char progname[64];

void setprogname(const char *name)
{
	snprintf(progname, sizeof(progname), "%s", name);
}

const char *getprogname(void)
{
	char *name = progname;
	char path[MAX_PATH];
	const char *base, *p;
	size_t len;

	if (name[0])
		return name;

	if (!GetModuleFileNameA(NULL, path, sizeof(path)))
		strcpy(path, "f3");

	base = path;
	for (p = path; *p; p++)
		if (*p == '\\' || *p == '/' || *p == ':')
			base = p + 1;

	len = strlen(base);
	if (len > 4 && !_stricmp(base + len - 4, ".exe"))
		len -= 4;
	if (len >= sizeof(progname))
		len = sizeof(progname) - 1;
	memcpy(name, base, len);
	name[len] = '\0';
	return name;
}

static void vwarn_common(int errnum, bool show_errno, const char *fmt,
	va_list ap)
{
	/* Keep the order of the messages when stdout is buffered. */
	fflush(stdout);
	fprintf(stderr, "%s: ", getprogname());
	if (fmt) {
		vfprintf(stderr, fmt, ap);
		if (show_errno)
			fputs(": ", stderr);
	}
	if (show_errno)
		fputs(strerror(errnum), stderr);
	fputc('\n', stderr);
}

void err(int eval, const char *fmt, ...)
{
	int errnum = errno;
	va_list ap;
	va_start(ap, fmt);
	vwarn_common(errnum, true, fmt, ap);
	va_end(ap);
	exit(eval);
}

void errx(int eval, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vwarn_common(0, false, fmt, ap);
	va_end(ap);
	exit(eval);
}

void warn(const char *fmt, ...)
{
	int errnum = errno;
	va_list ap;
	va_start(ap, fmt);
	vwarn_common(errnum, true, fmt, ap);
	va_end(ap);
}

void warnx(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vwarn_common(0, false, fmt, ap);
	va_end(ap);
}

wchar_t *win_wide(const char *utf8)
{
	int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1,
		NULL, 0);
	wchar_t *w;

	if (n <= 0) {
		errno = EINVAL;
		return NULL;
	}
	w = malloc(n * sizeof(*w));
	if (!w) {
		errno = ENOMEM;
		return NULL;
	}
	MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, w, n);
	return w;
}

int win_errno(unsigned long winerr)
{
	switch (winerr) {
	case ERROR_DEVICE_NOT_CONNECTED:
	case ERROR_NO_SUCH_DEVICE:
	case ERROR_NOT_READY:
	case ERROR_DEV_NOT_EXIST:
	case ERROR_DEVICE_REMOVED:
		return ENODEV;
	case ERROR_CRC:
	case ERROR_IO_DEVICE:
		return EIO;
	case ERROR_DISK_FULL:
	case ERROR_HANDLE_DISK_FULL:
		return ENOSPC;
	case ERROR_ACCESS_DENIED:
	case ERROR_WRITE_PROTECT:
	case ERROR_SHARING_VIOLATION:
		return EACCES;
	case ERROR_FILE_NOT_FOUND:
	case ERROR_PATH_NOT_FOUND:
		return ENOENT;
	case ERROR_NOT_ENOUGH_MEMORY:
	case ERROR_OUTOFMEMORY:
		return ENOMEM;
	case ERROR_INVALID_PARAMETER:
		return EINVAL;
	default:
		return EIO;
	}
}
