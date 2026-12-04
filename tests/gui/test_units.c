/* Numbers as the app shows them. */

#include <stdlib.h>
#include <wchar.h>

#include "../check.h"
#include "wcheck.h"
#include "gui/units.h"

static void size_is(uint64_t bytes, bool with_binary, const wchar_t *want)
{
	wchar_t buf[64];

	units_size(bytes, with_binary, buf, 64);
	CHECK_WSTR(buf, want);
}

static void test_size(void)
{
	size_is(16357785600ull, false, L"16.36 GB");
	size_is(16357785600ull, true, L"16.36 GB (15.23 GiB)");
	size_is(7600799744ull, false, L"7.60 GB");
	size_is(67108864000ull, false, L"67.11 GB");
	size_is(1073741824ull, false, L"1.07 GB");
	size_is(32010928128ull, false, L"32.01 GB");
	size_is(500107862016ull, false, L"500.11 GB");
	size_is(0, false, L"0.00 GB");
	size_is(0, true, L"0.00 GB (0.00 GiB)");
	size_is(4999999ull, false, L"0.00 GB");
	size_is(5000000ull, false, L"0.01 GB");

	/* TB from 1000 GB, as the rounding shows it. */
	size_is(999994999999ull, false, L"999.99 GB");
	size_is(999995000000ull, false, L"1.00 TB");
	size_is(2000398934016ull, false, L"2.00 TB");
	size_is(2000398934016ull, true, L"2.00 TB (1.82 TiB)");
	size_is(UINT64_MAX, false, L"18446744.07 TB");
}

static void test_size_short_buffer(void)
{
	wchar_t buf[8];

	wmemset(buf, L'#', 8);
	units_size(16357785600ull, true, buf, 6);
	CHECK(wcslen(buf) == 5);
	CHECK(buf[6] == L'#');

	units_size(16357785600ull, true, buf, 0);
	CHECK(buf[0] == L'1');
}

int main(void)
{
	printf("test_units\n");
	test_size();
	test_size_short_buffer();
	return check_report();
}
