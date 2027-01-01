#ifndef FENESTRA_Z63_DEBUG_INTERNAL_H
#define FENESTRA_Z63_DEBUG_INTERNAL_H

#include "z63_debug_control.h"
#include "fenestra_memory.h"

#define DBG_OPEN_WRITE  0x301u
#define DBG_OPEN_CREATE 0x302u
#define DBG_ORPHAN_TIMEOUT_MS 3000u
#define DBG_BULK_IDLE_MS 10000u
#define DBG_BULK_PAYLOAD_DEFAULT 32768u
/* Layout inside io_scratch: up to 511 B alignment slack, 512 B headroom
 * (holds FDBR[32] + chunk_hdr[16] right before data_dst with zero memcpy),
 * 32 KiB 512-aligned DMA buffer, and 512 B trailing cache-line pad. */
#define DBG_BULK_HEADROOM 512u
#define DBG_BULK_TAIL_PAD 512u
#define DBG_SCREEN_WIDTH 1024u
#define DBG_SCREEN_HEIGHT 682u
#define DBG_SCREEN_BYTES (DBG_SCREEN_WIDTH * DBG_SCREEN_HEIGHT * 3u)
#define DBG_BULK_SCRATCH_CAP (512u + DBG_BULK_HEADROOM + FX_Z63_DEBUG_FS_BULK_CHUNK_MAX + DBG_BULK_TAIL_PAD)

static inline uint8_t *dbg_bulk_data_ptr(const FxZ63DebugControlState *d) {
    if (!d || !d->io_scratch || d->io_scratch_cap < DBG_BULK_SCRATCH_CAP) return 0;
    uintptr_t aligned = ((uintptr_t)d->io_scratch + 511u) & ~(uintptr_t)511u;
    return (uint8_t *)(aligned + DBG_BULK_HEADROOM);
}

static inline void dbg_put16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
}

static inline void dbg_put32(uint8_t *p, uint32_t v) {
    for (uint32_t i = 0u; i < 4u; ++i) p[i] = (uint8_t)(v >> (8u * i));
}

static inline void dbg_put64(uint8_t *p, uint64_t v) {
    dbg_put32(p, (uint32_t)v);
    dbg_put32(p + 4, (uint32_t)(v >> 32));
}

#if defined(FX_FREESTANDING) && !defined(FX_RAM_TINY)
#include "fenestra_card_payload.h"
static inline uint32_t dbg_crc32_upd(uint32_t c, const uint8_t *p, uint32_t n) {
    return fx_card_payload_crc32_step(c, p, n);
}
#else
/* Tiny bitwise fallback only for standalone host unit tests without card_payload.c. */
static inline uint32_t dbg_crc32_upd(uint32_t c, const uint8_t *p, uint32_t n) {
    for (uint32_t i = 0u; i < n; ++i) {
        c ^= p[i];
        for (uint32_t b = 0u; b < 8u; ++b)
            c = (c >> 1) ^ ((c & 1u) ? UINT32_C(0xedb88320) : 0u);
    }
    return c;
}
#endif

static inline uint32_t dbg_crc32_buf(const uint8_t *p, uint32_t n) {
    return ~dbg_crc32_upd(UINT32_C(0xffffffff), p, n);
}

static inline void dbg_copy_cstr(char *dst, uint32_t cap, const char *src) {
    if (!dst || !cap) return;
    uint32_t i = 0u;
    while (src && i + 1u < cap && src[i]) { dst[i] = src[i]; ++i; }
    dst[i] = '\0';
}

/* z63_debug_control.c */
uint32_t fx_z63_dbg_now_ms(void);
int fx_z63_dbg_card_mounted(void);
int fx_z63_dbg_power_ok(void);
int fx_z63_dbg_io_active(FxPortState *s);
uint32_t fx_z63_dbg_mutation_gate(FxPortState *s);
void fx_z63_dbg_raw_close_one(FxZ63DebugControlState *d, uint32_t slot);
void fx_z63_dbg_close_dir(FxZ63DebugControlState *d);
void fx_z63_dbg_raw_close_all(FxZ63DebugControlState *d);
void fx_z63_dbg_release_bulk(FxPortState *s, FxZ63DebugControlState *d);
int fx_z63_dbg_ensure_bulk(FxPortState *s, FxZ63DebugControlState *d, uint32_t want_chunk);
uint32_t fx_z63_dbg_screen_idle(void);
uint32_t fx_z63_dbg_screen_budget(uint32_t bytes);
void fx_z63_dbg_release_screen(FxZ63DebugControlState *d);
uint32_t fx_z63_dbg_commit_read(FxPortState *s, FxPtp *ptp, const FxZ63DebugBulkFd *b,
                                uint8_t *data, uint32_t count, uint32_t total,
                                uint32_t status, uint32_t *ptp_rc_out);
uint32_t fx_z63_dbg_screen_pixels(uint8_t *dst);
uint32_t fx_z63_dbg_screen_read(FxPortState *s, FxZ63DebugControlState *d,
                                const FxZ63DebugBulkFd *b, uint32_t *ptp_rc);

/* z63_debug_fs_io.c */
void fx_z63_dbg_os_raw_close(int32_t fd);
uint32_t fx_z63_dbg_exec_bulk_fd(FxPortState *s, FxZ63DebugControlState *d,
                                 const FxZ63DebugBulkFd *b, uint32_t *ptp_rc_out);
uint32_t fx_z63_dbg_exec_fs_io(FxPortState *s, FxZ63DebugControlState *d,
                               const FxZ63DebugControlCall *c, uint8_t *out, uint32_t cap,
                               uint32_t *out_bytes);

/* z63_debug_proto.c */
uint32_t fx_z63_dbg_exec_sys_io(FxPortState *s, FxZ63DebugControlState *d,
                                const FxZ63DebugControlCall *c, uint8_t *out, uint32_t cap,
                                uint32_t *out_bytes);

#endif
