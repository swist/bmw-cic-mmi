/* Host test: the statistics box's counting (statbox.c), its numbers and its picture (statbox/look.h). From the repository root:
 * cc -std=gnu99 -O2 -Wall -I cpl/src/cic -I cpl/src/statbox cpl/tests/statbox_test.c -lpthread -lrt \
 *    -o /tmp/statbox_test && /tmp/statbox_test [picture.ppm] */
#include "statbox.c"
#include "look.h"
#include <assert.h>

static long long t_us = 5000000000LL;
static void picture(int gap_ms, int delay_ms, int waiting, unsigned lost)
{
    t_us += gap_ms * 1000LL;
    statbox_flip(t_us, delay_ms < 0 ? STATBOX_NONE : delay_ms * 1000, waiting, lost);
}

int main(int argc, char **argv)
{
    struct stat_now a, b;
    struct stat_sum r;
    int i;
    /* closed: nothing is counted */
    statbox_bytes(100); picture(40, 50, 1, 0); statbox_visible(1);
    assert(!statbox_on() && make_shared() == 0 && !S->bytes && !S->flips && !S->visible);
    g_want = 1;
    statbox_visible(1);
    assert(S->visible && S->visible_ms);

    /* one second at 25 pictures/s, 40 KB each, one of them late and one skipped; 18 were lost before the box opened */
    picture(40, 50, 0, 18);
    assert(S->ring[0].gap_us == STATBOX_NO_GAP && S->lost == 0);
    a = stat_take(S, (unsigned)(t_us / 1000));
    for (i = 0; i < 23; ++i) { statbox_bytes(40000); picture(40, 50, 1, 18); }
    statbox_bytes(40000); picture(80, 98, 3, 19);
    b = stat_take(S, (unsigned)(t_us / 1000));
    r = stat_between(S, a, b);
    assert(b.at_ms - a.at_ms == 1000 && r.kbit == 7680 && r.fps10 == 240 && r.gaps == 24);
    assert(r.gap_avg == 41666 && r.gap_max == 80000 && r.delay_avg == 52000 && r.delay_max == 98000);
    assert(r.waiting == 3 && r.lost == 1);
    look_paint(&r);
    if (argc > 1) {
        FILE *f = fopen(argv[1], "wb");
        assert(f);
        fprintf(f, "P6 %d %d 255\n", BOX_W, BOX_H);
        for (i = 0; i < BOX_W * BOX_H; ++i) {
            unsigned c = pic[i / BOX_W][i % BOX_W];
            fputc(c >> 16 & 255, f); fputc(c >> 8 & 255, f); fputc(c & 255, f);
        }
        fclose(f);
    }

    /* a still screen: nothing came */
    a = b; b.at_ms += 1000;
    r = stat_between(S, a, b);
    assert(!r.kbit && !r.fps10 && !r.gaps && r.delay_avg == STATBOX_NONE && r.waiting == STATBOX_NONE && r.lost == 1);
    look_paint(&r);

    /* away and back: the time away is no gap; the DSP started again, its counts from 0 */
    statbox_visible(0); assert(!S->visible); statbox_visible(1);
    a = stat_take(S, (unsigned)(t_us / 1000));
    picture(60000, -1, STATBOX_NONE, 0); picture(40, -1, STATBOX_NONE, 0);
    r = stat_between(S, a, stat_take(S, a.at_ms + 1000));
    assert(r.gaps == 1 && r.gap_max == 40000 && r.delay_max == STATBOX_NONE && r.lost == 1);

    /* counters over their end, and more pictures than the ring holds */
    S->bytes = 0xffffff00u; S->flips = 0xffffff80u;
    a = stat_take(S, 0xffffff00u);
    statbox_bytes(125000);
    for (i = 0; i < 200; ++i) picture(5, 20, 0, 0);
    r = stat_between(S, a, stat_take(S, a.at_ms + 1000));
    assert(r.kbit == 1000 && r.fps10 == 2000 && r.gap_avg == 5000 && r.gap_max == 5000 && r.delay_avg == 20000);

    /* every text fits the box and has all its letters */
    memset(&r, 0xff, sizeof r); r.gaps = 1; r.kbit = 99999; r.fps10 = 9999; r.gap_max = r.gap_avg = 0xfffffffeu;
    r.delay_avg = r.delay_max = r.waiting = 0x7fffffff;
    look_paint(&r);
    for (i = 0; i < BOX_H; ++i) assert(pic[i][BOX_W - 1] == BACK && pic[i][0] == BACK);

    /* a program that cannot be started: the box is closed again */
    g_want = 0;
    assert(statbox_toggle(NULL) == 1);
    for (i = 0; i < 200 && (g_want || g_thread); ++i) usleep(10000);
    assert(!g_want && !g_thread && !statbox_on());
    shm_unlink(STATBOX_SHM);
    puts("ok");
    return 0;
}
