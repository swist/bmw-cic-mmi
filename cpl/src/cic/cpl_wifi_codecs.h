/* The codecs music is offered in over Wi-Fi: the set ticked on Settings' "Wi-Fi codecs" page (cpl_hmi.cpp), read by
 * offer_codecs (cicplay.c) at each Connect. A file only says what differs from the default, AAC-LC and LPCM:
 * CPL_WIFI_PCM_ON (no AAC-LC), CPL_WIFI_ALAC_ON (ALAC too), CPL_WIFI_LPCM_OFF (no LPCM). C and C++. */
#ifndef CPL_WIFI_CODECS_H
#define CPL_WIFI_CODECS_H

#include <unistd.h>
#include "cpl_paths.h"

enum { CPL_CODEC_AAC = 1, CPL_CODEC_ALAC = 2, CPL_CODEC_LPCM = 4, CPL_CODECS = 3 };

/* An empty set is AAC-LC: there is always something the phone can take. */
static inline int cpl_codecs_fix(int set) { return set ? set : CPL_CODEC_AAC; }

static inline int cpl_codecs_read(void) {
    return cpl_codecs_fix((access(CPL_WIFI_PCM_ON, 0) == 0 ? 0 : CPL_CODEC_AAC) |
                          (access(CPL_WIFI_ALAC_ON, 0) == 0 ? CPL_CODEC_ALAC : 0) |
                          (access(CPL_WIFI_LPCM_OFF, 0) == 0 ? 0 : CPL_CODEC_LPCM));
}
#endif
