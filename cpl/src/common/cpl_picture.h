/* The picture modes: all that each of them is, and the only place with these numbers. cpl_plan.h says how one gets into
 * force for a session.
 *
 *            size       offered     on the screen   tvofree
 *  Sharp     1280x480   maxfps.txt  as it is        above 25  the default: CarPlay as it always was
 *  Balanced  840x320    30          stretched       yes       not driven yet at this width. At 800x320, one drive of 4.3 min on DSP
 *                                                             image 2363004: 25.5 to 30.1 shown a second, at most 3 waiting
 *  Smooth    640x240    30          stretched       yes       the lightest to decode; used in a car at 720x240, not measured
 *
 * The panel is 8:3. 640x240 is exactly that. 320 lines would need 853 1/3 pixels: 840 is the nearest width that the DSP's widening
 * takes (hup.h: a multiple of 40, and of 8), 1.6 % too wide on the screen. 800x320 was 6.7 % too wide, 720x240 11 % too narrow.
 *
 * fps: the highest rate offered to the iPhone, in steps of 5 (ap_info.c); 0: CPL_FPS_TXT, else CPL_FPS. Up to 30 each stretched
 *   picture stays for two of the panel's 59.3 refreshes (rgb_route.c quad_pace); 30 is the only even rate between 20 and 60.
 * stretch: to the full screen (l1_quad.h, which takes these two sizes).
 * tvofree: the DSP does not wait for BMW's own video output, which takes 25 pictures a second and no more. Needed above 25,
 *   without use below. Only on DSP image 2363004, the one it was driven on: on the others the DSP waits as it always did, and
 *   the two modes offer 25 (cpl_plan.c), and so does Sharp when maxfps.txt says more (cicplay.c). */
#ifndef CPL_PICTURE_H
#define CPL_PICTURE_H

enum { CPL_PIC_SHARP, CPL_PIC_BALANCED, CPL_PIC_SMOOTH, CPL_PICS, CPL_PIC_DEFAULT = CPL_PIC_SHARP };

struct cpl_picture { const char *name; short w, h, fps; unsigned char stretch, tvofree; };
static const struct cpl_picture kCplPicture[CPL_PICS] = {
    {"sharp", 1280, 480, 0, 0, 0},
    {"balanced", 840, 320, 30, 1, 1},
    {"smooth", 640, 240, 30, 1, 1},
};

/* What BMW's video output takes, and so the most without tvofree. Also offered to screen mirroring in the stretched modes:
 * its picture (at most 1040x480) is as large as in Sharp and never stretched. */
#define CPL_PIC_TVO_FPS 25

#endif
