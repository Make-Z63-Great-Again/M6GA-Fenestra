#include "../src/platform/z63_c201/record_session.h"
#include "../src/platform/z63_c201/port.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

static FxZ63PortState host_port;
uint32_t fx_test_z63_movie_state;
uint32_t fx_test_z63_rec_file_type, fx_test_z63_rec_size;
uint32_t fx_test_z63_media_error;
int fx_test_z63_boot_card_ready;
int fx_z63_port_media_removed(void) { return 0; }
void fx_z63_port_media_latch(FxZ63PortState *state, uint32_t error) { (void)state; (void)error; }
void fx_z63_port_card_io_rejected(void) {}
uint32_t fx_z63_media_stock_remount(const void *context) { (void)context; return 0u; }
int32_t fx_z63_stock_journal_native_open(const char *path, uint32_t flags, uint32_t attributes)
{ (void)path; (void)flags; (void)attributes; return -1; }
uint32_t fx_z63_stock_journal_native_write(int32_t fd, const void *data, uint32_t bytes, uint32_t *done, void *arg)
{ (void)fd; (void)data; (void)bytes; (void)done; (void)arg; return UINT32_C(0x80000001); }
uint32_t fx_z63_stock_journal_native_remove(const char *path) { (void)path; return UINT32_C(0x80000001); }
uint32_t fx_z63_stock_directory_open(const char *path, int32_t *directory)
{ (void)path; if (directory) *directory = -1; return UINT32_C(0x80000001); }
uint32_t fx_z63_stock_directory_next(int32_t directory, void *entry)
{ (void)directory; (void)entry; return UINT32_C(0x80000001); }
uint32_t fx_z63_stock_directory_close(int32_t directory) { (void)directory; return UINT32_C(0x80000001); }
uint32_t fx_z63_stock_pixel_card_rename(const char *from, const char *to)
{ (void)from; (void)to; return UINT32_C(0x80000001); }
uint32_t fx_z63_stock_card_mkdir(const char *path) { (void)path; return UINT32_C(0x80000001); }
uint32_t fx_z63_stock_card_seek64(int32_t fd, int64_t offset, uint32_t whence, uint64_t *position)
{ (void)fd; (void)offset; (void)whence; if (position) *position = 0u; return UINT32_C(0x80000001); }

uint64_t fx_z63_movie_stock_open(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    (void)a0; (void)a1; (void)a2; (void)a3;
    return UINT64_MAX;
}
uint64_t fx_z63_movie_stock_stop(void) { return 0u; }
uint32_t fx_z63_movie_stock_flush(uint32_t handle) { (void)handle; return 0u; }
uint64_t fx_z63_movie_stock_close(uint64_t handle) { (void)handle; return 0u; }
uint64_t fx_z63_movie_stock_write(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 0u;
}
uint64_t fx_z63_media_stock_xlate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 0u;
}
uint64_t fx_z63_thermal_stock_sample(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                     uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 0u;
}
uint64_t fx_z63_thermal_stock_event(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                    uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 0u;
}

static uint32_t releases;

uint64_t fx_z63_record_stock_release(void) { return ++releases; }

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
void *fx_memcpy(void *dst, const void *src, size_t bytes) { return memcpy(dst, src, bytes); }
void *fx_memset(void *dst, int value, size_t bytes) { return memset(dst, value, bytes); }

static uint64_t release(void) {
    return fx_z63_record_release(0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u);
}

/* Every ordinary recording ends here. */
static void test_release(void) {
    memset(&host_port, 0, sizeof(host_port));
    fx_z63_record_session_init(&host_port.record);
    fx_z63_item51_init(&host_port.item51);
    uint32_t epoch = atomic_load(&host_port.movie_trace.session_epoch);
    assert(release() == 1u && releases == 1u);
    assert(atomic_load(&host_port.movie_trace.session_epoch) == epoch + 1u);
    assert(atomic_load(&host_port.video_lock) == 0u);

    /* A lock that never comes free: stock still releases, nothing else moves. */
    atomic_store(&host_port.video_lock, 1u);
    assert(release() == 2u);
    assert(atomic_load(&host_port.movie_trace.session_epoch) == epoch + 1u);
    assert(atomic_load(&host_port.video_lock) == 1u);
    atomic_store(&host_port.video_lock, 0u);

    atomic_store(&host_port.record.phase, FX_Z63_RECORD_ACTIVE);
    assert(fx_z63_record_active());
    assert(release() == 3u);
    assert(atomic_load(&host_port.movie_trace.session_epoch) == epoch + 1u);
    atomic_store(&host_port.record.phase, FX_Z63_RECORD_IDLE);
    assert(!fx_z63_record_active());
}

int main(void) {
    test_release();
    return 0;
}
