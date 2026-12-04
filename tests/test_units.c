#include <math.h>
#include <stdbool.h>
#include <stdint.h>

#include "libutils.h"
#include "check.h"

int main(void)
{
	double v;

	v = 16357785600.0;
	CHECK_STR(adjust_unit(&v), "GiB");
	CHECK(fabs(v - 15.234) < 0.001);

	v = 1024;
	CHECK_STR(adjust_unit(&v), "KiB");
	CHECK(v == 1.0);

	v = 512;
	CHECK_STR(adjust_unit(&v), "Bytes");

	v = 1;
	CHECK_STR(adjust_unit(&v), "Byte");

	v = 3.0 * (1ULL << 40);
	CHECK_STR(adjust_unit(&v), "TiB");

	return check_report();
}
