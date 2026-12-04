#ifndef HEADER_WIN_ERR_H
#define HEADER_WIN_ERR_H

/* Windows doesn't have <err.h>.
 * These functions behave like their BSD counterparts.
 */

#include <stdio.h>	/* For __MINGW_PRINTF_FORMAT.	*/

#define F3_ERR_FORMAT(fmt_idx, arg_idx)	\
	__attribute__((format(__MINGW_PRINTF_FORMAT, fmt_idx, arg_idx)))

void err(int eval, const char *fmt, ...)
	__attribute__((noreturn)) F3_ERR_FORMAT(2, 3);
void errx(int eval, const char *fmt, ...)
	__attribute__((noreturn)) F3_ERR_FORMAT(2, 3);
void warn(const char *fmt, ...) F3_ERR_FORMAT(1, 2);
void warnx(const char *fmt, ...) F3_ERR_FORMAT(1, 2);

#endif	/* HEADER_WIN_ERR_H */
