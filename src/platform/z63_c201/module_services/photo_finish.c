/* camera.photo.finish v1 and camera.photo.log v1 on the Z6III C2.01; the services are src/services/photo_finish.c.
 *
 * A picture is described to the firmware's last steps by one function; the Port's code runs when it returns, on the
 * camera's photo task. The log service develops with the camera's own N-Log set. */
#include "services.h"
#include "firmware.h"
#include "services/photo_finish.h"
#include "../../../card_boot_native.h"

#define DESCRIBE_SITE  UINT64_C(0x41057aec)
#define DESCRIBE_STOCK UINT32_C(0xaa0103e3)    /* mov x3, x1 */
#define TONE_SITE      UINT64_C(0x4104bc5c)
#define TONE_STOCK     UINT32_C(0xb9599828)    /* ldr w8, [x1, #0x1998] */
#define POSTURE_VALID  UINT64_C(0xa02f88e70)
#define POSTURE_WORD   UINT64_C(0xa02f88f18)
enum { TONE_SDR = 0u, TONE_NLOG = 1u };

/* what the firmware function fills in */
typedef struct {
    uint32_t type, format;                     /* format 0: 8 bit 4:2:2, luma and chroma planes */
    uint16_t y_stride, c_stride, w, h;
    uint16_t in_w, in_h, in_x, in_y;           /* the part inside black borders */
    uint64_t y, c;
} Descriptor;
_Static_assert(sizeof(Descriptor) == 0x28u, "picture descriptor");

uint32_t fx_photo_finish_place(void) { return fw_route(DESCRIBE_SITE, DESCRIBE_STOCK); }
uint32_t fx_photo_log_place(void) { return fw_route(TONE_SITE, TONE_STOCK); }
uint32_t fx_photo_ms(void) { return (uint32_t)fx_card_boot_clock_ms(0); }
int fx_photo_wait(void) { return fx_card_boot_wait_ms(0, 1u) == FX_OK; }
void fx_photo_sync(void *memory, uint64_t bytes) { fw_flush((uintptr_t)memory, bytes); }

/* the release mode: 0 single, 1 and 2 continuous, 3..6 C15, C30, C60, C120, then the self-timer */
extern uint32_t fx_z63_photo_tools_release_mode(void);
static uint32_t burst(void) { return fx_z63_photo_tools_release_mode() - 1u < 6u; }

/* settings: the shot's settings block, the same from development to the last step */
uint32_t fx_z63_photo_tone(uint64_t settings, uint32_t stock)
{
    /* a photo that no module will get stays ordinary: log is only the first half of a look */
    return fx_photo_developed(settings, stock == TONE_SDR && !(burst() && fx_photo_finish_wanted())) ? TONE_NLOG : stock;
}

static int picture_memory(uint64_t at, uint64_t bytes)
{
#if defined(__aarch64__)
    /* the two cached windows of the camera's picture memory */
    if (!((at >= UINT64_C(0x840000000) && at + bytes <= UINT64_C(0x900000000)) ||
          (at >= UINT64_C(0xa19800000) && at + bytes <= UINT64_C(0xa40000000)))) return 0;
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
        x = (d->in_x + 1u) & ~1u; y = d->in_y; w = d->in_x + d->in_w - x; h = d->in_h;     /* chroma pairs stay whole */
    }
    w &= ~1u;
    if (w < 16u || h < 16u || w > d->w) return FX_PHOTO_SIZE;
    if (!picture_memory(d->y, (uint64_t)d->y_stride * d->h) || !picture_memory(d->c, (uint64_t)d->c_stride * d->h)) return FX_PHOTO_MEMORY;
    f->y = (uint8_t *)(uintptr_t)d->y + (uint64_t)y * d->y_stride + x;
    f->c = (uint8_t *)(uintptr_t)d->c + (uint64_t)y * d->c_stride + x;
    f->y_stride = d->y_stride; f->c_stride = d->c_stride;
    f->picture.width = w; f->picture.height = h;
    return 0u;
}
void fx_z63_photo_finished(uint64_t descriptor, uint64_t settings, uint64_t return_address)
{
    /* the callers; step 2 can be followed by step 0 with the same picture */
    static const uint32_t steps[5] = {0x40e8b7d8u, 0x40e8d740u, 0x40e8dc1cu, 0x40e8e930u, 0x40e95774u};
    uint32_t step = 0u;
    while (step < 5u && steps[step] != return_address) ++step;
    if (step == 5u || !descriptor || !fx_photo_finish_wanted()) return;
    const Descriptor d = *(const Descriptor *)(uintptr_t)descriptor;
    FxPhotoFound f = {.picture = {.step = step, .format = d.format, .posture = FX_PHOTO_POSTURE_UNKNOWN}, .photo = settings, .memory = d.y,
                      .pass = step == 2u ? FX_PHOTO_FIRST : step ? FX_PHOTO_ONCE : FX_PHOTO_AGAIN};
    if (FW_AT(uint8_t, POSTURE_VALID) == 1u) {
        const uint32_t posture = FW_AT(uint32_t, POSTURE_WORD);
        if (posture <= FX_PHOTO_UPSIDE_DOWN) f.picture.posture = posture;
    }
    f.burst = burst();
    f.picture.refused = look(&d, &f);
    fx_photo_finished(&f);
}

const FxZ63ModuleService fx_z63_photo_finish_service = {.shared = fx_photo_finish};
const FxZ63ModuleService fx_z63_photo_log_service = {.call = fx_photo_log_call, .stop = fx_photo_log_stop};
