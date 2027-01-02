/* The bar's picture, 400 x 52 pixels: CarPlay light, CarPlay dark, iDrive. Whole numbers only. */
#ifndef VOLBAR_LOOK_H
#define VOLBAR_LOOK_H
#include "volbar.h"
typedef unsigned char u8;
typedef unsigned int u32;
#define BAR_W 400
#define BAR_H 52
enum look { LOOK_IDRIVE, LOOK_LIGHT, LOOK_DARK };
#define CLEAR 0u                               /* the screen shows through; nothing else has this colour */
#define SOLID(c) (0xff000000u | (c))
static u32 pic[BAR_H][BAR_W];
static int look_h(enum look k) { return k == LOOK_IDRIVE ? 52 : 46; }

static u32 mix(u32 a, u32 b, int k, int n)     /* k of n parts from a to b */
{
    u32 c = 0; int s;
    for (s = 0; s < 24; s += 8) {
        int x = a >> s & 255, y = b >> s & 255;
        c |= (u32)(x + (y - x) * k / n) << s;
    }
    return SOLID(c);
}

/* Shapes are measured in eighths of a pixel, 16 samples a pixel. */
static int iabs(int v) { return v < 0 ? -v : v; }
static int in_round(int x, int y, int w, int h, int r) /* a rounded box from 0,0; all in eighths */
{
    int dx = x < r ? r - x : x > w - r ? x - (w - r) : 0, dy = y < r ? r - y : y > h - r ? y - (h - r) : 0;
    return x >= 0 && y >= 0 && x <= w && y <= h && dx * dx + dy * dy <= r * r;
}
static int part(int px, int py, int x, int y, int w, int h, int r) /* 0..16 of the pixel is inside; the box in eighths */
{
    int i, j, n = 0, l = px * 8 - x, t = py * 8 - y;
    if (l >= r && l + 8 <= w - r && t >= 0 && t + 8 <= h) return 16;
    if (l + 8 <= 0 || t + 8 <= 0 || l >= w || t >= h) return 0;
    for (j = 1; j < 8; j += 2) for (i = 1; i < 8; i += 2) n += in_round(l + i, t + j, w, h, r);
    return n;
}
static void fill(int x, int y, int w, int h, int r, u32 c) /* a rounded box in eighths over what is there */
{
    int px, py;
    for (py = y / 8; py * 8 < y + h && py < BAR_H; ++py)
        for (px = x / 8; px * 8 < x + w && px < BAR_W; ++px) {
            int n = part(px, py, x, y, w, h, r);
            if (n) pic[py][px] = mix(pic[py][px], c, n, 16);
        }
}

/* The loudspeaker on a grid of 20 units, 9 eighths of a pixel each: about 22 pixels high. */
#define UNIT 9
#define ICON_W 30
#define ICON_H 23
static int in_icon(int x, int y, int waves, int muted)
{
    int dy = iabs(y - 10 * UNIT), dx, d, i, r;
    if (x >= 0 && x <= 4 * UNIT && dy <= 3 * UNIT) return 1;
    if (x >= 4 * UNIT && x <= 10 * UNIT && dy * 6 <= 3 * UNIT * 6 + (x - 4 * UNIT) * 5) return 1;
    if (muted) {
        dx = iabs(x - 18 * UNIT);
        return dx <= 4 * UNIT + 4 && dy <= 4 * UNIT + 4 && iabs(dx - dy) <= 12;
    }
    dx = x - 11 * UNIT;
    if (dx <= 0 || dy > dx) return 0;
    d = dx * dx + dy * dy;
    for (i = 0; i < waves; ++i) {
        r = (3 + 4 * i) * UNIT + 4;
        if (d >= (r - 8) * (r - 8) && d <= (r + 8) * (r + 8)) return 1;
    }
    return 0;
}

/* The same size, for a call: a handset, lying along the diagonal a, b across it. */
static int in_phone(int x, int y)
{
    int dx = x - 112, dy = y - 96, a = iabs(dx + dy) * 181 / 256, b = (dx - dy) * 181 / 256;
    return (a <= 92 && b <= a * a / 700 - 14 && b >= a * a / 420 - 42) || in_round(a - 44, b + 30, 50, 60, 14);
}
/* For the navigation: an arrow, two triangles that share the line from its tip to its notch. */
static int in_three(int x, int y, const short *p)
{
    int i, left = 0;
    for (i = 0; i < 6; i += 2) {
        int n = (i + 2) % 6;
        left += (p[n] - p[i]) * (y - p[i + 1]) >= (p[n + 1] - p[i + 1]) * (x - p[i]);
    }
    return left == 3;
}
static int in_arrow(int x, int y)
{
    static const short half[2][6] = {{198, 8, 102, 104, 20, 86}, {198, 8, 120, 182, 102, 104}};
    return in_three(x, y, half[0]) || in_three(x, y, half[1]);
}
static void icon(int x, int y, int waves, int muted, int kind, u32 c) /* kind: VOLBAR_SPEAKER ...; muted is the same for all */
{
    int px, py, i, j;
    for (py = 0; py < ICON_H; ++py) for (px = 0; px < ICON_W; ++px) {
        int n = 0;
        for (j = 1; j < 8; j += 2) for (i = 1; i < 8; i += 2) {
            int u = px * 8 + i, v = py * 8 + j;
            n += muted || kind == VOLBAR_SPEAKER ? in_icon(u, v, waves, muted) : kind == VOLBAR_PHONE ? in_phone(u, v) : in_arrow(u, v);
        }
        if (n) pic[y + py][x + px] = mix(pic[y + py][x + px], c, n, 16);
    }
}

/* iDrive's own: a progress bar's rows, top to bottom, and a title's text, read off a picture of its CD/Multimedia page */
static const u32 gold[13] = {0xdfdbce, 0xcabeaa, 0xc2b296, 0xb6a68a, 0xae9a79, 0xa6926d, 0x9e8a61, 0x968259, 0x96794d, 0x967d51,
    0x967d51, 0x967d51, 0x6d5d39};

static void look_frame(enum look k, u32 back)  /* all but what moves */
{
    int x, y, h = look_h(k), r = k == LOOK_IDRIVE ? 6 * 8 : 23 * 8;
    for (y = 0; y < BAR_H; ++y) for (x = 0; x < BAR_W; ++x) pic[y][x] = CLEAR;
    /* the outer edge is hard: a pixel is either the bar's or the screen's */
    for (y = 0; y < h; ++y) for (x = 0; x < BAR_W; ++x) {
        if (part(x, y, 0, 0, BAR_W * 8, h * 8, r) < 8) continue;
        pic[y][x] = SOLID(back);
        if (k == LOOK_IDRIVE) pic[y][x] = mix(0x6e5c3eu, back, part(x, y, 10, 10, BAR_W * 8 - 20, h * 8 - 20, r - 10), 16);
    }
}

/* v of top is filled, so a low end above 0 is not empty: it is heard. 0 = the crossed loudspeaker */
static void look_paint(enum look k, int v, int top, int kind)
{
    static int framed = -1, icon_was, kind_was;
    int x, y, w, at = v > top ? top : v, all = top;
    int waves = !v ? 0 : 1 + (at * 3 > all) + (at * 3 > all * 2);
    u32 back = k == LOOK_IDRIVE ? 0x141312u : k == LOOK_DARK ? 0x2c2c2eu : 0xfafafcu;
    u32 ink = k == LOOK_IDRIVE ? 0xccb484u : k == LOOK_DARK ? 0xffffffu : 0x1c1c1eu;
    if (framed != (int)k) { look_frame(k, back); framed = (int)k; icon_was = -1; }
    if (icon_was != waves || kind_was != kind) {
        int ix = k == LOOK_IDRIVE ? 18 : 20, iy = k == LOOK_IDRIVE ? 15 : 12;
        for (y = 0; y < ICON_H; ++y) for (x = 0; x < ICON_W; ++x) pic[iy + y][ix + x] = SOLID(back);
        icon(ix, iy, waves, !v && kind != VOLBAR_ARROW, kind, SOLID(ink));
        icon_was = waves;
        kind_was = kind;
    }
    if (k == LOOK_IDRIVE) {
        fill(66 * 8, 18 * 8, 312 * 8, 17 * 8, 0, 0x4b4946u);
        fill(67 * 8, 19 * 8, 310 * 8, 15 * 8, 0, 0x121110u);
        w = 306 * at / all;
        for (y = 0; y < 13; ++y)
            for (x = 0; x < w; ++x) pic[20 + y][69 + x] = SOLID(gold[y]);
    } else {
        for (y = 19; y < 27; ++y) for (x = 66; x < 376; ++x) pic[y][x] = SOLID(back); /* its round ends are mixed with this */
        fill(66 * 8, 19 * 8, 310 * 8, 8 * 8, 32, k == LOOK_DARK ? 0x636366u : 0xd1d1d6u);
        w = 310 * 8 * at / all;
        if (w && w < 64) w = 64;               /* never narrower than it is round */
        if (w) fill(66 * 8, 19 * 8, w, 8 * 8, 32, ink);
    }
}
#endif
