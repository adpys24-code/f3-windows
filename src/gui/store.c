#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "store.h"

#define SETTINGS_FILE	L"settings.ini"
#define HISTORY_FILE	L"history.tsv"
/* Larger files aren't ours. */
#define MAX_FILE	(16 << 20)

static wchar_t store_dir[MAX_PATH];

void store_set_dir(const wchar_t *dir)
{
	swprintf(store_dir, MAX_PATH, L"%ls", dir);
}

/* The path of @name in the store, whose folder is made if needed. */
static bool store_path(const wchar_t *name, wchar_t *out)
{
	if (!store_dir[0]) {
		wchar_t appdata[MAX_PATH];
		DWORD n = GetEnvironmentVariableW(L"APPDATA", appdata,
			MAX_PATH);

		if (!n || n >= MAX_PATH)
			return false;
		swprintf(store_dir, MAX_PATH, L"%ls\\f3-windows", appdata);
	}
	if (!CreateDirectoryW(store_dir, NULL) &&
			GetLastError() != ERROR_ALREADY_EXISTS)
		return false;
	return swprintf(out, MAX_PATH, L"%ls\\%ls", store_dir, name) > 0;
}

/* The whole file, zero-terminated; NULL when missing or unreadable. */
static char *read_file(const wchar_t *name, size_t *len)
{
	wchar_t path[MAX_PATH];
	char *buf = NULL;
	long size;
	FILE *f;

	if (!store_path(name, path))
		return NULL;
	f = _wfopen(path, L"rb");
	if (!f)
		return NULL;
	if (fseek(f, 0, SEEK_END) || (size = ftell(f)) < 0 ||
			size > MAX_FILE || fseek(f, 0, SEEK_SET))
		goto out;
	buf = malloc(size + 1);
	if (!buf)
		goto out;
	if (fread(buf, 1, size, f) != (size_t)size) {
		free(buf);
		buf = NULL;
		goto out;
	}
	buf[size] = '\0';
	*len = size;
out:
	fclose(f);
	return buf;
}

/* Call @fn for each line of @buf without its line end; lines holding a
 * zero byte are skipped.
 */
static void each_line(char *buf, size_t len,
	void (*fn)(char *line, size_t len, void *arg), void *arg)
{
	char *p = buf, *end = buf + len;

	while (p < end) {
		char *nl = memchr(p, '\n', end - p);
		size_t n = (nl ? nl : end) - p;

		if (n > 0 && p[n - 1] == '\r')
			n--;
		if (!memchr(p, '\0', n)) {
			p[n] = '\0';
			fn(p, n, arg);
		}
		p = nl ? nl + 1 : end;
	}
}

/*
 *	Settings
 */

void settings_defaults(struct app_settings *s)
{
	memset(s, 0, sizeof(*s));
	s->theme = THEME_DARK;
	s->last_action = ACT_CHECK;

	s->check.keep_files = true;
	s->check.time_ops = true;
	s->check.verbose = true;
	s->check.max_read_rate = NUM_EMPTY;
	s->check.max_write_rate = NUM_EMPTY;

	s->fill.write = true;
	s->fill.read = true;
	s->fill.delete_files = true;
	s->fill.first_file = NUM_EMPTY;
	s->fill.last_file = NUM_EMPTY;
	s->fill.max_write_rate = NUM_EMPTY;
	s->fill.max_read_rate = NUM_EMPTY;

	s->speed.size = 1ULL << 30;
	s->speed.block = 1U << 20;
	s->speed.random_time = NUM_EMPTY;
	s->speed.delete_file = true;

	s->fix.table = TABLE_CURRENT;
	s->fix.first_sec = NUM_EMPTY;
	s->fix.last_sec = NUM_EMPTY;
	s->fix.format = true;
	s->fix.quick = true;
	snprintf(s->fix.label, sizeof(s->fix.label), "FLASH");

	s->brew.first_block = NUM_EMPTY;
	s->brew.last_block = NUM_EMPTY;
	s->brew.write = true;
	s->brew.read = true;
	s->brew.fix_cmd = true;
	s->brew.reset = RESET_REPLUG;
	s->brew.max_read_rate = NUM_EMPTY;
	s->brew.max_write_rate = NUM_EMPTY;
}

/* How a setting is kept. Integers of any width are signed, except U64;
 * POW2 is a power of two within the range.
 */
enum kind { K_BOOL, K_INT, K_U64, K_POW2, K_STR };

struct field {
	const char	*key;
	enum kind	kind;
	size_t		off, size;
	int64_t		min, max;
};

#define MEMBER_SIZE(m)	sizeof(((struct app_settings *)0)->m)
#define F(kind, m, min, max)						\
	{#m, kind, offsetof(struct app_settings, m), MEMBER_SIZE(m), min, max}
#define B(m)		F(K_BOOL, m, 0, 1)
#define NUM(m)		F(K_INT, m, NUM_EMPTY, INT64_MAX)
#define STR(m)		F(K_STR, m, 0, 0)

static const struct field fields[] = {
	F(K_INT, theme, 0, THEME_COUNT - 1),
	F(K_INT, window.x, INT_MIN, INT_MAX),
	F(K_INT, window.y, INT_MIN, INT_MAX),
	F(K_INT, window.w, 0, 100000),
	F(K_INT, window.h, 0, 100000),
	B(window.maximized),
	B(show_all),
	B(graph),
	F(K_INT, last_action, 0, ACT_COUNT - 1),

	B(check.keep_files),
	B(check.min_memory),
	B(check.time_ops),
	B(check.verbose),
	NUM(check.max_read_rate),
	NUM(check.max_write_rate),

	B(fill.write),
	B(fill.read),
	B(fill.delete_files),
	STR(fill.folder),
	NUM(fill.first_file),
	NUM(fill.last_file),
	NUM(fill.max_write_rate),
	NUM(fill.max_read_rate),

	STR(speed.folder),
	F(K_U64, speed.size, 0, 256LL << 30),
	F(K_POW2, speed.block, 4096, 64 << 20),
	F(K_INT, speed.random_time, NUM_EMPTY, 86400),
	B(speed.queue32),
	B(speed.delete_file),

	F(K_INT, fix.table, 0, TABLE_COUNT - 1),
	STR(fix.fs),
	B(fix.bootable),
	NUM(fix.first_sec),
	NUM(fix.last_sec),
	B(fix.format),
	B(fix.quick),
	STR(fix.label),

	NUM(brew.first_block),
	NUM(brew.last_block),
	B(brew.write),
	B(brew.read),
	B(brew.fix_cmd),
	F(K_INT, brew.reset, 0, RESET_COUNT - 1),
	NUM(brew.max_read_rate),
	NUM(brew.max_write_rate),
};

static int64_t get_int(const void *p, size_t size)
{
	switch (size) {
	case 1:
		return *(const bool *)p;
	case 4:
		return *(const int32_t *)p;
	default:
		return *(const int64_t *)p;
	}
}

static void set_int(void *p, size_t size, int64_t v)
{
	switch (size) {
	case 1:
		*(bool *)p = v;
		break;
	case 4:
		*(int32_t *)p = (int32_t)v;
		break;
	default:
		*(int64_t *)p = v;
		break;
	}
}

static void load_field(const struct field *f, void *p, const char *value)
{
	char *end;

	if (f->kind == K_STR) {
		if (strlen(value) < f->size) {
			memset(p, 0, f->size);
			memcpy(p, value, strlen(value));
		}
		return;
	}

	errno = 0;
	if (f->kind == K_U64) {
		unsigned long long u;

		if (*value < '0' || *value > '9')
			return;
		u = strtoull(value, &end, 10);
		if (errno || *end || u > (unsigned long long)f->max)
			return;
		*(uint64_t *)p = u;
	} else {
		long long v = strtoll(value, &end, 10);

		if (errno || end == value || *end || v < f->min || v > f->max)
			return;
		if (f->kind == K_POW2 && (v & (v - 1)))
			return;
		set_int(p, f->size, v);
	}
}

static void load_line(char *line, size_t len, void *arg)
{
	char *eq = memchr(line, '=', len);
	size_t i;

	if (!eq || line[0] == '#')
		return;
	*eq = '\0';
	for (i = 0; i < sizeof(fields) / sizeof(fields[0]); i++)
		if (!strcmp(line, fields[i].key))
			load_field(&fields[i], (char *)arg + fields[i].off,
				eq + 1);
}

bool store_load_settings(struct app_settings *s)
{
	size_t len;
	char *buf;

	settings_defaults(s);
	buf = read_file(SETTINGS_FILE, &len);
	if (!buf)
		return false;
	each_line(buf, len, load_line, s);
	free(buf);
	return true;
}

bool store_save_settings(const struct app_settings *s)
{
	wchar_t path[MAX_PATH], tmp[MAX_PATH];
	bool ok = true;
	size_t i;
	FILE *f;

	if (!store_path(SETTINGS_FILE, path) ||
			!store_path(SETTINGS_FILE L".tmp", tmp))
		return false;
	f = _wfopen(tmp, L"wb");
	if (!f)
		return false;

	fprintf(f, "# F3 for Windows: settings\n");
	for (i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
		const struct field *fd = &fields[i];
		const char *p = (const char *)s + fd->off;

		switch (fd->kind) {
		case K_STR:
			/* A line end would split the line. */
			fprintf(f, "%s=%.*s\n", fd->key,
				(int)strcspn(p, "\r\n"), p);
			break;
		case K_U64:
			fprintf(f, "%s=%" PRIu64 "\n", fd->key,
				*(const uint64_t *)p);
			break;
		default:
			fprintf(f, "%s=%" PRId64 "\n", fd->key,
				get_int(p, fd->size));
			break;
		}
	}

	if (fflush(f) || ferror(f))
		ok = false;
	if (fclose(f))
		ok = false;
	if (ok)
		ok = MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING |
			MOVEFILE_WRITE_THROUGH);
	if (!ok)
		DeleteFileW(tmp);
	return ok;
}

/*
 *	History
 */

/* Append @w as UTF-8 without its outer spaces, with characters that
 * would break a row replaced by '_'.
 */
static size_t append_clean(char *out, size_t pos, size_t n, const wchar_t *w)
{
	char buf[512];
	int len = WideCharToMultiByte(CP_UTF8, 0, w ? w : L"", -1, buf,
		sizeof(buf), NULL, NULL);
	char *p = buf, *end;

	if (len <= 0)
		buf[0] = '\0';
	while (*p == ' ')
		p++;
	end = p + strlen(p);
	while (end > p && end[-1] == ' ')
		end--;
	for (; p < end && pos + 1 < n; p++)
		out[pos++] = (unsigned char)*p < 0x20 || *p == '|' ? '_' : *p;
	out[pos] = '\0';
	return pos;
}

void store_drive_key(const wchar_t *serial, const wchar_t *model,
	uint64_t size, char *key, size_t n)
{
	size_t pos;

	if (n == 0)
		return;
	key[0] = '\0';
	pos = append_clean(key, 0, n, serial);
	if (pos + 1 < n)
		key[pos++] = '|';
	pos = append_clean(key, pos, n, model);
	snprintf(key + pos, n - pos, "|%" PRIu64, size);
}

bool store_add_history(const struct history_row *r)
{
	wchar_t path[MAX_PATH];
	char verdict[sizeof(r->verdict)];
	size_t i;
	bool ok;
	FILE *f;

	if (strpbrk(r->key, "\t\r\n") || !r->key[0])
		return false;
	for (i = 0; i < sizeof(verdict) - 1 && r->verdict[i]; i++)
		verdict[i] = (unsigned char)r->verdict[i] < 0x20
			? '_' : r->verdict[i];
	verdict[i] = '\0';

	if (!store_path(HISTORY_FILE, path))
		return false;
	f = _wfopen(path, L"ab");
	if (!f)
		return false;
	ok = fprintf(f, "%s\t%" PRId64 "\t%s\t%s\t%" PRIu64 "\t%" PRIu64
		"\t%" PRId64 "\n", r->key, r->when, action_id(r->action),
		verdict, r->usable, r->announced, r->took_s) > 0;
	if (fclose(f))
		ok = false;
	return ok;
}

struct found {
	const char		*key;
	struct history_row	*rows;
	size_t			n, cap;
};

/* Six fields, or seven with how long the run took. */
static bool parse_row(char *line, struct history_row *r)
{
	char *field[7], *end;
	int a, n;

	for (n = 0; n < 7 && line; n++) {
		field[n] = line;
		line = strchr(line, '\t');
		if (line)
			*line++ = '\0';
	}
	if (n < 6 || line)
		return false;
	if (strlen(field[0]) >= sizeof(r->key) ||
			strlen(field[3]) >= sizeof(r->verdict))
		return false;

	memset(r, 0, sizeof(*r));
	strcpy(r->key, field[0]);
	strcpy(r->verdict, field[3]);
	errno = 0;
	r->when = strtoll(field[1], &end, 10);
	if (errno || *end)
		return false;
	for (a = 0; a < ACT_COUNT && strcmp(field[2], action_id(a)); a++)
		;
	if (a == ACT_COUNT)
		return false;
	r->action = a;
	r->usable = strtoull(field[4], &end, 10);
	if (errno || *end)
		return false;
	r->announced = strtoull(field[5], &end, 10);
	if (errno || *end)
		return false;
	if (n == 7) {
		r->took_s = strtoll(field[6], &end, 10);
		if (errno || *end)
			return false;
	}
	return true;
}

static void find_line(char *line, size_t len, void *arg)
{
	struct found *found = arg;
	struct history_row r;

	(void)len;
	if (!parse_row(line, &r) || strcmp(r.key, found->key))
		return;
	if (found->n == found->cap) {
		size_t cap = found->cap ? 2 * found->cap : 16;
		struct history_row *rows =
			realloc(found->rows, cap * sizeof(*rows));

		if (!rows)
			return;
		found->rows = rows;
		found->cap = cap;
	}
	found->rows[found->n++] = r;
}

size_t store_history_for(const char *key, struct history_row *out,
	size_t max)
{
	struct found found = {key, NULL, 0, 0};
	size_t len, i, n = 0;
	char *buf = read_file(HISTORY_FILE, &len);

	if (!buf)
		return 0;
	each_line(buf, len, find_line, &found);
	free(buf);

	/* Newest first; of rows with the same time, the later one. */
	while (n < max && found.n > 0) {
		size_t best = found.n - 1;

		for (i = found.n - 1; i-- > 0;)
			if (found.rows[i].when > found.rows[best].when)
				best = i;
		out[n++] = found.rows[best];
		memmove(&found.rows[best], &found.rows[best + 1],
			(found.n - best - 1) * sizeof(found.rows[0]));
		found.n--;
	}
	free(found.rows);
	return n;
}
