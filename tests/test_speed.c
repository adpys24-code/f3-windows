#include <stdbool.h>
#include <stdint.h>

#include "libmr.h"
#include "libspeed.h"
#include "version.h"
#include "check.h"
#include "capture.h"

#define OUT "build/tests/test_speed.out"
#define MAX_SAMPLES 400

/* Append @seconds one-second samples at @bytes_per_s. */
static void add_run(struct speed_sample *s, size_t *n, unsigned int seconds,
	uint64_t bytes_per_s)
{
	unsigned int i;

	for (i = 0; i < seconds; i++) {
		uint64_t t0 = *n ? s[*n - 1].t1_ms : 0;

		s[*n].t0_ms = t0;
		s[*n].t1_ms = t0 + 1000;
		s[*n].bytes = bytes_per_s;
		(*n)++;
	}
}

static void check_mbps(uint64_t bytes_per_s, const char *expect)
{
	char buf[32];

	speed_fmt_mbps(bytes_per_s, buf, sizeof(buf));
	CHECK_STR(buf, expect);
}

static void check_iops(uint64_t ops, uint64_t ms, const char *expect)
{
	char buf[32];

	speed_fmt_iops(ops, ms, buf, sizeof(buf));
	CHECK_STR(buf, expect);
}

static void check_time(uint64_t us, const char *expect)
{
	char buf[32];

	speed_fmt_time_us(us, buf, sizeof(buf));
	CHECK_STR(buf, expect);
}

int main(void)
{
	static struct speed_sample s[MAX_SAMPLES];
	struct speed_pause p[4];
	struct speed_summary m;
	struct sampler sp;
	size_t n, np;
	char *got;

	/* Steady: 60 s at 10 MB/s. */
	n = 0;
	add_run(s, &n, 60, 10000000);
	speed_summarize(s, n, &m);
	CHECK_U64(m.avg, 10000000);
	CHECK_U64(m.first10, 10000000);
	CHECK_U64(m.sustained, 10000000);
	CHECK_U64(m.median, 10000000);
	CHECK(!m.short_step);

	/* Fast start: 10 s at 12 MB/s, then 50 s at 5 MB/s. */
	n = 0;
	add_run(s, &n, 10, 12000000);
	add_run(s, &n, 50, 5000000);
	speed_summarize(s, n, &m);
	CHECK_U64(m.first10, 12000000);
	CHECK_U64(m.sustained, 5000000);
	CHECK_U64(m.lowest, 5000000);
	CHECK_U64(m.avg, (10 * 12000000ULL + 50 * 5000000ULL) / 60);

	/* A step under 40 s gets only the average. */
	n = 0;
	add_run(s, &n, 30, 10000000);
	speed_summarize(s, n, &m);
	CHECK(m.short_step);
	CHECK_U64(m.avg, 10000000);
	CHECK_U64(m.first10, 0);
	CHECK_U64(m.sustained, 0);

	/* A 95 s pause in the middle. */
	n = 0;
	add_run(s, &n, 100, 10000000);
	add_run(s, &n, 95, 10000);
	add_run(s, &n, 100, 10000000);
	speed_summarize(s, n, &m);
	CHECK_U64(m.median, 10000000);
	np = speed_pauses(s, n, m.median, p, 4);
	CHECK(np == 1);
	CHECK_U64(p[0].t0_ms, 100000);
	CHECK_U64(p[0].t1_ms - p[0].t0_ms, 95000);

	/* 4 s slow isn't a pause. */
	n = 0;
	add_run(s, &n, 100, 10000000);
	add_run(s, &n, 4, 10000);
	add_run(s, &n, 100, 10000000);
	speed_summarize(s, n, &m);
	CHECK(speed_pauses(s, n, m.median, p, 4) == 0);

	/* No samples. */
	speed_summarize(s, 0, &m);
	CHECK_U64(m.avg, 0);

	/* Readings: whole requests, about a second's worth. */
	capture_begin(OUT);
	mr_init("f3x");
	mr_enable();
	sampler_init(&sp, "write");
	sampler_add(&sp, 0, 250, 1000);
	sampler_add(&sp, 250, 500, 1000);
	sampler_add(&sp, 500, 750, 1000);
	sampler_add(&sp, 750, 1000, 1000);	/* Emits 0..1000. */
	sampler_add(&sp, 1000, 1400, 500);	/* Open. */
	sampler_add(&sp, 1400, 4400, 9000);	/* Flushes, then alone. */
	sampler_add(&sp, 4400, 4600, 100);
	sampler_flush(&sp);			/* Emits what's left. */
	sampler_flush(&sp);			/* Nothing left. */
	capture_end();
	got = capture_read(OUT);
	CHECK_STR(got,
		"@f3 start tool=f3x version=" F3_STR_VERSION "\n"
		"@f3 sample dir=write t0=0 t1=1000 bytes=4000\n"
		"@f3 sample dir=write t0=1000 t1=1400 bytes=500\n"
		"@f3 sample dir=write t0=1400 t1=4400 bytes=9000\n"
		"@f3 sample dir=write t0=4400 t1=4600 bytes=100\n");
	free(got);

	/* A sampler can keep its readings for speed_summarize(). */
	capture_begin(OUT);
	sampler_init(&sp, "read");
	sampler_keep(&sp);
	sampler_add(&sp, 0, 600, 600);
	sampler_add(&sp, 600, 1200, 600);	/* Reading 0..1200. */
	sampler_add(&sp, 1200, 1300, 50);
	sampler_flush(&sp);			/* Reading 1200..1300. */
	capture_end();
	free(capture_read(OUT));
	CHECK_U64(sp.n_kept, 2);
	CHECK(sp.kept && sp.kept[0].t0_ms == 0 && sp.kept[0].t1_ms == 1200 &&
		sp.kept[0].bytes == 1200);
	CHECK(sp.kept && sp.kept[1].t0_ms == 1200 &&
		sp.kept[1].t1_ms == 1300 && sp.kept[1].bytes == 50);
	sampler_free(&sp);
	CHECK(!sp.kept && sp.n_kept == 0);

	CHECK_U64(speed_size_all(1000000000, 1048576), 999292928);
	CHECK_U64(speed_size_all(4095, 4096), 0);

	/* FAT32 files end one byte short of 4 GiB. */
	CHECK_U64(speed_size_cap(8ULL << 30, 0xFFFFFFFFULL, 1048576),
		4294967296ULL - 1048576);
	CHECK_U64(speed_size_cap(1ULL << 30, 0xFFFFFFFFULL, 1048576),
		1ULL << 30);
	CHECK_U64(speed_size_cap(8ULL << 30, 0, 1048576), 8ULL << 30);
	CHECK_U64(speed_size_cap(4294967296ULL, 0xFFFFFFFFULL, 4096),
		4294967296ULL - 4096);

	check_mbps(12000000, "12.0 MB/s");
	check_mbps(5280000, "5.28 MB/s");
	check_mbps(7020000, "7.02 MB/s");
	check_mbps(20070, "0.020 MB/s");
	check_mbps(123400000, "123 MB/s");

	check_iops(147, 30000, "4.9 IOPS");
	check_iops(9360, 30000, "312 IOPS");

	check_time(204000, "204 ms");
	check_time(1210000, "1.21 s");
	check_time(2350000, "2.35 s");
	check_time(850, "0.850 ms");

	return check_report();
}
