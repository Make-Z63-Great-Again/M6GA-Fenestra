#include "z63_boot_read.h"
#include <assert.h>
#include <string.h>

static uint32_t calls;
static uint32_t last_bytes;

static uint32_t native_read(int32_t fd, void *buffer, uint32_t bytes, uint32_t *actual)
{
    assert(fd == 1 && buffer && actual);
    ++calls;
    last_bytes = bytes;
    if (calls == 3u)
        return UINT32_C(0x80000010);
    if (calls == 4u) {
        *actual = bytes + 1u;
        return 0u;
    }
    *actual = calls == 2u ? 17u : bytes;
    memset(buffer, (int)calls, *actual);
    return 0u;
}

int main(void)
{
    Z63NativeCardRead reader = native_read;
    static uint8_t block[65536];
    uint32_t done = 0u;

    assert(z63_boot_read(&reader, 1, block, sizeof(block), &done) == 0u);
    assert(calls == 1u && last_bytes == sizeof(block) && done == sizeof(block));
    assert(block[65535] == 1u);
    assert(z63_boot_read(&reader, 1, block, sizeof(block), &done) == 0u);
    assert(calls == 2u && done == 17u && block[16] == 2u && block[17] == 1u);
    assert(z63_boot_read(&reader, 1, block, sizeof(block), &done) == UINT32_C(0x80000010));
    assert(done == 0u && calls == 3u);
    assert(z63_boot_read(&reader, 1, block, sizeof(block), &done) != 0u);
    assert(done == 0u && calls == 4u);
    assert(z63_boot_read(&reader, 1, block, sizeof(block) + 1u, &done) != 0u);
    assert(calls == 4u);
    assert(z63_boot_read(&reader, 1, block, 0u, &done) != 0u);
    assert(z63_boot_read(0, 1, block, sizeof(block), &done) != 0u);
    assert(z63_boot_read(&reader, -1, block, sizeof(block), &done) != 0u);
    assert(z63_boot_read(&reader, 1, 0, sizeof(block), &done) != 0u);
    assert(z63_boot_read(&reader, 1, block, sizeof(block), 0) != 0u);
    return 0;
}
