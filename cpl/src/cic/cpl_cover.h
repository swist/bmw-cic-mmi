/*
 * The cover of the track that plays, for the split screen's entertainment page (plugin/cpl_meta_hmi.cpp).
 *
 * The iPhone sends it over iAP2's file transfer as a JPEG, only if asked for (iap2_build_subscription): about 100 KB a
 * track, which on wireless shares the link with the music. So it is asked for with split.on only, and not with
 * cover.off. The track (cpl_meta.h) names its cover by the transfer's id, which comes before or after the file.
 */
#ifndef CPL_COVER_H
#define CPL_COVER_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A picture in the raw form HmiMain's loader reads (its stream format 4): a 16-byte header {'D','M', width, height, 0, 0
 * as little-endian 16 bits, 4 unused, 7 (24 bit), 0}, then rows of R, G, B without padding. */
#define CPL_COVER_HEADER 16
struct cpl_cover_image {
    unsigned serial;          /* cpl_cover_serial's */
    unsigned short w, h;
    size_t len;               /* of data: CPL_COVER_HEADER + w * h * 3 */
    unsigned char data[4];    /* more follow: one block, free() it */
};

/* 1 if the covers are to be asked for; read at each call. */
int cpl_cover_wanted(void);

/* iap2_callbacks.on_artwork's work, any thread: copies the file. len 0: there is none under this id any more. */
void cpl_cover_put(int transfer_id, const uint8_t *data, size_t len);
/* The phone is gone, and its ids with it. */
void cpl_cover_clear(void);

/* A number for the file held under this id, new with each file; 0: none. */
unsigned cpl_cover_serial(int transfer_id);
/* Decodes that file into box x box pixels, its shape kept, black beside one that is not square: HmiMain remembers the
 * size of the first picture it loads under an id. 0: not held any more, or not a picture. Takes a few
 * tenths of a second: on a thread of its own, at a lower priority meanwhile. */
struct cpl_cover_image *cpl_cover_render(unsigned serial, unsigned box);

#ifdef __cplusplus
}
#endif

#endif
