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

typedef struct {
    const uint8_t *src[3];
    uint32_t src_len[3];
    uint32_t src_pos[3];
    uint8_t out[65536];
    uint32_t out_len;
    uint32_t ver_pos;
    int abort_after_writes;
    int writes_seen;
    int corrupt_verify;
} MemBuildCtx;

static int mb_aborted(void *c) {
    MemBuildCtx *m = (MemBuildCtx *)c;
    return m->abort_after_writes >= 0 && m->writes_seen >= m->abort_after_writes;
}
static FxResult mb_src_open(void *c, uint32_t i) {
    ((MemBuildCtx *)c)->src_pos[i] = 0u;
    return FX_OK;
}
static FxResult mb_src_read(void *c, uint32_t i, uint8_t *dst, uint32_t want, uint32_t *got) {
    MemBuildCtx *m = (MemBuildCtx *)c;
    uint32_t avail = m->src_len[i] - m->src_pos[i];
    uint32_t take = want < avail ? want : avail;
    if (take > 512u) take = 512u; /* force multi-chunk streaming */
    if (take) memcpy(dst, m->src[i] + m->src_pos[i], take);
    m->src_pos[i] += take;
    *got = take;
    return FX_OK;
}
static FxResult mb_src_close(void *c, uint32_t i) { (void)c; (void)i; return FX_OK; }
static FxResult mb_out_open(void *c) { ((MemBuildCtx *)c)->out_len = 0u; return FX_OK; }
static FxResult mb_out_write(void *c, const uint8_t *src, uint32_t len) {
    MemBuildCtx *m = (MemBuildCtx *)c;
    assert(m->out_len + len <= sizeof(m->out));
    memcpy(m->out + m->out_len, src, len);
    m->out_len += len;
    ++m->writes_seen;
    return FX_OK;
}
static FxResult mb_out_close(void *c) { (void)c; return FX_OK; }
static FxResult mb_ver_open(void *c) { ((MemBuildCtx *)c)->ver_pos = 0u; return FX_OK; }
static FxResult mb_ver_read(void *c, uint8_t *dst, uint32_t want, uint32_t *got) {
    MemBuildCtx *m = (MemBuildCtx *)c;
    uint32_t avail = m->out_len - m->ver_pos;
    uint32_t take = want < avail ? want : avail;
    if (take > 700u) take = 700u;
    if (take) memcpy(dst, m->out + m->ver_pos, take);
    if (m->corrupt_verify && m->ver_pos == 0u && take > 130u) dst[130] ^= 1u;
    m->ver_pos += take;
    *got = take;
    return FX_OK;
}
static FxResult mb_ver_close(void *c) { (void)c; return FX_OK; }

static void test_streaming_builder(void) {
    static uint8_t s0[1501], s1[2048], scratch[1024];
    for (uint32_t i = 0u; i < sizeof(s0); ++i) s0[i] = (uint8_t)(i & 0xffu);
    for (uint32_t i = 0u; i < sizeof(s1); ++i) s1[i] = (uint8_t)((i * 7u + 3u) & 0xffu);
    MemBuildCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.src[0] = s0; ctx.src_len[0] = sizeof(s0);
    ctx.src[1] = s1; ctx.src_len[1] = sizeof(s1);
    ctx.abort_after_writes = -1;
    FxBootPackageBuildOps ops = {
        &ctx, mb_aborted, mb_src_open, mb_src_read, mb_src_close,
        mb_out_open, mb_out_write, mb_out_close,
        mb_ver_open, mb_ver_read, mb_ver_close,
    };
    FxBootPackageInput in[2] = {
        {"rawprec", 0u, 0u, 0u},
        {"cfgmenu", FX_BPKG_ENTRY_FLAG_MTIME, FX_BPKG_MTIME_UNIX_S, UINT64_C(1700000999)},
    };
    FxBootPackageEntry entries[2];
    FxBootPackageBuildStats st;
    const uint64_t sel = UINT64_C(0x00000000402EC4E0);
    assert(fx_boot_package_build_streaming(in, 2u, identity,
           FX_BPKG_FLAG_SELECTION | FX_BPKG_FLAG_MASTER_OFF, sel, 23u,
           &ops, entries, scratch, 512u, &st) == FX_ARGUMENT);
    assert(fx_boot_package_build_streaming(in, 2u, identity,
           FX_BPKG_FLAG_SELECTION | FX_BPKG_FLAG_MASTER_OFF, sel, 23u,
           &ops, entries, scratch, sizeof(scratch), &st) == FX_OK);
    assert(st.total_bytes == ctx.out_len && st.bytes_written == ctx.out_len && st.write_calls > 0u);
    FxBootPackage parsed;
    assert(fx_boot_package_parse(&parsed, ctx.out, ctx.out_len, identity) == FX_OK);
    assert(parsed.count == 2u);
    assert(parsed.flags == (FX_BPKG_FLAG_SELECTION | FX_BPKG_FLAG_MASTER_OFF));
    assert(parsed.selection_mask == sel && parsed.source_count == 23u);
    assert(parsed.entries[1].flags == FX_BPKG_ENTRY_FLAG_MTIME);
    assert(parsed.entries[1].mtime == UINT64_C(1700000999));
    uint32_t n0 = 0u, n1 = 0u;
    assert(!memcmp(fx_boot_package_data(&parsed, &parsed.entries[0], &n0), s0, sizeof(s0)) && n0 == sizeof(s0));
    assert(!memcmp(fx_boot_package_data(&parsed, &parsed.entries[1], &n1), s1, sizeof(s1)) && n1 == sizeof(s1));
    /* Corrupt read-back must be rejected. */
    ctx.corrupt_verify = 1; ctx.writes_seen = 0;
    assert(fx_boot_package_build_streaming(in, 2u, identity, FX_BPKG_FLAG_SELECTION, sel, 23u,
           &ops, entries, scratch, sizeof(scratch), &st) == FX_INTEGRITY);
    /* Abort mid-stream must stop promptly without crashing. */
    ctx.corrupt_verify = 0; ctx.writes_seen = 0; ctx.abort_after_writes = 2;
    assert(fx_boot_package_build_streaming(in, 2u, identity, 0u, 0u, 0u,
           &ops, entries, scratch, sizeof(scratch), &st) == FX_INTERRUPTED);
    assert(ctx.writes_seen == 2);
    /* Zero-byte source rejected. */
    ctx.abort_after_writes = -1; ctx.src_len[1] = 0u;
    assert(fx_boot_package_build_streaming(in, 2u, identity, 0u, 0u, 0u,
           &ops, entries, scratch, sizeof(scratch), &st) == FX_INTEGRITY);
    /* Duplicate name rejected. */
    ctx.src_len[1] = sizeof(s1);
    FxBootPackageInput dup[2] = {{"rawprec", 0u, 0u, 0u}, {"rawprec", 0u, 0u, 0u}};
    assert(fx_boot_package_build_streaming(dup, 2u, identity, 0u, 0u, 0u,
           &ops, entries, scratch, sizeof(scratch), &st) == FX_ARGUMENT);
}

int main(int argc, char **argv) {
    assert(argc == 3);
    uint32_t bytes = unhex(argv[1], image);
    uint32_t bad_bytes = unhex(argv[2], bad);
    for (uint32_t i = 0u; i < 32u; ++i) identity[i] = image[40u + i];
    if (bad_bytes == 1u && bad[0] == 7u) {
        test_streaming_builder();
        return 0;
    }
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
