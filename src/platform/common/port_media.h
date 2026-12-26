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
extern char fx_port_media_drive;
static inline int fx_port_media_removed(void) {
    return atomic_load_explicit(&fx_port_media_lost, memory_order_acquire) != 0u;
}

static inline int fx_port_primary_media_event(const void *msg, uint32_t event) {
    /* Only card messages carry the slot word. */
    if (!msg || event < 23u || event > 28u) return 0;
    uint32_t slot = *(const uint32_t *)((const uint8_t *)msg + 40u);
    return (slot == 0u && fx_port_media_drive == 'A') || (slot == 1u && fx_port_media_drive == 'B');
}

static inline int fx_port_loss_event(const void *msg, uint32_t event) {
    /* Remove, mount error, unmount complete or unmount error. */
    return (event == 24u || (event >= 26u && event <= 28u)) && fx_port_primary_media_event(msg, event);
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
    FxCardMountState status = fx_card_port_boot_status();
    /* PENDING is expected during the first mount. It also means no drive after eject. */
    if (status == FX_CARD_MOUNT_READY) return !fx_port_media_removed() && !fx_startup_service_shutting_down(startup);
    if (status == FX_CARD_MOUNT_PENDING && !seen_ready) return 0;
    if (!fx_startup_service_shutting_down(startup)) fx_port_latch_loss(startup);
    return 0;
}
#else
static inline int fx_port_media_removed(void) { return 0; }
static inline int fx_port_primary_media_event(const void *msg, unsigned event) {
    (void)msg; (void)event; return 1;
}
#endif
#endif
