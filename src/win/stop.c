/* Ctrl+C, Ctrl+Break and closing the console request a safe stop. */

#include <windows.h>

#include "../libstop.h"

static BOOL WINAPI on_console_event(DWORD type)
{
	int i;

	switch (type) {
	case CTRL_C_EVENT:
	case CTRL_BREAK_EVENT:
		stop_request();
		return TRUE;

	case CTRL_CLOSE_EVENT:
		/* Windows ends the process once this returns, or after a
		 * few seconds; give the tool that time to finish safely.
		 */
		stop_request();
		for (i = 0; i < 100; i++)
			Sleep(100);
		return TRUE;

	default:
		return FALSE;
	}
}

void stop_install_os_handlers(void)
{
	SetConsoleCtrlHandler(on_console_event, TRUE);
}
