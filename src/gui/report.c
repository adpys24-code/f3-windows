/* What the right panel says about a run. Sizes and speeds come from the
 * raw numbers in the "@f3" lines, never from the tools' text (A§Units).
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wctype.h>

#include "report.h"
#include "units.h"

#define SECTOR		512
#define STOPPED		130
#define RANDOM_BLOCK	4096
#define MAX_PAUSES	64
#define DASH		L"—"

/* The steps of each action, in order (A§Right panel). */
static const struct step_def {
	enum action	action;
	const char	*id;
	const wchar_t	*name;
} step_defs[] = {
	{ ACT_CHECK,	"cache",	L"Cache test" },
	{ ACT_CHECK,	"module",	L"Module" },
	{ ACT_CHECK,	"sampling",	L"Sampling" },
	{ ACT_CHECK,	"restore",	L"Restoring" },
	{ ACT_FILL,	"write",	L"Writing files" },
	{ ACT_FILL,	"read",		L"Reading files" },
	{ ACT_FILL,	"delete-files",	L"Deleting files" },
	{ ACT_SPEED,	"write",	L"Writing" },
	{ ACT_SPEED,	"read",		L"Reading" },
	{ ACT_SPEED,	"random-write",	L"Random writes" },
	{ ACT_SPEED,	"random-read",	L"Random reads" },
	{ ACT_SPEED,	"delete",	L"Deleting test file" },
	{ ACT_FIX,	"table",	L"Writing partition table" },
	{ ACT_FIX,	"format",	L"Formatting" },
	{ ACT_BREW,	"write",	L"Writing blocks" },
	{ ACT_BREW,	"read",		L"Reading blocks" },
};

/* What each action's run is called while it goes (A§Right panel). */
static const wchar_t *const run_titles[ACT_COUNT] = {
	L"Checking capacity", L"Filling and verifying", L"Testing speed",
	L"Fixing capacity", L"Testing blocks",
};

static void put(wchar_t *buf, size_t n, const wchar_t *fmt, ...)
{
	va_list ap;

	if (!n)
		return;
	va_start(ap, fmt);
	if (vswprintf(buf, n, fmt, ap) < 0)
		buf[n - 1] = L'\0';
	va_end(ap);
}

static void copy(char *dst, size_t n, const char *src)
{
	snprintf(dst, n, "%s", src ? src : "");
}

/* Plan */

static bool has_arg(const struct run_step *s, const char *arg)
{
	int i;

	for (i = 0; i < s->argc; i++)
		if (!strcmp(s->argv[i], arg))
			return true;
	return false;
}

static const char *arg_value(const struct run_step *s, const char *opt)
{
	size_t len = strlen(opt);
	int i;

	for (i = 0; i < s->argc; i++)
		if (!strncmp(s->argv[i], opt, len) && s->argv[i][len] == '=')
			return s->argv[i] + len + 1;
	return NULL;
}

/* Whether the plan runs the step with this id. */
static bool runs(enum action a, const struct run_plan *p, const char *id)
{
	const struct run_step *s = p->n ? &p->steps[0] : NULL;
	const char *v;
	int i;

	switch (a) {
	case ACT_CHECK:
		return strcmp(id, "restore") || (s && !has_arg(s,
			"--destructive"));
	case ACT_FILL:
		if (!strcmp(id, "delete-files"))
			return p->post == POST_DELETE_FILES;
		for (i = 0; i < p->n; i++)
			if (!strcmp(p->steps[i].tool, !strcmp(id, "write") ?
					"f3write" : "f3read"))
				return true;
		return false;
	case ACT_SPEED:
		if (!s)
			return false;
		if (!strcmp(id, "delete"))
			return !has_arg(s, "--keep-file");
		if (!strncmp(id, "random-", 7)) {
			v = arg_value(s, "--random-time");
			return !v || strcmp(v, "0");
		}
		return true;
	case ACT_FIX:
		return strcmp(id, "format") || p->post == POST_FORMAT;
	case ACT_BREW:
		return s && !has_arg(s, !strcmp(id, "write") ?
			"--do-not-write" : "--do-not-read");
	default:
		return false;
	}
}

static void build_steps(struct report *r, enum action a,
	const struct run_plan *p)
{
	size_t i;

	r->action = a;
	r->nsteps = 0;
	for (i = 0; i < sizeof(step_defs) / sizeof(step_defs[0]); i++) {
		if (step_defs[i].action != a || r->nsteps >= REPORT_STEPS ||
				!runs(a, p, step_defs[i].id))
			continue;
		r->step_id[r->nsteps] = step_defs[i].id;
		r->step_name[r->nsteps++] = step_defs[i].name;
	}
}

/* A replay's action, from its first tool: every step of it. */
static void replay_steps(struct report *r, const char *tool)
{
	static const struct { const char *tool; enum action a; } of[] = {
		{ "f3probe", ACT_CHECK }, { "f3write", ACT_FILL },
		{ "f3read", ACT_FILL }, { "f3speed", ACT_SPEED },
		{ "f3fix", ACT_FIX }, { "f3brew", ACT_BREW },
	};
	struct run_plan p;
	size_t i;

	memset(&p, 0, sizeof(p));
	for (i = 0; i < sizeof(of) / sizeof(of[0]); i++) {
		if (strcmp(tool, of[i].tool))
			continue;
		p.n = 1;
		copy(p.steps[0].tool, sizeof(p.steps[0].tool), tool);
		if (of[i].a == ACT_FILL) {
			copy(p.steps[0].tool, sizeof(p.steps[0].tool),
				"f3write");
			copy(p.steps[1].tool, sizeof(p.steps[1].tool),
				"f3read");
			p.n = 2;
		}
		build_steps(r, of[i].a, &p);
		return;
	}
}

void report_start(struct report *r, enum action a, const struct run_plan *p)
{
	const struct run_step *s = p->n ? &p->steps[0] : NULL;
	int k;

	memset(r, 0, sizeof(*r));
	r->cur = -1;
	r->replay = s && !strcmp(s->tool, "replay");
	r->action = a;
	if (r->replay)
		return;
	build_steps(r, a, p);
	r->destructive = a == ACT_CHECK && s && has_arg(s, "--destructive");
	if (a == ACT_SPEED && s) {
		copy(r->size, sizeof(r->size), arg_value(s, "--size"));
		copy(r->block, sizeof(r->block), arg_value(s, "--block-size"));
		for (k = 0; k < s->argc; k++)
			if (strncmp(s->argv[k], "--", 2))
				copy(r->folder, sizeof(r->folder),
					s->argv[k]);
	}
}

/* Events */

/* "random-write-q32" is a Random writes step too. */
static int find_step(const struct report *r, const char *id)
{
	size_t len;
	int i;

	for (i = 0; i < r->nsteps; i++) {
		len = strlen(r->step_id[i]);
		if (!strncmp(id, r->step_id[i], len) &&
				(!id[len] || !strncmp(id + len, "-q", 2)))
			return i;
	}
	return -1;
}

static void go_to(struct report *r, int i)
{
	if (i < 0 || i <= r->cur)
		return;
	r->cur = i;
	r->has_total = r->has_rate = r->has_eta = false;
	r->done = r->total = r->rate = r->eta = 0;
	r->replug = false;
}

static uint64_t u64(const struct ev_line *l, const char *key)
{
	uint64_t v = 0;

	ev_get_u64(l, key, &v);
	return v;
}

static bool flag(const struct ev_line *l, const char *key)
{
	return u64(l, key) == 1;
}

static void add_sample(struct report *r, const struct ev_line *l)
{
	const char *dir = ev_get(l, "dir");
	struct report_samples *to;
	struct speed_sample s, *grown;
	uint64_t t0, t1, bytes;
	size_t cap;

	if (!dir || !ev_get_u64(l, "t0", &t0) || !ev_get_u64(l, "t1", &t1) ||
			!ev_get_u64(l, "bytes", &bytes) || t1 < t0)
		return;
	if (!strcmp(dir, "write"))
		to = &r->write;
	else if (!strcmp(dir, "read"))
		to = &r->read;
	else
		return;
	if (to->n == to->cap) {
		cap = to->cap ? to->cap * 2 : 256;
		grown = realloc(to->s, cap * sizeof(*grown));
		if (!grown)
			return;
		to->s = grown;
		to->cap = cap;
	}
	s.t0_ms = r->base_ms + t0;
	s.t1_ms = r->base_ms + t1;
	s.bytes = bytes;
	to->s[to->n++] = s;
	if (s.t1_ms > r->end_ms)
		r->end_ms = s.t1_ms;
}

static void speed_result(struct report *r, const struct ev_line *l)
{
	const char *step = ev_get(l, "step");
	int d;

	if (!step)
		return;
	if (!strcmp(step, "all")) {
		r->has_mismatch = ev_get_u64(l, "mismatch", &r->mismatch);
		return;
	}
	if (!strcmp(step, "write") || !strcmp(step, "read")) {
		d = !strcmp(step, "read");
		r->seq[d].has = true;
		r->seq[d].bytes = u64(l, "bytes");
		r->seq[d].ms = u64(l, "ms");
		r->seq[d].avg = u64(l, "avg");
		r->seq[d].first10 = u64(l, "first10");
		r->seq[d].sustained = u64(l, "sustained");
	} else if (!strcmp(step, "random-write") ||
			!strcmp(step, "random-read")) {
		d = !strcmp(step, "random-read");
		r->rnd[d].has = true;
		r->rnd[d].ops = u64(l, "ops");
		r->rnd[d].ms = u64(l, "ms");
		r->rnd[d].avg_us = u64(l, "avg-us");
		r->rnd[d].p99_us = u64(l, "p99-us");
		r->rnd[d].max_us = u64(l, "max-us");
	}
}

static void result(struct report *r, const struct ev_line *l)
{
	if (!strcmp(r->tool, "f3probe")) {
		r->probe.has = true;
		copy(r->probe.verdict, sizeof(r->probe.verdict),
			ev_get(l, "verdict"));
		r->probe.usable = u64(l, "usable");
		r->probe.announced = u64(l, "announced");
		r->probe.module = u64(l, "module");
		r->probe.cache = u64(l, "cache");
		r->probe.block = u64(l, "block");
		r->probe.ms = u64(l, "ms");
		if (ev_get_u64(l, "unrestored", &r->unrestored))
			r->has_unrestored = true;
	} else if (!strcmp(r->tool, "f3write")) {
		r->fwrite.has = true;
		r->fwrite.bytes = u64(l, "bytes");
		r->fwrite.rate = u64(l, "rate");
		r->fwrite.full = flag(l, "full");
	} else if (!strcmp(r->tool, "f3read")) {
		r->fread.has = true;
		r->fread.ok = u64(l, "ok");
		r->fread.bad = u64(l, "bad");
		r->fread.changed = u64(l, "changed");
		r->fread.overwritten = u64(l, "overwritten");
		r->fread.bytes = u64(l, "bytes");
		r->fread.rate = u64(l, "rate");
		r->fread.complete = flag(l, "complete");
	} else if (!strcmp(r->tool, "f3speed")) {
		speed_result(r, l);
	} else if (!strcmp(r->tool, "f3fix")) {
		r->fix.has = true;
		r->fix.ok = flag(l, "ok");
		r->fix.replug = flag(l, "replug");
		copy(r->fix.table, sizeof(r->fix.table), ev_get(l, "table"));
		copy(r->fix.fs, sizeof(r->fix.fs), ev_get(l, "fs"));
		r->fix.first = u64(l, "first");
		r->fix.last = u64(l, "last");
	} else if (!strcmp(r->tool, "f3brew")) {
		r->brew.has = true;
		r->brew.good = u64(l, "good");
		r->brew.bad = u64(l, "bad");
		r->brew.changed = u64(l, "changed");
		r->brew.overwritten = u64(l, "overwritten");
		r->brew.has_range = ev_get_u64(l, "first-good",
			&r->brew.first_good) && ev_get_u64(l, "last-good",
			&r->brew.last_good);
	}
}

void report_event(struct report *r, const struct ev_line *l)
{
	const char *v;

	if (!strcmp(l->event, "start")) {
		copy(r->tool, sizeof(r->tool), ev_get(l, "tool"));
		r->base_ms = r->end_ms;
		if (r->replay && !r->nsteps)
			replay_steps(r, r->tool);
	} else if (!strcmp(l->event, "step")) {
		v = ev_get(l, "id");
		if (v)
			go_to(r, find_step(r, v));
	} else if (!strcmp(l->event, "progress")) {
		r->has_total = ev_get_u64(l, "total", &r->total) && r->total;
		ev_get_u64(l, "done", &r->done);
		r->has_rate = ev_get_u64(l, "rate", &r->rate);
		r->has_eta = ev_get_u64(l, "eta", &r->eta);
		r->replug = false;
	} else if (!strcmp(l->event, "sample")) {
		add_sample(r, l);
	} else if (!strcmp(l->event, "wait")) {
		v = ev_get(l, "what");
		r->replug = v && !strcmp(v, "replug");
	} else if (!strcmp(l->event, "result")) {
		result(r, l);
	} else if (!strcmp(l->event, "stopped")) {
		r->stopped = true;
		if (ev_get_u64(l, "unrestored", &r->unrestored))
			r->has_unrestored = true;
	} else if (!strcmp(l->event, "error")) {
		copy(r->error, sizeof(r->error), ev_get(l, "cause"));
		if (ev_get_u64(l, "unrestored", &r->unrestored))
			r->has_unrestored = true;
	}
}

void report_step(struct report *r, const char *id)
{
	go_to(r, find_step(r, id));
	r->replug = false;
}

void report_post_failed(struct report *r)
{
	r->post_failed = true;
}

void report_end(struct report *r, int exit_code, uint64_t took_ms)
{
	r->ended = true;
	r->exit_code = exit_code;
	r->took_ms = took_ms;
	r->replug = false;
	if (exit_code == STOPPED)
		r->stopped = true;
	if (!exit_code)
		r->cur = r->nsteps;
}

void report_free(struct report *r)
{
	free(r->write.s);
	free(r->read.s);
	r->write.s = r->read.s = NULL;
	r->write.n = r->read.n = r->write.cap = r->read.cap = 0;
}

uint64_t report_clock_ms(const struct report *r)
{
	if (r->probe.has && r->probe.ms)
		return r->probe.ms;
	return r->end_ms;
}

int report_permille(const struct report *r)
{
	uint64_t frac = 0;
	int cur = r->cur < 0 ? 0 : r->cur, p;

	if (r->ended && !r->exit_code)
		return 1000;
	if (!r->nsteps)
		return 0;
	if (cur < r->nsteps && r->has_total)
		frac = r->done >= r->total ? 1000 : r->done * 1000 / r->total;
	p = (int)(((uint64_t)cur * 1000 + frac) / (uint64_t)r->nsteps);
	return p > 1000 ? 1000 : p;
}

/* Words */

static void size_of(uint64_t bytes, bool binary, wchar_t *buf, size_t n)
{
	units_size(bytes, binary, buf, n);
}

static void mbps(uint64_t rate, wchar_t *buf, size_t n)
{
	char s[32];

	speed_fmt_mbps(rate, s, sizeof(s));
	put(buf, n, L"%hs", s);
}

static void time_us(uint64_t us, wchar_t *buf, size_t n)
{
	char s[32];

	speed_fmt_time_us(us, s, sizeof(s));
	put(buf, n, L"%hs", s);
}

/* 21330 → "21,330". */
static void count(uint64_t v, wchar_t *buf, size_t n)
{
	wchar_t digits[32];
	size_t len, i, at = 0;

	put(digits, 32, L"%llu", (unsigned long long)v);
	len = wcslen(digits);
	for (i = 0; i < len && at + 2 < n; i++) {
		if (i && (len - i) % 3 == 0)
			buf[at++] = L',';
		buf[at++] = digits[i];
	}
	if (n)
		buf[at < n ? at : n - 1] = L'\0';
}

/* "1GiB" → "1 GiB". */
static void spaced(const char *s, wchar_t *buf, size_t n)
{
	size_t i = 0;

	while (s[i] >= '0' && s[i] <= '9')
		i++;
	put(buf, n, L"%.*hs %hs", (int)i, s, s + i);
}

static bool fake_verdict(const char *v)
{
	return !strcmp(v, "limbo") || !strcmp(v, "wraparound") ||
		!strcmp(v, "chain");
}

static const wchar_t *cause_text(const char *cause)
{
	static const struct { const char *cause; const wchar_t *text; }
	causes[] = {
		{ "device-gone", L"The drive went away during the run." },
		{ "access-denied", L"Windows refused access to the drive." },
		{ "windows-disk", L"Windows is on this disk." },
		{ "no-space", L"There's no free space on the drive." },
		{ "out-of-memory", L"The PC ran out of memory." },
		{ "io", L"A read or write failed." },
		{ "same-drive", L"Another drive like this one is plugged in. Unplug it, then start again." },
	};
	size_t i;

	for (i = 0; i < sizeof(causes) / sizeof(causes[0]); i++)
		if (!strcmp(cause, causes[i].cause))
			return causes[i].text;
	return L"Something went wrong.";
}

/* The tool gave its result: f3probe then exits with 100 and more for a
 * fake drive, f3fix and f3brew with 1 for a failed fix or bad blocks, and
 * f3speed with 2 when data came back different.
 */
static bool has_result(const struct report *r)
{
	switch (r->action) {
	case ACT_CHECK:
		return r->probe.has;
	case ACT_SPEED:
		return r->has_mismatch;
	case ACT_FIX:
		return r->fix.has;
	case ACT_BREW:
		return r->brew.has;
	default:
		return false;
	}
}

static bool failed(const struct report *r)
{
	return r->error[0] || (r->exit_code && !r->stopped &&
		(r->exit_code < 0 || !has_result(r)));
}

static uint64_t lost_sectors(const struct report *r)
{
	return r->fread.bad + r->fread.changed + r->fread.overwritten;
}

static uint64_t brew_total(const struct report *r)
{
	return r->brew.good + r->brew.bad + r->brew.changed +
		r->brew.overwritten;
}

static enum band stopped_band(const struct report *r, wchar_t *text,
	size_t nt)
{
	if (r->action == ACT_CHECK && !r->destructive && r->has_unrestored) {
		if (!r->unrestored) {
			put(text, nt, L"Every overwritten block was put back.");
			return BAND_OK;
		}
		put(text, nt, L"%llu block%ls couldn't be put back.",
			(unsigned long long)r->unrestored,
			r->unrestored == 1 ? L"" : L"s");
		return BAND_BAD;
	}
	if (r->action == ACT_SPEED)
		put(text, nt, L"The test file was deleted.");
	return BAND_PLAIN;
}

static enum band result_band(const struct report *r, wchar_t *bold,
	size_t nb, wchar_t *text, size_t nt)
{
	wchar_t a[40], b[40];
	uint64_t lost, total;

	switch (r->action) {
	case ACT_CHECK:
		if (!r->probe.has)
			break;
		size_of(r->probe.usable, false, a, 40);
		size_of(r->probe.announced, false, b, 40);
		if (!strcmp(r->probe.verdict, "good")) {
			put(bold, nb, L"This drive is real.");
			put(text, nt, L"%ls usable of %ls announced.", a, b);
			return BAND_OK;
		}
		if (fake_verdict(r->probe.verdict)) {
			put(bold, nb, L"This drive is fake.");
			put(text, nt, L"Only %ls of the announced %ls is real. Anything stored past that is lost.",
				a, b);
		} else {
			put(bold, nb, L"This drive is damaged.");
			put(text, nt, L"Its blocks don't keep what's written to them.");
		}
		return BAND_BAD;
	case ACT_FILL:
		if (r->fread.has) {
			lost = lost_sectors(r) * SECTOR;
			total = r->fread.ok * SECTOR + lost;
			if (lost) {
				size_of(lost, false, a, 40);
				size_of(total, false, b, 40);
				put(bold, nb, L"Data lost:");
				put(text, nt, L"%ls of %ls came back different from what was written.",
					a, b);
				return BAND_BAD;
			}
			if (!r->fread.complete) {
				put(bold, nb, L"Data lost:");
				put(text, nt, L"Some test files were missing or cut short.");
				return BAND_BAD;
			}
			size_of(r->fread.ok * SECTOR, false, a, 40);
			put(bold, nb, L"All data checked:");
			put(text, nt, L"%ls came back exactly as written.", a);
			return BAND_OK;
		}
		if (r->fwrite.has) {
			size_of(r->fwrite.bytes, false, a, 40);
			put(bold, nb, L"Written:");
			put(text, nt, L"%ls of test files, not read back.", a);
			return BAND_PLAIN;
		}
		break;
	case ACT_SPEED:
		if (r->has_mismatch && r->mismatch) {
			size_of(r->mismatch, false, a, 40);
			put(bold, nb, L"Data came back different:");
			put(text, nt, L"%ls didn't match what was written.", a);
			return BAND_BAD;
		}
		break;
	case ACT_FIX:
		if (!r->fix.has)
			break;
		if (r->fix.ok && r->fix.last >= r->fix.first) {
			size_of((r->fix.last - r->fix.first + 1) * SECTOR,
				false, a, 40);
			put(bold, nb, L"Fixed.");
			put(text, nt, L"The drive's partition now covers %ls.", a);
			return BAND_OK;
		}
		put(bold, nb, L"Not fixed.");
		put(text, nt, L"The partition table wasn't written.");
		return BAND_BAD;
	case ACT_BREW:
		if (!r->brew.has)
			break;
		total = brew_total(r);
		count(total, a, 40);
		if (total == r->brew.good) {
			put(bold, nb, L"All blocks good.");
			put(text, nt, L"%ls blocks came back as written.", a);
			return BAND_OK;
		}
		count(total - r->brew.good, b, 40);
		put(bold, nb, L"Bad blocks found.");
		put(text, nt, L"%ls of %ls blocks came back different.", b, a);
		return BAND_BAD;
	default:
		break;
	}
	return BAND_NONE;
}

bool report_offers_fix(const struct report *r)
{
	return r->ended && !r->stopped && !failed(r) &&
		r->action == ACT_CHECK && r->probe.has &&
		fake_verdict(r->probe.verdict);
}

bool report_offers_check(const struct report *r)
{
	return r->ended && !r->stopped && !failed(r) &&
		r->action == ACT_FILL && r->fread.has &&
		(lost_sectors(r) || !r->fread.complete);
}

const wchar_t *report_title(const struct report *r)
{
	return (unsigned int)r->action < ACT_COUNT ? run_titles[r->action] :
		L"";
}

/* What the run found, after "Done: ". */
static const wchar_t *done_text(const struct report *r)
{
	switch (r->action) {
	case ACT_CHECK:
		if (!r->probe.has || !strcmp(r->probe.verdict, "good"))
			return L"the drive is real";
		return fake_verdict(r->probe.verdict) ? L"fake drive found" :
			L"the drive is damaged";
	case ACT_FILL:
		if (!r->fread.has)
			return L"files written";
		return lost_sectors(r) || !r->fread.complete ? L"data lost" :
			L"all data checked";
	case ACT_SPEED:
		return r->has_mismatch && r->mismatch ?
			L"data came back different" : L"speed test finished";
	case ACT_FIX:
		return r->fix.has && !r->fix.ok ? L"not fixed" :
			L"capacity fixed";
	case ACT_BREW:
		return r->brew.has && brew_total(r) != r->brew.good ?
			L"bad blocks found" : L"all blocks good";
	default:
		return L"finished";
	}
}

void report_status(const struct report *r, wchar_t *buf, size_t n)
{
	if (!r->ended)
		put(buf, n, L"%ls: %d%%", report_title(r),
			report_permille(r) / 10);
	else if (r->stopped)
		put(buf, n, L"Stopped");
	else if (r->exit_code < 0)
		put(buf, n, L"Couldn't start the tool.");
	else if (failed(r))
		put(buf, n, L"Failed (exit code %d)", r->exit_code);
	else
		put(buf, n, L"Done: %ls", done_text(r));
}

static enum band band_of(const struct report *r, wchar_t *bold, size_t nb,
	wchar_t *text, size_t nt)
{
	put(bold, nb, L"");
	put(text, nt, L"");
	if (!r->ended)
		return BAND_NONE;
	if (r->error[0]) {
		put(bold, nb, L"Failed.");
		put(text, nt, L"%ls", cause_text(r->error));
		return BAND_BAD;
	}
	if (r->stopped) {
		put(bold, nb, L"Stopped.");
		return stopped_band(r, text, nt);
	}
	if (failed(r)) {
		put(bold, nb, L"Failed.");
		put(text, nt, L"The tool ended with exit code %d.", r->exit_code);
		return BAND_BAD;
	}
	return result_band(r, bold, nb, text, nt);
}

enum band report_band(const struct report *r, wchar_t *bold, size_t nb,
	wchar_t *text, size_t nt)
{
	enum band band = band_of(r, bold, nb, text, nt);
	size_t len;

	/* A stopped probe says it in its own band. */
	if (band == BAND_NONE || r->stopped || r->action != ACT_CHECK ||
			r->destructive || !r->has_unrestored || !r->unrestored)
		return band;
	len = wcslen(text);
	if (len < nt)
		put(text + len, nt - len, L"%ls%llu block%ls couldn't be put back.",
			len ? L" " : L"", (unsigned long long)r->unrestored,
			r->unrestored == 1 ? L"" : L"s");
	return BAND_BAD;
}

/* Tables */

static void row(struct report_row *rows, size_t max, size_t *n,
	const wchar_t *a, const wchar_t *b, const wchar_t *c)
{
	if (*n >= max)
		return;
	put(rows[*n].c[0], REPORT_CELL, L"%ls", a);
	put(rows[*n].c[1], REPORT_CELL, L"%ls", b);
	put(rows[*n].c[2], REPORT_CELL, L"%ls", c ? c : L"");
	(*n)++;
}

static void probe_rows(const struct report *r, struct report_row *rows,
	size_t max, size_t *n)
{
	wchar_t v[REPORT_CELL];

	row(rows, max, n, L"Item", L"Value", NULL);
	size_of(r->probe.usable, true, v, REPORT_CELL);
	row(rows, max, n, L"Usable size", v, NULL);
	size_of(r->probe.module, true, v, REPORT_CELL);
	row(rows, max, n, L"Module", v, NULL);
	if (r->probe.cache)
		size_of(r->probe.cache, true, v, REPORT_CELL);
	else
		put(v, REPORT_CELL, L"None");
	row(rows, max, n, L"Cache", v, NULL);
	put(v, REPORT_CELL, L"%llu bytes", (unsigned long long)r->probe.block);
	row(rows, max, n, L"Block size", v, NULL);
	report_duration(r->took_ms, v, REPORT_CELL);
	row(rows, max, n, L"Took", v, NULL);
}

/* A direction's readings: average, first 10 s, lowest and pauses. */
static void fill_cells(const struct report_samples *s, uint64_t rate,
	wchar_t cell[4][REPORT_CELL])
{
	struct speed_pause pauses[MAX_PAUSES];
	struct speed_summary sum;
	uint64_t paused = 0;
	size_t k, i;

	if (!s->n) {
		for (i = 0; i < 4; i++)
			put(cell[i], REPORT_CELL, DASH);
		if (rate)
			mbps(rate, cell[0], REPORT_CELL);
		return;
	}
	speed_summarize(s->s, s->n, &sum);
	mbps(rate ? rate : sum.avg, cell[0], REPORT_CELL);
	if (sum.short_step)
		put(cell[1], REPORT_CELL, DASH);
	else
		mbps(sum.first10, cell[1], REPORT_CELL);
	mbps(sum.lowest, cell[2], REPORT_CELL);
	k = speed_pauses(s->s, s->n, sum.median, pauses, MAX_PAUSES);
	for (i = 0; i < k; i++)
		paused += pauses[i].t1_ms - pauses[i].t0_ms;
	if (k)
		put(cell[3], REPORT_CELL, L"%zu, %llu s in all", k,
			(unsigned long long)((paused + 500) / 1000));
	else
		put(cell[3], REPORT_CELL, L"None");
}

static void fill_rows(const struct report *r, struct report_row *rows,
	size_t max, size_t *n)
{
	static const wchar_t *const names[4] = {
		L"Average", L"First 10 seconds", L"Lowest",
		L"Pauses (5 s or more)",
	};
	wchar_t w[4][REPORT_CELL], rd[4][REPORT_CELL];
	int i;

	fill_cells(&r->write, r->fwrite.rate, w);
	fill_cells(&r->read, r->fread.rate, rd);
	row(rows, max, n, L"Speed", L"Write", L"Read");
	for (i = 0; i < 4; i++)
		row(rows, max, n, names[i], w[i], rd[i]);
}

static void speed_cell(bool has, uint64_t v, wchar_t *buf)
{
	if (has && v)
		mbps(v, buf, REPORT_CELL);
	else
		put(buf, REPORT_CELL, DASH);
}

static void random_cells(const struct report *r, int d,
	wchar_t cell[5][REPORT_CELL])
{
	wchar_t a[24];
	char iops[24];
	int i;

	if (!r->rnd[d].has || !r->rnd[d].ms) {
		for (i = 0; i < 5; i++)
			put(cell[i], REPORT_CELL, DASH);
		return;
	}
	mbps(r->rnd[d].ops * RANDOM_BLOCK * 1000 / r->rnd[d].ms, a, 24);
	speed_fmt_iops(r->rnd[d].ops, r->rnd[d].ms, iops, sizeof(iops));
	put(cell[0], REPORT_CELL, L"%ls · %hs", a, iops);
	time_us(r->rnd[d].avg_us, cell[1], REPORT_CELL);
	time_us(r->rnd[d].p99_us, cell[2], REPORT_CELL);
	time_us(r->rnd[d].max_us, cell[3], REPORT_CELL);
	count(r->rnd[d].ops, cell[4], REPORT_CELL);
}

static void speed_rows(const struct report *r, struct report_row *rows,
	size_t max, size_t *n)
{
	static const wchar_t *const names[5] = {
		L"Random 4 KiB", L"4 KiB request time, average",
		L"Slowest 1% of requests", L"Slowest request",
		L"Requests timed",
	};
	wchar_t blk[24], name[REPORT_CELL], w[5][REPORT_CELL];
	wchar_t rd[5][REPORT_CELL], a[REPORT_CELL], b[REPORT_CELL];
	bool shrt = !r->seq[0].first10 && !r->seq[1].first10;
	int i;

	if (r->block[0])
		spaced(r->block, blk, 24);
	else
		put(blk, 24, L"Large");
	row(rows, max, n, L"", L"Write", L"Read");
	if (shrt) {
		put(name, REPORT_CELL, L"%ls blocks, average", blk);
		speed_cell(r->seq[0].has, r->seq[0].avg, a);
		speed_cell(r->seq[1].has, r->seq[1].avg, b);
		row(rows, max, n, name, a, b);
	}
	put(name, REPORT_CELL, L"%ls blocks, first 10 s", blk);
	speed_cell(r->seq[0].has, r->seq[0].first10, a);
	speed_cell(r->seq[1].has, r->seq[1].first10, b);
	row(rows, max, n, name, a, b);
	put(name, REPORT_CELL, L"%ls blocks, sustained", blk);
	speed_cell(r->seq[0].has, r->seq[0].sustained, a);
	speed_cell(r->seq[1].has, r->seq[1].sustained, b);
	row(rows, max, n, name, a, b);
	if (!r->rnd[0].has && !r->rnd[1].has)
		return;
	random_cells(r, 0, w);
	random_cells(r, 1, rd);
	for (i = 0; i < 5; i++)
		row(rows, max, n, names[i], w[i], rd[i]);
}

static void fix_rows(const struct report *r, struct report_row *rows,
	size_t max, size_t *n)
{
	wchar_t v[REPORT_CELL];
	size_t i;

	row(rows, max, n, L"Item", L"Value", NULL);
	put(v, REPORT_CELL, L"%hs", r->fix.table);
	for (i = 0; v[i]; i++)
		v[i] = towupper(v[i]);
	row(rows, max, n, L"Partition table", v, NULL);
	put(v, REPORT_CELL, L"%hs", r->fix.fs);
	row(rows, max, n, L"File system", v, NULL);
	count(r->fix.first, v, REPORT_CELL);
	row(rows, max, n, L"First sector", v, NULL);
	count(r->fix.last, v, REPORT_CELL);
	row(rows, max, n, L"Last sector", v, NULL);
	report_duration(r->took_ms, v, REPORT_CELL);
	row(rows, max, n, L"Took", v, NULL);
}

static void brew_rows(const struct report *r, struct report_row *rows,
	size_t max, size_t *n)
{
	wchar_t v[REPORT_CELL], a[24], b[24];

	row(rows, max, n, L"Blocks", L"Count", NULL);
	count(r->brew.good, v, REPORT_CELL);
	row(rows, max, n, L"Good", v, NULL);
	count(r->brew.bad, v, REPORT_CELL);
	row(rows, max, n, L"Bad", v, NULL);
	count(r->brew.changed, v, REPORT_CELL);
	row(rows, max, n, L"Changed", v, NULL);
	count(r->brew.overwritten, v, REPORT_CELL);
	row(rows, max, n, L"Overwritten", v, NULL);
	if (r->brew.has_range) {
		count(r->brew.first_good, a, 24);
		count(r->brew.last_good, b, 24);
		put(v, REPORT_CELL, L"%ls to %ls", a, b);
		row(rows, max, n, L"Largest good range", v, NULL);
	}
	report_duration(r->took_ms, v, REPORT_CELL);
	row(rows, max, n, L"Took", v, NULL);
}

int report_table(const struct report *r, struct report_row *rows,
	size_t max, size_t *n)
{
	*n = 0;
	if (!r->ended || r->stopped || r->error[0] || failed(r))
		return 0;
	switch (r->action) {
	case ACT_CHECK:
		if (!r->probe.has)
			return 0;
		probe_rows(r, rows, max, n);
		return 2;
	case ACT_FILL:
		if (!r->fwrite.has && !r->fread.has)
			return 0;
		fill_rows(r, rows, max, n);
		return 3;
	case ACT_SPEED:
		if (!r->seq[0].has && !r->seq[1].has)
			return 0;
		speed_rows(r, rows, max, n);
		return 3;
	case ACT_FIX:
		if (!r->fix.has || !r->fix.ok)
			return 0;
		fix_rows(r, rows, max, n);
		return 2;
	case ACT_BREW:
		if (!r->brew.has)
			return 0;
		brew_rows(r, rows, max, n);
		return 2;
	default:
		return 0;
	}
}

/* "about 35 min" */
static void left_text(uint64_t s, wchar_t *buf, size_t n)
{
	if (s < 60)
		put(buf, n, L"under a minute");
	else
		put(buf, n, L"about %llu min",
			(unsigned long long)((s + 30) / 60));
}

static bool step_is(const struct report *r, const char *id)
{
	return r->cur >= 0 && r->cur < r->nsteps &&
		!strcmp(r->step_id[r->cur], id);
}

size_t report_figures(const struct report *r, uint64_t elapsed_ms,
	struct report_row *rows, size_t max)
{
	wchar_t v[REPORT_CELL], a[REPORT_CELL];
	size_t n = 0;

	if (!r->ended) {
		if (r->has_rate && r->rate) {
			mbps(r->rate, a, REPORT_CELL);
			put(v, REPORT_CELL, L"%ls%ls", a, step_is(r, "write") ?
				L", writing" : step_is(r, "read") ?
				L", reading" : L"");
			row(rows, max, &n, L"Speed", v, NULL);
		}
		report_duration(elapsed_ms, v, REPORT_CELL);
		row(rows, max, &n, L"Elapsed", v, NULL);
		if (r->has_eta) {
			left_text(r->eta, v, REPORT_CELL);
			row(rows, max, &n, L"Left", v, NULL);
		}
		return n;
	}
	if (r->action == ACT_FILL && r->fread.has && !r->stopped &&
			!failed(r)) {
		size_of(r->fread.ok * SECTOR, true, v, REPORT_CELL);
		row(rows, max, &n, L"Data OK", v, NULL);
		if (lost_sectors(r))
			size_of(lost_sectors(r) * SECTOR, true, v,
				REPORT_CELL);
		else
			put(v, REPORT_CELL, L"None");
		row(rows, max, &n, L"Corrupted, changed or overwritten", v,
			NULL);
	}
	if (r->took_ms && (r->stopped || failed(r) || r->action == ACT_FILL ||
			r->action == ACT_SPEED)) {
		report_duration(r->took_ms, v, REPORT_CELL);
		row(rows, max, &n, L"Took", v, NULL);
	}
	return n;
}

void report_note(const struct report *r, wchar_t *buf, size_t n)
{
	put(buf, n, L"");
	if (!r->ended)
		return;
	if (r->stopped || failed(r)) {
		put(buf, n, L"The full report is in the output below.");
		return;
	}
	switch (r->action) {
	case ACT_CHECK:
		if (r->probe.has && strcmp(r->probe.verdict, "good"))
			put(buf, n, L"Fixing erases the drive. The full report is in the output below.");
		else
			put(buf, n, L"The full report is in the output below.");
		break;
	case ACT_SPEED:
		put(buf, n, L"MB = 1,000,000 bytes; MiB = 1,048,576 bytes. \"Sustained\" is the last 30 seconds.%ls",
			r->has_mismatch && !r->mismatch ?
			L" Every block read back matched what was written." :
			L"");
		break;
	case ACT_FILL:
		if (r->post_failed)
			put(buf, n, L"Some .h2w test files couldn't be deleted.");
		break;
	case ACT_FIX:
		if (r->post_failed)
			put(buf, n, L"The drive wasn't formatted; the output says why. Format it in File Explorer.");
		else if (r->fix.replug)
			put(buf, n, L"If Windows doesn't show the drive, unplug it and plug it back in.");
		break;
	default:
		break;
	}
}

/* 67108864 → "64 MiB": Speed test sizes are whole MiB or GiB. */
static void binary_size(uint64_t bytes, wchar_t *buf, size_t n)
{
	if (bytes && !(bytes % (1ULL << 30)))
		put(buf, n, L"%llu GiB", (unsigned long long)(bytes >> 30));
	else if (bytes && !(bytes % (1ULL << 20)))
		put(buf, n, L"%llu MiB", (unsigned long long)(bytes >> 20));
	else
		size_of(bytes, false, buf, n);
}

void report_subtitle(const struct report *r, wchar_t *buf, size_t n)
{
	wchar_t size[24], block[40] = L"", folder[STORE_PATH_MAX] = L"";
	wchar_t b[24];
	size_t len;

	put(buf, n, L"");
	if (r->action != ACT_SPEED)
		return;
	/* The size written, once known: on FAT32 it stays under 4 GiB. */
	if (r->seq[0].bytes)
		binary_size(r->seq[0].bytes, size, 24);
	else if (r->size[0] >= '0' && r->size[0] <= '9')
		spaced(r->size, size, 24);
	else
		return;
	if (r->block[0]) {
		spaced(r->block, b, 24);
		put(block, 40, L" in %ls blocks", b);
	}
	if (r->folder[0]) {
		put(folder, STORE_PATH_MAX, L" on %hs", r->folder);
		len = wcslen(folder);
		if (len > 5 && folder[len - 1] == L'\\')
			folder[len - 1] = L'\0';
	}
	put(buf, n, L"%ls test file%ls%ls", size, block, folder);
}

/* History */

void report_history(const struct report *r, int64_t when,
	struct history_row *row)
{
	const char *verdict = "done";

	memset(row, 0, sizeof(*row));
	row->when = when;
	row->action = r->action;
	row->took_s = (int64_t)((r->took_ms + 500) / 1000);
	if (r->error[0] || failed(r)) {
		verdict = "failed";
	} else if (r->stopped) {
		verdict = "stopped";
	} else if (r->action == ACT_CHECK && r->probe.has) {
		verdict = r->probe.verdict;
		row->usable = r->probe.usable;
		row->announced = r->probe.announced;
	} else if (r->action == ACT_FILL && r->fread.has) {
		verdict = lost_sectors(r) || !r->fread.complete ?
			"data-lost" : "data-ok";
		row->usable = r->fread.ok * SECTOR;
		row->announced = (r->fread.ok + lost_sectors(r)) * SECTOR;
	} else if (r->action == ACT_FILL && r->fwrite.has) {
		verdict = "written";
		row->usable = r->fwrite.bytes;
	} else if (r->action == ACT_SPEED) {
		verdict = r->has_mismatch && r->mismatch ? "mismatch" :
			"no-errors";
		row->usable = r->seq[0].avg;
		row->announced = r->seq[1].avg;
	} else if (r->action == ACT_FIX && r->fix.has) {
		verdict = r->fix.ok ? "fixed" : "failed";
		if (r->fix.ok && r->fix.last >= r->fix.first)
			row->usable = (r->fix.last - r->fix.first + 1) *
				SECTOR;
	} else if (r->action == ACT_BREW && r->brew.has) {
		verdict = brew_total(r) == r->brew.good ? "blocks-ok" :
			"blocks-bad";
		row->usable = r->brew.good;
		row->announced = brew_total(r);
	}
	copy(row->verdict, sizeof(row->verdict), verdict);
}

void report_result_text(const struct history_row *row, wchar_t *buf,
	size_t n)
{
	static const struct { const char *verdict; const wchar_t *text; }
	plain[] = {
		{ "failed", L"Failed" }, { "stopped", L"Stopped" },
		{ "bad", L"Damaged" }, { "data-ok", L"All data OK" },
		{ "data-lost", L"Data lost" },
		{ "written", L"Written, not read back" },
		{ "mismatch", L"Data came back different" },
		{ "blocks-ok", L"All blocks good" },
	};
	const char *v = row->verdict;
	wchar_t a[40], b[40];
	size_t i;

	for (i = 0; i < sizeof(plain) / sizeof(plain[0]); i++)
		if (!strcmp(v, plain[i].verdict)) {
			put(buf, n, L"%ls", plain[i].text);
			return;
		}
	if (!strcmp(v, "good")) {
		size_of(row->usable, false, a, 40);
		put(buf, n, L"Real, %ls", a);
	} else if (fake_verdict(v)) {
		size_of(row->usable, false, a, 40);
		put(buf, n, L"Fake, %ls real", a);
	} else if (!strcmp(v, "no-errors")) {
		mbps(row->usable, a, 40);
		mbps(row->announced, b, 40);
		put(buf, n, L"Write %ls, read %ls", a, b);
	} else if (!strcmp(v, "fixed")) {
		size_of(row->usable, false, a, 40);
		put(buf, n, L"Fixed, %ls", a);
	} else if (!strcmp(v, "blocks-bad")) {
		count(row->announced - row->usable, a, 40);
		put(buf, n, L"%ls bad blocks", a);
	} else {
		put(buf, n, L"%hs", v);
	}
}

void report_when(int64_t when, int64_t now, wchar_t *buf, size_t n)
{
	static const wchar_t *const months[12] = {
		L"Jan", L"Feb", L"Mar", L"Apr", L"May", L"Jun", L"Jul", L"Aug",
		L"Sep", L"Oct", L"Nov", L"Dec",
	};
	time_t a = (time_t)when, b = (time_t)now;
	struct tm t, today, day_before;

	if (localtime_s(&t, &a) || localtime_s(&today, &b)) {
		put(buf, n, L"");
		return;
	}
	/* The day before today, by the calendar: mktime() fixes the day. */
	day_before = today;
	day_before.tm_mday--;
	day_before.tm_isdst = -1;
	b = mktime(&day_before);
	if (b == (time_t)-1 || localtime_s(&day_before, &b))
		day_before.tm_year = -1;

	if (t.tm_year == today.tm_year && t.tm_yday == today.tm_yday)
		put(buf, n, L"Today %02d:%02d", t.tm_hour, t.tm_min);
	else if (t.tm_year == day_before.tm_year &&
			t.tm_yday == day_before.tm_yday)
		put(buf, n, L"Yesterday %02d:%02d", t.tm_hour, t.tm_min);
	else if (t.tm_year == today.tm_year)
		put(buf, n, L"%d %ls %02d:%02d", t.tm_mday, months[t.tm_mon],
			t.tm_hour, t.tm_min);
	else
		put(buf, n, L"%d %ls %d", t.tm_mday, months[t.tm_mon],
			t.tm_year + 1900);
}

void report_duration(uint64_t ms, wchar_t *buf, size_t n)
{
	uint64_t s = (ms + 500) / 1000, m = s / 60;

	if (s < 60)
		put(buf, n, L"%llu s", (unsigned long long)s);
	else if (m < 10 && s % 60)
		put(buf, n, L"%llu min %llu s", (unsigned long long)m,
			(unsigned long long)(s % 60));
	else if (m < 60)
		put(buf, n, L"%llu min", (unsigned long long)m);
	else
		put(buf, n, L"%llu h %02llu min", (unsigned long long)(m / 60),
			(unsigned long long)(m % 60));
}
