/* The app's settings.ini and history.tsv. */

#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <stdio.h>
#include <string.h>

#include "../check.h"
#include "gui/store.h"

static wchar_t dir[MAX_PATH];

static void file_path(const wchar_t *name, wchar_t *out)
{
	swprintf(out, MAX_PATH, L"%ls\\%ls", dir, name);
}

static void write_file(const wchar_t *name, const void *data, size_t len)
{
	wchar_t path[MAX_PATH];
	FILE *f;

	file_path(name, path);
	f = _wfopen(path, L"wb");
	if (f) {
		fwrite(data, 1, len, f);
		fclose(f);
	}
}

static void set_str(char *dst, size_t n, const char *src)
{
	memset(dst, 0, n);
	snprintf(dst, n, "%s", src);
}

/* Every setting away from its default. */
static void unusual_settings(struct app_settings *s)
{
	settings_defaults(s);
	s->theme = THEME_LIGHT;
	s->window.x = -1200;
	s->window.y = 30;
	s->window.w = 1100;
	s->window.h = 900;
	s->window.maximized = true;
	s->show_all = true;
	s->graph = true;
	s->last_action = ACT_BREW;

	s->check.keep_files = false;
	s->check.min_memory = true;
	s->check.time_ops = false;
	s->check.verbose = false;
	s->check.max_read_rate = 1000;
	s->check.max_write_rate = 2000;

	s->fill.write = false;
	s->fill.read = true;
	s->fill.delete_files = false;
	set_str(s->fill.folder, sizeof(s->fill.folder),
		"K:\\f3 \xd1\x82\xd0\xb5\xd1\x81\xd1\x82");
	s->fill.first_file = 3;
	s->fill.last_file = 9;
	s->fill.max_write_rate = 300;
	s->fill.max_read_rate = 400;

	set_str(s->speed.folder, sizeof(s->speed.folder), "K:\\speed");
	s->speed.size = 0;
	s->speed.block = 4096;
	s->speed.random_time = 0;
	s->speed.queue32 = true;
	s->speed.delete_file = false;

	s->fix.table = TABLE_GPT;
	set_str(s->fix.fs, sizeof(s->fix.fs), "ntfs");
	s->fix.bootable = true;
	s->fix.first_sec = 4096;
	s->fix.last_sec = 15999999;
	s->fix.format = false;
	s->fix.quick = false;
	set_str(s->fix.label, sizeof(s->fix.label), "MY DRIVE");

	s->brew.first_block = 0;
	s->brew.last_block = 1000;
	s->brew.write = false;
	s->brew.read = true;
	s->brew.fix_cmd = false;
	s->brew.reset = RESET_NONE;
	s->brew.max_read_rate = 5;
	s->brew.max_write_rate = 6;
}

static void test_settings(void)
{
	struct app_settings saved, loaded, defaults;
	static const unsigned char garbage[] = {
		0xff, 0xfe, 'x', '=', 0x00, '\n', 0x80, 0x81, '=', '=', '\r',
		't', 'h', 'e', 'm', 'e', '\n', '=', '1', '\n',
	};

	settings_defaults(&defaults);
	CHECK(defaults.check.keep_files && defaults.check.time_ops &&
		defaults.check.verbose && !defaults.check.min_memory);
	CHECK(defaults.check.max_read_rate == NUM_EMPTY);
	CHECK(defaults.speed.size == 1ULL << 30);
	CHECK(defaults.speed.block == 1U << 20);
	CHECK(defaults.speed.random_time == NUM_EMPTY);
	CHECK(!strcmp(defaults.fix.label, "FLASH"));
	CHECK(defaults.fix.format && defaults.fix.quick);
	CHECK(!defaults.graph && !defaults.show_all);

	/* Missing: the defaults. */
	memset(&loaded, 0x55, sizeof(loaded));
	CHECK(!store_load_settings(&loaded));
	CHECK(!memcmp(&loaded, &defaults, sizeof(loaded)));

	unusual_settings(&saved);
	CHECK(store_save_settings(&saved));
	memset(&loaded, 0x55, sizeof(loaded));
	CHECK(store_load_settings(&loaded));
	CHECK(!memcmp(&loaded, &saved, sizeof(loaded)));

	write_file(L"settings.ini", garbage, sizeof(garbage));
	memset(&loaded, 0x55, sizeof(loaded));
	store_load_settings(&loaded);
	CHECK(!memcmp(&loaded, &defaults, sizeof(loaded)));

	/* Out-of-range values keep their defaults. */
	write_file(L"settings.ini", "theme=7\nspeed.block=3000\nlast_action=-1\n",
		strlen("theme=7\nspeed.block=3000\nlast_action=-1\n"));
	memset(&loaded, 0x55, sizeof(loaded));
	store_load_settings(&loaded);
	CHECK(!memcmp(&loaded, &defaults, sizeof(loaded)));
}

static void test_history(void)
{
	struct history_row r, out[8];
	char key[256], other[256];
	size_t n;

	store_drive_key(L"0123456789", L"VendorCo ProductCode", 16357785600ULL,
		key, sizeof(key));
	store_drive_key(L"0123456789", L"VendorCo ProductCode", 67108864000ULL,
		other, sizeof(other));
	CHECK(key[0] && other[0]);
	CHECK(strcmp(key, other));
	CHECK(!strchr(key, '\t') && !strchr(key, '\n'));

	CHECK(store_history_for(key, out, 8) == 0);

	memset(&r, 0, sizeof(r));
	set_str(r.key, sizeof(r.key), key);
	r.when = 100;
	r.action = ACT_CHECK;
	set_str(r.verdict, sizeof(r.verdict), "good");
	r.usable = r.announced = 16357785600ULL;
	CHECK(store_add_history(&r));

	r.when = 300;
	r.action = ACT_SPEED;
	set_str(r.verdict, sizeof(r.verdict), "ok");
	CHECK(store_add_history(&r));

	set_str(r.key, sizeof(r.key), other);
	r.when = 250;
	CHECK(store_add_history(&r));

	set_str(r.key, sizeof(r.key), key);
	r.when = 200;
	r.action = ACT_FILL;
	set_str(r.verdict, sizeof(r.verdict), "bad");
	r.usable = 7600000000ULL;
	CHECK(store_add_history(&r));

	n = store_history_for(key, out, 8);
	CHECK(n == 3);
	CHECK(n == 3 && out[0].when == 300 && out[1].when == 200 &&
		out[2].when == 100);
	CHECK(n == 3 && out[0].action == ACT_SPEED &&
		!strcmp(out[0].verdict, "ok"));
	CHECK(n == 3 && out[1].action == ACT_FILL &&
		out[1].usable == 7600000000ULL &&
		out[1].announced == 16357785600ULL &&
		!strcmp(out[1].key, key));

	CHECK(store_history_for(key, out, 2) == 2 && out[0].when == 300 &&
		out[1].when == 200);
	CHECK(store_history_for(other, out, 8) == 1 && out[0].when == 250);
}

/* A row keeps how long its run took; rows written before that read back
 * with 0.
 */
static void test_history_took(void)
{
	static const char old[] = "old-key\t400\tcheck\tgood\t1\t2\n";
	struct history_row r, out[4];
	wchar_t path[MAX_PATH];
	FILE *f;

	memset(&r, 0, sizeof(r));
	set_str(r.key, sizeof(r.key), "took-key");
	r.when = 500;
	r.action = ACT_CHECK;
	set_str(r.verdict, sizeof(r.verdict), "good");
	r.took_s = 5580;
	CHECK(store_add_history(&r));
	CHECK(store_history_for("took-key", out, 4) == 1 &&
		out[0].took_s == 5580);

	file_path(L"history.tsv", path);
	f = _wfopen(path, L"ab");
	CHECK(f != NULL);
	if (!f)
		return;
	fputs(old, f);
	fclose(f);
	CHECK(store_history_for("old-key", out, 4) == 1 &&
		out[0].when == 400 && out[0].took_s == 0 &&
		out[0].announced == 2);
}

static void remove_dir(void)
{
	wchar_t path[MAX_PATH];

	file_path(L"settings.ini", path);
	DeleteFileW(path);
	file_path(L"settings.ini.tmp", path);
	DeleteFileW(path);
	file_path(L"history.tsv", path);
	DeleteFileW(path);
	RemoveDirectoryW(dir);
}

int main(void)
{
	wchar_t tmp[MAX_PATH];

	GetTempPathW(MAX_PATH, tmp);
	swprintf(dir, MAX_PATH, L"%lsf3-store-%lu", tmp,
		(unsigned long)GetCurrentProcessId());
	/* The store makes its folder. */
	store_set_dir(dir);

	test_settings();
	test_history_took();
	test_history();

	remove_dir();
	return check_report();
}
