#define _POSIX_C_SOURCE 200809L
#define _XOPEN_SOURCE 700

#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <sys/stat.h>
#include <argp.h>

#include "version.h"
#include "libutils.h"
#include "libmr.h"
#include "libstop.h"
#include "libspeed.h"
#include "libspeedio.h"

/* f3speed's own exit code: data came back different. */
#define EXIT_MISMATCH	2

/* Random requests and the unit of the data pattern. */
#define SMALL_ORDER	12
#define SMALL_SIZE	(1U << SMALL_ORDER)

#define MIN_BLOCK	SMALL_SIZE
#define MAX_BLOCK	(64U << 20)

/* How often progress is sent. */
#define PROGRESS_MS	500

/* Argp's global variables. */
const char *argp_program_version = "F3 Speed " F3_STR_VERSION;

/* Arguments. */
static char adoc[] = "<FOLDER>";

static char doc[] = "F3 Speed -- time large-block and random 4 KiB writes "
	"and reads of a test file, " SIO_FILE_NAME ", written into FOLDER "
	"and deleted at the end";

enum {
	OPT_SIZE = 0x200,
	OPT_BLOCK_SIZE,
	OPT_RANDOM_TIME,
	OPT_QUEUE_DEPTH,
	OPT_KEEP_FILE,
	OPT_DEBUG_CORRUPT_AT,
	OPT_DEBUG_GEN_DELAY_MS,
	OPT_DEBUG_MAX_FILE,
};

static struct argp_option options[] = {
	{"size",		OPT_SIZE,		"SIZE",		0,
		"Size of the test file in MiB or GiB, for example 1GiB, "
		"or `all' for the free space (default 1GiB)",		1},
	{"block-size",		OPT_BLOCK_SIZE,		"SIZE",		0,
		"Size of the large blocks, a power of two from 4KiB to "
		"64MiB (default 1MiB)",					0},
	{"random-time",		OPT_RANDOM_TIME,	"SECONDS",	0,
		"Length of each random part; 0 skips them (default 30)", 0},
	{"queue-depth",		OPT_QUEUE_DEPTH,	"N",		0,
		"Also run the random parts with N requests at once, "
		"up to 64 (default 1)",					0},
	{"keep-file",		OPT_KEEP_FILE,		NULL,		0,
		"Don't delete the test file at the end",		0},
	MR_ARGP_OPTIONS,
	{"debug-corrupt-at",	OPT_DEBUG_CORRUPT_AT,	"OFFSET",
		OPTION_HIDDEN,	"Flip the byte at OFFSET after writing", 3},
	{"debug-gen-delay-ms",	OPT_DEBUG_GEN_DELAY_MS,	"MS",
		OPTION_HIDDEN,	"Sleep MS whenever data is made",	0},
	{"debug-max-file",	OPT_DEBUG_MAX_FILE,	"BYTES",
		OPTION_HIDDEN,	"Act as if files can be at most BYTES",	0},
	{ 0 }
};

struct args {
	const char	*folder;
	uint64_t	size;
	bool		size_all;
	bool		keep_file;
	bool		machine_readable;
	bool		stop_from_stdin;
	uint32_t	block;
	unsigned int	random_time;
	unsigned int	queue_depth;
	int64_t		corrupt_at;
	unsigned int	gen_delay_ms;
	uint64_t	max_file;
};

/* Parse a size such as 64MiB, 1GiB or 4096; false when it isn't one. */
static bool parse_size(const char *arg, uint64_t *out)
{
	static const struct {
		const char	*name;
		unsigned int	order;
	} units[] = {
		{"", 0}, {"B", 0},
		{"K", 10}, {"KiB", 10},
		{"M", 20}, {"MiB", 20},
		{"G", 30}, {"GiB", 30},
		{"T", 40}, {"TiB", 40},
	};
	unsigned long long n;
	unsigned int i;
	char *end;

	if (*arg < '0' || *arg > '9')
		return false;
	errno = 0;
	n = strtoull(arg, &end, 10);
	if (errno)
		return false;
	for (i = 0; i < DIM(units); i++) {
		if (strcasecmp(end, units[i].name))
			continue;
		if (n > UINT64_MAX >> units[i].order)
			return false;
		*out = (uint64_t)n << units[i].order;
		return true;
	}
	return false;
}

static long long parse_count(const struct argp_state *state, const char *arg,
	long long min, long long max, const char *what)
{
	char *end;
	long long ll;

	errno = 0;
	ll = strtoll(arg, &end, 10);
	if (errno || end == arg || *end || ll < min || ll > max)
		argp_error(state, "%s must be from %lld to %lld", what, min,
			max);
	return ll;
}

static error_t parse_opt(int key, char *arg, struct argp_state *state)
{
	struct args *args = state->input;
	uint64_t n;

	switch (key) {
	case OPT_SIZE:
		if (!strcasecmp(arg, "all")) {
			args->size_all = true;
			break;
		}
		if (!parse_size(arg, &n) || n == 0)
			argp_error(state,
				"Size `%s' isn't a size such as 512MiB or 1GiB",
				arg);
		args->size = n;
		args->size_all = false;
		break;

	case OPT_BLOCK_SIZE:
		if (!parse_size(arg, &n) || n < MIN_BLOCK || n > MAX_BLOCK ||
				(n & (n - 1)))
			argp_error(state,
				"Block size must be a power of two from 4KiB to 64MiB");
		args->block = n;
		break;

	case OPT_RANDOM_TIME:
		args->random_time = parse_count(state, arg, 0, 86400,
			"Random time");
		break;

	case OPT_QUEUE_DEPTH:
		args->queue_depth = parse_count(state, arg, 1, SIO_MAX_DEPTH,
			"Queue depth");
		break;

	case OPT_KEEP_FILE:
		args->keep_file = true;
		break;

	case MR_OPT_MACHINE_READABLE:
		args->machine_readable = true;
		break;

	case MR_OPT_STOP_FROM_STDIN:
		args->stop_from_stdin = true;
		break;

	case OPT_DEBUG_CORRUPT_AT:
		args->corrupt_at = parse_count(state, arg, 0, INT64_MAX,
			"Offset");
		break;

	case OPT_DEBUG_GEN_DELAY_MS:
		args->gen_delay_ms = parse_count(state, arg, 0, 10000,
			"Delay");
		break;

	case OPT_DEBUG_MAX_FILE:
		args->max_file = parse_count(state, arg, 1, INT64_MAX,
			"File size");
		break;

	case ARGP_KEY_ARG:
		if (args->folder)
			argp_error(state,
				"Wrong number of arguments; only one is allowed");
		args->folder = arg;
		break;

	case ARGP_KEY_END:
		if (!args->folder)
			argp_error(state, "The folder was not specified");
		if (!args->size_all) {
			args->size = args->size / args->block * args->block;
			if (args->size == 0)
				argp_error(state,
					"Size must be at least one block");
		}
		break;

	default:
		return ARGP_ERR_UNKNOWN;
	}
	return 0;
}

static struct argp argp = {options, parse_opt, adoc, doc, NULL, NULL, NULL};

enum outcome { DONE, STOPPED, FAILED };

struct run {
	const struct args	*args;
	const char		*path;
	struct sio		*f;
	uint64_t		size;
	/* Large-block and small buffers, and one for the expected data. */
	char			*big, *expect;
	char			*small[SIO_MAX_DEPTH];
	uint64_t		small_off[SIO_MAX_DEPTH];
	/* The 4 KiB blocks rewritten by the random writes. */
	uint8_t			*rewritten;
	uint64_t		mismatch;
	/* The I/O clock: the sum of the request times so far. */
	uint64_t		io_us;
	unsigned int		step_index, step_count;
	uint64_t		rand_state;
};

static uint64_t now_us(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static void sleep_ms(unsigned int ms)
{
	struct timespec t = {ms / 1000, (long)(ms % 1000) * 1000000};

	while (nanosleep(&t, &t) && errno == EINTR)
		;
}

static uint64_t next_rand(struct run *r)
{
	/* xorshift64*. */
	r->rand_state ^= r->rand_state >> 12;
	r->rand_state ^= r->rand_state << 25;
	r->rand_state ^= r->rand_state >> 27;
	return r->rand_state * 2685821657736338717ULL;
}

static bool is_rewritten(const struct run *r, uint64_t small_pos)
{
	return r->rewritten[small_pos >> 3] & (1U << (small_pos & 7));
}

/* Make the data of [@off, @off + @len): salt 1 where the random writes
 * rewrote a block, 0 elsewhere.
 */
static void make_data(const struct run *r, char *buf, uint64_t off,
	size_t len)
{
	size_t i;

	if (r->args->gen_delay_ms)
		sleep_ms(r->args->gen_delay_ms);
	for (i = 0; i < len; i += SMALL_SIZE) {
		uint64_t pos = (off + i) >> SMALL_ORDER;

		fill_buffer_with_block(buf + i, SMALL_ORDER, off + i,
			is_rewritten(r, pos));
	}
}

/* The number of bytes of @buf that differ from the data expected at
 * @off.
 */
static uint64_t check_data(struct run *r, const char *buf, uint64_t off,
	size_t len, char *expect)
{
	uint64_t diff = 0;
	size_t i;

	make_data(r, expect, off, len);
	if (!memcmp(buf, expect, len))
		return 0;
	for (i = 0; i < len; i++)
		diff += buf[i] != expect[i];
	return diff;
}

static void next_step(struct run *r, const char *id)
{
	r->step_index++;
	mr_event("step", "id=%s index=%u count=%u", id, r->step_index,
		r->step_count);
}

static enum outcome io_failed(struct run *r, bool write, uint64_t off,
	int rc)
{
	fflush(stdout);
	fprintf(stderr, "\nCan't %s `%s' at byte %" PRIu64 ": %s\n",
		write ? "write" : "read", r->path, off, strerror(-rc));
	mr_error_errno(-rc);
	return FAILED;
}

static void format_size(uint64_t bytes, char *buf, size_t n)
{
	double f = bytes;
	const char *unit = adjust_unit(&f);

	if (f == (uint64_t)f)
		snprintf(buf, n, "%" PRIu64 " %s", (uint64_t)f, unit);
	else
		snprintf(buf, n, "%.2f %s", f, unit);
}

static uint64_t rate_of(uint64_t bytes, uint64_t us)
{
	return us ? (uint64_t)((double)bytes * 1000000 / us + 0.5) : 0;
}

static void send_progress(uint64_t done, uint64_t total, const char *unit,
	uint64_t rate, uint64_t eta_s, bool has_eta)
{
	char eta[32] = "";

	if (has_eta)
		snprintf(eta, sizeof(eta), " eta=%" PRIu64, eta_s);
	mr_event("progress", "done=%" PRIu64 " total=%" PRIu64
		" unit=%s rate=%" PRIu64 "%s", done, total, unit, rate, eta);
}

/* Steps 1 and 2: write the file front to back, or read it back and check
 * it, in large blocks, one at a time.
 */
static enum outcome large_step(struct run *r, bool write)
{
	const char *id = write ? "write" : "read";
	const uint32_t block = r->args->block;
	struct speed_summary sum;
	struct sampler sp;
	uint64_t off, step_us = 0, last_ms = mr_now_ms();
	char block_str[32], speed[3][32];
	enum outcome ret = DONE;

	next_step(r, id);
	format_size(block, block_str, sizeof(block_str));
	printf("## Large-block %s (%s blocks)\n", id, block_str);
	fflush(stdout);
	sampler_init(&sp, id);
	sampler_keep(&sp);

	for (off = 0; off < r->size; off += block) {
		uint64_t t0 = r->io_us, us;
		unsigned int slot;
		int rc;

		if (stop_requested()) {
			ret = STOPPED;
			break;
		}
		if (write)
			make_data(r, r->big, off, block);
		rc = sio_submit(r->f, write, r->big, block, off, 0);
		if (!rc)
			rc = sio_wait(r->f, &slot, &us);
		if (rc) {
			ret = io_failed(r, write, off, rc);
			break;
		}
		r->io_us += us;
		step_us += us;
		sampler_add(&sp, t0 / 1000, r->io_us / 1000, block);
		if (!write)
			r->mismatch += check_data(r, r->big, off, block,
				r->expect);

		if (mr_now_ms() - last_ms >= PROGRESS_MS &&
				off + block < r->size) {
			uint64_t rate = rate_of(off + block, step_us);

			last_ms = mr_now_ms();
			send_progress(off + block, r->size, "bytes", rate,
				rate ? (r->size - off - block) / rate : 0,
				rate > 0);
		}
	}

	/* The final flush counts toward the time. */
	if (ret == DONE && write) {
		uint64_t t0 = r->io_us, start = now_us(), us;
		int rc = sio_flush(r->f);

		us = now_us() - start;
		r->io_us += us;
		step_us += us;
		sampler_add(&sp, t0 / 1000, r->io_us / 1000, 0);
		if (rc)
			ret = io_failed(r, write, r->size, rc);
	}
	sampler_flush(&sp);
	if (ret != DONE)
		goto out;

	send_progress(r->size, r->size, "bytes", rate_of(r->size, step_us),
		0, true);
	speed_summarize(sp.kept, sp.n_kept, &sum);
	if (sum.short_step)
		sum.first10 = sum.sustained = 0;
	sum.avg = rate_of(r->size, step_us);
	mr_event("result", "step=%s bytes=%" PRIu64 " ms=%" PRIu64
		" avg=%" PRIu64 " first10=%" PRIu64 " sustained=%" PRIu64,
		id, r->size, (step_us + 500) / 1000, sum.avg, sum.first10,
		sum.sustained);

	speed_fmt_mbps(sum.avg, speed[0], sizeof(speed[0]));
	if (sum.short_step) {
		printf("  Average: %s\n", speed[0]);
	} else {
		speed_fmt_mbps(sum.first10, speed[1], sizeof(speed[1]));
		speed_fmt_mbps(sum.sustained, speed[2], sizeof(speed[2]));
		printf("  First 10 s: %s   Sustained: %s   Average: %s\n",
			speed[1], speed[2], speed[0]);
	}

out:
	sampler_free(&sp);
	return ret;
}

static int cmp_u32(const void *a, const void *b)
{
	uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;

	return x < y ? -1 : x > y;
}

/* Request times of a random part, in microseconds. */
struct times {
	uint32_t	*us;
	size_t		n, cap;
	uint64_t	sum, max;
};

static bool times_add(struct times *t, uint64_t us)
{
	if (t->n == t->cap) {
		size_t cap = t->cap ? 2 * t->cap : 4096;
		uint32_t *p = realloc(t->us, cap * sizeof(*p));

		if (!p)
			return false;
		t->us = p;
		t->cap = cap;
	}
	t->us[t->n++] = us > UINT32_MAX ? UINT32_MAX : us;
	t->sum += us;
	if (us > t->max)
		t->max = us;
	return true;
}

/* Steps 3 to 5: random 4 KiB writes or reads for the set time, with
 * @depth requests at once.
 */
static enum outcome random_step(struct run *r, bool write,
	unsigned int depth)
{
	const uint64_t n_small = r->size >> SMALL_ORDER;
	const uint64_t limit_us = (uint64_t)r->args->random_time * 1000000;
	bool idle[SIO_MAX_DEPTH];
	struct times t = {NULL, 0, 0, 0, 0};
	uint64_t start, last = 0, last_ms = mr_now_ms(), fail_off = 0;
	unsigned int i, in_flight = 0;
	enum outcome ret = DONE;
	char id[32], speed[3][32];
	int fail_rc = 0;

	snprintf(id, sizeof(id), "random-%s", write ? "write" : "read");
	if (depth > 1)
		snprintf(id + strlen(id), sizeof(id) - strlen(id), "-q%u",
			depth);
	next_step(r, id);
	printf("## Random 4 KiB %s (%u s, %u at a time)\n",
		write ? "write" : "read", r->args->random_time, depth);
	fflush(stdout);

	for (i = 0; i < depth; i++)
		idle[i] = true;
	start = now_us();
	for (;;) {
		bool more = ret == DONE && !fail_rc;
		uint64_t us;
		unsigned int slot;
		int rc;

		if (more && stop_requested()) {
			ret = STOPPED;
			more = false;
		}
		if (more && now_us() - start >= limit_us)
			more = false;

		/* Fill the idle slots. */
		for (i = 0; more && i < depth; i++) {
			uint64_t off;

			if (!idle[i])
				continue;
			off = (next_rand(r) % n_small) << SMALL_ORDER;
			r->small_off[i] = off;
			if (write) {
				r->rewritten[off >> (SMALL_ORDER + 3)] |=
					1U << ((off >> SMALL_ORDER) & 7);
				make_data(r, r->small[i], off, SMALL_SIZE);
			}
			rc = sio_submit(r->f, write, r->small[i], SMALL_SIZE,
				off, i);
			if (rc) {
				fail_rc = rc;
				fail_off = off;
				break;
			}
			idle[i] = false;
			in_flight++;
		}
		if (in_flight == 0)
			break;

		rc = sio_wait(r->f, &slot, &us);
		last = now_us();
		idle[slot] = true;
		in_flight--;
		if (rc) {
			if (!fail_rc) {
				fail_rc = rc;
				fail_off = r->small_off[slot];
			}
			continue;
		}
		if (!times_add(&t, us)) {
			if (!fail_rc)
				fail_rc = -ENOMEM;
			continue;
		}
		if (!write)
			r->mismatch += check_data(r, r->small[slot],
				r->small_off[slot], SMALL_SIZE, r->expect);

		if (mr_now_ms() - last_ms >= PROGRESS_MS) {
			uint64_t el = last - start < limit_us
				? last - start : limit_us;

			last_ms = mr_now_ms();
			send_progress(el / 1000, limit_us / 1000, "ms",
				rate_of(t.n * SMALL_SIZE, el),
				el < limit_us ? (limit_us - el) / 1000000 : 0,
				true);
		}
	}

	if (fail_rc) {
		ret = io_failed(r, write, fail_off, fail_rc);
		goto out;
	}
	if (ret != DONE)
		goto out;

	{
		const uint64_t ms = (last - start + 500) / 1000;
		uint64_t p99 = 0, avg = 0;

		if (t.n > 0) {
			qsort(t.us, t.n, sizeof(*t.us), cmp_u32);
			p99 = t.us[(99 * t.n + 99) / 100 - 1];
			avg = t.sum / t.n;
		}
		send_progress(limit_us / 1000, limit_us / 1000, "ms",
			rate_of(t.n * SMALL_SIZE, last - start), 0, true);
		mr_event("result", "step=%s qd=%u ops=%" PRIu64 " ms=%" PRIu64
			" avg-us=%" PRIu64 " p99-us=%" PRIu64
			" max-us=%" PRIu64, id, depth, (uint64_t)t.n, ms, avg, p99,
			t.max);

		speed_fmt_mbps(rate_of(t.n * SMALL_SIZE, last - start),
			speed[0], sizeof(speed[0]));
		speed_fmt_iops(t.n, ms, speed[1], sizeof(speed[1]));
		printf("  %s, %s (%" PRIu64 " request%s)\n", speed[0], speed[1],
			(uint64_t)t.n, t.n == 1 ? "" : "s");
		speed_fmt_time_us(avg, speed[0], sizeof(speed[0]));
		speed_fmt_time_us(p99, speed[1], sizeof(speed[1]));
		speed_fmt_time_us(t.max, speed[2], sizeof(speed[2]));
		printf("  Request time: average %s, slowest 1%% %s, slowest %s\n",
			speed[0], speed[1], speed[2]);
	}

out:
	free(t.us);
	return ret;
}

/* --debug-corrupt-at: flip one byte of the file. */
static enum outcome corrupt(struct run *r, uint64_t at)
{
	const uint64_t off = at >> SMALL_ORDER << SMALL_ORDER;
	unsigned int slot;
	uint64_t us;
	int rc;

	rc = sio_submit(r->f, false, r->small[0], SMALL_SIZE, off, 0);
	if (!rc)
		rc = sio_wait(r->f, &slot, &us);
	if (rc)
		return io_failed(r, false, off, rc);
	r->small[0][at - off] ^= 0x01;
	rc = sio_submit(r->f, true, r->small[0], SMALL_SIZE, off, 0);
	if (!rc)
		rc = sio_wait(r->f, &slot, &us);
	if (!rc)
		rc = sio_flush(r->f);
	return rc ? io_failed(r, true, off, rc) : DONE;
}

static enum outcome run_steps(struct run *r)
{
	const struct args *args = r->args;
	enum outcome ret;

	ret = large_step(r, true);
	if (ret == DONE && args->corrupt_at >= 0 &&
			(uint64_t)args->corrupt_at < r->size)
		ret = corrupt(r, args->corrupt_at);
	if (ret == DONE)
		ret = large_step(r, false);
	if (ret == DONE && args->random_time) {
		ret = random_step(r, true, 1);
		if (ret == DONE)
			ret = random_step(r, false, 1);
		if (ret == DONE && args->queue_depth > 1)
			ret = random_step(r, true, args->queue_depth);
		if (ret == DONE && args->queue_depth > 1)
			ret = random_step(r, false, args->queue_depth);
	}
	return ret;
}

static void *alloc_buf(size_t len)
{
	return f3_aligned_alloc(SMALL_SIZE, len);
}

static int test_folder(const struct args *args)
{
	struct run r;
	struct stat st;
	uint64_t free_bytes, max_file, wanted;
	char *path;
	char size_str[32], free_str[32], block_str[32];
	enum outcome ret = FAILED;
	unsigned int i;
	int err, rc;

	/* Messages to stderr come after the header. */
	fflush(stdout);
	memset(&r, 0, sizeof(r));
	r.args = args;
	r.rand_state = now_us() | 1;

	err = stat(args->folder, &st) ? errno
		: S_ISDIR(st.st_mode) ? 0 : ENOTDIR;
	if (err) {
		fprintf(stderr, "Can't use folder `%s': %s\n", args->folder,
			strerror(err));
		mr_error_errno(err);
		return 1;
	}

	/* Refuse a size larger than the free space. */
	free_bytes = sio_free_bytes(args->folder);
	wanted = args->size_all
		? speed_size_all(free_bytes, args->block) : args->size;
	/* Keep under the file system's file size limit, as FAT32's 4 GiB. */
	max_file = args->max_file ? args->max_file
		: sio_max_file_bytes(args->folder);
	r.size = speed_size_cap(wanted, max_file, args->block);
	if (r.size == 0 || r.size > free_bytes) {
		format_size(r.size ? r.size : args->block, size_str,
			sizeof(size_str));
		format_size(free_bytes, free_str, sizeof(free_str));
		fprintf(stderr, "Not enough free space: %s requested, %s free.\n",
			size_str, free_str);
		mr_error_errno(ENOSPC);
		return 1;
	}

	path = sio_test_path(args->folder);
	if (!path) {
		mr_error_errno(ENOMEM);
		return 1;
	}
	r.path = path;
	if (r.size < wanted) {
		format_size(max_file + 1, size_str, sizeof(size_str));
		format_size(max_file + 1 - r.size, block_str,
			sizeof(block_str));
		printf("Files on this file system must be smaller than %s, "
			"so the test file is %s short of that.\n", size_str,
			block_str);
	}
	format_size(r.size, size_str, sizeof(size_str));
	format_size(args->block, block_str, sizeof(block_str));
	printf("Test file: %s (%s in %s blocks)\n\n", path, size_str,
		block_str);
	fflush(stdout);

	r.big = alloc_buf(args->block);
	r.expect = alloc_buf(args->block);
	r.rewritten = calloc(((r.size >> SMALL_ORDER) + 7) / 8, 1);
	for (i = 0; i < args->queue_depth; i++)
		r.small[i] = alloc_buf(SMALL_SIZE);
	for (i = 0; i < args->queue_depth && r.small[i]; i++)
		;
	if (!r.big || !r.expect || !r.rewritten || i < args->queue_depth) {
		fprintf(stderr, "Out of memory\n");
		mr_error_errno(ENOMEM);
		goto free;
	}

	r.f = sio_open(path, args->queue_depth, &err);
	if (!r.f) {
		fprintf(stderr, "Can't create `%s': %s\n", path,
			strerror(err));
		/* Linux's tmpfs before 6.6, for one, has no O_DIRECT. */
		if (err == EINVAL)
			fprintf(stderr, "The file system of `%s' may not allow unbuffered I/O; try a folder on the drive to test\n",
				args->folder);
		mr_error_errno(err);
		goto free;
	}

	r.step_count = 2 + (args->random_time ? 2 : 0) +
		(args->random_time && args->queue_depth > 1 ? 2 : 0) +
		!args->keep_file;
	ret = run_steps(&r);

	if (ret == DONE && !args->keep_file)
		next_step(&r, "delete");
	/* A stopped run always deletes its file. */
	rc = sio_close(r.f, ret == STOPPED || !args->keep_file);
	if (rc && ret == DONE) {
		fprintf(stderr, "Can't delete `%s': %s\n", path,
			strerror(-rc));
		mr_error_errno(-rc);
		ret = FAILED;
	}

	if (ret == STOPPED) {
		printf("Stopped by user.\n");
		mr_event("stopped", "unrestored=0");
	} else if (ret == DONE) {
		mr_event("result", "step=all mismatch=%" PRIu64, r.mismatch);
		if (r.mismatch)
			printf("Read back: %" PRIu64 " byte%s came back different\n",
				r.mismatch, r.mismatch == 1 ? "" : "s");
		else
			printf("Read back: every block matched\n");
	}

free:
	for (i = 0; i < args->queue_depth; i++)
		f3_aligned_free(r.small[i]);
	free(r.rewritten);
	f3_aligned_free(r.expect);
	f3_aligned_free(r.big);
	free(path);

	switch (ret) {
	case DONE:
		return r.mismatch ? EXIT_MISMATCH : 0;
	case STOPPED:
		return F3_EXIT_STOPPED;
	default:
		return 1;
	}
}

int main(int argc, char **argv)
{
	struct args args = {
		/* Defaults. */
		.size		= 1ULL << 30,
		.block		= 1U << 20,
		.random_time	= 30,
		.queue_depth	= 1,
		.corrupt_at	= -1,
	};

	mr_init("f3speed");

	/* Read parameters. */
	argp_parse(&argp, argc, argv, 0, NULL, &args);
	if (args.machine_readable)
		mr_enable();
	stop_init(args.stop_from_stdin);
	print_header(stdout, "speed");

	return mr_exit(test_folder(&args));
}
