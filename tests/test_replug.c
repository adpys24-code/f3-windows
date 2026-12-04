/* Waiting for a drive after a reset (src/win/replug.c), with made-up
 * drives: a replug, a size that changed, another drive alike plugged in,
 * a drive that never comes back, and Stop.
 */

#include <errno.h>
#include <stdint.h>
#include <stdio.h>

#include "check.h"
#include "libstop.h"
#include "win/replug.h"

/* What find() sees, one state a call; the last one stays. */
struct state {
	int		count;
	int		disk;
	uint64_t	size;
};

static const struct state *script;
static size_t steps, at;
static unsigned long slept_ms;
/* find() asks to stop on this call; 0 never. */
static size_t stop_on, calls;

static int find(void *ctx, int *pdisk_number, uint64_t *psize_byte)
{
	const struct state *s = &script[at < steps ? at : steps - 1];

	(void)ctx;
	if (++calls == stop_on)
		stop_request();
	if (at < steps)
		at++;
	*pdisk_number = s->disk;
	*psize_byte = s->size;
	return s->count;
}

static void nap(unsigned int ms)
{
	slept_ms += ms;
}

static const struct replug_ops ops = {find, nap, NULL};

static void play(const struct state *s, size_t n)
{
	script = s;
	steps = n;
	at = calls = 0;
	slept_ms = 0;
}

#define PLAY(s) play(s, sizeof(s) / sizeof(s[0]))
#define SIZE	16357785600ull

static void test_manual(void)
{
	/* There, gone, back as disk 9. */
	static const struct state replug[] = {
		{1, 7, SIZE}, {0, 0, 0}, {1, 9, SIZE},
	};
	/* A card reader whose card is taken out: no size. */
	static const struct state card[] = {
		{1, 7, SIZE}, {1, 7, 0}, {1, 7, SIZE},
	};
	/* Back with another size, twice. */
	static const struct state resized[] = {
		{0, 0, 0}, {1, 7, 1000}, {0, 0, 0}, {1, 7, 1000},
	};
	/* Back with another size once, then right. */
	static const struct state resized_once[] = {
		{0, 0, 0}, {1, 7, 1000}, {0, 0, 0}, {1, 8, SIZE},
	};
	/* A drive alike is plugged in too. */
	static const struct state twin[] = {
		{2, 6, SIZE},
	};
	static const struct state twin_later[] = {
		{1, 7, SIZE}, {0, 0, 0}, {2, 6, SIZE},
	};
	int disk = -1;

	PLAY(replug);
	CHECK(replug_wait_manual(&ops, SIZE, &disk) == 0);
	CHECK(disk == 9);
	CHECK(slept_ms > 0);

	PLAY(card);
	CHECK(replug_wait_manual(&ops, SIZE, &disk) == 0);
	CHECK(disk == 7);

	PLAY(resized);
	CHECK(replug_wait_manual(&ops, SIZE, &disk) == -ENXIO);

	PLAY(resized_once);
	CHECK(replug_wait_manual(&ops, SIZE, &disk) == 0);
	CHECK(disk == 8);

	PLAY(twin);
	CHECK(replug_wait_manual(&ops, SIZE, &disk) == -EEXIST);
	CHECK(calls == 1);

	PLAY(twin_later);
	CHECK(replug_wait_manual(&ops, SIZE, &disk) == -EEXIST);
}

static void test_usb(void)
{
	/* Gone at once, back as disk 9. */
	static const struct state cycled[] = {
		{0, 0, 0}, {0, 0, 0}, {1, 9, SIZE},
	};
	/* Back too fast to be seen leaving. */
	static const struct state fast[] = {
		{1, 7, SIZE},
	};
	static const struct state resized[] = {
		{0, 0, 0}, {1, 7, 1000},
	};
	static const struct state never[] = {
		{0, 0, 0},
	};
	/* A drive alike is plugged in: it'd be taken for this one. */
	static const struct state twin[] = {
		{0, 0, 0}, {2, 6, SIZE},
	};
	static const struct state twin_stays[] = {
		{2, 6, SIZE},
	};
	int disk = -1;

	PLAY(cycled);
	CHECK(replug_wait_usb(&ops, SIZE, &disk) == 0);
	CHECK(disk == 9);

	PLAY(fast);
	CHECK(replug_wait_usb(&ops, SIZE, &disk) == 0);
	CHECK(disk == 7);

	PLAY(resized);
	CHECK(replug_wait_usb(&ops, SIZE, &disk) == -ENXIO);

	PLAY(never);
	CHECK(replug_wait_usb(&ops, SIZE, &disk) == -ENXIO);
	/* It waited the 30 s it gives the drive, and no more. */
	CHECK(slept_ms >= 30000 && slept_ms < 40000);

	PLAY(twin);
	CHECK(replug_wait_usb(&ops, SIZE, &disk) == -EEXIST);
	PLAY(twin_stays);
	CHECK(replug_wait_usb(&ops, SIZE, &disk) == -EEXIST);
}

/* Last: the stop flag can't be cleared. */
static void test_stop(void)
{
	/* Never unplugged. */
	static const struct state stays[] = {
		{1, 7, SIZE},
	};
	static const struct state gone[] = {
		{0, 0, 0},
	};
	int disk = -1;

	PLAY(gone);
	stop_on = 3;
	CHECK(replug_wait_manual(&ops, SIZE, &disk) == -ECANCELED);
	CHECK(calls == 3);

	PLAY(stays);
	CHECK(replug_wait_manual(&ops, SIZE, &disk) == -ECANCELED);
	CHECK(calls <= 1);
}

int main(void)
{
	printf("test_replug\n");
	test_manual();
	test_usb();
	test_stop();
	return check_report();
}
