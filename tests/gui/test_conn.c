/* How a drive is connected. */

#include <stdlib.h>
#include <wchar.h>

#include "../check.h"
#include "wcheck.h"
#include "gui/usbconn.h"
#include "win/windisk.h"

#define WARNING	L"⚠ Speeds top out near 40 MB/s here. " \
	L"A USB 3 port would be faster."

static struct conn usb(unsigned int mbps, bool via_hub, bool device_usb3)
{
	struct conn c = {0};

	c.known = true;
	c.usb_mbps = mbps;
	c.via_hub = via_hub;
	c.device_usb3 = device_usb3;
	return c;
}

static struct conn inside(void)
{
	struct conn c = {0};

	c.known = c.internal = true;
	return c;
}

static void describes(struct conn c, enum bus bus, const wchar_t *want)
{
	wchar_t buf[128];

	conn_describe(&c, bus, buf, 128);
	CHECK_WSTR(buf, want);
}

static void test_describe(void)
{
	struct conn none = {0};

	describes(usb(480, false, false), BUS_USB,
		L"USB 2.0 (480 Mbit/s), direct to the PC");
	describes(usb(5000, true, true), BUS_USB,
		L"USB 3.0 (5 Gbit/s), through a hub");
	describes(inside(), BUS_SATA, L"SATA, inside the PC");
	describes(inside(), BUS_NVME, L"NVMe, inside the PC");
	describes(inside(), BUS_SD, L"Card reader, inside the PC");
	describes(inside(), BUS_OTHER, L"Inside the PC");

	describes(usb(12, false, false), BUS_USB,
		L"USB 1.1 (12 Mbit/s), direct to the PC");
	describes(usb(10000, false, true), BUS_USB,
		L"USB 3.1 (10 Gbit/s), direct to the PC");
	describes(usb(20000, true, true), BUS_USB,
		L"USB 3.2 (20 Gbit/s), through a hub");
	describes(usb(480, false, true), BUS_USB,
		L"USB 3 drive on a USB 2.0 port (480 Mbit/s), direct to the PC");
	describes(usb(5000, false, true), BUS_SD,
		L"Card reader on USB 3.0 (5 Gbit/s), direct to the PC");
	describes(usb(480, false, true), BUS_SD,
		L"USB 3 card reader on a USB 2.0 port (480 Mbit/s), "
		L"direct to the PC");
	/* A reader built into the PC, on its USB. */
	{
		struct conn c = usb(480, false, false);

		c.internal = true;
		describes(c, BUS_SD,
			L"Card reader on USB 2.0 (480 Mbit/s), inside the PC");
		describes(c, BUS_USB, L"USB 2.0 (480 Mbit/s), inside the PC");
	}
	/* A speed with no name. */
	describes(usb(1, false, false), BUS_USB, L"USB");

	describes(none, BUS_VIRTUAL, L"Virtual disk (a file on another drive)");
	describes(none, BUS_USB, L"USB");
	describes(none, BUS_SD, L"Card reader");
	describes(none, BUS_SATA, L"SATA");
	describes(none, BUS_OTHER, L"Not known");
}

static void warns(struct conn c, bool want)
{
	wchar_t buf[128];

	wcscpy(buf, L"left over");
	CHECK(conn_warning(&c, buf, 128) == want);
	CHECK_WSTR(buf, want ? WARNING : L"");
}

static void test_warning(void)
{
	warns(usb(480, false, true), true);
	warns(usb(480, true, true), true);
	warns(usb(480, false, false), false);
	warns(usb(5000, false, true), false);
	warns(usb(12, false, true), false);
	warns(inside(), false);
}

static void test_short_buffer(void)
{
	struct conn c = usb(480, false, true);
	wchar_t buf[12];

	wmemset(buf, L'#', 12);
	conn_describe(&c, BUS_USB, buf, 8);
	CHECK(wcslen(buf) == 7);
	CHECK(buf[8] == L'#');

	wmemset(buf, L'#', 12);
	CHECK(conn_warning(&c, buf, 8));
	CHECK(wcslen(buf) == 7);
	CHECK(buf[8] == L'#');
}

/* The port number from a USB device's location; ASMedia's driver gives
 * the device's address where Microsoft's gives the port.
 */
static void test_port_location(void)
{
	ULONG port = 99;

	CHECK(wd_parse_port_location(L"Port_#0004.Hub_#0003", &port));
	CHECK(port == 4);
	CHECK(wd_parse_port_location(L"Port_#0012.Hub_#0001", &port));
	CHECK(port == 12);
	CHECK(wd_parse_port_location(L"Port_#1", &port));
	CHECK(port == 1);
	port = 99;
	CHECK(!wd_parse_port_location(L"Port_#0000.Hub_#0003", &port));
	CHECK(!wd_parse_port_location(L"Port_#.Hub_#0003", &port));
	CHECK(!wd_parse_port_location(L"Port_#abcd", &port));
	CHECK(!wd_parse_port_location(L"Port_#99999999999", &port));
	CHECK(!wd_parse_port_location(L"PCIROOT(0)#PCI(1400)", &port));
	CHECK(!wd_parse_port_location(L"", &port));
	CHECK(!wd_parse_port_location(NULL, &port));
	CHECK(port == 99);
}

static void test_detect(void)
{
	struct conn c;

	memset(&c, 0xff, sizeof(c));
	CHECK(!conn_detect(99, &c));
	CHECK(!c.known && !c.internal && !c.via_hub && !c.device_usb3);
	CHECK(c.usb_mbps == 0);

	memset(&c, 0xff, sizeof(c));
	CHECK(!conn_detect(-1, &c));
	CHECK(!c.known && c.usb_mbps == 0);
}

int main(void)
{
	printf("test_conn\n");
	test_describe();
	test_warning();
	test_short_buffer();
	test_port_location();
	test_detect();
	return check_report();
}
