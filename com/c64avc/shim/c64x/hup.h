/*
 * hup: 720 or 800 -> 1280 pixels across, for a picture stretched to the full screen (rgbout fmt bit
 * RGBOUT_FMT_STRETCH): the DSP widens each row, Carmine's 2D engine then only has to add rows.
 *
 * In and out: packed YCbCr 4:2:2 in yuvpack's order 0 (C1 Y0 C2 Y1). Rows do not depend on each other. The definition
 * (cpl/tools/test_picture_modes.c has it in plain C), for sw input pixels, pixel centres on pixel centres:
 *   luma, output pixel X, in 1/32 of an input pixel: P = 18 X - 7 (720), 20 X - 6 (800); i = floor(P / 32), f = P mod 32;
 *     four taps i - 1 .. i + 2, Catmull-Rom weights at f / 32 in 1/64 (sum 64), rounded, saturated to 0..255
 *   chroma, output pair J, in 1/64 of an input pair: P = 36 J - 7 (720), 40 J - 6 (800); i = floor(P / 64), f = P mod 64
 *     (the samples lie on each pair's left pixel, as in H.264's 4:2:0): two taps, weights 64 - f and f, rounded
 *   a tap outside the picture reads the nearest pixel (pair) inside.
 * The pattern repeats every 144 (160) -> 256 pixels: a tile. A tile reads HUP_PAD pixels on either side of its own.
 */
#ifndef HUP_H
#define HUP_H

#include <stdint.h>

#define HUP_SRC_OK(w) ((w) == 720u || (w) == 800u)             /* the input widths: sw below */
#define HUP_DST_W   1280u
#define HUP_TILE_D  256u
#define HUP_TILES   5u
#define HUP_TILE_S(sw) ((sw) / HUP_TILES)
#define HUP_PAD     8u                                         /* pixels; keeps everything 8-byte aligned */
#define HUP_TMP_STRD (2u * (160u + 2u * HUP_PAD))              /* bytes of a tile's input row with its pads, at most */

/* Tile k's columns of the picture that go into its input row: from *x0, *n of them (both multiples of 8), at byte
 * *off of the row. What is missing at the picture's edges is filled by hup_tile. */
void hup_span(uint32_t sw, uint32_t k, uint32_t *x0, uint32_t *n, uint32_t *off);
/* One row of tile k: src HUP_TMP_STRD bytes (8-byte aligned; the pads at the picture's edges are written here), dst
 * 2 * HUP_TILE_D bytes (8-byte aligned). */
void hup_tile(uint32_t sw, uint32_t k, uint8_t *src, uint8_t *dst);

#endif
