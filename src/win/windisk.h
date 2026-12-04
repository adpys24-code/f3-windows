#ifndef HEADER_WIN_WINDISK_H
#define HEADER_WIN_WINDISK_H

/* Access to disks on Windows. */

#include <stdbool.h>
#include <stdint.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winioctl.h>

/*
 *	Names
 */

/* What a name given by the user refers to. */
enum wd_name_kind {
	WDNK_DISK,	/* \\.\PhysicalDriveN or PhysicalDriveN. */
	WDNK_VOLUME,	/* A drive letter, for example, E: */
	WDNK_UNKNOWN,
};

/* Find what @name refers to.
 * For WDNK_DISK, *@pdisk_number is the number of the disk.
 * For WDNK_VOLUME, *@pdisk_number is the number of the disk that
 * holds the volume, or -1 if it isn't known.
 */
enum wd_name_kind wd_parse_name(const char *name, int *pdisk_number);

/* Explain to the user that @name is not a disk. */
void wd_explain_not_disk(const char *name, enum wd_name_kind kind,
	int disk_number);

/*
 *	Disks
 */

/* Open disk @disk_number for unbuffered reading and writing.
 * On failure, explain why using @name, and return INVALID_HANDLE_VALUE.
 */
HANDLE wd_open_disk(int disk_number, const char *name);

/* The functions below return zero on success or a Windows error code. */
DWORD wd_get_size(HANDLE disk, uint64_t *psize_byte,
	unsigned int *psector_size);
DWORD wd_is_writable(HANDLE disk);

/* What identifies a drive after it's unplugged and plugged back. */
struct wd_identity {
	STORAGE_BUS_TYPE	bus_type;
	char			vendor[64];
	char			product[64];
	char			serial[128];
	/* Not part of the identity: the media can be taken out. */
	bool			removable_media;
};

/* The handle needs no access rights. */
DWORD wd_get_identity(HANDLE disk, struct wd_identity *id);

/* The numbers of the present disks, at most @max of them, in the order
 * Windows lists them. Return how many there are, which can be more than
 * @max.
 */
size_t wd_list_disks(int *numbers, size_t max);

/* The USB port disk @disk_number is plugged into: @hub_path to open its
 * hub, the device in the port (@pnode), and the port's number. Print
 * nothing; return zero, or -ENODEV when the disk isn't found, -EINVAL
 * when it isn't on USB, or -ENOENT when the port has no number.
 */
int wd_find_usb_port(int disk_number, WCHAR *hub_path, size_t hub_path_len,
	DWORD *pnode, ULONG *pport);

/* The port number in a USB device's location, "Port_#0004.Hub_#0003". */
bool wd_parse_port_location(const WCHAR *location, ULONG *pport);

/* Whether device @devinst is a USB hub. */
bool wd_is_usb_hub(DWORD devinst);

/* Count the present disks with identity @id, and return the number
 * and size of the first. The size is zero when the disk has no media,
 * for example, a card reader without a card. Drives alike, such as two
 * of a batch, have the same identity.
 */
int wd_count_disks(const struct wd_identity *id, int *pdisk_number,
	uint64_t *psize_byte);

/* Unplug and plug back the disk through its USB hub.
 * Return zero on success; on failure, explain why and
 * return a negative errno.
 */
int wd_cycle_usb_port(int disk_number);

/*
 *	Volumes
 */

/* Volumes of a disk that are locked and dismounted. */
struct wd_volumes {
	HANDLE		*handles;
	unsigned int	count;
};

#define WD_VOLUMES_INIT	{NULL, 0}

/* Lock and dismount the volumes of disk @disk_number because Windows
 * only allows writing to the sectors of a volume that is locked or
 * dismounted.
 * Return zero on success; on failure, explain why and return -1.
 */
int wd_lock_volumes(int disk_number, struct wd_volumes *vols);
void wd_unlock_volumes(struct wd_volumes *vols);

/*
 *	I/O
 *
 * These functions return zero on success or a negative errno, and
 * they also set errno. The offsets, lengths, and buffers must be aligned
 * to the sector size because disks are opened without buffering.
 */

int wd_pread(HANDLE disk, void *buf, uint64_t len, uint64_t offset);
int wd_pwrite(HANDLE disk, const void *buf, uint64_t len, uint64_t offset);
/* Ask the drive to write its cache to the media. */
int wd_flush(HANDLE disk);

/*
 *	Errors
 */

/* Print a message followed by the description of the Windows error. */
void wd_warn(DWORD error, const char *fmt, ...)
	__attribute__((format(__MINGW_PRINTF_FORMAT, 2, 3)));

#endif	/* HEADER_WIN_WINDISK_H */
