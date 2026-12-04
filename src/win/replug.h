#ifndef HEADER_WIN_REPLUG_H
#define HEADER_WIN_REPLUG_H

/* Waiting for a drive to come back after a reset. It makes no Windows
 * calls itself, so tests can feed it made-up drives.
 */

#include <stdint.h>

struct replug_ops {
	/* How many present disks have the drive's identity, and the
	 * number and size of the first; the size is 0 without media.
	 */
	int	(*find)(void *ctx, int *pdisk_number, uint64_t *psize_byte);
	void	(*sleep)(unsigned int ms);
	void	*ctx;
};

/* The user unplugs the drive and plugs it back, or takes the card out
 * and puts it back. Return 0 and the number of its disk; -ECANCELED once
 * stop_requested(); -EEXIST when another drive with its identity is
 * plugged in, since either could be taken for it; or -ENXIO when it came
 * back with another size twice.
 */
int replug_wait_manual(const struct replug_ops *ops,
	uint64_t original_size_byte, int *pdisk_number);

/* After its USB port is cycled: the drive leaves, if it's seen to, and
 * comes back within 30 seconds. Return 0 and the number of its disk;
 * -EEXIST as above; or -ENXIO when it doesn't come back, or comes back
 * with another size.
 */
int replug_wait_usb(const struct replug_ops *ops,
	uint64_t original_size_byte, int *pdisk_number);

#endif	/* HEADER_WIN_REPLUG_H */
