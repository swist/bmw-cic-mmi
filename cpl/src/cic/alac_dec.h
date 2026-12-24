/* ALAC decoder: one packet of CarPlay's lossless media in (stream 102 over Wi-Fi), interleaved native S16 out. 16 bit, mono
 * or stereo. All in integers and without a division (no libgcc helpers); each packet stands alone, so nothing has to be
 * reset after a loss.
 * One instance per stream; not thread safe. */
#ifndef CIC_ALAC_DEC_H
#define CIC_ALAC_DEC_H

#include <stddef.h>
#include <stdint.h>

#define ALAC_DEC_FRAMES 352            /* PCM frames per packet, AirPlay's, unless SETUP says another number */
#define ALAC_DEC_FRAMES_MAX 4096       /* the most a packet may hold (ALAC's own default) */

struct alac_dec;

/* frames: PCM frames of a packet that does not say it is a short one. NULL: more than ALAC_DEC_FRAMES_MAX of them or none,
 * not 1 or 2 channels, or no memory. */
struct alac_dec *alac_dec_open(int channels, int frames);

/* The open's frames. */
int alac_dec_frames(const struct alac_dec *d);

/* Decodes one packet. Returns the PCM frames in *pcm (interleaved, the open's channel count, valid until the next
 * call); < 0: the packet is damaged, nothing decoded. */
int alac_dec_run(struct alac_dec *d, const uint8_t *packet, size_t len, const int16_t **pcm);

/* Stands in for one lost packet, as long as the last one: the last sample fades out, then silence. The next good packet
 * fades in. Same return as alac_dec_run. */
int alac_dec_conceal(struct alac_dec *d, const int16_t **pcm);

/* Why the last alac_dec_run returned < 0. */
const char *alac_dec_error(const struct alac_dec *d);

void alac_dec_close(struct alac_dec *d);

#endif
