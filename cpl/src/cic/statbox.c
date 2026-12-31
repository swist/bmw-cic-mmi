/* The statistics box's part inside HmiMain: counts for the box, and starts and ends its process (statbox.h). */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifdef __QNXNTO__
#include <process.h>
#endif

#include "cpl_paths.h"
#include "statbox.h"

static struct statbox_shared *S;    /* made once, kept for the process: the counting threads may be in it at any time */
static volatile int g_want;
static int g_thread;
static pthread_mutex_t g_box = PTHREAD_MUTEX_INITIALIZER;       /* g_want, g_thread */
static int (*g_log)(const char *);
static volatile int g_again = 1;    /* the next picture has none before it to be measured from */

int statbox_on(void) { return g_want && S; }

void statbox_bytes(unsigned n)
{
    if (statbox_on())
        S->bytes += n;
}

void statbox_flip(long long now_us, int delay_us, int waiting, unsigned lost)
{
    static long long last_us;
    static unsigned last_lost;
    struct statbox_flip *f;
    if (!statbox_on())
        return;
    f = &S->ring[S->flips % STATBOX_RING];
    f->at_ms = (unsigned)(now_us / 1000);
    f->gap_us = g_again ? STATBOX_NO_GAP : (unsigned)(now_us - last_us);
    f->delay_us = delay_us;
    f->waiting = waiting;
    if (!g_again && lost > last_lost)
        S->lost += lost - last_lost;
    g_again = 0;
    last_us = now_us;
    last_lost = lost;
    ++S->flips;
}

void statbox_visible(int visible)
{
    struct timespec t;
    if (!visible)
        g_again = 1;
    if (!S)
        return;
    clock_gettime(CLOCK_MONOTONIC, &t);
    S->visible_ms = (unsigned)t.tv_sec * 1000u + (unsigned)t.tv_nsec / 1000000u;
    S->visible = visible != 0;
}

static void say(const char *text)
{
    char b[120];
    snprintf(b, sizeof b, "statistics box: %s", text);
    if (g_log)
        g_log(b);
}

static int make_shared(void)
{
    struct statbox_shared *s;
    int fd;
    if (S)
        return 0;
    shm_unlink(STATBOX_SHM);        /* an earlier HmiMain's; its box ends when it sees that HmiMain is gone */
    fd = shm_open(STATBOX_SHM, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (fd < 0)
        return -1;
    s = ftruncate(fd, sizeof *s) == 0 ? mmap(NULL, sizeof *s, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
    close(fd);
    if (s == MAP_FAILED)
        return -1;
    memset(s, 0, sizeof *s);
    s->pid = (unsigned)getpid();
    s->magic = STATBOX_MAGIC;
    S = s;
    return 0;
}

static int start_box(void)
{
#ifdef __QNXNTO__
    return spawnl(P_NOWAIT, CPL_STATBOX, CPL_STATBOX, NULL);
#else
    return -1;
#endif
}

static void *run(void *arg)         /* only while the box is wanted */
{
    char b[64];
    int go = make_shared() == 0, pid, st, r;
    (void)arg;
    if (!go)
        say("no shared memory");
    for (;;) {
        pthread_mutex_lock(&g_box);
        if (!go)
            g_want = 0;
        if (!g_want) {
            g_thread = 0;
            pthread_mutex_unlock(&g_box);
            return NULL;
        }
        S->quit = 0;
        S->lost = 0;
        g_again = 1;
        pthread_mutex_unlock(&g_box);
        pid = start_box();
        if (pid <= 0) {
            say("its program could not be started");
            go = 0;
            continue;
        }
        st = 0;
        while ((r = waitpid(pid, &st, 0)) < 0 && errno == EINTR) {}
        if (!S->quit) {
            snprintf(b, sizeof b, "its program ended by itself, status 0x%x", r < 0 ? -1 : st);
            say(b);
            go = 0;
        }
    }
}

static void set(int want)           /* g_box held */
{
    pthread_t t;
    g_want = want;
    if (!want) {
        if (S)
            S->quit = 1;
    } else if (!g_thread) {         /* else run() starts it again when the last one has ended */
        if (pthread_create(&t, NULL, run, NULL) == 0) {
            pthread_detach(t);
            g_thread = 1;
        } else {
            g_want = 0;
        }
    }
}

int statbox_toggle(int (*log)(const char *line))
{
    int on;
    pthread_mutex_lock(&g_box);
    g_log = log;
    set(!g_want);
    on = g_want;
    pthread_mutex_unlock(&g_box);
    return on;
}

void statbox_stop(void)
{
    pthread_mutex_lock(&g_box);
    set(0);
    pthread_mutex_unlock(&g_box);
}
