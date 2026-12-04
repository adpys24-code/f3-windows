/* The commands each action runs, as Runs shows them. */

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "../check.h"
#include "gui/cmdline.h"
#include "gui/runs.h"

static struct app_settings s;
static struct drive d;
static struct run_plan plan;
static char shown[2048];

/* Disk 7, K:, a USB flash drive. */
static void reset(enum action a)
{
	settings_defaults(&s);
	s.last_action = a;
	memset(&d, 0, sizeof(d));
	d.disk = 7;
	d.bus = BUS_USB;
	d.size = 16357785600ull;
	d.removable = true;
	wcscpy(d.letters, L"K");
	wcscpy(d.model, L"VendorCo ProductCode");
	d.conn.known = true;
	d.conn.usb_mbps = 480;
}

/* Builds, and returns the message; shown has the display. */
static const char *build(bool folder_ok)
{
	const char *msg = cmdline_build(&s, &d, folder_ok, &plan);

	cmdline_display(&plan, shown, sizeof(shown));
	return msg;
}

static void test_check(void)
{
	reset(ACT_CHECK);
	CHECK(build(true) == NULL);
	CHECK_STR(shown, "f3probe --time-ops --verbose \\\\.\\PhysicalDrive7");
	CHECK(plan.n == 1 && !plan.erases && plan.post == POST_NONE);
	CHECK_STR(plan.steps[0].tool, "f3probe");
	CHECK(plan.steps[0].argc == 3);
	CHECK_STR(plan.steps[0].argv[0], "--time-ops");
	CHECK_STR(plan.steps[0].argv[2], "\\\\.\\PhysicalDrive7");
	cmdline_free(&plan);

	reset(ACT_CHECK);
	s.check.keep_files = false;
	CHECK(build(true) == NULL);
	CHECK(strstr(shown, " --destructive ") != NULL);
	CHECK(plan.erases);
	cmdline_free(&plan);

	reset(ACT_CHECK);
	s.check.min_memory = true;
	s.check.time_ops = s.check.verbose = false;
	s.check.max_read_rate = 1024;
	s.check.max_write_rate = 512;
	/* The folder rule is for actions that write files. */
	CHECK(build(false) == NULL);
	CHECK_STR(shown, "f3probe --min-memory --max-read-rate=1024 "
		"--max-write-rate=512 \\\\.\\PhysicalDrive7");
	cmdline_free(&plan);
}

static void test_speed(void)
{
	reset(ACT_SPEED);
	CHECK(build(true) == NULL);
	CHECK_STR(shown, "f3speed --size=1GiB --block-size=1MiB K:\\");
	CHECK(plan.n == 1 && !plan.erases && plan.post == POST_NONE);
	cmdline_free(&plan);

	reset(ACT_SPEED);
	s.speed.size = 0;
	s.speed.block = 4096;
	s.speed.random_time = 10;
	s.speed.queue32 = true;
	s.speed.delete_file = false;
	strcpy(s.speed.folder, "K:\\tests");
	CHECK(build(true) == NULL);
	CHECK_STR(shown, "f3speed --size=all --block-size=4KiB "
		"--random-time=10 --queue-depth=32 --keep-file K:\\tests");
	cmdline_free(&plan);

	reset(ACT_SPEED);
	s.speed.size = 256ull << 20;
	s.speed.block = 64u << 20;
	CHECK(build(true) == NULL);
	CHECK_STR(shown, "f3speed --size=256MiB --block-size=64MiB K:\\");
	cmdline_free(&plan);

	reset(ACT_SPEED);
	CHECK_STR(build(false), "Pick a folder on this drive.");
	cmdline_free(&plan);

	/* A folder with spaces is quoted, as one argument. */
	reset(ACT_SPEED);
	strcpy(s.speed.folder, "K:\\my tests");
	CHECK(build(true) == NULL);
	CHECK_STR(shown, "f3speed --size=1GiB --block-size=1MiB "
		"\"K:\\my tests\"");
	CHECK_STR(plan.steps[0].argv[2], "K:\\my tests");
	cmdline_free(&plan);
}

static void test_fill(void)
{
	reset(ACT_FILL);
	s.fill.first_file = 2;
	s.fill.last_file = 4;
	s.fill.max_write_rate = 2048;
	CHECK(build(true) == NULL);
	CHECK_STR(shown, "f3write --start-at=2 --end-at=4 "
		"--max-write-rate=2048 K:\\\n"
		"f3read --start-at=2 --end-at=4 K:\\\n"
		"then delete the .h2w test files");
	CHECK(plan.n == 2 && !plan.erases);
	CHECK(plan.post == POST_DELETE_FILES);
	CHECK_STR(plan.folder, "K:\\");
	/* The files to delete: those the run wrote and read. */
	CHECK(plan.first_file == 2 && plan.last_file == 4);
	CHECK_STR(plan.steps[0].tool, "f3write");
	CHECK_STR(plan.steps[1].tool, "f3read");
	CHECK(plan.steps[1].argc == 3);
	cmdline_free(&plan);

	reset(ACT_FILL);
	s.fill.write = false;
	s.fill.delete_files = false;
	s.fill.max_read_rate = 100;
	CHECK(build(true) == NULL);
	CHECK_STR(shown, "f3read --max-read-rate=100 K:\\");
	CHECK(plan.n == 1 && plan.post == POST_NONE);
	cmdline_free(&plan);

	/* No range: from 1.h2w, with no end. */
	reset(ACT_FILL);
	CHECK(build(true) == NULL);
	CHECK(plan.first_file == 1 && plan.last_file == NUM_EMPTY);
	cmdline_free(&plan);

	reset(ACT_FILL);
	s.fill.write = s.fill.read = false;
	CHECK_STR(build(true), "Nothing to run");
	CHECK(plan.n == 0);
	CHECK_STR(shown, "");
	cmdline_free(&plan);

	reset(ACT_FILL);
	CHECK_STR(build(false), "Pick a folder on this drive.");
	cmdline_free(&plan);

	/* No volume, no folder. */
	reset(ACT_FILL);
	d.letters[0] = L'\0';
	CHECK_STR(build(true), "Pick a folder on this drive.");
	cmdline_free(&plan);

	reset(ACT_FILL);
	s.fill.first_file = 5;
	s.fill.last_file = 4;
	CHECK_STR(build(true), "First file is after Last file.");
	cmdline_free(&plan);
}

static void test_fix(void)
{
	reset(ACT_FIX);
	s.fix.table = TABLE_MBR;
	strcpy(s.fix.fs, "exfat");
	s.fix.last_sec = 14845439;
	CHECK(build(true) == NULL);
	CHECK_STR(shown, "f3fix --disk-type=msdos --fs-type=exfat --no-boot "
		"--last-sec=14845439 \\\\.\\PhysicalDrive7\n"
		"format K: /FS:EXFAT /V:FLASH /Q");
	CHECK(plan.post == POST_FORMAT && plan.erases);
	/* The partition f3fix writes, for the format step to find. */
	CHECK(plan.fix_first == 2048 && plan.fix_last == 14845439);
	CHECK_STR(plan.format_fs, "exfat");
	CHECK_STR(plan.format_label, "FLASH");
	CHECK(plan.format_quick);
	cmdline_free(&plan);

	/* The drive's own table; fat32 up to 32 GiB. */
	reset(ACT_FIX);
	d.table = TABLE_GPT;
	s.fix.bootable = true;
	s.fix.first_sec = 4096;
	s.fix.last_sec = 14845439;
	s.fix.quick = false;
	s.fix.label[0] = '\0';
	CHECK(build(true) == NULL);
	CHECK_STR(shown, "f3fix --disk-type=gpt --fs-type=fat32 --boot "
		"--first-sec=4096 --last-sec=14845439 \\\\.\\PhysicalDrive7\n"
		"format K: /FS:FAT32");
	CHECK(plan.fix_first == 4096 && plan.fix_last == 14845439);
	cmdline_free(&plan);

	/* Above 32 GiB, exfat; the table asked for wins. */
	reset(ACT_FIX);
	d.table = TABLE_GPT;
	d.size = 67108864000ull;
	s.fix.table = TABLE_MBR;
	s.fix.last_sec = (int64_t)(67108864000ull / 512) - 1;
	CHECK(build(true) == NULL);
	CHECK(strstr(shown, "--disk-type=msdos --fs-type=exfat ") != NULL);
	cmdline_free(&plan);
	/* What decides is the size of the partition. */
	s.fix.last_sec = 14845439;
	CHECK(build(true) == NULL);
	CHECK(strstr(shown, "--fs-type=fat32 ") != NULL);
	cmdline_free(&plan);

	reset(ACT_FIX);
	strcpy(s.fix.fs, "ext4");
	s.fix.last_sec = 14845439;
	CHECK(build(true) == NULL);
	CHECK_STR(shown, "f3fix --disk-type=msdos --fs-type=ext4 --no-boot "
		"--last-sec=14845439 \\\\.\\PhysicalDrive7\n"
		"Windows can't format ext4; no format step");
	CHECK(plan.post == POST_NONE && plan.erases);
	cmdline_free(&plan);

	reset(ACT_FIX);
	s.fix.format = false;
	s.fix.last_sec = 14845439;
	CHECK(build(true) == NULL);
	CHECK(strchr(shown, '\n') == NULL);
	CHECK(plan.post == POST_NONE);
	cmdline_free(&plan);

	reset(ACT_FIX);
	CHECK_STR(build(true), "Run Check capacity first, or fill in "
		"Last sector.");
	cmdline_free(&plan);

	reset(ACT_FIX);
	s.fix.last_sec = 1000;
	CHECK_STR(build(true), "First sector is after Last sector.");
	cmdline_free(&plan);
	s.fix.first_sec = 2000;
	CHECK_STR(build(true), "First sector is after Last sector.");
	cmdline_free(&plan);
	s.fix.first_sec = 1000;
	CHECK(build(true) == NULL);
	cmdline_free(&plan);
}

static void test_brew(void)
{
	reset(ACT_BREW);
	CHECK(build(true) == NULL);
	CHECK_STR(shown, "f3brew --fix-cmd --reset-type=0 "
		"\\\\.\\PhysicalDrive7");
	CHECK(plan.erases);
	cmdline_free(&plan);

	reset(ACT_BREW);
	s.brew.write = false;
	s.brew.fix_cmd = false;
	s.brew.reset = RESET_USB;
	s.brew.first_block = 10;
	s.brew.last_block = 20;
	s.brew.max_read_rate = 1;
	s.brew.max_write_rate = 2;
	CHECK(build(true) == NULL);
	CHECK_STR(shown, "f3brew --start-at=10 --end-at=20 --do-not-write "
		"--reset-type=1 --max-read-rate=1 --max-write-rate=2 "
		"\\\\.\\PhysicalDrive7");
	CHECK(!plan.erases);
	cmdline_free(&plan);

	/* Off USB, only No reset. */
	reset(ACT_BREW);
	d.bus = BUS_SATA;
	d.conn.usb_mbps = 0;
	d.conn.internal = true;
	CHECK(build(true) == NULL);
	CHECK(strstr(shown, "--reset-type=2 ") != NULL);
	cmdline_free(&plan);
	/* A card reader on USB can be unplugged. */
	d.bus = BUS_SD;
	d.conn.usb_mbps = 5000;
	d.conn.internal = false;
	CHECK(build(true) == NULL);
	CHECK(strstr(shown, "--reset-type=0 ") != NULL);
	CHECK(cmdline_usb(&d));
	cmdline_free(&plan);

	reset(ACT_BREW);
	s.brew.write = s.brew.read = false;
	CHECK_STR(build(true), "Nothing to run");
	cmdline_free(&plan);

	reset(ACT_BREW);
	s.brew.first_block = 20;
	s.brew.last_block = 10;
	CHECK_STR(build(true), "First block is after Last block.");
	cmdline_free(&plan);
}

static void test_no_drive(void)
{
	reset(ACT_CHECK);
	CHECK_STR(cmdline_build(&s, NULL, true, &plan), "Pick a drive.");
	CHECK(plan.n == 0);
	cmdline_free(&plan);
	d.is_system = true;
	CHECK_STR(build(true), "Windows is on this disk.");
	cmdline_free(&plan);
}

static void test_fs_default(void)
{
	CHECK_STR(cmdline_fs_default(16357785600ull), "fat32");
	CHECK_STR(cmdline_fs_default(34359738368ull), "fat32");
	CHECK_STR(cmdline_fs_default(34359738369ull), "exfat");
	CHECK_STR(cmdline_fs_default(67108864000ull), "exfat");
}

/* The spans cover the line, in order, with these roles. */
static void spans_are(const char *line, const char *want)
{
	struct runs_span sp[32];
	char got[512] = "";
	size_t n = runs_spans(line, sp, 32), i, at = 0;

	for (i = 0; i < n; i++) {
		static const char *const names[R_COUNT] = {
			[R_KTOOL] = "T", [R_KFLAG] = "F", [R_KVAL] = "V",
			[R_KDEV] = "D", [R_KNOTE] = "N", [R_FG] = "_",
		};
		const char *name = names[sp[i].role] ? names[sp[i].role] : "?";

		CHECK(sp[i].start == at);
		at = sp[i].start + sp[i].len;
		snprintf(got + strlen(got), sizeof(got) - strlen(got),
			"%s%.*s%s|", name, (int)sp[i].len, line + sp[i].start,
			sp[i].bold ? "!" : sp[i].italic ? "/" : "");
	}
	CHECK(at == strlen(line));
	CHECK_STR(got, want);
}

static void test_spans(void)
{
	spans_are("f3probe --time-ops \\\\.\\PhysicalDrive7",
		"Tf3probe!|_ |F--time-ops|_ |D\\\\.\\PhysicalDrive7|");
	spans_are("f3write --start-at=2 K:\\",
		"Tf3write!|_ |F--start-at|_=|V2|_ |DK:\\|");
	spans_are("format K: /FS:EXFAT /V:FLASH /Q",
		"Tformat!|_ |DK:|_ |F/FS|_:|VEXFAT|_ |F/V|_:|VFLASH|_ |F/Q|");
	spans_are("then delete the .h2w test files",
		"Nthen delete the .h2w test files/|");
	spans_are("Windows can't format ext4; no format step",
		"NWindows can't format ext4; no format step/|");
	spans_are("f3speed \"K:\\my tests\"",
		"Tf3speed!|_ |D\"K:\\my tests\"|");
	spans_are("", "");
}

int main(void)
{
	printf("test_cmdline\n");
	test_check();
	test_speed();
	test_fill();
	test_fix();
	test_brew();
	test_no_drive();
	test_fs_default();
	test_spans();
	return check_report();
}
