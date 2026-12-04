#ifndef HEADER_GUI_MRPARSE_H
#define HEADER_GUI_MRPARSE_H

/* The tools' "@f3 <event> key=value ..." lines (doc/machine-readable.rst),
 * and the lines of a pipe.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct ev_kv {
	char	key[24];
	char	val[48];
};

/* Longer events, keys and values are cut; pairs past 24 are dropped. */
struct ev_line {
	char		event[12];
	int		n;
	struct ev_kv	kv[24];
};

/* False for a line of plain text. */
bool ev_parse(const char *line, struct ev_line *out);

/* The value of key, or NULL. */
const char *ev_get(const struct ev_line *l, const char *key);

/* The value of key as a whole number; false when it's missing or isn't
 * one.
 */
bool ev_get_u64(const struct ev_line *l, const char *key, uint64_t *v);

/* Cuts what a pipe gives into lines, ending in LF or CRLF. A line longer
 * than the buffer comes out in pieces of 8 KiB less one byte, never lost.
 * Start it zeroed.
 */
struct splitter {
	char	buf[8192];
	size_t	len;
};

void splitter_feed(struct splitter *sp, const char *data, size_t n,
	void (*line)(void *ctx, const char *s), void *ctx);

/* At the end of the pipe: the last line, if it had no LF. */
void splitter_flush(struct splitter *sp,
	void (*line)(void *ctx, const char *s), void *ctx);

#endif	/* HEADER_GUI_MRPARSE_H */
