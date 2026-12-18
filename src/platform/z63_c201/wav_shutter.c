/* Card WAV shutter sound: strict parse at selection, stock fallback on any
 * missing sink, busy state, or disabled gate. */
#include "wav_shutter.h"
#include "fenestra_gate.h"
#include "fenestra_memory.h"
#include "port.h"
#include "storage_paths.h"
#include "../../card_boot_native.h"

extern uint64_t fx_z63_wav_stock_play(uint64_t, uint64_t, uint64_t, uint64_t,
                                      uint64_t, uint64_t, uint64_t, uint64_t);

#if defined(__aarch64__)
static const char *const wav_paths[FX_Z63_WAV_SHUTTER_PRESETS] = {
    FX_Z63_CONFIG_DIR "\\SND\\SHUT1.WAV",
    FX_Z63_CONFIG_DIR "\\SND\\SHUT2.WAV",
    FX_Z63_CONFIG_DIR "\\SND\\SHUT3.WAV",
    FX_Z63_CONFIG_DIR "\\SND\\SHUT4.WAV",
};
#endif

static _Atomic(FxZ63WavShutterSink) wav_sink;

static int wav_take(FxZ63WavShutter *state, int spin)
{
    uint32_t tries = 0u;
    while (atomic_exchange_explicit(&state->lock, 1u, memory_order_acquire)) {
        if (!spin || ++tries >= 200000u)
            return 0;
#if defined(__aarch64__)
        __asm__ volatile("yield");
#endif
    }
    return 1;
}

static void wav_give(FxZ63WavShutter *state)
{
    atomic_store_explicit(&state->lock, 0u, memory_order_release);
}

static void wav_clear_view(FxZ63WavShutter *state)
{
    state->file_bytes = 0u;
    state->view.pcm = 0;
    state->view.pcm_bytes = 0u;
    state->view.sample_rate_hz = 0u;
    state->view.frame_count = 0u;
    state->view.duration_ms_floor = 0u;
    state->view.channels = 0u;
    state->view.bytes_per_frame = 0u;
}

#if defined(__aarch64__)
static int wav_read_preset(uint32_t preset, uint8_t *buffer,
                           uint32_t capacity, uint32_t *out_bytes)
{
    if (!buffer || !out_bytes || preset == 0u ||
        preset > FX_Z63_WAV_SHUTTER_PRESETS)
        return 0;
    int fd = fx_card_boot_open(0, wav_paths[preset - 1u], FX_TEXT_READ);
    if (fd < 0)
        return 0;
    uint32_t total = 0u;
    for (;;) {
        uint32_t chunk = 0u;
        uint32_t want = capacity - total;
        if (want > 4096u)
            want = 4096u;
        uint32_t rc = fx_card_boot_read_native(0, fd, buffer + total, want, &chunk);
        if (rc != 0u || chunk > want) {
            (void)fx_card_boot_close(0, fd);
            return 0;
        }
        total += chunk;
        if (chunk == 0u || total == capacity)
            break;
    }
    (void)fx_card_boot_close(0, fd);
    if (total == 0u)
        return 0;
    *out_bytes = total;
    return 1;
}
#else
extern int fx_test_z63_wav_read(uint32_t preset, uint8_t *buffer,
                                uint32_t capacity, uint32_t *out_bytes);
static int wav_read_preset(uint32_t preset, uint8_t *buffer,
                           uint32_t capacity, uint32_t *out_bytes)
{
    return fx_test_z63_wav_read(preset, buffer, capacity, out_bytes);
}
#endif

int fx_z63_wav_shutter_allowed(const FxZ63PortState *port)
{
    return port && fx_z63_item51_master(&port->item51) &&
        fx_z63_fenestra_feature_allowed(port, FX_Z63_WAV_SHUTTER_FEATURE_ID);
}

uint32_t fx_z63_wav_shutter_selected(const FxZ63PortState *port)
{
    if (!port || !fx_z63_wav_shutter_allowed(port))
        return 0u;
    uint32_t selected = atomic_load_explicit(&port->wav_shutter.selected,
                                             memory_order_acquire);
    return selected <= FX_Z63_WAV_SHUTTER_PRESETS ? selected : 0u;
}

int fx_z63_wav_shutter_select(FxZ63PortState *port, uint32_t preset)
{
    if (!port || !fx_z63_wav_shutter_allowed(port) ||
        preset > FX_Z63_WAV_SHUTTER_PRESETS)
        return 0;
    FxZ63WavShutter *state = &port->wav_shutter;
    if (!wav_take(state, 1))
        return 0;
    int ok = 0;
    if (preset == 0u) {
        wav_clear_view(state);
        atomic_store_explicit(&state->selected, 0u, memory_order_release);
        state->last_result = WAV_SHUTTER_OK;
        ok = 1;
    } else {
        if (!state->file)
            state->file = (uint8_t *)fx_card_boot_allocate(
                0, WAV_SHUTTER_MAX_FILE_BYTES + 1u);
        if (state->file) {
            uint32_t bytes = 0u;
            if (wav_read_preset(preset, state->file,
                                WAV_SHUTTER_MAX_FILE_BYTES + 1u, &bytes)) {
                wav_shutter_view view;
                wav_shutter_result result =
                    wav_shutter_parse(state->file, bytes, &view);
                state->last_result = result;
                if (result == WAV_SHUTTER_OK) {
                    state->view = view;
                    state->file_bytes = bytes;
                    atomic_store_explicit(&state->selected, preset,
                                          memory_order_release);
                    ok = 1;
                } else {
                    wav_clear_view(state);
                    atomic_store_explicit(&state->selected, 0u,
                                          memory_order_release);
                }
            } else {
                state->last_result = WAV_SHUTTER_INVALID_ARGUMENT;
                wav_clear_view(state);
                atomic_store_explicit(&state->selected, 0u, memory_order_release);
            }
        } else {
            state->last_result = WAV_SHUTTER_LIMIT;
        }
    }
    wav_give(state);
    return ok;
}

void fx_z63_wav_shutter_rollback(FxZ63PortState *port)
{
    if (!port)
        return;
    FxZ63WavShutter *state = &port->wav_shutter;
    if (!wav_take(state, 1))
        return;
    if (state->file)
        fx_card_boot_release(0, state->file);
    state->file = 0;
    wav_clear_view(state);
    atomic_store_explicit(&state->selected, 0u, memory_order_release);
    state->last_result = WAV_SHUTTER_OK;
    wav_give(state);
}

void fx_z63_wav_shutter_bind_sink(FxZ63WavShutterSink sink)
{
    atomic_store_explicit(&wav_sink, sink, memory_order_release);
}

uint64_t fx_z63_wav_shutter_play(uint64_t sound_id, uint64_t callback,
                                 uint64_t a2, uint64_t a3, uint64_t a4,
                                 uint64_t a5, uint64_t a6, uint64_t a7)
{
    FxZ63PortState *port = fx_z63_port_state();
    if (port && sound_id == 7u && fx_z63_wav_shutter_allowed(port)) {
        FxZ63WavShutter *state = &port->wav_shutter;
        if (wav_take(state, 0)) {
            int played = 0;
            if (atomic_load_explicit(&state->selected, memory_order_acquire) != 0u &&
                state->view.pcm && state->view.pcm_bytes) {
                FxZ63WavShutterSink sink =
                    atomic_load_explicit(&wav_sink, memory_order_acquire);
                if (sink)
                    played = sink(&state->view, (uint32_t)sound_id);
            }
            wav_give(state);
            if (played)
                return 1u;
        }
    }
    return fx_z63_wav_stock_play(sound_id, callback, a2, a3, a4, a5, a6, a7);
}
