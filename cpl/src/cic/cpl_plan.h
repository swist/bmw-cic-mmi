/* The picture mode of the CarPlay session: size, rate, stretch and the DSP's pace, as one row of common/cpl_picture.h.
 * Taken once, when a session is started; cicplay.c hands it on to the parts of libcicplay. So a mode chosen during a session
 * changes nothing in it: it is the next one's. */
#ifndef CPL_PLAN_H
#define CPL_PLAN_H

#include "../common/cpl_picture.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The choice, CPL_PIC_*: CPL_PICTURE_TXT holds the mode's name; no file, or something else in it: the default. */
int cpl_picture_file(void);
/* 1 saved; 0 not, the choice before stays. Written beside the old one first: a power cut leaves one or the other. */
int cpl_picture_save(int mode);

/* cicplay_start(), before the session's thread runs: from here on this is the plan. */
void cpl_plan_take(void);
/* That one. Before the first session: the default. */
const struct cpl_picture *cpl_plan(void);

#ifdef __cplusplus
}
#endif

#endif
