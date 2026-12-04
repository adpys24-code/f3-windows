#define _DEFAULT_SOURCE	/* usleep() */

/* Exit 0 once a stop arrives through stdin, or 1 after 2 seconds. */

#include <stdbool.h>
#include <unistd.h>

#include "libstop.h"

const char *argp_program_version = "F3 tests";

int main(void)
{
	int i;

	stop_init(true);
	for (i = 0; i < 200; i++) {
		if (stop_requested())
			return 0;
		usleep(10000);
	}
	return 1;
}
