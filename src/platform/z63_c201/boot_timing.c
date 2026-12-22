#include "boot_timing.h"
#include "save_diag.h"
#include "../../card_boot_native.h"
#include "fenestra_weak.h"

#if !defined(__aarch64__)
FX_WEAK_DEF(uint64_t, fx_card_boot_clock_ms, (void *context))
{
    (void)context;
    return 0u;
}
FX_WEAK_DEF(uint32_t, fx_card_boot_close, (void *context, int32_t fd))
{
    (void)context;
    (void)fd;
    return 0u;
}
#endif

static uint32_t s_ms[FX_T_SLOTS];
static uint64_t s_began;
static const char *const k_names[FX_T_SLOTS] = {
    "gate_boot", "font_boot", "journal_activate", "wait_window", "catalog", "workers",
    "settings", "attach_total", "app_gate", "menu_install", "app_total",
    "lut_cfg", "lut_cube", "lut_scan",
};
static volatile int s_bootdiag_enabled;
static uint32_t s_bd_ar;
static uint32_t s_bd_src;
static uint32_t s_bd_tms;
static uint32_t s_bd_diag_step;
static uint32_t s_bd_diag_valid;
FX_WEAK_DEF(uint64_t, fx_z63_worker_load_ms, (uint32_t index))
{
    (void)index;
    return 0u;
}
void fx_z63_bootdiag_enable(void) { s_bootdiag_enabled = 1; }
void fx_z63_bootdiag_set_app_ready(uint32_t app_ready, uint32_t ar_src,
                                   uint32_t t_ms, uint32_t diag_step)
{
    s_bd_ar = app_ready;
    s_bd_src = ar_src;
    s_bd_tms = t_ms;
    s_bd_diag_step = diag_step;
    s_bd_diag_valid = 1u;
}

static uint32_t append_u32(char *out, uint32_t pos, uint32_t cap, uint32_t value);

/* Every stage of this boot, oldest first. Stages before APP_READY are only
 * recorded (no card I/O there); the first enabled call writes them all. */
#define BOOTDIAG_STAGES 24u
#define BOOTDIAG_NAME 23u
static char s_stages[BOOTDIAG_STAGES][BOOTDIAG_NAME + 1u];
static uint32_t s_stage_count;
static void stage_record(const char *stage) {
    if (!stage) stage = "unknown";
    if (s_stage_count == BOOTDIAG_STAGES) return;
    uint32_t n = 0u;
    for (; stage[n] && n < BOOTDIAG_NAME; ++n) s_stages[s_stage_count][n] = stage[n];
    /* Only a repeat of the stage just before it is dropped. */
    if (s_stage_count) {
        const char *last = s_stages[s_stage_count - 1u];
        uint32_t k = 0u;
        while (k < n && last[k] == stage[k]) ++k;
        if (k == n && !last[k]) return;
    }
    s_stages[s_stage_count][n] = 0;
    ++s_stage_count;
}

FxResult fx_z63_bootdiag_write(const char *stage) {
    stage_record(stage);
    if (!s_bootdiag_enabled) return FX_OK;
    char text[BOOTDIAG_STAGES * (BOOTDIAG_NAME + 8u) + 96u + 1u];
    uint32_t n = 0u;
    for (uint32_t i = 0u; i < s_stage_count && n < sizeof(text) - 1u; ++i) {
        for (const char *p = "stage="; *p && n < sizeof(text) - 1u; ++p) text[n++] = *p;
        for (const char *p = s_stages[i]; *p && n < sizeof(text) - 1u; ++p) text[n++] = *p;
        if (n < sizeof(text) - 1u) text[n++] = '\n';
    }
    if (s_bd_diag_valid) {
        for (const char *p = "app_ready="; *p && n < sizeof(text) - 1u; ++p) text[n++] = *p;
        n = append_u32(text, n, sizeof(text) - 1u, s_bd_ar);
        for (const char *p = " ar_src="; *p && n < sizeof(text) - 1u; ++p) text[n++] = *p;
        n = append_u32(text, n, sizeof(text) - 1u, s_bd_src);
        for (const char *p = " t_ms="; *p && n < sizeof(text) - 1u; ++p) text[n++] = *p;
        n = append_u32(text, n, sizeof(text) - 1u, s_bd_tms);
        for (const char *p = " diag_step="; *p && n < sizeof(text) - 1u; ++p) text[n++] = *p;
        n = append_u32(text, n, sizeof(text) - 1u, s_bd_diag_step);
        if (n < sizeof(text) - 1u) text[n++] = '\n';
    }
    text[n] = 0;
    if (!n) return FX_OK;
    /* Create a new entry every time: the camera keeps an in-place overwrite
     * of an existing file in the file-service cache only. */
    (void)fx_z63_journal_native_remove("A:\\FENESTRA\\BOOTDIAG.TXT");
    int32_t fd = fx_z63_journal_native_open("A:\\FENESTRA\\BOOTDIAG.TXT", 0x302u, FX_Z63_WRITE_ATTR);
    if (fd < 0) return FX_IO;
    uint32_t written = 0u;
    uint32_t rc = fx_z63_journal_native_write(fd, text, n, &written, 0);
    uint32_t closed = fx_card_boot_close(0, fd);
    return rc == 0u && written == n && closed == 0u ? FX_OK : FX_IO;
}
_Static_assert(sizeof(k_names) / sizeof(k_names[0]) == FX_T_SLOTS, "timing names match slots");

void fx_z63_timing_begin(void) {
    s_began = fx_card_boot_clock_ms(0);
}

void fx_z63_timing_end(uint32_t slot) {
    uint64_t now = fx_card_boot_clock_ms(0);
    if (slot < FX_T_SLOTS && now >= s_began)
        s_ms[slot] = (uint32_t)(now - s_began);
}

void fx_z63_timing_set(uint32_t slot, uint32_t ms) {
    if (slot < FX_T_SLOTS) s_ms[slot] = ms;
}

uint32_t fx_z63_timing_get(uint32_t slot) {
    return slot < FX_T_SLOTS ? s_ms[slot] : 0u;
}

static uint32_t append_u32(char *out, uint32_t pos, uint32_t cap, uint32_t value) {
    char digits[10];
    uint32_t n = 0u;
    do {
        digits[n++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value);
    while (n && pos < cap) out[pos++] = digits[--n];
    return pos;
}

FxResult fx_z63_timing_write(const uint32_t *worker_ms, uint32_t count) {
    char text[FX_T_SLOTS * 32u + 16u * 12u];
    uint32_t len = 0u;
    for (uint32_t i = 0u; i < FX_T_SLOTS; ++i) {
        for (uint32_t k = 0u; k_names[i][k] && len < sizeof(text) - 1u; ++k)
            text[len++] = k_names[i][k];
        if (len < sizeof(text) - 1u) text[len++] = '=';
        len = append_u32(text, len, sizeof(text) - 1u, s_ms[i]);
        if (len < sizeof(text) - 1u) text[len++] = '\n';
    }
    if (count > 16u) count = 16u;
    for (const char *p = "workers="; *p && len < sizeof(text) - 1u; ++p) text[len++] = *p;
    for (uint32_t i = 0u; i < count; ++i) {
        if (i && len < sizeof(text) - 1u) text[len++] = ',';
        len = append_u32(text, len, sizeof(text) - 1u, worker_ms[i]);
    }
    if (len < sizeof(text) - 1u) text[len++] = '\n';
    text[len] = '\0';
    (void)fx_z63_journal_native_remove("A:\\FENESTRA\\LOADTIME.TXT");
    int32_t fd = fx_z63_journal_native_open("A:\\FENESTRA\\LOADTIME.TXT", 0x302u, FX_Z63_WRITE_ATTR);
    if (fd < 0) return FX_IO;
    uint32_t written = 0u;
    uint32_t rc = fx_z63_journal_native_write(fd, text, len, &written, 0);
    uint32_t closed = fx_card_boot_close(0, fd);
    return rc == 0u && written == len && closed == 0u ? FX_OK : FX_IO;
}
