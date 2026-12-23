#include "photo_color.h"
#include "item51.h"
#include "port.h"
#include "fenestra_memory.h"
#include "route_site.h"

#define READ_SETTING UINT64_C(0x41006700)
#define WRITE_SETTING UINT64_C(0x403ffcd4)
#define PICTURE_CONTROL FX_Z63_KEY_PICTURE_CONTROL
#define WB_MODE FX_Z63_KEY_WB_MODE
#define WB_AUTO_TYPE FX_Z63_KEY_WB_AUTO_TYPE
#define PHOTO_CONTEXT UINT32_C(0x06000016)
#define MOVIE_STATE UINT64_C(0xa03d857e0)
#define PC_BASE_STYLES 8u
#define PC_MAX 36u
#define WB_MAX 9u

/* ABI v1 shared with Z63-Ultra 15b7855. */
enum { COLOR_READ, COLOR_NEXT_PC, COLOR_NEXT_WB, COLOR_NEXT_WB_VARIANT, COLOR_NEXT_NP3 };
typedef struct {
    uint32_t picture_control, wb_mode, wb_variant, np3_slot;
} ColorReply;
_Static_assert(sizeof(ColorReply) == 16u, "photo color v1");

extern uint32_t fx_z63_color_read_setting(uint32_t, uint32_t *);
extern uint32_t fx_z63_color_write_setting(uint32_t, uint32_t);

#if defined(__aarch64__)
static uint32_t stock_word(uint64_t address) {
    return *(const volatile uint32_t *)(uintptr_t)address;
}

extern void fx_z63_photo_exposure_gate(void);
static int write_site_ok(void) {
    /* photo_enhance routes this leaf: accept the Port's own branch too. */
    return fx_z63_route_site_ok((const volatile uint32_t *)(uintptr_t)WRITE_SETTING,
                                UINT32_C(0x14337dbf),
                                (uintptr_t)fx_z63_photo_exposure_gate);
}

static int setting_groups_ready(void) {
    const volatile uint8_t *ready = (const volatile uint8_t *)(uintptr_t)UINT64_C(0xa03f09068);
    /* Group 5 holds the PC/WB/NP3 values read below. The stock leaf itself
     * validates the group table and the photo-context key in group 0. */
    return ready[5] == 1u;
}

static uint32_t movie_state(void) {
    return *(const volatile uint32_t *)(uintptr_t)MOVIE_STATE;
}
#else
extern uint32_t fx_test_z63_color_stock_word(uint64_t);
extern int fx_test_z63_color_setting_groups_ready(void);
extern uint32_t fx_test_z63_color_movie_state;
extern uint32_t fx_test_z63_color_write_setting(uint32_t, uint32_t);
#define stock_word fx_test_z63_color_stock_word
#define write_site_ok() (stock_word(WRITE_SETTING) == UINT32_C(0x14337dbf))
#define setting_groups_ready fx_test_z63_color_setting_groups_ready
#define movie_state() fx_test_z63_color_movie_state
#define fx_z63_color_write_setting fx_test_z63_color_write_setting
#endif

static int preimage(int writing) {
    if (stock_word(READ_SETTING) != UINT32_C(0x2a0003e8)) return 0;
    if (!writing) return 1;
    return write_site_ok() ? 2 : 3;
}

static FxResult read_state(ColorReply *out) {
    uint32_t mode, picture_control, context;
    if (!setting_groups_ready()) return FX_STATE;
    if (!fx_z63_color_read_setting(PICTURE_CONTROL, &picture_control) ||
        !fx_z63_color_read_setting(WB_MODE, &mode) ||
        !fx_z63_color_read_setting(PHOTO_CONTEXT, &context)) return FX_STATE;
    ColorReply reply = {.picture_control = picture_control <= PC_MAX ? picture_control : UINT32_MAX,
                        .wb_mode = mode <= WB_MAX ? mode : UINT32_MAX,
                        .wb_variant = UINT32_MAX, .np3_slot = 0u};
    if (!mode) {
        uint32_t variant;
        if (fx_z63_color_read_setting(WB_AUTO_TYPE, &variant) && variant <= 2u)
            reply.wb_variant = variant;
    }
    (void)context;
    *out = reply;
    return FX_OK;
}

static FxResult write_verify(uint32_t key, uint32_t value) {
    uint32_t readback;
    if (fx_z63_color_write_setting(key, value) != 1u) return FX_IO;
    if (!fx_z63_color_read_setting(key, &readback)) return FX_STATE;
    return readback == value ? FX_OK : FX_INTEGRITY;
}

static FxResult access(const FxServiceRequest *q, FxServiceReply *a, FxZ63PortState *port) {
    if (q->arg[2] > COLOR_NEXT_NP3 || q->arg[3] ||
        q->bytes != (q->arg[2] == COLOR_NEXT_NP3 ? sizeof(uint32_t) : 0u))
        return FX_ARGUMENT;
    if (!fx_z63_port_admits_modules() ||
        (atomic_load_explicit(&port->settings, memory_order_acquire) & FX_Z63_SETTINGS_STOP))
        return FX_INTERRUPTED;
    const int writing = q->arg[2] != COLOR_READ;
    const int pre = preimage(writing);
    if (!pre) return FX_INTEGRITY;
    if (pre == 3) return FX_CAPABILITY;
    if (writing) {
        uint32_t context;
        if (movie_state() != 0u || fx_z63_item51_movie_file_open()) return FX_STATE;
        if (!fx_z63_color_read_setting(PHOTO_CONTEXT, &context) || context != 0u)
            return FX_STATE;
    }

    ColorReply current;
    FxResult result = read_state(&current);
    if (result != FX_OK) return result;
    switch (q->arg[2]) {
    case COLOR_READ:
        break;
    case COLOR_NEXT_PC:
        if (current.picture_control >= PC_BASE_STYLES) return FX_STATE;
        result = write_verify(PICTURE_CONTROL, (current.picture_control + 1u) % PC_BASE_STYLES);
        break;
    case COLOR_NEXT_WB:
        /* Legacy photo_presets WLM sends op 2 as COLOR_RESTORE with 0 bytes.
         * Fail closed so RESTORE cannot silently mutate the user's WB setting
         * until the plugin/Port opcode contract is realigned and tested. */
        return FX_CAPABILITY;
    case COLOR_NEXT_WB_VARIANT:
        if (current.wb_mode != 0u || current.wb_variant > 2u) return FX_STATE;
        result = write_verify(WB_AUTO_TYPE, (current.wb_variant + 1u) % 3u);
        break;
    case COLOR_NEXT_NP3:
        /* 0x07000526 is stock flash TTL compensation, not the Picture Control
         * selector.  No safe creative-slot writer is proven on C2.01. */
        return FX_CAPABILITY;
    }
    if (result != FX_OK) return result;
    if (writing) {
        result = read_state(&current);
        if (result != FX_OK) return result;
    }
    memcpy(a->data, &current, sizeof(current));
    a->bytes = sizeof(current);
    return FX_OK;
}

FxResult fx_z63_photo_color(uint32_t op, const FxServiceRequest *q, FxServiceReply *a) {
    if (op == FX_RESOURCE_ATTACH || op == FX_RESOURCE_DETACH) return FX_OK;
    if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
    if (!q || !a) return FX_ARGUMENT;
    a->bytes = 0u;
    FxZ63PortState *port = fx_z63_port_state();
    if (!port) return FX_STATE;
    if (atomic_exchange_explicit(&port->color_lock, 1u, memory_order_acquire)) return FX_BUSY;
    const FxResult result = access(q, a, port);
    atomic_store_explicit(&port->color_lock, 0u, memory_order_release);
    return result;
}
