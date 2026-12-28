#include "fenestra_core_port.h"
#include "fenestra_port_services.h"
#include "fenestra_core_runtime.h"
#include "fenestra_native_menu.h"
#include "fenestra_version.h"
#include "fenestra_memory.h"
#include "fenestra_load_sequence.h"
#include <stddef.h>

_Static_assert(FX_CORE_PORT_ABI == FX_CORE_PORT_ABI_VER, "core-port ABI constant sync");
_Static_assert(sizeof(FxNativePage) < 256u && sizeof(FxNativeDescriptor) < 256u &&
               sizeof(FxNativeRow) < 256u && sizeof(FxNativeEvent) < 256u,
               "stock Nikon GUI struct sizes fit in 8-bit lanes");

/* Canonical semantic Core<->Port v3 ABI descriptor (14 uint32_t words = 56 B,
 * read directly from Core's ELF by host/build_card_fenestra.py). Covers every
 * struct crossing Core<->Port by value or via FxPortServicesV3 while all ~95
 * mutable Core state structs remain opaque inside Core-allocated FxCoreRuntime. */
const uint32_t fx_core_abi_descriptor[] = {
    FX_CORE_PORT_ABI,
    (uint32_t)sizeof(FxCorePort),
    (uint32_t)sizeof(FxCardPayloadBoot),
    (uint32_t)sizeof(FxImageBounds),
    (uint32_t)sizeof(FxPortServicesV3),
    (uint32_t)sizeof(FxPortCoreCallbacks),
    (uint32_t)sizeof(FxNativeDisplayProfile),
    (uint32_t)sizeof(FxNativeUiDispatchProfile),
    (uint32_t)sizeof(FxNativePtpProfile),
    (uint32_t)sizeof(FxNativeLinuxProfile),
    (uint32_t)sizeof(FxNativeRtosProfile),
    (uint32_t)sizeof(FxNorCpuNativeProfile),
    (uint32_t)sizeof(FxNvmReplaySpec),
    (uint32_t)((sizeof(FxNativePage) & 0xffu) |
               ((sizeof(FxNativeDescriptor) & 0xffu) << 8u) |
               ((sizeof(FxNativeRow) & 0xffu) << 16u) |
               ((sizeof(FxNativeEvent) & 0xffu) << 24u))
};

void fx_core_port_abi_digest(uint8_t out[32]) {
    static const char tag[] = "FXPORT-ABI-v3:";
    uint8_t buf[sizeof(tag) - 1u + sizeof(fx_core_abi_descriptor)];
    memcpy(buf, tag, sizeof(tag) - 1u);
    uint32_t count = (uint32_t)(sizeof(fx_core_abi_descriptor) / sizeof(fx_core_abi_descriptor[0]));
    for (uint32_t i = 0u; i < count; ++i) {
        uint32_t v = fx_core_abi_descriptor[i];
        uint32_t off = (uint32_t)(sizeof(tag) - 1u) + i * 4u;
        buf[off + 0u] = (uint8_t)(v & 0xffu);
        buf[off + 1u] = (uint8_t)((v >> 8u) & 0xffu);
        buf[off + 2u] = (uint8_t)((v >> 16u) & 0xffu);
        buf[off + 3u] = (uint8_t)((v >> 24u) & 0xffu);
    }
    fx_sha256(buf, (uint32_t)sizeof(buf), out);
}

static int pie_rx_offset(uint64_t off, uint32_t rx_bytes) {
    return !(off & 3u) && off >= sizeof(FxCorePort) && off <= rx_bytes - 4u;
}

static int pie_rx_struct(uint64_t off, uint32_t size, uint32_t rx_bytes) {
    return !(off & 7u) && off >= sizeof(FxCorePort) && off <= rx_bytes && size <= rx_bytes - off;
}

#if defined(FX_UNIVERSAL_CORE)
uint32_t fx_core_port_crc32(const void *data, uint32_t bytes) {
    const uint8_t *p = (const uint8_t *)data;
    if (!p || bytes < sizeof(FxCorePort)) return 0u;
    uint32_t crc = fx_card_payload_crc32_step(UINT32_C(0xffffffff), p, 12u);
    return ~fx_card_payload_crc32_step(crc, p + 16u, bytes - 16u);
}
#else
/* Minimal bitwise fallback only for standalone unit tests linking core_port.c without card_payload.c. */
static uint32_t crc32_fallback_step(uint32_t crc, const uint8_t *p, uint32_t bytes) {
    for (uint32_t i = 0u; i < bytes; ++i) {
        crc ^= p[i];
        for (uint32_t b = 0u; b < 8u; ++b)
            crc = (crc >> 1u) ^ ((0u - (crc & 1u)) & UINT32_C(0xedb88320));
    }
    return crc;
}

uint32_t fx_core_port_crc32(const void *data, uint32_t bytes) {
    const uint8_t *p = (const uint8_t *)data;
    if (!p || bytes < sizeof(FxCorePort)) return 0u;
    uint32_t crc = crc32_fallback_step(UINT32_C(0xffffffff), p, 12u);
    return ~crc32_fallback_step(crc, p + 16u, bytes - 16u);
}
#endif

static FxResult validate_relocs_and_entries(const uint8_t *raw, const FxCorePort *port,
                                            uint32_t file_data, uint32_t total_mem) {
    const uint8_t *rel = raw + port->reloc_offset;
    const uint32_t ptr_begin = (uint32_t)offsetof(FxCorePort, install);
    const uint32_t ptr_slots = 4u;
    uint32_t hdr_reloc_mask = 0u, prev = 0u;
    for (uint32_t i = 0u; i < port->reloc_count; ++i) {
        uint32_t off;
        uint64_t addend;
        memcpy(&off, rel + (size_t)i * 4u, 4u);
        if ((off & 7u) || off < ptr_begin || off > file_data - 8u || (i && off <= prev))
            return FX_INTEGRITY;
        memcpy(&addend, raw + off, 8u);
        if (addend > total_mem)
            return FX_BOUNDS;
        prev = off;
        if (off < sizeof(FxCorePort)) {
            uint32_t slot = (off - ptr_begin) / 8u;
            if (slot < ptr_slots) hdr_reloc_mask |= (UINT32_C(1) << slot);
        }
    }
    if (hdr_reloc_mask != 0xFu) return FX_INTEGRITY;
    if (!pie_rx_offset(port->install, port->rx_bytes) ||
        !pie_rx_offset(port->attach, port->rx_bytes) ||
        !pie_rx_offset(port->dispatch, port->rx_bytes) ||
        !pie_rx_struct(port->services, (uint32_t)sizeof(FxPortServicesV3), port->rx_bytes))
        return FX_BOUNDS;
    FxPortServicesV3 svc_hdr;
    memcpy(&svc_hdr, raw + port->services, sizeof(svc_hdr));
    if (svc_hdr.abi != FX_PORT_SERVICES_ABI || svc_hdr.bytes < sizeof(FxPortServicesV3))
        return FX_INTEGRITY;
    return FX_OK;
}

FxResult fx_core_port_validate(const void *data, uint32_t file_bytes,
                               const uint8_t application[32], const uint8_t core_abi[32]) {
    if (!data || !application || !core_abi ||
        file_bytes < sizeof(FxCorePort) + 8u || file_bytes > FX_CARD_READ_MAX)
        return FX_ARGUMENT;
    FxCorePort port;
    memcpy(&port, data, sizeof(port));
    if (port.magic != FX_CORE_PORT_MAGIC || port.abi != FX_CORE_PORT_ABI ||
        port.header_bytes != sizeof(port) ||
        port.crc32 != fx_core_port_crc32(data, file_bytes) ||
        memcmp(port.application, application, 32u) || memcmp(port.core_abi, core_abi, 32u))
        return FX_INTEGRITY;
    if (port.rx_bytes < 4096u || (port.rx_bytes & 4095u) || port.rx_bytes > FX_CARD_PIE_MAX_BYTES ||
        (port.rw_file_bytes & 3u) || port.rw_file_bytes > port.rw_mem_bytes ||
        port.rw_mem_bytes > FX_CARD_PIE_MAX_BYTES - port.rx_bytes)
        return FX_BOUNDS;
    uint32_t total_mem = (port.rx_bytes + port.rw_mem_bytes + 4095u) & ~4095u;
    if (!total_mem || total_mem > FX_CARD_PIE_MAX_BYTES) return FX_BOUNDS;
    uint32_t file_data = port.rx_bytes + port.rw_file_bytes;
    if (port.reloc_offset != file_data || port.reloc_offset > file_bytes) return FX_BOUNDS;
    uint32_t rem = file_bytes - port.reloc_offset;
    if ((rem & 3u) || port.reloc_count != rem / 4u) return FX_BOUNDS;
    if (port.core_import_count > 65536u) return FX_BOUNDS;
    uint32_t iat_bytes = port.core_import_count * 8u;
    if (iat_bytes) {
        if ((port.core_import_hashes_offset & 7u) || port.core_import_hashes_offset < sizeof(FxCorePort) ||
            port.core_import_hashes_offset > port.rx_bytes ||
            iat_bytes > port.rx_bytes - port.core_import_hashes_offset)
            return FX_BOUNDS;
        if ((port.core_iat_offset & 7u) || port.core_iat_offset < port.rx_bytes ||
            port.core_iat_offset > port.rx_bytes + port.rw_mem_bytes ||
            iat_bytes > (port.rx_bytes + port.rw_mem_bytes) - port.core_iat_offset)
            return FX_BOUNDS;
    }
    return validate_relocs_and_entries((const uint8_t *)data, &port, file_data, total_mem);
}

FxResult fx_core_port_resolve_iat(const FxCoreExport *exports, uint32_t export_count,
                                  const uint64_t *import_hashes, uint32_t import_count,
                                  const void **iat_out) {
    if (!import_count) return FX_OK;
    if (!exports || !export_count || !import_hashes || !iat_out) return FX_ARGUMENT;
    for (uint32_t i = 1u; i < export_count; ++i) {
        if (exports[i].hash <= exports[i - 1u].hash) return FX_INTEGRITY;
    }
    for (uint32_t i = 0u; i < import_count; ++i) {
        uint64_t want = import_hashes[i];
        uint32_t lo = 0u, hi = export_count;
        const void *found = 0;
        while (lo < hi) {
            uint32_t mid = lo + (hi - lo) / 2u;
            if (exports[mid].hash == want) { found = exports[mid].addr; break; }
            if (exports[mid].hash < want) lo = mid + 1u;
            else hi = mid;
        }
        if (!found) return FX_CAPABILITY;
        iat_out[i] = found;
    }
    return FX_OK;
}

#if defined(FX_UNIVERSAL_CORE)
#include "fenestra_boot_control.h"
#include <stdatomic.h>

/* Writable Core .data globals (unlocked by SL-04 PIE DDR). */
const FxCorePort *fx_active_port = 0;
static FxImageBounds fx_runtime_bounds = {0};
static char fx_active_boot_drive = 'A';
static uint32_t fx_active_loader_version = 0u;

extern const FxCoreExport fx_core_exports[];
extern const uint32_t fx_core_export_count;

char fx_core_boot_drive(void) {
    return fx_active_boot_drive;
}

uint32_t fx_core_loader_version(void) {
    return fx_active_loader_version;
}

void fx_core_image_bounds(FxImageBounds *out) {
    if (out) *out = fx_runtime_bounds;
}

static void record_boot_status(uintptr_t control_alias, uint32_t stage, FxResult result) {
    atomic_store_explicit((_Atomic uint32_t *)(control_alias + 20u), stage, memory_order_release);
    atomic_store_explicit((_Atomic uint32_t *)(control_alias + 24u), (uint32_t)result, memory_order_release);
    atomic_fetch_add_explicit((_Atomic uint32_t *)(control_alias + 36u), 1u, memory_order_release);
}

static int live_rx_code(uintptr_t ptr, uintptr_t port_base, uint32_t rx_bytes) {
    if (rx_bytes < sizeof(FxCorePort) + 4u || port_base > UINTPTR_MAX - rx_bytes) return 0;
    return !(ptr & 3u) && ptr >= port_base + sizeof(FxCorePort) && ptr <= port_base + rx_bytes - 4u;
}

static int live_rx_obj(const void *ptr, uint32_t size, uintptr_t port_base, uint32_t rx_bytes) {
    uintptr_t a = (uintptr_t)ptr;
    if (!ptr || (a & 7u) || rx_bytes < sizeof(FxCorePort) || port_base > UINTPTR_MAX - rx_bytes)
        return 0;
    return a >= port_base + sizeof(FxCorePort) && a <= port_base + rx_bytes &&
           size <= (port_base + rx_bytes) - a;
}

static int live_opt_code(uintptr_t ptr, uintptr_t port_base, uint32_t rx_bytes) {
    return !ptr || live_rx_code(ptr, port_base, rx_bytes);
}

static int live_opt_obj(const void *ptr, uint32_t size, uintptr_t port_base, uint32_t rx_bytes) {
    return !ptr || live_rx_obj(ptr, size, port_base, rx_bytes);
}

static int validate_live_callbacks(uintptr_t port_base, uint32_t rx_bytes, const FxPortCoreCallbacks *cb) {
    return live_rx_code((uintptr_t)cb->allocate, port_base, rx_bytes) &&
           live_rx_code((uintptr_t)cb->release, port_base, rx_bytes) &&
           live_rx_code((uintptr_t)cb->module_fault, port_base, rx_bytes) &&
           live_rx_code((uintptr_t)cb->module_loaded, port_base, rx_bytes) &&
           live_rx_code((uintptr_t)cb->apps_flush_native, port_base, rx_bytes) &&
           live_rx_code((uintptr_t)cb->ui_flush_owner, port_base, rx_bytes) &&
           live_opt_code((uintptr_t)cb->delay_ms, port_base, rx_bytes) &&
           live_opt_code((uintptr_t)cb->now_ms, port_base, rx_bytes) &&
           live_opt_code((uintptr_t)cb->ram_writable, port_base, rx_bytes) &&
           live_opt_code((uintptr_t)cb->patch_ddr, port_base, rx_bytes) &&
           live_opt_obj(cb->card_io, (uint32_t)sizeof(FxCardIO), port_base, rx_bytes) &&
           live_opt_obj(cb->startup_io, (uint32_t)sizeof(FxStartupIO), port_base, rx_bytes) &&
           live_opt_obj(cb->nvm_io, (uint32_t)sizeof(FxNvmVirtualIO), port_base, rx_bytes) &&
           live_opt_obj(cb->observation_io, (uint32_t)sizeof(FxObservationIO), port_base, rx_bytes);
}

static int validate_live_services(uintptr_t port_base, uint32_t rx_bytes, const FxPortServicesV3 *svc) {
    if (!live_rx_obj(svc, (uint32_t)sizeof(*svc), port_base, rx_bytes)) return 0;
    if (svc->abi != FX_PORT_SERVICES_ABI || svc->bytes < sizeof(*svc)) return 0;
    if (!validate_live_callbacks(port_base, rx_bytes, &svc->callbacks)) return 0;
    return live_rx_obj(svc->display_ui.display, (uint32_t)sizeof(FxNativeDisplayProfile), port_base, rx_bytes) &&
           live_rx_obj(svc->display_ui.ui_dispatch, (uint32_t)sizeof(FxNativeUiDispatchProfile), port_base, rx_bytes) &&
           live_rx_obj(svc->display_ui.font, (uint32_t)sizeof(FxNativeFontProfile), port_base, rx_bytes) &&
           live_rx_obj(svc->comm.ptp, (uint32_t)sizeof(FxNativePtpProfile), port_base, rx_bytes) &&
           live_rx_obj(svc->comm.linux_ipc, (uint32_t)sizeof(FxNativeLinuxProfile), port_base, rx_bytes) &&
           live_rx_obj(svc->comm.rtos, (uint32_t)sizeof(FxNativeRtosProfile), port_base, rx_bytes) &&
           live_rx_obj(svc->comm.startup_files, (uint32_t)sizeof(FxStartupFileProfile), port_base, rx_bytes) &&
           live_opt_obj(svc->nor.nor_cpu, (uint32_t)sizeof(FxNorCpuNativeProfile), port_base, rx_bytes);
}

static int validate_live_port(uintptr_t port_base, uint32_t rx_bytes) {
    const FxCorePort *live = (const FxCorePort *)port_base;
    const FxPortServicesV3 *svc = (const FxPortServicesV3 *)(uintptr_t)live->services;
    return live_rx_code((uintptr_t)live->install, port_base, rx_bytes) &&
           live_rx_code((uintptr_t)live->attach, port_base, rx_bytes) &&
           live_rx_code((uintptr_t)live->dispatch, port_base, rx_bytes) &&
           validate_live_services(port_base, rx_bytes, svc);
}

static void clear_active_port(void) {
    fx_runtime_bounds.port_rx_begin = 0u;
    fx_runtime_bounds.port_rx_end = 0u;
    fx_runtime_bounds.port_rw_begin = 0u;
    fx_runtime_bounds.port_rw_end = 0u;
    fx_core_runtime_bind(0, 0);
    atomic_store_explicit((_Atomic uintptr_t *)&fx_active_port, 0u, memory_order_release);
}

typedef struct {
    const FxCardPayloadBoot *boot;
    uintptr_t control_alias;
    uint32_t port_capacity;
    uint8_t core_abi[32];
    FxCoreBootTiming timing;
} CoreLoad;

static FxCoreBootTiming boot_timing;
static _Atomic uint32_t timing_ready;

int fx_core_boot_timing(FxCoreBootTiming *out) {
    if (!out || !atomic_load_explicit(&timing_ready, memory_order_acquire)) return 0;
    *out = boot_timing;
    return 1;
}

static int32_t timed_port_open(void *context, const char *path, uint32_t mode) {
    CoreLoad *load = context;
    const FxTextFiles *files = &load->boot->io->files;
    uint64_t start = fx_load_ticks_now();
    load->timing.before_open = start - load->timing.entry;
    int32_t fd = files->open(files->context, path, mode);
    load->timing.open = fx_load_ticks_now() - start;
    return fd;
}

static uint32_t timed_port_read(void *context, int32_t fd, void *buffer, uint32_t size, uint32_t *actual) {
    CoreLoad *load = context;
    const FxTextFiles *files = &load->boot->io->files;
    uint64_t start = fx_load_ticks_now();
    uint32_t rc = files->read(files->context, fd, buffer, size, actual);
    uint64_t elapsed = fx_load_ticks_now() - start;
    load->timing.read += elapsed;
    if (elapsed > load->timing.read_max) load->timing.read_max = elapsed;
    ++load->timing.read_calls;
    return rc;
}

static uint32_t timed_port_close(void *context, int32_t fd) {
    CoreLoad *load = context;
    const FxTextFiles *files = &load->boot->io->files;
    uint64_t start = fx_load_ticks_now();
    uint32_t rc = files->close(files->context, fd);
    load->timing.close = fx_load_ticks_now() - start;
    return rc;
}

static FxResult prepare_port_image(CoreLoad *load, const void *data, uint32_t file_data,
                                   uint32_t total_mem, void **raw, uintptr_t *base) {
    if (load->port_capacity) {
        if (total_mem > load->port_capacity) return FX_BOUNDS;
        *base = (uintptr_t)data;
    } else {
        *raw = load->boot->io->allocate(load->boot->io->context, total_mem + 4095u);
        if (!*raw) return FX_BUDGET;
        *base = ((uintptr_t)*raw + 4095u) & ~(uintptr_t)4095u;
        memcpy((void *)*base, data, file_data);
    }
    return FX_OK;
}

static FxResult publish(void *context, const void *data, uint32_t bytes) {
    CoreLoad *load = context;
    FxCoreBootTiming *timing = &load->timing;
    timing->file = fx_load_ticks_now() - timing->entry;
    timing->file_bytes = bytes;
    record_boot_status(load->control_alias, FX_BOOT_STAGE_PORT_VALIDATE, FX_OK);
    uint64_t start = fx_load_ticks_now();
    FxResult result = fx_core_port_validate(data, bytes, load->boot->application, load->core_abi);
    timing->validate = fx_load_ticks_now() - start;
    if (result != FX_OK) { record_boot_status(load->control_alias, FX_BOOT_STAGE_PORT_VALIDATE, result); return result; }

    FxCorePort hdr;
    memcpy(&hdr, data, sizeof(hdr));
    timing->port_crc32 = hdr.crc32;
    uint32_t total_mem = (hdr.rx_bytes + hdr.rw_mem_bytes + 4095u) & ~4095u;
    uint32_t file_data = hdr.rx_bytes + hdr.rw_file_bytes;

    record_boot_status(load->control_alias, FX_BOOT_STAGE_PORT_COPY, FX_OK);
    start = fx_load_ticks_now();
    void *raw = 0;
    uintptr_t port_base;
    result = prepare_port_image(load, data, file_data, total_mem, &raw, &port_base);
    if (result != FX_OK) { record_boot_status(load->control_alias, FX_BOOT_STAGE_PORT_COPY, result); return result; }
    timing->memory = fx_load_ticks_now() - start;

    start = fx_load_ticks_now();
    result = fx_card_pie_relocate((uint8_t *)port_base, file_data, (uint64_t)port_base,
                                  (const uint8_t *)data + hdr.reloc_offset, hdr.reloc_count);
    timing->relocate = fx_load_ticks_now() - start;
    /* The bundled Port's relocation table temporarily occupies its BSS. */
    start = fx_load_ticks_now();
    if (result == FX_OK && total_mem > file_data) memset((void *)(port_base + file_data), 0, total_mem - file_data);
    timing->memory += fx_load_ticks_now() - start;
    if (result == FX_OK && hdr.core_import_count) {
        start = fx_load_ticks_now();
        result = fx_core_port_resolve_iat(
            fx_core_exports, fx_core_export_count,
            (const uint64_t *)(port_base + hdr.core_import_hashes_offset),
            hdr.core_import_count,
            (const void **)(port_base + hdr.core_iat_offset));
        timing->imports = fx_load_ticks_now() - start;
    }
    if (result == FX_OK && !validate_live_port(port_base, hdr.rx_bytes))
        result = FX_INTEGRITY;
    if (result != FX_OK) {
        if (raw) load->boot->io->release(load->boot->io->context, raw);
        record_boot_status(load->control_alias, FX_BOOT_STAGE_PORT_VALIDATE, result);
        return result;
    }

    start = fx_load_ticks_now();
    result = load->boot->protect_rx(port_base, hdr.rx_bytes, total_mem - hdr.rx_bytes);
    timing->protect = fx_load_ticks_now() - start;
    if (result != FX_OK) {
        record_boot_status(load->control_alias, FX_BOOT_STAGE_PORT_COPY, result);
        return result;
    }

    start = fx_load_ticks_now();
    const FxCorePort *live = (const FxCorePort *)port_base;
    const FxPortServicesV3 *svc = (const FxPortServicesV3 *)(uintptr_t)live->services;
    if (!validate_live_port(port_base, hdr.rx_bytes)) {
        record_boot_status(load->control_alias, FX_BOOT_STAGE_PORT_VALIDATE, FX_INTEGRITY);
        return FX_INTEGRITY;
    }

    fx_runtime_bounds.port_rx_begin = port_base;
    fx_runtime_bounds.port_rx_end = port_base + hdr.rx_bytes;
    fx_runtime_bounds.port_rw_begin = port_base + hdr.rx_bytes;
    fx_runtime_bounds.port_rw_end = port_base + total_mem;
    atomic_store_explicit((_Atomic uintptr_t *)&fx_active_port, port_base, memory_order_release);

    result = fx_core_runtime_init(svc);
    timing->runtime = fx_load_ticks_now() - start;
    if (result != FX_OK) {
        clear_active_port();
        record_boot_status(load->control_alias, FX_BOOT_STAGE_PORT_INSTALL, result);
        return result;
    }

    record_boot_status(load->control_alias, FX_BOOT_STAGE_PORT_INSTALL, FX_OK);
    timing->to_install = fx_load_ticks_now() - timing->entry;
    result = ((FxResult (*)(const FxCardPayloadBoot *))(uintptr_t)live->install)(load->boot);
    if (result != FX_OK) {
        clear_active_port();
        record_boot_status(load->control_alias, FX_BOOT_STAGE_PORT_INSTALL, result);
        return result;
    }
    record_boot_status(load->control_alias, FX_BOOT_STAGE_PORT_ATTACH, FX_OK);
    result = ((FxResult (*)(void))(uintptr_t)live->attach)();
    if (result == FX_TIMEOUT || result == FX_INTERRUPTED) {
        record_boot_status(load->control_alias, FX_BOOT_STAGE_ATTACH_DEFERRED, result);
        return result;
    }
    if (result != FX_OK) { record_boot_status(load->control_alias, FX_BOOT_STAGE_PORT_ATTACH, result); return result; }
    record_boot_status(load->control_alias, FX_BOOT_STAGE_COMPLETE, FX_OK);
    return FX_OK;
}

/* FPB1 follows FPI1. The Port starts on the first page after Core BSS. */
static FxResult load_port(CoreLoad *load, const FxCardBootIO *io, const char *path) {
    const FxCardPayloadBoot *b = load->boot;
    const uint8_t *extra = b->header_extra;
    if (!extra || b->header_extra_bytes < sizeof(FxCardPieHeader) + 4u ||
        memcmp(extra + sizeof(FxCardPieHeader), "FPB1", 4u))
        return fx_card_boot_read(io, path, sizeof(FxCorePort) + 8u, FX_CARD_READ_MAX,
                                 25u, 5000u, publish, load);

    extern uint8_t __fx_pie_mem_end[];
    FxCardPieHeader pie;
    memcpy(&pie, extra, sizeof(pie));
    uintptr_t start = ((uintptr_t)__fx_pie_mem_end + 4095u) & ~(uintptr_t)4095u;
    uintptr_t offset = start - b->image_base;
    if (b->header_extra_bytes != sizeof(pie) + 4u || pie.magic != FX_CARD_PIE_MAGIC ||
        pie.rx_bytes != b->image_rx_bytes || b->image_mem_bytes > FX_CARD_PIE_MAX_BYTES ||
        pie.rw_mem_bytes > b->image_mem_bytes - pie.rx_bytes || pie.rw_file_bytes > pie.rw_mem_bytes ||
        offset < pie.rx_bytes || offset >= b->image_mem_bytes ||
        pie.reloc_offset <= offset || pie.reloc_offset > b->image_mem_bytes ||
        pie.reloc_offset + 4ull * pie.reloc_count != b->image_bytes ||
        pie.rw_file_bytes != pie.reloc_offset - pie.rx_bytes)
        return FX_BOUNDS;
    if (!io->mount_state || io->mount_state(io->context) != FX_CARD_MOUNT_READY) return FX_IO;
    fx_runtime_bounds.core_rw_end = start;
    load->port_capacity = b->image_mem_bytes - (uint32_t)offset;
    return publish(load, (const void *)start, pie.reloc_offset - (uint32_t)offset);
}

void fx_universal_core_start(const FxCardPayloadBoot *boot) {
    if (!boot) return;
    const uint64_t entry = fx_load_ticks_now();
    uintptr_t control_alias = FX_BOOT_ALIAS_ADDRESS;
    uintptr_t control_ro = FX_BOOT_CONTROL_ADDRESS;
    char boot_drive = 'A';
    if (boot->bytes >= FX_CARD_BOOT_V2_MIN_BYTES && boot->alias_address && !(boot->alias_address & 3u))
        control_alias = (uintptr_t)boot->alias_address;
    if (boot->bytes >= FX_CARD_BOOT_V2_MIN_BYTES && boot->control_address && !(boot->control_address & 3u))
        control_ro = (uintptr_t)boot->control_address;
    if (boot->abi != FX_CARD_PAYLOAD_ABI || boot->bytes < FX_CARD_BOOT_V3_MIN_BYTES) {
        record_boot_status(control_alias, FX_BOOT_STAGE_CORE_ENTERED, FX_ARGUMENT);
        return;
    }
    if ((boot->alias_address & 3u) || (boot->control_address & 3u) || (boot->arena_address & 7u)) {
        record_boot_status(control_alias, FX_BOOT_STAGE_CORE_ENTERED, FX_ARGUMENT);
        return;
    }
    if (boot->boot_drive) {
        if (boot->boot_drive < (uint32_t)'A' || boot->boot_drive > (uint32_t)'Z') {
            record_boot_status(control_alias, FX_BOOT_STAGE_CORE_ENTERED, FX_ARGUMENT);
            return;
        }
        boot_drive = (char)boot->boot_drive;
    }
    record_boot_status(control_alias, FX_BOOT_STAGE_CORE_ENTERED, FX_OK);
    if (!(boot->loader_flags & FX_CARD_BOOT_FLAG_PIE_DDR) || !boot->protect_rx ||
        !boot->image_base || (boot->image_base & 4095u) ||
        boot->image_rx_bytes < 4096u || (boot->image_rx_bytes & 4095u) ||
        boot->image_mem_bytes < boot->image_rx_bytes || (boot->image_mem_bytes & 4095u)) {
        record_boot_status(control_alias, FX_BOOT_STAGE_CORE_ENTERED, FX_CAPABILITY);
        return;
    }
    if (!boot->io || !boot->copy || !boot->application || !boot->target || !boot->target[0]) {
        record_boot_status(control_alias, FX_BOOT_STAGE_CORE_ENTERED, FX_ARGUMENT);
        return;
    }
    fx_active_boot_drive = boot_drive;
    fx_active_loader_version =
        (boot->loader_flags & FX_CARD_BOOT_FLAG_LOADER_VERSION) ? boot->reserved : 0u;
    fx_runtime_bounds.core_rx_begin = (uintptr_t)boot->image_base;
    fx_runtime_bounds.core_rx_end = (uintptr_t)boot->image_base + boot->image_rx_bytes;
    fx_runtime_bounds.core_rw_begin = (uintptr_t)boot->image_base + boot->image_rx_bytes;
    fx_runtime_bounds.core_rw_end = (uintptr_t)boot->image_base + boot->image_mem_bytes;

    #define PORT_SUBDIR ":\\FENESTRA\\PORTS\\"
    char path[64];
    path[0] = boot_drive;
    memcpy(path + 1u, PORT_SUBDIR, sizeof(PORT_SUBDIR) - 1u);
    uint32_t end = 1u + (uint32_t)(sizeof(PORT_SUBDIR) - 1u);
    #undef PORT_SUBDIR
    for (const char *p = boot->target; *p; ++p) {
        if (end > sizeof(path) - sizeof(".BIN") - 1u) {
            record_boot_status(control_alias, FX_BOOT_STAGE_CORE_ENTERED, FX_BOUNDS);
            return;
        }
        path[end++] = *p;
    }
    memcpy(path + end, ".BIN", sizeof(".BIN"));
    CoreLoad load = {.boot = boot, .control_alias = control_alias,
                     .timing = {.entry = entry, .image_bytes = boot->image_bytes}};
    fx_core_port_abi_digest(load.core_abi);
    FxCardBootIO io = *boot->io;
    /* Keep the Loader's original contexts for mount, allocation and progress. */
    io.files.context = &load;
    if (io.files.open) io.files.open = timed_port_open;
    if (io.files.read) io.files.read = timed_port_read;
    if (io.files.close) io.files.close = timed_port_close;
    record_boot_status(control_alias, FX_BOOT_STAGE_PORT_READ, FX_OK);
    FxResult result = load_port(&load, &io, path);
    if (!load.timing.file_bytes) load.timing.file = fx_load_ticks_now() - entry;
    load.timing.result = result;
    if (!atomic_load_explicit(&timing_ready, memory_order_relaxed)) {
        boot_timing = load.timing;
        atomic_store_explicit(&timing_ready, 1u, memory_order_release);
    }
    if (result != FX_OK && atomic_load_explicit(
            (const _Atomic uint32_t *)(control_ro + 20u), memory_order_acquire)
            == FX_BOOT_STAGE_PORT_READ) {
        record_boot_status(control_alias, FX_BOOT_STAGE_PORT_READ, result);
    }
}
#endif
