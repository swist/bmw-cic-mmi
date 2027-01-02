/* Host test of the speech gain and its limiter (no CIC SDK required). From the repository root:
 * cc -std=c99 -Wall -Wextra -Werror -fsanitize=undefined -I cpl/src/cic cpl/tests/voice_gain_test.c -lm -o /tmp/voice_gain_test
 * /tmp/voice_gain_test
 */
#include "voice_gain.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define N 511
static int32_t in[N * 40];
static int16_t out[N * 40];

static void run(struct voice_gain *g, int n)
{
    for (int i = 0; i < n; i += N)
        vg_run(g, in + i, out + i, n - i < N ? n - i : N);
}
static double rms(int from, int to)
{
    double s = 0;
    for (int i = from; i < to; i++)
        s += (double)out[i] * out[i];
    return sqrt(s / (to - from));
}
static void tone(double amp)
{
    for (int i = 0; i < N * 40; i++)
        in[i] = (int32_t)lrint(amp * sin(i * 2 * 3.14159265358979 * 440 / 16000));
}
static int db_of(const char *text)
{
    return vg_db_of(text, (int)strlen(text));
}

int main(void)
{
    struct voice_gain g;
    const int all = N * 40;

    /* 0 dB: what sat16 gave before, sample for sample, also where the mix is over full scale */
    srand(1);
    for (int i = 0; i < all; i++)
        in[i] = rand() % 140000 - 70000;
    vg_start(&g, vg_from_db(0));
    run(&g, all);
    for (int i = 0; i < all; i++)
        assert(out[i] == (in[i] > 32767 ? 32767 : in[i] < -32768 ? -32768 : in[i]));
    assert(g.limited == 0);

    /* every step on noise of any level: same sign, never quieter, never past full scale (int16 kept the value) */
    for (int db = 3; db <= VG_DB_MAX; db += 3)
        for (int level = 100; level <= 65536; level *= 2) {
            for (int i = 0; i < all; i++)
                in[i] = rand() % (2 * level) - level;
            vg_start(&g, vg_from_db(db));
            run(&g, all);
            for (int i = 0; i < all; i++) {
                int32_t x = in[i] > 32767 ? 32767 : in[i] < -32768 ? -32768 : in[i];
                assert(x == 0 ? out[i] == 0 : (x > 0) == (out[i] > 0) && abs(out[i]) >= abs(x));
            }
        }

    /* quiet speech gets the whole gain; a loud tone reaches full scale and no more */
    for (int db = 0; db <= VG_DB_MAX; db += 3) {
        tone(3000);
        vg_start(&g, vg_from_db(db));
        run(&g, all);
        assert(fabs(20 * log10(rms(0, all) / (3000 / sqrt(2))) - db) < 0.05);
        assert(g.limited == 0);
        tone(28000);
        vg_start(&g, vg_from_db(db));
        run(&g, all);
        if (db) {
            assert(g.limited > 0);
            assert(rms(1000, all) > 28000 / sqrt(2) && rms(1000, all) <= 32767 / sqrt(2) * 1.05);
        }
    }

    /* the whole gain is back within 0.3 s of a loud passage */
    tone(3000);
    in[10] = 32767;
    vg_start(&g, vg_from_db(6));
    run(&g, all);
    assert(out[10] == 32767);
    assert(fabs(20 * log10(rms(4800, 9600) / (3000 / sqrt(2))) - 6) < 0.05);

    /* a call begins: down to 0 dB without a step, within 0.3 s */
    for (int i = 0; i < all; i++)
        in[i] = 10000;
    vg_start(&g, vg_from_db(6));
    g.want = VG_ONE;
    run(&g, all);
    for (int i = 1; i < all; i++)
        assert(abs(out[i] - out[i - 1]) <= 3);
    assert(out[4800] == 10000);

    assert(db_of("") == 6 && db_of("x") == 6 && db_of("0\n") == 0 && db_of("3") == 3);
    assert(db_of("5\r\n") == 3 && db_of("9") == 9 && db_of("40") == 9 && db_of("-3") == 6 && db_of("99999999999") == 9);
    puts("ok");
    return 0;
}
