/* Numbers as the app shows them (A§Units). */

#include <stdio.h>

#include "units.h"

#define GB	1000000000ull
#define TB	1000000000000ull

/* x / unit in hundredths, rounded half up, without overflow. */
static uint64_t hundredths(uint64_t x, uint64_t unit)
{
	uint64_t step = unit / 100;

	return x / step + (x % step >= step / 2);
}

static uint64_t binary_hundredths(uint64_t x, unsigned int shift)
{
	uint64_t unit = 1ull << shift;
	uint64_t whole = x >> shift, rest = x & (unit - 1);

	/* rest * 100 < 2^47 for the shifts used here. */
	return whole * 100 + (rest * 100 + unit / 2) / unit;
}

void units_size(uint64_t bytes, bool with_binary, wchar_t *buf, size_t n)
{
	uint64_t dec = hundredths(bytes, GB), bin;
	const wchar_t *unit = L"GB", *bin_unit = L"GiB";

	if (n == 0)
		return;
	if (dec >= 100000) {
		dec = hundredths(bytes, TB);
		bin = binary_hundredths(bytes, 40);
		unit = L"TB";
		bin_unit = L"TiB";
	} else {
		bin = binary_hundredths(bytes, 30);
	}

	if (with_binary)
		swprintf(buf, n, L"%llu.%02u %ls (%llu.%02u %ls)",
			(unsigned long long)(dec / 100),
			(unsigned int)(dec % 100), unit,
			(unsigned long long)(bin / 100),
			(unsigned int)(bin % 100), bin_unit);
	else
		swprintf(buf, n, L"%llu.%02u %ls",
			(unsigned long long)(dec / 100),
			(unsigned int)(dec % 100), unit);
	buf[n - 1] = L'\0';
}
