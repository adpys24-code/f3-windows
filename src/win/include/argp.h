#ifndef HEADER_WIN_ARGP_H
#define HEADER_WIN_ARGP_H

/* Windows doesn't have argp.
 * This is the subset of GNU argp that F3 uses: a table of options,
 * a parser function, the keys ARGP_KEY_INIT, ARGP_KEY_ARG,
 * ARGP_KEY_NO_ARGS, ARGP_KEY_END, ARGP_KEY_SUCCESS, and ARGP_KEY_FINI,
 * argp_error(), argp_usage(), and the automatic options --help, --usage,
 * and --version.
 * Not supported: children, help filters, flags of argp_parse(),
 * and the option flags OPTION_ALIAS, OPTION_DOC, and OPTION_NO_USAGE.
 */

#include <stdio.h>
#include <errno.h>

#ifndef __error_t_defined
typedef int error_t;
#define __error_t_defined 1
#endif

/* Flags of struct argp_option. */
#define OPTION_ARG_OPTIONAL	0x1
#define OPTION_HIDDEN		0x2

struct argp_option {
	const char	*name;
	int		key;
	const char	*arg;
	int		flags;
	const char	*doc;
	int		group;
};

struct argp_state;

typedef error_t (*argp_parser_t)(int key, char *arg,
	struct argp_state *state);

struct argp {
	const struct argp_option	*options;
	argp_parser_t			parser;
	const char			*args_doc;
	const char			*doc;

	/* The fields below are not supported, and must be NULL. */
	const void			*children;
	char *(*help_filter)(int key, const char *text, void *input);
	const char			*argp_domain;
};

struct argp_state {
	const struct argp	*root_argp;
	int			argc;
	char			**argv;
	int			next;
	unsigned int		flags;
	unsigned int		arg_num;
	void			*input;
	const char		*name;
};

#define ARGP_KEY_ARG		0
#define ARGP_KEY_END		0x1000001
#define ARGP_KEY_NO_ARGS	0x1000002
#define ARGP_KEY_INIT		0x1000003
#define ARGP_KEY_SUCCESS	0x1000004
#define ARGP_KEY_FINI		0x1000007

#define ARGP_ERR_UNKNOWN	E2BIG

/* Defined by the program; printed by option --version. */
extern const char *argp_program_version;

error_t argp_parse(const struct argp *argp, int argc, char **argv,
	unsigned int flags, int *arg_index, void *input);

void argp_error(const struct argp_state *state, const char *fmt, ...)
	__attribute__((noreturn))
	__attribute__((format(__MINGW_PRINTF_FORMAT, 2, 3)));

void argp_usage(const struct argp_state *state)
	__attribute__((noreturn));

#endif	/* HEADER_WIN_ARGP_H */
