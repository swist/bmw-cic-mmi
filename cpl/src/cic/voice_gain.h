/* Louder speech: a gain for CarPlay's prompts and Siri, with a peak limiter (voice_qnx.c, play_main).
 *
 * Quiet speech gets the whole gain. Where that would pass full scale the gain is lowered at that very sample, never under
 * 1, and comes back over about 0.1 s: nothing clips, nothing is quieter than without it, and no delay is added.
 * Pure C, no CIC calls: cpl/tests/voice_gain_test.c. */
#ifndef VOICE_GAIN_H
#define VOICE_GAIN_H

#include <stdint.h>

#include "voice_gain_db.h"

#define VG_ONE 4096                 /* a gain of 1 */
#define VG_RELEASE 11               /* the peak held falls by 1/2048 a sample: 128 ms at 16 kHz */

struct voice_gain {
    int32_t now, want;              /* the gain without the limiter; now moves to want by 1 a sample (+6 dB: 0.26 s) */
    int32_t peak;                   /* the peak held */
    int32_t in_peak;                /* for the log, since vg_start */
    double in_sq;
    unsigned long samples, limited;
};

/* dB (0..VG_DB_MAX, rounded down to a step) -> gain */
static int32_t vg_from_db(int db)
{
    static const int32_t k[VG_DB_MAX / VG_DB_STEP + 1] = {VG_ONE, 5786, 8173, 11544};
    return k[db < 0 ? 0 : db > VG_DB_MAX ? VG_DB_MAX / VG_DB_STEP : db / VG_DB_STEP];
}

/* A phrase starts: at this gain at once. */
static void vg_start(struct voice_gain *g, int32_t gain)
{
    g->now = g->want = gain;
    g->peak = g->in_peak = 0;
    g->in_sq = 0;
    g->samples = g->limited = 0;
}

/* acc: the mixed samples; out: what is played. */
static void vg_run(struct voice_gain *g, const int32_t *acc, int16_t *out, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        int32_t x = acc[i], a, k, y;
        x = x > 32767 ? 32767 : x < -32768 ? -32768 : x;
        a = x < 0 ? -x : x;
        if (a > g->in_peak)
            g->in_peak = a;
        g->in_sq += (double)a * a;
        if (g->now != g->want)
            g->now += g->now < g->want ? 1 : -1;
        g->peak -= g->peak >> VG_RELEASE;
        if (a > g->peak)
            g->peak = a;
        k = g->now;
        if (k > VG_ONE && g->peak * k > 32767 * VG_ONE) {   /* at most 32768 * 11544: fits */
            k = 32767 * VG_ONE / g->peak;
            if (k < VG_ONE)
                k = VG_ONE;                                 /* -32768 */
            g->limited++;
        }
        y = x * k / VG_ONE;
        out[i] = (int16_t)y;
    }
    g->samples += (unsigned long)n;
}

#endif
