/* The "Speech volume" setting (CPL_VOICEGAIN_TXT): dB added to CarPlay's prompts and Siri, in steps. Shared by voice_qnx.c,
 * which applies it (voice_gain.h), and cpl_hmi.cpp, which shows and changes it. No includes: cpl_hmi.cpp declares the libc
 * functions it uses itself on QNX. */
#ifndef VOICE_GAIN_DB_H
#define VOICE_GAIN_DB_H

#define VG_DB_DEFAULT 6
#define VG_DB_STEP 3
#define VG_DB_MAX 9

/* The file's first n bytes -> dB, down to a step. No number there (or no file: n 0): the default. */
static int vg_db_of(const char *t, int n)
{
    int i = 0, db = 0;
    if (n < 1 || t[0] < '0' || t[0] > '9')
        return VG_DB_DEFAULT;
    for (; i < n && t[i] >= '0' && t[i] <= '9' && db <= VG_DB_MAX; i++)
        db = db * 10 + (t[i] - '0');
    return db > VG_DB_MAX ? VG_DB_MAX : db - db % VG_DB_STEP;
}

#endif
