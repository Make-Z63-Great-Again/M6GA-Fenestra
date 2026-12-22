/* What the Port puts back when a plugin goes away: Fn3 table words and the
 * desqueeze rows. */
#ifdef _WIN32
#include <windows.h>
#else
#define _GNU_SOURCE
#include <sys/mman.h>
#endif
#include "../src/platform/z63_c201/sdk_services/z63_fn3.c"
#include "../src/platform/z63_c201/sdk_services/z63_desqueeze.h"
#include "../src/platform/z63_c201/desqueeze_hook.h"

#undef NDEBUG
#include <assert.h>
#include <stdio.h>

static int aborted, refuse_code;
int fx_card_port_boot_aborted(void) { return aborted; }
int fx_card_boot_code_writable(uintptr_t va, uint32_t bytes) { (void)va; (void)bytes; return 1; }
FxResult fx_card_boot_code_write(uintptr_t va, const void *data, uint32_t bytes) {
    if (refuse_code) return FX_CAPABILITY;
    memcpy((void *)va, data, bytes);
    return FX_OK;
}
FxResult fx_card_boot_patch(uintptr_t va, uint32_t expected, uint32_t target) {
    (void)va; (void)expected; (void)target; return FX_CAPABILITY;
}
int fx_z63_callback_attached(uint32_t kind) { (void)kind; return 0; }
FxResult fx_z63_callback_call(uint32_t feature, uint32_t kind,
                              uint32_t arg0, uint32_t arg1, uint32_t timeout_ms) {
    (void)feature; (void)kind; (void)arg0; (void)arg1; (void)timeout_ms; return FX_CAPABILITY;
}
int32_t fx_z63_callback_post(uint32_t feature, uint32_t kind,
                             uint32_t arg0, uint32_t arg1) {
    (void)feature; (void)kind; (void)arg0; (void)arg1; return -1;
}
uint32_t fx_z63_photo_setting_get(uint32_t key) { return key; }
uint32_t fx_z63_photo_setting_set(uint32_t key, uint32_t value) { (void)key; return value; }

int32_t fx_z63_journal_native_open(const char *path, uint32_t flags, uint32_t mode) {
    (void)path; (void)flags; (void)mode; return -1;
}
uint32_t fx_z63_journal_native_write(int32_t fd, const void *data, uint32_t bytes,
                                     uint32_t *written, void *context) {
    (void)fd; (void)data; (void)bytes; (void)written; (void)context; return 1u;
}
uint32_t fx_card_boot_close(void *context, int32_t fd) { (void)context; (void)fd; return 0u; }
uint64_t fx_card_boot_clock_ms(void *context) { (void)context; return 0u; }

static uint32_t shown_rows;
int fx_z63_desq_rows_valid(uint32_t rows) { return rows != 7u; }
void fx_z63_desq_set_rows(uint32_t rows) { shown_rows = rows; }

static FxResult store(const FxPlatformOwner *owner, uint64_t va, uint32_t value) {
    FxZ63Fn3Word word = {0};
    FxServiceRequest request = {0};
    word.va = va;
    word.value = value;
    request.bytes = (uint32_t)sizeof(word);
    memcpy(request.data, &word, sizeof(word));
    return store_words(owner, &request);
}

static FxResult patch(const FxPlatformOwner *owner, uint64_t va, uint32_t from, uint32_t to) {
    FxZ63Fn3Patch one = {0};
    FxServiceRequest request = {0};
    one.va = va;
    one.expected = from;
    one.target = to;
    request.bytes = (uint32_t)sizeof(one);
    memcpy(request.data, &one, sizeof(one));
    return patch_many(owner, &request);
}

static FxResult write_code(uint64_t va, uint32_t bytes) {
    FxServiceRequest request = {0};
    memcpy(request.data, &va, 8u);
    memcpy(request.data + 8u, &bytes, 4u);
    request.bytes = 16u + bytes;
    return code_write(&request);
}

static volatile uint32_t *map_at(uint64_t address) {
    void *want = (void *)(uintptr_t)address;
#ifdef _WIN32
    void *got = VirtualAlloc(want, 65536, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
#else
    void *got = mmap(want, 65536, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
#endif
    return got == want ? got : 0;
}

/* The test's fn3_sites.h: rows 0..2 at WORDS (stock 100+i, target 1+i), code
 * sites 0 and 2 at CODE (stock 200+i, target 20+i), a blob of 32 bytes at +64. */
#define WORDS UINT64_C(0xA00000000)
#define CODE UINT64_C(0x60000000)
static void test_fn3(void) {
    volatile uint32_t *t = map_at(WORDS), *c = map_at(CODE);
    if (!t || !c) {
        puts("SKIP fn3: address in use");
        return;
    }
    FxPlatformOwner mine = {0}, other = {0};
    mine.owner = 3u; mine.generation = 5u;
    other.owner = 4u; other.generation = 1u;
    for (uint32_t i = 0u; i < 8u; ++i) { t[i] = 100u + i; c[i] = 200u + i; }

    /* Only listed places, only their two known values. */
    assert(store(&mine, WORDS + 12u, 4u) == FX_ARGUMENT);
    assert(store(&mine, WORDS, 9u) == FX_ARGUMENT);
    assert(patch(&mine, CODE + 4u, 201u, 21u) == FX_ARGUMENT);
    assert(patch(&mine, CODE, 200u, 21u) == FX_ARGUMENT);
    assert(patch(&mine, CODE, 7u, 20u) == FX_ARGUMENT);
    assert(write_code(CODE + 64u, 32u) == FX_OK && write_code(CODE + 80u, 16u) == FX_OK);
    assert(write_code(CODE + 80u, 20u) == FX_ARGUMENT && write_code(CODE + 60u, 4u) == FX_ARGUMENT);
    assert(write_code(CODE, 4u) == FX_ARGUMENT);

    assert(patch(&mine, CODE, 200u, 20u) == FX_OK && c[0] == 20u);
    assert(patch(&mine, CODE + 8u, 202u, 22u) == FX_OK && c[2] == 22u);
    assert(store(&mine, WORDS, 1u) == FX_OK && store(&mine, WORDS + 4u, 2u) == FX_OK);
    assert(t[0] == 1u && t[1] == 2u);
    assert(store(&other, WORDS + 8u, 3u) == FX_BUSY && t[2] == 102u);
    assert(patch(&other, CODE, 20u, 200u) == FX_BUSY && c[0] == 20u);
    z63_svc_fn3_detach(&other);
    assert(t[0] == 1u && c[0] == 20u);

    t[1] = 77u; /* the camera changed this one itself */
    refuse_code = 1; /* code still live: the rows it uses must stay */
    z63_svc_fn3_detach(&mine);
    assert(c[0] == 20u && t[0] == 1u);
    refuse_code = 0;
    assert(patch(&other, CODE, 200u, 20u) == FX_OK); /* the next owner takes over */
    z63_svc_fn3_detach(&other);
    assert(c[0] == 200u && c[2] == 202u && t[0] == 100u && t[1] == 77u);

    /* Power-off: rows only, the code pages go back as a whole elsewhere. */
    assert(patch(&mine, CODE, 200u, 20u) == FX_OK && store(&mine, WORDS, 1u) == FX_OK);
    aborted = 1;
    z63_svc_fn3_detach(&mine);
    assert(c[0] == 20u && t[0] == 100u);
    aborted = 0;
}

static void test_desqueeze(void) {
    FxPlatformOwner owner = {0};
    FxServiceRequest set = {0}, clear = {0};
    FxServiceReply reply = {0};
    uint64_t mine = 0u, second = 0u;
    uint32_t rows = 0x1234u;
    owner.owner = 3u;
    set.arg[2] = FX_Z63_DESQUEEZE_SET;
    set.bytes = 4u;
    memcpy(set.data, &rows, 4u);
    clear.arg[2] = FX_Z63_DESQUEEZE_CLEAR;
    assert(z63_svc_desqueeze_resource(FX_RESOURCE_CALL, &owner, 11u, &mine, &set, &reply) == FX_STALE);
    assert(z63_svc_desqueeze_resource(FX_RESOURCE_ATTACH, &owner, 11u, &mine, 0, 0) == FX_OK);
    assert(z63_svc_desqueeze_resource(FX_RESOURCE_ATTACH, &owner, 12u, &second, 0, 0) == FX_BUSY);
    assert(z63_svc_desqueeze_resource(FX_RESOURCE_CALL, &owner, 11u, &mine, &set, &reply) == FX_OK);
    assert(shown_rows == rows);
    rows = 7u;
    memcpy(set.data, &rows, 4u);
    assert(z63_svc_desqueeze_resource(FX_RESOURCE_CALL, &owner, 11u, &mine, &set, &reply) == FX_ARGUMENT);
    assert(shown_rows == 0x1234u);
    assert(z63_svc_desqueeze_resource(FX_RESOURCE_CALL, &owner, 11u, &mine, &clear, &reply) == FX_OK);
    assert(shown_rows == 0u);
    shown_rows = 5u;
    assert(z63_svc_desqueeze_resource(FX_RESOURCE_DETACH, &owner, 12u, &second, 0, 0) == FX_OK);
    assert(shown_rows == 5u);
    assert(z63_svc_desqueeze_resource(FX_RESOURCE_PANIC, &owner, 11u, &mine, 0, 0) == FX_OK);
    assert(shown_rows == 0u && !mine);
    assert(z63_svc_desqueeze_resource(FX_RESOURCE_ATTACH, &owner, 12u, &second, 0, 0) == FX_OK);
}

int main(void) {
    test_fn3();
    test_desqueeze();
    puts("PASS plugin release");
    return 0;
}
