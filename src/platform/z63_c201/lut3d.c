#include "lut3d.h"
#include "boot_timing.h"
#include "../../card_boot_native.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

#define LUT_MAX_SIZE 33u
#define LUT_MAX_ENTRIES (LUT_MAX_SIZE * LUT_MAX_SIZE * LUT_MAX_SIZE)
#define LUT_LINE_MAX 255u
/* A 1 MB RED cube needed ~2000 card reads at 512 B; 8 KB cuts that ~16x while
 * staying inside a native task stack (LutStream lives on the caller's stack). */
#define LUT_READ_BUF 8192u
/* 0 = inactive (BSS zero-safe across hot resume), 1 = slot 0, 2 = slot 1. */
#define LUT_ACTIVE_NONE 0u
#define LUT_RETIRE_SPINS 100000u
#define LUT_LOCK_SPINS 1000u

/* On-demand LUT buffers: zero bytes held when inactive; 17^3 uses ~29 KB,
 * 33^3 uses ~211 KB. Only allocated via fx_card_boot_allocate once
 * LUT_3D_SIZE is validated, and released when cleared or swapped out. */
static uint16_t *s_table[2];
static uint32_t s_table_bytes[2];
static uint32_t s_table_grid[2]; /* grid of each table, read under its reader count */
static _Atomic uint32_t s_active;
static _Atomic uint32_t s_size;
static _Atomic uint32_t s_readers[2];
static _Atomic uint32_t s_retire[2];
static _Atomic uint32_t s_writer_lock;
static _Atomic uint64_t s_generation;
/* Every load and every clear takes a number; a load publishes only while its
 * number is still the newest, so the last request always wins. */
static _Atomic uint32_t s_request;

/* Held for a table swap only, never across card reads. The wait lets a
 * lower-priority holder run. */
static void writer_lock(void)
{
    uint32_t expected = 0u, spins = 0u;
    while (!atomic_compare_exchange_weak_explicit(
        &s_writer_lock, &expected, 1u, memory_order_acquire, memory_order_relaxed)) {
        expected = 0u;
        if (++spins >= LUT_LOCK_SPINS) {
            spins = 0u;
            (void)fx_card_boot_wait_ms(0, 1u);
        }
    }
}

static void writer_unlock(void)
{
    atomic_store_explicit(&s_writer_lock, 0u, memory_order_release);
}

static void retire_slot_locked(uint32_t slot, int wait_for_readers)
{
    if (slot > 1u || !s_table[slot])
        return;
    if (atomic_load_explicit(&s_active, memory_order_acquire) == slot + 1u)
        return;
    atomic_store_explicit(&s_retire[slot], 1u, memory_order_release);
    atomic_thread_fence(memory_order_seq_cst);
    uint32_t spins = wait_for_readers ? LUT_RETIRE_SPINS : 0u;
    while (atomic_load_explicit(&s_readers[slot], memory_order_acquire) != 0u) {
        if (!spins--)
            return;
    }
    if (!atomic_exchange_explicit(&s_retire[slot], 0u, memory_order_acq_rel))
        return;
    uint16_t *p = s_table[slot];
    s_table[slot] = 0;
    s_table_bytes[slot] = 0u;
    if (p)
        fx_card_boot_release(0, p);
}

static uint32_t lut_bytes_for_grid(uint32_t grid)
{
    return grid * grid * grid * 3u * (uint32_t)sizeof(uint16_t);
}

typedef struct {
    fx_z63_lut3d_read_fn read;
    void *ctx;
    uint8_t buf[LUT_READ_BUF];
    uint32_t pos;
    uint32_t len;
    uint32_t total;
    int eof;
    int failed;
    int limited;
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
        if ((uint64_t)s->total + (uint32_t)got > FX_Z63_LUT3D_FILE_MAX) {
            s->failed = 1;
            s->limited = 1;
            return -1;
        }
        s->total += (uint32_t)got;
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

static int word_is(const char *line, const char *word)
{
    while (*line == ' ' || *line == '\t') line++;
    while (*word) {
        char ca = *line++;
        char cb = *word++;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + 32);
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + 32);
        if (ca != cb) return 0;
    }
    return *line == '\0' || *line == ' ' || *line == '\t';
}

/* Strict non-negative decimal in [0,1] as num/den.
 * Allows tiny negative exponents (e.g. 1.5259e-05 in RED cubes); rejects NaN/Inf/overflow. */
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
        if (++ip_digits > 3u || ip > 999u)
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
    int32_t exp = 0;
    if (*p == 'e' || *p == 'E') {
        p++;
        int eneg = 0;
        if (*p == '-') {
            eneg = 1;
            p++;
        } else if (*p == '+') {
            p++;
        }
        uint32_t ed = 0u;
        uint32_t eval = 0u;
        while (*p >= '0' && *p <= '9') {
            if (++ed > 2u)
                return -1;
            eval = eval * 10u + (uint32_t)(*p - '0');
            p++;
        }
        if (ed == 0u || (!eneg && eval != 0u) || eval > 12u)
            return -1;
        exp = eneg ? -(int32_t)eval : (int32_t)eval;
    }
    if (*p != '\0')
        return -1;
    uint64_t num = ip * den + fp;
    if (exp == 0) {
        if (num > den)
            return -1;
    } else {
        /* Safe negative exponent scaling without overflow: shift denominator or divide numerator. */
        uint32_t rem = (uint32_t)(-exp);
        while (rem > 0u) {
            if (den <= UINT64_C(1000000000000)) {
                den *= 10u;
            } else {
                num = (num + 5u) / 10u;
            }
            rem--;
        }
        if (num > den)
            return -1;
    }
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

static void clear_locked(void)
{
    uint32_t cur = atomic_load_explicit(&s_active, memory_order_acquire);
    if (cur != LUT_ACTIVE_NONE) {
        atomic_store_explicit(&s_active, LUT_ACTIVE_NONE, memory_order_release);
        atomic_store_explicit(&s_size, 0u, memory_order_release);
        (void)atomic_fetch_add_explicit(&s_generation, 1u, memory_order_release);
    }
    retire_slot_locked(0u, 1);
    retire_slot_locked(1u, 1);
}

void fx_z63_lut3d_clear(void)
{
    (void)atomic_fetch_add_explicit(&s_request, 1u, memory_order_acq_rel);
    writer_lock();
    clear_locked();
    writer_unlock();
}

int fx_z63_lut3d_active(void)
{
    uint32_t a = atomic_load_explicit(&s_active, memory_order_acquire);
    return a == 1u || a == 2u;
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

/* 0 once the table is live, or when a newer request has replaced this one. */
static int publish(uint16_t *table, uint32_t bytes, uint32_t grid, uint32_t request)
{
    int rc = 0;
    writer_lock();
    if (atomic_load_explicit(&s_request, memory_order_acquire) == request) {
        const uint32_t cur = atomic_load_explicit(&s_active, memory_order_acquire);
        const uint32_t target = cur == 1u ? 1u : 0u;
        retire_slot_locked(target, 1);
        if (s_table[target]) {
            rc = FX_Z63_LUT3D_ERR_LIMIT; /* a reader still holds the older table */
        } else {
            /* Publish the new slot before retiring the active one, so live
             * readers always see either the old valid buffer or the new one. */
            s_table[target] = table;
            s_table_bytes[target] = bytes;
            s_table_grid[target] = grid;
            table = 0;
            atomic_store_explicit(&s_retire[target], 0u, memory_order_release);
            atomic_store_explicit(&s_size, grid, memory_order_release);
            atomic_store_explicit(&s_active, target + 1u, memory_order_release);
            (void)atomic_fetch_add_explicit(&s_generation, 1u, memory_order_release);
            if (cur == 1u || cur == 2u)
                retire_slot_locked(cur - 1u, 1);
        }
    }
    writer_unlock();
    if (table) fx_card_boot_release(0, table);
    return rc;
}

/* A failed load leaves no LUT behind. Its error is of no interest once a newer
 * request has taken over: the caller would answer it by clearing that one. */
static int load_failed(uint16_t *table, uint32_t request, int err)
{
    if (table) fx_card_boot_release(0, table);
    writer_lock();
    if (atomic_load_explicit(&s_request, memory_order_acquire) == request)
        clear_locked();
    else
        err = 0;
    writer_unlock();
    return err;
}

int fx_z63_lut3d_parse_stream(fx_z63_lut3d_read_fn read, void *ctx, uint32_t *out_size)
{
    if (!read)
        return FX_Z63_LUT3D_ERR_FORMAT;
    LutStream s;
    memset(&s, 0, sizeof(s));
    s.read = read;
    s.ctx = ctx;

    const uint32_t request = atomic_fetch_add_explicit(&s_request, 1u, memory_order_acq_rel) + 1u;
    uint16_t *table = 0;
    uint32_t table_bytes = 0u;

    char line[LUT_LINE_MAX + 1u];
    uint32_t size = 0u;
    uint32_t target_grid = 0u;
    uint32_t total = 0u;
    uint32_t entries = 0u;
    int seen_size = 0, seen_dmin = 0, seen_dmax = 0, seen_range = 0, seen_title = 0, started = 0;
    int err = FX_Z63_LUT3D_ERR_FORMAT;
    int rc;
    while ((rc = next_line(&s, line, (uint32_t)sizeof(line))) > 0) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '\0' || *p == '#')
            continue;
        if (word_is(p, "TITLE")) {
            if (started || seen_title || p[5] == '\0' ||
                (p[5] != ' ' && p[5] != '\t'))
                goto bad;
            seen_title = 1;
            continue;
        }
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
        if (ascii_ieq(tok[0], "LUT_3D_SIZE")) {
            if (started || seen_size || nt != 2u || parse_small_int(tok[1], &size) != 0)
                goto bad;
            if (size != 17u && size != 33u && size != 65u) {
                err = FX_Z63_LUT3D_ERR_RANGE;
                goto bad;
            }
            total = size * size * size;
            target_grid = size == 17u ? 17u : 33u;
            table_bytes = lut_bytes_for_grid(target_grid);
            table = (uint16_t *)fx_card_boot_allocate(0, table_bytes);
            if (!table) {
                err = FX_Z63_LUT3D_ERR_LIMIT;
                goto bad;
            }
            memset(table, 0, table_bytes);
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
                if (parse_decimal(tok[i], &num, &den) != 0 || num != (is_max ? den : 0u)) {
                    err = FX_Z63_LUT3D_ERR_RANGE;
                    goto bad;
                }
            }
            *seen = 1;
            continue;
        }
        if (ascii_ieq(tok[0], "LUT_3D_INPUT_RANGE")) {
            uint64_t lo_n, lo_d, hi_n, hi_d;
            if (started || seen_range || seen_dmin || seen_dmax || nt != 3u ||
                parse_decimal(tok[1], &lo_n, &lo_d) != 0 ||
                parse_decimal(tok[2], &hi_n, &hi_d) != 0 ||
                lo_n != 0u || hi_n != hi_d) {
                err = FX_Z63_LUT3D_ERR_RANGE;
                goto bad;
            }
            seen_range = 1;
            continue;
        }
        if (!seen_size || nt != 3u || !table)
            goto bad;
        started = 1;
        if (entries >= total)
            goto bad;
        uint16_t rgb[3];
        for (uint32_t ch = 0u; ch < 3u; ch++) {
            uint64_t num, den;
            if (parse_decimal(tok[ch], &num, &den) != 0) {
                err = FX_Z63_LUT3D_ERR_RANGE;
                goto bad;
            }
            (void)to_q16(num, den, &rgb[ch]);
        }
        /* For 65^3 cubes, keep every even sample to downsample directly to 33^3 in place. */
        uint32_t red = entries % size;
        uint32_t green = (entries / size) % size;
        uint32_t blue = entries / (size * size);
        if (size != 65u || ((red | green | blue) & 1u) == 0u) {
            uint32_t index = size == 65u
                ? (((blue >> 1) * 33u + (green >> 1)) * 33u + (red >> 1))
                : entries;
            table[index * 3u + 0u] = rgb[0];
            table[index * 3u + 1u] = rgb[1];
            table[index * 3u + 2u] = rgb[2];
        }
        entries++;
    }
    if (rc < 0 || s.failed)
        return load_failed(table, request, s.limited ? FX_Z63_LUT3D_ERR_LIMIT : FX_Z63_LUT3D_ERR_IO);
    if (!seen_size || entries != total || !table)
        goto bad;
    rc = publish(table, table_bytes, target_grid, request);
    if (rc == 0 && out_size) *out_size = target_grid;
    return rc;
bad:
    return load_failed(table, request, err);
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
    static const char *const prefixes[] = {
        FX_Z63_LUT3D_NLOG_PREFIX,
        FX_Z63_LUT3D_SLOG3_PREFIX,
        FX_Z63_LUT3D_LOG3G10_PREFIX,
    };
    if (!path)
        return FX_Z63_LUT3D_ERR_FORMAT;
    size_t plen = 0u;
    for (size_t k = 0u; k < sizeof(prefixes) / sizeof(prefixes[0]); k++) {
        size_t candidate = text_len(prefixes[k]);
        if (text_starts(path, prefixes[k], candidate)) {
            plen = candidate;
            break;
        }
    }
    if (plen == 0u)
        return FX_Z63_LUT3D_ERR_FORMAT;
    size_t len = text_len(path);
    if (len <= plen || len >= FX_Z63_LUT3D_PATH_MAX)
        return FX_Z63_LUT3D_ERR_FORMAT;
    if (path[plen] == '.' && (path[plen + 1u] == '\0' || path[plen + 1u] == '.'))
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
#if FX_Z63_DEV_DIAG
    fx_z63_timing_begin();
#endif
    int rc = fx_z63_lut3d_parse_stream(card_read, &c, &size);
#if FX_Z63_DEV_DIAG
    fx_z63_timing_end(FX_T_LUT_CUBE);
#endif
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
    uint32_t active = 0u;
    uint32_t slot = 0u;
    uint32_t n = 0u;
    const uint16_t *t = 0;
    for (uint32_t tries = 0u; tries < 2u; ++tries) {
        active = atomic_load_explicit(&s_active, memory_order_acquire);
        if (active != 1u && active != 2u)
            return 0;
        slot = active - 1u;
        (void)atomic_fetch_add_explicit(&s_readers[slot], 1u, memory_order_acq_rel);
        atomic_thread_fence(memory_order_seq_cst);
        if (atomic_load_explicit(&s_active, memory_order_acquire) == active &&
            !atomic_load_explicit(&s_retire[slot], memory_order_acquire)) {
            n = s_table_grid[slot];
            t = s_table[slot];
            if ((n == 17u || n == 33u) && t)
                break;
        }
        (void)atomic_fetch_sub_explicit(&s_readers[slot], 1u, memory_order_acq_rel);
        t = 0;
    }
    if (!t)
        return 0;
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
    (void)atomic_fetch_sub_explicit(&s_readers[slot], 1u, memory_order_acq_rel);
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

/* The camera's 229-point Log table is indexed by scene light on a non-uniform
 * grid, not by the Log code. A LUT made for that Log therefore has to be looked
 * up with the code the camera would have written: out[i] = LUT(base[i]). */
int fx_z63_lut3d_resample_curve229_q15(uint32_t strength,
                                       const uint16_t base[229],
                                       uint16_t out[229])
{
    if (!base || !out || !fx_z63_lut3d_active())
        return 0;
    uint32_t w = lut_strength_q15(strength);
    uint32_t inv = 32768u - w;
    for (uint32_t i = 0u; i < 229u; i++) {
        uint32_t code = base[i] > 32767u ? 32767u : base[i];
        uint16_t u = (uint16_t)((code * 65535u + 16383u) / 32767u);
        uint16_t rgb[3];
        if (!fx_z63_lut3d_sample_q16(u, u, u, rgb))
            return 0;
        uint32_t avg = ((uint32_t)rgb[0] + (uint32_t)rgb[1] +
                        (uint32_t)rgb[2] + 1u) / 3u;
        uint64_t q = ((uint64_t)avg * 32767u + 32767u) / 65535u;
        if (q > 32767u) q = 32767u;
        uint32_t mixed = (uint32_t)(((uint64_t)q * w +
                                     (uint64_t)code * inv + 16384u) >> 15);
        out[i] = (uint16_t)(mixed > 32767u ? 32767u : mixed);
    }
    return 1;
}
