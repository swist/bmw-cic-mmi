/* keeppic.on ("Radio with CarPlay"): whose sound plays while CarPlay is under another audio source (the radio).
 *
 * The rule: the other source keeps playing, whether CarPlay connects, comes back on the screen or is only looked at.
 * CarPlay takes the sound when the user starts playback in CarPlay, which is seen as the phone going from not playing to
 * playing (its Now Playing) soon after the knob was pushed on CarPlay's screen or while Siri was on. Playback that starts
 * without either is the phone's own (iPhones start the last app when they connect): it is paused, or it would run on
 * unheard and the user's next choice could not be told from it.
 *
 * Plain logic, no HmiMain: HMI thread only. Times are milliseconds on a clock that only goes forward. */
#ifndef CPL_KEEP_H
#define CPL_KEEP_H

enum {
    CPL_KEEP_CHOICE_MS = 15000,   /* from the push to the phone playing: an app may load its music first */
    CPL_KEEP_AGAIN_MS = 3000,     /* between two pauses, the phone's answer comes in this time */
    CPL_KEEP_TAKE_MS = 8000,      /* the CIC's answer to the request for the sound */
    CPL_KEEP_PAUSES = 5           /* in a row that did not stop it, then left alone */
};
enum { CPL_KEEP_NONE = 0, CPL_KEEP_TAKE, CPL_KEEP_PAUSE };
typedef struct CplKeep {
    int chosen; long chosen_at;   /* the user pushed the knob, or Siri was on */
    int stopped;                  /* the phone was seen not playing since the other source took over */
    int pauses; long paused_at;   /* sent since it last stopped */
    int taking; long taken_at;    /* the sound was asked for */
} CplKeep;

/* Another source has the sound from now on; paused: the phone was sent a pause just now. */
static void cpl_keep_begin(CplKeep* k, int paused, long now) {
    k->chosen = 0; k->chosen_at = now; k->stopped = 0; k->pauses = paused ? 1 : 0; k->paused_at = now;
    k->taking = 0; k->taken_at = now;
}
static void cpl_keep_choice(CplKeep* k, long now) { k->chosen = 1; k->chosen_at = now; }
/* playing: the phone's Now Playing, 1 playing, 0 not, -1 not known. */
static int cpl_keep_tick(CplKeep* k, int playing, long now) {
    if (k->chosen && (unsigned long)(now - k->chosen_at) > (unsigned long)CPL_KEEP_CHOICE_MS) k->chosen = 0;
    if (k->taking) {
        if ((unsigned long)(now - k->taken_at) <= (unsigned long)CPL_KEEP_TAKE_MS) return CPL_KEEP_NONE;
        k->taking = 0;
    }
    if (playing < 0) return CPL_KEEP_NONE;
    if (!playing) { k->stopped = 1; k->pauses = 0; return CPL_KEEP_NONE; }
    /* Still "playing" just after a pause can be old news; a choice well after it is not. */
    if (k->chosen && (k->stopped || !k->pauses || (long)(k->chosen_at - k->paused_at) > (long)CPL_KEEP_AGAIN_MS)) {
        k->chosen = 0; k->taking = 1; k->taken_at = now;
        return CPL_KEEP_TAKE;
    }
    if (k->pauses && (unsigned long)(now - k->paused_at) < (unsigned long)CPL_KEEP_AGAIN_MS) return CPL_KEEP_NONE;
    if (k->pauses >= CPL_KEEP_PAUSES) return CPL_KEEP_NONE;
    ++k->pauses; k->paused_at = now; k->stopped = 0;
    return CPL_KEEP_PAUSE;
}
#endif
