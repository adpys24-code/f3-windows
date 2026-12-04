#define _POSIX_C_SOURCE 200112L
#define _XOPEN_SOURCE 600

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "libfileio.h"
#include "libfile.h"

int fio_open_read(const char *path)
{
	int fd;

#ifdef __CYGWIN__
	/* We don't need write access, but some kernels require that
	 * the file descriptor passed to fdatasync(2) to be writable.
	 */
	fd = open(path, O_RDWR);
#else
	fd = open(path, O_RDONLY);
#endif
	if (fd < 0)
		return -1;

	/* If the kernel follows our advice, f3read won't ever read from cache
	 * even when testing small memory cards without a remount, and
	 * we should have a better reading-speed measurement.
	 */
	if (fdatasync(fd) < 0) {
		int saved_errno = errno;
		/* The issue https://github.com/AltraMayor/f3/issues/211
		 * motivated the warning below.
		 */
		printf("\nWARNING:\nThe operating system returned errno=%i for fdatasync(): %s\nThis error is unexpected and you may find more information on the log of the kernel (e.g. command dmesg(1) on Linux).\n\n",
			saved_errno, strerror(saved_errno));
		exit(saved_errno);
	}
	if (posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED) ||
			/* Help the kernel to help us. */
			posix_fadvise(fd, 0, 0, POSIX_FADV_SEQUENTIAL)) {
		close(fd);
		errno = EIO;
		return -1;
	}
	return fd;
}

ssize_t fio_read(int fd, void *buf, size_t len)
{
	return read(fd, buf, len);
}

ssize_t fio_write(int fd, const void *buf, size_t len)
{
	return write(fd, buf, len);
}

int fio_flush_written(int fd)
{
	/* Push data to drive and tip the kernel. */
	if (fdatasync(fd) < 0)
		return errno;
	return posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED);
}
