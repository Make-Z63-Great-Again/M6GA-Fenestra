#include "lut3d.h"
#include "../../card_boot_native.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

#define LUT_MAX_SIZE 33u
#define LUT_MAX_ENTRIES (LUT_MAX_SIZE * LUT_MAX_SIZE * LUT_MAX_SIZE)
#define LUT_LINE_MAX 255u
#define LUT_READ_BUF 512u

static uint16_t s_table[2][LUT_MAX_ENTRIES * 3u];
static _Atomic uint32_t s_active = UINT32_C(0xffffffff);
static _Atomic uint32_t s_size;
static _Atomic uint64_t s_generation;

typedef struct {
    fx_z63_lut3d_read_fn read;
    void *ctx;
    uint8_t buf[LUT_READ_BUF];
    uint32_t pos;
    uint32_t len;
    int eof;
    int failed;
} LutStream;

static size_t text_len(const char *s)
{
    size_t n = 0u;
    while (s && s[n]) n++;
    return n;
}

static int text_starts(const char *s, const char *prefix, size_t n)
{
    for (size_t i = 0u; i < n; i++)
        if (!s[i] || s[i] != prefix[i]) return 0;
    return 1;
}

static int stream_byte(LutStream *s)
{
    if (s->pos >= s->len) {
        if (s->eof || s->failed)
            return -1;
        int got = s->read(s->ctx, s->buf, (uint32_t)sizeof(s->buf));
        if (got < 0 || (uint32_t)got > (uint32_t)sizeof(s->buf)) {
            s->failed = 1;
            return -1;
        }
        if (got == 0) {
            s->eof = 1;
            return -1;
        }
        s->pos = 0u;
        s->len = (uint32_t)got;
    }
    return (int)s->buf[s->pos++];
}

/* Returns 1 for a line (LF/CRLF/CR, possibly empty), 0 at EOF, -1 on error. */
static int next_line(LutStream *s, char *line, uint32_t cap)
{
    uint32_t n = 0u;
    int ch;
    while ((ch = stream_byte(s)) >= 0) {
        if (ch == '\r' || ch == '\n')
            break;
        if (n + 1u >= cap)
            return -1;
        line[n++] = (char)ch;
    }
    if (s->failed)
        return -1;
    line[n] = '\0';
    if (n == 0u && ch < 0)
        return 0;
    if (n >= 3u && (uint8_t)line[0] == 0xefu && (uint8_t)line[1] == 0xbbu &&
        (uint8_t)line[2] == 0xbfu) {
        memmove(line, line + 3, n - 2u);
    }
    return 1;
}

static int ascii_ieq(const char *a, const char *b)
{
    while (*a && *b) {
        char ca = *a++;
        char cb = *b++;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + 32);
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + 32);
        if (ca != cb) return 0;
    }
    return *a == '\0' && *b == '\0';
}

/* Strict non-negative decimal in [0,1] as num/den.  No exponent/NaN/Inf. */
static int parse_decimal(const char *tok, uint64_t *out_num, uint64_t *out_den)
{
    if (!tok || !*tok || !out_num || !out_den)
        return -1;
    const char *p = tok;
    int neg = 0;
    if (*p == '+' || *p == '-') {
        neg = (*p == '-');
        p++;
    }
    uint64_t ip = 0u;
    uint32_t ip_digits = 0u;
    while (*p >= '0' && *p <= '9') {
        ip = ip * 10u + (uint64_t)(*p - '0');
        if (++ip_digits > 3u || ip > 1u)
            return -1;
        p++;
    }
    uint64_t fp = 0u;
    uint64_t den = 1u;
    uint32_t fd = 0u;
    if (*p == '.') {
        p++;
        while (*p >= '0' && *p <= '9') {
            if (++fd > 9u)
                return -1;
            fp = fp * 10u + (uint64_t)(*p - '0');
            den *= 10u;
            p++;
        }
        if (fd == 0u)
            return -1;
    } else if (ip_digits == 0u) {
        return -1;
    }
    if (*p != '\0')
        return -1;
    uint64_t num = ip * den + fp;
    if (num > den)
        return -1;
    if (neg && num != 0u)
        return -1;
    *out_num = num;
    *out_den = den;
    return 0;
}

static int to_q16(uint64_t num, uint64_t den, uint16_t *out)
{
    uint64_t q = (num * UINT64_C(65535) + den / 2u) / den;
    if (q > UINT64_C(65535))
        q = UINT64_C(65535);
    *out = (uint16_t)q;
    return 0;
}

static int parse_small_int(const char *tok, uint32_t *out)
{
    if (!tok || !*tok || !out)
        return -1;
    uint32_t v = 0u;
    for (const char *p = tok; *p; p++) {
        if (*p < '0' || *p > '9')
            return -1;
        v = v * 10u + (uint32_t)(*p - '0');
        if (v > 1000u)
            return -1;
    }
    *out = v;
    return 0;
}

void fx_z63_lut3d_clear(void)
{
    uint32_t cur = atomic_load_explicit(&s_active, memory_order_acquire);
    if (cur != UINT32_C(0xffffffff)) {
        atomic_store_explicit(&s_active, UINT32_C(0xffffffff), memory_order_release);
        (void)atomic_fetch_add_explicit(&s_generation, 1u, memory_order_release);
    }
}

int fx_z63_lut3d_active(void)
{
    return atomic_load_explicit(&s_active, memory_order_acquire) <= 1u;
}

uint32_t fx_z63_lut3d_size(void)
{
    return fx_z63_lut3d_active() ?
        atomic_load_explicit(&s_size, memory_order_acquire) : 0u;
}

uint64_t fx_z63_lut3d_generation(void)
{
    return atomic_load_explicit(&s_generation, memory_order_acquire);
}

int fx_z63_lut3d_parse_stream(fx_z63_lut3d_read_fn read, void *ctx, uint32_t *out_size)
{
    if (!read)
        return FX_Z63_LUT3D_ERR_FORMAT;
    LutStream s;
    memset(&s, 0, sizeof(s));
    s.read = read;
    s.ctx = ctx;
    /* shortcut: single menu writer; add serialization before concurrent callers. */
    uint32_t cur = atomic_load_explicit(&s_active, memory_order_acquire);
    uint32_t target = cur == 0u ? 1u : 0u;
    uint16_t *table = s_table[target];
    memset(table, 0, sizeof(s_table[0]));
    char line[LUT_LINE_MAX + 1u];
    uint32_t size = 0u;
    uint32_t total = 0u;
    uint32_t entries = 0u;
    int seen_size = 0, seen_dmin = 0, seen_dmax = 0, seen_range = 0, started = 0;
    int rc;
    while ((rc = next_line(&s, line, (uint32_t)sizeof(line))) > 0) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '\0' || *p == '#')
            continue;
        char *tok[5] = {0};
        uint32_t nt = 0u;
        while (*p && nt < 5u) {
            tok[nt++] = p;
            while (*p && *p != ' ' && *p != '\t') p++;
            if (*p) *p++ = '\0';
            while (*p == ' ' || *p == '\t') p++;
        }
        if (*p != '\0')
            goto bad;
        if (ascii_ieq(tok[0], "TITLE"))
            continue;
        if (ascii_ieq(tok[0], "LUT_3D_SIZE")) {
            if (started || seen_size || nt != 2u || parse_small_int(tok[1], &size) != 0 ||
                (size != 17u && size != 33u))
                goto bad;
            total = size * size * size;
            seen_size = 1;
            continue;
        }
        if (ascii_ieq(tok[0], "DOMAIN_MIN") || ascii_ieq(tok[0], "DOMAIN_MAX")) {
            int is_max = ascii_ieq(tok[0], "DOMAIN_MAX");
            int *seen = is_max ? &seen_dmax : &seen_dmin;
            if (started || *seen || nt != 4u)
                goto bad;
            for (uint32_t i = 1u; i < 4u; i++) {
                uint64_t num, den;
                if (parse_decimal(tok[i], &num, &den) != 0 || num != (is_max ? den : 0u))
                    goto bad;
            }
            *seen = 1;
            continue;
        }
        if (ascii_ieq(tok[0], "LUT_3D_INPUT_RANGE")) {
            uint64_t lo_n, lo_d, hi_n, hi_d;
            if (started || seen_range || seen_dmin || seen_dmax || nt != 3u ||
                parse_decimal(tok[1], &lo_n, &lo_d) != 0 ||
                parse_decimal(tok[2], &hi_n, &hi_d) != 0 ||
                lo_n != 0u || hi_n != hi_d)
                goto bad;
            seen_range = 1;
            continue;
        }
        if (!seen_size || nt != 3u)
            goto bad;
        started = 1;
        if (entries >= total)
            goto bad;
        for (uint32_t ch = 0u; ch < 3u; ch++) {
            uint64_t num, den;
            if (parse_decimal(tok[ch], &num, &den) != 0)
                goto bad;
            uint16_t q;
            (void)to_q16(num, den, &q);
            table[entries * 3u + ch] = q;
        }
        entries++;
    }
    if (rc < 0 || s.failed) {
        fx_z63_lut3d_clear();
        return FX_Z63_LUT3D_ERR_IO;
    }
    if (!seen_size || entries != total)
        goto bad;
    atomic_store_explicit(&s_size, size, memory_order_release);
    atomic_store_explicit(&s_active, target, memory_order_release);
    (void)atomic_fetch_add_explicit(&s_generation, 1u, memory_order_release);
    if (out_size) *out_size = size;
    return 0;
bad:
    fx_z63_lut3d_clear();
    return FX_Z63_LUT3D_ERR_FORMAT;
}

typedef struct {
    int32_t fd;
} CardLut;

static int card_read(void *ctx, uint8_t *dst, uint32_t cap)
{
    CardLut *c = (CardLut *)ctx;
    uint32_t actual = 0u;
    if (!c || fx_card_boot_read_native(0, c->fd, dst, cap, &actual) != 0u ||
        actual > cap)
        return -1;
    return (int)actual;
}

int fx_z63_lut3d_load_card(const char *path)
{
    size_t plen = sizeof(FX_Z63_LUT3D_PREFIX) - 1u;
    if (!path || !text_starts(path, FX_Z63_LUT3D_PREFIX, plen))
        return FX_Z63_LUT3D_ERR_FORMAT;
    size_t len = text_len(path);
    if (len >= FX_Z63_LUT3D_PATH_MAX)
        return FX_Z63_LUT3D_ERR_FORMAT;
    for (size_t i = plen; i < len; i++)
        if (path[i] == '\\' || path[i] == '/' || path[i] == ':')
            return FX_Z63_LUT3D_ERR_FORMAT;
    int32_t fd = fx_card_boot_open(0, path, FX_TEXT_READ);
    if (fd < 0) {
        fx_z63_lut3d_clear();
        return FX_Z63_LUT3D_ERR_IO;
    }
    CardLut c = {fd};
    uint32_t size = 0u;
    int rc = fx_z63_lut3d_parse_stream(card_read, &c, &size);
    if (fx_card_boot_close(0, fd) != 0u) {
        fx_z63_lut3d_clear();
        return FX_Z63_LUT3D_ERR_IO;
    }
    return rc;
}

static uint16_t lut_corner(const uint16_t *t, uint32_t n,
                           uint32_t r0, uint32_t g0, uint32_t b0,
                           uint32_t mask, uint32_t ch)
{
    uint32_t r = r0 + (mask & 1u);
    uint32_t g = g0 + ((mask >> 1) & 1u);
    uint32_t b = b0 + ((mask >> 2) & 1u);
    if (r >= n) r = n - 1u;
    if (g >= n) g = n - 1u;
    if (b >= n) b = n - 1u;
    return t[((b * n + g) * n + r) * 3u + ch];
}

int fx_z63_lut3d_sample_q16(uint16_t r, uint16_t g, uint16_t b, uint16_t out[3])
{
    if (!out)
        return 0;
    uint32_t active = atomic_load_explicit(&s_active, memory_order_acquire);
    if (active > 1u)
        return 0;
    uint32_t n = atomic_load_explicit(&s_size, memory_order_acquire);
    if (n != 17u && n != 33u)
        return 0;
    const uint16_t *t = s_table[active];
    uint32_t maxv = n - 1u;
    uint32_t sr = (uint32_t)r * maxv;
    uint32_t sg = (uint32_t)g * maxv;
    uint32_t sb = (uint32_t)b * maxv;
    uint32_t r0 = sr / 65535u, fr = sr % 65535u;
    uint32_t g0 = sg / 65535u, fg = sg % 65535u;
    uint32_t b0 = sb / 65535u, fb = sb % 65535u;
    uint32_t w[3] = {fr, fg, fb};
    uint32_t ax[3] = {0u, 1u, 2u};
    for (uint32_t i = 0u; i < 2u; i++) {
        for (uint32_t j = i + 1u; j < 3u; j++) {
            if (w[j] > w[i]) {
                uint32_t tw = w[i]; w[i] = w[j]; w[j] = tw;
                uint32_t ta = ax[i]; ax[i] = ax[j]; ax[j] = ta;
            }
        }
    }
    uint64_t nw[3];
    for (uint32_t i = 0u; i < 3u; i++)
        nw[i] = ((uint64_t)w[i] * 65536u + 32767u) / 65535u;
    uint32_t m0 = 1u << ax[0];
    uint32_t m1 = m0 | (1u << ax[1]);
    for (uint32_t ch = 0u; ch < 3u; ch++) {
        int64_t c0 = lut_corner(t, n, r0, g0, b0, 0u, ch);
        int64_t c1 = lut_corner(t, n, r0, g0, b0, m0, ch);
        int64_t c2 = lut_corner(t, n, r0, g0, b0, m1, ch);
        int64_t c3 = lut_corner(t, n, r0, g0, b0, 7u, ch);
        int64_t v = c0 << 16;
        v += (c1 - c0) * (int64_t)nw[0];
        v += (c2 - c1) * (int64_t)nw[1];
        v += (c3 - c2) * (int64_t)nw[2];
        v = (v + 32768) >> 16;
        if (v < 0) v = 0;
        if (v > 65535) v = 65535;
        out[ch] = (uint16_t)v;
    }
    return 1;
}

static uint32_t lut_strength_q15(uint32_t strength)
{
    if (strength > 100u)
        strength = 100u;
    return (strength * 32768u + 50u) / 100u;
}

int fx_z63_lut3d_sample_mix_q16(uint16_t r, uint16_t g, uint16_t b,
                                uint32_t strength, uint16_t out[3])
{
    if (!out)
        return 0;
    uint16_t raw[3];
    if (!fx_z63_lut3d_sample_q16(r, g, b, raw))
        return 0;
    uint32_t w = lut_strength_q15(strength);
    uint32_t inv = 32768u - w;
    uint16_t src[3] = {r, g, b};
    for (uint32_t i = 0u; i < 3u; i++) {
        uint32_t v = (uint32_t)(((uint64_t)raw[i] * w +
                                 (uint64_t)src[i] * inv + 16384u) >> 15);
        out[i] = (uint16_t)(v > 65535u ? 65535u : v);
    }
    return 1;
}

int fx_z63_lut3d_resample_curve229_q15(uint32_t strength, uint16_t out[229])
{
    if (!out || !fx_z63_lut3d_active())
        return 0;
    uint32_t w = lut_strength_q15(strength);
    uint32_t inv = 32768u - w;
    for (uint32_t i = 0u; i < 229u; i++) {
        uint32_t u = (i * 65535u + 114u) / 228u;
        uint16_t rgb[3];
        if (!fx_z63_lut3d_sample_q16((uint16_t)u, (uint16_t)u,
                                     (uint16_t)u, rgb))
            return 0;
        uint32_t avg = ((uint32_t)rgb[0] + (uint32_t)rgb[1] +
                        (uint32_t)rgb[2] + 1u) / 3u;
        uint64_t q = ((uint64_t)avg * 32767u + 32767u) / 65535u;
        if (q > 32767u) q = 32767u;
        uint32_t ident = (i * 32767u + 114u) / 228u;
        uint32_t mixed = (uint32_t)(((uint64_t)q * w +
                                     (uint64_t)ident * inv + 16384u) >> 15);
        out[i] = (uint16_t)(mixed > 32767u ? 32767u : mixed);
    }
    return 1;
}
