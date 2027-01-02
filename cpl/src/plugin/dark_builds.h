/* CarPlay's Dark mode (cpl_hmi.cpp, "With lights on" / "At night"): per HmiMain build, the code that reads the car's
 * dipped beam (CPxyVehicle::CDippedBeam) and day / night (CPxyVehicle::CDayNight_ChangeOver, function 0xc31), and where
 * the two signals and their values sit. One row for every profile of kIbaProfiles (iba_profiles.h); a profile without one
 * gets Never / Always only.
 *
 * Every row but B1107-501-1123B's was read from its build's HmiMain, nothing copied from another build: the signals'
 * vtables (handlers: word 8, "tell me of changes": word 15, "add to a proxy": word 5); the proxy getter (the short function
 * that asks for proxy 5 and dynamic_casts it to CPxyVehicle); where the signals sit (CPxyVehicle's constructor, which also
 * adds function 551 at the beam's place and, on some car codings, 0xc31 at the day / night one); where the values sit (the
 * fields each handler decodes into); the valid word (the handler's setValid(this, 0 / 1)); CSvcFunctionProxy's address /
 * open and send (by its assertion texts); the proxy's state and sink words (as "tell me of changes" and address / open
 * read them). The fingerprint of each function (dark_fnv over its code up to its rts, literals not included) is compared
 * at run time: a build whose code differs gets no car signals.
 *
 * The places differ between builds: day / night at +12812 in B1107 / B1203, +12520 in B1103, +12244 in B1009, +11824 in
 * B1003 (the beam 8 lower there, at +3556), and B0909-500-0920E has its own layout (larger listener lists): signals at
 * +11356 / +39020, values at +440 / +436, the proxy's state at +192 and sink at +156.
 *
 * How the beam is asked for its value (the "Get" carries a u16, 0):
 *   DARK_ASK     HmiMain's own Get of the beam (code[1]: the u16 Get just before the beam's handler).
 *   DARK_MSG     B1009: HmiMain has no Get of the beam's own; the plugin builds it as HmiMain builds its other u16 Gets:
 *                make (code[8]), address with operation 1 (code[9]), the u16 writer (code[1]: message, value, 0, 0xffff),
 *                send (code[10]), end (code[11]).
 *   DARK_STREAM  B1003 / B0909: messages are streams HmiMain allocates: open (code[9]: proxy function, &stream, operation),
 *                the u16 writer (code[1]), send (code[10], which frees it); code[8] and code[11] are 0.
 * Day / night's Get has no parameter: DARK_ASK / DARK_MSG make, address, send, end; DARK_STREAM open, send. */
#ifndef CPL_DARK_BUILDS_H
#define CPL_DARK_BUILDS_H
#include "dark_mode.h"

enum { DARK_ASK = 0, DARK_MSG = 1, DARK_STREAM = 2 };
/* code[]: 0 the proxy getter, 1 the beam's Get or the u16 writer (see the mode), 2 the beam's handler, 3 the valid getter,
 * 4 "tell me of changes", 5 day / night's handler, 6 add a function to a proxy, 7 the signals' vtable word 5 (6 calls it),
 * 8 make a message, 9 address a message / open a stream, 10 send it, 11 end a message. */
enum { DARK_CODE_N = 12 };
struct DarkBuild {
    const char* profile;                   /* as in kIbaProfiles */
    const DarkCode* code;                  /* DARK_CODE_N; an entry with at 0 is not used in this mode */
    unsigned beam, day;                    /* the two signals in the vehicle proxy */
    unsigned beam_value, day_value;        /* each signal's value (an int) in it */
    unsigned pxy_state;                    /* the proxy's state: connected when it is state_on (0: when it is not 0) */
    int state_on;
    unsigned pxy_sink;                     /* the proxy's sink: no messages without one */
    int mode;                              /* DARK_ASK, DARK_MSG, DARK_STREAM */
};

/* B1107-501-1123B Build 14: from PR #12, tested in a car. No HmiMain of this build was at hand to read the row from;
 * its fingerprints are those of B1107-501-1123L's code, and its places (3564 / 12812, 128 / 124, 88 / 52) those PR #12
 * used, which every B1107 build read has too. */
static const DarkCode kDarkCode1123B[] = {
    {0x08cc6460UL, 0x3a, 0x983eb645u},    /* proxy getter */
    {0x08cc794cUL, 0x78, 0x163c6e6cu},    /* beam: its own Get */
    {0x08cc79e4UL, 0xc2, 0xa56a334bu},    /* beam handler: u16 at +124, the beam at +128 */
    {0x08d19ea4UL, 0x12, 0xbfdf614bu},    /* valid getter: int at +100 */
    {0x08d1a228UL, 0x128, 0xed471da6u},   /* tell me of changes (vtable word 15) */
    {0x08cced9cUL, 0x84, 0x00dfd11du},    /* day handler: at +124 */
    {0x08d19d40UL, 0x16, 0x6c3f4727u},    /* add a function to a proxy */
    {0x08d190d8UL, 0x56, 0x7cdc3760u},    /* its vtable word 5 */
    {0x08d1e904UL, 0x2a, 0x8bc69e75u},    /* message: make */
    {0x08d1a3a8UL, 0xc2, 0xa4112d55u},    /* message: address */
    {0x08d1a490UL, 0xa6, 0xe98ef3e2u},    /* message: send */
    {0x0820cac0UL, 0x14, 0xed2848d2u},    /* message: end */
};
/* B1107-501-1123L Build 32 - Rev:66473(+LC) */
static const DarkCode kDarkCode1123L[] = {
    {0x08cc72e8UL, 0x3a, 0x983eb645u},    /* proxy getter */
    {0x08cc87d4UL, 0x78, 0x163c6e6cu},    /* beam: its own Get (mode 0) / the u16 writer (1, 2) */
    {0x08cc886cUL, 0xc2, 0xa56a334bu},    /* beam handler (vtable word 8) */
    {0x08d1ae64UL, 0x12, 0xbfdf614bu},    /* valid getter */
    {0x08d1b1e8UL, 0x128, 0xed471da6u},   /* tell me of changes (vtable word 15) */
    {0x08ccfc24UL, 0x82, 0x77f3c29cu},    /* day handler (vtable word 8) */
    {0x08d1ad00UL, 0x16, 0x6c3f4727u},    /* add a function to a proxy */
    {0x08d1a098UL, 0x56, 0x7cdc3760u},    /* its vtable word 5 */
    {0x08d1f8c4UL, 0x2a, 0x8bc69e75u},    /* message: make */
    {0x08d1b368UL, 0xc2, 0xa4112d55u},    /* message: address / stream: open */
    {0x08d1b450UL, 0xa6, 0xe98ef3e2u},    /* message / stream: send */
    {0x0820cbe0UL, 0x14, 0xed2848d2u},    /* message: end */
};
/* B1107-501-1121A Build 11 - Rev:58135(+LC) */
static const DarkCode kDarkCode1121A[] = {
    {0x08cc643cUL, 0x3a, 0x983eb645u},    /* proxy getter */
    {0x08cc7928UL, 0x78, 0x163c6e6cu},    /* beam: its own Get (mode 0) / the u16 writer (1, 2) */
    {0x08cc79c0UL, 0xc2, 0xa56a334bu},    /* beam handler (vtable word 8) */
    {0x08d19e80UL, 0x12, 0xbfdf614bu},    /* valid getter */
    {0x08d1a204UL, 0x128, 0xed471da6u},   /* tell me of changes (vtable word 15) */
    {0x08cced78UL, 0x82, 0x77f3c29cu},    /* day handler (vtable word 8) */
    {0x08d19d1cUL, 0x16, 0x6c3f4727u},    /* add a function to a proxy */
    {0x08d190b4UL, 0x56, 0x7cdc3760u},    /* its vtable word 5 */
    {0x08d1e8e0UL, 0x2a, 0x8bc69e75u},    /* message: make */
    {0x08d1a384UL, 0xc2, 0xa4112d55u},    /* message: address / stream: open */
    {0x08d1a46cUL, 0xa6, 0xe98ef3e2u},    /* message / stream: send */
    {0x0820cac0UL, 0x14, 0xed2848d2u},    /* message: end */
};
/* B1107-501-1123S Build 46 - Rev:76617 */
static const DarkCode kDarkCode1123S[] = {
    {0x08cc76f0UL, 0x3a, 0x983eb645u},    /* proxy getter */
    {0x08cc8bdcUL, 0x78, 0x163c6e6cu},    /* beam: its own Get (mode 0) / the u16 writer (1, 2) */
    {0x08cc8c74UL, 0xc2, 0xa56a334bu},    /* beam handler (vtable word 8) */
    {0x08d1b26cUL, 0x12, 0xbfdf614bu},    /* valid getter */
    {0x08d1b5f0UL, 0x128, 0xed471da6u},   /* tell me of changes (vtable word 15) */
    {0x08cd002cUL, 0x82, 0x77f3c29cu},    /* day handler (vtable word 8) */
    {0x08d1b108UL, 0x16, 0x6c3f4727u},    /* add a function to a proxy */
    {0x08d1a4a0UL, 0x56, 0x7cdc3760u},    /* its vtable word 5 */
    {0x08d1fcccUL, 0x2a, 0x8bc69e75u},    /* message: make */
    {0x08d1b770UL, 0xc2, 0xa4112d55u},    /* message: address / stream: open */
    {0x08d1b858UL, 0xa6, 0xe98ef3e2u},    /* message / stream: send */
    {0x0820cc80UL, 0x14, 0xed2848d2u},    /* message: end */
};
/* B1103-500-1048A Build 43 - Rev:50823(+LC) */
static const DarkCode kDarkCode1048A[] = {
    {0x08ca042cUL, 0x3a, 0x983eb645u},    /* proxy getter */
    {0x08ca1918UL, 0x78, 0x163c6e6cu},    /* beam: its own Get (mode 0) / the u16 writer (1, 2) */
    {0x08ca19b0UL, 0xc2, 0xa56a334bu},    /* beam handler (vtable word 8) */
    {0x08cf190cUL, 0x12, 0xbfdf614bu},    /* valid getter */
    {0x08cf1c90UL, 0x128, 0xed471da6u},   /* tell me of changes (vtable word 15) */
    {0x08ca8534UL, 0x82, 0x77f3c29cu},    /* day handler (vtable word 8) */
    {0x08cf17a8UL, 0x16, 0x6c3f4727u},    /* add a function to a proxy */
    {0x08cf0b40UL, 0x56, 0x7cdc3760u},    /* its vtable word 5 */
    {0x08cf6354UL, 0x2a, 0x8bc69e75u},    /* message: make */
    {0x08cf1e10UL, 0xc2, 0xa4112d55u},    /* message: address / stream: open */
    {0x08cf1ef8UL, 0xa6, 0xe98ef3e2u},    /* message / stream: send */
    {0x08205a84UL, 0x14, 0xed2848d2u},    /* message: end */
};
/* B1009-500-1019C Build 91 - Rev:41787(+LC) */
static const DarkCode kDarkCode1019C[] = {
    {0x08bd3cacUL, 0x3a, 0x983eb645u},    /* proxy getter */
    {0x08c20d60UL, 0x4e, 0xc84a825au},    /* beam: its own Get (mode 0) / the u16 writer (1, 2) */
    {0x08bd4e90UL, 0xc2, 0xa56a334bu},    /* beam handler (vtable word 8) */
    {0x08c1cd54UL, 0x12, 0xbfdf614bu},    /* valid getter */
    {0x08c1d0d8UL, 0x126, 0xb9be9347u},   /* tell me of changes (vtable word 15) */
    {0x08bda40cUL, 0x82, 0x77f3c29cu},    /* day handler (vtable word 8) */
    {0x08c1cbe4UL, 0x16, 0x6c3f4727u},    /* add a function to a proxy */
    {0x08c1bf84UL, 0x56, 0x7cdc3760u},    /* its vtable word 5 */
    {0x08c216b4UL, 0x2a, 0x8bc69e75u},    /* message: make */
    {0x08c1d258UL, 0xc2, 0xa4112d55u},    /* message: address / stream: open */
    {0x08c1d340UL, 0xa6, 0xe98ef3e2u},    /* message / stream: send */
    {0x081cb18cUL, 0x14, 0xed2848d2u},    /* message: end */
};
/* B1203-490-1135A Build 68 - Rev:63523(+LC) */
static const DarkCode kDarkCode1135A[] = {
    {0x08cd1f88UL, 0x3a, 0x983eb645u},    /* proxy getter */
    {0x08cd3474UL, 0x78, 0x163c6e6cu},    /* beam: its own Get (mode 0) / the u16 writer (1, 2) */
    {0x08cd350cUL, 0xc2, 0xa56a334bu},    /* beam handler (vtable word 8) */
    {0x08d25d0cUL, 0x12, 0xbfdf614bu},    /* valid getter */
    {0x08d26090UL, 0x128, 0xed471da6u},   /* tell me of changes (vtable word 15) */
    {0x08cda8c4UL, 0x82, 0x77f3c29cu},    /* day handler (vtable word 8) */
    {0x08d25ba8UL, 0x16, 0x6c3f4727u},    /* add a function to a proxy */
    {0x08d24f40UL, 0x56, 0x7cdc3760u},    /* its vtable word 5 */
    {0x08d2a76cUL, 0x2a, 0x8bc69e75u},    /* message: make */
    {0x08d26210UL, 0xc2, 0xa4112d55u},    /* message: address / stream: open */
    {0x08d262f8UL, 0xa6, 0xe98ef3e2u},    /* message / stream: send */
    {0x0820ee74UL, 0x14, 0xed2848d2u},    /* message: end */
};
/* B1203-490-1143A Build 72 - Rev:66393(+LC) */
static const DarkCode kDarkCode1143A[] = {
    {0x08cd2a4cUL, 0x3a, 0x983eb645u},    /* proxy getter */
    {0x08cd3f38UL, 0x78, 0x163c6e6cu},    /* beam: its own Get (mode 0) / the u16 writer (1, 2) */
    {0x08cd3fd0UL, 0xc2, 0xa56a334bu},    /* beam handler (vtable word 8) */
    {0x08d267d0UL, 0x12, 0xbfdf614bu},    /* valid getter */
    {0x08d26b54UL, 0x128, 0xed471da6u},   /* tell me of changes (vtable word 15) */
    {0x08cdb388UL, 0x82, 0x77f3c29cu},    /* day handler (vtable word 8) */
    {0x08d2666cUL, 0x16, 0x6c3f4727u},    /* add a function to a proxy */
    {0x08d25a04UL, 0x56, 0x7cdc3760u},    /* its vtable word 5 */
    {0x08d2b230UL, 0x2a, 0x8bc69e75u},    /* message: make */
    {0x08d26cd4UL, 0xc2, 0xa4112d55u},    /* message: address / stream: open */
    {0x08d26dbcUL, 0xa6, 0xe98ef3e2u},    /* message / stream: send */
    {0x0820ef34UL, 0x14, 0xed2848d2u},    /* message: end */
};
/* B1107-501-1123C Build 15 - Rev:60473(+LC) */
static const DarkCode kDarkCode1123C[] = {
    {0x08cc6b20UL, 0x3a, 0x983eb645u},    /* proxy getter */
    {0x08cc800cUL, 0x78, 0x163c6e6cu},    /* beam: its own Get (mode 0) / the u16 writer (1, 2) */
    {0x08cc80a4UL, 0xc2, 0xa56a334bu},    /* beam handler (vtable word 8) */
    {0x08d1a564UL, 0x12, 0xbfdf614bu},    /* valid getter */
    {0x08d1a8e8UL, 0x128, 0xed471da6u},   /* tell me of changes (vtable word 15) */
    {0x08ccf45cUL, 0x82, 0x77f3c29cu},    /* day handler (vtable word 8) */
    {0x08d1a400UL, 0x16, 0x6c3f4727u},    /* add a function to a proxy */
    {0x08d19798UL, 0x56, 0x7cdc3760u},    /* its vtable word 5 */
    {0x08d1efc4UL, 0x2a, 0x8bc69e75u},    /* message: make */
    {0x08d1aa68UL, 0xc2, 0xa4112d55u},    /* message: address / stream: open */
    {0x08d1ab50UL, 0xa6, 0xe98ef3e2u},    /* message / stream: send */
    {0x0820cac0UL, 0x14, 0xed2848d2u},    /* message: end */
};
/* B1203-490-1215A Build 105 - Rev:76583 */
static const DarkCode kDarkCode1215A[] = {
    {0x08cd30c4UL, 0x3a, 0x983eb645u},    /* proxy getter */
    {0x08cd45b0UL, 0x78, 0x163c6e6cu},    /* beam: its own Get (mode 0) / the u16 writer (1, 2) */
    {0x08cd4648UL, 0xc2, 0xa56a334bu},    /* beam handler (vtable word 8) */
    {0x08d26e48UL, 0x12, 0xbfdf614bu},    /* valid getter */
    {0x08d271ccUL, 0x128, 0xed471da6u},   /* tell me of changes (vtable word 15) */
    {0x08cdba00UL, 0x82, 0x77f3c29cu},    /* day handler (vtable word 8) */
    {0x08d26ce4UL, 0x16, 0x6c3f4727u},    /* add a function to a proxy */
    {0x08d2607cUL, 0x56, 0x7cdc3760u},    /* its vtable word 5 */
    {0x08d2b8a8UL, 0x2a, 0x8bc69e75u},    /* message: make */
    {0x08d2734cUL, 0xc2, 0xa4112d55u},    /* message: address / stream: open */
    {0x08d27434UL, 0xa6, 0xe98ef3e2u},    /* message / stream: send */
    {0x0820eff4UL, 0x14, 0xed2848d2u},    /* message: end */
};
/* B1107-501-1121A Build 12 - Rev:58135(+LC) */
static const DarkCode kDarkCodeL5_1121A[] = {
    {0x08cc0044UL, 0x3a, 0x983eb645u},    /* proxy getter */
    {0x08cc1530UL, 0x78, 0x163c6e6cu},    /* beam: its own Get (mode 0) / the u16 writer (1, 2) */
    {0x08cc15c8UL, 0xc2, 0xa56a334bu},    /* beam handler (vtable word 8) */
    {0x08d13a88UL, 0x12, 0xbfdf614bu},    /* valid getter */
    {0x08d13e0cUL, 0x128, 0xed471da6u},   /* tell me of changes (vtable word 15) */
    {0x08cc8980UL, 0x82, 0x77f3c29cu},    /* day handler (vtable word 8) */
    {0x08d13924UL, 0x16, 0x6c3f4727u},    /* add a function to a proxy */
    {0x08d12cbcUL, 0x56, 0x7cdc3760u},    /* its vtable word 5 */
    {0x08d184e8UL, 0x2a, 0x8bc69e75u},    /* message: make */
    {0x08d13f8cUL, 0xc2, 0xa4112d55u},    /* message: address / stream: open */
    {0x08d14074UL, 0xa6, 0xe98ef3e2u},    /* message / stream: send */
    {0x0820c380UL, 0x14, 0xed2848d2u},    /* message: end */
};
/* B1203-490-1207A Build 77 - Rev:72932 */
static const DarkCode kDarkCodeL5_1207A[] = {
    {0x08cccaf0UL, 0x3a, 0x983eb645u},    /* proxy getter */
    {0x08ccdfdcUL, 0x78, 0x163c6e6cu},    /* beam: its own Get (mode 0) / the u16 writer (1, 2) */
    {0x08cce074UL, 0xc2, 0xa56a334bu},    /* beam handler (vtable word 8) */
    {0x08d20874UL, 0x12, 0xbfdf614bu},    /* valid getter */
    {0x08d20bf8UL, 0x128, 0xed471da6u},   /* tell me of changes (vtable word 15) */
    {0x08cd542cUL, 0x82, 0x77f3c29cu},    /* day handler (vtable word 8) */
    {0x08d20710UL, 0x16, 0x6c3f4727u},    /* add a function to a proxy */
    {0x08d1faa8UL, 0x56, 0x7cdc3760u},    /* its vtable word 5 */
    {0x08d252d4UL, 0x2a, 0x8bc69e75u},    /* message: make */
    {0x08d20d78UL, 0xc2, 0xa4112d55u},    /* message: address / stream: open */
    {0x08d20e60UL, 0xa6, 0xe98ef3e2u},    /* message / stream: send */
    {0x0820e8b4UL, 0x14, 0xed2848d2u},    /* message: end */
};
/* B1009-500-1023BJ Build 106 - Rev:43968(+LC) */
static const DarkCode kDarkCode1023BJ[] = {
    {0x08bd38e4UL, 0x3a, 0x983eb645u},    /* proxy getter */
    {0x08c20998UL, 0x4e, 0xc84a825au},    /* beam: its own Get (mode 0) / the u16 writer (1, 2) */
    {0x08bd4ac8UL, 0xc2, 0xa56a334bu},    /* beam handler (vtable word 8) */
    {0x08c1c98cUL, 0x12, 0xbfdf614bu},    /* valid getter */
    {0x08c1cd10UL, 0x126, 0xb9be9347u},   /* tell me of changes (vtable word 15) */
    {0x08bda044UL, 0x82, 0x77f3c29cu},    /* day handler (vtable word 8) */
    {0x08c1c81cUL, 0x16, 0x6c3f4727u},    /* add a function to a proxy */
    {0x08c1bbbcUL, 0x56, 0x7cdc3760u},    /* its vtable word 5 */
    {0x08c212ecUL, 0x2a, 0x8bc69e75u},    /* message: make */
    {0x08c1ce90UL, 0xc2, 0xa4112d55u},    /* message: address / stream: open */
    {0x08c1cf78UL, 0xa6, 0xe98ef3e2u},    /* message / stream: send */
    {0x081cb1c8UL, 0x14, 0xed2848d2u},    /* message: end */
};
/* B1009-500-1023C Build 107 - Rev:43971(+LC) */
static const DarkCode kDarkCode1023C[] = {
    {0x08bd2bfcUL, 0x3a, 0x983eb645u},    /* proxy getter */
    {0x08c1fcb0UL, 0x4e, 0xc84a825au},    /* beam: its own Get (mode 0) / the u16 writer (1, 2) */
    {0x08bd3de0UL, 0xc2, 0xa56a334bu},    /* beam handler (vtable word 8) */
    {0x08c1bca4UL, 0x12, 0xbfdf614bu},    /* valid getter */
    {0x08c1c028UL, 0x126, 0xb9be9347u},   /* tell me of changes (vtable word 15) */
    {0x08bd935cUL, 0x82, 0x77f3c29cu},    /* day handler (vtable word 8) */
    {0x08c1bb34UL, 0x16, 0x6c3f4727u},    /* add a function to a proxy */
    {0x08c1aed4UL, 0x56, 0x7cdc3760u},    /* its vtable word 5 */
    {0x08c20604UL, 0x2a, 0x8bc69e75u},    /* message: make */
    {0x08c1c1a8UL, 0xc2, 0xa4112d55u},    /* message: address / stream: open */
    {0x08c1c290UL, 0xa6, 0xe98ef3e2u},    /* message / stream: send */
    {0x081cafbcUL, 0x14, 0xed2848d2u},    /* message: end */
};
/* B1103-500-1049A Build 44 - Rev:51141(+LC) */
static const DarkCode kDarkCode1049A[] = {
    {0x08ca04f8UL, 0x3a, 0x983eb645u},    /* proxy getter */
    {0x08ca19e4UL, 0x78, 0x163c6e6cu},    /* beam: its own Get (mode 0) / the u16 writer (1, 2) */
    {0x08ca1a7cUL, 0xc2, 0xa56a334bu},    /* beam handler (vtable word 8) */
    {0x08cf19d8UL, 0x12, 0xbfdf614bu},    /* valid getter */
    {0x08cf1d5cUL, 0x128, 0xed471da6u},   /* tell me of changes (vtable word 15) */
    {0x08ca8600UL, 0x82, 0x77f3c29cu},    /* day handler (vtable word 8) */
    {0x08cf1874UL, 0x16, 0x6c3f4727u},    /* add a function to a proxy */
    {0x08cf0c0cUL, 0x56, 0x7cdc3760u},    /* its vtable word 5 */
    {0x08cf6420UL, 0x2a, 0x8bc69e75u},    /* message: make */
    {0x08cf1edcUL, 0xc2, 0xa4112d55u},    /* message: address / stream: open */
    {0x08cf1fc4UL, 0xa6, 0xe98ef3e2u},    /* message / stream: send */
    {0x08205a84UL, 0x14, 0xed2848d2u},    /* message: end */
};
/* B1009-500-1023AJ Build 100 - Rev:42919(+LC) */
static const DarkCode kDarkCode1023AJ[] = {
    {0x08bd38e8UL, 0x3a, 0x983eb645u},    /* proxy getter */
    {0x08c2099cUL, 0x4e, 0xc84a825au},    /* beam: its own Get (mode 0) / the u16 writer (1, 2) */
    {0x08bd4accUL, 0xc2, 0xa56a334bu},    /* beam handler (vtable word 8) */
    {0x08c1c990UL, 0x12, 0xbfdf614bu},    /* valid getter */
    {0x08c1cd14UL, 0x126, 0xb9be9347u},   /* tell me of changes (vtable word 15) */
    {0x08bda048UL, 0x82, 0x77f3c29cu},    /* day handler (vtable word 8) */
    {0x08c1c820UL, 0x16, 0x6c3f4727u},    /* add a function to a proxy */
    {0x08c1bbc0UL, 0x56, 0x7cdc3760u},    /* its vtable word 5 */
    {0x08c212f0UL, 0x2a, 0x8bc69e75u},    /* message: make */
    {0x08c1ce94UL, 0xc2, 0xa4112d55u},    /* message: address / stream: open */
    {0x08c1cf7cUL, 0xa6, 0xe98ef3e2u},    /* message / stream: send */
    {0x081cb1c8UL, 0x14, 0xed2848d2u},    /* message: end */
};
/* B1009-500-1023B Build 103 - Rev:43136(+LC) */
static const DarkCode kDarkCode1023B[] = {
    {0x08bd2c00UL, 0x3a, 0x983eb645u},    /* proxy getter */
    {0x08c1fcb4UL, 0x4e, 0xc84a825au},    /* beam: its own Get (mode 0) / the u16 writer (1, 2) */
    {0x08bd3de4UL, 0xc2, 0xa56a334bu},    /* beam handler (vtable word 8) */
    {0x08c1bca8UL, 0x12, 0xbfdf614bu},    /* valid getter */
    {0x08c1c02cUL, 0x126, 0xb9be9347u},   /* tell me of changes (vtable word 15) */
    {0x08bd9360UL, 0x82, 0x77f3c29cu},    /* day handler (vtable word 8) */
    {0x08c1bb38UL, 0x16, 0x6c3f4727u},    /* add a function to a proxy */
    {0x08c1aed8UL, 0x56, 0x7cdc3760u},    /* its vtable word 5 */
    {0x08c20608UL, 0x2a, 0x8bc69e75u},    /* message: make */
    {0x08c1c1acUL, 0xc2, 0xa4112d55u},    /* message: address / stream: open */
    {0x08c1c294UL, 0xa6, 0xe98ef3e2u},    /* message / stream: send */
    {0x081cafbcUL, 0x14, 0xed2848d2u},    /* message: end */
};
/* B1107-501-1123I Build 23 - Rev:63521(+LC) */
static const DarkCode kDarkCode1123I[] = {
    {0x08cc6d28UL, 0x3a, 0x983eb645u},    /* proxy getter */
    {0x08cc8214UL, 0x78, 0x163c6e6cu},    /* beam: its own Get (mode 0) / the u16 writer (1, 2) */
    {0x08cc82acUL, 0xc2, 0xa56a334bu},    /* beam handler (vtable word 8) */
    {0x08d1a76cUL, 0x12, 0xbfdf614bu},    /* valid getter */
    {0x08d1aaf0UL, 0x128, 0xed471da6u},   /* tell me of changes (vtable word 15) */
    {0x08ccf664UL, 0x82, 0x77f3c29cu},    /* day handler (vtable word 8) */
    {0x08d1a608UL, 0x16, 0x6c3f4727u},    /* add a function to a proxy */
    {0x08d199a0UL, 0x56, 0x7cdc3760u},    /* its vtable word 5 */
    {0x08d1f1ccUL, 0x2a, 0x8bc69e75u},    /* message: make */
    {0x08d1ac70UL, 0xc2, 0xa4112d55u},    /* message: address / stream: open */
    {0x08d1ad58UL, 0xa6, 0xe98ef3e2u},    /* message / stream: send */
    {0x0820cb20UL, 0x14, 0xed2848d2u},    /* message: end */
};
/* B1107-501-1123Q Build 41 - Rev:71363 */
static const DarkCode kDarkCode1123Q[] = {
    {0x08cc76f0UL, 0x3a, 0x983eb645u},    /* proxy getter */
    {0x08cc8bdcUL, 0x78, 0x163c6e6cu},    /* beam: its own Get (mode 0) / the u16 writer (1, 2) */
    {0x08cc8c74UL, 0xc2, 0xa56a334bu},    /* beam handler (vtable word 8) */
    {0x08d1b26cUL, 0x12, 0xbfdf614bu},    /* valid getter */
    {0x08d1b5f0UL, 0x128, 0xed471da6u},   /* tell me of changes (vtable word 15) */
    {0x08cd002cUL, 0x82, 0x77f3c29cu},    /* day handler (vtable word 8) */
    {0x08d1b108UL, 0x16, 0x6c3f4727u},    /* add a function to a proxy */
    {0x08d1a4a0UL, 0x56, 0x7cdc3760u},    /* its vtable word 5 */
    {0x08d1fcccUL, 0x2a, 0x8bc69e75u},    /* message: make */
    {0x08d1b770UL, 0xc2, 0xa4112d55u},    /* message: address / stream: open */
    {0x08d1b858UL, 0xa6, 0xe98ef3e2u},    /* message / stream: send */
    {0x0820cc80UL, 0x14, 0xed2848d2u},    /* message: end */
};
/* B1003-500-0947B Build 51 - Rev:34870(+LC) */
static const DarkCode kDarkCode0947B[] = {
    {0x08a2e230UL, 0x3a, 0x983eb645u},    /* proxy getter */
    {0x08a70e70UL, 0x5e, 0x390fbb3au},    /* beam: its own Get (mode 0) / the u16 writer (1, 2) */
    {0x08a2f4f8UL, 0xd6, 0x6f0eedc0u},    /* beam handler (vtable word 8) */
    {0x08a6cf90UL, 0x12, 0xbfdf614bu},    /* valid getter */
    {0x08a6d314UL, 0x126, 0xa2838ef7u},   /* tell me of changes (vtable word 15) */
    {0x08a3462cUL, 0x92, 0x58aadb0au},    /* day handler (vtable word 8) */
    {0x08a6ce20UL, 0x16, 0x6c3f4727u},    /* add a function to a proxy */
    {0x08a6c138UL, 0x56, 0x7cdc3760u},    /* its vtable word 5 */
    {0x00000000UL, 0x0, 0x00000000u},     /* message: make */
    {0x08a6d494UL, 0xf8, 0xd653f451u},    /* message: address / stream: open */
    {0x08a6d5bcUL, 0xac, 0x3aec479eu},    /* message / stream: send */
    {0x00000000UL, 0x0, 0x00000000u},     /* message: end */
};
/* B0909-500-0920E Build 84 - Rev:29470(+LC) */
static const DarkCode kDarkCode0920E[] = {
    {0x089b0804UL, 0x3a, 0x983eb645u},    /* proxy getter */
    {0x089e9a64UL, 0x5e, 0x390fbb3au},    /* beam: its own Get (mode 0) / the u16 writer (1, 2) */
    {0x089b1b68UL, 0xdc, 0xa69269edu},    /* beam handler (vtable word 8) */
    {0x089e69f4UL, 0x12, 0x33e87c50u},    /* valid getter */
    {0x089e6e38UL, 0x128, 0xfaf3d4ebu},   /* tell me of changes (vtable word 15) */
    {0x089b6f34UL, 0x98, 0xeb464262u},    /* day handler (vtable word 8) */
    {0x089e6878UL, 0x16, 0x6c3f4727u},    /* add a function to a proxy */
    {0x089e5b34UL, 0x56, 0x7cdc3760u},    /* its vtable word 5 */
    {0x00000000UL, 0x0, 0x00000000u},     /* message: make */
    {0x089e6fc0UL, 0xfa, 0x428b8b0cu},    /* message: address / stream: open */
    {0x089e70f0UL, 0xaa, 0x609e44c3u},    /* message / stream: send */
    {0x00000000UL, 0x0, 0x00000000u},     /* message: end */
};
/* B1107-501-1123O Build 38 - Rev:68790(+LC) */
static const DarkCode kDarkCode1123O[] = {
    {0x08cc73d4UL, 0x3a, 0x983eb645u},    /* proxy getter */
    {0x08cc88c0UL, 0x78, 0x163c6e6cu},    /* beam: its own Get (mode 0) / the u16 writer (1, 2) */
    {0x08cc8958UL, 0xc2, 0xa56a334bu},    /* beam handler (vtable word 8) */
    {0x08d1af50UL, 0x12, 0xbfdf614bu},    /* valid getter */
    {0x08d1b2d4UL, 0x128, 0xed471da6u},   /* tell me of changes (vtable word 15) */
    {0x08ccfd10UL, 0x82, 0x77f3c29cu},    /* day handler (vtable word 8) */
    {0x08d1adecUL, 0x16, 0x6c3f4727u},    /* add a function to a proxy */
    {0x08d1a184UL, 0x56, 0x7cdc3760u},    /* its vtable word 5 */
    {0x08d1f9b0UL, 0x2a, 0x8bc69e75u},    /* message: make */
    {0x08d1b454UL, 0xc2, 0xa4112d55u},    /* message: address / stream: open */
    {0x08d1b53cUL, 0xa6, 0xe98ef3e2u},    /* message / stream: send */
    {0x0820cbe0UL, 0x14, 0xed2848d2u},    /* message: end */
};
/* B1003-500-0947D Build 53 - Rev:39355 */
static const DarkCode kDarkCode0947D[] = {
    {0x08a2e24cUL, 0x3a, 0x983eb645u},    /* proxy getter */
    {0x08a70e8cUL, 0x5e, 0x390fbb3au},    /* beam: its own Get (mode 0) / the u16 writer (1, 2) */
    {0x08a2f514UL, 0xd6, 0x6f0eedc0u},    /* beam handler (vtable word 8) */
    {0x08a6cfacUL, 0x12, 0xbfdf614bu},    /* valid getter */
    {0x08a6d330UL, 0x126, 0xa2838ef7u},   /* tell me of changes (vtable word 15) */
    {0x08a34648UL, 0x92, 0x58aadb0au},    /* day handler (vtable word 8) */
    {0x08a6ce3cUL, 0x16, 0x6c3f4727u},    /* add a function to a proxy */
    {0x08a6c154UL, 0x56, 0x7cdc3760u},    /* its vtable word 5 */
    {0x00000000UL, 0x0, 0x00000000u},     /* message: make */
    {0x08a6d4b0UL, 0xf8, 0xd653f451u},    /* message: address / stream: open */
    {0x08a6d5d8UL, 0xac, 0x3aec479eu},    /* message / stream: send */
    {0x00000000UL, 0x0, 0x00000000u},     /* message: end */
};
/* B1203-490-1203A (Build 100): CIC_L6_1203_Release B1203-490-1203A Build 100 - Rev:71366(+LC) */
static const DarkCode kDarkCode1203A[] = {
    {0x08cd2e70UL, 0x3a, 0x983eb645u},    /* proxy getter */
    {0x08cd435cUL, 0x78, 0x163c6e6cu},    /* beam: its own Get (mode 0) / the u16 writer (1, 2) */
    {0x08cd43f4UL, 0xc2, 0xa56a334bu},    /* beam handler (vtable word 8) */
    {0x08d26bf4UL, 0x12, 0xbfdf614bu},    /* valid getter */
    {0x08d26f78UL, 0x128, 0xed471da6u},   /* tell me of changes (vtable word 15) */
    {0x08cdb7acUL, 0x82, 0x77f3c29cu},    /* day handler (vtable word 8) */
    {0x08d26a90UL, 0x16, 0x6c3f4727u},    /* add a function to a proxy */
    {0x08d25e28UL, 0x56, 0x7cdc3760u},    /* its vtable word 5 */
    {0x08d2b654UL, 0x2a, 0x8bc69e75u},    /* message: make */
    {0x08d270f8UL, 0xc2, 0xa4112d55u},    /* message: address / stream: open */
    {0x08d271e0UL, 0xa6, 0xe98ef3e2u},    /* message / stream: send */
    {0x0820eff4UL, 0x14, 0xed2848d2u},    /* message: end */
};
static DarkBuild kDarkBuilds[] = {
    {"9283417A (E9x)", kDarkCode1123L, 3564, 12812, 128, 124, 88, 2, 52, 0},
    {"B1107-501-1121A (E60 LCI)", kDarkCode1121A, 3564, 12812, 128, 124, 88, 2, 52, 0},
    {"B1107-501-1123S (F30 Rev 76617)", kDarkCode1123S, 3564, 12812, 128, 124, 88, 2, 52, 0},
    {"B1103-500-1048A (E9x LCI, C16A)", kDarkCode1048A, 3564, 12520, 128, 124, 88, 2, 52, 0},
    {"B1107-501-1123B (F10 1107)", kDarkCode1123B, 3564, 12812, 128, 124, 88, 2, 52, 0},
    {"B1009-500-1019C (US E9x, Build 91)", kDarkCode1019C, 3564, 12244, 128, 124, 88, 2, 52, 1},
    {"B1203-490-1135A (9278067A, China)", kDarkCode1135A, 3564, 12812, 128, 124, 88, 2, 52, 0},
    {"B1203-490-1143A (E89 China)", kDarkCode1143A, 3564, 12812, 128, 124, 88, 2, 52, 0},
    {"B1107-501-1123C (F-series Japan)", kDarkCode1123C, 3564, 12812, 128, 124, 88, 2, 52, 0},
    {"B1203-490-1215A (F-series China)", kDarkCode1215A, 3564, 12812, 128, 124, 88, 2, 52, 0},
    {"L5 B1107-501-1121A (Rolls-Royce)", kDarkCodeL5_1121A, 3564, 12812, 128, 124, 88, 2, 52, 0},
    {"L5 B1203-490-1207A (Rolls-Royce China)", kDarkCodeL5_1207A, 3564, 12812, 128, 124, 88, 2, 52, 0},
    {"B1009-500-1023BJ (Build 106)", kDarkCode1023BJ, 3564, 12244, 128, 124, 88, 2, 52, 1},
    {"B1009-500-1023C (Build 107)", kDarkCode1023C, 3564, 12244, 128, 124, 88, 2, 52, 1},
    {"B1103-500-1049A (Build 44)", kDarkCode1049A, 3564, 12520, 128, 124, 88, 2, 52, 0},
    {"B1009-500-1023AJ (Build 100)", kDarkCode1023AJ, 3564, 12244, 128, 124, 88, 2, 52, 1},
    {"B1009-500-1023B (Build 103)", kDarkCode1023B, 3564, 12244, 128, 124, 88, 2, 52, 1},
    {"B1107-501-1123I (Build 23)", kDarkCode1123I, 3564, 12812, 128, 124, 88, 2, 52, 0},
    {"B1107-501-1123Q (Build 41)", kDarkCode1123Q, 3564, 12812, 128, 124, 88, 2, 52, 0},
    {"B1003-500-0947B (Build 51)", kDarkCode0947B, 3556, 11824, 128, 124, 88, 0, 52, 2},
    {"B0909-500-0920E (Build 84)", kDarkCode0920E, 11356, 39020, 440, 436, 192, 0, 156, 2},
    {"B1107-501-1123O (Build 38)", kDarkCode1123O, 3564, 12812, 128, 124, 88, 2, 52, 0},
    {"B1003-500-0947D (Build 53)", kDarkCode0947D, 3556, 11824, 128, 124, 88, 0, 52, 2},
    {"B1203-490-1203A (Build 100)", kDarkCode1203A, 3564, 12812, 128, 124, 88, 2, 52, 0},
};
#endif
