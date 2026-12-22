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

int fx_card_boot_code_writable(uintptr_t va, uint32_t bytes) { (void)va; (void)bytes; return 0; }
FxResult fx_card_boot_code_write(uintptr_t va, const void *data, uint32_t bytes) {
    (void)va; (void)data; (void)bytes; return FX_CAPABILITY;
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

static void test_fn3_words(void) {
    void *want = (void *)(uintptr_t)FN3_STORE_LO;
#ifdef _WIN32
    volatile uint32_t *t = VirtualAlloc(want, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
#else
    volatile uint32_t *t = mmap(want, 4096, PROT_READ | PROT_WRITE,
                                MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
#endif
    if ((const void *)t != want) {
        puts("SKIP fn3 words: address in use");
        return;
    }
    FxPlatformOwner mine = {0}, other = {0};
    mine.owner = 3u; mine.generation = 5u;
    other.owner = 4u; other.generation = 1u;
    for (uint32_t i = 0u; i < 64u; ++i) t[i] = 100u + i;
    assert(store(&mine, FN3_STORE_LO, 1u) == FX_OK);
    assert(store(&mine, FN3_STORE_LO + 4u, 2u) == FX_OK);
    assert(store(&mine, FN3_STORE_LO, 9u) == FX_OK); /* second write keeps the first stock value */
    assert(t[0] == 9u && t[1] == 2u);
    assert(store(&other, FN3_STORE_LO + 8u, 1u) == FX_BUSY && t[2] == 102u);
    z63_svc_fn3_detach(&other);
    assert(t[0] == 9u);
    t[1] = 77u; /* the camera changed this one itself */
    z63_svc_fn3_detach(&mine);
    assert(t[0] == 100u && t[1] == 77u);
    /* The table is empty again and bounded. */
    for (uint32_t i = 0u; i < FN3_SAVED_WORDS; ++i)
        assert(store(&other, FN3_STORE_LO + i * 4u, i) == FX_OK);
    assert(store(&other, FN3_STORE_LO + FN3_SAVED_WORDS * 4u, 1u) == FX_BUSY);
    z63_svc_fn3_detach(&other);
    assert(t[0] == 100u && t[1] == 77u && t[31] == 131u && t[32] == 132u);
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
    test_fn3_words();
    test_desqueeze();
    puts("PASS plugin release");
    return 0;
}
