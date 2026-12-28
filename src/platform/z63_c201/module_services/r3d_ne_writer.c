/* Only the recorder's selected RAW take owns these names and sample entries. */
#include "r3d_ne_internal.h"
#include "camera_events.h"
#define PATH_BYTES 32u
#define ENTRY_BYTES 86u
static _Atomic uint32_t s_take;

static int selected_take(void)
{
    uint32_t take = atomic_load_explicit(&s_take, memory_order_acquire);
    return take && take == fx_z63_recording_session();
}

static void set_suffix(uintptr_t path, uint32_t len)
{
    volatile uint8_t *ext = (volatile uint8_t *)(path + len - 3u);
    ext[0] = 'R';
    ext[1] = '3';
    ext[2] = 'D';
    fw_flush((uintptr_t)ext, 3u);
}

/* A create-mode rebuild must match the previously checked primary basename. */
static int name_raw(uintptr_t object, uintptr_t copy, int rebuilding)
{
    if (!fw_view(object, 0x74u + PATH_BYTES) || (FW_AT(uint32_t, object + 0x28u) & 15u) != 6u)
        return 0;
    const uintptr_t path = object + 0x74u;
    const volatile uint8_t *src = (const volatile uint8_t *)path;
    uint32_t n = 0;
    while (n < PATH_BYTES && src[n]) ++n;
    if (n < 5u || n == PATH_BYTES || src[n-4u] != '.' || src[n-3u] != 'N' ||
        src[n-2u] != 'E' || src[n-1u] != 'V' || !fw_writable(path, n + 1u)) return 0;
    if (copy) {
        const volatile uint8_t *dst = fw_view(copy, n + 1u);
        if (!dst || dst[n] || (!rebuilding && !fw_writable(copy, n + 1u))) return 0;
        for (uint32_t i = 0; i < n - 3u; ++i) if (dst[i] != src[i]) return 0;
        if (rebuilding) {
            if (dst[n-3u] != 'R' || dst[n-2u] != '3' || dst[n-1u] != 'D') return 0;
        } else if (dst[n-3u] != 'N' || dst[n-2u] != 'E' || dst[n-1u] != 'V') return 0;
    }
    if (!rebuilding) {
        char name[PATH_BYTES];
        for (uint32_t i = 0; i < n - 3u; ++i) name[i] = (char)src[i];
        memcpy(name + n - 3u, "R3D", 4u);
        if (!fxi_r3d_destination_available(name)) return 0;
    }
    set_suffix(path, n);
    if (copy && !rebuilding) set_suffix(copy, n);
    return 1;
}

/* The zero selector follows the stock setup-rejected branch, before dispatch. */
uint32_t fx_z63_r3d_prepare(uint32_t writers, uint32_t mode)
{
    if (!fx_z63_r3d_ne_selected()) return writers;
    const uint32_t session = fx_z63_recording_preset_session();
    if (!session || mode != FX_Z63_R3D_NE_FILE_TYPE_NRAW || (writers != 2u && writers != 3u)) return 0;
    const uintptr_t slot = Z63_R3D_PRIMARY_SLOT;
    const uint32_t id = FW_AT(uint32_t, Z63_R3D_PRIMARY_ID);
    const uintptr_t copy = FW_AT(uintptr_t, Z63_R3D_PRIMARY_PATH);
    if ((id & 15u) != 6u || FW_AT(uint32_t, slot) != 1u || FW_AT(uint32_t, slot + 4u) != id ||
        copy != slot + 0x38u || !name_raw(FW_AT(uintptr_t, slot + 8u), copy, 0)) return 0;
    atomic_store_explicit(&s_take, session, memory_order_release);
    return writers;
}

/* Stock upgrades the read cache to a create cache and registers the DCF
 * directory here. Preserve that registration before correcting the suffix. */
uint32_t fx_z63_r3d_create_path(uint32_t id, uintptr_t path)
{
    typedef uint32_t (*CreatePath)(uint32_t, uintptr_t);
    const uint32_t rc = ((CreatePath)(uintptr_t)Z63_R3D_CREATE)(id, path);
    if (rc != Z63_R3D_DCF_OK || (id & 15u) != 6u || !selected_take()) return rc;
    const uintptr_t slot = Z63_R3D_PRIMARY_SLOT;
    const uintptr_t object = FW_AT(uintptr_t, slot + 8u);
    if (path != object + 0x74u || id != FW_AT(uint32_t, slot + 4u)) return rc;
    return name_raw(object, slot + 0x38u, 1) ? rc : Z63_R3D_DCF_INVALID;
}

/* Resolve the new segment before the stock rename. On failure its caller
 * still owns the temporary and follows the normal DCF cleanup path. */
uint32_t fx_z63_r3d_split_path(uintptr_t object, uintptr_t old_path, uintptr_t file)
{
    typedef uintptr_t (*GetPath)(uintptr_t, uint32_t);
    typedef uint32_t (*Split)(uintptr_t, uintptr_t, uintptr_t);
#if FX_Z63_SERVICE_COUNT
    const uint32_t session = fx_z63_recording_session();
#endif
    if (selected_take() && object && fw_view(object, 0x2cu) &&
        (FW_AT(uint32_t, object + 0x28u) & 15u) == 6u) {
        const uintptr_t path = ((GetPath)(uintptr_t)Z63_R3D_PATH)(object, 0x101u);
        if (path != object + 0x74u || !name_raw(object, 0u, 0)) {
            FX_Z63_NOTIFY(FX_Z63_EV_SPLIT, session, 0u, Z63_R3D_DCF_INVALID);
            return Z63_R3D_DCF_INVALID;
        }
    }
    const uint32_t rc = ((Split)(uintptr_t)Z63_R3D_SPLIT)(object, old_path, file);
    FX_Z63_NOTIFY(FX_Z63_EV_SPLIT, session, 0u, rc);
    return rc;
}

static uint32_t be16(const volatile uint8_t *p)
{
    return ((uint32_t)p[0] << 8) | p[1];
}

static uint32_t be32(const volatile uint8_t *p)
{
    return (be16(p) << 16) | be16(p + 2);
}

static int tag_raw(uintptr_t object)
{
    const volatile uint8_t *header = fw_view(object + 0x238u, 16u);
    if (!header || header[4] != 's' || header[5] != 't' || header[6] != 's' || header[7] != 'd' ||
        be32(header + 12) != 1u) return 0;
    const uintptr_t addr = FW_AT(uintptr_t, object + 0x248u);
    const volatile uint8_t *entry = fw_view(addr, ENTRY_BYTES);
    if (!entry || !fw_writable(addr, ENTRY_BYTES) || be32(entry) < ENTRY_BYTES ||
        be32(entry) != be32(header) - 16u || entry[4] != 'N' || entry[5] != 'R' ||
        entry[6] != 'A' || entry[7] != 'W' || entry[0x32] != 9u) return 0;
    const uint32_t width = be16(entry + 0x20), height = be16(entry + 0x22);
    if (!width || !height || width != FW_AT(uint32_t, object + 0x518u) ||
        height != FW_AT(uint32_t, object + 0x51cu)) return 0;
    volatile uint8_t *out = (volatile uint8_t *)addr;
    out[6] = '3';
    out[7] = 'D';
    fw_flush(addr + 6u, 2u);
    return 1;
}

/* This call site is exclusive to the RAW track. Keep the stock timing, color
 * boxes, dimensions and encoded frames. The caller only checks object.error. */
uint32_t fx_z63_r3d_describe(uintptr_t object)
{
    typedef uint32_t (*Describe)(uintptr_t);
    const uint32_t rc = ((Describe)(uintptr_t)Z63_R3D_DESCRIBE)(object);
    if ((rc != 0u && rc != 8u) || !selected_take()) return rc;
    if (fw_view(object, 0x520u) && tag_raw(object)) return rc;
    if (fw_view(object, 0x1cu) && fw_writable(object + 0x18u, 4u) && !FW_AT(uint32_t, object + 0x18u))
        *(volatile uint32_t *)(object + 0x18u) = 3u;
    return 3u;
}
