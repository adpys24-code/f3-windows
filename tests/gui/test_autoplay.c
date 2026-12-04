/* Explorer's "format the disk" prompt is a task dialog: its text is drawn
 * by the dialog itself, not by Static controls. The prompt closer reads it
 * as it reads this one.
 */

#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN

#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include <windows.h>
#include <commctrl.h>
#include <objbase.h>

#include "../check.h"
#include "gui/autoplay.h"

static HANDLE created;
static HWND dialog;
static int button;

static HRESULT CALLBACK on_dialog(HWND w, UINT note, WPARAM wp, LPARAM lp,
	LONG_PTR data)
{
	(void)wp;
	(void)lp;
	(void)data;
	if (note == TDN_CREATED) {
		/* Off the screen: the suite shouldn't flash it. */
		SetWindowPos(w, NULL, -32000, -32000, 0, 0,
			SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
		dialog = w;
		SetEvent(created);
	}
	return S_OK;
}

/* Explorer's prompt, as Windows 10 shows it. */
static DWORD WINAPI show(void *unused)
{
	TASKDIALOGCONFIG c;
	TASKDIALOG_BUTTON format = { 100, L"Format disk" };

	(void)unused;
	memset(&c, 0, sizeof(c));
	c.cbSize = sizeof(c);
	c.pszWindowTitle = L"Microsoft Windows";
	c.pszContent = L"You need to format the disk in drive Q: before "
		L"you can use it.";
	c.pButtons = &format;
	c.cButtons = 1;
	c.dwCommonButtons = TDCBF_CANCEL_BUTTON;
	c.pfCallback = on_dialog;
	if (FAILED(TaskDialogIndirect(&c, &button, NULL, NULL)))
		button = -1;
	return 0;
}

static bool drive_q(const wchar_t *text, void *ctx)
{
	(void)ctx;
	return wcsstr(text, L"in drive Q: before") != NULL;
}

static bool count(const wchar_t *text, void *ctx)
{
	(void)text;
	(*(int *)ctx)++;
	return false;
}

static void test_task_dialog(void)
{
	HANDLE t;
	int i, n = 0, read;

	created = CreateEventW(NULL, TRUE, FALSE, NULL);
	t = CreateThread(NULL, 0, show, NULL, 0, NULL);
	CHECK(t != NULL);
	CHECK(WaitForSingleObject(created, 10000) == WAIT_OBJECT_0);
	for (i = 0; i < 250 && !IsWindowVisible(dialog); i++)
		Sleep(20);
	CHECK(IsWindowVisible(dialog));

	/* The prompt's text is found... */
	CHECK(autoplay_dialog_texts(dialog, drive_q, NULL) == -1);
	/* ...and with no match, every text is read. */
	read = autoplay_dialog_texts(dialog, count, &n);
	CHECK(read > 0 && read == n);

	/* What the closer sends it. */
	PostMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
	CHECK(WaitForSingleObject(t, 10000) == WAIT_OBJECT_0);
	CHECK(button == IDCANCEL);
	CloseHandle(t);
	CloseHandle(created);
}

/* A window with no text at all. */
static void test_no_text(void)
{
	HWND w = CreateWindowW(L"Static", L"", WS_POPUP, 0, 0, 10, 10, NULL,
		NULL, GetModuleHandleW(NULL), NULL);
	int n = 0;

	CHECK(w != NULL);
	CHECK(autoplay_dialog_texts(w, count, &n) == 0 && n == 0);
	DestroyWindow(w);
}

int main(void)
{
	printf("test_autoplay\n");
	CHECK(SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED |
		COINIT_DISABLE_OLE1DDE)));
	test_task_dialog();
	test_no_text();
	CoUninitialize();
	return check_report();
}
