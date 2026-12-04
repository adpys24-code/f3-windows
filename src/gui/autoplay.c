/* Explorer's prompts for the drive under test, during a run (A§During a
 * run).
 */

#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS

#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <shobjidl.h>
#include <uiautomationclient.h>
#include <wchar.h>

#include "autoplay.h"
#include "drives.h"

/* CLSID_QueryCancelAutoPlay and IID_IQueryCancelAutoPlay. */
static const CLSID clsid_cancel = { 0x331f1768, 0x05a9, 0x4ddd,
	{ 0xb8, 0x6e, 0xda, 0xe3, 0x4d, 0xdc, 0x99, 0x8a } };
static const IID iid_cancel = { 0xddefe873, 0x6997, 0x4e68,
	{ 0xbe, 0x26, 0x39, 0xb6, 0x33, 0xad, 0xbe, 0x12 } };
/* CLSID_CUIAutomation and IID_IUIAutomation. */
static const CLSID clsid_uia = { 0xff48dba4, 0x60ef, 0x4201,
	{ 0xaa, 0x87, 0x54, 0x10, 0x3e, 0xef, 0x59, 0x4e } };
static const IID iid_uia = { 0x30cbe57d, 0xd9d0, 0x452a,
	{ 0xab, 0x13, 0x7a, 0xc5, 0xac, 0x48, 0x25, 0xee } };

/* Explorer's prompt is looked for again every second: its text may come
 * after the event, or the event during another check.
 */
#define POLL_MS		1000
#define POLL_TIMER	0xF3A0
/* Dialogs read that name no drive, not read again. */
#define READ_MAX	32

static struct {
	bool		on;
	int		disk;
	HWND		hwnd;
	UINT		msg;
	DWORD		cookie;
	bool		registered;
	HWINEVENTHOOK	hooks[2];
	UINT_PTR	timer;
	bool		busy;
	HWND		read[READ_MAX];
	int		nread;
} A = { .disk = -1 };

static bool ours(wchar_t letter)
{
	if (letter >= L'a' && letter <= L'z')
		letter = (wchar_t)(letter - L'a' + L'A');
	return A.on && drives_letter_on(letter, A.disk);
}

/* IQueryCancelAutoPlay, in the running object table: Explorer asks it
 * before AutoPlay. A static object, so no counting.
 */

static HRESULT STDMETHODCALLTYPE qc_query(IQueryCancelAutoPlay *self,
	REFIID riid, void **out)
{
	if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &iid_cancel)) {
		*out = self;
		return S_OK;
	}
	*out = NULL;
	return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE qc_add_ref(IQueryCancelAutoPlay *self)
{
	(void)self;
	return 2;
}

static ULONG STDMETHODCALLTYPE qc_release(IQueryCancelAutoPlay *self)
{
	(void)self;
	return 1;
}

/* S_FALSE cancels AutoPlay for the path: the volumes on the disk. */
static HRESULT STDMETHODCALLTYPE qc_allow(IQueryCancelAutoPlay *self,
	LPCWSTR path, DWORD type, LPCWSTR label, DWORD serial)
{
	(void)self;
	(void)type;
	(void)label;
	(void)serial;
	return path && path[0] && ours(path[0]) ? S_FALSE : S_OK;
}

static IQueryCancelAutoPlayVtbl qc_vtbl = {
	qc_query, qc_add_ref, qc_release, qc_allow,
};
static IQueryCancelAutoPlay qc = { &qc_vtbl };

static void register_cancel(void)
{
	IRunningObjectTable *rot = NULL;
	IMoniker *mk = NULL;

	if (SUCCEEDED(CreateClassMoniker(&clsid_cancel, &mk)) &&
			SUCCEEDED(GetRunningObjectTable(0, &rot)) &&
			SUCCEEDED(IRunningObjectTable_Register(rot,
			ROTFLAGS_REGISTRATIONKEEPSALIVE, (IUnknown *)&qc, mk,
			&A.cookie)))
		A.registered = true;
	if (rot)
		IRunningObjectTable_Release(rot);
	if (mk)
		IMoniker_Release(mk);
}

static void unregister_cancel(void)
{
	IRunningObjectTable *rot = NULL;

	if (!A.registered)
		return;
	if (SUCCEEDED(GetRunningObjectTable(0, &rot))) {
		IRunningObjectTable_Revoke(rot, A.cookie);
		IRunningObjectTable_Release(rot);
	}
	A.registered = false;
}

/* Explorer's "format the disk" prompt */

static bool from_explorer(HWND w)
{
	wchar_t path[MAX_PATH];
	DWORD pid = 0, n = MAX_PATH;
	const wchar_t *name;
	HANDLE p;
	bool yes = false;

	GetWindowThreadProcessId(w, &pid);
	p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
	if (!p)
		return false;
	if (QueryFullProcessImageNameW(p, 0, path, &n)) {
		name = wcsrchr(path, L'\\');
		yes = !_wcsicmp(name ? name + 1 : path, L"explorer.exe");
	}
	CloseHandle(p);
	return yes;
}

/* Whether a text names a volume on the disk: "...in drive K: before...".
 * *named is set when it names any drive.
 */
static bool names_ours(const wchar_t *s, void *named)
{
	size_t i;

	for (i = 1; s[i]; i++)
		if (s[i] == L':' && ((s[i - 1] >= L'A' && s[i - 1] <= L'Z') ||
				(s[i - 1] >= L'a' && s[i - 1] <= L'z')) &&
				(i < 2 || !iswalnum(s[i - 2]))) {
			*(bool *)named = true;
			if (ours(s[i - 1]))
				return true;
		}
	return false;
}

static bool was_read(HWND w)
{
	int i;

	for (i = 0; i < A.nread; i++)
		if (A.read[i] == w)
			return true;
	return false;
}

/* Closed windows go: their handles may be used again. */
static void forget_closed(void)
{
	int i, n = 0;

	for (i = 0; i < A.nread; i++)
		if (IsWindow(A.read[i]))
			A.read[n++] = A.read[i];
	A.nread = n;
}

struct texts {
	bool	(*fn)(const wchar_t *text, void *ctx);
	void	*ctx;
	int	n;
	bool	hit;
};

static BOOL CALLBACK static_text(HWND w, LPARAM lp)
{
	struct texts *t = (struct texts *)lp;
	wchar_t cls[16], text[512];

	if (GetClassNameW(w, cls, 16) && !wcscmp(cls, L"Static") &&
			GetWindowTextW(w, text, 512)) {
		t->n++;
		t->hit = t->fn(text, t->ctx);
	}
	return !t->hit;
}

static void each_name(IUIAutomationElementArray *all, struct texts *t)
{
	IUIAutomationElement *e;
	BSTR name;
	int i, len = 0;

	if (FAILED(IUIAutomationElementArray_get_Length(all, &len)))
		return;
	for (i = 0; i < len && !t->hit; i++) {
		e = NULL;
		if (FAILED(IUIAutomationElementArray_GetElement(all, i, &e)) ||
				!e)
			continue;
		name = NULL;
		if (SUCCEEDED(IUIAutomationElement_get_CurrentName(e, &name)) &&
				name && name[0]) {
			t->n++;
			t->hit = t->fn(name, t->ctx);
		}
		SysFreeString(name);
		IUIAutomationElement_Release(e);
	}
}

/* The text a task dialog draws itself, as Explorer's prompt does: through
 * UI Automation. Only text elements: never the title bar.
 */
static void drawn_text(HWND w, struct texts *t)
{
	IUIAutomation *uia = NULL;
	IUIAutomationElement *root = NULL;
	IUIAutomationCondition *text = NULL;
	IUIAutomationElementArray *all = NULL;
	VARIANT type;

	if (FAILED(CoCreateInstance(&clsid_uia, NULL, CLSCTX_INPROC_SERVER,
			&iid_uia, (void **)&uia)))
		return;
	VariantInit(&type);
	type.vt = VT_I4;
	type.lVal = UIA_TextControlTypeId;
	if (SUCCEEDED(IUIAutomation_ElementFromHandle(uia, w, &root)) &&
			root && SUCCEEDED(IUIAutomation_CreatePropertyCondition(
			uia, UIA_ControlTypePropertyId, type, &text)) && text &&
			SUCCEEDED(IUIAutomationElement_FindAll(root,
			TreeScope_Descendants, text, &all)) && all)
		each_name(all, t);
	if (all)
		IUIAutomationElementArray_Release(all);
	if (text)
		IUIAutomationCondition_Release(text);
	if (root)
		IUIAutomationElement_Release(root);
	IUIAutomation_Release(uia);
}

int autoplay_dialog_texts(HWND w, bool (*fn)(const wchar_t *text,
	void *ctx), void *ctx)
{
	struct texts t = { fn, ctx, 0, false };

	EnumChildWindows(w, static_text, (LPARAM)&t);
	if (!t.hit)
		drawn_text(w, &t);
	return t.hit ? -1 : t.n;
}

/* An Explorer dialog about a volume on the disk is cancelled. */
static void check_dialog(HWND w)
{
	wchar_t cls[16];
	bool named = false;
	int n;

	if (!A.on || A.busy || !IsWindow(w) || GetAncestor(w, GA_ROOT) != w ||
			!IsWindowVisible(w) || !GetClassNameW(w, cls, 16) ||
			wcscmp(cls, L"#32770") || was_read(w) || !from_explorer(w))
		return;
	/* UI Automation may let messages through: no check inside another. */
	A.busy = true;
	n = autoplay_dialog_texts(w, names_ours, &named);
	A.busy = false;
	if (n < 0)
		PostMessageW(w, WM_COMMAND, IDCANCEL, 0);
	else if (n > 0 && !named && A.nread < READ_MAX)
		A.read[A.nread++] = w;
}

static void CALLBACK on_win_event(HWINEVENTHOOK hook, DWORD event, HWND w,
	LONG object, LONG child, DWORD thread, DWORD time)
{
	(void)hook;
	(void)event;
	(void)child;
	(void)thread;
	(void)time;
	if (w && object == OBJID_WINDOW)
		check_dialog(w);
}

static BOOL CALLBACK check_top(HWND w, LPARAM unused)
{
	(void)unused;
	check_dialog(w);
	return TRUE;
}

static void CALLBACK on_poll(HWND w, UINT msg, UINT_PTR id, DWORD time)
{
	(void)w;
	(void)msg;
	(void)id;
	(void)time;
	forget_closed();
	EnumWindows(check_top, 0);
}

void autoplay_begin(HWND hwnd, int disk)
{
	if (A.on)
		autoplay_end();
	A.on = true;
	A.disk = disk;
	A.hwnd = hwnd;
	register_cancel();
	/* The app runs elevated: let Explorer's message through to it. */
	if (!A.msg)
		A.msg = RegisterWindowMessageW(L"QueryCancelAutoPlay");
	if (A.msg && hwnd)
		ChangeWindowMessageFilterEx(hwnd, A.msg, MSGFLT_ALLOW, NULL);
	A.hooks[0] = SetWinEventHook(EVENT_SYSTEM_DIALOGSTART,
		EVENT_SYSTEM_DIALOGSTART, NULL, on_win_event, 0, 0,
		WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
	A.hooks[1] = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW,
		NULL, on_win_event, 0, 0,
		WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
	A.timer = SetTimer(hwnd, POLL_TIMER, POLL_MS, on_poll);
	EnumWindows(check_top, 0);
}

void autoplay_end(void)
{
	int i;

	if (!A.on)
		return;
	for (i = 0; i < 2; i++)
		if (A.hooks[i]) {
			UnhookWinEvent(A.hooks[i]);
			A.hooks[i] = NULL;
		}
	if (A.timer) {
		KillTimer(A.hwnd, A.timer);
		A.timer = 0;
	}
	A.nread = 0;
	unregister_cancel();
	if (A.msg && A.hwnd)
		ChangeWindowMessageFilterEx(A.hwnd, A.msg, MSGFLT_DISALLOW,
			NULL);
	A.on = false;
	A.disk = -1;
}

bool autoplay_message(UINT msg, WPARAM wp, LRESULT *result)
{
	if (!A.msg || msg != A.msg)
		return false;
	/* wParam is the drive: 0 for A:. 1 cancels. */
	*result = wp < 26 && ours((wchar_t)(L'A' + wp));
	return true;
}
