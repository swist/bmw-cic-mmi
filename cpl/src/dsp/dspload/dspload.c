/* dspload: helper for the DM642 video DSP and the installer.
 *
 *   dspload patch <out> [<blob>|-]
 *                              read the car's own DSP image, check it is the known
 *                              version, write a copy with the 800-px patch to <out>
 *                              (and the H.264 blob: <blob>, none with "-", else BLOB if installed)
 *   dspload on <patched>       pathmgr_symlink(patched -> original) + DSP reboot
 *                              (a link to another image is removed first); nothing if linked already
 *   dspload force <patched>    as on, also when the link is there already: the link is made again and the
 *                              DSP rebooted exactly once (a DSP left stuck, or a reboot that failed)
 *   dspload off                remove the link + DSP reboot (stock image)
 *   dspload release <patched>  remove the link only if it is to <patched>; no DSP reboot (the
 *                              DSP keeps running what it loaded; its next reboot loads stock)
 *   dspload linked <patched>   exit 0 if the link is active and <patched> is there
 *   dspload verify <a> <b>     exit 0 if files are identical
 *   dspload blob <file>        exit 0 if <file> is a valid H.264 blob file (installer)
 *   dspload image [<name>]     the car's DSP image (one read): its kImg name is printed ("IMAGE <name> <size>");
 *                              exit 0 known, 1 unknown, 2 unreadable. With <name>: exit 0 only if it is that one.
 *   dspload sysreboot          sync + clean CIC reboot (installer)
 *
 * on / force exit status: 0 linked and rebooted; 1 the patched copy is missing, not for this car's image or bad (no
 * reboot); 2 / 3 the DSP reboot failed (open / devctl): the link is removed again, so the next start links and
 * reboots anew; 4 a link could not be removed or made (no reboot).
 *
 * While CPL_LOGS_ON exists, every mode but verify also appends its output, with monotonic ms, to
 * CPL_LOGDIR/dspload.log.
 *
 * The link lives in RAM (procnto prefix): a CIC reboot always restores the stock
 * image; flash is never modified. dev-dspipc reloads the firmware from its stored
 * filename= on DSPIPC_REBOOT, so the link redirects it to the patched copy.
 *
 * DSP patch (dvd_dm642.bin, 2363004 bytes, TI boot table, big-endian words):
 *   file 0x094518: 0x02016829 -> 0x02028029  vddSetupDecoder width check 720 -> 1280
 *                                            (C64x "mvk 0x2d0,a4" at 0x81f147e4 -> "mvk 0x500,a4")
 *   file 0x1ddcfc: 0x02801728 -> 0x028019a8  H.264 SPS pic_width_in_mbs limit 46 -> 51
 *                                            (C64x "mvk 0x2e,a5" at 0x819527ec)
 *   file 0x09ba68: 0x000c0275 -> 0x00000001  late-frame skip counter: the store
 *                                            "stw A0,*A3" at 0x81f1bd34 becomes a NOP
 *                                            (p-bit kept, so the execute packet is unchanged)
 *
 * Other known images: kImg below. dvd_dm642.bin of 2356132 bytes
 * (US CIC HIGH, DSP build "Apr 20 2010 09:33:26", entry 0x819dd8a0), same three sites:
 *   file 0x0996f8: 0x02016829 -> 0x02028029  "mvk 0x2d0,a4" at 0x81f199c4 (vddSetupDecoder)
 *                                            -> "mvk 0x500,a4": width <= 1280; the height check
 *                                            (576) is unchanged
 *   file 0x1dc2c4: 0x02801728 -> 0x028019a8  "mvk 0x2e,a5" at 0x8195216c (SPS width in MBs)
 *   file 0x095db8: 0x00140274 -> 0x00000000  "stw A0,*A5" at 0x81f16084, the store of the
 *                                            frames-to-skip count (updateVidClk) into the
 *                                            skip counter 0x8190871c; last in its execute
 *                                            packet (p-bit 0), so the NOP keeps p = 0
 * That image is accepted only if its size, first word and FNV-1a hash (with the three
 * sites read as their old words) match.
 *
 * H.264 blob (that image only): if BLOB exists, our own
 * decoder (com/c64avc) is put into the image:
 *   - the 12 words of the .cinit record that fills the decoder table cal_viddec_fxns
 *     (0x81983400, file 0x134eb0..0x134edc) and the 4 of cal_idma2_fxns (0x81983434,
 *     file 0x134ef0..0x134efc) become the shim's (blob header +0x0c / +0x10, words 1..);
 *     each must be its stock word first, and the blob's own copy of the originals
 *     (header +0x14 / +0x18) must equal them;
 *   - the blob goes in as one more boot-table record {size, load address, data} just
 *     before the terminating 0 word, which stays the file's last word (the loader
 *     refuses anything after it); each data word is the DSP's little-endian word
 *     written big-endian, like every other word of the table.
 * The blob file is "AAPB" (5 little-endian words: magic, format 1, load address,
 * length, FNV-1a 32 of the data), then the blob as a raw little-endian memory image
 * (hex6x --order=L) starting with its own header ('AVCB', version, ...). Without the
 * file the output is the image above, byte for byte.
 * A source that is already such a copy (the link is active while the installer runs)
 * is recognised: the record before the terminator is a blob record in the image's free
 * gap, so it is removed and the table words are put back before the checks.
 *
 * Blob header version 2 (the native 1280 RGB route) adds two words, +0x24 / +0x28: the
 * blob's hooks for the PCI master lock (com/c64avc/shim/pcim.c). The IPC engine's only pci_master_read call
 * (file 0x6d208, 0x81eed4d4) and only pci_master_write call (file 0x6d2c8, 0x81eed594; in the 2026684 image
 * file 0x42da8, 0x81ec3074 and file 0x42e68, 0x81ec3134) are unconditional
 * B displacements; only their 21-bit displacement changes, to the hook, which must be 4-aligned and within
 * +-4 MiB of the call's fetch packet. Each must hold its stock word (or, in a source with a blob record, the
 * word for that blob's hook) before anything is written; the FNV check sees them as stock words. A v1 blob
 * or a v2 blob with 0 hooks leaves them as they are.
 *
 * Why the third patch: after a late frame the stock DVD firmware computes how many
 * frames it is behind and silently drops that many subsequent frames. Unlike a DVD
 * stream that delivers frames continuously, CarPlay/Android Auto only sends frames
 * when the display changes, so dropping N subsequent frames freezes the picture until
 * N new frames arrive. With the counter store NOP'd, a late frame is shown immediately
 * and subsequent frames display normally.
 *
 * Video clock (both images): CarPlay gives the DSP no audio track. The stock
 * AVPipeReady (2363004: 0x81f18d94, file 0x098ac8; 2356132: 0x81f131b4, file 0x092ee8) lets the stopped
 * A/V clock start only on audio, a full 1 MiB video ES ring, trick play or the stream's end, so without
 * audio the clock never starts, tvo keeps its 10 pool frames and vdd stalls in tvoGetVidBuffer after 7-8
 * pictures. Its first 7 words become, one instruction per execute packet:
 *     mvk 0x8768,a3 ; mvkh 0x8190,a3      (2363004: 0x8d68) the first video PTS
 *     ldw *a3,a4 ; b b3 ; nop 3
 *     cmpeq -1,a4,a4 ; xor 1,a4,a4        return first video PTS != -1
 * so the clock starts at the first picture with a PTS; StartRefClk then takes its "Video only" path
 * (base = that PTS). Only A3/A4 are used (caller-saved); the rest of the stock function is never reached.
 * Output to stdout (and dspload.log while logging is on). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <errno.h>
#include <fcntl.h>
#include <time.h>
#include <unistd.h>
#include <devctl.h>
#include <sys/stat.h>
#include <sys/pathmgr.h>
#include <sys/sysmgr.h>
#include "aap_paths.h"
#include "cpl_paths.h"

#define ORIG AAP_DSP_ORIG
/* CarPlay's own copy, beside its image in /mnt/hbdebug/cpl (CPPlugin's
 * cpl_paths.h), so Android Auto's installer and files in /mnt/hbdebug/aap are never touched. */
#define BLOB CPL_DSP_BLOB
#define DEV  "/dev/dspipc/dm642.0/ctrl"   /* libdspipc opens "%s/ctrl" O_RDWR */
#define DSPIPC_REBOOT 0x8004050c
#define NPATCH 10                 /* 3 sites, then AVPipeReady's 7 words */
#define NTAB   16                 /* table words a blob replaces: 12 cal_viddec_fxns + 4 cal_idma2_fxns */
#define MAX_IMG (16L << 20)       /* largest file read as an image */
#define BF_MAGIC 0x42504141u      /* "AAPB": blob file (made by cpl/tools/build.py) */
#define BF_HDR   20
#define BH_MAGIC 0x42435641u      /* "AVCB": blob header, +0x00 */
#define BH_SIZE  0x24             /* header words +0x00..+0x20, offsets fixed in every version */
#define BH_SIZE2 0x2c             /* version 2: +0x24 / +0x28 the IPC hooks */
#define NHOOK    2
#define BH_VER_MIN 1              /* header versions this dspload knows */
#define BH_VER_MAX 2

/* Known DSP images, picked by size, then checked: first word (boot table entry point)
 * and FNV-1a 32 of the whole file with the patch sites read as their old words (so an
 * already patched copy matches too); 0 = not checked. The 2363004-byte image keeps
 * upstream's check (size + the old words). t[]: the .cinit table words a blob replaces
 * (stock words), slot: the free SDRAM a blob may load into, [lo, hi); 0 = no blob.
 * fnv2: a second build of the same image that holds the same words at every site, table, hook, entry and
 * blob slot, and leaves the blob's addresses alone (0 = none); the row and its blob serve both. */
static const struct {
    const char *name; long size; unsigned entry, fnv;
    struct { long off; unsigned old_w, new_w, prev_w; } p[NPATCH];   /* prev_w: an earlier new_w (0 none) */
    struct { long off; unsigned old_w; } t[NTAB];
    unsigned slot_lo, slot_hi;
    struct { long off; unsigned addr, old_w; } h[NHOOK];   /* B call sites a v2 blob re-points; 0 = none */
    unsigned fnv2;
} kImg[] = {
    /* Entry, FNV, table words, gap and hook sites of this image (C1A / B1107-501-1121A, DSP 4.05).
     * Its blob is another file (h264blob_2363004.bin, linked at 0x819f70e0): 2356132's blob
     * would overlap this image's last section, and its address and originals fail the checks below. */
    { "2363004", 2363004L, 0x819de0a0u, 0x097e4234u, {
        { 0x094518L, 0x02016829u, 0x02028029u, 0x02019029u },   /* width <= 1280 (prev_w = 800) */
        { 0x1ddcfcL, 0x02801728u, 0x028019a8u },
        { 0x09ba68L, 0x000c0275u, 0x00000001u },   /* no frame dropping after a late frame */
        /* AVPipeReady 0x81f18d94 = first video PTS (0x81908d68) != -1 */
        { 0x098ac8L, 0x0219de28u, 0x01c6b428u }, { 0x098accL, 0x02ef2029u, 0x01c0c868u },
        { 0x098ad0L, 0x02e9122au, 0x020c0264u }, { 0x098ad4L, 0x01c66c29u, 0x000c0362u },
        { 0x098ad8L, 0x073e14f5u, 0x00004000u }, { 0x098adcL, 0x02466e2bu, 0x0213ea58u },
        { 0x098ae0L, 0x0fbc1fd8u, 0x02102dd8u },
    }, {
        /* cal_viddec_fxns 0x81983ba4.. (.cinit record at file 0x1362e4) */
        { 0x1362f0L, 0x8197c584u }, { 0x1362f4L, 0x8197c5c0u }, { 0x1362f8L, 0x8197c57cu },
        { 0x1362fcL, 0x8197c970u }, { 0x136300L, 0x8197cb04u }, { 0x136304L, 0x8197d464u },
        { 0x136308L, 0x8197c45cu }, { 0x13630cL, 0x8197c454u }, { 0x136310L, 0x8197d760u },
        { 0x136314L, 0x8197de54u }, { 0x136318L, 0x8197e1bcu }, { 0x13631cL, 0x8197e1f4u },
        /* cal_idma2_fxns 0x81983bd8.. (.cinit record at file 0x136324) */
        { 0x136330L, 0x8197c3b4u }, { 0x136334L, 0x8197e240u }, { 0x136338L, 0x8197e284u },
        { 0x13633cL, 0x8197e2bcu },
    }, 0x819f3960u, 0x81ec0000u,
    {   /* pciipc_stream_dma_step: B pci_master_read (0x81f8d038), B pci_master_write (0x81f8cf48) */
        { 0x6d208L, 0x81eed4d4u, 0x013f6f10u }, { 0x6d2c8L, 0x81eed594u, 0x013f3910u },
    } },
    /* CIC B1009-500-1023C's image (DSP 4.01, Jun 28 2010; SP-Daten v41 program 9248099A), untested on hardware.
     * The 2363004 row's sites mapped by word alignment of the two images: the same code, with data and the
     * CAL 0x80 / 0xa0 lower. Blob h264blob_2362340.bin, linked at 0x819f70e0 like
     * 2363004's (this image's last section ends at 0x819f38e0). */
    { "2362340", 2362340L, 0x819de0a0u, 0xf2079e4du, {
        { 0x094518L, 0x02016829u, 0x02028029u, 0x02019029u },   /* width <= 1280 (prev_w = 800) */
        { 0x1dda64L, 0x02801728u, 0x028019a8u },
        { 0x09ba68L, 0x000c0275u, 0x00000001u },   /* no frame dropping after a late frame */
        /* AVPipeReady 0x81f18d94 = first video PTS (0x81908ce8) != -1 */
        { 0x098ac8L, 0x02199e28u, 0x01c67428u }, { 0x098accL, 0x02eee029u, 0x01c0c868u },
        { 0x098ad0L, 0x02e9122au, 0x020c0264u }, { 0x098ad4L, 0x01c62c29u, 0x000c0362u },
        { 0x098ad8L, 0x073e14f5u, 0x00004000u }, { 0x098adcL, 0x02462e2bu, 0x0213ea58u },
        { 0x098ae0L, 0x0fbc1fd8u, 0x02102dd8u },
    }, {
        /* cal_viddec_fxns 0x81983b04.. (.cinit record at file 0x136074) */
        { 0x136080L, 0x8197c4e4u }, { 0x136084L, 0x8197c520u }, { 0x136088L, 0x8197c4dcu },
        { 0x13608cL, 0x8197c8d0u }, { 0x136090L, 0x8197ca64u }, { 0x136094L, 0x8197d3c4u },
        { 0x136098L, 0x8197c3bcu }, { 0x13609cL, 0x8197c3b4u }, { 0x1360a0L, 0x8197d6c0u },
        { 0x1360a4L, 0x8197ddb4u }, { 0x1360a8L, 0x8197e11cu }, { 0x1360acL, 0x8197e154u },
        /* cal_idma2_fxns 0x81983b38.. (.cinit record at file 0x1360b4) */
        { 0x1360c0L, 0x8197c314u }, { 0x1360c4L, 0x8197e1a0u }, { 0x1360c8L, 0x8197e1e4u },
        { 0x1360ccL, 0x8197e21cu },
    }, 0x819f38e0u, 0x81ec0000u,
    {   /* pciipc_stream_dma_step: B pci_master_read (0x81f8cdd8), B pci_master_write (0x81f8cce8) */
        { 0x6d208L, 0x81eed4d4u, 0x013f2310u }, { 0x6d2c8L, 0x81eed594u, 0x013eed10u },
    } },
    /* CIC B1009-500-1023B's image (DSP 3.92, Jun 10 2010; SP-Daten v39 program 9244660A), untested on hardware.
     * The 2362340 row's sites mapped by word alignment of the two images (cross-checked from the 2363004
     * row): code 0xa0 / 0xc0 lower, data and CAL 0x80 higher, the data at 2363004's addresses.
     * Blob h264blob_2362232.bin, linked at 0x819f70e0 like 2363004's (this
     * image's last section ends at 0x819f3960, as 2363004's). */
    { "2362232", 2362232L, 0x819de0a0u, 0xcfad9a33u, {
        { 0x094498L, 0x02016829u, 0x02028029u, 0x02019029u },   /* width <= 1280 (prev_w = 800) */
        { 0x1dd9f8L, 0x02801728u, 0x028019a8u },
        { 0x09b9a8L, 0x000c0275u, 0x00000001u },   /* no frame dropping after a late frame */
        /* AVPipeReady 0x81f18cd4 = first video PTS (0x81908d68, as in 2363004) != -1 */
        { 0x098a08L, 0x0219de28u, 0x01c6b428u }, { 0x098a0cL, 0x02ef2029u, 0x01c0c868u },
        { 0x098a10L, 0x02e8b22au, 0x020c0264u }, { 0x098a14L, 0x01c66c29u, 0x000c0362u },
        { 0x098a18L, 0x073e14f5u, 0x00004000u }, { 0x098a1cL, 0x02466e2bu, 0x0213ea58u },
        { 0x098a20L, 0x0fbc1fd8u, 0x02102dd8u },
    }, {
        /* cal_viddec_fxns 0x81983b84.. (.cinit record at file 0x135fd4) */
        { 0x135fe0L, 0x8197c564u }, { 0x135fe4L, 0x8197c5a0u }, { 0x135fe8L, 0x8197c55cu },
        { 0x135fecL, 0x8197c950u }, { 0x135ff0L, 0x8197cae4u }, { 0x135ff4L, 0x8197d444u },
        { 0x135ff8L, 0x8197c43cu }, { 0x135ffcL, 0x8197c434u }, { 0x136000L, 0x8197d740u },
        { 0x136004L, 0x8197de34u }, { 0x136008L, 0x8197e19cu }, { 0x13600cL, 0x8197e1d4u },
        /* cal_idma2_fxns 0x81983bb8.. (.cinit record at file 0x136014) */
        { 0x136020L, 0x8197c394u }, { 0x136024L, 0x8197e220u }, { 0x136028L, 0x8197e264u },
        { 0x13602cL, 0x8197e29cu },
    }, 0x819f3960u, 0x81ec0000u,
    {   /* pciipc_stream_dma_step: B pci_master_read (0x81f8cd38), B pci_master_write (0x81f8cc48) */
        { 0x6d208L, 0x81eed4d4u, 0x013f0f10u }, { 0x6d2c8L, 0x81eed594u, 0x013ed910u },
    } },
    /* CIC B1003-500-0947B's image (build "Sep 4 2009", H.264 1.9.4.25), untested on hardware. The
     * 2356132 row's sites mapped by word alignment of the two images (cross-checked from the 2362232 row);
     * AVPipeReady was recompiled, the other functions around the sites are the same code. Its IPC code starts
     * the main code section, so the hook sites are elsewhere. Its own data ends at 0x819c7f18: the gap
     * is larger than in the 2010 images. Blob h264blob_2026684.bin, linked at 0x819f70e0 like 2363004's.
     * fnv2: CIC B0909-500-0920E's image (the same size, build "Apr 16 2009"), untested on hardware. 422 words
     * differ: the version string, three small low sections and some DVD subpicture data placed lower (the
     * .cinit records and MVK/MVKH pairs that point at them), and the subpicture decoder's buffer count
     * (4 -> 3) and record size. Every word this row checks, every address the blob uses and the blob slot
     * are the same; its own data ends at 0x819c7e98, below the slot. */
    { "2026684", 2026684L, 0x819c70a0u, 0x8b989a16u, {
        { 0x065874L, 0x02016829u, 0x02028029u, 0x02019029u },   /* width <= 1280 (prev_w = 800) */
        { 0x18dd9cL, 0x02801728u, 0x028019a8u },
        { 0x05d0b8L, 0x00140274u, 0x00000000u },   /* no frame dropping after a late frame */
        /* AVPipeReady 0x81eda6b4 = first video PTS (0x818c15e8) != -1 */
        { 0x05a3e8L, 0x025e0e28u, 0x018af428u }, { 0x05a3ecL, 0x02c0b229u, 0x01c0c668u },
        { 0x05a3f0L, 0x020aac2au, 0x020c0264u }, { 0x05a3f4L, 0x0240c669u, 0x000c0362u },
        { 0x05a3f8L, 0x02b35c2au, 0x00004000u }, { 0x05a3fcL, 0x02c0f769u, 0x0213ea58u },
        { 0x05a400L, 0x0240c66bu, 0x02102dd8u },
    }, {
        /* cal_viddec_fxns 0x81973f84.. (.cinit record at file 0x0f314c) */
        { 0x0f3158L, 0x8196c984u }, { 0x0f315cL, 0x8196c9c0u }, { 0x0f3160L, 0x8196c97cu },
        { 0x0f3164L, 0x8196cd70u }, { 0x0f3168L, 0x8196cf04u }, { 0x0f316cL, 0x8196d864u },
        { 0x0f3170L, 0x8196c85cu }, { 0x0f3174L, 0x8196c854u }, { 0x0f3178L, 0x8196db60u },
        { 0x0f317cL, 0x8196e254u }, { 0x0f3180L, 0x8196e5bcu }, { 0x0f3184L, 0x8196e5f4u },
        /* cal_idma2_fxns 0x81973fb8.. (.cinit record at file 0x0f318c) */
        { 0x0f3198L, 0x8196c7b4u }, { 0x0f319cL, 0x8196e640u }, { 0x0f31a0L, 0x8196e684u },
        { 0x0f31a4L, 0x8196e6bcu },
    }, 0x819c7f18u, 0x81ec0000u,
    {   /* pciipc_stream_dma_step: B pci_master_read (0x81f4c5b8), B pci_master_write (0x81f4c4c8) */
        { 0x042da8L, 0x81ec3074u, 0x0112ab10u }, { 0x042e68L, 0x81ec3134u, 0x01127510u },
    }, 0x6e7b4197u },
    { "2356132-20100420", 2356132L, 0x819dd8a0u, 0x8319b024u, {
        { 0x0996f8L, 0x02016829u, 0x02028029u, 0x02019029u },   /* width <= 1280 (prev_w = 800) */
        { 0x1dc2c4L, 0x02801728u, 0x028019a8u },
        { 0x095db8L, 0x00140274u, 0x00000000u },   /* no frame dropping after a late frame */
        /* AVPipeReady 0x81f131b4 = first video PTS (0x81908768) != -1 */
        { 0x092ee8L, 0x0216de28u, 0x01c3b428u }, { 0x092eecL, 0x02ec2029u, 0x01c0c868u },
        { 0x092ef0L, 0x02e2c22au, 0x020c0264u }, { 0x092ef4L, 0x01c36c29u, 0x000c0362u },
        { 0x092ef8L, 0x073e14f5u, 0x00004000u }, { 0x092efcL, 0x02436e2bu, 0x0213ea58u },
        { 0x092f00L, 0x0fbc1fd8u, 0x02102dd8u },
    }, {
        /* cal_viddec_fxns 0x81983404.. (.cinit record at file 0x134ea4) */
        { 0x134eb0L, 0x8197be04u }, { 0x134eb4L, 0x8197be40u }, { 0x134eb8L, 0x8197bdfcu },
        { 0x134ebcL, 0x8197c1f0u }, { 0x134ec0L, 0x8197c384u }, { 0x134ec4L, 0x8197cce4u },
        { 0x134ec8L, 0x8197bcdcu }, { 0x134eccL, 0x8197bcd4u }, { 0x134ed0L, 0x8197cfe0u },
        { 0x134ed4L, 0x8197d6d4u }, { 0x134ed8L, 0x8197da3cu }, { 0x134edcL, 0x8197da74u },
        /* cal_idma2_fxns 0x81983438.. (.cinit record at file 0x134ee4) */
        { 0x134ef0L, 0x8197bc34u }, { 0x134ef4L, 0x8197dac0u }, { 0x134ef8L, 0x8197db04u },
        { 0x134efcL, 0x8197db3cu },
    }, 0x819f30e0u, 0x81ec0000u,               /* gap no stock code references */
    {   /* pciipc_stream_dma_step: B pci_master_read (0x81f8bc38), B pci_master_write (0x81f8bb48) */
        { 0x6d208L, 0x81eed4d4u, 0x013cef10u }, { 0x6d2c8L, 0x81eed594u, 0x013cb910u },
    } },
};
#define NIMG ((int)(sizeof kImg / sizeof kImg[0]))

/* dspload.log (CPL_LOGDIR), open while CPL_LOGS_ON exists: each output line also goes there, after the monotonic ms. */
static FILE *g_log;
static long mono_ms(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t) != 0) return -1;
    return (long)t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}
/* stdout (the plugin's and the installer's reading of it), and the log. A line longer than the buffer is written whole
 * from a heap copy, never cut. */
static void out(const char *fmt, ...)
{
    char b[512], *p = b; int n; va_list ap;
    va_start(ap, fmt); n = vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    if (n < 0) return;
    if ((size_t)n >= sizeof b) {
        p = malloc((size_t)n + 1);
        if (!p) { fputs("OUT_NO_MEMORY (line not printed)\n", stdout); return; }
        va_start(ap, fmt); vsnprintf(p, (size_t)n + 1, fmt, ap); va_end(ap);
    }
    fputs(p, stdout);
    if (g_log) { fprintf(g_log, "%ld %s", mono_ms(), p); fflush(g_log); }
    if (p != b) free(p);
}
static void log_open(int argc, char **argv)
{
    int i;
    if (access(CPL_LOGS_ON, F_OK) != 0) return;
    g_log = fopen(CPL_LOGDIR "/dspload.log", "a");
    if (!g_log) { out("LOG_OPEN_FAILED %s err=%d\n", CPL_LOGDIR "/dspload.log", errno); return; }
    fprintf(g_log, "%ld dspload pid %d:", mono_ms(), (int)getpid());
    for (i = 1; i < argc; i++) fprintf(g_log, " %s", argv[i]);
    fputc('\n', g_log); fflush(g_log);
}

/* read() / write() of exactly n bytes: short counts and EINTR go on. The count done (< n only at the end of the file),
 * -1 on an error (errno set). */
static long read_full(int fd, void *buf, long n)
{
    long done = 0;
    while (done < n) {
        ssize_t r = read(fd, (char *)buf + done, (size_t)(n - done));
        if (r < 0) { if (errno == EINTR) continue; return -1; }
        if (r == 0) break;
        done += r;
    }
    return done;
}
static long write_full(int fd, const void *buf, long n)
{
    long done = 0;
    while (done < n) {
        ssize_t r = write(fd, (const char *)buf + done, (size_t)(n - done));
        if (r < 0) { if (errno == EINTR) continue; return -1; }
        if (r == 0) { errno = EIO; return -1; }
        done += r;
    }
    return done;
}

static int dsp_reboot(void)
{
    int fd, rc, arg = 0; long t0 = mono_ms();
    fd = open(DEV, O_RDWR);
    if (fd < 0) { out("REBOOT open %s err=%d\n", DEV, errno); return 2; }
    rc = devctl(fd, DSPIPC_REBOOT, &arg, sizeof arg, NULL);
    out("DSP_REBOOT rc=%d (%ld ms)\n", rc, mono_ms() - t0);
    close(fd);
    return rc == EOK ? 0 : 3;
}

/* 0 if identical */
static int same(const char *a, const char *b)
{
    static unsigned char x[4096], y[4096];
    int fa = open(a, O_RDONLY), fb = open(b, O_RDONLY), r = 1; long na, nb;
    if (fa >= 0 && fb >= 0) {
        for (;;) {
            na = read_full(fa, x, sizeof x); nb = read_full(fb, y, sizeof y);
            if (na != nb || na < 0) break;
            if (na == 0) { r = 0; break; }
            if (memcmp(x, y, (size_t)na)) break;
        }
    }
    if (fa >= 0) close(fa);
    if (fb >= 0) close(fb);
    return r;
}

static unsigned be32(const unsigned char *p) { return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3]; }
static unsigned le32(const unsigned char *p) { return (unsigned)p[3] << 24 | (unsigned)p[2] << 16 | (unsigned)p[1] << 8 | p[0]; }
static void put_be32(unsigned char *p, unsigned v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static unsigned round4(unsigned n) { return (n + 3) & ~3u; }

static unsigned fnv1a(const unsigned char *p, long n)
{
    unsigned h = 2166136261u; long j;
    for (j = 0; j < n; j++) h = (h ^ p[j]) * 16777619u;
    return h;
}

/* Whole file in memory (+extra bytes of room); NULL if missing (*n = -1) or unreadable */
static unsigned char *read_all(const char *path, long *n, long extra)
{
    unsigned char *d; int fd = open(path, O_RDONLY);
    *n = -1;
    if (fd < 0) return NULL;
    *n = lseek(fd, 0, SEEK_END);
    if (*n < 0 || lseek(fd, 0, SEEK_SET) != 0 || *n > MAX_IMG || !(d = malloc(*n + extra + 4))) { close(fd); *n = -2; return NULL; }
    {
        long r = read_full(fd, d, *n);
        if (r != *n) { int e = r < 0 ? errno : EIO; close(fd); free(d); *n = -2; errno = e; return NULL; }
    }
    close(fd);
    return d;
}

/* A blob: data d[0..len) loaded at addr. Its header gives the shim's table words w[]
 * and the originals it forwards to o[] (nt = 12, or 16 with the IDMA2 table).
 * be: d holds big-endian words (a boot-table record), else little-endian (the file). */
struct blob { const unsigned char *d; unsigned addr, len, ver; int be, nt; unsigned w[NTAB], o[NTAB], hook[NHOOK]; };

/* The call word at site (addr, old word) re-pointed to target: only the B's cst21 field (bits 27..7) changes.
 * 0 if the old word is not an unconditional B displacement or target is out of reach / unaligned. */
static unsigned hook_word(unsigned addr, unsigned old_w, unsigned target)
{
    long disp = ((long)target - (long)(addr & ~0x1fu)) / 4;
    if ((old_w & 0xf000007cu) != 0x10u || target % 4 || disp < -0x100000L || disp >= 0x100000L) return 0;
    return (old_w & ~0x0fffff80u) | (((unsigned)disp & 0x1fffffu) << 7);
}

static unsigned bw(const struct blob *b, unsigned a, int *ok)
{
    if (a % 4 || a < b->addr || a - b->addr > b->len - 4) { *ok = 0; return 0; }
    return b->be ? be32(b->d + (a - b->addr)) : le32(b->d + (a - b->addr));
}

/* NULL if the header is good, else why not. strict: also the version range. */
static const char *blob_parse(struct blob *b, int strict)
{
    unsigned fx, dm, oc, od, end; int i, ok = 1;
    if (b->len < BH_SIZE || b->addr % 4) return "too short or unaligned";
    if (bw(b, b->addr, &ok) != BH_MAGIC) return "no AVCB magic";
    b->ver = bw(b, b->addr + 4, &ok);
    if (strict && (b->ver < BH_VER_MIN || b->ver > BH_VER_MAX)) return "unknown header version";
    fx = bw(b, b->addr + 0x0c, &ok); dm = bw(b, b->addr + 0x10, &ok);
    oc = bw(b, b->addr + 0x14, &ok); od = bw(b, b->addr + 0x18, &ok);
    end = bw(b, b->addr + 0x1c, &ok);
    if (end - b->addr < BH_SIZE || end - b->addr > b->len) return "blob_end outside the data (.bss must be in it)";
    oc = bw(b, oc, &ok);                         /* +0x14 points to the pointer to the 13 originals */
    for (i = 0; i < 12; i++) { b->w[i] = bw(b, fx + 4 + 4 * i, &ok); b->o[i] = bw(b, oc + 4 + 4 * i, &ok); }
    b->nt = 12;
    b->hook[0] = b->hook[1] = 0;
    if (b->ver >= 2) {
        if (b->len < BH_SIZE2) return "too short for header version 2";
        b->hook[0] = bw(b, b->addr + 0x24, &ok); b->hook[1] = bw(b, b->addr + 0x28, &ok);
        for (i = 0; i < NHOOK; i++)
            if (b->hook[i] && (b->hook[i] % 4 || b->hook[i] < b->addr || b->hook[i] - b->addr >= b->len)) return "a hook is not a blob address";
    }
    if (dm) {
        od = bw(b, od, &ok);
        for (i = 0; i < 4; i++) { b->w[12 + i] = bw(b, dm + 4 + 4 * i, &ok); b->o[12 + i] = bw(b, od + 4 + 4 * i, &ok); }
        b->nt = NTAB;
    }
    if (!ok) return "a header pointer is outside the data";
    for (i = 0; i < b->nt; i++)
        if (b->w[i] % 4 || b->w[i] < b->addr || b->w[i] - b->addr >= b->len) return "a table word is not a blob address";
    return NULL;
}

/* The blob file: 1 = loaded into *b (data malloc'd), 0 = no file, -1 = bad (printed) */
static int blob_load(const char *path, struct blob *b)
{
    long n; const char *why = NULL;
    unsigned char *f = read_all(path, &n, 0);
    memset(b, 0, sizeof *b);
    if (!f) {
        if (n == -1 && errno == ENOENT) return 0;
        out("BLOB %s unreadable err=%d\n", path, errno); return -1;
    }
    if (n < BF_HDR + BH_SIZE || le32(f) != BF_MAGIC || le32(f + 4) != 1) why = "not an AAPB format 1 file";
    else if (le32(f + 12) != (unsigned)(n - BF_HDR)) why = "length";
    else if (fnv1a(f + BF_HDR, n - BF_HDR) != le32(f + 16)) why = "checksum";
    else {
        b->d = f + BF_HDR; b->addr = le32(f + 8); b->len = n - BF_HDR; b->be = 0;
        why = blob_parse(b, 1);
    }
    if (why) { out("BLOB %s bad: %s\n", path, why); free(f); memset(b, 0, sizeof *b); return -1; }
    out("BLOB %s addr 0x%08x len %u version %u fnv 0x%08x\n", path, b->addr, b->len, b->ver, le32(f + 16));
    return 1;
}
static void blob_free(struct blob *b) { if (b->d) free((void *)(b->d - BF_HDR)); b->d = NULL; }

/* A blob record of image k as the last record of img[0..n): it starts where the stock
 * terminator was (stock size - 4), lies in the image's slot and holds a blob header.
 * 1 = found (*r filled, pointing into img), 0 = not. */
static int blob_record(const unsigned char *img, long n, int k, struct blob *r)
{
    long s = kImg[k].size; unsigned rs, ra;
    if (!kImg[k].slot_lo || n < s + 8 + BH_SIZE + 4) return 0;
    rs = be32(img + s - 4); ra = be32(img + s);
    if (rs < BH_SIZE || rs > kImg[k].slot_hi - kImg[k].slot_lo) return 0;
    if (n != s + 8 + (long)round4(rs) || be32(img + n - 4) != 0) return 0;
    if (ra < kImg[k].slot_lo || ra > kImg[k].slot_hi - round4(rs)) return 0;
    memset(r, 0, sizeof *r);
    r->d = img + s + 4; r->addr = ra; r->len = rs; r->be = 1;
    return blob_parse(r, 0) == NULL;
}

/* The loader's walk (dev-dspipc dspipcBootTableGetNext): records {size, addr, data
 * rounded up to 4}, addresses 4-aligned, the 0 size word last. 0 = good. */
static int walk(const unsigned char *img, long n)
{
    long pos = 4; unsigned s;
    if (n < 8 || n % 4) return 1;
    for (;;) {
        if (pos > n - 4) return 1;
        s = be32(img + pos);
        if (s == 0) return pos + 4 != n;
        if (s > (unsigned)n || pos > n - 8 || be32(img + pos + 4) % 4 || (long)round4(s) > n - pos - 8 - 4) return 1;
        pos += 8 + round4(s);
    }
}

/* bpath: the blob to put in (NULL: BLOB if installed, "-": none). The installer checks the stick's blob this way
 * before anything of it is installed. */
static int patch(const char *dst, const char *bpath)
{
    unsigned char *img, *cut = NULL; long n, extra = 0; int i, k, have, nt = 0;
    struct blob nb, old; unsigned keep[NTAB], keep_h[NHOOK] = { 0, 0 };
    if (bpath && !strcmp(bpath, "-")) { memset(&nb, 0, sizeof nb); have = 0; out("PATCH without a blob (asked for)\n"); }
    else have = blob_load(bpath ? bpath : BLOB, &nb);
    if (have < 0) return 6;
    if (have) extra = 8 + round4(nb.len);
    img = read_all(ORIG, &n, extra);
    if (!img) { out("PATCH open/read %s failed err=%d\n", ORIG, errno); blob_free(&nb); return 1; }
    for (k = 0; k < NIMG && kImg[k].size != n; k++) ;
    if (k == NIMG) {                             /* a copy with a blob record (the link is active)? */
        for (k = 0; k < NIMG && !blob_record(img, n, k, &old); k++) ;
        if (k == NIMG) { out("PATCH unknown DSP image size %ld\n", n); free(img); blob_free(&nb); return 1; }
        nt = old.nt;
        for (i = 0; i < nt; i++) keep[i] = old.w[i];
        for (i = 0; i < NHOOK; i++)                  /* the word the cut blob's hook gave its site */
            if (kImg[k].h[i].off && old.hook[i]) keep_h[i] = hook_word(kImg[k].h[i].addr, kImg[k].h[i].old_w, old.hook[i]);
        out("PATCH source holds a blob record (0x%08x, %u bytes): removed\n", old.addr, old.len);
        n = kImg[k].size;
        put_be32(img + n - 4, 0);
    }
    for (i = 0; i < NPATCH; i++) {               /* check all sites before changing any */
        unsigned w = be32(img + kImg[k].p[i].off);
        /* A copy patched by an earlier dspload (while the link is active) may hold prev_w; every site is set back to
           its stock word below before the image's hash is verified. */
        if (w != kImg[k].p[i].new_w && w != kImg[k].p[i].old_w && !(kImg[k].p[i].prev_w && w == kImg[k].p[i].prev_w)) {
            out("PATCH unknown DSP image (%s: 0x%lx = 0x%08x)\n", kImg[k].name, kImg[k].p[i].off, w); free(img); blob_free(&nb); return 1;
        }
    }
    for (i = 0; i < NTAB && kImg[k].t[i].off; i++) {   /* stock, or the removed blob's word */
        unsigned w = be32(img + kImg[k].t[i].off);
        if (w != kImg[k].t[i].old_w && !(i < nt && w == keep[i])) {
            out("PATCH unknown DSP image (%s: table 0x%lx = 0x%08x)\n", kImg[k].name, kImg[k].t[i].off, w); free(img); blob_free(&nb); return 1;
        }
    }
    for (i = 0; i < NHOOK && kImg[k].h[i].off; i++) {   /* stock, or the removed blob's hook word */
        unsigned w = be32(img + kImg[k].h[i].off);
        if (w != kImg[k].h[i].old_w && !(keep_h[i] && w == keep_h[i])) {
            out("PATCH unknown DSP image (%s: hook site 0x%lx = 0x%08x)\n", kImg[k].name, kImg[k].h[i].off, w); free(img); blob_free(&nb); return 1;
        }
    }
    for (i = 0; i < NHOOK && kImg[k].h[i].off; i++) put_be32(img + kImg[k].h[i].off, kImg[k].h[i].old_w);
    /* every site back to its old word: the file is now the stock image, if it is one */
    for (i = 0; i < NPATCH; i++) put_be32(img + kImg[k].p[i].off, kImg[k].p[i].old_w);
    for (i = 0; i < NTAB && kImg[k].t[i].off; i++) put_be32(img + kImg[k].t[i].off, kImg[k].t[i].old_w);
    if (kImg[k].entry && be32(img) != kImg[k].entry) {
        out("PATCH unknown DSP image (%s: entry 0x%08x)\n", kImg[k].name, be32(img)); free(img); blob_free(&nb); return 1;
    }
    if (kImg[k].fnv) {
        unsigned h = fnv1a(img, n);
        if (h != kImg[k].fnv && !(kImg[k].fnv2 && h == kImg[k].fnv2)) { out("PATCH unknown DSP image (%s: fnv 0x%08x)\n", kImg[k].name, h); free(img); blob_free(&nb); return 1; }
    }
    for (i = 0; i < NPATCH; i++)
        put_be32(img + kImg[k].p[i].off, kImg[k].p[i].new_w);
    out("PATCH image %s\n", kImg[k].name);
    if (have && !kImg[k].slot_lo) { out("PATCH_BLOB_SKIPPED (image %s has no blob slot)\n", kImg[k].name); have = 0; }
    if (have) {
        unsigned r = round4(nb.len), j;
        if (nb.addr < kImg[k].slot_lo || nb.len > kImg[k].slot_hi - kImg[k].slot_lo || nb.addr > kImg[k].slot_hi - r) {
            out("PATCH blob 0x%08x..0x%08x outside the free gap 0x%08x..0x%08x\n", nb.addr, nb.addr + r, kImg[k].slot_lo, kImg[k].slot_hi);
            free(img); blob_free(&nb); return 6;
        }
        for (i = 0; i < nb.nt; i++)
            if (nb.o[i] != kImg[k].t[i].old_w) {
                out("PATCH blob was built for another image (original word %d 0x%08x, image 0x%08x)\n", i, nb.o[i], kImg[k].t[i].old_w);
                free(img); blob_free(&nb); return 6;
            }
        for (i = 0; i < NHOOK; i++) {                /* all hook words are checked before any is written */
            if (!nb.hook[i]) continue;
            if (!kImg[k].h[i].off || !hook_word(kImg[k].h[i].addr, kImg[k].h[i].old_w, nb.hook[i])) {
                out("PATCH blob hook %d 0x%08x: no call site in image %s or out of B reach\n", i, nb.hook[i], kImg[k].name);
                free(img); blob_free(&nb); return 6;
            }
        }
        for (i = 0; i < nb.nt; i++) put_be32(img + kImg[k].t[i].off, nb.w[i]);
        for (i = 0; i < NHOOK; i++)
            if (nb.hook[i]) {
                put_be32(img + kImg[k].h[i].off, hook_word(kImg[k].h[i].addr, kImg[k].h[i].old_w, nb.hook[i]));
                out("PATCH hook %d: call 0x%08x -> 0x%08x (file 0x%lx)\n", i, kImg[k].h[i].addr, nb.hook[i], kImg[k].h[i].off);
            }
        cut = img + n - 4;                       /* the record goes where the terminator was */
        put_be32(cut, r); put_be32(cut + 4, nb.addr);
        for (j = 0; j < r; j += 4) {
            unsigned char w[4] = { 0, 0, 0, 0 };
            memcpy(w, nb.d + j, nb.len - j < 4 ? nb.len - j : 4);
            put_be32(cut + 8 + j, le32(w));
        }
        put_be32(cut + 8 + r, 0);                /* terminator: still the last word */
        n += 8 + r;
        out("PATCH blob 0x%08x len %u: %d table words, record at file 0x%lx\n", nb.addr, nb.len, nb.nt, (long)(cut - img));
    }
    blob_free(&nb);
    if (cut && walk(img, n)) { out("PATCH internal error: boot table walk failed\n"); free(img); return 1; }
    /* Written in place: /tmp on the CIC is shmem, where rename() fails with
       EXDEV (err=18). The installer verifies and atomically installs the result. */
    unlink(dst);
    {
        int fd = open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd < 0 || write_full(fd, img, n) != n) { out("PATCH write %s failed err=%d\n", dst, errno); if (fd >= 0) close(fd); unlink(dst); free(img); return 1; }
        if (fsync(fd) != 0) out("PATCH fsync %s err=%d (the installer verifies the copy)\n", dst, errno);
        if (close(fd) != 0) { out("PATCH close %s failed err=%d\n", dst, errno); unlink(dst); free(img); return 1; }
        free(img);
    }
    out("PATCH_OK %s\n", dst);
    return 0;
}

/* on / force: the patched copy for the stock image of `stock` bytes. It is the stock size (no blob), or the stock size
 * plus one blob record that passes the loader's walk and equals the installed blob. Either way its patch sites hold
 * the patched words; a copy without a blob record is refused while BLOB is installed ("patch" would have put it in:
 * the copy is older than the blob). 0 = good. */
static int image_ok(const char *path, long stock)
{
    long n; int i, k, rc = 1; unsigned j; struct blob r, b; struct stat bs;
    unsigned char *img = read_all(path, &n, 0);
    if (!img) { out("DSP_IMAGE unreadable %s err=%d\n", path, errno); return 1; }
    for (k = 0; k < NIMG && kImg[k].size != stock; k++) ;
    if (k == NIMG) { out("DSP_IMAGE stock size %ld is no known image\n", stock); free(img); return 1; }
    if (n < stock) { out("DSP_IMAGE %s: %ld bytes, image %s has %ld\n", path, n, kImg[k].name, stock); free(img); return 1; }
    for (i = 0; i < NPATCH && be32(img + kImg[k].p[i].off) == kImg[k].p[i].new_w; i++) ;
    if (i < NPATCH)
        out("DSP_IMAGE %s: not patched for image %s (file 0x%lx = 0x%08x): reinstall\n", path, kImg[k].name,
            kImg[k].p[i].off, be32(img + kImg[k].p[i].off));
    else if (n == stock) {
        if (kImg[k].slot_lo && stat(BLOB, &bs) == 0)
            out("DSP_IMAGE %s has no blob record, but %s is installed: reinstall\n", path, BLOB);
        else { out("DSP_IMAGE without blob (image %s)\n", kImg[k].name); rc = 0; }
    }
    else if (!blob_record(img, n, k, &r)) out("DSP_IMAGE size %ld: no known blob record\n", n);
    else if (walk(img, n)) out("DSP_IMAGE boot table walk failed\n");
    else if (blob_load(BLOB, &b) != 1) out("DSP_IMAGE has a blob record, but no valid %s: reinstall\n", BLOB);
    else {
        if (b.addr != r.addr || round4(b.len) != r.len) out("DSP_IMAGE blob record differs from %s: reinstall\n", BLOB);
        else {
            for (j = 0; j < b.len; j += 4) {
                unsigned char w[4] = { 0, 0, 0, 0 };
                memcpy(w, b.d + j, b.len - j < 4 ? b.len - j : 4);
                if (le32(w) != be32(r.d + j)) break;
            }
            if (j < b.len) out("DSP_IMAGE blob record differs from %s at +0x%x: reinstall\n", BLOB, j);
            else {
                int hb = 0;
                for (i = 0; i < NHOOK && kImg[k].h[i].off; i++) {   /* the hook words match this blob */
                    unsigned want = b.hook[i] ? hook_word(kImg[k].h[i].addr, kImg[k].h[i].old_w, b.hook[i]) : kImg[k].h[i].old_w;
                    if (!want || be32(img + kImg[k].h[i].off) != want) hb = 1;
                }
                if (hb) out("DSP_IMAGE IPC hook words differ from %s: reinstall\n", BLOB);
                else { out("DSP_IMAGE with blob 0x%08x len %u (image %s)\n", r.addr, r.len, kImg[k].name); rc = 0; }
            }
        }
        blob_free(&b);
    }
    free(img);
    return rc;
}

/* The kImg row of an image file: its size is a row's, or a row's plus a blob record (a patched copy, also the car's
 * own while a link is active). -1 none; *n its size (-1 missing, -2 unreadable). Only the size and the record are
 * looked at: patch and image_ok check the rest. */
static int image_row(const char *path, long *n)
{
    int k; struct blob r;
    unsigned char *img = read_all(path, n, 0);
    if (!img) return -1;
    for (k = 0; k < NIMG && kImg[k].size != *n; k++) ;
    if (k == NIMG)
        for (k = 0; k < NIMG && !blob_record(img, *n, k, &r); k++) ;
    free(img);
    return k < NIMG ? k : -1;
}

/* image [<name>]: the car's DSP image, read once. 0 = known (and, with a name, that one), 1 = unknown (or another),
 * 2 = unreadable. */
static int image_is(const char *name)
{
    long n; int k = image_row(ORIG, &n);
    if (k < 0 && n < 0) { out("IMAGE unreadable %s err=%d\n", ORIG, errno); return 2; }
    out("IMAGE %s %ld\n", k >= 0 ? kImg[k].name : "unknown", n);
    if (k < 0) return 1;
    return !name || !strcmp(kImg[k].name, name) ? 0 : 1;
}

/* The link at ORIG names img (its target may be gone): 1 yes, 0 no (no link, or another target). */
static int link_is(const char *img)
{
    char b[256]; int n = readlink(ORIG, b, sizeof b - 1);
    if (n <= 0) return 0;
    b[n] = 0;
    return strcmp(b, img) == 0;
}

/* linked: 0 if the link names img and img is there (a link whose target is gone is not "linked": the DSP's next reboot
 * would not find its image). */
static int linked(const char *img)
{
    struct stat s;
    if (!link_is(img)) return 1;
    if (stat(img, &s) != 0) { out("DSP_LINK_DANGLING %s err=%d\n", img, errno); return 1; }
    return 0;
}

/* on / force: the patched copy img checked in full against the stock image it was made for, before any link is
 * touched; then any link at ORIG removed (another image's, or ours: force), the car's own image checked to be that
 * stock image, the link made and the DSP rebooted once. A failed reboot takes the link away again. */
static int link_reboot(const char *img, int force)
{
    struct stat a, o; char cur[256]; int n, k, rc, u; long sz;
    if (!force && !linked(img)) { out("DSP_ALREADY_LINKED\n"); return 0; }
    k = image_row(img, &sz);
    if (stat(img, &a) || k < 0) { out("DSP_IMAGE_MISSING_OR_SIZE %s (%ld bytes)\n", img, sz); return 1; }
    if (image_ok(img, kImg[k].size)) { out("DSP_IMAGE_MISSING_OR_SIZE %s (image %s)\n", img, kImg[k].name); return 1; }
    /* ORIG linked to another image (AA's dspload links its own), or to ours (force): removed first, so the stock
       image is checked below and the new link does not meet an existing one. */
    n = readlink(ORIG, cur, sizeof cur - 1);
    if (n > 0) {
        cur[n] = 0;
        rc = pathmgr_unlink(ORIG);
        out("DSP_UNLINK_%s %s rc=%d errno=%d\n", strcmp(cur, img) ? "OTHER" : "OURS", cur, rc, rc ? errno : 0);
        if (rc) return 4;
    }
    if (stat(ORIG, &o) || o.st_size != kImg[k].size) {
        out("DSP_IMAGE_MISSING_OR_SIZE the car's image %s is %ld bytes, %s is for image %s\n", ORIG,
            stat(ORIG, &o) ? -1L : (long)o.st_size, img, kImg[k].name);
        return 1;
    }
    rc = pathmgr_symlink(img, ORIG);
    out("DSP_LINK rc=%d errno=%d\n", rc, rc ? errno : 0);
    if (rc) return 4;
    rc = dsp_reboot();
    if (rc) {
        u = pathmgr_unlink(ORIG);
        out("DSP_REBOOT_FAILED link removed rc=%d errno=%d\n", u, u ? errno : 0);
    }
    return rc;
}

int main(int argc, char **argv)
{
    const char *mode = argc > 1 ? argv[1] : "";
    int rc;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (!strcmp(mode, "verify") && argc > 3) return same(argv[2], argv[3]);
    log_open(argc, argv);
    if (!strcmp(mode, "patch") && argc > 2) return patch(argv[2], argc > 3 ? argv[3] : NULL);
    if (!strcmp(mode, "linked") && argc > 2) return linked(argv[2]);
    if (!strcmp(mode, "image")) return image_is(argc > 2 ? argv[2] : NULL);
    if (!strcmp(mode, "blob") && argc > 2) {
        struct blob b; rc = blob_load(argv[2], &b);
        if (rc == 0) out("BLOB %s missing\n", argv[2]);
        blob_free(&b);
        return rc == 1 ? 0 : 1;
    }
    if (!strcmp(mode, "on") && argc > 2) return link_reboot(argv[2], 0);
    if (!strcmp(mode, "force") && argc > 2) return link_reboot(argv[2], 1);
    /* release: CPPlugin runs it when a CarPlay session ends and Android Auto is installed too, and the uninstallers
       before CarPlay's folder goes. AAPlugin's own dspload "on" links only over the stock image (same size, no link in
       the way), so ours must be gone before its next session. Only our own link is removed (also when its target is
       gone already); a link to another image stays. */
    if (!strcmp(mode, "release") && argc > 2) {
        if (!link_is(argv[2])) { out("DSP_NOT_OURS\n"); return 0; }
        rc = pathmgr_unlink(ORIG);
        out("DSP_RELEASE rc=%d errno=%d\n", rc, rc ? errno : 0);
        return rc ? 4 : 0;
    }
    /* off: the stock image. A link that cannot be removed is no reboot (the DSP would load the linked image again). */
    if (!strcmp(mode, "off")) {
        char cur[256]; int n = readlink(ORIG, cur, sizeof cur - 1);
        if (n > 0) {
            cur[n] = 0;
            rc = pathmgr_unlink(ORIG);
            out("DSP_UNLINK %s rc=%d errno=%d\n", cur, rc, rc ? errno : 0);
            if (rc) return 4;
        } else out("DSP_UNLINK none\n");
        return dsp_reboot();
    }
    if (!strcmp(mode, "sysreboot")) {
        out("SYSREBOOT in 3 s\n"); sync(); sleep(3); sync();
        return sysmgr_reboot();
    }
    out("usage: dspload patch|on|force|off|release|linked|verify|blob|image|sysreboot ...\n");
    return 1;
}
