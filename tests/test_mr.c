#define _DEFAULT_SOURCE	/* usleep() */

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

#include "libmr.h"
#include "version.h"
#include "check.h"
#include "capture.h"

#define OUT "build/tests/test_mr.out"

int main(void)
{
	char expect[512];
	char *got;
	uint64_t t1, t2;

	capture_begin(OUT);
	mr_init("f3x");
	CHECK(!mr_enabled());
	mr_event("progress", "done=%d", 5);	/* Disabled: prints nothing. */
	mr_enable();
	CHECK(mr_enabled());
	mr_event("progress", "done=%d total=%d", 5, 10);
	mr_error_errno(ENOSPC);
	mr_error_errno(ENODEV);
	mr_error_errno(EACCES);
	mr_error_errno(ENOMEM);
	mr_error_errno(EIO);
	CHECK(mr_exit(130) == 130);
	capture_end();

	snprintf(expect, sizeof(expect),
		"@f3 start tool=f3x version=%s\n"
		"@f3 progress done=5 total=10\n"
		"@f3 error cause=no-space errno=%d\n"
		"@f3 error cause=device-gone errno=%d\n"
		"@f3 error cause=access-denied errno=%d\n"
		"@f3 error cause=out-of-memory errno=%d\n"
		"@f3 error cause=io errno=%d\n"
		"@f3 end code=130\n",
		F3_STR_VERSION, ENOSPC, ENODEV, EACCES, ENOMEM, EIO);
	got = capture_read(OUT);
	CHECK_STR(got, expect);
	free(got);

	CHECK(F3_EXIT_STOPPED == 130);

	/* The clock counts milliseconds from mr_init(). */
	t1 = mr_now_ms();
	usleep(50000);
	t2 = mr_now_ms();
	CHECK(t2 >= t1 + 40 && t2 < t1 + 1000);

	return check_report();
}
