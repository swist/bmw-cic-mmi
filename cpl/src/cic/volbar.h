/* The volume bar ("Volume bar" on the Settings page): what libcicplay inside HmiMain (volbar_hook.c) and the bar's own
 * process (src/volbar/volbar.c) share, and the calls the plugin makes. */
#ifndef CIC_VOLBAR_H
#define CIC_VOLBAR_H

#include <semaphore.h>

#define VOLBAR_SHM "/cpl_volbar"
#define VOLBAR_MAGIC 0x31424c56u
#define VOLBAR_APP 60               /* in HmiMain's application manager: the application in front (the camera guard reads it too) */

struct volbar_shared {
    volatile unsigned magic;
    sem_t sem;                      /* posted when something below has changed */
    volatile unsigned shows;        /* how often the bar was to be shown: another number, show it */
    volatile int level, top;        /* what it shows, 0 = muted or no volume */
    volatile int dark;              /* CarPlay is dark ("Dark mode") */
    volatile int quit;              /* the bar's process is to end */
    volatile unsigned pid, app_at, app_vptr;   /* HmiMain and its application manager, for the bar to read; app_at 0: not found */
};

/* HMI thread, neither ever waits. start: does nothing while it runs. log: one line to plugin.log. */
void volbar_start(int (*log)(const char *line));
void volbar_stop(void);

/* cpl_hmi.cpp (Dark mode): 1 when CarPlay was told to be dark, 0 when light or not known. */
int cpl_hmi_dark(void);

#endif
