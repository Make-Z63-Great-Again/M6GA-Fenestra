#include "c201_heif_nefx_port.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); \
} } while (0)

static uint8_t primary_hvcc[256], primary_sample[4096];
static uint8_t thumb_hvcc[256], thumb_sample[4096];
static uint8_t mock_mem[0x1000];
static unsigned cases;

static size_t read_file(const char *path, uint8_t *dst, size_t cap)
{
    FILE *f = fopen(path, "rb");
    size_t n;
    CHECK(f != NULL);
    n = fread(dst, 1, cap, f);
    CHECK(n < cap && !ferror(f) && feof(f) && fclose(f) == 0);
    return n;
}

static int mock_read(void *opaque, uint64_t address, uint8_t *dst, size_t bytes)
{
    (void)opaque;
    if (address < 0x41800000u || address - 0x41800000u + bytes > sizeof(mock_mem))
        return 1;
    memcpy(dst, mock_mem + (address - 0x41800000u), bytes);
    return 0;
}

static void fill_table(z63_c201_preimage_table *t, uint64_t addr, uint32_t bytes)
{
    memset(t, 0, sizeof(*t));
    t->count = 2u;
    t->entries[0].address = addr;
    t->entries[0].bytes = bytes;
    t->entries[0].flags = (uint32_t)z63_c201_window_flags(addr, bytes);
    /* Precompute the expected digest with an independent Python reference in
     * the test runner; here the mock window content is filled deterministically
     * and hashed by a local reference block below. */
    for (uint32_t i = 0; i < bytes; ++i)
        mock_mem[addr - 0x41800000u + i] = (uint8_t)((i * 37u + 11u) & 0xffu);
}

static void sha256_ref(const uint8_t *p, size_t n, uint8_t out[32])
{
    static const uint32_t k[64] = {
        0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
        0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
        0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
        0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
        0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
        0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
        0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
        0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
    };
    uint32_t h[8] = {0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u};
    uint8_t pad[1024];
    size_t total = ((n + 9u + 63u) / 64u) * 64u, i;
    memcpy(pad, p, n); pad[n] = 0x80u;
    memset(pad + n + 1u, 0, total - n - 1u);
    uint64_t bits = (uint64_t)n * 8u;
    for (i = 0; i < 8u; ++i) pad[total - 8u + i] = (uint8_t)(bits >> (56u - 8u * i));
    for (size_t off = 0; off < total; off += 64u) {
        uint32_t w[64], a,b,c,d,e,f,g,hh;
        for (i = 0; i < 16u; ++i) w[i] = (uint32_t)pad[off+4*i]<<24 | (uint32_t)pad[off+4*i+1]<<16 | (uint32_t)pad[off+4*i+2]<<8 | pad[off+4*i+3];
        for (i = 16u; i < 64u; ++i) {
            uint32_t s0 = ((w[i-15]>>7)|(w[i-15]<<25)) ^ ((w[i-15]>>18)|(w[i-15]<<14)) ^ (w[i-15]>>3);
            uint32_t s1 = ((w[i-2]>>17)|(w[i-2]<<15)) ^ ((w[i-2]>>19)|(w[i-2]<<13)) ^ (w[i-2]>>10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        a=h[0];b=h[1];c=h[2];d=h[3];e=h[4];f=h[5];g=h[6];hh=h[7];
        for (i = 0; i < 64u; ++i) {
            uint32_t S1=((e>>6)|(e<<26))^((e>>11)|(e<<21))^((e>>25)|(e<<7));
            uint32_t S0=((a>>2)|(a<<30))^((a>>13)|(a<<19))^((a>>22)|(a<<10));
            uint32_t t1=hh+S1+((e&f)^(~e&g))+k[i]+w[i], t2=S0+((a&b)^(a&c)^(b&c));
            hh=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2;
        }
        h[0]+=a;h[1]+=b;h[2]+=c;h[3]+=d;h[4]+=e;h[5]+=f;h[6]+=g;h[7]+=hh;
    }
    for (i = 0; i < 8u; ++i) {
        out[4*i]=(uint8_t)(h[i]>>24); out[4*i+1]=(uint8_t)(h[i]>>16);
        out[4*i+2]=(uint8_t)(h[i]>>8); out[4*i+3]=(uint8_t)h[i];
    }
}

static uint32_t color_of(nefx_cfa cfa, uint32_t x, uint32_t y)
{
    static const uint8_t map[4][4] = {
        {0,1,1,2}, {1,0,2,1}, {1,2,0,1}, {2,1,1,0}
    };
    return map[cfa][(x & 1u) | ((y & 1u) << 1)];
}

typedef struct {
    const nefx_job *job;
    int fail_on_read;
    uint32_t reads;
} src_ctx;

static int test_read_span(void *opaque, uint32_t frame, uint32_t row, uint32_t x,
                          uint32_t n, uint8_t *bytes)
{
    src_ctx *s = (src_ctx *)opaque;
    if (s->fail_on_read && frame == 1u) return 1;
    ++s->reads;
    for (uint32_t i = 0; i < n; ++i) {
        uint32_t sx = x + i, sy = row;
        uint32_t color = color_of(s->job->cfa, sx, sy);
        uint32_t val = 1000u + color * 2000u + frame * 4u + ((sx + sy) % 3u);
        if (s->job->sample_bits == 16u) val *= 3u;
        bytes[2u*i] = (uint8_t)val;
        bytes[2u*i+1] = (uint8_t)(val >> 8);
    }
    return 0;
}

int main(int argc, char **argv)
{
    z63_c201_port_ctx ctx;
    z63_c201_preimage_table pre;
    const uint8_t *out = NULL;
    size_t out_size = 0, p_sz, t_sz;
    heif_box_image primary = {primary_hvcc, 0, primary_sample, 0, 66, 50,
                              HEIF_BOX_SRGB, HEIF_BOX_MATRIX_BT709, 0};
    heif_box_image thumb = {thumb_hvcc, 0, thumb_sample, 0, 32, 24,
                            HEIF_BOX_BT709, HEIF_BOX_MATRIX_BT470BG, 0};
    const char *fixture_dir = argc > 1 ? argv[1] : ".";
    char path[512];

    snprintf(path, sizeof(path), "%s/primary.hvcc", fixture_dir);
    p_sz = read_file(path, primary_hvcc, sizeof(primary_hvcc));
    snprintf(path, sizeof(path), "%s/primary.sample", fixture_dir);
    p_sz = p_sz > 0 ? p_sz : 0;
    size_t primary_hvcc_sz = p_sz;
    primary.hvcc_size = primary_hvcc_sz;
    primary.sample_size = read_file(path, primary_sample, sizeof(primary_sample));
    snprintf(path, sizeof(path), "%s/thumb.hvcc", fixture_dir);
    t_sz = read_file(path, thumb_hvcc, sizeof(thumb_hvcc));
    thumb.hvcc_size = t_sz;
    snprintf(path, sizeof(path), "%s/thumb.sample", fixture_dir);
    thumb.sample_size = read_file(path, thumb_sample, sizeof(thumb_sample));

    /* 1. Window classification: outside stage-6 mapped range -> flags=0x3. */
    CHECK(z63_c201_window_flags(0x40c537d0u, 0x200u) == Z63_C201_PREIMAGE_FLAGS_UNMAPPED);
    CHECK(z63_c201_window_flags(0x452f0b70u, 0x60u) == Z63_C201_PREIMAGE_FLAGS_UNMAPPED);
    CHECK(z63_c201_window_flags(0x41800000u, 0x40u) == 0u);
    CHECK(z63_c201_window_flags(0x451f8fc0u, 0x40u) == 0u);
    CHECK(z63_c201_window_flags(0x451f8fe0u, 0x40u) == Z63_C201_PREIMAGE_FLAGS_UNMAPPED);
    cases += 5u;

    /* 2. SHA-256 preimage verification: empty, standard, deferred, tampered. */
    z63_c201_port_init(&ctx);
    memset(&pre, 0, sizeof(pre));
    CHECK(z63_c201_preimage_verify(&pre, mock_read, NULL) == Z63_PORT_OK);
    ++cases;
    fill_table(&pre, 0x41800000u, 700u);
    sha256_ref(mock_mem, 700u, pre.entries[0].sha256);
    pre.entries[1].address = 0x452f0b70u;
    pre.entries[1].bytes = 0x60u;
    pre.entries[1].flags = Z63_C201_PREIMAGE_FLAGS_UNMAPPED;
    CHECK(z63_c201_preimage_verify(&pre, mock_read, NULL) == Z63_PORT_OK);
    ++cases;
    mock_mem[513] ^= 1u;
    CHECK(z63_c201_preimage_verify(&pre, mock_read, NULL) == Z63_PORT_INTEGRITY);
    ++cases;
    mock_mem[513] ^= 1u;
    pre.entries[1].flags = Z63_C201_PREIMAGE_DEFERRED; /* missing HOST_VERIFIED */
    CHECK(z63_c201_preimage_verify(&pre, mock_read, NULL) == Z63_PORT_INTEGRITY);
    ++cases;
    pre.entries[1].flags = Z63_C201_PREIMAGE_FLAGS_UNMAPPED;
    pre.entries[0].address = 0x417fffffu; /* out of bounds without deferred flag */
    pre.entries[0].flags = 0u;
    CHECK(z63_c201_preimage_verify(&pre, mock_read, NULL) == Z63_PORT_INTEGRITY);
    ++cases;
    fill_table(&pre, 0x41800000u, 700u);
    sha256_ref(mock_mem, 700u, pre.entries[0].sha256);
    pre.entries[1].address = 0x452f0b70u;
    pre.entries[1].bytes = 0x60u;
    pre.entries[1].flags = Z63_C201_PREIMAGE_FLAGS_UNMAPPED;

    /* 3. HEVC op 0x33 submit descriptor gate. */
    z63_c201_hevc_submit_desc desc = {0x10000000u, 980u, 0x18u, 1u};
    CHECK(z63_c201_hevc_submit_validate(&ctx, &pre, mock_read, NULL, &desc) == Z63_PORT_OK);
    ++cases;
    desc.flags = 0x20u;
    CHECK(z63_c201_hevc_submit_validate(&ctx, &pre, mock_read, NULL, &desc) == Z63_PORT_UNSUPPORTED);
    ++cases;
    desc.flags = 0x1cu; desc.count = 2u;
    CHECK(z63_c201_hevc_submit_validate(&ctx, &pre, mock_read, NULL, &desc) == Z63_PORT_INVALID);
    ++cases;
    desc.count = 1u; desc.frame_addr |= 4u;
    CHECK(z63_c201_hevc_submit_validate(&ctx, &pre, mock_read, NULL, &desc) == Z63_PORT_INVALID);
    ++cases;
    desc.frame_addr &= ~3u; desc.byte_len = 0u;
    CHECK(z63_c201_hevc_submit_validate(&ctx, &pre, mock_read, NULL, &desc) == Z63_PORT_INVALID);
    ++cases;

    /* 4. HEIF packaging inside the fixed 72 KiB buffer. */
    desc.byte_len = 980u;
    CHECK(z63_c201_heif_package(&ctx, &pre, mock_read, NULL, &primary, &thumb, &out, &out_size) == Z63_PORT_OK);
    CHECK(out_size > primary.sample_size && out_size <= Z63_C201_PORT_BUF_BYTES);
    CHECK(out == ctx.storage);
    ++cases;
    primary.profile = HEIF_BOX_ADOBE_RGB;
    CHECK(z63_c201_heif_package(&ctx, &pre, mock_read, NULL, &primary, NULL, &out, &out_size) == Z63_PORT_UNSUPPORTED);
    CHECK(out == NULL && out_size == 0u);
    ++cases;
    primary.profile = HEIF_BOX_SRGB;
    primary.sample_size = 74000u;
    CHECK(z63_c201_heif_package(&ctx, &pre, mock_read, NULL, &primary, NULL, &out, &out_size) == Z63_PORT_NO_SPACE);
    ++cases;
    primary.sample_size = 980u;
    mock_mem[0] ^= 1u;
    CHECK(z63_c201_heif_package(&ctx, &pre, mock_read, NULL, &primary, NULL, &out, &out_size) == Z63_PORT_INTEGRITY);
    mock_mem[0] ^= 1u;
    ++cases;

    /* 5. NEFX streaming merge: 4-frame Bayer and 4-frame RGB, plus abort. */
    nefx_job job = {0};
    job.width = 8u; job.height = 6u; job.frame_count = 4u;
    job.sample_bits = 14u; job.cfa = NEFX_RGGB;
    job.shift[1].dx = 2; job.shift[2].dy = 2; job.shift[3].dx = 2; job.shift[3].dy = 2;
    src_ctx sc = {&job, 0, 0};
    nefx_source source = {&sc, test_read_span};
    nefx_status ns = NEFX_INVALID_ARGUMENT;
    CHECK(z63_c201_nefx_stream(&ctx, &pre, mock_read, NULL, &job, &source, NULL, &out, &out_size, &ns) == Z63_PORT_OK);
    CHECK(ns == NEFX_OK && out_size == 6u * 4u * 2u);
    for (uint32_t y = 0; y < 4u; ++y) {
        for (uint32_t x = 0; x < 6u; ++x) {
            uint32_t idx = (y * 6u + x) * 2u;
            uint32_t got = out[idx] | ((uint32_t)out[idx+1] << 8);
            uint32_t sum = 0;
            for (uint32_t f = 0; f < 4u; ++f) {
                int32_t sx = (int32_t)x + job.shift[f].dx;
                int32_t sy = (int32_t)y + job.shift[f].dy;
                sum += 1000u + color_of(NEFX_RGGB, (uint32_t)sx, (uint32_t)sy) * 2000u +
                       f * 4u + (uint32_t)((sx + sy) % 3);
            }
            CHECK(got == (sum + 2u) / 4u);
        }
    }
    ++cases;
    job.layout = NEFX_LAYOUT_RGB;
    job.shift[1].dx = 1; job.shift[1].dy = 0;
    job.shift[2].dx = 0; job.shift[2].dy = 1;
    job.shift[3].dx = 1; job.shift[3].dy = 1;
    z63_c201_port_status rs = z63_c201_nefx_stream(&ctx, &pre, mock_read, NULL, &job, &source, NULL, &out, &out_size, &ns);
    if (rs != Z63_PORT_OK || ns != NEFX_OK)
        fprintf(stderr, "debug rgb rs=%d ns=%d out_size=%zu\n", (int)rs, (int)ns, out_size);
    CHECK(rs == Z63_PORT_OK && ns == NEFX_OK && out_size == 7u * 5u * 3u * 2u);
    ++cases;
    sc.fail_on_read = 1;
    CHECK(z63_c201_nefx_stream(&ctx, &pre, mock_read, NULL, &job, &source, NULL, &out, &out_size, &ns) == Z63_PORT_NEFX_ERROR);
    CHECK(ns == NEFX_READ_FAILED && out == NULL && out_size == 0u);
    ++cases;
    sc.fail_on_read = 0;
    ctx.cancelled = 1u;
    CHECK(z63_c201_nefx_stream(&ctx, &pre, mock_read, NULL, &job, &source, NULL, &out, &out_size, &ns) == Z63_PORT_CANCELLED);
    CHECK(ns == NEFX_CANCELLED && out == NULL);
    ++cases;

    printf("PASS: %u port adapter & composition cases\n", cases);
    return 0;
}
