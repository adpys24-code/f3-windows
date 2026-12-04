/* Runs a plan's steps, each as a copy of the app in tool mode, on a worker
 * thread that reads the step's output and hands it to the window in
 * batches, so the window never handles one message per line.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <process.h>

#include "mrparse.h"
#include "runner.h"

/* A batch goes to the window once it has this many lines, once its first
 * line is this old, or when the pipe runs dry and stays dry this long.
 */
#define POST_LINES	4096
#define POST_MS		30
#define WAIT_MS		15

#define READ_SIZE	(64 * 1024)
/* The longest command line CreateProcessW takes, and the longest path. */
#define CMD_MAX		32768
#define PATH_W		4096
#define INHERIT		HANDLE_FLAG_INHERIT

static SRWLOCK lock = SRWLOCK_INIT;

/* Guarded by the lock. */
static struct {
	bool		busy, stopping;
	HANDLE		process;
	/* The step's stdin, until runner_abandon() closes it. */
	HANDLE		in_write;
	HANDLE		thread;
} r;

/* Set before the worker starts, and only read by it. */
static HWND notify;
static struct run_plan plan;
static wchar_t exe_path[PATH_W];

struct batch {
	struct runner_lines	*l;
	size_t			cap;
	ULONGLONG		t0;
};

void runner_free_lines(struct runner_lines *l)
{
	size_t i;

	if (!l)
		return;
	for (i = 0; i < l->n; i++)
		free(l->line[i]);
	free(l);
}

static void post(struct batch *b)
{
	if (!b->l)
		return;
	if (!PostMessageW(notify, WM_APP_LINES, 0, (LPARAM)b->l))
		runner_free_lines(b->l);
	b->l = NULL;
	b->cap = 0;
}

static void add_line(void *ctx, const char *s)
{
	struct batch *b = ctx;
	struct runner_lines *l;
	char *copy = _strdup(s);
	size_t cap;

	if (!copy)
		return;
	if (!b->l || b->l->n == b->cap) {
		cap = b->l ? b->cap * 2 : 64;
		l = realloc(b->l, sizeof(*l) + cap * sizeof(l->line[0]));
		if (!l) {
			free(copy);
			return;
		}
		if (!b->l) {
			l->n = 0;
			b->t0 = GetTickCount64();
		}
		b->l = l;
		b->cap = cap;
	}
	b->l->line[b->l->n++] = copy;
	if (b->l->n >= POST_LINES)
		post(b);
}

static bool append(wchar_t *cmd, size_t *len, const wchar_t *s, size_t n)
{
	if (*len + n >= CMD_MAX)
		return false;
	memcpy(cmd + *len, s, n * sizeof(*s));
	*len += n;
	cmd[*len] = L'\0';
	return true;
}

static bool append_char(wchar_t *cmd, size_t *len, wchar_t c, size_t times)
{
	while (times--)
		if (!append(cmd, len, &c, 1))
			return false;
	return true;
}

/* One argument, quoted the way CommandLineToArgvW and the C runtime read
 * it back.
 */
static bool append_arg(wchar_t *cmd, size_t *len, const char *utf8)
{
	wchar_t arg[CMD_MAX];
	const wchar_t *p;
	size_t slashes;

	if (!MultiByteToWideChar(CP_UTF8, 0, utf8, -1, arg, CMD_MAX))
		return false;
	if (!append_char(cmd, len, L' ', 1))
		return false;
	if (*arg && !wcspbrk(arg, L" \t\n\v\""))
		return append(cmd, len, arg, wcslen(arg));

	if (!append_char(cmd, len, L'"', 1))
		return false;
	for (p = arg; ; p++) {
		slashes = 0;
		while (*p == L'\\') {
			slashes++;
			p++;
		}
		if (!*p)
			return append_char(cmd, len, L'\\', slashes * 2) &&
				append_char(cmd, len, L'"', 1);
		if (*p == L'"') {
			if (!append_char(cmd, len, L'\\', slashes * 2 + 1))
				return false;
		} else if (!append_char(cmd, len, L'\\', slashes)) {
			return false;
		}
		if (!append_char(cmd, len, *p, 1))
			return false;
	}
}

/* "<exe>" --tool <tool> <args>; the path never holds a quote. */
static wchar_t *command_line(const struct run_step *s)
{
	wchar_t *cmd = malloc(CMD_MAX * sizeof(*cmd));
	size_t len = 0;
	int i;

	if (!cmd)
		return NULL;
	cmd[0] = L'\0';
	if (!append_char(cmd, &len, L'"', 1) ||
			!append(cmd, &len, exe_path, wcslen(exe_path)) ||
			!append(cmd, &len, L"\" --tool", 8) ||
			!append_arg(cmd, &len, s->tool))
		goto fail;
	for (i = 0; i < s->argc; i++)
		if (!append_arg(cmd, &len, s->argv[i]))
			goto fail;
	return cmd;

fail:
	free(cmd);
	return NULL;
}

/* Starts the step with its stdout and stderr on one pipe and its stdin on
 * another; only those two handles go to it.
 */
static DWORD start_process(const struct run_step *s, HANDLE *proc,
	HANDLE *out_read, HANDLE *in_write)
{
	SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
	HANDLE out_w = NULL, in_r = NULL, inherit[2];
	STARTUPINFOEXW si;
	PROCESS_INFORMATION pi;
	SIZE_T size = 0;
	wchar_t *cmd;
	DWORD err = 0;

	*out_read = *in_write = NULL;
	si.lpAttributeList = NULL;
	cmd = command_line(s);
	if (!cmd)
		return ERROR_FILENAME_EXCED_RANGE;
	if (!CreatePipe(out_read, &out_w, &sa, 0) ||
			!CreatePipe(&in_r, in_write, &sa, 0) ||
			!SetHandleInformation(*out_read, INHERIT, 0) ||
			!SetHandleInformation(*in_write, INHERIT, 0))
		goto fail;

	memset(&si, 0, sizeof(si));
	si.StartupInfo.cb = sizeof(si);
	si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
	si.StartupInfo.hStdInput = in_r;
	si.StartupInfo.hStdOutput = out_w;
	si.StartupInfo.hStdError = out_w;
	inherit[0] = in_r;
	inherit[1] = out_w;
	InitializeProcThreadAttributeList(NULL, 1, 0, &size);
	si.lpAttributeList = malloc(size);
	if (!si.lpAttributeList) {
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		goto fail;
	}
	if (!InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0,
			&size)) {
		free(si.lpAttributeList);
		si.lpAttributeList = NULL;
		goto fail;
	}
	if (!UpdateProcThreadAttribute(si.lpAttributeList, 0,
			PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit,
			sizeof(inherit), NULL, NULL) ||
			!CreateProcessW(exe_path, cmd, NULL, NULL, TRUE,
			CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, NULL,
			NULL, &si.StartupInfo, &pi))
		goto fail;
	CloseHandle(pi.hThread);
	*proc = pi.hProcess;
	goto out;

fail:
	err = GetLastError();
	if (*out_read)
		CloseHandle(*out_read);
	if (*in_write)
		CloseHandle(*in_write);
	*out_read = *in_write = NULL;
out:
	if (si.lpAttributeList) {
		DeleteProcThreadAttributeList(si.lpAttributeList);
		free(si.lpAttributeList);
	}
	if (out_w)
		CloseHandle(out_w);
	if (in_r)
		CloseHandle(in_r);
	free(cmd);
	return err;
}

static void read_output(HANDLE out)
{
	static char buf[READ_SIZE];
	struct splitter *sp = calloc(1, sizeof(*sp));
	struct batch b = { NULL, 0, 0 };
	DWORD got, avail;

	if (!sp)
		return;
	for (;;) {
		if (b.l && PeekNamedPipe(out, NULL, 0, NULL, &avail, NULL) &&
				!avail) {
			if (GetTickCount64() - b.t0 < POST_MS) {
				Sleep(WAIT_MS);
				continue;
			}
			post(&b);
		}
		if (!ReadFile(out, buf, sizeof(buf), &got, NULL) || !got)
			break;
		splitter_feed(sp, buf, got, add_line, &b);
		if (b.l && GetTickCount64() - b.t0 >= POST_MS)
			post(&b);
	}
	splitter_flush(sp, add_line, &b);
	post(&b);
	free(sp);
}

static void say(const char *text)
{
	struct batch b = { NULL, 0, 0 };

	add_line(&b, text);
	post(&b);
}

/* Returns the step's exit code, or -1 when it couldn't start. */
static int run_step(const struct run_step *s)
{
	HANDLE proc, out, in;
	DWORD err, n, code = (DWORD)-1;
	char msg[96];

	err = start_process(s, &proc, &out, &in);
	if (err) {
		snprintf(msg, sizeof(msg),
			"Couldn't start %s (Windows error %lu).", s->tool,
			(unsigned long)err);
		say(msg);
		return -1;
	}

	AcquireSRWLockExclusive(&lock);
	r.process = proc;
	r.in_write = in;
	if (r.stopping)
		WriteFile(in, "stop\n", 5, &n, NULL);
	ReleaseSRWLockExclusive(&lock);

	read_output(out);
	CloseHandle(out);
	WaitForSingleObject(proc, INFINITE);
	if (!GetExitCodeProcess(proc, &code))
		code = (DWORD)-1;

	AcquireSRWLockExclusive(&lock);
	r.process = NULL;
	if (r.in_write)
		CloseHandle(r.in_write);
	r.in_write = NULL;
	ReleaseSRWLockExclusive(&lock);
	CloseHandle(proc);
	return (int)code;
}

static void free_plan(struct run_plan *p)
{
	int i, j;

	for (i = 0; i < p->n; i++)
		for (j = 0; j < p->steps[i].argc; j++)
			free(p->steps[i].argv[j]);
	memset(p, 0, sizeof(*p));
}

static unsigned __stdcall worker(void *arg)
{
	int i, code = 0;
	bool stopping;

	(void)arg;
	for (i = 0; i < plan.n; i++) {
		AcquireSRWLockShared(&lock);
		stopping = r.stopping;
		ReleaseSRWLockShared(&lock);
		if (stopping) {
			code = 130;
			break;
		}
		code = run_step(&plan.steps[i]);
		PostMessageW(notify, WM_APP_STEP_END, (WPARAM)i, (LPARAM)code);
		if (code)
			break;
	}
	free_plan(&plan);

	AcquireSRWLockExclusive(&lock);
	r.busy = false;
	r.stopping = false;
	ReleaseSRWLockExclusive(&lock);
	PostMessageW(notify, WM_APP_RUN_END, 0, (LPARAM)code);
	return 0;
}

static bool copy_plan(const struct run_plan *p)
{
	int i, j;

	plan = *p;
	for (i = 0; i < plan.n; i++)
		for (j = 0; j < plan.steps[i].argc; j++)
			plan.steps[i].argv[j] = NULL;
	for (i = 0; i < plan.n; i++)
		for (j = 0; j < plan.steps[i].argc; j++) {
			plan.steps[i].argv[j] = _strdup(p->steps[i].argv[j]);
			if (!plan.steps[i].argv[j]) {
				free_plan(&plan);
				return false;
			}
		}
	return true;
}

bool runner_start(HWND hwnd, const struct run_plan *p)
{
	bool ok = false;

	AcquireSRWLockExclusive(&lock);
	if (r.busy || p->n < 1 || p->n > RUN_STEPS_MAX)
		goto out;
	if (!exe_path[0] && !GetModuleFileNameW(NULL, exe_path, PATH_W))
		goto out;
	if (r.thread) {
		/* The last run's worker has ended, or is about to. */
		WaitForSingleObject(r.thread, INFINITE);
		CloseHandle(r.thread);
		r.thread = NULL;
	}
	if (!copy_plan(p))
		goto out;
	notify = hwnd;
	r.busy = true;
	r.stopping = false;
	r.thread = (HANDLE)_beginthreadex(NULL, 0, worker, NULL, 0, NULL);
	if (!r.thread) {
		r.busy = false;
		free_plan(&plan);
		goto out;
	}
	ok = true;
out:
	ReleaseSRWLockExclusive(&lock);
	return ok;
}

void runner_stop(void)
{
	DWORD n;

	AcquireSRWLockExclusive(&lock);
	if (r.busy) {
		r.stopping = true;
		if (r.in_write)
			WriteFile(r.in_write, "stop\n", 5, &n, NULL);
	}
	ReleaseSRWLockExclusive(&lock);
}

void runner_abandon(void)
{
	AcquireSRWLockExclusive(&lock);
	if (r.busy) {
		r.stopping = true;
		if (r.in_write)
			CloseHandle(r.in_write);
		r.in_write = NULL;
	}
	ReleaseSRWLockExclusive(&lock);
}

bool runner_busy(void)
{
	bool busy;

	AcquireSRWLockShared(&lock);
	busy = r.busy;
	ReleaseSRWLockShared(&lock);
	return busy;
}

void runner_set_exe(const wchar_t *exe)
{
	AcquireSRWLockExclusive(&lock);
	if (exe)
		wcsncpy(exe_path, exe, PATH_W - 1);
	else
		exe_path[0] = L'\0';
	ReleaseSRWLockExclusive(&lock);
}

HANDLE runner_process(void)
{
	HANDLE h;

	AcquireSRWLockShared(&lock);
	h = r.process;
	ReleaseSRWLockShared(&lock);
	return h;
}
