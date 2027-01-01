/* Private to gyro_hooks.c. The clip owns both descriptors until release. */
#pragma once

int fxi_gyro_media_removed(void)
{
    /* The oldest clip owns both descriptors until RELEASE, even during another take. */
    if (fx_port_media_removed()) return 1;
    uint32_t id = atomic_load_explicit(&fxi_gyro_clip_oldest, memory_order_acquire);
    uint32_t word = atomic_load_explicit(&fxi_gyro_clip, memory_order_acquire);
    /* The create hook publishes the path and its epoch through HAS_PATH. */
    if (fxi_gyro_clip_id(word) == id && !(word & GYRO_CLIP_HAS_PATH)) return 0;
    const GyroClipSlot *slot = &fxi_gyro_clips[id % GYRO_CLIPS];
    return slot->path[0] && slot->media_epoch != fx_port_drive_epoch(slot->path[0]);
}

/* --- Firmware wrappers (PIE-safe typed calls on target; host test hooks) --- */
#if defined(__aarch64__) && defined(FX_FREESTANDING)
static void gyro_dma_sync(const void *buf, uint32_t len)
{
    if (!buf || !len) return;
    uintptr_t a = (uintptr_t)buf;
    uintptr_t end = a + len;
    __asm__ volatile("dsb sy" ::: "memory");
    for (uintptr_t p = a & ~(uintptr_t)63u; p < end; p += 64u)
        __asm__ volatile("dc civac, %0" :: "r"(p) : "memory");
    __asm__ volatile("dsb sy" ::: "memory");
}
int32_t fxi_gyro_card_open(const char *path, uint32_t flags, uint32_t attr)
{
    if (fxi_gyro_media_removed()) return -1;
    return ((int32_t (*)(const char *, uint32_t, uint32_t))(uintptr_t)Z63_GYRO_CARD_OPEN_FN)(path, flags, attr);
}
uint32_t fxi_gyro_card_write(int32_t fd, const void *buf, uint32_t bytes, uint32_t *done)
{
    if (bytes > sizeof(fxi_gyro_bounce)) return (uint32_t)FX_ARGUMENT;
    if (buf != fxi_gyro_bounce) memcpy(fxi_gyro_bounce, buf, bytes);
    gyro_dma_sync(fxi_gyro_bounce, bytes);
    if (fxi_gyro_media_removed()) return (uint32_t)FX_INTERRUPTED;
    return ((uint32_t (*)(int32_t, const void *, uint32_t, uint32_t *, void *))(uintptr_t)Z63_GYRO_CARD_WRITE_FN)(
        fd, fxi_gyro_bounce, bytes, done, 0);
}
uint32_t fxi_gyro_card_close(int32_t fd)
{
    if (fxi_gyro_media_removed()) return (uint32_t)FX_INTERRUPTED;
    return ((uint32_t (*)(int32_t))(uintptr_t)Z63_GYRO_CARD_CLOSE_FN)(fd);
}
uint32_t fxi_gyro_card_remove(const char *path)
{
    if (fxi_gyro_media_removed()) return (uint32_t)FX_INTERRUPTED;
    return ((uint32_t (*)(const char *))(uintptr_t)Z63_GYRO_CARD_REMOVE_FN)(path);
}
uint32_t fxi_gyro_card_rename(const char *from, const char *to)
{
    if (fxi_gyro_media_removed()) return (uint32_t)FX_INTERRUPTED;
    return ((uint32_t (*)(const char *, const char *))(uintptr_t)Z63_GYRO_CARD_RENAME_FN)(from, to);
}
#else
__attribute__((weak)) void *fx_test_gyro_alloc(uint32_t bytes)
{
    static FxZ63GyroSample raw[FX_Z63_GYRO_RING_CAP];
    static FxZ63GyroMotionWire motion[GYRO_MOTION_CAP];
    static FxZ63GyroResultWire results[GYRO_RESULT_CAP];
    if (bytes == sizeof(raw)) return raw;
    if (bytes == sizeof(motion)) return motion;
    return bytes == sizeof(results) ? results : 0;
}
__attribute__((weak)) int32_t fx_test_gyro_open(const char *p, uint32_t f, uint32_t a)
{
    (void)p; (void)f; (void)a; return -1;
}
#define GYRO_HOST_IO_ERR ((uint32_t)FX_IO)
__attribute__((weak)) uint32_t fx_test_gyro_write(int32_t fd, const void *d, uint32_t n, uint32_t *done)
{
    (void)fd; (void)d; (void)n; if (done) *done = 0u; return GYRO_HOST_IO_ERR;
}
__attribute__((weak)) uint32_t fx_test_gyro_close(int32_t fd)
{
    (void)fd; return GYRO_HOST_IO_ERR;
}
__attribute__((weak)) uint32_t fx_test_gyro_remove(const char *p)
{
    (void)p; return GYRO_HOST_IO_ERR;
}
__attribute__((weak)) uint32_t fx_test_gyro_rename(const char *from, const char *to)
{
    (void)from; (void)to; return GYRO_HOST_IO_ERR;
}
int32_t fxi_gyro_card_open(const char *p, uint32_t f, uint32_t a)
{
    return fxi_gyro_media_removed() ? -1 : fx_test_gyro_open(p, f, a);
}
uint32_t fxi_gyro_card_write(int32_t fd, const void *d, uint32_t n, uint32_t *done)
{
    return fxi_gyro_media_removed() ? (uint32_t)FX_INTERRUPTED : fx_test_gyro_write(fd, d, n, done);
}
uint32_t fxi_gyro_card_close(int32_t fd)
{
    return fxi_gyro_media_removed() ? (uint32_t)FX_INTERRUPTED : fx_test_gyro_close(fd);
}
uint32_t fxi_gyro_card_remove(const char *p)
{
    return fxi_gyro_media_removed() ? (uint32_t)FX_INTERRUPTED : fx_test_gyro_remove(p);
}
uint32_t fxi_gyro_card_rename(const char *f, const char *t)
{
    return fxi_gyro_media_removed() ? (uint32_t)FX_INTERRUPTED : fx_test_gyro_rename(f, t);
}
static void *stock_pool_alloc(uint32_t bytes, uint32_t keep) { (void)keep; return fx_test_gyro_alloc(bytes); }
#endif
