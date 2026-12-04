#ifndef HEADER_GUI_UNITS_H
#define HEADER_GUI_UNITS_H

/* Numbers as the app shows them (A§Units). */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

/* Decimal GB with two decimals, as on the packaging, and TB from 1000 GB:
 * "16.36 GB", or with with_binary "16.36 GB (15.23 GiB)".
 */
void units_size(uint64_t bytes, bool with_binary, wchar_t *buf, size_t n);

#endif	/* HEADER_GUI_UNITS_H */
