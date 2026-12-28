/* Native-side observers for camera.events. No card I/O, no waiting, zero work with no readers. */
#include "../../module_services/firmware.h"
#include "port_camera_events.h"
#include "addrs.h"
#include <stdatomic.h>
#include <stdint.h>

extern _Atomic uint32_t fx_z63_event_users;
void fx_z63_events_publish(uint32_t kind, uint32_t session, uint32_t key, uint32_t value);

enum { PATH_HASH_MAX = 96u, DSID_CACHE_SLOTS = 32u };

static uint32_t path_hash(uint64_t address)
{
    if (!address || !fw_view(address, PATH_HASH_MAX)) return 0u;
    const volatile uint8_t *p = (const volatile uint8_t *)(uintptr_t)address;
    uint32_t h = UINT32_C(2166136261);
    for (uint32_t i = 0u; i < PATH_HASH_MAX; ++i) {
        uint8_t c = p[i];
        if (!c) return h;
        h = (h ^ c) * UINT32_C(16777619);
    }
    return h;
}

void fx_z63_obs_file_open(uint64_t path, uint32_t rc, uint32_t flags, uint32_t create)
{
    (void)flags;
    if ((int32_t)rc < 0 || !fx_z63_event_users) return; /* bit31 set = stock open failure */
    fx_z63_events_publish(FX_Z63_EV_FILE_OPEN, 0u, rc,
                          (path_hash(path) & UINT32_C(0x7fffffff)) | (create ? UINT32_C(0x80000000) : 0u));
}

void fx_z63_obs_file_close(uint32_t handle, uint32_t rc)
{
    if (!fx_z63_event_users) return;
    fx_z63_events_publish(FX_Z63_EV_FILE_CLOSE, 0u, handle, rc);
}

void fx_z63_obs_file_write(uint32_t handle, uint32_t rc, uint32_t req_len, const uint32_t *written)
{
    (void)req_len;
    if (!fx_z63_event_users) return;
    uint32_t value = rc & UINT32_C(0x80000000);
    if (!value && written && fw_view((uint64_t)(uintptr_t)written, sizeof(*written)))
        value = *written;
    fx_z63_events_publish(FX_Z63_EV_FILE_WRITE, 0u, handle, value);
}

void fx_z63_obs_shutter(uint32_t level)
{
    static _Atomic uint32_t last = UINT32_C(0xffffffff);
    if (!fx_z63_event_users) return;
    uint32_t prev = atomic_load_explicit(&last, memory_order_relaxed);
    if (prev == level) return;
    atomic_store_explicit(&last, level, memory_order_relaxed);
    fx_z63_events_publish(FX_Z63_EV_SHUTTER_KEY, 0u, level, prev);
}

void fx_z63_obs_photo_req(const uint32_t *req, uint32_t rc)
{
    if (!fx_z63_event_users) return;
    uint32_t mode = 0u;
    if (req && fw_view((uint64_t)(uintptr_t)req, 4u)) mode = *req;
    fx_z63_events_publish(FX_Z63_EV_PHOTO_REQ, 0u, mode, rc);
}

void fx_z63_obs_precap(const uint32_t *params, uint32_t rc)
{
    if (!fx_z63_event_users) return;
    uint32_t mode = 0u;
    if (params && fw_view((uint64_t)(uintptr_t)params, 4u)) mode = *params;
    fx_z63_events_publish(FX_Z63_EV_PRECAP, 0u, mode, rc);
}

/* Stock DSID setter commits come from menus and hardware paths too. Keep a tiny non-blocking
 * last-value cache so repeated idempotent sets do not flush the 32-entry event ring. */
static _Atomic uint64_t dsid_seen[DSID_CACHE_SLOTS];

void fx_z63_obs_setting(uint32_t key, uint32_t value)
{
    if (!fx_z63_event_users) return;
    const uint64_t packed = ((uint64_t)key << 32) | value;
    uint32_t slot = (key ^ (key >> 8)) & (DSID_CACHE_SLOTS - 1u);
    for (uint32_t i = 0u; i < 4u; ++i, slot = (slot + 1u) & (DSID_CACHE_SLOTS - 1u)) {
        uint64_t cur = atomic_load_explicit(&dsid_seen[slot], memory_order_relaxed);
        if (cur == packed) return;
        if (!cur) {
            if (atomic_compare_exchange_weak_explicit(&dsid_seen[slot], &cur, packed,
                                                      memory_order_relaxed, memory_order_relaxed)) {
                fx_z63_events_publish(FX_Z63_EV_SETTING, 0u, key, value);
                return;
            }
            if (cur == packed) return;
        }
        if ((cur >> 32) == key &&
            atomic_compare_exchange_weak_explicit(&dsid_seen[slot], &cur, packed,
                                                  memory_order_relaxed, memory_order_relaxed)) {
            fx_z63_events_publish(FX_Z63_EV_SETTING, 0u, key, value);
            return;
        }
    }
    fx_z63_events_publish(FX_Z63_EV_SETTING, 0u, key, value);
}

void fx_z63_obs_osd(void)
{
    const volatile uint8_t *osd = fw_view(EV_OSD_BYTE, 1u);
    if (!fx_z63_event_users || !osd) return;
    fx_z63_events_publish(FX_Z63_EV_OSD, 0u, *osd, 0u);
}

void fx_z63_obs_gesture(uint32_t w0, uint64_t ev_addr)
{
    if (!fx_z63_event_users || w0 != 0u || !ev_addr) return;
    const volatile uint8_t *ev = fw_view(ev_addr, 0x24u);
    if (!ev) return;
    uint32_t active = ev[0x0c], gesture = ev[0x0d], dir = ev[0x0e];
    if (gesture > 11u) return;
    uint32_t x = ev[0x16] | ((uint32_t)ev[0x17] << 8);
    uint32_t y = ev[0x18] | ((uint32_t)ev[0x19] << 8);
    uint32_t value = (active & 0xffu) | ((gesture & 0xffu) << 8) | ((dir & 0xffu) << 16);
    fx_z63_events_publish(FX_Z63_EV_GESTURE, 0u, x | (y << 16), value);
}

void fx_z63_obs_lens_op(uint32_t op, uint64_t payload)
{
    if (!fx_z63_event_users || op > 0x16u) return;
    uint32_t arg0 = 0u;
    const volatile uint32_t *pv = payload ? (const volatile uint32_t *)(const volatile void *)fw_view(payload, 4u) : 0;
    if (pv) arg0 = *pv;
    fx_z63_events_publish(FX_Z63_EV_LENS_OP, 0u, op, arg0);
}
