/* How fast this car can show CarPlay's pictures. */
#ifndef CPL_PLAN_H
#define CPL_PLAN_H

#ifdef __cplusplus
extern "C" {
#endif

/* What BMW's video output takes, and so the most while the DSP waits for it. */
#define CPL_PIC_TVO_FPS 25

/* 1: this car's DSP image may run without waiting for BMW's video output (CPR_HF_TVOFREE, rgb_mailbox.h), so more than
 * CPL_PIC_TVO_FPS pictures a second can be shown. Only 2363004, the one it was driven on. Reads the DSP image file: once
 * per session, not per picture. */
int cpl_plan_tvofree_ok(void);

#ifdef __cplusplus
}
#endif

#endif
