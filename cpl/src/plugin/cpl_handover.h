/* cdc_handover.on: the CD changer source belongs to another CarPlay box (Mr12Volt's MOST box shows itself to the CIC as
 * a CD changer). Picking it in the CIC ends our session, as Disconnect does, a call included: the phone keeps one CarPlay
 * session, and during a call our microphone and speech connection (0x31) would otherwise stay up over the box's sound.
 *
 * Only a pick counts: the source newly in the connection table while our picture has been on screen in this session, and
 * ours (0x80) gone from it. A CD changer that was there before (the CIC brings its last source back at boot) ends nothing.
 *
 * Plain logic, no HmiMain: HMI thread only. */
#ifndef CPL_HANDOVER_H
#define CPL_HANDOVER_H

typedef struct CplHandover {
    int known;    /* the table was read at least once */
    int listed;   /* the CD changer was in it then */
    int picked;   /* it came in during our session: waits for 0x80 to go */
} CplHandover;

/* cdc, ours: in the connection table 1, not 0, table not readable -1. session: runs and its picture was on screen.
 * 1 once for each pick: end the session. */
static int cpl_handover_seen(CplHandover* h, int cdc, int ours, int session) {
    if (cdc < 0 || ours < 0) return 0;
    if (cdc && h->known && !h->listed) h->picked = session;
    if (!cdc || !session) h->picked = 0;
    h->known = 1; h->listed = cdc;
    if (!h->picked || ours) return 0;
    h->picked = 0;
    return 1;
}
#endif
