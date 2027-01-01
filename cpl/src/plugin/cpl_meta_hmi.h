/* cpl_meta_hmi.h: CarPlay's now-playing track in HmiMain's own displays.
 *
 * While CarPlay's sound is the current entertainment source (connection 0x80, HmiMain source 17, "AUX"):
 *   - the artist, album and title of the track the phone reports (cpl_meta.h) are the lines of the entertainment
 *     details page in the split screen (CMainMenuEntertainmentSplitscreenController), as for an iPod; a line without
 *     text is hidden; where the cover of the track is there (cpl_cover.h) and the build's row has what it takes, that
 *     cover with artist and title under it, in the label HmiMain keeps for an iPod's;
 *   - the multimedia status bar of the central display shows the title of the track that plays, or "CarPlay" while none
 *     does (the text CMultimediaStatusbar::updateAuxInFront sets), beside CarPlay's icon; in a build that cannot give
 *     it room there without an icon, beside which it would be cut.
 * When CarPlay's sound stops (for the page also: the phone sends no track), what HmiMain had there is put back.
 *
 * Everything is called on the thread that owns it: the page and the status bar on the HMI thread, through that
 * ProcUnit's executor. A poll thread of its own reads the track every 500 ms.
 *
 * Builds: a table in cpl_meta_hmi.cpp, one row per CIC version, chosen by the HmiMain profile the plugin selected
 * (iba_profiles.h). A build without a row logs that it is not supported and does nothing; one whose row has no
 * entertainment page leaves that page to BMW. Every object reached is
 * checked against its class's vtable before anything is called on it. */
#ifndef CPL_META_HMI_H
#define CPL_META_HMI_H

struct cpl_now_playing;
struct cpl_cover_image;

struct CplMetaHmiHost {
    const char* profile;                   /* name of the HmiMain profile in use, 0 = none matched */
    unsigned long (*xlat)(unsigned long);  /* an address of the base build (iba_profiles.h) -> this build */
    void* hmi_pu;                          /* the HMI ProcUnit (the plugin's) and its executor's offset */
    unsigned hmi_exec_off;
    int (*log)(const char*);
    int (*spawn)(void* (*)(void*));        /* starts a detached thread, 0 = ok */
    void (*sleep_ms)(unsigned);
    int (*now_playing)(struct cpl_now_playing*);  /* cpl_meta_get_now_playing */
    int (*audio_ours)(void);               /* 1 while CarPlay holds its sound connection (0x80) */
    int (*picture_on)(void);               /* 1 while CarPlay's picture is on the screen; may be 0 (no redraw) */
    unsigned long (*icon)(int text_width); /* cpl_hmi_host's; 0: no icon */
    unsigned (*cover_serial)(int artwork_id);   /* cpl_cover_serial, cpl_cover_render; 0: no covers */
    struct cpl_cover_image* (*cover_render)(unsigned serial, unsigned box);
};

/* Called once on the HMI thread after the plugin found its HmiMain profile and ProcUnit. Copies *host. */
void cpl_meta_hmi_start(const CplMetaHmiHost* host);
/* Plugin destroyed (HMI thread): what was written is put back, the poll thread ends. */
void cpl_meta_hmi_stop(void);

/* Pure helper, exposed for the host tests. */
/* UTF-8 -> UTF-16 (code points above U+FFFF and malformed bytes become '?'); at most cap - 1 units, NUL-terminated.
 * Returns the number of units. */
unsigned cpl_meta_utf16(const char* utf8, unsigned short* out, unsigned cap);

#endif
