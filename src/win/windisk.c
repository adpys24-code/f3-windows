#define WIN32_LEAN_AND_MEAN

#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <inttypes.h>
#include <err.h>
#include <windows.h>
#include <winioctl.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <usbioctl.h>

#include "windisk.h"
#include "compat.h"

#define DIM(x)	(sizeof(x) / sizeof((x)[0]))

/* GUID_DEVINTERFACE_DISK and GUID_DEVINTERFACE_USB_HUB; defined here
 * to avoid linking with a library just for them.
 */
static const GUID disk_iface_guid = {0x53F56307, 0xB6BF, 0x11D0,
	{0x94, 0xF2, 0x00, 0xA0, 0xC9, 0x1E, 0xFB, 0x8B}};
static const GUID usb_hub_iface_guid = {0xF18A0E88, 0xC30C, 0x11D0,
	{0x88, 0x15, 0x00, 0xA0, 0xC9, 0x06, 0xBE, 0xD8}};

/* How long to wait for programs to release a volume. */
#define LOCK_TRIES	20
#define LOCK_WAIT_MS	100

/* Largest request of a single ReadFile() or WriteFile().
 * It must be a multiple of every sector size.
 */
#define MAX_IO_BYTES	(1U << 24)

/*
 *	Errors
 */

void wd_warn(DWORD error, const char *fmt, ...)
{
	char msg[512];
	va_list ap;
	DWORD len;

	len = FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM |
		FORMAT_MESSAGE_IGNORE_INSERTS, NULL, error, 0,
		msg, sizeof(msg), NULL);
	/* Remove the trailing period and line break. */
	while (len > 0 && (msg[len - 1] == '\n' || msg[len - 1] == '\r' ||
			msg[len - 1] == '.' || msg[len - 1] == ' '))
		len--;
	msg[len] = '\0';

	fflush(stdout);
	fprintf(stderr, "%s: ", getprogname());
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	if (len)
		fprintf(stderr, ": %s (Windows error %lu)\n", msg, error);
	else
		fprintf(stderr, ": Windows error %lu\n", error);
}

static int error_to_errno(DWORD error)
{
	switch (error) {
	case ERROR_ACCESS_DENIED:
		return EACCES;
	case ERROR_WRITE_PROTECT:
		return EROFS;
	case ERROR_INVALID_PARAMETER:
	case ERROR_INVALID_HANDLE:
	case ERROR_INVALID_USER_BUFFER:
	case ERROR_NOACCESS:
		return EINVAL;
	case ERROR_NOT_ENOUGH_MEMORY:
	case ERROR_OUTOFMEMORY:
		return ENOMEM;
	case ERROR_DEVICE_NOT_CONNECTED:
	case ERROR_NO_SUCH_DEVICE:
	case ERROR_NOT_READY:
	case ERROR_DEV_NOT_EXIST:
	case ERROR_DEVICE_REMOVED:
		/* The drive is gone. */
		return ENODEV;
	default:
		/* Failures of the drive, which F3 expects from
		 * fake drives.
		 */
		return EIO;
	}
}

static int io_error(DWORD error, const char *op, uint64_t offset)
{
	int errnum = error_to_errno(error);
	if (errnum != EIO && errnum != ENODEV) {
		/* Only failures of the drive are expected. */
		wd_warn(error, "Unexpected failure to %s at byte %" PRIu64,
			op, offset);
	}
	errno = errnum;
	return -errnum;
}

/*
 *	Names
 */

static inline bool is_slash(char c)
{
	return c == '\\' || c == '/';
}

/* Number of the disk that holds volume @letter, or -1 if unknown. */
static int volume_disk_number(char letter)
{
	char path[] = "\\\\.\\X:";
	union {
		VOLUME_DISK_EXTENTS	extents;
		char			buf[sizeof(VOLUME_DISK_EXTENTS) +
			7 * sizeof(DISK_EXTENT)];
	} u;
	HANDLE volume;
	DWORD bytes;
	int disk_number = -1;

	path[4] = letter;
	/* No access rights are needed to query the extents. */
	volume = CreateFileA(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
		NULL, OPEN_EXISTING, 0, NULL);
	if (volume == INVALID_HANDLE_VALUE)
		return -1;
	if (DeviceIoControl(volume, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS,
			NULL, 0, &u, sizeof(u), &bytes, NULL) &&
			u.extents.NumberOfDiskExtents > 0)
		disk_number = u.extents.Extents[0].DiskNumber;
	CloseHandle(volume);
	return disk_number;
}

enum wd_name_kind wd_parse_name(const char *name, int *pdisk_number)
{
	const char *p = name;

	*pdisk_number = -1;

	/* Skip the prefix of the device namespace: \\.\ or \\?\ */
	if (is_slash(p[0]) && is_slash(p[1]) && (p[2] == '.' || p[2] == '?')
			&& is_slash(p[3]))
		p += 4;

	if (!_strnicmp(p, "PhysicalDrive", 13)) {
		char *end;
		long number;

		p += 13;
		if (!isdigit((unsigned char)*p))
			return WDNK_UNKNOWN;
		errno = 0;
		number = strtol(p, &end, 10);
		if (*end || errno || number > INT_MAX)
			return WDNK_UNKNOWN;
		*pdisk_number = number;
		return WDNK_DISK;
	}

	if (isalpha((unsigned char)p[0]) && p[1] == ':' &&
			(p[2] == '\0' || (is_slash(p[2]) && p[3] == '\0'))) {
		*pdisk_number = volume_disk_number(p[0]);
		return WDNK_VOLUME;
	}

	return WDNK_UNKNOWN;
}

void wd_explain_not_disk(const char *name, enum wd_name_kind kind,
	int disk_number)
{
	fflush(stdout);
	switch (kind) {
	case WDNK_VOLUME:
		if (disk_number >= 0) {
			fprintf(stderr, "Device `%s' is a volume of disk `\\\\.\\PhysicalDrive%i'.\n"
				"You must run %s on the disk device, that is, replace `%s' with `\\\\.\\PhysicalDrive%i'\n",
				name, disk_number, getprogname(), name,
				disk_number);
			break;
		}
		fprintf(stderr, "Can't find the disk of drive `%s'.\n",
			name);
		break;

	case WDNK_UNKNOWN:
		fprintf(stderr, "Device `%s' is not a disk device.\n", name);
		break;

	default:
		return;
	}
	fprintf(stderr, "Disk devices are named \\\\.\\PhysicalDriveN, where N is the number of the disk.\n"
		"To list the disks and their numbers, run the PowerShell command Get-Disk\n");
}

/*
 *	Disks
 */

/* Is Windows running from disk @disk_number? */
static bool is_system_disk(int disk_number)
{
	char dir[MAX_PATH];
	UINT len = GetSystemWindowsDirectoryA(dir, sizeof(dir));
	if (len < 2 || len >= sizeof(dir) || dir[1] != ':')
		return false;
	return volume_disk_number(dir[0]) == disk_number;
}

HANDLE wd_open_disk(int disk_number, const char *name)
{
	char path[32];
	HANDLE disk;
	DWORD error;

	/* Locking the volumes of the disk of the running Windows would
	 * force them to dismount, and writing to the disk would corrupt
	 * the system.
	 */
	if (is_system_disk(disk_number)) {
		fflush(stdout);
		fprintf(stderr, "Device `%s' is the disk that Windows is running from; %s doesn't use it.\n"
			"To list the disks and their numbers, run the PowerShell command Get-Disk\n",
			name, getprogname());
		return INVALID_HANDLE_VALUE;
	}

	snprintf(path, sizeof(path), "\\\\.\\PhysicalDrive%i", disk_number);
	disk = CreateFileA(path, GENERIC_READ | GENERIC_WRITE,
		FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
		FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH, NULL);
	if (disk != INVALID_HANDLE_VALUE)
		return disk;

	error = GetLastError();
	fflush(stdout);
	switch (error) {
	case ERROR_ACCESS_DENIED:
		fprintf(stderr, "Your user doesn't have access to device `%s'.\n"
			"Try to run this program in a terminal opened with \"Run as administrator\":\n"
			"%s %s\n"
			"In case you don't have access to an administrator account, use f3write/f3read.\n",
			name, getprogname(), name);
		break;

	case ERROR_FILE_NOT_FOUND:
	case ERROR_PATH_NOT_FOUND:
		fprintf(stderr, "Device `%s' doesn't exist.\n"
			"To list the disks and their numbers, run the PowerShell command Get-Disk\n",
			name);
		break;

	default:
		wd_warn(error, "Can't open device `%s'", name);
		break;
	}
	return INVALID_HANDLE_VALUE;
}

DWORD wd_get_size(HANDLE disk, uint64_t *psize_byte,
	unsigned int *psector_size)
{
	GET_LENGTH_INFORMATION length;
	DISK_GEOMETRY geometry;
	DWORD bytes;

	if (!DeviceIoControl(disk, IOCTL_DISK_GET_LENGTH_INFO, NULL, 0,
			&length, sizeof(length), &bytes, NULL))
		return GetLastError();
	if (!DeviceIoControl(disk, IOCTL_DISK_GET_DRIVE_GEOMETRY, NULL, 0,
			&geometry, sizeof(geometry), &bytes, NULL))
		return GetLastError();

	*psize_byte = length.Length.QuadPart;
	*psector_size = geometry.BytesPerSector;
	return 0;
}

DWORD wd_is_writable(HANDLE disk)
{
	DWORD bytes;
	if (DeviceIoControl(disk, IOCTL_DISK_IS_WRITABLE, NULL, 0, NULL, 0,
			&bytes, NULL))
		return 0;
	return GetLastError();
}

/* Copy the string at @offset of a STORAGE_DEVICE_DESCRIPTOR,
 * and remove the spaces around it.
 */
static void copy_desc_string(char *dst, size_t dst_len, const char *desc,
	DWORD desc_len, DWORD offset)
{
	const char *start, *end;
	size_t len;

	dst[0] = '\0';
	if (offset == 0 || offset >= desc_len)
		return;

	start = desc + offset;
	end = start;
	while (end < desc + desc_len && *end)
		end++;
	while (start < end && isspace((unsigned char)*start))
		start++;
	while (end > start && isspace((unsigned char)end[-1]))
		end--;

	len = end - start;
	if (len >= dst_len)
		len = dst_len - 1;
	memcpy(dst, start, len);
	dst[len] = '\0';
}

DWORD wd_get_identity(HANDLE disk, struct wd_identity *id)
{
	STORAGE_PROPERTY_QUERY query;
	union {
		STORAGE_DEVICE_DESCRIPTOR	desc;
		char				buf[1024];
	} u;
	DWORD bytes;

	memset(id, 0, sizeof(*id));
	memset(&query, 0, sizeof(query));
	memset(&u, 0, sizeof(u));
	query.PropertyId = StorageDeviceProperty;
	query.QueryType = PropertyStandardQuery;
	if (!DeviceIoControl(disk, IOCTL_STORAGE_QUERY_PROPERTY,
			&query, sizeof(query), &u, sizeof(u), &bytes, NULL))
		return GetLastError();

	id->bus_type = u.desc.BusType;
	id->removable_media = u.desc.RemovableMedia;
	copy_desc_string(id->vendor, sizeof(id->vendor), u.buf, bytes,
		u.desc.VendorIdOffset);
	copy_desc_string(id->product, sizeof(id->product), u.buf, bytes,
		u.desc.ProductIdOffset);
	copy_desc_string(id->serial, sizeof(id->serial), u.buf, bytes,
		u.desc.SerialNumberOffset);
	return 0;
}

static bool same_identity(const struct wd_identity *a,
	const struct wd_identity *b)
{
	return a->bus_type == b->bus_type &&
		!strcmp(a->vendor, b->vendor) &&
		!strcmp(a->product, b->product) &&
		!strcmp(a->serial, b->serial);
}

static int get_disk_number(HANDLE disk)
{
	STORAGE_DEVICE_NUMBER number;
	DWORD bytes;
	if (!DeviceIoControl(disk, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0,
			&number, sizeof(number), &bytes, NULL))
		return -1;
	return number.DeviceNumber;
}

typedef bool (*disk_cb)(const WCHAR *path, DEVINST devinst, void *data);

/* Call @cb for each present disk until @cb returns true.
 * Return true if @cb returned true.
 */
static bool for_each_disk(disk_cb cb, void *data)
{
	HDEVINFO set;
	SP_DEVICE_INTERFACE_DATA iface;
	DWORD i;
	bool found = false;

	set = SetupDiGetClassDevsW(&disk_iface_guid, NULL, NULL,
		DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
	if (set == INVALID_HANDLE_VALUE)
		return false;

	iface.cbSize = sizeof(iface);
	for (i = 0; !found && SetupDiEnumDeviceInterfaces(set, NULL,
			&disk_iface_guid, i, &iface); i++) {
		union {
			SP_DEVICE_INTERFACE_DETAIL_DATA_W	detail;
			char					buf[2048];
		} u;
		SP_DEVINFO_DATA info;

		u.detail.cbSize = sizeof(u.detail);
		info.cbSize = sizeof(info);
		if (!SetupDiGetDeviceInterfaceDetailW(set, &iface, &u.detail,
				sizeof(u), NULL, &info))
			continue;
		found = cb(u.detail.DevicePath, info.DevInst, data);
	}

	SetupDiDestroyDeviceInfoList(set);
	return found;
}

struct find_identity {
	const struct wd_identity	*id;
	int				count;
	int				disk_number;
	uint64_t			size_byte;
};

static bool match_identity(const WCHAR *path, DEVINST devinst, void *data)
{
	struct find_identity *find = data;
	struct wd_identity id;
	unsigned int sector_size;
	HANDLE disk;

	(void)devinst;
	disk = CreateFileW(path, GENERIC_READ,
		FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0,
		NULL);
	if (disk == INVALID_HANDLE_VALUE)
		return false;

	if (!wd_get_identity(disk, &id) && same_identity(&id, find->id)) {
		int disk_number = get_disk_number(disk);
		uint64_t size_byte;

		/* Without media, there is no size. */
		if (wd_get_size(disk, &size_byte, &sector_size))
			size_byte = 0;
		if (disk_number >= 0 && find->count++ == 0) {
			find->disk_number = disk_number;
			find->size_byte = size_byte;
		}
	}

	CloseHandle(disk);
	/* Every disk is looked at: drives alike are counted. */
	return false;
}

int wd_count_disks(const struct wd_identity *id, int *pdisk_number,
	uint64_t *psize_byte)
{
	struct find_identity find = {id, 0, -1, 0};

	for_each_disk(match_identity, &find);
	*pdisk_number = find.disk_number;
	*psize_byte = find.size_byte;
	return find.count;
}

struct find_devinst {
	int	disk_number;
	DEVINST	devinst;
};

static bool match_disk_number(const WCHAR *path, DEVINST devinst,
	void *data)
{
	struct find_devinst *find = data;
	bool match;
	HANDLE disk;

	/* No access rights are needed to get the number of the disk. */
	disk = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
		OPEN_EXISTING, 0, NULL);
	if (disk == INVALID_HANDLE_VALUE)
		return false;
	match = get_disk_number(disk) == find->disk_number;
	CloseHandle(disk);

	if (match)
		find->devinst = devinst;
	return match;
}

/* If @devinst is a USB hub, return true and the path to open the hub. */
static bool get_hub_path(DEVINST devinst, WCHAR *path, size_t path_len)
{
	WCHAR id[MAX_DEVICE_ID_LEN];
	WCHAR *list;
	ULONG len;
	bool found = false;

	if (CM_Get_Device_IDW(devinst, id, DIM(id), 0) != CR_SUCCESS)
		return false;
	if (CM_Get_Device_Interface_List_SizeW(&len,
			(LPGUID)&usb_hub_iface_guid, id,
			CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS ||
			len <= 1)
		return false;

	list = malloc(len * sizeof(*list));
	if (!list)
		return false;
	if (CM_Get_Device_Interface_ListW((LPGUID)&usb_hub_iface_guid,
			id, list, len, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) ==
			CR_SUCCESS && list[0] && wcslen(list) < path_len) {
		wcscpy(path, list);
		found = true;
	}
	free(list);
	return found;
}

struct list_disks {
	int	*numbers;
	size_t	max, count;
};

static bool add_disk_number(const WCHAR *path, DEVINST devinst, void *data)
{
	struct list_disks *list = data;
	HANDLE disk;
	int number;

	(void)devinst;
	disk = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
		OPEN_EXISTING, 0, NULL);
	if (disk == INVALID_HANDLE_VALUE)
		return false;
	number = get_disk_number(disk);
	CloseHandle(disk);

	if (number >= 0) {
		if (list->count < list->max)
			list->numbers[list->count] = number;
		list->count++;
	}
	return false;
}

size_t wd_list_disks(int *numbers, size_t max)
{
	struct list_disks list = {numbers, max, 0};

	for_each_disk(add_disk_number, &list);
	return list.count;
}

bool wd_is_usb_hub(DWORD devinst)
{
	WCHAR path[1024];
	return get_hub_path(devinst, path, DIM(path));
}

bool wd_parse_port_location(const WCHAR *location, ULONG *pport)
{
	static const WCHAR prefix[] = L"Port_#";
	const WCHAR *s;
	ULONG port = 0;

	if (!location || wcsncmp(location, prefix, DIM(prefix) - 1))
		return false;
	s = location + DIM(prefix) - 1;
	if (*s < L'0' || *s > L'9')
		return false;
	for (; *s >= L'0' && *s <= L'9'; s++) {
		if (port > 9999)
			return false;
		port = port * 10 + (*s - L'0');
	}
	if (port == 0 || (*s && *s != L'.'))
		return false;
	*pport = port;
	return true;
}

/* The number of the port @node is plugged into. Its location says;
 * the address is the port only for Microsoft's hub driver: ASMedia's
 * gives the device's USB address there.
 */
static bool get_port(DEVINST node, ULONG *pport)
{
	WCHAR location[256];
	ULONG len = sizeof(location);

	if (CM_Get_DevNode_Registry_PropertyW(node,
			CM_DRP_LOCATION_INFORMATION, NULL, location, &len, 0) ==
			CR_SUCCESS && len >= sizeof(WCHAR)) {
		location[DIM(location) - 1] = L'\0';
		if (wd_parse_port_location(location, pport))
			return true;
	}
	len = sizeof(*pport);
	return CM_Get_DevNode_Registry_PropertyW(node, CM_DRP_ADDRESS, NULL,
		pport, &len, 0) == CR_SUCCESS;
}

int wd_find_usb_port(int disk_number, WCHAR *hub_path, size_t hub_path_len,
	DWORD *pnode, ULONG *pport)
{
	struct find_devinst find = {disk_number, 0};
	DEVINST node, parent;
	ULONG port;

	if (disk_number < 0 || !for_each_disk(match_disk_number, &find))
		return -ENODEV;

	/* Walk up the tree of devices until the parent is a USB hub. */
	node = find.devinst;
	for (;;) {
		if (CM_Get_Parent(&parent, node, 0) != CR_SUCCESS)
			return -EINVAL;
		if (get_hub_path(parent, hub_path, hub_path_len))
			break;
		node = parent;
	}

	/* @node is plugged into the hub @parent. */
	if (!get_port(node, &port))
		return -ENOENT;

	*pnode = node;
	*pport = port;
	return 0;
}

int wd_cycle_usb_port(int disk_number)
{
	WCHAR hub_path[1024];
	USB_CYCLE_PORT_PARAMS params;
	ULONG port;
	HANDLE hub;
	DWORD node, bytes, error;
	BOOL ok;

	switch (wd_find_usb_port(disk_number, hub_path, DIM(hub_path),
			&node, &port)) {
	case 0:
		break;
	case -ENODEV:
		warnx("Can't find disk %i among the devices of Windows",
			disk_number);
		return -ENODEV;
	case -EINVAL:
		warnx("Disk %i is not backed by a USB device", disk_number);
		return -EINVAL;
	default:
		warnx("Can't find the USB port of disk %i", disk_number);
		return -EINVAL;
	}

	hub = CreateFileW(hub_path, GENERIC_WRITE, FILE_SHARE_WRITE, NULL,
		OPEN_EXISTING, 0, NULL);
	if (hub == INVALID_HANDLE_VALUE) {
		wd_warn(GetLastError(), "Can't open the USB hub of disk %i",
			disk_number);
		return -EACCES;
	}

	memset(&params, 0, sizeof(params));
	params.ConnectionIndex = port;
	ok = DeviceIoControl(hub, IOCTL_USB_HUB_CYCLE_PORT,
		&params, sizeof(params), &params, sizeof(params),
		&bytes, NULL);
	error = GetLastError();
	CloseHandle(hub);
	if (!ok) {
		wd_warn(error, "Can't reset port %lu of the USB hub of disk %i",
			port, disk_number);
		return -EIO;
	}
	return 0;
}

/*
 *	Volumes
 */

static bool volume_on_disk(HANDLE volume, int disk_number)
{
	union {
		VOLUME_DISK_EXTENTS	extents;
		char			buf[sizeof(VOLUME_DISK_EXTENTS) +
			31 * sizeof(DISK_EXTENT)];
	} u;
	const DISK_EXTENT *extent;
	DWORD bytes, i;

	if (!DeviceIoControl(volume, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS,
			NULL, 0, &u, sizeof(u), &bytes, NULL))
		return false;

	extent = u.extents.Extents;
	for (i = 0; i < u.extents.NumberOfDiskExtents; i++)
		if ((int)extent[i].DiskNumber == disk_number)
			return true;
	return false;
}

/* @volume_name ends with a backslash. */
static void volume_display_name(const WCHAR *volume_name, WCHAR *display,
	DWORD display_len)
{
	DWORD len;

	/* The first mount point, for example, E:\ */
	if (GetVolumePathNamesForVolumeNameW(volume_name, display,
			display_len, &len) && display[0])
		return;

	wcsncpy(display, volume_name, display_len - 1);
	display[display_len - 1] = L'\0';
}

static int lock_volume(HANDLE volume, const WCHAR *display)
{
	DWORD bytes;
	int i;

	for (i = 0; i < LOCK_TRIES; i++) {
		if (DeviceIoControl(volume, FSCTL_LOCK_VOLUME, NULL, 0,
				NULL, 0, &bytes, NULL))
			goto dismount;
		Sleep(LOCK_WAIT_MS);
	}

	/* Programs (e.g. File Explorer) still use the volume.
	 * Dismounting it invalidates their open files,
	 * so the lock succeeds.
	 */
	printf("Volume %ls is in use, forcing it to dismount\n", display);
	fflush(stdout);
	if (DeviceIoControl(volume, FSCTL_DISMOUNT_VOLUME, NULL, 0,
			NULL, 0, &bytes, NULL) &&
		DeviceIoControl(volume, FSCTL_LOCK_VOLUME, NULL, 0,
			NULL, 0, &bytes, NULL))
		goto dismount;

	wd_warn(GetLastError(),
		"Can't lock volume %ls; close the programs that are using it, and try again",
		display);
	return -1;

dismount:
	if (!DeviceIoControl(volume, FSCTL_DISMOUNT_VOLUME, NULL, 0,
			NULL, 0, &bytes, NULL)) {
		wd_warn(GetLastError(), "Can't dismount volume %ls", display);
		DeviceIoControl(volume, FSCTL_UNLOCK_VOLUME, NULL, 0,
			NULL, 0, &bytes, NULL);
		return -1;
	}
	return 0;
}

int wd_lock_volumes(int disk_number, struct wd_volumes *vols)
{
	WCHAR name[MAX_PATH];
	HANDLE find;

	vols->handles = NULL;
	vols->count = 0;

	find = FindFirstVolumeW(name, DIM(name));
	if (find == INVALID_HANDLE_VALUE)
		return 0; /* There are no volumes. */

	do {
		WCHAR display[MAX_PATH + 1];
		size_t len = wcslen(name);
		HANDLE volume, *handles;

		if (len == 0 || name[len - 1] != L'\\')
			continue;

		/* Without the trailing backslash, CreateFileW() opens
		 * the volume instead of its root directory.
		 */
		name[len - 1] = L'\0';
		volume = CreateFileW(name, GENERIC_READ | GENERIC_WRITE,
			FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
			OPEN_EXISTING, 0, NULL);
		name[len - 1] = L'\\';
		if (volume == INVALID_HANDLE_VALUE)
			continue;

		if (!volume_on_disk(volume, disk_number)) {
			CloseHandle(volume);
			continue;
		}

		handles = realloc(vols->handles,
			(vols->count + 1) * sizeof(*handles));
		if (!handles) {
			warnx("%s(): Out of memory", __func__);
			goto error;
		}
		vols->handles = handles;

		volume_display_name(name, display, DIM(display));
		if (lock_volume(volume, display))
			goto error;
		vols->handles[vols->count++] = volume;
		continue;

error:
		CloseHandle(volume);
		FindVolumeClose(find);
		wd_unlock_volumes(vols);
		return -1;
	} while (FindNextVolumeW(find, name, DIM(name)));

	FindVolumeClose(find);
	return 0;
}

void wd_unlock_volumes(struct wd_volumes *vols)
{
	unsigned int i;

	for (i = 0; i < vols->count; i++) {
		DWORD bytes;
		/* Windows mounts the volume again when it's next used. */
		DeviceIoControl(vols->handles[i], FSCTL_UNLOCK_VOLUME,
			NULL, 0, NULL, 0, &bytes, NULL);
		CloseHandle(vols->handles[i]);
	}
	free(vols->handles);
	vols->handles = NULL;
	vols->count = 0;
}

/*
 *	I/O
 */

static inline void set_offset(OVERLAPPED *ov, uint64_t offset)
{
	memset(ov, 0, sizeof(*ov));
	ov->Offset = (DWORD)offset;
	ov->OffsetHigh = (DWORD)(offset >> 32);
}

int wd_pread(HANDLE disk, void *buf, uint64_t len, uint64_t offset)
{
	char *p = buf;

	while (len > 0) {
		DWORD chunk = len < MAX_IO_BYTES ? len : MAX_IO_BYTES;
		DWORD done;
		OVERLAPPED ov;

		/* With an OVERLAPPED, a synchronous handle reads at
		 * the given offset.
		 */
		set_offset(&ov, offset);
		if (!ReadFile(disk, p, chunk, &done, &ov))
			return io_error(GetLastError(), "read", offset);
		if (!done) {
			/* Tried to read beyond the end of the disk. */
			errno = EIO;
			return -EIO;
		}
		p += done;
		len -= done;
		offset += done;
	}
	return 0;
}

int wd_pwrite(HANDLE disk, const void *buf, uint64_t len, uint64_t offset)
{
	const char *p = buf;

	while (len > 0) {
		DWORD chunk = len < MAX_IO_BYTES ? len : MAX_IO_BYTES;
		DWORD done;
		OVERLAPPED ov;

		set_offset(&ov, offset);
		if (!WriteFile(disk, p, chunk, &done, &ov))
			return io_error(GetLastError(), "write", offset);
		if (!done) {
			errno = EIO;
			return -EIO;
		}
		p += done;
		len -= done;
		offset += done;
	}
	return 0;
}

int wd_flush(HANDLE disk)
{
	DWORD error;

	if (FlushFileBuffers(disk))
		return 0;

	error = GetLastError();
	/* Some drives don't have a cache to flush. */
	if (error == ERROR_INVALID_FUNCTION || error == ERROR_NOT_SUPPORTED)
		return 0;
	return io_error(error, "flush the cache", 0);
}
