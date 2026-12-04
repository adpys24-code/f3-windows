/* What the right panel says about a run, from the run's "@f3" lines
 * (A§Right panel): the steps, the readings, the bands and the history.
 */

#include <stdio.h>
#include <string.h>
#include <time.h>
#include <wchar.h>

#include "../check.h"
#include "gui/report.h"

#define CHECK_WSTR(a, b) do {						\
	if (wcscmp((a), (b))) {						\
		printf("  %s:%d: \"%ls\" != \"%ls\"\n", __FILE__,	\
			__LINE__, (a), (b));				\
	}								\
	CHECK(!wcscmp((a), (b)));					\
} while (0)

static void feed(struct report *r, const char *line)
{
	struct ev_line l;

	if (ev_parse(line, &l))
		report_event(r, &l);
}

static void plan_of(struct run_plan *p, const char *tool, int argc,
	char **argv)
{
	struct run_step *s = &p->steps[p->n++];
	int i;

	snprintf(s->tool, sizeof(s->tool), "%s", tool);
	s->argc = argc;
	for (i = 0; i < argc; i++)
		s->argv[i] = argv[i];
}

static void test_steps(void)
{
	char *probe[] = { "--time-ops", "\\\\.\\PhysicalDrive7" };
	char *probe_d[] = { "--destructive", "\\\\.\\PhysicalDrive7" };
	char *speed[] = { "--size=1GiB", "--block-size=1MiB",
		"--random-time=30", "K:\\" };
	char *speed_k[] = { "--size=64MiB", "--block-size=1MiB",
		"--random-time=0", "--keep-file", "K:\\" };
	char *folder[] = { "K:\\" };
	struct run_plan p;
	struct report r;

	memset(&p, 0, sizeof(p));
	plan_of(&p, "f3probe", 2, probe);
	report_start(&r, ACT_CHECK, &p);
	CHECK(r.nsteps == 4 && r.cur == -1);
	CHECK_WSTR(r.step_name[0], L"Cache test");
	CHECK_WSTR(r.step_name[3], L"Restoring");
	feed(&r, "@f3 start tool=f3probe version=10.0");
	feed(&r, "@f3 step id=sampling index=3 count=4");
	CHECK(r.cur == 2);
	CHECK(report_permille(&r) == 500);
	report_free(&r);

	memset(&p, 0, sizeof(p));
	plan_of(&p, "f3probe", 2, probe_d);
	report_start(&r, ACT_CHECK, &p);
	CHECK(r.nsteps == 3);
	report_free(&r);

	memset(&p, 0, sizeof(p));
	plan_of(&p, "f3speed", 4, speed);
	report_start(&r, ACT_SPEED, &p);
	CHECK(r.nsteps == 5);
	CHECK_WSTR(r.step_name[4], L"Deleting test file");
	feed(&r, "@f3 step id=random-write-q32 index=4 count=7");
	CHECK(r.cur == 2);
	/* Half of the third of five steps. */
	feed(&r, "@f3 progress done=15000 total=30000 unit=ms");
	CHECK(report_permille(&r) == 500);
	report_free(&r);

	memset(&p, 0, sizeof(p));
	plan_of(&p, "f3speed", 5, speed_k);
	report_start(&r, ACT_SPEED, &p);
	CHECK(r.nsteps == 2);
	CHECK_WSTR(r.step_name[1], L"Reading");
	report_free(&r);

	memset(&p, 0, sizeof(p));
	plan_of(&p, "f3write", 1, folder);
	plan_of(&p, "f3read", 1, folder);
	p.post = POST_DELETE_FILES;
	report_start(&r, ACT_FILL, &p);
	CHECK(r.nsteps == 3);
	CHECK_WSTR(r.step_name[0], L"Writing files");
	CHECK_WSTR(r.step_name[2], L"Deleting files");
	report_step(&r, "delete-files");
	CHECK(r.cur == 2);
	report_end(&r, 0, 1000);
	CHECK(r.cur == 3 && report_permille(&r) == 1000);
	report_free(&r);
}

/* f3read's clock starts again at 0: its readings go after f3write's. */
static void test_samples(void)
{
	char *folder[] = { "K:\\" };
	struct run_plan p;
	struct report r;

	memset(&p, 0, sizeof(p));
	plan_of(&p, "f3write", 1, folder);
	plan_of(&p, "f3read", 1, folder);
	report_start(&r, ACT_FILL, &p);
	feed(&r, "@f3 start tool=f3write version=10.0");
	feed(&r, "@f3 sample dir=write t0=0 t1=1000 bytes=5000000");
	feed(&r, "@f3 sample dir=write t0=1000 t1=2500 bytes=6000000");
	feed(&r, "@f3 start tool=f3read version=10.0");
	feed(&r, "@f3 sample dir=read t0=0 t1=1000 bytes=9000000");
	feed(&r, "@f3 sample dir=bogus t0=0 t1=1000 bytes=1");
	CHECK(r.write.n == 2 && r.read.n == 1);
	CHECK(r.read.n == 1 && r.read.s[0].t0_ms == 2500 &&
		r.read.s[0].t1_ms == 3500 && r.read.s[0].bytes == 9000000);
	/* A replay's length is the readings' own clock. */
	CHECK(report_clock_ms(&r) == 3500);
	report_free(&r);
}

static void band_is(struct report *r, enum band want, const wchar_t *bold,
	const wchar_t *text)
{
	wchar_t b[REPORT_TEXT], t[REPORT_TEXT];

	CHECK(report_band(r, b, REPORT_TEXT, t, REPORT_TEXT) == want);
	CHECK_WSTR(b, bold);
	CHECK_WSTR(t, text);
}

static void probe_run(struct report *r, const char *result, int code)
{
	char *probe[] = { "\\\\.\\PhysicalDrive7" };
	struct run_plan p;

	memset(&p, 0, sizeof(p));
	plan_of(&p, "f3probe", 1, probe);
	report_start(r, ACT_CHECK, &p);
	feed(r, "@f3 start tool=f3probe version=10.0");
	feed(r, result);
	report_end(r, code, 2460000);
}

static void test_bands(void)
{
	char *folder[] = { "K:\\" };
	struct history_row row;
	struct run_plan p;
	struct report r;
	wchar_t buf[REPORT_TEXT];

	probe_run(&r, "@f3 result verdict=good usable=16357785600 announced=16357785600 module=17179869184 cache=0 block=512 ms=5580000 unrestored=0",
		0);
	band_is(&r, BAND_OK, L"This drive is real.",
		L"16.36 GB usable of 16.36 GB announced.");
	CHECK(report_clock_ms(&r) == 5580000);
	CHECK(!report_offers_fix(&r));
	report_history(&r, 1000, &row);
	CHECK(row.action == ACT_CHECK && !strcmp(row.verdict, "good") &&
		row.usable == 16357785600ULL && row.took_s == 2460);
	report_result_text(&row, buf, REPORT_TEXT);
	CHECK_WSTR(buf, L"Real, 16.36 GB");
	report_free(&r);

	/* f3probe exits with 100 and more for a fake drive. */
	probe_run(&r, "@f3 result verdict=limbo usable=7600799744 announced=67108864000 module=68719476736 cache=268435456 block=512 last-sec=14845311 ms=2460000 unrestored=0",
		101);
	band_is(&r, BAND_BAD, L"This drive is fake.",
		L"Only 7.60 GB of the announced 67.11 GB is real. Anything stored past that is lost.");
	report_history(&r, 1000, &row);
	report_result_text(&row, buf, REPORT_TEXT);
	CHECK_WSTR(buf, L"Fake, 7.60 GB real");
	/* A fake drive can be fixed. */
	CHECK(report_offers_fix(&r) && !report_offers_check(&r));
	report_free(&r);

	probe_run(&r, "@f3 stopped unrestored=0", 130);
	band_is(&r, BAND_OK, L"Stopped.",
		L"Every overwritten block was put back.");
	report_history(&r, 1000, &row);
	CHECK(!strcmp(row.verdict, "stopped"));
	/* A run with no time to show, such as a replay without readings,
	 * has no Took.
	 */
	{
		struct report_row fig[4];

		CHECK(report_figures(&r, 0, fig, 4) == 1 &&
			!wcscmp(fig[0].c[0], L"Took"));
		report_end(&r, 130, 0);
		CHECK(report_figures(&r, 0, fig, 4) == 0);
	}
	report_free(&r);

	probe_run(&r, "@f3 stopped unrestored=12", 130);
	band_is(&r, BAND_BAD, L"Stopped.", L"12 blocks couldn't be put back.");
	report_free(&r);

	probe_run(&r, "@f3 error cause=device-gone errno=19", 1);
	band_is(&r, BAND_BAD, L"Failed.",
		L"The drive went away during the run.");
	report_history(&r, 1000, &row);
	CHECK(!strcmp(row.verdict, "failed"));
	report_free(&r);

	/* Blocks that couldn't be put back are told however the probe
	 * ended.
	 */
	probe_run(&r, "@f3 result verdict=good usable=16357785600 announced=16357785600 module=17179869184 cache=0 block=512 ms=5580000 unrestored=12",
		0);
	band_is(&r, BAND_BAD, L"This drive is real.",
		L"16.36 GB usable of 16.36 GB announced. 12 blocks couldn't be put back.");
	report_free(&r);
	probe_run(&r, "@f3 result verdict=bad usable=0 announced=16357785600 module=17179869184 cache=0 block=512 ms=5580000 unrestored=1",
		0);
	band_is(&r, BAND_BAD, L"This drive is damaged.",
		L"Its blocks don't keep what's written to them. 1 block couldn't be put back.");
	report_free(&r);
	probe_run(&r, "@f3 error cause=device-gone errno=19 unrestored=7", 1);
	band_is(&r, BAND_BAD, L"Failed.",
		L"The drive went away during the run. 7 blocks couldn't be put back.");
	report_free(&r);
	probe_run(&r, "@f3 error cause=device-gone errno=19 unrestored=0", 1);
	band_is(&r, BAND_BAD, L"Failed.",
		L"The drive went away during the run.");
	report_free(&r);

	/* f3brew's reset, with a drive alike plugged in too. */
	probe_run(&r, "@f3 error cause=same-drive errno=17", 1);
	band_is(&r, BAND_BAD, L"Failed.",
		L"Another drive like this one is plugged in. Unplug it, then start again.");
	report_free(&r);

	memset(&p, 0, sizeof(p));
	plan_of(&p, "f3write", 1, folder);
	plan_of(&p, "f3read", 1, folder);
	report_start(&r, ACT_FILL, &p);
	feed(&r, "@f3 start tool=f3write version=10.0");
	feed(&r, "@f3 result bytes=16320875520 rate=5300000 first=1 last=16 full=1");
	feed(&r, "@f3 start tool=f3read version=10.0");
	feed(&r, "@f3 result ok=31876710 bad=0 changed=0 overwritten=0 bytes=16320875520 rate=19600000 complete=1");
	report_end(&r, 0, 2460000);
	band_is(&r, BAND_OK, L"All data checked:",
		L"16.32 GB came back exactly as written.");
	CHECK(!report_offers_check(&r));
	report_history(&r, 1000, &row);
	report_result_text(&row, buf, REPORT_TEXT);
	CHECK_WSTR(buf, L"All data OK");
	report_free(&r);

	/* Data lost: Check capacity finds out how much of the drive is
	 * real.
	 */
	memset(&p, 0, sizeof(p));
	plan_of(&p, "f3write", 1, folder);
	plan_of(&p, "f3read", 1, folder);
	report_start(&r, ACT_FILL, &p);
	feed(&r, "@f3 start tool=f3read version=10.0");
	feed(&r, "@f3 result ok=100 bad=20 changed=0 overwritten=0 bytes=61440 rate=1 complete=1");
	report_end(&r, 0, 1000);
	CHECK(report_offers_check(&r) && !report_offers_fix(&r));
	report_free(&r);

	/* f3fix exits with 1 when it couldn't write the table. */
	memset(&p, 0, sizeof(p));
	plan_of(&p, "f3fix", 1, folder);
	report_start(&r, ACT_FIX, &p);
	feed(&r, "@f3 start tool=f3fix version=10.0");
	feed(&r, "@f3 result ok=0 table=msdos fs=fat32 first=2048 last=14845311 replug=0");
	report_end(&r, 1, 1000);
	band_is(&r, BAND_BAD, L"Not fixed.",
		L"The partition table wasn't written.");
	report_free(&r);
}

/* The app's own steps after the tools: a step ends a wait for a replug,
 * and one that fails says so below the table.
 */
static void test_app_steps(void)
{
	char *fix[] = { "--last-sec=14845311", "\\\\.\\PhysicalDrive7" };
	char *folder[] = { "K:\\" };
	wchar_t note[REPORT_TEXT], status[REPORT_TEXT];
	struct run_plan p;
	struct report r;

	memset(&p, 0, sizeof(p));
	plan_of(&p, "f3fix", 2, fix);
	p.post = POST_FORMAT;
	report_start(&r, ACT_FIX, &p);
	CHECK(r.nsteps == 2);
	feed(&r, "@f3 start tool=f3fix version=10.0");
	feed(&r, "@f3 result ok=1 table=msdos fs=fat32 first=2048 last=14845311 replug=0");
	feed(&r, "@f3 wait what=replug");
	CHECK(r.replug);
	report_step(&r, "format");
	CHECK(!r.replug && r.cur == 1);
	report_post_failed(&r);
	report_end(&r, 0, 1000);
	report_note(&r, note, REPORT_TEXT);
	CHECK_WSTR(note,
		L"The drive wasn't formatted; the output says why. Format it in File Explorer.");
	report_status(&r, status, REPORT_TEXT);
	CHECK_WSTR(status, L"Done: capacity fixed");
	report_free(&r);

	memset(&p, 0, sizeof(p));
	plan_of(&p, "f3write", 1, folder);
	plan_of(&p, "f3read", 1, folder);
	p.post = POST_DELETE_FILES;
	report_start(&r, ACT_FILL, &p);
	feed(&r, "@f3 start tool=f3read version=10.0");
	feed(&r, "@f3 result ok=100 bad=0 changed=0 overwritten=0 bytes=51200 rate=1 complete=1");
	report_step(&r, "delete-files");
	report_end(&r, 0, 1000);
	report_note(&r, note, REPORT_TEXT);
	CHECK_WSTR(note, L"");
	report_free(&r);

	report_start(&r, ACT_FILL, &p);
	feed(&r, "@f3 start tool=f3read version=10.0");
	feed(&r, "@f3 result ok=100 bad=0 changed=0 overwritten=0 bytes=51200 rate=1 complete=1");
	report_post_failed(&r);
	report_end(&r, 0, 1000);
	report_note(&r, note, REPORT_TEXT);
	CHECK_WSTR(note, L"Some .h2w test files couldn't be deleted.");
	report_free(&r);
}

static void test_duration(void)
{
	wchar_t buf[32];

	report_duration(45000, buf, 32);
	CHECK_WSTR(buf, L"45 s");
	report_duration(125000, buf, 32);
	CHECK_WSTR(buf, L"2 min 5 s");
	report_duration(2460000, buf, 32);
	CHECK_WSTR(buf, L"41 min");
	report_duration(5580000, buf, 32);
	CHECK_WSTR(buf, L"1 h 33 min");
}

/* "1 GiB test file in 1 MiB blocks on K:" */
static void test_speed_line(void)
{
	char *speed[] = { "--size=1GiB", "--block-size=1MiB",
		"--random-time=30", "K:\\" };
	struct run_plan p;
	struct report r;
	wchar_t buf[REPORT_TEXT];

	memset(&p, 0, sizeof(p));
	plan_of(&p, "f3speed", 4, speed);
	report_start(&r, ACT_SPEED, &p);
	report_subtitle(&r, buf, REPORT_TEXT);
	CHECK_WSTR(buf, L"1 GiB test file in 1 MiB blocks on K:");
	report_free(&r);
}

/* On FAT32 f3speed keeps the file under 4 GiB: the line shows the size
 * it wrote, not the one asked for.
 */
static void test_speed_line_written(void)
{
	char *big[] = { "--size=8GiB", "--block-size=1MiB",
		"--random-time=30", "K:\\" };
	char *all[] = { "--size=all", "--block-size=1MiB",
		"--random-time=30", "K:\\" };
	const char *written = "@f3 result step=write bytes=4293918720 "
		"ms=60000 avg=71565312 first10=0 sustained=0";
	struct run_plan p;
	struct report r;
	wchar_t buf[REPORT_TEXT];

	memset(&p, 0, sizeof(p));
	plan_of(&p, "f3speed", 4, big);
	report_start(&r, ACT_SPEED, &p);
	feed(&r, "@f3 start tool=f3speed version=10.0");
	feed(&r, written);
	report_subtitle(&r, buf, REPORT_TEXT);
	CHECK_WSTR(buf, L"4095 MiB test file in 1 MiB blocks on K:");
	report_free(&r);

	memset(&p, 0, sizeof(p));
	plan_of(&p, "f3speed", 4, all);
	report_start(&r, ACT_SPEED, &p);
	feed(&r, "@f3 start tool=f3speed version=10.0");
	report_subtitle(&r, buf, REPORT_TEXT);
	CHECK_WSTR(buf, L"");
	feed(&r, written);
	report_subtitle(&r, buf, REPORT_TEXT);
	CHECK_WSTR(buf, L"4095 MiB test file in 1 MiB blocks on K:");
	report_free(&r);
}

/* The status bar: the run's title and how far it is, then its end. */
static void test_status(void)
{
	char *probe[] = { "\\\\.\\PhysicalDrive7" };
	struct run_plan p;
	struct report r;
	wchar_t buf[REPORT_TEXT];

	memset(&p, 0, sizeof(p));
	plan_of(&p, "f3probe", 1, probe);
	report_start(&r, ACT_CHECK, &p);
	CHECK_WSTR(report_title(&r), L"Checking capacity");
	report_status(&r, buf, REPORT_TEXT);
	CHECK_WSTR(buf, L"Checking capacity: 0%");
	feed(&r, "@f3 start tool=f3probe version=10.0");
	feed(&r, "@f3 step id=sampling index=3 count=4");
	report_status(&r, buf, REPORT_TEXT);
	CHECK_WSTR(buf, L"Checking capacity: 50%");
	report_free(&r);

	probe_run(&r, "@f3 result verdict=good usable=16357785600 announced=16357785600 module=17179869184 cache=0 block=512 ms=5580000 unrestored=0",
		0);
	report_status(&r, buf, REPORT_TEXT);
	CHECK_WSTR(buf, L"Done: the drive is real");
	report_free(&r);

	probe_run(&r, "@f3 result verdict=limbo usable=7600799744 announced=67108864000 module=68719476736 cache=268435456 block=512 last-sec=14845311 ms=2460000 unrestored=0",
		101);
	report_status(&r, buf, REPORT_TEXT);
	CHECK_WSTR(buf, L"Done: fake drive found");
	report_free(&r);

	probe_run(&r, "@f3 stopped unrestored=0", 130);
	report_status(&r, buf, REPORT_TEXT);
	CHECK_WSTR(buf, L"Stopped");
	report_free(&r);

	probe_run(&r, "@f3 error cause=device-gone errno=19", 1);
	report_status(&r, buf, REPORT_TEXT);
	CHECK_WSTR(buf, L"Failed (exit code 1)");
	report_free(&r);
}

/* When a history row was made, from the local clock. */
static void test_when(void)
{
	struct tm tm = { .tm_year = 126, .tm_mon = 11, .tm_mday = 3,
		.tm_hour = 18, .tm_min = 39, .tm_isdst = -1 };
	struct tm later;
	int64_t t = (int64_t)mktime(&tm);
	wchar_t buf[REPORT_CELL];

	report_when(t, t + 60, buf, REPORT_CELL);
	CHECK_WSTR(buf, L"Today 18:39");
	later = (struct tm){ .tm_year = 126, .tm_mon = 11, .tm_mday = 4,
		.tm_hour = 9, .tm_isdst = -1 };
	report_when(t, (int64_t)mktime(&later), buf, REPORT_CELL);
	CHECK_WSTR(buf, L"Yesterday 18:39");
	later.tm_mday = 10;
	report_when(t, (int64_t)mktime(&later), buf, REPORT_CELL);
	CHECK_WSTR(buf, L"3 Dec 18:39");
	later = (struct tm){ .tm_year = 127, .tm_mon = 0, .tm_mday = 5,
		.tm_hour = 9, .tm_isdst = -1 };
	report_when(t, (int64_t)mktime(&later), buf, REPORT_CELL);
	CHECK_WSTR(buf, L"3 Dec 2026");
}

/* A replay's action is its tool's. */
static void test_replay(void)
{
	char *file[] = { "speed.txt" };
	struct run_plan p;
	struct report r;

	memset(&p, 0, sizeof(p));
	plan_of(&p, "replay", 1, file);
	report_start(&r, ACT_CHECK, &p);
	CHECK(r.nsteps == 0);
	feed(&r, "@f3 start tool=f3speed version=10.0");
	CHECK(r.action == ACT_SPEED && r.nsteps == 5);
	feed(&r, "@f3 step id=read index=2 count=5");
	CHECK(r.cur == 1);
	report_free(&r);

	memset(&p, 0, sizeof(p));
	plan_of(&p, "replay", 1, file);
	report_start(&r, ACT_SPEED, &p);
	feed(&r, "@f3 start tool=f3write version=10.0");
	feed(&r, "@f3 start tool=f3read version=10.0");
	CHECK(r.action == ACT_FILL && r.nsteps == 2);
	report_free(&r);
}

int main(void)
{
	printf("test_report\n");
	test_replay();
	test_steps();
	test_samples();
	test_bands();
	test_app_steps();
	test_duration();
	test_speed_line();
	test_speed_line_written();
	test_status();
	test_when();
	return check_report();
}
