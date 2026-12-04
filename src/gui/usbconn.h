#ifndef HEADER_GUI_USBCONN_H
#define HEADER_GUI_USBCONN_H

/* How a drive is connected (A§Connection type). */

#include <stdbool.h>
#include <stddef.h>
#include <wchar.h>

/* The bus from the drive's storage descriptor. */
enum bus { BUS_USB, BUS_SD, BUS_SATA, BUS_NVME, BUS_VIRTUAL, BUS_OTHER };

struct conn {
	/* Found: the USB port, or an internal bus. */
	bool		known;
	/* Inside the PC: SATA, NVMe, or a USB device built in. */
	bool		internal;
	/* Through a hub that isn't built into the PC. */
	bool		via_hub;
	/* The drive can do USB 3, whatever the port does. */
	bool		device_usb3;
	/* The port's speed: 12, 480, 5000, 10000 or 20000. */
	unsigned int	usb_mbps;
};

/* The USB port disk is plugged into: walks up the device tree to the hub
 * (CM_Get_Parent), then asks the hub
 * (IOCTL_USB_GET_NODE_CONNECTION_INFORMATION_EX and its _V2 form).
 * False when the disk isn't on USB.
 */
bool conn_detect(int disk, struct conn *out);

/* "USB 2.0 (480 Mbit/s), direct to the PC", "SATA, inside the PC". */
void conn_describe(const struct conn *c, enum bus bus, wchar_t *buf,
	size_t n);

/* Only when the port is slower than the drive. */
bool conn_warning(const struct conn *c, wchar_t *buf, size_t n);

#endif	/* HEADER_GUI_USBCONN_H */
