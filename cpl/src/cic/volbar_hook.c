/* The volume bar's part inside HmiMain (libcicplay): is told of the volume and of mute by HmiMain itself, and wakes the
 * bar's process (src/volbar/volbar.c), which draws. Nothing is polled.
 *
 * HmiMain has one object per value (CPxyAudioMaster::CVolumeActual and others). A value comes in through entry 8 of the
 * object's vtable. That entry is replaced by hook(), which calls HmiMain's own function first.
 *
 * No addresses of a build in here: the classes are found by name, and an entry is only replaced when the class has the same
 * base as CPxyVehicle::CDippedBeam (entries 5 and 15 are the base's own). That one is only read: "Dark mode" needs its
 * entry 8, and CDayNight_ChangeOver's, as HmiMain made them.
 *
 * HmiMain does not ask the car for the volume (seen on a CIC: no message until asked, then each step within a few ms). So
 * its object is looked for once and asked to report changes (entry 15, HmiMain's own function), on the HMI thread: hook()
 * does it when some value comes in, the car's speed for one. It asks again when the values were silent for a while or the
 * proxy was not connected, as after the car slept.
 *
 * A navigation prompt has a volume of its own, but the car tells it nowhere: asked during a prompt, CVolumeActual is the
 * music's. The knob's clicks are told, and the steering wheel's buttons: one message for each step, also while one is held
 * (a B1107-501-1123S car's logs). So the prompts' volume is counted. It is right once it has been turned as far as it goes:
 * the count stops at the ends as the volume does. */
#include <devctl.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <process.h>
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/procfs.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "cpl_paths.h"
#include "volbar.h"

#define E_ADD 5
#define E_IN 8
#define E_NOTIFY 15
#define AT_PROXY 20                 /* in the object: the proxy it was added to */
#define AT_FN 28
#define AT_VALID 100
#define PROXY_LINK 52
#define PROXY_STATE 88              /* 0 = not connected; connected is 2 on B1107-501-1123S, 1 on B1003-500-0947B */
#define TABLE_COUNT 116             /* the connection table's object: how many, and where (8 bytes each, id first) */
#define TABLE_ENTRIES 132
#define MUTE_ID 0x08                /* listed next to the source while muted */
#define VOICE_ID 0x31               /* listed during Siri and a CarPlay call: the car has another volume for them */
#define NAV_ID 0x58                 /* listed during CarPlay's navigation prompts */
#define OP_STATUS 12                /* MOST: the value */
#define LOW_MAX 15                  /* only up to here a value can be the low end, */
#define STEP_MAX 3                  /* the knob's: a larger step can be another source's volume, listed late */
#define TWICE_MS 3000               /* an end is learned from two repeats this close */
#define CLICKS_MAX 40               /* in one message of the knob; 6 is the most seen */
#define ONE_GONE_MS 60000           /* the object that counts was silent for so long: another one may */
#define SILENT_MS 5000              /* no value for so long: the car may have slept, ask again */
#define ASK_GAP_MS 3000
#define EARLY_GAP_MS 1000           /* until it was asked once: the proxy may not be connected yet */
#define NO_ANSWER_MS 8000           /* asked, and never a value: again (it comes within some ms) */
#define ANSWER_MS 2000
#define WATCH_MS 15000              /* HmiMain still alive so long after it was asked: that was fine */

typedef int (*in_fn)(void *, void *);
typedef int (*notify_fn)(void *);

/* The volume, the audio connections, the knob, the steering wheel, and values that come in all the time: those lend the HMI thread. */
enum { K_VOLUME, K_TABLE, K_KNOB, K_WHEEL, K_KINDS, K_ALL = K_KINDS + 4 };
static const char *const k_class[K_ALL] = {
    "_ZTVN15CPxyAudioMaster13CVolumeActualE", "_ZTVN20CPxyConnectionMaster27CHighSyncConnectionTableExtE",
    "_ZTVN17CPxyCECenterStack20CAudioVolumeButtonCSE", "_ZTVN22CPxyControlElementsMFL18CAudioVolumeButtonE",
    "_ZTVN11CPxyVehicle9CCarSpeedE", "_ZTVN11CPxyVehicle10CCarSpeed2E",
    "_ZTVN11CPxyVehicle13CEngineStatusE", "_ZTVN11CPxyVehicle8CMileageE"};
static struct { uintptr_t vptr, *slot; in_fn orig; volatile uintptr_t object; } H[K_ALL];

static struct volbar_shared *S;
static int (*g_log)(const char *);
static pthread_mutex_t g_state = PTHREAD_MUTEX_INITIALIZER;     /* g_on, g_thread, the vtables' entries */
static int g_on, g_thread;
static pthread_mutex_t g_in = PTHREAD_MUTEX_INITIALIZER;        /* the values below; held for a few instructions */
static volatile int g_may_ask, g_asked, g_seen;

static unsigned now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned)t.tv_sec * 1000u + (unsigned)t.tv_nsec / 1000000u;
}

/* ---------------- HMI thread: no files, no waiting for anybody ---------------- */
static int readable(uintptr_t a) { return a >= 0x07000000u && a < 0x70000000u && !(a & 3); }
static uintptr_t word(uintptr_t a) { return *(volatile uintptr_t *)a; }

/* The scales until their ends in this car are learned: music, voice. As in the two cars seen. */
static const int k_low[VOLBAR_NAV] = {0, 9}, k_top[VOLBAR_NAV] = {60, 48};
#define START 54                    /* percent: a call began at 30 of 9..48 */
static int may_be_top(int kind, int v) { return v * 3 >= k_top[kind] * 2; }

static int g_nav;                   /* a prompt plays */
static int g_kind = VOLBAR_MUSIC, g_other;     /* g_other: the source has changed, so the next value starts a new round */
static int icon_now(void)
{
    return g_kind == VOLBAR_VOICE ? VOLBAR_PHONE : VOLBAR_SPEAKER;
}
static void show_as(int level, int kind, int icon)
{
    S->level = level;
    S->top = S->ends[kind][1];
    S->icon = icon;
    S->dark = cpl_hmi_dark();
    ++S->shows;
    sem_post(&S->sem);
}

static void show(int level) { show_as(level, g_kind, icon_now()); }

/* Turned on at an end of the scale, the car sends the same value again, to each of HmiMain's objects (seen in a drive's log:
 * more than one round there, one round everywhere else). So an object that gets the value a second time means the knob,
 * unless we have just asked. */
static unsigned g_ask_ms;
static int turned_on(uintptr_t self, int changed)
{
    static uintptr_t had[8];
    static unsigned n;
    unsigned i;
    if (changed)
        n = 0;
    for (i = 0; i < n && had[i] != self; ++i) {}
    if (i == n) {
        if (n < sizeof had / sizeof had[0])
            had[n++] = self;
        return 0;
    }
    had[0] = self;
    n = 1;                          /* a new round */
    return !(g_asked && now_ms() - g_ask_ms < ANSWER_MS);
}

static int g_volume = -1, g_muted = -1;        /* -1 not known yet: the first is what it was, not a change */
static int g_nav_turned;            /* the prompts' volume was turned since HmiMain's start: no longer where it starts */
/* The prompts' ends and where they start are told by nobody: voice's are taken for them. */
static void nav_as_voice(struct volbar_shared *s)
{
    int *e = (int *)s->ends[VOLBAR_NAV], all;
    e[0] = s->ends[VOLBAR_VOICE][0];
    e[1] = s->ends[VOLBAR_VOICE][1];
    all = e[1] - e[0];
    if (s->call)
        s->start = ((s->call - e[0]) * 100 + all / 2) / all;
    if (!g_nav_turned)
        s->nav = e[0] + (s->start * all + 50) / 100;
    s->nav = s->nav < e[0] ? e[0] : s->nav > e[1] ? e[1] : s->nav;
}

static void learn(int end, int v)
{
    if (S->ends[g_kind][end] == v)
        return;
    S->ends[g_kind][end] = v;
    nav_as_voice(S);
    ++S->learned;
}

/* The car starts with a volume of its own for calls and tells it only once it is turned: then the steps so far are taken off.
 * Only the first time: later calls begin where the last one was left. */
static int g_steps;                 /* in this call, up less down */
static void call_began(int v)
{
    static int done;
    if (done || g_kind != VOLBAR_VOICE || !g_steps)
        return;
    done = 1;
    v -= g_steps;
    if (v <= S->ends[VOLBAR_VOICE][0] || v >= S->ends[VOLBAR_VOICE][1])
        return;
    S->call = v;
    nav_as_voice(S);
    ++S->learned;
}

static void volume_in(uintptr_t self, int v)
{
    static int last = -1;
    static unsigned last_ms;
    int was = g_volume, again = turned_on(self, v != was || g_other) && !g_nav, step = !g_other && was >= 0 && abs(v - was) <= STEP_MAX;
    if (g_other)
        last = -1;
    g_other = 0;
    g_volume = v;
    call_began(v);
    if (again && v != S->ends[g_kind][0] && v != S->ends[g_kind][1]) {
        unsigned t = now_ms();      /* not an end we know: one, if it comes twice more in a row. Once can be the car alone */
        int end = v <= LOW_MAX ? 0 : 1, twice = v == last && t - last_ms < TWICE_MS;
        last = v;
        last_ms = t;
        again = twice && (v <= LOW_MAX || may_be_top(g_kind, v));
        if (again)
            learn(end, v);
    } else if (v != was)
        last = -1;
    if (step && v < S->ends[g_kind][0])        /* beyond an end: that was none */
        learn(0, v);
    if (step && v > S->ends[g_kind][1])
        learn(1, v);
    if (was >= 0 && (v != was || again))
        show(v == was && g_muted == 1 && g_kind == VOLBAR_MUSIC ? 0 : v);
}

/* A message of the knob or the wheel: down (1), up (2) or neither (0), and the steps. Each of HmiMain's objects gets it: one
 * of them counts. */
static void knob_in(int k, uintptr_t self, int way, int clicks)
{
    static struct { uintptr_t one; unsigned ms; } from[2];
    unsigned t = now_ms();
    int v;
    k = k == K_WHEEL;
    if (self != from[k].one && from[k].one && t - from[k].ms < ONE_GONE_MS)
        return;
    from[k].one = self;
    from[k].ms = t;
    if ((way != 1 && way != 2) || clicks < 1 || clicks > CLICKS_MAX)
        return;
    v = way == 1 ? -clicks : clicks;
    g_steps += v;
    if (!g_nav)
        return;
    S->nav += v;
    g_nav_turned = 1;
    nav_as_voice(S);
    show_as(S->nav, VOLBAR_NAV, VOLBAR_ARROW);
}

static void table_in(uintptr_t self)
{
    uintptr_t a = word(self + TABLE_ENTRIES);
    int n = *(volatile unsigned char *)(self + TABLE_COUNT), i, muted = 0, nav = 0, kind = VOLBAR_MUSIC, was = g_muted, same;
    if (!word(self + AT_VALID) || !readable(a))
        return;
    for (i = 0; i < n; ++i) {
        int id = *(volatile unsigned short *)(a + 8 * i);
        muted |= id == MUTE_ID;
        nav |= id == NAV_ID;
        if (id == VOICE_ID)
            kind = VOLBAR_VOICE;
    }
    nav = nav && kind != VOLBAR_VOICE;
    same = g_kind == kind && g_nav == nav;
    g_nav = nav;
    if (g_kind != kind) {
        g_kind = kind;
        g_other = 1;
        g_steps = 0;
    }
    g_muted = muted;
    /* Mute is listed during a call and a prompt too, but they are heard all the same: no crossed loudspeaker then. */
    if (was >= 0 && muted != was && g_volume >= 0 && kind == VOLBAR_MUSIC && !nav && same)
        show(muted ? 0 : g_volume);
}

/* The proxy of the volume, the knob or the wheel: its state, 0 if it is not connected; -1: the object is not what it was. */
static int proxy_state(int k)
{
    uintptr_t o = H[k].object, p;
    if (!o || word(o) != H[k].vptr || !readable(p = word(o + AT_PROXY)))
        return -1;
    return word(p + PROXY_LINK) ? (int)(word(p + PROXY_STATE) & 0xff) : 0;
}

static void ask(int k) { ((notify_fn)((uintptr_t *)(H[k].vptr - 8))[E_NOTIFY])((void *)H[k].object); }

static void ask_if_due(void)
{
    static unsigned last_call, last_ask;
    static int want, asked_in;      /* asked_in: the state it was asked in. HmiMain's function may refuse in 1: again in 2 */
    unsigned t = now_ms();
    int c = proxy_state(K_VOLUME), go = 0;
    pthread_mutex_lock(&g_in);
    if (!g_asked || c <= 0 || c != asked_in || t - last_call > SILENT_MS || (!g_seen && t - last_ask > NO_ANSWER_MS))
        want = 1;
    last_call = t;
    if (want && t - last_ask >= (g_asked ? ASK_GAP_MS : EARLY_GAP_MS)) {
        last_ask = t;
        go = c > 0;
    }
    if (go) {
        want = 0;
        asked_in = c;
        g_ask_ms = t;               /* before: what comes now is the answer, not the knob */
        g_asked = 1;
    }
    pthread_mutex_unlock(&g_in);
    if (go)
        ask(K_VOLUME);
}

/* The knob or the wheel: once in each state of its proxy, and whenever the volume was asked for again. */
static void ask_for_steps(int k)
{
    static unsigned with[2];
    static int asked_in[2];
    int c = proxy_state(k), i = k == K_WHEEL, go;
    pthread_mutex_lock(&g_in);
    go = g_asked && c > 0 && (c != asked_in[i] || with[i] != g_ask_ms);
    asked_in[i] = c;
    with[i] = g_ask_ms;
    pthread_mutex_unlock(&g_in);
    if (go)
        ask(k);
}

static int hook(void *self, void *message)
{
    uintptr_t m = (uintptr_t)message, v = *(uintptr_t *)self, data;
    int k, rc, value = -1, clicks = 0;
    for (k = 0; k < K_ALL && H[k].vptr != v; ++k) {}
    if (k == K_ALL)
        return 0;                   /* cannot be: only the classes in H lead here */
    H[k].object = (uintptr_t)self;
    /* before HmiMain's function: the message is whole then. One byte, 0 to 60, on every CIC seen */
    if (k == K_VOLUME && m && *(unsigned char *)(m + 8) == OP_STATUS && word(m + 24) == 1 &&
        (data = word(m + 16)) >= 0x07000000u && data < 0x70000000u)
        value = *(unsigned char *)data;
    if ((k == K_KNOB || k == K_WHEEL) && m && *(unsigned char *)(m + 8) == OP_STATUS && word(m + 24) == (k == K_KNOB ? 2 : 4) &&
        (data = word(m + 16)) >= 0x07000000u && data < 0x70000000u) {
        value = *(unsigned char *)(data + (k == K_KNOB ? 0 : 2));
        clicks = k == K_KNOB ? *(unsigned char *)(data + 1) : 1;
    }
    rc = H[k].orig(self, message);
    if (!S->quit && (k == K_TABLE || (value >= 0 && value <= 100))) {
        pthread_mutex_lock(&g_in);
        if (k == K_TABLE)
            table_in((uintptr_t)self);
        else if (k == K_KNOB || k == K_WHEEL)
            knob_in(k, (uintptr_t)self, value, clicks);
        else {
            g_seen = 1;
            volume_in((uintptr_t)self, value);
        }
        pthread_mutex_unlock(&g_in);
    }
    if (!S->quit && g_may_ask) {
        ask_if_due();
        ask_for_steps(K_KNOB);
        ask_for_steps(K_WHEEL);
    }
    return rc;
}

/* ---------------- our own thread ---------------- */
static void say(const char *text)
{
    char b[160];
    snprintf(b, sizeof b, "volume bar: %s", text);
    g_log(b);
}

/* 1: it is over (switched off, or the bar's process has ended). */
static int wait_ms(int ms)
{
    for (; ms > 0 && !S->quit; ms -= 50)
        usleep(50000);
    return S->quit;
}

static int code(uintptr_t a) { return a >= 0x08000000u && a < 0x0a000000u && !(a & 1); }

static int install(void)
{
    void *self = dlopen(NULL, RTLD_NOW);
    uintptr_t *base = self ? (uintptr_t *)dlsym(self, "_ZTVN11CPxyVehicle11CDippedBeamE") : NULL, *app;
    int k;
    if (!base || !code(base[E_ADD]) || !code(base[E_NOTIFY]))
        return 0;
    pthread_mutex_lock(&g_state);
    for (k = 0; k < K_ALL && !S->quit; ++k) {
        uintptr_t *vt = (uintptr_t *)dlsym(self, k_class[k]);
        if (!vt || vt[E_ADD] != base[E_ADD] || vt[E_NOTIFY] != base[E_NOTIFY] || !code(vt[E_IN]))
            continue;
        if (vt[E_IN] != (uintptr_t)hook)
            H[k].orig = (in_fn)vt[E_IN];
        H[k].vptr = (uintptr_t)(vt + 2);
        H[k].slot = vt + E_IN;
        *H[k].slot = (uintptr_t)hook;          /* one aligned store */
    }
    pthread_mutex_unlock(&g_state);
    app = (uintptr_t *)dlsym(self, "_ZTV22CHmiApplicationManager");
    S->app_vptr = app ? (unsigned)(uintptr_t)(app + 2) : 0;
    return H[K_VOLUME].slot != NULL;
}

static void restore(void)           /* g_state held; orig stays, a call may be on its way through hook() */
{
    int k;
    for (k = 0; k < K_ALL; ++k) {
        if (H[k].slot && *H[k].slot == (uintptr_t)hook)
            *H[k].slot = (uintptr_t)H[k].orig;
        H[k].slot = NULL;
    }
}

/* The object that begins with vptr, 0 if there is none: the application manager is one of HmiMain's own variables, a
 * value's object is on its heap. Read through /proc, so that nothing can fault, and never devices or stacks. */
#define MAPS 1200
#define CHUNK 32768
#define SEARCH_MAX (96u << 20)
#define SEARCH_PRIO 8
struct search { procfs_mapinfo map[MAPS]; unsigned chunk[CHUNK / 4], one[AT_VALID / 4 + 1]; };

static unsigned search(unsigned vptr, int app)
{
    struct search *s = malloc(sizeof *s);
    char path[32];
    unsigned found = 0, sum = 0;
    int fd, n = 0, i;
    snprintf(path, sizeof path, "/proc/%d/as", (int)getpid());
    fd = s ? open(path, O_RDONLY) : -1;
    if (fd < 0 || devctl(fd, DCMD_PROC_MAPINFO, s->map, sizeof s->map, &n) != EOK)
        n = 0;
    if (n > MAPS)
        n = MAPS;
    for (i = 0; i < n && sum < SEARCH_MAX && !found && !S->quit; ++i) {
        const procfs_mapinfo *m = &s->map[i];
        unsigned at = (unsigned)m->vaddr, end = at + (unsigned)m->size, prot = m->flags & (PROT_READ | PROT_WRITE);
        if ((m->vaddr >> 32) || (m->size >> 32) || (m->flags & (MAP_PHYS | MAP_STACK)) || prot != (PROT_READ | PROT_WRITE))
            continue;
        if (app ? at < 0x08000000u || at >= 0x0a000000u : (m->flags & MAP_TYPE) != MAP_PRIVATE)
            continue;
        for (; at < end && !found; at += CHUNK) {
            unsigned len = end - at < CHUNK ? end - at : CHUNK, o;
            if (lseek(fd, (off_t)at, SEEK_SET) != (off_t)at || read(fd, s->chunk, len) != (int)len)
                continue;
            sum += len;
            for (o = 0; o + 4 <= len && !found; o += 4) {
                unsigned w = at + o, *one = s->one;
                if (s->chunk[o / 4] != vptr || w - (unsigned)(uintptr_t)s < sizeof *s || w - (unsigned)(uintptr_t)H < sizeof H)
                    continue;
                /* the copy may be old by now: read again, and still not touched directly */
                if (lseek(fd, (off_t)w, SEEK_SET) != (off_t)w || read(fd, one, sizeof s->one) != (int)sizeof s->one || one[0] != vptr)
                    continue;
                /* copies of old objects are on stacks and in freed memory */
                if (app ? one[VOLBAR_APP / 4] <= 63 : readable(one[AT_PROXY / 4]) && one[AT_VALID / 4] <= 1 && !(one[AT_FN / 4] & 0xf000))
                    found = w;
            }
            usleep(3000);
        }
    }
    if (fd >= 0)
        close(fd);
    if (s)
        memset(s, 0, sizeof *s);    /* a copy left in freed memory would be found the next time */
    free(s);
    return found;
}

/* It reads up to some tens of MB while the CIC starts: below HmiMain (9 to 12) and io-usb meanwhile. */
static unsigned find(unsigned vptr, int app)
{
    struct sched_param was, low;
    int policy, rc = pthread_getschedparam(pthread_self(), &policy, &was);
    unsigned found;
    if (rc == 0) {
        low = was;
        low.sched_priority = SEARCH_PRIO;
        rc = pthread_setschedparam(pthread_self(), SCHED_RR, &low);
    }
    found = search(vptr, app);
    if (rc == 0)
        pthread_setschedparam(pthread_self(), policy, &was);
    return found;
}

/* CPL_VOLBAR_MARK is there while the hook is new in this start. Found at two starts in a row, HmiMain did not survive it (or
 * was switched off twice in these seconds): the setting goes off. */
static int mark(void)
{
    char was = 0;
    int fd = open(CPL_VOLBAR_MARK, O_RDONLY), ok;
    if (fd >= 0) {
        if (read(fd, &was, 1) != 1)
            was = '1';
        close(fd);
    }
    if (was == '2') {
        fd = open(CPL_VOLBAR_OFF, O_WRONLY | O_CREAT, 0644);
        if (fd >= 0) {              /* else the mark stays, and with it this answer */
            fsync(fd);
            close(fd);
            unlink(CPL_VOLBAR_MARK);
        }
        say("two starts in a row did not finish: switched off");
        return 0;
    }
    fd = open(CPL_VOLBAR_MARK, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        return 0;
    ok = write(fd, was ? "2" : "1", 1) == 1;
    fsync(fd);
    close(fd);
    return ok;
}

static int number(const char *object, const char *key)
{
    const char *p = object ? strstr(object, key) : NULL, *end = object ? strchr(object, '}') : NULL;
    return p && end && p < end ? atoi(p + strlen(key)) : -1;
}

static void load_ends(struct volbar_shared *s)
{
    static const char *const source[VOLBAR_NAV] = {"\"music\"", "\"voice\""};
    char b[1024];
    int fd = open(CPL_VOLBAR_JSON, O_RDONLY), n = fd < 0 ? 0 : (int)read(fd, b, sizeof b - 1), k, start;
    if (fd >= 0)
        close(fd);
    b[n > 0 ? n : 0] = 0;
    for (k = 0; k < VOLBAR_NAV; ++k) {
        const char *o = strstr(b, source[k]);
        int low = number(o, "\"min\":"), top = number(o, "\"max\":");
        int good = low >= 0 && low <= LOW_MAX && may_be_top(k, top) && top <= 100;
        s->ends[k][0] = good ? low : k_low[k];
        s->ends[k][1] = good ? top : k_top[k];
    }
    start = number(strstr(b, "\"navigation\""), "\"start\":");
    s->start = start > 0 && start < 100 ? start : START;
    nav_as_voice(s);
}

static int make_shared(void)        /* once in HmiMain's life */
{
    struct volbar_shared *s;
    int fd;
    if (S)
        return 0;
    fd = shm_open(VOLBAR_SHM, O_RDWR, 0);
    if (fd >= 0) {                  /* an earlier HmiMain's: its bar may still be there */
        s = mmap(NULL, sizeof *s, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        close(fd);
        if (s != MAP_FAILED) {
            if (s->magic == VOLBAR_MAGIC) {
                s->quit = 1;
                sem_post(&s->sem);
            }
            munmap(s, sizeof *s);
        }
        shm_unlink(VOLBAR_SHM);
    }
    fd = shm_open(VOLBAR_SHM, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (fd < 0)
        return -1;
    s = ftruncate(fd, sizeof *s) == 0 ? mmap(NULL, sizeof *s, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
    close(fd);
    if (s == MAP_FAILED)
        return -1;
    memset(s, 0, sizeof *s);
    if (sem_init(&s->sem, 1, 0) != 0) {
        munmap(s, sizeof *s);
        return -1;
    }
    load_ends(s);
    s->pid = (unsigned)getpid();
    s->magic = VOLBAR_MAGIC;
    S = s;                          /* kept for the process: hook() may use it at any time */
    return 0;
}

static void find_app(void)
{
    if (S->app_vptr && !S->app_at)
        S->app_at = find(S->app_vptr, 1);
}

static void run_once(void)
{
    char b[64];
    int pid, st = 0, r, i, k;
    if (!install()) {
        if (!S->quit)
            say("HmiMain's volume not recognised, nothing shown");
        return;
    }
    find_app();
    for (i = 0; i < 30 && !H[K_VOLUME].object; ++i) {           /* made late: look again */
        if (i && wait_ms(2000))
            return;
        H[K_VOLUME].object = find((unsigned)H[K_VOLUME].vptr, 0);
    }
    if (!H[K_VOLUME].object) {
        if (!S->quit)
            say("HmiMain has no volume object, nothing shown");
        return;
    }
    pid = spawnl(P_NOWAIT, CPL_VOLBAR, CPL_VOLBAR, NULL);
    if (pid <= 0) {
        say("its program could not be started");
        return;
    }
    g_may_ask = 1;                  /* from now on hook() asks, now and whenever it is due */
    for (i = 0; i < 1200 && !g_asked && !wait_ms(100); ++i) {}
    find_app();
    if (!S->app_at)
        say("no application manager, so no telling a camera or PDC: nothing shown");
    for (k = K_KNOB; k <= K_WHEEL; ++k)
        if (!S->quit && H[k].slot && !H[k].object)
            H[k].object = find((unsigned)H[k].vptr, 0);
    say(g_asked ? "on" : "the volume's proxy is not connected yet");
    wait_ms(WATCH_MS);
    unlink(CPL_VOLBAR_MARK);
    while ((r = waitpid(pid, &st, 0)) < 0 && errno == EINTR) {}
    if (!S->quit) {
        snprintf(b, sizeof b, "its program ended by itself, status 0x%x", r < 0 ? -1 : st);
        say(b);
    }
}

static void *run(void *arg)
{
    int go = 1;
    (void)arg;
    if (make_shared() != 0)
        say("no shared memory");
    while (go) {
        pthread_mutex_lock(&g_state);
        go = g_on && S;
        if (go)
            S->quit = 0;
        pthread_mutex_unlock(&g_state);
        if (go && mark()) {
            run_once();
            unlink(CPL_VOLBAR_MARK);
        }
        pthread_mutex_lock(&g_state);
        go = go && g_on && S->quit;            /* off and on again meanwhile; not when it ended by itself */
        if (!go) {
            restore();
            if (S)
                S->quit = 1;
            g_on = g_thread = 0;
        }
        pthread_mutex_unlock(&g_state);
    }
    return NULL;
}

void volbar_start(int (*log)(const char *line))
{
    pthread_t t;
    pthread_mutex_lock(&g_state);
    g_log = log;
    g_on = 1;
    if (!g_thread && pthread_create(&t, NULL, run, NULL) == 0) {
        pthread_detach(t);
        g_thread = 1;
    }
    pthread_mutex_unlock(&g_state);
}

void volbar_stop(void)
{
    pthread_mutex_lock(&g_state);
    if (g_on && S) {
        restore();
        S->quit = 1;
        sem_post(&S->sem);
    }
    g_on = 0;
    pthread_mutex_unlock(&g_state);
}
