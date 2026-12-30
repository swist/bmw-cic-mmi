/* volbar: the volume bar's picture. A process of its own, started by libcicplay inside HmiMain (volbar_hook.c), so HmiMain is
 * not touched by what goes wrong here. It sleeps until the hook wakes it; only while the bar is up (3 s after the last
 * change) does it look after its layer.
 *
 * The picture is on a hardware layer of its own, one that nobody uses, moved to the front while it is up. HmiMain's menu,
 * CarPlay, films and the camera are on other layers and are never written to. Under the camera and PDC the bar stays away. */
#include <fcntl.h>
#include <semaphore.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include "cpl_paths.h"
#include "volbar.h"
#include "look.h"

/* libgf.so.1 (no GF headers exist in the SDK; argument order as in lmgr_gf_api.h and libgf's bodies). */
int gf_dev_attach(void **, const char *, void *);
int gf_display_attach(void **, void *, int, void *);
int gf_layer_attach(void **, void *, int, unsigned);
void gf_layer_detach(void *);
int gf_layer_query_state(void *, void *);
void gf_layer_enable(void *);
void gf_layer_disable(void *);
void gf_layer_set_surfaces(void *, void **, int);
void gf_layer_set_src_viewport(void *, int, int, int, int);
void gf_layer_set_dst_viewport(void *, int, int, int, int);
void gf_layer_set_blending(void *, const void *);
void gf_layer_set_chroma(void *, const void *);
int gf_layer_update(void *, unsigned);
int gf_display_get_layer_order(void *, unsigned, unsigned *);
int gf_display_set_layer_order(void *, unsigned *, unsigned);
int gf_surface_create_layer(void **, void **, int, int, int, int, unsigned, void *, unsigned);
void gf_surface_free(void *);
int gf_context_create(void **);
void gf_context_free(void *);
int gf_context_set_surface(void *, void *);
unsigned gf_context_set_fgcolor(void *, unsigned);
int gf_draw_begin(void *);
void gf_draw_end(void *);
int gf_draw_rect(void *, int, int, int, int);
int gf_draw_flush(void *);

#define LAYERS 8
#define GF_TRIES 30                 /* one a second */
#define VIDEO 6                     /* camera, video and CarPlay */
#define BGRA 0x1420
#define PASSIVE 1                   /* layermanager owns the layers */
#define SHOW_MS 3000
#define TICK_MS 15                  /* while it is up: another level; the layer every LOOK_MS */
#define LOOK_MS 50

static u32 now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (u32)t.tv_sec * 1000u + (u32)t.tv_nsec / 1000000u;
}

static struct volbar_shared *S;

/* One line to plugin.log, as the plugin's own (cpl_hmi.cpp, clog): only while logging is on. */
static void line(const char *text)
{
    char b[120];
    int n, f;
    if (access(CPL_LOGS_ON, F_OK) != 0 || (f = open(CPL_LOGDIR "/plugin.log", O_WRONLY | O_CREAT | O_APPEND, 0644)) < 0)
        return;
    n = snprintf(b, sizeof b, "%u volume bar: %s\n", now_ms(), text);
    (void)!write(f, b, n < (int)sizeof b ? n : (int)sizeof b - 1);
    close(f);
}
static void say(const char *what, int v)
{
    char b[80];
    snprintf(b, sizeof b, "%s=%d", what, v);
    line(b);
}

/* The scales' ends and where the prompts' volume starts, for the next start. Here, because HmiMain's HMI thread writes no files. */
static void save_ends(void)
{
    static const char *const source[VOLBAR_KINDS][2] = {{"music", "other"}, {"voice", "0x31"}, {"navigation", "0x58"}};
    char b[512];
    int n = snprintf(b, sizeof b, "{\"sources\": [\n"), k, f, ok;
    for (k = 0; k < VOLBAR_KINDS; ++k)
        n += snprintf(b + n, sizeof b - n, "  {\"source\": \"%s\", \"channel\": \"%s\", \"max\": %d, \"min\": %d%s", source[k][0],
                      source[k][1], S->ends[k][1], S->ends[k][0], k == VOLBAR_NAV ? "" : "},\n");
    n += snprintf(b + n, sizeof b - n, ", \"start\": %d}\n", S->start);
    n += snprintf(b + n, sizeof b - n, "]}\n");
    if ((f = open(CPL_VOLBAR_JSON ".new", O_WRONLY | O_CREAT | O_TRUNC, 0644)) < 0) return;
    ok = write(f, b, n) == n && fsync(f) == 0;
    close(f);
    if (!ok || rename(CPL_VOLBAR_JSON ".new", CPL_VOLBAR_JSON) != 0) unlink(CPL_VOLBAR_JSON ".new");
    snprintf(b, sizeof b, "scales (min-max): music %d-%d, voice %d-%d, navigation %d-%d from %d%%, first call from %d", S->ends[0][0],
             S->ends[0][1], S->ends[1][0], S->ends[1][1], S->ends[2][0], S->ends[2][1], S->start, S->call);
    line(b);
}

/* ---------------- our layer ---------------- */
struct state { int on, src[4], dst[4]; };
static void *disp, *peek[LAYERS], *own, *surf, *ctx;
static struct state was;
static int nl, mine = -1, home = -1, shown, bar_y, no_key;
static u32 drawn[BAR_H][BAR_W];                /* what the surface holds */
static const u8 opaque[40] __attribute__((aligned(4))) = {[16] = 0xff};
static const u32 key_off[4] = {0}, key_on[4] = {1, CLEAR};
static int SX = 1280, SY = 480;

static int look_at(int n, struct state *s)
{
    static u32 q[128];
    int i;
    for (i = 0; i < 128; ++i) q[i] = 0;
    if (gf_layer_query_state(peek[n], q) != 0) return -1;
    s->on = q[0] != 0;
    for (i = 0; i < 4; ++i) { s->src[i] = (int)q[4 + i]; s->dst[i] = (int)q[8 + i]; }
    return 0;
}
static int bar_x(void) { return (SX - BAR_W) / 2; }
static int is_ours(const struct state *s)
{
    return s->dst[0] == bar_x() && s->dst[2] == bar_x() + BAR_W - 1 && s->dst[3] - s->dst[1] < BAR_H;
}

static int order(unsigned *o)
{
    int i; unsigned seen = 0;
    if (gf_display_get_layer_order(disp, (unsigned)nl, o) != 0) return -1;
    for (i = 0; i < nl; ++i) { if (o[i] >= (unsigned)nl) return -1; seen |= 1u << o[i]; }
    return seen == (1u << nl) - 1 ? 0 : -1;
}
static int move_to(int to)                     /* our layer to that place, the last one is the front */
{
    unsigned o[LAYERS + 1];
    int i, at = -1;
    if (order(o) != 0) return -1;
    for (i = 0; i < nl; ++i) if (o[i] == (unsigned)mine) at = i;
    if (at < 0) return -1;
    if (at == to) return 0;
    if (home < 0) home = at;
    for (; at < to; ++at) o[at] = o[at + 1];
    for (; at > to; --at) o[at] = o[at - 1];
    o[to] = (unsigned)mine;
    return gf_display_set_layer_order(disp, o, 0) == 0 ? 1 : -1;
}

static void let_go(void)                       /* our things only; the layer is off or somebody else's */
{
    if (mine >= 0 && home >= 0) move_to(home); /* the order as it was, whoever has the layer now */
    if (ctx) gf_context_free(ctx);
    if (surf) gf_surface_free(surf);
    if (own) gf_layer_detach(own);
    ctx = surf = own = 0;
    mine = home = -1;
}

static int claim(void)                         /* a layer nobody uses */
{
    static const int pick[] = {7, 5, 4, 3, 1};
    u32 i;
    int n, a, b, c, x, y;
    struct state s;
    for (i = 0; i < sizeof pick / sizeof pick[0]; ++i) {
        n = pick[i];
        if (n >= nl || look_at(n, &s) != 0 || s.on) continue;
        a = gf_layer_attach(&own, disp, n, PASSIVE);
        if (a) { own = 0; continue; }
        a = gf_surface_create_layer(&surf, &own, 1, 0, BAR_W, BAR_H, BGRA, 0, 1);
        if (a) surf = 0;
        b = a ? -1 : gf_context_create(&ctx);
        if (b) ctx = 0;
        c = b ? -1 : gf_context_set_surface(ctx, surf);
        if (c) { say("layer cannot be drawn on, rc", a ? a : b ? b : c); let_go(); continue; }
        mine = n;
        was = s;
        for (y = 0; y < BAR_H; ++y) for (x = 0; x < BAR_W; ++x) drawn[y][x] = 1; /* unknown: draw all of it */
        say("uses layer", n);
        return 0;
    }
    say("no free layer", nl);
    return -1;
}

static void draw(void)                         /* only what is different from the last time, in runs of one colour */
{
    int x, y, from; u32 n = 0;
    if (gf_draw_begin(ctx) != 0) return;
    for (y = 0; y < BAR_H; ++y)
        for (x = 0; x < BAR_W; ) {
            u32 c = pic[y][x];
            if (drawn[y][x] == c) { ++x; continue; }
            for (from = x; x < BAR_W && pic[y][x] == c && drawn[y][x] != c; ++x) drawn[y][x] = c;
            gf_context_set_fgcolor(ctx, c);
            gf_draw_rect(ctx, from, y, x - 1, y);
            if (++n % 200 == 0) gf_draw_flush(ctx);
        }
    gf_draw_flush(ctx);
    gf_draw_end(ctx);
}

static int place(enum look k)
{
    int rc, h = look_h(k);
    bar_y = k == LOOK_IDRIVE ? SY - 24 - h : 18;
    gf_layer_set_surfaces(own, &surf, 1);
    gf_layer_set_src_viewport(own, 0, 0, BAR_W - 1, h - 1);
    gf_layer_set_dst_viewport(own, bar_x(), bar_y, bar_x() + BAR_W - 1, bar_y + h - 1);
    gf_layer_set_blending(own, opaque);
    gf_layer_set_chroma(own, no_key ? key_off : key_on);
    gf_layer_enable(own);
    rc = gf_layer_update(own, 0);
    if (rc && !no_key) { no_key = 1; return place(k); } /* no clear corners then */
    return rc;
}

static void hide(void)
{
    struct state s;
    int rc;
    if (!shown) return;
    shown = 0;
    if (look_at(mine, &s) == 0 && s.on && !is_ours(&s)) { let_go(); return; } /* somebody else's by now: stays on */
    gf_layer_disable(own);
    gf_layer_set_chroma(own, key_off);
    gf_layer_set_src_viewport(own, was.src[0], was.src[1], was.src[2], was.src[3]);
    gf_layer_set_dst_viewport(own, was.dst[0], was.dst[1], was.dst[2], was.dst[3]);
    rc = gf_layer_update(own, 0);
    if (home >= 0) move_to(home);
    home = -1;
    if (rc) say("layer not switched off, rc", rc);
}

/* The application HmiMain has in front, -1 if not known. Only asked while the bar is up or about to be. */
static int application(void)
{
    static int fd = -1;
    static u32 o[VOLBAR_APP / 4 + 1];
    char b[40];
    u32 at = S->app_at;
    if (!at) return -1;
    if (fd < 0) {
        snprintf(b, sizeof b, "/proc/%u/as", S->pid);
        if ((fd = open(b, O_RDONLY)) < 0) return -1;
    }
    if (lseek(fd, (off_t)at, SEEK_SET) != (off_t)at || read(fd, o, sizeof o) != (int)sizeof o || o[0] != S->app_vptr) return -1;
    return (int)o[VOLBAR_APP / 4];
}

/* What is on screen: the menus or a film, CarPlay, or a camera or PDC (-1: the bar stays away). Camera, film and CarPlay
 * share a layer and PDC may have no picture, so only the application tells: 11 parking, PDC, rear and top view, 12 side view,
 * 13 night vision. Not known (-1): stays away too. */
static int screen(void)
{
    struct state s;
    int app = application();
    if (app < 0 || (app >= 11 && app <= 13)) return -1;
    if (!peek[VIDEO] || look_at(VIDEO, &s) != 0 || !s.on) return LOOK_IDRIVE;
    if (access(CPL_ROUTE_LOCK, F_OK) == 0 && s.dst[0] == 0 && s.dst[1] == 0 && s.dst[2] >= SX - 2 && s.dst[3] >= SY - 2)
        return S->dark ? LOOK_DARK : LOOK_LIGHT;
    return LOOK_IDRIVE;
}

static int now_look = -2;
static void show(void)                         /* S->level */
{
    struct state s;
    int k = screen(), rc, was_look = now_look;
    now_look = k;
    if (k < 0) { hide(); return; }
    if (mine >= 0 && look_at(mine, &s) == 0 && s.on && !is_ours(&s)) {
        say("layer taken by somebody else", mine);
        shown = 0; let_go();
    }
    if (mine < 0 && claim() != 0) return;
    look_paint((enum look)k, S->level, S->top, S->icon);
    draw();
    if (shown && k == was_look) return;        /* only another level: the layer shows what is drawn, look_after() the rest */
    rc = place((enum look)k);
    if (rc) { say("layer not shown, rc", rc); gf_layer_disable(own); gf_layer_update(own, 0); shown = 0; let_go(); return; }
    move_to(nl - 1);
    shown = 1;
}

static void look_after(void)                   /* while it is up */
{
    struct state s;
    if (screen() != now_look) { show(); return; }
    if (look_at(mine, &s) != 0) return;
    if (!s.on || !is_ours(&s)) {
        now_look = -2;                         /* switched off or changed by somebody: all of it anew */
        show();
        return;
    }
    move_to(nl - 1);
}

static int graphics(void)                      /* 0: ready; -1: not yet; 1: never */
{
    static u32 info[128];
    static void *dev;
    unsigned o[LAYERS + 1];
    if (!dev && gf_dev_attach(&dev, 0, info) != 0) { dev = 0; return -1; }
    memset(info, 0, sizeof info);
    if (!disp) {
        if (gf_display_attach(&disp, dev, 0, info) != 0) { disp = 0; return -1; }
        SX = (int)(info[2] & 0xffff); SY = (int)(info[2] >> 16);
    }
    if (SX < 640 || SX > 1280 || SY < 200 || SY > 1024) return 1;
    while (nl < LAYERS && gf_layer_attach(&peek[nl], disp, nl, PASSIVE) == 0) ++nl;
    return nl < LAYERS || order(o) != 0 ? -1 : 0;
}

int main(void)
{
    int there = access(CPL_VOLBAR_JSON, F_OK) == 0;     /* the file is made at the first start */
    u32 done = 0, until = 0, looked = 0, saved = 0;
    int i, rc, fd;
    for (i = 3; i < 200; ++i) close(i);        /* HmiMain's */
    fd = shm_open(VOLBAR_SHM, O_RDWR, 0);
    S = fd < 0 ? MAP_FAILED : mmap(NULL, sizeof *S, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (S == MAP_FAILED || S->magic != VOLBAR_MAGIC) return 1;
    close(fd);
    for (i = 0; (rc = graphics()) < 0 && i < GF_TRIES && !S->quit; ++i) sleep(1); /* early in the CIC's start */
    if (rc) { say("no graphics, layers", nl); return 2; }

    while (!S->quit) {
        if (!shown && S->shows == done) {
            if (S->learned != saved || !there) { there = 1; saved = S->learned; save_ends(); }
            sem_wait(&S->sem);                 /* asleep here nearly all of the time */
            continue;
        }
        if (S->shows != done) {
            done = S->shows;
            show();
            looked = now_ms();
            until = looked + SHOW_MS;
        }
        if (shown && (int)(now_ms() - until) >= 0) hide();
        if (shown) usleep(TICK_MS * 1000);
        if (shown && S->shows == done && now_ms() - looked >= LOOK_MS) { looked = now_ms(); look_after(); }
    }
    hide();
    let_go();
    if (S->learned != saved) save_ends();
    return 0;
}
