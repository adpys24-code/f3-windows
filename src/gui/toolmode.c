#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "replay.h"
#include "toolmode.h"
#include "win/compat.h"

/* Each tool's source is compiled a second time for the app with
 * -Dmain=<tool>_main -Dargp_program_version=<tool>_version (see gui.mk).
 */
#define TOOL(name)						\
	int name##_main(int argc, char **argv);			\
	extern const char *name##_version;

TOOL(f3write)
TOOL(f3read)
TOOL(f3probe)
TOOL(f3brew)
TOOL(f3fix)
TOOL(f3speed)

/* argp prints the running tool's version from here. */
const char *argp_program_version;

static const struct tool {
	const char		*name;
	int			(*main)(int argc, char **argv);
	const char *const	*version;
} tools[] = {
	{"f3write",	f3write_main,	&f3write_version},
	{"f3read",	f3read_main,	&f3read_version},
	{"f3probe",	f3probe_main,	&f3probe_version},
	{"f3brew",	f3brew_main,	&f3brew_version},
	{"f3fix",	f3fix_main,	&f3fix_version},
	{"f3speed",	f3speed_main,	&f3speed_version},
};

int toolmode_main(int argc, char **argv)
{
	const struct tool *tool = NULL;
	char **targv;
	int i, n = 0;

	if (argc < 3) {
		fprintf(stderr, "Usage: %s --tool TOOL [ARGS...]\n",
			getprogname());
		return 64;
	}
	if (!strcmp(argv[2], "replay"))
		return replay_main(argc - 2, argv + 2);
	for (i = 0; i < (int)(sizeof(tools) / sizeof(tools[0])); i++)
		if (!strcmp(argv[2], tools[i].name))
			tool = &tools[i];
	if (!tool) {
		fprintf(stderr, "Unknown tool `%s'; the tools are f3write, f3read, f3probe, f3brew, f3fix and f3speed\n",
			argv[2]);
		return 64;
	}

	targv = malloc((argc + 1) * sizeof(*targv));
	if (!targv) {
		fprintf(stderr, "Out of memory\n");
		return 1;
	}
	targv[n++] = argv[2];
	targv[n++] = "--machine-readable";
	targv[n++] = "--stop-from-stdin";
	for (i = 3; i < argc; i++)
		targv[n++] = argv[i];
	targv[n] = NULL;

	setprogname(tool->name);
	argp_program_version = *tool->version;
	return tool->main(n, targv);
}
