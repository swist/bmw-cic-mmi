/* The cover of the track that plays (cpl_cover.h). */
#include "cpl_cover.h"

#include <pthread.h>
#include <sched.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "cp_log.h"
#include "cpl_meta.h"
#include "cpl_paths.h"

/* stb_image, its JPEG and PNG parts. An app chooses the picture, so nothing larger than a cover can be is decoded. */
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS
#define STBI_MAX_DIMENSIONS 1600
#define STBI_ASSERT(x) ((void)0)   /* an assert would take HmiMain down */
#include "../../third_party/stb/stb_image.h"

#define TAG "cover"
#define HELD 2          /* the one shown and the next, which may come before its track */
#define MAX_BOX 512

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static struct held { unsigned serial; int id; uint8_t *data; size_t len; } g_held[HELD];   /* serial 0: empty */
static unsigned g_serial;

int cpl_cover_wanted(void)
{
    return access(CPL_SPLIT_ON, F_OK) == 0 && access(CPL_COVER_OFF, F_OK) != 0;
}

static void drop(struct held *h)
{
    free(h->data);
    memset(h, 0, sizeof(*h));
}

void cpl_cover_put(int id, const uint8_t *data, size_t len)
{
    uint8_t *copy = NULL;
    struct held *to = NULL;
    int i;
    if (len && data) {
        copy = malloc(len);
        if (!copy) {
            LOGW(TAG, "no memory for a cover of %lu bytes", (unsigned long)len);
            return;
        }
        memcpy(copy, data, len);
    }
    pthread_mutex_lock(&g_lock);
    for (i = 0; i < HELD; i++)
        if (g_held[i].serial && g_held[i].id == id)
            drop(&g_held[i]);
    if (copy) {
        for (i = 0; i < HELD; i++)   /* an empty place (serial 0), else the oldest */
            if (!to || g_held[i].serial < to->serial)
                to = &g_held[i];
        drop(to);
        to->serial = ++g_serial;
        to->id = id;
        to->data = copy;
        to->len = len;
    }
    pthread_mutex_unlock(&g_lock);
    LOGI(TAG, "transfer %d: %lu bytes", id, (unsigned long)len);
}

void cpl_cover_clear(void)
{
    int i;
    pthread_mutex_lock(&g_lock);
    for (i = 0; i < HELD; i++)
        drop(&g_held[i]);
    pthread_mutex_unlock(&g_lock);
}

unsigned cpl_cover_serial(int id)
{
    unsigned serial = 0;
    int i;
    pthread_mutex_lock(&g_lock);
    for (i = 0; i < HELD; i++)
        if (g_held[i].serial && g_held[i].id == id)
            serial = g_held[i].serial;
    pthread_mutex_unlock(&g_lock);
    return serial;
}

/* How much of each source pixel a target pixel takes: from * to / 256ths, adding up to 256. */
struct span { unsigned short from, count; unsigned at; };

static void spans(struct span *s, unsigned short *weight, unsigned src, unsigned dst)
{
    unsigned i, n = 0;
    for (i = 0; i < dst; i++) {
        /* target pixel i covers [a, b) of the source, both in 1/dst of a source pixel */
        unsigned a = i * src, b = a + src, p = a / dst, left = 256, best = n;
        s[i].from = (unsigned short)p;
        s[i].at = n;
        for (; p * dst < b; p++) {
            unsigned lo = p * dst > a ? p * dst : a, hi = (p + 1) * dst < b ? (p + 1) * dst : b;
            unsigned w = (hi - lo) * 256 / src;
            weight[n] = (unsigned short)w;
            left -= w;
            if (w > weight[best])
                best = n;
            n++;
        }
        weight[best] = (unsigned short)(weight[best] + left);   /* what rounding lost */
        s[i].count = (unsigned short)(n - s[i].at);
    }
}

static void scale_row(const uint8_t *in, unsigned short *out, const struct span *s, const unsigned short *weight, unsigned w)
{
    unsigned x, k;
    for (x = 0; x < w; x++) {
        const uint8_t *p = in + s[x].from * 3;
        const unsigned short *q = weight + s[x].at;
        unsigned r = 0, g = 0, b = 0;
        for (k = s[x].count; k; k--, p += 3, q++) {
            r += p[0] * *q;
            g += p[1] * *q;
            b += p[2] * *q;
        }
        out[0] = (unsigned short)r;   /* 255 * 256 at most */
        out[1] = (unsigned short)g;
        out[2] = (unsigned short)b;
        out += 3;
    }
}

/* Each target pixel is the mean of the source's under it; stride: bytes from one target row to the next. 0: no memory. */
static int scale(const uint8_t *in, unsigned iw, unsigned ih, uint8_t *out, unsigned w, unsigned h, unsigned stride)
{
    struct span *sx = malloc((w + h) * sizeof(*sx)), *sy = sx + w;
    unsigned short *wx = malloc((iw + 2 * w + ih + 2 * h) * sizeof(*wx)), *wy = wx + iw + 2 * w;
    unsigned short *row = malloc(w * 3 * sizeof(*row));
    unsigned *sum = malloc(w * 3 * sizeof(*sum));
    unsigned x, y, k, have = ih;
    int ok = sx && wx && row && sum;
    if (ok) {
        spans(sx, wx, iw, w);
        spans(sy, wy, ih, h);
    }
    for (y = 0; ok && y < h; y++) {
        memset(sum, 0, w * 3 * sizeof(*sum));
        for (k = 0; k < sy[y].count; k++) {
            unsigned from = sy[y].from + k, q = wy[sy[y].at + k];
            if (from != have) {   /* the last one of a target row is often the next row's first */
                scale_row(in + from * iw * 3, row, sx, wx, w);
                have = from;
            }
            for (x = 0; x < w * 3; x++)
                sum[x] += row[x] * q;
        }
        for (x = 0; x < w * 3; x++)
            out[x] = (uint8_t)((sum[x] + 32768) >> 16);
        out += stride;
    }
    free(sx);
    free(wx);
    free(row);
    free(sum);
    return ok;
}

static struct cpl_cover_image *decode(const uint8_t *data, size_t len, unsigned box, unsigned *w, unsigned *h, int *iw, int *ih)
{
    struct cpl_cover_image *img = NULL;
    unsigned side;
    int parts;
    uint8_t *rgb = stbi_load_from_memory(data, (int)len, iw, ih, &parts, 3);
    if (!rgb)
        return NULL;
    side = *iw > *ih ? *iw : *ih;
    *w = (*iw * box + side / 2) / side;
    *h = (*ih * box + side / 2) / side;
    if (*w && *h)
        img = calloc(1, sizeof(*img) + CPL_COVER_HEADER + box * box * 3);
    if (img) {
        unsigned char *d = img->data;
        img->w = img->h = (unsigned short)box;
        img->len = CPL_COVER_HEADER + box * box * 3;
        d[0] = 'D';
        d[1] = 'M';
        d[2] = d[4] = (unsigned char)box;
        d[3] = d[5] = (unsigned char)(box >> 8);
        d[14] = 7;
        if (!scale(rgb, *iw, *ih, d + CPL_COVER_HEADER + ((box - *h) / 2 * box + (box - *w) / 2) * 3, *w, *h, box * 3)) {
            free(img);
            img = NULL;
        }
    }
    stbi_image_free(rgb);
    return img;
}

struct cpl_cover_image *cpl_cover_render(unsigned serial, unsigned box)
{
    struct cpl_cover_image *img;
    uint8_t *copy = NULL;
    size_t len = 0;
    unsigned w, h;
    int i, iw = 0, ih = 0, policy, lowered = 0;
    struct sched_param was, low;
    uint32_t start = cpl_meta_now_ms();
    if (!serial || !box || box > MAX_BOX)
        return NULL;
    pthread_mutex_lock(&g_lock);
    for (i = 0; i < HELD; i++)
        if (g_held[i].serial == serial && (copy = malloc(g_held[i].len)) != NULL) {
            len = g_held[i].len;
            memcpy(copy, g_held[i].data, len);
        }
    pthread_mutex_unlock(&g_lock);
    if (!copy)
        return NULL;
    /* Below the CIC's own threads and CarPlay's: the cover can wait. */
    if (pthread_getschedparam(pthread_self(), &policy, &was) == 0) {
        low = was;
        low.sched_priority = was.sched_priority - 2;
        lowered = low.sched_priority >= sched_get_priority_min(policy) &&
                  pthread_setschedparam(pthread_self(), policy, &low) == 0;
    }
    img = decode(copy, len, box, &w, &h, &iw, &ih);
    if (lowered)
        pthread_setschedparam(pthread_self(), policy, &was);
    free(copy);
    if (img) {
        img->serial = serial;
        LOGI(TAG, "%lu bytes, %dx%d, drawn at %ux%u in %lu ms", (unsigned long)len, iw, ih, w, h,
             (unsigned long)(cpl_meta_now_ms() - start));
    } else {
        LOGW(TAG, "%lu bytes could not be decoded: %s", (unsigned long)len,
             stbi_failure_reason() ? stbi_failure_reason() : "no memory");
    }
    return img;
}
