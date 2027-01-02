/* cpl_plan.h */
#include "cpl_plan.h"

#include <fcntl.h>
#include <unistd.h>

#include "cpl_paths.h"

/* Is CarPlay's DSP image, as dspload made it from the car's own, one of 2363004? The images are told apart by their size, as
 * dspload does (blob_record): ours has the decoder as its last record, {length, address, "AVCB" ...}, which begins where the
 * stock image had its last word. Not by the stock path: that may be linked to an image of ours or Android Auto's. */
#define DSP_STOCK 2363004L
int cpl_plan_tvofree_ok(void)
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
