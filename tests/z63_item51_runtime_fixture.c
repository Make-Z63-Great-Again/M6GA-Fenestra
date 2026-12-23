#define _CRT_SECURE_NO_WARNINGS
#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/item51_runtime.h"
#include "../src/platform/z63_c201/nlog_nr_runtime.h"
#include "../src/platform/z63_c201/view_assist_runtime.h"
#include "../src/platform/z63_c201/log_interlock.h"
#include "../src/platform/z63_c201/save_diag.h"
#include "h265_log3g10.h"
#include "z63_a64_emit.h"
#include "fenestra.h"
#include "fenestra_text.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Host allocator stubs for lut3d dynamic table backing. */
static uint32_t g_lut_alloc_live;
static uint32_t g_lut_alloc_calls;
static uint32_t g_lut_free_calls;
static uint32_t g_lut_alloc_fail;

void *fx_card_boot_allocate(void *unused, uint32_t bytes)
{
    (void)unused;
    if (g_lut_alloc_fail)
        return NULL;
    void *p = calloc(1u, bytes ? bytes : 1u);
    if (p) {
        ++g_lut_alloc_live;
        ++g_lut_alloc_calls;
    }
    return p;
}

FxResult fx_card_boot_wait_ms(void *unused, uint32_t ms) { (void)unused; (void)ms; return FX_OK; }

void fx_card_boot_release(void *unused, void *memory)
{
    (void)unused;
    if (memory) {
        if (g_lut_alloc_live)
            --g_lut_alloc_live;
        ++g_lut_free_calls;
        free(memory);
    }
}

extern const uint16_t fx_z63_slog3_curve[229];
extern const uint16_t fx_z63_log3g10_curve[229];

static FxZ63PortState host_port;
static FxZ63RecordSession host_record;
uint32_t fx_test_z63_movie_state;
uint8_t fx_test_z63_va_index;
uint32_t fx_test_z63_va_variant;
uint8_t fx_test_z63_va_cache_byte;
static uint32_t settings[2];
static uint32_t color_file_type = FX_Z63_LOG_FILE_H265_10;
static uint32_t color_tone_h265 = FX_Z63_LOG_TONE_NLOG;
static uint32_t color_tone_prores = FX_Z63_LOG_TONE_NLOG;
static uint32_t color_tone_write_fail;
static uint32_t color_tone_read_fail;
static uint32_t color_tone_readback_bad;
static uint32_t color_tone_reads;

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
FxZ63RecordSession *fx_z63_record_session_state(void) { return &host_record; }

uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value)
{
    if (!value) return 0u;
    if (key == FX_Z63_TONE_KEY_NLOG_NR_LEVEL) { *value = settings[0]; return 1u; }
    if (key == FX_Z63_VIEW_ASSIST_KEY) { *value = settings[1]; return 1u; }
    if (key == 0x06000f06u) {
        *value = 3u;
        return 1u;
    }
    return 0u;
}

uint32_t fx_z63_video_native_set(uint32_t key, uint32_t value)
{
    if (key == FX_Z63_TONE_KEY_NLOG_NR_LEVEL) { settings[0] = value; return 1u; }
    if (key == FX_Z63_VIEW_ASSIST_KEY) { settings[1] = value; return 1u; }
    return 0u;
}

uint32_t fx_z63_color_read_setting(uint32_t key, uint32_t *value)
{
    if (!value)
        return 0u;
    if (key == FX_Z63_LOG_FILE_TYPE_KEY) {
        *value = color_file_type;
        return 1u;
    }
    if (key == FX_Z63_LOG_TONE_KEY_H265) {
        if (color_tone_read_fail) return 0u;
        if (color_tone_readback_bad && ++color_tone_reads >= 2u) {
            *value = color_tone_h265 + 1u;
            return 1u;
        }
        *value = color_tone_h265;
        return 1u;
    }
    if (key == FX_Z63_LOG_TONE_KEY_PRORES) {
        if (color_tone_read_fail) return 0u;
        if (color_tone_readback_bad && ++color_tone_reads >= 2u) {
            *value = color_tone_prores + 1u;
            return 1u;
        }
        *value = color_tone_prores;
        return 1u;
    }
    return 0u;
}

uint32_t fx_z63_color_write_setting(uint32_t key, uint32_t value)
{
    if (key == FX_Z63_LOG_TONE_KEY_H265) {
        if (color_tone_write_fail) return 0u;
        color_tone_h265 = value;
        return 1u;
    }
    if (key == FX_Z63_LOG_TONE_KEY_PRORES) {
        if (color_tone_write_fail) return 0u;
        color_tone_prores = value;
        return 1u;
    }
    return 0u;
}

uint32_t fx_z63_nlog_nr_stock_r115(uint32_t key)
{
    return (key == FX_Z63_NLOG_NR_TONE_H265 ||
            key == FX_Z63_NLOG_NR_TONE_PRORES) ? 2u : 1u;
}

uint32_t fx_z63_nlog_nr_stock_level(uint32_t key)
{
    (void)key;
    return settings[0];
}

static FxZ63NlogNrPlan nlog_plan(uint32_t active, uint32_t level)
{
    FxZ63NlogNrPlan plan;
    memset(&plan, 0, sizeof(plan));
    plan.active = active;
    plan.r115_stock_result = 2u;
    plan.r115_key0 = FX_Z63_NLOG_NR_TONE_H265;
    plan.r115_key1 = FX_Z63_NLOG_NR_TONE_PRORES;
    plan.frame_tone = 2u;
    plan.file_type_key = 0x06000f06u;
    plan.file_type0 = 3u;
    plan.file_type1 = 4u;
    plan.level_key = FX_Z63_TONE_KEY_NLOG_NR_LEVEL;
    plan.level_count = FX_Z63_NLOG_NR_COUNT;
    plan.rollback_level = FX_Z63_NLOG_NR_LOW;
    plan.rollback_valid = active ? 1u : 0u;
    plan.mirror_allowed = active;
    plan.mirror_selected = active;
    plan.mirror_level = level;
    return plan;
}

static char *g_card_buf;
static uint32_t g_card_len;
static uint32_t g_card_pos;
static uint32_t g_dir_step;
static uint32_t g_dir_mode;
static uint32_t g_dir_open_fail;
static uint8_t g_cfg_buf[256];
static uint32_t g_cfg_len;
static uint32_t g_cfg_pos;
static uint32_t g_cfg_present;
static uint32_t g_cfg_writes;
static uint32_t g_cfg_open_flags;
static char g_lut_open_path[FX_Z63_LUT3D_PATH_MAX] =
    "A:\\FENESTRA\\LUTS\\film.cube";

static int lut_path_in_log_dir(const char *path)
{
    return path &&
        (strncmp(path, FX_Z63_LUT3D_NLOG_PREFIX,
                 sizeof(FX_Z63_LUT3D_NLOG_PREFIX) - 1u) == 0 ||
         strncmp(path, FX_Z63_LUT3D_SLOG3_PREFIX,
                 sizeof(FX_Z63_LUT3D_SLOG3_PREFIX) - 1u) == 0 ||
         strncmp(path, FX_Z63_LUT3D_LOG3G10_PREFIX,
                 sizeof(FX_Z63_LUT3D_LOG3G10_PREFIX) - 1u) == 0);
}

int32_t fx_card_boot_open(void *ctx, const char *path, uint32_t mode)
{
    (void)ctx;
    if (mode == FX_TEXT_READ && path && g_cfg_present &&
        strcmp(path, FX_Z63_LUT3D_CFG_PATH) == 0) {
        g_cfg_pos = 0u;
        return 9;
    }
    const char *expected_name = strrchr(g_lut_open_path, '\\');
    const char *actual_name = path ? strrchr(path, '\\') : NULL;
    if (mode != FX_TEXT_READ || !g_card_buf || !lut_path_in_log_dir(path) ||
        !expected_name ||
        !actual_name || strcmp(actual_name, expected_name) != 0)
        return -1;
    g_card_pos = 0u;
    return 7;
}

uint32_t fx_card_boot_read_native(void *ctx, int32_t fd, void *buf,
                                  uint32_t len, uint32_t *actual)
{
    (void)ctx;
    if (fd == 9) {
        if (!buf || !actual)
            return 1u;
        uint32_t avail = g_cfg_pos < g_cfg_len ? g_cfg_len - g_cfg_pos : 0u;
        uint32_t take = len < avail ? len : avail;
        if (take) memcpy(buf, g_cfg_buf + g_cfg_pos, take);
        g_cfg_pos += take;
        *actual = take;
        return 0u;
    }
    if (fd != 7 || !g_card_buf || !buf || !actual)
        return 1u;
    uint32_t avail = g_card_len - g_card_pos;
    uint32_t take = len < avail ? len : avail;
    if (take) memcpy(buf, g_card_buf + g_card_pos, take);
    g_card_pos += take;
    *actual = take;
    return 0u;
}

uint32_t fx_card_boot_close(void *ctx, int32_t fd)
{
    (void)ctx;
    return (fd == 7 || fd == 9) ? 0u : 1u;
}

int fx_card_port_card_mounted(void) { return 1; }

int32_t fx_z63_journal_native_open(const char *path, uint32_t flags,
                                   uint32_t attributes)
{
    if (!path || (flags != 0x101u && flags != 0x301u) || attributes != FX_Z63_WRITE_ATTR ||
        strcmp(path, FX_Z63_LUT3D_CFG_PATH) != 0)
        return -1;
    g_cfg_open_flags = flags;
    g_cfg_len = 0u;
    g_cfg_pos = 0u;
    return 9;
}

uint32_t fx_z63_journal_native_write(int32_t fd, const void *data,
                                     uint32_t bytes, uint32_t *done, void *arg)
{
    (void)arg;
    if (fd != 9 || !data || bytes > sizeof(g_cfg_buf))
        return 1u;
    memcpy(g_cfg_buf, data, bytes);
    g_cfg_len = bytes;
    g_cfg_present = 1u;
    g_cfg_writes++;
    if (done) *done = bytes;
    return 0u;
}

uint32_t fx_z63_directory_open(const char *path, int32_t *fd)
{
    int valid_dir = path && (strcmp(path, FX_Z63_LUT3D_NLOG_DIR) == 0 ||
                            strcmp(path, FX_Z63_LUT3D_SLOG3_DIR) == 0 ||
                            strcmp(path, FX_Z63_LUT3D_LOG3G10_DIR) == 0);
    if (!fd || !valid_dir || g_dir_open_fail) {
        if (fd) *fd = -1;
        return UINT32_C(0x80000010);
    }
    g_dir_step = 0u;
    *fd = 3;
    return 0u;
}

static void dir_short(void *entry, const char *name, uint8_t attr)
{
    uint8_t *raw = (uint8_t *)entry;
    memset(raw, 0, 0x220u);
    size_t n = strlen(name);
    assert(n < 13u);
    memcpy(raw, name, n);
    raw[0x20e] = attr;
}

static void dir_short_overlong(void *entry, const char *name)
{
    uint8_t *raw = (uint8_t *)entry;
    memset(raw, 0, 0x220u);
    size_t n = strlen(name);
    assert(n == 13u);
    memcpy(raw, name, n);
    raw[0x20e] = 0x20u;
}

static void dir_long(void *entry, const char *name, uint8_t attr)
{
    uint8_t *raw = (uint8_t *)entry;
    memset(raw, 0, 0x220u);
    size_t n = strlen(name);
    assert(n < FX_Z63_LUT3D_NAME_MAX);
    for (size_t i = 0u; i < n; i++) {
        raw[14u + 2u * i] = (uint8_t)name[i];
        raw[15u + 2u * i] = 0u;
    }
    raw[0x20e] = attr;
}

uint32_t fx_z63_directory_next(int32_t fd, void *entry)
{
    if (fd != 3 || !entry)
        return UINT32_C(0x80000001);
    if (g_dir_mode == 1u) {
        switch (g_dir_step++) {
        case 0u: dir_short(entry, "ZETA.CUBE", 0x20u); return 0u;
        case 1u: dir_long(entry, "alpha.cube", 0x20u); return 0u;
        case 2u: dir_short(entry, "BETA.CUBE", 0x20u); return 0u;
        default: return UINT32_C(0x80000030);
        }
    }
    if (g_dir_mode == 2u) {
        switch (g_dir_step++) {
        case 0u: dir_long(entry, "warm_film.cube", 0x20u); return 0u;
        case 1u: dir_long(entry, "retro_nc_film.cube", 0x20u); return 0u;
        case 2u: dir_long(entry, "bw_contrast.cube", 0x20u); return 0u;
        case 3u: dir_long(entry, "hncs_natural.cube", 0x20u); return 0u;
        case 4u: dir_long(entry, "teal_orange.cube", 0x20u); return 0u;
        case 5u: dir_long(entry, "jp_teal_gray.cube", 0x20u); return 0u;
        default: return UINT32_C(0x80000030);
        }
    }
    if (g_dir_mode == 3u) {
        switch (g_dir_step++) {
        case 0u: dir_short(entry, "WARMFIL.CUB", 0x20u); return 0u;
        case 1u: dir_short(entry, "BAD.CUBX", 0x20u); return 0u;
        case 2u: dir_long(entry, "my_look.cub", 0x20u); return 0u;
        case 3u: dir_short(entry, "BWCTRST.CUB", 0x20u); return 0u;
        case 4u: dir_short(entry, "JPTEAL.CUB", 0x20u); return 0u;
        case 5u: dir_short(entry, "HNCSNAT.CUB", 0x20u); return 0u;
        case 6u: dir_short(entry, "RETROFLM.CUB", 0x20u); return 0u;
        case 7u: dir_short(entry, "TEALORG.CUB", 0x20u); return 0u;
        default: return UINT32_C(0x80000030);
        }
    }
    if (g_dir_mode == 4u) {
        static const char *const names[9] = {
            "s8.cube", "s1.cube", "s7.cube", "s2.cube", "s9.cube",
            "s6.cube", "s3.cube", "s5.cube", "s4.cube",
        };
        if (g_dir_step >= 9u)
            return UINT32_C(0x80000030);
        dir_long(entry, names[g_dir_step++], 0x20u);
        return 0u;
    }
    if (g_dir_mode == 5u) {
        switch (g_dir_step++) {
        case 0u: dir_short_overlong(entry, "ABCDEFGHI.CUB"); return 0u;
        case 1u: dir_short(entry, "BADEXT.CUBX", 0x20u); return 0u;
        case 2u: dir_short(entry, ".CUB", 0x20u); return 0u;
        case 3u: dir_short(entry, "A.CUB", 0x20u); return 0u;
        case 4u: dir_short(entry, "ABCDEFGH.CUB", 0x20u); return 0u;
        case 5u: dir_short(entry, "B1.CUB", 0x20u); return 0u;
        case 6u: dir_short(entry, "B2.CUB", 0x20u); return 0u;
        case 7u: dir_short(entry, "B3.CUB", 0x20u); return 0u;
        case 8u: dir_short(entry, "B4.CUB", 0x20u); return 0u;
        case 9u: dir_short(entry, "B5.CUB", 0x20u); return 0u;
        case 10u: dir_short(entry, "B6.CUB", 0x20u); return 0u;
        case 11u: dir_short(entry, "Z9.CUB", 0x20u); return 0u;
        default: return UINT32_C(0x80000030);
        }
    }
    switch (g_dir_step++) {
    case 0u: dir_short(entry, "NOTES.TXT", 0x20u); return 0u;
    case 1u: dir_short(entry, "SUBDIR.CUBE", 0x10u); return 0u;
    case 2u: dir_long(entry, "my look.cube", 0x20u); return 0u;
    case 3u: dir_short(entry, "FILM.CUBE", 0x20u); return 0u;
    default: return UINT32_C(0x80000030);
    }
}

uint32_t fx_z63_directory_close(int32_t fd)
{
    return fd == 3 ? 0u : 1u;
}

typedef struct {
    const char *data;
    uint32_t len;
    uint32_t pos;
} MemRead;

static int mem_read(void *ctx, uint8_t *dst, uint32_t cap)
{
    MemRead *m = (MemRead *)ctx;
    uint32_t avail = m->len - m->pos;
    uint32_t take = cap < avail ? cap : avail;
    if (take) memcpy(dst, m->data + m->pos, take);
    m->pos += take;
    return (int)take;
}

static int parse_mem(const char *text, uint32_t len)
{
    MemRead m = {text, len, 0u};
    uint32_t size = 0u;
    return fx_z63_lut3d_parse_stream(mem_read, &m, &size);
}

/* The card read of one load, with another request arriving in the middle. */
typedef struct {
    MemRead text;
    int (*meanwhile)(void);
} InterruptedRead;

static int interrupted_read(void *ctx, uint8_t *dst, uint32_t cap)
{
    InterruptedRead *r = (InterruptedRead *)ctx;
    if (r->meanwhile) {
        int (*now)(void) = r->meanwhile;
        r->meanwhile = NULL;
        assert(now() == 0);
    }
    return mem_read(&r->text, dst, cap);
}

static char *cube17(const char *row, uint32_t *len)
{
    const uint32_t rows = 17u * 17u * 17u, bytes = (uint32_t)strlen(row);
    char *text = malloc(32u + (size_t)rows * bytes);
    assert(text);
    *len = (uint32_t)sprintf(text, "LUT_3D_SIZE 17\n");
    for (uint32_t i = 0u; i < rows; ++i, *len += bytes)
        memcpy(text + *len, row, bytes);
    return text;
}

static int meanwhile_clear(void) { fx_z63_lut3d_clear(); return 0; }
static int meanwhile_load(void)
{
    uint32_t len;
    char *text = cube17("1 1 1\n", &len);
    int rc = parse_mem(text, len);
    free(text);
    return rc;
}

/* The lock is not held while the card is read, and the last request wins. */
static void check_lut_requests(void)
{
    uint32_t len, size = 0u;
    uint16_t rgb[3];
    char *text = cube17("0 0 0\n", &len);
    const uint32_t live = g_lut_alloc_live;
    InterruptedRead r = {{text, len, 0u}, meanwhile_clear};
    assert(fx_z63_lut3d_parse_stream(interrupted_read, &r, &size) == 0);
    assert(!fx_z63_lut3d_active() && g_lut_alloc_live == live);
    r = (InterruptedRead){{text, len, 0u}, meanwhile_load};
    assert(fx_z63_lut3d_parse_stream(interrupted_read, &r, &size) == 0);
    assert(fx_z63_lut3d_sample_q16(0u, 0u, 0u, rgb) == 1 && rgb[0] == 65535u);
    assert(g_lut_alloc_live == live + 1u);
    r = (InterruptedRead){{text, 20u, 0u}, meanwhile_load};
    assert(fx_z63_lut3d_parse_stream(interrupted_read, &r, &size) == 0);
    assert(fx_z63_lut3d_active() && g_lut_alloc_live == live + 1u);
    r = (InterruptedRead){{text, 20u, 0u}, NULL};
    assert(fx_z63_lut3d_parse_stream(interrupted_read, &r, &size) == FX_Z63_LUT3D_ERR_FORMAT);
    assert(!fx_z63_lut3d_active() && g_lut_alloc_live == live);
    free(text);
}

typedef struct {
    FILE *fp;
} FileRead;

static int file_read(void *ctx, uint8_t *dst, uint32_t cap)
{
    FileRead *f = (FileRead *)ctx;
    size_t want = (size_t)cap;
    size_t got = fread(dst, 1u, want, f->fp);
    if (got < want && ferror(f->fp))
        return -1;
    return (int)got;
}

static int parse_file(const char *path, uint32_t *out_size)
{
    FILE *fp = fopen(path, "rb");
    if (!fp)
        return -1;
    FileRead f = {fp};
    int rc = fx_z63_lut3d_parse_stream(file_read, &f, out_size);
    if (fclose(fp) != 0 && rc == 0)
        rc = -1;
    return rc;
}

static char *append_text(char *p, const char *s)
{
    while (*s) *p++ = *s++;
    return p;
}

static char *append_u32(char *p, uint32_t v)
{
    char tmp[10];
    uint32_t n = 0u;
    if (v == 0u) {
        *p++ = '0';
        return p;
    }
    while (v) {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n) *p++ = tmp[--n];
    return p;
}

static char *append_q(char *p, uint32_t k, uint32_t max)
{
    uint64_t micro = ((uint64_t)k * UINT64_C(1000000) + (uint64_t)max / 2u) /
                     (uint64_t)max;
    uint32_t whole = (uint32_t)(micro / UINT64_C(1000000));
    uint32_t frac = (uint32_t)(micro % UINT64_C(1000000));
    *p++ = (char)('0' + whole);
    *p++ = '.';
    for (uint32_t d = 100000u; d > 0u; d /= 10u)
        *p++ = (char)('0' + ((frac / d) % 10u));
    return p;
}

static char *append_ratio(char *p, uint32_t num, uint32_t den)
{
    uint64_t micro = ((uint64_t)num * UINT64_C(1000000) + (uint64_t)den / 2u) /
                     (uint64_t)den;
    uint32_t whole = (uint32_t)(micro / UINT64_C(1000000));
    uint32_t frac = (uint32_t)(micro % UINT64_C(1000000));
    *p++ = (char)('0' + whole);
    *p++ = '.';
    for (uint32_t d = 100000u; d > 0u; d /= 10u)
        *p++ = (char)('0' + ((frac / d) % 10u));
    return p;
}

static uint32_t absdiff(uint16_t a, uint32_t b)
{
    uint32_t au = (uint32_t)a;
    return au > b ? au - b : b - au;
}

static int16_t rd16s(const uint8_t *p)
{
    return (int16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint16_t rd16u(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd32u(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void wr32u(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t test_crc32(const void *data, size_t bytes)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = UINT32_C(0xffffffff);
    for (size_t i = 0u; i < bytes; i++) {
        crc ^= p[i];
        for (uint32_t bit = 0u; bit < 8u; bit++) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1u));
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & mask);
        }
    }
    return ~crc;
}

static void make_cfg_record(uint8_t *out, const char *name,
                            uint32_t strength, uint32_t route)
{
    memset(out, 0, FX_Z63_LUT3D_CFG_BYTES);
    memcpy(out, "FXLUT3\0\0", 8u);
    wr32u(out + 8u, strength);
    wr32u(out + 12u, route);
    size_t len = strlen(name);
    assert(len < FX_Z63_LUT3D_CFG_NAME_MAX);
    for (uint32_t _log = 0u; _log < FX_Z63_LOG_COUNT; ++_log)
        memcpy(out + 20u + _log * FX_Z63_LUT3D_CFG_NAME_MAX, name, len + 1u);
    uint8_t digest[32];
    fx_sha256(out + 20u, FX_Z63_LOG_COUNT * FX_Z63_LUT3D_CFG_NAME_MAX, digest);
    const uint32_t digest_off = 20u + FX_Z63_LOG_COUNT * FX_Z63_LUT3D_CFG_NAME_MAX;
    memcpy(out + digest_off, digest, sizeof(digest));
    wr32u(out + digest_off + (uint32_t)sizeof(digest),
          test_crc32(out, digest_off + (uint32_t)sizeof(digest)));
}

static void make_cfg_v1_record(uint8_t *out, const char *name,
                               uint32_t strength, uint32_t route)
{
    memset(out, 0, FX_Z63_LUT3D_CFG_V1_BYTES);
    memcpy(out, "FXLUT1\0\0", 8u);
    wr32u(out + 8u, strength);
    wr32u(out + 12u, route);
    size_t len = strlen(name);
    assert(len < FX_Z63_LUT3D_NAME_MAX);
    memcpy(out + 20u, name, len + 1u);
    uint8_t digest[32];
    fx_sha256(name, len, digest);
    memcpy(out + 52u, digest, sizeof(digest));
    wr32u(out + 84u, test_crc32(out, 84u));
}

static void eval_native_va(const uint8_t *mrec, const uint8_t *crec,
                           uint16_t r, uint16_t g, uint16_t b, uint16_t out[3])
{
    for (uint32_t o = 0u; o < 3u; o++) {
        int64_t c0 = rd16s(mrec + 2u + 2u * (o * 3u + 0u));
        int64_t c1 = rd16s(mrec + 2u + 2u * (o * 3u + 1u));
        int64_t c2 = rd16s(mrec + 2u + 2u * (o * 3u + 2u));
        int64_t lin = c0 * (int64_t)r + c1 * (int64_t)g + c2 * (int64_t)b;
        lin = (lin + 512) / 1024;
        if (lin < 0) lin = 0;
        if (lin > 65535) lin = 65535;
        uint32_t pos = (uint32_t)lin * 32u;
        uint32_t i0 = pos / 65535u;
        uint32_t frac = pos % 65535u;
        if (i0 > 31u) { i0 = 31u; frac = 0u; }
        uint16_t v0 = rd16u(crec + 2u * i0);
        uint16_t v1 = rd16u(crec + 2u * (i0 < 32u ? i0 + 1u : 32u));
        int64_t d = (int64_t)((int32_t)v1 - (int32_t)v0) * (int64_t)frac;
        int64_t v = (int64_t)v0 + (d >= 0 ? (d + 32767) / 65535
                                          : (d - 32767) / 65535);
        if (v < 0) v = 0;
        if (v > 8192) v = 8192;
        uint64_t q = ((uint64_t)v * 65535u + 4096u) / 8192u;
        if (q > 65535u) q = 65535u;
        out[o] = (uint16_t)q;
    }
}

static uint16_t eval_va_curve(const uint8_t *rec, uint16_t in)
{
    uint32_t pos = (uint32_t)in * 32u;
    uint32_t i0 = pos / 65535u;
    uint32_t frac = pos % 65535u;
    if (i0 > 31u) { i0 = 31u; frac = 0u; }
    uint16_t v0 = rd16u(rec + 2u * i0);
    uint16_t v1 = rd16u(rec + 2u * (i0 < 32u ? i0 + 1u : 32u));
    int64_t d = (int64_t)((int32_t)v1 - (int32_t)v0) * (int64_t)frac;
    int64_t v = (int64_t)v0 + (d >= 0 ? (d + 32767) / 65535
                                      : (d - 32767) / 65535);
    if (v < 0) v = 0;
    if (v > 8192) v = 8192;
    uint64_t q = ((uint64_t)v * 65535u + 4096u) / 8192u;
    return (uint16_t)(q > 65535u ? 65535u : q);
}

static void eval_native_va_chain(const uint8_t *mrec, const uint8_t *first,
                                 const uint8_t *second,
                                 uint16_t r, uint16_t g, uint16_t b,
                                 uint16_t out[3])
{
    for (uint32_t o = 0u; o < 3u; o++) {
        int64_t c0 = rd16s(mrec + 2u + 2u * (o * 3u + 0u));
        int64_t c1 = rd16s(mrec + 2u + 2u * (o * 3u + 1u));
        int64_t c2 = rd16s(mrec + 2u + 2u * (o * 3u + 2u));
        int64_t lin = c0 * (int64_t)r + c1 * (int64_t)g + c2 * (int64_t)b;
        lin = (lin + 512) / 1024;
        if (lin < 0) lin = 0;
        if (lin > 65535) lin = 65535;
        uint16_t q = eval_va_curve(first, (uint16_t)lin);
        out[o] = eval_va_curve(second, q);
    }
}

/* mode 0 identity, 1 inverse, 2 swizzle (out = b, r, g),
 * mode 3 max(r,g,b), mode 4 linear color matrix, mode 5 contrast LUT. */
static char *build_cube_text(uint32_t n, uint32_t mode, uint32_t *out_len)
{
    uint32_t total = n * n * n;
    char *buf = (char *)malloc((size_t)total * 32u + 256u);
    assert(buf != NULL);
    char *p = buf;
    p = append_text(p, "# generated\nTITLE \"fixture\"\nLUT_3D_SIZE ");
    p = append_u32(p, n);
    p = append_text(p, "\nDOMAIN_MIN 0 0 0\nDOMAIN_MAX 1 1 1\n");
    for (uint32_t b = 0u; b < n; b++) {
        for (uint32_t g = 0u; g < n; g++) {
            for (uint32_t r = 0u; r < n; r++) {
                uint32_t cr, cg, cb;
                if (mode == 0u) {
                    cr = r; cg = g; cb = b;
                } else if (mode == 1u) {
                    cr = n - 1u - r; cg = n - 1u - g; cb = n - 1u - b;
                } else if (mode == 2u) {
                    cr = b; cg = r; cb = g;
                } else if (mode == 3u) {
                    uint32_t m = r > g ? r : g;
                    if (b > m) m = b;
                    cr = cg = cb = m;
                } else if (mode == 5u) {
                    static const uint32_t curve[17] = {
                        100u, 301u, 667u, 1175u, 1800u, 2520u, 3311u, 4149u,
                        5010u, 5871u, 6712u, 7551u, 8335u, 8990u, 9472u,
                        9775u, 9920u,
                    };
                    assert(n == 17u);
                    p = append_ratio(p, curve[r], 10000u);
                    *p++ = ' ';
                    p = append_ratio(p, curve[g], 10000u);
                    *p++ = ' ';
                    p = append_ratio(p, curve[b], 10000u);
                    *p++ = '\n';
                    continue;
                } else {
                    uint32_t max = n - 1u;
                    p = append_ratio(p, 3u * r + g, 4u * max);
                    *p++ = ' ';
                    p = append_ratio(p, r + 3u * g, 4u * max);
                    *p++ = ' ';
                    p = append_ratio(p, g + 3u * b, 4u * max);
                    *p++ = '\n';
                    continue;
                }
                p = append_q(p, cr, n - 1u);
                *p++ = ' ';
                p = append_q(p, cg, n - 1u);
                *p++ = ' ';
                p = append_q(p, cb, n - 1u);
                *p++ = '\n';
            }
        }
    }
    *out_len = (uint32_t)(size_t)(p - buf);
    return buf;
}

static char *build_flat_cube(uint32_t n, const char *triple, uint32_t *out_len)
{
    uint32_t total = n * n * n;
    size_t tlen = strlen(triple);
    char *buf = (char *)malloc((size_t)total * (tlen + 1u) + 256u);
    assert(buf != NULL);
    char *p = buf;
    p = append_text(p, "TITLE \"precision\"\nLUT_3D_SIZE ");
    p = append_u32(p, n);
    p = append_text(p, "\nDOMAIN_MIN 0.000000 0.000000 0.000000\n"
                       "DOMAIN_MAX 1.000000 1.000000 1.000000\n");
    for (uint32_t i = 0u; i < total; i++) {
        p = append_text(p, triple);
        *p++ = '\n';
    }
    *out_len = (uint32_t)(size_t)(p - buf);
    return buf;
}

static char *build_variant(const char *src, uint32_t src_len, const char *eol,
                           uint32_t bom, uint32_t *out_len)
{
    size_t elen = strlen(eol);
    size_t count = elen > 1u ? elen : 1u;
    char *buf = (char *)malloc((size_t)src_len * count + 4u);
    assert(buf != NULL);
    uint32_t n = 0u;
    if (bom) {
        buf[n++] = (char)0xef;
        buf[n++] = (char)0xbb;
        buf[n++] = (char)0xbf;
    }
    for (uint32_t i = 0u; i < src_len; i++) {
        if (src[i] == '\n') {
            for (size_t j = 0u; j < elen; j++)
                buf[n++] = eol[j];
        } else {
            buf[n++] = src[i];
        }
    }
    buf[n] = '\0';
    *out_len = n;
    return buf;
}

static void check_color_style_samples(const char *dir)
{
    static const struct {
        const char *name;
        uint16_t black[3];
        uint16_t white[3];
    } cases[] = {
        {"bw_contrast.cube", {655u, 655u, 655u}, {65011u, 65011u, 65011u}},
        {"hncs_natural.cube", {0u, 0u, 0u}, {65535u, 65535u, 63853u}},
        {"teal_orange.cube", {482u, 1801u, 2428u}, {65535u, 65535u, 64959u}},
        {"warm_film.cube", {1455u, 1116u, 744u}, {65535u, 64416u, 59289u}},
    };
    for (uint32_t i = 0u; i < (uint32_t)(sizeof(cases) / sizeof(*cases)); i++) {
        char path[1024];
        int written = snprintf(path, sizeof(path), "%s/%s", dir, cases[i].name);
        assert(written > 0 && (size_t)written < sizeof(path));
        uint32_t size = 0u;
        assert(parse_file(path, &size) == 0);
        assert(fx_z63_lut3d_active() && size == 33u &&
               fx_z63_lut3d_size() == 33u);
        uint16_t rgb[3];
        assert(fx_z63_lut3d_sample_q16(0u, 0u, 0u, rgb) == 1);
        for (uint32_t ch = 0u; ch < 3u; ch++)
            assert(rgb[ch] == cases[i].black[ch]);
        assert(fx_z63_lut3d_sample_q16(65535u, 65535u, 65535u, rgb) == 1);
        for (uint32_t ch = 0u; ch < 3u; ch++)
            assert(rgb[ch] == cases[i].white[ch]);
    }
}

static void check_synthetic_lut_samples(const char *dir)
{
    static const struct {
        const char *name;
        uint16_t black[3];
        uint16_t white[3];
    } cases[] = {
        {"jp_teal_gray.cube", {1580u, 2609u, 2933u},
         {65191u, 65073u, 64438u}},
        {"retro_nc_film.cube", {2167u, 2635u, 2744u},
         {65372u, 63344u, 59349u}},
    };
    for (uint32_t i = 0u; i < (uint32_t)(sizeof(cases) / sizeof(*cases)); i++) {
        char path[1024];
        int written = snprintf(path, sizeof(path), "%s/%s", dir, cases[i].name);
        assert(written > 0 && (size_t)written < sizeof(path));
        uint32_t size = 0u;
        /* Success requires lut3d.c to consume exactly 33^3 decimal rows. */
        int rc = parse_file(path, &size);
        if (rc != 0)
            fprintf(stderr, "%s: lut3d parse returned %d\n", path, rc);
        assert(rc == 0);
        assert(fx_z63_lut3d_active() && size == 33u &&
               fx_z63_lut3d_size() == 33u);
        uint16_t rgb[3];
        assert(fx_z63_lut3d_sample_q16(0u, 0u, 0u, rgb) == 1);
        for (uint32_t ch = 0u; ch < 3u; ch++)
            assert(rgb[ch] == cases[i].black[ch]);
        assert(fx_z63_lut3d_sample_q16(65535u, 65535u, 65535u, rgb) == 1);
        for (uint32_t ch = 0u; ch < 3u; ch++)
            assert(rgb[ch] == cases[i].white[ch]);
    }
}

/* Minimal C2.01 H.265 Log3G10/S-Log3 slot + cave model for runtime apply. */
#define MOCK_CAVE_0 UINT64_C(0x416F1000)
#define MOCK_CAVE_1 UINT64_C(0x416F1800)
#define MOCK_CAVE_SIZE 0x800u
#define MOCK_TPL UINT64_C(0x441D4464)
#define MOCK_TPL_SIZE 0x110u
#define MOCK_SLOT_COUNT 13u
#define MOCK_CFG_VA UINT64_C(0xA029F0000)
#define MOCK_CFG_SIZE 0x128u
#define MOCK_TBL_LO UINT64_C(0xA029E8D40)
#define MOCK_TBL_HI UINT64_C(0xA029E8E5C)
#define MOCK_CCT_BASE UINT64_C(0xA029E8D40)
#define MOCK_GAMUT_BASE UINT64_C(0xA029E8E06)
#define MOCK_GAIN_BASE UINT64_C(0xA029E8E4E)

static const uint64_t mock_slot_va[MOCK_SLOT_COUNT] = {
    0x410A248CULL, 0x410A2490ULL, 0x410A47A0ULL, 0x410A1BE4ULL, 0x410A1BE8ULL,
    0x410A4084ULL, 0x410A2BE8ULL, 0x411272D0ULL, 0x411216B4ULL, 0x411258D4ULL,
    0x40CE95BCULL, 0x40CE9238ULL, 0x4111D12CULL,
};
static const uint32_t mock_slot_stock[MOCK_SLOT_COUNT] = {
    0x7100091FU, 0x9A890179U, 0x12003C08U, 0x7107D41FU, 0x540000A1U,
    0x12003C08U, 0x12003C08U, 0x941450BCU, 0x941467C3U, 0x9414573BU,
    0xB40000E0U, 0xF81E0FFEU, 0xF2E0000DU,
};
static uint32_t mock_slots[MOCK_SLOT_COUNT];
static uint8_t mock_cave[2][MOCK_CAVE_SIZE];
static uint8_t mock_tpl[MOCK_TPL_SIZE];
static uint8_t mock_tbl[MOCK_TBL_HI - MOCK_TBL_LO];
static uint8_t mock_cfg[MOCK_CFG_SIZE];
static z63_assets_backend_t mock_backend;
static int mock_log_writable;
static uint64_t mock_slot_write_drop_va;

static uint32_t load_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Minimal 3-site bl-memcpy swap: slots 7/8/9 MUST use a64_bl (opcode
 * top-6 bits 0x25, never a64_b 0x05) so x30 returns cleanly after each
 * trampoline tail-branches to memcpy. Stock N-Log template/colr/probe stay
 * untouched. */
static void assert_seventh_slot(int cave_index, uint32_t type)
{
    const uint8_t *cave = mock_cave[cave_index];
    const uint64_t base = cave_index ? MOCK_CAVE_1 : MOCK_CAVE_0;
    /* slot 7 (0x411272D0) = BL into +0x180 */
    assert((mock_slots[7u] >> 26) == 0x25u);
    assert(mock_slots[7u] == a64_bl(mock_slot_va[7u], base + 0x180u));
    {
        uint64_t lit_row0 = 0u, lit_tbl0 = 0u;
        for (uint32_t j = 0u; j < 8u; j++) {
            lit_row0 |= (uint64_t)cave[0x180u + 0x40u + j] << (8u * j);
            lit_tbl0 |= (uint64_t)cave[0x180u + 0x48u + j] << (8u * j);
        }
        assert(lit_row0 == 0xA029E93CCULL);
        assert(lit_tbl0 == base + 0x600u);
    }
    for (uint32_t i = 0u; i < 2u; i++) {
        const uint32_t off = 0x280u + i * 0x40u;
        /* slot 8/9 = BL into this cave's trampoline */
        assert((mock_slots[8u + i] >> 26) == 0x25u);
        assert(mock_slots[8u + i] == a64_bl(mock_slot_va[8u + i], base + off));
        /* ldr x16, =NLG_ROW1 ; cmp x1, x16 ; b.ne memcpy ; ldr x1, =tbl ; b memcpy */
        uint64_t lit_row = 0u, lit_tbl = 0u;
        for (uint32_t j = 0u; j < 8u; j++) {
            lit_row |= (uint64_t)cave[off + 0x18u + j] << (8u * j);
            lit_tbl |= (uint64_t)cave[off + 0x20u + j] << (8u * j);
        }
        assert(lit_row == 0xA029EA808ULL);
        /* Since b981e3c8, NLG_ROW1 points to the 12-bit (>>3) table at +0x320. */
        assert(lit_tbl == base + 0x320u);
        const uint16_t first12 = (uint16_t)(cave[0x320u] | (cave[0x321u] << 8));
        assert(first12 == ((type == Z63_LOG_TYPE_LOG3G10 ? fx_z63_log3g10_curve[0]
                                                         : fx_z63_slog3_curve[0]) >> 3));
        /* the cave table holds the type's curve (first point) */
        const uint16_t first = (uint16_t)(cave[0x600u] | (cave[0x601u] << 8));
        assert(first == (type == Z63_LOG_TYPE_LOG3G10 ? fx_z63_log3g10_curve[0]
                                                      : fx_z63_slog3_curve[0]));
    }
}

static void store_le32(uint8_t *p, uint32_t w)
{
    p[0] = (uint8_t)w;
    p[1] = (uint8_t)(w >> 8);
    p[2] = (uint8_t)(w >> 16);
    p[3] = (uint8_t)(w >> 24);
}

static void store_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)(v >> 8);
}

static uint8_t *mock_range(uint64_t va, uint32_t len)
{
    if (va >= MOCK_CFG_VA && va + len <= MOCK_CFG_VA + MOCK_CFG_SIZE)
        return mock_cfg + (va - MOCK_CFG_VA);
    if (va >= MOCK_TBL_LO && va + len <= MOCK_TBL_HI)
        return mock_tbl + (va - MOCK_TBL_LO);
    if (va >= MOCK_CAVE_0 && va + len <= MOCK_CAVE_0 + MOCK_CAVE_SIZE)
        return mock_cave[0] + (va - MOCK_CAVE_0);
    if (va >= MOCK_CAVE_1 && va + len <= MOCK_CAVE_1 + MOCK_CAVE_SIZE)
        return mock_cave[1] + (va - MOCK_CAVE_1);
    if (va >= MOCK_TPL && va + len <= MOCK_TPL + MOCK_TPL_SIZE)
        return mock_tpl + (va - MOCK_TPL);
    return NULL;
}

static uint32_t mock_read32(void *ctx, uint64_t va)
{
    (void)ctx;
    uint8_t *p = mock_range(va, 4u);
    if (p) return load_le32(p);
    for (uint32_t i = 0u; i < MOCK_SLOT_COUNT; i++)
        if (va == mock_slot_va[i]) return mock_slots[i];
    assert(0);
    return 0u;
}

/* While set: the curve code may only change when no slot branches to it. */
static int mock_code_needs_stock_slots;
static void check_code_write(uint64_t va)
{
    if (mock_code_needs_stock_slots &&
        ((va >= MOCK_CAVE_0 && va < MOCK_CAVE_0 + MOCK_CAVE_SIZE) ||
         (va >= MOCK_CAVE_1 && va < MOCK_CAVE_1 + MOCK_CAVE_SIZE)))
        assert(!memcmp(mock_slots, mock_slot_stock, sizeof(mock_slots)));
}

static int32_t mock_patch32(void *ctx, uint64_t va, uint32_t word)
{
    (void)ctx;
    uint8_t *p = mock_range(va, 4u);
    check_code_write(va);
    if (p) { store_le32(p, word); return 0; }
    for (uint32_t i = 0u; i < MOCK_SLOT_COUNT; i++) {
        if (va == mock_slot_va[i]) {
            if (va == mock_slot_write_drop_va) return 0;
            mock_slots[i] = word;
            return 0;
        }
    }
    return -1;
}

static int32_t mock_patch_block(void *ctx, uint64_t va, const void *src, uint32_t len)
{
    (void)ctx;
    uint8_t *p = mock_range(va, len);
    if (!p) return -1;
    check_code_write(va);
    memcpy(p, src, len);
    return 0;
}

static int mock_writable(void *ctx, uint64_t va, uint32_t len)
{
    (void)ctx;
    if (!mock_log_writable) return 0;
    if (mock_range(va, len)) return 1;
    for (uint32_t i = 0u; i < MOCK_SLOT_COUNT; i++)
        if (va == mock_slot_va[i] && len == 4u) return 1;
    return 0;
}

z63_assets_backend_t *fx_z63_assets_backend(FxZ63PortState *port)
{
    return port ? &mock_backend : NULL;
}

static void reset_mock_log(void)
{
    memset(mock_cave, 0, sizeof(mock_cave));
    memset(mock_tpl, 0, sizeof(mock_tpl));
    memset(mock_tbl, 0, sizeof(mock_tbl));
    memset(mock_cfg, 0, sizeof(mock_cfg));
    memcpy(mock_slots, mock_slot_stock, sizeof(mock_slots));
    mock_log_writable = 1;
    mock_slot_write_drop_va = 0u;
    mock_tpl[0] = 0x01u;
    mock_tpl[1] = 0x80u;
    mock_tpl[8] = 'N';
    memset(&mock_backend, 0, sizeof(mock_backend));
    mock_backend.log.ctx = &mock_backend;
    mock_backend.log.read32 = mock_read32;
    mock_backend.log.patch32 = mock_patch32;
    mock_backend.log.patch_block = mock_patch_block;
    mock_backend.log.writable = mock_writable;
}

/* Former M1 probe: the live patch leaves slot 10 stock because the cave is RX.
 * Its dormant builder bytes must still rejoin 0x4111D130 register-exact, and
 * the host reader must parse a synthetic record plus the RAM tables. */
static void assert_gamut_probe(int cave_index)
{
    const uint64_t base = cave_index ? MOCK_CAVE_1 : MOCK_CAVE_0;
    const uint8_t *cave = mock_cave[cave_index];
    const uint32_t tramp[14] = {
        a64_movk(13u, 0u, 48u, 1u),
        a64_ldr_lit(3u, base + 0x544u, base + 0x580u),
        a64_str_w(12u, 3u, 4u),
        a64_str_w(14u, 3u, 8u),
        a64_str_x(8u, 3u, 16u),
        a64_ldr_w(13u, 3u, 0u),
        a64_add_imm(13u, 13u, 1u, 0u),
        a64_str_w(13u, 3u, 0u),
        a64_movz(13u, 0x8E06u, 0u, 1u),
        a64_movk(13u, 0x29Eu, 16u, 1u),
        a64_movk(13u, 0xAu, 32u, 1u),
        a64_movk(13u, 0u, 48u, 1u),
        a64_movz(3u, 3u, 0u, 0u),
        0u,
    };
    assert(mock_slots[12u] == mock_slot_stock[12u]);
    for (uint32_t i = 0u; i < 13u; i++)
        assert(load_le32(cave + 0x540u + i * 4u) == tramp[i]);
    /* No live register is a scratch: x16/x17 carry the C7/C3 products, so
     * the only scratch is x3 (stock constant 3, rebuilt) and x13 (stock
     * constant gamut base, rebuilt). */
    for (uint32_t i = 0u; i < 13u; i++) {
        const uint32_t w = load_le32(cave + 0x540u + i * 4u);
        const uint32_t rd = w & 31u, rn = (w >> 5) & 31u;
        assert(rd != 16u && rd != 17u && rd != 4u);
        assert(rn != 16u && rn != 17u && rn != 4u);
    }
    assert(a64_b(base + 0x574u, 0x4111D130ULL) == load_le32(cave + 0x574u));
    for (uint32_t i = 0x578u; i < 0x580u; i++) assert(cave[i] == 0u);
    uint64_t lit = 0u;
    for (uint32_t j = 0u; j < 8u; j++)
        lit |= (uint64_t)cave[0x580u + j] << (8u * j);
    assert(lit == base + 0x7D0u);

    /* Asymmetric N-Log gamut row (idx 2): row sums != column sums, so a
     * transposed read could not pass. Row 0 gets a different pattern. */
    static const int16_t row2[9] = {1024, 16, -8, -32, 1040, 4, 12, -24, 1016};
    static const int16_t row0[9] = {900, 100, 24, 30, 880, 90, 60, 40, 840};
    static const int16_t cct7[9] = {1200, -150, -50, -90, 1150, -60, -40, -110, 1190};
    static const int16_t gain[7] = {512, 520, 528, 536, 544, 552, 560};
    for (uint32_t r = 0u; r < 4u; r++) {
        uint8_t *dst = mock_tbl + (MOCK_GAMUT_BASE - MOCK_TBL_LO) + r * 0x12u;
        for (uint32_t i = 0u; i < 9u; i++) {
            const int16_t v = r == 2u ? row2[i] : r == 0u ? row0[i] : (int16_t)(1000 + r);
            store_le16(dst + 2u * i, (uint16_t)v);
        }
    }
    for (uint32_t i = 0u; i < 9u; i++) {
        uint8_t *dst = mock_tbl + (MOCK_CCT_BASE - MOCK_TBL_LO) + 7u * 0x12u + 2u * i;
        store_le16(dst, (uint16_t)cct7[i]);
    }
    for (uint32_t i = 0u; i < 7u; i++) {
        uint8_t *dst = mock_tbl + (MOCK_GAIN_BASE - MOCK_TBL_LO) + 2u * i;
        store_le16(dst, (uint16_t)gain[i]);
    }
    /* cfg: +0x3c = 0x7f + 7 (CCT row 7), +0x106/0x107 = 0 (bias 0x7f),
     * +0x126 = 0x0200, +0xbc = 3 */
    store_le32(mock_cfg + 0x3cu, 0x86u);
    store_le16(mock_cfg + 0x126u, 0x0200u);
    store_le32(mock_cfg + 0xbcu, 3u);
    /* the trampoline's record, as 0x4111D12C would leave it for N-Log */
    uint8_t *st = mock_cave[cave_index] + 0x7D0u;
    store_le32(st, 5u);
    store_le32(st + 4u, 1u);
    store_le32(st + 8u, 2u);
    store_le32(st + 16u, (uint32_t)MOCK_CFG_VA);
    store_le32(st + 20u, (uint32_t)(MOCK_CFG_VA >> 32));

    uint32_t before = 0u;
    for (uint32_t i = 0u; i < sizeof(mock_tbl); i++) before = before * 31u + mock_tbl[i];
    for (uint32_t i = 0u; i < sizeof(mock_cfg); i++) before = before * 31u + mock_cfg[i];

    z63_log_gamut_probe_t p;
    assert(z63_log_gamut_probe_io(&mock_backend.log, &p) == 0);
    assert(p.hits == 5u && p.nlog_flag == 1u && p.gamut_idx == 2u);
    assert(p.cfg_va == MOCK_CFG_VA && p.cct_idx == 7u && p.cct_scale == 0x200u &&
           p.gain_idx == 3u);
    for (uint32_t i = 0u; i < 9u; i++) {
        assert(p.gamut[2u][i] == row2[i]);
        assert(p.gamut[0u][i] == row0[i]);
        assert(p.cct[i] == cct7[i]);
    }
    /* hand-computed sums of row2 = [1024,16,-8 | -32,1040,4 | 12,-24,1016] */
    assert(p.gamut_rsum[2u][0] == 1032 && p.gamut_rsum[2u][1] == 1012 &&
           p.gamut_rsum[2u][2] == 1004);
    assert(p.gamut_csum[2u][0] == 1004 && p.gamut_csum[2u][1] == 1032 &&
           p.gamut_csum[2u][2] == 1012);
    assert(p.cct_rsum[0] == 1000 && p.cct_csum[0] == 1070);
    for (uint32_t i = 0u; i < 7u; i++) assert(p.gain[i] == gain[i]);

    uint32_t after = 0u;
    for (uint32_t i = 0u; i < sizeof(mock_tbl); i++) after = after * 31u + mock_tbl[i];
    for (uint32_t i = 0u; i < sizeof(mock_cfg); i++) after = after * 31u + mock_cfg[i];
    assert(before == after);
    for (uint32_t i = 0u; i < MOCK_SLOT_COUNT; i++) {
        if (i >= 7u && i <= 9u)
            assert(mock_slots[i] != mock_slot_stock[i]);
        else
            assert(mock_slots[i] == mock_slot_stock[i]);
    }
}

/* Slot-10 trampoline equivalence: run stock 0x4111D12C and the cave trampoline
 * from the same entry state and require identical X0..X30, SP, NZCV and the
 * whole 0x60-byte frame at the rejoin point 0x4111D130. Both then execute the
 * stock consumer 0x4111D130..0x4111D1E8 so x16/x17 (C7/C3) are proven to feed
 * identical madd products. The stock window 0x4111D12C..0x4111D200 is read
 * from the local C2.01 EG image (FENESTRA_Z63_ORIGINAL, file offset =
 * VA - 0x40160000); the test is skipped when the image is not set so no
 * firmware bytes are copied into the repository. */
#include "z63_slot10_interp.h"

/* Reads len bytes at va from the local C2.01 EG image (file offset =
 * VA - 0x40160000). Returns 0 on success, -1 when the image is not set. */
static int image_read(uint64_t va, void *dst, size_t len)
{
    const char *path = getenv("FENESTRA_Z63_ORIGINAL");
    if (!path || !*path) return -1;
    FILE *fp = fopen(path, "rb");
    if (!fp) return -1;
    int ok = -1;
    if (fseek(fp, (long)(va - 0x40160000ULL), SEEK_SET) == 0 &&
        fread(dst, 1u, len, fp) == len)
        ok = 0;
    fclose(fp);
    return ok;
}

/* Slot preimages in the fixture must be the real C2.01 words: a wrong stock
 * word makes z63_a64_inspect_slots reject the slot on the camera and the
 * whole Log apply fails closed. Checked against the local image when set. */
static void assert_slot_stock_matches_image(void)
{
    uint8_t buf[4];
    int checked = 0;
    for (uint32_t i = 0u; i < MOCK_SLOT_COUNT; i++) {
        if (image_read(mock_slot_va[i], buf, 4u) != 0) {
            if (checked == 0) return; /* image not set */
            assert(0 && "slot stock: image read failed mid-table");
        }
        checked++;
        assert(load_le32(buf) == mock_slot_stock[i]);
    }
    printf("slot stock preimages: %d match the local image\n", checked);
}


#define SLOT10_FW_BASE   0x4111D12CULL
#define SLOT10_REJOIN    0x4111D130ULL
#define SLOT10_STOP      0x4111D1E8ULL /* after the last madd that reads x16/x17 */
#define SLOT10_SP        0xA0001000ULL

static void assert_slot10_equivalence(int cave_index)
{
    const uint64_t cave_base = (cave_index ? MOCK_CAVE_1 : MOCK_CAVE_0) + 0x540u;
    uint8_t stock_fw[52u * 4u], tramp_fw[52u * 4u];
    uint8_t stack_a[0x60], stack_b[0x60];
    uint8_t cave[0x2A8]; /* +0x540 .. +0x7E8: trampoline, literal, record */
    uint8_t cfg[0x128];
    z63_slot10_cpu_t entry;
    z63_slot10_vm_t a, b;

    if (image_read(SLOT10_FW_BASE, stock_fw, sizeof(stock_fw)) != 0) {
        printf("slot10 equivalence: skipped (FENESTRA_Z63_ORIGINAL not set)\n");
        return;
    }
    memcpy(tramp_fw, stock_fw, sizeof(stock_fw));
    /* the image is the unpatched stock: slot 10 is the movk x13,#0,lsl#48 */
    assert(load_le32(stock_fw) == 0xF2E0000DU);
    /* The live slot stays stock; exercise the dormant builder bytes directly. */
    assert(mock_slots[12u] == mock_slot_stock[12u]);
    const uint64_t live_cave = cave_index ? MOCK_CAVE_1 : MOCK_CAVE_0;
    store_le32(tramp_fw, a64_b(mock_slot_va[12u], live_cave + 0x540u));
    memcpy(cave, mock_cave[cave_index] + 0x540u, sizeof(cave));
    memset(cfg, 0, sizeof(cfg));

    /* Entry state at 0x4111D12C: the C7/C3 halfwords are already stored,
     * x16/x17 still hold their pre-sxth 32-bit products, x13 has the gamut
     * base with the top half not yet cleared. Every register is distinct and
     * nonzero so a clobber cannot hide behind a zero. */
    memset(&entry, 0, sizeof(entry));
    for (uint32_t i = 0u; i < 31u; i++)
        entry.x[i] = 0x1122334455660000ull + (uint64_t)i * 0x0101010101010101ull;
    entry.x[0] = 18u;
    entry.x[8] = MOCK_CFG_VA;
    entry.x[12] = 1u;
    entry.x[3] = 3u;                  /* stock constant from 0x4111D11C */
    entry.x[13] = 0x1234000A029E8E06ull; /* stock 0x4111D114..0x4111D128, bits 48+ not yet cleared */
    entry.x[14] = 2u;
    entry.x[16] = 0x00017FFFu;       /* C7 pre-sxth: low half 32767, junk high */
    entry.x[17] = 0xFFFF8001u;       /* C3 pre-sxth: low half -32767, junk high */
    entry.sp = SLOT10_SP;
    entry.pc = SLOT10_FW_BASE;
    entry.nzcv = 0xA0000000u; /* N and C set: the stock cmp at 0x4111D1A8 overwrites it later */

    memset(stack_a, 0xA5, sizeof(stack_a));
    store_le16(stack_a + 0x32u, 0x8001u);
    store_le16(stack_a + 0x3au, 0x7FFFu);
    memcpy(stack_b, stack_a, sizeof(stack_b));

    memset(&a, 0, sizeof(a));
    a.map[0].base = SLOT10_FW_BASE; a.map[0].size = sizeof(stock_fw); a.map[0].bytes = stock_fw;
    a.map[1].base = SLOT10_SP;      a.map[1].size = sizeof(stack_a);  a.map[1].bytes = stack_a;
    a.map[2].base = MOCK_CFG_VA;    a.map[2].size = sizeof(cfg);      a.map[2].bytes = cfg;
    a.map[3].base = MOCK_TBL_LO;    a.map[3].size = sizeof(mock_tbl); a.map[3].bytes = mock_tbl;
    a.cpu = entry;
    memset(&b, 0, sizeof(b));
    b.map[0].base = SLOT10_FW_BASE; b.map[0].size = sizeof(tramp_fw); b.map[0].bytes = tramp_fw;
    b.map[1].base = SLOT10_SP;      b.map[1].size = sizeof(stack_b);  b.map[1].bytes = stack_b;
    b.map[2].base = MOCK_CFG_VA;    b.map[2].size = sizeof(cfg);      b.map[2].bytes = cfg;
    b.map[3].base = cave_base;      b.map[3].size = sizeof(cave);     b.map[3].bytes = cave;
    b.map[4].base = MOCK_TBL_LO;    b.map[4].size = sizeof(mock_tbl); b.map[4].bytes = mock_tbl;
    b.cpu = entry;

    /* 0x4111D12C (stock: one movk) versus the trampoline (thirteen words). */
    memset(cave + 0x290u, 0, 24u);
    assert(z63_slot10_run(&a, SLOT10_REJOIN, 8u) == 1u);
    assert(z63_slot10_run(&b, SLOT10_REJOIN, 32u) == 15u); /* B + thirteen cave words + b */
    assert(memcmp(a.cpu.x, b.cpu.x, sizeof(a.cpu.x)) == 0);
    assert(a.cpu.sp == b.cpu.sp && b.cpu.pc == SLOT10_REJOIN);
    /* NZCV: none of the thirteen cave words is a flag-setting form, so the
     * flags are the stock ones bit for bit. */
    assert(a.cpu.nzcv == b.cpu.nzcv && b.cpu.nzcv == 0xA0000000u);
    assert(b.cpu.flags_writes == 0u && a.cpu.flags_writes == 0u);
    assert(memcmp(stack_a, stack_b, sizeof(stack_a)) == 0);
    /* record-only side effect: hits, N-Log flag, gamut idx, cfg pointer */
    assert(load_le32(cave + 0x294u) == 1u);
    assert(load_le32(cave + 0x298u) == 2u);
    assert(load_le32(cave + 0x2A0u) == (uint32_t)MOCK_CFG_VA &&
           load_le32(cave + 0x2A4u) == (uint32_t)(MOCK_CFG_VA >> 32));
    /* record: hits counter bumped once */
    assert(load_le32(cave + 0x290u) == 1u);
    /* the record block is the only cave byte range the trampoline touched */
    for (uint32_t i = 0u; i < sizeof(cave); i++)
        if (i < 0x290u || i >= 0x2A8u)
            assert(cave[i] == mock_cave[cave_index][0x540u + i]);

    /* Stock consumer 0x4111D130..0x4111D200: x16/x17 are narrowed at
     * 0x4111D160/0x4111D150 and feed madd at 0x4111D1B0/0x4111D184, so a
     * wrong reload would show up as a different product here. */
    const uint32_t tail_a = z63_slot10_run(&a, SLOT10_STOP, 64u);
    const uint32_t tail_b = z63_slot10_run(&b, SLOT10_STOP, 64u);
    assert(tail_a == tail_b && tail_a > 0u);
    assert(memcmp(a.cpu.x, b.cpu.x, sizeof(a.cpu.x)) == 0);
    assert(a.cpu.nzcv == b.cpu.nzcv && a.cpu.flags_writes == b.cpu.flags_writes);
    assert(memcmp(stack_a, stack_b, sizeof(stack_a)) == 0);
    assert(a.cpu.x[0] != 0u && a.cpu.x[3] != 0u && a.cpu.x[13] != 0u);
    /* the narrowed C7 (x16) is consumed by the madd at 0x4111D1B0/0x4111D1D4;
     * x17 is overwritten by the madd at 0x4111D1C4 so it is only compared
     * above, where the stock and trampoline runs agree bit for bit. */
    assert((int32_t)a.cpu.x[16] == 32767);
    assert(a.cpu.x[3] != 0u && b.cpu.x[3] == a.cpu.x[3]);
    printf("slot10 equivalence: ok cave=%d\n", cave_index);
}

static void reset_va_cache(void)
{
    fx_test_z63_va_index = 0u;
    fx_test_z63_va_variant = 0u;
    fx_test_z63_va_cache_byte = 0u;
}

static uint32_t eval_decode_points(const uint16_t curve[33], uint32_t u_q16)
{
    uint32_t pos = u_q16 * 32u;
    uint32_t i0 = pos / 65535u;
    uint32_t frac = pos % 65535u;
    if (i0 > 31u) { i0 = 31u; frac = 0u; }
    int64_t d = ((int64_t)curve[i0 + 1u] - (int64_t)curve[i0]) * (int64_t)frac;
    int64_t v = (int64_t)curve[i0] + (d >= 0 ? (d + 32767) / 65535
                                             : (d - 32767) / 65535);
    if (v < 0) v = 0;
    if (v > 8192) v = 8192;
    uint64_t q = ((uint64_t)v * 65535u + 4096u) / 8192u;
    return (uint32_t)(q > 65535u ? 65535u : q);
}

static void check_route1_decode_and_lut(void)
{
    memset(&host_port, 0, sizeof(host_port));
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    settings[1] = FX_Z63_VIEW_ASSIST_ON;
    reset_va_cache();
    /* Native View Assist may be ON by default. It must not redirect LV until
     * the user has explicitly selected the extension row. */
    assert(fx_z63_view_assist_matrix_table() == 0u);
    assert(fx_z63_item51_select_view_assist(&host_port, FX_Z63_VIEW_ASSIST_ON));
    uint32_t len = 0u;
    char *cube = build_cube_text(17u, 5u, &len);
    assert(parse_mem(cube, len) == 0);
    free(cube);
    assert(fx_z63_item51_select_lut3d_for_log(&host_port, FX_Z63_LOG_NLOG, 0u) == 1);
    atomic_store_explicit(&host_port.item51.lut3d_route, FX_Z63_VA_MODE_BOTH,
                          memory_order_release);

    uint16_t decode_nlog[33];
    assert(fx_z63_view_assist_decode_curve33(FX_Z63_LOG_NLOG, decode_nlog) == 1);
    for (uint32_t i = 1u; i < 33u; i++)
        assert(decode_nlog[i] >= decode_nlog[i - 1u]);
    for (uint32_t type = FX_Z63_LOG_SLOG3; type < FX_Z63_LOG_COUNT; type++) {
        uint16_t decode_log[33];
        assert(fx_z63_view_assist_decode_curve33(type, decode_log) == 1);
        for (uint32_t i = 1u; i < 33u; i++)
            assert(decode_log[i] >= decode_log[i - 1u]);
        const uint16_t *table = type == FX_Z63_LOG_SLOG3 ?
            fx_z63_slog3_curve : fx_z63_log3g10_curve;
        /* Since ff32b910, table[228] sits at EXPEED 7 node 65535 (L=29.49),
         * whereas k_va_decode_curve[1/2] is normalised to [0, OETF(1.0)]
         * (Q15 S-Log3(1.0)=19531, Q15 Log3G10(1.0)=16169). Normalising
         * table[41] (node 416, L=0.1872) against OETF(1.0) checks the exact
         * Rec.709(0.1872) display mapping (~27408) rather than dividing by L=29.49. */
        uint32_t ref_one = type == FX_Z63_LOG_SLOG3 ? 19531u : 16169u;
        uint32_t enc18 = ((uint32_t)table[41] * 65535u + ref_one / 2u) / ref_one;
        uint32_t disp18 = eval_decode_points(decode_log, enc18);
        assert(disp18 > 27000u && disp18 < 27800u);
    }
    uint64_t mtab = fx_z63_view_assist_matrix_table();
    uint64_t atab = fx_z63_view_assist_curve_a_table();
    uint64_t ctab = fx_z63_view_assist_curve_table();
    assert(mtab && atab && ctab);
    const uint8_t *mrec = (const uint8_t *)(uintptr_t)
        *(const uint64_t *)(uintptr_t)mtab;
    const uint8_t *arec = (const uint8_t *)(uintptr_t)
        *(const uint64_t *)(uintptr_t)atab;
    const uint8_t *crec = (const uint8_t *)(uintptr_t)
        *(const uint64_t *)(uintptr_t)ctab;
    for (uint32_t i = 0u; i < 33u; i++)
        assert(rd16u(arec + 2u * i) == decode_nlog[i]);

    /* The old replay's placeholder mapped 0.50 scene to 0.875. The published
     * Nikon N-Log OETF maps 0.50 to 150*ln(0.50)+619 = 515 / 1023 = 0.503. */
    uint16_t nlog_half = (uint16_t)((515u * 65535u + 511u) / 1023u);
    uint16_t chain[3] = {0u, 0u, 0u};
    eval_native_va_chain(mrec, arec, crec, nlog_half, nlog_half, nlog_half,
                         chain);
    uint32_t y_chain = ((uint32_t)chain[0] + chain[1] + chain[2] + 1u) / 3u;
    assert(y_chain > 50000u && y_chain < 58000u);

    /* Reproduce the old 0.875 -> 0.947 bake only when the LUT receives raw
     * Log. That input is +3.7 stops above N-Log white, not a 50% scene. */
    uint16_t raw[3] = {0u, 0u, 0u};
    assert(fx_z63_lut3d_sample_q16(57344u, 57344u, 57344u, raw) == 1);
    uint32_t y_raw = ((uint32_t)raw[0] + raw[1] + raw[2] + 1u) / 3u;
    assert(y_raw > 61000u);
    assert(y_chain + 5000u < y_raw);

    assert(fx_z63_lut3d_apply_kind(&host_port,
                                   FX_Z63_LUT3D_KIND_PASSTHROUGH) == 0);
    reset_va_cache();
    atab = fx_z63_view_assist_curve_a_table();
    assert(atab != 0u);
    arec = (const uint8_t *)(uintptr_t)
        *(const uint64_t *)(uintptr_t)atab;
    for (uint32_t i = 0u; i < 33u; i++)
        assert(rd16u(arec + 2u * i) == i * 256u);
    assert(fx_z63_lut3d_apply_kind(&host_port,
                                   FX_Z63_LUT3D_KIND_CREATIVE) == 0);
    fx_z63_lut3d_clear();
}

static void check_va_four_modes(void)
{
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    settings[1] = FX_Z63_VIEW_ASSIST_OFF;
    reset_mock_log();
    reset_va_cache();
    g_dir_mode = 0u;
    memcpy(g_lut_open_path, "A:\\FENESTRA\\LUTS\\film.cube",
           sizeof("A:\\FENESTRA\\LUTS\\film.cube"));
    g_card_buf = build_cube_text(17u, 0u, &g_card_len);
    assert(fx_z63_lut3d_scan(&host_port) == 2);
    assert(fx_z63_lut3d_apply(&host_port, 0u) == 0);

    uint16_t rgb[3];
    assert(fx_z63_lut3d_apply_route(&host_port, FX_Z63_VA_MODE_OFF) == 0);
    /* OFF restores the user's explicit View Assist setting. */
    assert(settings[1] == FX_Z63_VIEW_ASSIST_OFF);
    assert(fx_z63_view_assist_curve_a_table() == 0u);
    assert(fx_z63_lut3d_preview_sample_q16(&host_port, 16384u, 16384u,
                                           16384u, rgb) == 0);
    assert(fx_z63_lut3d_record_sample_q16(&host_port, 16384u, 16384u,
                                          16384u, rgb) == 0);
    assert(mock_slots[7] == mock_slot_stock[7]);

    assert(fx_z63_lut3d_apply_route(&host_port, FX_Z63_VA_MODE_MONITOR) == 0);
    assert(settings[1] == FX_Z63_VIEW_ASSIST_ON);
    assert(fx_z63_view_assist_curve_a_table() != 0u);
    assert(fx_z63_lut3d_preview_sample_q16(&host_port, 16384u, 16384u,
                                           16384u, rgb) == 1);
    assert(fx_z63_lut3d_record_sample_q16(&host_port, 16384u, 16384u,
                                          16384u, rgb) == 0);
    assert(mock_slots[7] == mock_slot_stock[7]);

    assert(fx_z63_lut3d_apply_route(&host_port, FX_Z63_VA_MODE_BURN) == 0);
    assert(settings[1] == FX_Z63_VIEW_ASSIST_OFF);
    assert(fx_z63_view_assist_curve_a_table() == 0u);
    assert(fx_z63_lut3d_preview_sample_q16(&host_port, 16384u, 16384u,
                                           16384u, rgb) == 0);
    assert(fx_z63_lut3d_record_sample_q16(&host_port, 16384u, 16384u,
                                          16384u, rgb) == 1);
    assert(mock_slots[7] != mock_slot_stock[7]);

    assert(fx_z63_lut3d_apply_route(&host_port, FX_Z63_VA_MODE_BOTH) == 0);
    assert(settings[1] == FX_Z63_VIEW_ASSIST_ON);
    assert(fx_z63_view_assist_curve_a_table() != 0u);
    assert(fx_z63_lut3d_preview_sample_q16(&host_port, 16384u, 16384u,
                                           16384u, rgb) == 1);
    assert(fx_z63_lut3d_record_sample_q16(&host_port, 16384u, 16384u,
                                          16384u, rgb) == 1);
    assert(mock_slots[7] != mock_slot_stock[7]);
    assert(fx_z63_view_assist_lut_restore(&host_port) == 0);
    settings[1] = FX_Z63_VIEW_ASSIST_ON;
    assert(fx_z63_lut3d_apply_route(&host_port, FX_Z63_VA_MODE_MONITOR) == 0);
    assert(settings[1] == FX_Z63_VIEW_ASSIST_ON);
    assert(fx_z63_lut3d_apply_route(&host_port, FX_Z63_VA_MODE_BURN) == 0);
    assert(settings[1] == FX_Z63_VIEW_ASSIST_ON);
    assert(fx_z63_lut3d_apply_route(&host_port, FX_Z63_VA_MODE_OFF) == 0);
    assert(settings[1] == FX_Z63_VIEW_ASSIST_ON);
    free(g_card_buf);
    g_card_buf = NULL;
    g_card_len = 0u;
    fx_z63_lut3d_clear();
}

int main(void)
{
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_test_z63_movie_state = 0u;
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    reset_mock_log();
    reset_va_cache();
    settings[0] = FX_Z63_NLOG_NR_LOW;
    settings[1] = FX_Z63_VIEW_ASSIST_ON;
    check_lut_requests();
    check_route1_decode_and_lut();
    check_va_four_modes();
    memset(&host_port, 0, sizeof(host_port));
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    settings[1] = FX_Z63_VIEW_ASSIST_ON;
    reset_mock_log();
    reset_va_cache();

    uint32_t value = 0u;
    settings[0] = FX_Z63_NLOG_NR_NORMAL;
    FxZ63NlogNrPlan plan = nlog_plan(1u, FX_Z63_NLOG_NR_NORMAL);
    assert(z63_svc_nlog_nr_configure(&host_port, &plan) == FX_OK);
    assert(fx_z63_item51_nlog_nr(&host_port, &value) == 1 &&
           value == FX_Z63_NLOG_NR_NORMAL);
    assert(fx_z63_nlog_nr_r115(FX_Z63_NLOG_NR_TONE_H265) == 0u);
    assert(fx_z63_nlog_nr_r115(FX_Z63_NLOG_NR_TONE_PRORES) == 0u);
    assert(fx_z63_nlog_nr_r115(0x06000f3cu) == 1u);

    uint8_t frame[0x600];
    uint8_t snap[0x80];
    memset(frame, 0, sizeof(frame));
    memset(snap, 0, sizeof(snap));
    *(uint32_t *)(snap + 0x70u) = 2u;
    fx_z63_nlog_nr_frame_c((uint64_t)(uintptr_t)frame, (uint64_t)(uintptr_t)snap,
                           0x40000100u);
    assert(*(uint32_t *)(frame + 0x5c0u) == FX_Z63_NLOG_NR_NORMAL);
    assert(*(uint8_t *)(frame + 0x5bcu) == 1u);
    assert(z63_svc_nlog_nr_clear(&host_port) == FX_OK);
    assert(settings[0] == FX_Z63_NLOG_NR_LOW);

    assert(fx_z63_item51_apply_view_assist(&host_port, FX_Z63_VIEW_ASSIST_OFF) == 0);
    assert(settings[1] == FX_Z63_VIEW_ASSIST_OFF);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    assert(fx_z63_item51_select_log_type(&host_port, FX_Z63_LOG_SLOG3) == 1);
    assert(fx_z63_view_assist_matrix_table() == 0u);
    assert(fx_z63_view_assist_curve_table() == 0u);
    reset_va_cache();
    assert(fx_z63_view_assist_restore(&host_port) == 0);
    assert(settings[1] == FX_Z63_VIEW_ASSIST_ON);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    reset_va_cache();
    assert(fx_z63_item51_apply_view_assist(&host_port, FX_Z63_VIEW_ASSIST_ON) == 0);
    assert(settings[1] == FX_Z63_VIEW_ASSIST_ON);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    reset_va_cache();
    uint64_t slo3_m = fx_z63_view_assist_matrix_table();
    uint64_t slo3_c = fx_z63_view_assist_curve_table();
    assert(slo3_m != 0u);
    assert(slo3_c != 0u);
    assert(fx_z63_view_assist_matrix_table() == slo3_m);
    assert(fx_z63_view_assist_curve_table() == slo3_c);
    fx_test_z63_va_index = 2u;
    assert(fx_z63_view_assist_matrix_table() == 0u);
    assert(fx_z63_view_assist_curve_table() == 0u);
    fx_test_z63_va_index = 0u;
    fx_test_z63_va_variant = 2u;
    assert(fx_z63_view_assist_matrix_table() == 0u);
    assert(fx_z63_view_assist_curve_table() == 0u);
    reset_va_cache();
    assert(fx_z63_item51_select_log_type(&host_port, FX_Z63_LOG_LOG3G10) == 1);
    uint64_t lg10_m = fx_z63_view_assist_matrix_table();
    uint64_t lg10_c = fx_z63_view_assist_curve_table();
    assert(lg10_m == slo3_m + 0x20u);
    assert(lg10_c == slo3_c + 0x20u);
    assert(fx_z63_view_assist_matrix_table() == lg10_m);
    assert(fx_z63_item51_select_log_type(&host_port, FX_Z63_LOG_NLOG) == 1);
    assert(fx_z63_view_assist_matrix_table() == 0u);
    assert(fx_z63_view_assist_curve_table() == 0u);

    /* Runtime Log type apply/restore over the mocked C2.01 slots. */
    assert(fx_z63_item51_apply_log_type(&host_port, FX_Z63_LOG_SLOG3) == 0);
    assert(z63_log_type_detect_io(&mock_backend.log) == (int)Z63_LOG_TYPE_SLOG3);
    assert(color_tone_h265 == FX_Z63_LOG_TONE_NLOG);
    assert(fx_z63_item51_log_type(&host_port, &value) == 1 &&
           value == FX_Z63_LOG_SLOG3);
    assert(settings[1] == FX_Z63_VIEW_ASSIST_ON);
    assert(fx_z63_view_assist_matrix_table() == slo3_m);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    reset_va_cache();
    assert_seventh_slot(1, Z63_LOG_TYPE_SLOG3);
    assert_gamut_probe(1);
    assert_slot10_equivalence(1);
    assert_slot_stock_matches_image();
    assert(fx_z63_item51_apply_log_type(&host_port, FX_Z63_LOG_LOG3G10) == 0);
    assert(z63_log_type_detect_io(&mock_backend.log) == (int)Z63_LOG_TYPE_LOG3G10);
    assert(color_tone_h265 == FX_Z63_LOG_TONE_NLOG);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    reset_va_cache();
    assert_seventh_slot(0, Z63_LOG_TYPE_LOG3G10);
    assert_gamut_probe(0);
    assert_slot10_equivalence(0);
    color_tone_write_fail = 1u;
    assert(fx_z63_item51_apply_log_type(&host_port, FX_Z63_LOG_SLOG3) == -1);
    assert(color_tone_h265 == FX_Z63_LOG_TONE_NLOG);
    assert(z63_log_type_detect_io(&mock_backend.log) == (int)Z63_LOG_TYPE_LOG3G10);
    color_tone_write_fail = 0u;
    color_tone_read_fail = 1u;
    assert(fx_z63_item51_apply_log_type(&host_port, FX_Z63_LOG_SLOG3) == -1);
    assert(color_tone_h265 == FX_Z63_LOG_TONE_NLOG);
    assert(z63_log_type_detect_io(&mock_backend.log) == (int)Z63_LOG_TYPE_LOG3G10);
    color_tone_read_fail = 0u;
    color_tone_readback_bad = 1u;
    color_tone_reads = 0u;
    assert(fx_z63_item51_apply_log_type(&host_port, FX_Z63_LOG_SLOG3) == -1);
    assert(color_tone_h265 == FX_Z63_LOG_TONE_NLOG);
    assert(z63_log_type_detect_io(&mock_backend.log) == (int)Z63_LOG_TYPE_LOG3G10);
    color_tone_readback_bad = 0u;
    color_tone_reads = 0u;
    /* Custom Logs are H.265-only; ProRes and unknown formats must refuse
     * instead of leaving tone2 + SDR on the wire. */
    color_file_type = FX_Z63_LOG_FILE_PRORES;
    color_tone_prores = FX_Z63_LOG_TONE_NLOG;
    assert(fx_z63_item51_apply_log_type(&host_port, FX_Z63_LOG_SLOG3) == -1);
    assert(fx_z63_item51_log_last_error() == -7);
    assert(color_tone_prores == FX_Z63_LOG_TONE_NLOG);
    assert(z63_log_type_detect_io(&mock_backend.log) ==
           (int)Z63_LOG_TYPE_LOG3G10);
    assert(fx_z63_item51_log_type(&host_port, &value) == 1 &&
           value == FX_Z63_LOG_LOG3G10);
    color_file_type = 99u;
    assert(fx_z63_item51_apply_log_type(&host_port, FX_Z63_LOG_SLOG3) == -1);
    assert(fx_z63_item51_log_last_error() == -7);
    assert(z63_log_type_detect_io(&mock_backend.log) ==
           (int)Z63_LOG_TYPE_LOG3G10);
    color_file_type = FX_Z63_LOG_FILE_H265_10;
    assert(fx_z63_item51_log_restore(&host_port) == 0);
    assert(color_tone_h265 == FX_Z63_LOG_TONE_NLOG);
    /* The user's own SDR survives the feature going off. */
    color_tone_h265 = FX_Z63_LOG_TONE_SDR;
    assert(fx_z63_item51_log_restore(&host_port) == 0);
    assert(color_tone_h265 == FX_Z63_LOG_TONE_SDR);
    color_tone_h265 = FX_Z63_LOG_TONE_NLOG;
    assert(z63_log_type_detect_io(&mock_backend.log) == (int)Z63_LOG_TYPE_NLOG);
    /* back to stock: both caller memcpys are the stock bl memcpy again */
    assert(mock_slots[8] == 0x941467C3U && mock_slots[9] == 0x9414573BU);
    /* ...and the probe slot is the stock movk again, so the probe reports none */
    assert(mock_slots[10] == 0xB40000E0U && mock_slots[11] == 0xF81E0FFEU);
    assert(mock_slots[12] == 0xF2E0000DU);
    {
        z63_log_gamut_probe_t p;
        assert(z63_log_gamut_probe_io(&mock_backend.log, &p) == -1);
        assert(p.gamut[2u][0] == 1024);
    }
    assert(fx_z63_item51_apply_log_type(&host_port, FX_Z63_LOG_LOG3G10) == 0);
    assert(color_tone_h265 == FX_Z63_LOG_TONE_NLOG);
    reset_va_cache();
    uint32_t saved_slots[MOCK_SLOT_COUNT];
    memcpy(saved_slots, mock_slots, sizeof(saved_slots));
    mock_slots[7] ^= 0xFFFFFFFFu;
    assert(fx_z63_item51_apply_log_type(&host_port, FX_Z63_LOG_SLOG3) == -1);
    assert(fx_z63_item51_log_type(&host_port, &value) == 1 &&
           value == FX_Z63_LOG_LOG3G10);
    memcpy(mock_slots, saved_slots, sizeof(saved_slots));
    /* A slot write that reports success but does not stick must fail readback
     * and roll back both the custom-curve and normal Log apply. */
    uint8_t saved_caves[2][MOCK_CAVE_SIZE];
    memcpy(saved_caves, mock_cave, sizeof(saved_caves));
    uint16_t custom_curve[229];
    memcpy(custom_curve, fx_z63_slog3_curve, sizeof(custom_curve));
    custom_curve[0] ^= 1u;
    mock_slot_write_drop_va = mock_slot_va[7];
    assert(z63_log_type_apply_custom_curve_io(&mock_backend.log, custom_curve) ==
           Z63_LOG3G10_ERR_IO);
    mock_slot_write_drop_va = 0u;
    assert(z63_log_type_detect_io(&mock_backend.log) ==
           (int)Z63_LOG_TYPE_LOG3G10);
    for (uint32_t i = 0u; i < MOCK_SLOT_COUNT; i++)
        assert(mock_slots[i] == saved_slots[i]);
    for (uint32_t c = 0u; c < 2u; c++)
        for (uint32_t j = 0u; j < MOCK_CAVE_SIZE; j++)
            assert(mock_cave[c][j] == saved_caves[c][j]);
    mock_slot_write_drop_va = mock_slot_va[7];
    assert(fx_z63_item51_apply_log_type(&host_port, FX_Z63_LOG_SLOG3) == -1);
    mock_slot_write_drop_va = 0u;
    assert(fx_z63_item51_log_type(&host_port, &value) == 1 &&
           value == FX_Z63_LOG_LOG3G10);
    assert(z63_log_type_detect_io(&mock_backend.log) ==
           (int)Z63_LOG_TYPE_LOG3G10);
    for (uint32_t i = 0u; i < MOCK_SLOT_COUNT; i++)
        assert(mock_slots[i] == saved_slots[i]);
    for (uint32_t c = 0u; c < 2u; c++)
        for (uint32_t j = 0u; j < MOCK_CAVE_SIZE; j++)
            assert(mock_cave[c][j] == saved_caves[c][j]);
    /* XIP-unwritable pages fail the apply cleanly without changing selection. */
    mock_log_writable = 0;
    assert(fx_z63_item51_apply_log_type(&host_port, FX_Z63_LOG_SLOG3) == -1);
    assert(fx_z63_item51_log_type(&host_port, &value) == 1 &&
           value == FX_Z63_LOG_LOG3G10);
    assert(z63_log_type_detect_io(&mock_backend.log) == (int)Z63_LOG_TYPE_LOG3G10);
    mock_log_writable = 1;
    assert(fx_z63_item51_apply_log_type(&host_port, FX_Z63_LOG_NLOG) == 0);
    assert(z63_log_type_detect_io(&mock_backend.log) == 0);
    assert(fx_z63_item51_log_type(&host_port, &value) == 1 &&
           value == FX_Z63_LOG_NLOG);
    assert(fx_z63_view_assist_matrix_table() == 0u);
    assert(fx_z63_view_assist_curve_table() == 0u);
    for (uint32_t i = 0u; i < 2u; i++)
        for (uint32_t j = 0u; j < MOCK_CAVE_SIZE; j++)
            assert(mock_cave[i][j] == 0u);

    /* The plugin publishes active only for its admitted Log state. */
    assert(fx_z63_item51_select_log_type(&host_port, FX_Z63_LOG_SLOG3) == 1);
    plan = nlog_plan(0u, FX_Z63_NLOG_NR_HIGH);
    assert(z63_svc_nlog_nr_configure(&host_port, &plan) == FX_OK);
    assert(fx_z63_nlog_nr_r115(FX_Z63_NLOG_NR_TONE_H265) == 2u);
    assert(fx_z63_item51_apply_view_assist(&host_port, FX_Z63_VIEW_ASSIST_ON) == 0);
    assert(fx_z63_view_assist_matrix_table() != 0u);
    assert(fx_z63_item51_select_log_type(&host_port, FX_Z63_LOG_NLOG) == 1);
    settings[0] = FX_Z63_NLOG_NR_HIGH;
    plan = nlog_plan(1u, FX_Z63_NLOG_NR_HIGH);
    assert(z63_svc_nlog_nr_configure(&host_port, &plan) == FX_OK);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_OFF,
                          memory_order_release);
    assert(z63_svc_nlog_nr_clear(&host_port) == FX_OK);
    assert(fx_z63_nlog_nr_r115(FX_Z63_NLOG_NR_TONE_H265) == 2u);
    memset(frame, 0, sizeof(frame));
    fx_z63_nlog_nr_frame_c((uint64_t)(uintptr_t)frame, (uint64_t)(uintptr_t)snap,
                           0x40000100u);
    assert(*(uint32_t *)(frame + 0x5c0u) == 0u);
    assert(*(uint8_t *)(frame + 0x5bcu) == 0u);
    assert(fx_z63_view_assist_matrix_table() == 0u);
    assert(fx_z63_view_assist_curve_table() == 0u);
    assert(fx_z63_item51_apply_view_assist(&host_port, FX_Z63_VIEW_ASSIST_OFF) == -1);
    assert(fx_z63_item51_apply_log_type(&host_port, FX_Z63_LOG_LOG3G10) == -1);
    fx_test_z63_va_cache_byte = 0u;
    assert(fx_z63_item51_log_restore(&host_port) == 0);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    assert(fx_z63_view_assist_restore(&host_port) == 0);
    assert(settings[0] == FX_Z63_NLOG_NR_LOW);
    assert(settings[1] == FX_Z63_VIEW_ASSIST_ON);

    /* Feature gate OFF with master ON also keeps the stock consumer. */
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.allowed, 0u, memory_order_release);
    assert(fx_z63_nlog_nr_r115(FX_Z63_NLOG_NR_TONE_H265) == 2u);
    assert(fx_z63_view_assist_matrix_table() == 0u);
    assert(fx_z63_view_assist_curve_table() == 0u);
    assert(fx_z63_item51_apply_view_assist(&host_port, FX_Z63_VIEW_ASSIST_OFF) == -1);
    assert(fx_z63_item51_apply_log_type(&host_port, FX_Z63_LOG_SLOG3) == -1);

    /* View Assist follows the native key only after an explicit selection. */
    atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    assert(fx_z63_item51_select_log_type(&host_port, FX_Z63_LOG_SLOG3) == 1);
    atomic_store_explicit(&host_port.item51.view_assist_selected, 0u,
                          memory_order_release);
    settings[1] = FX_Z63_VIEW_ASSIST_ON;
    assert(fx_z63_view_assist_matrix_table() == 0u);
    assert(fx_z63_item51_apply_view_assist(&host_port, FX_Z63_VIEW_ASSIST_ON) == 0);
    assert(fx_z63_view_assist_matrix_table() != 0u);
    settings[1] = FX_Z63_VIEW_ASSIST_OFF;
    assert(fx_z63_view_assist_matrix_table() == 0u);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_OFF,
                          memory_order_release);
    settings[1] = FX_Z63_VIEW_ASSIST_ON;
    assert(fx_z63_view_assist_matrix_table() == 0u);

    static const char *const bad_cubes[] = {
        "LUT_3D_SIZE 16\n",
        "LUT_3D_SIZE 17\nDOMAIN_MIN 0.1 0 0\n",
        "LUT_3D_SIZE 17\nLUT_3D_SIZE 17\n",
        "LUT_3D_SIZE 17\n0 0 0\nLUT_3D_SIZE 17\n",
        "LUT_3D_SIZE 17\n0 0 0\n",
        "LUT_1D_SIZE 17\n",
        "LUT_3D_SIZE 17\nnan nan nan\n",
        "LUT_3D_SIZE 17\n1.1 0 0\n",
        "LUT_3D_SIZE 17\n-0.1 0 0\n",
        "LUT_3D_SIZE 17\n0.5 0.5\n",
    };
    for (uint32_t i = 0u; i < (uint32_t)(sizeof(bad_cubes) /
                                          sizeof(*bad_cubes)); i++) {
        assert(parse_mem(bad_cubes[i], (uint32_t)strlen(bad_cubes[i])) < 0);
        assert(!fx_z63_lut3d_active());
    }
    uint32_t len = 0u;
    char *cube = build_cube_text(17u, 1u, &len);
    assert(parse_mem(cube, len) == 0);
    assert(fx_z63_lut3d_active() && fx_z63_lut3d_size() == 17u);
    assert(fx_z63_lut3d_load_card("") == FX_Z63_LUT3D_ERR_FORMAT);
    uint16_t rgb[3] = {0u, 0u, 0u};
    assert(fx_z63_lut3d_sample_q16(16384u, 32768u, 49152u, rgb) == 1);
    assert(absdiff(rgb[0], 49151u) <= 2u);
    assert(absdiff(rgb[1], 32767u) <= 2u);
    assert(absdiff(rgb[2], 16383u) <= 2u);
    static const uint32_t strengths[4] = {100u, 75u, 50u, 25u};
    const uint16_t src[3] = {16384u, 32768u, 49152u};
    for (uint32_t s = 0u; s < 4u; s++) {
        uint32_t w = (strengths[s] * 32768u + 50u) / 100u;
        uint16_t mixed[3] = {0u, 0u, 0u};
        assert(fx_z63_lut3d_sample_mix_q16(src[0], src[1], src[2],
                                           strengths[s], mixed) == 1);
        for (uint32_t ch = 0u; ch < 3u; ch++) {
            uint32_t expect = (uint32_t)(
                ((uint64_t)rgb[ch] * w +
                 (uint64_t)src[ch] * (32768u - w) + 16384u) >> 15);
            assert((uint32_t)mixed[ch] == expect);
        }
    }
    uint16_t curve100[229];
    uint16_t curve50[229];
    assert(fx_z63_lut3d_resample_curve229_q15(100u, curve100) == 1);
    assert(fx_z63_lut3d_resample_curve229_q15(50u, curve50) == 1);
    for (uint32_t i = 0u; i < 229u; i++) {
        uint32_t ident = (i * 32767u + 114u) / 228u;
        uint32_t expect = (uint32_t)(
            ((uint64_t)curve100[i] * 16384u +
             (uint64_t)ident * 16384u + 16384u) >> 15);
        assert((uint32_t)curve50[i] == expect);
    }
    free(cube);

    cube = build_flat_cube(17u, "0.999999999 0.500000000 1.000000", &len);
    assert(parse_mem(cube, len) == 0);
    assert(fx_z63_lut3d_sample_q16(0u, 0u, 0u, rgb) == 1);
    assert(rgb[0] == 65535u && rgb[1] == 32768u && rgb[2] == 65535u);
    free(cube);

    uint64_t gen = fx_z63_lut3d_generation();
    cube = build_cube_text(33u, 2u, &len);
    assert(parse_mem(cube, len) == 0);
    assert(fx_z63_lut3d_active() && fx_z63_lut3d_size() == 33u);
    assert(fx_z63_lut3d_generation() > gen);
    assert(fx_z63_lut3d_sample_q16(16384u, 32768u, 49152u, rgb) == 1);
    assert(absdiff(rgb[0], 49152u) <= 3u);
    assert(absdiff(rgb[1], 16384u) <= 3u);
    assert(absdiff(rgb[2], 32768u) <= 3u);
    assert(fx_z63_lut3d_sample_q16(65535u, 0u, 0u, rgb) == 1);
    assert(rgb[0] == 0u && rgb[1] == 65535u && rgb[2] == 0u);
    assert(fx_z63_lut3d_sample_q16(0u, 65535u, 0u, rgb) == 1);
    assert(rgb[0] == 0u && rgb[1] == 0u && rgb[2] == 65535u);
    assert(fx_z63_lut3d_sample_q16(0u, 0u, 65535u, rgb) == 1);
    assert(rgb[0] == 65535u && rgb[1] == 0u && rgb[2] == 0u);

    uint32_t vlen = 0u;
    char *variant = build_variant(cube, len, "\r\n", 1u, &vlen);
    assert(parse_mem(variant, vlen) == 0);
    assert(fx_z63_lut3d_active() && fx_z63_lut3d_size() == 33u);
    assert(fx_z63_lut3d_sample_q16(65535u, 0u, 0u, rgb) == 1);
    assert(rgb[0] == 0u && rgb[1] == 65535u && rgb[2] == 0u);
    free(variant);
    variant = build_variant(cube, len, "\r", 0u, &vlen);
    assert(parse_mem(variant, vlen) == 0);
    assert(fx_z63_lut3d_active() && fx_z63_lut3d_size() == 33u);
    assert(fx_z63_lut3d_sample_q16(0u, 0u, 65535u, rgb) == 1);
    assert(rgb[0] == 65535u && rgb[1] == 0u && rgb[2] == 0u);
    free(variant);
    free(cube);

    /* Tetrahedral interpolation is exact on the max() tetrahedron where
     * trilinear interpolation is not. */
    cube = build_cube_text(17u, 3u, &len);
    assert(parse_mem(cube, len) == 0);
    assert(fx_z63_lut3d_sample_q16(3277u, 2048u, 819u, rgb) == 1);
    assert(absdiff(rgb[0], 3277u) <= 3u);
    assert(rgb[0] == rgb[1] && rgb[1] == rgb[2]);
    free(cube);

    /* Resample a separable linear color-matrix LUT into the native View
     * Assist matrix + curve A/B coefficient records. */
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.view_assist, FX_Z63_VIEW_ASSIST_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.view_assist_selected, 1u,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.log_type, FX_Z63_LOG_NLOG,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.log_type_selected, 0u,
                          memory_order_release);
    reset_va_cache();
    cube = build_cube_text(17u, 4u, &len);
    assert(parse_mem(cube, len) == 0);
    uint64_t mtab = fx_z63_view_assist_matrix_table();
    uint64_t ctab = fx_z63_view_assist_curve_table();
    uint64_t atab = fx_z63_view_assist_curve_a_table();
    assert(mtab != 0u && ctab != 0u && atab != 0u);
    const uint8_t *mrec = (const uint8_t *)(uintptr_t)
        *(const uint64_t *)(uintptr_t)mtab;
    const uint8_t *crec = (const uint8_t *)(uintptr_t)
        *(const uint64_t *)(uintptr_t)ctab;
    const uint8_t *arec = (const uint8_t *)(uintptr_t)
        *(const uint64_t *)(uintptr_t)atab;
    assert(mrec[0] == 1u && mrec[1] == 1u);
    static const int16_t expect_m[9] = {
        768, 256, 0, 256, 768, 0, 0, 256, 768,
    };
    for (uint32_t k = 0u; k < 9u; k++) {
        int32_t diff = (int32_t)rd16s(mrec + 2u + 2u * k) - expect_m[k];
        assert(diff >= -2 && diff <= 2);
    }
    uint16_t decode_nlog[33];
    assert(fx_z63_view_assist_decode_curve33(FX_Z63_LOG_NLOG, decode_nlog) == 1);
    for (uint32_t i = 0u; i < 33u; i++) {
        assert(absdiff(rd16u(crec + 2u * i), i * 256u) <= 2u);
        assert(rd16u(arec + 2u * i) == decode_nlog[i]);
    }
    assert(rd16u(crec + 0x42u) == 0x0002u);
    assert(rd16u(crec + 0x42u + 60u) == 0x1e00u);
    assert(rd16u(arec + 0x42u) == 0x0020u);
    assert(rd16u(arec + 0x42u + 60u) == 0x03e0u);
    static const uint16_t points[3][3] = {
        {16384u, 32768u, 49152u},
        {52428u, 13107u, 6553u},
        {65535u, 0u, 0u},
    };
    for (uint32_t p = 0u; p < 3u; p++) {
        uint16_t nat[3] = {0u, 0u, 0u};
        eval_native_va(mrec, crec, points[p][0], points[p][1],
                       points[p][2], nat);
        assert(fx_z63_lut3d_sample_q16(points[p][0], points[p][1],
                                       points[p][2], rgb) == 1);
        for (uint32_t ch = 0u; ch < 3u; ch++)
            assert(absdiff(nat[ch], rgb[ch]) <= 30u);
    }
    atomic_store_explicit(&host_port.item51.lut3d_strength,
                          FX_Z63_LUT3D_STRENGTH_50, memory_order_release);
    mtab = fx_z63_view_assist_matrix_table();
    assert(mtab != 0u);
    mrec = (const uint8_t *)(uintptr_t)*(const uint64_t *)(uintptr_t)mtab;
    static const int16_t expect_m50[9] = {
        896, 128, 0, 128, 896, 0, 0, 128, 896,
    };
    for (uint32_t k = 0u; k < 9u; k++) {
        int32_t diff = (int32_t)rd16s(mrec + 2u + 2u * k) - expect_m50[k];
        assert(diff >= -1 && diff <= 1);
    }
    atomic_store_explicit(&host_port.item51.lut3d_strength,
                          FX_Z63_LUT3D_STRENGTH_100, memory_order_release);
    reset_va_cache();
    mtab = fx_z63_view_assist_matrix_table();
    assert(mtab != 0u);
    mrec = (const uint8_t *)(uintptr_t)*(const uint64_t *)(uintptr_t)mtab;
    atomic_store_explicit(&host_port.item51.log_type, FX_Z63_LOG_SLOG3,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.log_type_selected, 1u,
                          memory_order_release);
    uint64_t mtab_s = fx_z63_view_assist_matrix_table();
    assert(mtab_s != 0u);
    uint64_t atab_s = fx_z63_view_assist_curve_a_table();
    assert(atab_s != 0u);
    const uint8_t *arec_s = (const uint8_t *)(uintptr_t)
        *(const uint64_t *)(uintptr_t)atab_s;
    uint16_t decode_slog3[33];
    assert(fx_z63_view_assist_decode_curve33(FX_Z63_LOG_SLOG3,
                                             decode_slog3) == 1);
    for (uint32_t i = 0u; i < 33u; i++)
        assert(rd16u(arec_s + 2u * i) == decode_slog3[i]);
    atomic_store_explicit(&host_port.item51.log_type, FX_Z63_LOG_NLOG,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.log_type_selected, 0u,
                          memory_order_release);
    free(cube);
    cube = build_cube_text(17u, 1u, &len);
    assert(parse_mem(cube, len) == 0);
    atomic_store_explicit(&host_port.item51.lut3d_strength,
                          FX_Z63_LUT3D_STRENGTH_100, memory_order_release);
    ctab = fx_z63_view_assist_curve_table();
    assert(ctab != 0u);
    const uint8_t *c100 = (const uint8_t *)(uintptr_t)
        *(const uint64_t *)(uintptr_t)ctab;
    uint16_t curve100_copy[33];
    for (uint32_t i = 0u; i < 33u; i++)
        curve100_copy[i] = rd16u(c100 + 2u * i);
    atomic_store_explicit(&host_port.item51.lut3d_strength,
                          FX_Z63_LUT3D_STRENGTH_25, memory_order_release);
    ctab = fx_z63_view_assist_curve_table();
    assert(ctab != 0u);
    const uint8_t *c25 = (const uint8_t *)(uintptr_t)
        *(const uint64_t *)(uintptr_t)ctab;
    for (uint32_t i = 0u; i < 33u; i++) {
        uint32_t expect = (uint32_t)(
            ((uint64_t)curve100_copy[i] * 8192u +
             (uint64_t)(i * 256u) * 24576u + 16384u) >> 15);
        assert((uint32_t)rd16u(c25 + 2u * i) == expect);
    }
    atomic_store_explicit(&host_port.item51.lut3d_strength,
                          FX_Z63_LUT3D_STRENGTH_100, memory_order_release);
    free(cube);
    fx_z63_lut3d_clear();
    assert(fx_z63_view_assist_matrix_table() == 0u);
    assert(fx_z63_view_assist_curve_a_table() == 0u);
    assert(fx_z63_view_assist_curve_table() == 0u);

    /* Card enumeration, runtime apply, master fallback and corrupt-file
     * fail-closed behavior. */
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.lut3d_selected, 0u, memory_order_release);
    assert(fx_z63_lut3d_scan(&host_port) == 2);
    assert(strcmp(fx_z63_lut3d_slot_name(&host_port, 0u), "film.cube") == 0);
    assert(strcmp(fx_z63_lut3d_slot_name(&host_port, 1u), "my look.cube") == 0);
    assert(fx_z63_lut3d_slot_name(&host_port, 2u)[0] == '\0');
    g_card_buf = build_cube_text(17u, 0u, &g_card_len);
    fx_test_z63_va_cache_byte = 0u;
    assert(fx_z63_lut3d_apply(&host_port, 0u) == 0);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    assert(mock_slots[7] != mock_slot_stock[7]);
    assert(mock_cave[1][0x600u + 2u * 100u] != 0u);
    assert(z63_log_type_detect_io(&mock_backend.log) == -1);
    uint32_t lut_slot = FX_Z63_LUT3D_OFF;
    assert(fx_z63_item51_lut3d_slot(&host_port, &lut_slot) == 1 && lut_slot == 0u);
    assert(fx_z63_lut3d_pipeline_sample_q16(&host_port, 16384u, 32768u, 49152u,
                                            rgb) == 1);
    assert(absdiff(rgb[0], 16384u) <= 2u);
    assert(absdiff(rgb[1], 32768u) <= 2u);
    assert(absdiff(rgb[2], 49152u) <= 2u);
    uint16_t pout[3] = {0u, 0u, 0u};
    uint16_t rout[3] = {0u, 0u, 0u};
    assert(fx_z63_lut3d_preview_sample_q16(&host_port, 16384u, 32768u,
                                           49152u, pout) == 1);
    assert(fx_z63_lut3d_record_sample_q16(&host_port, 16384u, 32768u,
                                          49152u, rout) == 1);
    assert(pout[0] == rgb[0] && pout[1] == rgb[1] && pout[2] == rgb[2]);
    assert(rout[0] == rgb[0] && rout[1] == rgb[1] && rout[2] == rgb[2]);
    uint32_t route_value = 99u;
    fx_test_z63_va_cache_byte = 0u;
    assert(fx_z63_lut3d_apply_route(&host_port, FX_Z63_LUT3D_ROUTE_MONITOR) == 0);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    assert(fx_z63_item51_lut3d_route(&host_port, &route_value) == 1 &&
           route_value == FX_Z63_LUT3D_ROUTE_MONITOR);
    for (uint32_t i = 0u; i < MOCK_SLOT_COUNT; i++)
        assert(mock_slots[i] == mock_slot_stock[i]);
    for (uint32_t i = 0u; i < 2u; i++)
        for (uint32_t j = 0u; j < MOCK_CAVE_SIZE; j++)
            assert(mock_cave[i][j] == 0u);
    assert(fx_z63_lut3d_pipeline_sample_q16(&host_port, 16384u, 32768u, 49152u,
                                            rgb) == 1);
    fx_test_z63_va_cache_byte = 0u;
    assert(fx_z63_lut3d_apply_route(&host_port, FX_Z63_LUT3D_ROUTE_DUAL) == 0);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    assert(mock_slots[7] != mock_slot_stock[7]);
    assert(mock_cave[1][0x600u + 2u * 100u] != 0u);
    uint32_t strength_value = 0u;
    fx_test_z63_va_cache_byte = 0u;
    assert(fx_z63_lut3d_apply_strength(&host_port, FX_Z63_LUT3D_STRENGTH_50) == 0);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    assert(fx_z63_item51_lut3d_strength(&host_port, &strength_value) == 1 &&
           strength_value == FX_Z63_LUT3D_STRENGTH_50);
    assert(fx_z63_lut3d_pipeline_sample_q16(&host_port, 16384u, 32768u, 49152u,
                                            rgb) == 1);
    assert(absdiff(rgb[0], 16384u) <= 3u);
    assert(absdiff(rgb[1], 32768u) <= 3u);
    assert(absdiff(rgb[2], 49152u) <= 3u);
    fx_test_z63_va_cache_byte = 0u;
    assert(fx_z63_lut3d_apply_strength(&host_port, FX_Z63_LUT3D_STRENGTH_100) == 0);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    fx_test_z63_va_cache_byte = 0u;
    assert(fx_z63_lut3d_restore(&host_port) == 0);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    assert(!fx_z63_lut3d_active());
    for (uint32_t i = 0u; i < MOCK_SLOT_COUNT; i++)
        assert(mock_slots[i] == mock_slot_stock[i]);
    for (uint32_t i = 0u; i < 2u; i++)
        for (uint32_t j = 0u; j < MOCK_CAVE_SIZE; j++)
            assert(mock_cave[i][j] == 0u);
    assert(fx_z63_lut3d_pipeline_sample_q16(&host_port, 16384u, 32768u, 49152u,
                                            rgb) == 0);
    assert(fx_z63_item51_lut3d_slot(&host_port, &lut_slot) == 0);
    fx_test_z63_va_cache_byte = 0u;
    assert(fx_z63_lut3d_apply(&host_port, 0u) == 0);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    assert(fx_z63_lut3d_pipeline_sample_q16(&host_port, 16384u, 32768u, 49152u,
                                            rgb) == 1);
    /* Re-applying a different LUT updates the View Assist tables in place
     * and invalidates the stock upload cache without rescanning or reboot. */
    atomic_store_explicit(&host_port.item51.view_assist, FX_Z63_VIEW_ASSIST_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.view_assist_selected, 1u,
                          memory_order_release);
    uint64_t va_m0 = fx_z63_view_assist_matrix_table();
    uint64_t va_a0 = fx_z63_view_assist_curve_a_table();
    uint64_t va_c0 = fx_z63_view_assist_curve_table();
    assert(va_m0 != 0u && va_a0 != 0u && va_c0 != 0u);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    const int16_t va_first0 = rd16s((const uint8_t *)(uintptr_t)
        *(const uint64_t *)(uintptr_t)va_m0 + 2u);
    free(g_card_buf);
    g_card_buf = build_cube_text(17u, 4u, &g_card_len);
    fx_test_z63_va_cache_byte = 0u;
    assert(fx_z63_lut3d_apply(&host_port, 0u) == 0);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    uint64_t va_m1 = fx_z63_view_assist_matrix_table();
    uint64_t va_a1 = fx_z63_view_assist_curve_a_table();
    uint64_t va_c1 = fx_z63_view_assist_curve_table();
    assert(va_m1 != 0u && va_a1 != 0u && va_c1 != 0u);
    const int16_t va_first1 = rd16s((const uint8_t *)(uintptr_t)
        *(const uint64_t *)(uintptr_t)va_m1 + 2u);
    assert(va_first1 != va_first0);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_OFF,
                          memory_order_release);
    assert(fx_z63_lut3d_pipeline_sample_q16(&host_port, 16384u, 32768u, 49152u,
                                            rgb) == 0);
    assert(fx_z63_lut3d_apply(&host_port, 0u) == -1);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    g_card_buf[0] = 'X';
    fx_test_z63_va_cache_byte = 0u;
    assert(fx_z63_lut3d_apply(&host_port, 0u) == -1);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    assert(!fx_z63_lut3d_active());
    assert(fx_z63_item51_lut3d_slot(&host_port, &lut_slot) == 1 &&
           lut_slot == 0u);
    fx_test_z63_va_cache_byte = 0u;
    assert(fx_z63_lut3d_apply(&host_port, FX_Z63_LUT3D_OFF) == 0);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    for (uint32_t i = 0u; i < MOCK_SLOT_COUNT; i++)
        assert(mock_slots[i] == mock_slot_stock[i]);
    free(g_card_buf);
    g_card_buf = build_cube_text(17u, 0u, &g_card_len);
    fx_test_z63_va_cache_byte = 0u;
    assert(fx_z63_lut3d_apply(&host_port, 0u) == 0);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    assert(fx_z63_lut3d_active());
    g_dir_mode = 1u;
    fx_test_z63_va_cache_byte = 0u;
    assert(fx_z63_lut3d_scan(&host_port) == 3);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    assert(strcmp(fx_z63_lut3d_slot_name(&host_port, 0u), "alpha.cube") == 0);
    assert(strcmp(fx_z63_lut3d_slot_name(&host_port, 1u), "beta.cube") == 0);
    assert(strcmp(fx_z63_lut3d_slot_name(&host_port, 2u), "zeta.cube") == 0);
    assert(fx_z63_lut3d_slot_name(&host_port, 3u)[0] == '\0');
    assert(!fx_z63_lut3d_active());
    assert(fx_z63_lut3d_pipeline_sample_q16(&host_port, 16384u, 32768u,
                                            49152u, rgb) == 0);
    free(g_card_buf);
    g_card_buf = NULL;
    g_card_len = 0u;

    /* Keep the first four sorted names from six production .cube files. */
    assert(FX_Z63_LUT3D_SLOTS == 4u);
    g_dir_mode = 2u;
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    assert(fx_z63_lut3d_scan(&host_port) == 6);
    assert(fx_z63_lut3d_page_count(&host_port) == 2u);
    assert(strcmp(fx_z63_lut3d_file_name(&host_port, 4u), "teal_orange.cube") == 0);
    assert(strcmp(fx_z63_lut3d_file_name(&host_port, 5u), "warm_film.cube") == 0);
    assert(strcmp(fx_z63_lut3d_slot_name(&host_port, 0u), "bw_contrast.cube") == 0);
    assert(strcmp(fx_z63_lut3d_slot_name(&host_port, 1u), "hncs_natural.cube") == 0);
    assert(strcmp(fx_z63_lut3d_slot_name(&host_port, 2u), "jp_teal_gray.cube") == 0);
    assert(strcmp(fx_z63_lut3d_slot_name(&host_port, 3u), "retro_nc_film.cube") == 0);
    assert(fx_z63_lut3d_slot_name(&host_port, 4u)[0] == '\0');
    fx_z63_lut3d_page_step(&host_port, 1);
    assert(fx_z63_lut3d_page(&host_port) == 1u);
    fx_z63_lut3d_page_step(&host_port, 1);
    assert(fx_z63_lut3d_page(&host_port) == 0u);
    fx_z63_lut3d_page_step(&host_port, -1);
    assert(fx_z63_lut3d_page(&host_port) == 1u);
    fx_z63_lut3d_page_step(&host_port, -1);
    assert(fx_z63_lut3d_page(&host_port) == 0u);

    /* All 9 sorted names are retained across pages; legacy slot_name keeps first 4. */
    g_dir_mode = 4u;
    assert(fx_z63_lut3d_scan(&host_port) == 9);
    assert(fx_z63_lut3d_page_count(&host_port) == 3u);
    for (uint32_t i = 0u; i < 4u; i++) {
        char want[8];
        want[0] = 's';
        want[1] = (char)('1' + i);
        want[2] = '.';
        memcpy(want + 3u, "cube", 5u);
        assert(strcmp(fx_z63_lut3d_slot_name(&host_port, i), want) == 0);
    }
    assert(fx_z63_lut3d_slot_name(&host_port, 4u)[0] == '\0');
    assert(fx_z63_lut3d_apply(&host_port, 9u) == -1);

    /* .cub (8.3 SFN and LFN) is accepted, sorted, applied and persisted. */
    g_dir_mode = 3u;
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    assert(fx_z63_lut3d_scan(&host_port) == 7);
    static const char *const cub_names[4] = {
        "bwctrst.cub", "hncsnat.cub", "jpteal.cub", "my_look.cub",
    };
    for (uint32_t i = 0u; i < 4u; i++)
        assert(strcmp(fx_z63_lut3d_slot_name(&host_port, i), cub_names[i]) == 0);
    assert(fx_z63_lut3d_slot_name(&host_port, 4u)[0] == '\0');
    g_card_buf = build_cube_text(17u, 0u, &g_card_len);
    memcpy(g_lut_open_path, "A:\\FENESTRA\\LUTS\\my_look.cub",
           sizeof("A:\\FENESTRA\\LUTS\\my_look.cub"));
    reset_mock_log();
    reset_va_cache();
    uint32_t cub_slot = FX_Z63_LUT3D_OFF;
    assert(fx_z63_lut3d_apply(&host_port, 3u) == 0);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    assert(fx_z63_lut3d_active());
    assert(fx_z63_item51_lut3d_slot(&host_port, &cub_slot) == 1 && cub_slot == 3u);
    assert(strcmp((const char *)(g_cfg_buf + 20u), "my_look.cub") == 0);
    make_cfg_record(g_cfg_buf, "my_look.cub", FX_Z63_LUT3D_STRENGTH_75,
                    FX_Z63_LUT3D_ROUTE_DUAL);
    g_cfg_len = FX_Z63_LUT3D_CFG_BYTES;
    g_cfg_present = 1u;
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    reset_mock_log();
    reset_va_cache();
    assert(fx_z63_lut3d_config_boot(&host_port) == 0);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    assert(fx_z63_lut3d_active());
    assert(fx_z63_item51_lut3d_slot(&host_port, &cub_slot) == 1 && cub_slot == 3u);
    assert(strcmp(fx_z63_lut3d_slot_name(&host_port, 3u), "my_look.cub") == 0);
    memcpy(g_lut_open_path, "A:\\FENESTRA\\LUTS\\film.cube",
           sizeof("A:\\FENESTRA\\LUTS\\film.cube"));
    free(g_card_buf);
    g_card_buf = NULL;
    g_card_len = 0u;
    g_dir_mode = 0u;

    /* Strict SFN boundaries: a 13-char short entry, wrong suffix and bare
     * ".cub" consume no slot; "A.CUB" and max-length "ABCDEFGH.CUB" survive
     * while a fifth valid entry is dropped at the fixed 4-slot limit. */
    g_dir_mode = 5u;
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    assert(fx_z63_lut3d_scan(&host_port) == 9);
    static const char *const short_cub_names[4] = {
        "a.cub", "abcdefgh.cub", "b1.cub", "b2.cub",
    };
    for (uint32_t i = 0u; i < 4u; i++)
        assert(strcmp(fx_z63_lut3d_slot_name(&host_port, i),
                      short_cub_names[i]) == 0);
    assert(fx_z63_lut3d_slot_name(&host_port, 4u)[0] == '\0');
    g_card_buf = build_cube_text(17u, 0u, &g_card_len);
    memcpy(g_lut_open_path, "A:\\FENESTRA\\LUTS\\abcdefgh.cub",
           sizeof("A:\\FENESTRA\\LUTS\\abcdefgh.cub"));
    reset_mock_log();
    reset_va_cache();
    assert(fx_z63_lut3d_apply(&host_port, 1u) == 0);
    assert(fx_z63_lut3d_active());
    assert(strcmp((const char *)(g_cfg_buf + 20u), "abcdefgh.cub") == 0);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    memcpy(g_lut_open_path, "A:\\FENESTRA\\LUTS\\film.cube",
           sizeof("A:\\FENESTRA\\LUTS\\film.cube"));
    free(g_card_buf);
    g_card_buf = NULL;
    g_card_len = 0u;
    g_dir_mode = 0u;

    /* LUT.CFG persistence: save on selection/strength/route, restore at
     * boot, and fail closed to stock + zero caves on corruption. */
    g_dir_mode = 0u;
    g_card_buf = build_cube_text(17u, 0u, &g_card_len);
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    settings[1] = FX_Z63_VIEW_ASSIST_ON;
    reset_mock_log();
    reset_va_cache();
    g_cfg_present = 0u;
    g_cfg_len = 0u;
    g_cfg_pos = 0u;
    g_cfg_writes = 0u;
    assert(fx_z63_lut3d_scan(&host_port) == 2);
    assert(fx_z63_lut3d_apply(&host_port, 0u) == 0);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    assert(g_cfg_present && g_cfg_len == FX_Z63_LUT3D_CFG_BYTES);
    assert(g_cfg_open_flags == 0x301u);
    assert(memcmp(g_cfg_buf, "FXLUT3\0\0", 8u) == 0);
    assert(rd32u(g_cfg_buf + 8u) == FX_Z63_LUT3D_STRENGTH_100);
    assert(rd32u(g_cfg_buf + 12u) == FX_Z63_LUT3D_ROUTE_DUAL);
    assert(strcmp((const char *)(g_cfg_buf + 20u), "film.cube") == 0);
    uint8_t name_digest[32];
    fx_sha256(g_cfg_buf + 20u,
              FX_Z63_LOG_COUNT * FX_Z63_LUT3D_CFG_NAME_MAX, name_digest);
    const uint32_t digest_off =
        20u + FX_Z63_LOG_COUNT * FX_Z63_LUT3D_CFG_NAME_MAX;
    assert(memcmp(g_cfg_buf + digest_off, name_digest,
                  sizeof(name_digest)) == 0);
    assert(rd32u(g_cfg_buf + digest_off + 32u) ==
           test_crc32(g_cfg_buf, digest_off + 32u));
    fx_test_z63_va_cache_byte = 0u;
    assert(fx_z63_lut3d_apply_strength(&host_port,
                                       FX_Z63_LUT3D_STRENGTH_75) == 0);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    fx_test_z63_va_cache_byte = 0u;
    assert(fx_z63_lut3d_apply_route(&host_port,
                                    FX_Z63_LUT3D_ROUTE_MONITOR) == 0);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    assert(rd32u(g_cfg_buf + 8u) == FX_Z63_LUT3D_STRENGTH_75);
    assert(rd32u(g_cfg_buf + 12u) == FX_Z63_LUT3D_ROUTE_MONITOR);
    assert(rd32u(g_cfg_buf + digest_off + 32u) ==
           test_crc32(g_cfg_buf, digest_off + 32u));

    /* FXLUT3 round-trip carries three 64-byte Log names and a per-Log
     * passthrough bitmap in the reserved word. */
    assert(fx_z63_item51_select_lut3d_for_log(&host_port, FX_Z63_LOG_SLOG3, 1u) == 1);
    assert(fx_z63_item51_select_lut3d_for_log(&host_port, FX_Z63_LOG_LOG3G10, 1u) == 1);
    atomic_store_explicit(&host_port.item51.lut3d_kind_mask, UINT32_C(2),
                          memory_order_release);
    assert(fx_z63_lut3d_config_save(&host_port) == 0);
    assert(strcmp((const char *)(g_cfg_buf + 20u), "film.cube") == 0);
    assert(strcmp((const char *)(g_cfg_buf + 84u), "my look.cube") == 0);
    assert(strcmp((const char *)(g_cfg_buf + 148u), "my look.cube") == 0);
    assert(rd32u(g_cfg_buf + 16u) == 2u);
    uint32_t multi_writes = g_cfg_writes;
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    reset_mock_log();
    reset_va_cache();
    assert(fx_z63_lut3d_config_boot(&host_port) == 0);
    assert(g_cfg_writes == multi_writes);
    for (uint32_t log = 0u; log < FX_Z63_LOG_COUNT; log++) {
        value = 0u;
        assert(fx_z63_item51_lut3d_slot_for_log(&host_port, log, &value) == 1);
        assert(value == (log == FX_Z63_LOG_NLOG ? 0u : 1u));
    }
    assert(fx_z63_item51_lut3d_kind(&host_port, &value) == 1 &&
           value == FX_Z63_LUT3D_KIND_CREATIVE);
    atomic_store_explicit(&host_port.item51.log_type, FX_Z63_LOG_SLOG3,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.log_type_selected, 1u,
                          memory_order_release);
    assert(fx_z63_item51_lut3d_kind(&host_port, &value) == 1 &&
           value == FX_Z63_LUT3D_KIND_PASSTHROUGH);

    /* Legacy FXLUT1 (88 B) migrates into the currently selected Log slot,
     * maps legacy route 0 -> MONITOR, and is overwritten as 248 B FXLUT3. */
    make_cfg_v1_record(g_cfg_buf, "my look.cube", FX_Z63_LUT3D_STRENGTH_75,
                       0u);
    g_cfg_len = FX_Z63_LUT3D_CFG_V1_BYTES;
    g_cfg_present = 1u;
    uint32_t legacy_writes = g_cfg_writes;
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.log_type, FX_Z63_LOG_SLOG3,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.log_type_selected, 1u,
                          memory_order_release);
    memcpy(g_lut_open_path, "A:\\FENESTRA\\LUTS\\my look.cube",
           sizeof("A:\\FENESTRA\\LUTS\\my look.cube"));
    reset_mock_log();
    reset_va_cache();
    assert(fx_z63_lut3d_config_boot(&host_port) == 0);
    assert(g_cfg_writes == legacy_writes + 1u);
    assert(g_cfg_open_flags == 0x301u);
    assert(g_cfg_len == FX_Z63_LUT3D_CFG_BYTES);
    assert(memcmp(g_cfg_buf, "FXLUT3\0\0", 8u) == 0);
    assert(rd32u(g_cfg_buf + 12u) == FX_Z63_VA_MODE_MONITOR);
    assert(g_cfg_buf[20] == 0u);
    assert(strcmp((const char *)(g_cfg_buf + 84u), "my look.cube") == 0);
    assert(g_cfg_buf[148] == 0u);
    assert(rd32u(g_cfg_buf + digest_off + 32u) ==
           test_crc32(g_cfg_buf, digest_off + 32u));
    assert(fx_z63_lut3d_active());
    value = 0u;
    assert(fx_z63_item51_lut3d_slot(&host_port, &value) == 1 && value == 1u);
    assert(fx_z63_item51_lut3d_route(&host_port, &value) == 1 &&
           value == FX_Z63_VA_MODE_MONITOR);
    memcpy(g_lut_open_path, "A:\\FENESTRA\\LUTS\\film.cube",
           sizeof("A:\\FENESTRA\\LUTS\\film.cube"));

    /* Boot restore in dual mode: reload LUT, apply strength/route, rebuild
     * the record cave. */
    make_cfg_record(g_cfg_buf, "film.cube", FX_Z63_LUT3D_STRENGTH_75,
                    FX_Z63_LUT3D_ROUTE_DUAL);
    g_cfg_len = FX_Z63_LUT3D_CFG_BYTES;
    g_cfg_present = 1u;
    uint32_t writes_before = g_cfg_writes;
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    reset_mock_log();
    reset_va_cache();
    assert(fx_z63_lut3d_config_boot(&host_port) == 0);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    value = 0u;
    assert(fx_z63_lut3d_active());
    assert(fx_z63_item51_lut3d_slot(&host_port, &value) == 1 && value == 0u);
    assert(strcmp(fx_z63_lut3d_slot_name(&host_port, 0u), "film.cube") == 0);
    assert(fx_z63_item51_lut3d_strength(&host_port, &value) == 1 &&
           value == FX_Z63_LUT3D_STRENGTH_75);
    assert(fx_z63_item51_lut3d_route(&host_port, &value) == 1 &&
           value == FX_Z63_LUT3D_ROUTE_DUAL);
    assert(mock_cave[1][0x600u + 2u * 100u] != 0u);
    assert(g_cfg_writes == writes_before);

    /* Boot restore in monitor-only mode keeps the record cave stock. */
    make_cfg_record(g_cfg_buf, "film.cube", FX_Z63_LUT3D_STRENGTH_50,
                    FX_Z63_LUT3D_ROUTE_MONITOR);
    g_cfg_len = FX_Z63_LUT3D_CFG_BYTES;
    g_cfg_present = 1u;
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    reset_mock_log();
    reset_va_cache();
    assert(fx_z63_lut3d_config_boot(&host_port) == 0);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    assert(fx_z63_lut3d_active());
    assert(fx_z63_item51_lut3d_slot(&host_port, &value) == 1 && value == 0u);
    assert(fx_z63_item51_lut3d_strength(&host_port, &value) == 1 &&
           value == FX_Z63_LUT3D_STRENGTH_50);
    assert(fx_z63_item51_lut3d_route(&host_port, &value) == 1 &&
           value == FX_Z63_LUT3D_ROUTE_MONITOR);
    for (uint32_t i = 0u; i < MOCK_SLOT_COUNT; i++)
        assert(mock_slots[i] == mock_slot_stock[i]);
    for (uint32_t i = 0u; i < 2u; i++)
        for (uint32_t j = 0u; j < MOCK_CAVE_SIZE; j++)
            assert(mock_cave[i][j] == 0u);

    /* Master OFF ignores a persisted selection and leaves the runtime off. */
    make_cfg_record(g_cfg_buf, "film.cube", FX_Z63_LUT3D_STRENGTH_100,
                    FX_Z63_LUT3D_ROUTE_DUAL);
    g_cfg_len = FX_Z63_LUT3D_CFG_BYTES;
    g_cfg_present = 1u;
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_z63_item51_init(&host_port.item51);
    reset_mock_log();
    fx_z63_lut3d_clear();
    assert(fx_z63_lut3d_config_boot(&host_port) == 0);
    assert(!fx_z63_lut3d_active());
    for (uint32_t i = 0u; i < 2u; i++)
        for (uint32_t j = 0u; j < MOCK_CAVE_SIZE; j++)
            assert(mock_cave[i][j] == 0u);

    /* Corrupt CRC: fail closed, restore stock slots, zero both dirty caves,
     * and reset settings without overwriting the owner's saved selection. */
    make_cfg_record(g_cfg_buf, "film.cube", FX_Z63_LUT3D_STRENGTH_75,
                    FX_Z63_LUT3D_ROUTE_DUAL);
    g_cfg_buf[digest_off + 32u] ^= 0x01u;
    g_cfg_len = FX_Z63_LUT3D_CFG_BYTES;
    g_cfg_present = 1u;
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    reset_mock_log();
    reset_va_cache();
    mock_cave[0][0x10] = 0xAAu;
    mock_cave[1][0x20] = 0x55u;
    uint32_t writes_before_corrupt = g_cfg_writes;
    assert(fx_z63_lut3d_config_boot(&host_port) == -1);
    assert(g_cfg_writes == writes_before_corrupt);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    assert(!fx_z63_lut3d_active());
    assert(fx_z63_item51_lut3d_slot(&host_port, &value) == 0);
    assert(atomic_load_explicit(&host_port.item51.lut3d_strength,
                                memory_order_acquire) ==
           FX_Z63_LUT3D_STRENGTH_DEFAULT);
    assert(atomic_load_explicit(&host_port.item51.lut3d_route,
                                memory_order_acquire) ==
           FX_Z63_LUT3D_ROUTE_DEFAULT);
    for (uint32_t i = 0u; i < MOCK_SLOT_COUNT; i++)
        assert(mock_slots[i] == mock_slot_stock[i]);
    for (uint32_t i = 0u; i < 2u; i++)
        for (uint32_t j = 0u; j < MOCK_CAVE_SIZE; j++)
            assert(mock_cave[i][j] == 0u);
    assert(g_cfg_len == FX_Z63_LUT3D_CFG_BYTES);
    assert(memcmp(g_cfg_buf, "FXLUT3\0\0", 8u) == 0);
    assert(strcmp((const char *)(g_cfg_buf + 20u), "film.cube") == 0);
    assert(rd32u(g_cfg_buf + digest_off + 32u) !=
           test_crc32(g_cfg_buf, digest_off + 32u));

    /* A fixed-size record must not accept trailing bytes. */
    make_cfg_record(g_cfg_buf, "film.cube", FX_Z63_LUT3D_STRENGTH_75,
                    FX_Z63_LUT3D_ROUTE_DUAL);
    g_cfg_len = FX_Z63_LUT3D_CFG_BYTES + 1u;
    g_cfg_buf[FX_Z63_LUT3D_CFG_BYTES] = 0x5au;
    g_cfg_present = 1u;
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    reset_mock_log();
    reset_va_cache();
    fx_z63_lut3d_clear();
    mock_cave[0][0x50] = 0x44u;
    assert(fx_z63_lut3d_config_boot(&host_port) == -1);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    assert(!fx_z63_lut3d_active());
    for (uint32_t i = 0u; i < MOCK_SLOT_COUNT; i++)
        assert(mock_slots[i] == mock_slot_stock[i]);
    for (uint32_t i = 0u; i < 2u; i++)
        for (uint32_t j = 0u; j < MOCK_CAVE_SIZE; j++)
            assert(mock_cave[i][j] == 0u);

    /* Filename SHA-256 mismatch with a valid CRC also fails closed. */
    make_cfg_record(g_cfg_buf, "film.cube", FX_Z63_LUT3D_STRENGTH_100,
                    FX_Z63_LUT3D_ROUTE_DUAL);
    g_cfg_buf[digest_off] ^= 0x80u;
    wr32u(g_cfg_buf + digest_off + 32u,
          test_crc32(g_cfg_buf, digest_off + 32u));
    g_cfg_len = FX_Z63_LUT3D_CFG_BYTES;
    g_cfg_present = 1u;
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    reset_mock_log();
    reset_va_cache();
    mock_cave[0][0x30] = 0x77u;
    assert(fx_z63_lut3d_config_boot(&host_port) == -1);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    assert(!fx_z63_lut3d_active());
    for (uint32_t i = 0u; i < MOCK_SLOT_COUNT; i++)
        assert(mock_slots[i] == mock_slot_stock[i]);
    for (uint32_t i = 0u; i < 2u; i++)
        for (uint32_t j = 0u; j < MOCK_CAVE_SIZE; j++)
            assert(mock_cave[i][j] == 0u);

    /* Persisted slot missing from the card directory fails closed too. */
    make_cfg_record(g_cfg_buf, "ghost.cube", FX_Z63_LUT3D_STRENGTH_75,
                    FX_Z63_LUT3D_ROUTE_DUAL);
    g_cfg_len = FX_Z63_LUT3D_CFG_BYTES;
    g_cfg_present = 1u;
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    reset_mock_log();
    reset_va_cache();
    mock_cave[1][0x40] = 0x99u;
    assert(fx_z63_lut3d_config_boot(&host_port) == -1);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    assert(!fx_z63_lut3d_active());
    assert(fx_z63_item51_lut3d_slot(&host_port, &value) == 0);
    for (uint32_t i = 0u; i < MOCK_SLOT_COUNT; i++)
        assert(mock_slots[i] == mock_slot_stock[i]);
    for (uint32_t i = 0u; i < 2u; i++)
        for (uint32_t j = 0u; j < MOCK_CAVE_SIZE; j++)
            assert(mock_cave[i][j] == 0u);

    /* A valid OFF record restores strength/route but keeps the LUT off. */
    make_cfg_record(g_cfg_buf, "", FX_Z63_LUT3D_STRENGTH_25,
                    FX_Z63_LUT3D_ROUTE_MONITOR);
    g_cfg_len = FX_Z63_LUT3D_CFG_BYTES;
    g_cfg_present = 1u;
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    reset_mock_log();
    reset_va_cache();
    assert(fx_z63_lut3d_config_boot(&host_port) == 0);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    assert(!fx_z63_lut3d_active());
    assert(fx_z63_item51_lut3d_strength(&host_port, &value) == 1 &&
           value == FX_Z63_LUT3D_STRENGTH_25);
    assert(fx_z63_item51_lut3d_route(&host_port, &value) == 1 &&
           value == FX_Z63_LUT3D_ROUTE_MONITOR);

    /* Loading a valid OFF record over a live LUT must also clear the record cave. */
    g_dir_mode = 0u;
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                          memory_order_release);
    atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                          memory_order_release);
    reset_mock_log();
    assert(fx_z63_lut3d_scan(&host_port) == 2);
    assert(fx_z63_lut3d_apply(&host_port, 0u) == 0);
    assert(fx_z63_lut3d_active());
    make_cfg_record(g_cfg_buf, "", FX_Z63_LUT3D_STRENGTH_25,
                    FX_Z63_LUT3D_ROUTE_MONITOR);
    g_cfg_len = FX_Z63_LUT3D_CFG_BYTES;
    g_cfg_present = 1u;
    assert(fx_z63_lut3d_config_boot(&host_port) == 0);
    assert(!fx_z63_lut3d_active());
    for (uint32_t i = 0u; i < MOCK_SLOT_COUNT; i++)
        assert(mock_slots[i] == mock_slot_stock[i]);
    for (uint32_t i = 0u; i < 2u; i++)
        for (uint32_t j = 0u; j < MOCK_CAVE_SIZE; j++)
            assert(mock_cave[i][j] == 0u);

    /* Still-photo Log saved as on with no LUT selected cannot run at boot. It
     * stays off, and the file must keep the choice for the menu. */
    make_cfg_record(g_cfg_buf, "", FX_Z63_LUT3D_STRENGTH_25,
                    FX_Z63_LUT3D_ROUTE_DUAL);
    g_cfg_buf[16] = 8u;
    {
        uint32_t crc = test_crc32(g_cfg_buf, digest_off + 32u);
        for (uint32_t i = 0u; i < 4u; i++)
            g_cfg_buf[digest_off + 32u + i] = (uint8_t)(crc >> (8u * i));
    }
    g_cfg_len = FX_Z63_LUT3D_CFG_BYTES;
    g_cfg_present = 1u;
    uint32_t photo_writes = g_cfg_writes;
    assert(fx_z63_lut3d_config_boot(&host_port) == 0);
    assert(fx_z63_item51_lut3d_photo_log(&host_port, &value) == 1 && value == 0u);
    assert(g_cfg_writes == photo_writes && g_cfg_buf[16] == 8u);

    /* A transient directory error fails closed at runtime without erasing
     * the persisted filename that a later boot can retry. */
    reset_mock_log();
    assert(fx_z63_lut3d_scan(&host_port) == 2);
    assert(fx_z63_lut3d_apply(&host_port, 0u) == 0);
    assert(fx_z63_lut3d_active());
    make_cfg_record(g_cfg_buf, "film.cube", FX_Z63_LUT3D_STRENGTH_75,
                    FX_Z63_LUT3D_ROUTE_DUAL);
    g_cfg_len = FX_Z63_LUT3D_CFG_BYTES;
    g_cfg_present = 1u;
    uint32_t writes = g_cfg_writes;
    fx_test_z63_va_cache_byte = 0u;
    g_dir_open_fail = 1u;
    assert(fx_z63_lut3d_scan(&host_port) == 0);
    assert(fx_test_z63_va_cache_byte == 0xFFu);
    assert(!fx_z63_lut3d_active());
    assert(fx_z63_item51_lut3d_slot(&host_port, &value) == 0);
    assert(g_cfg_writes == writes);
    assert(strcmp((const char *)(g_cfg_buf + 20u), "film.cube") == 0);
    for (uint32_t i = 0u; i < MOCK_SLOT_COUNT; i++)
        assert(mock_slots[i] == mock_slot_stock[i]);
    for (uint32_t i = 0u; i < 2u; i++)
        for (uint32_t j = 0u; j < MOCK_CAVE_SIZE; j++)
            assert(mock_cave[i][j] == 0u);
    g_dir_open_fail = 0u;

    /* Each Log curve owns its own LUT slot. A record LUT owns the S-Log3
     * cave, so switching loads the target curve's LUT without tripping the
     * stock preimage check; removing it restores that target's stock curve. */
    static uint16_t stock_log_curve[2][229];
    reset_mock_log();
    for (uint32_t log = FX_Z63_LOG_SLOG3; log < FX_Z63_LOG_COUNT; log++) {
        const uint32_t cave = 2u - log; /* S-Log3 -> 1, Log3G10 -> 0 */
        assert(z63_log_type_apply_io(&mock_backend.log, log) == 0);
        for (uint32_t i = 0u; i < 229u; i++)
            stock_log_curve[log - 1u][i] = (uint16_t)(
                mock_cave[cave][0x600u + 2u * i] |
                ((uint16_t)mock_cave[cave][0x600u + 2u * i + 1u] << 8));
        assert(stock_log_curve[log - 1u][228u] > stock_log_curve[log - 1u][0u]);
    }
    free(g_card_buf);
    g_card_buf = build_cube_text(17u, 1u, &g_card_len);
    for (uint32_t log = FX_Z63_LOG_SLOG3; log < FX_Z63_LOG_COUNT; log++) {
        memset(&host_port, 0, sizeof(host_port));
        memset(&host_record, 0, sizeof(host_record));
        fx_z63_item51_init(&host_port.item51);
        atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON,
                              memory_order_release);
        atomic_store_explicit(&host_port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_ALL,
                              memory_order_release);
        reset_mock_log();
        assert(fx_z63_lut3d_scan(&host_port) == 2);
        assert(fx_z63_lut3d_apply(&host_port, 0u) == 0);
        assert(fx_z63_lut3d_active() && mock_slots[7] != mock_slot_stock[7]);
        assert(z63_log_type_detect_io(&mock_backend.log) == -1);
        uint16_t lut_curve[229];
        assert(fx_z63_lut3d_resample_curve229_q15(FX_Z63_LUT3D_STRENGTH_100, lut_curve));
        /* The inverse LUT falls while every stock Log curve rises. */
        assert(lut_curve[228u] < lut_curve[0u]);

        assert(fx_z63_item51_select_lut3d_for_log(&host_port, log, 0u) == 1);
        assert(fx_z63_item51_apply_log_type(&host_port, log) == 0);
        assert(fx_z63_item51_log_type(&host_port, &value) == 1 && value == log);
        assert(z63_log_type_detect_io(&mock_backend.log) == -1);
        for (uint32_t i = 0u; i < 229u; i++)
            assert((uint16_t)(mock_cave[1u][0x600u + 2u * i] |
                              ((uint16_t)mock_cave[1u][0x600u + 2u * i + 1u] << 8)) ==
                   lut_curve[i]);

        assert(fx_z63_lut3d_restore(&host_port) == 0);
        assert(!fx_z63_lut3d_active());
        assert(z63_log_type_detect_io(&mock_backend.log) == (int)log);
        assert(fx_z63_item51_log_type(&host_port, &value) == 1 && value == log);
        const uint32_t cave = 2u - log;
        for (uint32_t i = 0u; i < 229u; i++)
            assert((uint16_t)(mock_cave[cave][0x600u + 2u * i] |
                              ((uint16_t)mock_cave[cave][0x600u + 2u * i + 1u] << 8)) ==
                   stock_log_curve[log - 1u][i]);
        assert(fx_z63_item51_apply_log_type(&host_port, FX_Z63_LOG_NLOG) == 0);
        assert(fx_z63_lut3d_active());
        assert(z63_log_type_detect_io(&mock_backend.log) == -1);
        assert(fx_z63_lut3d_restore(&host_port) == 0);
        assert(z63_log_type_detect_io(&mock_backend.log) == 0);

        /* Picking a cube from the menu follows the folder's Log mode: the
         * LOG3G10 folder holds decoders, so curve A goes identity; N-Log and
         * S-Log3 cubes keep the stock decode. */
        assert(fx_z63_item51_apply_log_type(&host_port, log) == 0);
        assert(fx_z63_lut3d_scan(&host_port) == 2);
        assert(fx_z63_lut3d_apply_file(&host_port, 0u) == 0);
        assert(fx_z63_item51_lut3d_kind(&host_port, &value) == 1);
        assert(value == (log == FX_Z63_LOG_LOG3G10
            ? FX_Z63_LUT3D_KIND_PASSTHROUGH : FX_Z63_LUT3D_KIND_CREATIVE));
        assert(fx_z63_lut3d_apply_file(&host_port, FX_Z63_LUT3D_FILE_OFF) == 0);
        assert(fx_z63_item51_apply_log_type(&host_port, FX_Z63_LOG_NLOG) == 0);
    }
    free(g_card_buf);
    g_card_buf = NULL;
    g_card_len = 0u;

    const char *style_dir = getenv("FENESTRA_COLOR_STYLE_SAMPLES");
    if (style_dir && *style_dir)
        check_color_style_samples(style_dir);
    const char *synthetic_dir = getenv("FENESTRA_SYNTHETIC_LUT_SAMPLES");
    if (synthetic_dir && *synthetic_dir)
        check_synthetic_lut_samples(synthetic_dir);

    free(g_card_buf);
    g_card_buf = NULL;
    g_card_len = 0u;
    g_cfg_present = 0u;

    /* Dynamic lut3d table allocation: zero live on clear, safe OOM disable. */
    fx_z63_lut3d_clear();
    assert(g_lut_alloc_live == 0u);
    {
        uint32_t dyn_len = 0u;
        char *dyn_cube = build_cube_text(17u, 2u, &dyn_len);
        uint32_t before_alloc = g_lut_alloc_calls;
        uint32_t before_free = g_lut_free_calls;
        assert(parse_mem(dyn_cube, dyn_len) == 0);
        assert(fx_z63_lut3d_active() && fx_z63_lut3d_size() == 17u);
        assert(g_lut_alloc_calls == before_alloc + 1u && g_lut_alloc_live == 1u);
        fx_z63_lut3d_clear();
        assert(!fx_z63_lut3d_active() && g_lut_alloc_live == 0u &&
               g_lut_free_calls == before_free + 1u);
        g_lut_alloc_fail = 1u;
        assert(parse_mem(dyn_cube, dyn_len) == FX_Z63_LUT3D_ERR_LIMIT);
        assert(!fx_z63_lut3d_active() && g_lut_alloc_live == 0u);
        g_lut_alloc_fail = 0u;
        free(dyn_cube);
    }
    {
        /* Rolling back to stock and to an active curve, from another curve. */
        static z63_log_snapshot_t before, now;
        const z63_mem_io_t *io = &mock_backend.log;
        for (uint32_t type = Z63_LOG_TYPE_NLOG; type <= Z63_LOG_TYPE_LOG3G10; ++type) {
            reset_mock_log();
            if (type != Z63_LOG_TYPE_NLOG) assert(z63_log_type_apply_io(io, type) == 0);
            assert(z63_log_type_snapshot_io(io, &before) == 0);
            assert(z63_log_type_apply_io(io, type == Z63_LOG_TYPE_SLOG3 ?
                                         Z63_LOG_TYPE_LOG3G10 : Z63_LOG_TYPE_SLOG3) == 0);
            mock_code_needs_stock_slots = 1;
            assert(z63_log_type_rollback_io(io, &before) == 0);
            mock_code_needs_stock_slots = 0;
            assert(z63_log_type_snapshot_io(io, &now) == 0);
            assert(!memcmp(&before, &now, sizeof(now)));
        }
    }
    return 0;
}

