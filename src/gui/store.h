#ifndef HEADER_GUI_STORE_H
#define HEADER_GUI_STORE_H

/* What the app keeps in %APPDATA%\f3-windows\: settings.ini (UTF-8
 * key=value lines) and history.tsv (one row per run).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

#include "actions.h"

/* UTF-8 bytes of a folder, with its terminating zero. */
#define STORE_PATH_MAX	1024

/* A number box left empty: no limit, or the default its placeholder
 * shows. Rates are in KiB/s, the unit f3's options take.
 */
#define NUM_EMPTY	(-1)

enum theme { THEME_DARK, THEME_LIGHT, THEME_COUNT };

/* Fix capacity's table type; CURRENT is the drive's current type. */
enum table_type { TABLE_CURRENT, TABLE_MBR, TABLE_GPT, TABLE_COUNT };

/* Block test's reset between writing and reading. */
enum reset_type { RESET_REPLUG, RESET_USB, RESET_NONE, RESET_COUNT };

struct check_settings {
	bool	keep_files, min_memory, time_ops, verbose;
	int64_t	max_read_rate, max_write_rate;
};

struct fill_settings {
	bool	write, read, delete_files;
	/* "" is the drive's root. */
	char	folder[STORE_PATH_MAX];
	int64_t	first_file, last_file;
	int64_t	max_write_rate, max_read_rate;
};

struct speed_settings {
	char	folder[STORE_PATH_MAX];
	/* Bytes; 0 is all the free space. */
	uint64_t size;
	uint32_t block;
	int64_t	random_time;
	bool	queue32, delete_file;
};

struct fix_settings {
	enum table_type table;
	/* "" is fat32 up to 32 GB and exfat above. */
	char	fs[16];
	bool	bootable;
	int64_t	first_sec, last_sec;
	bool	format, quick;
	char	label[64];
};

struct brew_settings {
	int64_t	first_block, last_block;
	bool	write, read, fix_cmd;
	enum reset_type reset;
	int64_t	max_read_rate, max_write_rate;
};

struct app_settings {
	enum theme	theme;
	/* w == 0: Windows places the window. */
	struct {
		int	x, y, w, h;
		bool	maximized;
	} window;
	bool		show_all;
	bool		graph;
	enum action	last_action;

	struct check_settings	check;
	struct fill_settings	fill;
	struct speed_settings	speed;
	struct fix_settings	fix;
	struct brew_settings	brew;
};

/* The defaults of A§Settings. */
void settings_defaults(struct app_settings *s);

/* For the tests; the default is %APPDATA%\f3-windows\. */
void store_set_dir(const wchar_t *dir);

/* Defaults when the file is missing or unreadable, which returns false;
 * lines that make no sense keep their defaults.
 */
bool store_load_settings(struct app_settings *s);
bool store_save_settings(const struct app_settings *s);

struct history_row {
	char		key[256];
	/* Seconds since 1970. */
	int64_t		when;
	enum action	action;
	char		verdict[16];
	/* For a Speed test, the write and read averages in bytes/s. */
	uint64_t	usable, announced;
	/* How long the run took; 0 in rows saved before it was kept. */
	int64_t		took_s;
};

/* A drive's key in the history: its serial number, model and size. */
void store_drive_key(const wchar_t *serial, const wchar_t *model,
	uint64_t size, char *key, size_t n);

bool store_add_history(const struct history_row *r);

/* The drive's rows, newest first. */
size_t store_history_for(const char *key, struct history_row *out,
	size_t max);

#endif	/* HEADER_GUI_STORE_H */
