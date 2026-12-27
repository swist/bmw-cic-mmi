/* cpl_split.cpp: the CIC's split screen beside CarPlay (split.on). Part of libcicplay: cpl_hmi.cpp includes it, inside its
 * anonymous namespace. HMI thread only.
 *
 * HmiMain opens and closes the split screen itself (OPTION > Split screen) and draws it in its menu layer, which split.on
 * keeps above CarPlay as popups.on does. What is left to do here:
 *  - CarPlay stays while the focus is in the pane or in the Options: page 410 is still in view then. Leaving hides the
 *    page (visible_event);
 *  - CarPlay lays itself out in the part the pane leaves (cicplay_view);
 *  - a page opened over CarPlay brings HmiMain's status bar, and nothing in full screen takes it away again.
 *
 * HmiMain has no event for the split screen on a TerminalUI page (CTerminalUIService::splitScreenStateChanged is empty), so
 * its own objects are read. They are reached through exported names, and every step is checked; if one does not hold,
 * split.on does what popups.on does. The same in B1107-501-1121A, 1123C, 1123S, B1203-490-1135A and 1215A.
 *
 * CPPlugin.xml's property 26 forbids the split screen on page 410; the installer takes CPPlugin-split.xml with split.on. */

typedef void (*FreezeFn)(void*, int);
typedef const unsigned long* (*FindControllerFn)(const char*);
typedef void (*SetBarFn)(const volatile unsigned long*, int);
static struct {
    const volatile unsigned long* enabled;   /* CSplitscreen's: open; 0: not found, nothing here runs */
    const volatile unsigned long* bar;       /* CHmiStatusbarController */
    SetBarFn set_bar;
    FreezeFn freeze;
    int open;
    int focus;     /* page 410 has it */
    int repaint;   /* paintings still to do */
    long painted;
} g_sp;

/* The target of the call at a: "mov.l @(d,pc),r1; bsrf r1", with the bsrf at a. */
static unsigned long split_call(unsigned long a) {
    const unsigned short* h = (const unsigned short*)a;
    if (h[0] != 0x0103 || (h[-1] >> 8) != 0xd1) return 0;
    return a + 4 + *(const unsigned long*)(((a - 2) & ~3UL) + 4 + (h[-1] & 0xff) * 4);
}
static int split_code_is(unsigned long a, const unsigned long* sig) {
    if (!tui_code_ptr(a) || (a & 3)) return 0;
    const unsigned long* c = (const unsigned long*)a;
    return c[0] == sig[0] && c[1] == sig[1] && c[2] == sig[2] && c[3] == sig[3];
}
/* The handler of the Options' "Split screen" row begins with
 *   desktop = CHmiDesktop::getInstance(); setSplitscreenEnabled(desktop, ...); getInstance(); ...
 * and setSplitscreenEnabled first loads the desktop's CSplitscreen. */
enum { SPLIT_GET = 0x18, SPLIT_SET = 0x32, SPLIT_GET2 = 0x38, SPLIT_SET_FIELD = 0x2c, DESKTOP_SPLIT = 0x1d8, SPLIT_ENABLED = 5 };
static const volatile unsigned long* split_find_state(void* self) {
    unsigned long f = (unsigned long)dlsym(self, "_ZN21CMainMenuL6Controller27onBtnActionSplitScreenOnOffEP10CHmiButton");
    unsigned long vd = (unsigned long)dlsym(self, "_ZTV11CHmiDesktop"), vs = (unsigned long)dlsym(self, "_ZTV12CSplitscreen");
    unsigned long get = tui_code_ptr(f) ? split_call(f + SPLIT_GET) : 0, set = get ? split_call(f + SPLIT_SET) : 0;
    if (!vd || !vs || !tui_code_ptr(get) || !tui_code_ptr(set) || get != split_call(f + SPLIT_GET2)) return 0;
    unsigned op = *(const unsigned short*)(set + SPLIT_SET_FIELD);   /* mov.w @(d,pc),r0 */
    if ((op >> 8) != 0x90 || *(const short*)(set + SPLIT_SET_FIELD + 4 + (op & 0xff) * 2) != DESKTOP_SPLIT) return 0;
    typedef const unsigned long* (*GetDesktop)();
    const unsigned long* desktop = ((GetDesktop)get)();
    const unsigned long* split = desktop && desktop[0] == vd + 8 ? (const unsigned long*)desktop[DESKTOP_SPLIT / 4] : 0;
    return split && split[0] == vs + 8 ? split + SPLIT_ENABLED : 0;
}
/* CHmiStatusbarController shows one of its bars (+0x34: none, then four) by the type (+0x50) of the page in focus, but a
 * full screen page is not one it asks, so the bar of a page opened over CarPlay stays when that page closes. Its own
 * function sets the type; onPropertyChanged calls it. The controller comes from HmiMain's lookup by name, taken from an
 * exported button handler. */
static const unsigned long kFindSig[4] = {0x2f962f86UL, 0x2fe62fc6UL, 0xc7394f22UL, 0x3c0cdc38UL};
static const unsigned long kSetBarSig[4] = {0x2f962f86UL, 0x2fb62fa6UL, 0x2fd62fc6UL, 0xffcb2fe6UL};
enum { FIND_CALL = 0x14, SET_BAR_WITHIN = 0x140, BARS = 0x34 / 4, BAR_SHOWN = 0x48 / 4, BAR_TYPE = 0x50 / 4, BAR_TYPES = 5 };
static int split_find_bar(void* self) {
    unsigned long f = (unsigned long)dlsym(self, "_ZN19CNaviMainController22onBtnHddUpdateProgressEP10CHmiButton");
    unsigned long p = (unsigned long)dlsym(self, "_ZN23CHmiStatusbarController17onPropertyChangedE17ESystemProperties");
    unsigned long vt = (unsigned long)dlsym(self, "_ZTV23CHmiStatusbarController");
    unsigned long find = tui_code_ptr(f) ? split_call(f + FIND_CALL) : 0, set = 0;
    for (unsigned long a = p + 4; tui_code_ptr(p) && !set && a < p + SET_BAR_WITHIN; a += 2)
        if (split_code_is(split_call(a), kSetBarSig)) set = split_call(a);
    if (!vt || !set || !split_code_is(find, kFindSig)) return 0;
    const unsigned long* c = ((FindControllerFn)find)("CHmiStatusbarController");
    if (!c || c[0] != vt + 8 || c[BAR_TYPE] >= BAR_TYPES || c[BARS] || c[BAR_SHOWN] != c[BARS + c[BAR_TYPE]]) return 0;
    g_sp.bar = c;
    g_sp.set_bar = (SetBarFn)set;
    return 1;
}
static void split_lookup(void* self) {
    if (g_sp.enabled || !self || !file_exists(CPL_SPLIT_ON) || !popups_on()) return;
    enum { FREEZE = 81 };   /* a slot of the page background's second base, CPeerWindow */
    unsigned long* base = (unsigned long*)dlsym(self, "_ZTV21CPeerL6ToolBackground");
    if (base && fs_hooked() && tui_code_ptr(base[FREEZE]) && g_fs.vt[FREEZE] == base[FREEZE]) g_sp.freeze = (FreezeFn)base[FREEZE];
    if (g_sp.freeze && split_find_bar(self)) g_sp.enabled = split_find_state(self);
    clog(g_sp.enabled ? "split.on: HmiMain's split screen found" : "split.on: HmiMain's split screen not as expected: popups only");
}

static int split_open() { return g_sp.open && g_fs.on; }
static int split_page_stays() { return g_sp.enabled && g_fs.on; }
static void split_focus(int gained) {
    g_sp.focus = gained;
    if (!gained || !split_page_stays()) return;
    g_sp.repaint = 2;
    hmi_post(JOB_VOICE);   /* split_tick now */
}
/* In full screen nothing paints the page's background, so what HmiMain stops drawing over it stays until the whole window
 * is painted again, which freeze(false) after freeze(true) does. */
static void split_paint() {
    void* win = g_fs.hidden ? (char*)g_fs.hidden - g_fs.top2 : 0;
    if (!win || *(unsigned long**)win != g_fs.vt + FS_TOP2 + 2) return;
    g_sp.freeze(win, 1);
    g_sp.freeze(win, 0);
}
static void split_tick() {
    if (!g_sp.enabled) return;
    int open = *g_sp.enabled != 0;
    if (open != g_sp.open) {
        g_sp.open = open;
        clog_val("split screen open", open);
        cicplay_view(open);
        g_sp.repaint = 2;
    }
    if (!g_fs.on) { g_sp.repaint = 0; return; }
    if (g_sp.focus && g_live_user && g_sp.bar[BAR_TYPE]) {   /* without the focus it is the bar of the page that has it */
        g_sp.set_bar(g_sp.bar, 0);
        g_sp.repaint = 2;
    }
    /* The second time for what the closing page still drew after the first. */
    long now = mono_ms();
    if (g_sp.repaint == 2 || (g_sp.repaint == 1 && now - g_sp.painted >= 300)) {
        split_paint();
        g_sp.painted = now;
        --g_sp.repaint;
    }
}
