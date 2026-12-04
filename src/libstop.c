#define _POSIX_C_SOURCE 200809L

#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "libstop.h"

static atomic_bool stop_flag;
static _Atomic(const char *) stop_hold_msg;
/* Was stop_hold_msg printed during the current hold? */
static atomic_bool stop_hold_told;

bool stop_requested(void)
{
	return atomic_load(&stop_flag);
}

void stop_request(void)
{
	const char *msg = atomic_load(&stop_hold_msg);

	if (msg) {
		/* Tell once per hold. */
		if (atomic_exchange(&stop_hold_told, true))
			return;
		/* write(2) is safe to call from a signal handler. */
		fflush(stdout);
		if (write(STDOUT_FILENO, msg, strlen(msg)) < 0 ||
				write(STDOUT_FILENO, "\n", 1) < 0) {
			/* Nothing else to do. */
		}
		return;
	}
	atomic_store(&stop_flag, true);
}

bool stop_hold(const char *msg)
{
	atomic_store(&stop_hold_msg, msg);
	return atomic_exchange(&stop_hold_told, false);
}

/* Read stdin: a "stop" line or the end of stdin requests a stop. */
static void *stdin_watcher(void *arg)
{
	char line[64];

	(void)arg;
	while (fgets(line, sizeof(line), stdin)) {
		line[strcspn(line, "\r\n")] = '\0';
		if (!strcmp(line, "stop"))
			stop_request();
	}
	stop_request();
	return NULL;
}

#ifndef _WIN32
static void on_signal(int signum)
{
	(void)signum;
	stop_request();
}

void stop_install_os_handlers(void)
{
	struct sigaction sa;

	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_signal;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);
}
#endif

void stop_init(bool from_stdin)
{
	stop_install_os_handlers();
	if (from_stdin) {
		pthread_t t;

		if (!pthread_create(&t, NULL, stdin_watcher, NULL))
			pthread_detach(t);
	}
}
