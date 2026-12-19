#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/pixel_shift.h"
#include "../src/platform/z63_c201/pixel_shift_file.h"
#include "../src/platform/z63_c201/pixel_shift_menu.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#undef memset
#undef memcpy
#undef memmove
#undef memcmp

static FxZ63PortState host_port;
static int gate_allowed = 1;

void *fx_memset(void *dst, int value, size_t bytes)
{
    return memset(dst, value, bytes);
}

void *fx_memcpy(void *dst, const void *src, size_t bytes)
{
    return memcpy(dst, src, bytes);
}

void *fx_memmove(void *dst, const void *src, size_t bytes)
{
    return memmove(dst, src, bytes);
}

int fx_memcmp(const void *left, const void *right, size_t bytes)
{
    return memcmp(left, right, bytes);
}

FxZ63PortState *fx_z63_port_state(void)
{
    return &host_port;
}

int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id)
{
    (void)port;
    /* Match the real gate's catalog-id lookup, not the provider binding name. */
    return gate_allowed && id && strcmp(id, "pixel_shift_merge") == 0;
}

FxZ63RecordSession *fx_z63_record_session_state(void)
{
    return NULL;
}

uint32_t fx_test_z63_movie_state;
static int runner_calls;

static int test_runner(FxZ63PortState *port, void *ctx)
{
    (void)port;
    (void)ctx;
    ++runner_calls;
    return FX_OK;
}

static FxNativeRow stock_rows[11];
static uintptr_t stock_events[11];
static FxNativeEvent stock_chain[18];
static FxNativeDescriptor stock_descriptor;
static FxNativePage stock_page;
static uint8_t stock_header[272];
static uintptr_t stock_callbacks[5];
static int stock_ready;

static void init_stock_page(void)
{
    if (stock_ready)
        return;
    memset(stock_rows, 0, sizeof(stock_rows));
    for (uint32_t i = 0u; i < 11u; ++i)
        stock_rows[i].word[6] = i;
    memset(stock_chain, 0, sizeof(stock_chain));
    stock_chain[0].event = 0x2abu;
    stock_chain[1].event = 0x2b3u;
    stock_chain[2].event = 0x2b8u;
    stock_chain[3].event = 0x2ccu;
    stock_chain[4].event = 0x2dbu;
    stock_chain[5].event = 0x3f2u;
    for (uint32_t i = 0u; i < 11u; ++i)
        stock_events[i] = (uintptr_t)stock_chain;
    memset(stock_header, 0, sizeof(stock_header));
    memset(stock_callbacks, 0, sizeof(stock_callbacks));
    stock_callbacks[2] = (uintptr_t)0x403c32c8u;
    memset(&stock_descriptor, 0, sizeof(stock_descriptor));
    stock_descriptor.flags = 0x1002u;
    stock_descriptor.header = (uintptr_t)stock_header;
    stock_descriptor.rows = (uintptr_t)stock_rows;
    stock_descriptor.events = (uintptr_t)stock_events;
    stock_descriptor.count = 11u;
    memset(&stock_page, 0, sizeof(stock_page));
    stock_page.identity = 0x33b0002u;
    stock_page.descriptor = (uintptr_t)&stock_descriptor;
    stock_page.callbacks = (uintptr_t)stock_callbacks;
    stock_ready = 1;
}

FxNativePage *fx_z63_page_original(uint32_t group, uint32_t id)
{
    init_stock_page();
    return group == 2u && (id & 65535u) == 0x33bu ? &stock_page : NULL;
}

void *fx_card_boot_allocate(void *ctx, uint32_t bytes)
{
    (void)ctx;
    return malloc(bytes);
}

void fx_card_boot_release(void *ctx, void *memory)
{
    (void)ctx;
    free(memory);
}

static void reset_port(void)
{
    memset(&host_port, 0, sizeof(host_port));
    fx_z63_item51_init(&host_port.item51);
    fx_z63_pixel_shift_init(&host_port.pixel_shift);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    gate_allowed = 1;
}

static void install_frames(uint32_t count)
{
    static char paths[FX_Z63_PIXEL_MAX_FRAMES][FX_Z63_PIXEL_PATH_BYTES];
    const char *pointers[FX_Z63_PIXEL_MAX_FRAMES];
    uint64_t sizes[FX_Z63_PIXEL_MAX_FRAMES];
    for (uint32_t i = 0u; i < count; ++i) {
        (void)snprintf(paths[i], sizeof(paths[i]),
                       "A:\\DCIM\\100NIKON\\DSC_%04u.NEF", i + 1u);
        pointers[i] = paths[i];
        sizes[i] = UINT64_C(1000000) + i;
    }
    assert(fx_z63_pixel_shift_set_frames(&host_port, pointers, sizes, count) == 1);
}

static void select_size(uint32_t size)
{
    (void)fx_z63_pixel_shift_clear(&host_port);
    while (fx_z63_pixel_shift_size(&host_port) != size)
        assert(fx_z63_pixel_shift_cycle_size(&host_port) == 1);
    for (uint32_t i = 0u; i < size; ++i)
        assert(fx_z63_pixel_shift_toggle(&host_port, i) == 1);
    uint32_t selected = 0u;
    assert(fx_z63_pixel_shift_group_valid(&host_port, &selected) == 1);
    assert(selected == size);
}

static void make_job(nefx_job *job, uint32_t frames, uint32_t bits)
{
    memset(job, 0, sizeof(*job));
    job->width = 4200u;
    job->height = 7u;
    job->frame_count = frames;
    job->sample_bits = bits;
    job->cfa = NEFX_RGGB;
    job->layout = NEFX_LAYOUT_BAYER;
    for (uint32_t i = 0u; i < frames; ++i) {
        switch (i & 3u) {
        case 0u: job->shift[i].dx = 0; job->shift[i].dy = 0; break;
        case 1u: job->shift[i].dx = 2; job->shift[i].dy = 0; break;
        case 2u: job->shift[i].dx = 0; job->shift[i].dy = 2; break;
        default: job->shift[i].dx = -2; job->shift[i].dy = 0; break;
        }
    }
}

typedef struct {
    uint32_t base;
    uint32_t reads;
} SampleSource;

static int read_span(void *ctx, uint32_t frame, uint32_t row, uint32_t x,
                     uint32_t samples, uint8_t *bytes)
{
    SampleSource *source = (SampleSource *)ctx;
    (void)row;
    (void)x;
    uint32_t value = source->base + (frame & 1u);
    for (uint32_t i = 0u; i < samples; ++i) {
        bytes[2u * i] = (uint8_t)(value & 0xffu);
        bytes[2u * i + 1u] = (uint8_t)((value >> 8) & 0xffu);
    }
    ++source->reads;
    return 0;
}

typedef struct {
    uint8_t data[65536];
    uint8_t published[65536];
    uint32_t length, published_length;
    int begins, commits, aborts, fail_commit;
    uint64_t staged;
} MemorySink;

static int memory_begin(void *ctx, const nefx_output *output)
{
    MemorySink *sink = (MemorySink *)ctx;
    if (output->byte_count > sizeof(sink->data))
        return 1;
    sink->length = 0u;
    sink->staged = 0u;
    ++sink->begins;
    return 0;
}

static int memory_stage(void *ctx, uint32_t row, uint32_t x, uint32_t pixels,
                        const uint8_t *bytes)
{
    MemorySink *sink = (MemorySink *)ctx;
    (void)row;
    (void)x;
    uint32_t length = pixels * 2u;
    if (sink->length + length > sizeof(sink->data))
        return 1;
    memcpy(sink->data + sink->length, bytes, length);
    sink->length += length;
    sink->staged += pixels;
    return 0;
}

static int memory_commit(void *ctx)
{
    MemorySink *sink = (MemorySink *)ctx;
    if (sink->fail_commit)
        return 1;
    memcpy(sink->published, sink->data, sink->length);
    sink->published_length = sink->length;
    ++sink->commits;
    return 0;
}

static void memory_abort(void *ctx)
{
    MemorySink *sink = (MemorySink *)ctx;
    ++sink->aborts;
    sink->length = 0u;
}

typedef struct {
    uint32_t limit, calls, progress;
} CancelObserver;

static int cancelled_cb(void *ctx)
{
    CancelObserver *observer = (CancelObserver *)ctx;
    ++observer->calls;
    return observer->calls >= observer->limit;
}

static void progress_cb(void *ctx, nefx_progress_phase phase,
                        uint64_t staged, uint64_t total)
{
    CancelObserver *observer = (CancelObserver *)ctx;
    (void)phase;
    (void)staged;
    (void)total;
    ++observer->progress;
}

static void expect_samples(const uint8_t *bytes, uint32_t length, uint32_t expected)
{
    assert((length & 1u) == 0u);
    for (uint32_t i = 0u; i < length; i += 2u) {
        uint32_t value = (uint32_t)bytes[i] | (uint32_t)bytes[i + 1u] << 8;
        assert(value == expected);
    }
}

static void test_chunked_groups(void)
{
    static const uint32_t sizes[] = {4u, 8u, 16u, 32u};
    reset_port();
    install_frames(32u);
    for (uint32_t index = 0u; index < 4u; ++index) {
        uint32_t size = sizes[index];
        uint32_t bits = index < 2u ? 14u : 16u;
        uint32_t base = bits == 14u ? 8000u : 40000u;
        select_size(size);
        nefx_job job;
        make_job(&job, size, bits);
        SampleSource source = {base, 0u};
        nefx_source reader = {&source, read_span};
        MemorySink state;
        memset(&state, 0, sizeof(state));
        nefx_sink sink = {&state, memory_begin, memory_stage,
                          memory_commit, memory_abort};
        nefx_status status = fx_z63_pixel_shift_merge(&host_port, &job, &reader,
                                                      &sink, NULL);
        assert(status == NEFX_OK);
        assert(state.begins == 1 && state.commits == 1 && state.aborts == 0);
        assert(state.length == 4196u * 5u * 2u);
        assert(state.published_length == state.length);
        expect_samples(state.published, state.published_length, base + 1u);
        assert(source.reads >= size * 2u);
        assert(atomic_load(&host_port.pixel_shift.progress_total) == 4196u * 5u);
    }
}

static void test_failure_cancel_and_gate(void)
{
    reset_port();
    install_frames(8u);
    select_size(8u);
    nefx_job job;
    make_job(&job, 8u, 16u);
    SampleSource source = {40000u, 0u};
    nefx_source reader = {&source, read_span};
    MemorySink state;
    memset(&state, 0, sizeof(state));
    state.published_length = 4u;
    uint8_t old[4] = {9u, 8u, 7u, 6u};
    memcpy(state.published, old, 4u);
    state.fail_commit = 1;
    nefx_sink sink = {&state, memory_begin, memory_stage,
                      memory_commit, memory_abort};
    assert(fx_z63_pixel_shift_merge(&host_port, &job, &reader, &sink, NULL) ==
           NEFX_COMMIT_FAILED);
    assert(state.commits == 0 && state.aborts == 1 && state.published_length == 4u);
    assert(memcmp(state.published, old, 4u) == 0);

    state.fail_commit = 0;
    state.aborts = 0;
    CancelObserver observer = {2u, 0u, 0u};
    nefx_observer watch = {&observer, cancelled_cb, progress_cb};
    assert(fx_z63_pixel_shift_merge(&host_port, &job, &reader, &sink, &watch) ==
           NEFX_CANCELLED);
    assert(state.aborts == 1 && state.commits == 0);
    atomic_store(&host_port.pixel_shift.merge_state, FX_Z63_PIXEL_MERGE_IDLE);
    atomic_store(&host_port.pixel_shift.last_result, 0u);

    assert(fx_z63_pixel_shift_on_complete(&host_port, 7u) == 1);
    assert(atomic_load(&host_port.pixel_shift.last_status) == 7u);
    gate_allowed = 0;
    assert(fx_z63_pixel_shift_allowed(&host_port) == 0);
    assert(fx_z63_pixel_shift_cycle_size(&host_port) == 0);
    assert(fx_z63_pixel_shift_toggle(&host_port, 0u) == 0);
    assert(fx_z63_pixel_shift_merge(&host_port, &job, &reader, &sink, NULL) ==
           NEFX_INVALID_ARGUMENT);
    fx_z63_pixel_shift_reset(&host_port);
    assert(host_port.pixel_shift.frame_count == 0u);
    assert(fx_z63_pixel_shift_size(&host_port) == 4u);
    gate_allowed = 1;

    reset_port();
    install_frames(8u);
    select_size(8u);
    assert(fx_z63_pixel_shift_run_selected(&host_port) == FX_CAPABILITY);
    fx_z63_pixel_shift_set_runner(&host_port, test_runner, NULL);
    assert(fx_z63_pixel_shift_run_selected(&host_port) == FX_OK);
    assert(runner_calls == 1);
}

typedef struct {
    char name[FX_Z63_PIXEL_PATH_BYTES + 8u];
    uint8_t data[65536];
    uint32_t length;
    int used;
} MemFile;

typedef struct {
    MemFile files[4];
    int rename_fail;
} MemFs;

static MemFile *memfile_find(MemFs *fs, const char *name)
{
    for (uint32_t i = 0u; i < 4u; ++i)
        if (fs->files[i].used && strcmp(fs->files[i].name, name) == 0)
            return &fs->files[i];
    return NULL;
}

static int memfs_open_write(void *ctx, const char *path)
{
    MemFs *fs = (MemFs *)ctx;
    MemFile *file = memfile_find(fs, path);
    if (!file) {
        for (uint32_t i = 0u; i < 4u; ++i) {
            if (!fs->files[i].used) {
                file = &fs->files[i];
                break;
            }
        }
    }
    if (!file)
        return -1;
    memset(file, 0, sizeof(*file));
    (void)snprintf(file->name, sizeof(file->name), "%s", path);
    file->used = 1;
    return (int)(file - fs->files);
}

static int memfs_write(void *ctx, int fd, const uint8_t *bytes, uint32_t length)
{
    MemFs *fs = (MemFs *)ctx;
    if (fd < 0 || fd >= 4 || !fs->files[fd].used ||
        fs->files[fd].length + length > sizeof(fs->files[fd].data))
        return -1;
    memcpy(fs->files[fd].data + fs->files[fd].length, bytes, length);
    fs->files[fd].length += length;
    return 0;
}

static int memfs_close(void *ctx, int fd)
{
    (void)ctx;
    return fd >= 0 && fd < 4 ? 0 : -1;
}

static int memfs_exists(void *ctx, const char *path)
{
    return memfile_find((MemFs *)ctx, path) != NULL;
}

static int memfs_rename(void *ctx, const char *from, const char *to)
{
    MemFs *fs = (MemFs *)ctx;
    if (fs->rename_fail || memfile_find(fs, to))
        return -1;
    MemFile *file = memfile_find(fs, from);
    if (!file)
        return -1;
    (void)snprintf(file->name, sizeof(file->name), "%s", to);
    return 0;
}

static int memfs_remove(void *ctx, const char *path)
{
    MemFile *file = memfile_find((MemFs *)ctx, path);
    if (!file)
        return -1;
    file->used = 0;
    file->length = 0u;
    return 0;
}

static void memfs_put(MemFs *fs, const char *name, const uint8_t *data,
                      uint32_t length)
{
    int fd = memfs_open_write(fs, name);
    assert(fd >= 0);
    assert(memfs_write(fs, fd, data, length) == 0);
    assert(memfs_close(fs, fd) == 0);
}

static void test_file_sink(void)
{
    char output[FX_Z63_PIXEL_PATH_BYTES];
    assert(fx_z63_pixel_shift_output_path(
               "A:\\DCIM\\100NIKON\\DSC_0001.NEF", output, sizeof(output)) == 1);
    assert(strcmp(output, "A:\\DCIM\\100NIKON\\DSC_0001_MERGED.NEFX") == 0);
    assert(fx_z63_pixel_shift_output_path("A:\\DCIM\\X.JPG", output,
                                          sizeof(output)) == 0);
    assert(fx_z63_pixel_shift_output_path("A:\\DCIM\\X.NEF", output, 8u) == 0);

    reset_port();
    install_frames(8u);
    select_size(8u);
    nefx_job job;
    make_job(&job, 8u, 16u);
    SampleSource source = {40000u, 0u};
    nefx_source reader = {&source, read_span};
    MemFs fs;
    memset(&fs, 0, sizeof(fs));
    FxZ63NefxFileOps ops = {
        &fs, memfs_open_write, memfs_write, memfs_close,
        memfs_exists, memfs_rename, memfs_remove
    };
    static const char temp_name[] = "A:\\DCIM\\100NIKON\\DSC_0001_MERGED.NEFX.TMP";
    uint8_t stale[200];
    memset(stale, 0xa5, sizeof(stale));
    memfs_put(&fs, temp_name, stale, (uint32_t)sizeof(stale));
    assert(memfile_find(&fs, temp_name) != NULL);
    FxZ63NefxFileSink file_sink;
    assert(fx_z63_nefx_file_sink_prepare(&file_sink, &ops, output, 8u) == 1);
    nefx_sink sink;
    fx_z63_nefx_file_sink_bind(&file_sink, &sink);
    assert(fx_z63_pixel_shift_merge(&host_port, &job, &reader, &sink, NULL) ==
           NEFX_OK);
    MemFile *merged = memfile_find(&fs, output);
    assert(merged != NULL);
    assert(fs.files[0].used == 1 && strcmp(fs.files[0].name, output) == 0);
    assert(memfile_find(&fs, temp_name) == NULL);
    assert(merged->length == FX_Z63_NEFX_HEADER_BYTES + 4196u * 5u * 2u);
    assert(memcmp(merged->data, "FNX1", 4u) == 0);
    assert(merged->data[16] == (uint8_t)(4196u & 0xffu));
    assert(merged->data[17] == (uint8_t)((4196u >> 8) & 0xffu));
    assert(merged->data[20] == 5u);
    assert(merged->data[24] == 8u);
    expect_samples(merged->data + FX_Z63_NEFX_HEADER_BYTES,
                   merged->length - FX_Z63_NEFX_HEADER_BYTES, 40001u);

    uint32_t saved = merged->length;
    uint8_t saved_head[64];
    memcpy(saved_head, merged->data, sizeof(saved_head));
    assert(fx_z63_pixel_shift_merge(&host_port, &job, &reader, &sink, NULL) ==
           NEFX_COMMIT_FAILED);
    assert(memfile_find(&fs, "A:\\DCIM\\100NIKON\\DSC_0001_MERGED.NEFX.TMP") == NULL);
    merged = memfile_find(&fs, output);
    assert(merged && merged->length == saved);
    assert(memcmp(merged->data, saved_head, sizeof(saved_head)) == 0);

    fs.rename_fail = 1;
    char second[FX_Z63_PIXEL_PATH_BYTES];
    assert(fx_z63_pixel_shift_output_path(
               "A:\\DCIM\\100NIKON\\DSC_0002.NEF", second, sizeof(second)) == 1);
    FxZ63NefxFileSink second_sink;
    assert(fx_z63_nefx_file_sink_prepare(&second_sink, &ops, second, 8u) == 1);
    static const char second_temp[] = "A:\\DCIM\\100NIKON\\DSC_0002_MERGED.NEFX.TMP";
    memfs_put(&fs, second_temp, stale, (uint32_t)sizeof(stale));
    assert(memfile_find(&fs, second_temp) != NULL);
    fx_z63_nefx_file_sink_bind(&second_sink, &sink);
    assert(fx_z63_pixel_shift_merge(&host_port, &job, &reader, &sink, NULL) ==
           NEFX_COMMIT_FAILED);
    assert(memfile_find(&fs, second) == NULL);
    assert(memfile_find(&fs, second_temp) == NULL);
}

static void test_menu_layout(void)
{
    reset_port();
    init_stock_page();
    FxZ63PixelShiftMenu *menu = NULL;
    FxNativePage *page = fx_z63_pixel_menu_page(&menu, &host_port, 0x33bu);
    assert(page != NULL && page->identity == 0x33b0002u);
    const FxNativeDescriptor *desc =
        (const FxNativeDescriptor *)(uintptr_t)page->descriptor;
    assert(desc && desc->count == 12u);
    assert(((const FxNativeRow *)(uintptr_t)desc->rows)[11].word[0] ==
           FX_Z63_PIXEL_TEXT_ROW);
    assert(((const FxNativeRow *)(uintptr_t)desc->rows)[11].word[6] ==
           FX_Z63_PIXEL_ROW_ID);
    page = fx_z63_pixel_menu_page(&menu, &host_port, FX_Z63_PIXEL_PAGE);
    assert(page != NULL && ((const FxNativeDescriptor *)(uintptr_t)page->descriptor)->count == 5u);
    page = fx_z63_pixel_menu_page(&menu, &host_port, FX_Z63_PIXEL_FRAMES_PAGE);
    assert(page != NULL);
    desc = (const FxNativeDescriptor *)(uintptr_t)page->descriptor;
    assert(desc && desc->count == 32u);
    assert(((const FxNativeRow *)(uintptr_t)desc->rows)[31].word[0] ==
           FX_Z63_PIXEL_TEXT_FRAME_BASE + 31u);
    free(menu);
}

static void test_text(void)
{
    reset_port();
    install_frames(4u);
    atomic_store(&host_port.pixel_shift.group_size, 4u);
    assert(fx_z63_pixel_shift_toggle(&host_port, 0u) == 1);
    const uint16_t *text = NULL;
    uint32_t bytes = 0u;
    assert(fx_z63_pixel_shift_text(&host_port, 9, FX_Z63_PIXEL_TEXT_ROW,
                                   &text, &bytes) == 1);
    assert(bytes > 0u && text[0] != 0u);
    assert(fx_z63_pixel_shift_text(&host_port, 9, FX_Z63_PIXEL_TEXT_FRAME_BASE,
                                   &text, &bytes) == 1);
    assert(text[0] == 0x2713u);
    assert(fx_z63_pixel_shift_text(&host_port, 9, FX_Z63_PIXEL_TEXT_STATUS,
                                   &text, &bytes) == 1);
    assert(bytes > 0u);
}

int main(void)
{
    test_chunked_groups();
    test_failure_cancel_and_gate();
    test_file_sink();
    test_menu_layout();
    test_text();
    puts("z63 pixel shift fixture: PASS");
    return 0;
}
