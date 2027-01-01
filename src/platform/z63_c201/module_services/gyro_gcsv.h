#ifndef FX_Z63_GYRO_GCSV_H
#define FX_Z63_GYRO_GCSV_H
#include <stdint.h>

#define GYRO_GCSV_HEADER(mode) "GYROFLOW IMU LOG\nversion,1.3\nid,Z63_H21_" mode \
    "\norientation,XYZ\ntscale,0.000001\ngscale,1\nt,gx,gy,gz\n"
static const char gyro_gcsv_base_header[] = GYRO_GCSV_HEADER("base");
static const char gyro_gcsv_vr_header[] = GYRO_GCSV_HEADER("C456");
#undef GYRO_GCSV_HEADER

static uint64_t gcsv_us(const unsigned char *p)
{
    uint64_t x = 0;
    for (unsigned i = 8; i; --i) x = (x << 8) | p[i - 1u];
    return x;
}

static int gcsv_i16(const unsigned char *p)
{
    return (int)(p[0] | (p[1] << 8)) - ((p[1] & 128) << 9);
}

static char *gcsv_uint(char *p, uint64_t value, unsigned width)
{
    char *first = p;
    do {
        *p++ = (char)('0' + value % 10u);
        value /= 10u;
    } while (value || (unsigned)(p - first) < width);
    for (char *last = p - 1; first < last; ++first, --last) {
        char t = *first;
        *first = *last;
        *last = t;
    }
    return p;
}

/* Native GRAW2 rows. Gains in 10^-13 rad/count after conversion to us.
 * Each product is below 10^18 even at both signed 16-bit limits. */
static unsigned gyro_gcsv_row(char *dst, unsigned cap, const unsigned char *prev,
                              const unsigned char *cur, const unsigned char *next,
                              uint64_t first_us, int compensate)
{
    static const int64_t gyro[] = {-24884133809621LL, -25371961182744LL, -20234003354179LL};
    static const int64_t vr[] = {-6415400000000LL, -13973700000000LL, -14501900000000LL};
    if (!dst || !cur) return 0;
    uint64_t t = gcsv_us(cur + 8), start = gcsv_us(cur + 16);
    if (t < first_us || t <= start || t - start > INT64_MAX) return 0;
    uint64_t l = prev ? gcsv_us(prev + 8) : t, r = next ? gcsv_us(next + 8) : t;
    if ((prev && l >= t) || (next && r <= t) || (compensate && (r == l || r - l > INT64_MAX))) return 0;

    /* 20 timestamp digits, three comma/sign/6.12 fields, LF. */
    char row[84], *p = gcsv_uint(row, t - first_us, 1u);
    for (unsigned i = 0; i < 3; ++i) {
        unsigned k = 32u + i * 24u;
        int64_t v = gyro[i] * gcsv_i16(cur + k + 26u) / (int64_t)(t - start);
        if (compensate) {
            int delta = gcsv_i16((next ? next : cur) + k + 12u)
                      - gcsv_i16((prev ? prev : cur) + k + 12u);
            v += vr[i] * delta / (int64_t)(r - l);
        }
        *p++ = ',';
        uint64_t mag = ((uint64_t)(v < 0 ? -v : v) + 5u) / 10u;
        if (v < 0 && mag) *p++ = '-';
        p = gcsv_uint(p, mag / 1000000000000ULL, 1u);
        *p++ = '.';
        p = gcsv_uint(p, mag % 1000000000000ULL, 12u);
    }
    *p++ = '\n';
    unsigned n = (unsigned)(p - row);
    if (n > cap) return 0;
    for (unsigned i = 0; i < n; ++i) dst[i] = row[i];
    return n;
}
#endif
