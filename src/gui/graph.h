#ifndef HEADER_GUI_GRAPH_H
#define HEADER_GUI_GRAPH_H

/* The speed graph (A§Speed graph): MB/s over time for writes and reads,
 * from 0, with no smoothing.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <windows.h>

#include "libspeed.h"

/* Its height at 96 dpi. */
#define GRAPH_H		174

/* Spreads the readings over width pixel columns for the time from t0_ms
 * to t1_ms, each by the middle of its time: has[c] when column c has
 * one, and then the lowest and highest rate of its readings, in bytes/s.
 * Readings outside that time are left out.
 */
void graph_columns(const struct speed_sample *s, size_t n, uint64_t t0_ms,
	uint64_t t1_ms, int width, uint64_t *mins, uint64_t *maxs, bool *has);

/* Draws the graph in r: w and rd are the write and read readings, on one
 * clock. While live, the latest reading is marked. hover is where the
 * mouse is, or x < 0.
 */
void graph_paint(HDC dc, RECT r, int dpi, const struct speed_sample *w,
	size_t nw, const struct speed_sample *rd, size_t nr, bool live,
	POINT hover);

#endif	/* HEADER_GUI_GRAPH_H */
