#ifndef HEADER_TESTS_CAPTURE_H
#define HEADER_TESTS_CAPTURE_H

/* Capture what a test writes to stdout (file descriptor 1) in a file. */

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifdef _WIN32
#include <io.h>
#endif

static int capture_saved_fd = -1;

static inline void capture_begin(const char *path)
{
	int fd;

	fflush(stdout);
	capture_saved_fd = dup(1);
	fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd < 0 || capture_saved_fd < 0) {
		perror("capture_begin");
		exit(2);
	}
	dup2(fd, 1);
	close(fd);
}

static inline void capture_end(void)
{
	fflush(stdout);
	dup2(capture_saved_fd, 1);
	close(capture_saved_fd);
	capture_saved_fd = -1;
}

/* Read the captured file into a buffer that the caller frees. */
static inline char *capture_read(const char *path)
{
	FILE *f = fopen(path, "r");
	char *buf;
	size_t n;

	if (!f)
		return NULL;
	buf = calloc(1, 65536);
	n = fread(buf, 1, 65535, f);
	buf[n] = '\0';
	fclose(f);
	return buf;
}

#endif	/* HEADER_TESTS_CAPTURE_H */
