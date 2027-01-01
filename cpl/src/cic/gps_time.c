/* See gps_time.h. The calendar is computed here: QNX 6.3's timegm is not in every libc the CIC versions have. */
#include "gps_time.h"

#include <math.h>

/* Days since 1970-01-01 of a Gregorian date; years are counted from March so that the leap day is the last. */
static long long days_from_date(int y, int m, int d)
{
    y -= m <= 2;
    long long era = y / 400;
    int yoe = (int)(y - era * 400);
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

static void date_from_days(long long days, int *y, int *m, int *d)
{
    days += 719468;
    long long era = days / 146097;
    int doe = (int)(days - era * 146097);
    int yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int mp = (5 * doy + 2) / 153;
    *d = doy - (153 * mp + 2) / 5 + 1;
    *m = mp < 10 ? mp + 3 : mp - 9;
    *y = (int)(yoe + era * 400) + (*m <= 2);
}

enum gps_time_set gps_clock_set(struct gps_clock *c, const struct gps_utc *u, long long mono_ms)
{
    if (u->year < 1980 || u->year > 2099 || u->month < 1 || u->month > 12 || u->day < 1 || u->day > 31 ||
        u->hour < 0 || u->hour > 23 || u->minute < 0 || u->minute > 59 || u->second < 0 || u->second > 60)
        return GPS_TIME_BAD;
    long long t = days_from_date(u->year, u->month, u->day) * 86400 + u->hour * 3600 + u->minute * 60 + u->second;
    enum gps_time_set r = GPS_TIME_OK;
    if (t < GPS_TIME_FIRST) {
        t += GPS_TIME_1024_WEEKS;
        r = GPS_TIME_ROLLED;
    }
    if (t < GPS_TIME_FIRST)
        return GPS_TIME_BAD;
    c->unix_s = t;
    c->mono_ms = mono_ms;
    c->have = 1;
    return r;
}

static long long clock_unix(const struct gps_clock *c, long long mono_ms)
{
    return c->unix_s + (mono_ms > c->mono_ms ? (mono_ms - c->mono_ms) / 1000 : 0);
}

int gps_clock_get(const struct gps_clock *c, long long mono_ms, struct gps_utc *u)
{
    if (!c->have)
        return 0;
    long long t = clock_unix(c, mono_ms);
    int s = (int)(t % 86400);
    date_from_days(t / 86400, &u->year, &u->month, &u->day);
    u->hour = s / 3600;
    u->minute = s / 60 % 60;
    u->second = s % 60;
    return 1;
}

/* The sun's place by the Astronomical Almanac's low-precision formulae (0.01 degrees until 2050), d in days since
 * 2000-01-01 12:00 UTC. Down: its centre more than 0.833 degrees under the horizon (its radius and the refraction),
 * as sunrise and sunset are defined. */
int gps_clock_sun_down(const struct gps_clock *c, long long mono_ms, double lat_deg, double lon_deg)
{
    if (!c->have)
        return -1;
    const double rad = 3.14159265358979323846 / 180.0;
    double d = (double)(clock_unix(c, mono_ms) - 946728000LL) / 86400.0;
    double g = (357.529 + 0.98560028 * d) * rad;                                     /* mean anomaly */
    double l = (280.459 + 0.98564736 * d) * rad + (1.915 * sin(g) + 0.020 * sin(2 * g)) * rad; /* ecliptic longitude */
    double e = (23.439 - 0.00000036 * d) * rad;                                      /* obliquity */
    double sin_dec = sin(e) * sin(l);
    double ra = atan2(cos(e) * sin(l), cos(l));
    double h = (280.46061837 + 360.98564736629 * d + lon_deg) * rad - ra;            /* local hour angle */
    double lat = lat_deg * rad;
    double sin_alt = sin(lat) * sin_dec + cos(lat) * sqrt(1.0 - sin_dec * sin_dec) * cos(h);
    return sin_alt < -0.01454;                                                       /* sin(-0.833 degrees) */
}
