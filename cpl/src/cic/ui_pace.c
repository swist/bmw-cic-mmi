/* Input pacer of CarPlay's main screen: the queue, the thread and the log (ui_pace.h). */
#include "ui_pace.h"

#if CPL_UI_PACE
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "cp_log.h"
#include "input_latency.h"

#define TAG "ui-pace"

#define ROOM_BYTES (512u * 1024u)
#define LOG_US 5000000

/* Two locks, always in this order:
 *   g_turn  who gives to the DSP, and the bytes kept. Held while giving, so it comes before cicplay.c's g_video_lock:
 *           no caller may hold that one.
 *   g_q     everything else in Q. A few microseconds at a time, never while giving, copying, sleeping or logging:
 *           it is the only one ui_pace_input takes, on the HMI thread. */
static pthread_mutex_t g_turn = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_q = PTHREAD_MUTEX_INITIALIZER;

/* One window of the log. */
struct figures {
    unsigned frames, kept, input, why[UI_PACE_WHYS], wakes;
    int64_t wait_sum, wait_max, late_sum, late_max;
};

static struct {
    void (*give)(void *user, const uint8_t *data, size_t len);
    void *user;
    void (*thread_up)(void);
    int on;                        /* memory and thread are there; changes with both locks held */
    pthread_t thread;
    pthread_cond_t cond;           /* with g_q: the first one to leave changed, or on did */
    uint8_t *mem;                  /* ROOM_BYTES (g_turn) */
    struct unit {
        uint32_t off, len;
        int64_t came;
    } unit[PACE_KEPT];             /* as p.due */
    struct pace p;
    int64_t given;                 /* when the last one was really given */
    int64_t late;                  /* how late a timed wait ends, as measured */
    int64_t log_from;              /* 0: no access unit in this window yet */
    struct figures f;
} Q;

static int64_t now_us(void) { return (int64_t)il_now_us(); }

/* A place for len bytes in one piece, behind the last one kept. */
static int room(size_t len, uint32_t *off)
{
    const struct unit *a = &Q.unit[Q.p.tail % PACE_KEPT], *b = &Q.unit[(Q.p.head - 1u) % PACE_KEPT];
    uint32_t end;
    *off = 0;
    if (len > ROOM_BYTES || pace_kept(&Q.p) == PACE_KEPT)
        return 0;
    if (!pace_kept(&Q.p))
        return 1;
    end = (b->off + b->len + 7u) & ~7u;    /* each starts aligned, as the receive buffer does */
    /* Already gone round. At the same place too: an empty one ended up right where the oldest one starts. */
    if (b->off < a->off || (b != a && b->off == a->off)) {
        *off = end;
        return end <= a->off && len <= a->off - end;
    }
    if (end <= ROOM_BYTES && len <= ROOM_BYTES - end) {
        *off = end;
        return 1;
    }
    return len <= a->off;
}

/* Gives the oldest one kept. Both locks held; g_q is let go meanwhile. */
static void give_first(int64_t now)
{
    struct unit u = Q.unit[Q.p.tail % PACE_KEPT];
    pace_left(&Q.p);
    Q.given = now;
    Q.f.wait_sum += now - u.came;
    Q.f.wait_max = pace_max(Q.f.wait_max, now - u.came);
    pthread_mutex_unlock(&g_q);
    Q.give(Q.user, Q.mem + u.off, u.len);
    pthread_mutex_lock(&g_q);
}

/* PACE_GAP_US after the last one given. Both locks held; g_q is let go meanwhile. Returns the time. */
static int64_t gap(void)
{
    static const struct timespec ts = {0, PACE_GAP_US * 1000L};
    int64_t now;
    while ((now = now_us()) < Q.given + PACE_GAP_US) {
        pthread_mutex_unlock(&g_q);
        nanosleep(&ts, NULL);
        pthread_mutex_lock(&g_q);
    }
    return now;
}

/* Gives all that is kept, on this thread. Both locks held; g_q is let go meanwhile. */
static void give_all(enum ui_pace_why why)
{
    Q.f.why[why] += pace_kept(&Q.p);
    pace_empty(&Q.p, now_us());
    while (pace_kept(&Q.p))
        give_first(gap());
}

static void log_line(const struct figures *f, int64_t span, int64_t known, unsigned jumps, unsigned ignored)
{
    char t[24] = "n/a";
#define MS(us) (unsigned)((us) / 1000), (unsigned)((us) / 100 % 10)
    if (known >= 0)
        snprintf(t, sizeof(t), "%u.%u ms", MS(known));
    LOGI(TAG, "timing pace %u.%u s: %u frames, %u kept %u.%u/%u.%u ms (avg/max) | left at once: input %u (%u releases "
              "ignored), config %u, no room %u, closing %u, not wanted %u | T - m %s, phone clock jumps %u | woke late "
              "%u.%u/%u.%u ms (avg/max)",
         MS(span / 1000), f->frames, f->kept, MS(f->kept ? f->wait_sum / f->kept : 0), MS(f->wait_max), f->input,
         ignored, f->why[UI_PACE_CONFIG], f->why[UI_PACE_ROOM], f->why[UI_PACE_CLOSE], f->why[UI_PACE_UNWANTED], t,
         jumps, MS(f->wakes ? f->late_sum / f->wakes : 0), MS(f->late_max));
#undef MS
}

/* The line of the window that ends now, if it is long enough or the last one. No lock held. */
static void log_tick(int last)
{
    struct figures f;
    int64_t span, known;
    unsigned jumps, ignored;
    if (!CP_LOG_ON(CP_LOG_INFO))
        return;
    pthread_mutex_lock(&g_q);
    span = Q.log_from ? now_us() - Q.log_from : 0;
    if (!Q.log_from || (span < LOG_US && !last)) {
        pthread_mutex_unlock(&g_q);
        return;
    }
    f = Q.f;
    known = pace_known(&Q.p);
    if (known != PACE_NONE)
        known = pace_max(0, known - Q.p.m);
    jumps = Q.p.jumps;
    ignored = Q.p.ignored;
    memset(&Q.f, 0, sizeof(Q.f));
    Q.p.jumps = Q.p.ignored = 0;
    Q.log_from = 0;
    pthread_mutex_unlock(&g_q);
    log_line(&f, span, known, jumps, ignored);
}

/* When the oldest one kept can really leave (g_q held): PACE_GAP_US after the last one, whatever was planned. */
static int64_t wake_for_first(int64_t now)
{
    return pace_wake(now, pace_max(pace_first(&Q.p), Q.given + PACE_GAP_US + PACE_NEAR_US), Q.late);
}

static void *pace_main(void *arg)
{
    (void)arg;
    if (Q.thread_up)
        Q.thread_up();
    pthread_mutex_lock(&g_q);
    while (Q.on) {
        int64_t wake;
        if (!pace_kept(&Q.p)) {
            pthread_cond_wait(&Q.cond, &g_q);
            continue;
        }
        wake = wake_for_first(now_us());
        if (wake) {
            struct timespec ts;
            ts.tv_sec = (time_t)(wake / 1000000);
            ts.tv_nsec = (long)(wake % 1000000) * 1000L;
            if (pthread_cond_timedwait(&Q.cond, &g_q, &ts) == ETIMEDOUT) {
                int64_t over = pace_max(0, now_us() - wake);
                Q.late = pace_late(Q.late, over);
                Q.f.wakes++;
                Q.f.late_sum += over;
                Q.f.late_max = pace_max(Q.f.late_max, over);
            }
            continue;
        }
        /* g_turn comes first: let go of g_q, and look again once both are ours. */
        pthread_mutex_unlock(&g_q);
        pthread_mutex_lock(&g_turn);
        pthread_mutex_lock(&g_q);
        if (pace_kept(&Q.p)) {
            int64_t now = now_us();
            if (!wake_for_first(now))
                give_first(now);
        }
        pthread_mutex_unlock(&g_turn);
    }
    pthread_mutex_unlock(&g_q);
    return NULL;
}

static int cond_open(void)
{
    pthread_condattr_t a;
    int rc = pthread_condattr_init(&a);
    if (rc)
        return rc;
    rc = pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
    if (!rc)
        rc = pthread_cond_init(&Q.cond, &a);
    pthread_condattr_destroy(&a);
    return rc;
}

/* From here on every access unit is given as it comes. */
static void turn_off(void)
{
    pthread_mutex_lock(&g_turn);
    pthread_mutex_lock(&g_q);
    give_all(UI_PACE_CLOSE);
    Q.on = 0;
    pthread_cond_signal(&Q.cond);
    pthread_mutex_unlock(&g_q);
    pthread_mutex_unlock(&g_turn);
}

int ui_pace_open(void (*give)(void *user, const uint8_t *data, size_t len), void *user, void (*thread_up)(void))
{
    uint8_t *mem = malloc(ROOM_BYTES);
    int rc = mem ? cond_open() : ENOMEM, cond = !rc;
    pthread_mutex_lock(&g_turn);
    pthread_mutex_lock(&g_q);
    Q.give = give;
    Q.user = user;
    Q.thread_up = thread_up;
    Q.mem = mem;
    Q.given = PACE_NONE;
    Q.late = PACE_LATE_US;
    Q.log_from = 0;
    memset(&Q.f, 0, sizeof(Q.f));
    pace_start(&Q.p);
    Q.on = !rc;
    pthread_mutex_unlock(&g_q);
    pthread_mutex_unlock(&g_turn);
    if (!rc && (rc = pthread_create(&Q.thread, NULL, pace_main, NULL)) != 0)
        turn_off();
    if (rc) {
        LOGE(TAG, "[cicplay.pace.start] no memory or no thread (error %d): every picture goes on as it comes", rc);
        if (cond)
            pthread_cond_destroy(&Q.cond);
        free(mem);
        return -1;
    }
    LOGI(TAG, "pictures wait up to %d ms to leave evenly (%u KB, %d of them)", PACE_MAX_US / 1000, ROOM_BYTES / 1024u,
         PACE_KEPT);
    return 0;
}

void ui_pace_close(void)
{
    if (!Q.on)                     /* only this thread changes it */
        return;
    turn_off();
    pthread_join(Q.thread, NULL);
    pthread_cond_destroy(&Q.cond);
    free(Q.mem);
    log_tick(1);
}

void ui_pace_frame(const uint8_t *data, size_t len, uint64_t sent_ns)
{
    int kept = 0;
    uint32_t off = 0;
    pthread_mutex_lock(&g_turn);
    pthread_mutex_lock(&g_q);
    if (Q.on) {
        int64_t now = now_us(), first = pace_first(&Q.p), r = pace_arrive(&Q.p, now, (int64_t)(sent_ns / 1000u));
        if (!Q.log_from)
            Q.log_from = now;
        Q.f.frames++;
        if (r > now || pace_kept(&Q.p)) {
            kept = room(len, &off);
            if (kept) {
                struct unit *u = &Q.unit[Q.p.head % PACE_KEPT];
                u->off = off;
                u->len = (uint32_t)len;
                u->came = now;
                pace_keep(&Q.p, r);
                Q.f.kept++;
            } else {
                give_all(UI_PACE_ROOM);
                now = gap();
            }
        }
        if (!kept) {
            pace_gave(&Q.p, now);
            Q.given = now;
        } else if (pace_first(&Q.p) != first) {
            pthread_cond_signal(&Q.cond);
        }
    }
    pthread_mutex_unlock(&g_q);
    /* Until g_turn is let go nobody gives, so nobody reads these bytes yet. */
    if (kept)
        memcpy(Q.mem + off, data, len);
    else
        Q.give(Q.user, data, len);
    pthread_mutex_unlock(&g_turn);
    log_tick(0);
}

void ui_pace_flush(enum ui_pace_why why)
{
    pthread_mutex_lock(&g_turn);
    pthread_mutex_lock(&g_q);
    give_all(why);
    pthread_mutex_unlock(&g_q);
    pthread_mutex_unlock(&g_turn);
}

void ui_pace_input(int release)
{
    pthread_mutex_lock(&g_q);
    if (Q.on) {
        unsigned n = pace_input(&Q.p, now_us(), release);
        Q.f.input += n;
        if (n)
            pthread_cond_signal(&Q.cond);
    }
    pthread_mutex_unlock(&g_q);
}
#endif
