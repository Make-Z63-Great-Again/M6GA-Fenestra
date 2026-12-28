#ifndef FX_PORT_MEDIA_H
#define FX_PORT_MEDIA_H

#define FX_PORT_CLOSE_FILE(fd) (fx_port_media_removed() ? 1u : FX_PORT_FN(FX_PORT_CARD_CLOSE, uint32_t (*)(int32_t))(fd))

#ifdef FX_Z63_SHUTDOWN_CLEANUP
#include <stdatomic.h>
#include <stdint.h>
#include "fenestra_startup_service.h"
#include "fenestra_card_payload.h"

/* A replacement card must never inherit this Port's handles or dirty shadows. */
extern _Atomic uint32_t fx_port_media_lost;
/* CardService temporarily unmounts the same boot volume. Only its protected
 * operation can arm this window. A physical eject or an I/O error still wins. */
#define FX_PORT_FORMAT_ACTIVE UINT32_MAX
#define FX_PORT_FORMAT_SETTLE 200u /* loader polls every 10 ticks */
extern _Atomic uint32_t fx_port_format_state;
static inline int fx_port_format_busy(void) { return atomic_load(&fx_port_format_state) != 0u; }
extern char fx_port_media_drive;
static inline int fx_port_media_removed(void) {
    return atomic_load_explicit(&fx_port_media_lost, memory_order_acquire) != 0u;
}

/* Worker context only. A synthetic BUSY reply breaks pending menu and wait requests. */
extern int fx_card_port_stopping(void);
static inline FxResult fx_port_wait_format(FxResult (*delay)(uint32_t)) {
    for (uint32_t n = 0; n < 2000u; ++n) {
        if (fx_card_port_stopping()) return FX_INTERRUPTED;
        if (!fx_port_format_busy()) return FX_OK;
        if (delay(5u) != FX_OK) return FX_IO;
    }
    return FX_TIMEOUT;
}

static inline int fx_port_primary_media_event(const void *msg, uint32_t event) {
    /* Only card messages carry the slot word. */
    if (!msg || event < 23u || event > 28u) return 0;
    uint32_t slot = *(const uint32_t *)((const uint8_t *)msg + 40u);
    return (slot == 0u && fx_port_media_drive == 'A') || (slot == 1u && fx_port_media_drive == 'B');
}

static inline int fx_port_loss_event(const void *msg, uint32_t event) {
    /* Remove, mount error, unmount complete or unmount error. */
    if (event == 24u || (event >= 26u && event <= 28u)) {
        /* Safe Format's own temporary unmount is expected during its window;
         * physical eject (24) and mount/unmount errors (26/28) always win. */
        if (event == 27u && fx_port_format_busy()) return 0;
        return fx_port_primary_media_event(msg, event);
    }
    return 0;
}

static inline int fx_port_latch_loss(FxStartupService *startup) {
    /* FileService may have latched loss before Sysc could request shutdown. */
    if (atomic_exchange_explicit(&fx_port_media_lost, 1u, memory_order_acq_rel) &&
        (!startup || fx_startup_service_shutting_down(startup))) return 0;
    if (startup) (void)fx_startup_service_begin_shutdown(startup);
    return 1;
}

extern int fx_card_port_card_mounted(void);
extern FxCardMountState fx_card_port_boot_status(void);
static inline int fx_port_loader_ready(FxStartupService *startup, int seen_ready) {
    if (fx_port_media_removed() || fx_startup_service_shutting_down(startup)) return 0;
    if (atomic_load(&fx_port_format_state) == FX_PORT_FORMAT_ACTIVE) return 0;
    FxCardMountState status = fx_card_port_boot_status();
    uint32_t wait = atomic_load(&fx_port_format_state);
    if (wait) {
        if (wait == FX_PORT_FORMAT_ACTIVE) return 0;
        /* Only clear on READY. On PENDING/other status keep waiting until the
         * budget runs out, and only then let the checks below decide; the old
         * code zeroed `wait` on non-PENDING and immediately latched loss while
         * CardService was still finishing its post-format mount. */
        uint32_t next = status == FX_CARD_MOUNT_READY ? 0u : (wait > 1u ? wait - 1u : 0u);
        if (!atomic_compare_exchange_strong(&fx_port_format_state, &wait, next) || next) return 0;
        seen_ready = 1;
    }
    /* PENDING is expected during the first mount. It also means no drive after eject. */
    if (status == FX_CARD_MOUNT_READY) return !fx_port_media_removed() && !fx_startup_service_shutting_down(startup);
    if (status == FX_CARD_MOUNT_PENDING && !seen_ready) return 0;
    if (!fx_startup_service_shutting_down(startup)) fx_port_latch_loss(startup);
    return 0;
}
#else
static inline int fx_port_format_busy(void) { return 0; }
static inline int fx_port_media_removed(void) { return 0; }
static inline int fx_port_primary_media_event(const void *msg, unsigned event) {
    (void)msg; (void)event; return 1;
}
#endif
#endif
