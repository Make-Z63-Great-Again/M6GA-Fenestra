#include "heif_box_core.h"

#include <string.h>

#define HVCC_MAX UINT32_C(65536)

static uint32_t get(const uint8_t *p, unsigned n)
{
    uint32_t r = 0;
    while (n--) r = (r << 8) | *p++;
    return r;
}

typedef struct {
    const uint8_t *p;
    size_t n, pos;
    unsigned zeros, left, next;
    int bad;
} rbsp;

static uint32_t bits(rbsp *r, unsigned n)
{
    uint32_t v = 0;
    if (r->bad) return 0;
    while (n--) {
        if (r->left == 0) {
            unsigned b;
            if (r->pos == r->n) { r->bad = 1; return 0; }
            b = r->p[r->pos++];
            if (r->zeros >= 2 && b == 3) {
                if (r->pos == r->n || r->p[r->pos] > 3) {
                    r->bad = 1; return 0;
                }
                r->zeros = 0;
                b = r->p[r->pos++];
            } else if (r->zeros >= 2 && b < 3) {
                r->bad = 1; return 0;
            }
            r->zeros = b == 0 ? r->zeros + 1 : 0;
            r->next = b;
            r->left = 8;
        }
        v = (v << 1) | ((r->next >> --r->left) & 1u);
    }
    return v;
}

static void skip(rbsp *r, unsigned n)
{
    while (n > 32) { (void)bits(r, 32); n -= 32; }
    (void)bits(r, n);
}

static uint32_t ue(rbsp *r)
{
    unsigned n = 0;
    uint32_t rest;
    while (!bits(r, 1)) {
        if (r->bad || ++n >= 32) { r->bad = 1; return 0; }
    }
    rest = bits(r, n);
    return (UINT32_C(1) << n) - 1 + rest;
}

/* Bounded SPS prefix parse; does not parse the VUI or validate the entire SPS. */
static int sps_geometry(const uint8_t *nal, size_t n, const heif_box_image *im)
{
    rbsp r = { nal + 2, n - 2, 0, 0, 0, 0, 0 };
    unsigned i, max_sub, prof[7], level[7];
    uint32_t w, h, l = 0, right = 0, top = 0, b = 0, ld, cd;
    skip(&r, 4);
    max_sub = bits(&r, 3);
    if (max_sub > 6) return 0;
    skip(&r, 1);
    skip(&r, 96);
    for (i = 0; i < max_sub; ++i) {
        prof[i] = bits(&r, 1);
        level[i] = bits(&r, 1);
    }
    if (max_sub) skip(&r, (8 - max_sub) * 2);
    for (i = 0; i < max_sub; ++i) {
        if (prof[i]) skip(&r, 88);
        if (level[i]) skip(&r, 8);
    }
    if (ue(&r) > 15 || ue(&r) != 1) return 0; /* SPS id, 4:2:0 */
    w = ue(&r);
    h = ue(&r);
    if (bits(&r, 1)) {
        l = ue(&r); right = ue(&r); top = ue(&r); b = ue(&r);
    }
    ld = ue(&r);
    cd = ue(&r);
    if (r.bad || ld != 2 || cd != 2 || !w || !h) return 0;
    if (2 * ((uint64_t)l + right) >= w ||
        2 * ((uint64_t)top + b) >= h) return 0;
    return w - 2 * ((uint64_t)l + right) == im->width &&
           h - 2 * ((uint64_t)top + b) == im->height;
}

static int nal_header(const uint8_t *p, size_t n, unsigned *t)
{
    if (n < 3 || (p[0] & 0x81u) || (p[1] & 0xf8u) || !(p[1] & 7u))
        return 0; /* forbidden_zero_bit, layer_id, temporal_id_plus1 */
    *t = (p[0] >> 1) & 63u;
    return 1;
}

static heif_box_status validate_hvcc(const heif_box_image *im)
{
    const uint8_t *p = im->hvcc;
    size_t at = 23, len = im->hvcc_size;
    unsigned i, j, type, count, got = 0;
    if (len < 23 || p[0] != 1 || (p[13] & 0xf0u) != 0xf0u ||
        (p[15] & 0xfcu) != 0xfcu || (p[16] & 0xfcu) != 0xfcu ||
        (p[17] & 0xf8u) != 0xf8u || (p[18] & 0xf8u) != 0xf8u)
        return HEIF_BOX_MALFORMED;
    if ((p[1] & 0xdfu) != 2 || (p[16] & 3u) != 1 ||
        (p[17] & 7u) != 2 || (p[18] & 7u) != 2 || (p[21] & 3u) != 3)
        return HEIF_BOX_UNSUPPORTED;
    for (i = 0; i < p[22]; ++i) {
        unsigned header, mask;
        if (len - at < 3) return HEIF_BOX_MALFORMED;
        header = p[at++];
        type = header & 63u;
        count = (unsigned)get(p + at, 2); at += 2;
        if (type >= 32 && type <= 34) {
            if (count != 1) return HEIF_BOX_UNSUPPORTED;
            if (!(header & 0x80u)) return HEIF_BOX_MALFORMED;
            mask = 1u << (type - 32);
        } else if (type == 39 || type == 40) {
            mask = 1u << (type - 36);
        } else {
            return HEIF_BOX_UNSUPPORTED;
        }
        if ((header & 0x40u) || !count || (got & mask))
            return HEIF_BOX_MALFORMED;
        got |= mask;
        for (j = 0; j < count; ++j) {
            unsigned actual;
            size_t n;
            if (len - at < 2) return HEIF_BOX_MALFORMED;
            n = get(p + at, 2); at += 2;
            if (n > len - at || !nal_header(p + at, n, &actual) || actual != type)
                return HEIF_BOX_MALFORMED;
            if (type == 33 && !sps_geometry(p + at, n, im))
                return HEIF_BOX_MALFORMED;
            at += n;
        }
    }
    return ((got & 7u) == 7u && at == len) ? HEIF_BOX_OK : HEIF_BOX_MALFORMED;
}

static heif_box_status validate_sample(const heif_box_image *im)
{
    const uint8_t *p = im->sample;
    size_t at = 0, len = im->sample_size;
    unsigned picture_type = 0;
    int suffix = 0, aud = 0;
    while (at < len) {
        size_t n;
        unsigned type;
        if (len - at < 4) return HEIF_BOX_MALFORMED;
        n = get(p + at, 4); at += 4;
        if (n > len - at || !nal_header(p + at, n, &type))
            return HEIF_BOX_MALFORMED;
        if (type >= 16 && type <= 21) {
            unsigned first = p[at + 2] & 0x80u;
            if (suffix || (!picture_type && !first) ||
                (picture_type && (first || type != picture_type)))
                return HEIF_BOX_MALFORMED;
            picture_type = type;
        } else if (type == 35 && at == 4 && !aud) {
            aud = 1; /* optional AUD must be first */
        } else if (type == 39 && !picture_type) {
            /* prefix SEI */
        } else if (type == 40 && picture_type) {
            suffix = 1;
        } else if (type != 38) {
            return HEIF_BOX_UNSUPPORTED;
        }
        at += n;
    }
    return picture_type ? HEIF_BOX_OK : HEIF_BOX_MALFORMED;
}

static heif_box_status validate_image(const heif_box_image *im)
{
    if (!im || !im->hvcc || !im->sample || !im->width || !im->height ||
        !im->hvcc_size || !im->sample_size || im->full_range > 1)
        return HEIF_BOX_INVALID;
    if (im->hvcc_size > HVCC_MAX || (uint64_t)im->sample_size > UINT32_MAX)
        return HEIF_BOX_LIMIT;
    if (im->profile != HEIF_BOX_SRGB && im->profile != HEIF_BOX_BT709)
        return HEIF_BOX_UNSUPPORTED;
    if (im->matrix != HEIF_BOX_MATRIX_BT709 && im->matrix != HEIF_BOX_MATRIX_BT470BG &&
        im->matrix != HEIF_BOX_MATRIX_SMPTE170M && im->matrix != HEIF_BOX_MATRIX_BT2020_NCL)
        return HEIF_BOX_UNSUPPORTED;
    return HEIF_BOX_OK;
}

typedef struct { uint8_t *dst; size_t at; } writer;

static void put_at(uint8_t *p, uint32_t v, unsigned n)
{
    while (n) { p[--n] = (uint8_t)v; v >>= 8; }
}

static void num(writer *w, uint32_t v, unsigned n)
{
    if (w->dst) put_at(w->dst + w->at, v, n);
    w->at += n;
}

static void data(writer *w, const void *p, size_t n)
{
    if (w->dst) memcpy(w->dst + w->at, p, n);
    w->at += n;
}

static size_t box(writer *w, const char tag[4])
{
    size_t at = w->at;
    num(w, 0, 4); data(w, tag, 4);
    return at;
}

static void end(writer *w, size_t at)
{
    if (w->dst) put_at(w->dst + at, (uint32_t)(w->at - at), 4);
}

static size_t full(writer *w, const char tag[4], unsigned version, unsigned flags)
{
    size_t at = box(w, tag);
    num(w, version, 1); num(w, flags, 3);
    return at;
}

static void item_properties(writer *w, const heif_box_image *im)
{
    size_t at = box(w, "hvcC");
    data(w, im->hvcc, im->hvcc_size); end(w, at);
    at = full(w, "ispe", 0, 0);
    num(w, im->width, 4); num(w, im->height, 4); end(w, at);
    at = full(w, "pixi", 0, 0);
    num(w, UINT32_C(0x030a0a0a), 4); end(w, at);
    at = box(w, "colr");
    data(w, "nclx", 4);
    num(w, 1, 2);
    num(w, im->profile == HEIF_BOX_SRGB ? 13u : 1u, 2);
    num(w, (unsigned)im->matrix, 2);
    num(w, im->full_range ? 128u : 0u, 1);
    end(w, at);
}

static void metadata(writer *w, const heif_box_image *const im[2], unsigned n,
                     uint32_t payload)
{
    size_t at, meta, iprp, inner;
    unsigned i;
    at = box(w, "ftyp");
    data(w, "heix", 4); num(w, 0, 4); data(w, "mif1heix", 8); end(w, at);
    meta = full(w, "meta", 0, 0);
    at = full(w, "hdlr", 0, 0);
    num(w, 0, 4); data(w, "pict", 4);
    for (i = 0; i < 3; ++i) num(w, 0, 4);
    data(w, "PictureHandler", sizeof("PictureHandler")); end(w, at);
    at = full(w, "pitm", 0, 0);
    num(w, 1, 2); end(w, at);
    at = full(w, "iloc", 0, 0);
    num(w, 0x4400, 2); num(w, n, 2); /* offsets/lengths 4 bytes, no base offset */
    for (i = 0; i < n; ++i) {
        uint32_t len = (uint32_t)im[i]->sample_size;
        num(w, i + 1, 2); num(w, 0, 2); num(w, 1, 2);
        num(w, payload, 4); num(w, len, 4);
        /* Called with payload 0 in size-only pass; updates only for emitted offsets. */
        if (w->dst) payload += len;
    }
    end(w, at);
    at = full(w, "iinf", 0, 0);
    num(w, n, 2);
    for (i = 0; i < n; ++i) {
        inner = full(w, "infe", 2, i == 0 ? 0u : 1u);
        num(w, i + 1, 2); num(w, 0, 2); data(w, "hvc1", 4);
        if (i == 0) data(w, "Primary", sizeof("Primary"));
        else data(w, "Thumbnail", sizeof("Thumbnail"));
        end(w, inner);
    }
    end(w, at);
    if (n == 2) {
        at = full(w, "iref", 0, 0);
        inner = box(w, "thmb");
        num(w, 2, 2); num(w, 1, 2); num(w, 1, 2); /* thumbnail is source */
        end(w, inner); end(w, at);
    }
    iprp = box(w, "iprp");
    at = box(w, "ipco");
    for (i = 0; i < n; ++i) item_properties(w, im[i]);
    end(w, at);
    at = full(w, "ipma", 0, 0);
    num(w, n, 4);
    for (i = 0; i < n; ++i) {
        unsigned index = 4u * i + 1u;
        num(w, i + 1, 2); num(w, 4, 1);
        num(w, 0x80u | index, 1); /* hvcC is essential */
        num(w, index + 1u, 1); num(w, index + 2u, 1); num(w, index + 3u, 1);
    }
    end(w, at); end(w, iprp); end(w, meta);
}

typedef struct { uint32_t payload; size_t total; } layout;

static heif_box_status plan(const heif_box_image *const im[2], unsigned n, layout *l)
{
    unsigned i;
    uint64_t total;
    heif_box_status s;
    writer dry = { NULL, 0 };
    for (i = 0; i < n; ++i) {
        s = validate_image(im[i]);
        if (s != HEIF_BOX_OK) return s;
    }
    if (n == 2 && (im[1]->width > im[0]->width || im[1]->height > im[0]->height ||
                   (im[1]->width == im[0]->width && im[1]->height == im[0]->height)))
        return HEIF_BOX_INVALID;
    metadata(&dry, im, n, 0);
    total = (uint64_t)dry.at + 8; /* mdat header */
    l->payload = (uint32_t)total; /* metadata bounded by two HVCC_MAX records */
    for (i = 0; i < n; ++i) total += im[i]->sample_size;
    if (total > UINT32_MAX || total > SIZE_MAX) return HEIF_BOX_LIMIT;
    l->total = (size_t)total;
    return HEIF_BOX_OK;
}

static heif_box_status validate_payloads(const heif_box_image *const im[2], unsigned n)
{
    unsigned i;
    for (i = 0; i < n; ++i) {
        heif_box_status s = validate_hvcc(im[i]);
        if (s != HEIF_BOX_OK) return s;
        s = validate_sample(im[i]);
        if (s != HEIF_BOX_OK) return s;
    }
    return HEIF_BOX_OK;
}

heif_box_status heif_box_measure(const heif_box_image *primary,
                                 const heif_box_image *thumbnail,
                                 size_t *required)
{
    const heif_box_image *im[2] = { primary, thumbnail };
    unsigned n = thumbnail ? 2u : 1u;
    layout l;
    heif_box_status s;
    if (!required) return HEIF_BOX_INVALID;
    s = plan(im, n, &l);
    if (s != HEIF_BOX_OK) return s;
    s = validate_payloads(im, n);
    if (s == HEIF_BOX_OK) *required = l.total;
    return s;
}

static int overlap(const void *a_, size_t an, const void *b_, size_t bn)
{
    uintptr_t a = (uintptr_t)a_, b = (uintptr_t)b_;
    return a <= b ? b - a < an : a - b < bn;
}

heif_box_status heif_box_write(const heif_box_image *primary,
                               const heif_box_image *thumbnail,
                               uint8_t *dst, size_t capacity)
{
    const heif_box_image *im[2] = { primary, thumbnail };
    unsigned n = thumbnail ? 2u : 1u, i;
    layout l;
    size_t mdat;
    writer w = { dst, 0 };
    heif_box_status s;
    if (!dst) return HEIF_BOX_INVALID;
    s = plan(im, n, &l);
    if (s != HEIF_BOX_OK) return s;
    if (capacity < l.total) return HEIF_BOX_NO_SPACE;
    for (i = 0; i < n; ++i) {
        if (overlap(dst, l.total, im[i], sizeof(*im[i])) ||
            overlap(dst, l.total, im[i]->hvcc, im[i]->hvcc_size) ||
            overlap(dst, l.total, im[i]->sample, im[i]->sample_size))
            return HEIF_BOX_INVALID;
    }
    s = validate_payloads(im, n);
    if (s != HEIF_BOX_OK) return s;
    metadata(&w, im, n, l.payload);
    mdat = box(&w, "mdat");
    for (i = 0; i < n; ++i) data(&w, im[i]->sample, im[i]->sample_size);
    end(&w, mdat);
    return HEIF_BOX_OK;
}
