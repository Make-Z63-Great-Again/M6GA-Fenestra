#include "../src/platform/z63_c201/prores_writer.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void stock_template(uint8_t out[FX_Z63_PRO_RES_TEMPLATE_LEN])
{
    memset(out, 0, FX_Z63_PRO_RES_TEMPLATE_LEN);
    memcpy(out + 4, "apch", 4);
    out[FX_Z63_PRO_RES_NAME_LEN_OFF] = 19u;
    memcpy(out + FX_Z63_PRO_RES_NAME_OFF, "Apple ProRes 422 HQ", 19u);
}

static void expect_name(const uint8_t *out, const char *name, uint8_t length, char tail)
{
    assert(out[4] == 'a' && out[5] == 'p' && out[6] == 'c' && out[7] == (uint8_t)tail);
    assert(out[FX_Z63_PRO_RES_NAME_LEN_OFF] == length);
    assert(memcmp(out + FX_Z63_PRO_RES_NAME_OFF, name, length) == 0);
    assert(out[FX_Z63_PRO_RES_NAME_OFF + length] == 0u);
}

int main(void)
{
    assert(fx_z63_prores_writer_type_value(0u) == 0u);
    assert(fx_z63_prores_writer_type_value(1u) == 1u);
    assert(fx_z63_prores_writer_type_value(2u) == 2u);
    assert(fx_z63_prores_writer_type_value(3u) == 3u);
    assert(fx_z63_prores_writer_type_value(4u) == 0u);

    volatile uint32_t field = 0u;
    fx_z63_prores_writer_type(&field, 0u);
    assert(field == 0u);
    field = 0u;
    fx_z63_prores_writer_type(&field, 2u);
    assert(field == 2u);
    field = 5u;
    fx_z63_prores_writer_type(&field, 3u);
    assert(field == 5u);

    uint8_t stock[FX_Z63_PRO_RES_TEMPLATE_LEN], out[FX_Z63_PRO_RES_TEMPLATE_LEN];
    stock_template(stock);
    assert(fx_z63_prores_writer_template(stock, out, FX_Z63_PRO_RES_TEMPLATE_LEN, 0u) == 0);
    assert(fx_z63_prores_writer_template(stock, out, FX_Z63_PRO_RES_TEMPLATE_LEN - 1u, 1u) == 0);
    assert(fx_z63_prores_writer_template(stock, out, FX_Z63_PRO_RES_TEMPLATE_LEN, 1u) == 1);
    expect_name(out, "Apple ProRes 422", 16u, 'n');
    assert(fx_z63_prores_writer_template(stock, out, FX_Z63_PRO_RES_TEMPLATE_LEN, 2u) == 1);
    expect_name(out, "Apple ProRes 422 LT", 19u, 's');
    assert(fx_z63_prores_writer_template(stock, out, FX_Z63_PRO_RES_TEMPLATE_LEN, 3u) == 1);
    expect_name(out, "Apple ProRes 422 Proxy", 22u, 'o');
    assert(fx_z63_prores_writer_template(stock, out, FX_Z63_PRO_RES_TEMPLATE_LEN, 4u) == 0);

    assert(fx_z63_prores_writer_nctg(0u, 4u, 0u) == 1u);
    assert(fx_z63_prores_writer_nctg(1u, 4u, 0u) == 0u);
    assert(fx_z63_prores_writer_nctg(0u, 3u, 0u) == 0u);
    assert(fx_z63_prores_writer_nctg(0u, 4u, 1u) == 1u);
    assert(fx_z63_prores_writer_nctg(3u, 4u, 1u) == 1u);

    assert(fx_z63_prores_writer_fourcc(0x6170636eu) == 0x61706368u);
    assert(fx_z63_prores_writer_fourcc(0x61706373u) == 0x61706368u);
    assert(fx_z63_prores_writer_fourcc(0x6170636fu) == 0x61706368u);
    assert(fx_z63_prores_writer_fourcc(0x61706368u) == 0x61706368u);
    assert(fx_z63_prores_writer_fourcc(0x4e524157u) == 0x4e524157u);

    puts("fixture: writer type/template/NCTG/FourCC per grade");
    return 0;
}
