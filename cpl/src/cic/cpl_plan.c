/* The picture mode of the session: cpl_plan.h. */
#include "cpl_plan.h"

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "cpl_paths.h"

static const struct cpl_picture *volatile g_plan = &kCplPicture[CPL_PIC_DEFAULT];

/* The mode as it is without tvofree: with no more pictures than BMW's output takes. */
static struct cpl_picture g_paced;

int cpl_picture_file(void)
{
    char t[16];
    int fd = open(CPL_PICTURE_TXT, O_RDONLY), n = fd < 0 ? 0 : (int)read(fd, t, sizeof t - 1), i;
    if (fd >= 0)
        close(fd);
    t[n > 0 ? n : 0] = 0;
    t[strcspn(t, " \r\n")] = 0;
    for (i = 0; i < CPL_PICS; i++)
        if (strcmp(t, kCplPicture[i].name) == 0)
            return i;
    return CPL_PIC_DEFAULT;
}

int cpl_picture_save(int mode)
{
    char t[16];
    int fd = open(CPL_PICTURE_TXT ".new", O_WRONLY | O_CREAT | O_TRUNC, 0644), n, ok;
    if (fd < 0)
        return 0;
    n = snprintf(t, sizeof t, "%s\n", kCplPicture[mode].name);
    ok = write(fd, t, n) == n;
    fsync(fd);
    close(fd);
    return ok && rename(CPL_PICTURE_TXT ".new", CPL_PICTURE_TXT) == 0;
}

/* Is CarPlay's DSP image, as dspload made it from the car's own, one of 2363004? The images are told apart by their size, as
 * dspload does (blob_record): ours has the decoder as its last record, {length, address, "AVCB" ...}, which begins where the
 * stock image had its last word. Not by the stock path: that may be linked to an image of ours or Android Auto's. */
#define DSP_STOCK 2363004L
static int dsp_2363004(void)
{
    unsigned char w[12];
    long len, end;
    int fd = open(CPL_DSP_IMG, O_RDONLY), ok;
    if (fd < 0)
        return 0;
    end = (long)lseek(fd, 0, SEEK_END);
    ok = lseek(fd, DSP_STOCK - 4, SEEK_SET) == DSP_STOCK - 4 && read(fd, w, 12) == 12;
    close(fd);
    len = ok && !w[0] ? (long)w[1] << 16 | w[2] << 8 | w[3] : 0;
    return len && w[8] == 'B' && w[9] == 'C' && w[10] == 'V' && w[11] == 'A' && end == DSP_STOCK + 8 + ((len + 3) & ~3L);
}

int cpl_plan_tvofree_ok(void) { return dsp_2363004(); }

static const struct cpl_picture *plan_of(int i)
{
    const struct cpl_picture *p = &kCplPicture[i];
    if (!p->tvofree || dsp_2363004())
        return p;
    g_paced = *p;
    g_paced.tvofree = 0;
    g_paced.fps = CPL_PIC_TVO_FPS;
    return &g_paced;
}

void cpl_plan_take(void) { g_plan = plan_of(cpl_picture_file()); }

const struct cpl_picture *cpl_plan(void) { return g_plan; }
