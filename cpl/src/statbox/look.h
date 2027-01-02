/* The statistics box's text and picture. Whole numbers only; nothing of the CIC's in here, so that a PC can draw it too. */
#ifndef STATBOX_LOOK_H
#define STATBOX_LOOK_H
#include <stdio.h>
#include <string.h>
#include "statbox.h"

#define SCALE 2
#define CELL_W (6 * SCALE)
#define LINE_H 21
#define COLS 24
#define ROWS 6
#define VALUE_AT 10                 /* the column the values begin in */
#define MARGIN 10
#define BOX_W (COLS * CELL_W + 2 * MARGIN)
#define BOX_H (ROWS * LINE_H + 2 * MARGIN - 7)
#define BACK 0xff101012u
#define LABEL 0xff98989du
#define VALUE 0xffffffffu

static unsigned pic[BOX_H][BOX_W];

/* 5 x 7, a row's leftmost dot is bit 4 */
static const struct { char c; unsigned char row[7]; } font[] = {
    {'A', {0x0e, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11}}, {'B', {0x1e, 0x11, 0x11, 0x1e, 0x11, 0x11, 0x1e}},
    {'D', {0x1e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1e}}, {'E', {0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x1f}},
    {'F', {0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x10}}, {'G', {0x0e, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0e}},
    {'I', {0x0e, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0e}}, {'K', {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}},
    {'L', {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1f}}, {'M', {0x11, 0x1b, 0x15, 0x15, 0x11, 0x11, 0x11}},
    {'N', {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11}}, {'O', {0x0e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e}},
    {'P', {0x1e, 0x11, 0x11, 0x1e, 0x10, 0x10, 0x10}}, {'R', {0x1e, 0x11, 0x11, 0x1e, 0x14, 0x12, 0x11}},
    {'S', {0x0f, 0x10, 0x10, 0x0e, 0x01, 0x01, 0x1e}}, {'T', {0x1f, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}},
    {'W', {0x11, 0x11, 0x11, 0x15, 0x15, 0x1b, 0x11}}, {'Y', {0x11, 0x11, 0x0a, 0x04, 0x04, 0x04, 0x04}},
    {'0', {0x0e, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0e}}, {'1', {0x04, 0x0c, 0x04, 0x04, 0x04, 0x04, 0x0e}},
    {'2', {0x0e, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1f}}, {'3', {0x1e, 0x01, 0x01, 0x0e, 0x01, 0x01, 0x1e}},
    {'4', {0x02, 0x06, 0x0a, 0x12, 0x1f, 0x02, 0x02}}, {'5', {0x1f, 0x10, 0x1e, 0x01, 0x01, 0x11, 0x0e}},
    {'6', {0x0e, 0x10, 0x10, 0x1e, 0x11, 0x11, 0x0e}}, {'7', {0x1f, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}},
    {'8', {0x0e, 0x11, 0x11, 0x0e, 0x11, 0x11, 0x0e}}, {'9', {0x0e, 0x11, 0x11, 0x0f, 0x01, 0x01, 0x0e}},
    {'.', {0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x06}}, {'-', {0x00, 0x00, 0x00, 0x1f, 0x00, 0x00, 0x00}},
    {'/', {0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10}}
};

/* ---------------- one update's numbers ---------------- */
struct stat_now { unsigned at_ms, bytes, flips; };
struct stat_sum { unsigned kbit, fps10, gap_avg, gap_max, lost; int gaps, delay_avg, delay_max, waiting; };

static struct stat_now stat_take(const struct statbox_shared *s, unsigned ms)
{
    struct stat_now n;
    n.at_ms = ms;
    n.bytes = s->bytes;
    n.flips = s->flips;
    return n;
}

/* What came from a to b. gaps: how many there were to measure; the delay and waiting are STATBOX_NONE if not known. */
static struct stat_sum stat_between(const struct statbox_shared *s, struct stat_now a, struct stat_now b)
{
    struct stat_sum r;
    unsigned ms = b.at_ms - a.at_ms, n = b.flips - a.flips, i, delays = 0;
    unsigned long long gap = 0, delay = 0;
    memset(&r, 0, sizeof r);
    r.delay_avg = r.delay_max = r.waiting = STATBOX_NONE;
    r.lost = s->lost;
    if (!ms)
        return r;
    r.kbit = (unsigned)((unsigned long long)(b.bytes - a.bytes) * 8 / ms);
    r.fps10 = (n * 10000 + ms / 2) / ms;
    if (n > STATBOX_RING - 1)
        n = STATBOX_RING - 1;       /* the oldest entry may be the one being written */
    for (i = b.flips - n; i != b.flips; ++i) {
        struct statbox_flip f = s->ring[i % STATBOX_RING];
        if (f.gap_us != STATBOX_NO_GAP) {
            gap += f.gap_us;
            ++r.gaps;
            if (f.gap_us > r.gap_max)
                r.gap_max = f.gap_us;
        }
        if (f.delay_us >= 0) {
            delay += (unsigned)f.delay_us;
            ++delays;
            if (f.delay_us > r.delay_max)
                r.delay_max = f.delay_us;
        }
        if (f.waiting > r.waiting)
            r.waiting = f.waiting;
    }
    if (r.gaps)
        r.gap_avg = (unsigned)(gap / (unsigned)r.gaps);
    if (delays)
        r.delay_avg = (int)(delay / delays);
    return r;
}

/* ---------------- the picture ---------------- */
static void put(int col, int row, unsigned colour, const char *text)
{
    unsigned g;
    int x, y;
    for (; *text && col < COLS; ++text, ++col)
        for (g = 0; g < sizeof font / sizeof font[0]; ++g)
            if (font[g].c == *text)
                for (y = 0; y < 7 * SCALE; ++y)
                    for (x = 0; x < 5 * SCALE; ++x)
                        if (font[g].row[y / SCALE] >> (4 - x / SCALE) & 1)
                            pic[MARGIN + row * LINE_H + y][MARGIN + col * CELL_W + x] = colour;
}

static void line(int row, const char *label, const char *value)
{
    put(0, row, LABEL, label);
    put(VALUE_AT, row, VALUE, value);
}

static unsigned in_ms(unsigned us) { return us >= 9999500u ? 9999u : (us + 500) / 1000; }

static void look_paint(const struct stat_sum *s)        /* NULL: nothing measured yet */
{
    char b[40];
    int x, y;
    for (y = 0; y < BOX_H; ++y)
        for (x = 0; x < BOX_W; ++x)
            pic[y][x] = BACK;
    strcpy(b, "-");
    if (s)
        snprintf(b, sizeof b, "%u.%u MBIT/S", (s->kbit + 50) / 1000, (s->kbit + 50) / 100 % 10);
    line(0, "BITRATE", b);
    strcpy(b, "-");
    if (s)
        snprintf(b, sizeof b, "%u.%u", s->fps10 / 10, s->fps10 % 10);
    line(1, "FPS", b);
    strcpy(b, "-");
    if (s && s->gaps)
        snprintf(b, sizeof b, "%u / %u MS", in_ms(s->gap_avg), in_ms(s->gap_max));
    line(2, "GAP", b);
    strcpy(b, "-");
    if (s && s->delay_avg >= 0)
        snprintf(b, sizeof b, "%u / %u MS", in_ms((unsigned)s->delay_avg), in_ms((unsigned)s->delay_max));
    line(3, "DELAY", b);
    strcpy(b, "-");
    if (s && s->waiting >= 0)
        snprintf(b, sizeof b, "%d", s->waiting);
    line(4, "WAITING", b);
    strcpy(b, "-");
    if (s)
        snprintf(b, sizeof b, "%u", s->lost);
    line(5, "SKIPPED", b);
}
#endif
