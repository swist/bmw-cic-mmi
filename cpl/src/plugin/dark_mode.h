/* CarPlay's dark look: the choices of the "Dark mode" page and the decision. No HmiMain calls in here.
 *
 * Two signals of the car, both from HmiMain's vehicle proxy:
 *   beam  CPxyVehicle::CDippedBeam, which BMW's own apps get as controls.headlights: 0 off, 1 / 2 on, anything else
 *         (3 = signal invalid) says nothing. On for rain in daylight too.
 *   day   CPxyVehicle::CDayNight_ChangeOver (function C31): 1 day, 2 night, anything else says nothing. BMW's own map
 *         follows it when its colours are set to automatic (1 and 2 read there), not the beam.
 * Every change counts at once: the car's light control already waits out bridges. */
#ifndef CPL_DARK_MODE_H
#define CPL_DARK_MODE_H

enum { DARK_NEVER = 0, DARK_WITH_LIGHTS = 1, DARK_AT_NIGHT = 2, DARK_ALWAYS = 3, DARK_MODES = 4 };
/* CPL_DARK_TXT holds one of these words; no file, or something else in it: never, and CarPlay looks as it does without any
 * of this (the phone is not told of a look at all). */
static inline const char* dark_word(int mode) {
    return mode == DARK_WITH_LIGHTS ? "lights\n" : mode == DARK_AT_NIGHT ? "night\n" : mode == DARK_ALWAYS ? "always\n" : "never\n";
}
static inline int dark_mode_of(const char* text, int n) {
    for (int m = 0; m < DARK_MODES; ++m) {
        const char* w = dark_word(m); int i = 0;
        while (w[i] != '\n' && i < n && text[i] == w[i]) ++i;
        if (w[i] == '\n' && (i == n || text[i] == '\n' || text[i] == '\r' || text[i] == ' ')) return m;
    }
    return DARK_NEVER;
}

static inline int dark_by_beam(int beam) { return beam == 0 ? 0 : beam == 1 || beam == 2 ? 1 : -1; }
static inline int dark_by_day(int day) { return day == 1 ? 0 : day == 2 ? 1 : -1; }
/* 1 dark, 0 light, -1 not known (the phone keeps what it has). day_gone: the car had its time to say day or night and
 * did not: the sun has to do (1 down, 0 up, -1 not known: no GPS position and time yet), and without it the beam. */
static inline int dark_want(int mode, int beam, int day, int day_gone, int sun) {
    if (mode == DARK_NEVER) return 0;
    if (mode == DARK_ALWAYS) return 1;
    if (mode == DARK_WITH_LIGHTS) return dark_by_beam(beam);
    int v = dark_by_day(day);
    return v >= 0 || !day_gone ? v : sun >= 0 ? sun : dark_by_beam(beam);
}

/* The HmiMain code the signals were read from, with its FNV-1a (its literals not included). */
struct DarkCode { unsigned long at; unsigned bytes, fnv; };
static inline unsigned dark_fnv(const unsigned char* p, unsigned n) {
    unsigned h = 2166136261u;
    for (unsigned i = 0; i < n; ++i) h = ((h ^ p[i]) * 16777619u) & 0xffffffffu;
    return h;
}
#endif
