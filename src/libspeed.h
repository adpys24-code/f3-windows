#ifndef HEADER_LIBSPEED_H
#define HEADER_LIBSPEED_H

/* Speed readings, their summary, and how speeds are written.
 *
 * Rules:
 * - A sample's rate is bytes * 1000 / (t1 - t0), in bytes/s.
 * - avg: all bytes over last.t1 - first.t0.
 * - short_step: that span is under 40000 ms; then first10 and sustained
 *   are 0.
 * - first10: the samples ending by first.t0 + 10000, or the first sample
 *   if none do.
 * - sustained: the samples starting at or after last.t1 - 30000.
 * - lowest and median: the lowest and the median sample rate (the lower
 *   middle for an even count).
 * - A pause is a maximal run of consecutive samples, each below
 *   median / 50, spanning at least 5000 ms.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct speed_sample {
	uint64_t t0_ms, t1_ms, bytes;
};

struct speed_pause {
	uint64_t t0_ms, t1_ms;
};

/* All in bytes/s. */
struct speed_summary {
	uint64_t avg, first10, sustained, lowest, median;
	bool short_step;
};

void speed_summarize(const struct speed_sample *s, size_t n,
	struct speed_summary *out);

/* Store up to @max pauses in @out; returns how many were stored. */
size_t speed_pauses(const struct speed_sample *s, size_t n, uint64_t median,
	struct speed_pause *out, size_t max);

/* Turns timed requests into "sample" events of about one second each.
 * A request is added to the open reading, which is emitted once it spans
 * at least 1000 ms. A request of 1000 ms or more first flushes the open
 * reading and is then emitted alone.
 */
struct sampler {
	const char	*dir;
	uint64_t	t0_ms, t1_ms, bytes;
	bool		open;
	/* The readings emitted so far, after sampler_keep(). */
	bool			keep;
	struct speed_sample	*kept;
	size_t			n_kept, cap_kept;
};

void sampler_init(struct sampler *sp, const char *dir);
/* Also keep every reading in kept[0..n_kept). */
void sampler_keep(struct sampler *sp);
void sampler_add(struct sampler *sp, uint64_t t0_ms, uint64_t t1_ms,
	uint64_t bytes);
void sampler_flush(struct sampler *sp);
/* Free the kept readings. */
void sampler_free(struct sampler *sp);

/* @free_bytes rounded down to whole blocks; 0 when below one block. */
uint64_t speed_size_all(uint64_t free_bytes, uint32_t block);

/* @size, or at most @max_file rounded down to whole blocks when the file
 * system can't hold a file of @size. A @max_file of 0 means no limit.
 */
uint64_t speed_size_cap(uint64_t size, uint64_t max_file, uint32_t block);

/* Decimal MB/s: two decimals below 10 MB/s, one below 100, none above;
 * three decimals below 1 MB/s. For example, "5.28 MB/s".
 */
void speed_fmt_mbps(uint64_t bytes_per_s, char *buf, size_t n);

/* One decimal below 100 IOPS, none above. For example, "4.9 IOPS". */
void speed_fmt_iops(uint64_t ops, uint64_t ms, char *buf, size_t n);

/* Three significant figures, in ms below 1 s and in s above.
 * For example, "204 ms" or "1.21 s".
 */
void speed_fmt_time_us(uint64_t us, char *buf, size_t n);

#endif	/* HEADER_LIBSPEED_H */
