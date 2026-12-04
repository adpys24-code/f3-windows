/* Where everything goes in the window. */

#include <stdlib.h>

#include "../check.h"
#include "gui/layout.h"

static struct layout_in in96(void)
{
	struct layout_in in;

	memset(&in, 0, sizeof(in));
	in.dpi = 96;
	in.text_h = 15;
	in.label_w = 44;
	in.button_w = 84;
	in.show_all_w = 110;
	in.page_h = 400;
	in.out_title_w = 42;
	in.out_button_w[0] = 75;
	in.out_button_w[1] = 80;
	in.out_button_w[2] = 75;
	in.status_h = 25;
	in.disk_w = 70;
	in.mode_w = 22;
	in.mode_h = 18;
	return in;
}

static int width(RECT r)
{
	return r.right - r.left;
}

static int height(RECT r)
{
	return r.bottom - r.top;
}

static void test_top(void)
{
	struct layout_in in = in96();
	struct layout l;

	layout_compute(1000, 900, &in, &l);
	/* Two rows, 10 px in, 6 px apart. */
	CHECK(l.drive.top == 10 && height(l.drive) == 23);
	CHECK(l.action.top == 39 && height(l.action) == 23);
	CHECK(l.drive_label.left == 10 && l.action_label.left == 10);
	/* Labels sit in the middle of their row. */
	CHECK(l.drive_label.top == 14 && height(l.drive_label) == 15);
	CHECK(l.drive.left == 62 && l.action.left == 62);
	CHECK(l.refresh.left == l.drive.right + 8);
	CHECK(width(l.refresh) == 84 && width(l.start) == 84);
	CHECK(l.start.left == l.refresh.left && l.start.top == 39);
	CHECK(l.show_all.left == l.refresh.right + 8);
	CHECK(l.show_all.right == 990);
	CHECK(l.action.right == l.drive.right);
}

static void test_page(void)
{
	struct layout_in in = in96();
	struct layout l;

	layout_compute(1000, 900, &in, &l);
	CHECK(l.page.left == 10 && l.page.right == 990);
	CHECK(l.page.top == 70 && height(l.page) == 400);
	/* The 250 px column: 10 px padding, then its line. */
	CHECK(l.left.left == 21 && l.left.right == 250);
	CHECK(l.left.top == 71 && l.left.bottom == 470 - 1 - 10);
	CHECK(l.divider.left == 260 && width(l.divider) == 1);
	CHECK(l.divider.top == 71 && l.divider.bottom == 469);
	CHECK(l.right.left == 273 && l.right.right == 977);
	CHECK(l.right.top == 81 && l.right.bottom == 469 - 12);
}

static void test_output(void)
{
	struct layout_in in = in96();
	struct layout l, taller;

	layout_compute(1000, 900, &in, &l);
	CHECK(l.out_button[2].right == 990);
	CHECK(l.out_button[1].right == l.out_button[2].left - 6);
	CHECK(l.out_button[0].right == l.out_button[1].left - 6);
	CHECK(width(l.out_button[1]) == 80);
	CHECK(l.out_button[0].top == 478 && height(l.out_button[0]) == 23);
	CHECK(l.out_title.left == 10 && width(l.out_title) == 42);
	CHECK(l.out_line.left == 60 && l.out_line.right ==
		l.out_button[0].left - 8);
	CHECK(l.log.left == 10 && l.log.right == 990);
	CHECK(l.log.top == 478 + 23 + 5);
	CHECK(l.log.bottom == 900 - 25 - 8);

	CHECK(l.status.top == 875 && l.status.bottom == 900);
	CHECK(l.status.left == 0 && l.status.right == 1000);
	CHECK(l.mode.right == 994 && width(l.mode) == 22);
	CHECK(height(l.mode) == 18);
	CHECK(l.status_disk.right == l.mode.left - 6);
	CHECK(width(l.status_disk) == 70);
	CHECK(l.status_text.left == 10);
	CHECK(l.status_text.right <= l.status_disk.left);

	/* Extra height goes to Output. */
	layout_compute(1000, 1000, &in, &taller);
	CHECK(height(taller.page) == height(l.page));
	CHECK(height(taller.log) == height(l.log) + 100);
}

static void test_least(void)
{
	struct layout_in in = in96();
	struct layout l;

	layout_compute(1000, 900, &in, &l);
	CHECK(l.min_h == 70 + 400 + 8 + 23 + 5 + 264 + 8 + 25);
	CHECK(l.min_w == 10 + 1 + 250 + 400 + 1 + 10);
	/* On a screen too short for it, the log gives way, down to 60 px,
	 * and the status bar stays at the bottom.
	 */
	layout_compute(1000, l.min_h - 100, &in, &l);
	CHECK(height(l.log) == 164);
	CHECK(l.status.bottom == l.min_h - 100);
	layout_compute(1000, 500, &in, &l);
	CHECK(height(l.log) == 60);
	CHECK(l.status.top == l.log.bottom + 8);

	/* A wide top bar sets the least width. */
	in.label_w = 200;
	in.show_all_w = 300;
	layout_compute(1000, 900, &in, &l);
	CHECK(l.min_w == 10 + 200 + 8 + 300 + 8 + 84 + 8 + 300 + 10);
	/* Narrower than that, the dropdowns keep their least. */
	layout_compute(600, 900, &in, &l);
	CHECK(width(l.drive) == 300);
}

static void test_dpi(void)
{
	struct layout_in in = in96();
	struct layout l;

	in.dpi = 192;
	in.text_h = 30;
	in.label_w = 88;
	in.button_w = 168;
	in.page_h = 800;
	in.status_h = 50;
	layout_compute(2000, 1800, &in, &l);
	CHECK(l.drive.top == 20 && height(l.drive) == 46);
	CHECK(l.action.top == 78);
	CHECK(l.drive.left == 20 + 88 + 16);
	CHECK(l.page.top == 140 && l.page.left == 20);
	/* 2 px borders. */
	CHECK(l.left.left == 20 + 2 + 20);
	CHECK(l.divider.left == 20 + 2 + 500 - 2 && width(l.divider) == 2);
	CHECK(l.right.left == 20 + 2 + 500 + 24);
	CHECK(l.min_h == 140 + 800 + 16 + 46 + 10 + 528 + 16 + 50);
}

int main(void)
{
	printf("test_layout\n");
	test_top();
	test_page();
	test_output();
	test_least();
	test_dpi();
	return check_report();
}
