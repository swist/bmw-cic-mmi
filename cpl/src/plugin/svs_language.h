/* The microphone on Asian CICs: BMW's speech language while CarPlay runs. No HmiMain calls in here.
 *
 * HmiMain looks for the CIC's menu language in the list of speech languages. Not in it (Chinese on many units): it sets
 * the speech language to 0, "none", and with 0 the CIC switches its speech device off, which is also where the
 * microphone's audio connection 0x2e ends. 0x31 is then granted, 0x2e never comes, and Siri and calls hear nothing. So
 * for a CarPlay session en_US is asked for in place of 0, and 0 is put back after it.
 *
 * Only on an Asian CIC, only when the language is 0, and only when the CIC lists en_US: any other language is left alone.
 * The CIC ignores a request, without an answer, while it still loads an earlier one (its own at start), so a request
 * without an answer is made again. BMW changes the language only outside its voice dialog; the same here, and never with
 * the microphone, a call or a prompt on.
 *
 * SvsLanguage is the whole decision; B is the car (cpl_hmi.cpp) or a test:
 *   int session()     CarPlay runs            int bye()     Disconnect pressed, the session ends
 *   int wanted()      the phone or the voice key wants the microphone
 *   int idle()        1 nothing of the audio in use, 0 something is, for a moment (a prompt, a request), -1 a phone call
 *   int read(SvsSnap&)          SVS_READ_*
 *   int set(const SvsSnap&, unsigned lang)      CSVSLanguage::set: 1 sent (which is not: taken)
 *   void log(const char*)       void log(const char*, int)
 * All on the HMI thread, but needs_tick(). */
#ifndef CPL_SVS_LANGUAGE_H
#define CPL_SVS_LANGUAGE_H

enum { SVS_LANG_NONE = 0, SVS_LANG_EN_US = 3, SVS_LANG_NOT_SAID = 0xff /* no status from the CIC yet */ };
enum { SVS_READ_NEVER = -1 /* not the code the row was read from */, SVS_READ_NOT_YET = 0, SVS_READ_OK = 1 };
enum {
    SVS_LOOK_MS = 1000,         /* between two looks while the CIC has not said its language */
    SVS_LOOK_MAX_MS = 180000,   /* and no longer than this (a CIC start), until the microphone is wanted */
    SVS_SETTLE_MS = 15000,      /* 0 although HmiMain has asked for a language: its own change gets this long */
    SVS_CONFIRM_MS = 5000,      /* no answer to a request: made again */
    SVS_RETRY_MS = 1000,        /* a request that could not be sent */
    SVS_ASKS = 24,              /* requests in a row, about two minutes; again when the microphone is wanted */
    SVS_HOLD_MS = 5000,         /* 0x31 waits this long for the language, once per voice episode */
    SVS_RESTORE_MS = 20000      /* to put 0 back, of the time the audio is idle: a call after the session does not count */
};

struct SvsSnap {
    unsigned sam, csvs;         /* HmiMain's speech manager and its CSVSLanguage */
    unsigned cur, data;         /* the CIC's language, in each of them */
    unsigned target;            /* what HmiMain asked for last */
    unsigned menu;              /* the menu language, 0 not known */
    unsigned count;             /* speech languages the CIC lists */
    int listed, offered;        /* the menu language / en_US is one of them */
    unsigned dialog;            /* BMW's voice dialog */
};
/* As HmiMain's own check before it changes the language. */
static inline int svs_dialog_runs(unsigned d) { return d == 1 || d == 2 || d == 5 || d == 6; }

struct SvsLanguage {
    enum { OFF = 0, LOOK, FINE, DEAD, STUCK, RESTORE, KEPT };
    int st;
    long since, look_at, settle_at;     /* since: how long it has waited in this state */
    int looked, settling;
    int asks, pending; long sent_at;    /* DEAD */
    int voice, holding; long hold_at;
    int owned; SvsSnap own;             /* en_US is ours: the state it was asked for in */
    int restoring; long restore_at, idle_ms, last;
    SvsSnap snap; int told, told_read, told_fine;

    void reset() { *this = SvsLanguage(); }

    /* The executor has to keep ticking. voice: until a tick has seen the end of the voice episode. */
    int needs_tick(int session, int bye) const {
        if (!session) return st != OFF && st != KEPT;
        if (bye) return 0;
        return voice || (st != FINE && st != STUCK);
    }

    template <class B> void tick(B& b, long now) {
        if (!b.session()) { end(b, now); return; }
        if (st == OFF || st == RESTORE || st == KEPT) {
            if (st == RESTORE) b.log("svs: a session again, en_US kept for it");
            voice = holding = 0;
            look(now);
        }
        if (b.bye()) return;
        int want = b.wanted() != 0;
        if (want && !voice && (st == FINE || st == STUCK)) look(now);   /* a menu language picked meanwhile */
        if (!want) holding = 0;
        voice = want;
        if (st == LOOK && (!looked || now - look_at >= 0)) {
            looked = 1; look_at = now + SVS_LOOK_MS;
            st = see(b, now);
            if (st == LOOK && now - since >= SVS_LOOK_MAX_MS) { st = STUCK; b.log("svs: the CIC does not say its speech language, left alone"); }
        }
        if (st == DEAD) ask(b, now);
    }

    /* 0x31 has to wait: the language is about to come. After tick() of the same moment. */
    template <class B> int hold(B& b, long now) {
        if (st != DEAD || !voice || holding == 2 || b.idle() < 0) return 0;
        if (!holding) { holding = 1; hold_at = now; b.log("svs: 0x31 waits for the speech language"); }
        if (now - hold_at < SVS_HOLD_MS) return 1;
        holding = 2;
        b.log("svs: no speech language in time, 0x31 without it");
        return 0;
    }

    void look(long now) { st = LOOK; since = now; looked = settling = 0; asks = pending = 0; }
    static int same(const SvsSnap& a, const SvsSnap& b) { return a.sam == b.sam && a.csvs == b.csvs && a.menu == b.menu; }
    template <class B> int read(B& b) {
        int r = b.read(snap);
        if (r != told_read) { told_read = r; if (r != SVS_READ_OK) b.log(r == SVS_READ_NEVER ? "svs: not the HmiMain code expected, left alone" : "svs: HmiMain's speech is not up yet"); }
        if (r != SVS_READ_OK) return r;
        int t = 1 + (int)(snap.cur & 0xff) + (int)((snap.data & 0xff) << 8) + (int)((snap.menu & 0xff) << 16);
        if (t != told) {
            told = t;
            b.log("svs: speech language (0 none, 3 en_US, 255 not said yet)", (int)snap.cur);
            b.log("svs: menu language", (int)snap.menu);
            b.log("svs: speech languages listed", (int)snap.count);
        }
        return r;
    }
    /* Reads, and says what is to be done: LOOK (not to be told yet), FINE, DEAD, STUCK. */
    template <class B> int see(B& b, long now) {
        int r = read(b);
        if (r != SVS_READ_OK) return r == SVS_READ_NEVER ? STUCK : LOOK;
        const SvsSnap& s = snap;
        if (owned && s.menu && !same(s, own)) { owned = 0; b.log("svs: menu language or speech object changed, en_US is not ours any more"); }
        if (s.cur == SVS_LANG_NOT_SAID) return LOOK;
        if (s.cur != SVS_LANG_NONE) {
            if (s.data == SVS_LANG_NONE) return LOOK;                    /* changing */
            if (s.cur == SVS_LANG_EN_US && restoring && now - restore_at < SVS_CONFIRM_MS) return LOOK;   /* our 0 may still come */
            if (owned && s.cur != SVS_LANG_EN_US) { owned = 0; b.log("svs: another speech language was picked"); }
            restoring = 0;
            if (told_fine != 1 + owned) { told_fine = 1 + owned; b.log(owned ? "svs: en_US is on, the microphone can come" : "svs: the CIC has a speech language, left alone"); }
            return FINE;
        }
        if (s.data != SVS_LANG_NONE) return LOOK;                        /* changing */
        restoring = told_fine = 0;
        if (!pending) owned = 0;
        if (!s.menu || !s.count) return LOOK;
        if (!s.offered) { b.log("svs: the CIC does not list en_US, left alone"); return STUCK; }
        if (s.listed || (s.target != SVS_LANG_NONE && s.target != SVS_LANG_NOT_SAID)) {
            if (!settling) { settling = 1; settle_at = now; }
            if (now - settle_at < SVS_SETTLE_MS) return LOOK;
        }
        return DEAD;
    }
    template <class B> void ask(B& b, long now) {
        if (pending) {
            int v = see(b, now);
            if (v == FINE || v == STUCK) { pending = 0; st = v; return; }
            if (now - sent_at < SVS_CONFIRM_MS) return;
            pending = 0;
            b.log("svs: no answer to en_US");
        }
        if (asks && now - sent_at < SVS_RETRY_MS) return;
        if (asks >= SVS_ASKS) { st = STUCK; b.log("svs: en_US not taken, given up until the microphone is wanted again"); return; }
        int idle = b.idle() == 1;
        if (idle) {
            int v = see(b, now);
            if (v != DEAD) { if (v == LOOK) { look_at = now + SVS_LOOK_MS; since = now; } st = v; return; }
            idle = !svs_dialog_runs(snap.dialog);
        }
        if (!idle) {                                                     /* a long call: until the microphone is wanted */
            if (now - since >= SVS_LOOK_MAX_MS) { st = STUCK; b.log("svs: the audio stays in use, no speech language asked for"); }
            return;
        }
        ++asks; sent_at = since = now;
        int rc = b.set(snap, SVS_LANG_EN_US);
        b.log("svs: no speech language, en_US asked for, rc (1 sent)", rc);
        if (rc == 1) { pending = 1; if (!owned) { owned = 1; own = snap; } }
    }
    /* No session: 0 again if en_US is ours. */
    template <class B> void end(B& b, long now) {
        if (st == OFF || st == KEPT) return;
        if (!owned) { reset(); return; }
        if (st != RESTORE) {
            st = RESTORE; idle_ms = 0; last = since = now; restoring = voice = holding = 0;
            b.log("svs: session ended, the speech language goes back to none");
        }
        long d = now - last; last = now;
        int idle = b.idle(), r = SVS_READ_NOT_YET;
        if (idle < 0) { since = now; return; }                           /* a call: as long as it takes */
        if (idle) r = read(b);
        if (r == SVS_READ_OK && svs_dialog_runs(snap.dialog)) { idle = 0; r = SVS_READ_NOT_YET; }
        if (idle) { since = now; idle_ms += d > 1000 ? 1000 : d; }
        if (idle_ms >= SVS_RESTORE_MS || now - since >= SVS_LOOK_MAX_MS) { st = KEPT; b.log("svs: the CIC did not take none back; tried again after the next session"); return; }
        if (r != SVS_READ_OK) return;
        const SvsSnap& s = snap;
        if (!same(s, own)) { b.log("svs: menu language or speech object changed, nothing to put back"); reset(); return; }
        if (s.cur == SVS_LANG_NONE && s.data == SVS_LANG_NONE) {
            if (pending && now - sent_at < SVS_CONFIRM_MS) return;       /* our en_US may still come */
            b.log("svs: the speech language is none again"); reset(); return;
        }
        if ((s.cur != SVS_LANG_EN_US && s.cur != SVS_LANG_NONE) || (s.data != SVS_LANG_EN_US && s.data != SVS_LANG_NONE)) {
            b.log("svs: another speech language was picked, nothing to put back"); reset(); return;
        }
        if (s.cur != s.data) return;                                     /* changing */
        pending = 0;
        if (restoring && now - restore_at < SVS_CONFIRM_MS) return;
        restoring = 1; restore_at = now;
        b.log("svs: none asked for, rc (1 sent)", b.set(s, SVS_LANG_NONE));
    }
};
#endif
