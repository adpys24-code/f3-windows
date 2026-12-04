#ifndef HEADER_LIBSTOP_H
#define HEADER_LIBSTOP_H

/* Safe Stop: a flag that the tools check between I/O requests.
 *
 * It's set by Ctrl+C or Ctrl+Break on Windows, SIGINT or SIGTERM elsewhere,
 * and, with stop_init(true), by a "stop" line or the end of stdin.
 */

#include <stdbool.h>

void stop_init(bool from_stdin);

bool stop_requested(void);

void stop_request(void);

/* With @msg, later requests are dropped, for work that must not be
 * interrupted, and the first of them prints @msg and a newline; with NULL,
 * requests count again. Return true when the previous hold printed its
 * message.
 */
bool stop_hold(const char *msg);

/* Platform handlers; defined in libstop.c, or src/win/stop.c on Windows. */
void stop_install_os_handlers(void);

#endif	/* HEADER_LIBSTOP_H */
