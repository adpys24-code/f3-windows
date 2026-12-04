/* Block device of Windows; the one of Linux is in libdevs.c. */

#define WIN32_LEAN_AND_MEAN

#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <errno.h>
#include <assert.h>
#include <inttypes.h>
#include <err.h>
#include <windows.h>

#include "../libutils.h"
#include "../libdevs.h"
#include "../libdevs_int.h"
#include "windisk.h"
#include "replug.h"
#include "compat.h"

/* Time for Windows to finish setting up a drive that came back. */
#define SETTLE_MS		1000

struct block_device {
	/* This must be the first field. See dev_bdev() for details. */
	struct device		dev;

	const char		*filename;
	int			disk_number;
	HANDLE			handle;
	struct wd_volumes	vols;
	struct wd_identity	id;
};

static inline struct block_device *dev_bdev(struct device *dev)
{
	return (struct block_device *)dev;
}

static int bdev_read_blocks(struct device *dev, char *buf,
		uint64_t first_pos, uint64_t last_pos)
{
	struct block_device *bdev = dev_bdev(dev);
	const unsigned int block_order = dev_get_block_order(dev);
	uint64_t length = (last_pos - first_pos + 1) << block_order;
	uint64_t offset = first_pos << block_order;
	return wd_pread(bdev->handle, buf, length, offset);
}

static int bdev_write_blocks(struct device *dev, const char *buf,
		uint64_t first_pos, uint64_t last_pos)
{
	struct block_device *bdev = dev_bdev(dev);
	const unsigned int block_order = dev_get_block_order(dev);
	uint64_t length = (last_pos - first_pos + 1) << block_order;
	uint64_t offset = first_pos << block_order;
	int rc = wd_pwrite(bdev->handle, buf, length, offset);
	if (rc)
		return rc;
	return wd_flush(bdev->handle);
}

/* Open the disk, and lock its volumes. */
static int bdev_open(struct block_device *bdev)
{
	bdev->handle = wd_open_disk(bdev->disk_number, bdev->filename);
	if (bdev->handle == INVALID_HANDLE_VALUE)
		return -ENODEV;

	if (wd_lock_volumes(bdev->disk_number, &bdev->vols)) {
		CloseHandle(bdev->handle);
		bdev->handle = INVALID_HANDLE_VALUE;
		return -EBUSY;
	}
	return 0;
}

static void bdev_close(struct block_device *bdev)
{
	if (bdev->handle == INVALID_HANDLE_VALUE)
		return;
	CloseHandle(bdev->handle);
	bdev->handle = INVALID_HANDLE_VALUE;
	wd_unlock_volumes(&bdev->vols);
}

/* Update the filename if the drive came back as a different disk. */
static int bdev_set_disk_number(struct block_device *bdev, int disk_number)
{
	char filename[32];
	char *dup;

	if (disk_number == bdev->disk_number)
		return 0;

	snprintf(filename, sizeof(filename), "\\\\.\\PhysicalDrive%i",
		disk_number);
	dup = strdup(filename);
	if (!dup) {
		warnx("%s(): Out of memory", __func__);
		return -ENOMEM;
	}
	free((void *)bdev->filename);
	bdev->filename = dup;
	bdev->disk_number = disk_number;
	return 0;
}

static int bdev_reopen(struct block_device *bdev, int disk_number)
{
	int rc = bdev_set_disk_number(bdev, disk_number);
	if (rc)
		return rc;

	Sleep(SETTLE_MS);
	rc = bdev_open(bdev);
	if (rc)
		warnx("Can't reopen device `%s'", bdev->filename);
	return rc;
}

/* The drive's disks, for replug_wait_*(). */
static int find_drive(void *ctx, int *pdisk_number, uint64_t *psize_byte)
{
	struct block_device *bdev = ctx;

	return wd_count_disks(&bdev->id, pdisk_number, psize_byte);
}

static void sleep_ms(unsigned int ms)
{
	Sleep(ms);
}

static int bdev_manual_usb_reset(struct device *dev)
{
	struct block_device *bdev = dev_bdev(dev);
	const struct replug_ops ops = {find_drive, sleep_ms, bdev};
	int disk_number, rc;

	if (bdev->handle == INVALID_HANDLE_VALUE) {
		/* We don't have a device open.
		 * This can happen when the previous reset failed, and
		 * a reset is being called again.
		 */
		return -EBADF;
	}

	/* Close the disk before the drive is removed to increase
	 * the chance that the drive receives the same disk number.
	 * The code is robust enough to deal with the case the drive
	 * doesn't receive the same number, though.
	 */
	bdev_close(bdev);

	printf("Please unplug and plug back the USB drive. Waiting...");
	fflush(stdout);
	rc = replug_wait_manual(&ops, dev_get_size_byte(dev), &disk_number);
	if (rc)
		return rc;
	printf(" Thanks\n\n");

	return bdev_reopen(bdev, disk_number);
}

static int bdev_usb_reset(struct device *dev)
{
	struct block_device *bdev = dev_bdev(dev);
	const struct replug_ops ops = {find_drive, sleep_ms, bdev};
	int disk_number, rc;

	if (bdev->handle == INVALID_HANDLE_VALUE) {
		/* We don't have a device open.
		 * This can happen when the previous reset failed, and
		 * a reset is being called again.
		 */
		return -EBADF;
	}

	bdev_close(bdev);
	rc = wd_cycle_usb_port(bdev->disk_number);
	if (rc)
		return rc;

	rc = replug_wait_usb(&ops, dev_get_size_byte(dev), &disk_number);
	if (rc)
		return rc;

	return bdev_reopen(bdev, disk_number);
}

static int bdev_none_reset(struct device *dev)
{
	UNUSED(dev);
	return 0;
}

static void bdev_free(struct device *dev)
{
	struct block_device *bdev = dev_bdev(dev);
	bdev_close(bdev);
	free((void *)bdev->filename);
}

static const char *bdev_get_filename(struct device *dev)
{
	return dev_bdev(dev)->filename;
}

struct device *create_block_device(const char *filename, enum reset_type rt)
{
	struct block_device *bdev;
	enum wd_name_kind kind;
	uint64_t size_byte;
	unsigned int sector_size;
	int disk_number, block_order;
	DWORD error;

	kind = wd_parse_name(filename, &disk_number);
	if (kind != WDNK_DISK) {
		wd_explain_not_disk(filename, kind, disk_number);
		goto error;
	}

	bdev = malloc(sizeof(*bdev));
	if (!bdev)
		goto error;

	bdev->filename = strdup(filename);
	if (!bdev->filename)
		goto bdev;
	bdev->disk_number = disk_number;
	bdev->vols = (struct wd_volumes)WD_VOLUMES_INIT;

	bdev->handle = wd_open_disk(disk_number, filename);
	if (bdev->handle == INVALID_HANDLE_VALUE)
		goto filename;

	error = wd_get_identity(bdev->handle, &bdev->id);
	if (error && rt != RT_NONE) {
		wd_warn(error, "Can't identify device `%s'", filename);
		goto handle;
	}

	if (rt != RT_NONE && bdev->id.bus_type != BusTypeUsb) {
		fprintf(stderr,
			"Device `%s' is not backed by a USB device.\n"
			"You must disable reset, run %s as follows:\n"
			"%s --reset-type=%i %s\n",
			filename, getprogname(), getprogname(), RT_NONE,
			filename);
		goto handle;
	}

	error = wd_get_size(bdev->handle, &size_byte, &sector_size);
	if (error == ERROR_NOT_READY || error == ERROR_NO_MEDIA_IN_DRIVE ||
			(!error && !size_byte)) {
		fprintf(stderr, "There is no media in device `%s'\n",
			filename);
		goto handle;
	} else if (error) {
		wd_warn(error, "Can't read the size of device `%s'",
			filename);
		goto handle;
	}

	block_order = ilog2(sector_size);
	if (sector_size != (1U << block_order) ||
			block_order < SECTOR_ORDER) {
		fprintf(stderr, "Device `%s' has an unsupported sector size of %u Bytes\n",
			filename, sector_size);
		goto handle;
	}

	if (wd_is_writable(bdev->handle) == ERROR_WRITE_PROTECT) {
		fprintf(stderr, "Device `%s' is write protected\n", filename);
		goto handle;
	}

	if (wd_lock_volumes(disk_number, &bdev->vols))
		goto handle;

	switch (rt) {
	case RT_MANUAL_USB:
		bdev->dev.reset	= bdev_manual_usb_reset;
		break;
	case RT_USB:
		bdev->dev.reset = bdev_usb_reset;
		break;
	case RT_NONE:
		bdev->dev.reset = bdev_none_reset;
		break;
	default:
		assert(0);
	}

	bdev->dev.size_byte = size_byte;
	bdev->dev.block_order = block_order;
	bdev->dev.read_blocks = bdev_read_blocks;
	bdev->dev.write_blocks = bdev_write_blocks;
	bdev->dev.free = bdev_free;
	bdev->dev.get_filename = bdev_get_filename;

	return &bdev->dev;

handle:
	CloseHandle(bdev->handle);
filename:
	free((void *)bdev->filename);
bdev:
	free(bdev);
error:
	return NULL;
}
