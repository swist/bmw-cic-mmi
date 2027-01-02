/* A phone's Bluetooth name. It is kept as UTF-8 and cut down only when it goes to a page, to what the menus' font should
 * have with the CIC's language: Chinese characters with Chinese, Cyrillic with Russian. Plain logic, for C and C++. */
#ifndef BT_NAME_H
#define BT_NAME_H

#include <stddef.h>

enum { BT_NAME_LATIN = 0, BT_NAME_CHINESE, BT_NAME_CYRILLIC };
#define BT_NAME_LETTERS 47   /* a page shows no more, so "(connected)" after the name still fits */

/* The next character of s (len bytes) and how many bytes it takes; *c is 0 for a broken sequence and for one of four
 * bytes (emoji), which the CIC's 16-bit texts cannot hold. */
static inline size_t bt_name_next(const unsigned char *s, size_t len, unsigned *c)
{
    size_t more = s[0] >= 0xf0 ? 3 : s[0] >= 0xe0 ? 2 : s[0] >= 0xc0 ? 1 : 0, k = 1;
    unsigned v = more ? s[0] & (0x3fu >> more) : s[0];
    for (; k <= more && k < len && (s[k] & 0xc0u) == 0x80u; k++)
        v = v << 6 | (s[k] & 0x3fu);
    *c = k <= more || more == 3 || (!more && s[0] >= 0x80) || (more == 1 && v < 0x80) || (more == 2 && v < 0x800)
         || (v >= 0xd800 && v < 0xe000) ? 0 : v;
    return k;
}

/* in (len bytes, or up to its 0) as it is kept: whole characters only, none of the control ones, no space in front (the
 * bonds' file does not keep one). Returns the length. */
static inline size_t bt_name_keep(const unsigned char *in, size_t len, char *out, size_t cap)
{
    size_t o = 0, i = 0;
    while (i < len && in[i]) {
        unsigned c;
        size_t k = bt_name_next(in + i, len - i, &c), j;
        if (c >= 0x20 && c != 0x7f && !(c >= 0x80 && c < 0xa0) && (o || c != 0x20)) {
            if (o + k >= cap)
                break;
            for (j = 0; j < k; j++)
                out[o++] = (char)in[i + j];
        }
        i += k;
    }
    out[o] = '\0';
    return o;
}

/* 1 if a page shows c as it is with this script. */
static inline int bt_name_in_script(unsigned c, int script)
{
    if (script == BT_NAME_CHINESE)
        return (c >= 0x4e00 && c < 0xa000) || (c >= 0x3001 && c <= 0x3011) || (c >= 0xff01 && c <= 0xff5e) || c == 0xb7;
    if (script == BT_NAME_CYRILLIC)
        return (c >= 0x400 && c < 0x460) || c == 0x490 || c == 0x491;
    return 0;
}

/* A kept name for a page: accents go, what the font may not have is left out ("" if that is all of it). Never longer
 * than name, so out may be name itself. Returns the length. */
static inline size_t bt_name_show(const char *name, int script, char *out, size_t cap)
{
    static const char latin1[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
    static const char latin_a[] = "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIiIiJjKkkLlLlLlLlLlNnNnNnnNnOoOoOoOoRrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs";
    const unsigned char *s = (const unsigned char *)name;
    size_t len = 0, o = 0, i = 0, n = 0, j;
    while (s[len])
        len++;
    while (i < len && n < BT_NAME_LETTERS) {
        unsigned c;
        size_t k = bt_name_next(s + i, len - i, &c);
        if (bt_name_in_script(c, script)) {
            if (o + k >= cap)
                break;
            for (j = 0; j < k; j++)
                out[o++] = (char)s[i + j];
            i += k;
            n++;
            continue;
        }
        i += k;
        if (c >= 0x80)
            c = c == 0xa0 || c == 0x3000 ? ' ' : c >= 0xc0 && c < 0x100 ? (unsigned char)latin1[c - 0xc0]
                : c >= 0x100 && c < 0x180 ? (unsigned char)latin_a[c - 0x100]
                : c == 0x2018 || c == 0x2019 ? '\'' : c == 0x2013 || c == 0x2014 ? '-'
                : script == BT_NAME_CHINESE && (c == 0x201c || c == 0x201d) ? '"' : 0;
        if (c < 0x20 || c > 0x7e || (c == ' ' && (!o || out[o - 1] == ' ')))
            continue;
        if (o + 1 >= cap)
            break;
        out[o++] = (char)c;
        n++;
    }
    while (o && out[o - 1] == ' ')
        o--;
    out[o] = '\0';
    return o;
}

#endif
