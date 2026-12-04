#ifndef HEADER_LIBFILEIO_H
#define HEADER_LIBFILEIO_H

/* File I/O that keeps the operating system's cache out of the measurements:
 * written data reaches the drive before it's timed, and reads come from the
 * drive, never from the cache.
 */

#include <stddef.h>
#include <sys/types.h>

/* Buffers passed to fio_read() must be aligned to 2^FIO_ALIGN_ORDER bytes. */
#define FIO_ALIGN_ORDER	12

/* Open @path for reading around the cache. Returns -1 and sets errno
 * on failure.
 */
int fio_open_read(const char *path);

/* @len must be a multiple of the sector size. Returns the bytes read,
 * 0 at the end of the file, or -1 with errno set.
 */
ssize_t fio_read(int fd, void *buf, size_t len);

/* Returns the bytes written, or -1 with errno set. */
ssize_t fio_write(int fd, const void *buf, size_t len);

/* Push written data to the drive and drop it from the cache.
 * Returns 0 or an errno.
 */
int fio_flush_written(int fd);

#endif	/* HEADER_LIBFILEIO_H */
