/* How a drive is connected (A§Connection type). */

#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <cfgmgr32.h>
#include <usbioctl.h>
#include <stdio.h>
#include <string.h>

#include "usbconn.h"
#include "win/windisk.h"

#define WARNING	L"⚠ Speeds top out near 40 MB/s here. " \
	L"A USB 3 port would be faster."

/* Plugged into a port the user can reach, by what Windows knows of the
 * port.
 */
static bool removable(DEVINST node)
{
	ULONG caps = 0, len = sizeof(caps);

	return CM_Get_DevNode_Registry_PropertyW(node, CM_DRP_CAPABILITIES,
		NULL, &caps, &len, 0) == CR_SUCCESS &&
		(caps & CM_DEVCAP_REMOVABLE);
}

/* Whether a hub that can be unplugged sits between the device and the
 * PC; the root hub and the hubs built in don't count.
 */
static bool through_hub(DEVINST node)
{
	DEVINST hub;

	while (CM_Get_Parent(&hub, node, 0) == CR_SUCCESS &&
			wd_is_usb_hub(hub)) {
		if (removable(hub))
			return true;
		node = hub;
	}
	return false;
}

static HANDLE open_hub(const WCHAR *path)
{
	HANDLE hub = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_WRITE, NULL,
		OPEN_EXISTING, 0, NULL);

	if (hub == INVALID_HANDLE_VALUE)
		hub = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
			NULL, OPEN_EXISTING, 0, NULL);
	return hub;
}

/* The port's speed in Mbit/s, and whether the device can do USB 3. */
static void port_speed(HANDLE hub, ULONG port, struct conn *c)
{
	union {
		USB_NODE_CONNECTION_INFORMATION_EX	info;
		char	buf[sizeof(USB_NODE_CONNECTION_INFORMATION_EX) +
			32 * sizeof(USB_PIPE_INFO)];
	} u;
	USB_NODE_CONNECTION_INFORMATION_EX_V2 v2;
	DWORD bytes;

	memset(&u, 0, sizeof(u));
	u.info.ConnectionIndex = port;
	if (DeviceIoControl(hub, IOCTL_USB_GET_NODE_CONNECTION_INFORMATION_EX,
			&u, sizeof(u), &u, sizeof(u), &bytes, NULL) &&
			u.info.ConnectionStatus == DeviceConnected) {
		switch (u.info.Speed) {
		case UsbLowSpeed:
		case UsbFullSpeed:
			c->usb_mbps = 12;
			break;
		case UsbHighSpeed:
			c->usb_mbps = 480;
			break;
		case UsbSuperSpeed:
			c->usb_mbps = 5000;
			break;
		}
	}

	memset(&v2, 0, sizeof(v2));
	v2.ConnectionIndex = port;
	v2.Length = sizeof(v2);
	v2.SupportedUsbProtocols.Usb110 = 1;
	v2.SupportedUsbProtocols.Usb200 = 1;
	v2.SupportedUsbProtocols.Usb300 = 1;
	if (DeviceIoControl(hub,
			IOCTL_USB_GET_NODE_CONNECTION_INFORMATION_EX_V2,
			&v2, sizeof(v2), &v2, sizeof(v2), &bytes, NULL)) {
		c->device_usb3 = v2.Flags.DeviceIsSuperSpeedCapableOrHigher;
		if (v2.Flags.DeviceIsOperatingAtSuperSpeedPlusOrHigher)
			c->usb_mbps = 10000;
		else if (v2.Flags.DeviceIsOperatingAtSuperSpeedOrHigher)
			c->usb_mbps = 5000;
	}
	if (c->usb_mbps >= 5000)
		c->device_usb3 = true;
}

bool conn_detect(int disk, struct conn *out)
{
	WCHAR hub_path[1024];
	DWORD node;
	ULONG port;
	HANDLE hub;

	memset(out, 0, sizeof(*out));
	if (wd_find_usb_port(disk, hub_path, 1024, &node, &port))
		return false;

	out->internal = !removable(node);
	out->via_hub = through_hub(node);
	hub = open_hub(hub_path);
	if (hub != INVALID_HANDLE_VALUE) {
		port_speed(hub, port, out);
		CloseHandle(hub);
	}
	out->known = out->usb_mbps != 0;
	return true;
}

static const wchar_t *usb_speed(unsigned int mbps)
{
	switch (mbps) {
	case 12:	return L"USB 1.1 (12 Mbit/s)";
	case 480:	return L"USB 2.0 (480 Mbit/s)";
	case 5000:	return L"USB 3.0 (5 Gbit/s)";
	case 10000:	return L"USB 3.1 (10 Gbit/s)";
	case 20000:	return L"USB 3.2 (20 Gbit/s)";
	}
	return NULL;
}

static const wchar_t *bus_name(enum bus bus)
{
	switch (bus) {
	case BUS_USB:	return L"USB";
	case BUS_SD:	return L"Card reader";
	case BUS_SATA:	return L"SATA";
	case BUS_NVME:	return L"NVMe";
	default:	return NULL;
	}
}

void conn_describe(const struct conn *c, enum bus bus, wchar_t *buf,
	size_t n)
{
	const wchar_t *speed = c->known ? usb_speed(c->usb_mbps) : NULL;
	const wchar_t *name = bus_name(bus);

	if (n == 0)
		return;
	if (speed) {
		const wchar_t *where = c->internal ? L"inside the PC" :
			c->via_hub ? L"through a hub" : L"direct to the PC";

		if (c->usb_mbps == 480 && c->device_usb3)
			swprintf(buf, n, L"USB 3 %ls on a USB 2.0 port "
				L"(480 Mbit/s), %ls",
				bus == BUS_SD ? L"card reader" : L"drive",
				where);
		else
			swprintf(buf, n, L"%ls%ls, %ls",
				bus == BUS_SD ? L"Card reader on " : L"",
				speed, where);
	} else if (bus == BUS_VIRTUAL) {
		swprintf(buf, n, L"%ls",
			L"Virtual disk (a file on another drive)");
	} else if (c->known && c->internal) {
		if (name)
			swprintf(buf, n, L"%ls, inside the PC", name);
		else
			swprintf(buf, n, L"%ls", L"Inside the PC");
	} else {
		swprintf(buf, n, L"%ls", name ? name : L"Not known");
	}
	buf[n - 1] = L'\0';
}

bool conn_warning(const struct conn *c, wchar_t *buf, size_t n)
{
	bool warn = c->known && c->usb_mbps == 480 && c->device_usb3;

	if (n == 0)
		return warn;
	swprintf(buf, n, L"%ls", warn ? WARNING : L"");
	buf[n - 1] = L'\0';
	return warn;
}
