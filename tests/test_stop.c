#include <stdbool.h>
#include <stdint.h>

#include "libstop.h"
#include "check.h"
#include "capture.h"

#define OUT "build/tests/test_stop.out"
#define MSG "Still putting blocks back; please wait."

int main(void)
{
	char *got;

	capture_begin(OUT);

	/* While held, requests are dropped and the message is printed once;
	 * releasing the hold tells whether it was.
	 */
	stop_hold(MSG);
	stop_request();
	stop_request();
	CHECK(!stop_requested());
	CHECK(stop_hold(NULL));
	CHECK(!stop_hold(NULL));

	CHECK(!stop_requested());
	stop_request();
	CHECK(stop_requested());
	capture_end();

	got = capture_read(OUT);
	CHECK_STR(got, MSG "\n");
	free(got);

	return check_report();
}
