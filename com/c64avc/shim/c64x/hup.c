/*
 * hup: 640, 720, 800 or 840 -> 1280 pixels across (definition in hup.h).
 * One table entry of 16 bytes per output pair of a tile (128, 2 KB): the two luma weight words, the chroma weight word
 * and the three byte offsets of the taps in the tile's input row. Per pair: two aligned 8-byte loads (the entry), three
 * unaligned ones (the taps), PACKH4 / PACKL4 to pick luma / chroma, four dot products, SPACKU4.
 */
#include <stdint.h>

#include "c6x_host.h"
#include "hup.h"

#define PAIRS (HUP_TILE_D / 2u)

#ifdef _TMS320C6X
#pragma DATA_ALIGN(tab, 8)
static uint32_t tab[4u * PAIRS];
#else
static uint32_t tab[4u * PAIRS] __attribute__((aligned(8)));
#endif
static uint32_t tab_sw;              /* the input width tab is for, 0 none */

/* Catmull-Rom at f / 32, in 1/64: the four weights, summing to 64 (the largest takes the rounding) */
static void cubic(int32_t f, int32_t w[4])
{
    int32_t f2 = f * f, f3 = f2 * f, k, sum = 0, best;
    /* 2 * 32^3 = 65536 is one, 1024 of it 1/64; + 64 * 1024 keeps the shifted value positive */
    w[0] = -f3 + 64 * f2 - 1024 * f;
    w[1] = 3 * f3 - 160 * f2 + 65536;
    w[2] = -3 * f3 + 128 * f2 + 1024 * f;
    w[3] = f3 - 32 * f2;
    for (k = 0; k < 4; k++) {
        w[k] = ((w[k] + 512 + 65536) >> 10) - 64;
        sum += w[k];
    }
    best = f < 16 ? 1 : 2;
    w[best] += 64 - sum;
}

static uint32_t cubic_word(int32_t f)
{
    int32_t w[4];
    cubic(f, w);
    return ((uint32_t)w[0] & 0xffu) | ((uint32_t)w[1] & 0xffu) << 8 | ((uint32_t)w[2] & 0xffu) << 16 |
           ((uint32_t)w[3] & 0xffu) << 24;
}

/* The definition's position of output pixel X (pair J), in 1/32 of an input pixel (1/64 of a pair): STEP X - OFFS (2 STEP
 * J - OFFS) */
#define STEP(sw) ((int32_t)((sw) / 40u))
#define OFFS(sw) ((32 - STEP(sw)) / 2)
/* i and f of the definition for a position p >= -64 */
#define POS(p, one, i, f) do { (i) = ((p) + 64) / (one) - 64 / (one); (f) = (p) - (i) * (one); } while (0)

static void tab_make(uint32_t sw)
{
    int32_t j, i, f, st = STEP(sw), of = OFFS(sw);
    for (j = 0; j < (int32_t)PAIRS; j++) {
        uint32_t *e = tab + 4 * j, o0, o1, oc;
        POS(2 * st * j - of, 32, i, f);                     /* luma 2j */
        e[0] = cubic_word(f);
        o0 = 2u * (uint32_t)(i - 1 + (int32_t)HUP_PAD);
        POS(2 * st * j + st - of, 32, i, f);                    /* luma 2j + 1 */
        e[1] = cubic_word(f);
        o1 = 2u * (uint32_t)(i - 1 + (int32_t)HUP_PAD);
        POS(2 * st * j - of, 64, i, f);
        e[2] = (uint32_t)(64 - f) | (uint32_t)f << 16;
        oc = 4u * (uint32_t)(i + (int32_t)HUP_PAD / 2);
        e[3] = o0 | o1 << 10 | oc << 20;
    }
    tab_sw = sw;
}

void hup_span(uint32_t sw, uint32_t k, uint32_t *x0, uint32_t *n, uint32_t *off)
{
    uint32_t ts = HUP_TILE_S(sw), a = k ? ts * k - HUP_PAD : 0u, b = k + 1u < HUP_TILES ? ts * (k + 1u) + HUP_PAD : sw;
    *x0 = a;
    *n = b - a;
    *off = k ? 0u : 2u * HUP_PAD;
}

static void row_do(const uint8_t *restrict s, uint32_t *restrict d, const uint32_t *restrict t)
{
    uint32_t j;
    #pragma MUST_ITERATE(64, 64, 64)
    for (j = 0; j < PAIRS / 2u; j++) {
        long long wy0 = _amem8_const(&t[8u * j]), co0 = _amem8_const(&t[8u * j + 2u]);
        long long wy1 = _amem8_const(&t[8u * j + 4u]), co1 = _amem8_const(&t[8u * j + 6u]);
        uint32_t o0 = _hill(co0), o1 = _hill(co1), wu0 = _loll(co0), wu1 = _loll(co1);
        long long a0 = _mem8_const(s + (o0 & 1023u)), b0 = _mem8_const(s + ((o0 >> 10) & 1023u));
        long long a1 = _mem8_const(s + (o1 & 1023u)), b1 = _mem8_const(s + ((o1 >> 10) & 1023u));
        long long c0 = _mem8_const(s + (o0 >> 20)), c1 = _mem8_const(s + (o1 >> 20));
        uint32_t u0 = _packl4(_hill(c0), _loll(c0)), u1 = _packl4(_hill(c1), _loll(c1));   /* C1 C2 C1' C2' */
        int ya0 = (_dotpsu4((int)_loll(wy0), _packh4(_hill(a0), _loll(a0))) + 32) >> 6;
        int yb0 = (_dotpsu4((int)_hill(wy0), _packh4(_hill(b0), _loll(b0))) + 32) >> 6;
        int ya1 = (_dotpsu4((int)_loll(wy1), _packh4(_hill(a1), _loll(a1))) + 32) >> 6;
        int yb1 = (_dotpsu4((int)_hill(wy1), _packh4(_hill(b1), _loll(b1))) + 32) >> 6;
        uint32_t p0 = (_dotpu4(u0, wu0) + 32u) >> 6, q0 = (_dotpu4(u0, wu0 << 8) + 32u) >> 6;
        uint32_t p1 = (_dotpu4(u1, wu1) + 32u) >> 6, q1 = (_dotpu4(u1, wu1 << 8) + 32u) >> 6;
        _amem8(&d[2u * j]) = _itoll(_spacku4((int)_pack2((uint32_t)yb1, q1), (int)_pack2((uint32_t)ya1, p1)),
                                    _spacku4((int)_pack2((uint32_t)yb0, q0), (int)_pack2((uint32_t)ya0, p0)));
    }
}

void hup_tile(uint32_t sw, uint32_t k, uint8_t *src, uint8_t *dst)
{
    uint32_t i;
    if (tab_sw != sw)
        tab_make(sw);
    if (k == 0u) {
        uint8_t *p = src + 2u * HUP_PAD;
        for (i = 0; i < 2u * HUP_PAD; i += 4u) {
            src[i] = p[0];
            src[i + 1u] = src[i + 3u] = p[1];
            src[i + 2u] = p[2];
        }
    }
    if (k + 1u == HUP_TILES) {
        uint8_t *p = src + 2u * (HUP_PAD + HUP_TILE_S(sw));
        for (i = 0; i < 2u * HUP_PAD; i += 4u) {
            p[i] = p[-4];
            p[i + 1u] = p[i + 3u] = p[-1];
            p[i + 2u] = p[-2];
        }
    }
    row_do(src, (uint32_t *)dst, tab);
}
