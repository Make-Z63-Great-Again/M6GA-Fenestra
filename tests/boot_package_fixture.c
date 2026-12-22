#include "fenestra_boot_package.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t identity[32], image[65536], bad[65536], unaligned[65537];

static uint8_t nibble(const char *hex, uint32_t at) {
    char c = hex[at];
    return (uint8_t)(c <= '9' ? c - '0' : c - 'a' + 10);
}

static uint32_t unhex(const char *hex, uint8_t *out) {
    uint32_t n = (uint32_t)strlen(hex) / 2u;
    for (uint32_t i = 0u; i < n; ++i) out[i] = (uint8_t)(nibble(hex, 2u * i) << 4 | nibble(hex, 2u * i + 1u));
    return n;
}

int main(int argc, char **argv) {
    assert(argc == 3);
    uint32_t bytes = unhex(argv[1], image);
    uint32_t bad_bytes = unhex(argv[2], bad);
    for (uint32_t i = 0u; i < 32u; ++i) identity[i] = image[40u + i];
    if (bad_bytes == 0u) {
        FxBootPackageHeader hdr;
        assert(fx_boot_package_parse_header(&hdr, image, bytes, identity) == FX_OK);
        assert(hdr.entry_count == 2u && hdr.total_bytes == bytes);
        assert(fx_boot_package_parse_header(&hdr, image, 127u, identity) == FX_INTEGRITY);
        FxBootPackage pkg;
        assert(fx_boot_package_parse(&pkg, image, bytes, identity) == FX_OK);
        assert(pkg.count == 2u && pkg.bytes == bytes);
        const FxBootPackageEntry *first = fx_boot_package_find(&pkg, "rawprec");
        const FxBootPackageEntry *second = fx_boot_package_find(&pkg, "b");
        assert(first == &pkg.entries[0] && second == &pkg.entries[1]);
        assert(!fx_boot_package_find(&pkg, "RAWPREC") && !fx_boot_package_find(&pkg, "ra"));
        assert(first->bytes == 300u && second->bytes == 133u);
        assert(!memcmp(first->sha256, image + 128u + 64u, 32u));
        uint32_t n = 0u;
        const uint8_t *data = fx_boot_package_data(&pkg, second, &n);
        assert(n == 133u && data == image + 128u + 2u * 128u + 300u);
        assert(data[0] == 'H' && data[56] == 2u && data[132] == 2u && data[133] == 0u);
        assert(!fx_boot_package_data(&pkg, second + 1u, &n) && n == 0u);
        memcpy(unaligned + 1u, image, bytes);
        FxBootPackage odd;
        assert(fx_boot_package_parse(&odd, unaligned + 1u, bytes, identity) == FX_OK);
        assert(odd.count == 2u);
        return 0;
    }
    assert(bad[0] >= 1u && bad[0] <= 6u);
    FxBootPackage pkg;
    if (bad[0] == 1u) {
        assert(fx_boot_package_parse(&pkg, bad + 1u, bytes, identity) != FX_OK);
        assert(pkg.count == 0u && !pkg.data);
        return 0;
    }
    if (bad[0] == 2u) {
        assert(fx_boot_package_parse(&pkg, bad + 1u, bad_bytes - 1u, identity) == FX_INTEGRITY);
        assert(pkg.count == 0u && !pkg.data);
        return 0;
    }
    if (bad[0] == 3u) {
        assert(fx_boot_package_parse(&pkg, bad + 1u, bytes, identity) == FX_INTEGRITY);
        assert(pkg.count == 0u && !pkg.data);
        return 0;
    }
    if (bad[0] == 4u) {
        assert(fx_boot_package_parse(&pkg, bad + 1u, bytes, identity) == FX_STALE);
        assert(pkg.count == 0u && !pkg.data);
        return 0;
    }
    if (bad[0] == 5u) {
        assert(fx_boot_package_parse(&pkg, bad + 1u, bad_bytes - 1u, identity) == FX_OK);
        assert(pkg.count == 2u);
        return 0;
    }
    /* Case 6: mtime flag check */
    assert(fx_boot_package_parse(&pkg, bad + 1u, bad_bytes - 1u, identity) == FX_OK);
    assert(pkg.entries[0].flags == FX_BPKG_ENTRY_FLAG_MTIME);
    assert(pkg.entries[0].mtime_kind == FX_BPKG_MTIME_UNIX_S);
    assert(pkg.entries[0].mtime == UINT64_C(1700000123));
    return 0;
}
