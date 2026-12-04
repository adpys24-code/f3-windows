#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <ctype.h>
#include <stdarg.h>
#include <assert.h>
#include <argp.h>

#include "compat.h"

/* Exit status of usage errors; it's EX_USAGE of <sysexits.h>. */
#define EXIT_USAGE	64

/* Layout of the help, the same as GNU argp's. */
#define SHORT_COL	2
#define LONG_COL	6
#define DOC_COL		29
#define RIGHT_MARGIN	79

/* Keys of the automatic options. */
#define KEY_HELP	'?'
#define KEY_USAGE	(-3)
#define KEY_VERSION	'V'

static const struct argp_option default_options[] = {
	{"help",	KEY_HELP,	NULL,	0,
		"Give this help list",			-1},
	{"usage",	KEY_USAGE,	NULL,	0,
		"Give a short usage message",		0},
	{"version",	KEY_VERSION,	NULL,	0,
		"Print program version",		0},
	{ 0 }
};

static inline bool is_end(const struct argp_option *opt)
{
	return !opt->name && !opt->key && !opt->doc;
}

/* An entry of the table of options is either an option or a header. */
static inline bool is_option(const struct argp_option *opt)
{
	return opt->name || opt->key;
}

static inline bool has_short(const struct argp_option *opt)
{
	return opt->key > 0 && opt->key < 128 && isprint(opt->key);
}

static inline bool requires_arg(const struct argp_option *opt)
{
	return opt->arg && !(opt->flags & OPTION_ARG_OPTIONAL);
}

/*
 *	Output
 */

/* Print @text starting at column @col, and wrap lines to fit
 * RIGHT_MARGIN; continuation lines start at column @indent.
 * Return the column after the last character printed.
 */
static int print_wrapped(FILE *f, const char *text, int col, int indent)
{
	const char *p = text;

	while (*p) {
		const char *word_end;
		int len;

		if (*p == '\n') {
			fputc('\n', f);
			fprintf(f, "%*s", indent, "");
			col = indent;
			p++;
			continue;
		}
		if (*p == ' ') {
			p++;
			continue;
		}

		word_end = p;
		while (*word_end && *word_end != ' ' && *word_end != '\n')
			word_end++;
		len = word_end - p;

		if (col > indent) {
			if (col + 1 + len > RIGHT_MARGIN) {
				fprintf(f, "\n%*s", indent, "");
				col = indent;
			} else {
				fputc(' ', f);
				col++;
			}
		}
		fwrite(p, 1, len, f);
		col += len;
		p = word_end;
	}
	return col;
}

static void print_try_help(FILE *f, const char *name)
{
	fprintf(f, "Try `%s --help' or `%s --usage' for more information.\n",
		name, name);
}

struct help_entry {
	const struct argp_option	*opt;
	int				group;
	unsigned int			index;
};

/* Non-negative groups come first in increasing order,
 * then negative groups also in increasing order.
 */
static int group_cmp(int g1, int g2)
{
	if ((g1 < 0) != (g2 < 0))
		return g1 < 0 ? 1 : -1;
	return g1 - g2;
}

/* Letter used to sort options alphabetically. */
static int sort_letter(const struct argp_option *opt)
{
	if (has_short(opt) && isalnum(opt->key))
		return opt->key;
	return opt->name ? opt->name[0] : opt->key;
}

static int help_entry_cmp(const void *p1, const void *p2)
{
	const struct help_entry *e1 = p1, *e2 = p2;
	int l1, l2, ret;

	ret = group_cmp(e1->group, e2->group);
	if (ret)
		return ret;

	l1 = sort_letter(e1->opt);
	l2 = sort_letter(e2->opt);
	if (tolower(l1) != tolower(l2))
		return tolower(l1) - tolower(l2);
	/* Lowercase before uppercase. */
	if (l1 != l2)
		return islower(l1) ? -1 : 1;

	/* Keep the original order. */
	return (int)e1->index - (int)e2->index;
}

/* Add the visible options of @options to @entries.
 * An option of group zero is in the group of the previous option.
 */
static unsigned int collect_entries(const struct argp_option *options,
	struct help_entry *entries, unsigned int n)
{
	const struct argp_option *opt;
	int group = 0;

	for (opt = options; !is_end(opt); opt++) {
		if (opt->group)
			group = opt->group;
		if (!is_option(opt) || (opt->flags & OPTION_HIDDEN))
			continue;
		entries[n].opt = opt;
		entries[n].group = group;
		entries[n].index = n;
		n++;
	}
	return n;
}

static unsigned int count_options(const struct argp_option *options)
{
	unsigned int n = 0;
	while (!is_end(&options[n]))
		n++;
	return n;
}

static void print_option(FILE *f, const struct argp_option *opt)
{
	int col;

	col = fprintf(f, "%*s", SHORT_COL, "");
	if (has_short(opt)) {
		col += fprintf(f, "-%c", opt->key);
		if (opt->name)
			col += fprintf(f, ", ");
		else if (opt->arg)
			col += fprintf(f, (opt->flags & OPTION_ARG_OPTIONAL)
				? "[%s]" : " %s", opt->arg);
	} else {
		col += fprintf(f, "%*s", LONG_COL - SHORT_COL, "");
	}
	if (opt->name) {
		col += fprintf(f, "--%s", opt->name);
		if (opt->arg)
			col += fprintf(f, (opt->flags & OPTION_ARG_OPTIONAL)
				? "[=%s]" : "=%s", opt->arg);
	}

	if (opt->doc && *opt->doc) {
		if (col + 2 > DOC_COL) {
			fputc('\n', f);
			col = 0;
		}
		fprintf(f, "%*s", DOC_COL - col, "");
		print_wrapped(f, opt->doc, DOC_COL, DOC_COL);
	}
	fputc('\n', f);
}

static bool any_option_has_arg(const struct argp_option *options)
{
	const struct argp_option *opt;
	for (opt = options; !is_end(opt); opt++)
		if (is_option(opt) && !(opt->flags & OPTION_HIDDEN) &&
				opt->arg)
			return true;
	return false;
}

static void print_help(FILE *f, const struct argp_state *state)
{
	const struct argp *argp = state->root_argp;
	const struct argp_option *options = argp->options;
	unsigned int n_user = options ? count_options(options) : 0;
	unsigned int n_default = count_options(default_options);
	struct help_entry *entries;
	unsigned int i, n = 0;

	entries = malloc((n_user + n_default) * sizeof(*entries));
	assert(entries);
	if (options)
		n = collect_entries(options, entries, n);
	n = collect_entries(default_options, entries, n);
	if (!argp_program_version)
		n--;	/* Hide --version; it's the last entry. */
	qsort(entries, n, sizeof(*entries), help_entry_cmp);

	fprintf(f, "Usage: %s [OPTION...]%s%s\n", state->name,
		argp->args_doc ? " " : "",
		argp->args_doc ? argp->args_doc : "");
	if (argp->doc && *argp->doc) {
		print_wrapped(f, argp->doc, 0, 0);
		fputc('\n', f);
	}
	fputc('\n', f);

	for (i = 0; i < n; i++) {
		if (i > 0 && entries[i].group != entries[i - 1].group)
			fputc('\n', f);
		print_option(f, entries[i].opt);
	}
	free(entries);

	if (options && any_option_has_arg(options)) {
		fputc('\n', f);
		print_wrapped(f, "Mandatory or optional arguments to long "
			"options are also mandatory or optional for any "
			"corresponding short options.", 0, 0);
		fputc('\n', f);
	}
}

static int print_usage_item(FILE *f, int col, const char *item)
{
	const int indent = 12;
	int len = strlen(item);
	if (col + 1 + len > RIGHT_MARGIN) {
		fprintf(f, "\n%*s", indent, "");
		col = indent;
	} else {
		fputc(' ', f);
		col++;
	}
	fputs(item, f);
	return col + len;
}

static void print_usage(FILE *f, const struct argp_state *state)
{
	const struct argp *argp = state->root_argp;
	const struct argp_option *tables[] = {argp->options, default_options};
	const struct argp_option *opt;
	char item[256];
	unsigned int t;
	int col, len = 0;

	col = fprintf(f, "Usage: %s", state->name);

	/* Short options without arguments. */
	item[len++] = '[';
	item[len++] = '-';
	for (t = 0; t < 2; t++) {
		if (!tables[t])
			continue;
		for (opt = tables[t]; !is_end(opt); opt++) {
			if (!is_option(opt) || (opt->flags & OPTION_HIDDEN) ||
					!has_short(opt) || opt->arg)
				continue;
			if (opt->key == KEY_VERSION && t == 1 &&
					!argp_program_version)
				continue;
			if (len < (int)sizeof(item) - 2)
				item[len++] = opt->key;
		}
	}
	item[len++] = ']';
	item[len] = '\0';
	if (len > 3)
		col = print_usage_item(f, col, item);

	/* Short options with arguments. */
	if (tables[0]) {
		for (opt = tables[0]; !is_end(opt); opt++) {
			if (!is_option(opt) || (opt->flags & OPTION_HIDDEN) ||
					!has_short(opt) || !opt->arg)
				continue;
			snprintf(item, sizeof(item), "[-%c %s]",
				opt->key, opt->arg);
			col = print_usage_item(f, col, item);
		}
	}

	/* Long options. */
	for (t = 0; t < 2; t++) {
		if (!tables[t])
			continue;
		for (opt = tables[t]; !is_end(opt); opt++) {
			if (!opt->name || (opt->flags & OPTION_HIDDEN))
				continue;
			if (opt->key == KEY_VERSION && t == 1 &&
					!argp_program_version)
				continue;
			if (opt->arg)
				snprintf(item, sizeof(item), "[--%s=%s]",
					opt->name, opt->arg);
			else
				snprintf(item, sizeof(item), "[--%s]",
					opt->name);
			col = print_usage_item(f, col, item);
		}
	}

	if (argp->args_doc)
		print_usage_item(f, col, argp->args_doc);
	fputc('\n', f);
}

/*
 *	Errors
 */

static void usage_error(const struct argp_state *state, const char *fmt, ...)
	__attribute__((noreturn))
	__attribute__((format(__MINGW_PRINTF_FORMAT, 2, 3)));

static void usage_error(const struct argp_state *state, const char *fmt, ...)
{
	va_list ap;

	fflush(stdout);
	fprintf(stderr, "%s: ", state->name);
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
	print_try_help(stderr, state->name);
	exit(EXIT_USAGE);
}

void argp_error(const struct argp_state *state, const char *fmt, ...)
{
	va_list ap;

	fflush(stdout);
	fprintf(stderr, "%s: ", state->name);
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
	print_try_help(stderr, state->name);
	exit(EXIT_USAGE);
}

void argp_usage(const struct argp_state *state)
{
	print_usage(stderr, state);
	exit(EXIT_USAGE);
}

/*
 *	Parsing
 */

static const struct argp_option *find_short(const struct argp_state *state,
	int key)
{
	const struct argp_option *tables[] = {
		state->root_argp->options, default_options};
	const struct argp_option *opt;
	unsigned int t;

	for (t = 0; t < 2; t++) {
		if (!tables[t])
			continue;
		for (opt = tables[t]; !is_end(opt); opt++)
			if (is_option(opt) && has_short(opt) &&
					opt->key == key)
				return opt;
	}
	return NULL;
}

/* Find the option with long name @name, or with a unique abbreviation
 * @name of its long name.
 */
static const struct argp_option *find_long(const struct argp_state *state,
	const char *name, size_t len)
{
	const struct argp_option *tables[] = {
		state->root_argp->options, default_options};
	const struct argp_option *opt, *found = NULL;
	unsigned int t, n_found = 0;

	for (t = 0; t < 2; t++) {
		if (!tables[t])
			continue;
		for (opt = tables[t]; !is_end(opt); opt++) {
			if (!opt->name || strncmp(opt->name, name, len))
				continue;
			if (strlen(opt->name) == len)
				return opt; /* Exact match. */
			if (found != opt) {
				found = opt;
				n_found++;
			}
		}
	}

	if (n_found > 1) {
		usage_error(state, "option '--%.*s' is ambiguous",
			(int)len, name);
	}
	return found;
}

static void run_option(struct argp_state *state,
	const struct argp_option *opt, char *arg, const char *opt_str)
{
	error_t rc;

	if (opt->key == KEY_HELP || opt->key == KEY_USAGE ||
			opt->key == KEY_VERSION) {
		/* Is it an automatic option? */
		const struct argp_option *d;
		for (d = default_options; !is_end(d); d++) {
			if (d != opt)
				continue;
			switch (opt->key) {
			case KEY_HELP:
				print_help(stdout, state);
				break;
			case KEY_USAGE:
				print_usage(stdout, state);
				break;
			case KEY_VERSION:
				if (!argp_program_version)
					usage_error(state,
						"unrecognized option '%s'",
						opt_str);
				printf("%s\n", argp_program_version);
				break;
			}
			exit(0);
		}
	}

	rc = state->root_argp->parser(opt->key, arg, state);
	if (rc == ARGP_ERR_UNKNOWN)
		usage_error(state, "unrecognized option '%s'", opt_str);
	if (rc) {
		fflush(stdout);
		fprintf(stderr, "%s: %s\n", state->name, strerror(rc));
		exit(EXIT_USAGE);
	}
}

static void parse_long(struct argp_state *state, char *str)
{
	char *name = str + 2;	/* Skip "--". */
	char *value = strchr(name, '=');
	size_t len = value ? (size_t)(value - name) : strlen(name);
	const struct argp_option *opt = find_long(state, name, len);

	if (!opt)
		usage_error(state, "unrecognized option '--%.*s'",
			(int)len, name);

	if (value) {
		value++;
		if (!opt->arg)
			usage_error(state,
				"option '--%s' doesn't allow an argument",
				opt->name);
	} else if (requires_arg(opt)) {
		if (state->next >= state->argc)
			usage_error(state,
				"option '--%s' requires an argument",
				opt->name);
		value = state->argv[state->next++];
	}

	run_option(state, opt, value, str);
}

static void parse_short(struct argp_state *state, char *str)
{
	char *p = str + 1;	/* Skip "-". */

	while (*p) {
		const struct argp_option *opt = find_short(state, *p);
		char opt_str[3] = {'-', *p, '\0'};
		char *value = NULL;

		if (!opt)
			usage_error(state, "invalid option -- '%c'", *p);
		p++;

		if (opt->arg) {
			if (*p) {
				value = p;
			} else if (requires_arg(opt)) {
				if (state->next >= state->argc)
					usage_error(state,
						"option requires an argument -- '%c'",
						opt->key);
				value = state->argv[state->next++];
			}
			run_option(state, opt, value, opt_str);
			return;
		}

		run_option(state, opt, NULL, opt_str);
	}
}

/* Call the parser for a key that isn't an option. */
static error_t call_parser(struct argp_state *state, int key, char *arg)
{
	error_t rc = state->root_argp->parser(key, arg, state);
	if (rc && rc != ARGP_ERR_UNKNOWN) {
		fflush(stdout);
		fprintf(stderr, "%s: %s\n", state->name, strerror(rc));
		exit(EXIT_USAGE);
	}
	return rc;
}

error_t argp_parse(const struct argp *argp, int argc, char **argv,
	unsigned int flags, int *arg_index, void *input)
{
	struct argp_state state = {
		.root_argp	= argp,
		.argc		= argc,
		.argv		= argv,
		.next		= 1,
		.flags		= flags,
		.arg_num	= 0,
		.input		= input,
		.name		= getprogname(),
	};
	char **args;
	unsigned int i, n_args = 0;
	bool only_args = false;

	assert(!argp->children && !argp->help_filter);

	args = malloc((argc + 1) * sizeof(*args));
	assert(args);

	call_parser(&state, ARGP_KEY_INIT, NULL);

	/* Like GNU, process all options before the arguments, so options
	 * can come after arguments.
	 */
	while (state.next < argc) {
		char *str = argv[state.next++];

		if (only_args || str[0] != '-' || str[1] == '\0') {
			args[n_args++] = str;
		} else if (!strcmp(str, "--")) {
			only_args = true;
		} else if (str[1] == '-') {
			parse_long(&state, str);
		} else {
			parse_short(&state, str);
		}
	}

	for (i = 0; i < n_args; i++) {
		if (call_parser(&state, ARGP_KEY_ARG, args[i]) ==
				ARGP_ERR_UNKNOWN)
			usage_error(&state, "too many arguments");
		state.arg_num++;
	}
	free(args);

	if (!n_args)
		call_parser(&state, ARGP_KEY_NO_ARGS, NULL);
	call_parser(&state, ARGP_KEY_END, NULL);
	call_parser(&state, ARGP_KEY_SUCCESS, NULL);
	call_parser(&state, ARGP_KEY_FINI, NULL);

	if (arg_index)
		*arg_index = state.next;
	return 0;
}
