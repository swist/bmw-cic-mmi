/* Host test of what /info offers as input devices: knob only, knob and touch (touch.on), touch first. No CIC SDK required.
 * From the repository root:
 * cc -std=gnu99 -Wall -Wextra -I cpl/src/airplay -I cpl/src/common \
 *    cpl/tests/ap_info_touch_test.c cpl/src/airplay/ap_bplist.c -o /tmp/ap_info_touch_test
 * /tmp/ap_info_touch_test
 */
#include "../src/airplay/ap_info.c"
#include <assert.h>
#include <stdio.h>

void cp_log(enum cp_log_level level, const char *tag, const char *fmt, ...)
{
    (void)level; (void)tag; (void)fmt;
}

static struct airplay_server server;

static void check(bool knob_primary, bool knob_and_touch, uint64_t features, uint64_t primary, size_t devices)
{
    server.cfg.knob_primary = knob_primary;
    server.cfg.knob_and_touch = knob_and_touch;
    struct ap_pl *info = ap_info_build(&server);
    const struct ap_pl *display = ap_pl_get(info, "displays")->items[0], *hid = ap_pl_get(info, "hidDevices");
    assert(ap_pl_get(display, "features")->u == features);
    assert(ap_pl_get(display, "primaryInputDevice")->u == primary);
    assert(hid->count == devices);
    ap_pl_free(info);
}

int main(void)
{
    server.cfg.width_px = 1280;
    server.cfg.height_px = 480;
    server.cfg.name = server.cfg.model = server.cfg.manufacturer = server.cfg.source_version = "test";
    check(true, false, 2, 3, 3);   /* the default: knob, media, telephony */
    check(true, true, 10, 3, 4);   /* touch.on: the touchscreen too, the knob still primary */
    check(false, false, 10, 1, 4);

    uint8_t report[12];
    server.touch[0].down = true;
    server.touch[0].x = 960;
    server.touch[0].y = 240;
    ap_hid_touch_report(report, &server);
    const uint8_t want[12] = {0, 1, 0xc0, 0x03, 0xf0, 0, 1};
    assert(memcmp(report, want, sizeof(want)) == 0);
    puts("ap_info touch: ok");
    return 0;
}
