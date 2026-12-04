#ifndef HEADER_WIN_COMPAT_H
#define HEADER_WIN_COMPAT_H

#include <stdint.h>
#include <wchar.h>

/* Name of the running program without directory and extension,
 * for example, "f3probe".
 */
const char *getprogname(void);

/* Make getprogname() return @name, as the app's tool mode does. */
void setprogname(const char *name);

/* Convert a UTF-8 string to UTF-16; the caller frees the result.
 * Returns NULL and sets errno on failure.
 */
wchar_t *win_wide(const char *utf8);

/* The errno that best describes a Windows error code. */
int win_errno(unsigned long winerr);

/* Order of the bytes per sector of the volume holding @path. */
unsigned int win_sector_order(const char *path);

/* Free bytes available to the caller on the volume holding @path. */
uint64_t win_free_bytes(const char *path);

/* The largest file the file system holding @path takes: 4 GiB - 1 on
 * FAT and FAT32, else 0 for no limit.
 */
uint64_t win_max_file_bytes(const char *path);

#endif	/* HEADER_WIN_COMPAT_H */
