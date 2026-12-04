/* Which drives the Drive dropdown lists, and how (A§Drive dropdown). */

#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "drivelist.h"
#include "units.h"

#define SEP	L" · "

enum bus drive_bus_from(int t)
{
	/* STORAGE_BUS_TYPE, from winioctl.h. */
	switch (t) {
	case 7:		return BUS_USB;		/* BusTypeUsb */
	case 12:				/* BusTypeSd */
	case 13:	return BUS_SD;		/* BusTypeMmc */
	case 3:					/* BusTypeAta */
	case 11:	return BUS_SATA;	/* BusTypeSata */
	case 17:	return BUS_NVME;	/* BusTypeNvme */
	case 14:				/* BusTypeVirtual */
	case 15:	return BUS_VIRTUAL;	/* BusTypeFileBackedVirtual */
	default:	return BUS_OTHER;
	}
}

bool drive_listed(const struct drive *d, bool show_all)
{
	if (show_all)
		return true;
	if (d->is_system)
		return false;
	return d->bus == BUS_USB || d->bus == BUS_SD ||
		(d->bus == BUS_OTHER && d->removable);
}

bool drive_enabled(const struct drive *d)
{
	return !d->is_system;
}

void drive_label(const struct drive *d, wchar_t *buf, size_t n)
{
	wchar_t letters[40] = L"", size[32], bus[32] = L"";
	size_t i, len = 0;

	if (n == 0)
		return;
	for (i = 0; i < 8 && d->letters[i]; i++)
		len += swprintf(letters + len, 40 - len, L"%ls%lc:",
			i ? L", " : L" (", d->letters[i]);
	if (len)
		wcscat(letters, L")");
	units_size(d->size, false, size, 32);
	switch (d->bus) {
	case BUS_USB:	wcscpy(bus, SEP L"USB"); break;
	case BUS_SD:	wcscpy(bus, SEP L"Card reader"); break;
	case BUS_SATA:	wcscpy(bus, SEP L"SATA"); break;
	case BUS_NVME:	wcscpy(bus, SEP L"NVMe"); break;
	default:	break;
	}

	swprintf(buf, n, L"%ls%ls [%ls]%ls" SEP L"Disk %d",
		d->model[0] ? d->model : L"Unknown drive", letters, size, bus,
		d->disk);
	buf[n - 1] = L'\0';
}

/* A capacity verdict: real, or fake. */
static bool verdict_real(const struct history_row *r)
{
	return !strcmp(r->verdict, "good");
}

static bool verdict_fake(const struct history_row *r)
{
	static const char *const fake[] = {
		"bad", "limbo", "wraparound", "chain",
	};
	size_t i;

	for (i = 0; i < sizeof(fake) / sizeof(fake[0]); i++)
		if (!strcmp(r->verdict, fake[i]))
			return r->action == ACT_CHECK || i == 0;
	return false;
}

const struct history_row *drive_last_verdict(const struct history_row *rows,
	size_t n)
{
	size_t i;

	for (i = 0; rows && i < n; i++) {
		if (rows[i].action != ACT_CHECK && rows[i].action != ACT_FILL)
			continue;
		if (verdict_real(&rows[i]) || verdict_fake(&rows[i]))
			return &rows[i];
	}
	return NULL;
}

/* Days from when to now, by the local calendar; never below zero. */
static long days_between(int64_t when, int64_t now)
{
	struct tm a, b;
	time_t t;

	if (when >= now)
		return 0;
	t = (time_t)when;
	if (localtime_s(&a, &t))
		return 0;
	t = (time_t)now;
	if (localtime_s(&b, &t))
		return 0;
	/* Midday, so a change of clocks can't move a day. */
	a.tm_hour = b.tm_hour = 12;
	a.tm_min = b.tm_min = a.tm_sec = b.tm_sec = 0;
	a.tm_isdst = b.tm_isdst = -1;
	return (long)((difftime(mktime(&b), mktime(&a)) + 43200) / 86400);
}

void drive_tag(const struct drive *d, const struct history_row *last,
	int64_t now, wchar_t *buf, size_t n, enum role *color)
{
	wchar_t size[32];
	enum role c = R_FG2;

	if (n == 0)
		return;
	if (d->is_system) {
		swprintf(buf, n, L"%ls", L"Windows is on this disk");
	} else if (last && verdict_fake(last)) {
		units_size(last->usable, false, size, 32);
		swprintf(buf, n, L"Fake, %ls real", size);
		c = R_BAD;
	} else if (last && verdict_real(last)) {
		long days = days_between(last->when, now);

		if (days == 0)
			swprintf(buf, n, L"%ls", L"Real, checked today");
		else if (days == 1)
			swprintf(buf, n, L"%ls", L"Real, checked yesterday");
		else
			swprintf(buf, n, L"Real, checked %ld days ago", days);
		c = R_GOOD;
	} else if (d->bus == BUS_VIRTUAL) {
		swprintf(buf, n, L"%ls", L"Virtual");
	} else if (d->seek_penalty) {
		swprintf(buf, n, L"%ls", L"Hard drive");
		c = R_WARN;
	} else {
		swprintf(buf, n, L"%ls", L"Not checked");
	}
	buf[n - 1] = L'\0';
	if (color)
		*color = c;
}

/* a and b have the same serial number, model and size. */
static bool alike(const struct drive *a, const struct drive *b)
{
	return a->size == b->size && !wcscmp(a->serial, b->serial) &&
		!wcscmp(a->model, b->model);
}

int drive_find(const struct drive *list, size_t n, const struct drive *want)
{
	size_t i;
	int first = -1;

	if (!want)
		return -1;
	for (i = 0; i < n; i++) {
		if (!alike(&list[i], want))
			continue;
		if (list[i].disk == want->disk)
			return (int)i;
		if (first < 0)
			first = (int)i;
	}
	return first;
}

size_t drive_twins(const struct drive *list, size_t n, const struct drive *d)
{
	size_t i, count = 0;

	for (i = 0; d && i < n; i++)
		if (alike(&list[i], d))
			count++;
	return count;
}

bool drive_same(const struct drive *a, const struct drive *b)
{
	return a && b && alike(a, b) && a->disk == b->disk;
}

/* UTF-8 from s to end into dst, cut to fit. */
static void wide(const char *s, size_t len, wchar_t *dst, int n)
{
	int got = len ? MultiByteToWideChar(CP_UTF8, 0, s, (int)len, dst,
		n - 1) : 0;

	if (got <= 0 && len) {
		/* Too long: as much as fits, whole characters only. */
		wchar_t *all = calloc(len + 1, sizeof(*all));

		got = all ? MultiByteToWideChar(CP_UTF8, 0, s, (int)len, all,
			(int)len) : 0;
		if (got > n - 1)
			got = n - 1;
		if (got > 0)
			wmemcpy(dst, all, got);
		free(all);
	}
	dst[got > 0 ? got : 0] = L'\0';
}

static enum bus parse_bus(const char *s, size_t len)
{
	static const char *const names[] = {
		"usb", "sd", "sata", "nvme", "virtual",
	};
	size_t i;

	for (i = 0; i < sizeof(names) / sizeof(names[0]); i++)
		if (strlen(names[i]) == len && !memcmp(s, names[i], len))
			return (enum bus)i;
	return BUS_OTHER;
}

static bool is(const char *s, size_t len, const char *word)
{
	return strlen(word) == len && !memcmp(s, word, len);
}

/* One line, without its end; false when it isn't a drive. */
static bool parse_line(const char *s, const char *end, struct drive *d)
{
	bool have_disk = false, have_size = false;

	memset(d, 0, sizeof(*d));
	d->bus = BUS_OTHER;
	while (s < end) {
		const char *word, *eq;
		size_t key, len;

		while (s < end && (*s == ' ' || *s == '\t' || *s == '\r'))
			s++;
		if (s >= end || *s == '#')
			break;
		word = s;
		while (s < end && *s != ' ' && *s != '\t' && *s != '\r')
			s++;
		eq = memchr(word, '=', s - word);
		key = eq ? (size_t)(eq - word) : (size_t)(s - word);

		if (eq && is(word, key, "model")) {
			/* The rest of the line, without the spaces after. */
			const char *last = end;

			while (last > eq + 1 && (last[-1] == ' ' ||
					last[-1] == '\t' || last[-1] == '\r'))
				last--;
			wide(eq + 1, last - eq - 1, d->model, 64);
			break;
		}
		if (!eq) {
			if (is(word, key, "removable"))
				d->removable = true;
			else if (is(word, key, "hdd"))
				d->seek_penalty = true;
			else if (is(word, key, "system"))
				d->is_system = true;
			else if (is(word, key, "hub"))
				d->conn.via_hub = true;
			else if (is(word, key, "usb3"))
				d->conn.device_usb3 = true;
			else if (is(word, key, "internal"))
				d->conn.known = d->conn.internal = true;
			continue;
		}

		len = s - eq - 1;
		if (is(word, key, "disk")) {
			d->disk = atoi(eq + 1);
			have_disk = true;
		} else if (is(word, key, "size")) {
			d->size = strtoull(eq + 1, NULL, 10);
			have_size = true;
		} else if (is(word, key, "bus")) {
			d->bus = parse_bus(eq + 1, len);
		} else if (is(word, key, "letters")) {
			wide(eq + 1, len, d->letters, 8);
		} else if (is(word, key, "serial")) {
			wide(eq + 1, len, d->serial, 64);
		} else if (is(word, key, "table")) {
			d->table = is(eq + 1, len, "gpt") ? TABLE_GPT :
				is(eq + 1, len, "mbr") ? TABLE_MBR :
				TABLE_CURRENT;
		} else if (is(word, key, "usb")) {
			d->conn.usb_mbps = (unsigned int)atoi(eq + 1);
			d->conn.known = true;
		}
	}
	return have_disk && have_size;
}

size_t drives_parse(const char *text, struct drive *out, size_t max)
{
	size_t n = 0;

	while (text && *text && n < max) {
		const char *end = strchr(text, '\n');

		if (!end)
			end = text + strlen(text);
		if (parse_line(text, end, &out[n]))
			n++;
		text = *end ? end + 1 : end;
	}
	return n;
}
