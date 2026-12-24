/* alac_dec.h. Written for this project from the format as Apple published it (ALAC reference code, Apache License 2.0,
 * github.com/macosforge/alac); cpl/tests/alac_dec_test.cpp compares the two.
 *
 * A packet is a row of elements, each with a 3-bit tag: one channel (0, 3), a pair (1), filler (4, 6), the end (7). A
 * channel is an adaptive linear predictor (its coefficients are in the packet and change with every sample) over
 * residuals in an adaptive Golomb code; a pair may be mixed (mid / side). CarPlay's SETUP carries no ALACSpecificConfig, so
 * the code's constants are ALAC's defaults, which AirPlay senders use. */
#include <stdlib.h>
#include <string.h>

#include "alac_dec.h"

#define PB 40u                         /* ALACSpecificConfig: pb, mb, kb */
#define MB 10u
#define KB 14
#define MEAN_SHIFT 9
#define PREFIX_MAX 9                   /* this many ones: the value follows as it is */
#define ORDER_MAX 30                   /* 31 is not an order: first differences */
#define FADE 64                        /* frames, power of two */

struct alac_dec {
    int channels;
    int whole;                         /* frames of a packet that is not a short one */
    int frames;                        /* of the last good packet */
    int faded;                         /* the last packet was concealed */
    const char *error;
    int32_t res[ALAC_DEC_FRAMES_MAX];
    int32_t ch[2][ALAC_DEC_FRAMES_MAX];
    int16_t pcm[2 * ALAC_DEC_FRAMES_MAX];
    int16_t last[2];
};

struct bits {
    const uint8_t *p;
    uint32_t pos, end;                 /* in bits */
};

/* The 32 bits at bit pos, at least 25 of them right; zeros behind the end. */
static uint32_t peek(const struct bits *b)
{
    const uint8_t *p = b->p + (b->pos >> 3);
    uint32_t v;
    if (b->pos + 32 <= b->end) {
        v = (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
    } else {
        const uint8_t *e = b->p + (b->end >> 3);
        int i;
        for (v = 0, i = 0; i < 4; i++)
            v = v << 8 | (b->pos < b->end && p + i < e ? p[i] : 0u);
    }
    return v << (b->pos & 7);
}

/* n: 1..16. Reading past the end gives zeros; the callers look at pos afterwards. */
static uint32_t get(struct bits *b, int n)
{
    const uint32_t v = peek(b) >> (32 - n);
    b->pos += (uint32_t)n;
    return v;
}

/* Bits up to and with the highest one set; v > 0. gcc 3.3.5 has no __builtin_clz. */
static int width(uint32_t v)
{
    static const uint8_t w[16] = {0, 1, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4};
    int n = 0;
    if (v >> 16) { n = 16; v >>= 16; }
    if (v >> 8) { n += 8; v >>= 8; }
    if (v >> 4) { n += 4; v >>= 4; }
    return n + w[v];
}

/* One value: a prefix of ones, a zero, then k bits, or k - 1 of them if those are all zero. raw: the bits of a value that
 * follows PREFIX_MAX ones as it is. */
static uint32_t golomb(struct bits *b, uint32_t m, int k, int raw)
{
    uint32_t s = peek(b), v;
    int ones = 0;
    while ((int32_t)s < 0) {
        s <<= 1;
        if (++ones == PREFIX_MAX) {
            b->pos += PREFIX_MAX;
            if (raw <= 16)
                return get(b, raw);
            v = get(b, 16);
            return v << (raw - 16) | get(b, raw - 16);
        }
    }
    s <<= 1;
    if (k == 1) {                      /* m is 1, no bits follow */
        b->pos += (uint32_t)ones + 1;
        return (uint32_t)ones;
    }
    v = s >> (32 - k);
    b->pos += (uint32_t)(ones + k);
    if (v < 2)
        return (uint32_t)ones * m;
    b->pos++;
    return (uint32_t)ones * m + v - 1;
}

/* n residuals of raw bits each at most. pb: how fast the mean moves. 0, or -1: damaged. */
static int residuals(struct bits *b, int32_t *out, int n, int raw, uint32_t pb)
{
    uint32_t mean = MB, sign_of_zero = 0;
    int i = 0;
    while (i < n) {
        uint32_t v, x;
        int k;
        if (b->pos >= b->end)
            return -1;
        k = width((mean >> MEAN_SHIFT) + 3) - 1;
        if (k > KB)
            k = KB;
        v = golomb(b, (1u << k) - 1, k, raw);
        x = v + sign_of_zero;
        out[i++] = (int32_t)((x + 1) >> 1 ^ (0u - (x & 1))) + (int32_t)(x & 1);
        mean = v > 0xffff ? 0xffff : pb * x + mean - (pb * mean >> MEAN_SHIFT);
        sign_of_zero = 0;
        if (mean < 128 && i < n) {     /* quiet: a run of zeros, perhaps of none */
            k = 8 - (mean ? width(mean) : 0) + (int)((mean + 16) >> 6);
            v = golomb(b, (1u << k) - 1, k, 16);
            if (v > (uint32_t)(n - i))
                return -1;
            memset(out + i, 0, v * sizeof(*out));
            i += (int)v;
            sign_of_zero = v < 65535;  /* the value after a run is not zero: it is coded less one */
            mean = 0;
        }
    }
    return b->pos <= b->end ? 0 : -1;
}

#define WRAP(v) ((int32_t)((uint32_t)(v) << wrap) >> wrap)

/* Residuals to samples of bits each; in and out may be the same for first differences. coef: order of them, the first for
 * the sample just before. */
static void predict(const int32_t *in, int32_t *out, int n, const int16_t *coef, int order, int bits, int shift)
{
    const int wrap = 32 - bits;
    const int32_t half = shift ? 1 << (shift - 1) : 0;
    int32_t c[ORDER_MAX], sum = 0;     /* c: coef, the last first, so it goes the way the samples lie; sum: of them all */
    int i, k;

    if (!order) {
        memcpy(out, in, (size_t)n * sizeof(*out));
        return;
    }
    out[0] = in[0];
    for (i = 1; i < n && (i <= order || order > ORDER_MAX); i++)
        out[i] = WRAP(in[i] + out[i - 1]);
    if (order > ORDER_MAX)
        return;
    for (k = 0; k < order; k++)
        sum += c[order - 1 - k] = coef[k];
    for (; i < n; i++) {
        const int32_t *h = out + i - order;   /* the order samples before; the one before those is the base */
        const int32_t base = h[-1];
        int32_t left = in[i];
        /* sum of c[k] * (h[k] - base), modulo 2^32 */
        uint32_t acc = 0u - (uint32_t)sum * (uint32_t)base;
        for (k = 0; k + 4 <= order; k += 4) {
            acc += (uint32_t)c[k] * (uint32_t)h[k];
            acc += (uint32_t)c[k + 1] * (uint32_t)h[k + 1];
            acc += (uint32_t)c[k + 2] * (uint32_t)h[k + 2];
            acc += (uint32_t)c[k + 3] * (uint32_t)h[k + 3];
        }
        for (; k < order; k++)
            acc += (uint32_t)c[k] * (uint32_t)h[k];
        out[i] = WRAP((uint32_t)left + (uint32_t)base + (uint32_t)((int32_t)(acc + (uint32_t)half) >> shift));
        /* The coefficients follow the residual's sign, the oldest sample's first, until its size is used up. */
        if (left > 0) {
            for (k = 0; k < order && left > 0; k++) {
                const int32_t d = base - h[k];
                if (d > 0) {
                    c[k]--; sum--;
                    left -= (k + 1) * (d >> shift);
                } else if (d < 0) {
                    c[k]++; sum++;
                    left -= (k + 1) * (-d >> shift);
                }
            }
        } else if (left < 0) {
            for (k = 0; k < order && left < 0; k++) {
                const int32_t d = base - h[k];
                if (d > 0) {
                    c[k]++; sum++;
                    left -= (k + 1) * (-d >> shift);
                } else if (d < 0) {
                    c[k]--; sum--;
                    left -= (k + 1) * (d >> shift);
                }
            }
        }
    }
}

/* One element of 1 or 2 channels, behind its tag, into d->ch[at...]. Returns its frames, or -1. */
static int element(struct alac_dec *d, struct bits *b, int channels, int at)
{
    int16_t coef[2][32];
    int mode[2], shift[2], order[2], pb[2], c, i, n = d->whole, mix_shift, mix;
    uint32_t head;
    get(b, 4);                         /* instance */
    if (get(b, 12)) {
        d->error = "element header";
        return -1;
    }
    head = get(b, 4);
    if (head & 6) {
        d->error = "low bytes apart (more than 16 bits)";
        return -1;
    }
    if (head & 8) {
        const uint32_t high = get(b, 16), low = get(b, 16);
        if (high || !low || low > ALAC_DEC_FRAMES_MAX) {
            d->error = "frame count";
            return -1;
        }
        n = (int)low;
    }
    if (head & 1) {                    /* samples as they are */
        if (b->pos + (uint32_t)(n * channels) * 16u > b->end) {
            d->error = "cut short";
            return -1;
        }
        for (i = 0; i < n; i++)
            for (c = 0; c < channels; c++)
                d->ch[at + c][i] = (int16_t)get(b, 16);
        return n;
    }
    mix_shift = (int)get(b, 8);
    mix = (int8_t)get(b, 8);
    for (c = 0; c < channels; c++) {
        mode[c] = (int)get(b, 4);
        shift[c] = (int)get(b, 4);
        pb[c] = (int)get(b, 3);
        order[c] = (int)get(b, 5);
        for (i = 0; i < order[c]; i++)
            coef[c][i] = (int16_t)get(b, 16);
    }
    if (mix_shift > 31) {
        d->error = "mix";
        return -1;
    }
    for (c = 0; c < channels; c++) {
        const int bits = 16 + channels - 1;   /* a side is one bit wider */
        if (residuals(b, d->res, n, bits, PB * (uint32_t)pb[c] / 4) != 0) {
            d->error = "residuals";
            return -1;
        }
        if (mode[c])
            predict(d->res, d->res, n, NULL, 31, bits, 0);
        predict(d->res, d->ch[at + c], n, coef[c], order[c], bits, shift[c]);
    }
    if (channels == 2 && mix) {
        int32_t *u = d->ch[at], *v = d->ch[at + 1];
        for (i = 0; i < n; i++) {
            const int32_t l = u[i] + v[i] - (mix * v[i] >> mix_shift);
            v[i] = l - v[i];
            u[i] = l;
        }
    }
    return n;
}

struct alac_dec *alac_dec_open(int channels, int frames)
{
    struct alac_dec *d;
    if ((channels != 1 && channels != 2) || frames < 1 || frames > ALAC_DEC_FRAMES_MAX)
        return NULL;
    d = calloc(1, sizeof(*d));
    if (!d)
        return NULL;
    d->channels = channels;
    d->whole = d->frames = frames;
    d->error = "none";
    return d;
}

int alac_dec_frames(const struct alac_dec *d)
{
    return d->whole;
}

int alac_dec_run(struct alac_dec *d, const uint8_t *packet, size_t len, const int16_t **pcm)
{
    struct bits b;
    int at = 0, n = 0, i;
    int16_t *o = d->pcm;
    if (len > 65536) {
        d->error = "packet too long";
        return -1;
    }
    b.p = packet;
    b.pos = 0;
    b.end = (uint32_t)len * 8u;
    while (at < d->channels) {
        uint32_t tag, count;
        int got;
        if (b.pos + 3 > b.end) {
            d->error = "cut short";
            return -1;
        }
        tag = get(&b, 3);
        switch (tag) {
        case 0: case 1: case 3:
            if (at + (tag == 1 ? 2 : 1) > d->channels) {
                d->error = "too many channels";
                return -1;
            }
            got = element(d, &b, tag == 1 ? 2 : 1, at);
            if (got < 0)
                return -1;
            if (at && got != n) {
                d->error = "channels of unlike length";
                return -1;
            }
            n = got;
            at += tag == 1 ? 2 : 1;
            break;
        case 4: {                      /* data: instance, byte aligned or not, length */
            uint32_t align;
            get(&b, 4);
            align = get(&b, 1);
            count = get(&b, 8);
            if (count == 255)
                count += get(&b, 8);
            if (align)
                b.pos = (b.pos + 7) & ~7u;
            b.pos += count * 8;
            break;
        }
        case 6:                        /* filler */
            count = get(&b, 4);
            if (count == 15)
                count += get(&b, 8) - 1;
            b.pos += count * 8;
            break;
        default:
            d->error = tag == 7 ? "ends without all channels" : "element";
            return -1;
        }
    }
    if (d->channels == 2) {
        const int32_t *l = d->ch[0], *r = d->ch[1];
        for (i = 0; i < n; i++) {
            *o++ = (int16_t)l[i];
            *o++ = (int16_t)r[i];
        }
    } else {
        for (i = 0; i < n; i++)
            *o++ = (int16_t)d->ch[0][i];
    }
    if (d->faded) {
        o = d->pcm;
        for (i = 0; i < FADE && i < n; i++)
            for (at = 0; at < d->channels; at++, o++)
                *o = (int16_t)(*o * i / FADE);
        d->faded = 0;
    }
    d->frames = n;
    for (at = 0; at < d->channels; at++)
        d->last[at] = d->pcm[(n - 1) * d->channels + at];
    *pcm = d->pcm;
    return n;
}

int alac_dec_conceal(struct alac_dec *d, const int16_t **pcm)
{
    int16_t *o = d->pcm;
    int i, c;
    memset(d->pcm, 0, (size_t)(d->frames * d->channels) * sizeof(d->pcm[0]));
    for (i = 0; i < FADE && i < d->frames; i++)
        for (c = 0; c < d->channels; c++)
            *o++ = (int16_t)(d->last[c] * (FADE - 1 - i) / FADE);
    d->last[0] = d->last[1] = 0;
    d->faded = 1;
    *pcm = d->pcm;
    return d->frames;
}

const char *alac_dec_error(const struct alac_dec *d)
{
    return d->error;
}

void alac_dec_close(struct alac_dec *d)
{
    free(d);
}
