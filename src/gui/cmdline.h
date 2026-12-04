#ifndef HEADER_GUI_CMDLINE_H
#define HEADER_GUI_CMDLINE_H

/* The commands an action runs, from its settings (A§Runs). */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "drivelist.h"
#include "store.h"

#define RUN_ARGS_MAX	32
#define RUN_STEPS_MAX	3

/* f3fix's first sector when none is given, 1 MiB in, and the sector size
 * it counts in.
 */
#define CMDLINE_FIRST_SEC	2048
#define CMDLINE_SECTOR		512

struct run_step {
	char	tool[8];
	int	argc;
	/* Without the tool's name; cmdline_free() frees them. */
	char	*argv[RUN_ARGS_MAX];
};

enum run_post { POST_NONE, POST_DELETE_FILES, POST_FORMAT };

struct run_plan {
	int		n;
	struct run_step	steps[RUN_STEPS_MAX];
	/* It erases data on the drive: the app asks first. */
	bool		erases;
	enum run_post	post;
	/* POST_DELETE_FILES: where the files are, and which: NUM.h2w from
	 * first_file to last_file, NUM_EMPTY for no end.
	 */
	char		folder[STORE_PATH_MAX];
	int64_t		first_file, last_file;
	/* POST_FORMAT: the partition f3fix writes, in its sectors, and how
	 * to format it.
	 */
	int64_t		fix_first, fix_last;
	char		format_fs[16];
	char		format_label[64];
	bool		format_quick;
	/* What Runs shows after the commands: the format, the delete. */
	char		note[160];
};

/* The run of s->last_action on drive d. folder_ok is folder_on_disk() for
 * the action's folder, or for the drive's root when the folder is empty.
 * Returns NULL when it can run, else why not: "Nothing to run", "Pick a
 * folder on this drive." and so on. Fills *out as far as it can, either
 * way; free it with cmdline_free().
 */
const char *cmdline_build(const struct app_settings *s, const struct drive *d,
	bool folder_ok, struct run_plan *out);

void cmdline_free(struct run_plan *p);

/* One command per line, as Runs shows them, then the note. */
void cmdline_display(const struct run_plan *p, char *buf, size_t n);

/* fat32 up to 32 GiB, the most Windows formats as FAT32; exfat above. */
const char *cmdline_fs_default(uint64_t partition_bytes);

/* The drive can be unplugged and reset: it's on USB. */
bool cmdline_usb(const struct drive *d);

/* The device f3probe, f3fix and f3brew take: \\.\PhysicalDrive7. */
void cmdline_device(int disk, char *buf, size_t n);

#endif	/* HEADER_GUI_CMDLINE_H */
