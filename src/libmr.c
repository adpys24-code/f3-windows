#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <time.h>

#include "libmr.h"
#include "version.h"

static const char *mr_tool = "f3";
static bool mr_on;
static struct timespec mr_t0;

void mr_init(const char *tool)
{
	mr_tool = tool;
	mr_on = false;
	clock_gettime(CLOCK_MONOTONIC, &mr_t0);
}

void mr_enable(void)
{
	mr_on = true;
	mr_event("start", "tool=%s version=%s", mr_tool, F3_STR_VERSION);
}

bool mr_enabled(void)
{
	return mr_on;
}

uint64_t mr_now_ms(void)
{
	struct timespec t;
	int64_t ms;

	clock_gettime(CLOCK_MONOTONIC, &t);
	ms = (int64_t)(t.tv_sec - mr_t0.tv_sec) * 1000 +
		(t.tv_nsec - mr_t0.tv_nsec) / 1000000;
	return ms > 0 ? (uint64_t)ms : 0;
}

void mr_event(const char *event, const char *fmt, ...)
{
	va_list ap;

	if (!mr_on)
		return;
	printf("@f3 %s ", event);
	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
	printf("\n");
	fflush(stdout);
}

void mr_break_line(void)
{
	if (!mr_on)
		return;
	printf("\n");
	fflush(stdout);
}

static const char *errno_to_cause(int err)
{
	switch (err) {
	case ENODEV:
	case ENXIO:
		return "device-gone";
	case EACCES:
	case EPERM:
		return "access-denied";
	case ENOSPC:
		return "no-space";
	case ENOMEM:
		return "out-of-memory";
	default:
		return "io";
	}
}

void mr_error_errno(int err)
{
	mr_event("error", "cause=%s errno=%d", errno_to_cause(err), err);
}

void mr_error_unrestored(int err, uint64_t unrestored)
{
	mr_event("error", "cause=%s errno=%d unrestored=%" PRIu64,
		errno_to_cause(err), err, unrestored);
}

int mr_exit(int code)
{
	mr_event("end", "code=%d", code);
	return code;
}
