/* Waiting for a drive to come back after a reset. */

#include <errno.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>

#include "../libstop.h"
#include "replug.h"

/* While waiting for a manual reset, how often to look for the drive. */
#define POLL_MS			250

/* After an automatic reset, how often and for how long to look for
 * the drive to leave and to come back.
 */
#define FAST_POLL_MS		50
#define LEAVE_TIMEOUT_MS	5000
#define RETURN_TIMEOUT_MS	30000

static int twin(void)
{
	printf("\nAnother drive like this one is plugged in, so which one comes back after the reset can't be told.\n"
		"Unplug the other drive and try again.\n\n");
	fflush(stdout);
	return -EEXIST;
}

int replug_wait_manual(const struct replug_ops *ops,
	uint64_t original_size_byte, int *pdisk_number)
{
	bool went_away = false, already_changed_size = false;

	for (;;) {
		uint64_t size_byte;
		int count;

		if (stop_requested())
			return -ECANCELED;
		ops->sleep(POLL_MS);
		count = ops->find(ops->ctx, pdisk_number, &size_byte);
		if (count > 1)
			return twin();
		if (count < 1 || !size_byte) {
			/* The drive is unplugged, or its card is removed. */
			went_away = true;
			continue;
		}

		if (!went_away)
			continue;

		if (size_byte != original_size_byte) {
			/* This is an edge case. */

			if (!already_changed_size) {
				already_changed_size = true;
				went_away = false;
				printf("\nThe drive changed its size of %"
					PRIu64 " Bytes to %" PRIu64
					" Bytes after the reset.\nPlease try to unplug and plug it back again...",
					original_size_byte, size_byte);
				fflush(stdout);
				continue;
			}

			printf("\nThe reset failed. The drive has not returned to its original size.\n\n");
			fflush(stdout);
			return -ENXIO;
		}

		return 0;
	}
}

int replug_wait_usb(const struct replug_ops *ops,
	uint64_t original_size_byte, int *pdisk_number)
{
	uint64_t size_byte;
	int i, count;

	/* If the drive comes back too fast to be seen leaving,
	 * just go on.
	 */
	for (i = 0; i < LEAVE_TIMEOUT_MS / FAST_POLL_MS; i++) {
		count = ops->find(ops->ctx, pdisk_number, &size_byte);
		if (count > 1)
			return twin();
		if (count < 1 || !size_byte)
			break;
		ops->sleep(FAST_POLL_MS);
	}

	for (i = 0; i < RETURN_TIMEOUT_MS / POLL_MS; i++) {
		ops->sleep(POLL_MS);
		count = ops->find(ops->ctx, pdisk_number, &size_byte);
		if (count > 1)
			return twin();
		if (count < 1 || !size_byte)
			continue;

		if (size_byte != original_size_byte) {
			printf("\nThe reset failed. The drive has not returned to its original size.\n\n");
			fflush(stdout);
			return -ENXIO;
		}
		return 0;
	}

	printf("\nThe reset failed. The drive has not come back.\n\n");
	fflush(stdout);
	return -ENXIO;
}
