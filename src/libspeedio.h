#ifndef HEADER_LIBSPEEDIO_H
#define HEADER_LIBSPEEDIO_H

/* Unbuffered, write-through file I/O with up to `depth' requests at once,
 * for f3speed. Buffers, lengths and offsets must be multiples of 4 KiB,
 * and buffers aligned to 4 KiB.
 *
 * Backends: speedio_posix.c (O_DIRECT | O_DSYNC, one thread per slot) and
 * win/speedio.c (FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH,
 * overlapped, one event per slot).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define SIO_FILE_NAME	"f3speed.tmp"
#define SIO_MAX_DEPTH	64

struct sio;

/* Create or truncate @path. Returns NULL and sets *@err to an errno on
 * failure. @depth is from 1 to SIO_MAX_DEPTH.
 */
struct sio *sio_open(const char *path, unsigned int depth, int *err);

/* Start a request in the idle @slot. Returns 0 or a negative errno. */
int sio_submit(struct sio *f, bool write, void *buf, size_t len,
	uint64_t off, unsigned int slot);

/* Wait for one request to finish; set its slot and how long it took, in
 * microseconds. Returns 0, or a negative errno when the request failed
 * or moved fewer bytes than asked.
 */
int sio_wait(struct sio *f, unsigned int *slot, uint64_t *us);

/* Push the file to the drive. No request may be in flight. */
int sio_flush(struct sio *f);

/* Close the file, and delete it when @remove. No request may be in flight.
 * Returns 0 or a negative errno.
 */
int sio_close(struct sio *f, bool remove);

/* Free space available to the caller on the volume of @folder, plus the
 * size of any SIO_FILE_NAME in it, which f3speed overwrites.
 */
uint64_t sio_free_bytes(const char *folder);

/* The largest file the file system of @folder holds, as FAT32's
 * 4 GiB - 1; 0 when there's no such limit or it can't be told.
 */
uint64_t sio_max_file_bytes(const char *folder);

/* @folder joined with SIO_FILE_NAME; the caller frees it. NULL without
 * memory.
 */
static inline char *sio_test_path(const char *folder)
{
	size_t len = strlen(folder);
	bool sep = len > 0 && (folder[len - 1] == '/' ||
		folder[len - 1] == '\\');
	char *path = malloc(len + 1 + sizeof(SIO_FILE_NAME));

	if (!path)
		return NULL;
	memcpy(path, folder, len);
	if (!sep)
		path[len++] = '/';
	memcpy(path + len, SIO_FILE_NAME, sizeof(SIO_FILE_NAME));
	return path;
}

#endif	/* HEADER_LIBSPEEDIO_H */
