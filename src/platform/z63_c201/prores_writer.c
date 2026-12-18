#include "prores_writer.h"

static const char names[4][23] = {
    "Apple ProRes 422 HQ",
    "Apple ProRes 422",
    "Apple ProRes 422 LT",
    "Apple ProRes 422 Proxy",
};
static const uint8_t name_len[4] = {19u, 16u, 19u, 22u};
static const char fourcc_tail[4] = {'h', 'n', 's', 'o'};

uint32_t fx_z63_prores_writer_type_value(uint32_t grade)
{
    return grade < 4u ? grade : 0u;
}

void fx_z63_prores_writer_type(volatile uint32_t *type_field, uint32_t grade)
{
    /* The stock type store leaves 0 for the ProRes front end. The hook only
     * replaces that 0 with the published grade; anything else stays stock. */
    if (type_field && grade >= 1u && grade <= 3u && *type_field == 0u)
        *type_field = grade;
}

int fx_z63_prores_writer_template(const uint8_t *stock, uint8_t *out,
                                  uint32_t length, uint32_t grade)
{
    if (!stock || !out || length != FX_Z63_PRO_RES_TEMPLATE_LEN || grade > 3u)
        return 0;
    for (uint32_t i = 0u; i < FX_Z63_PRO_RES_TEMPLATE_LEN; ++i) out[i] = stock[i];
    if (grade == 0u) return 0;
    /* bytes 4..6 stay "apc"; byte 7 selects apch/apcn/apcs/apco. */
    out[7] = (uint8_t)fourcc_tail[grade];
    out[FX_Z63_PRO_RES_NAME_LEN_OFF] = name_len[grade];
    for (uint32_t i = 0u; i < FX_Z63_PRO_RES_NAME_BYTES; ++i)
        out[FX_Z63_PRO_RES_NAME_OFF + i] = i < name_len[grade] ? (uint8_t)names[grade][i] : 0u;
    return 1;
}

uint32_t fx_z63_prores_writer_nctg(uint32_t grade, uint32_t file_type,
                                   uint32_t current_class)
{
    /* Stock ProRes class 0 becomes 1 only when the record names HQ. */
    return grade == 0u && file_type == 4u && current_class == 0u ? 1u : current_class;
}

uint32_t fx_z63_prores_writer_fourcc(uint32_t fourcc)
{
    /* stock_be32 values: apch/apcn/apcs/apco. */
    if (fourcc == 0x6170636eu || fourcc == 0x61706373u || fourcc == 0x6170636fu)
        return 0x61706368u;
    return fourcc;
}
