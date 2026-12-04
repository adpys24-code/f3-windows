#ifndef HEADER_LIBDEVS_INT_H
#define HEADER_LIBDEVS_INT_H

/* Internal interface of the device model.
 * Only implementations of devices should include this header.
 */

#include <stdint.h>

struct device {
	uint64_t	size_byte;
	unsigned int	block_order;

	int (*read_blocks)(struct device *dev, char *buf,
		uint64_t first_pos, uint64_t last_pos);
	int (*write_blocks)(struct device *dev, const char *buf,
		uint64_t first_pos, uint64_t last_pos);
	int (*reset)(struct device *dev);
	void (*free)(struct device *dev);
	const char *(*get_filename)(struct device *dev);
};

#endif	/* HEADER_LIBDEVS_INT_H */
