/* Steering wheel with a scroll wheel (F-series): turn = next / previous, push = play / pause by default (buttons.txt).
 *
 * HmiMain's proxies CPxyControlElementsMFL::CRotarySteps and ::CRotaryPress (MOST FBlock 0x15 instance 02, functions
 * C30 and C31). Same shape as the skip keys' proxies: handler in vtable entry 8, its getter 0x50 bytes before it, the
 * decoded value at this + 124 (this + 0x1b4 in B0909-500-0920E). Read in HmiMain B1107-501-1123B:
 *   CRotarySteps  one byte: 0x7f = no step, above it steps up, below it steps down, 0xff = no value (at start)
 *                 (CICControlElementsMFLController::onRotaryStepsStatus: byte - 127)
 *   CRotaryPress  one word: 1 pushed, 0 let go
 *
 * Pure logic and code checks, no HmiMain calls. */
#ifndef CPL_MFL_ROLLER_H
#define CPL_MFL_ROLLER_H

enum {
    ROLLER_QUIET_MS = 350,    /* steps closer together than this are one turn of the wheel: one track */
    ROLLER_OWNER_MS = 1000,   /* a message reaches several proxy instances: only one is listened to */
    ROLLER_PUSH_MS = 700      /* a longer push is a hold */
};
enum { ROLLER_NONE = 0, ROLLER_DOWN = 1, ROLLER_UP = 2, ROLLER_SHORT_PUSH = 3, ROLLER_LONG_PUSH = 4 };

typedef struct RollerOwner { const void* self; unsigned long ms; } RollerOwner;
typedef struct Roller {
    RollerOwner turn, push;
    int dir; unsigned long step_ms;
    int step;                 /* the last message's direction, flick or not: 1 up, -1 down, 0 none (or another instance's) */
    int down; unsigned long down_ms;
} Roller;

static int roller_owner(RollerOwner* o, const void* self, unsigned long now) {
    if (o->self != self && o->self && now - o->ms < (unsigned long)ROLLER_OWNER_MS) return 0;
    o->self = self; o->ms = now;
    return 1;
}
/* Steps in a CRotarySteps byte: above 0 up, below 0 down. */
static int roller_steps(unsigned raw) { return raw == 0xff ? 0 : (int)(raw & 0xff) - 127; }

/* ROLLER_DOWN / ROLLER_UP once for each flick; r->step has every message's direction. */
static int roller_turn(Roller* r, const void* self, unsigned raw, unsigned long now) {
    r->step = 0;
    if (!roller_owner(&r->turn, self, now)) return ROLLER_NONE;
    int n = roller_steps(raw);
    if (!n) return ROLLER_NONE;
    int dir = n > 0 ? 1 : -1;
    int same = r->dir == dir && now - r->step_ms < (unsigned long)ROLLER_QUIET_MS;
    r->dir = dir; r->step_ms = now; r->step = dir;
    if (same) return ROLLER_NONE;
    return dir > 0 ? ROLLER_UP : ROLLER_DOWN;
}
static int roller_push(Roller* r, const void* self, int v, unsigned long now) {
    if (!roller_owner(&r->push, self, now)) return ROLLER_NONE;
    if (v == 1) {
        if (!r->down) { r->down = 1; r->down_ms = now; }
        return ROLLER_NONE;
    }
    if (v != 0 || !r->down) return ROLLER_NONE;
    r->down = 0;
    return now - r->down_ms < (unsigned long)ROLLER_PUSH_MS ? ROLLER_SHORT_PUSH : ROLLER_LONG_PUSH;
}

enum { ROLLER_GETTER_BYTES = 0x50 };
/* Where the handler at h and its getter keep the value: this + the offset returned, 0 when they are not the code
 * described above. h: the handler, readable from h - 0x50 to h + 0x40.
 * Both start with the same five pushes and the mova of their literal pool. The handler compares the message's byte 8
 * with 12 (mov r5,r1; add #8,r1; mov.b @r1,r1; extu.b r1,r0; cmp/eq #12,r0); B1003 and B0909 check msg for 0 before
 * it, so it is looked for, not read at a fixed place. The getter ends in a load of the value and its store to the
 * caller's pointer (r9): a byte for the turn, a word for the push. Two forms of the load:
 *   add #d,r1; mov.b @r1,r1 / add #d,r1; mov.l @(e,r1),r1      this + d (+ e): 124 from B1009 on, and in B1003
 *   mov.w @(lit,PC),r0; mov.b @(r0,r8),r1 / mov.l @(r0,r8),r1  this + the literal: 0x1b4 in B0909-500-0920E */
static long roller_code_data(const unsigned short* h, int push) {
    static const unsigned short kHead[6] = {0x2f86, 0x2f96, 0x2fc6, 0x2fe6, 0x4f22, 0xc700};
    static const unsigned short kStatus[5] = {0x6153, 0x7108, 0x6110, 0x601c, 0x880c};
    const unsigned short* g = h - ROLLER_GETTER_BYTES / 2;
    const unsigned short store = push ? 0x2912 : 0x2910;            /* mov.l r1,@r9 / mov.b r1,@r9 */
    long data = 0;
    int i, k, status = 0;
    for (i = 0; i < 6; ++i) {
        unsigned short m = i == 5 ? 0xff00 : 0xffff;
        if ((h[i] & m) != kHead[i] || (g[i] & m) != kHead[i]) return 0;
    }
    for (i = 6; i + 5 <= 32 && !status; ++i) {
        for (k = 0; k < 5 && h[i + k] == kStatus[k]; ++k) {}
        status = k == 5;
    }
    if (!status) return 0;
    for (i = 6; i + 3 <= ROLLER_GETTER_BYTES / 2; ++i) {
        unsigned a = g[i], b = g[i + 1];
        long d;
        if (g[i + 2] != store) continue;
        if ((a & 0xff00) == 0x7100 && (signed char)(a & 0xff) > 0) {           /* add #d,r1 */
            d = (signed char)(a & 0xff);
            if (push && (b & 0xfff0) == 0x5110) d += (long)(b & 15) * 4;      /* mov.l @(e,r1),r1 */
            else if (push || b != 0x6110) continue;                          /* mov.b @r1,r1 */
        } else if ((a & 0xff00) == 0x9000 && b == (push ? 0x018e : 0x018c)) { /* mov.w @(lit,PC),r0; mov.x @(r0,r8),r1 */
            unsigned at = i + 2 + (a & 0xff);                                /* (pc + 4 + disp * 2) in words from g */
            if (at >= ROLLER_GETTER_BYTES / 2) continue;                     /* the literal is the getter's own */
            d = (short)g[at];
        } else continue;
        if (d <= 0 || d >= 0x1000 || (push && (d & 3)) || data) return 0;    /* one load, a field of the object */
        data = d;
    }
    return data;
}
#endif
