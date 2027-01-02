/* The statistics box over CarPlay (OPTION held, README "Statistics over CarPlay"): what libcicplay (statbox.c) counts for the
 * box's own process (src/statbox/statbox.c), which only runs while the box is wanted. */
#ifndef CIC_STATBOX_H
#define CIC_STATBOX_H

#define STATBOX_SHM "/cpl_statbox"
#define STATBOX_MAGIC 0x31585453u
#define STATBOX_RING 128            /* a power of 2, more than the pictures of one update */
#define STATBOX_HOLD_MS 1500        /* OPTION held for so long: the box, not the CIC's menu */
#define STATBOX_FRESH_MS 1000       /* not told for so long that CarPlay is on screen: the box goes (the HMI thread tells every 250 ms) */
#define STATBOX_NO_GAP 0xffffffffu  /* the first picture after CarPlay came on screen */
#define STATBOX_NONE (-1)           /* delay or waiting not known */

struct statbox_flip { unsigned at_ms, gap_us; int delay_us, waiting; };

struct statbox_shared {
    volatile unsigned magic, pid;   /* HmiMain's */
    volatile int quit;
    volatile int visible;           /* CarPlay has the screen, no camera or PDC */
    volatile unsigned visible_ms;   /* when that was last said */
    volatile unsigned bytes;        /* of video from the phone; wraps */
    volatile unsigned lost;         /* pictures that never came on screen, since the box was opened */
    volatile unsigned flips;        /* written after its entry in ring */
    struct statbox_flip ring[STATBOX_RING];
};

#ifdef __cplusplus
extern "C" {
#endif
/* None of these waits. While the box is closed the first three return at once. */
int statbox_on(void);
void statbox_bytes(unsigned n);                     /* the video's receiving thread */
/* flip thread: a new picture is on screen. delay: us since it arrived; waiting: pictures sent to the DSP and not decoded;
 * lost: a count of pictures not shown that only grows, until the DSP starts again. */
void statbox_flip(long long now_us, int delay_us, int waiting, unsigned lost);
void statbox_visible(int visible);
int statbox_toggle(int (*log)(const char *line));   /* HMI thread; 1: it is opening now */
void statbox_stop(void);
#ifdef __cplusplus
}
#endif
#endif
