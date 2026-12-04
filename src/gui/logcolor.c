/* The output log's colours (A§Output), by the mockup's patterns. */

#include <ctype.h>
#include <string.h>

#include "logcolor.h"

/* "─", in UTF-8. */
#define DASH		"\xe2\x94\x80"
#define DASH_LEN	3
/* A label is at most this many bytes before its colon. */
#define LABEL_MAX	29

struct out {
	struct log_span	*s;
	size_t		n, max;
};

/* A span, joined to the last when it looks the same. Once there's no
 * room, the last span runs on over the rest.
 */
static void add(struct out *o, size_t start, size_t len, enum log_role role,
	bool bold)
{
	struct log_span *last = o->n ? &o->s[o->n - 1] : NULL;

	if (!len)
		return;
	if (last && ((last->role == role && last->bold == bold) ||
			o->n == o->max)) {
		last->len = start + len - last->start;
		return;
	}
	if (o->n < o->max)
		o->s[o->n++] = (struct log_span){ start, len, role, bold };
}

static bool starts(const char *s, const char *prefix)
{
	return !strncmp(s, prefix, strlen(prefix));
}

/* Whether w is in the first n bytes of s. */
static bool has(const char *s, size_t n, const char *w)
{
	size_t len = strlen(w), i;

	for (i = 0; i + len <= n; i++)
		if (!strncmp(s + i, w, len))
			return true;
	return false;
}

static bool word(char c)
{
	return isalnum((unsigned char)c) || c == '_';
}

static bool space(char c)
{
	return c == ' ' || c == '\t' || c == '\v' || c == '\f' || c == '\r';
}

/* Words that mean something went well; "done" and "Done" whole. */
static size_t good_at(const char *s, size_t i, size_t from, size_t to)
{
	static const struct { const char *w; bool whole; } words[] = {
		{ "OK!", false }, { "done", true }, { "Done", true },
		{ "successfully fixed", false }, { "put back", false },
		{ "every block matched", false },
	};
	size_t k, len;

	for (k = 0; k < sizeof(words) / sizeof(words[0]); k++) {
		len = strlen(words[k].w);
		if (i + len > to || strncmp(s + i, words[k].w, len))
			continue;
		if (words[k].whole && ((i > from && word(s[i - 1])) ||
				(i + len < to && word(s[i + len]))))
			continue;
		return len;
	}
	return 0;
}

/* "45%" or "45.20%". */
static size_t pct_at(const char *s, size_t i, size_t to)
{
	size_t j = i;

	while (j < to && isdigit((unsigned char)s[j]))
		j++;
	if (j == i)
		return 0;
	if (j + 1 < to && s[j] == '.' && isdigit((unsigned char)s[j + 1])) {
		j++;
		while (j < to && isdigit((unsigned char)s[j]))
			j++;
	}
	return j < to && s[j] == '%' ? j + 1 - i : 0;
}

/* Bytes from..to in base, with good words green and percentages blue. */
static void words(struct out *o, const char *s, size_t from, size_t to,
	enum log_role base, bool bold)
{
	size_t i = from, plain = from, len;
	enum log_role role;

	while (i < to) {
		if ((len = good_at(s, i, from, to)))
			role = LR_GOOD;
		else if ((len = pct_at(s, i, to)))
			role = LR_PCT;
		else {
			i++;
			continue;
		}
		add(o, plain, i - plain, base, bold);
		add(o, i, len, role, bold);
		i += len;
		plain = i;
	}
	add(o, plain, to - plain, base, bold);
}

/* "──── Check capacity · Disk 7 (K:) · 18:39 ────": the dashes dimmed. */
static void header(struct out *o, const char *s, size_t len)
{
	size_t p = 0, q = len;

	while (starts(s + p, DASH))
		p += DASH_LEN;
	while (q >= p + DASH_LEN && !memcmp(s + q - DASH_LEN, DASH, DASH_LEN))
		q -= DASH_LEN;
	if (s[p] != ' ' || q == len || q <= p + 1 || s[q - 1] != ' ') {
		add(o, 0, len, LR_HEAD, true);
		return;
	}
	add(o, 0, p + 1, LR_DIM, false);
	add(o, p + 1, q - 1 - (p + 1), LR_HEAD, true);
	add(o, q - 1, len - (q - 1), LR_DIM, false);
}

/* "Usable size: 16.36 GB": where its value starts, after the colon; 0
 * for no label. A drive letter ("Drive K:") ends no label.
 */
static size_t label_end(const char *s, size_t len)
{
	size_t i = 0, first, colon;

	while (i < len && space(s[i]))
		i++;
	first = i;
	if (i >= len || s[i] == ':')
		return 0;
	colon = first + 1;
	while (colon < len && s[colon] != ':')
		colon++;
	if (colon >= len || colon - first > LABEL_MAX ||
			colon + 1 >= len || !space(s[colon + 1]))
		return 0;
	if (s[colon - 1] >= 'A' && s[colon - 1] <= 'Z' &&
			(colon - 1 == first || !word(s[colon - 2])))
		return 0;
	return colon + 1;
}

static bool line_is_dim(const char *s)
{
	size_t i = 3;

	if (starts(s, "Copyright") || starts(s, "This is free software"))
		return true;
	if (!starts(s, "F3 ") || !word(s[i]))
		return false;
	while (word(s[i]))
		i++;
	return s[i] == ' ' && isdigit((unsigned char)s[i + 1]);
}

static bool line_is_warning(const char *s)
{
	size_t i = 0;

	if (starts(s, "WARNING") || starts(s, "Stopped by user"))
		return true;
	while (space(s[i]))
		i++;
	return i > 0 && starts(s + i, "it can take");
}

static bool line_is_section(const char *s)
{
	size_t i = 0;

	while (s[i] == '#' && i < 3)
		i++;
	return i > 0 && s[i] == ' ';
}

size_t log_classify(const char *line, struct log_span *out, size_t max)
{
	struct out o = { out, 0, max };
	size_t len = strlen(line), v;

	if (!len || !max)
		return 0;
	if (starts(line, DASH DASH DASH DASH))
		header(&o, line, len);
	else if (line_is_section(line))
		add(&o, 0, len, LR_SECT, true);
	else if (line_is_dim(line))
		add(&o, 0, len, LR_DIM, false);
	else if (line_is_warning(line))
		words(&o, line, 0, len, LR_WARN, false);
	else if (starts(line, "Good news"))
		add(&o, 0, len, LR_GOOD, true);
	else if (starts(line, "Bad news"))
		add(&o, 0, len, LR_BAD, true);
	else if (starts(line, "Every overwritten"))
		add(&o, 0, len, LR_GOOD, false);
	else if ((v = label_end(line, len))) {
		add(&o, 0, v, LR_LABEL, false);
		words(&o, line, v, len, LR_PLAIN,
			has(line, v, "Usable"));
	} else {
		words(&o, line, 0, len, LR_PLAIN, false);
	}
	return o.n;
}
