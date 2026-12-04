#ifndef HEADER_WIN_PARTED_H
#define HEADER_WIN_PARTED_H

/* Windows doesn't have libparted.
 * This is the subset of libparted that F3 Fix uses, implemented with
 * the disk API of Windows. It supports the partition tables
 * msdos (MBR) and gpt, and a single partition per table.
 * Like libparted, it only sets the type of the partition;
 * it doesn't create file systems.
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>

typedef long long PedSector;

typedef struct _PedDiskType {
	const char	*name;
} PedDiskType;

typedef struct _PedFileSystemType {
	const char	*name;
} PedFileSystemType;

typedef struct _PedDevice {
	char		*path;
	long long	sector_size;
	PedSector	length;		/* In sectors. */
	void		*arch_specific;
} PedDevice;

typedef struct _PedGeometry {
	PedDevice	*dev;
	PedSector	start;
	PedSector	length;
	PedSector	end;
} PedGeometry;

/* Only exact constraints are supported. */
typedef struct _PedConstraint {
	PedGeometry	geom;
} PedConstraint;

typedef enum {
	PED_PARTITION_NORMAL	= 0x00,
} PedPartitionType;

typedef enum {
	PED_PARTITION_BOOT	= 1,
} PedPartitionFlag;

typedef struct _PedDisk PedDisk;

typedef struct _PedPartition {
	PedDisk			*disk;
	PedGeometry		geom;
	PedPartitionType	type;
	const PedFileSystemType	*fs_type;
	int			boot;
} PedPartition;

struct _PedDisk {
	PedDevice		*dev;
	const PedDiskType	*type;
	PedPartition		*part;
};

PedDiskType *ped_disk_type_get(const char *name);
PedDiskType *ped_disk_type_get_next(const PedDiskType *type);

PedFileSystemType *ped_file_system_type_get(const char *name);
PedFileSystemType *ped_file_system_type_get_next(
	const PedFileSystemType *fs_type);

/* Return NULL and print why on failure. */
PedDevice *ped_device_get(const char *path);
void ped_device_destroy(PedDevice *dev);

PedDisk *ped_disk_new_fresh(PedDevice *dev, const PedDiskType *type);
/* Return 1 on success, and 0 on failure. */
int ped_disk_add_partition(PedDisk *disk, PedPartition *part,
	const PedConstraint *constraint);
int ped_disk_commit(PedDisk *disk);
void ped_disk_destroy(PedDisk *disk);

PedPartition *ped_partition_new(const PedDisk *disk, PedPartitionType type,
	const PedFileSystemType *fs_type, PedSector start, PedSector end);
int ped_partition_set_flag(PedPartition *part, PedPartitionFlag flag,
	int state);
void ped_partition_destroy(PedPartition *part);

PedGeometry *ped_geometry_new(const PedDevice *dev, PedSector start,
	PedSector length);
void ped_geometry_destroy(PedGeometry *geom);

PedConstraint *ped_constraint_exact(const PedGeometry *geom);
void ped_constraint_destroy(PedConstraint *constraint);

#endif	/* HEADER_WIN_PARTED_H */
