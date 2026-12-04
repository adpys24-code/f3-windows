/* The tools' "@f3 <event> key=value ..." lines, and the lines of a pipe. */

#include <string.h>

#include "mrparse.h"

#define PREFIX		"@f3 "
#define PREFIX_LEN	4

/* Copies the n bytes at s into dst, cut to fit. */
static void copy_cut(char *dst, size_t size, const char *s, size_t n)
{
	if (n >= size)
		n = size - 1;
	memcpy(dst, s, n);
	dst[n] = '\0';
}

bool ev_parse(const char *line, struct ev_line *out)
{
	const char *p, *word, *eq;
	size_t len;

	if (strncmp(line, PREFIX, PREFIX_LEN))
		return false;
	p = line + PREFIX_LEN;
	len = strcspn(p, " ");
	if (!len)
		return false;
	memset(out, 0, sizeof(*out));
	copy_cut(out->event, sizeof(out->event), p, len);
	p += len;

	for (;;) {
		p += strspn(p, " ");
		if (!*p)
			break;
		word = p;
		len = strcspn(p, " ");
		p += len;
		eq = memchr(word, '=', len);
		if (!eq || eq == word ||
				out->n >= (int)(sizeof(out->kv) /
				sizeof(out->kv[0])))
			continue;
		copy_cut(out->kv[out->n].key, sizeof(out->kv[0].key), word,
			(size_t)(eq - word));
		copy_cut(out->kv[out->n].val, sizeof(out->kv[0].val), eq + 1,
			len - (size_t)(eq - word) - 1);
		out->n++;
	}
	return true;
}

const char *ev_get(const struct ev_line *l, const char *key)
{
	int i;

	for (i = 0; i < l->n; i++)
		if (!strcmp(l->kv[i].key, key))
			return l->kv[i].val;
	return NULL;
}

bool ev_get_u64(const struct ev_line *l, const char *key, uint64_t *v)
{
	const char *s = ev_get(l, key);
	uint64_t n = 0;

	if (!s || !*s)
		return false;
	for (; *s; s++) {
		unsigned int d = (unsigned int)(*s - '0');

		if (*s < '0' || *s > '9' || n > (UINT64_MAX - d) / 10)
			return false;
		n = n * 10 + d;
	}
	*v = n;
	return true;
}

/* Hands the buffer on as a line, without its CR, and empties it. */
static void emit(struct splitter *sp, bool strip_cr,
	void (*line)(void *ctx, const char *s), void *ctx)
{
	if (strip_cr && sp->len && sp->buf[sp->len - 1] == '\r')
		sp->len--;
	sp->buf[sp->len] = '\0';
	line(ctx, sp->buf);
	sp->len = 0;
}

void splitter_feed(struct splitter *sp, const char *data, size_t n,
	void (*line)(void *ctx, const char *s), void *ctx)
{
	size_t i;

	for (i = 0; i < n; i++) {
		if (data[i] == '\n') {
			emit(sp, true, line, ctx);
			continue;
		}
		sp->buf[sp->len++] = data[i];
		if (sp->len == sizeof(sp->buf) - 1)
			emit(sp, false, line, ctx);
	}
}

void splitter_flush(struct splitter *sp,
	void (*line)(void *ctx, const char *s), void *ctx)
{
	if (sp->len)
		emit(sp, true, line, ctx);
}
