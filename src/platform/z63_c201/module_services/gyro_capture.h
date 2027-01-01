#pragma once

/* The stock getter reads scalar slots only. Latch at the first accepted
 * packet so a delayed drain cannot use a later clip's VR settings. */
static uint32_t capture_vr(void)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    uint32_t (*get)(uint32_t, uint32_t *) =
        (uint32_t (*)(uint32_t, uint32_t *))(uintptr_t)Z63_GYRO_GET_SETTING;
    uint32_t linked = 0u, mode = 0u;
    if (get(Z63_GYRO_VR_LINK, &linked) != 1u || linked > 1u) return 0u;
    if (get(linked ? Z63_GYRO_VR_PHOTO : Z63_GYRO_VR_MOVIE, &mode) != 1u)
        return 0u;
    return mode == 1u || mode == 2u;
#else
    return 0u;
#endif
}

/* Snapshot the active format's own setting slots once. The nine ordinary
 * rate codes match both C2.01 rational tables. Slow-motion codes need a
 * separate capture/playback timebase, so leave them unknown. */
static void capture_format(GyroClipSlot *slot)
{
    static const struct { uint64_t size, rate; } keys[] = {
        {Z63_GYRO_SIZE_0F02, Z63_GYRO_RATE_0F03}, {Z63_GYRO_SIZE_0F3F, Z63_GYRO_RATE_0F40},
        {Z63_GYRO_SIZE_0F41, Z63_GYRO_RATE_0F42}, {Z63_GYRO_SIZE_0F43, Z63_GYRO_RATE_0F44},
        {Z63_GYRO_SIZE_0F4F, Z63_GYRO_RATE_0F51}, {Z63_GYRO_SIZE_0F4E, Z63_GYRO_RATE_0F50}
    };
    static const uint8_t rates[] = {240u, 200u, 120u, 100u, 60u, 50u, 30u, 25u, 24u};
    uint32_t kind = read_u32_safe(Z63_GYRO_REC_FILE_TYPE_ADDR);
    slot->rec_file_type = kind;
    if (!kind || kind > sizeof(keys) / sizeof(keys[0])) return;
    slot->rec_size = read_u32_safe(keys[kind - 1u].size);
    if (slot->fps_source != FX_Z63_GYRO_FPS_SRC_UNKNOWN) return;
    const volatile uint8_t *p = fw_view(keys[kind - 1u].rate, sizeof(uint32_t));
    if (!p) return; /* 0 is the valid 240p selector. */
    uint32_t code = *(const volatile uint32_t *)(const volatile void *)p;
    if (code >= sizeof(rates)) return;
    uint32_t nominal = rates[code];
    slot->fps_num = (code & 1u) ? nominal : nominal * 1000u;
    slot->fps_den = (code & 1u) ? 1u : 1001u;
    slot->fps_source = FX_Z63_GYRO_FPS_SRC_SETTING;
}

#include "gyro_motion.h"
#include "gyro_results.h"

/* Read the published copy, not the receiver's mutable input buffer.
 * Metadata and all payload bytes must describe the same publication. */
static int copy_packet(GyroPacket *p, uint64_t ticks)
{
    const volatile uint8_t *pub = fw_view(Z63_GYRO_PUBLICATION_ADDR, 9u);
    const volatile uint8_t *history = fw_view(Z63_GYRO_HISTORY_ADDR, 0x229u);
    if (!pub || !history) return 0;
    uint32_t seq = motion_u32(pub);
    if (!motion_published(pub, seq)) return 0;
    atomic_thread_fence(memory_order_acquire);
    const volatile uint8_t *src = fw_view(Z63_GYRO_PACKET_BASE + (seq % 3u) * 192u, 144u);
    if (!src) return 0;
    p->ticks = ticks;
    p->sequence = seq;
    for (unsigned i = 0; i < sizeof(p->payload); ++i) p->payload[i] = src[i];
    unsigned cursor = history[0x228];
    unsigned index = (cursor - 1u) & 7u;
    p->slot = (uint8_t)index;
    p->stamp = motion_stamp(history, index);
    p->previous = motion_stamp(history, (index + 7u) & 7u);
    p->count = history[0x220u + index];
    int match = cursor == (seq & 7u);
    for (unsigned axis = 0; axis < 3u; ++axis) {
        for (unsigned j = 0; j < 5u; ++j) {
            int32_t value = (int32_t)motion_u32(history + 64u + axis*160u + index*20u + j*4u);
            if (value != motion_i16(p->payload + 24u*axis + 20u - j*2u)) match = 0;
        }
    }
    atomic_thread_fence(memory_order_acquire);
    if (!motion_published(pub, seq) || cursor != history[0x228] ||
        p->stamp != motion_stamp(history, index)) return 0;
    p->flags = match ? 1u : 0u;
    if (match && p->stamp && p->count && p->count <= 5u &&
        (!p->previous || (p->stamp > p->previous &&
          (p->stamp - p->previous) / 8000u == p->count))) p->flags |= 2u;
    return 1;
}

static int push_packet(GyroClipSlot *slot, uint32_t id, const GyroPacket *arrival)
{
    FxZ63GyroRing *ring = &fxi_gyro.ring;
    uint32_t head = atomic_load_explicit(&ring->head, memory_order_relaxed);
    uint32_t next = (head + 1u) % GYRO_PACKET_CAP;
    if (next == atomic_load_explicit(&ring->tail, memory_order_acquire)) return 0;
    GyroPacketSlot *items = (void *)atomic_load_explicit(&ring->items, memory_order_acquire);
    if (!items) return 0;
    GyroPacket *p = &items[head].wire;
    *p = *arrival;
    uint32_t seq = p->sequence;
    if (atomic_load_explicit(&slot->samples, memory_order_relaxed)) {
        if (seq == slot->motion_serial) return 0;
        if (seq != slot->motion_serial + 1u) p->flags |= 4u;
        if (p->previous != slot->motion_stamp || p->stamp <= slot->motion_stamp)
            p->flags |= 8u;
    }
    items[head].clip = id;
    slot->motion_serial = items[head].wire.sequence;
    slot->motion_stamp = items[head].wire.stamp;
    atomic_store_explicit(&ring->head, next, memory_order_release);
    return 1;
}
