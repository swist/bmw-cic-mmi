/* Input pacer of CarPlay's main screen (experimental: off unless the switch pace.on is there, CPL_PACE_ON).
 *
 * The phone sends its pictures evenly and they arrive unevenly. With this, a compressed access unit may wait some
 * milliseconds before it goes to the DSP, so that they leave as evenly as they were sent. After an input nothing waits.
 *
 * Two parts. The policy (struct pace, pace_*) is in this file: when each access unit leaves. No thread, no clock, no
 * memory of its own, integers only, microseconds. ui_pace.c (ui_pace_*) has the queue, the thread and the log.
 *
 * CPL_UI_PACE 0 leaves nothing of either: the build is the same byte for byte. */
#ifndef CIC_UI_PACE_H
#define CIC_UI_PACE_H

#ifndef CPL_UI_PACE
#define CPL_UI_PACE 1
#endif

#if CPL_UI_PACE
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define PACE_MAX_US 90000      /* longest wait, and the most the offset may be over the smallest delay */
#define PACE_UP_US 12000       /* the offset goes back up to the known one by at most this much a picture ... */
#define PACE_DOWN_US 500       /* ... and comes down by this much */
#define PACE_REACT_US 40000    /* what the phone sent less than this after an input is not its answer yet */
#define PACE_GAP_US 1000       /* least time between two that waited */
#define PACE_ODD_US 1000000    /* a delay this far from the smallest one: the phone's clock jumped */
#define PACE_DRIFT 5000        /* the smallest delay rises 1 us every this many: 200 ppm */
#define PACE_SEEN 60           /* delays remembered */
#define PACE_SEEN_MIN 8        /* fewer: no known offset yet */
#define PACE_KEPT 16           /* most access units waiting */
#define PACE_NONE (-(1LL << 62))

struct pace {
    int64_t t, e;              /* the last one's arrival (our clock) and sending time (the phone's) */
    int64_t m, rest;           /* smallest delay t - e; rest: time not yet turned into drift (< PACE_DRIFT) */
    int64_t off;               /* the offset: one sent at e is to leave at e + off */
    int64_t input, answered;   /* the last input, and the last one whose first answer has come */
    int64_t last, gone;        /* when the last one taken leaves, and the last one that left did */
    int64_t due[PACE_KEPT];    /* the ones waiting: tail (oldest) to head */
    unsigned head, tail;
    unsigned jumps;            /* times everything was forgotten (for the log) */
    unsigned ignored;          /* buttons let go that did nothing (for the log) */
    int n, at;                 /* delays remembered; seen[at] is the next to be replaced */
    int64_t seen[PACE_SEEN], sorted[PACE_SEEN];
};

static inline int64_t pace_min(int64_t a, int64_t b) { return a < b ? a : b; }
static inline int64_t pace_max(int64_t a, int64_t b) { return a > b ? a : b; }

/* Forgets the phone's clock and what came of it. When the last one leaves stays: that is our clock and the order. */
static inline void pace_forget(struct pace *p)
{
    p->n = p->at = 0;
    p->rest = 0;
    p->off = p->input = p->answered = PACE_NONE;
}

static inline void pace_start(struct pace *p)
{
    memset(p, 0, sizeof *p);
    p->last = p->gone = PACE_NONE;
    pace_forget(p);
}

static inline unsigned pace_kept(const struct pace *p) { return p->head - p->tail; }

/* When the oldest one waiting leaves; PACE_NONE: none waits. */
static inline int64_t pace_first(const struct pace *p)
{
    return pace_kept(p) ? p->due[p->tail % PACE_KEPT] : PACE_NONE;
}

/* The known offset: 75 % of the last delays were at most this. PACE_NONE: too few seen. */
static inline int64_t pace_known(const struct pace *p)
{
    return p->n < PACE_SEEN_MIN ? PACE_NONE : pace_min(p->m + PACE_MAX_US, p->sorted[p->n * 3 / 4]);
}

static inline void pace_learn(struct pace *p, int64_t d)
{
    int i = 0;
    if (p->n == PACE_SEEN) {
        while (i < PACE_SEEN - 1 && p->sorted[i] != p->seen[p->at])
            i++;
        for (p->n--; i < p->n; i++)
            p->sorted[i] = p->sorted[i + 1];
    }
    for (i = p->n++; i > 0 && p->sorted[i - 1] > d; i--)
        p->sorted[i] = p->sorted[i - 1];
    p->sorted[i] = d;
    p->seen[p->at] = d;
    p->at = (p->at + 1) % PACE_SEEN;
}

/* All that wait leave now, in order and PACE_GAP_US apart. Returns how many were to leave later than that. */
static inline unsigned pace_empty(struct pace *p, int64_t now)
{
    unsigned i, n = 0;
    p->last = p->gone;
    for (i = p->tail; i != p->head; i++) {
        int64_t r = pace_max(now, p->last + PACE_GAP_US);
        if (r < p->due[i % PACE_KEPT]) {
            p->due[i % PACE_KEPT] = r;
            n++;
        }
        p->last = p->due[i % PACE_KEPT];
    }
    return n;
}

/* An input at u. Returns how many of those waiting leave sooner for it.
 * release: a button let go. The phone may act on the press or on the release, and nobody tells which. So the release
 * counts until something arrives that may be the answer to the last input. After that the phone has acted already: a
 * release would only break the pace of what it is showing, and does nothing. */
static inline unsigned pace_input(struct pace *p, int64_t u, int release)
{
    if (release && p->input != PACE_NONE && p->answered == p->input) {
        p->ignored++;
        return 0;
    }
    p->input = u;
    return pace_empty(p, u);
}

/* One arrived at t (never before the last one or the last input) that the phone sent at e. Returns when it leaves,
 * t or later. The caller then says what it did with it: pace_keep or pace_gave. */
static inline int64_t pace_arrive(struct pace *p, int64_t t, int64_t e)
{
    int64_t d = t - e, r = t;
    if (p->n) {
        p->rest += t - p->t;
        p->m += p->rest / PACE_DRIFT;
        p->rest %= PACE_DRIFT;
        if (e < p->e || d - p->m > PACE_ODD_US || p->m - d > PACE_ODD_US) {
            pace_forget(p);
            pace_empty(p, t);
            p->jumps++;
        }
    }
    p->t = t;
    p->e = e;
    if (!p->n || d <= p->m) {
        p->m = d;
        p->rest = 0;
    }
    pace_learn(p, d);
    if (p->input != PACE_NONE && e + p->m < p->input + PACE_REACT_US) {
        ;                                                   /* sent before the phone could answer: leaves at once */
    } else if (p->input != p->answered) {
        p->answered = p->input;                             /* the first answer: at once, and the offset starts here */
        p->off = pace_min(p->m + PACE_MAX_US, d);
    } else {
        int64_t known = pace_known(p);
        p->off = p->off < known ? pace_min(known, p->off + PACE_UP_US) : p->off - PACE_DOWN_US;
        p->off = pace_min(p->m + PACE_MAX_US, pace_max(d, p->off));
        r = pace_max(t, e + p->off);
    }
    r = pace_max(r, p->last + PACE_GAP_US);
    if (r > t + PACE_MAX_US) {                              /* only the gaps can do this: many sent at one same time */
        pace_empty(p, t);
        r = pace_max(t, p->last + PACE_GAP_US);
    }
    return r;
}

/* The one that arrived waits until r. Only with fewer than PACE_KEPT waiting. */
static inline void pace_keep(struct pace *p, int64_t r)
{
    p->due[p->head++ % PACE_KEPT] = p->last = r;
}

/* The one that arrived left at r, and none waits. */
static inline void pace_gave(struct pace *p, int64_t r)
{
    p->last = p->gone = r;
}

/* The oldest one waiting has left. */
static inline void pace_left(struct pace *p)
{
    p->gone = p->due[p->tail++ % PACE_KEPT];
}

/* Waking up in time. On the CIC a timed wait ends 1 to 2 ms late (wireless/rtl8821c.c, settle_us) and the clock moves
 * 1 ms at a time (net/cp_cycles.h). So the thread asks for a time that much earlier, as it measures it, and what is
 * due within half a millisecond is due. It never asks for less than that half either: it cannot spin. */
#define PACE_NEAR_US 500
#define PACE_LATE_US 1500      /* supposed until measured */
#define PACE_LATE_MAX_US 3000  /* more than this was not the timer: something else had the processor */

/* 0: what leaves at due leaves now. Otherwise when to wake up and look again. */
static inline int64_t pace_wake(int64_t now, int64_t due, int64_t late)
{
    return now + PACE_NEAR_US >= due ? 0 : pace_max(now + PACE_NEAR_US, due - late);
}

/* A wait ended this much after the time asked for. */
static inline int64_t pace_late(int64_t late, int64_t over)
{
    return late + (pace_max(0, pace_min(PACE_LATE_MAX_US, over)) - late) / 8;
}

/* ---------------- ui_pace.c ---------------- */
/* What makes everything leave at once (besides an input). */
enum ui_pace_why { UI_PACE_CONFIG, UI_PACE_ROOM, UI_PACE_CLOSE, UI_PACE_UNWANTED, UI_PACE_WHYS };

/* give: hands one access unit on, exactly as without the pacer; it may drop it. Called on the thread of ui_pace_frame,
 * ui_pace_flush or ui_pace_close, or on the pacer's own, one at a time, in the order they came.
 * thread_up: first thing on the pacer's thread (its priority).
 * One session at a time, before its first access unit. Without memory or a thread (-1) every one is given as it comes. */
int ui_pace_open(void (*give)(void *user, const uint8_t *data, size_t len), void *user, void (*thread_up)(void));
/* Gives what waits, ends the thread and frees the memory. Without ui_pace_open, nothing. */
void ui_pace_close(void);
/* Screen stream thread: one access unit, with the phone's sending time from its header. */
void ui_pace_frame(const uint8_t *data, size_t len, uint64_t sent_ns);
/* Gives all that waits before it returns. None of these four with a lock that give takes. */
void ui_pace_flush(enum ui_pace_why why);
/* Any thread: the user did something; release: let a button go. Never waits for the picture. */
void ui_pace_input(int release);
#endif

#endif
