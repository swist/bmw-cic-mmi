/* Host test: cicaalive against a stand-in DSP that loses the stream header, as in a car's log of 29 Dec 2026.
 * From the repository root:
 * cc -std=gnu99 -O2 -w -I cpl/src/dsp/include -I cpl/src/dsp/cicaalive cpl/tests/no_decode_test.c -lpthread -lrt \
 *    -o /tmp/no_decode_test && /tmp/no_decode_test
 *
 * The stand-in throws the first packet of the first `lose` DSP sessions away and decodes a picture only after a header.
 * It tests cicaalive's side: when it opens a new DSP session, and what it reports to libcicplay (pad[3]). */
#include "aap_paths.h"
#undef AAP_STOP
#define AAP_STOP "/tmp/no_decode_test.stop"
#define main cicaalive_main
#include "cicaalive.c"
#undef main
#include <assert.h>
#include <sys/wait.h>

#define SESSION 0x1234abcdu
static uint32_t page[1024];
const volatile uint32_t *cb_test_map(uint32_t phys) { (void)phys; return page; }
static cmd_cb f_cmd; static buf_cb f_buf; static void *f_user;
static unsigned char f_mem[0x840c];
static int lose, sessions, first_packet, have_header, pictures, decoded_all;

static void say(uint32_t type, uint32_t kind)
{
    unsigned char m[28]; memset(m, 0, sizeof m);
    m[6] = 0xe7; memcpy(m + 0x0c, &type, 4); memcpy(m + 24, &kind, 4);
    f_cmd(0, sizeof m, m, f_user);
}
int dspipc_create(const char *p, void **h) { *h = f_mem; sessions++; first_packet = 1; have_header = pictures = 0; return 0; }
int dspipc_destroy(void **h) { *h = 0; return 0; }
int dspipc_alloc(void *h, unsigned n, dsp_mem *m) { m->ptr = f_mem; m->id = 1; return 0; }
int dspipc_free(void *h, dsp_mem *m) { return 0; }
int dspipc_opencommandchannel_prio(void *h, int c, cmd_cb cb, void *u, void **ch, int p) { f_cmd = cb; f_user = u; *ch = f_mem; return 0; }
int dspipc_openstreamchannel_prio(void *h, int c, cmd_cb m, buf_cb b, void *u, void **ch, int p) { f_buf = b; *ch = f_mem; return 0; }
int dspipc_closechannel(void *ch) { return 0; }
int dspipc_drain(void *ch) { return 0; }
int dspipc_sendmessage(void *ch, unsigned n, void *msg) { if (((unsigned char *)msg)[6] == 0xe1) say(4, 0); return 0; }
int dspipc_senddata(void *ch, void *desc)
{
    uint32_t n, i, e[2]; int header = 0, picture = 0;
    memcpy(&n, f_mem + 0x8010, 4);
    for (i = 0; i < n; i++) {
        memcpy(e, f_mem + 0x8024 + 8 * i, 8);
        if (e[1] == (0x80000000u | 121u << 24 | 0x21u)) header = 1;
        if ((e[1] & 0xff000000u) == (0x80000000u | 14u << 24)) picture = 1;
    }
    if (first_packet && sessions <= lose) header = picture = 0;
    first_packet = 0;
    if (header) have_header = 1;
    if (picture) {
        if (!pictures++) say(1, 2);                      /* the clock starts, decoded or not */
        if (have_header) {
            decoded_all++;
            page[0x68 / 4] = SESSION; page[0x70 / 4]++; page[0x40 / 4] = RGB_D_MAGIC;
        }
    }
    f_buf(0, 0, f_user);
    return 0;
}

static unsigned long put_n;
static void put(ring_hdr *r, int idr)
{
    unsigned char b[sizeof(ring_rec) + 200]; ring_rec h = { REC_FRAME, 200, 0, SESSION << 16 | 1u, 0 };
    h.idr = idr; h.pts_us = now_us();
    memset(b, 0x55, sizeof b); memcpy(b, &h, sizeof h);
    b[sizeof h] = b[sizeof h + 1] = b[sizeof h + 2] = 0; b[sizeof h + 3] = 196; b[sizeof h + 4] = idr ? 0x65 : 0x41;
    memcpy((unsigned char *)(r + 1) + r->wpos, b, sizeof b);
    r->wpos += sizeof b; put_n++;
}
static ring_hdr *g_r; static int run_ms, still;
static void *phone(void *u)
{
    int i;
    for (i = 0; i < run_ms / 40; i++) {
        if (g_r->want_idr && g_r->reader_pid) { g_r->want_idr = 0; put(g_r, 1); }
        else if (g_r->reader_pid && !still) put(g_r, 0);
        usleep(40000);
    }
    close(creat(AAP_STOP, 0600));
    return u;
}
/* Runs in its own process: cicaalive has process-wide state. */
static void run(const char *name, int lost, int still_screen, int ms, int want_sessions, int want_decode)
{
    pid_t p = fork(); int st;
    if (!p) {
        pthread_t t; char *av[] = { "cicaalive", "live", getenv("CICLOG") ? getenv("CICLOG") : "", "vlead=150", "vpics=4", "vflow=600", 0 };
        unsigned rep;
        lose = lost; still = still_screen; run_ms = ms; unlink(AAP_STOP); shm_unlink(RING_NAME);
        page[0x2c / 4] = SESSION; page[0x0c / 4] = 1;
        g_r = ring_open(); assert(g_r);
        g_r->width = 1280; g_r->height = 480; g_r->pad[1] = 0x1000; g_r->pad[2] = SESSION; g_r->pad[0] = CB_OFFER_MAGIC;
        { static const unsigned char c[] = { 1, 100, 0, 31, 255, 225, 0, 2, 0x67, 100, 1, 0, 2, 0x68, 0xee };
          memcpy(g_r->cfg, c, sizeof c); g_r->cfg_len = sizeof c; g_r->cfg_gen = 5; }
        pthread_create(&t, 0, phone, 0);
        st = cicaalive_main(6, av);
        pthread_join(t, 0);
        rep = g_r->pad[3] & 0xffffu;
        printf("%-34s DSP sessions %d, pictures put %lu, decoded %d, reported dropped %u, exit %d\n", name, sessions, put_n, decoded_all, rep, st);
        fflush(0);
        assert(st == 0 && sessions == want_sessions && (decoded_all > 0) == want_decode);
        /* What libcicplay counts as sent but the DSP never decodes: only what was on its way at the stop. One less: the
         * DSP's first count is cicaalive's base, so the last picture counts as lost at the stop. */
        if (want_decode) { int gap = (int)put_n - (int)rep - decoded_all; assert(gap >= -1 && gap <= 5); }
        shm_unlink(RING_NAME); unlink(AAP_STOP);
        fflush(0); _exit(0);
    }
    assert(p > 0 && waitpid(p, &st, 0) == p && WIFEXITED(st) && WEXITSTATUS(st) == 0);
}

int main(void)
{
    run("good start", 0, 0, 4000, 1, 1);
    run("good start, still screen", 0, 1, 4000, 1, 1);
    run("header lost once (the car's log)", 1, 0, 5000, 2, 1);
    run("header lost once, still screen", 1, 1, 5000, 2, 1);
    run("header lost every time", 99, 0, 12000, 4, 0);
    puts("ok");
    return 0;
}
