/*
 * vwait: what the hand-over of pictures to vdd / tvo costs the decode task, and which pictures are withheld from it
 * while the host asks for that (RGBOUT_HF_TVOFREE, shim.c h264_get_picture). C89 + stdint, no I/O:
 * the PC test (cpl/tools/test_picture_modes.c) compiles it as it is.
 *
 * A "gap" runs from the end of a get-picture call that had a picture to the start of the next decode call: vdd's own
 * work, the wait for a free tvo pool frame, and the wait for the next NAL when none has come yet. The shim cannot
 * tell the last two apart, so the gaps that began with the host's `sent` ahead of `decoded` are also summed on their
 * own. Those are an upper bound of the pool wait, not the pool wait: `sent` counts when the SH4 puts the frame in the
 * host ring, so they still contain the rest of its way to the DSP.
 */
#ifndef VWAIT_H
#define VWAIT_H

#include <stdint.h>
#include <string.h>

#define VW_WINDOW_MS  5000u         /* one log line per 5 s of decoding */
#define VW_LONG_MS    1000u         /* a gap from here on is taken from the ms tick (htime wraps after 68 s) ... */
#define VW_MAX_MS     100000u       /* ... and counts as this at most, so the sums cannot overflow */
#define VW_READY_HOLD 3u            /* tvofree: a picture is handed over only while tvo's ready count is below this */
#define VW_POOL       10u           /* tvo's pool frames: a higher "ready count" is none, nothing is withheld on it */
#define VW_HOLD_RUN   25u           /* safety valve: after this many withheld in a row, one is handed over anyway */

typedef struct vwait {
    uint32_t n, sum, max;           /* this window: gaps, us */
    uint32_t qn, qsum;              /* of them those with the next picture on its way */
    uint32_t held, given, empty;    /* pictures withheld / handed over, get-picture calls without a picture */
    uint32_t rmin, rmax;            /* tvo's ready count, sampled at both ends of the gaps */
    uint32_t win_ms;                /* ms tick at the window's start */
    int open, open_q, have_win;
    uint32_t forced;                /* this window: hand-overs by the safety valve (also in given) */
    uint32_t total, run;            /* since vw_reset, vw_next keeps them: pictures withheld; of them in a row now */
} vwait_t;

static void vw_ready(vwait_t *v, uint32_t ready)
{
    if (ready < v->rmin)
        v->rmin = ready;
    if (ready > v->rmax)
        v->rmax = ready;
}

static void vw_reset(vwait_t *v)
{
    memset(v, 0, sizeof(*v));
    v->rmin = 0xffffffffu;
}

/* 1: this picture is withheld from vdd. on: the host asked for it (and the picture went the PCI way). */
static int vw_hold(int on, uint32_t ready)
{
    return on && ready >= VW_READY_HOLD && ready <= VW_POOL;
}

/* vw_hold with the safety valve, once per picture: vdd sees at least one in VW_HOLD_RUN + 1 even if the ready count is
 * a constant (wrong address); a tvo that stands still gets its pool filled. Any hand-over starts the run again. */
static int vw_withhold(vwait_t *v, int on, uint32_t ready)
{
    if (!vw_hold(on, ready)) {
        v->run = 0;
        return 0;
    }
    if (v->run >= VW_HOLD_RUN) {
        v->run = 0;
        v->forced++;
        return 0;
    }
    v->run++;
    v->total++;
    return 1;
}

/* 1: log this total of withheld pictures at once (1, 2, 4 .. 64, then every 256): the window's line comes from a
 * decode call, so it never comes when vdd stops calling. */
static int vw_milestone(uint32_t total)
{
    return total && (total <= 64u ? !(total & (total - 1u)) : !(total & 255u));
}

/* A get-picture call that had a picture ends: a gap begins. behind: the host has sent more than was decoded. */
static void vw_begin(vwait_t *v, uint32_t ready, int held, int behind)
{
    if (held)
        v->held++;
    else
        v->given++;
    vw_ready(v, ready);
    v->open = 1;
    v->open_q = behind;
}

/* A decode call starts, us (htime) and ms (tick) after the last vw_begin. 1: the window is over, log and vw_next. */
static int vw_end(vwait_t *v, uint32_t us, uint32_t ms, uint32_t ready, uint32_t now_ms)
{
    if (!v->open)
        return 0;
    v->open = 0;
    if (ms >= VW_LONG_MS)
        us = (ms < VW_MAX_MS ? ms : VW_MAX_MS) * 1000u;
    vw_ready(v, ready);
    v->n++;
    v->sum += us;
    if (us > v->max)
        v->max = us;
    if (v->open_q) {
        v->qn++;
        v->qsum += us;
    }
    if (!v->have_win) {
        v->have_win = 1;
        v->win_ms = now_ms;
    }
    return now_ms - v->win_ms >= VW_WINDOW_MS;
}

static void vw_next(vwait_t *v, uint32_t now_ms)
{
    uint32_t total = v->total, run = v->run;

    vw_reset(v);
    v->total = total;
    v->run = run;
    v->have_win = 1;
    v->win_ms = now_ms;
}

#endif
