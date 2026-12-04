#ifndef HEADER_GUI_REPORT_H
#define HEADER_GUI_REPORT_H

/* What the right panel says about a run (A§Right panel), from the run's
 * "@f3" lines: its steps, progress, readings and results, and the words
 * for them. No window.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

#include "actions.h"
#include "cmdline.h"
#include "libspeed.h"
#include "mrparse.h"
#include "store.h"

#define REPORT_STEPS	6
#define REPORT_TEXT	200
#define REPORT_CELL	48
#define REPORT_ROWS	10

enum band { BAND_NONE, BAND_OK, BAND_BAD, BAND_PLAIN };

struct report_samples {
	struct speed_sample	*s;
	size_t			n, cap;
};

/* A table row, or a figure's label and value. */
struct report_row {
	wchar_t	c[3][REPORT_CELL];
};

struct report {
	enum action	action;
	int		nsteps;
	const wchar_t	*step_name[REPORT_STEPS];
	const char	*step_id[REPORT_STEPS];
	/* The step going: -1 before the first, nsteps once all are done. */
	int		cur;
	bool		ended, destructive;
	/* A replay: the action and steps come from its first tool. */
	bool		replay;
	int		exit_code;
	uint64_t	took_ms;
	/* The tool running, from its "start" line. */
	char		tool[12];

	/* The step's latest progress. */
	bool		has_total, has_rate, has_eta;
	uint64_t	done, total, rate, eta;
	/* The tool waits for the drive to be unplugged and plugged in. */
	bool		replug;

	/* The readings, on one clock: a tool's readings go after the last
	 * reading of the tool before it.
	 */
	struct report_samples	write, read;
	uint64_t		base_ms, end_ms;

	/* Speed test: the file and block sizes as given, and the folder. */
	char		size[16], block[16], folder[STORE_PATH_MAX];

	struct {
		bool		has;
		char		verdict[16];
		uint64_t	usable, announced, module, cache, block, ms;
	} probe;
	struct {
		bool		has, full;
		uint64_t	bytes, rate;
	} fwrite;
	struct {
		bool		has, complete;
		uint64_t	ok, bad, changed, overwritten, bytes, rate;
	} fread;
	/* f3speed, by step: 0 write, 1 read. */
	struct {
		bool		has;
		uint64_t	bytes, ms, avg, first10, sustained;
	} seq[2];
	struct {
		bool		has;
		uint64_t	ops, ms, avg_us, p99_us, max_us;
	} rnd[2];
	bool		has_mismatch;
	uint64_t	mismatch;
	struct {
		bool		has, ok, replug;
		char		table[8], fs[16];
		uint64_t	first, last;
	} fix;
	struct {
		bool		has, has_range;
		uint64_t	good, bad, changed, overwritten;
		uint64_t	first_good, last_good;
	} brew;
	/* Stopped; and the blocks f3probe couldn't put back. */
	bool		stopped, has_unrestored;
	/* The app's own step after the tools failed: the format, or
	 * deleting the test files.
	 */
	bool		post_failed;
	uint64_t	unrestored;
	/* The "error" line's cause. */
	char		error[16];
};

/* A run of action a starts with plan p: the steps it will go through.
 * Free the last report first.
 */
void report_start(struct report *r, enum action a, const struct run_plan *p);
void report_event(struct report *r, const struct ev_line *l);
/* A step the app runs itself after the tools: "delete-files" or
 * "format". It ends a wait for a replug.
 */
void report_step(struct report *r, const char *id);
/* That step failed. */
void report_post_failed(struct report *r);
void report_end(struct report *r, int exit_code, uint64_t took_ms);
void report_free(struct report *r);

/* How long the run took by the tools' own clocks, for a replay: f3probe's
 * time, else the end of the last reading; 0 when it has neither.
 */
uint64_t report_clock_ms(const struct report *r);

/* How far the run is, from 0 to 1000. */
int report_permille(const struct report *r);

/* The run's title: "Checking capacity". */
const wchar_t *report_title(const struct report *r);

/* The status bar: "Checking capacity: 45%" during the run, then "Done:
 * the drive is real", "Stopped" and so on.
 */
void report_status(const struct report *r, wchar_t *buf, size_t n);

/* After the run: the band's colours, its bold start and its text. */
enum band report_band(const struct report *r, wchar_t *bold, size_t nb,
	wchar_t *text, size_t nt);

/* After the run, what to do next: a fake drive gets Fix capacity...,
 * lost data Check capacity....
 */
bool report_offers_fix(const struct report *r);
bool report_offers_check(const struct report *r);

/* After the run: the table's rows, rows[0] its header; returns its
 * columns, 0 for no table.
 */
int report_table(const struct report *r, struct report_row *rows,
	size_t max, size_t *n);

/* Label and value pairs: during the run (Speed, Elapsed, Left), or after
 * it, below the table.
 */
size_t report_figures(const struct report *r, uint64_t elapsed_ms,
	struct report_row *rows, size_t max);

/* After the run: a line in secondary text, or "". */
void report_note(const struct report *r, wchar_t *buf, size_t n);

/* Speed test: "1 GiB test file in 1 MiB blocks on K:". */
void report_subtitle(const struct report *r, wchar_t *buf, size_t n);

/* The run's history row, but for its key. */
void report_history(const struct report *r, int64_t when,
	struct history_row *row);

/* A history row's Result: "Real, 16.36 GB", "Fake, 7.60 GB real". */
void report_result_text(const struct history_row *row, wchar_t *buf,
	size_t n);

/* A history row's When, by the local clock: "Today 18:39", "Yesterday
 * 18:39", "3 Dec 18:39", or "3 Dec 2026" in another year. when and now
 * are in seconds since 1970.
 */
void report_when(int64_t when, int64_t now, wchar_t *buf, size_t n);

/* "45 s", "2 min 5 s", "41 min", "1 h 33 min". */
void report_duration(uint64_t ms, wchar_t *buf, size_t n);

#endif	/* HEADER_GUI_REPORT_H */
