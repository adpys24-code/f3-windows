#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "libspeed.h"
#include "libmr.h"

#define FIRST_MS	10000
#define SUSTAINED_MS	30000
#define SHORT_STEP_MS	40000
#define PAUSE_MS	5000
#define PAUSE_DIVISOR	50
#define READING_MS	1000

static uint64_t rate(uint64_t bytes, uint64_t ms)
{
	return ms ? bytes * 1000 / ms : 0;
}

static uint64_t sample_rate(const struct speed_sample *s)
{
	return rate(s->bytes, s->t1_ms - s->t0_ms);
}

static int cmp_u64(const void *a, const void *b)
{
	uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;

	return x < y ? -1 : x > y;
}

void speed_summarize(const struct speed_sample *s, size_t n,
	struct speed_summary *out)
{
	uint64_t first_t0, last_t1, total = 0, bytes, t1;
	uint64_t *rates;
	size_t i;

	memset(out, 0, sizeof(*out));
	if (n == 0) {
		out->short_step = true;
		return;
	}

	first_t0 = s[0].t0_ms;
	last_t1 = s[n - 1].t1_ms;
	for (i = 0; i < n; i++)
		total += s[i].bytes;
	out->avg = rate(total, last_t1 - first_t0);

	rates = malloc(n * sizeof(*rates));
	if (rates) {
		for (i = 0; i < n; i++)
			rates[i] = sample_rate(&s[i]);
		qsort(rates, n, sizeof(*rates), cmp_u64);
		out->lowest = rates[0];
		out->median = rates[(n - 1) / 2];
		free(rates);
	}

	out->short_step = last_t1 - first_t0 < SHORT_STEP_MS;
	if (out->short_step)
		return;

	/* First 10 s. */
	bytes = 0;
	t1 = s[0].t1_ms;
	for (i = 0; i < n && s[i].t1_ms <= first_t0 + FIRST_MS; i++) {
		bytes += s[i].bytes;
		t1 = s[i].t1_ms;
	}
	if (i == 0)
		bytes = s[0].bytes;
	out->first10 = rate(bytes, t1 - first_t0);

	/* Sustained: the last 30 s. */
	bytes = 0;
	i = n;
	while (i > 0 && s[i - 1].t0_ms >= last_t1 - SUSTAINED_MS) {
		i--;
		bytes += s[i].bytes;
	}
	if (i == n) {
		i = n - 1;
		bytes = s[i].bytes;
	}
	out->sustained = rate(bytes, last_t1 - s[i].t0_ms);
}

size_t speed_pauses(const struct speed_sample *s, size_t n, uint64_t median,
	struct speed_pause *out, size_t max)
{
	const uint64_t threshold = median / PAUSE_DIVISOR;
	size_t i = 0, found = 0;

	while (i < n && found < max) {
		size_t j;

		if (sample_rate(&s[i]) >= threshold) {
			i++;
			continue;
		}
		j = i;
		while (j + 1 < n && sample_rate(&s[j + 1]) < threshold)
			j++;
		if (s[j].t1_ms - s[i].t0_ms >= PAUSE_MS) {
			out[found].t0_ms = s[i].t0_ms;
			out[found].t1_ms = s[j].t1_ms;
			found++;
		}
		i = j + 1;
	}
	return found;
}

void sampler_init(struct sampler *sp, const char *dir)
{
	memset(sp, 0, sizeof(*sp));
	sp->dir = dir;
}

void sampler_keep(struct sampler *sp)
{
	sp->keep = true;
}

static void emit(struct sampler *sp, uint64_t t0, uint64_t t1,
	uint64_t bytes)
{
	mr_event("sample", "dir=%s t0=%" PRIu64 " t1=%" PRIu64
		" bytes=%" PRIu64, sp->dir, t0, t1, bytes);
	if (!sp->keep)
		return;
	if (sp->n_kept == sp->cap_kept) {
		size_t cap = sp->cap_kept ? 2 * sp->cap_kept : 64;
		struct speed_sample *kept =
			realloc(sp->kept, cap * sizeof(*kept));

		/* Without memory, the summary misses readings. */
		if (!kept)
			return;
		sp->kept = kept;
		sp->cap_kept = cap;
	}
	sp->kept[sp->n_kept].t0_ms = t0;
	sp->kept[sp->n_kept].t1_ms = t1;
	sp->kept[sp->n_kept].bytes = bytes;
	sp->n_kept++;
}

void sampler_flush(struct sampler *sp)
{
	if (!sp->open)
		return;
	emit(sp, sp->t0_ms, sp->t1_ms, sp->bytes);
	sp->open = false;
	sp->bytes = 0;
}

void sampler_free(struct sampler *sp)
{
	free(sp->kept);
	sp->kept = NULL;
	sp->n_kept = sp->cap_kept = 0;
}

void sampler_add(struct sampler *sp, uint64_t t0_ms, uint64_t t1_ms,
	uint64_t bytes)
{
	if (t1_ms - t0_ms >= READING_MS) {
		sampler_flush(sp);
		emit(sp, t0_ms, t1_ms, bytes);
		return;
	}
	if (!sp->open) {
		sp->open = true;
		sp->t0_ms = t0_ms;
		sp->bytes = 0;
	}
	sp->t1_ms = t1_ms;
	sp->bytes += bytes;
	if (sp->t1_ms - sp->t0_ms >= READING_MS)
		sampler_flush(sp);
}

uint64_t speed_size_all(uint64_t free_bytes, uint32_t block)
{
	return block ? free_bytes / block * block : 0;
}

uint64_t speed_size_cap(uint64_t size, uint64_t max_file, uint32_t block)
{
	if (!max_file || size <= max_file)
		return size;
	return speed_size_all(max_file, block);
}

/* @v with three significant figures, but at most three decimals. */
static int decimals_for(double v)
{
	if (v >= 99.95)
		return 0;
	if (v >= 9.995)
		return 1;
	if (v >= 0.9995)
		return 2;
	return 3;
}

void speed_fmt_mbps(uint64_t bytes_per_s, char *buf, size_t n)
{
	double mb = bytes_per_s / 1e6;

	snprintf(buf, n, "%.*f MB/s", decimals_for(mb), mb);
}

void speed_fmt_iops(uint64_t ops, uint64_t ms, char *buf, size_t n)
{
	double iops = ms ? ops * 1000.0 / ms : 0;

	snprintf(buf, n, "%.*f IOPS", iops >= 99.95 ? 0 : 1, iops);
}

void speed_fmt_time_us(uint64_t us, char *buf, size_t n)
{
	double ms = us / 1000.0;

	if (ms < 999.5)
		snprintf(buf, n, "%.*f ms", decimals_for(ms), ms);
	else
		snprintf(buf, n, "%.*f s", decimals_for(ms / 1000),
			ms / 1000);
}
