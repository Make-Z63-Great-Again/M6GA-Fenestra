#include "prores_grades_description.h"
#include "../../../color_observe.h"

/* The movie reader dispatches only apch to its ProRes 422 handler.
 * Adapt its single big-endian lookup. Leave the sample entry untouched,
 * including when a movie is opened after the recording plugin was disabled. */
uint32_t rwpr_playback_fourcc(const uint8_t *format) {
    if (!format) return 0u;
    if (rwpr_format_is(format, RWPR_422) || rwpr_format_is(format, RWPR_LT) ||
        rwpr_format_is(format, RWPR_PROXY)) {
        CO_HIT(CO_PR);
        return UINT32_C(0x61706368); /* apch */
    }
    return ((uint32_t)format[0] << 24) | ((uint32_t)format[1] << 16) |
           ((uint32_t)format[2] << 8) | format[3];
}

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
