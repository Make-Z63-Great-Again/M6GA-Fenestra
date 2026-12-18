#include "c201_heif_nefx_port.h"

#include <string.h>

typedef char z63_c201_buf_size_check[
    sizeof(z63_c201_port_ctx) >= Z63_C201_PORT_BUF_BYTES ? 1 : -1];

typedef struct {
    uint32_t state[8];
    uint64_t bytes;
    uint8_t tail[64];
    size_t used;
} z63_sha256;

static const uint32_t sha_k[64] = {
    0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
    0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
    0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
    0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
    0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
    0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
    0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
    0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
};

static uint32_t rotr32(uint32_t v, unsigned n)
{
    return (v >> n) | (v << (32u - n));
}

static uint32_t load_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static void store_be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static void sha256_block(uint32_t state[8], const uint8_t *in)
{
    uint32_t w[64], a, b, c, d, e, f, g, h;
    unsigned i;
    for (i = 0; i < 16u; ++i) w[i] = load_be32(in + i * 4u);
    for (i = 16u; i < 64u; ++i) {
        uint32_t s0 = rotr32(w[i-15], 7) ^ rotr32(w[i-15], 18) ^ (w[i-15] >> 3);
        uint32_t s1 = rotr32(w[i-2], 17) ^ rotr32(w[i-2], 19) ^ (w[i-2] >> 10);
        w[i] = w[i-16] + s0 + w[i-7] + s1;
    }
    a=state[0]; b=state[1]; c=state[2]; d=state[3];
    e=state[4]; f=state[5]; g=state[6]; h=state[7];
    for (i = 0; i < 64u; ++i) {
        uint32_t t1 = h + (rotr32(e,6)^rotr32(e,11)^rotr32(e,25)) + ((e&f)^(~e&g)) + sha_k[i] + w[i];
        uint32_t t2 = (rotr32(a,2)^rotr32(a,13)^rotr32(a,22)) + ((a&b)^(a&c)^(b&c));
        h=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
    }
    state[0]+=a; state[1]+=b; state[2]+=c; state[3]+=d;
    state[4]+=e; state[5]+=f; state[6]+=g; state[7]+=h;
}

static void sha256_init(z63_sha256 *s)
{
    static const uint32_t iv[8] = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
    };
    memcpy(s->state, iv, sizeof(iv));
    s->bytes = 0;
    s->used = 0;
}

static void sha256_update(z63_sha256 *s, const uint8_t *p, size_t n)
{
    s->bytes += n;
    while (n) {
        size_t take = 64u - s->used;
        if (take > n) take = n;
        memcpy(s->tail + s->used, p, take);
        s->used += take;
        p += take;
        n -= take;
        if (s->used == 64u) {
            sha256_block(s->state, s->tail);
            s->used = 0;
        }
    }
}

static void sha256_final(z63_sha256 *s, uint8_t out[32])
{
    uint64_t bits = s->bytes * 8u;
    unsigned i;
    s->tail[s->used++] = 0x80u;
    if (s->used > 56u) {
        memset(s->tail + s->used, 0, 64u - s->used);
        sha256_block(s->state, s->tail);
        s->used = 0;
    }
    memset(s->tail + s->used, 0, 56u - s->used);
    store_be32(s->tail + 56u, (uint32_t)(bits >> 32));
    store_be32(s->tail + 60u, (uint32_t)bits);
    sha256_block(s->state, s->tail);
    for (i = 0; i < 8u; ++i) store_be32(out + i * 4u, s->state[i]);
}

void z63_c201_port_init(z63_c201_port_ctx *ctx)
{
    if (!ctx) return;
    memset(ctx, 0, sizeof(*ctx));
    ctx->capacity = Z63_C201_PORT_BUF_BYTES;
}

int z63_c201_stage6_mapped(uint64_t address, uint32_t bytes)
{
    uint64_t end;
    if (!bytes || bytes > UINT32_C(0x100000) || address > UINT64_MAX - bytes)
        return 0;
    end = address + bytes;
    return (address >= Z63_C201_STAGE6_SAFE_BEGIN && end <= Z63_C201_STAGE6_SAFE_END) ||
           (address >= UINT64_C(0xa00000000) && end <= UINT64_C(0xa40000000));
}

int z63_c201_window_flags(uint64_t address, uint32_t bytes)
{
    if (!bytes || bytes > UINT32_C(0x100000))
        return Z63_C201_PREIMAGE_FLAGS_UNMAPPED;
    if (address < Z63_C201_STAGE6_SAFE_BEGIN ||
        address + bytes > Z63_C201_STAGE6_SAFE_END)
        return Z63_C201_PREIMAGE_FLAGS_UNMAPPED;
    return 0u;
}

z63_c201_port_status z63_c201_preimage_verify(
    const z63_c201_preimage_table *table,
    z63_c201_read_fn read, void *read_ctx)
{
    uint8_t buf[256], digest[32];
    uint32_t i, j;
    if (!table || !read || table->count > Z63_C201_MAX_PREIMAGES)
        return Z63_PORT_INVALID;
    for (i = 0; i < table->count; ++i) {
        const z63_c201_preimage *e = &table->entries[i];
        if (!e->bytes || e->bytes > UINT32_C(0x100000))
            return Z63_PORT_INTEGRITY;
        if (e->flags & Z63_C201_PREIMAGE_DEFERRED) {
            if ((e->flags & Z63_C201_PREIMAGE_HOST_VERIFIED) == 0u)
                return Z63_PORT_INTEGRITY;
            continue;
        }
        if (!z63_c201_stage6_mapped(e->address, e->bytes))
            return Z63_PORT_INTEGRITY;
        z63_sha256 hasher;
        sha256_init(&hasher);
        for (j = 0; j < e->bytes; j += sizeof(buf)) {
            size_t chunk = e->bytes - j;
            if (chunk > sizeof(buf)) chunk = sizeof(buf);
            if (read(read_ctx, e->address + j, buf, chunk) != 0)
                return Z63_PORT_IO_ERROR;
            sha256_update(&hasher, buf, chunk);
        }
        sha256_final(&hasher, digest);
        uint8_t diff = 0;
        for (j = 0; j < 32u; ++j) diff |= (uint8_t)(digest[j] ^ e->sha256[j]);
        if (diff != 0u) return Z63_PORT_INTEGRITY;
    }
    return Z63_PORT_OK;
}

z63_c201_port_status z63_c201_hevc_submit_validate(
    z63_c201_port_ctx *ctx,
    const z63_c201_preimage_table *preimages,
    z63_c201_read_fn read, void *read_ctx,
    const z63_c201_hevc_submit_desc *desc)
{
    z63_c201_port_status s;
    if (!ctx || !desc) return Z63_PORT_INVALID;
    if (desc->flags != 0x18u && desc->flags != 0x1cu)
        return Z63_PORT_UNSUPPORTED;
    if (desc->count != 1u || !desc->byte_len || (desc->frame_addr & 0xfu))
        return Z63_PORT_INVALID;
    s = z63_c201_preimage_verify(preimages, read, read_ctx);
    if (s != Z63_PORT_OK) return s;
    ctx->expected_len = desc->byte_len;
    return Z63_PORT_OK;
}

z63_c201_port_status z63_c201_heif_package(
    z63_c201_port_ctx *ctx,
    const z63_c201_preimage_table *preimages,
    z63_c201_read_fn read, void *read_ctx,
    const heif_box_image *primary,
    const heif_box_image *thumbnail,
    const uint8_t **out_data, size_t *out_size)
{
    size_t required = 0;
    heif_box_status hs;
    z63_c201_port_status s;
    if (out_data) *out_data = NULL;
    if (out_size) *out_size = 0;
    if (!ctx || !primary || !out_data || !out_size) return Z63_PORT_INVALID;
    if (ctx->active) return Z63_PORT_BUSY;
    s = z63_c201_preimage_verify(preimages, read, read_ctx);
    if (s != Z63_PORT_OK) return s;
    ctx->active = 1u;
    hs = heif_box_measure(primary, thumbnail, &required);
    if (hs != HEIF_BOX_OK) {
        ctx->active = 0u;
        if (primary->sample_size > ctx->capacity ||
            (thumbnail && thumbnail->sample_size > ctx->capacity))
            return Z63_PORT_NO_SPACE;
        return hs == HEIF_BOX_LIMIT ? Z63_PORT_NO_SPACE : Z63_PORT_UNSUPPORTED;
    }
    if (required > ctx->capacity) {
        ctx->active = 0u;
        return Z63_PORT_NO_SPACE;
    }
    hs = heif_box_write(primary, thumbnail, ctx->storage, ctx->capacity);
    ctx->active = 0u;
    if (hs != HEIF_BOX_OK)
        return hs == HEIF_BOX_NO_SPACE ? Z63_PORT_NO_SPACE : Z63_PORT_HEIF_ERROR;
    ctx->used = required;
    *out_data = ctx->storage;
    *out_size = required;
    return Z63_PORT_OK;
}

typedef struct {
    nefx_sink api;
    z63_c201_port_ctx *ctx;
    uint8_t *staging;
    size_t limit;
    size_t written;
    uint32_t channels;
} z63_nefx_sink;

static int nefx_begin(void *opaque, const nefx_output *output)
{
    z63_nefx_sink *s = (z63_nefx_sink *)opaque;
    if (!output || output->byte_count > s->limit || !output->channels)
        return 1;
    s->channels = output->channels;
    s->written = 0;
    s->ctx->expected_len = output->byte_count;
    s->ctx->staged_len = 0;
    return 0;
}

static int nefx_stage(void *opaque, uint32_t row, uint32_t x, uint32_t pixels,
                      const uint8_t *bytes)
{
    z63_nefx_sink *s = (z63_nefx_sink *)opaque;
    size_t count;
    (void)row; (void)x;
    if (!bytes || !s->channels) return 1;
    count = (size_t)pixels * s->channels * 2u;
    if (count > s->limit - s->written) return 1;
    memcpy(s->staging + s->written, bytes, count);
    s->written += count;
    s->ctx->staged_len = s->written;
    return 0;
}

static int nefx_commit(void *opaque)
{
    z63_nefx_sink *s = (z63_nefx_sink *)opaque;
    if (s->written != s->ctx->expected_len) return 1;
    s->ctx->published = s->staging;
    s->ctx->published_len = s->written;
    return 0;
}

static void nefx_abort(void *opaque)
{
    z63_nefx_sink *s = (z63_nefx_sink *)opaque;
    s->ctx->published = NULL;
    s->ctx->published_len = 0;
}

static int nefx_observer_cancel(void *opaque)
{
    z63_c201_port_ctx *ctx = (z63_c201_port_ctx *)opaque;
    return ctx->cancelled != 0u;
}

z63_c201_port_status z63_c201_nefx_stream(
    z63_c201_port_ctx *ctx,
    const z63_c201_preimage_table *preimages,
    z63_c201_read_fn read, void *read_ctx,
    const nefx_job *job,
    const nefx_source *source,
    const nefx_observer *observer,
    const uint8_t **out_data, size_t *out_size,
    nefx_status *merge_status)
{
    static nefx_workspace workspace;
    z63_nefx_sink sink;
    nefx_observer wrapped;
    nefx_status ns;
    z63_c201_port_status s;
    if (out_data) *out_data = NULL;
    if (out_size) *out_size = 0;
    if (merge_status) *merge_status = NEFX_INVALID_ARGUMENT;
    if (!ctx || !job || !source) return Z63_PORT_INVALID;
    if (ctx->active) return Z63_PORT_BUSY;
    s = z63_c201_preimage_verify(preimages, read, read_ctx);
    if (s != Z63_PORT_OK) return s;
    memset(&sink, 0, sizeof(sink));
    sink.api.ctx = &sink;
    sink.api.begin = nefx_begin;
    sink.api.stage = nefx_stage;
    sink.api.commit = nefx_commit;
    sink.api.abort = nefx_abort;
    sink.ctx = ctx;
    sink.staging = ctx->storage;
    sink.limit = ctx->capacity;
    memset(&wrapped, 0, sizeof(wrapped));
    wrapped.ctx = ctx;
    wrapped.cancelled = nefx_observer_cancel;
    if (observer && observer->progress) wrapped.progress = observer->progress;
    ctx->active = 1u;
    ctx->published = NULL;
    ctx->published_len = 0;
    ns = nefx_merge_run(job, source, &sink.api, &wrapped, &workspace);
    ctx->active = 0u;
    if (merge_status) *merge_status = ns;
    if (ns == NEFX_CANCELLED) return Z63_PORT_CANCELLED;
    if (ns != NEFX_OK) return Z63_PORT_NEFX_ERROR;
    if (!ctx->published) return Z63_PORT_IO_ERROR;
    if (out_data) *out_data = ctx->published;
    if (out_size) *out_size = ctx->published_len;
    return Z63_PORT_OK;
}
