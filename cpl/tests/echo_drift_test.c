/* Host test: a CarPlay call through voice_qnx.c's echo alignment, with the two device clocks of a real car.
 * From the repository root:
 * cc -std=gnu99 -O3 -Wall -Wextra -I cpl/src/cic -I cpl/src/common cpl/tests/echo_drift_test.c \
 *    cpl/src/cic/aec_ref.c cpl/src/cic/aec_delay.c cpl/src/cic/aec_drift.c cpl/src/cic/aec_fast.c \
 *    cpl/src/cic/aac_fb.c cpl/src/cic/aec_sse.c -lm -lpthread -o /tmp/echo_drift_test
 * /tmp/echo_drift_test
 *
 * FACBMIC at -0.155 % and FABSDS at +0.04 % of 16 kHz, the echo 404 ms after FABSDS, as in a B1107-501-1123L's
 * logs. Made-up speech both ways, with pauses. libsse is SH4 code, so a plain adaptive filter (NLMS, which knows when
 * the near side talks) stands in for it: this tests where the reference is read, not how well libsse cancels. */
#include "voice_qnx.c"

#include <assert.h>

void cp_log(enum cp_log_level level, const char *tag, const char *fmt, ...)
{
    (void)level; (void)tag; (void)fmt;
}
int cic_asn_program(const char *dir) { (void)dir; return 0; }
struct cp_opus_decoder *cp_opus_decoder_open(void) { return NULL; }
void cp_opus_decoder_close(struct cp_opus_decoder *d) { (void)d; }
int cp_opus_decode(struct cp_opus_decoder *d, const uint8_t *p, size_t l, int16_t *o, int c)
{ (void)d; (void)p; (void)l; (void)o; (void)c; return -1; }
int cp_opus_conceal(struct cp_opus_decoder *d, int16_t *o, int c) { (void)d; (void)o; (void)c; return -1; }
struct cp_opus_encoder *cp_opus_encoder_open(int rate) { (void)rate; return NULL; }
void cp_opus_encoder_close(struct cp_opus_encoder *e) { (void)e; }
int cp_opus_encoder_frame(const struct cp_opus_encoder *e) { (void)e; return 0; }
int cp_opus_encode(struct cp_opus_encoder *e, const int16_t *p, uint8_t *o, size_t c)
{ (void)e; (void)p; (void)o; (void)c; return -1; }

static uint32_t seed;
static double rnd(void)            /* 0..1 */
{
    seed = seed * 1664525u + 1013904223u;
    return (seed >> 8) / 16777216.0;
}

/* Voiced sound with a moving pitch and moving resonances, talking and pausing. on[i]: talking. */
static void speech(float *x, uint8_t *on, int n, double level, double talk, double pause)
{
    double ph = 0, f0 = 130, y1[3] = {0}, y2[3] = {0}, f[3] = {500, 1500, 2500}, amp = 0;
    int i, k, left = 0, syl = 0, talking = 0;
    for (i = 0; i < n; i++) {
        double e, s = 0;
        if (left-- <= 0) {
            talking = !talking;
            left = (int)(16000 * (talking ? talk : pause) * (0.3 + 1.4 * rnd()));
        }
        if (syl-- <= 0) {
            syl = (int)(16000 * (0.07 + 0.15 * rnd()));
            f0 = 90 + 110 * rnd();
            f[0] = 250 + 600 * rnd();
            f[1] = 900 + 1300 * rnd();
            f[2] = 2300 + 900 * rnd();
            amp = rnd() < 0.2 ? 0 : 0.3 + 0.7 * rnd();
        }
        ph += f0 / 16000;
        e = 0.08 * (rnd() - 0.5);
        if (ph >= 1)
            ph -= 1, e += 1;
        for (k = 0; k < 3; k++) {
            double r = 0.97, y = e + 2 * r * cos(2 * M_PI * f[k] / 16000) * y1[k] - r * r * y2[k];
            y2[k] = y1[k];
            y1[k] = y;
            s += y;
        }
        on[i] = (uint8_t)talking;
        x[i] = talking ? (float)(s * amp * level) : 0;
    }
}

/* The canceller's stand-in. */
#define TAPS_N 1024
struct aec { float w[TAPS_N], x[TAPS_N + 128]; };
static struct aec g_nlms;
static int g_near;                 /* the near side talks: do not adapt */
static struct aec *n_open(void) { memset(&g_nlms, 0, sizeof(g_nlms)); return &g_nlms; }
static int n_frame(const struct aec *a) { (void)a; return 128; }
static void n_close(struct aec *a) { (void)a; }
static int n_process(struct aec *a, const int16_t *mic, const int16_t *ref, int16_t *out)
{
    int i, k;
    memmove(a->x, a->x + 128, sizeof(float) * TAPS_N);
    for (i = 0; i < 128; i++)
        a->x[TAPS_N + i] = ref[i];
    for (i = 0; i < 128; i++) {
        const float *x = a->x + i + 1;
        float y = 0, p = 0, g;
        for (k = 0; k < TAPS_N; k++) {
            y += a->w[k] * x[k];
            p += x[k] * x[k];
        }
        out[i] = sat16((int32_t)lrintf(mic[i] - y));
        if (g_near || p < 1e6f)
            continue;
        g = 0.5f * (mic[i] - y) / (p + 1e6f);
        for (k = 0; k < TAPS_N; k++)
            a->w[k] += g * x[k];
    }
    return 0;
}
static const struct aec_ops nlms_ops = {"test", n_open, n_frame, n_process, NULL, n_close, NULL};

/* One call; the echo's reduction over its last quarter, dB. mic_ppm, play_ppm: the clocks. wild: the queue's
 * answers are off by up to this many samples either way, in long swings. */
static double call(int secs, double mic_ppm, double play_ppm, int wild, int verbose)
{
    enum { FRAG = 512, BLK = 256, PATH = 400 };
    const double fp = 1 + play_ppm * 1e-6, fm = 1 + mic_ppm * 1e-6, D = 0.404 * 16000;
    const int n = secs * 16000;
    float *far = calloc((size_t)n + 65536, sizeof(float)), *near = calloc((size_t)n + 65536, sizeof(float));
    uint8_t *fon = calloc((size_t)n + 65536, 1), *non = calloc((size_t)n + 65536, 1);
    static float path[PATH], in[PATH + BLK], echo[BLK];
    struct timeline play;
    struct mic_state m;
    const uint64_t t0 = 16000u * 1000u;
    double written = 0, e_echo = 0, e_res = 0, w_echo = 0, w_res = 0;
    int f = 0, b, i, k, moves = 0;
    float late[BLK] = {0};         /* echo of the frame the output lags by */
    float late_near[BLK] = {0};
    speech(far, fon, n, 1500, 6, 3);
    speech(near, non, n, 900, 2.5, 9);
    for (i = 200 * 16000; i < 235 * 16000 && i < n; i++)      /* a long pause */
        far[i] = 0;
    for (i = 0; i < PATH; i++)
        path[i] = (float)((i == 20 ? 0.5 : 0) + 0.25 * (rnd() - 0.5) * exp(-i / 90.0));
    memset(&play, 0, sizeof(play));
    memset(&m, 0, sizeof(m));
    memset(in, 0, sizeof(in));
    g_aec_ops = &nlms_ops;
    g_echo_txt = "/dev/null";
    aec_start(&m, 0);
    for (b = 0; (b + 1) * BLK < n - 32000; b++) {
        /* world time in samples since t0 when this block has been captured */
        const double now = (b + 1) * BLK / fm + 8000;
        int16_t mono[BLK], frag[FRAG];
        double swing = wild * sin(b / 700.0) + wild * 0.3 * sin(b / 37.0), est;
        uint64_t slot;
        while (written < now + 6640 && (f + 1) * FRAG < n) {   /* FABSDS holds 415 ms */
            const double at = f * FRAG / fp;                   /* when the fragment starts to play */
            for (i = 0; i < FRAG; i++)
                frag[i] = sat16((int32_t)far[f * FRAG + i]);
            est = at + rnd() * rnd() * 200 + swing;
            slot = tl_place(&play, t0 + (uint64_t)(est + 1000), 1, FRAG, 0);
            ref_drift_put(&play.drift);
            aec_ref_put(slot, frag, FRAG, (uint64_t)((int64_t)(t0 + (uint64_t)(at + 1000 - 6640)) -
                                                      (int64_t)aec_drift_at(&play.drift, slot)));
            written = (++f * FRAG) / fp;
        }
        g_near = 0;
        memmove(in, in + BLK, sizeof(float) * PATH);
        for (i = 0; i < BLK; i++) {        /* what the loudspeaker played D before each sample */
            double p = ((b * BLK + i) / fm + 8000 - D) * fp, fr;
            int j = (int)floor(p);
            float y = 0;
            fr = p - j;
            for (k = -7; k <= 8 && p > 16 && j + 9 < n; k++) {
                double x = k - fr;
                y += far[j + k] * (float)((fabs(x) < 1e-9 ? 1 : sin(M_PI * x) / (M_PI * x)) * (0.5 + 0.5 * cos(M_PI * x / 9)));
            }
            in[PATH + i] = y;
            g_near |= non[b * BLK + i];
        }
        for (i = 0; i < BLK; i++) {
            float y = 0;
            for (k = 0; k < PATH; k++)
                y += path[k] * in[PATH + i - k];
            echo[i] = y;
            mono[i] = sat16((int32_t)lrintf(y + near[b * BLK + i]));
        }
        est = b * BLK / fm + 8000 + rnd() * rnd() * 250 + swing + 1000;
        slot = tl_place(&m.cap_tl, t0 + (uint64_t)est, 1, BLK, 0);
        aec_run(&m, mono, BLK, slot);
        for (i = 0; i < BLK; i++) {        /* the output lags by a frame of 128 */
            float e = i < 128 ? late[128 + i] : echo[i - 128], s = i < 128 ? late_near[128 + i] : near[b * BLK + i - 128];
            float r = mono[i] - s;
            w_echo += e * e;
            w_res += r * r;
            if (b * BLK > (n - 32000) / 4 * 3)
                e_echo += e * e, e_res += r * r;
        }
        memcpy(late, echo, sizeof(late));
        memcpy(late_near, near + b * BLK, sizeof(late_near));
        if ((b + 1) % (30 * 16000 / BLK) == 0) {
            struct aec_delay_est d;
            aec_delay_get(m.dt, &d);
            if (verbose)
                printf("  %4d s: %5.1f dB, tracker %+5d ms, moves %lu%s\n", (b + 1) * BLK / 16000,
                       10 * log10(w_echo / (w_res + 1)), d.delay / 16, m.shift_jumps, m.drift_out ? ", drift out" : "");
            w_echo = w_res = 0;
        }
    }
    moves = (int)m.shift_jumps;
    aec_stop(&m);
    free(far); free(near); free(fon); free(non);
    if (verbose)
        printf("  last quarter %.1f dB, %d moves\n", 10 * log10(e_echo / (e_res + 1)), moves);
    return 10 * log10(e_echo / (e_res + 1));
}

int main(void)
{
    double a, b, c, d;
    setvbuf(stdout, NULL, _IOLBF, 0);
    seed = 7;
    printf("the car's clocks, 13 minutes\n");
    a = call(780, -1550, 400, 0, 1);
    printf("the next call\n");
    b = call(240, -1550, 400, 0, 1);
    printf("exact clocks\n");
    c = call(240, 0, 0, 0, 1);
    printf("the car's clocks, a queue that swings by 20 ms\n");
    d = call(240, -1550, 400, 320, 1);
    /* without the drift taken out: -5..-9, -1..2, 8..60, 0..4 dB with other seeds; with it: 18..25, 16..23, 33..40, 0..3 */
    assert(a > 12 && b > 12 && c > 20);
    assert(d > -3);
    puts("ok");
    return 0;
}
