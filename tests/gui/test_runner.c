/* Running the tools: a copy of the app in tool mode for each step, its
 * output batched to a window, Stop, and the steps' exit codes.
 */

#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../check.h"
#include "gui/mrparse.h"
#include "gui/runner.h"

#define APP_EXE		L"build\\f3-windows-test.exe"
#define SAMPLES		20000

enum act { ACT_NONE, ACT_STOP, ACT_ABANDON, ACT_KILL };

static HWND win;

static struct {
	size_t		lines, msgs, samples, progress;
	bool		in_order, result_ok;
	int		steps, step_index[4], step_code[4];
	bool		ended;
	int		end_code;
	enum act	act;
	bool		acted;
} st;

static void reset(enum act act)
{
	memset(&st, 0, sizeof(st));
	st.in_order = true;
	st.act = act;
}

static void on_line(const char *s)
{
	struct ev_line l;
	uint64_t v;

	st.lines++;
	if (!ev_parse(s, &l))
		return;
	if (!strcmp(l.event, "sample") && ev_get_u64(&l, "t0", &v)) {
		if (v != st.samples)
			st.in_order = false;
		st.samples++;
	} else if (!strcmp(l.event, "result") && ev_get(&l, "step") &&
			!strcmp(ev_get(&l, "step"), "all") &&
			ev_get_u64(&l, "mismatch", &v) && v == 0) {
		st.result_ok = true;
	} else if (!strcmp(l.event, "progress")) {
		st.progress++;
		if (st.acted)
			return;
		st.acted = true;
		if (st.act == ACT_STOP)
			runner_stop();
		else if (st.act == ACT_ABANDON)
			runner_abandon();
		else if (st.act == ACT_KILL)
			TerminateProcess(runner_process(), 1);
	}
}

static LRESULT CALLBACK proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
	struct runner_lines *batch;
	size_t i;

	switch (msg) {
	case WM_APP_LINES:
		batch = (struct runner_lines *)lp;
		st.msgs++;
		for (i = 0; i < batch->n; i++)
			on_line(batch->line[i]);
		runner_free_lines(batch);
		return 0;
	case WM_APP_STEP_END:
		if (st.steps < 4) {
			st.step_index[st.steps] = (int)wp;
			st.step_code[st.steps] = (int)lp;
		}
		st.steps++;
		return 0;
	case WM_APP_RUN_END:
		st.ended = true;
		st.end_code = (int)lp;
		return 0;
	}
	return DefWindowProcW(w, msg, wp, lp);
}

/* Handles the window's messages until the run ends, or ms pass. */
static bool wait_end(DWORD ms)
{
	ULONGLONG until = GetTickCount64() + ms;
	MSG msg;

	while (!st.ended && GetTickCount64() < until) {
		MsgWaitForMultipleObjects(0, NULL, FALSE, 50, QS_ALLINPUT);
		while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
			TranslateMessage(&msg);
			DispatchMessageW(&msg);
		}
	}
	return st.ended;
}

static void make_window(void)
{
	WNDCLASSW wc;

	memset(&wc, 0, sizeof(wc));
	wc.lpfnWndProc = proc;
	wc.hInstance = GetModuleHandleW(NULL);
	wc.lpszClassName = L"F3TestRunner";
	RegisterClassW(&wc);
	win = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0,
		HWND_MESSAGE, NULL, wc.hInstance, NULL);
}

static char *copy(const char *s)
{
	return _strdup(s);
}

static void plan_step(struct run_plan *p, const char *tool, int argc,
	const char *const *argv)
{
	struct run_step *s = &p->steps[p->n++];
	int i;

	snprintf(s->tool, sizeof(s->tool), "%s", tool);
	s->argc = argc;
	for (i = 0; i < argc; i++)
		s->argv[i] = copy(argv[i]);
}

static void plan_free(struct run_plan *p)
{
	int i, j;

	for (i = 0; i < p->n; i++)
		for (j = 0; j < p->steps[i].argc; j++)
			free(p->steps[i].argv[j]);
	memset(p, 0, sizeof(*p));
}

static wchar_t wfolder[MAX_PATH];
static char folder[MAX_PATH * 3];

static void make_folder(void)
{
	wchar_t tmp[MAX_PATH];

	GetTempPathW(MAX_PATH, tmp);
	swprintf(wfolder, MAX_PATH, L"%lsf3-runner-%lu", tmp,
		GetCurrentProcessId());
	CreateDirectoryW(wfolder, NULL);
	WideCharToMultiByte(CP_UTF8, 0, wfolder, -1, folder, sizeof(folder),
		NULL, NULL);
}

static bool tmp_file_left(void)
{
	wchar_t f[MAX_PATH];

	swprintf(f, MAX_PATH, L"%ls\\f3speed.tmp", wfolder);
	return GetFileAttributesW(f) != INVALID_FILE_ATTRIBUTES;
}

static void clean_folder(void)
{
	wchar_t f[MAX_PATH];

	swprintf(f, MAX_PATH, L"%ls\\f3speed.tmp", wfolder);
	DeleteFileW(f);
}

static void speed_plan(struct run_plan *p, const char *random_time)
{
	const char *argv[] = { "--size=64MiB", random_time, folder };

	memset(p, 0, sizeof(*p));
	plan_step(p, "f3speed", 3, argv);
}

static void test_speed(void)
{
	struct run_plan p;

	speed_plan(&p, "--random-time=0");
	reset(ACT_NONE);
	CHECK(!runner_busy());
	CHECK(runner_start(win, &p));
	/* The plan is the runner's own copy. */
	plan_free(&p);
	CHECK(runner_busy());
	speed_plan(&p, "--random-time=0");
	CHECK(!runner_start(win, &p));
	plan_free(&p);
	CHECK(wait_end(120000));
	CHECK(!runner_busy());
	CHECK(st.steps == 1 && st.step_index[0] == 0 && st.step_code[0] == 0);
	CHECK(st.end_code == 0);
	CHECK(st.result_ok);
	CHECK(!tmp_file_left());
}

static void test_stop(void)
{
	struct run_plan p;

	speed_plan(&p, "--random-time=30");
	reset(ACT_STOP);
	CHECK(runner_start(win, &p));
	plan_free(&p);
	CHECK(wait_end(60000));
	CHECK(st.acted);
	CHECK(st.steps == 1 && st.step_code[0] == 130);
	CHECK(st.end_code == 130);
	CHECK(!tmp_file_left());
}

static void test_abandon(void)
{
	struct run_plan p;
	ULONGLONG t;

	speed_plan(&p, "--random-time=30");
	reset(ACT_ABANDON);
	CHECK(runner_start(win, &p));
	plan_free(&p);
	t = GetTickCount64();
	CHECK(wait_end(60000));
	CHECK(st.acted);
	CHECK(st.step_code[0] == 130);
	CHECK(GetTickCount64() - t < 10000);
	CHECK(!tmp_file_left());
}

static void test_kill(void)
{
	struct run_plan p;

	speed_plan(&p, "--random-time=30");
	reset(ACT_KILL);
	CHECK(runner_start(win, &p));
	plan_free(&p);
	CHECK(wait_end(30000));
	CHECK(st.acted);
	CHECK(st.steps == 1 && st.step_code[0] == 1);
	CHECK(!runner_busy());
	clean_folder();
}

static void write_file(const wchar_t *path, const char *text)
{
	FILE *f = _wfopen(path, L"wb");

	if (f) {
		fputs(text, f);
		fclose(f);
	}
}

/* 20 000 sample lines, as fast as they come: every one arrives, in order,
 * in far fewer messages than lines.
 */
static void test_replay(void)
{
	wchar_t path[MAX_PATH];
	char upath[MAX_PATH * 3];
	struct run_plan p;
	const char *argv[1];
	FILE *f;
	int i;

	swprintf(path, MAX_PATH, L"%ls\\samples.txt", wfolder);
	f = _wfopen(path, L"wb");
	CHECK(f != NULL);
	if (!f)
		return;
	fputs("@f3 start tool=f3speed version=10.0\r\n", f);
	for (i = 0; i < SAMPLES; i++)
		fprintf(f, "@f3 sample dir=write t0=%d t1=%d bytes=1048576\n",
			i, i + 1);
	fputs("Plain text in between\n@f3 end code=0\n", f);
	fclose(f);
	WideCharToMultiByte(CP_UTF8, 0, path, -1, upath, sizeof(upath), NULL,
		NULL);

	memset(&p, 0, sizeof(p));
	argv[0] = upath;
	plan_step(&p, "replay", 1, argv);
	reset(ACT_NONE);
	CHECK(runner_start(win, &p));
	plan_free(&p);
	CHECK(wait_end(60000));
	CHECK(st.samples == SAMPLES && st.in_order);
	CHECK(st.lines == SAMPLES + 3);
	CHECK(st.msgs > 0 && st.msgs < SAMPLES / 20);
	CHECK(st.step_code[0] == 0 && st.end_code == 0);
	DeleteFileW(path);
}

/* Each step's exit code decides whether the next one starts. */
static void test_steps(void)
{
	wchar_t ok[MAX_PATH], bad[MAX_PATH];
	char uok[MAX_PATH * 3], ubad[MAX_PATH * 3];
	struct run_plan p;
	const char *argv[1];

	swprintf(ok, MAX_PATH, L"%ls\\ok.txt", wfolder);
	swprintf(bad, MAX_PATH, L"%ls\\bad.txt", wfolder);
	write_file(ok, "one\n@f3 end code=0\n");
	write_file(bad, "two\n@f3 end code=3\n");
	WideCharToMultiByte(CP_UTF8, 0, ok, -1, uok, sizeof(uok), NULL, NULL);
	WideCharToMultiByte(CP_UTF8, 0, bad, -1, ubad, sizeof(ubad), NULL,
		NULL);

	memset(&p, 0, sizeof(p));
	argv[0] = uok;
	plan_step(&p, "replay", 1, argv);
	plan_step(&p, "replay", 1, argv);
	reset(ACT_NONE);
	CHECK(runner_start(win, &p));
	plan_free(&p);
	CHECK(wait_end(30000));
	CHECK(st.steps == 2);
	CHECK(st.step_index[0] == 0 && st.step_index[1] == 1);
	CHECK(st.end_code == 0);
	CHECK(st.lines == 4);

	argv[0] = ubad;
	plan_step(&p, "replay", 1, argv);
	argv[0] = uok;
	plan_step(&p, "replay", 1, argv);
	reset(ACT_NONE);
	CHECK(runner_start(win, &p));
	plan_free(&p);
	CHECK(wait_end(30000));
	CHECK(st.steps == 1 && st.step_code[0] == 3);
	CHECK(st.end_code == 3);
	CHECK(st.lines == 2);

	/* A tool that isn't there. */
	plan_step(&p, "nosuch", 0, argv);
	reset(ACT_NONE);
	CHECK(runner_start(win, &p));
	plan_free(&p);
	CHECK(wait_end(30000));
	CHECK(st.steps == 1 && st.step_code[0] == 64);
	DeleteFileW(ok);
	DeleteFileW(bad);
}

int main(void)
{
	wchar_t exe[MAX_PATH];

	printf("test_runner\n");
	GetFullPathNameW(APP_EXE, MAX_PATH, exe, NULL);
	runner_set_exe(exe);
	make_window();
	make_folder();
	test_steps();
	test_replay();
	test_speed();
	test_stop();
	test_abandon();
	test_kill();
	RemoveDirectoryW(wfolder);
	DestroyWindow(win);
	return check_report();
}
