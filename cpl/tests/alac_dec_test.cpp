/* Host test of cpl/src/cic/alac_dec.c against Apple's reference encoder (github.com/macosforge/alac, not part of this
 * repository; ALAC is its folder). From the repository root:
 * g++ -w -O1 -fsanitize=address,undefined -fno-sanitize=shift -fpermissive -I cpl/src/cic -I $ALAC/codec \
 *    cpl/tests/alac_dec_test.cpp -x c cpl/src/cic/alac_dec.c $ALAC/codec/{ag_dec,ag_enc,dp_enc,matrix_enc}.c \
 *    $ALAC/codec/{EndianPortable,ALACBitUtilities}.c -x c++ $ALAC/codec/ALACEncoder.cpp -o /tmp/alac_dec_test
 * /tmp/alac_dec_test [48 kHz stereo S16 raw file ...]
 * Apple's encoder makes 352-frame packets of made up signals and of the files; alac_dec must give every sample back. Then
 * packets with flipped, cut and random bytes: alac_dec may refuse them, but not read or write outside its buffers. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

#include "ALACBitUtilities.h"
#include "ALACEncoder.h"
extern "C" {
#include "alac_dec.h"
}

enum { N = ALAC_DEC_FRAMES };
static unsigned long g_packets, g_raw, g_refused, g_max, g_damaged;

static void damage(struct alac_dec *d, const uint8_t *packet, int len)
{
    for (int k = 0; k < 6; k++) {
        const int l = k == 3 ? rand() % len : len;
        uint8_t *m = (uint8_t *)malloc(l ? l : 1);
        const int16_t *pcm;
        memcpy(m, packet, l);
        if (k < 3)
            m[rand() % len] ^= 1 << rand() % 8;
        else if (k > 3)
            for (int j = k == 4 ? 3 : 0; j < len; j++)
                m[j] = rand();
        const int n = alac_dec_run(d, m, l, &pcm);
        assert(n <= ALAC_DEC_FRAMES_MAX);
        g_damaged++;
        if (n < 0) {
            g_refused++;
            assert(alac_dec_conceal(d, &pcm) > 0);
        }
        free(m);
    }
}

static void run(const char *name, const std::vector<int16_t> &pcm, int ch, bool fast)
{
    AudioFormatDescription in = {}, out = {};
    in.mSampleRate = out.mSampleRate = 48000;
    in.mFormatID = kALACFormatLinearPCM;
    in.mFormatFlags = kALACFormatFlagIsSignedInteger | kALACFormatFlagIsPacked;
    in.mBitsPerChannel = 16;
    in.mChannelsPerFrame = out.mChannelsPerFrame = ch;
    in.mBytesPerPacket = in.mBytesPerFrame = 2 * ch;
    in.mFramesPerPacket = 1;
    out.mFormatID = kALACFormatAppleLossless;
    out.mFormatFlags = 1;              /* 16 bit */
    out.mFramesPerPacket = N;
    ALACEncoder enc;
    enc.SetFrameSize(N);
    enc.SetFastMode(fast);
    assert(enc.InitializeEncoder(out) == 0);
    struct alac_dec *d = alac_dec_open(ch, N), *bad = alac_dec_open(ch, N);
    unsigned long bytes = 0, packets = 0;
    const char *dump = getenv("ALAC_DUMP");   /* the stereo packets, each behind its length (2 bytes, little endian) */
    FILE *f = dump && ch == 2 && !fast ? fopen(dump, "ab") : NULL;
    for (size_t at = 0; at + ch <= pcm.size(); at += N * ch) {
        const int left = (int)((pcm.size() - at) / ch), frames = left < N ? left : N;
        int16_t src[2 * N];
        unsigned char buf[8 * N + 64];
        int32_t len = frames * 2 * ch;
        memcpy(src, &pcm[at], len);
        assert(enc.Encode(in, out, (unsigned char *)src, buf, &len) == 0);
        uint8_t *exact = (uint8_t *)malloc(len);   /* no longer than it is: the sanitizer sees any read behind it */
        memcpy(exact, buf, len);
        const int16_t *got;
        const int n = alac_dec_run(d, exact, len, &got);
        if (n != frames || memcmp(got, &pcm[at], frames * 2 * ch) != 0) {
            printf("%s: packet %lu: %d frames, %s\n", name, packets, n, n < 0 ? alac_dec_error(d) : "samples differ");
            exit(1);
        }
        if (f) {
            fputc(len & 255, f); fputc(len >> 8, f); fwrite(exact, 1, len, f);
        }
        g_raw += exact[2] >> 1 & 1;    /* the escape bit, behind 22 others */
        damage(bad, exact, len);
        free(exact);
        bytes += len;
        packets++;
        if ((unsigned long)len > g_max)
            g_max = len;
    }
    if (f)
        fclose(f);
    printf("%-20s %d ch %s: %5lu packets, %4.0f kbit/s\n", name, ch, fast ? "fast" : "full", packets,
           bytes * 8.0 * 48 / (packets * N));
    g_packets += packets;
    alac_dec_close(d);
    alac_dec_close(bad);
}

int main(int argc, char **argv)
{
    static const char *const names[] = {"silence", "sine", "sweep", "noise", "quiet noise", "full scale square",
                                        "clicks in silence", "music-like"};
    for (int i = 1; i < argc; i++) {
        FILE *f = fopen(argv[i], "rb");
        std::vector<int16_t> v;
        int16_t b[4096];
        size_t n;
        assert(f);
        while ((n = fread(b, 2, 4096, f)) > 0)
            v.insert(v.end(), b, b + n);
        fclose(f);
        run(argv[i], v, 2, false);
    }
    unsetenv("ALAC_DUMP");
    for (int ch = 1; ch <= 2; ch++)
        for (int kind = 0; kind < 8; kind++) {
            std::vector<int16_t> v;
            for (int i = 0; i < 48000 * 2 - 100; i++)   /* a short last packet */
                for (int c = 0; c < ch; c++) {
                    const double t = i / 48000.0;
                    double s = 0;
                    switch (kind) {
                    case 1: s = 20000 * sin(2 * M_PI * 440 * t + c); break;
                    case 2: s = 30000 * sin(2 * M_PI * (20 + 5000 * t) * t + c * .3); break;
                    case 3: s = rand() % 65536 - 32768; break;
                    case 4: s = rand() % 7 - 3; break;
                    case 5: s = (i / 50 + c) % 2 ? 32767 : -32768; break;
                    case 6: s = i % 1777 == 0 ? rand() % 65536 - 32768 : 0; break;
                    case 7:
                        for (int h = 1; h < 12; h++)
                            s += 6000.0 / h * sin(2 * M_PI * 110 * h * t * (1 + c * .001)) * (1 + sin(6 * t * h));
                        s += rand() % 200 - 100;
                        break;
                    }
                    v.push_back((int16_t)(s > 32767 ? 32767 : s < -32768 ? -32768 : s));
                }
            run(names[kind], v, ch, false);
            run(names[kind], v, ch, true);
        }
    printf("ok: %lu packets bit-exact, %lu of them uncompressed, longest %lu bytes; %lu damaged ones, %lu refused\n",
           g_packets, g_raw, g_max, g_damaged, g_refused);
    return 0;
}
