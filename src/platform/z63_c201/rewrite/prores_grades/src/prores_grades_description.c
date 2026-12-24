#include "prores_grades_description.h"

static bool same(const uint8_t *a, const uint8_t *b, uint32_t n) {
    uint8_t d = 0;
    for (uint32_t i = 0; i < n; ++i) d |= a[i] ^ b[i];
    return !d;
}

RwprRelabel rwpr_relabel(RwprVideoDescription *d, const uint8_t format[4], const uint8_t compressor[RWPR_NAME_FIELD]) {
    static const uint8_t stock_name[RWPR_NAME_FIELD] = "\x13" "Apple ProRes 422 HQ";
    /* The size counts the extensions too. Theirs are a few dozen bytes. */
    if (d->size[0] || d->size[1] || d->size[2] || d->size[3] < sizeof(RwprVideoDescription))
        return RWPR_RELABEL_UNEXPECTED;
    if (!rwpr_format_is(d->data_format, RWPR_HQ) || !same(d->compressor_name, stock_name, RWPR_NAME_FIELD)) {
        /* The stock code returned early and left our earlier result in the buffer. */
        bool ours = same(d->data_format, format, 4u) && same(d->compressor_name, compressor, RWPR_NAME_FIELD);
        return ours ? RWPR_RELABEL_DONE : RWPR_RELABEL_UNEXPECTED;
    }
    for (uint32_t i = 0; i < sizeof d->data_format; ++i) d->data_format[i] = format[i];
    for (uint32_t i = 0; i < sizeof d->compressor_name; ++i) d->compressor_name[i] = compressor[i];
    return RWPR_RELABEL_DONE;
}
