/* Writer for cicaalive's shared-memory video ring (dsp_ring.h). The algorithms
 * are libcicaa's aa_video_native.c (ring_put, worker's config store), so
 * cicaalive sees the same bytes. */
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "dsp_ring.h"

#define BARRIER() __asm__ __volatile__("" ::: "memory")

uint64_t dsp_now_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}

dsp_vring_hdr *dsp_vring_map(const char *name)
{
    int fd, created = 0, i;
    void *m;
    dsp_vring_hdr *r;
    struct stat st;
    fd = shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0666);
    if (fd >= 0) {
        created = 1;
    } else if (errno == EEXIST) {
        fd = shm_open(name, O_RDWR, 0666);
        if (fd < 0)
            return NULL;
    } else {
        return NULL;
    }
    if (created) {
        if (ftruncate(fd, (off_t)DSP_VRING_BYTES) != 0) {
            close(fd);
            shm_unlink(name);
            return NULL;
        }
    } else {
        /* Wait briefly for a concurrent creator to finish ftruncate(). */
        for (i = 0; i < 50; i++) {
            if (fstat(fd, &st) == 0 && (size_t)st.st_size >= DSP_VRING_BYTES)
                break;
            {
                struct timespec ts = {0, 2000000L};
                nanosleep(&ts, NULL);
            }
        }
        if (fstat(fd, &st) != 0 || (size_t)st.st_size < DSP_VRING_BYTES) {
            if (ftruncate(fd, (off_t)DSP_VRING_BYTES) != 0) {
                close(fd);
                return NULL;
            }
        }
    }
    m = mmap(0, DSP_VRING_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (m == MAP_FAILED)
        return NULL;
    r = (dsp_vring_hdr *)m;
    if (created) {
        memset(r, 0, sizeof(*r));
        r->size = DSP_VRING_DATA;
        BARRIER();
        r->magic = DSP_VRING_MAGIC;
    } else {
        /* Wait briefly for a concurrent creator to publish DSP_VRING_MAGIC. */
        for (i = 0; i < 50 && ((volatile dsp_vring_hdr *)r)->magic != DSP_VRING_MAGIC; i++) {
            struct timespec ts = {0, 2000000L};
            nanosleep(&ts, NULL);
        }
        if (((volatile dsp_vring_hdr *)r)->magic != DSP_VRING_MAGIC) {
            memset(r, 0, sizeof(*r));
            r->size = DSP_VRING_DATA;
            BARRIER();
            r->magic = DSP_VRING_MAGIC;
        }
    }
    return r;
}

void dsp_vring_unmap(dsp_vring_hdr *r)
{
    if (r)
        munmap(r, DSP_VRING_BYTES);
}

int dsp_vring_reader_pid(const char *name, uint32_t *pid_out)
{
    int fd;
    struct stat st;
    void *m;
    const volatile dsp_vring_hdr *r;
    if (pid_out)
        *pid_out = 0;
    fd = shm_open(name, O_RDONLY, 0);
    if (fd < 0)
        return errno == ENOENT ? 1 : -1;
    if (fstat(fd, &st) != 0 || (size_t)st.st_size < sizeof(dsp_vring_hdr)) {
        close(fd);
        return 1;
    }
    m = mmap(0, sizeof(dsp_vring_hdr), PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    if (m == MAP_FAILED)
        return -1;
    r = (const volatile dsp_vring_hdr *)m;
    if (r->magic != DSP_VRING_MAGIC) {
        munmap(m, sizeof(dsp_vring_hdr));
        return 1;
    }
    if (pid_out)
        *pid_out = r->reader_pid;
    munmap(m, sizeof(dsp_vring_hdr));
    return 0;
}

int dsp_vring_put(dsp_vring_hdr *r, const uint8_t *frame, uint32_t len, int idr, uint64_t pts_us)
{
    return dsp_vring_put_tag(r, frame, len, idr, pts_us, 0);
}

int dsp_vring_put_tag(dsp_vring_hdr *r, const uint8_t *frame, uint32_t len, int idr, uint64_t pts_us, uint32_t tag)
{
    return dsp_vring_put_parts(r, NULL, 0, frame, len, idr, pts_us, tag);
}

int dsp_vring_put_parts(dsp_vring_hdr *r, const uint8_t *prefix, uint32_t prefix_len,
                        const uint8_t *frame, uint32_t frame_len, int idr, uint64_t pts_us, uint32_t tag)
{
    dsp_vring_rec h;
    uint32_t total, need, w, rd;
    size_t need_sz;
    uint8_t *data;
    if (!r || !r->reader_pid)
        return 1;                                   /* nobody listening */
    if ((prefix_len && !prefix) || (frame_len && !frame))
        return 1;
    if (prefix_len > r->size || frame_len > r->size - prefix_len)
        return 1;
    total = prefix_len + frame_len;
    need_sz = (sizeof(h) + (size_t)total + 3u) & ~(size_t)3u;
    if (need_sz > r->size / 2)
        return 1;
    need = (uint32_t)need_sz;
    w = r->wpos;
    rd = r->rpos;
    data = (uint8_t *)(r + 1);
    if (w >= rd) {
        if (need + (rd == 0 ? 4u : 0u) <= r->size - w)
            ;                                       /* fits at the end */
        else if (need + 4 <= rd) {                  /* wrap to the start */
            uint32_t m = DSP_REC_WRAP;
            if (r->size - w >= 4)
                memcpy(data + w, &m, 4);
            w = 0;
        } else
            return 1;
    } else if (need + 4 > rd - w)
        return 1;
    memset(&h, 0, sizeof(h));
    h.kind = DSP_REC_FRAME;
    h.len = total;
    h.idr = idr ? 1u : 0u;
    h.pad = tag;
    h.pts_us = pts_us;
    memcpy(data + w, &h, sizeof(h));
    if (prefix_len)
        memcpy(data + w + sizeof(h), prefix, prefix_len);
    if (frame_len)
        memcpy(data + w + sizeof(h) + prefix_len, frame, frame_len);
    BARRIER();
    r->wpos = (w + need) % r->size;
    return 0;
}

int dsp_vring_set_config(dsp_vring_hdr *r, const uint8_t *avcc, uint32_t len)
{
    if (!len || len > DSP_VRING_CFGMAX)
        return -1;
    memcpy(r->cfg, avcc, len);
    r->cfg_len = len;
    BARRIER();
    r->cfg_gen++;
    return 0;
}
