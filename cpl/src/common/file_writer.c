/* file_writer.h. Event-driven writer with a short batch window: sleeps on a condvar while empty
 * (zero idle wake-ups), coalesces small log lines for up to BATCH_NS before writing (waking early
 * when fill reaches thresh, on flush, or on close), and never signals per line while draining. */
#include "file_writer.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>

#define CPL_LOG_TURN_FD
#include "log_turn.h"

#define BATCH_NS 200000000L
#define CHUNK 16384u

enum { WAIT_NONE = 0, WAIT_EMPTY = 1, WAIT_BATCH = 2 };

struct cp_fw {
    int fd;
    pthread_t thread;
    pthread_mutex_t lock;          /* head, tail, wait_state, flush_*, quit, limited, stats */
    pthread_cond_t cond;           /* writer wakeup (CLOCK_MONOTONIC) */
    pthread_cond_t drained;        /* flush callers */
    char *buf;
    size_t cap;
    size_t thresh;                 /* early wake threshold during batch window */
    size_t head, tail;             /* bytes put / written, both only grow */
    size_t flush_target;
    int wait_state;
    int flush_req;
    int flush_waiters;
    int quit;
    const char *limited;           /* cp_fw_limit */
    struct cp_fw_stats st;
};

static unsigned long long now_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned long long)t.tv_sec * 1000000u + (unsigned long long)t.tv_nsec / 1000u;
}

/* Writer thread only; called and returned with w->lock held. */
static void drain_locked(struct cp_fw *w)
{
    int wrote = 0;
    for (;;) {
        size_t n = w->head - w->tail, o, done = 0;
        int err = 0, had_err = w->st.err;
        unsigned long long t0;
        if (!n) {
            const char *path = w->limited;
            if (!wrote || !path || had_err)
                return;
            wrote = 0;
            pthread_mutex_unlock(&w->lock);
            cpl_log_turn(w->fd, path);     /* all is written: at the end of a line */
            pthread_mutex_lock(&w->lock);
            continue;                      /* what was put meanwhile */
        }
        wrote = 1;
        o = w->tail % w->cap;
        if (n > w->cap - o)
            n = w->cap - o;
        if (n > CHUNK)
            n = CHUNK;
        pthread_mutex_unlock(&w->lock);
        t0 = now_us();
        while (done < n && !had_err) {
            ssize_t k = write(w->fd, w->buf + o + done, n - done);
            if (k > 0)
                done += (size_t)k;
            else if (k == 0 || errno != EINTR) {
                err = k ? errno : ENOSPC;
                break;
            }
        }
        t0 = now_us() - t0;
        pthread_mutex_lock(&w->lock);
        if (t0 > w->st.write_max_us)
            w->st.write_max_us = (unsigned)t0;
        if (err)
            w->st.err = err;       /* from here on everything is thrown away */
        w->tail += n;
    }
}

static void *writer_main(void *arg)
{
    struct cp_fw *w = arg;
    pthread_mutex_lock(&w->lock);
    for (;;) {
        size_t avail = w->head - w->tail;
        if (!avail) {
            if (w->flush_req && w->tail >= w->flush_target)
                w->flush_req = 0;
            if (w->flush_waiters)
                pthread_cond_broadcast(&w->drained);
            if (w->quit)
                break;
            w->wait_state = WAIT_EMPTY;
            pthread_cond_wait(&w->cond, &w->lock);
            w->wait_state = WAIT_NONE;
            continue;
        }
        if (!w->quit && !w->flush_req && avail < w->thresh) {
            struct timespec ts;
            clock_gettime(CLOCK_MONOTONIC, &ts);
            ts.tv_nsec += BATCH_NS;
            if (ts.tv_nsec >= 1000000000L) {
                ts.tv_sec++;
                ts.tv_nsec -= 1000000000L;
            }
            w->wait_state = WAIT_BATCH;
            while (!w->quit && !w->flush_req && (w->head - w->tail) < w->thresh) {
                if (pthread_cond_timedwait(&w->cond, &w->lock, &ts) == ETIMEDOUT)
                    break;
            }
            w->wait_state = WAIT_NONE;
        }
        drain_locked(w);
        if (w->flush_req && w->tail >= w->flush_target)
            w->flush_req = 0;
        if (w->flush_waiters)
            pthread_cond_broadcast(&w->drained);
    }
    pthread_mutex_unlock(&w->lock);
    return NULL;
}

struct cp_fw *cp_fw_open(int fd, size_t cap, int prio)
{
    struct cp_fw *w = calloc(1, sizeof(*w));
    pthread_attr_t a;
    pthread_condattr_t ca;
    struct sched_param sp;
    int rc = -1;
    if (!w || fd < 0 || !cap || !(w->buf = malloc(cap))) {
        free(w);
        return NULL;
    }
    w->fd = fd;
    w->cap = cap;
    w->thresh = cap / 2u < CHUNK ? cap / 2u : CHUNK;
    if (!w->thresh)
        w->thresh = 1;
    pthread_mutex_init(&w->lock, NULL);
    pthread_condattr_init(&ca);
    pthread_condattr_setclock(&ca, CLOCK_MONOTONIC);
    pthread_cond_init(&w->cond, &ca);
    pthread_cond_init(&w->drained, &ca);
    pthread_condattr_destroy(&ca);
    if (prio > 0) {
        memset(&sp, 0, sizeof(sp));
        sp.sched_priority = prio;
        pthread_attr_init(&a);
        pthread_attr_setinheritsched(&a, PTHREAD_EXPLICIT_SCHED);
        pthread_attr_setschedpolicy(&a, SCHED_RR);
        pthread_attr_setschedparam(&a, &sp);
        rc = pthread_create(&w->thread, &a, writer_main, w);
        pthread_attr_destroy(&a);
    }
    if (rc)
        rc = pthread_create(&w->thread, NULL, writer_main, w);
    if (rc) {
        pthread_cond_destroy(&w->drained);
        pthread_cond_destroy(&w->cond);
        pthread_mutex_destroy(&w->lock);
        free(w->buf);
        free(w);
        return NULL;
    }
    return w;
}

void cp_fw_limit(struct cp_fw *w, const char *path)
{
    pthread_mutex_lock(&w->lock);
    w->limited = path;
    pthread_mutex_unlock(&w->lock);
}

int cp_fw_put(struct cp_fw *w, const struct iovec *iov, int k)
{
    size_t total = 0, at;
    int i, rc = -1, wake = 0;
    for (i = 0; i < k; i++)
        total += iov[i].iov_len;
    pthread_mutex_lock(&w->lock);
    if (w->st.err)
        ;
    else if (total > w->cap - (w->head - w->tail)) {
        w->st.refused++;
    } else {
        at = w->head;
        for (i = 0; i < k; i++) {
            const char *p = iov[i].iov_base;
            size_t o = at % w->cap, n = iov[i].iov_len, m = w->cap - o < n ? w->cap - o : n;
            memcpy(w->buf + o, p, m);
            memcpy(w->buf, p + m, n - m);
            at += n;
        }
        w->head = at;
        if (w->head - w->tail > w->st.fill_max)
            w->st.fill_max = w->head - w->tail;
        if (total > 0 && (w->wait_state == WAIT_EMPTY ||
                          (w->wait_state == WAIT_BATCH && (w->head - w->tail) >= w->thresh)))
            wake = 1;
        rc = 0;
    }
    if (wake)
        pthread_cond_signal(&w->cond);
    pthread_mutex_unlock(&w->lock);
    return rc;
}

void cp_fw_flush(struct cp_fw *w)
{
    size_t until;
    pthread_mutex_lock(&w->lock);
    until = w->head;
    if (w->tail < until) {
        if (!w->flush_req || until > w->flush_target)
            w->flush_target = until;
        w->flush_req = 1;
        if (w->wait_state != WAIT_NONE)
            pthread_cond_signal(&w->cond);
        w->flush_waiters++;
        while (w->tail < until && !w->quit)
            pthread_cond_wait(&w->drained, &w->lock);
        w->flush_waiters--;
    }
    pthread_mutex_unlock(&w->lock);
}

int cp_fw_is_file(struct cp_fw *w, const char *path)
{
    struct stat a, b;
    return w && fstat(w->fd, &a) == 0 && stat(path, &b) == 0 && a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}

void cp_fw_close(struct cp_fw *w)
{
    if (!w)
        return;
    pthread_mutex_lock(&w->lock);
    w->quit = 1;
    if (w->wait_state != WAIT_NONE)
        pthread_cond_signal(&w->cond);
    pthread_mutex_unlock(&w->lock);
    pthread_join(w->thread, NULL);
    close(w->fd);
    pthread_cond_destroy(&w->drained);
    pthread_cond_destroy(&w->cond);
    pthread_mutex_destroy(&w->lock);
    free(w->buf);
    free(w);
}

void cp_fw_get_stats(struct cp_fw *w, struct cp_fw_stats *s, int reset)
{
    pthread_mutex_lock(&w->lock);
    *s = w->st;
    if (reset) {
        w->st.refused = 0;
        w->st.write_max_us = 0;
        w->st.fill_max = 0;
    }
    pthread_mutex_unlock(&w->lock);
}
