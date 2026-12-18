#include "photo_tools.h"
#include "fenestra_gate.h"
#include "item51.h"
#include "port.h"

#define PHOTO_MENU_PREIMAGE_GET_WORD UINT32_C(0x14337cfb)
#define PHOTO_MENU_PREIMAGE_SET_WORD UINT32_C(0x14337dbf)
#define PHOTO_LEAF_GET_WORD UINT32_C(0xa9bf4ffe)
#define PHOTO_LEAF_SET_WORD UINT32_C(0xf81d0ffe)
#define PHOTO_UI_FIND_WORD UINT32_C(0xf940280a)
#define PHOTO_UI_SELECT_WORD UINT32_C(0xa9bd5ffe)
#define PHOTO_UI_STATE_WORD UINT32_C(0xd2996a08)
#define PHOTO_UI_ITEM_WORD UINT32_C(0xf81e0ffe)
#define PHOTO_UI_FOCUS_WORD UINT32_C(0xf81d0ffe)
#define PHOTO_UI_ENTER_WORD UINT32_C(0xf81e0ffe)

extern uint32_t fx_z63_photo_setting_get(uint32_t);
extern uint32_t fx_z63_photo_setting_set(uint32_t, uint32_t);

#if defined(__aarch64__)
static int photo_preimage_ok(void) {
    const volatile uint32_t *get = (const volatile uint32_t *)(uintptr_t)UINT64_C(0x403ffcd0);
    const volatile uint32_t *set = (const volatile uint32_t *)(uintptr_t)UINT64_C(0x403ffcd4);
    if (*get != PHOTO_MENU_PREIMAGE_GET_WORD ||
        *set != PHOTO_MENU_PREIMAGE_SET_WORD ||
        *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x410df0bc) != PHOTO_LEAF_GET_WORD ||
        *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x410df3d0) != PHOTO_LEAF_SET_WORD ||
        *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x403c07b8) != PHOTO_UI_FIND_WORD ||
        *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x403c2f78) != PHOTO_UI_SELECT_WORD ||
        *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x403bf168) != PHOTO_UI_STATE_WORD ||
        *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x403c0f8c) != PHOTO_UI_ITEM_WORD ||
        *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x403c0ffc) != PHOTO_UI_FOCUS_WORD ||
        *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x406087a0) != PHOTO_UI_ENTER_WORD)
        return 0;
    return 1;
}
#else
extern int fx_test_z63_photo_preimage_ok;
#define photo_preimage_ok() (fx_test_z63_photo_preimage_ok != 0)
#endif

static int valid_area(uint32_t area) {
    return area == FX_Z63_PHOTO_AREA_FX || area == FX_Z63_PHOTO_AREA_DX ||
        area == FX_Z63_PHOTO_AREA_43 || area == FX_Z63_PHOTO_AREA_239 ||
        area == FX_Z63_PHOTO_AREA_169 || area == FX_Z63_PHOTO_AREA_6524 ||
        area == FX_Z63_PHOTO_AREA_11;
}

static int stock_area(uint32_t area) {
    return area == FX_Z63_PHOTO_AREA_FX || area == FX_Z63_PHOTO_AREA_DX ||
        area == FX_Z63_PHOTO_AREA_169 || area == FX_Z63_PHOTO_AREA_11;
}

static int custom_area(uint32_t area) {
    return area == FX_Z63_PHOTO_AREA_43 || area == FX_Z63_PHOTO_AREA_239 ||
        area == FX_Z63_PHOTO_AREA_6524;
}

static int photo_take(FxZ63PhotoTools *photo) {
    if (!photo) return 0;
    for (uint32_t spin = 0u; spin < 64u; ++spin) {
        uint32_t expected = 0u;
        if (atomic_compare_exchange_weak_explicit(&photo->lock, &expected, 1u,
                                                  memory_order_acquire, memory_order_relaxed))
            return 1;
    }
    return 0;
}

static void photo_give(FxZ63PhotoTools *photo) {
    atomic_store_explicit(&photo->lock, 0u, memory_order_release);
}

void fx_z63_photo_tools_init(FxZ63PhotoTools *photo) {
    if (!photo) return;
    atomic_init(&photo->lock, 0u);
    atomic_init(&photo->sdr_heif, 0u);
    atomic_init(&photo->image_area, FX_Z63_PHOTO_AREA_FX);
    atomic_init(&photo->raw_uncropped, 0u);
    atomic_init(&photo->stock_area, FX_Z63_PHOTO_AREA_FX);
    atomic_init(&photo->selected_custom, 0u);
}

static int photo_admitted(const FxZ63PortState *port) {
    return port && fx_z63_item51_master(&port->item51) &&
        fx_z63_fenestra_feature_allowed(port, FX_Z63_PHOTO_TOOLS_FEATURE);
}

int fx_z63_photo_tools_menu_allowed(const FxZ63PortState *port) {
    return photo_admitted(port);
}

int fx_z63_photo_tools_sdr_heif(const FxZ63PortState *port) {
    return port && photo_admitted(port) &&
        atomic_load_explicit(&port->photo.sdr_heif, memory_order_acquire) != 0u;
}

int fx_z63_photo_tools_raw_uncropped(const FxZ63PortState *port) {
    return port && photo_admitted(port) &&
        atomic_load_explicit(&port->photo.raw_uncropped, memory_order_acquire) != 0u;
}

uint32_t fx_z63_photo_tools_image_area(const FxZ63PortState *port) {
    if (!port || !photo_admitted(port)) return FX_Z63_PHOTO_AREA_FX;
    uint32_t area = atomic_load_explicit(&port->photo.image_area, memory_order_acquire);
    return valid_area(area) ? area : FX_Z63_PHOTO_AREA_FX;
}

static int ordinary_photo_mode(void) {
    return fx_z63_photo_setting_get(FX_Z63_PHOTO_KEY_RELEASE) <= 2u;
}

static int photo_common_selectable(FxZ63PortState *port) {
    return photo_admitted(port) && !fx_z63_item51_record_busy() && photo_preimage_ok();
}

static int photo_selectable(FxZ63PortState *port) {
    return photo_common_selectable(port) && ordinary_photo_mode();
}

static void sync_state(FxZ63PhotoTools *photo, uint32_t area) {
    atomic_store_explicit(&photo->image_area, area, memory_order_release);
    atomic_store_explicit(&photo->selected_custom,
                          custom_area(area) ? 1u : 0u, memory_order_release);
    if (stock_area(area))
        atomic_store_explicit(&photo->stock_area, area, memory_order_release);
    else if (!valid_area(atomic_load_explicit(&photo->stock_area, memory_order_acquire)))
        atomic_store_explicit(&photo->stock_area, FX_Z63_PHOTO_AREA_FX, memory_order_release);
}

void fx_z63_photo_tools_arm(FxZ63PortState *port) {
    if (!port) return;
    FxZ63PhotoTools *photo = &port->photo;
    if (!photo_take(photo)) return;
    uint32_t area = atomic_load_explicit(&photo->image_area, memory_order_acquire);
    if (!valid_area(area)) area = FX_Z63_PHOTO_AREA_FX;
    atomic_store_explicit(&photo->sdr_heif, 0u, memory_order_release);
    atomic_store_explicit(&photo->raw_uncropped, 0u, memory_order_release);
    sync_state(photo, area);
    photo_give(photo);
}

void fx_z63_photo_tools_reset(FxZ63PortState *port) {
    if (!port) return;
    FxZ63PhotoTools *photo = &port->photo;
    atomic_store_explicit(&photo->sdr_heif, 0u, memory_order_release);
    atomic_store_explicit(&photo->image_area, FX_Z63_PHOTO_AREA_FX, memory_order_release);
    atomic_store_explicit(&photo->raw_uncropped, 0u, memory_order_release);
    atomic_store_explicit(&photo->stock_area, FX_Z63_PHOTO_AREA_FX, memory_order_release);
    atomic_store_explicit(&photo->selected_custom, 0u, memory_order_release);
}

static FxResult write_verify_area(uint32_t expected, uint32_t value) {
    uint32_t readback = expected;
    if (fx_z63_photo_setting_set(FX_Z63_PHOTO_KEY_IMAGE_AREA, value) == 1u) {
        readback = fx_z63_photo_setting_get(FX_Z63_PHOTO_KEY_IMAGE_AREA);
        if (readback == value) return FX_OK;
    }
    (void)fx_z63_photo_setting_set(FX_Z63_PHOTO_KEY_IMAGE_AREA, expected);
    return FX_INTEGRITY;
}

FxResult fx_z63_photo_tools_rollback(FxZ63PortState *port) {
    if (!port) return FX_ARGUMENT;
    if (!atomic_load_explicit(&port->fenestra_booted, memory_order_acquire)) {
        fx_z63_photo_tools_reset(port);
        return FX_OK;
    }
    if (!photo_preimage_ok()) {
        fx_z63_photo_tools_reset(port);
        return FX_INTEGRITY;
    }
    FxZ63PhotoTools *photo = &port->photo;
    if (!photo_take(photo)) return FX_BUSY;
    uint32_t current = fx_z63_photo_setting_get(FX_Z63_PHOTO_KEY_IMAGE_AREA);
    uint32_t stock = atomic_load_explicit(&photo->stock_area, memory_order_acquire);
    if (!stock_area(stock)) stock = FX_Z63_PHOTO_AREA_FX;
    FxResult result = FX_OK;
    if (custom_area(current) || atomic_load_explicit(&photo->selected_custom, memory_order_acquire)) {
        if (current != stock)
            result = write_verify_area(current, stock);
    } else if (stock_area(current)) {
        stock = current;
    }
    atomic_store_explicit(&photo->sdr_heif, 0u, memory_order_release);
    atomic_store_explicit(&photo->raw_uncropped, 0u, memory_order_release);
    atomic_store_explicit(&photo->stock_area, stock, memory_order_release);
    atomic_store_explicit(&photo->image_area, result == FX_OK ? stock : current, memory_order_release);
    atomic_store_explicit(&photo->selected_custom,
                          result == FX_OK ? 0u : (uint32_t)custom_area(current),
                          memory_order_release);
    photo_give(photo);
    return result;
}

FxResult fx_z63_photo_tools_select_sdr(FxZ63PortState *port, int heif) {
    if (!port) return FX_ARGUMENT;
    if (!photo_common_selectable(port) || (heif && !ordinary_photo_mode()))
        return FX_CAPABILITY;
    FxZ63PhotoTools *photo = &port->photo;
    if (!photo_take(photo)) return FX_BUSY;
    uint32_t tone = fx_z63_photo_setting_get(FX_Z63_PHOTO_KEY_TONE_MODE);
    FxResult result = FX_OK;
    if (tone != 0u) {
        uint32_t readback = tone;
        if (fx_z63_photo_setting_set(FX_Z63_PHOTO_KEY_TONE_MODE, 0u) != 1u ||
            (readback = fx_z63_photo_setting_get(FX_Z63_PHOTO_KEY_TONE_MODE)) != 0u) {
            (void)fx_z63_photo_setting_set(FX_Z63_PHOTO_KEY_TONE_MODE, tone);
            result = FX_INTEGRITY;
        }
    }
    if (result == FX_OK)
        atomic_store_explicit(&photo->sdr_heif, heif ? 1u : 0u, memory_order_release);
    photo_give(photo);
    return result;
}

FxResult fx_z63_photo_tools_select_area(FxZ63PortState *port, uint32_t area) {
    if (!port || !valid_area(area)) return FX_ARGUMENT;
    if (!photo_common_selectable(port) ||
        (!stock_area(area) && !ordinary_photo_mode()))
        return FX_CAPABILITY;
    FxZ63PhotoTools *photo = &port->photo;
    if (!photo_take(photo)) return FX_BUSY;
    uint32_t current = fx_z63_photo_setting_get(FX_Z63_PHOTO_KEY_IMAGE_AREA);
    uint32_t stock = atomic_load_explicit(&photo->stock_area, memory_order_acquire);
    if (!valid_area(current)) current = FX_Z63_PHOTO_AREA_FX;
    if (!stock_area(stock)) stock = FX_Z63_PHOTO_AREA_FX;
    if (custom_area(area) && stock_area(current)) stock = current;
    if (stock_area(area)) stock = area;
    FxResult result = FX_OK;
    if (current != area) result = write_verify_area(current, area);
    if (result == FX_OK) {
        atomic_store_explicit(&photo->stock_area, stock, memory_order_release);
        atomic_store_explicit(&photo->image_area, area, memory_order_release);
        atomic_store_explicit(&photo->selected_custom,
                              custom_area(area) ? 1u : 0u, memory_order_release);
    }
    photo_give(photo);
    return result;
}

FxResult fx_z63_photo_tools_toggle_raw(FxZ63PortState *port) {
    if (!port) return FX_ARGUMENT;
    if (!photo_selectable(port)) return FX_CAPABILITY;
    FxZ63PhotoTools *photo = &port->photo;
    if (!photo_take(photo)) return FX_BUSY;
    uint32_t value = atomic_load_explicit(&photo->raw_uncropped, memory_order_acquire);
    atomic_store_explicit(&photo->raw_uncropped, value ? 0u : 1u, memory_order_release);
    photo_give(photo);
    return FX_OK;
}

int fx_z63_photo_tools_sync_area(FxZ63PortState *port, uint32_t *area) {
    if (!port || !area || !photo_preimage_ok()) return 0;
    uint32_t value = fx_z63_photo_setting_get(FX_Z63_PHOTO_KEY_IMAGE_AREA);
    if (!valid_area(value)) return 0;
    FxZ63PhotoTools *photo = &port->photo;
    if (!photo_take(photo)) return 0;
    sync_state(photo, value);
    photo_give(photo);
    *area = value;
    return 1;
}
