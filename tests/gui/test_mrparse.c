/* The @f3 lines and the pipe's line splitter. */

#include <stdio.h>
#include <string.h>

#include "../check.h"
#include "gui/mrparse.h"

struct got {
	int	n;
	char	lines[8][256];
	size_t	lens[8];
};

static void collect(void *ctx, const char *s)
{
	struct got *g = ctx;

	if (g->n < 8) {
		snprintf(g->lines[g->n], sizeof(g->lines[0]), "%s", s);
		g->lens[g->n] = strlen(s);
	}
	g->n++;
}

static void test_parse(void)
{
	struct ev_line l;
	uint64_t v;

	CHECK(ev_parse("@f3 progress done=5 total=10", &l));
	CHECK_STR(l.event, "progress");
	CHECK(l.n == 2);
	CHECK(ev_get_u64(&l, "done", &v) && v == 5);
	CHECK(ev_get_u64(&l, "total", &v) && v == 10);
	CHECK_STR(ev_get(&l, "total"), "10");
	CHECK(ev_get(&l, "rate") == NULL);
	CHECK(!ev_get_u64(&l, "rate", &v));

	CHECK(!ev_parse("Validating file 2.h2w ...", &l));
	CHECK(!ev_parse("", &l));
	CHECK(!ev_parse("@f3", &l));
	CHECK(!ev_parse("@f3 ", &l));
	CHECK(!ev_parse("@f3x progress", &l));
	CHECK(!ev_parse(" @f3 progress", &l));

	CHECK(ev_parse("@f3 end code=130", &l));
	CHECK_STR(l.event, "end");
	CHECK(ev_get_u64(&l, "code", &v) && v == 130);
	CHECK(ev_parse("@f3 result step=all mismatch=0", &l));
	CHECK_STR(ev_get(&l, "step"), "all");
	CHECK(ev_get_u64(&l, "mismatch", &v) && v == 0);
	CHECK(ev_parse("@f3 stopped", &l));
	CHECK_STR(l.event, "stopped");
	CHECK(l.n == 0);

	/* Only whole numbers are numbers. */
	CHECK(ev_parse("@f3 x a=12a b= c=-1 d=99999999999999999999 e=18446744073709551615",
		&l));
	CHECK(!ev_get_u64(&l, "a", &v));
	CHECK(!ev_get_u64(&l, "b", &v));
	CHECK_STR(ev_get(&l, "b"), "");
	CHECK(!ev_get_u64(&l, "c", &v));
	CHECK(!ev_get_u64(&l, "d", &v));
	CHECK(ev_get_u64(&l, "e", &v) && v == UINT64_MAX);
	/* Spaces between pairs don't matter; a word without = is no pair. */
	CHECK(ev_parse("@f3 step  id=write   index=1 junk count=3", &l));
	CHECK(l.n == 3);
	CHECK_STR(ev_get(&l, "id"), "write");
	CHECK_STR(ev_get(&l, "count"), "3");
}

/* Long events, keys and values are cut, never overrun; pairs past 24 are
 * dropped.
 */
static void test_limits(void)
{
	char line[2048];
	struct ev_line l;
	size_t len;
	int i;

	len = (size_t)snprintf(line, sizeof(line),
		"@f3 averyveryverylongevent k%s=%s",
		"eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee",
		"vvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvvv");
	for (i = 0; i < 30; i++)
		len += (size_t)snprintf(line + len, sizeof(line) - len,
			" p%d=%d", i, i);
	CHECK(ev_parse(line, &l));
	CHECK(strlen(l.event) == sizeof(l.event) - 1);
	CHECK(!strncmp(l.event, "averyveryve", sizeof(l.event) - 1));
	CHECK(l.n == 24);
	CHECK(strlen(l.kv[0].key) == sizeof(l.kv[0].key) - 1);
	CHECK(strlen(l.kv[0].val) == sizeof(l.kv[0].val) - 1);
	CHECK_STR(ev_get(&l, "p22"), "22");
	CHECK(ev_get(&l, "p23") == NULL);
}

static void test_splitter(void)
{
	static struct splitter sp;
	static char big[20 * 1024 + 1];
	struct got g;

	memset(&g, 0, sizeof(g));
	splitter_feed(&sp, "@f3 progress do", 15, collect, &g);
	CHECK(g.n == 0);
	splitter_feed(&sp, "ne=5\nplain\r\n", 12, collect, &g);
	CHECK(g.n == 2);
	CHECK_STR(g.lines[0], "@f3 progress done=5");
	CHECK_STR(g.lines[1], "plain");

	/* A 20 KiB line arrives in three pieces, none of it lost. */
	memset(&g, 0, sizeof(g));
	memset(big, 'x', 20 * 1024);
	big[20 * 1024] = '\n';
	splitter_feed(&sp, big, sizeof(big), collect, &g);
	CHECK(g.n == 3);
	CHECK(g.lens[0] + g.lens[1] + g.lens[2] == 20 * 1024);

	/* CRLF split between two reads. */
	memset(&g, 0, sizeof(g));
	splitter_feed(&sp, "x\r", 2, collect, &g);
	splitter_feed(&sp, "\n", 1, collect, &g);
	CHECK(g.n == 1);
	CHECK_STR(g.lines[0], "x");

	/* Empty lines count; a CR inside a line stays. */
	memset(&g, 0, sizeof(g));
	splitter_feed(&sp, "\n\r\na\rb\n", 7, collect, &g);
	CHECK(g.n == 3);
	CHECK_STR(g.lines[0], "");
	CHECK_STR(g.lines[1], "");
	CHECK_STR(g.lines[2], "a\rb");

	/* What's left at the end comes out with splitter_flush(), once. */
	memset(&g, 0, sizeof(g));
	splitter_feed(&sp, "tail", 4, collect, &g);
	CHECK(g.n == 0);
	splitter_flush(&sp, collect, &g);
	CHECK(g.n == 1);
	CHECK_STR(g.lines[0], "tail");
	splitter_flush(&sp, collect, &g);
	CHECK(g.n == 1);
}

int main(void)
{
	printf("test_mrparse\n");
	test_parse();
	test_limits();
	test_splitter();
	return check_report();
}
