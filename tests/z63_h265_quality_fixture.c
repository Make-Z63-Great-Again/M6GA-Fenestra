#include "h265_quality.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void make_row(uint32_t index, uint32_t bps, uint32_t *row) {
    memset(row, 0, Z63_H265_ROW_BYTES);
    row[0] = 1u;
    uint32_t local = (index - Z63_H265_FIRST_ROW) % 24u;
    uint32_t width = local < 5u ? 5376u : local < 15u ? 3840u : 1920u;
    uint32_t height = local < 5u ? 3024u : local < 15u ? 2160u : 1080u;
    uint32_t depth = index < 37u ? 8u : 10u;
    row[1] = (width << 16) | depth;
    row[2] = height;
    row[3] = 30000u;
    row[4] = 1001u;
    row[7] = bps;
}

static int is_8k(uint32_t index) {
    return index == 18u || index == 19u || index == 20u ||
           index == 42u || index == 43u || index == 44u;
}

static void test_all_rows(void) {
    static const uint32_t expected[5] = {225000000u, 135000000u, 101250000u, 67500000u, 45000000u};
    uint32_t row[9];
    for (uint32_t index = 0u; index < Z63_H265_ROW_COUNT; ++index) {
        for (uint32_t tier = 0u; tier < Z63_H265_TIER_COUNT; ++tier) {
            make_row(index, 225000000u, row);
            int applied = fx_z63_h265_quality_row(index, tier, row, Z63_H265_ROW_BYTES);
            int valid = index >= Z63_H265_FIRST_ROW && index <= Z63_H265_LAST_ROW && !is_8k(index);
            assert(applied == valid);
            if (valid) assert(row[7] == expected[tier]);
            else assert(row[7] == 225000000u);
        }
        make_row(index, 225000000u, row);
        assert(fx_z63_h265_quality_row(index, 0u, row, Z63_H265_ROW_BYTES) ==
               (int)(index >= Z63_H265_FIRST_ROW && index <= Z63_H265_LAST_ROW && !is_8k(index)));
    }
}

static void test_rejections(void) {
    uint32_t row[9];
    make_row(13u, 225000000u, row);
    assert(!fx_z63_h265_quality_row(13u, 0u, 0, Z63_H265_ROW_BYTES));
    assert(!fx_z63_h265_quality_row(13u, 0u, row, 32u));
    assert(!fx_z63_h265_quality_row(13u, 0u, row, 40u));
    assert(!fx_z63_h265_quality_row(12u, 0u, row, Z63_H265_ROW_BYTES));
    assert(!fx_z63_h265_quality_row(61u, 0u, row, Z63_H265_ROW_BYTES));
    assert(!fx_z63_h265_quality_row(13u, 5u, row, Z63_H265_ROW_BYTES));
    row[0] = 0u;
    assert(!fx_z63_h265_quality_row(13u, 0u, row, Z63_H265_ROW_BYTES));
    make_row(13u, 225000000u, row);
    row[1] ^= 1u;
    assert(!fx_z63_h265_quality_row(13u, 0u, row, Z63_H265_ROW_BYTES));
    make_row(13u, 225000000u, row);
    row[2] += 1u;
    assert(!fx_z63_h265_quality_row(13u, 0u, row, Z63_H265_ROW_BYTES));
    make_row(13u, 0u, row);
    assert(!fx_z63_h265_quality_row(13u, 0u, row, Z63_H265_ROW_BYTES));
    make_row(21u, 225000000u, row);
    assert(fx_z63_h265_quality_row(21u, 0u, row, Z63_H265_ROW_BYTES) == 1);
    make_row(18u, 225000000u, row);
    assert(fx_z63_h265_quality_row(18u, 0u, row, Z63_H265_ROW_BYTES) == 0);
}

static void test_target_values(void) {
    static const uint32_t source[5] = {225000000u, 440000000u, 56000000u, 480000000u, 28000000u};
    static const uint32_t expected[5][5] = {
        {225000000u, 135000000u, 101250000u, 67500000u, 45000000u},
        {440000000u, 264000000u, 198000000u, 132000000u, 88000000u},
        {56000000u, 33600000u, 25200000u, 16800000u, 11200000u},
        {480000000u, 288000000u, 216000000u, 144000000u, 96000000u},
        {28000000u, 16800000u, 12600000u, 8400000u, 5600000u},
    };
    for (uint32_t i = 0u; i < 5u; ++i) {
        for (uint32_t tier = 0u; tier < Z63_H265_TIER_COUNT; ++tier)
            assert(fx_z63_h265_target_bps(source[i], tier) == expected[i][tier]);
    }
    assert(fx_z63_h265_target_bps(0u, 0u) == 0u);
    assert(fx_z63_h265_target_bps(1u, 5u) == 0u);
}

static void test_menu_mapping(void) {
    for (uint32_t type = 2u; type <= 3u; ++type) {
        for (uint32_t rate = 4u; rate <= 8u; ++rate)
            assert(fx_z63_h265_menu_index(type, 7u, rate) == 13u + (type - 2u) * 24u + rate - 4u);
        for (uint32_t rate = 2u; rate <= 8u; ++rate)
            assert(fx_z63_h265_menu_index(type, 2u, rate) == 13u + (type - 2u) * 24u + 8u + rate - 2u);
        for (uint32_t rate = 0u; rate <= 8u; ++rate)
            assert(fx_z63_h265_menu_index(type, 1u, rate) == 13u + (type - 2u) * 24u + 15u + rate);
    }
    assert(fx_z63_h265_menu_index(1u, 7u, 4u) == 0u);
    assert(fx_z63_h265_menu_index(4u, 7u, 4u) == 0u);
    assert(fx_z63_h265_menu_index(2u, 7u, 3u) == 0u);
    assert(fx_z63_h265_menu_index(2u, 7u, 9u) == 0u);
    assert(fx_z63_h265_menu_index(2u, 2u, 1u) == 0u);
    assert(fx_z63_h265_menu_index(2u, 1u, 9u) == 0u);
    assert(fx_z63_h265_menu_index(2u, 3u, 4u) == 0u);
    assert(fx_z63_h265_menu_index(2u, 0u, 4u) == 0u);
}

static void test_rate_rule(void) {
    assert(fx_z63_h265_rate_rule(0x30d00u, 1u, 1u) == 0);
    assert(fx_z63_h265_rate_rule(0x30d40u, 1u, 1u) == 1);
    assert(fx_z63_h265_rate_rule(0x3a900u, 1u, 1u) == 1);
    assert(fx_z63_h265_rate_rule(0x3a8c0u, 1u, 1u) == 1);
    assert(fx_z63_h265_rate_rule(0x3a980u, 1u, 1u) == 0);
    assert(fx_z63_h265_rate_rule(0x3a900u, 0u, 1u) == 0);
    assert(fx_z63_h265_rate_rule(0x3a900u, 1u, 0u) == 0);
    assert(fx_z63_h265_rate_rule(0u, 1u, 1u) == 0);
}

static void test_labels(void) {
    static const char *const expected[5] = {"100%", "60%", "45%", "30%", "20%"};
    char label[8];
    for (uint32_t tier = 0u; tier < Z63_H265_TIER_COUNT; ++tier) {
        assert(fx_z63_h265_label(tier, label, sizeof(label)) == 1);
        assert(strcmp(label, expected[tier]) == 0);
    }
    assert(fx_z63_h265_label(5u, label, sizeof(label)) == 0);
    assert(fx_z63_h265_label(0u, label, 4u) == 0);
}

static void test_source(void) {
    assert(fx_z63_h265_source_ok(UINT64_C(0x42ac02fc) + UINT64_C(36) * 13u, 13u) == 1);
    assert(fx_z63_h265_source_ok(UINT64_C(0x42ac02fc) + UINT64_C(36) * 60u, 60u) == 1);
    assert(fx_z63_h265_source_ok(UINT64_C(0x42ac02fc) + UINT64_C(36) * 13u, 14u) == 0);
    assert(fx_z63_h265_source_ok(0u, 13u) == 0);
    assert(fx_z63_h265_source_ok(UINT64_C(0x42ac02fc), 61u) == 0);
}

static void test_state_word(void) {
    for (uint32_t tier = 0u; tier < Z63_H265_TIER_COUNT; ++tier) {
        uint32_t on = fx_z63_h265_state_pack(tier, 1u);
        uint32_t off = fx_z63_h265_state_pack(tier, 0u);
        assert(fx_z63_h265_state_active(on) == 1u);
        assert(fx_z63_h265_state_active(off) == 0u);
        assert(fx_z63_h265_state_tier(on) == tier);
        assert(fx_z63_h265_state_tier(off) == tier);
    }
    for (uint32_t i = 0u; i < 10000u; ++i) {
        uint32_t state = fx_z63_h265_state_pack(i % Z63_H265_TIER_COUNT, i & 1u);
        assert(fx_z63_h265_state_tier(state) < Z63_H265_TIER_COUNT);
        assert(fx_z63_h265_state_active(state) == (i & 1u));
    }
}

int main(void) {
    test_all_rows();
    test_rejections();
    test_target_values();
    test_menu_mapping();
    test_rate_rule();
    test_labels();
    test_source();
    test_state_word();
    puts("z63 h265 quality fixture: PASS");
    return 0;
}
