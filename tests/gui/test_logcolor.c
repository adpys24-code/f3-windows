/* The output log's colours (A§Output), by pattern. */

#include <stdio.h>
#include <string.h>

#include "../check.h"
#include "gui/logcolor.h"

#define SPANS	32

/* The span over byte at of line; its boldness in *bold. */
static enum log_role role_at(const char *line, size_t at, bool *bold)
{
	struct log_span s[SPANS];
	size_t n = log_classify(line, s, SPANS), i, end = 0;

	/* The spans cover the line, in order, with no gaps. */
	for (i = 0; i < n; i++) {
		CHECK(s[i].start == end && s[i].len > 0);
		end = s[i].start + s[i].len;
	}
	CHECK(end == strlen(line));
	for (i = 0; i < n; i++) {
		if (at >= s[i].start && at < s[i].start + s[i].len) {
			if (bold)
				*bold = s[i].bold;
			return s[i].role;
		}
	}
	return (enum log_role)-1;
}

static size_t at_of(const char *line, const char *what)
{
	const char *p = strstr(line, what);

	CHECK(p != NULL);
	return p ? (size_t)(p - line) : 0;
}

static void test_header(void)
{
	const char *h = "──── Check capacity · Disk 7 (K:) · 18:39 ────";
	bool bold = false;

	CHECK(role_at(h, at_of(h, "Check"), &bold) == LR_HEAD && bold);
	CHECK(role_at(h, at_of(h, "18:39"), NULL) == LR_HEAD);
	CHECK(role_at(h, 0, NULL) == LR_DIM);
	CHECK(role_at(h, strlen(h) - 1, NULL) == LR_DIM);
}

static void test_lines(void)
{
	const char *sect = "## Large-block write (1 MiB blocks)";
	const char *done = "Putting blocks back... Done";
	const char *usable = "\t         *Usable* size: 16.36 GB";
	const char *pct = "Writing: 45.20% done";
	bool bold = false;

	CHECK(role_at(sect, 0, &bold) == LR_SECT && bold);
	CHECK(role_at(sect, strlen(sect) - 1, NULL) == LR_SECT);
	CHECK(role_at("F3 Probe 9.0", 0, NULL) == LR_DIM);
	CHECK(role_at("Copyright (C) 2010 Digirati Internet LTDA.", 5,
		NULL) == LR_DIM);
	CHECK(role_at("WARNING: Probing normally takes from a few seconds", 0,
		NULL) == LR_WARN);
	CHECK(role_at("Stopped by user.", 3, NULL) == LR_WARN);
	CHECK(role_at("Good news: The device `K:' is the real thing", 0,
		&bold) == LR_GOOD && bold);
	CHECK(role_at("OK!", 0, NULL) == LR_GOOD);
	CHECK(role_at(done, at_of(done, "Done"), NULL) == LR_GOOD);
	CHECK(role_at(done, 0, NULL) == LR_PLAIN);
	CHECK(role_at("Bad news: The device `K:' is a counterfeit", 0,
		NULL) == LR_BAD);

	/* A label, then its value; the usable size in bold. */
	CHECK(role_at(usable, 3, NULL) == LR_LABEL);
	CHECK(role_at(usable, at_of(usable, "16.36"), &bold) == LR_PLAIN &&
		bold);

	CHECK(role_at("45.20%", 0, NULL) == LR_PCT);
	CHECK(role_at(pct, at_of(pct, "45.20%"), NULL) == LR_PCT);
	CHECK(role_at(pct, at_of(pct, "done"), NULL) == LR_GOOD);
	CHECK(role_at(pct, 0, NULL) == LR_LABEL);
	CHECK(role_at("Creating file 1.h2w ... ", 0, NULL) == LR_PLAIN);
	/* "K:" ends no label. */
	CHECK(role_at("Drive K: is busy", 0, NULL) == LR_PLAIN);
	/* Nor "undone" a Done. */
	CHECK(role_at("undone", 2, NULL) == LR_PLAIN);
}

/* Too few spans: the line is still covered, the rest plain. */
static void test_short(void)
{
	struct log_span s[2];
	const char *line = "Writing: 1% 2% 3% done";
	size_t n = log_classify(line, s, 2);

	CHECK(n == 2 && s[1].start + s[1].len == strlen(line));
	CHECK(log_classify("", s, 2) == 0);
}

int main(void)
{
	printf("test_logcolor\n");
	test_header();
	test_lines();
	test_short();
	return check_report();
}
