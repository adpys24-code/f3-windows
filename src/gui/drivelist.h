#ifndef HEADER_GUI_DRIVELIST_H
#define HEADER_GUI_DRIVELIST_H

/* Which drives the Drive dropdown lists, and how (A§Drive dropdown). */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

#include "store.h"
#include "theme.h"
#include "usbconn.h"

struct drive {
	int		disk;
	wchar_t		model[64];
	wchar_t		serial[64];
	/* Its volumes' letters, for example L"KL". */
	wchar_t		letters[8];
	uint64_t	size;
	enum bus	bus;
	bool		removable;
	/* A hard drive. */
	bool		seek_penalty;
	/* Windows is on it. */
	bool		is_system;
	struct conn	conn;
	/* Its partition table; TABLE_CURRENT when not known. */
	enum table_type	table;
};

/* The bus for a STORAGE_BUS_TYPE. */
enum bus drive_bus_from(int storage_bus_type);

/* USB drives, memory cards and other drives with removable media;
 * everything with show_all, the Windows disk included.
 */
bool drive_listed(const struct drive *d, bool show_all);

/* False for the Windows disk. */
bool drive_enabled(const struct drive *d);

/* "VendorCo ProductCode (K:) [16.36 GB] · USB · Disk 7" */
void drive_label(const struct drive *d, wchar_t *buf, size_t n);

/* The drive's newest capacity verdict among its history rows (newest
 * first): Check capacity or Fill and verify. NULL when it has none.
 */
const struct history_row *drive_last_verdict(const struct history_row *rows,
	size_t n);

/* The tag after the label, and its colour: "Real, checked today",
 * "Fake, 7.60 GB real", "Not checked", "Hard drive", "Virtual" or "Windows
 * is on this disk". last is drive_last_verdict()'s; now is in seconds
 * since 1970.
 */
void drive_tag(const struct drive *d, const struct history_row *last,
	int64_t now, wchar_t *buf, size_t n, enum role *color);

/* The drive in list that is want: the same serial number, model and size,
 * and among drives alike, the same disk number if one has it. -1 when it's
 * gone.
 */
int drive_find(const struct drive *list, size_t n, const struct drive *want);

/* How many drives in list have d's serial number, model and size. */
size_t drive_twins(const struct drive *list, size_t n, const struct drive *d);

/* a and b are the same drive: alike, and the same disk number. */
bool drive_same(const struct drive *a, const struct drive *b);

/* Drives from text, for --fake-drives (see tests/gui/fake-drives.txt). */
size_t drives_parse(const char *text, struct drive *out, size_t max);

#endif	/* HEADER_GUI_DRIVELIST_H */
