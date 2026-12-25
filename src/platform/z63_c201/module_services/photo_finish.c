/* camera.photo.finish v1 and camera.photo.log v1 on Z6III C2.01. */
#include "services.h"
#include "firmware.h"
#include "ms_addrs.h"
#include "photo_finish.h"
#if defined(__aarch64__) && defined(FX_FREESTANDING)
#include "card_boot_native.h"
#endif

enum { TONE_SDR = 0u, TONE_NLOG = 1u };

typedef struct {
    uint32_t type, format;
    uint16_t y_stride, c_stride, w, h;
    uint16_t in_w, in_h, in_x, in_y;
    uint64_t y, c;
} Descriptor;
_Static_assert(sizeof(Descriptor) == 0x28u, "picture descriptor");

uint32_t fx_photo_finish_place(void) { return fw_route(Z63_PHOTO_DESCRIBE_SITE, Z63_PHOTO_DESCRIBE_STOCK); }
uint32_t fx_photo_log_place(void) { return fw_route(Z63_PHOTO_TONE_SITE, Z63_PHOTO_TONE_STOCK); }
uint32_t fx_photo_ms(void)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return (uint32_t)fx_card_boot_clock_ms(0);
#else
    return (uint32_t)(fw_ticks() * 1000u / fw_rate());
#endif
}
int fx_photo_wait(void)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return fx_card_boot_wait_ms(0, 1u) == FX_OK;
#else
    return 0;
#endif
}
void fx_photo_sync(void *memory, uint64_t bytes) { fw_flush((uintptr_t)memory, bytes); }

static uint32_t stock_property(uint32_t id)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return ((uint32_t (*)(uint32_t))(uintptr_t)Z63_GRID_STOCK_PROPERTY)(id);
#else
    (void)id;
    return 0u;
#endif
}

static uint32_t release_mode(void)
{
    if (stock_property(Z63_PHOTO_KEY_DRIVE) != 1u) return 0u;
    return stock_property(Z63_PHOTO_KEY_RELEASE);
}
static uint32_t burst(void) { return (release_mode() - 1u) < 6u; }

uint32_t fx_z63_photo_tone(uint64_t settings, uint32_t stock)
{
    if (!fx_z63_service_master_allowed()) return stock;
    return fx_photo_developed(settings, stock == TONE_SDR && !(burst() && fx_photo_finish_wanted())) ? TONE_NLOG : stock;
}

static int picture_memory(uint64_t at, uint64_t bytes)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    if (!((at >= Z63_PHOTO_WIN0_BEGIN && at + bytes <= Z63_PHOTO_WIN0_END) ||
          (at >= Z63_PHOTO_WIN1_BEGIN && at + bytes <= Z63_PHOTO_WIN1_END))) return 0;
#endif
    return fw_view(at, 1u) && fw_view(at + bytes - 1u, 1u);
}
static uint32_t look(const Descriptor *d, FxPhotoFound *f)
{
    if (d->type != 1u || d->format) return FX_PHOTO_FORMAT;
    if (d->w < 16u || d->h < 16u || d->y_stride < d->w || d->c_stride < d->w) return FX_PHOTO_SIZE;
    uint32_t x = 0u, y = 0u, w = d->w, h = d->h;
    if (d->in_w && d->in_h) {
        if ((uint32_t)d->in_x + d->in_w > w || (uint32_t)d->in_y + d->in_h > h) return FX_PHOTO_SIZE;
        x = (d->in_x + 1u) & ~1u; y = d->in_y; w = d->in_x + d->in_w - x; h = d->in_h;
    }
    w &= ~1u;
    if (w < 16u || h < 16u || w > d->w) return FX_PHOTO_SIZE;
    if (!picture_memory(d->y, (uint64_t)d->y_stride * d->h) ||
        !picture_memory(d->c, (uint64_t)d->c_stride * d->h)) return FX_PHOTO_MEMORY;
    f->y = (uint8_t *)(uintptr_t)d->y + (uint64_t)y * d->y_stride + x;
    f->c = (uint8_t *)(uintptr_t)d->c + (uint64_t)y * d->c_stride + x;
    f->y_stride = d->y_stride; f->c_stride = d->c_stride;
    f->picture.width = w; f->picture.height = h;
    return 0u;
}
void fx_z63_photo_finished(uint64_t descriptor, uint64_t settings, uint64_t return_address)
{
    if (!fx_z63_service_master_allowed()) return;
    static const uint32_t steps[5] = {
        Z63_PHOTO_STEP0, Z63_PHOTO_STEP1, Z63_PHOTO_STEP2, Z63_PHOTO_STEP3, Z63_PHOTO_STEP4
    };
    uint32_t step = 0u;
    while (step < 5u && steps[step] != return_address) ++step;
    if (step == 5u || !descriptor || !fx_photo_finish_wanted()) return;
    const Descriptor d = *(const Descriptor *)(uintptr_t)descriptor;
    FxPhotoFound f = {
        .picture = {.step = step, .format = d.format, .posture = FX_PHOTO_POSTURE_UNKNOWN},
        .photo = settings, .memory = d.y,
        .pass = step == 2u ? FX_PHOTO_FIRST : step ? FX_PHOTO_ONCE : FX_PHOTO_AGAIN
    };
    if (FW_AT(uint8_t, Z63_ORIENT_POSTURE_VALID) == 1u) {
        const uint32_t posture = FW_AT(uint32_t, Z63_ORIENT_POSTURE_WORD);
        if (posture <= FX_PHOTO_UPSIDE_DOWN) f.picture.posture = posture;
    }
    f.burst = burst();
    f.picture.refused = look(&d, &f);
    fx_photo_finished(&f);
}

const FxZ63ModuleService fx_z63_photo_finish_service = {.shared = fx_photo_finish};
const FxZ63ModuleService fx_z63_photo_log_service = {.call = fx_photo_log_call, .stop = fx_photo_log_stop};
