#ifndef HEADER_TESTS_GUI_WCHECK_H
#define HEADER_TESTS_GUI_WCHECK_H

/* CHECK_STR for wide strings; include after ../check.h. */

#include <stdlib.h>
#include <wchar.h>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

/* UTF-8 of s for the failure message; NULL is "(null)". */
static inline const char *wcheck_utf8(const wchar_t *s, char *buf, int n)
{
	if (!s)
		return "(null)";
	if (!WideCharToMultiByte(CP_UTF8, 0, s, -1, buf, n, NULL, NULL))
		return "(too long)";
	return buf;
}

#define CHECK_WSTR(a, b) do {						\
	const wchar_t *check_a_ = (a), *check_b_ = (b);			\
	char check_ua_[512], check_ub_[512];				\
	check_total++;							\
	if (!check_a_ || !check_b_ || wcscmp(check_a_, check_b_)) {	\
		check_fail_at(__FILE__, __LINE__, #a " == " #b);	\
		fprintf(stderr, "    \"%s\" != \"%s\"\n",		\
			wcheck_utf8(check_a_, check_ua_, 512),		\
			wcheck_utf8(check_b_, check_ub_, 512));		\
	}								\
} while (0)

#endif	/* HEADER_TESTS_GUI_WCHECK_H */
