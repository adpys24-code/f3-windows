/* The subset of libparted that F3 Fix uses; see <parted/parted.h>. */

#define WIN32_LEAN_AND_MEAN

#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <stddef.h>
#include <stdarg.h>
#include <malloc.h>	/* For _aligned_malloc().	*/
#include <windows.h>
#include <objbase.h>	/* For CoCreateGuid().	*/
#include <parted/parted.h>

#include "windisk.h"

#define DIM(x)	(sizeof(x) / sizeof((x)[0]))

/* Partition entries of a GPT: 128 entries of 128 bytes. */
#define GPT_ENTRIES_BYTES	(128 * 128)

/* Entries of a MBR; a layout of a MBR must have a multiple of 4 entries. */
#define MBR_ENTRIES		4

static PedDiskType disk_types[] = {
	{"gpt"},
	{"msdos"},
};

static inline bool is_gpt(const PedDiskType *type)
{
	return type == &disk_types[0];
}

/* GUIDs of types of GPT partitions. */
static const GUID gpt_basic_data = {0xEBD0A0A2, 0xB9E5, 0x4433,
	{0x87, 0xC0, 0x68, 0xB6, 0xB7, 0x26, 0x99, 0xC7}};
static const GUID gpt_linux_data = {0x0FC63DAF, 0x8483, 0x4772,
	{0x8E, 0x79, 0x3D, 0x69, 0xD8, 0x47, 0x7D, 0xE4}};
static const GUID gpt_linux_swap = {0x0657FD6D, 0xA4AB, 0x43C4,
	{0x84, 0xE5, 0x09, 0x33, 0xC8, 0x4B, 0x4F, 0x4F}};
static const GUID gpt_apple_hfs = {0x48465300, 0x0000, 0x11AA,
	{0xAA, 0x11, 0x00, 0x30, 0x65, 0x43, 0xEC, 0xAC}};
/* Like libparted, flag boot on a GPT makes an EFI system partition. */
static const GUID gpt_efi_system = {0xC12A7328, 0xF81F, 0x11D2,
	{0xBA, 0x4B, 0x00, 0xA0, 0xC9, 0x3E, 0xC9, 0x3B}};

static PedFileSystemType fs_types[] = {
	{"btrfs"},
	{"exfat"},
	{"ext2"},
	{"ext3"},
	{"ext4"},
	{"fat16"},
	{"fat32"},
	{"hfs"},
	{"hfs+"},
	{"linux-swap"},
	{"ntfs"},
	{"xfs"},
};

/* Partition types of the entries of @fs_types. */
static const struct {
	unsigned char	mbr_type;
	const GUID	*gpt_type;
} fs_part_types[DIM(fs_types)] = {
	{0x83, &gpt_linux_data},	/* btrfs	*/
	{0x07, &gpt_basic_data},	/* exfat	*/
	{0x83, &gpt_linux_data},	/* ext2		*/
	{0x83, &gpt_linux_data},	/* ext3		*/
	{0x83, &gpt_linux_data},	/* ext4		*/
	{0x0E, &gpt_basic_data},	/* fat16 (LBA)	*/
	{0x0C, &gpt_basic_data},	/* fat32 (LBA)	*/
	{0xAF, &gpt_apple_hfs},		/* hfs		*/
	{0xAF, &gpt_apple_hfs},		/* hfs+		*/
	{0x82, &gpt_linux_swap},	/* linux-swap	*/
	{0x07, &gpt_basic_data},	/* ntfs		*/
	{0x83, &gpt_linux_data},	/* xfs		*/
};

struct device_priv {
	HANDLE	handle;
	int	disk_number;
	/* Was a partition table written? */
	bool	committed;
};

static void ped_error(const char *fmt, ...)
	__attribute__((format(__MINGW_PRINTF_FORMAT, 1, 2)));

static void ped_error(const char *fmt, ...)
{
	va_list ap;
	fflush(stdout);
	fputs("Error: ", stderr);
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
}

/*
 *	Types
 */

PedDiskType *ped_disk_type_get(const char *name)
{
	unsigned int i;
	for (i = 0; i < DIM(disk_types); i++)
		if (!strcmp(disk_types[i].name, name))
			return &disk_types[i];
	return NULL;
}

PedDiskType *ped_disk_type_get_next(const PedDiskType *type)
{
	if (!type)
		return &disk_types[0];
	if (type + 1 < disk_types + DIM(disk_types))
		return (PedDiskType *)(type + 1);
	return NULL;
}

PedFileSystemType *ped_file_system_type_get(const char *name)
{
	unsigned int i;
	for (i = 0; i < DIM(fs_types); i++)
		if (!strcmp(fs_types[i].name, name))
			return &fs_types[i];
	return NULL;
}

PedFileSystemType *ped_file_system_type_get_next(
	const PedFileSystemType *fs_type)
{
	if (!fs_type)
		return &fs_types[0];
	if (fs_type + 1 < fs_types + DIM(fs_types))
		return (PedFileSystemType *)(fs_type + 1);
	return NULL;
}

/*
 *	Device
 */

PedDevice *ped_device_get(const char *path)
{
	struct device_priv *priv;
	enum wd_name_kind kind;
	PedDevice *dev;
	uint64_t size_byte;
	unsigned int sector_size;
	int disk_number;
	HANDLE handle;
	DWORD error;

	kind = wd_parse_name(path, &disk_number);
	if (kind != WDNK_DISK) {
		wd_explain_not_disk(path, kind, disk_number);
		return NULL;
	}

	handle = wd_open_disk(disk_number, path);
	if (handle == INVALID_HANDLE_VALUE)
		return NULL;

	error = wd_get_size(handle, &size_byte, &sector_size);
	if (error) {
		wd_warn(error, "Can't read the size of device `%s'", path);
		goto handle;
	}
	if (wd_is_writable(handle) == ERROR_WRITE_PROTECT) {
		ped_error("Device `%s' is write protected", path);
		goto handle;
	}

	dev = calloc(1, sizeof(*dev));
	if (!dev)
		goto handle;
	priv = calloc(1, sizeof(*priv));
	if (!priv)
		goto dev;
	dev->path = strdup(path);
	if (!dev->path)
		goto priv;

	priv->handle = handle;
	priv->disk_number = disk_number;
	dev->sector_size = sector_size;
	dev->length = size_byte / sector_size;
	dev->arch_specific = priv;
	return dev;

priv:
	free(priv);
dev:
	free(dev);
handle:
	CloseHandle(handle);
	return NULL;
}

void ped_device_destroy(PedDevice *dev)
{
	struct device_priv *priv = dev->arch_specific;

	/* f3fix calls this after reporting the result. Windows usually
	 * sets up the volume of the new partition right away, but not
	 * always; re-enumerating the drive helps.
	 */
	if (priv->committed)
		printf("If Windows doesn't show the new partition, unplug the drive and plug it back in\n");

	CloseHandle(priv->handle);
	free(priv);
	free(dev->path);
	free(dev);
}

/*
 *	Geometry and constraints
 */

PedGeometry *ped_geometry_new(const PedDevice *dev, PedSector start,
	PedSector length)
{
	PedGeometry *geom = malloc(sizeof(*geom));
	if (!geom)
		return NULL;
	geom->dev = (PedDevice *)dev;
	geom->start = start;
	geom->length = length;
	geom->end = start + length - 1;
	return geom;
}

void ped_geometry_destroy(PedGeometry *geom)
{
	free(geom);
}

PedConstraint *ped_constraint_exact(const PedGeometry *geom)
{
	PedConstraint *constraint = malloc(sizeof(*constraint));
	if (!constraint)
		return NULL;
	constraint->geom = *geom;
	return constraint;
}

void ped_constraint_destroy(PedConstraint *constraint)
{
	free(constraint);
}

/*
 *	Partitions
 */

PedPartition *ped_partition_new(const PedDisk *disk, PedPartitionType type,
	const PedFileSystemType *fs_type, PedSector start, PedSector end)
{
	PedPartition *part;

	if (type != PED_PARTITION_NORMAL) {
		ped_error("Only normal partitions are supported");
		return NULL;
	}

	part = calloc(1, sizeof(*part));
	if (!part)
		return NULL;
	part->disk = (PedDisk *)disk;
	part->geom.dev = disk->dev;
	part->geom.start = start;
	part->geom.end = end;
	part->geom.length = end - start + 1;
	part->type = type;
	part->fs_type = fs_type;
	return part;
}

int ped_partition_set_flag(PedPartition *part, PedPartitionFlag flag,
	int state)
{
	if (flag != PED_PARTITION_BOOT) {
		ped_error("Only flag boot is supported");
		return 0;
	}
	part->boot = state;
	return 1;
}

void ped_partition_destroy(PedPartition *part)
{
	free(part);
}

/*
 *	Disks
 */

PedDisk *ped_disk_new_fresh(PedDevice *dev, const PedDiskType *type)
{
	PedDisk *disk = calloc(1, sizeof(*disk));
	if (!disk)
		return NULL;
	disk->dev = dev;
	disk->type = type;
	return disk;
}

void ped_disk_destroy(PedDisk *disk)
{
	if (disk->part)
		ped_partition_destroy(disk->part);
	free(disk);
}

/* Sectors of the partition entries of a GPT. */
static PedSector gpt_entries_sectors(const PedDevice *dev)
{
	return (GPT_ENTRIES_BYTES + dev->sector_size - 1) / dev->sector_size;
}

int ped_disk_add_partition(PedDisk *disk, PedPartition *part,
	const PedConstraint *constraint)
{
	const PedDevice *dev = disk->dev;
	PedSector first_usable, last_usable;

	if (disk->part) {
		ped_error("Only one partition is supported");
		return 0;
	}

	if (constraint && (constraint->geom.start != part->geom.start ||
			constraint->geom.end != part->geom.end)) {
		ped_error("The partition doesn't match its constraint");
		return 0;
	}

	if (is_gpt(disk->type)) {
		/* Protective MBR, header, and entries at the beginning;
		 * entries and header at the end.
		 */
		first_usable = 2 + gpt_entries_sectors(dev);
		last_usable = dev->length - 2 - gpt_entries_sectors(dev);
	} else {
		/* The MBR is the first sector, and the fields of
		 * an entry of a MBR have 32 bits.
		 */
		first_usable = 1;
		last_usable = dev->length - 1;
		if (last_usable > 0xFFFFFFFFLL)
			last_usable = 0xFFFFFFFFLL;
	}

	if (part->geom.start < first_usable ||
			part->geom.end > last_usable ||
			part->geom.start > part->geom.end) {
		ped_error("The partition must be within sectors %lld and %lld of the %s partition table, but it is from %lld to %lld (sectors of %lld bytes)",
			first_usable, last_usable, disk->type->name,
			part->geom.start, part->geom.end, dev->sector_size);
		return 0;
	}

	part->disk = disk;
	disk->part = part;
	return 1;
}

static void fill_mbr_layout(const PedDisk *disk, DRIVE_LAYOUT_INFORMATION_EX
	*layout, DWORD signature)
{
	const PedPartition *part = disk->part;
	const long long sector_size = disk->dev->sector_size;
	PARTITION_INFORMATION_EX *entry;
	unsigned int i;

	layout->PartitionStyle = PARTITION_STYLE_MBR;
	layout->PartitionCount = MBR_ENTRIES;
	layout->Mbr.Signature = signature;
	for (i = 0; i < MBR_ENTRIES; i++) {
		layout->PartitionEntry[i].PartitionStyle = PARTITION_STYLE_MBR;
		layout->PartitionEntry[i].RewritePartition = TRUE;
	}

	if (!part)
		return;
	entry = &layout->PartitionEntry[0];
	entry->StartingOffset.QuadPart = part->geom.start * sector_size;
	entry->PartitionLength.QuadPart = part->geom.length * sector_size;
	entry->PartitionNumber = 1;
	entry->Mbr.PartitionType = part->fs_type
		? fs_part_types[part->fs_type - fs_types].mbr_type
		: 0x83;
	entry->Mbr.BootIndicator = !!part->boot;
	entry->Mbr.RecognizedPartition = TRUE;
	entry->Mbr.HiddenSectors = part->geom.start;
}

static void fill_gpt_layout(const PedDisk *disk, DRIVE_LAYOUT_INFORMATION_EX
	*layout, const DRIVE_LAYOUT_INFORMATION_GPT *gpt)
{
	const PedPartition *part = disk->part;
	const long long sector_size = disk->dev->sector_size;
	PARTITION_INFORMATION_EX *entry;

	layout->PartitionStyle = PARTITION_STYLE_GPT;
	layout->PartitionCount = part ? 1 : 0;
	layout->Gpt = *gpt;

	if (!part)
		return;
	entry = &layout->PartitionEntry[0];
	entry->PartitionStyle = PARTITION_STYLE_GPT;
	entry->StartingOffset.QuadPart = part->geom.start * sector_size;
	entry->PartitionLength.QuadPart = part->geom.length * sector_size;
	entry->PartitionNumber = 1;
	entry->RewritePartition = TRUE;
	if (part->boot)
		entry->Gpt.PartitionType = gpt_efi_system;
	else if (part->fs_type)
		entry->Gpt.PartitionType =
			*fs_part_types[part->fs_type - fs_types].gpt_type;
	else
		entry->Gpt.PartitionType = gpt_linux_data;
	CoCreateGuid(&entry->Gpt.PartitionId);
}

/* Zero the sectors of the MBR and of both copies of a GPT: the header
 * and the partition entries at the start of the drive, and the same at
 * its end. Return zero on success.
 */
static int zero_gpt_copies(const PedDevice *dev)
{
	const struct device_priv *priv = dev->arch_specific;
	const uint64_t ss = dev->sector_size;
	/* A GPT header and its partition entries. */
	const uint64_t gpt_sectors = 1 + gpt_entries_sectors(dev);
	const uint64_t start_len = (1 + gpt_sectors) * ss;
	char *zeros;
	int ret;

	zeros = _aligned_malloc(start_len, ss);
	if (!zeros) {
		ped_error("Out of memory");
		return -1;
	}
	memset(zeros, 0, start_len);

	ret = wd_pwrite(priv->handle, zeros, start_len, 0);
	if (ret) {
		ped_error("Can't erase the start of `%s': %s", dev->path,
			strerror(-ret));
		goto out;
	}
	/* The end of a fake drive may not take writes; then only
	 * the backup GPT, which Windows ignores without the primary
	 * one, stays.
	 */
	if (wd_pwrite(priv->handle, zeros, gpt_sectors * ss,
			(dev->length - gpt_sectors) * ss))
		printf("Warning: can't erase the end of `%s'\n", dev->path);
	wd_flush(priv->handle);

out:
	_aligned_free(zeros);
	return ret;
}

static int write_partition_table(PedDisk *disk)
{
	const PedDevice *dev = disk->dev;
	const struct device_priv *priv = dev->arch_specific;
	const size_t layout_len =
		offsetof(DRIVE_LAYOUT_INFORMATION_EX, PartitionEntry) +
		MBR_ENTRIES * sizeof(PARTITION_INFORMATION_EX);
	DRIVE_LAYOUT_INFORMATION_EX *layout;
	CREATE_DISK create;
	GUID guid;
	DWORD bytes;
	int ret = 0;

	layout = calloc(1, layout_len);
	if (!layout)
		return 0;

	/* Erase the old partition table, as libparted does before it
	 * writes a new one. IOCTL_DISK_DELETE_DRIVE_LAYOUT leaves enough
	 * of a GPT behind that Windows treats a MBR written next as
	 * a conversion from GPT, and then Windows doesn't set up
	 * the volume of the new partition. Zeroing the MBR and both copies
	 * of the GPT, as diskpart's clean does, avoids that.
	 */
	if (!DeviceIoControl(priv->handle, IOCTL_DISK_DELETE_DRIVE_LAYOUT,
			NULL, 0, NULL, 0, &bytes, NULL)) {
		wd_warn(GetLastError(),
			"Can't erase the partition table of `%s'", dev->path);
		goto out;
	}
	if (zero_gpt_copies(dev))
		goto out;
	DeviceIoControl(priv->handle, IOCTL_DISK_UPDATE_PROPERTIES,
		NULL, 0, NULL, 0, &bytes, NULL);

	/* Start with an empty partition table, as ped_disk_new_fresh()
	 * promises.
	 */
	memset(&create, 0, sizeof(create));
	CoCreateGuid(&guid);
	if (is_gpt(disk->type)) {
		create.PartitionStyle = PARTITION_STYLE_GPT;
		create.Gpt.DiskId = guid;
		create.Gpt.MaxPartitionCount = 128;
	} else {
		create.PartitionStyle = PARTITION_STYLE_MBR;
		create.Mbr.Signature = guid.Data1;
	}
	if (!DeviceIoControl(priv->handle, IOCTL_DISK_CREATE_DISK,
			&create, sizeof(create), NULL, 0, &bytes, NULL)) {
		wd_warn(GetLastError(),
			"Can't create a partition table on `%s'", dev->path);
		goto out;
	}

	if (is_gpt(disk->type)) {
		/* Keep the usable area that Windows chose for the GPT. */
		const size_t cur_len =
			offsetof(DRIVE_LAYOUT_INFORMATION_EX, PartitionEntry) +
			128 * sizeof(PARTITION_INFORMATION_EX);
		DRIVE_LAYOUT_INFORMATION_EX *cur = calloc(1, cur_len);
		if (!cur)
			goto out;
		if (!DeviceIoControl(priv->handle,
				IOCTL_DISK_GET_DRIVE_LAYOUT_EX, NULL, 0,
				cur, cur_len, &bytes, NULL)) {
			wd_warn(GetLastError(),
				"Can't read the partition table of `%s'",
				dev->path);
			free(cur);
			goto out;
		}
		fill_gpt_layout(disk, layout, &cur->Gpt);
		free(cur);
	} else {
		fill_mbr_layout(disk, layout, create.Mbr.Signature);
	}

	if (!DeviceIoControl(priv->handle, IOCTL_DISK_SET_DRIVE_LAYOUT_EX,
			layout, layout_len, NULL, 0, &bytes, NULL)) {
		wd_warn(GetLastError(),
			"Can't write the partition table of `%s'", dev->path);
		goto out;
	}

	/* Have Windows read the new partition table. */
	DeviceIoControl(priv->handle, IOCTL_DISK_UPDATE_PROPERTIES,
		NULL, 0, NULL, 0, &bytes, NULL);
	ret = 1;

out:
	free(layout);
	return ret;
}

int ped_disk_commit(PedDisk *disk)
{
	struct device_priv *priv = disk->dev->arch_specific;
	struct wd_volumes vols;
	int ret;

	if (wd_lock_volumes(priv->disk_number, &vols))
		return 0;
	ret = write_partition_table(disk);
	wd_unlock_volumes(&vols);
	priv->committed = ret;
	return ret;
}
