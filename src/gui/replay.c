#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "libstop.h"
#include "mrparse.h"
#include "replay.h"

#define SPEED_OPT	"--replay-speed="
#define STOPPED_CODE	130

static int usage(void)
{
	fprintf(stderr, "Usage: --tool replay FILE [--replay-speed=N]\n"
		"N lines a second; 0, the default, all at once\n");
	return 64;
}

/* The line's "@f3 end" code, if it has one. */
static void end_code(const char *line, int *code)
{
	struct ev_line ev;
	uint64_t v;

	if (ev_parse(line, &ev) && !strcmp(ev.event, "end") &&
			ev_get_u64(&ev, "code", &v) && v <= 255)
		*code = (int)v;
}

int replay_main(int argc, char **argv)
{
	static char line[8192];
	const char *path = NULL;
	unsigned long speed = 0, lines = 0;
	wchar_t wpath[MAX_PATH * 4];
	ULONGLONG start, due, now;
	bool at_start = true, ended;
	char *end;
	size_t len;
	int i, code = 0;
	FILE *f;

	for (i = 1; i < argc; i++) {
		if (!strncmp(argv[i], SPEED_OPT, strlen(SPEED_OPT))) {
			speed = strtoul(argv[i] + strlen(SPEED_OPT), &end, 10);
			if (*end || end == argv[i] + strlen(SPEED_OPT))
				return usage();
		} else if (!path) {
			path = argv[i];
		} else {
			return usage();
		}
	}
	if (!path)
		return usage();
	if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath,
			sizeof(wpath) / sizeof(wpath[0])) ||
			!(f = _wfopen(wpath, L"rb"))) {
		fprintf(stderr, "Can't open %s\n", path);
		return 1;
	}

	stop_init(true);
	start = GetTickCount64();
	while (fgets(line, sizeof(line), f)) {
		if (stop_requested()) {
			if (!at_start)
				putchar('\n');
			printf("@f3 end code=%d\n", STOPPED_CODE);
			code = STOPPED_CODE;
			break;
		}
		len = strlen(line);
		ended = len && line[len - 1] == '\n';
		if (ended)
			line[--len] = '\0';
		if (ended && len && line[len - 1] == '\r')
			line[--len] = '\0';
		if (at_start)
			end_code(line, &code);
		fputs(line, stdout);
		at_start = ended;
		if (!ended)
			continue;
		putchar('\n');
		if (!speed)
			continue;
		fflush(stdout);
		lines++;
		due = start + (ULONGLONG)lines * 1000 / speed;
		now = GetTickCount64();
		if (due > now)
			Sleep((DWORD)(due - now));
	}
	if (!at_start)
		putchar('\n');
	fclose(f);
	fflush(stdout);
	return code;
}
