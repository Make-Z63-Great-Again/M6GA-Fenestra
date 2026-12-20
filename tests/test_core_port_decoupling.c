#include "fenestra_core_port.h"
#include "fenestra_card_payload.h"
#include "card_boot_native.h"
#include <assert.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/mman.h>
#endif

enum { RX_BYTES = 4096, RW_FILE_BYTES = 32, RW_MEM_BYTES = 96, RELOC_COUNT = 17, IMPORT_COUNT = 3 };
enum { FILE_DATA = RX_BYTES + RW_FILE_BYTES, PORT_BYTES = FILE_DATA + RELOC_COUNT * 4 };

static int symbol_a, symbol_b, symbol_c, symbol_new;
static const FxCoreExport newer_core_exports[] = {
    {UINT64_C(0x10), &symbol_a},
    {UINT64_C(0x50), &symbol_b},
    {UINT64_C(0x90), &symbol_c},
    {UINT64_C(0xd0), &symbol_new},
};
const uint32_t fx_core_export_count = 4u;
#define fx_core_exports newer_core_exports

#define FX_UNIVERSAL_CORE 1
#undef FX_BOOT_CONTROL_ADDRESS
#undef FX_BOOT_ALIAS_ADDRESS
static uint8_t control_page[4096];
#define FX_BOOT_CONTROL_ADDRESS ((uintptr_t)control_page)
#define FX_BOOT_ALIAS_ADDRESS ((uintptr_t)control_page)
#include "core_port.c"

static int install_calls, attach_calls;
static FxResult install_result = FX_OK, attach_result = FX_OK;
static void *last_allocation;
static size_t last_allocation_size;

static FxResult host_install(const FxCardPayloadBoot *boot)
{
    (void)boot;
    ++install_calls;
    return install_result;
}

static FxResult host_attach(void)
{
    ++attach_calls;
    return attach_result;
}

FxResult fx_card_pie_relocate(uint8_t *image_rw, uint32_t file_data_bytes, uint64_t runtime_base,
                              const void *relocs_le32, uint32_t reloc_count)
{
    (void)image_rw;
    (void)file_data_bytes;
    (void)relocs_le32;
    (void)reloc_count;
    FxCorePort *port = (FxCorePort *)(uintptr_t)runtime_base;
    uint8_t *trampolines = (uint8_t *)(uintptr_t)runtime_base + 512u;
    uintptr_t targets[2] = {(uintptr_t)host_install, (uintptr_t)host_attach};
    for (uint32_t i = 0u; i < 2u; ++i) {
        uint8_t *code = trampolines + i * 16u;
#if defined(__x86_64__) || defined(_M_X64)
        code[0] = 0x48u; code[1] = 0xb8u;
        memcpy(code + 2u, &targets[i], sizeof(targets[i]));
        code[10] = 0xffu; code[11] = 0xe0u;
#elif defined(__aarch64__)
        uint32_t words[4] = {UINT32_C(0x58000050), UINT32_C(0xd61f0200),
                             (uint32_t)targets[i], (uint32_t)(targets[i] >> 32)};
        memcpy(code, words, sizeof(words));
#else
#error "test trampoline requires x86-64 or AArch64"
#endif
    }
    port->install = runtime_base + 512u;
    port->attach = runtime_base + 528u;
    return FX_OK;
}

FxResult fx_card_boot_read(const FxCardBootIO *io, const char *path, uint32_t minimum,
                           uint32_t maximum, uint32_t mount_timeout_ms, uint32_t load_timeout_ms,
                           FxResult (*accept)(void *, const void *, uint32_t), void *context)
{
    (void)io; (void)path; (void)minimum; (void)maximum;
    (void)mount_timeout_ms; (void)load_timeout_ms; (void)accept; (void)context;
    return FX_EMPTY;
}

static void *boot_allocate(void *context, uint32_t bytes)
{
    (void)context;
    last_allocation_size = (size_t)bytes + 4095u;
#if defined(_WIN32)
    last_allocation = VirtualAlloc(0, last_allocation_size, MEM_COMMIT | MEM_RESERVE,
                                   PAGE_EXECUTE_READWRITE);
#else
    last_allocation = mmap(0, last_allocation_size, PROT_READ | PROT_WRITE | PROT_EXEC,
                           MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (last_allocation == MAP_FAILED) last_allocation = 0;
#endif
    return last_allocation;
}

static void boot_release(void *context, void *memory)
{
    (void)context;
    if (!memory) return;
#if defined(_WIN32)
    (void)VirtualFree(memory, 0, MEM_RELEASE);
#else
    (void)munmap(memory, last_allocation_size);
#endif
}

static FxResult protect_rx(uintptr_t base, uint32_t rx_bytes, uint32_t rw_bytes)
{
    (void)base; (void)rx_bytes; (void)rw_bytes;
    return FX_OK;
}

static void make_port(uint8_t buf[PORT_BYTES], FxCorePort *out_hdr,
                      const uint8_t application[32], const uint8_t core_abi[32],
                      const uint64_t imports[IMPORT_COUNT])
{
    memset(buf, 0x3c, PORT_BYTES);
    FxCorePort port = {
        .magic = FX_CORE_PORT_MAGIC,
        .abi = FX_CORE_PORT_ABI,
        .header_bytes = sizeof(port),
        .rx_bytes = RX_BYTES,
        .rw_file_bytes = RW_FILE_BYTES,
        .rw_mem_bytes = RW_MEM_BYTES,
        .reloc_offset = FILE_DATA,
        .reloc_count = RELOC_COUNT,
        .core_import_count = IMPORT_COUNT,
        .core_import_hashes_offset = 1024u,
        .core_iat_offset = RX_BYTES + 16u,
        .install = 256u,
        .attach = 264u,
        .dispatch = 272u,
    };
    memcpy(port.application, application, 32u);
    memcpy(port.core_abi, core_abi, 32u);
    for (uint32_t i = 0u; i < FX_CORE_PORT_IMPORT_COUNT; ++i)
        port.imports[i] = 512u + 8u * i;
    uint32_t relocs[RELOC_COUNT];
    for (uint32_t i = 0u; i < RELOC_COUNT; ++i)
        relocs[i] = (uint32_t)offsetof(FxCorePort, install) + i * 8u;
    memcpy(buf + FILE_DATA, relocs, sizeof(relocs));
    memcpy(buf + port.core_import_hashes_offset, imports, IMPORT_COUNT * 8u);
    memcpy(buf, &port, sizeof(port));
    port.crc32 = fx_core_port_crc32(buf, PORT_BYTES);
    memcpy(buf, &port, sizeof(port));
    if (out_hdr) *out_hdr = port;
}

static void restamp(uint8_t buf[PORT_BYTES], FxCorePort *hdr)
{
    hdr->crc32 = 0u;
    memcpy(buf, hdr, sizeof(*hdr));
    hdr->crc32 = fx_core_port_crc32(buf, PORT_BYTES);
    memcpy(buf, hdr, sizeof(*hdr));
}

int main(void)
{
    uint8_t application[32], abi[32], other_abi[32], port_image[PORT_BYTES], before[PORT_BYTES];
    memset(application, 0x5a, sizeof(application));
    fx_core_port_abi_digest(abi);
    fx_core_port_abi_digest(other_abi);
    other_abi[0] ^= 1u;
    const uint64_t imports[IMPORT_COUNT] = {UINT64_C(0x10), UINT64_C(0x50), UINT64_C(0x90)};
    FxCorePort port_hdr;
    make_port(port_image, &port_hdr, application, abi, imports);
    memcpy(before, port_image, sizeof(before));

    const FxCardBootIO io = {
        .allocate = boot_allocate,
        .release = boot_release,
    };
    FxCardPayloadBoot boot = {
        .application = application,
        .io = &io,
        .target = "P_TEST",
        .protect_rx = protect_rx,
        .alias_address = (uint64_t)(uintptr_t)control_page,
    };
    CoreLoad load = {
        .boot = &boot,
        .control_alias = (uintptr_t)control_page,
    };
    memcpy(load.core_abi, abi, 32u);

    /* Core rebuild with shifted function addresses and one additive export:
     * the existing Port bytes and semantic ABI remain valid. */
    install_result = FX_OK;
    attach_result = FX_OK;
    assert(publish(&load, port_image, PORT_BYTES) == FX_OK);
    assert(install_calls == 1 && attach_calls == 1);
    assert(memcmp(port_image, before, sizeof(before)) == 0);
    assert(fx_active_port && fx_core_port_validate(port_image, PORT_BYTES, application, abi) == FX_OK);
    FxCorePort live;
    memcpy(&live, fx_active_port, sizeof(live));
    const void *iat[IMPORT_COUNT];
    memcpy(iat, (const uint8_t *)(uintptr_t)fx_active_port + live.core_iat_offset, sizeof(iat));
    assert(iat[0] == &symbol_a && iat[1] == &symbol_b && iat[2] == &symbol_c);

    /* Failures happen before install/attach, leaving the stock route set intact. */
    fx_active_port = 0;
    memcpy(load.core_abi, other_abi, 32u);
    assert(publish(&load, port_image, PORT_BYTES) == FX_INTEGRITY);
    assert(install_calls == 1 && attach_calls == 1 && !fx_active_port);

    memcpy(load.core_abi, abi, 32u);
    uint64_t missing_imports[IMPORT_COUNT] = {UINT64_C(0x10), UINT64_C(0x50), UINT64_C(0x77)};
    make_port(port_image, &port_hdr, application, abi, missing_imports);
    install_result = FX_OK;
    attach_result = FX_OK;
    assert(publish(&load, port_image, PORT_BYTES) == FX_CAPABILITY);
    assert(install_calls == 1 && attach_calls == 1 && !fx_active_port);

    make_port(port_image, &port_hdr, application, abi, imports);
    port_image[300] ^= 1u;
    assert(publish(&load, port_image, PORT_BYTES) == FX_INTEGRITY);
    assert(install_calls == 1 && attach_calls == 1 && !fx_active_port);

    port_image[300] ^= 1u;
    port_hdr.core_iat_offset = RX_BYTES - 8u;
    restamp(port_image, &port_hdr);
    assert(publish(&load, port_image, PORT_BYTES) == FX_BOUNDS);
    assert(install_calls == 1 && attach_calls == 1 && !fx_active_port);

    /* A valid Port whose own install fails must stop before attach and clear
     * the published Port pointer so stock behavior is not replaced. */
    make_port(port_image, &port_hdr, application, abi, imports);
    install_result = FX_IO;
    assert(publish(&load, port_image, PORT_BYTES) == FX_IO);
    assert(install_calls == 2 && attach_calls == 1 && !fx_active_port);
    return 0;
}
