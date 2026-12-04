#ifndef HEADER_GUI_LOGCOLOR_H
#define HEADER_GUI_LOGCOLOR_H

/* The output log's colours (A§Output), by pattern: run headers, "##"
 * steps, version lines, warnings, good and bad news, labels and
 * percentages. No window.
 */

#include <stdbool.h>
#include <stddef.h>

enum log_role {
	LR_PLAIN, LR_HEAD, LR_SECT, LR_DIM, LR_WARN, LR_GOOD, LR_BAD,
	LR_LABEL, LR_PCT, LR_COUNT
};

/* A run of a line's bytes in one colour. */
struct log_span {
	size_t		start, len;
	enum log_role	role;
	bool		bold;
};

/* Splits a UTF-8 line, without its line break, into spans that cover it
 * in order; at most max, the last one running to the end. Returns how
 * many, 0 for an empty line.
 */
size_t log_classify(const char *line, struct log_span *out, size_t max);

#endif	/* HEADER_GUI_LOGCOLOR_H */
