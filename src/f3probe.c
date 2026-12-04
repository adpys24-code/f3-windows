#define _POSIX_C_SOURCE 200112L
#define _XOPEN_SOURCE 600

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <argp.h>
#include <stdbool.h>
#include <assert.h>
#include <inttypes.h>
#include <time.h>
#include <unistd.h>

#include "version.h"
#include "libprobe.h"
#include "libutils.h"
#include "libdevs.h"
#include "libmr.h"
#include "libstop.h"

/* Long-only keys of the hidden options for the restore tests. */
enum {
	OPT_DEBUG_FILL_CHECK = 0x200,
	OPT_DEBUG_FAIL_AFTER,
	OPT_DEBUG_STOP_AFTER,
	OPT_DEBUG_STOP_IN_RESTORE,
	OPT_DEBUG_IO_ERROR_FROM,
};

/* Argp's global variables. */
const char *argp_program_version = "F3 Probe " F3_STR_VERSION;

/* Arguments. */
static char adoc[] = "<DISK_DEV>";

static char doc[] = "F3 Probe -- probe a block device for "
	"counterfeit flash memory. If counterfeit, "
	"f3probe identifies the fake type and real memory size";

static struct argp_option options[] = {
	{"debug",		'd',	NULL,		OPTION_HIDDEN,
		"Enable debugging; only needed if none --debug-* option used",
		1},
	{"debug-real-size",	'a',	"SIZE_BYTE",	OPTION_HIDDEN,
		"Real size of the emulated drive",	0},
	{"debug-fake-size",	'f',	"SIZE_BYTE",	OPTION_HIDDEN,
		"Fake size of the emulated drive",	0},
	{"debug-wrap",		'm',	"N",		OPTION_HIDDEN,
		"Wrap parameter of the emulated drive",	0},
	{"debug-block-order",	'b',	"ORDER",	OPTION_HIDDEN,
		"Block size of the emulated drive is 2^ORDER Bytes",	0},
	{"debug-cache-order",	'c',	"ORDER",	OPTION_HIDDEN,
		"Cache size of the emulated drive is 2^ORDER blocks",	0},
	{"debug-strict-cache",	'o',	NULL,		OPTION_HIDDEN,
		"Force the cache to be strict",				0},
	{"debug-keep-file",	'k',	NULL,		OPTION_HIDDEN,
		"Don't remove file used for emulating the drive",	0},
	{"debug-unit-test",	'u',	NULL,		OPTION_HIDDEN,
		"Run a unit test; it ignores all other debug options",	0},
	{"debug-fill-check",	OPT_DEBUG_FILL_CHECK,	NULL,	OPTION_HIDDEN,
		"Fill the emulated drive before probing, and check it after",
		0},
	{"debug-fail-after",	OPT_DEBUG_FAIL_AFTER,	"N",	OPTION_HIDDEN,
		"Write number N fails as if the drive were unplugged",	0},
	{"debug-stop-after",	OPT_DEBUG_STOP_AFTER,	"N",	OPTION_HIDDEN,
		"Ask to stop after write number N",			0},
	{"debug-stop-in-restore", OPT_DEBUG_STOP_IN_RESTORE, NULL, OPTION_HIDDEN,
		"Ask to stop as the blocks are put back",		0},
	{"debug-io-error-from",	OPT_DEBUG_IO_ERROR_FROM,	"N",	OPTION_HIDDEN,
		"Write number N and every later one fail with EIO",	0},
	{"destructive",		'n',	NULL,		0,
		"Do not restore blocks of the device after probing it",	2},
	{"min-memory",		'l',	NULL,		0,
		"Trade speed for less use of memory",		0},
	{"time-ops",		't',	NULL,		0,
		"Time reads, writes, and resets",		0},
	{"verbose",		'v',	NULL,		0,
		"Show detailed progress",		0},
	{"show-progress",	'p',	"NUM",		0,
		"Show progress if NUM is not zero",			0},
	{"max-read-rate",	'r',	"KiB/s",		0,
		"Maximum read rate",					0},
	{"max-write-rate",	'w',	"KiB/s",		0,
		"Maximum write rate",					0},
	MR_ARGP_OPTIONS,
	{ 0 }
};

struct args {
	char		*filename;

	/* Debugging options. */
	bool		debug;
	bool		unit_test;
	bool		keep_file;
	bool		fill_check;
	uint64_t	fail_after;
	uint64_t	stop_after;
	uint64_t	io_error_from;
	bool		stop_in_restore;

	/* Front ends. */
	bool		machine_readable;
	bool		stop_from_stdin;

	/* Behavior options. */
	bool		save;
	bool		min_mem;
	bool		time_ops;
	bool		verbose;
	bool		show_progress;

	/* Flow control. */
	long		max_read_rate;
	long		max_write_rate;

	/* Geometry. */
	uint64_t	real_size_byte;
	uint64_t	fake_size_byte;
	int		wrap;
	unsigned int	block_order;
	int		cache_order;
	int		strict_cache;
};

static error_t parse_opt(int key, char *arg, struct argp_state *state)
{
	struct args *args = state->input;
	long long ll;

	switch (key) {
	case 'd':
		args->debug = true;
		break;

	case 'a':
		ll = arg_to_ll_bytes(state, arg);
		if (ll < 0)
			argp_error(state,
				"Real size must be greater or equal to zero");
		args->real_size_byte = ll;
		args->debug = true;
		break;

	case 'f':
		ll = arg_to_ll_bytes(state, arg);
		if (ll < 0)
			argp_error(state,
				"Fake size must be greater or equal to zero");
		args->fake_size_byte = ll;
		args->debug = true;
		break;

	case 'm':
		ll = arg_to_ll_bytes(state, arg);
		if (ll < 0 || ll >= 64)
			argp_error(state,
				"Wrap must be in the interval [0, 63]");
		args->wrap = ll;
		args->debug = true;
		break;

	case 'b':
		ll = arg_to_ll_bytes(state, arg);
		if (ll != 0 && (ll < SECTOR_ORDER || ll > MEGABYTE_ORDER))
			argp_error(state,
				"Block order must be in the interval [%i, %i] or be zero",
				SECTOR_ORDER, MEGABYTE_ORDER);
		args->block_order = ll;
		args->debug = true;
		break;

	case 'c':
		ll = arg_to_ll_bytes(state, arg);
		if (ll < -1 || ll > 64)
			argp_error(state,
				"Cache order must be in the interval [-1, 64]");
		args->cache_order = ll;
		args->debug = true;
		break;

	case 'o':
		args->strict_cache = true;
		args->debug = true;
		break;

	case 'k':
		args->keep_file = true;
		args->debug = true;
		break;

	case 'u':
		args->unit_test = true;
		break;

	case OPT_DEBUG_FILL_CHECK:
		args->fill_check = true;
		args->debug = true;
		break;

	case OPT_DEBUG_FAIL_AFTER:
	case OPT_DEBUG_STOP_AFTER:
	case OPT_DEBUG_IO_ERROR_FROM:
		ll = arg_to_ll_bytes(state, arg);
		if (ll <= 0)
			argp_error(state, "N must be greater than zero");
		if (key == OPT_DEBUG_FAIL_AFTER)
			args->fail_after = ll;
		else if (key == OPT_DEBUG_STOP_AFTER)
			args->stop_after = ll;
		else
			args->io_error_from = ll;
		args->debug = true;
		break;

	case OPT_DEBUG_STOP_IN_RESTORE:
		args->stop_in_restore = true;
		args->debug = true;
		break;

	case MR_OPT_MACHINE_READABLE:
		args->machine_readable = true;
		break;

	case MR_OPT_STOP_FROM_STDIN:
		args->stop_from_stdin = true;
		break;

	case 'n':
		args->save = false;
		break;

	case 'l':
		args->min_mem = true;
		break;

	case 't':
		args->time_ops = true;
		break;

	case 'v':
		args->verbose = true;
		break;

	case 'p':
		args->show_progress = !!arg_to_ll_bytes(state, arg);
		break;

	case 'r':
		ll = arg_to_ll_bytes(state, arg);
		if (ll <= 0)
			argp_error(state,
				"KiB/s must be greater than zero");
		args->max_read_rate = ll;
		break;

	case 'w':
		ll = arg_to_ll_bytes(state, arg);
		if (ll <= 0)
			argp_error(state,
				"KiB/s must be greater than zero");
		args->max_write_rate = ll;
		break;

	case ARGP_KEY_INIT:
		args->filename = NULL;
		break;

	case ARGP_KEY_ARG:
		if (args->filename)
			argp_error(state,
				"Wrong number of arguments; only one is allowed");
		args->filename = arg;
		break;

	case ARGP_KEY_END:
		if (!args->filename)
			argp_error(state,
				"The disk device was not specified");
		if (args->debug &&
			!dev_param_valid(args->real_size_byte,
				args->fake_size_byte, args->wrap,
				args->block_order))
			argp_error(state,
				"The debugging parameters are not valid");
		break;

	default:
		return ARGP_ERR_UNKNOWN;
	}
	return 0;
}

static struct argp argp = {options, parse_opt, adoc, doc, NULL, NULL, NULL};

struct unit_test_item {
	uint64_t	real_size_byte;
	uint64_t	fake_size_byte;
	int		wrap;
	unsigned int	block_order;
	int		cache_order;
	int		strict_cache;
};

static const struct unit_test_item ftype_to_params[] = {
	/* Smallest good drive. */
	{2 * MEGABYTE_SIZE,		2 * MEGABYTE_SIZE,	MEGABYTE_ORDER + 1,	SECTOR_ORDER,		-1,	false},

	/* Good, 4KB-block, 1GB drive. */
	{GIGABYTE_SIZE,			GIGABYTE_SIZE,		GIGABYTE_ORDER,		KILOBYTE_ORDER + 2,	-1,	false},

	/* Bad drive. */
	{0,				GIGABYTE_SIZE,		GIGABYTE_ORDER,		SECTOR_ORDER,		-1,	false},

	/* Geometry of a real limbo drive. */
	{1777645568ULL,			32505331712ULL,		GIGABYTE_ORDER + 5,	SECTOR_ORDER,		-1,	false},

	/* Wraparound drive. */
	{2 * GIGABYTE_SIZE,		16 * GIGABYTE_SIZE,	GIGABYTE_ORDER + 1,	SECTOR_ORDER,		-1,	false},

	/* Chain drive. */
	{2 * GIGABYTE_SIZE,		16 * GIGABYTE_SIZE,	GIGABYTE_ORDER + 2,	SECTOR_ORDER,		-1,	false},

	/* Extreme case for memory usage (limbo drive). */
	{MEGABYTE_SIZE + SECTOR_SIZE,	TERABYTE_SIZE,		TERABYTE_ORDER,		SECTOR_ORDER,		-1,	false},

	/* Geometry of a real limbo drive with 256MB of strict cache. */
	{7600799744ULL,			67108864000ULL,		GIGABYTE_ORDER + 6,	SECTOR_ORDER,		19,	true},

	/* The drive before with a non-strict cache. */
	{7600799744ULL,			67108864000ULL,		GIGABYTE_ORDER + 6,	SECTOR_ORDER,		19,	false},

	/* The devil drive I. */
	{0,				TERABYTE_SIZE,		TERABYTE_ORDER,		SECTOR_ORDER,		21,	true},

	/* The devil drive II. */
	{0,				TERABYTE_SIZE,		TERABYTE_ORDER,		SECTOR_ORDER,		21,	false},
};

static int unit_test(const char *filename)
{
	const unsigned int n_cases = DIM(ftype_to_params);
	unsigned int i, success = 0;
	for (i = 0; i < n_cases; i++) {
		const struct unit_test_item *item = &ftype_to_params[i];
		enum fake_type origin_type = dev_param_to_type(
			item->real_size_byte, item->fake_size_byte,
			item->wrap, item->block_order);
		uint64_t item_cache_byte = item->cache_order < 0 ? 0 :
			1ULL << (item->cache_order + item->block_order);
		double f_real = item->real_size_byte;
		double f_fake = item->fake_size_byte;
		double f_cache = item_cache_byte;
		const char *unit_real = adjust_unit(&f_real);
		const char *unit_fake = adjust_unit(&f_fake);
		const char *unit_cache = adjust_unit(&f_cache);

		struct probe_results results;
		enum fake_type fake_type;
		uint64_t max_written_blocks;
		struct device *dev;

		dev = create_file_device(filename, item->real_size_byte,
			item->fake_size_byte, item->wrap, item->block_order,
			item->cache_order, item->strict_cache, false);
		assert(dev);
		max_written_blocks = probe_max_written_blocks(dev);
		assert(!probe_device(dev, &results, dummy_cb, false, 0, 0, 3));
		free_device(dev);
		fake_type = dev_param_to_type(results.real_size_byte,
			results.announced_size_byte, results.wrap,
			results.block_order);

		/* Report */
		printf("Test %i\t\ttype/real size/fake size/module/cache size/block size\n",
			i + 1);
		printf("\t\t%s/%.2f %s/%.2f %s/2^%i Byte%s/%.2f %s/2^%i Byte%s\n",
			fake_type_to_name(origin_type),
			f_real, unit_real, f_fake, unit_fake, item->wrap,
			item->wrap != 0 ? "s" : "",
			f_cache, unit_cache, item->block_order,
			item->block_order != 0 ? "s" : "");
		if (results.real_size_byte == item->real_size_byte &&
			results.announced_size_byte == item->fake_size_byte &&
			results.wrap == item->wrap &&
			/* probe_device() returns an upper bound of
			 * the cache size.
			 */
			item_cache_byte <= (results.cache_size_block <<
				results.block_order) &&
			results.block_order == item->block_order) {
			success++;
			printf("\t\tPerfect!\tMax # of written block%s: %" PRIu64 "\n\n",
				max_written_blocks != 1 ? "s" : "",
				max_written_blocks);
		} else {
			double ret_f_real = results.real_size_byte;
			double ret_f_fake = results.announced_size_byte;
			double ret_f_cache = results.cache_size_block <<
				results.block_order;
			const char *ret_unit_real = adjust_unit(&ret_f_real);
			const char *ret_unit_fake = adjust_unit(&ret_f_fake);
			const char *ret_unit_cache = adjust_unit(&ret_f_cache);
			printf("\tError\t%s/%.2f %s/%.2f %s/2^%i Byte%s/%.2f %s/2^%i Byte%s\n\n",
				fake_type_to_name(fake_type),
				ret_f_real, ret_unit_real,
				ret_f_fake, ret_unit_fake, results.wrap,
				results.wrap != 0 ? "s" : "",
				ret_f_cache, ret_unit_cache,
				results.block_order,
				results.block_order != 0 ? "s" : "");
		}
	}

	printf("SUMMARY: ");
	if (success == n_cases)
		printf("Perfect!\n");
	else
		printf("Missed %u tests out of %u\n",
			n_cases - success, n_cases);
	return 0;
}

static inline void report_size(const char *prefix, uint64_t bytes,
	unsigned int block_order)
{
	report_probed_size(0, printf_cb, prefix, bytes, block_order);
}

static inline void report_order(const char *prefix, unsigned int order)
{
	report_probed_order(0, printf_cb, prefix, order);
}

static inline void report_cache(const char *prefix, uint64_t cache_size_block,
	unsigned int block_order)
{
	report_probed_cache(0, printf_cb, prefix, cache_size_block,
		block_order);
}

static inline void report_speed(const char *prefix, uint64_t blocks,
	uint64_t time_ns, unsigned int block_order)
{
	report_io_speed(0, printf_cb, prefix, blocks, "block", time_ns,
		block_order);
}

static void report_probe_time(const char *prefix, uint64_t nsec)
{
	char str[TIME_STR_SIZE];
	nsec_to_str(nsec, str);
	printf("%s %s\n", prefix, str);
}

static void report_ops(const char *op, uint64_t blocks, uint64_t time_ns)
{
	char str1[TIME_STR_SIZE], str2[TIME_STR_SIZE];
	nsec_to_str(time_ns, str1);
	nsec_to_str(blocks > 0 ? time_ns / blocks : 0, str2);
	printf("%10s: %s / %" PRIu64 " = %s\n", op, str1, blocks, str2);
}

#define FILL_CHECK_SALT	0xF3F111C4ECCULL

/* --debug-fill-check: fill the real memory of the emulated drive @dev, or,
 * with @check, return how many of its blocks changed.
 */
static uint64_t fill_check(struct device *dev, const struct args *args,
	bool check)
{
	const unsigned int block_order = dev_get_block_order(dev);
	const unsigned int block_size = dev_get_block_size(dev);
	uint64_t real_byte = args->real_size_byte;
	uint64_t n_blocks, pos, changed = 0;
	char *expected, *found;

	/* Addresses wrap at 2^wrap bytes. */
	if (args->wrap < 64 && (1ULL << args->wrap) < real_byte)
		real_byte = 1ULL << args->wrap;
	n_blocks = real_byte >> block_order;

	expected = malloc(2 * block_size);
	assert(expected);
	found = expected + block_size;
	for (pos = 0; pos < n_blocks; pos++) {
		fill_buffer_with_block(expected, block_order,
			pos << block_order, FILL_CHECK_SALT);
		if (!check)
			assert(!dev_write_blocks(dev, expected, pos, pos));
		else if (dev_read_blocks(dev, found, pos, pos) ||
				memcmp(expected, found, block_size))
			changed++;
	}
	free(expected);
	return changed;
}

/* Put the saved blocks back; return how many below @usable_blocks
 * couldn't be.
 */
static uint64_t put_blocks_back(struct device *sdev, uint64_t usable_blocks,
	bool finished, bool stop_in_restore)
{
	uint64_t unrestored;
	bool told;

	mr_event("step", "id=restore index=4 count=4");
	printf(finished ? "Probe finished, putting blocks back..."
		: "Putting blocks back...");
	fflush(stdout);

	stop_hold("\nStill putting blocks back; please wait.");
	if (stop_in_restore)
		stop_request();
	unrestored = sdev_restore(sdev, usable_blocks);
	told = stop_hold(NULL);

	/* The message of the hold ended the line. */
	if (!told)
		printf(" ");
	if (unrestored == 0)
		printf("Done\n");
	else
		printf("%" PRIu64 " block%s could not be put back.\n",
			unrestored, unrestored != 1 ? "s" : "");
	return unrestored;
}

static void report_result(const struct probe_results *results,
	enum fake_type fake_type, uint64_t time_ns, uint64_t unrestored)
{
	char last_sec[48] = "";

	if (fake_type != FKTY_GOOD && fake_type != FKTY_BAD)
		snprintf(last_sec, sizeof(last_sec), " last-sec=%" PRIu64,
			(results->real_size_byte >> SECTOR_ORDER) - 1);
	mr_event("result", "verdict=%s usable=%" PRIu64 " announced=%" PRIu64
		" module=%" PRIu64 " cache=%" PRIu64 " block=%u%s ms=%" PRIu64
		" unrestored=%" PRIu64,
		fake_type_to_name(fake_type), results->real_size_byte,
		results->announced_size_byte, (uint64_t)1 << results->wrap,
		results->cache_size_block << results->block_order,
		1U << results->block_order, last_sec, time_ns / 1000000,
		unrestored);
}

static int test_device(struct args *args)
{
	struct timespec t1, t2;
	struct probe_results results;
	struct device *dev, *edev, *pdev, *sdev;
	enum fake_type fake_type;
	uint64_t read_blocks, read_time_ns;
	uint64_t write_blocks, write_time_ns;
	uint64_t reset_count, reset_time_ns;
	uint64_t unrestored = 0;
	int rc;

	dev = args->debug
		? create_file_device(args->filename, args->real_size_byte,
			args->fake_size_byte, args->wrap, args->block_order,
			args->cache_order, args->strict_cache, args->keep_file)
		: create_block_device(args->filename, RT_NONE);
	if (!dev) {
		fprintf(stderr, "\nApplication cannot continue, finishing...\n");
		exit(1);
	}

	/* The emulated drive, for --debug-fill-check. */
	edev = dev;
	if (args->fill_check)
		fill_check(edev, args, false);

	if (args->fail_after || args->stop_after || args->io_error_from) {
		dev = create_fault_device(dev, args->fail_after,
			args->stop_after, 0, args->io_error_from);
		assert(dev);
	}

	if (args->time_ops) {
		pdev = create_perf_device(dev);
		assert(pdev);
		dev = pdev;
	} else {
		pdev = NULL;
	}

	sdev = NULL;
	if (args->save) {
		sdev = create_safe_device(dev,
			probe_max_written_blocks(dev), args->min_mem);
		if (!sdev) {
			if (!args->min_mem)
				fprintf(stderr, "Out of memory, try `f3probe --min-memory %s'\n",
					dev_get_filename(dev));
			else
				fprintf(stderr, "Out of memory, try `f3probe --destructive %s'\nPlease back your data up before using option --destructive.\nAlternatively, you could use a machine with more memory to run f3probe.\n",
					dev_get_filename(dev));
			exit(1);
		}
		dev = sdev;
	}

	printf("WARNING: Probing normally takes from a few seconds to 15 minutes, but\n");
	printf("         it can take longer. Please be patient.\n\n");

	assert(!clock_gettime(CLOCK_MONOTONIC, &t1));
	rc = probe_device(dev, &results,
		args->verbose ? printf_flush_cb : dummy_cb,
		args->show_progress,
		args->max_read_rate, args->max_write_rate, sdev ? 4 : 3);
	assert(!clock_gettime(CLOCK_MONOTONIC, &t2));

	if (args->verbose) {
		/* Isolate the verbose output. */
		printf("\n");
	}

	if (args->time_ops)
		perf_device_sample(pdev,
			&read_blocks, &read_time_ns,
			&write_blocks, &write_time_ns,
			&reset_count, &reset_time_ns);

	if (rc == PROBE_STOPPED)
		printf("Stopped by user.\n");
	else if (rc < 0)
		printf("The drive stopped responding: %s\n", strerror(-rc));

	/* Every ending puts the blocks back. Only a probe that finished
	 * and found usable blocks knows which they are; otherwise, a damaged
	 * drive or any other ending, every failure counts.
	 */
	if (sdev) {
		unrestored = put_blocks_back(sdev,
			rc == 0 && results.real_size_byte
			? results.real_size_byte >> results.block_order
			: UINT64_MAX, rc == 0, args->stop_in_restore);
	}

	if (args->fill_check) {
		const uint64_t mismatched = fill_check(edev, args, true);

		mr_event("debug-check", "mismatched=%" PRIu64, mismatched);
		if (!mr_enabled())
			printf("Debug check: %" PRIu64 " blocks changed\n",
				mismatched);
	}

	free_device(dev);

	if (rc == PROBE_STOPPED) {
		if (sdev && unrestored == 0)
			printf("Every overwritten block was put back.\n");
		mr_event("stopped", "unrestored=%" PRIu64, unrestored);
		return F3_EXIT_STOPPED;
	}
	if (rc < 0) {
		if (sdev)
			mr_error_unrestored(-rc, unrestored);
		else
			mr_error_errno(-rc);
		return 1;
	}

	if (args->save)
		printf("\n");

	fake_type = dev_param_to_type(results.real_size_byte,
		results.announced_size_byte, results.wrap,
		results.block_order);
	switch (fake_type) {
	case FKTY_GOOD:
		printf("Good news: The device `%s' is the real thing\n",
			args->filename);
		break;

	case FKTY_BAD:
		printf("Bad news: The device `%s' is damaged\n",
			args->filename);
		break;

	case FKTY_LIMBO:
	case FKTY_WRAPAROUND:
	case FKTY_CHAIN: {
		const uint64_t last_good_block = (results.real_size_byte >>
			results.block_order) - 1;
		const uint64_t last_good_sector = (results.real_size_byte >>
			SECTOR_ORDER) - 1;
		assert(results.block_order >= SECTOR_ORDER);
		printf("Bad news: The device `%s' is a counterfeit of type %s\n\n"
			"Use the command below to check all blocks in the usable area:\n"
			"f3brew --fix-cmd --end-at=%" PRIu64 " %s\n"
			"If you prefer checking with f3write/f3read, use the following command:\n"
			"f3fix --last-sec=%" PRIu64 " %s\n",
			args->filename, fake_type_to_name(fake_type),
			last_good_block, args->filename,
			last_good_sector, args->filename);
		break;
	}

	default:
		assert(0);
		break;
	}

	printf("\nDevice geometry:\n");
	  report_size("\t         *Usable* size:", results.real_size_byte,
		results.block_order);
	  report_size("\t        Announced size:", results.announced_size_byte,
		results.block_order);
	 report_order("\t                Module:", results.wrap);
	 report_cache("\tApproximate cache size:", results.cache_size_block,
		results.block_order);
	 report_order("\t   Physical block size:", results.block_order);

	if (!args->save) {
		/* Only report I/O speeds when flag --destructive is used
		 * because the safe device disrupts the measurements.
		 */
		printf("\nI/O average speeds:\n");
		report_speed("\tSequential write:",
			results.seqw_blocks, results.seqw_time_ns,
			results.block_order);
		report_speed("\t    Random write:",
			results.randw_blocks, results.randw_time_ns,
			results.block_order);
		report_speed("\t     Random read:",
			results.randr_blocks, results.randr_time_ns,
			results.block_order);
	}

	report_probe_time("\nProbe time:", diff_timespec_ns(&t1, &t2));

	if (args->time_ops) {
		printf(" Operation: total time / blocks = avg time\n");
		report_ops("Read", read_blocks, read_time_ns);
		report_ops("Write", write_blocks, write_time_ns);
		assert(reset_count == 0);
	}

	report_result(&results, fake_type, diff_timespec_ns(&t1, &t2),
		unrestored);
	return fake_type == FKTY_GOOD ? 0 : 100 + fake_type;
}

int main(int argc, char **argv)
{
	struct args args = {
		/* Defaults. */
		.debug		= false,
		.unit_test	= false,
		.keep_file	= false,
		.fill_check	= false,
		.fail_after	= 0,
		.stop_after	= 0,
		.stop_in_restore = false,
		.machine_readable = false,
		.stop_from_stdin = false,
		.save		= true,
		.min_mem	= false,
		.time_ops	= false,
		.verbose	= false,
		/* If stdout isn't a terminal, suppress progress. */
		.show_progress	= isatty(STDOUT_FILENO),
		.max_read_rate	= FW_MAX_PROCESS_RATE_NONE,
		.max_write_rate = FW_MAX_PROCESS_RATE_NONE,
		.real_size_byte	= 2 * GIGABYTE_SIZE,
		.fake_size_byte	= 16 * GIGABYTE_SIZE,
		.wrap		= 31,
		.block_order	= SECTOR_ORDER,
		.cache_order	= -1,
		.strict_cache	= false,
	};

	mr_init("f3probe");

	/* Read parameters. */
	argp_parse(&argp, argc, argv, 0, NULL, &args);
	if (args.machine_readable) {
		mr_enable();
		args.show_progress = false;
	}
	stop_init(args.stop_from_stdin);
	print_header(stdout, "probe");

	if (args.unit_test)
		return unit_test(args.filename);
	return mr_exit(test_device(&args));
}
