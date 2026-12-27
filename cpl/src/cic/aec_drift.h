/* How far a device's clock has moved from the timeline that counts its samples (voice_qnx.c), and how fast it moves.
 *
 * Why: FABSDS and FACBMIC do not run at 16000 Hz of CLOCK_MONOTONIC. On B1107-501-1123L the microphone's timeline falls
 * behind by 1.55 ms a second and FABSDS's goes ahead by 0.4: the echo, which stays where it is in the car, moved
 * by -1.95 ms/s between the two timelines. The canceller had to chase it all through a call, lost it over a pause,
 * and after 8.5 minutes it was outside the tracker's -600..+600 ms for the rest of the call.
 *
 * The device's queue says where a block really is, late by however long the thread took to ask, so the earliest of
 * a window's answers is the good one. A line through the last windows gives the offset and the rate. */
#ifndef CIC_AEC_DRIFT_H
#define CIC_AEC_DRIFT_H

#include <stdint.h>

#define AEC_DRIFT_WINDOW 32000             /* 2 s of 16 kHz slots */
#define AEC_DRIFT_WINDOWS 32               /* the line goes through the last 64 s */

struct aec_drift {
    uint64_t start;                        /* the window being filled: its first slot */
    int have;                              /* it has an answer */
    float min;                             /* its earliest one, samples */
    float y[AEC_DRIFT_WINDOWS];            /* the last windows' */
    int n, w;
    /* the offset (true slot minus the timeline's) at slot `at`, in samples, and its samples per slot from there on */
    uint64_t at;
    float off, rate;
    float known;                           /* the last rate measured: a call's start uses it. Kept by a reset */
    int steady;                            /* the windows lie on a line: the offset can be trusted */
};

/* The timeline was placed again: offset 0 until measured. */
void aec_drift_reset(struct aec_drift *d);
/* A block at `slot` of the timeline, which the device's queue puts err samples later. Returns 1 when off, rate and
 * steady are new. */
int aec_drift_add(struct aec_drift *d, uint64_t slot, long err);
/* The offset at `slot`, in samples. */
double aec_drift_at(const struct aec_drift *d, uint64_t slot);

#endif
