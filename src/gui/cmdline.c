/* The commands an action runs, from its settings (A§Runs). */

#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "cmdline.h"

#define FAT32_MAX	(32ull << 30)

/* The file systems Windows formats. */
static const char *const windows_fs[] = { "fat32", "exfat", "ntfs", "fat16" };

static void arg(struct run_step *st, const char *fmt, ...)
	__attribute__((format(printf, 2, 3)));

static void arg(struct run_step *st, const char *fmt, ...)
{
	char buf[STORE_PATH_MAX + 32];
	va_list ap;

	if (st->argc >= RUN_ARGS_MAX)
		return;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	st->argv[st->argc] = strdup(buf);
	if (st->argv[st->argc])
		st->argc++;
}

/* A number option, when the box isn't empty. */
static void num(struct run_step *st, const char *opt, int64_t v)
{
	if (v != NUM_EMPTY)
		arg(st, "--%s=%" PRId64, opt, v);
}

static struct run_step *step(struct run_plan *p, const char *tool)
{
	struct run_step *st = &p->steps[p->n++];

	snprintf(st->tool, sizeof(st->tool), "%s", tool);
	return st;
}

void cmdline_device(int disk, char *buf, size_t n)
{
	snprintf(buf, n, "\\\\.\\PhysicalDrive%d", disk);
}

const char *cmdline_fs_default(uint64_t partition_bytes)
{
	return partition_bytes > FAT32_MAX ? "exfat" : "fat32";
}

bool cmdline_usb(const struct drive *d)
{
	return d->bus == BUS_USB || (d->conn.known && d->conn.usb_mbps &&
		!d->conn.internal);
}

/* "1GiB", "256MiB", "all". */
static void size_arg(uint64_t bytes, char *buf, size_t n)
{
	if (!bytes)
		snprintf(buf, n, "all");
	else if (!(bytes & ((1ull << 30) - 1)))
		snprintf(buf, n, "%" PRIu64 "GiB", bytes >> 30);
	else
		snprintf(buf, n, "%" PRIu64 "MiB", (bytes + (1ull << 19)) >> 20);
}

static void block_arg(uint32_t bytes, char *buf, size_t n)
{
	if (bytes >= 1u << 20 && !(bytes & ((1u << 20) - 1)))
		snprintf(buf, n, "%" PRIu32 "MiB", bytes >> 20);
	else
		snprintf(buf, n, "%" PRIu32 "KiB", bytes >> 10);
}

/* The folder an action writes to: the one set, or the drive's root. */
static bool folder_of(const char *set, const struct drive *d, char *buf,
	size_t n)
{
	if (set[0]) {
		snprintf(buf, n, "%s", set);
		return true;
	}
	if (!d->letters[0])
		return false;
	snprintf(buf, n, "%lc:\\", (wint_t)d->letters[0]);
	return true;
}

static const char *check(const struct check_settings *c, const char *dev,
	struct run_plan *p)
{
	struct run_step *st = step(p, "f3probe");

	if (!c->keep_files) {
		arg(st, "--destructive");
		p->erases = true;
	}
	if (c->min_memory)
		arg(st, "--min-memory");
	num(st, "max-read-rate", c->max_read_rate);
	num(st, "max-write-rate", c->max_write_rate);
	if (c->time_ops)
		arg(st, "--time-ops");
	if (c->verbose)
		arg(st, "--verbose");
	arg(st, "%s", dev);
	return NULL;
}

static const char *fill(const struct fill_settings *f,
	const struct drive *d, bool folder_ok, struct run_plan *p)
{
	struct run_step *st;

	if (!f->write && !f->read)
		return "Nothing to run";
	if (!folder_of(f->folder, d, p->folder, sizeof(p->folder)) ||
			!folder_ok)
		return "Pick a folder on this drive.";
	if (f->first_file != NUM_EMPTY && f->last_file != NUM_EMPTY &&
			f->first_file > f->last_file)
		return "First file is after Last file.";

	if (f->write) {
		st = step(p, "f3write");
		num(st, "start-at", f->first_file);
		num(st, "end-at", f->last_file);
		num(st, "max-write-rate", f->max_write_rate);
		arg(st, "%s", p->folder);
	}
	if (f->read) {
		st = step(p, "f3read");
		num(st, "start-at", f->first_file);
		num(st, "end-at", f->last_file);
		num(st, "max-read-rate", f->max_read_rate);
		arg(st, "%s", p->folder);
	}
	if (f->delete_files) {
		p->post = POST_DELETE_FILES;
		p->first_file = f->first_file != NUM_EMPTY ? f->first_file : 1;
		p->last_file = f->last_file;
		snprintf(p->note, sizeof(p->note),
			"then delete the .h2w test files");
	}
	return NULL;
}

static const char *speed(const struct speed_settings *sp,
	const struct drive *d, bool folder_ok, struct run_plan *p)
{
	char folder[STORE_PATH_MAX], v[32];
	struct run_step *st;

	if (!folder_of(sp->folder, d, folder, sizeof(folder)) || !folder_ok)
		return "Pick a folder on this drive.";
	st = step(p, "f3speed");
	size_arg(sp->size, v, sizeof(v));
	arg(st, "--size=%s", v);
	block_arg(sp->block, v, sizeof(v));
	arg(st, "--block-size=%s", v);
	num(st, "random-time", sp->random_time);
	if (sp->queue32)
		arg(st, "--queue-depth=32");
	if (!sp->delete_file)
		arg(st, "--keep-file");
	arg(st, "%s", folder);
	return NULL;
}

static bool windows_formats(const char *fs)
{
	size_t i;

	for (i = 0; i < sizeof(windows_fs) / sizeof(windows_fs[0]); i++)
		if (!strcmp(fs, windows_fs[i]))
			return true;
	return false;
}

static const char *fix(const struct fix_settings *f, const struct drive *d,
	const char *dev, struct run_plan *p)
{
	enum table_type table = f->table == TABLE_CURRENT ? d->table : f->table;
	int64_t first = f->first_sec != NUM_EMPTY ? f->first_sec :
		CMDLINE_FIRST_SEC;
	const char *fs = f->fs;
	struct run_step *st;
	char upper[16];
	size_t i;

	p->erases = true;
	if (f->last_sec == NUM_EMPTY)
		return "Run Check capacity first, or fill in Last sector.";
	if (first > f->last_sec)
		return "First sector is after Last sector.";
	if (!fs[0])
		fs = cmdline_fs_default((uint64_t)(f->last_sec - first + 1) *
			CMDLINE_SECTOR);

	p->fix_first = first;
	p->fix_last = f->last_sec;
	st = step(p, "f3fix");
	arg(st, "--disk-type=%s", table == TABLE_GPT ? "gpt" : "msdos");
	arg(st, "--fs-type=%s", fs);
	arg(st, "%s", f->bootable ? "--boot" : "--no-boot");
	num(st, "first-sec", f->first_sec);
	num(st, "last-sec", f->last_sec);
	arg(st, "%s", dev);

	if (!f->format)
		return NULL;
	if (!windows_formats(fs)) {
		snprintf(p->note, sizeof(p->note),
			"Windows can't format %s; no format step", fs);
		return NULL;
	}
	p->post = POST_FORMAT;
	snprintf(p->format_fs, sizeof(p->format_fs), "%s", fs);
	snprintf(p->format_label, sizeof(p->format_label), "%s", f->label);
	p->format_quick = f->quick;
	for (i = 0; fs[i] && i < sizeof(upper) - 1; i++)
		upper[i] = (char)(fs[i] >= 'a' && fs[i] <= 'z' ?
			fs[i] - 'a' + 'A' : fs[i]);
	upper[i] = '\0';
	if (d->letters[0])
		snprintf(p->note, sizeof(p->note), "format %lc: /FS:%s",
			(wint_t)d->letters[0], upper);
	else
		snprintf(p->note, sizeof(p->note),
			"format the new volume /FS:%s", upper);
	if (f->label[0])
		snprintf(p->note + strlen(p->note),
			sizeof(p->note) - strlen(p->note), " /V:%s", f->label);
	if (f->quick)
		snprintf(p->note + strlen(p->note),
			sizeof(p->note) - strlen(p->note), " /Q");
	return NULL;
}

static const char *brew(const struct brew_settings *b,
	const struct drive *d, const char *dev, struct run_plan *p)
{
	enum reset_type reset = cmdline_usb(d) ? b->reset : RESET_NONE;
	struct run_step *st;

	if (!b->write && !b->read)
		return "Nothing to run";
	if (b->first_block != NUM_EMPTY && b->last_block != NUM_EMPTY &&
			b->first_block > b->last_block)
		return "First block is after Last block.";
	p->erases = b->write;

	st = step(p, "f3brew");
	num(st, "start-at", b->first_block);
	num(st, "end-at", b->last_block);
	if (!b->write)
		arg(st, "--do-not-write");
	if (!b->read)
		arg(st, "--do-not-read");
	if (b->fix_cmd)
		arg(st, "--fix-cmd");
	arg(st, "--reset-type=%d", (int)reset);
	num(st, "max-read-rate", b->max_read_rate);
	num(st, "max-write-rate", b->max_write_rate);
	arg(st, "%s", dev);
	return NULL;
}

const char *cmdline_build(const struct app_settings *s, const struct drive *d,
	bool folder_ok, struct run_plan *out)
{
	char dev[32];

	memset(out, 0, sizeof(*out));
	if (!d)
		return "Pick a drive.";
	if (d->is_system)
		return "Windows is on this disk.";
	cmdline_device(d->disk, dev, sizeof(dev));

	switch (s->last_action) {
	case ACT_CHECK:
		return check(&s->check, dev, out);
	case ACT_FILL:
		return fill(&s->fill, d, folder_ok, out);
	case ACT_SPEED:
		return speed(&s->speed, d, folder_ok, out);
	case ACT_FIX:
		return fix(&s->fix, d, dev, out);
	case ACT_BREW:
		return brew(&s->brew, d, dev, out);
	default:
		return "Nothing to run";
	}
}

void cmdline_free(struct run_plan *p)
{
	int i, j;

	for (i = 0; i < p->n && i < RUN_STEPS_MAX; i++) {
		for (j = 0; j < p->steps[i].argc; j++)
			free(p->steps[i].argv[j]);
		p->steps[i].argc = 0;
	}
	p->n = 0;
}

/* Appends text to buf, cut to fit. */
static void add(char *buf, size_t n, size_t *len, const char *text)
{
	int got;

	if (*len >= n)
		return;
	got = snprintf(buf + *len, n - *len, "%s", text);
	if (got > 0)
		*len += (size_t)got < n - *len ? (size_t)got : n - *len - 1;
}

void cmdline_display(const struct run_plan *p, char *buf, size_t n)
{
	size_t len = 0;
	int i, j;

	if (n == 0)
		return;
	buf[0] = '\0';
	for (i = 0; i < p->n && i < RUN_STEPS_MAX; i++) {
		if (i)
			add(buf, n, &len, "\n");
		add(buf, n, &len, p->steps[i].tool);
		for (j = 0; j < p->steps[i].argc; j++) {
			bool quote = strchr(p->steps[i].argv[j], ' ') != NULL;

			add(buf, n, &len, quote ? " \"" : " ");
			add(buf, n, &len, p->steps[i].argv[j]);
			if (quote)
				add(buf, n, &len, "\"");
		}
	}
	if (p->n && p->note[0]) {
		add(buf, n, &len, "\n");
		add(buf, n, &len, p->note);
	}
}
