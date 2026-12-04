#ifndef HEADER_GUI_TOOLMODE_H
#define HEADER_GUI_TOOLMODE_H

/* Tool mode: `f3-windows.exe --tool <name> <args>' runs one of the six
 * tools with --machine-readable --stop-from-stdin and no window. The app
 * runs a copy of itself this way for each step. The replay pseudo-tool
 * (replay.h) runs the same way.
 *
 * @argv[1] is "--tool". Returns the tool's exit code, or 64 for a tool
 * that doesn't exist.
 */
int toolmode_main(int argc, char **argv);

#endif	/* HEADER_GUI_TOOLMODE_H */
