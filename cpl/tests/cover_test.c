/* Host test: the album cover (cpl_cover.c): which file belongs to a track, and the picture made of it. From the repository root:
 * cc -std=gnu99 -O1 -g -Wall -fsanitize=address,undefined -I cpl/src/cic -I cpl/src -I cpl/src/common cpl/tests/cover_test.c \
 *    -lpthread -o /tmp/cover_test && /tmp/cover_test [cover.jpg [out.ppm]] */
#include "cpl_cover.c"
#include <assert.h>
#include <stdio.h>

void cp_log(enum cp_log_level level, const char *tag, const char *fmt, ...) { (void)level; (void)tag; (void)fmt; }
uint32_t cpl_meta_now_ms(void) { return 0; }

static void one_scale(unsigned iw, unsigned ih, unsigned w, unsigned h)
{
    uint8_t *in = malloc(iw * ih * 3), *out = malloc(w * h * 3);
    unsigned i, x, y;
    /* one colour stays exactly that colour */
    for (i = 0; i < iw * ih; i++) { in[i * 3] = 255; in[i * 3 + 1] = 100; in[i * 3 + 2] = 0; }
    assert(scale(in, iw, ih, out, w, h, w * 3));
    for (i = 0; i < w * h; i++) assert(out[i * 3] == 255 && out[i * 3 + 1] == 100 && out[i * 3 + 2] == 0);
    /* a ramp from left to right (red) and top to bottom (green) stays one */
    for (y = 0; y < ih; y++) for (x = 0; x < iw; x++) {
        in[(y * iw + x) * 3] = (uint8_t)(x * 255 / iw); in[(y * iw + x) * 3 + 1] = (uint8_t)(y * 255 / ih);
    }
    assert(scale(in, iw, ih, out, w, h, w * 3));
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) {
        int r = out[(y * w + x) * 3] - (int)((2 * x + 1) * 255 / (2 * w)), g = out[(y * w + x) * 3 + 1] - (int)((2 * y + 1) * 255 / (2 * h));
        int slack = 2 + 255 / (int)(iw < ih ? iw : ih);
        assert(abs(r) <= slack && abs(g) <= slack);
    }
    free(in); free(out);
}

int main(int argc, char **argv)
{
    static const uint8_t junk[300] = {0xff, 0xd8, 0xff, 0xe0, 1, 2, 3};
    unsigned a, b;
    one_scale(600, 600, 270, 270);
    one_scale(1600, 1200, 270, 202);
    one_scale(270, 270, 270, 270);
    one_scale(100, 64, 270, 172);
    one_scale(1, 1, 270, 270);
    one_scale(601, 7, 270, 2);

    assert(!cpl_cover_serial(0) && !cpl_cover_serial(128));
    cpl_cover_put(128, junk, sizeof(junk));
    a = cpl_cover_serial(128);
    assert(a && !cpl_cover_serial(129) && !cpl_cover_render(a, 270) && !cpl_cover_render(0, 270));
    cpl_cover_put(129, junk, sizeof(junk));          /* the next one, before its track: the shown one stays */
    b = cpl_cover_serial(129);
    assert(b && b != a && cpl_cover_serial(128) == a);
    cpl_cover_put(130, junk, sizeof(junk));          /* the oldest goes */
    assert(!cpl_cover_serial(128) && cpl_cover_serial(129) == b && cpl_cover_serial(130));
    cpl_cover_put(129, junk, 100);                   /* the same id again: a new file */
    assert(cpl_cover_serial(129) && cpl_cover_serial(129) != b && cpl_cover_serial(130));
    cpl_cover_put(129, NULL, 0);
    assert(!cpl_cover_serial(129) && cpl_cover_serial(130));
    cpl_cover_clear();
    assert(!cpl_cover_serial(130));

    if (argc > 1) {
        static uint8_t file[4 << 20];
        FILE *f = fopen(argv[1], "rb");
        size_t n = f ? fread(file, 1, sizeof(file), f) : 0;
        struct cpl_cover_image *img;
        assert(n);
        fclose(f);
        cpl_cover_put(7, file, n);
        img = cpl_cover_render(cpl_cover_serial(7), 270);
        if (!img) { printf("not decoded\n"); cpl_cover_clear(); return 2; }
        assert(img->w == 270 && img->h == 270 && img->len == CPL_COVER_HEADER + 270 * 270 * 3 && img->data[0] == 'D' && img->data[1] == 'M');
        printf("%s: %lu bytes -> %ux%u\n", argv[1], (unsigned long)n, img->w, img->h);
        if (argc > 2 && (f = fopen(argv[2], "wb"))) {
            fprintf(f, "P6 %u %u 255\n", img->w, img->h);
            fwrite(img->data + CPL_COVER_HEADER, 1, img->len - CPL_COVER_HEADER, f);
            fclose(f);
        }
        free(img);
        cpl_cover_clear();
    }
    printf("cover_test ok\n");
    return 0;
}
