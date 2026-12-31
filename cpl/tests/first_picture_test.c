/* Host test: the first picture without a job on the HMI thread (l1_layer.c l1_arm), also with popups.on's list
 * {256}, and the stream session made ahead of the stream (rgb_mailbox.c). From the repository root:
 * cc -std=gnu99 -O2 -w -I cpl/src/cic -I cpl/src/common cpl/tests/first_picture_test.c cpl/src/cic/statbox.c -lpthread -ldl -lrt \
 *    -o /tmp/first_picture_test && /tmp/first_picture_test */
#include "rgb_mailbox.c"
#undef TAG
#include "l1_layer.c"
#include <assert.h>
#include <stdarg.h>

/* stand-ins */
void cp_log(int level, const char *tag, const char *fmt, ...) { (void)level; (void)tag; (void)fmt; }
int l1_quad_start(void) { return 0; }
void l1_quad_early(void) {}
void l1_quad_emergency(int sig) { (void)sig; }
int l1_quad_preparing(void) { return 0; }
void l1_quad_unmark(void) {}
int l1_quad_takes(unsigned h) { (void)h; return 0; }
gf_handle l1_quad_dst(int i, uint32_t *da) { (void)i; (void)da; return 0; }
static uint32_t regs[0x4000];           /* never applied: a flip after the take reports L1_FLIP_LATE */
static int may, shown_told, no_view, list[33], list_n, shows;
static int f_show(int *c, int n, int d) { (void)d; memcpy(list, c, n * sizeof *c); list_n = n; shows++; return 0; }
static int f_upd(gf_handle h, unsigned f) { (void)h; (void)f; return 0; }
static void f_bind(gf_handle v, gf_handle l) { (void)v; (void)l; }
static void f_vp(gf_handle l, int a, int b, int c, int d) { (void)l; }
static void f_l(gf_handle l) { (void)l; }
static void f_li(gf_handle l, int v) { (void)l; }
static void f_bl(gf_handle l, const void *a) { (void)l; }
static int f_op(int c, unsigned o, int d) { return 0; }
static int ask(int ev)
{
    if (ev == CPL_L1AUTO_SHOWN) shown_told++;
    return ev == CPL_L1AUTO_NO_VIEW ? no_view : may;
}
static int is(int n, int a, int b) { return list_n == n && list[0] == a && (n < 2 || list[1] == b); }

static void route(int keep)
{
    l1_test_reset();
    list_n = shows = shown_told = 0;
    L1S.real_show = f_show;
    L1S.mode_on = 1;
    L1S.nopic = 1;
    L1S.lmgr_conn = 1;
    L1S.regs = regs;
    L1S.layer = L1S.s[0].h = L1S.s[1].h = L1S.s[2].h = &list;
    l1_keep_list(keep);
    assert(l1_arm(ask) == 0);
}

static void watch(long long now)
{
    pthread_mutex_lock(&g_l1m);
    auto_watch_locked(now);
    pthread_mutex_unlock(&g_l1m);
}

static void first_picture(int keep)
{
    int cid = keep ? keep : CPL_L1_CID_NONE, hmi[2] = {256, 28}, n;
    route(keep);
    may = 0;
    assert(l1_flip(0, 0) == 0 && shows == 0);                     /* not allowed: nothing shown */
    may = 1;
    assert(l1_flip(1, 0) == 0);
    assert(is(1, cid, 0) && shown_told == 1 && l1_state() == L1ST_TAKEN);
    n = shows;
    l1_flip(2, 0);
    assert(shows == n);                                           /* once */
    l1_show_hook(hmi, 1, 0);                                      /* a list of HmiMain's: ours stays or comes back */
    assert(is(1, cid, 0) && l1_state() == L1ST_TAKEN);
    /* the plugin's job, late: ours is still up; its take */
    assert(l1_auto_end() == 2);
    assert(l1_take() == 0 && l1_state() == L1ST_TAKEN);

    route(keep);                                                  /* the user leaves before the job ran */
    may = 1; no_view = 1;
    l1_flip(0, 0);
    may = 0;
    watch(l1_now_ms());
    assert(is(1, 256, 0) && l1_state() == L1ST_GIVEN);
    may = 1;                                                      /* and comes back: ours again */
    L1S.again_hold = 0;
    watch(l1_now_ms()); watch(l1_now_ms());
    assert(is(1, cid, 0) && l1_state() == L1ST_TAKEN);
    l1_show_hook(hmi, 2, 0);                                      /* the camera's list passes, L1 is given back first */
    assert(is(2, 256, 28) && l1_state() == L1ST_BLOCKED);
    l1_handback("test");
    assert(l1_auto_end() == 1);
}

/* The picture hidden by the plugin (l1_handback, l1_auto_end), armed again, the user back: ours without a job. */
static void hidden_return(int keep)
{
    int cid = keep ? keep : CPL_L1_CID_NONE, hmi[2] = {256, 28}, n;
    route(keep);
    may = 1; no_view = 0;
    l1_flip(0, 0);
    assert(l1_auto_end() == 2 && l1_take() == 0);
    if (keep) l1_auto_end();
    l1_handback("hidden"); l1_auto_end();
    assert(l1_state() == L1ST_READY);
    l1_keep_list(keep);
    may = 0;
    assert(l1_arm(ask) == 0);
    n = shows; shown_told = 0;
    l1_flip(1, 0); L1S.auto_ms = 0; l1_timer();                   /* hidden: nothing, whatever still comes */
    assert(shows == n && l1_state() == L1ST_READY);
    l1_show_hook(hmi, 1, 0);                                      /* HmiMain's lists go through untouched */
    assert(is(1, 256, 0));
    n = shows;
    l1_flip(2, 0);                                                /* the only picture, before CarPlay's page is in front */
    may = 1;
    L1S.auto_ms = 0; l1_timer();
    assert(is(1, cid, 0) && shows == n + 1 && shown_told == 1 && l1_state() == L1ST_TAKEN);
    L1S.auto_ms = 0; l1_timer();
    assert(shows == n + 1 && shown_told == 1);
    may = 0; no_view = 1; L1S.auto_ms = 0; l1_timer();            /* left again before any job */
    assert(is(1, 256, 0) && l1_state() == L1ST_GIVEN);
    l1_handback("hidden"); assert(l1_auto_end() == 1);

    l1_keep_list(keep);                                           /* a camera view while hidden: not over it */
    may = 0; l1_arm(ask);
    l1_show_hook(hmi, 2, 0);
    may = 1; n = shows;
    L1S.auto_ms = 0; l1_timer();
    assert(shows == n && l1_state() == L1ST_BLOCKED);
    l1_show_hook(hmi, 1, 0);                                      /* over */
    L1S.last28_ms = -100000; L1S.auto_ms = 0; l1_timer();
    assert(is(1, cid, 0) && l1_state() == L1ST_TAKEN);
}

static void session(void)
{
    static uint32_t mb[4096];
    unsigned g0, g1, g2;
    uint32_t s, t, sei;
    unsigned char rec[128];
    g_mb = mb; g_bar.valid = 1;
    cpr_set_stream_on(1);
    cpr_session_ahead();                                          /* the route is configured before the stream opens */
    s = cpr_session(&g0);
    assert(s && mb[CPR_H_SESSION] == s && !mb[CPC_H_ENABLE]);
    cpr_session_ahead();
    assert(cpr_session(&g1) == s && g1 == g0);
    assert(cpr_session_begin() == s && cpr_session(&g1) == s && g1 == g0 && mb[CPC_H_ENABLE] == 1 && mb[CPC_H_SESSION] == s);
    assert(cpr_sei_record(rec, sizeof rec, &sei, &t) && sei == s);
    cpr_frame_sent(s, 1);
    assert(cpr_sent(NULL) == 1);
    cpr_session_ahead();                                          /* a stream is open: nothing */
    assert(cpr_session(&g1) == s && g1 == g0);
    t = cpr_session_begin();                                      /* a new stream while the route runs: a new session */
    assert(t != s && cpr_session(&g2) == t && g2 != g0);
    cpr_clock_disable();                                          /* that stream ends; the next route is ahead again */
    cpr_session_ahead();
    assert(cpr_session(&g1) != t && g1 != g2 && cpr_sent(NULL) == 0);
    s = cpr_session(NULL);
    assert(cpr_session_begin() == s);
    cpr_set_stream_on(0);
    cpr_session_ahead();
    assert(cpr_session_begin() == 0);
}

int main(void)
{
    g_l1api.src_vp = g_l1api.dst_vp = f_vp;
    g_l1api.enable = g_l1api.disable = f_l;
    g_l1api.brightness = g_l1api.contrast = g_l1api.saturation = g_l1api.hue = f_li;
    g_l1api.blending = f_bl;
    g_l1api.update = f_upd;
    g_l1api.vcap_bind = f_bind;
    g_l1api.vcap_update = f_upd;
    g_l1api.show = f_show;
    g_l1api.opacity = f_op;
    session();
    first_picture(0);
    first_picture(256);
    hidden_return(0);
    hidden_return(256);
    puts("first_picture_test: ok");
    return 0;
}
