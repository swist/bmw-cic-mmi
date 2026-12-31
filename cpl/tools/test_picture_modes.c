/* Host test of the picture modes, compiled and run by test_picture_modes.py, one process per case (argv[1]): the car's code
 * as it is (#included), with a stand-in for the DSP (it writes pictures as the host block asks) and for Carmine's 2D engine
 * (it runs the driver's command list, as its manual and the notes in l1_quad.c have it). What the real chips do is not
 * tested here. */
#include <math.h>
#include <stdarg.h>
#include <sys/stat.h>

#include "cic/rgb_mailbox.c"
#include "cic/l1_layer.c"
#include "cic/l1_quad.c"
#include "cic/rgb_route.c"
#include "cpl_paths.h"
#undef CPL_DSP_IMG
#define CPL_DSP_IMG "dsp.img"
#undef CPL_PICTURE_TXT
#define CPL_PICTURE_TXT "picture.txt"
#include "cic/cpl_plan.c"
#include "shim/c64x/hup.c"
#include "shim/vwait.h"

#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

/* ---------------- what the included files call ---------------- */
int dsp_vring_reader_pid(const char *name, uint32_t *pid) { (void)name; *pid = 0; return 1; }     /* no cicaalive */
enum cp_log_level cp_log_threshold = CP_LOG_INFO;
void cp_log(enum cp_log_level level, const char *tag, const char *fmt, ...)
{
    va_list a;
    if (!getenv("TEST_LOG"))
        return;
    va_start(a, fmt);
    fprintf(stderr, "%d %s: ", (int)level, tag);
    vfprintf(stderr, fmt, a);
    fputc('\n', stderr);
    va_end(a);
}
void il_flip(uint64_t now, uint64_t arrival) { (void)now; (void)arrival; }
int video_dsp_request_key_frame(enum key_frame_reason why) { (void)why; return 1; }

/* ---------------- hup: the definition of hup.h in plain C ---------------- */
static int lim(int v, int hi) { return v < 0 ? 0 : v > hi ? hi : v; }

static void hup_ref(int sw, const uint8_t *s, uint8_t *d)
{
    int x, k, st = sw / 40, of = sw == 640 ? 8 : sw == 720 ? 7 : sw == 800 ? 6 : 5;
    for (x = 0; x < 1280; x++) {
        double t, c[4];
        int p = st * x - of, i = (int)floor(p / 32.0), w[4], sum = 0, acc = 32;
        t = (p - 32 * i) / 32.0;
        c[0] = (-t * t * t + 2 * t * t - t) / 2;
        c[1] = (3 * t * t * t - 5 * t * t + 2) / 2;
        c[2] = (-3 * t * t * t + 4 * t * t + t) / 2;
        c[3] = (t * t * t - t * t) / 2;
        for (k = 0; k < 4; k++)
            sum += w[k] = (int)floor(64 * c[k] + 0.5);
        w[t < 0.5 ? 1 : 2] += 64 - sum;
        for (k = 0; k < 4; k++)
            acc += w[k] * s[2 * lim(i - 1 + k, sw - 1) + 1];
        d[2 * x + 1] = (uint8_t)lim(acc >> 6, 255);
        p = 2 * st * (x / 2) - of;
        i = (int)floor(p / 64.0);
        k = p - 64 * i;
        d[2 * x] = (uint8_t)(((64 - k) * s[4 * lim(i, sw / 2 - 1) + 2 * (x & 1)] +
                              k * s[4 * lim(i + 1, sw / 2 - 1) + 2 * (x & 1)] + 32) >> 6);
    }
}

/* A row as rgbout.c conv_wide does it, tile by tile. */
static void hup_row(unsigned sw, const uint8_t *s, uint8_t *d)
{
    static uint8_t tmp[HUP_TMP_STRD] __attribute__((aligned(8)));
    static uint8_t out[2 * HUP_TILE_D] __attribute__((aligned(8)));
    uint32_t k, x0, n, off;
    for (k = 0; k < HUP_TILES; k++) {
        hup_span(sw, k, &x0, &n, &off);
        memset(tmp, 0xa5, sizeof tmp);
        memcpy(tmp + off, s + 2 * x0, 2 * n);
        hup_tile(sw, k, tmp, out);
        memcpy(d + k * sizeof out, out, sizeof out);
    }
}

static void test_hup(void)
{
    static const unsigned widths[4] = {640, 720, 800, 840};
    static uint8_t s[1680], a[2560], b[2560];
    unsigned sw, r, i;
    for (r = 0; r < 8000; r++) {
        sw = widths[r & 3];
        for (i = 0; i < 2 * sw; i++)
            s[i] = (uint8_t)(r < 8 ? r * 36 : r < 1000 ? (rand() & 1) * 255 : rand());
        hup_row(sw, s, a);
        hup_ref((int)sw, s, b);
        CHECK(memcmp(a, b, sizeof a) == 0);
        CHECK(r >= 8 || a[777] == s[0]);         /* a plain area stays what it is */
    }
}

/* ---------------- vwait: tvofree's pace ---------------- */
static void test_vwait(void)
{
    vwait_t v;
    unsigned i, ready = 0, most = 0, fps;
    for (fps = 25; fps <= 60; fps += 5) {
        vw_reset(&v);
        for (i = 0, ready = 0, most = 0; i < fps * 60; i++) {    /* a minute; tvo shows 25 a second */
            int held = vw_withhold(&v, 1, ready);
            vw_begin(&v, ready, held, 0);
            ready += !held;
            most = ready > most ? ready : most;
            if ((i + 1) * 25 / fps != i * 25 / fps && ready)
                ready--;
        }
        CHECK(most <= VW_READY_HOLD);            /* its queue never fills, so vdd never waits */
        CHECK(v.given >= 1495 && v.given <= 1503 && v.forced == 0);
    }
    vw_reset(&v);
    for (i = 0; i < 260; i++)                    /* a count that never moves: one in 26 all the same */
        vw_begin(&v, 5, vw_withhold(&v, 1, 5), 0);
    CHECK(v.given == 10 && v.forced == 10 && v.total == 250);
    CHECK(!vw_withhold(&v, 1, VW_POOL + 1));     /* no count of tvo's */
    CHECK(!vw_withhold(&v, 0, 5));               /* not asked for */
}

/* ---------------- the modes, by DSP image ---------------- */
static void dsp_image(long stock, long blob)
{
    unsigned char w[12] = {0, (unsigned char)(blob >> 16), (unsigned char)(blob >> 8), (unsigned char)blob, 0x81, 0x9f, 0x70, 0xe0,
                           'B', 'C', 'V', 'A'};
    FILE *f = fopen(CPL_DSP_IMG, "wb");
    CHECK(f && ftruncate(fileno(f), blob ? stock + 8 + blob : stock) == 0);
    if (blob) {
        fseek(f, stock - 4, SEEK_SET);
        fwrite(w, 1, 12, f);
    }
    fclose(f);
}

static void test_plan(void)
{
    static const long other[] = {2356132, 2362340, 2362232, 2026684};
    const struct cpl_picture *p;
    unsigned i, m;
    CHECK(cpl_plan() == &kCplPicture[CPL_PIC_SHARP]);
    cpl_plan_take();
    CHECK(cpl_plan() == &kCplPicture[CPL_PIC_SHARP]);
    p = cpl_plan();                              /* as without picture modes */
    CHECK(p->w == 1280 && p->h == 480 && p->fps == 0 && !p->stretch && !p->tvofree);
    dsp_image(2363004, 1085728);
    for (m = 0; m < CPL_PICS; m++)
        CHECK(plan_of((int)m) == &kCplPicture[m]);
    for (i = 0; i < 6; i++) {
        if (i < 4)
            dsp_image(other[i], 1085728);
        else if (i == 4)
            dsp_image(2363004, 0);               /* a stock one */
        else
            remove(CPL_DSP_IMG);
        CHECK(plan_of(CPL_PIC_SHARP) == p);
        for (m = CPL_PIC_BALANCED; m <= CPL_PIC_SMOOTH; m++) {
            const struct cpl_picture *q = plan_of((int)m);
            CHECK(q->fps == 25 && !q->tvofree && q->stretch && q->w == kCplPicture[m].w && q->h == kCplPicture[m].h);
        }
    }
    for (m = CPL_PIC_BALANCED; m < CPL_PICS; m++)        /* sizes that both chips' code take */
        CHECK(l1_quad_width((unsigned)kCplPicture[m].h) == (unsigned)kCplPicture[m].w && HUP_SRC_OK((unsigned)kCplPicture[m].w));
}

/* picture.txt: each choice into the plan. */
static void file(const char *text)
{
    FILE *f = fopen(CPL_PICTURE_TXT, "w");
    CHECK(f && fputs(text, f) >= 0 && fclose(f) == 0);
    cpl_plan_take();
}

static void test_choice(void)
{
    static const char *const junk[] = {"", "\n", "Smooth\n", "2\n", "smoother\n", "smoo", " smooth\n", "balanced-and-much-longer\n"};
    static const char *const end[] = {"", "\n", "\r\n", " \n"};
    char line[40];
    unsigned i;
    int m;
    dsp_image(2363004, 1085728);
    cpl_plan_take();                             /* no file */
    CHECK(cpl_plan() == &kCplPicture[CPL_PIC_SHARP] && access(CPL_PICTURE_TXT, F_OK) != 0);
    for (i = 0; i < sizeof junk / sizeof junk[0]; i++) {
        file("balanced\n");
        CHECK(cpl_plan() == &kCplPicture[CPL_PIC_BALANCED]);
        file(junk[i]);
        CHECK(cpl_plan() == &kCplPicture[CPL_PIC_SHARP]);
    }
    for (m = 0; m < CPL_PICS; m++) {
        for (i = 0; i < 4; i++) {
            snprintf(line, sizeof line, "%s%s", kCplPicture[m].name, end[i]);
            file(line);
            CHECK(cpl_plan() == &kCplPicture[m]);
        }
        file("");
        CHECK(cpl_picture_save(m) && cpl_plan() == &kCplPicture[CPL_PIC_SHARP]);     /* not before a session */
        cpl_plan_take();
        CHECK(cpl_plan() == &kCplPicture[m] && access(CPL_PICTURE_TXT ".new", F_OK) != 0);
    }
    CHECK(mkdir(CPL_PICTURE_TXT ".new", 0755) == 0);     /* cannot be written: the choice before stays */
    CHECK(!cpl_picture_save(CPL_PIC_BALANCED) && cpl_picture_file() == CPL_PIC_SMOOTH);
    CHECK(rmdir(CPL_PICTURE_TXT ".new") == 0);
}

/* ---------------- libgf, video memory, the engine ---------------- */
#define VRAM (64u << 20)
#define VRAM_CPU 0x10000000u
static uint32_t *vram;
static struct surf { unsigned off, len, w, h, stride, fmt; int zone; } g_surf[64];
static unsigned g_zone_mb[8] = {0, 20, 12, 0, 0, 0, 17, 0};     /* free, as seen in a car */
static int g_zone;
static enum { ENG_OK, ENG_HANGS, ENG_OTHER_DRIVER, ENG_LOSES } g_eng;
static uint32_t g_list[4096], g_regs[0x400], g_l1regs[0x1000];
static int g_count, g_room = 4000, g_ctx, g_flushes;
static uint32_t g_color;

static int gf_make(gf_handle *out, int w, int h, unsigned fmt, unsigned bpp)
{
    unsigned len = (unsigned)w * (unsigned)h * bpp, at = 4u << 20, z, i, j;
    for (z = 1; z < (unsigned)g_zone; z++)
        at += g_zone_mb[z] << 20;
    for (i = 0; i < 64 && g_surf[i].len; i++)
        ;
    CHECK(i < 64);
    for (z = at, j = 0; j < 64; j++)             /* behind the last one of the zone */
        if (g_surf[j].len && g_surf[j].zone == g_zone && g_surf[j].off + g_surf[j].len > z)
            z = g_surf[j].off + g_surf[j].len;
    g_surf[i] = (struct surf){z, len, (unsigned)w, (unsigned)h, (unsigned)w * bpp, fmt, g_zone};
    if (z + len > at + (g_zone_mb[g_zone] << 20))
        g_surf[i].off = VRAM;                    /* full: system memory, and rc 0 */
    *out = &g_surf[i];
    return 0;
}
static int f_create(gf_handle *s, gf_handle d, int w, int h, unsigned f, void *p, unsigned fl) { (void)d; (void)p; (void)fl; return gf_make(s, w, h, f, 4); }
static int f_create_layer(gf_handle *s, gf_handle *l, int n, int i, int w, int h, unsigned f, void *p, unsigned fl)
{
    (void)l; (void)n; (void)i; (void)p; (void)fl;
    return gf_make(s, w, h, f, 2);
}
static void f_info(gf_handle h, void *info)
{
    struct surf *s = h;
    lp_surface_info *o = info;
    memset(o, 0, sizeof *o);
    o->sid = (unsigned)(s - g_surf) + 100;
    o->w = s->w;
    o->h = s->h;
    o->format = s->fmt;
    o->stride = s->stride;
    o->paddr_lo = VRAM_CPU + s->off;
}
static void f_free(gf_handle h) { ((struct surf *)h)->len = 0; }
/* The stretch's surfaces that are there. */
static int quad_surfs(void)
{
    int i, n = 0;
    for (i = 0; i < 64; i++)
        n += g_surf[i].len && g_surf[i].fmt == Q_ARGB8888;
    return n;
}
static int f_zone(gf_handle d, int z) { (void)d; g_zone = z; return 0; }
static int f_dev(gf_handle *d, const char *n, void *i) { (void)n; (void)i; *d = &g_zone; return 0; }
static int f_mem(gf_handle d, void *i) { (void)d; (void)i; return 0; }
static int f_mem2(gf_handle d, unsigned *i) { (void)d; (void)i; return 0; }
static volatile uint32_t *f_map(uint64_t pa, uint32_t len) { (void)len; return vram + (pa - VRAM_CPU) / 4; }
static int f_ctx(gf_handle *c) { *c = &g_ctx; return 0; }
static int f_ctx_surf(gf_handle c, gf_handle s) { (void)c; (void)s; return 0; }
static void f_ctx_int(gf_handle c, int v) { (void)c; (void)v; }
static void f_color(gf_handle c, unsigned v) { (void)c; g_color = v; }
static int f_begin(gf_handle c) { (void)c; return 0; }
static void f_end(gf_handle c) { (void)c; }
static int f_list(gf_handle c, struct l1q_list *l) { (void)c; l->base = g_list; l->count = &g_count; l->room = &g_room; return 0; }
static void put(uint32_t w) { g_list[g_count++] = w; g_room--; }

static int f_blit2(gf_handle c, gf_handle src, gf_handle dst, int x1, int y1, int x2, int y2, int dx, int dy)
{
    struct surf *s = src, *d = dst;
    (void)c; (void)dx; (void)dy;
    put(0xf101010cu);
    put(0);
    put(g_eng == ENG_OTHER_DRIVER ? 0x0f000000u : 0x0f440000u);
    put(s->off); put(s->stride / 4); put((uint32_t)(y1 << 16 | x1));
    put(d->off); put(d->stride / 4); put(0);
    put((uint32_t)(y2 + 1) << 16 | (uint32_t)(x2 + 1));
    return 0;
}
static int f_rect(gf_handle c, int x1, int y1, int x2, int y2)
{
    (void)c; (void)x1;
    put(0xffff0000u);                            /* not a command of the chip's: the marker, in this test's own words */
    put((Q.src[0].da + (unsigned)y1 * L1Q_STRIDE) / 4);
    put((uint32_t)(y2 - y1 + 1) << 16 | (uint32_t)(x2 + 1));
    put(g_color << 8 | g_color >> 24);
    return 0;
}

/* BM 1 with ALF 0x80: half and half, but the byte taken for alpha (31..24) comes from the source alone. */
static uint32_t half(uint32_t s, uint32_t d)
{
    unsigned i;
    uint32_t r = s & 0xff000000u;
    for (i = 0; i < 24; i += 8)
        r |= (((s >> i & 0xff) + (d >> i & 0xff) + 1) >> 1) << i;
    return r;
}

static int f_flush(gf_handle c)
{
    int i = 0, blend = 0, alf = 0xff;
    unsigned x, y;
    (void)c;
    g_flushes++;
    if (g_eng == ENG_HANGS || g_eng == ENG_LOSES) {
        if (g_eng == ENG_HANGS)
            g_regs[0] = 40u << 15 | 1u;          /* words in its queue, busy, and none taken any more */
        g_count = 0;
        g_room = 4000;
        return 0;
    }
    while (i < g_count) {
        uint32_t *w = g_list + i;
        if (w[0] == 0xf101010cu) {
            blend = w[1] == 0x80u;
            i += 2;
        } else if (w[0] == 0xf1010122u) {
            alf = (int)w[1];
            i += 2;
        } else if (w[0] == 0x0f440000u || w[0] == 0x0f000000u) {
            CHECK(!blend || alf == 0x80);
            for (y = 0; y < w[7] >> 16; y++)
                for (x = 0; x < (w[7] & 0xffff); x++) {
                    uint32_t s = vram[w[1] / 4 + y * w[2] + x], *d = &vram[w[4] / 4 + y * w[5] + x];
                    *d = blend ? half(s, *d) : s;
                }
            i += 8;
        } else {
            CHECK(w[0] == 0xffff0000u);
            for (y = 0; y < w[2] >> 16; y++)
                for (x = 0; x < (w[2] & 0xffff); x++)
                    vram[w[1] + y * (L1Q_STRIDE / 4) + x] = w[3];
            i += 4;
        }
    }
    g_regs[Q_REG(Q_REG_DL_CNT)] += (uint32_t)g_count;
    g_count = 0;
    g_room = 4000;
    return 0;
}

static void f_v4(gf_handle l, int a, int b, int c, int d) { (void)l; (void)a; (void)b; (void)c; (void)d; }
static void f_v0(gf_handle l) { (void)l; }
static void f_v1(gf_handle l, const void *a) { (void)l; (void)a; }
static int f_attach(gf_handle *l, gf_handle d, int i, void *p) { (void)d; (void)i; (void)p; *l = &g_zone; return 0; }
static int f_attach_u(gf_handle *l, gf_handle d, int i, unsigned p) { (void)d; (void)i; (void)p; *l = &g_zone; return 0; }
static void f_bind(gf_handle a, gf_handle b) { (void)a; (void)b; }
static int f_upd(gf_handle l, unsigned f) { (void)l; (void)f; return 0; }
static int f_show(int *c, int n, int d) { (void)c; (void)n; (void)d; return 0; }

static void car(void)
{
    static uint32_t mailbox[1024];
    struct cpr_bar b = {VRAM_CPU, 0x40000000u, VRAM, 1};
    vram = malloc(VRAM);
    memset(vram, 0xee, VRAM);                    /* whatever was there before */
    g_regs[0] = 64u << 15 | 0x1000u;             /* idle */
    l1q_test_gctr = g_regs;
    l1q_test_list = f_list;
    l1q_test_map = f_map;
    g_l1qapi = (struct l1q_api){f_dev, f_zone, f_mem2, f_info, f_free, f_create, f_ctx, f_ctx_surf, f_ctx_int, f_color, f_begin,
                                f_blit2, f_rect, f_flush, f_end};
    g_l1api = (struct l1_api){.dev_attach = f_dev, .display_attach = f_attach, .layer_attach = f_attach_u, .src_vp = f_v4,
        .dst_vp = f_v4, .enable = f_v0, .disable = f_v0, .brightness = f_ctx_int, .contrast = f_ctx_int, .saturation = f_ctx_int,
        .hue = f_ctx_int, .blending = f_v1, .update = f_upd, .create = f_create_layer, .info = f_info, .free = f_free,
        .zone = f_zone, .meminfo = f_mem, .vcap_attach = f_attach_u, .vcap_bind = f_bind, .vcap_update = f_upd, .show = f_show};
    g_l1regs[L1R_HDP] = L1_W - 1;
    l1_test_regs(g_l1regs);
    L1S.hook = 1;
    cpr_test_inject(mailbox, 0x8000000u, &b);
}

/* ---------------- the DSP: a picture each 5 ms, of the size the phone sends ---------------- */
static unsigned g_pw, g_ph;                      /* that size */
static volatile int g_dsp_old;                   /* a DSP image that does not widen */

static uint32_t pic_word(unsigned n, unsigned x, unsigned y) { return (n & 0xff) * 0x010101u ^ (y * 7 + x) * 0x01030507u; }

static void *dsp_main(void *arg)
{
    volatile uint32_t *mb = cpr_mailbox();
    uint32_t cfg = 0, ssn = 0, seq = 0, n = 0, slot = 0;
    (void)arg;
    for (;; usleep(5000)) {
        unsigned x, y, w, h, wide;
        uint32_t *p;
        if (!mb[CPR_H_ENABLE] || !mb[CPR_H_SESSION])
            continue;
        if (ssn != mb[CPR_H_SESSION] || cfg != mb[CPR_H_CFG_SEQ]) {
            seq = ssn != mb[CPR_H_SESSION] ? 0 : seq;
            ssn = mb[CPR_H_SESSION];
            cfg = mb[CPR_H_CFG_SEQ];
            slot = 0;
        }
        if (seq - mb[CPR_H_ACK_SEQ] >= 2)
            continue;
        wide = (mb[CPR_H_FMT] & CPR_FMT_STRETCH) && HUP_SRC_OK(g_pw) && g_ph == mb[CPR_H_HEIGHT] && !g_dsp_old;
        w = wide ? 1280 : g_pw;
        h = g_ph < mb[CPR_H_HEIGHT] ? g_ph : mb[CPR_H_HEIGHT];
        p = vram + (mb[CPR_H_BUF0 + (slot == 2 ? CPR_H_BUF2 - CPR_H_BUF0 : slot)] - 0x40000000u) / 4;
        for (n++, y = 0; y < h; y++)
            for (x = 0; x < w / 2; x++)
                p[y * (mb[CPR_H_STRIDE] / 4) + x] = pic_word(n, x, y);
        cpr_frame_sent(ssn, 0);
        mb[CPR_D_DONE_BUF] = slot;
        mb[CPR_D_PICTURES]++;
        mb[CPR_D_DECODED]++;
        mb[CPR_D_SESSION] = ssn;
        mb[CPR_D_CFG_SEQ] = cfg;
        mb[CPR_D_VER] = CPR_VERSION;
        mb[CPR_D_YCC] = CPR_YCC_VALID | (wide ? CPR_YCC_STRETCH : 0) | w << CPR_YCC_W_SHIFT;
        mb[CPR_D_MAGIC] = CPR_DSP_MAGIC;
        __sync_synchronize();
        mb[CPR_D_DONE_SEQ] = ++seq;
        slot = (slot + 1) % 3;
    }
    return NULL;
}

/* cicplay.c's part of a Connect in mode m, whose phone sends pw x ph, and the plugin's. */
static void connect_mode(int m, unsigned pw, unsigned ph)
{
    const struct cpl_picture *p = plan_of(m);
    pthread_t t;
    g_pw = pw;
    g_ph = ph;
    l1_quad_offer((unsigned)p->w, (unsigned)p->h, (unsigned)(p->fps ? p->fps : 25), p->stretch);
    cpr_set_tvofree(p->tvofree);
    cpr_set_stream_on(1);
    l1_set_mirror(0);
    l1_set_size(0, 0);
    CHECK(cpr_session_begin() != 0);
    l1_set_size(pw, ph);
    CHECK(cicplay_rgb_start() == 0);
    pthread_create(&t, NULL, dsp_main, NULL);
}

static int run(int ms)
{
    int st = 0;
    for (; ms > 0; ms -= 10) {
        st = cicplay_rgb_poll();
        CHECK(st != CPL_RGBST_FAILED);
        usleep(10000);
    }
    return st;
}

/* What the screen shows: L1's window in the front surface. *stale: words of it that no picture wrote. */
static unsigned screen(unsigned *x, unsigned *y, unsigned *w, unsigned *h, unsigned *stale)
{
    uint32_t wp, ws, da;
    unsigned i, j;
    pthread_mutex_lock(&g_l1m);
    window_get_locked(&wp, &ws);
    da = L1S.da[L1S.front];
    *x = wp & 0xffff;
    *y = wp >> 16;
    *w = ws & 0xffff;
    *h = (ws >> 16) + 1;
    for (*stale = 0, j = 0; j < *h; j++)
        for (i = 0; i < *w / 2; i++)
            *stale += vram[da / 4 + j * (L1_STRIDE / 4) + i] == 0xeeeeeeeeu;
    i = (unsigned)L1S.front;
    pthread_mutex_unlock(&g_l1m);
    return i;
}

static void shows(int stretched, unsigned w, unsigned h)
{
    unsigned x, y, sw, sh, stale, front = screen(&x, &y, &sw, &sh, &stale);
    if (sw != w || sh != h || x != (1280 - w) / 2 || y != (480 - h) / 2 || stale || (front >= L1_NSURF) != stretched) {
        printf("on the screen: %ux%u at %u,%u, %u stale words, surface %u; expected %ux%u centred, %s\n", sw, sh, x, y, stale, front,
               w, h, stretched ? "stretched" : "as it is");
        exit(1);
    }
}

/* The default mode: the DSP's host block as it always was, nothing of the stretch started. */
static void test_default(void)
{
    volatile uint32_t *mb;
    car();
    mb = cpr_mailbox();
    dsp_image(2363004, 1085728);
    CHECK(mark_put() == 0);
    connect_mode(CPL_PIC_DEFAULT, 1280, 480);
    CHECK(run(500) == CPL_RGBST_SHOWING);
    CHECK(mb[CPR_H_FMT] == 0x1010u && mb[CPR_H_WIDTH] == 1280 && mb[CPR_H_HEIGHT] == 480 && mb[CPR_H_STRIDE] == 2560);
    CHECK(mb[CPR_H_FLAGS] == 0 && !Q.up && !Q.objs && R.cfg_seq == 1);
    CHECK(access(l1q_test_mark, F_OK) != 0);     /* an earlier hang's: the next stretched mode may try again */
    shows(0, 1280, 480);
}

static void test_stretch(int m)
{
    volatile uint32_t *mb;
    unsigned w = (unsigned)kCplPicture[m].w, h = (unsigned)kCplPicture[m].h, x, y, bad = 0;
    int dst;
    car();
    mb = cpr_mailbox();
    dsp_image(2363004, 1085728);
    connect_mode(m, w, h);
    CHECK(run(1500) == CPL_RGBST_SHOWING);
    CHECK(mb[CPR_H_FMT] == 0x3010u && mb[CPR_H_WIDTH] == 1280 && mb[CPR_H_HEIGHT] == h && mb[CPR_H_STRIDE] == 4096);
    CHECK(mb[CPR_H_FLAGS] == CPR_HF_TVOFREE);
    shows(1, 1280, 480);
    CHECK(!strcmp(Q.why, ""));                   /* no picture went wrong */
    CHECK(Q.st.wrong == 0);
    cicplay_rgb_stop();
    run(500);
    /* one more by hand, each line compared */
    for (y = 0; y < h; y++)
        for (x = 0; x < 640; x++)
            Q.src[1].px[y * 1024 + x] = pic_word(9, x, y);
    l1_quad_start();
    CHECK(l1_quad_draw(1, h, 0, &dst) == 0);
    for (y = 0; y < 480; y++)
        for (x = 0; x < 640; x++) {
            uint32_t o = Q.dst[dst].px[y * 640 + x], e;
            if (h == 240)
                e = y % 2 && y < 479 ? half(pic_word(9, x, y / 2 + 1), pic_word(9, x, y / 2)) : pic_word(9, x, y / 2);
            else if (y % 3 == 1)
                e = half(pic_word(9, x, y / 3 * 2 + 1), pic_word(9, x, y / 3 * 2));
            else
                e = pic_word(9, x, y / 3 * 2 + (y % 3 == 2));
            bad += o != e;
        }
    CHECK(bad == 0);
}

/* The stretch cannot be had: the picture is shown as it is, centred, with nothing else in the window. */
static void test_small(int m, int why)
{
    unsigned w = (unsigned)kCplPicture[m].w, h = (unsigned)kCplPicture[m].h;
    int flushes;
    car();
    if (why == 0)
        g_zone_mb[1] = g_zone_mb[6] = 2;         /* no room */
    else if (why == 1)
        g_eng = ENG_OTHER_DRIVER;
    else if (why == 2)
        g_l1qapi.blit2 = NULL;                   /* libgf cannot be loaded */
    else if (why == 3)
        g_dsp_old = 1;
    else
        g_eng = ENG_LOSES;                       /* idle, and nothing is drawn: each zone is tried */
    connect_mode(m, w, h);
    CHECK(run(why == 4 ? 8000 : 2500) == CPL_RGBST_SHOWING);
    CHECK(!l1_quad_preparing() && quad_surfs() == (why == 3 ? 5 : 0));     /* of no use: given back */
    flushes = g_flushes;
    CHECK(cpr_mailbox()[CPR_H_FMT] == 0x1010u && cpr_mailbox()[CPR_H_FLAGS] == 0);       /* no DSP image: no tvofree */
    CHECK(access(l1q_test_mark, F_OK) != 0);
    shows(0, w, h);
    g_ph = h = 480;                              /* the phone turns to another size */
    g_pw = w = 1280;
    CHECK(cpr_session_begin() != 0);
    l1_set_size(w, h);
    CHECK(run(1000) == CPL_RGBST_SHOWING);
    shows(0, 1280, 480);
    if (why == 1 || why == 4) {                  /* and not tried again when CarPlay is opened again */
        CHECK(!l1_quad_start() && !l1_quad_preparing() && !l1_quad_takes((unsigned)kCplPicture[m].h));
        CHECK(run(500) == CPL_RGBST_SHOWING && g_flushes == flushes && quad_surfs() == 0);
    }
}

/* The engine hangs before the first picture: it may still write, so its surfaces stay. */
static void test_hang_early(void)
{
    car();
    g_eng = ENG_HANGS;
    connect_mode(CPL_PIC_BALANCED, 840, 320);
    CHECK(run(5500) == CPL_RGBST_SHOWING);
    shows(0, 840, 320);
    CHECK(access(l1q_test_mark, F_OK) == 0 && quad_surfs() == 5);
}

/* The engine hangs while pictures are shown: small after 3 s, off in the CIC's next start, tried again after that. */
static void test_hang(void)
{
    car();
    connect_mode(CPL_PIC_BALANCED, 840, 320);
    CHECK(run(1000) == CPL_RGBST_SHOWING);
    shows(1, 1280, 480);
    g_eng = ENG_HANGS;
    CHECK(run(5500) == CPL_RGBST_SHOWING);
    shows(0, 840, 320);
    CHECK(access(l1q_test_mark, F_OK) == 0 && g_st->off && quad_surfs() == 5);
    l1_quad_unmark();                            /* another mode now: kept for the next start */
    CHECK(access(l1q_test_mark, F_OK) == 0);
}

static void test_after_hang(int start)
{
    car();
    connect_mode(CPL_PIC_BALANCED, 840, 320);
    CHECK(run(1000) == CPL_RGBST_SHOWING);
    CHECK(access(l1q_test_mark, F_OK) != 0);
    if (start == 1)
        shows(0, 840, 320);
    else
        shows(1, 1280, 480);
}

/* Screen mirroring in a stretched mode: its picture as in the default one. */
static void test_mirror(void)
{
    car();
    connect_mode(CPL_PIC_SMOOTH, 640, 240);
    CHECK(run(1000) == CPL_RGBST_SHOWING);
    shows(1, 1280, 480);
    g_pw = 1040;
    g_ph = 480;
    l1_set_mirror(1);
    l1_set_size(0, 0);
    CHECK(cpr_session_begin() != 0);
    l1_set_size(1040, 480);
    CHECK(run(1000) == CPL_RGBST_SHOWING);
    shows(0, 1040, 480);
}

/* w h in out: a packed 4:2:2 picture as the screen shows it in the mode of that size, 1280x480. For pictures of the modes. */
static void render(char **a)
{
    static uint8_t s[2560 * 480];
    unsigned w = (unsigned)atoi(a[0]), h = (unsigned)atoi(a[1]), y;
    int dst;
    FILE *f = fopen(a[2], "rb");
    CHECK(f && fread(s, 1, 2 * w * h, f) == 2 * w * h);
    fclose(f);
    CHECK((f = fopen(a[3], "wb")) != NULL);
    if (w == 1280) {
        fwrite(s, 1, 2 * w * h, f);
    } else {
        car();
        l1_quad_start();
        while (l1_quad_preparing())
            usleep(1000);
        for (y = 0; y < h; y++)
            hup_row(w, s + 2 * w * y, (uint8_t *)Q.src[0].px + y * L1Q_STRIDE);
        CHECK(l1_quad_draw(0, h, 0, &dst) == 0);
        fwrite((const void *)Q.dst[dst].px, 1, 2560 * 480, f);
    }
    fclose(f);
}

int main(int argc, char **argv)
{
    const char *t = argc > 1 ? argv[1] : "";
    int m = argc > 2 ? atoi(argv[2]) : 0, why = argc > 3 ? atoi(argv[3]) : 0;
    if (!strcmp(t, "hup")) test_hup();
    else if (!strcmp(t, "vwait")) test_vwait();
    else if (!strcmp(t, "plan")) test_plan();
    else if (!strcmp(t, "choice")) test_choice();
    else if (!strcmp(t, "default")) test_default();
    else if (!strcmp(t, "stretch")) test_stretch(m);
    else if (!strcmp(t, "small")) test_small(m, why);
    else if (!strcmp(t, "hang")) test_hang();
    else if (!strcmp(t, "hang_early")) test_hang_early();
    else if (!strcmp(t, "after_hang")) test_after_hang(m);
    else if (!strcmp(t, "mirror")) test_mirror();
    else if (!strcmp(t, "render") && argc == 6) render(argv + 2);
    else CHECK(!"such a case");
    fflush(stdout);
    _exit(0);
}
