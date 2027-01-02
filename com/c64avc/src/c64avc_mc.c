/*
 * c64avc_mc.c: H.264 6-tap quarter-pel luma MC & bilinear NV12 chroma MC (Clause 8.4.2.2), P-slice
 * weighted prediction (Clause 8.4.2.3.2), and inter MB reconstruction via QDMA prefetch into L2SCR.
 * Motion vector prediction (Clause 8.4.1) is in c64avc_cabac.c, next to the mvd parsing that uses it.
 * Strict C89 + <stdint.h>, zero malloc/stdio/float.
 */
#include "c64avc_internal.h"
#include <stddef.h>
#include <string.h>

#ifdef _TMS320C6X
#include <c6x.h>
#define C64_NOINLINE __attribute__((noinline))
#else
#define C64_NOINLINE
#endif

C64_INLINE uint8_t clip_u8(int32_t v)
{
    if (v < 0) {
        return 0u;
    }
    if (v > 255) {
        return 255u;
    }
    return (uint8_t)v;
}

#ifdef _TMS320C6X

/* c64avc_mc_luma and c64avc_mc_chroma_nv12 are implemented in hand-scheduled C64x asm
 * (src/c64x/c64avc_mc_c64x.asm). */

#else /* Portable C reference */

C64_INLINE int32_t tap6_u8_h(const uint8_t *p)
{
    return (int32_t)p[-2] - 5 * (int32_t)p[-1] + 20 * (int32_t)p[0]
         + 20 * (int32_t)p[1] - 5 * (int32_t)p[2] + (int32_t)p[3];
}

C64_INLINE int32_t tap6_u8_v(const uint8_t *p, ptrdiff_t s)
{
    return (int32_t)p[-2 * s] - 5 * (int32_t)p[-s] + 20 * (int32_t)p[0]
         + 20 * (int32_t)p[s] - 5 * (int32_t)p[2 * s] + (int32_t)p[3 * s];
}

C64_INLINE int32_t tap6_i16_v(const int16_t *p, ptrdiff_t s)
{
    return (int32_t)p[-2 * s] - 5 * (int32_t)p[-s] + 20 * (int32_t)p[0]
         + 20 * (int32_t)p[s] - 5 * (int32_t)p[2 * s] + (int32_t)p[3 * s];
}

/*
 * Clause 8.4.2.2.1: Luma quarter-pel MC for all 16 (dx, dy) in 0..3 x 0..3.
 * src points to integer position (ix, iy) with >= 2 px left/top and >= 3 px right/bottom padding.
 */
C64_HOT C64_NOINLINE void c64avc_mc_luma(const uint8_t *src, uint32_t src_stride,
                            uint8_t *dst, uint32_t dst_stride,
                            int w, int h, int dx, int dy, int16_t *tmp)
{
    ptrdiff_t s = (ptrdiff_t)src_stride;
    ptrdiff_t d = (ptrdiff_t)dst_stride;
    int x, y;

    if (dy == 0) {
        if (dx == 0) {
            /* (0, 0): integer copy G */
            for (y = 0; y < h; y++) {
                const uint8_t *sr = src + y * s;
                uint8_t *dr = dst + y * d;
                for (x = 0; x < w; x++) {
                    dr[x] = sr[x];
                }
            }
        } else if (dx == 2) {
            /* (2, 0): half-pel b */
            for (y = 0; y < h; y++) {
                const uint8_t *sr = src + y * s;
                uint8_t *dr = dst + y * d;
                for (x = 0; x < w; x++) {
                    dr[x] = clip_u8((tap6_u8_h(sr + x) + 16) >> 5);
                }
            }
        } else {
            /* (1, 0): a = (G + b + 1) >> 1; (3, 0): c = (H + b + 1) >> 1 */
            int off = (dx == 3) ? 1 : 0;
            for (y = 0; y < h; y++) {
                const uint8_t *sr = src + y * s;
                uint8_t *dr = dst + y * d;
                for (x = 0; x < w; x++) {
                    uint8_t b = clip_u8((tap6_u8_h(sr + x) + 16) >> 5);
                    dr[x] = (uint8_t)(((int)sr[x + off] + (int)b + 1) >> 1);
                }
            }
        }
        return;
    }

    if (dx == 0) {
        if (dy == 2) {
            /* (0, 2): half-pel h */
            for (y = 0; y < h; y++) {
                const uint8_t *sr = src + y * s;
                uint8_t *dr = dst + y * d;
                for (x = 0; x < w; x++) {
                    dr[x] = clip_u8((tap6_u8_v(sr + x, s) + 16) >> 5);
                }
            }
        } else {
            /* (0, 1): d = (G + h + 1) >> 1; (0, 3): n = (M + h + 1) >> 1 */
            ptrdiff_t roff = (dy == 3) ? s : 0;
            for (y = 0; y < h; y++) {
                const uint8_t *sr = src + y * s;
                uint8_t *dr = dst + y * d;
                for (x = 0; x < w; x++) {
                    uint8_t hv = clip_u8((tap6_u8_v(sr + x, s) + 16) >> 5);
                    dr[x] = (uint8_t)(((int)sr[x + roff] + (int)hv + 1) >> 1);
                }
            }
        }
        return;
    }

    if ((dx & 1) != 0 && (dy & 1) != 0) {
        /* (1,1)=e, (3,1)=g, (1,3)=p, (3,3)=r: diagonal avg of clipped half-pels b/s and h/m */
        ptrdiff_t yoff = (dy == 3) ? s : 0;
        int xoff = (dx == 3) ? 1 : 0;
        for (y = 0; y < h; y++) {
            const uint8_t *sr = src + y * s;
            uint8_t *dr = dst + y * d;
            for (x = 0; x < w; x++) {
                uint8_t hb = clip_u8((tap6_u8_h(sr + yoff + x) + 16) >> 5);
                uint8_t hv = clip_u8((tap6_u8_v(sr + x + xoff, s) + 16) >> 5);
                dr[x] = (uint8_t)(((int)hb + (int)hv + 1) >> 1);
            }
        }
        return;
    }

    /* Remaining 5 positions need center half-pel j: (2,2)=j, (2,1)=f, (2,3)=q, (1,2)=i, (3,2)=k */
    {
        int r;
        int rows = h + 5;
        for (r = 0; r < rows; r++) {
            const uint8_t *sr = src + (ptrdiff_t)(r - 2) * s;
            int16_t *tr = tmp + r * w;
            for (x = 0; x < w; x++) {
                tr[x] = (int16_t)tap6_u8_h(sr + x);
            }
        }

        if (dx == 2 && dy == 2) {
            /* (2, 2): j */
            for (y = 0; y < h; y++) {
                const int16_t *tr = tmp + (y + 2) * w;
                uint8_t *dr = dst + y * d;
                for (x = 0; x < w; x++) {
                    dr[x] = clip_u8((tap6_i16_v(tr + x, (ptrdiff_t)w) + 512) >> 10);
                }
            }
        } else if (dx == 2) {
            /* (2, 1): f = (b + j + 1) >> 1; (2, 3): q = (s + j + 1) >> 1 */
            int troff = (dy == 3) ? w : 0;
            for (y = 0; y < h; y++) {
                const int16_t *tr = tmp + (y + 2) * w;
                uint8_t *dr = dst + y * d;
                for (x = 0; x < w; x++) {
                    uint8_t jv = clip_u8((tap6_i16_v(tr + x, (ptrdiff_t)w) + 512) >> 10);
                    uint8_t bv = clip_u8(((int32_t)tr[x + troff] + 16) >> 5);
                    dr[x] = (uint8_t)(((int)bv + (int)jv + 1) >> 1);
                }
            }
        } else {
            /* (1, 2): i = (h + j + 1) >> 1; (3, 2): k = (m + j + 1) >> 1 */
            int xoff = (dx == 3) ? 1 : 0;
            for (y = 0; y < h; y++) {
                const uint8_t *sr = src + y * s;
                const int16_t *tr = tmp + (y + 2) * w;
                uint8_t *dr = dst + y * d;
                for (x = 0; x < w; x++) {
                    uint8_t jv = clip_u8((tap6_i16_v(tr + x, (ptrdiff_t)w) + 512) >> 10);
                    uint8_t hv = clip_u8((tap6_u8_v(sr + x + xoff, s) + 16) >> 5);
                    dr[x] = (uint8_t)(((int)hv + (int)jv + 1) >> 1);
                }
            }
        }
    }
}

/*
 * Clause 8.4.2.2.2: Bilinear 1/8-pel chroma MC on NV12 interleaved CbCr.
 * w, h are in chroma samples (each sample = 2 bytes Cb, Cr); dx, dy in 0..7.
 */
C64_HOT C64_NOINLINE void c64avc_mc_chroma_nv12(const uint8_t *src, uint32_t src_stride,
                                   uint8_t *dst, uint32_t dst_stride,
                                   int w, int h, int dx, int dy)
{
    int x, y;
    int w_bytes = w * 2;

    if (dx == 0 && dy == 0) {
        for (y = 0; y < h; y++) {
            const uint8_t *sr = src + (uint32_t)y * src_stride;
            uint8_t *dr = dst + (uint32_t)y * dst_stride;
            for (x = 0; x < w_bytes; x++) {
                dr[x] = sr[x];
            }
        }
        return;
    }

    if (dy == 0) {
        int w0 = 8 - dx;
        int w1 = dx;
        for (y = 0; y < h; y++) {
            const uint8_t *sr = src + (uint32_t)y * src_stride;
            uint8_t *dr = dst + (uint32_t)y * dst_stride;
            for (x = 0; x < w_bytes; x++) {
                dr[x] = (uint8_t)((w0 * (int)sr[x] + w1 * (int)sr[x + 2] + 4) >> 3);
            }
        }
        return;
    }

    if (dx == 0) {
        int w0 = 8 - dy;
        int w1 = dy;
        for (y = 0; y < h; y++) {
            const uint8_t *sr0 = src + (uint32_t)y * src_stride;
            const uint8_t *sr1 = sr0 + src_stride;
            uint8_t *dr = dst + (uint32_t)y * dst_stride;
            for (x = 0; x < w_bytes; x++) {
                dr[x] = (uint8_t)((w0 * (int)sr0[x] + w1 * (int)sr1[x] + 4) >> 3);
            }
        }
        return;
    }

    {
        int w00 = (8 - dx) * (8 - dy);
        int w01 = dx * (8 - dy);
        int w10 = (8 - dx) * dy;
        int w11 = dx * dy;
        for (y = 0; y < h; y++) {
            const uint8_t *sr0 = src + (uint32_t)y * src_stride;
            const uint8_t *sr1 = sr0 + src_stride;
            uint8_t *dr = dst + (uint32_t)y * dst_stride;
            for (x = 0; x < w_bytes; x++) {
                int v = w00 * (int)sr0[x]     + w01 * (int)sr0[x + 2]
                      + w10 * (int)sr1[x]     + w11 * (int)sr1[x + 2] + 32;
                dr[x] = (uint8_t)(v >> 6);
            }
        }
    }
}

#endif /* _TMS320C6X */

/*
 * Cold error-concealment fill (missing reference) and P-slice weighted prediction.
 * Kept out-of-line in .text (SDRAM) so mc_partition stays compact in .c64avc_hot.
 */
static C64_NOINLINE void mc_fill_gray(uint8_t *dst_y, uint8_t *dst_uv,
                                      int pw, int ph, int cpw, int cph)
{
    int x, y;
    for (y = 0; y < ph; y++) {
        for (x = 0; x < pw; x++) {
            dst_y[(uint32_t)y * C64AVC_MAX_WIDTH + (uint32_t)x] = 128u;
        }
    }
    for (y = 0; y < cph; y++) {
        for (x = 0; x < cpw * 2; x++) {
            dst_uv[(uint32_t)y * C64AVC_MAX_WIDTH + (uint32_t)x] = 128u;
        }
    }
}

/*
 * Clause 8.4.2.3.2: Explicit P-slice weighted prediction (in-place on predicted block).
 */
static C64_NOINLINE void apply_wp_luma(uint8_t *dst, uint32_t stride, int w, int h,
                                       int32_t weight, int32_t offset, int log2_wd)
{
    int x, y;
    if (log2_wd >= 1) {
        int32_t rnd = (int32_t)1 << (log2_wd - 1);
        for (y = 0; y < h; y++) {
            uint8_t *r = dst + (uint32_t)y * stride;
            for (x = 0; x < w; x++) {
                r[x] = clip_u8((((int32_t)r[x] * weight + rnd) >> log2_wd) + offset);
            }
        }
    } else {
        for (y = 0; y < h; y++) {
            uint8_t *r = dst + (uint32_t)y * stride;
            for (x = 0; x < w; x++) {
                r[x] = clip_u8((int32_t)r[x] * weight + offset);
            }
        }
    }
}

static C64_NOINLINE void apply_wp_chroma_nv12(uint8_t *dst_uv, uint32_t stride, int cw, int ch,
                                              int32_t w_cb, int32_t o_cb,
                                              int32_t w_cr, int32_t o_cr, int log2_wd)
{
    int x, y;
    if (log2_wd >= 1) {
        int32_t rnd = (int32_t)1 << (log2_wd - 1);
        for (y = 0; y < ch; y++) {
            uint8_t *r = dst_uv + (uint32_t)y * stride;
            for (x = 0; x < cw; x++) {
                r[2 * x + 0] = clip_u8((((int32_t)r[2 * x + 0] * w_cb + rnd) >> log2_wd) + o_cb);
                r[2 * x + 1] = clip_u8((((int32_t)r[2 * x + 1] * w_cr + rnd) >> log2_wd) + o_cr);
            }
        }
    } else {
        for (y = 0; y < ch; y++) {
            uint8_t *r = dst_uv + (uint32_t)y * stride;
            for (x = 0; x < cw; x++) {
                r[2 * x + 0] = clip_u8((int32_t)r[2 * x + 0] * w_cb + o_cb);
                r[2 * x + 1] = clip_u8((int32_t)r[2 * x + 1] * w_cr + o_cr);
            }
        }
    }
}

/*
 * Motion-compensate one partition (px, py, pw, ph) in luma coords using MV/ref from mb[blk4].
 */
typedef c64avc_mc_job_t mc_job_t;

/* Compile-time layout assertions for fast C64x loads, asm offsets, and inline QDMA */
/* ES32 fetch from src & ~3 + in-place realign in 64 B blocks (c64avc_mc_c64x.asm _jr_slow): luma <= 72 * 21 B
 * -> 24 blocks = 1536 B, chroma <= 72 * 9 B -> 11 blocks = 704 B at +1536 */
typedef char mc_chk_ref_slot[(C64AVC_REF_SLOT_BYTES == 2816u &&
                              ((72u * 21u + 60u) >> 6) * 64u <= 1536u &&
                              C64AVC_REF_SLOT_BYTES >= 1536u + ((72u * 9u + 60u) >> 6) * 64u + 3u) ? 1 : -1];
/* pic->y / pic->uv are 128 B aligned bases + these offsets: sy & 3 == (ref_x - pad_l) & 3, su & 3 == (cref_x*2) & 3 */
typedef char mc_chk_dpb_align[((C64AVC_PAD_Y * C64AVC_DPB_STRIDE_Y + C64AVC_PAD_Y) % 4u == 0u &&
                               (C64AVC_PAD_UV * C64AVC_DPB_STRIDE_UV + C64AVC_PAD_Y) % 4u == 0u &&
                               C64AVC_DPB_STRIDE_Y % 4u == 0u && C64AVC_PAD_Y >= 20u + 2u + 3u) ? 1 : -1];
typedef char mc_chk_dpb_stride[(C64AVC_DPB_STRIDE_Y == 1344u &&
                                C64AVC_DPB_STRIDE_Y == C64AVC_DPB_STRIDE_UV &&
                                C64AVC_MAX_WIDTH == 1280u &&
                                C64AVC_MAX_DPB == 5u) ? 1 : -1];
typedef char mc_chk_mb_layout[(sizeof(c64avc_mb_t) == 988u &&
                               offsetof(c64avc_mb_t, mb_type) == 6u &&
                               offsetof(c64avc_mb_t, cbp_luma) == 14u &&
                               offsetof(c64avc_mb_t, cbp_chroma) == 15u &&
                               offsetof(c64avc_mb_t, mv_l0) == 36u &&
                               offsetof(c64avc_mb_t, ref_l0) == 100u &&
                               MB_P_SKIP == 4) ? 1 : -1];
#ifdef _TMS320C6X
typedef char mc_chk_dec_offsets[(offsetof(c64avc_dec_t, cur_mb_w) == 14190u &&
                                 offsetof(c64avc_dec_t, cur_mb_h) == 14192u &&
                                 offsetof(c64avc_dec_t, dpb.pics) == 14696u &&
                                 sizeof(c64avc_dpb_pic_t) == 48u &&
                                 offsetof(c64avc_dpb_pic_t, y) == 8u &&
                                 offsetof(c64avc_dpb_pic_t, uv) == 12u &&
                                 offsetof(c64avc_dec_t, dpb.ref_list_l0) == 14936u &&
                                 offsetof(c64avc_dec_t, dpb.ref_list_l0_len) == 14952u &&
                                 offsetof(c64avc_dec_t, sh.wp_active) == 15342u &&
                                 offsetof(c64avc_dec_t, scr) == 15552u) ? 1 : -1];
typedef char mc_chk_scr_offsets[(offsetof(c64avc_l2scr_t, row_y) == 0u &&
                                 offsetof(c64avc_l2scr_t, row_uv) == 20480u &&
                                 offsetof(c64avc_l2scr_t, ref_buf) == 30720u &&
                                 offsetof(c64avc_l2scr_t, mc_tmp) == 55536u) ? 1 : -1];
typedef char mc_chk_job_offsets[(offsetof(c64avc_mc_job_t, dst_y) == 0u &&
                                 offsetof(c64avc_mc_job_t, dst_uv) == 4u &&
                                 offsetof(c64avc_mc_job_t, ref_y_buf) == 8u &&
                                 offsetof(c64avc_mc_job_t, ref_uv_buf) == 12u &&
                                 offsetof(c64avc_mc_job_t, buf_stride) == 16u &&
                                 offsetof(c64avc_mc_job_t, cbuf_stride) == 20u &&
                                 offsetof(c64avc_mc_job_t, pw) == 24u &&
                                 offsetof(c64avc_mc_job_t, ph) == 28u &&
                                 offsetof(c64avc_mc_job_t, cpw) == 32u &&
                                 offsetof(c64avc_mc_job_t, cph) == 36u &&
                                 offsetof(c64avc_mc_job_t, dx) == 40u &&
                                 offsetof(c64avc_mc_job_t, dy) == 44u &&
                                 offsetof(c64avc_mc_job_t, cdx) == 48u &&
                                 offsetof(c64avc_mc_job_t, cdy) == 52u &&
                                 offsetof(c64avc_mc_job_t, ra) == 56u &&
                                 offsetof(c64avc_mc_job_t, end) == 60u &&
                                 offsetof(c64avc_mc_job_t, ref_idx) == 64u &&
                                 offsetof(c64avc_mc_job_t, valid) == 68u) ? 1 : -1];

extern uint32_t c64avc_mc_count_run_c64x(const c64avc_dec_t *dec, const c64avc_mb_t *mb0,
                                         uint32_t max_run, uint32_t cx, uint32_t mb_y);
extern void c64avc_mc_job_run_c64x(c64avc_dec_t *dec, const c64avc_mc_job_t *job);
#ifndef C64AVC_QDMA_CPU
extern void c64avc_mc_job_submit_c64x(c64avc_dec_t *dec, const c64avc_mb_t *mb,
                                      uint32_t mb_x, uint32_t mb_y,
                                      uint32_t pos, uint32_t dim, c64avc_mc_job_t *job);
#endif

/* Cold SDRAM helpers tail-called from c64avc_mc_job_run_c64x on missing ref / weighted pred */
C64_NOINLINE void c64avc_mc_job_cold_gray(const c64avc_mc_job_t *job)
{
    mc_fill_gray(job->dst_y, job->dst_uv, job->pw, job->ph, job->cpw, job->cph);
}

C64_NOINLINE void c64avc_mc_job_cold_wp(c64avc_dec_t *dec, const c64avc_mc_job_t *job)
{
    const c64avc_slice_hdr_t *sh = &dec->sh;
    int ref_idx = job->ref_idx;
    apply_wp_luma(job->dst_y, C64AVC_MAX_WIDTH, job->pw, job->ph,
                  (int32_t)sh->luma_weight[ref_idx],
                  (int32_t)sh->luma_offset[ref_idx],
                  (int)sh->luma_log2_weight_denom);
    apply_wp_chroma_nv12(job->dst_uv, C64AVC_MAX_WIDTH, job->cpw, job->cph,
                         (int32_t)sh->chroma_weight[ref_idx][0],
                         (int32_t)sh->chroma_offset[ref_idx][0],
                         (int32_t)sh->chroma_weight[ref_idx][1],
                         (int32_t)sh->chroma_offset[ref_idx][1],
                         (int)sh->chroma_log2_weight_denom);
}
#endif

#define MC_POS(blk4, px, py)    (((uint32_t)(blk4) << 16) | ((uint32_t)(py) << 8) | (uint32_t)(px))
/* at: multiple of 8; the fetch takes up to MC_NEED(pw) bytes from there */
#define MC_NEED(pw)             ((((pw) + 8u) * 33u + 63u + 7u) & ~7u)
#define MC_DIM(at, pw, ph)      (((uint32_t)(at) << 16) | ((uint32_t)(ph) << 8) | (uint32_t)(pw))

C64_INLINE void mc_qdma_wait(c64avc_l2scr_t *scr)
{
#if defined(_TMS320C6X) && !defined(C64AVC_QDMA_CPU)
    volatile uint32_t *msrc = (volatile uint32_t *)&scr->qdma_marker_src[0];
    volatile uint32_t *mdst = (volatile uint32_t *)&scr->qdma_marker_dst[0];
    uint32_t seq = *msrc + 1u;
    uint32_t csr;
    if (seq == 0u) {
        seq = 1u;
    }
    *msrc = seq;
    csr = CSR;
    CSR = csr & ~1u;
    *(volatile uint32_t *)0x02000004u = (uint32_t)(uintptr_t)msrc;
    *(volatile uint32_t *)0x02000008u = 1u;
    *(volatile uint32_t *)0x0200000cu = (uint32_t)(uintptr_t)mdst;
    *(volatile uint32_t *)0x02000010u = 0u;
    *(volatile uint32_t *)0x02000020u = 0x61200001u;
    if (csr & 1u) {
        CSR = csr;
    }
    if (*mdst != seq) {
        c64avc_qdma_wait_slow(mdst, seq);
    }
#else
    c64avc_qdma_wait(scr);
#endif
}

/* Wait until the pixels of a valid job are there: its last word is the last the EDMA writes */
C64_INLINE void mc_job_wait(c64avc_l2scr_t *scr, const mc_job_t *job)
{
#if defined(_TMS320C6X) && !defined(C64AVC_QDMA_CPU)
    volatile uint32_t *last = job->end - 1;
    uint32_t n = 1000u;
    while (*last == C64AVC_MC_NOT_LANDED) {
        if (--n == 0u) {
            c64avc_qdma_wait(scr);
            break;
        }
    }
#else
    (void)scr;
    (void)job;
#endif
}

/*
 * Stage 1 of inter MC partition: clamp coordinates, submit luma + chroma 2D QDMA into ref_buf from byte `at` on.
 * Packs (blk4, px, py) and (at, pw, ph) into 2 args so all 7 args pass in registers (zero FP/stack args),
 * and uses hand-scheduled C64x asm on DM642 hardware QDMA builds.
 */
#if defined(_TMS320C6X) && !defined(C64AVC_QDMA_CPU)
#define mc_job_submit c64avc_mc_job_submit_c64x
#else
C64_HOT static C64_NOINLINE void mc_job_submit(c64avc_dec_t *dec, const c64avc_mb_t *mb,
                                  uint32_t mb_x, uint32_t mb_y,
                                  uint32_t pos, uint32_t dim, mc_job_t *job)
{
    c64avc_l2scr_t *scr = dec->scr;
    uint32_t px      = pos & 0xffu;
    uint32_t py      = (pos >> 8) & 0xffu;
    uint32_t blk4    = pos >> 16;
    uint32_t pw      = dim & 0xffu;
    uint32_t ph      = (dim >> 8) & 0xffu;
    uint32_t at      = dim >> 16;
    uint32_t x_off   = mb_x * 16u + px;
    uint8_t *dst_y   = &scr->row_y[0][0]  + py * C64AVC_MAX_WIDTH + x_off;
    uint8_t *dst_uv  = &scr->row_uv[0][0] + (py >> 1) * C64AVC_MAX_WIDTH + x_off;
    int cpw = (int)(pw >> 1);
    int cph = (int)(ph >> 1);
    int ref_idx = (int)mb->ref_l0[blk4];
    int slot;
    const c64avc_dpb_pic_t *pic;
    int32_t mvx, mvy;
    int32_t pic_w = (int32_t)dec->cur_mb_w << 4;
    int32_t pic_h = (int32_t)dec->cur_mb_h << 4;
    int32_t pic_cw = pic_w >> 1;
    int32_t pic_ch = pic_h >> 1;
    int32_t ref_x, ref_y, cref_x, cref_y;
    int dx, dy, cdx, cdy;
    int pad_l, pad_t;
    uint32_t fetch_w, fetch_h, cfetch_w, cfetch_h;
    uint32_t buf_stride, cbuf_stride;
    uint8_t *ref_y_buf  = scr->ref_buf[0] + at;
    uint8_t *ref_uv_buf = ref_y_buf + (pw + 8u) * 24u;
    const uint8_t *src_y;
    const uint8_t *src_uv;

    job->dst_y = dst_y;
    job->dst_uv = dst_uv;
    job->pw = (int)pw;
    job->ph = (int)ph;
    job->cpw = cpw;
    job->cph = cph;

    if (ref_idx < 0 || (uint8_t)ref_idx >= dec->dpb.ref_list_l0_len) {
        ref_idx = 0;
    }
    if (dec->dpb.ref_list_l0_len == 0u) {
        job->ra = 0x10u;
        job->valid = 0;
        return;
    }

    slot = (int)dec->dpb.ref_list_l0[ref_idx];
    if (slot < 0 || slot >= (int)C64AVC_MAX_DPB || !dec->dpb.pics[slot].y || !dec->dpb.pics[slot].uv) {
        job->ra = 0x10u;
        job->valid = 0;
        return;
    }
    pic = &dec->dpb.pics[slot];

#ifdef _TMS320C6X
    {
        int32_t mv = (int32_t)_amem4_const(&mb->mv_l0[blk4][0]);
        mvx = _ext(mv, 16, 16);
        mvy = mv >> 16;
    }
#else
    mvx = (int32_t)mb->mv_l0[blk4][0];
    mvy = (int32_t)mb->mv_l0[blk4][1];
#endif

    /* Luma integer coordinate clamping ([-20, pic_w + 1], [-20, pic_h + 1]) */
    ref_x = (int32_t)x_off + (mvx >> 2);
    ref_y = (int32_t)(mb_y * 16u + py) + (mvy >> 2);
    dx = (int)(mvx & 3);
    dy = (int)(mvy & 3);

    if (ref_x < -20) {
        ref_x = -20;
    } else if (ref_x > pic_w + 1) {
        ref_x = pic_w + 1;
    }
    if (ref_y < -20) {
        ref_y = -20;
    } else if (ref_y > pic_h + 1) {
        ref_y = pic_h + 1;
    }

    pad_l = (dx != 0) ? 2 : 0;
    pad_t = (dy != 0) ? 2 : 0;
    fetch_w = pw + ((dx != 0) ? 5u : 0u);
    fetch_h = ph + ((dy != 0) ? 5u : 0u);
    buf_stride = (fetch_w + 3u) & ~3u;

    src_y = pic->y + (ptrdiff_t)(ref_y - pad_t) * (ptrdiff_t)C64AVC_DPB_STRIDE_Y
                   + (ptrdiff_t)(ref_x - pad_l);

    /* Chroma integer coordinate clamping ([-10, pic_cw], [-10, pic_ch]) */
    cref_x = (int32_t)(x_off >> 1) + (mvx >> 3);
    cref_y = (int32_t)(mb_y * 8u + (py >> 1)) + (mvy >> 3);
    cdx = (int)(mvx & 7);
    cdy = (int)(mvy & 7);

    if (cref_x < -10) {
        cref_x = -10;
    } else if (cref_x > pic_cw) {
        cref_x = pic_cw;
    }
    if (cref_y < -10) {
        cref_y = -10;
    } else if (cref_y > pic_ch) {
        cref_y = pic_ch;
    }

    cfetch_w = (uint32_t)((cpw + ((cdx != 0) ? 1 : 0)) << 1);
    cfetch_h = (uint32_t)(cph + ((cdy != 0) ? 1 : 0));
    cbuf_stride = (cfetch_w + 3u) & ~3u;

    src_uv = pic->uv + (ptrdiff_t)cref_y * (ptrdiff_t)C64AVC_DPB_STRIDE_UV
                     + (ptrdiff_t)cref_x * 2;

    c64avc_qdma_copy_2d(ref_y_buf, buf_stride, src_y, C64AVC_DPB_STRIDE_Y, buf_stride, fetch_h);
    c64avc_qdma_copy_2d(ref_uv_buf, cbuf_stride, src_uv, C64AVC_DPB_STRIDE_UV, cbuf_stride, cfetch_h);

    /* Pre-offset ref_y_buf to integer (0,0) sample so mc_job_run avoids pad_t * buf_stride multiply */
    job->ref_y_buf = ref_y_buf + (pad_t ? (buf_stride << 1) : 0u) + (uint32_t)pad_l;
    job->ref_uv_buf = ref_uv_buf;
    job->buf_stride = buf_stride;
    job->cbuf_stride = cbuf_stride;
    job->dx = dx;
    job->dy = dy;
    job->cdx = cdx;
    job->cdy = cdy;
    job->ref_idx = ref_idx;
    job->ra = 0u;   /* rows fetched aligned: c64avc_mc_job_run_c64x needs no realign */
    job->valid = 1;
}
#endif

/* Stage 2 of inter MC partition: run luma + chroma SIMD interpolation from L2 ref_buf.
 * Supports coalesced multi-MB runs (pw = 32, 48, 64 with ph = 16) in 16-wide strips. */
#ifdef _TMS320C6X
#define mc_job_run c64avc_mc_job_run_c64x
#else
C64_HOT static C64_NOINLINE void mc_job_run(c64avc_dec_t *dec, const mc_job_t *job)
{
    int16_t *mc_tmp = dec->scr->mc_tmp;
    const uint8_t *ys = job->ref_y_buf;
    const uint8_t *uvs = job->ref_uv_buf;
    uint8_t *dy_p = job->dst_y;
    uint8_t *duv_p = job->dst_uv;
    int pw = job->pw;

    if (!job->valid) {
        mc_fill_gray(dy_p, duv_p, pw, job->ph, job->cpw, job->cph);
        return;
    }

    if (pw <= 16) {
        c64avc_mc_luma(ys, job->buf_stride, dy_p, C64AVC_MAX_WIDTH,
                       pw, job->ph, job->dx, job->dy, mc_tmp);
        c64avc_mc_chroma_nv12(uvs, job->cbuf_stride, duv_p, C64AVC_MAX_WIDTH,
                              job->cpw, job->cph, job->cdx, job->cdy);
    } else {
        uint32_t bs = job->buf_stride;
        uint32_t cbs = job->cbuf_stride;
        int dx = job->dx, dy = job->dy;
        int cdx = job->cdx, cdy = job->cdy;
        int rem = pw;
        do {
            c64avc_mc_luma(ys, bs, dy_p, C64AVC_MAX_WIDTH, 16, 16, dx, dy, mc_tmp);
            c64avc_mc_chroma_nv12(uvs, cbs, duv_p, C64AVC_MAX_WIDTH, 8, 8, cdx, cdy);
            ys += 16;
            dy_p += 16;
            uvs += 16;
            duv_p += 16;
            rem -= 16;
        } while (rem > 0);
    }

    if (dec->sh.wp_active) {
        const c64avc_slice_hdr_t *sh = &dec->sh;
        int ref_idx = job->ref_idx;
        apply_wp_luma(job->dst_y, C64AVC_MAX_WIDTH, pw, job->ph,
                      (int32_t)sh->luma_weight[ref_idx],
                      (int32_t)sh->luma_offset[ref_idx],
                      (int)sh->luma_log2_weight_denom);
        apply_wp_chroma_nv12(job->dst_uv, C64AVC_MAX_WIDTH, job->cpw, job->cph,
                             (int32_t)sh->chroma_weight[ref_idx][0],
                             (int32_t)sh->chroma_offset[ref_idx][0],
                             (int32_t)sh->chroma_weight[ref_idx][1],
                             (int32_t)sh->chroma_offset[ref_idx][1],
                             (int)sh->chroma_log2_weight_denom);
    }
}
#endif

#if defined(C64AVC_PROF) && C64AVC_PROF >= 2
/* The parts of the reconstruction, timed by wrappers in .text (the L2 section is full) */
#ifdef _TMS320C6X
#define PROF_JOB_RUN c64avc_mc_job_run_c64x
#else
static void mc_job_run_host(c64avc_dec_t *dec, const mc_job_t *job) { mc_job_run(dec, job); }
#define PROF_JOB_RUN mc_job_run_host
#endif
void c64avc_prof_wait(c64avc_l2scr_t *scr, const mc_job_t *job);
void c64avc_prof_mc(c64avc_dec_t *dec, const mc_job_t *job);
void c64avc_prof_idct(c64avc_dec_t *dec, c64avc_mb_t *mb, uint32_t mb_x);
void c64avc_prof_intra(c64avc_dec_t *dec, c64avc_mb_t *mb, uint32_t mb_x, uint32_t mb_y);
#ifdef _TMS320C6X
#pragma FUNC_CANNOT_INLINE(c64avc_prof_wait)
#pragma FUNC_CANNOT_INLINE(c64avc_prof_mc)
#pragma FUNC_CANNOT_INLINE(c64avc_prof_idct)
#pragma FUNC_CANNOT_INLINE(c64avc_prof_intra)
#endif
void c64avc_prof_wait(c64avc_l2scr_t *scr, const mc_job_t *job)
{
    uint32_t t0 = PROF_NOW(), t1;
    mc_job_wait(scr, job);
    t1 = PROF_NOW();
    PROF_ADD(C64AVC_PROF_WAIT, t0, t1);
}
void c64avc_prof_mc(c64avc_dec_t *dec, const mc_job_t *job)
{
    uint32_t t0 = PROF_NOW(), t1;
    PROF_JOB_RUN(dec, job);
    t1 = PROF_NOW();
    PROF_ADD(C64AVC_PROF_MC, t0, t1);
}
void c64avc_prof_idct(c64avc_dec_t *dec, c64avc_mb_t *mb, uint32_t mb_x)
{
    uint32_t t0 = PROF_NOW(), t1;
    c64avc_itrans_add_inter_mb(dec, mb, mb_x);
    t1 = PROF_NOW();
    PROF_ADD(C64AVC_PROF_IDCT, t0, t1);
}
void c64avc_prof_intra(c64avc_dec_t *dec, c64avc_mb_t *mb, uint32_t mb_x, uint32_t mb_y)
{
    uint32_t t0 = PROF_NOW(), t1;
    c64avc_reconstruct_intra_mb(dec, mb, mb_x, mb_y);
    t1 = PROF_NOW();
    PROF_ADD(C64AVC_PROF_INTRA, t0, t1);
}
/* from here on the callers below go through them */
#undef mc_job_run
#define mc_job_run c64avc_prof_mc
#define mc_job_wait c64avc_prof_wait
#define c64avc_itrans_add_inter_mb c64avc_prof_idct
#define c64avc_reconstruct_intra_mb c64avc_prof_intra
#endif

/* Inter residual add moved to c64avc_itrans_add_inter_mb() in c64avc_itrans.c */

/* ---------------- Split MBs: one fetch for the whole macroblock ---------------- */

/* job->valid for a split MB: BOX = all its partitions' reference pixels are in one fetched box; PARTS = nothing
 * fetched, c64avc_reconstruct_inter_mb does it partition by partition (several references, motion vectors too far
 * apart, a clamped vector at the picture edge, weighted prediction) */
#define MC_JOB_BOX          2
#define MC_JOB_PARTS        3
#define MC_JOB_NOROOM       4       /* does not fit in the free part of ref_buf: try again later */
#define MC_BOX_BYTES        2240u   /* at most: luma box, then the chroma box */
typedef char mc_chk_box[(sizeof(((c64avc_l2scr_t *)0)->box_tmp) >= 24u * 21u &&
                         (offsetof(c64avc_l2scr_t, box_tmp) & 7u) == 0u) ? 1 : -1];

#ifdef _TMS320C6X
#define MC_LD4(p)           _amem4_const(p)
#define MC_ADD2(a, b)       _add2((a), (b))
#define MC_MIN2(a, b)       _min2((a), (b))
#define MC_MAX2(a, b)       _max2((a), (b))
#else
C64_INLINE int32_t MC_LD4(const void *p)
{
    const int16_t *v = (const int16_t *)p;
    return (int32_t)(((uint32_t)(uint16_t)v[1] << 16) | (uint16_t)v[0]);
}
#define MC_LO(a)            ((int32_t)(int16_t)(a))
#define MC_HI(a)            ((int32_t)(int16_t)((uint32_t)(a) >> 16))
#define MC_PK(h, l)         ((int32_t)(((uint32_t)(uint16_t)(h) << 16) | (uint16_t)(l)))
C64_INLINE int32_t MC_ADD2(int32_t a, int32_t b) { return MC_PK(MC_HI(a) + MC_HI(b), MC_LO(a) + MC_LO(b)); }
C64_INLINE int32_t MC_MIN2(int32_t a, int32_t b)
{
    return MC_PK(MC_HI(a) < MC_HI(b) ? MC_HI(a) : MC_HI(b), MC_LO(a) < MC_LO(b) ? MC_LO(a) : MC_LO(b));
}
C64_INLINE int32_t MC_MAX2(int32_t a, int32_t b)
{
    return MC_PK(MC_HI(a) > MC_HI(b) ? MC_HI(a) : MC_HI(b), MC_LO(a) > MC_LO(b) ? MC_LO(a) : MC_LO(b));
}
#endif

/* Fetch the box that holds every partition of a split MB (two QDMAs) into ref_buf + at, where room bytes are free.
 * Returns the bytes taken. */
C64_HOT static C64_NOINLINE uint32_t mc_split_submit(c64avc_dec_t *dec, const c64avc_mb_t *mb, uint32_t mb_x, uint32_t mb_y,
                                                     uint32_t at, uint32_t room, mc_job_t *job)
{
    const int16_t (*mv)[2] = mb->mv_l0;
    int32_t lo = 0x7fff7fff, hi = (int32_t)0x80008000u, off = 0;
    int32_t x0, y0, x1, y1, xa, cxa, cy0, bx = (int32_t)(mb_x << 4), by = (int32_t)(mb_y << 4);
    uint32_t w, h, cw, ch, lb, cb, i;
    int ref = mb->ref_l0[0], slot;
    const c64avc_dpb_pic_t *pic;
    uint8_t *buf;

    job->valid = MC_JOB_PARTS;
    if (mb->ref_l0[2] != ref || mb->ref_l0[8] != ref || mb->ref_l0[10] != ref ||
        ref < 0 || ref >= (int)dec->dpb.ref_list_l0_len || dec->sh.wp_active)
        return 0u;
    slot = (int)dec->dpb.ref_list_l0[ref];
    if (slot >= (int)C64AVC_MAX_DPB)
        return 0u;
    pic = &dec->dpb.pics[slot];
    if (!pic->y || !pic->uv)
        return 0u;

    /* Quarter-pel positions of the sixteen 4x4 blocks in the reference, relative to the MB. A sum that wraps
     * 16 bits ends up far outside the picture, so the edge test below sends it to the partition path. */
#ifdef _TMS320C6X
#pragma MUST_ITERATE(4, 4, 4)
#endif
    for (i = 0u; i < 4u; i++) {
        int32_t a = MC_ADD2(MC_LD4(&mv[0]), off);
        int32_t b = MC_ADD2(MC_LD4(&mv[1]), off + 0x10);
        int32_t c = MC_ADD2(MC_LD4(&mv[2]), off + 0x20);
        int32_t d = MC_ADD2(MC_LD4(&mv[3]), off + 0x30);
        lo = MC_MIN2(lo, MC_MIN2(MC_MIN2(a, b), MC_MIN2(c, d)));
        hi = MC_MAX2(hi, MC_MAX2(MC_MAX2(a, b), MC_MAX2(c, d)));
        mv += 4;
        off += 0x00100000;
    }
    x0 = bx + ((int32_t)((uint32_t)lo << 16) >> 18);
    x1 = bx + ((int32_t)((uint32_t)hi << 16) >> 18);
    y0 = by + (lo >> 18);
    y1 = by + (hi >> 18);
    if (x0 < -20 || y0 < -20 || x1 > ((int32_t)dec->cur_mb_w << 4) + 1 || y1 > ((int32_t)dec->cur_mb_h << 4) + 1)
        return 0u;

    /* Chroma: full samples x0 >> 1 .. (x1 >> 1) + 2; then luma: x0 - 2 .. x1 + 6. Word-aligned row starts. */
    cxa = (x0 >> 1) * 2 & ~3;
    cy0 = y0 >> 1;
    cw = (uint32_t)((x1 >> 1) * 2 + 6 - cxa + 3) & ~3u;
    ch = (uint32_t)((y1 >> 1) + 3 - cy0);
    xa = (x0 - 2) & ~3;
    w = (uint32_t)(x1 + 7 - xa + 3) & ~3u;
    h = (uint32_t)(y1 + 7 - (y0 - 2));
    if ((w | h) > 255u)
        return 0u;
    lb = w * h;
    cb = cw * ch;
    if (lb + cb > MC_BOX_BYTES)
        return 0u;
    if (lb + cb > room) {
        job->valid = MC_JOB_NOROOM;
        return 0u;
    }

    buf = dec->scr->ref_buf[0] + at;
    job->valid = MC_JOB_BOX;
    job->buf_stride = w;
    job->cbuf_stride = cw;
    /* pointers to the MB's own position in the two boxes (can lie outside them) */
    job->ref_y_buf = buf + (by - (y0 - 2)) * (int32_t)w + (bx - xa);
    job->ref_uv_buf = buf + lb + ((by >> 1) - cy0) * (int32_t)cw + (bx - cxa);
    job->end = (volatile uint32_t *)(buf + lb + cb);
    job->end[-1] = C64AVC_MC_NOT_LANDED;
    c64avc_qdma_copy_2d(buf, w, pic->y + (y0 - 2) * (ptrdiff_t)C64AVC_DPB_STRIDE_Y + xa, C64AVC_DPB_STRIDE_Y, w, h);
    c64avc_qdma_copy_2d(buf + lb, cw, pic->uv + cy0 * (ptrdiff_t)C64AVC_DPB_STRIDE_UV + cxa, C64AVC_DPB_STRIDE_UV, cw, ch);
    return (lb + cb + 7u) & ~7u;
}

/* Partition rows from the box, 16 or 24 bytes each, to an 8-byte aligned buffer */
C64_INLINE void mc_box_rows(uint8_t *dst, const uint8_t *src, uint32_t stride, uint32_t wide, uint32_t rows)
{
#ifdef _TMS320C6X
    uint32_t r;
    double *restrict d = (double *)dst;
    const uint8_t *restrict s = src;
    _nassert(((int)d & 7) == 0);
    if (wide) {
#pragma MUST_ITERATE(4, 21, 1)
        for (r = 0u; r < rows; r++) {
            d[0] = _memd8_const(s);
            d[1] = _memd8_const(s + 8);
            d[2] = _memd8_const(s + 16);
            d += 3;
            s += stride;
        }
    } else {
#pragma MUST_ITERATE(2, 21, 1)
        for (r = 0u; r < rows; r++) {
            d[0] = _memd8_const(s);
            d[1] = _memd8_const(s + 8);
            d += 2;
            s += stride;
        }
    }
#else
    uint32_t w = wide ? 24u : 16u;
    for (; rows; rows--, dst += w, src += stride)
        memcpy(dst, src, w);
#endif
}

/* x | y << 8 | w << 16 | h << 24 */
#define MC_PART(x, y, w, h) ((uint32_t)(x) | (uint32_t)(y) << 8 | (uint32_t)(w) << 16 | (uint32_t)(h) << 24)

#ifdef _TMS320C6X
/* c64avc_tap.sa */
C64_HOT extern void c64avc_mc_tap8(const uint8_t *src, int t, int ss, uint8_t *dst, int ds, const uint8_t *sel, int sels,
                                   int w, int h);
C64_HOT extern void c64avc_mc_bil8(const uint8_t *src, uint32_t ss, uint8_t *dst, uint32_t ds, int w, int h, int dx, int dy);
C64_HOT extern void c64avc_mc_j1(const uint8_t *src, int ss, int16_t *dst, int n, int w);
C64_HOT extern void c64avc_mc_j2(const int16_t *p, uint8_t *dst, int ds, int w, int h);

/* c64avc_mc_luma for dx | dy != 0 (it jumps here). src and src_stride can have any alignment. */
C64_HOT C64_NOINLINE void c64avc_mc_subpel(const uint8_t *src, uint32_t src_stride, uint8_t *dst, uint32_t dst_stride,
                                           int w, int h, int dx, int dy, int16_t *tmp)
{
    int s = (int)src_stride, d = (int)dst_stride;
    uint8_t *half = (uint8_t *)tmp;                 /* the first half-pel block of two, 16 bytes a row */
    const uint8_t *sh = dy == 3 ? src + s : src;    /* the nearest row for a half-pel across .. */
    const uint8_t *sv = dx == 3 ? src + 1 : src;    /* .. and column for one down */
    const uint8_t *sel = half;
    int sels = 16, down = dx & 1;

    if ((dx & dy) & 1) {
        c64avc_mc_tap8(sh, 1, s, half, 16, 0, 0, w, h);
    } else if (dx && dy) {
        int both = !((dx | dy) & 1);
        c64avc_mc_j1(src - 2 * s, s, tmp, h + 5, w);
        c64avc_mc_j2(tmp, both ? dst : half, both ? d : 16, w, h);
        if (both)
            return;
    } else {
        down = dx == 0;
        sel = ((dx | dy) & 1) ? src + (sh - src) + (sv - src) : 0;
        sels = s;
        sh = sv = src;
    }
    c64avc_mc_tap8(down ? sv : sh, down ? s : 1, s, dst, d, sel, sels, w, h);
}
#define MC_SUBPEL c64avc_mc_subpel
#define MC_BIL8 c64avc_mc_bil8
#else
#define MC_SUBPEL c64avc_mc_luma
#define MC_BIL8 c64avc_mc_chroma_nv12
#endif

/* Predict one partition from the fetched box */
C64_HOT static C64_NOINLINE void mc_box_part(c64avc_l2scr_t *scr, const mc_job_t *job, const c64avc_mb_t *mb,
                                             uint32_t mb_x, uint32_t part)
{
    uint32_t px = part & 0xffu, py = (part >> 8) & 0xffu, pw = (part >> 16) & 0xffu, ph = part >> 24;
    int32_t mv = MC_LD4(&mb->mv_l0[py + (px >> 2)][0]);
    int32_t mvx = (int32_t)((uint32_t)mv << 16) >> 16, mvy = mv >> 16;
    int dx = mvx & 3, dy = mvy & 3, cdx = mvx & 7, cdy = mvy & 7;
    int32_t st = (int32_t)job->buf_stride, cst = (int32_t)job->cbuf_stride;
    uint8_t *tmp = scr->box_tmp;
    uint32_t wide = pw >> 4, ts = wide ? 24u : 16u;
    uint32_t at = mb_x * 16u + px;
    const uint8_t *ys = job->ref_y_buf + ((int32_t)py + (mvy >> 2)) * st + (int32_t)px + (mvx >> 2);
    const uint8_t *uvs = job->ref_uv_buf + ((int32_t)(py >> 1) + (mvy >> 3)) * cst + (int32_t)px + (mvx >> 3) * 2;

    if (dx | dy) {
        MC_SUBPEL(ys, (uint32_t)st, &scr->row_y[py][at], C64AVC_MAX_WIDTH, (int)pw, (int)ph, dx, dy, scr->mc_tmp);
    } else {
        mc_box_rows(tmp, ys, (uint32_t)st, wide, ph);
        c64avc_mc_luma(tmp, ts, &scr->row_y[py][at], C64AVC_MAX_WIDTH, (int)pw, (int)ph, 0, 0, scr->mc_tmp);
    }
    if (cdx | cdy) {
        MC_BIL8(uvs, (uint32_t)cst, &scr->row_uv[py >> 1][at], C64AVC_MAX_WIDTH, (int)(pw >> 1), (int)(ph >> 1), cdx, cdy);
    } else {
        mc_box_rows(tmp, uvs, (uint32_t)cst, wide, ph >> 1);
        c64avc_mc_chroma_nv12(tmp, ts, &scr->row_uv[py >> 1][at], C64AVC_MAX_WIDTH, (int)(pw >> 1), (int)(ph >> 1), 0, 0);
    }
}

C64_HOT static C64_NOINLINE void mc_split_run(c64avc_dec_t *dec, const c64avc_mb_t *mb, uint32_t mb_x, const mc_job_t *job)
{
    c64avc_l2scr_t *scr = dec->scr;
    uint32_t mbt = (uint32_t)mb->mb_type;

    if (mbt == (uint32_t)MB_P_16x8) {
        mc_box_part(scr, job, mb, mb_x, MC_PART(0, 0, 16, 8));
        mc_box_part(scr, job, mb, mb_x, MC_PART(0, 8, 16, 8));
    } else if (mbt == (uint32_t)MB_P_8x16) {
        mc_box_part(scr, job, mb, mb_x, MC_PART(0, 0, 8, 16));
        mc_box_part(scr, job, mb, mb_x, MC_PART(8, 0, 8, 16));
    } else {
        uint32_t sub;
        for (sub = 0u; sub < 4u; sub++) {
            uint32_t at = ((sub & 1u) << 3) | ((sub >> 1) << 11);
            uint32_t st = (uint32_t)mb->sub_mb_type[sub] & 3u;
            uint32_t pw = (st & 2u) ? 4u : 8u, ph = (st & 1u) ? 4u : 8u, x, y;
            for (y = 0u; y < 8u; y += ph)
                for (x = 0u; x < 8u; x += pw)
                    mc_box_part(scr, job, mb, mb_x, at + MC_PART(x, y, pw, ph));
        }
    }
}

/*
 * Reconstruct a split MB (P_16x8, P_8x16, P_8x8, P_8x8ref0) partition by partition, each with its own fetch, then
 * add decoded residuals. Uses all of ref_buf. Only for MBs mc_split_submit turned down, so it stays in .text.
 */
C64_NOINLINE void c64avc_reconstruct_inter_mb(c64avc_dec_t *dec, c64avc_mb_t *mb, uint32_t mb_x, uint32_t mb_y)
{
    c64avc_l2scr_t *scr = dec->scr;
    uint32_t mbt = (uint32_t)mb->mb_type;
    int sub;

    if (mbt == (uint32_t)MB_P_16x8 || mbt == (uint32_t)MB_P_8x16) {
        /* 2 partitions: ping-pong slot 0 and slot 1 so partition 1 QDMA overlaps partition 0 MC */
        mc_job_t j0, j1;
        if (mbt == (uint32_t)MB_P_16x8) {
            mc_job_submit(dec, mb, mb_x, mb_y, MC_POS(0, 0, 0), MC_DIM(0, 16, 8), &j0);
            if (j0.valid) {
                mc_qdma_wait(scr);
            }
            mc_job_submit(dec, mb, mb_x, mb_y, MC_POS(8, 0, 8), MC_DIM(C64AVC_REF_SLOT_BYTES, 16, 8), &j1);
        } else {
            mc_job_submit(dec, mb, mb_x, mb_y, MC_POS(0, 0, 0), MC_DIM(0, 8, 16), &j0);
            if (j0.valid) {
                mc_qdma_wait(scr);
            }
            mc_job_submit(dec, mb, mb_x, mb_y, MC_POS(2, 8, 0), MC_DIM(C64AVC_REF_SLOT_BYTES, 8, 16), &j1);
        }
        mc_job_run(dec, &j0);
        if (j1.valid) {
            mc_qdma_wait(scr);
        }
        mc_job_run(dec, &j1);
        if ((mb->cbp_luma | mb->cbp_chroma) == 0u) {
            return;
        }
    } else if (mbt == (uint32_t)MB_P_8x8 || mbt == (uint32_t)MB_P_8x8ref0) {
        /* 4..16 sub-partitions: ping-pong slot 0 / slot 1 across consecutive sub-partitions */
        mc_job_t jobs[2];
        int has_prev = 0;
        uint32_t cur_slot = 0u;
        for (sub = 0; sub < 4; sub++) {
            uint32_t sx = (uint32_t)((sub & 1) << 3);
            uint32_t sy = (uint32_t)((sub >> 1) << 3);
            uint32_t b0 = (uint32_t)(((sub >> 1) << 3) + ((sub & 1) << 1));
            uint32_t st = (uint32_t)mb->sub_mb_type[sub];
            uint32_t pw = (st <= 3u && (st & 2u)) ? 4u : 8u;
            uint32_t ph = (st <= 3u && (st & 1u)) ? 4u : 8u;
            uint32_t dy8, dx8;
            for (dy8 = 0u; dy8 < 8u; dy8 += ph) {
                for (dx8 = 0u; dx8 < 8u; dx8 += pw) {
                    uint32_t next_slot = cur_slot;
                    mc_job_submit(dec, mb, mb_x, mb_y,
                                  MC_POS(b0 + dy8 + (dx8 >> 2), sx + dx8, sy + dy8),
                                  MC_DIM(next_slot ? C64AVC_REF_SLOT_BYTES : 0u, pw, ph), &jobs[next_slot]);
                    if (has_prev) {
                        /* Overlap next_slot QDMA with prev_slot MC compute! */
                        mc_job_run(dec, &jobs[next_slot ^ 1u]);
                    }
                    if (jobs[next_slot].valid) {
                        mc_qdma_wait(scr);
                    }
                    has_prev = 1;
                    cur_slot = next_slot ^ 1u;
                }
            }
        }
        if (has_prev) {
            mc_job_run(dec, &jobs[cur_slot ^ 1u]);
        }
        if ((mb->cbp_luma | mb->cbp_chroma) == 0u) {
            return;
        }
    } else {
        return;
    }

    c64avc_itrans_add_inter_mb(dec, mb, mb_x);
}

/* Count consecutive P_Skip/P_16x16 MBs starting at mb0 (up to max_run) sharing identical ref_idx and unclamped MV */
#ifdef _TMS320C6X
#define mc_count_run c64avc_mc_count_run_c64x
#else
C64_HOT static C64_NOINLINE uint32_t mc_count_run(const c64avc_dec_t *dec, const c64avc_mb_t *mb0,
                                                  uint32_t max_run, uint32_t cx, uint32_t mb_y)
{
    int8_t ref0;
    int32_t mvx, mvy, pic_w, pic_h, rx, ry, rem_x;
    uint32_t limit, run;
    const c64avc_mb_t *nm;

    if (max_run <= 1u) {
        return 1u;
    }
    mvx = (int32_t)mb0->mv_l0[0][0];
    mvy = (int32_t)mb0->mv_l0[0][1];
    pic_w = (int32_t)dec->cur_mb_w << 4;
    pic_h = (int32_t)dec->cur_mb_h << 4;
    rx = (int32_t)(cx << 4) + (mvx >> 2);
    ry = (int32_t)(mb_y << 4) + (mvy >> 2);
    rem_x = pic_w - rx;

    if (rx < 0 || ry < 0 || ry + 16 > pic_h || rem_x < 32) {
        return 1u;
    }
    limit = (uint32_t)(rem_x >> 4);
    if (limit > max_run) {
        limit = max_run;
    }

    ref0 = mb0->ref_l0[0];
    nm = mb0 + 1;
    for (run = 1u; run < limit; run++, nm++) {
        if (((uint32_t)nm->mb_type & ~1u) != (uint32_t)MB_P_SKIP ||
            nm->ref_l0[0] != ref0 ||
            (int32_t)nm->mv_l0[0][0] != mvx ||
            (int32_t)nm->mv_l0[0][1] != mvy) {
            break;
        }
    }
    return run;
}
#endif

/*
 * Start the next reference fetch of the batch's parsed MBs scr->mb[0..n-1], for the first that has none, if it fits.
 * One a call: the two transfers of the one before have mostly landed by the next. The fetches go into ref_buf one
 * behind the other; [tail, fq_off) is still in use, or, once it has started over from 0, all but [fq_off, tail).
 * hold: more MBs are to come, so leave a run of skipped MBs at the end for later; MBs with the same motion share one
 * wide fetch.
 */
C64_HOT static C64_NOINLINE void mc_feed(c64avc_dec_t *dec, uint32_t mb_x0, uint32_t mb_y, uint32_t n,
                                         uint32_t tail, int hold)
{
    c64avc_l2scr_t *scr = dec->scr;
    uint32_t i = scr->fq_next, off = scr->fq_off;

    while (i < n) {
        const c64avc_mb_t *mb = &scr->mb[i];
        mc_job_t *job = &scr->fq_job[i];
        uint32_t run = 1u, need;
        uint32_t lim = off < tail ? tail - 1u : 2u * C64AVC_REF_SLOT_BYTES;

        if (mb->mb_type <= MB_I_PCM) {
            i++;
            continue;
        }
        if (((uint32_t)mb->mb_type & ~1u) == (uint32_t)MB_P_SKIP) {
            run = mc_count_run(dec, mb, n - i, mb_x0 + i, mb_y);
            if (hold && i + run == n && mb[run - 1u].mb_type == MB_P_SKIP)
                break;
            need = MC_NEED(run << 4);
            if (off + need > lim) {
                if (off < tail || need >= tail)
                    break;
                off = 0u;
            }
            mc_job_submit(dec, mb, mb_x0 + i, mb_y, MC_POS(0, 0, 0), MC_DIM(off, run << 4, 16u), job);
        } else {
            need = mc_split_submit(dec, mb, mb_x0 + i, mb_y, off, lim - off, job);
            if (job->valid == MC_JOB_NOROOM) {
                if (off < tail || tail == 0u)
                    break;
                off = 0u;
                need = mc_split_submit(dec, mb, mb_x0 + i, mb_y, 0u, tail - 1u, job);
                if (job->valid == MC_JOB_NOROOM) {
                    off = scr->fq_off;
                    break;
                }
            }
            job->pw = 16;
            if (job->valid == MC_JOB_PARTS) {
                scr->fq_stop = 1u;
                i++;
                break;
            }
        }
        scr->fq_at[i] = off;
        off += need;
        scr->fq_off = off;
        i += run;
        break;
    }
    scr->fq_next = i;
}

/* MB n - 1 of the batch, at mb_x, has been parsed and another follows: start what can be fetched */
C64_HOT void c64avc_mc_prefetch(c64avc_dec_t *dec, uint32_t mb_x, uint32_t mb_y, uint32_t n)
{
    c64avc_l2scr_t *scr = dec->scr;
    if (n == 1u) {
        scr->fq_next = 0u;
        scr->fq_off = 0u;
        scr->fq_stop = 0u;
    }
    /* not behind the row flush that is still under way (c64avc_row_flush_finish): at most two transfers can be queued,
     * starting a third stops the CPU */
    if (!scr->fq_stop && dec->flush_row == 0u)
        mc_feed(dec, mb_x + 1u - n, mb_y, n, 0u, 1);
}

/*
 * Reconstruct a batch of n (1..C64AVC_MB_BATCH) parsed MBs at (mb_x0..mb_x0+n-1, mb_y) with:
 *   - the fetches c64avc_mc_prefetch() started while they were parsed, the rest started as early as possible,
 *   - one wide fetch and prediction for consecutive P_Skip/P_16x16 MBs with the same motion.
 */
#ifdef C64AVC_PROF
/* The wrapper that times it is in .text: the L2 section has no room for more code. */
#ifdef _TMS320C6X
#pragma FUNC_CANNOT_INLINE(recon_mb_batch)
#endif
C64_HOT static void recon_mb_batch(c64avc_dec_t *dec, uint32_t mb_x0, uint32_t mb_y, uint32_t n,
                                   int has_pref);
void c64avc_reconstruct_mb_batch(c64avc_dec_t *dec, uint32_t mb_x0, uint32_t mb_y, uint32_t n,
                                 int has_pref)
{
    uint32_t t0, t1;
#if C64AVC_PROF >= 2
    uint32_t i;
    const c64avc_mb_t *mb = dec->scr->mb;
    for (i = 0u; i < n; i++, mb++) {
        uint32_t k = mb->mb_type <= MB_I_PCM ? C64AVC_MBC_INTRA : mb->mb_type == MB_P_SKIP ? C64AVC_MBC_SKIP
                   : mb->mb_type == MB_P_16x16 ? C64AVC_MBC_P16 : C64AVC_MBC_SPLIT;
        c64avc_mbc[k]++;
        c64avc_mbc[C64AVC_MBC_QP] += mb->qp_y;
        c64avc_mbc[C64AVC_MBC_T8] += mb->transform_8x8 ? 1u : 0u;
    }
    if (dec->sh.wp_active)
        c64avc_mbc[C64AVC_MBC_WP] += n;
#endif
    t0 = PROF_NOW();
    recon_mb_batch(dec, mb_x0, mb_y, n, has_pref);
    t1 = PROF_NOW();
    PROF_ADD(C64AVC_PROF_RECON, t0, t1);
}
C64_HOT static void recon_mb_batch(c64avc_dec_t *dec, uint32_t mb_x0, uint32_t mb_y, uint32_t n,
                                   int has_pref)
#else
C64_HOT void c64avc_reconstruct_mb_batch(c64avc_dec_t *dec, uint32_t mb_x0, uint32_t mb_y, uint32_t n,
                                         int has_pref)
#endif
{
    c64avc_l2scr_t *scr = dec->scr;
    c64avc_mb_t *mb = scr->mb;
    uint32_t i = 0u, tail = 0u;

    if (!has_pref) {
        scr->fq_next = 0u;
        scr->fq_stop = 0u;
    }
    if (dec->flush_row != 0u)
        c64avc_row_flush_finish(dec);       /* the row before is still on its way out of row_y / row_uv */

    while (i < n) {
        const mc_job_t *job = NULL;
        uint32_t run;

        if (scr->fq_next <= i) {            /* nothing under way: all of ref_buf is free */
            scr->fq_next = i;
            scr->fq_off = 0u;
            tail = 0u;
        }
        if (mb->mb_type > MB_I_PCM) {
            if (scr->fq_next == i)
                mc_feed(dec, mb_x0, mb_y, n, 0u, 0);
            job = &scr->fq_job[i];
            if (job->valid == MC_JOB_PARTS) {
                c64avc_reconstruct_inter_mb(dec, mb, mb_x0 + i, mb_y);
                scr->fq_stop = 0u;
                mb++;
                i++;
                continue;
            }
            tail = scr->fq_at[i];
            if (job->valid)
                mc_job_wait(scr, job);
        }
        if (scr->fq_next < n && !scr->fq_stop)
            mc_feed(dec, mb_x0, mb_y, n, tail, 0);

        if (!job) {
            c64avc_reconstruct_intra_mb(dec, mb, mb_x0 + i, mb_y);
            mb++;
            i++;
            continue;
        }
        run = (uint32_t)job->pw >> 4;
        if (job->valid == MC_JOB_BOX)
            mc_split_run(dec, mb, mb_x0 + i, job);
        else
            mc_job_run(dec, job);
        do {
            if (mb->mb_type != MB_P_SKIP && (mb->cbp_luma | mb->cbp_chroma) != 0u)
                c64avc_itrans_add_inter_mb(dec, mb, mb_x0 + i);
            mb++;
            i++;
        } while (--run);
    }
}
