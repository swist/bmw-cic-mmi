/* The stretch by Carmine's 2D engine: l1_quad.h says what for.
 *
 * As a texture (gf_draw_blitscaled) it took 45 to 48 ms in a car with interpolation, with wrong bytes; without, 5 to 6 ms,
 * but wrong bytes at some heights. So rectangles are copied, from one line of the source to one of the destination: 5
 * to 6 ms in the car, all bytes right. gf_draw_blit2 with ARGB8888 on both
 * sides is one BltCopyAlternateP in the list (manual 6.4, 0x0f440000), with a row length of its own for either side. With
 * twice the destination's row length it writes every other line. The added lines are then blended half
 * and half with the source line below (MDR4.BM 1, ALF 0x80, as the driver's own alpha blits). The byte that the chip takes
 * for alpha comes from that line alone: still between the two. No self-test: prepare()
 * shows nothing and takes well under 0.1 s.
 *
 * What the calls do in this car's libraries (devg-carmine.so carmine_ctx_blit 0xc2e0, carmine_ctx_scaled_blit 0xc920 and
 * its textured quad 0xbe40, libgf.so.1), as far as this file relies on it:
 *  - gf_draw_blit2: x2 / y2 inclusive; clipped to both surfaces. Its last ten words in the list: 0xf101010c, 0, then the
 *    command, source address, row length in pixels, y << 16 | x, the same three of the destination, h << 16 | w.
 *    copy_list() takes them only if all ten are right, and writes its own copies over the last eight.
 *  - The command list is still unsent between the call and gf_draw_flush, both under libgf's lock.
 *  - Every drawing is clipped to the context's own surface (gf_context_update 0x69fe), whatever surface it goes to.
 *    So the context's surface is a source, larger than a destination.
 *  - The driver sends a list with libgf's lock held, and first waits, without a limit, until the engine's queue has more
 *    than 37 free words (carmine_next_drawlist 0x15006). If the engine hung, that would keep the lock, and all of the HMI's
 *    drawing, for ever. Only a holder of the lock fills the queue, so q_send() looks at it with the lock held, and does not
 *    draw unless there is room for all it can send.
 * The end of a drawing is seen in memory: a small rectangle in a colour that counts up is drawn after it, in the same
 * list, into rows of the first source that no picture uses. That colour does not arrive in memory as it was given: the
 * driver fills with MDR0.CO = 0 (0x80010300), and then Carmine turns 0xAARRGGBB into 0xRRGGBBAA (manual, FC register). The
 * copies' words are not turned. The count is accepted in each order, until
 * prepare() has seen which one it is.
 *
 * The memory. The driver cuts VRAM into zones (config "memzones"), and libgf gives system memory, with rc 0 and sid -1,
 * when the zone asked for is full; gf_dev_get_meminfo's figure is the sum of all zones, and makes the driver write each
 * zone's free pieces to slog. Seen in all logs of one car before CarPlay's first surface: zone 1 20.2 MB free (19.5 in one
 * piece) and never lower, zone 2 2.0 to 12.1 MB (the HMI's own, and CarPlay's three L1 surfaces of 3.7 MB), zone 6
 * 17.0 MB and never used. So nothing is taken from zone 2 while another will do: k_plan. */
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <sys/mman.h>
#include <sys/types.h>

#include "cp_log.h"
#include "cpl_paths.h"
#include "l1_layer.h"
#include "l1_quad.h"
#include "net/cp_cycles.h"
#include "rgb_mailbox.h"

#undef TAG
#define TAG "l1"

#define Q_ARGB8888 0x1420u           /* GF format; checked by what gf_surface_get_info gives for the rows */
#define Q_SRC_W 1024
#define Q_SRC_H 512
#define Q_TEX_W 640                  /* 1280 pixels of YCbCr 4:2:2 */
#define Q_MARK_W 64
#define Q_MARK_H 16
#define Q_SLICE_H 1024               /* one surface for all sources, this many lines each: */
#define Q_SLICE L1Q_H_MAX
#define Q_SPARE_H 1024               /* 1024 x this, 4 MB, must still be had in the zone in one piece afterwards */
#define Q_STATE_SHM "/cpl.quad"       /* RAM: struct q_state */

#define Q_REG_GCTR 0x28000u          /* BAR3 +: the engine's status, which the driver reads for each list, too */
#define Q_REG(r) ((r) / 4u)            /* the same page; BMW's own register dump reads all of them, reading changes nothing: */
#define Q_REG_VRERR 0x68u            /* bit 0: a word in a list was no command; Carmine goes on after it */
#define Q_REG_CMDERR 0x524u          /* that word */
#define Q_REG_DL_CNT 0x538u          /* words taken from lists; stands still after an error */
#define Q_FIFO_FREE(v) ((v) == 0xffffffffu ? 0u : (v) >> 15 & 0x7fu)
#define Q_FIFO_MIN 48u               /* the driver goes on above 37: four lists of three words are sent without a wait
                                      * (and it has 22 buffers for them, so none that waits is written over) */
#define Q_LISTS 3                    /* as many are ours; the fourth is one the driver may have begun */
#define Q_FIFO_WAIT 37u              /* the driver waits, without a limit, while no more words than that are free */
#define Q_FIFO_MS 20

#define Q_PREP_PRIO 8                /* below HmiMain's executor (9) */
#define Q_FIRST_PRIO 10              /* below USB and network (11): the first drawing may turn out to be the CPU's, 0.5 s */
#define Q_LIVE_PRIO 12               /* the flip thread's, which waits for it */
#define Q_WAIT_MS 120                /* one picture, from the order to the end */
#define Q_FIRST_MS 6                 /* the first look at the marker after that at most */
#define Q_PACE_MS 20                 /* a picture that did not work out is tried again so often */
#define Q_LOG_MS 5000                /* and told about so often */
#define Q_NONE_MS 3000               /* pictures to draw, and none got done for that long, whatever the reason: shown small from
                                      * then on. Before the route's own limits, 4 s (stall_ms) and 8 s (first_ms), which would
                                      * take the picture off the screen (rgb_route.c) */
#define Q_SLOW_MS 400                /* done, but only after that long, */
#define Q_SLOW_MAX 3                 /* so often in a row: two pictures a second are no use, shown small too */
#define Q_GAP_MS 1000                /* no picture was asked for that long: that time starts again */
#define Q_WRONG_MAX 2                /* a picture with wrong bytes is drawn again so often, then shown */
#define Q_FULL_ROW 3                 /* tries in a row without room in the queue: the worker looks whether the engine works */
#define Q_STILL_MS 2000              /* busy, and no word of any list taken for that long: it hangs */
#define Q_LONG_MS 1000               /* a drawing not done by then: q_outcome() looks at the engine itself */
#define Q_HANG_MS 3000               /* and not idle once, nor a word of any list taken since, until then: it hangs */
#define Q_IDLE_N 5                   /* looks in a row, 1 ms apart: idle */
#define Q_EXIT_MS 20                 /* HmiMain is ending: how long for the worker to give libgf's lock back */
#define Q_STATS_MS 5000

struct l1q_api g_l1qapi;

struct q_surf {
    gf_handle h;
    lp_surface_info info;
    uint32_t bus, da;
    volatile uint32_t *px;
    uint32_t len;                    /* mapped at px; 0: part of another one, as is h */
};

/* How a word given as a fill colour arrives in memory. */
enum { ORD_ANY, ORD_SAME, ORD_ROL8, ORD_ROR8 };

enum { J_IDLE, J_ORDER, J_SENT, J_FAILED };

/* q_send(), besides libgf's own (> 0) */
#define E_CPU (-1)                   /* no copy in the list */
#define E_LIST (-2)                  /* one that is not as expected */
#define E_PREV (-3)                  /* the drawing before is not done: the lock was not taken */
#define E_FIFO (-4)                  /* the engine's queue has no room: nothing, or not all, drawn */
#define E_STOP (-5)                  /* no longer wanted: nothing drawn */
#define E_ROOM (-6)                  /* the driver's lists are too short for the copies */
#define E_LOST (-7)                  /* sent, the engine is idle, and the marker did not come */

/* Words that threads (and the signal handler) share without Q.lock. */
#ifdef __QNXNTO__
#define Q_GET(v) (v)                 /* volatile, one CPU */
#define Q_SET(v, x) ((v) = (x))
#define Q_BAR() __asm__ __volatile__("" ::: "memory")
#else
#define Q_GET(v) __atomic_load_n(&(v), __ATOMIC_SEQ_CST)
#define Q_SET(v, x) __atomic_store_n(&(v), (x), __ATOMIC_SEQ_CST)
#define Q_BAR() __atomic_thread_fence(__ATOMIC_SEQ_CST)
#endif

static struct {
    pthread_mutex_t lock;
    pthread_cond_t cond;
    volatile int up;                 /* the worker runs */
    pthread_t tid;                   /* the worker */
    volatile int prep_want, preparing;   /* prepare() is to run, runs */
    volatile int ready;              /* it is done: pictures can be drawn */
    volatile int off;                /* OFF_*: no stretch */
    volatile int look;               /* a picture was not finished, or the engine's queue stays full: the worker looks whether
                                      * the engine works, nothing is drawn meanwhile */
    volatile int inlock;             /* the worker may hold libgf's lock */
    volatile int stop;               /* the process is ending: no more drawing */
    /* made once */
    int objs;
    gf_handle dev, ctx;
    struct q_surf src[L1Q_NSRC], dst[L1Q_NDST];
    int src_h;                       /* lines of a source surface; Q_SLICE_H: all sources are in src[0]'s */
    double eng;                      /* ms for the picture that prepare() drew, 0: none */
    unsigned room_n;                 /* worker: times the driver's list had no room */
    int room_used, room_free;        /* what was in it then */
    uint32_t n;                      /* the marker's count */
    volatile uint32_t sent;          /* worker: that of the last drawing sent, 0 none */
    volatile int order;              /* ORD_*, as prepare() saw it */
    unsigned plan;                   /* k_plan's that is used, from 0 */
    /* the order: written by the flip thread, taken by the worker (lock) */
    volatile int job;
    int jsrc, jdst;
    unsigned jh;
    volatile uint32_t jn;
    uint64_t j_begin, j_locked, j_sent;
    int j_rc;
    uint64_t cpu_us;                 /* the worker's CPU time so far */
    /* flip thread */
    int front;                       /* destination L1 was last given, -1 none */
    unsigned pics;
    volatile int renew;              /* any thread: a new set-up, the counts below start again (q_renew) */
    int ordered;                     /* the flip thread's picture is the worker's order: not failed, not seen done */
    long long bad_ms, call_ms;       /* no picture got done since; the last call of l1_quad_draw() */
    char why[64];                    /* the last reason */
    int failed;                      /* the picture did not work out the last time, at */
    long long fail_ms;
    long long log_ms;                /* that was last told about */
    unsigned fails;                  /* so often since */
    unsigned slow;                   /* pictures in a row that took more than Q_SLOW_MS */
    unsigned full_row;               /* tries in a row without room in the engine's queue */
    unsigned wrong;                  /* the picture had wrong bytes so often */
    struct {
        long long t0;
        unsigned n, shown, wrong, lat_n;
        unsigned gap[4];             /* pictures shown 1, 2, 3, more vsyncs after the last one */
        double eng, eng_min, eng_max, lockw, lock_max, hold, hold_max, lat, lat_max, dsp;
        uint64_t cpu0;
    } st;
    long long shown_ms;
} Q = {.lock = PTHREAD_MUTEX_INITIALIZER, .cond = PTHREAD_COND_INITIALIZER, .front = -1};

#ifndef __QNXNTO__
int (*l1q_test_list)(gf_handle ctx, struct l1q_list *l);
volatile uint32_t *(*l1q_test_map)(uint64_t paddr, uint32_t len);
const char *l1q_test_file = "./quad.state";
const char *l1q_test_mark = "./quad.mark";
volatile uint32_t *l1q_test_gctr;
#define Q_MARK_FILE l1q_test_mark
#else
#define Q_MARK_FILE CPL_STRETCH_MARK
struct l1q_list { uint32_t *base; int *count, *room; };
#endif

static long long q_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000LL + t.tv_nsec / 1000000L;
}

static void q_sleep_ms(int ms)
{
    struct timespec t = {0, ms * 1000000L};
    nanosleep(&t, NULL);
}

static void q_sleep(void) { q_sleep_ms(1); }

static uint64_t q_cpu_us(void)
{
#ifdef CLOCK_THREAD_CPUTIME_ID
    struct timespec t;
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t) == 0)
        return (uint64_t)t.tv_sec * 1000000u + (uint64_t)(t.tv_nsec / 1000);
#endif
    return 0;
}

static double q_dms(uint64_t a, uint64_t b) { return (double)(int64_t)(b - a) / 1e6; }

/* No stretch: until the next set-up, until HmiMain ends. */
enum { OFF_NOT, OFF_SETUP, OFF_GOOD };

/* ---------------- the crash guard ----------------
 * In RAM, gone at a restart of the CIC: whether the worker was drawing when HmiMain ended, which counts, and whether the
 * engine hung. A handler gives the drawing 20 ms to end, and it takes well under 1: what is found here crashed in it, or
 * was stuck in it, or was killed in that very moment. */
struct q_state { uint32_t magic, draw, died, off, sig, who; };
#define Q_MAGIC 0x51554436u          /* counted up with the struct and its meaning */
enum { WHO_NONE, WHO_WORKER, WHO_OTHER };

static struct q_state g_st_none;         /* the RAM cannot be had: good for this process only */
static volatile struct q_state *g_st = &g_st_none;

static void state_map(void)
{
    void *p = MAP_FAILED;
    if (g_st != &g_st_none)
        return;
#ifdef __QNXNTO__
    int fd = shm_open(Q_STATE_SHM, O_RDWR | O_CREAT, 0666);
#else
    int fd = open(l1q_test_file, O_RDWR | O_CREAT, 0666);
#endif
    if (fd >= 0) {
        if (ftruncate(fd, 4096) == 0)
            p = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        close(fd);
    }
    if (p == MAP_FAILED) {
        LOGW(TAG, "quad: no shared memory (errno %d): an end of HmiMain during a drawing will not be known", errno);
        return;
    }
    if (((struct q_state *)p)->magic != Q_MAGIC) {
        memset(p, 0, sizeof(struct q_state));
        ((struct q_state *)p)->magic = Q_MAGIC;
    }
    g_st = p;
}

/* The mark on the hard disk (CPL_STRETCH_MARK): written when the engine was seen to hang, and only then. Nothing else can
 * leave one: no power loss, no crash. The engine is reset by a restart of the CIC, so the mark is good for one start of it,
 * in which the stretch stays off (a CIC that hung at each start would be of no use); it is deleted then, and the start
 * after that tries again. Anything else in that file, as after a write that was cut off, does not count and is deleted. */
#define Q_MARK_TEXT "engine hang\n"
static int mark_put(void)
{
    static const char what[] = Q_MARK_TEXT;
    int fd = open(Q_MARK_FILE, O_WRONLY | O_CREAT | O_TRUNC, 0644), ok;
    if (fd < 0)
        return -1;
    ok = write(fd, what, sizeof what - 1) == (int)sizeof what - 1;
    ok = fsync(fd) == 0 && ok;
    ok = close(fd) == 0 && ok;
    return ok ? 0 : -1;
}

/* 1: the engine hung in the CIC's last start. The mark is gone after this: emptied on the disk first, as the unlink alone may
 * not have got there when the CIC loses its power. One that can be neither emptied nor deleted does not count, or the
 * stretch would be off at every start. */
static int mark_take(void)
{
    char b[64];
    int fd = open(Q_MARK_FILE, O_RDWR), n, gone, wr = fd >= 0;
    if (!wr)
        fd = open(Q_MARK_FILE, O_RDONLY);
    if (fd < 0)
        return 0;
    n = (int)read(fd, b, sizeof b - 1);
    b[n > 0 ? n : 0] = 0;
    gone = wr && ftruncate(fd, 0) == 0 && fsync(fd) == 0;
    close(fd);
    if (unlink(Q_MARK_FILE) == 0) {
        gone = 1;
    } else {
        LOGW(TAG, "quad: %s cannot be deleted (errno %d): %s", Q_MARK_FILE, errno, gone ? "emptied" : "it does not count");
    }
    if (strcmp(b, Q_MARK_TEXT) == 0)
        return gone;
    LOGI(TAG, "quad: %s is not whole: deleted, it does not count", Q_MARK_FILE);
    return 0;
}

/* Worker, once per process, before anything is drawn: 0 go on. */
static int guard_check(void)
{
    state_map();
    if (g_st->draw || g_st->sig)
        LOGW(TAG, "quad: HmiMain ended before: %s, signal %u%s (0: none seen, killed or its exit): %s",
             g_st->draw ? "in a drawing" : "not in a drawing", (unsigned)g_st->sig,
             g_st->who == WHO_WORKER ? " in the stretch's own thread" : g_st->who == WHO_OTHER ? " in another thread" : "",
             g_st->draw ? "counted" : "not counted");
    if (g_st->draw)
        g_st->died++;
    g_st->draw = g_st->sig = g_st->who = 0;
    if (g_st->off) {
        LOGW(TAG, "quad: RESULT: OFF: the engine hung: not used again until the CIC restarts");
        return -1;
    }
    if (mark_take()) {
        g_st->off = 1;
        LOGW(TAG, "quad: RESULT: OFF: the engine hung when the CIC last ran: not used this time, tried again after the next "
                  "restart of the CIC");
        return -1;
    }
    if (g_st->died >= 2) {
        LOGW(TAG, "quad: RESULT: OFF: HmiMain ended %u times in a drawing: not used again until the CIC restarts",
             (unsigned)g_st->died);
        return -1;
    }
    return 0;
}

/* Not while the CIC still runs in which the engine hung: the mark is for its next start, whatever mode is chosen now. */
void l1_quad_unmark(void)
{
    if (access(Q_MARK_FILE, F_OK) != 0)
        return;
    pthread_mutex_lock(&Q.lock);
    if (!Q.up)
        state_map();                     /* else the worker does it */
    if (!Q.up && !g_st->off && unlink(Q_MARK_FILE) == 0)
        LOGI(TAG, "quad: a picture mode without the stretch: the mark of a hang in an earlier start is deleted");
    pthread_mutex_unlock(&Q.lock);
}

/* The process is ending (a signal handler, or exit()): nothing here but what POSIX allows in one. Whoever dies with
 * libgf's lock leaves it locked for all of the HMI. */
void l1_quad_emergency(int sig)
{
    struct timespec t, a, b;
    int err = errno, own;
    if (!Q_GET(Q.up))
        return;
    Q_SET(Q.stop, 1);
    Q_BAR();
    own = pthread_equal(pthread_self(), Q.tid);
    if (sig) {
        g_st->sig = (uint32_t)sig;
        g_st->who = own ? WHO_WORKER : WHO_OTHER;
    }
    clock_gettime(CLOCK_MONOTONIC, &a);
    while (!own && Q_GET(Q.inlock)) {
        clock_gettime(CLOCK_MONOTONIC, &b);
        if ((b.tv_sec - a.tv_sec) * 1000L + (b.tv_nsec - a.tv_nsec) / 1000000L >= Q_EXIT_MS)
            break;
        t.tv_sec = 0;
        t.tv_nsec = 1000000L;
        nanosleep(&t, NULL);
    }
    errno = err;
}

/* ---------------- libgf ---------------- */
static int q_load(void)
{
    void *gf;
    int missing = 0;
    if (g_l1qapi.blit2)
        return 0;
    gf = dlopen("/usr/lib/libgf.so.1", RTLD_NOW);
    if (!gf)
        return -1;
#define SYM(dst, name)                                                                                                 \
    do {                                                                                                               \
        g_l1qapi.dst = (__typeof__(g_l1qapi.dst))dlsym(gf, name);                                                      \
        if (!g_l1qapi.dst) {                                                                                           \
            LOGW(TAG, "quad: %s not found", name);                                                                     \
            missing++;                                                                                                 \
        }                                                                                                              \
    } while (0)
    SYM(dev_attach, "gf_dev_attach");
    SYM(zone, "gf_dev_select_zone");
    SYM(info, "gf_surface_get_info");
    SYM(free, "gf_surface_free");
    SYM(create, "gf_surface_create");
    SYM(ctx_create, "gf_context_create");
    SYM(ctx_surface, "gf_context_set_surface");
    SYM(ctx_filter, "gf_context_set_filter");
    SYM(ctx_fgcolor, "gf_context_set_fgcolor");
    SYM(begin, "gf_draw_begin");
    SYM(rect, "gf_draw_rect");
    SYM(flush, "gf_draw_flush");
    SYM(end, "gf_draw_end");
    SYM(blit2, "gf_draw_blit2");
#undef SYM
    g_l1qapi.meminfo = (__typeof__(g_l1qapi.meminfo))dlsym(gf, "gf_dev_get_meminfo");   /* for the log only */
    if (missing)
        g_l1qapi.blit2 = NULL;
    return missing ? -1 : 0;
}

/* Free VRAM of all zones together, -1 not known. The driver also writes each zone's free pieces to slog. */
static long mem_free(void)
{
    unsigned m[16];
    memset(m, 0, sizeof m);
    return g_l1qapi.meminfo && g_l1qapi.meminfo(Q.dev, m) == 0 ? (long)m[1] : -1;
}

static void surf_free(struct q_surf *s)
{
#ifdef __QNXNTO__
    if (s->px && s->len) {
        unsigned in = s->info.paddr_lo & 4095u;
        munmap_device_memory((char *)s->px - in, s->len + in);
    }
#endif
    if (s->h && s->len)
        g_l1qapi.free(s->h);
    memset(s, 0, sizeof *s);
}

/* A surface in VRAM, from that zone. -1: none, and nothing is kept. */
static int surf_make(struct q_surf *s, int w, int h, int zone, const char *name)
{
    struct cpr_bar b;
    uint64_t pa;
    uint32_t len = (uint32_t)(w * h * 4);
    int rc;
    memset(s, 0, sizeof *s);
    rc = g_l1qapi.zone(Q.dev, zone);
    if (rc == 0)
        rc = g_l1qapi.create(&s->h, Q.dev, w, h, Q_ARGB8888, NULL, 1u | 0x10u /* 2D, contiguous */);
    g_l1qapi.zone(Q.dev, 0);
    if (rc != 0 || !s->h) {
        s->h = NULL;
        LOGI(TAG, "quad: %s surface %dx%d, %u bytes in zone %d: gf_surface_create rc %d", name, w, h, (unsigned)len, zone, rc);
        return -1;
    }
    s->len = len;
    g_l1qapi.info(s->h, &s->info);
    pa = (uint64_t)s->info.paddr_hi << 32 | s->info.paddr_lo;
    cpr_bar2(&b);
    if (!b.valid || pa < b.cpu || pa - b.cpu + len > b.size) {
        LOGI(TAG, "quad: %s surface %dx%d, %u bytes in zone %d: does not fit there (system memory instead: sid %d flags 0x%x "
                  "paddr 0x%llx), given back", name, w, h, (unsigned)len, zone, (int)s->info.sid, s->info.flags,
             (unsigned long long)pa);
        goto bad;
    }
    LOGI(TAG, "quad: %s surface: sid %u %ux%u, %u bytes in zone %d, format 0x%x stride %u flags 0x%x paddr 0x%llx", name,
         s->info.sid, s->info.w, s->info.h, (unsigned)len, zone, s->info.format, s->info.stride, s->info.flags,
         (unsigned long long)pa);
    if (s->info.w != (unsigned)w || s->info.h != (unsigned)h || s->info.stride != (unsigned)w * 4u ||
        pa - b.cpu + len > 0x100000000ull || ((pa - b.cpu) & 63u) || cpr_vram_bus(pa, len, &s->bus) != 0) {
        LOGW(TAG, "quad: %s surface is not as needed (stride %d, 64-byte aligned)", name, w * 4);
        goto bad;
    }
    s->da = (uint32_t)(pa - b.cpu);
#ifdef __QNXNTO__
    {
        unsigned in = (unsigned)pa & 4095u;     /* whole pages, whatever mmap makes of an address within one */
        char *p = mmap_device_memory(NULL, len + in, PROT_READ | PROT_WRITE | PROT_NOCACHE, 0, pa - in);
        if ((void *)p == MAP_FAILED) {
            LOGW(TAG, "quad: %s surface: mmap_device_memory errno %d", name, errno);
            goto bad;
        }
        s->px = (volatile uint32_t *)(void *)(p + in);
    }
#else
    s->px = l1q_test_map(pa, len);
#endif
    return 0;
bad:
    surf_free(s);
    return -1;
}

/* How the surfaces are had, tried in this order; each in one zone, which must have Q_SPARE_H left. */
static const struct { int zone, one; } k_plan[] = {{1, 0}, {1, 1}, {6, 1}, {2, 1}};
static const char *const k_plan_name[2] = {"three source surfaces of 1024x512", "one source surface of 1024x1024 for all three"};

static void surfs_free(void)
{
    int i;
    for (i = 0; i < L1Q_NSRC; i++)
        surf_free(&Q.src[i]);
    for (i = 0; i < L1Q_NDST; i++)
        surf_free(&Q.dst[i]);
}

static int surfs_plan(int zone, int one)
{
    struct q_surf spare;
    int i;
    Q.src_h = one ? Q_SLICE_H : Q_SRC_H;
    for (i = 0; i < (one ? 1 : L1Q_NSRC); i++)
        if (surf_make(&Q.src[i], Q_SRC_W, Q.src_h, zone, "source") != 0)
            return -1;
    for (; i < L1Q_NSRC; i++) {
        uint32_t off = (uint32_t)i * Q_SLICE * L1Q_STRIDE;
        Q.src[i] = Q.src[0];
        Q.src[i].len = 0;
        Q.src[i].bus += off;
        Q.src[i].da += off;
        Q.src[i].px += off / 4u;
    }
    for (i = 0; i < L1Q_NDST; i++)
        if (surf_make(&Q.dst[i], Q_TEX_W, L1_H, zone, "destination") != 0)
            return -1;
    if (surf_make(&spare, Q_SRC_W, Q_SPARE_H, zone, "spare (to see what is left)") != 0)
        return -1;
    surf_free(&spare);
    return 0;
}

/* From k_plan's entry i on; not_in: zones (bits) that are of no use. */
static int surfs_get(unsigned i, unsigned not_in)
{
    for (; i < sizeof k_plan / sizeof k_plan[0]; i++) {
        int one = k_plan[i].one, zone = k_plan[i].zone;
        unsigned need = (one ? Q_SLICE_H : L1Q_NSRC * Q_SRC_H) * L1Q_STRIDE + L1Q_NDST * L1_STRIDE * L1_H;
        if (not_in >> zone & 1u)
            continue;
        LOGI(TAG, "quad: memory plan %u: %s, two destinations, %u bytes in zone %d; free in all zones %ld", i + 1,
             k_plan_name[one], need, zone, mem_free());
        if (surfs_plan(zone, one) == 0) {
            LOGI(TAG, "quad: memory plan %u is used: %u bytes, kept until HmiMain ends if the engine draws there; zone %d has at least %u more in one "
                      "piece, free in all zones %ld", i + 1, need, zone, Q_SPARE_H * L1Q_STRIDE, mem_free());
            Q.plan = i;
            return 0;
        }
        surfs_free();
        LOGI(TAG, "quad: memory plan %u does not fit, all given back; free in all zones %ld", i + 1, mem_free());
    }
    return -1;
}

/* The marker rectangle's last pixel. */
static volatile uint32_t *mark_px(void)
{
    return Q.src[0].px + (Q.src_h - 1) * (L1Q_STRIDE / 4u) + Q_MARK_W - 1;
}

/* The marker's colour for a count of 1 to 0xffff, and as it is in memory. */
static uint32_t mark_color(uint32_t n) { return 0xff00005au | n << 8; }

static uint32_t q_turn(uint32_t c, int order)
{
    return order == ORD_ROL8 ? c << 8 | c >> 24 : order == ORD_ROR8 ? c >> 8 | c << 24 : c;
}

static const char *const k_order[] = {"in no known order", "as given", "turned left by 8 bits (ARGB to RGBA)",
                                      "turned right by 8 bits"};

/* The order in which w is c, ORD_ANY: it is not. */
static int q_order(uint32_t w, uint32_t c)
{
    return w == c ? ORD_SAME : w == q_turn(c, ORD_ROL8) ? ORD_ROL8 : w == q_turn(c, ORD_ROR8) ? ORD_ROR8 : ORD_ANY;
}

/* The drawing with that count is done. */
static int q_done(uint32_t mark)
{
    int o = Q_GET(Q.order);
    uint32_t w = Q_GET(*mark_px());
    return o != ORD_ANY ? w == q_turn(mark_color(mark), o) : q_order(w, mark_color(mark)) != ORD_ANY;
}

static volatile uint32_t *g_gctr;

static int gctr_map(void)
{
#ifdef __QNXNTO__
    struct cpr_bar b;
    void *p;
    cpr_bar3(&b);
    if (!b.valid || b.size < Q_REG_GCTR + 0x1000u)
        return -1;
    p = mmap_device_memory(NULL, 0x1000, PROT_READ | PROT_NOCACHE, 0, b.cpu + Q_REG_GCTR);
    if (p == MAP_FAILED)
        return -1;
    g_gctr = p;
#else
    g_gctr = l1q_test_gctr;
#endif
    return g_gctr ? 0 : -1;
}

static uint32_t q_reg(unsigned r) { return Q_GET(g_gctr[Q_REG(r)]); }

/* The engine's own state, in words for the log. */
struct q_regs { uint32_t gctr, vrerr, cmderr, cnt; };
static void q_regs(struct q_regs *r)
{
    r->gctr = q_reg(0);
    r->vrerr = q_reg(Q_REG_VRERR);
    r->cmderr = q_reg(Q_REG_CMDERR);
    r->cnt = q_reg(Q_REG_DL_CNT);
}

/* Nothing in its queue and nothing being done. */
static int q_eng_idle(uint32_t gctr) { return Q_FIFO_FREE(gctr) == 64u && (gctr & 0x1000u) && (gctr & 3u) != 1u; }

static int q_room(void) { return Q_FIFO_FREE(Q_GET(*g_gctr)) >= Q_FIFO_MIN; }

/* Worker, once per process. They stay, unless prepare() finds them of no use: a flip, the DSP or the engine may be using any
 * of them when a route ends. 0; -1: not now, may be had at the next set-up. */
static int objs_get(void)
{
    unsigned char info[256];
    int rc;
    if (Q.objs)
        return 0;
    if (q_load() != 0) {
        LOGW(TAG, "quad: RESULT: OFF: libgf's drawing calls are not there");
        return -1;
    }
    memset(info, 0, sizeof info);
    rc = Q.dev ? 0 : g_l1qapi.dev_attach(&Q.dev, NULL, info);
    if (rc != 0 || !Q.dev) {
        LOGW(TAG, "quad: RESULT: OFF: gf_dev_attach rc %d", rc);
        return -1;
    }
    if (surfs_get(0, 0) != 0) {
        LOGW(TAG, "quad: RESULT: OFF: its surfaces cannot be had (above); tried again when CarPlay is opened again");
        return -1;
    }
    if (gctr_map() != 0) {
        LOGW(TAG, "quad: RESULT: OFF: the engine's status register cannot be read");
        goto gone;
    }
    rc = Q.ctx ? 0 : g_l1qapi.ctx_create(&Q.ctx);
    if (rc == 0 && Q.ctx)
        rc = g_l1qapi.ctx_surface(Q.ctx, Q.src[0].h);
    if (rc != 0 || !Q.ctx) {
        LOGW(TAG, "quad: RESULT: OFF: no drawing context (rc %d)", rc);
        goto gone;
    }
    g_l1qapi.ctx_filter(Q.ctx, 2);
    *mark_px() = 0;                      /* no count: they start at 1 */
    Q.objs = 1;
    return 0;
gone:                                    /* nothing was drawn yet */
    surfs_free();
    return -1;
}

/* ---------------- the driver's command list ---------------- */
#ifdef __QNXNTO__
/* Whether len bytes at p are mapped (asked once per page range). */
static int q_mapped(const void *p, unsigned len)
{
    static uintptr_t ok[16];
    static unsigned next;
    uintptr_t a = (uintptr_t)p, pg;
    unsigned i;
    if (!a || (a & 3u))
        return 0;
    for (pg = a & ~(uintptr_t)4095; pg < a + len; pg += 4096) {
        off64_t off;
        size_t contig = 0;
        for (i = 0; i < 16; i++)
            if (ok[i] == pg)
                break;
        if (i < 16)
            continue;
        if (mem_offset64((const void *)pg, NOFD, 4096, &off, &contig) != 0)
            return 0;
        ok[next++ % 16] = pg;
    }
    return 1;
}

static int list_get(gf_handle ctx, struct l1q_list *l)
{
    const char *priv;
    if (!q_mapped(ctx, 12))
        return -1;
    priv = *(const char *const *)((const char *)ctx + 8);
    if (!q_mapped(priv + 104, 44))
        return -1;
    l->base = *(uint32_t *const *)(priv + 104);
    l->room = *(int *const *)(priv + 140);
    l->count = *(int *const *)(priv + 144);
    if (!q_mapped(l->room, 4) || !q_mapped(l->count, 4))
        return -1;
    return 0;
}
#else
static int q_mapped(const void *p, unsigned len) { (void)len; return p != NULL; }
static int list_get(gf_handle ctx, struct l1q_list *l) { return l1q_test_list(ctx, l); }
#endif

/* The source line of screen line y; *again: y is an added line, half of that one and half of the next. 240 lines: each is
 * followed by an added one. 320: of screen lines 3 k, + 1, + 2 the middle one is added. */
static unsigned copy_line(unsigned y, unsigned h, int *again)
{
    if (h == L1_H / 2) {
        *again = y % 2;
        return y / 2;
    }
    *again = y % 3 == 1;
    return 2 * (y / 3) + (y % 3 == 2);
}

/* The copies that make h lines L1_H: n lines from source line s on, every ss-th, to every ds-th screen line from d on;
 * blend: half and half with what is there. The blended one is last: over a copy of the line above. */
struct q_rect { unsigned short s, d, n, blend; };
static const struct q_rects { unsigned n, ss, ds; struct q_rect r[4]; } k_rects[2] = {
    {3, 1, 2, {{0, 0, L1_H / 2, 0}, {0, 1, L1_H / 2, 0}, {1, 1, L1_H / 2 - 1, 1}, {0, 0, 0, 0}}},
    {4, 2, 3, {{0, 0, L1_H / 3, 0}, {0, 1, L1_H / 3, 0}, {1, 2, L1_H / 3, 0}, {1, 1, L1_H / 3, 1}}},
};
static const struct q_rects *g_rects;    /* the worker's */

#define COPY_CMD 0x0f440000u         /* BltCopyAlternateP, TopLeft */
#define COPY_KEEP 64                 /* words left in a list for the marker */

/* Between gf_draw_blit2 and the flush, libgf's lock held: the copy just written becomes g_rects' from *at on, as many as fit
 * into this list. lists: 0, or for the first one, whether that many lists will do. 0, or E_*: the list is as the driver left
 * it. */
static int copy_list(int si, int di, unsigned h, unsigned *at, int lists)
{
    int si0 = Q.src[si].len ? si : 0;    /* the surface that was named */
    struct l1q_list l;
    uint32_t *q, *w, sa, da;
    unsigned i = *at, left = g_rects->n - i;
    int n, fit, blend = 0;
    if (list_get(Q.ctx, &l) != 0)
        return E_CPU;
    n = *l.count;
    if (n < 10 || n > 0x100000 || *l.room < 0 || *l.room > 0x100000 || !q_mapped(l.base + (n - 10), 40))
        return E_CPU;
    q = l.base + (n - 10);
    if (q[2] != COPY_CMD)
        return E_CPU;
    if (q[0] != 0xf101010cu || q[1] || q[4] != Q_SRC_W || q[5] || q[7] != Q_TEX_W || q[8] || q[9] != (h << 16 | Q_TEX_W) ||
        q[6] - q[3] != Q.dst[di].da - Q.src[si0].da)
        return E_LIST;
    sa = q[3] + (Q.src[si].da - Q.src[si0].da);
    da = q[6];
    fit = (*l.room + 8 - 6 - COPY_KEEP) / 8;     /* 6: blending on and off */
    Q.room_used = n;
    Q.room_free = *l.room;
    if (lists) {
        int more = (n + *l.room - 2 - 6 - 2 * COPY_KEEP) / 8;    /* in each further list */
        if (fit < 1 || more < 1 || (int)left > fit + (lists - 1) * more)
            return E_ROOM;
    }
    if (fit < 1)
        return E_ROOM;
    if (left > (unsigned)fit)
        left = (unsigned)fit;
    if (!q_mapped(q, (10 + left * 8 + 6) * 4))
        return E_CPU;
    for (w = q + 2; left; left--, i++) {
        const struct q_rect *r = &g_rects->r[i];
        if (r->blend && !blend) {
            blend = 1;
            *w++ = 0xf1010122u;          /* ALF: a half */
            *w++ = 0x80u;
            *w++ = 0xf101010cu;          /* MDR4: BM 1 */
            *w++ = 0x80u;
        }
        *w++ = COPY_CMD;
        *w++ = sa + r->s * L1Q_STRIDE;
        *w++ = g_rects->ss * Q_SRC_W;     /* both at most 4096 */
        *w++ = 0;
        *w++ = da + r->d * L1_STRIDE;
        *w++ = g_rects->ds * Q_TEX_W;
        *w++ = 0;
        *w++ = (uint32_t)r->n << 16 | Q_TEX_W;
    }
    if (blend) {
        *w++ = 0xf101010cu;
        *w++ = 0;
    }
    fit = (int)(w - q) - 10;             /* words more than the driver wrote */
    *l.count = n + fit;
    *l.room -= fit;
    *at = i;
    return 0;
}

/* ---------------- one drawing (worker) ---------------- */
struct q_time { uint64_t begin, locked, called, sent; };   /* sent: the lock is given back */

/* libgf's lock for one drawing, with room in the engine's queue. 0: held, q_leave() gives it back; else E_*, or libgf's
 * error, and it is not. What runs in between is only the drawing: no log line, no wait of ours. */
static int q_enter(struct q_time *t)
{
    int rc, p = 0;
    long long t0 = q_ms();
    t->begin = t->locked = t->called = t->sent = cp_cycles_ns();
    if (Q.sent && !q_done(Q.sent))
        return E_PREV;
    while (!q_room()) {
        if (q_ms() - t0 > Q_FIFO_MS)
            return E_FIFO;
        q_sleep();
    }
    Q_SET(Q.inlock, 1);
    Q_BAR();                             /* then stop is read; l1_quad_emergency() the other way round */
    if (Q_GET(Q.stop)) {
        Q_SET(Q.inlock, 0);
        return E_STOP;
    }
    rc = g_l1qapi.begin(Q.ctx);
    t->locked = t->called = t->sent = cp_cycles_ns();
    if (rc != 0) {
        Q_SET(Q.inlock, 0);
        return rc;
    }
    if (Q_GET(Q.stop) || Q_GET(Q.off))
        p = E_STOP;                      /* that may have been a long wait */
    else if (!q_room())
        p = E_FIFO;
    if (p != 0) {
        g_l1qapi.end(Q.ctx);
        Q_SET(Q.inlock, 0);
        return p;
    }
    Q_SET(g_st->draw, 1);
    return 0;
}

static void q_leave(struct q_time *t)
{
    g_l1qapi.end(Q.ctx);
    Q_SET(g_st->draw, 0);
    Q_BAR();
    Q_SET(Q.inlock, 0);
    t->sent = cp_cycles_ns();
}

/* Lock held: the marker and the flush, one list with what was drawn before. The count. */
static uint32_t q_mark(void)
{
    if (++Q.n > 0xffffu)
        Q.n = 1;
    Q_SET(Q.sent, Q.n);
    g_l1qapi.ctx_fgcolor(Q.ctx, mark_color(Q.n));
    g_l1qapi.rect(Q.ctx, 0, Q.src_h - Q_MARK_H, Q_MARK_W - 1, Q.src_h - 1);
    g_l1qapi.flush(Q.ctx);
    return Q.n;
}

/* Lock held: the copies, all but the last list of them sent. 0, E_*, or libgf's error.
 * The driver's list is shared by all that HmiMain draws: what others have put into it and not sent yet may leave too little
 * room for ours. Then it is sent as it is (our own command in it copies into the destination, which is drawn after it) and
 * the drawing begins once more, in an empty list. That is one list more than q_enter() has made room for, so it is looked
 * again how many the driver sends without waiting. */
static int copy_draw(int si, int di, unsigned h)
{
    unsigned at = 0, room;
    int rc, lists = Q_LISTS, again = 0;
    for (;;) {
        rc = g_l1qapi.blit2(Q.ctx, Q.src[si].h, Q.dst[di].h, 0, 0, Q_TEX_W - 1, (int)h - 1, 0, 0);
        if (rc == 0)
            rc = copy_list(si, di, h, &at, lists);
        if (rc == E_ROOM && lists && !again) {
            again = 1;
            Q.room_n++;
            g_l1qapi.flush(Q.ctx);
            room = Q_FIFO_FREE(Q_GET(*g_gctr));
            if (room <= Q_FIFO_WAIT)
                return E_FIFO;
            lists = (int)(room - Q_FIFO_WAIT - 1u) / 3 + 1;
            if (lists > Q_LISTS)
                lists = Q_LISTS;
            continue;
        }
        if (rc != 0 || at >= g_rects->n)
            return rc;
        g_l1qapi.flush(Q.ctx);
        lists = 0;
    }
}

/* 0 sent: the marker will show *mark. Else E_*, or libgf's error; *mark 0: nothing was sent. */
static int q_send(int si, int di, unsigned h, uint32_t *mark, struct q_time *t)
{
    unsigned room_n = Q.room_n;
    int rc;
    *mark = 0;
    g_rects = &k_rects[h != L1_H / 2];
    rc = q_enter(t);
    if (rc != 0)
        return rc;
    Q.room_used = Q.room_free = 0;
    rc = copy_draw(si, di, h);
    t->called = cp_cycles_ns();
    /* Not when the driver would wait for the engine with the lock held. Then the list is as copy_draw() left it: empty. */
    if (rc != E_FIFO || Q_FIFO_FREE(Q_GET(*g_gctr)) > Q_FIFO_WAIT)
        *mark = q_mark();
    q_leave(t);
    if (Q.room_n != room_n && (Q.room_n <= 10 || Q.room_n % 100 == 0))
        LOGI(TAG, "quad: the driver's list had no room for the copies, sent and begun again (%u so far): %s; in it now %d "
                  "words, free %d; engine's queue %u of 64 free", Q.room_n, rc ? "NOT DRAWN" : "drawn", Q.room_used,
             Q.room_free, (unsigned)Q_FIFO_FREE(Q_GET(*g_gctr)));
    return rc;
}

/* Worker: waits for the last drawing sent. That its end is not seen is not yet a hang: only an engine that is not idle
 * once, and takes no word from any list, for two seconds after the first one hangs. No lock is held here. */
enum { W_DONE, W_LOST, W_SLOW, W_HUNG };
static int q_outcome(void)
{
    long long t0 = q_ms(), t;
    uint32_t cnt = 0, v;
    int idle = 0, look = 0, moved = 0;
    while (Q.sent && !q_done(Q.sent)) {
        t = q_ms() - t0;
        if (t > Q_LONG_MS) {
            idle = q_eng_idle(q_reg(0)) ? idle + 1 : 0;
            v = q_reg(Q_REG_DL_CNT);
            moved |= look && v != cnt;
            cnt = v;
            look = 1;
            if (idle >= Q_IDLE_N && !q_done(Q.sent)) {
                Q_SET(Q.sent, 0);        /* it has nothing of ours any more */
                return W_LOST;
            }
            if (t > Q_HANG_MS)
                return moved ? W_SLOW : W_HUNG;
        }
        q_sleep();
    }
    return W_DONE;
}

/* ---------------- checking pixels ---------------- */
/* The source lines that are in screen line y (first, last), and whether as a mixture of them (1) or as one of them. */
static int q_rows(unsigned y, unsigned h, int *r0, int *r1)
{
    int again, s = (int)copy_line(y, h, &again), linear = again && s < (int)h - 1;
    *r0 = s;
    *r1 = s + linear;
    return linear;
}

/* How far byte lane (0..3) of out is from what the source words s[0..n-1] allow: linear: anything from the smallest to the
 * largest, else one of them. */
static int q_far(uint32_t out, const uint32_t *s, int n, int linear, unsigned lane)
{
    int o = (int)(out >> (8 * lane) & 0xffu), lo = 255, hi = 0, near = 255, i;
    for (i = 0; i < n; i++) {
        int v = (int)(s[i] >> (8 * lane) & 0xffu), d = v > o ? v - o : o - v;
        near = d < near ? d : near;
        lo = v < lo ? v : lo;
        hi = v > hi ? v : hi;
    }
    return !linear ? near : o < lo ? lo - o : o > hi ? o - hi : 0;
}

/* Rounding in the engine's arithmetic: a byte (of 255) this far off is not seen. Anything more is a wrong byte, and one
 * wrong byte is too many. */
#define Q_ROUND 3
static int q_wrong(uint32_t out, const uint32_t *s, int n, int linear)
{
    unsigned lane;
    for (lane = 0; lane < 4; lane++)
        if (q_far(out, s, n, linear, lane) > Q_ROUND)
            return 1;
    return 0;
}

/* ---------------- getting ready (worker) ---------------- */
/* A step's result: 0, E_*, or */
#define T_HUNG 1
#define T_GF 2                       /* libgf refused */
#define T_LOST 3                     /* the engine is idle, and what it should have written is not there */
#define T_SLOW 4                     /* the engine works, on what others draw, too, and is not done with ours */
static void q_prio(int p);

/* What the engine and the marker's rectangle look like (its first and last pixel in its first and last row). */
static void t_state(const char *when)
{
    volatile uint32_t *m = mark_px(), *u = m - (Q_MARK_H - 1) * (L1Q_STRIDE / 4u);
    struct q_regs r;
    q_regs(&r);
    LOGI(TAG, "quad: %s: engine status 0x%08x (%s), command error %u (word 0x%08x), list words 0x%08x | count %u is 0x%08x, "
              "in memory 0x%08x 0x%08x / 0x%08x 0x%08x", when, (unsigned)r.gctr, q_eng_idle(r.gctr) ? "idle" : "busy",
         (unsigned)r.vrerr & 1u, (unsigned)r.cmderr, (unsigned)r.cnt, (unsigned)Q.n, (unsigned)mark_color(Q.n),
         (unsigned)u[1 - Q_MARK_W], (unsigned)u[0], (unsigned)m[1 - Q_MARK_W], (unsigned)m[0]);
}

/* Waits for the drawing a step has sent, if it has. rc: q_send()'s or the like. */
static int t_wait(int rc, struct q_time *t, uint64_t *done, int sent)
{
    int w = sent ? q_outcome() : W_DONE;
    *done = cp_cycles_ns();
    q_prio(Q_PREP_PRIO);
    if (rc > 0)
        LOGW(TAG, "quad: libgf rc %d", rc);
    if (w != W_DONE) {
        LOGW(TAG, "quad: not done %.0f ms after it was sent (call %.2f ms, driver's list: %s)", q_dms(t->sent, *done),
             q_dms(t->locked, t->called), rc == E_CPU ? "no such command" : rc == E_LIST ? "not as expected" :
             rc ? "error" : "as expected");
        t_state("then");
        return w == W_HUNG ? T_HUNG : w == W_LOST ? T_LOST : T_SLOW;
    }
    return rc > 0 ? T_GF : rc;
}

#define T_TRIES 10                   /* 50 ms apart: others keep the engine, or the driver's list, full */
static int t_enter(struct q_time *t)
{
    int i, rc;
    for (i = 1; (rc = q_enter(t)) == E_FIFO && i < T_TRIES; i++)
        q_sleep_ms(50);
    return rc;
}

static const char *t_why(int rc)
{
    return rc == E_CPU ? "not in the driver's list: drawn by the CPU" :
           rc == E_LIST ? "the driver's list is not as expected" :
           rc == E_ROOM ? "the driver's lists are too short for the copies" :
           rc == E_PREV ? "the engine has not finished an earlier drawing" :
           rc == E_FIFO ? "the engine's queue has no room" :
           rc == E_STOP ? "HmiMain is ending" :
           rc == T_HUNG ? "the engine stands still for 3 s" :
           rc == T_LOST || rc == E_LOST ? "the engine is idle, but what it was to draw is not in memory" :
           rc == T_SLOW ? "the engine works, but was not done in 3 s" : "libgf refused the drawing";
}

/* What the CPU writes into a surface is there: its first and last word. No drawing. */
static int t_cpu(void)
{
    unsigned i, k, bad = 0;
    for (i = 0; i < L1Q_NSRC + L1Q_NDST; i++) {
        struct q_surf *s = i < L1Q_NSRC ? &Q.src[i] : &Q.dst[i - L1Q_NSRC];
        unsigned at[2] = {0, i < L1Q_NSRC ? (L1Q_H_MAX - 1) * (L1Q_STRIDE / 4u) + Q_TEX_W - 1 : L1_STRIDE / 4u * L1_H - 1};
        for (k = 0; k < 2; k++)
            s->px[at[k]] = 0x5a3c0000u | i << 8 | k;
        for (k = 0; k < 2; k++)
            if (s->px[at[k]] != (0x5a3c0000u | i << 8 | k)) {
                LOGW(TAG, "quad: surface %u word %u: 0x%08x written, 0x%08x read", i, at[k], 0x5a3c0000u | i << 8 | k,
                     (unsigned)s->px[at[k]]);
                bad++;
            }
    }
    return bad ? -1 : 0;
}

/* The marker alone, and in which order its colour arrives. */
static int t_marker(void)
{
    struct q_time t;
    uint64_t done;
    int rc, sent = 0;
    Q_SET(Q.order, ORD_ANY);
    q_prio(Q_FIRST_PRIO);
    rc = t_enter(&t);
    if (rc == 0) {
        q_mark();
        sent = 1;
        q_leave(&t);
    }
    rc = t_wait(rc, &t, &done, sent);
    if (rc == 0) {
        struct l1q_list l;
        if (list_get(Q.ctx, &l) == 0)    /* read without the lock: only for the log */
            LOGI(TAG, "quad: the driver's list: %d words used, room for %d", *l.count, *l.room);
        t_state("the marker alone: done");
        Q_SET(Q.order, q_order(*mark_px(), mark_color(Q.n)));
        LOGI(TAG, "quad: its colour is %s in memory; %.2f ms", k_order[Q.order], q_dms(t.sent, done));
        if (Q.order == ORD_SAME)         /* right all the same; the CPU's drawing would look like this */
            LOGW(TAG, "quad: not the order seen in the cars so far: did the engine draw it?");
    } else {
        LOGW(TAG, "quad: the marker alone: NOT DONE: %s", t_why(rc));
    }
    return rc;
}

/* A picture as large as they come, from a source nobody has written to a destination nobody sees: that the driver's list is as
 * expected, and the time. */
static int t_picture(void)
{
    struct q_time t;
    uint64_t done;
    uint32_t mark = 0;
    int rc, i;
    q_prio(Q_FIRST_PRIO);                /* not to be kept from giving the lock back, or from seeing the end */
    for (i = 1; ((rc = q_send(0, 0, L1Q_H_MAX, &mark, &t)) == E_FIFO || rc == E_ROOM) && i < T_TRIES; i++) {
        if (mark && q_outcome() != W_DONE)
            break;
        q_sleep_ms(50);
    }
    rc = t_wait(rc, &t, &done, mark != 0);
    if (rc == 0)
        Q.eng = q_dms(t.sent, done);
    LOGI(TAG, "quad: a picture of 1280x%u drawn off the screen: %s, %.2f ms, call %.2f ms", L1Q_H_MAX, rc ? t_why(rc) : "done",
         q_dms(t.sent, done), q_dms(t.locked, t.called));
    return rc;
}

/* ---------------- the worker ---------------- */
static void q_prio(int p)
{
#ifdef __QNXNTO__
    struct sched_param sp;
    int policy;
    memset(&sp, 0, sizeof sp);
    pthread_getschedparam(pthread_self(), &policy, &sp);
    sp.sched_priority = p;
    pthread_setschedparam(pthread_self(), SCHED_RR, &sp);
#else
    (void)p;
#endif
}

/* The engine, idle now, did nothing in the surfaces it has: others, in another part of video memory. 0: had. */
static int next_zone(unsigned *bad)
{
    struct q_surf src[L1Q_NSRC], dst[L1Q_NDST];
    int src_h = Q.src_h, rc, i;
    unsigned plan = Q.plan;
    *bad |= 1u << k_plan[plan].zone;
    memcpy(src, Q.src, sizeof src);
    memcpy(dst, Q.dst, sizeof dst);
    Q_SET(Q.sent, 0);                    /* nobody looks at a marker */
    Q_BAR();
    rc = surfs_get(plan + 1, *bad);
    if (rc == 0) {
        *mark_px() = 0;
        rc = g_l1qapi.ctx_surface(Q.ctx, Q.src[0].h);    /* reads the old one, which is therefore freed after it */
        if (rc != 0)
            surfs_free();
    }
    if (rc != 0) {
        memcpy(Q.src, src, sizeof src);
        memcpy(Q.dst, dst, sizeof dst);
        Q.src_h = src_h;
        Q.plan = plan;
        return -1;
    }
    for (i = 0; i < L1Q_NSRC; i++)
        surf_free(&src[i]);
    for (i = 0; i < L1Q_NDST; i++)
        surf_free(&dst[i]);
    return 0;
}

/* The engine hangs: nothing more is given to it until the CIC restarts, and the disk says so for the next start. */
static void hung(void)
{
    int rc;
    g_st->off = 1;
    Q_SET(Q.off, OFF_GOOD);
    rc = mark_put();
    LOGE(TAG, "quad: RESULT: OFF: the engine hangs: the picture is shown small until the CIC has restarted twice (%s %s)",
         Q_MARK_FILE, rc == 0 ? "written" : "could not be written");
}

/* prepare() has found that the engine cannot be used here. It has finished what it was given, or is idle and lost it, and no
 * route has had the surfaces yet: they go back, and as the context still names one, it is not used again. Not tried again
 * before HmiMain's next start: the same would come of it. */
static void no_use(void)
{
    pthread_mutex_lock(&Q.lock);
    Q_SET(Q.off, OFF_GOOD);
    pthread_mutex_unlock(&Q.lock);
    Q_SET(Q.sent, 0);                    /* nobody looks at a marker */
    Q_BAR();
    surfs_free();
    LOGI(TAG, "quad: its surfaces are given back, not tried again before the CIC's next start; free in all zones %ld", mem_free());
}

/* All that a picture needs, before the first one: memory, context, and in which order the marker's colour arrives. Whatever
 * may pass is left to the first picture. 0: pictures can be drawn. */
static int prepare(void)
{
    unsigned bad = 0;
    int rc = 0, i;
    long long t0 = q_ms();
    if (objs_get() != 0)
        return -1;
    while (t_cpu() != 0 || (rc = t_marker()) == T_LOST) {
        LOGW(TAG, "quad: not in memory zone %d: another one is tried", k_plan[Q.plan].zone);
        if (next_zone(&bad) != 0) {
            LOGW(TAG, "quad: RESULT: OFF: the engine draws in none of the memory tried; it does not hang");
            no_use();
            return -1;
        }
    }
    for (i = 0; rc == 0 && i < 3; i++)
        if ((rc = t_picture()) == E_CPU || rc == E_LIST)
            rc = i < 2 ? 0 : rc;
        else
            break;
    if (rc == T_HUNG) {
        hung();
        return -1;
    }
    if (rc == E_CPU || rc == E_LIST) {
        LOGW(TAG, "quad: RESULT: OFF: %s: another driver than this was made for", t_why(rc));
        no_use();
        return -1;
    }
    LOGI(TAG, "quad: ready after %lld ms%s%s: pictures are stretched from the first one on", q_ms() - t0, rc ? ", but " : "",
         rc ? t_why(rc) : "");
    return 0;
}

/* The engine's queue is full, or was: does it still work? 0: there is room again, or it works (there was no room for
 * Q_STILL_MS); 1: it stands still. */
static int eng_still(void)
{
    long long t0 = q_ms(), start = t0;
    uint32_t cnt = q_reg(Q_REG_DL_CNT);
    while (!q_room()) {
        uint32_t v = q_reg(Q_REG_DL_CNT);
        if (v != cnt || q_eng_idle(q_reg(0))) {
            cnt = v;
            t0 = q_ms();
            if (t0 - start > Q_STILL_MS)
                return 0;
        } else if (q_ms() - t0 > Q_STILL_MS) {
            return 1;
        }
        q_sleep();
        if (Q_GET(Q.stop))
            return 0;
    }
    return 0;
}

/* Pictures were not finished, or could not be drawn: only slow, or for ever? 1: the engine hangs. */
static int hang_look(void)
{
    int w = q_outcome(), still = w == W_DONE && eng_still();
    if (w == W_DONE && !still)
        return 0;
    t_state("pictures could not be drawn; now");
    if (w == W_HUNG || still)
        return 1;
    if (w == W_LOST) {
        pthread_mutex_lock(&Q.lock);
        if (Q.job == J_SENT) {
            Q.job = J_FAILED;
            Q.j_rc = E_LOST;
        }
        pthread_mutex_unlock(&Q.lock);
    }
    LOGW(TAG, "quad: %s: no hang", t_why(w == W_LOST ? T_LOST : T_SLOW));
    return 0;
}

/* Signals sent to the process (SIGTERM) go to a thread that does not block them: not to this one, which could not give
 * libgf's lock back from under a handler. Its own faults, and abort(), are not blocked. */
static void q_sigmask(void)
{
    static const int k_own[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP, SIGSYS};
    sigset_t set;
    unsigned i;
    sigfillset(&set);
    for (i = 0; i < sizeof k_own / sizeof k_own[0]; i++)
        sigdelset(&set, k_own[i]);
    pthread_sigmask(SIG_SETMASK, &set, NULL);
}

static void *q_main(void *arg)
{
    (void)arg;
    q_sigmask();
    pthread_mutex_lock(&Q.lock);         /* worker_up() has set tid */
    pthread_mutex_unlock(&Q.lock);
    if (guard_check() != 0)
        Q_SET(Q.off, OFF_GOOD);
    pthread_mutex_lock(&Q.lock);
    for (;;) {
        if (Q.prep_want) {
            int ok = 0;
            Q_SET(Q.preparing, 1);
            Q_SET(Q.prep_want, 0);
            pthread_mutex_unlock(&Q.lock);
            if (!Q_GET(Q.off)) {
                q_prio(Q_PREP_PRIO);
                ok = prepare() == 0;
                q_prio(Q_LIVE_PRIO);
            }
            pthread_mutex_lock(&Q.lock);
            Q_SET(Q.ready, ok);
            Q_SET(Q.preparing, 0);
        } else if (Q_GET(Q.look)) {
            pthread_mutex_unlock(&Q.lock);
            if (hang_look())
                hung();
            pthread_mutex_lock(&Q.lock);
            /* else the last drawing is done, and shown late; or lost (J_FAILED); or it may still come: looked at again */
            Q_SET(Q.look, 0);
        } else if (Q.job == J_ORDER) {
            int s = Q.jsrc, d = Q.jdst, rc;
            unsigned h = Q.jh;
            uint32_t mark;
            struct q_time t;
            uint64_t t_cpu;
            pthread_mutex_unlock(&Q.lock);
            rc = q_send(s, d, h, &mark, &t);
            t_cpu = q_cpu_us();
            pthread_mutex_lock(&Q.lock);
            Q.cpu_us = t_cpu;
            Q.j_begin = t.begin;
            Q.j_locked = t.locked;
            Q.j_sent = t.sent;
            Q.j_rc = rc;
            Q.jn = mark;
            Q.job = rc ? J_FAILED : J_SENT;
        } else {
            pthread_cond_wait(&Q.cond, &Q.lock);
        }
    }
    return NULL;
}

/* ---------------- the route's side ---------------- */
/* Q.lock held: the worker runs, and gets ready if it is not yet. */
static void worker_up(void)
{
    if (!Q.up) {
        if (pthread_create(&Q.tid, NULL, q_main, NULL) != 0) {
            LOGW(TAG, "quad: RESULT: OFF: no thread for it");
            return;
        }
        pthread_detach(Q.tid);           /* for the process, idle on Q.cond */
        Q_SET(Q.up, 1);
    }
    if (Q_GET(Q.ready) || Q_GET(Q.off) || Q_GET(Q.preparing) || Q_GET(Q.prep_want))
        return;
    Q_SET(Q.prep_want, 1);
    pthread_cond_signal(&Q.cond);
}

void l1_quad_early(void)
{
    pthread_mutex_lock(&Q.lock);
    worker_up();
    pthread_mutex_unlock(&Q.lock);
}

int l1_quad_preparing(void) { return Q_GET(Q.preparing) || Q_GET(Q.prep_want); }

int l1_quad_start(void)
{
    pthread_mutex_lock(&Q.lock);
    Q_SET(Q.renew, 1);                   /* the flip thread may be drawing the last picture of the last display */
    if (Q_GET(Q.off) == OFF_SETUP)
        Q_SET(Q.off, OFF_NOT);
    worker_up();
    pthread_mutex_unlock(&Q.lock);
    return l1_quad_ready();
}

int l1_quad_ready(void)
{
    return Q_GET(Q.ready) && !Q_GET(Q.off) && !Q_GET(Q.stop);
}

int l1_quad_takes(unsigned h) { return l1_quad_width(h) && l1_quad_ready(); }

uint32_t l1_quad_src_bus(int i) { return Q.src[i].bus; }

gf_handle l1_quad_dst(int i, uint32_t *da)
{
    *da = Q.dst[i].da;
    return Q.dst[i].h;
}

/* drawing: from l1_quad_draw(), which a new set-up may have overtaken. */
static void quad_give_up(const char *why, int drawing)
{
    pthread_mutex_lock(&Q.lock);
    if (l1_quad_ready() && !(drawing && Q_GET(Q.renew))) {
        Q_SET(Q.off, OFF_SETUP);
        LOGW(TAG, "quad: GIVEN UP: %s: the picture is shown small until CarPlay is opened again", why);
    }
    pthread_mutex_unlock(&Q.lock);
}

void l1_quad_give_up(const char *why) { quad_give_up(why, 0); }

/* The picture is not done (yet): 1. What was shown last stays, and the picture, or a newer one, is tried again; not for
 * longer than Q_NONE_MS (l1_quad_draw). */
static int q_failed(const char *why)
{
    long long now = q_ms();
    Q.failed = 1;
    Q.fail_ms = now;
    Q.fails++;
    if (why != Q.why)
        snprintf(Q.why, sizeof Q.why, "%s", why);
    if (!Q.log_ms || now - Q.log_ms > Q_LOG_MS) {
        LOGW(TAG, "quad: %s: this picture is not drawn yet, the last one stays (%u since the last such line)", why, Q.fails);
        Q.log_ms = now;
        Q.fails = 0;
    }
    return 1;
}

/* And the worker is to see whether the engine still works. Until it has, nothing is drawn. */
static int q_look(const char *why)
{
    pthread_mutex_lock(&Q.lock);
    Q_SET(Q.look, 1);
    pthread_cond_signal(&Q.cond);
    pthread_mutex_unlock(&Q.lock);
    return q_failed(why);
}

/* Until the worker and the engine are done with the last order, at most Q_WAIT_MS: J_ORDER, J_SENT (not done), else
 * J_IDLE or J_FAILED. The first look at the marker when the engine is done at the earliest, going by the picture that
 * prepare() drew, but Q_FIRST_MS at most (it may have waited for others' drawings), then one each ms (a sleep of 1 ms takes 1
 * to 2). Not by an average of what is measured here: that has our own sleep in it, and kept itself at 15 ms in the car with
 * an engine that takes 5 to 6: a vsync more for each picture. */
static int q_wait(void)
{
    long long t0 = q_ms();
    int slept = 0, ms;
    for (;;) {
        int j;
        pthread_mutex_lock(&Q.lock);
        j = Q.job;
        if (j == J_SENT && q_done(Q.jn))
            j = Q.job = J_IDLE;
        pthread_mutex_unlock(&Q.lock);
        if (j == J_IDLE || j == J_FAILED || q_ms() - t0 > Q_WAIT_MS)
            return j;
        ms = 1;
        if (j == J_SENT && !slept) {
            slept = 1;
            ms = (int)(Q.eng - q_dms(Q.j_sent, cp_cycles_ns()));      /* rounded down; the sleep rounds up */
            ms = ms < 1 ? 1 : ms > Q_FIRST_MS ? Q_FIRST_MS : ms;
        }
        q_sleep_ms(ms);
    }
}

/* A few words of the finished picture against the source's lines they come from. The DSP does not write this source
 * before the next acknowledgement. 1: right. */
static int q_sample(int si, int di, unsigned h)
{
    unsigned i, bad = 0;
    for (i = 0; i < 6; i++) {
        unsigned y = (Q.pics * 7u + i * 83u) % L1_H, x = (Q.pics * 13u + i * 101u) % Q_TEX_W;
        uint32_t s[4];
        int a, b, n = 0, linear = q_rows(y, h, &a, &b);
        for (; a <= b && n < 4; a++)
            s[n++] = Q.src[si].px[(unsigned)a * (L1Q_STRIDE / 4u) + x];
        bad += q_wrong(Q.dst[di].px[y * (L1_STRIDE / 4u) + x], s, n, linear);
    }
    return bad == 0;
}

/* The picture ordered last is still with the worker or the engine, which reads its source: the DSP must not be told of a
 * later one (that would let it write there). */
int l1_quad_drawing(void) { return Q.ordered; }

/* What a new set-up starts from, by the flip thread itself. */
static void q_renew(void)
{
    if (!Q_GET(Q.renew))
        return;
    Q_SET(Q.renew, 0);
    memset(&Q.st, 0, sizeof Q.st);
    Q.shown_ms = Q.log_ms = Q.bad_ms = 0;
    Q.failed = 0;
    Q.fails = Q.full_row = Q.wrong = Q.slow = 0;
}

static int q_draw(int src, unsigned h, int again, int *dst)
{
    static const char late[] = "libgf's drawing lock is not free", slow[] = "the engine is not done";
    uint64_t done;
    double e, w, ho;
    int j, d;
    if (!again) {
        Q.failed = 0;
        Q.ordered = 0;                   /* one of an earlier configuration may still be drawn: waited for, not shown */
    } else if (Q.failed && !Q.ordered && q_ms() - Q.fail_ms < Q_PACE_MS) {
        return 1;
    }
    if (Q_GET(Q.look))
        return 1;                        /* nothing is given to an engine that may hang */
    if (src < 0 || src >= L1Q_NSRC || !l1_quad_width(h))
        return q_failed("a picture that does not fit");
    j = q_wait();
    if (!Q.ordered && j != J_ORDER && j != J_SENT) {
        pthread_mutex_lock(&Q.lock);
        Q.jsrc = src;
        Q.jdst = Q.front == 0 ? 1 : 0;
        Q.jh = h;
        Q.job = J_ORDER;
        pthread_cond_signal(&Q.cond);
        pthread_mutex_unlock(&Q.lock);
        Q.ordered = 1;
        j = q_wait();
    }
    if (j == J_ORDER)                    /* that order stands: when the lock is free it is drawn, and then shown */
        return q_failed(late);
    if (j == J_SENT)
        return q_look(slow);
    Q.ordered = 0;
    if (j == J_FAILED) {
        char why[64];
        int rc = Q.j_rc;
        if (rc == E_PREV)
            return q_look(slow);
        if (rc == E_FIFO && ++Q.full_row >= Q_FULL_ROW) {
            Q.full_row = 0;
            return q_look(t_why(rc));
        }
        if (rc < 0)
            return q_failed(t_why(rc));
        snprintf(why, sizeof why, "libgf refuses a drawing (rc %d)", rc);
        return q_failed(why);
    }
    d = Q.jdst;
    h = Q.jh;
    src = Q.jsrc;
    Q.full_row = 0;
    done = cp_cycles_ns();
    e = q_dms(Q.j_sent, done);
    w = q_dms(Q.j_begin, Q.j_locked);
    ho = q_dms(Q.j_locked, Q.j_sent);
    if (!Q.st.n || e < Q.st.eng_min)
        Q.st.eng_min = e;
    if (e > Q.st.eng_max)
        Q.st.eng_max = e;
    if (w > Q.st.lock_max)
        Q.st.lock_max = w;
    if (ho > Q.st.hold_max)
        Q.st.hold_max = ho;
    Q.st.hold += ho;
    Q.st.eng += e;
    Q.st.lockw += w;
    Q.st.n++;
    if (Q.wrong || Q.pics++ % 10 == 0) {
        if (q_sample(src, d, h))
            Q.wrong = 0;
        else if (++Q.wrong <= Q_WRONG_MAX)
            return q_failed("wrong bytes in a stretched picture");
        else
            Q.wrong = 0, Q.st.wrong++;   /* shown all the same: better than none */
    }
    Q.slow = q_dms(Q.j_begin, done) > Q_SLOW_MS ? Q.slow + 1 : 0;
    if (Q.slow >= Q_SLOW_MAX)
        quad_give_up("the engine is too slow", 1);       /* this one is still shown */
    *dst = d;
    return 0;
}

int l1_quad_draw(int src, unsigned h, int again, int *dst)
{
    long long t = q_ms();
    int rc;
    if (!l1_quad_ready())
        return 2;
    q_renew();
    if (Q.bad_ms && t - Q.call_ms > Q_GAP_MS)
        Q.bad_ms = 0;                    /* the route stood still meanwhile: not the stretch's fault */
    if (Q.bad_ms && t - Q.bad_ms >= Q_NONE_MS) {
        Q.bad_ms = 0;
        quad_give_up(Q.why, 1);
        return l1_quad_ready() ? 1 : 2;
    }
    rc = q_draw(src, h, again, dst);
    Q.call_ms = q_ms();
    if (rc == 0)
        Q.bad_ms = 0;
    else if (!Q.bad_ms)
        Q.bad_ms = t;
    return rc;
}

void l1_quad_front(int dst) { Q.front = dst; }

void l1_quad_shown(double lat_ms, unsigned dsp_us)
{
    long long now = q_ms();
    uint64_t cpu = Q.cpu_us;
    if (!Q.st.t0) {
        Q.st.t0 = now;
        Q.st.cpu0 = Q.cpu_us;            /* the worker is idle: its picture is on the screen */
    } else {
        Q.st.shown++;
        Q.st.dsp += dsp_us / 1000.0;
    }
    if (Q.shown_ms) {
        long long v = (now - Q.shown_ms + 8) * 10 / 169;     /* 59.3 Hz */
        Q.st.gap[v < 2 ? 0 : v > 3 ? 3 : v - 1]++;
    }
    Q.shown_ms = now;
    if (lat_ms >= 0) {
        Q.st.lat += lat_ms;
        Q.st.lat_n++;
        if (lat_ms > Q.st.lat_max)
            Q.st.lat_max = lat_ms;
    }
    if (now - Q.st.t0 < Q_STATS_MS)
        return;
    LOGI(TAG, "quad: %.1f pictures/s stretched (%u with wrong bytes) | engine min %.1f avg %.1f max %.1f ms, lock wait avg %.2f max %.2f, held avg %.2f max %.2f ms | "
              "arrival-to-flip avg %.0f max %.0f ms (%u in %.1f s) | after 1, 2, 3, more vsyncs %u %u %u %u | SH4: worker %.2f ms a picture, %.1f%% | DSP: conversion "
              "with widening %.2f ms a picture",
         Q.st.shown * 1000.0 / (double)(now - Q.st.t0), Q.st.wrong, Q.st.eng_min, Q.st.n ? Q.st.eng / Q.st.n : 0.0, Q.st.eng_max,
         Q.st.n ? Q.st.lockw / Q.st.n : 0.0, Q.st.lock_max, Q.st.n ? Q.st.hold / Q.st.n : 0.0,
         Q.st.hold_max, Q.st.lat_n ? Q.st.lat / Q.st.lat_n : 0.0, Q.st.lat_max,
         Q.st.shown, (double)(now - Q.st.t0) / 1000.0, Q.st.gap[0], Q.st.gap[1], Q.st.gap[2], Q.st.gap[3],
         Q.st.shown ? (double)(cpu - Q.st.cpu0) / 1000.0 / Q.st.shown : 0.0,
         (double)(cpu - Q.st.cpu0) / 10.0 / (double)(now - Q.st.t0), Q.st.shown ? Q.st.dsp / Q.st.shown : 0.0);
    memset(&Q.st, 0, sizeof Q.st);
    Q.st.t0 = now;
    Q.st.cpu0 = cpu;
}

#undef TAG
