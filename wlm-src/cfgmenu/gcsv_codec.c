#include "gcsv_codec.h"

static int append_str(char *out, size_t cap, size_t *pos, const char *s)
{
    while (*s) {
        if (*pos + 1u >= cap)
            return -1;
        out[(*pos)++] = *s++;
    }
    return 0;
}

static int append_u64(char *out, size_t cap, size_t *pos, uint64_t v)
{
    char tmp[24];
    int n = 0;
    if (v == 0u) {
        if (*pos + 1u >= cap)
            return -1;
        out[(*pos)++] = '0';
        return 0;
    }
    while (v > 0u) {
        tmp[n++] = (char)('0' + (int)(v % 10ULL));
        v /= 10ULL;
    }
    while (n > 0) {
        if (*pos + 1u >= cap)
            return -1;
        out[(*pos)++] = tmp[--n];
    }
    return 0;
}

static int append_i32(char *out, size_t cap, size_t *pos, int32_t v)
{
    uint64_t uv;
    if (v < 0) {
        if (*pos + 1u >= cap)
            return -1;
        out[(*pos)++] = '-';
        uv = (uint64_t)(-(int64_t)v);
    } else {
        uv = (uint64_t)v;
    }
    return append_u64(out, cap, pos, uv);
}

int z63_gcsv_format_sample(char *out, size_t cap, const z63_evr_sample_t *s)
{
    size_t pos = 0;
    if (!out || cap == 0u || !s)
        return -1;
    if (append_u64(out, cap, &pos, s->ts_ticks) < 0)
        return -1;
    for (int i = 0; i < 3; i++) {
        if (append_str(out, cap, &pos, ",") < 0)
            return -1;
        if (append_i32(out, cap, &pos, s->v[i]) < 0)
            return -1;
    }
    if (append_str(out, cap, &pos, "\n") < 0)
        return -1;
    out[pos] = '\0';
    return (int)pos;
}
