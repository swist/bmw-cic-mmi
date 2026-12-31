/* statbox: the statistics box over CarPlay. A process of its own, started by libcicplay inside HmiMain (statbox.c there) when
 * OPTION is held, and only there until it is held again, so HmiMain is not touched by what goes wrong here.
 *
 * As the volume bar (src/volbar/volbar.c): a hardware layer of its own that nobody uses, in front of CarPlay's, which is never
 * written to. The volume bar takes the first free one of 7, 5, 4, 3, 1, and keeps it: here 7 comes last. */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include "cpl_paths.h"
#include "statbox.h"
#include "look.h"

/* libgf.so.1 (no GF headers exist in the SDK; as in volbar.c). */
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
#define VIDEO 6                     /* camera, video and CarPlay */
#define BGRA 0x1420
#define PASSIVE 1                   /* layermanager owns the layers */
#define TICK_MS 50
#define UPDATE_MS 1000
#define EDGE 8                      /* from CarPlay's top right corner */

struct state { int on, src[4], dst[4]; };
static struct statbox_shared *S;
static void *disp, *peek[LAYERS], *own, *surf, *ctx;
static struct state was;
static int nl, mine = -1, home = -1, shown, at_x, at_y;
static unsigned drawn[BOX_H][BOX_W];           /* what the surface holds */
static const unsigned char opaque[40] __attribute__((aligned(4))) = {[16] = 0xff};
static const unsigned key_off[4] = {0};

static unsigned now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned)t.tv_sec * 1000u + (unsigned)t.tv_nsec / 1000000u;
}

/* One line to plugin.log, as the plugin's own: only while logging is on. */
static void say(const char *what, int v)
{
    char b[120];
    int n, f;
    if (access(CPL_LOGS_ON, F_OK) != 0 || (f = open(CPL_LOGDIR "/plugin.log", O_WRONLY | O_CREAT | O_APPEND, 0644)) < 0)
        return;
    n = snprintf(b, sizeof b, "%u statistics box: %s=%d\n", now_ms(), what, v);
    (void)!write(f, b, n < (int)sizeof b ? n : (int)sizeof b - 1);
    close(f);
}

static int look_at(int n, struct state *s)
{
    static unsigned q[128];
    int i;
    memset(q, 0, sizeof q);
    if (gf_layer_query_state(peek[n], q) != 0)
        return -1;
    s->on = q[0] != 0;
    for (i = 0; i < 4; ++i) {
        s->src[i] = (int)q[4 + i];
        s->dst[i] = (int)q[8 + i];
    }
    return 0;
}

static int is_ours(const struct state *s)
{
    return s->dst[0] == at_x && s->dst[1] == at_y && s->dst[2] == at_x + BOX_W - 1 && s->dst[3] == at_y + BOX_H - 1;
}

static int order(unsigned *o)
{
    int i;
    unsigned seen = 0;
    if (gf_display_get_layer_order(disp, (unsigned)nl, o) != 0)
        return -1;
    for (i = 0; i < nl; ++i) {
        if (o[i] >= (unsigned)nl)
            return -1;
        seen |= 1u << o[i];
    }
    return seen == (1u << nl) - 1 ? 0 : -1;
}

static int place_of(const unsigned *o, int layer)
{
    int i;
    for (i = 0; i < nl && o[i] != (unsigned)layer; ++i) {}
    return i;
}

static void move_to(int to)                    /* our layer to that place, the last one is the front */
{
    unsigned o[LAYERS + 1];
    int at;
    if (order(o) != 0 || (at = place_of(o, mine)) == nl || at == to)
        return;
    if (home < 0)
        home = at;
    for (; at < to; ++at)
        o[at] = o[at + 1];
    for (; at > to; --at)
        o[at] = o[at - 1];
    o[to] = (unsigned)mine;
    gf_display_set_layer_order(disp, o, 0);
}

/* Only in front of CarPlay's: the volume bar puts itself in front of all while it is up, and the two must not take turns. */
static void to_front(void)
{
    unsigned o[LAYERS + 1];
    if (order(o) == 0 && place_of(o, mine) < place_of(o, VIDEO))
        move_to(nl - 1);
}

static void let_go(void)                       /* our things only; the layer is off or somebody else's */
{
    if (mine >= 0 && home >= 0)
        move_to(home);
    if (ctx)
        gf_context_free(ctx);
    if (surf)
        gf_surface_free(surf);
    if (own)
        gf_layer_detach(own);
    ctx = surf = own = 0;
    mine = home = -1;
}

static int claim(void)                         /* a layer nobody uses */
{
    static const int pick[] = {5, 4, 3, 1, 7};
    unsigned i;
    int n, rc;
    struct state s;
    for (i = 0; i < sizeof pick / sizeof pick[0]; ++i) {
        n = pick[i];
        if (n >= nl || look_at(n, &s) != 0 || s.on)
            continue;
        if (gf_layer_attach(&own, disp, n, PASSIVE) != 0) {
            own = 0;
            continue;
        }
        if ((rc = gf_surface_create_layer(&surf, &own, 1, 0, BOX_W, BOX_H, BGRA, 0, 1)) != 0)
            surf = 0;
        else if ((rc = gf_context_create(&ctx)) != 0)
            ctx = 0;
        else
            rc = gf_context_set_surface(ctx, surf);
        if (rc) {
            say("layer cannot be drawn on", n);
            let_go();
            continue;
        }
        mine = n;
        was = s;
        memset(drawn, 0, sizeof drawn);        /* no colour of ours: draw all of it */
        say("uses layer", n);
        return 0;
    }
    return -1;
}

static void draw(void)                         /* only what is different from the last time, in runs of one colour */
{
    int x, y, from;
    unsigned n = 0;
    if (gf_draw_begin(ctx) != 0)
        return;
    for (y = 0; y < BOX_H; ++y)
        for (x = 0; x < BOX_W;) {
            unsigned c = pic[y][x];
            if (drawn[y][x] == c) {
                ++x;
                continue;
            }
            for (from = x; x < BOX_W && pic[y][x] == c && drawn[y][x] != c; ++x)
                drawn[y][x] = c;
            gf_context_set_fgcolor(ctx, c);
            gf_draw_rect(ctx, from, y, x - 1, y);
            if (++n % 200 == 0)
                gf_draw_flush(ctx);
        }
    gf_draw_flush(ctx);
    gf_draw_end(ctx);
}

static void hide(void)
{
    struct state s;
    int rc;
    if (!shown)
        return;
    shown = 0;
    if (look_at(mine, &s) == 0 && s.on && !is_ours(&s)) {      /* somebody else's by now: stays on */
        let_go();
        return;
    }
    gf_layer_disable(own);
    gf_layer_set_src_viewport(own, was.src[0], was.src[1], was.src[2], was.src[3]);
    gf_layer_set_dst_viewport(own, was.dst[0], was.dst[1], was.dst[2], was.dst[3]);
    rc = gf_layer_update(own, 0);
    if (home >= 0)
        move_to(home);
    home = -1;
    if (rc)
        say("layer not switched off, rc", rc);
}

/* 1 if CarPlay's picture is on screen; the box's place in it. */
static int find_place(int *x, int *y)
{
    struct state s;
    if (!S->visible || now_ms() - S->visible_ms > STATBOX_FRESH_MS)
        return 0;
    if (look_at(VIDEO, &s) != 0 || !s.on || s.dst[2] - s.dst[0] < BOX_W + 2 * EDGE || s.dst[3] - s.dst[1] < BOX_H + 2 * EDGE)
        return 0;
    *x = s.dst[2] - EDGE - BOX_W + 1;
    *y = s.dst[1] + EDGE;
    return 1;
}

static int show(int x, int y)
{
    static int told;
    int rc;
    if (mine < 0 && claim() != 0) {
        if (!told++)
            say("no free layer", nl);
        return -1;
    }
    draw();
    at_x = x;
    at_y = y;
    gf_layer_set_surfaces(own, &surf, 1);
    gf_layer_set_src_viewport(own, 0, 0, BOX_W - 1, BOX_H - 1);
    gf_layer_set_dst_viewport(own, x, y, x + BOX_W - 1, y + BOX_H - 1);
    gf_layer_set_blending(own, opaque);
    gf_layer_set_chroma(own, key_off);
    gf_layer_enable(own);
    rc = gf_layer_update(own, 0);
    if (rc) {
        if (!told++)
            say("layer not shown, rc", rc);
        gf_layer_disable(own);
        gf_layer_update(own, 0);
        let_go();
        return -1;
    }
    shown = 1;
    move_to(nl - 1);
    return 0;
}

static int graphics(void)                      /* 0: ready */
{
    static unsigned info[128];
    void *dev;
    unsigned o[LAYERS + 1];
    if (gf_dev_attach(&dev, 0, info) != 0)
        return -1;
    memset(info, 0, sizeof info);
    if (gf_display_attach(&disp, dev, 0, info) != 0)
        return -2;
    while (nl < LAYERS && gf_layer_attach(&peek[nl], disp, nl, PASSIVE) == 0)
        ++nl;
    return nl < LAYERS || order(o) != 0 ? -3 : 0;
}

static int hmimain_gone(void) { return kill((pid_t)S->pid, 0) != 0 && errno == ESRCH; }

int main(void)
{
    struct stat_now last, now;
    int i, rc, fd, x = 0, y = 0, on = 0;
    unsigned tried = 0;
    for (i = 3; i < 200; ++i)
        close(i);                              /* HmiMain's */
    fd = shm_open(STATBOX_SHM, O_RDWR, 0);
    S = fd < 0 ? MAP_FAILED : mmap(NULL, sizeof *S, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (S == MAP_FAILED || S->magic != STATBOX_MAGIC)
        return 1;
    close(fd);
    if ((rc = graphics()) != 0) {
        say("no graphics", rc);
        return 2;
    }
    last = stat_take(S, now_ms());
    while (!S->quit && !hmimain_gone()) {
        int was_on = on;
        struct state s;
        on = find_place(&x, &y);
        now = stat_take(S, now_ms());
        if (!on) {
            hide();
        } else if (!was_on) {                  /* from here on; the time CarPlay was away does not count */
            last = now;
            look_paint(NULL);
        } else if (now.at_ms - last.at_ms >= UPDATE_MS) {
            struct stat_sum sum = stat_between(S, last, now);
            last = now;
            look_paint(&sum);
            if (shown)
                draw();
        }
        if (on && shown) {
            if (look_at(mine, &s) != 0) {
                /* not known: looked at again at the next tick */
            } else if (s.on && !is_ours(&s)) {
                say("layer taken by somebody else", mine);
                shown = 0;
                let_go();
            } else if (!s.on || x != at_x || y != at_y) {
                shown = 0;                     /* switched off by somebody, or CarPlay has another place */
            } else {
                to_front();
            }
        }
        if (on && !shown && (!was_on || now.at_ms - tried >= 200)) {
            tried = now.at_ms;
            show(x, y);
        }
        usleep(TICK_MS * 1000);
    }
    hide();
    let_go();
    return 0;
}
