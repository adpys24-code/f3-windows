/* f3speed's file I/O on Linux: O_DIRECT | O_DSYNC, with one thread per slot
 * so that several requests can be in flight.
 */

#define _GNU_SOURCE

#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

#include "libspeedio.h"

#ifndef O_DIRECT
#error "f3speed needs O_DIRECT"
#endif

enum slot_state { SLOT_IDLE, SLOT_QUEUED, SLOT_DONE };

struct sio_slot {
	struct sio	*f;
	pthread_t	thread;
	enum slot_state	state;
	bool		write;
	void		*buf;
	size_t		len;
	uint64_t	off;
	uint64_t	us;
	int		rc;
};

struct sio {
	int		fd;
	char		*path;
	unsigned int	depth, n_threads, n_busy;
	bool		quit;
	pthread_mutex_t	mutex;
	pthread_cond_t	cond;
	struct sio_slot	slot[SIO_MAX_DEPTH];
	/* Finished slots, oldest first. */
	unsigned int	done[SIO_MAX_DEPTH];
	unsigned int	n_done;
};

static uint64_t now_us(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

/* The whole request, or a negative errno. */
static int do_io(int fd, bool write, char *buf, size_t len, uint64_t off)
{
	while (len > 0) {
		ssize_t n = write ? pwrite(fd, buf, len, off)
			: pread(fd, buf, len, off);

		if (n < 0) {
			if (errno == EINTR)
				continue;
			return -errno;
		}
		if (n == 0)
			return -EIO;
		buf += n;
		len -= n;
		off += n;
	}
	return 0;
}

static void *slot_thread(void *arg)
{
	struct sio_slot *s = arg;
	struct sio *f = s->f;

	pthread_mutex_lock(&f->mutex);
	for (;;) {
		uint64_t t0;
		int rc;

		while (s->state != SLOT_QUEUED && !f->quit)
			pthread_cond_wait(&f->cond, &f->mutex);
		if (f->quit)
			break;
		pthread_mutex_unlock(&f->mutex);

		t0 = now_us();
		rc = do_io(f->fd, s->write, s->buf, s->len, s->off);
		s->us = now_us() - t0;

		pthread_mutex_lock(&f->mutex);
		s->rc = rc;
		s->state = SLOT_DONE;
		f->done[f->n_done++] = s - f->slot;
		pthread_cond_broadcast(&f->cond);
	}
	pthread_mutex_unlock(&f->mutex);
	return NULL;
}

static void stop_threads(struct sio *f)
{
	unsigned int i;

	pthread_mutex_lock(&f->mutex);
	f->quit = true;
	pthread_cond_broadcast(&f->cond);
	pthread_mutex_unlock(&f->mutex);
	for (i = 0; i < f->n_threads; i++)
		pthread_join(f->slot[i].thread, NULL);
}

struct sio *sio_open(const char *path, unsigned int depth, int *err)
{
	struct sio *f;
	unsigned int i;
	int rc;

	assert(depth >= 1 && depth <= SIO_MAX_DEPTH);
	f = calloc(1, sizeof(*f));
	if (!f) {
		*err = ENOMEM;
		return NULL;
	}
	f->depth = depth;
	f->path = strdup(path);
	if (!f->path) {
		*err = ENOMEM;
		goto f;
	}

	f->fd = open(path, O_RDWR | O_CREAT | O_TRUNC | O_DIRECT | O_DSYNC,
		0644);
	if (f->fd < 0) {
		*err = errno;
		goto path;
	}

	pthread_mutex_init(&f->mutex, NULL);
	pthread_cond_init(&f->cond, NULL);
	for (i = 0; i < depth; i++) {
		f->slot[i].f = f;
		rc = pthread_create(&f->slot[i].thread, NULL, slot_thread,
			&f->slot[i]);
		if (rc) {
			*err = rc;
			goto threads;
		}
		f->n_threads++;
	}
	return f;

threads:
	stop_threads(f);
	pthread_cond_destroy(&f->cond);
	pthread_mutex_destroy(&f->mutex);
	close(f->fd);
	unlink(path);
path:
	free(f->path);
f:
	free(f);
	return NULL;
}

int sio_submit(struct sio *f, bool write, void *buf, size_t len,
	uint64_t off, unsigned int slot)
{
	struct sio_slot *s = &f->slot[slot];

	assert(slot < f->depth);
	pthread_mutex_lock(&f->mutex);
	assert(s->state == SLOT_IDLE);
	s->write = write;
	s->buf = buf;
	s->len = len;
	s->off = off;
	s->state = SLOT_QUEUED;
	f->n_busy++;
	pthread_cond_broadcast(&f->cond);
	pthread_mutex_unlock(&f->mutex);
	return 0;
}

int sio_wait(struct sio *f, unsigned int *slot, uint64_t *us)
{
	struct sio_slot *s;
	int rc;

	pthread_mutex_lock(&f->mutex);
	if (f->n_busy == 0) {
		pthread_mutex_unlock(&f->mutex);
		return -EINVAL;
	}
	while (f->n_done == 0)
		pthread_cond_wait(&f->cond, &f->mutex);
	*slot = f->done[0];
	memmove(f->done, f->done + 1, --f->n_done * sizeof(f->done[0]));
	s = &f->slot[*slot];
	s->state = SLOT_IDLE;
	f->n_busy--;
	*us = s->us;
	rc = s->rc;
	pthread_mutex_unlock(&f->mutex);
	return rc;
}

int sio_flush(struct sio *f)
{
	assert(f->n_busy == 0);
	return fdatasync(f->fd) ? -errno : 0;
}

int sio_close(struct sio *f, bool remove)
{
	int ret = 0;

	assert(f->n_busy == 0);
	stop_threads(f);
	pthread_cond_destroy(&f->cond);
	pthread_mutex_destroy(&f->mutex);
	if (close(f->fd))
		ret = -errno;
	if (remove && unlink(f->path) && !ret)
		ret = -errno;
	free(f->path);
	free(f);
	return ret;
}

uint64_t sio_free_bytes(const char *folder)
{
	struct statvfs vfs;
	struct stat st;
	uint64_t free_bytes = 0;
	char *path = sio_test_path(folder);

	if (!statvfs(folder, &vfs))
		free_bytes = (uint64_t)vfs.f_bavail * vfs.f_frsize;
	if (path && !stat(path, &st) && S_ISREG(st.st_mode))
		free_bytes += st.st_size;
	free(path);
	return free_bytes;
}

/* Not told on Linux and macOS: a write past the limit fails with EFBIG,
 * which f3speed reports.
 */
uint64_t sio_max_file_bytes(const char *folder)
{
	(void)folder;
	return 0;
}
