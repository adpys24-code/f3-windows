#ifndef HEADER_TESTS_CHECK_H
#define HEADER_TESTS_CHECK_H

/* Minimal checks for the unit tests run by `make check'. */

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Each tool defines this for argp; the tests link the same libraries. */
const char *argp_program_version = "F3 tests";

static int check_total;
static int check_failed;

static inline void check_fail_at(const char *file, int line, const char *what)
{
	check_failed++;
	fprintf(stderr, "%s:%d: FAILED: %s\n", file, line, what);
}

#define CHECK(cond) do {						\
	check_total++;							\
	if (!(cond))							\
		check_fail_at(__FILE__, __LINE__, #cond);		\
} while (0)

#define CHECK_STR(a, b) do {						\
	const char *check_a_ = (a), *check_b_ = (b);			\
	check_total++;							\
	if (!check_a_ || !check_b_ || strcmp(check_a_, check_b_)) {	\
		check_fail_at(__FILE__, __LINE__, #a " == " #b);	\
		fprintf(stderr, "    \"%s\" != \"%s\"\n",		\
			check_a_ ? check_a_ : "(null)",			\
			check_b_ ? check_b_ : "(null)");		\
	}								\
} while (0)

#define CHECK_U64(a, b) do {						\
	uint64_t check_a_ = (a), check_b_ = (b);			\
	check_total++;							\
	if (check_a_ != check_b_) {					\
		check_fail_at(__FILE__, __LINE__, #a " == " #b);	\
		fprintf(stderr, "    %" PRIu64 " != %" PRIu64 "\n",	\
			check_a_, check_b_);				\
	}								\
} while (0)

/* Print a summary; return the exit status for main(). */
static inline int check_report(void)
{
	printf("  %d checks, %d failed\n", check_total, check_failed);
	return check_failed ? 1 : 0;
}

#endif	/* HEADER_TESTS_CHECK_H */
