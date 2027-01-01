/* Full screen from a 640 or 840 px wide CarPlay picture by Carmine's 2D engine (the picture modes Balanced and
 * Smooth, taken out on 1 Jan 2027: nothing offers such a picture any more, so none of this runs). The capture unit has no part in it.
 *
 *   DSP      widens each row to 1280 (com/c64avc/shim/c64x/hup.h, CPR_FMT_STRETCH) and writes the picture into one of
 *            three source surfaces in VRAM: 1280 x h, 4096 bytes a row
 *   engine   makes 480 lines of h, from there into one of two 1280x480 surfaces: rectangles copied line by line, the
 *            added lines blended half and half from their neighbours (l1_quad.c)
 *   L1       shows that surface, by registers, as it shows the DSP's own surfaces otherwise (l1_flip)
 *
 * Four bytes Cb Y0 Cr Y1 go as one ARGB8888 pixel: right as long as the stretch is vertical only and the engine passes or
 * mixes each byte by itself. It is on from the first picture on: the surfaces and the drawing context are made at the
 * Connect. A picture that is not done at once leaves the last one on the screen, and is shown when it is, however late. If none
 * gets done for 3 s, the engine hangs, the surfaces cannot be had, or the driver or the DSP is not the one this was made for,
 * the picture is shown small and unstretched from then on (a "quad: GIVEN UP" or "RESULT: OFF" line in the log): until
 * CarPlay is opened again, or the CIC restarts.
 *
 * Threads: a worker of its own makes every libgf call, on its own device handle: gf_draw_begin waits for a lock that all
 * processes drawing with libgf share. Nobody else waits for it without a limit. The other way round: while the worker holds
 * it, the HMI cannot draw (well under a ms; in the log as "held"), and if HmiMain dies then, not until the CIC restarts.
 * Hence l1_quad_emergency(). */
#ifndef CIC_L1_QUAD_H
#define CIC_L1_QUAD_H

#include <stdint.h>

#include "lmgr_gf_api.h"

#define L1Q_NSRC 3
#define L1Q_NDST 2
#define L1Q_STRIDE 4096u            /* of the source surfaces */
#define L1Q_H_MAX 320u
/* The pictures taken, 640x240 and 840x320: the width of those of h lines, 0: none is taken. */
static inline unsigned l1_quad_width(unsigned h)
{
    return h == L1Q_H_MAX ? 840u : h == 240u ? 640u : 0u;
}

/* The car's calls (dlsym'd; the host test fills them). Arguments as libgf's bodies read them. */
struct l1q_api {
    gf_dev_attach_fn dev_attach;
    gf_dev_select_zone_fn zone;
    int (*meminfo)(gf_handle dev, unsigned *words);   /* may be missing */
    gf_surface_get_info_fn info;
    gf_surface_free_fn free;
    int (*create)(gf_handle *surf, gf_handle dev, int w, int h, unsigned format, void *palette, unsigned flags);
    int (*ctx_create)(gf_handle *ctx);
    int (*ctx_surface)(gf_handle ctx, gf_handle surf);
    void (*ctx_filter)(gf_handle ctx, int filter);
    void (*ctx_fgcolor)(gf_handle ctx, unsigned argb);
    int (*begin)(gf_handle ctx);
    int (*blit2)(gf_handle ctx, gf_handle src, gf_handle dst, int sx1, int sy1, int sx2, int sy2, int dx, int dy);
    int (*rect)(gf_handle ctx, int x1, int y1, int x2, int y2);
    int (*flush)(gf_handle ctx);
    void (*end)(gf_handle ctx);
};
extern struct l1q_api g_l1qapi;

/* HMI thread, at each set-up of the route in a stretched mode. 1: ready. 0: the worker is getting ready, or it cannot be had. */
int l1_quad_start(void);
/* Any thread, before the first set-up, in a stretched mode: the worker gets ready. Returns at once. */
void l1_quad_early(void);
/* It is at that, or about to be. */
int l1_quad_preparing(void);
/* 1: pictures can be drawn. */
int l1_quad_ready(void);
/* Those of h lines. */
int l1_quad_takes(unsigned h);
/* The PCI bus address of source surface i. */
uint32_t l1_quad_src_bus(int i);
/* Destination i: its handle and its place in VRAM (L1DA). */
gf_handle l1_quad_dst(int i, uint32_t *da);
/* HMI thread, at a set-up in another mode: deletes the mark that a hang left (cpl_paths.h CPL_STRETCH_MARK). */
void l1_quad_unmark(void);
/* HmiMain is ending, by a signal (from its handler) or by exit() (0): no more drawing, and up to 20 ms for the worker to
 * give libgf's lock back, unless it is the worker that crashed. */
void l1_quad_emergency(int sig);

/* Flip thread: source src, h lines, stretched into the destination that is not on the screen (*dst). Bounded. 0: drawn, and the
 * engine is done with it. Else nothing is to be shown: 1 this one did not get done, to be tried again, 2 it cannot be had any
 * more (l1_quad_ready 0). again: the same picture as at the last call, which gave 1. */
int l1_quad_draw(int src, unsigned h, int again, int *dst);
/* Flip thread: after a 1, whether that picture is still being drawn. Then no later one may be acknowledged to the DSP. */
int l1_quad_drawing(void);
/* Flip thread, right before L1 is given that destination: the next drawing goes to the other one. None may be ordered
 * until l1_flip says that it is applied. */
void l1_quad_front(int dst);
/* Flip thread: it is on the screen, lat_ms after the picture came from the phone (< 0: not known); dsp_us: the
 * DSP's time for converting and widening it. For the log. */
void l1_quad_shown(double lat_ms, unsigned dsp_us);
/* Any thread: no more of it until the route is set up again. */
void l1_quad_give_up(const char *why);

#ifndef __QNXNTO__
struct l1q_list { uint32_t *base; int *count, *room; };
/* Host tests: the driver's command list of a context, and a surface's memory. */
extern int (*l1q_test_list)(gf_handle ctx, struct l1q_list *l);
extern volatile uint32_t *(*l1q_test_map)(uint64_t paddr, uint32_t len);
extern const char *l1q_test_file, *l1q_test_mark;
extern volatile uint32_t *l1q_test_gctr;     /* the engine's status register */
#endif

#endif
