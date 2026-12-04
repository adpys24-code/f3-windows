#ifndef HEADER_GUI_REPLAY_H
#define HEADER_GUI_REPLAY_H

/* The replay pseudo-tool, for trying the window out and testing it with
 * no drive: `--tool replay <file> [--replay-speed=<n>]' prints a saved
 * run's lines again, n lines a second (0, the default, all at once), and
 * exits with the code of its last "@f3 end" line. Stop works as it does
 * for the tools.
 *
 * @argv[0] is "replay". Returns 64 for a wrong command line.
 */
int replay_main(int argc, char **argv);

#endif	/* HEADER_GUI_REPLAY_H */
