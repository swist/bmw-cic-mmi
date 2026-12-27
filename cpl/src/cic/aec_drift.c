/* The drift of a device's clock against its timeline (aec_drift.h). */
#include "aec_drift.h"

#include <math.h>

#define RATE_MAX 0.005f         /* 5 ms/s: more is not a clock */
#define FIT_MIN 5               /* windows before the line's own rate is used (10 s); the last known one until then */
#define SPREAD_MAX 48.0f        /* 3 ms: a window further than this from the line, and the queue is not a clock */
#define SLEW_MAX 0.0005f        /* 0.5 ms/s: how fast the offset is drawn to the line, so the echo never jumps */

void aec_drift_reset(struct aec_drift *d)
{
    d->start = 0;
    d->have = d->n = d->w = 0;
    d->at = 0;
    d->off = d->rate = 0;
    d->steady = 0;
}

double aec_drift_at(const struct aec_drift *d, uint64_t slot)
{
    if (!d->at)
        return 0;
    return (double)d->off + (double)d->rate * (double)(int64_t)(slot - d->at);
}

/* A window is complete; `end`: the slot after it. */
static void window_done(struct aec_drift *d, uint64_t end)
{
    float sx = 0, sy = 0, sxx = 0, sxy = 0, slope, mid, now, spread = 0, pull;
    int i;
    d->y[d->w] = d->min;
    d->w = (d->w + 1) % AEC_DRIFT_WINDOWS;
    if (d->n < AEC_DRIFT_WINDOWS)
        d->n++;
    if (d->n < FIT_MIN) {
        d->off = d->min;
        d->rate = d->known;
        d->at = end;
        return;
    }
    /* x: windows before the last one, 0 .. -(n - 1) */
    for (i = 0; i < d->n; i++) {
        const float x = (float)-i, y = d->y[(d->w - 1 - i + 2 * AEC_DRIFT_WINDOWS) % AEC_DRIFT_WINDOWS];
        sx += x;
        sy += y;
        sxx += x * x;
        sxy += x * y;
    }
    slope = ((float)d->n * sxy - sx * sy) / ((float)d->n * sxx - sx * sx);
    mid = (sy - slope * sx) / (float)d->n;              /* the line at the last window */
    for (i = 0; i < d->n; i++) {
        const float y = d->y[(d->w - 1 - i + 2 * AEC_DRIFT_WINDOWS) % AEC_DRIFT_WINDOWS];
        const float e = fabsf(y - (mid - slope * (float)i));
        if (e > spread)
            spread = e;
    }
    now = (float)aec_drift_at(d, end);
    d->at = end;
    d->off = now;
    slope /= AEC_DRIFT_WINDOW;
    if (spread > SPREAD_MAX || slope > RATE_MAX || slope < -RATE_MAX) {
        d->steady = 0;                                  /* no clock to go by: the offset stays, the tracker follows */
        d->rate = 0;
        return;
    }
    pull = (mid + slope * AEC_DRIFT_WINDOW / 2 - now) / (4.0f * AEC_DRIFT_WINDOW);
    if (!d->steady && d->n == FIT_MIN)
        d->off = mid + slope * AEC_DRIFT_WINDOW / 2, pull = 0;
    if (pull > SLEW_MAX)
        pull = SLEW_MAX;
    else if (pull < -SLEW_MAX)
        pull = -SLEW_MAX;
    d->steady = 1;
    d->known = slope;
    d->rate = slope + pull;
}

int aec_drift_add(struct aec_drift *d, uint64_t slot, long err)
{
    int made = 0;
    if (d->have && slot - d->start >= AEC_DRIFT_WINDOW) {
        window_done(d, slot);
        d->have = 0;
        made = 1;
    }
    if (!d->have) {
        d->start = slot;
        d->min = (float)err;
        d->have = 1;
    } else if ((float)err < d->min) {
        d->min = (float)err;
    }
    return made;
}
