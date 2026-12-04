/* The speed graph's pixel columns: with more readings than pixels, each
 * column keeps the lowest and highest of its readings; no smoothing.
 */

#include <stdio.h>
#include <string.h>

#include "../check.h"
#include "gui/graph.h"

#define COLS	100

/* Reading i: 10 ms from 10 i, rates that rise and fall. */
static void dense(struct speed_sample *s, size_t n)
{
	size_t i;

	for (i = 0; i < n; i++) {
		s[i].t0_ms = i * 10;
		s[i].t1_ms = i * 10 + 10;
		/* (i * 37) % 101 + 1 bytes in 10 ms. */
		s[i].bytes = (i * 37) % 101 + 1;
	}
}

static uint64_t rate(const struct speed_sample *s)
{
	return s->bytes * 1000 / (s->t1_ms - s->t0_ms);
}

static void test_dense(void)
{
	static struct speed_sample s[1000];
	uint64_t mins[COLS], maxs[COLS], lo, hi;
	bool has[COLS], all = true, same = true;
	size_t c, i;

	dense(s, 1000);
	graph_columns(s, 1000, 0, 10000, COLS, mins, maxs, has);
	for (c = 0; c < COLS; c++) {
		lo = UINT64_MAX;
		hi = 0;
		for (i = c * 10; i < c * 10 + 10; i++) {
			if (rate(&s[i]) < lo)
				lo = rate(&s[i]);
			if (rate(&s[i]) > hi)
				hi = rate(&s[i]);
		}
		if (!has[c])
			all = false;
		if (has[c] && (mins[c] != lo || maxs[c] != hi))
			same = false;
	}
	CHECK(all);
	CHECK(same);
}

static void test_sparse(void)
{
	struct speed_sample s[10];
	uint64_t mins[COLS], maxs[COLS];
	bool has[COLS];
	size_t i, n = 0;

	for (i = 0; i < 10; i++) {
		s[i].t0_ms = i * 1000;
		s[i].t1_ms = i * 1000 + 1000;
		s[i].bytes = 1000000 * (i + 1);
	}
	graph_columns(s, 10, 0, 10000, COLS, mins, maxs, has);
	for (i = 0; i < COLS; i++)
		if (has[i])
			n++;
	CHECK(n == 10);
	/* Reading i falls in the column of its middle. */
	CHECK(has[5] && mins[5] == 1000000 && maxs[5] == 1000000);
	CHECK(has[95] && maxs[95] == 10000000);
	CHECK(!has[0] && !has[99]);
}

/* Readings outside the span, and none at all. */
static void test_edges(void)
{
	struct speed_sample s[2] = {
		{ 0, 1000, 1000 }, { 50000, 51000, 2000 },
	};
	uint64_t mins[COLS], maxs[COLS];
	bool has[COLS];
	size_t i, n = 0;

	graph_columns(s, 2, 0, 10000, COLS, mins, maxs, has);
	for (i = 0; i < COLS; i++)
		if (has[i])
			n++;
	CHECK(n == 1 && has[5]);

	graph_columns(s, 0, 0, 10000, COLS, mins, maxs, has);
	n = 0;
	for (i = 0; i < COLS; i++)
		if (has[i])
			n++;
	CHECK(n == 0);
}

int main(void)
{
	printf("test_graph\n");
	test_dense();
	test_sparse();
	test_edges();
	return check_report();
}
