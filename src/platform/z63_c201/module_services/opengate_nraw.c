/* z63.opengate v2 route verification table (108 sites), geometry record fix,
 * and N-RAW header patcher. */
#include "opengate_internal.h"

/* All 108 unique route sites verified against C2.01 image. */
static const struct { uint64_t at; uint32_t stock; } k_og_sites[] = {
    /* frame.* (17) */
    {Z63_OG_FRAME_CURSOR_SITE,      Z63_OG_FRAME_CURSOR_STOCK},
    {Z63_OG_FRAME_MARK_SITE,        Z63_OG_FRAME_MARK_STOCK},
    {Z63_OG_FRAME_SELECT_SITE,      Z63_OG_FRAME_SELECT_STOCK},
    {Z63_OG_FRAME_ROW_50K6_SITE,    Z63_OG_FRAME_ROW_50K6_STOCK},
    {Z63_OG_FRAME_ROW_30K6_SITE,    Z63_OG_FRAME_ROW_30K6_STOCK},
    {Z63_OG_FRAME_ROW_25K6_SITE,    Z63_OG_FRAME_ROW_25K6_STOCK},
    {Z63_OG_FRAME_ROW_24K6_SITE,    Z63_OG_FRAME_ROW_24K6_STOCK},
    {Z63_OG_FRAME_ROW_504K_SITE,    Z63_OG_FRAME_ROW_504K_STOCK},
    {Z63_OG_FRAME_ROW_304K_SITE,    Z63_OG_FRAME_ROW_304K_STOCK},
    {Z63_OG_FRAME_ROW_254K_SITE,    Z63_OG_FRAME_ROW_254K_STOCK},
    {Z63_OG_FRAME_ROW_244K_SITE,    Z63_OG_FRAME_ROW_244K_STOCK},
    {Z63_OG_FRAME_ROW_H8_30_SITE,   Z63_OG_FRAME_ROW_H8_30_STOCK},
    {Z63_OG_FRAME_ROW_H8_25_SITE,   Z63_OG_FRAME_ROW_H8_25_STOCK},
    {Z63_OG_FRAME_ROW_H8_24_SITE,   Z63_OG_FRAME_ROW_H8_24_STOCK},
    {Z63_OG_FRAME_ROW_H10_30_SITE,  Z63_OG_FRAME_ROW_H10_30_STOCK},
    {Z63_OG_FRAME_ROW_H10_25_SITE,  Z63_OG_FRAME_ROW_H10_25_STOCK},
    {Z63_OG_FRAME_ROW_H10_24_SITE,  Z63_OG_FRAME_ROW_H10_24_STOCK},
    /* geom.plan.* (2) */
    {Z63_OG_GEOM_PLAN_BL_SITE,      Z63_OG_GEOM_PLAN_BL_STOCK},
    {Z63_OG_GEOM_PLAN_TAIL_SITE,    Z63_OG_GEOM_PLAN_TAIL_STOCK},
    /* nraw.header.* (2) */
    {Z63_OG_NRAW_HEADER_0_SITE,     Z63_OG_NRAW_HEADER_0_STOCK},
    {Z63_OG_NRAW_HEADER_1_SITE,     Z63_OG_NRAW_HEADER_1_STOCK},
    /* geom.replan / geom.sens_copy (2) */
    {Z63_OG_GEOM_REPLAN_SITE,       Z63_OG_GEOM_REPLAN_STOCK},
    {Z63_OG_GEOM_SENS_COPY_SITE,    Z63_OG_GEOM_SENS_COPY_STOCK},
    /* geom.dims.* (5) */
    {Z63_OG_GEOM_DIMS_0_SITE,       Z63_OG_GEOM_DIMS_0_STOCK},
    {Z63_OG_GEOM_DIMS_1_SITE,       Z63_OG_GEOM_DIMS_1_STOCK},
    {Z63_OG_GEOM_DIMS_2_SITE,       Z63_OG_GEOM_DIMS_2_STOCK},
    {Z63_OG_GEOM_DIMS_3_SITE,       Z63_OG_GEOM_DIMS_3_STOCK},
    {Z63_OG_GEOM_DIMS_4_SITE,       Z63_OG_GEOM_DIMS_4_STOCK},
    /* geom.tail.* (3) */
    {Z63_OG_GEOM_TAIL_D78C_SITE,    Z63_OG_GEOM_TAIL_D78C_STOCK},
    {Z63_OG_GEOM_TAIL_D804_SITE,    Z63_OG_GEOM_TAIL_D804_STOCK},
    {Z63_OG_GEOM_TAIL_DA18_SITE,    Z63_OG_GEOM_TAIL_DA18_STOCK},
    /* geom.eb40.* (5) */
    {Z63_OG_GEOM_EB40_0_SITE,       Z63_OG_GEOM_EB40_0_STOCK},
    {Z63_OG_GEOM_EB40_1_SITE,       Z63_OG_GEOM_EB40_1_STOCK},
    {Z63_OG_GEOM_EB40_2_SITE,       Z63_OG_GEOM_EB40_2_STOCK},
    {Z63_OG_GEOM_EB40_3_SITE,       Z63_OG_GEOM_EB40_3_STOCK},
    {Z63_OG_GEOM_EB40_4_SITE,       Z63_OG_GEOM_EB40_4_STOCK},
    /* geom.ebc0.* (2) */
    {Z63_OG_GEOM_EBC0_0_SITE,       Z63_OG_GEOM_EBC0_0_STOCK},
    {Z63_OG_GEOM_EBC0_1_SITE,       Z63_OG_GEOM_EBC0_1_STOCK},
    /* geom.ec38.* (3) */
    {Z63_OG_GEOM_EC38_0_SITE,       Z63_OG_GEOM_EC38_0_STOCK},
    {Z63_OG_GEOM_EC38_1_SITE,       Z63_OG_GEOM_EC38_1_STOCK},
    {Z63_OG_GEOM_EC38_2_SITE,       Z63_OG_GEOM_EC38_2_STOCK},
    /* geom.ee00.* / geom.ee00t.* (12) */
    {Z63_OG_GEOM_EE00_0_SITE,       Z63_OG_GEOM_EE00_0_STOCK},
    {Z63_OG_GEOM_EE00_1_SITE,       Z63_OG_GEOM_EE00_1_STOCK},
    {Z63_OG_GEOM_EE00_2_SITE,       Z63_OG_GEOM_EE00_2_STOCK},
    {Z63_OG_GEOM_EE00_3_SITE,       Z63_OG_GEOM_EE00_3_STOCK},
    {Z63_OG_GEOM_EE00_4_SITE,       Z63_OG_GEOM_EE00_4_STOCK},
    {Z63_OG_GEOM_EE00_5_SITE,       Z63_OG_GEOM_EE00_5_STOCK},
    {Z63_OG_GEOM_EE00_6_SITE,       Z63_OG_GEOM_EE00_6_STOCK},
    {Z63_OG_GEOM_EE00_7_SITE,       Z63_OG_GEOM_EE00_7_STOCK},
    {Z63_OG_GEOM_EE00_8_SITE,       Z63_OG_GEOM_EE00_8_STOCK},
    {Z63_OG_GEOM_EE00T_0_SITE,      Z63_OG_GEOM_EE00T_0_STOCK},
    {Z63_OG_GEOM_EE00T_1_SITE,      Z63_OG_GEOM_EE00T_1_STOCK},
    {Z63_OG_GEOM_EE00T_2_SITE,      Z63_OG_GEOM_EE00T_2_STOCK},
    /* geom.cls.* (17) */
    {Z63_OG_GEOM_CLS_0_SITE,        Z63_OG_GEOM_CLS_0_STOCK},
    {Z63_OG_GEOM_CLS_1_SITE,        Z63_OG_GEOM_CLS_1_STOCK},
    {Z63_OG_GEOM_CLS_2_SITE,        Z63_OG_GEOM_CLS_2_STOCK},
    {Z63_OG_GEOM_CLS_3_SITE,        Z63_OG_GEOM_CLS_3_STOCK},
    {Z63_OG_GEOM_CLS_4_SITE,        Z63_OG_GEOM_CLS_4_STOCK},
    {Z63_OG_GEOM_CLS_5_SITE,        Z63_OG_GEOM_CLS_5_STOCK},
    {Z63_OG_GEOM_CLS_6_SITE,        Z63_OG_GEOM_CLS_6_STOCK},
    {Z63_OG_GEOM_CLS_7_SITE,        Z63_OG_GEOM_CLS_7_STOCK},
    {Z63_OG_GEOM_CLS_8_SITE,        Z63_OG_GEOM_CLS_8_STOCK},
    {Z63_OG_GEOM_CLS_9_SITE,        Z63_OG_GEOM_CLS_9_STOCK},
    {Z63_OG_GEOM_CLS_10_SITE,       Z63_OG_GEOM_CLS_10_STOCK},
    {Z63_OG_GEOM_CLS_11_SITE,       Z63_OG_GEOM_CLS_11_STOCK},
    {Z63_OG_GEOM_CLS_12_SITE,       Z63_OG_GEOM_CLS_12_STOCK},
    {Z63_OG_GEOM_CLS_13_SITE,       Z63_OG_GEOM_CLS_13_STOCK},
    {Z63_OG_GEOM_CLS_14_SITE,       Z63_OG_GEOM_CLS_14_STOCK},
    {Z63_OG_GEOM_CLS_15_SITE,       Z63_OG_GEOM_CLS_15_STOCK},
    {Z63_OG_GEOM_CLS_16_SITE,       Z63_OG_GEOM_CLS_16_STOCK},
    {Z63_OG_PRORES_ROW_SITE,         Z63_OG_PRORES_ROW_STOCK},
    {Z63_OG_PRORES_RAW_ROW_SITE,     Z63_OG_PRORES_RAW_ROW_STOCK},
    /* prores.container.* (6) */
    {Z63_OG_PRORES_CONT_0_SITE,     Z63_OG_PRORES_CONT_0_STOCK},
    {Z63_OG_PRORES_RAW_CONT_0_SITE, Z63_OG_PRORES_RAW_CONT_0_STOCK},
    {Z63_OG_PRORES_CONT_1_SITE,     Z63_OG_PRORES_CONT_1_STOCK},
    {Z63_OG_PRORES_RAW_CONT_1_SITE, Z63_OG_PRORES_RAW_CONT_1_STOCK},
    {Z63_OG_PRORES_CONT_2_SITE,     Z63_OG_PRORES_CONT_2_STOCK},
    {Z63_OG_PRORES_RAW_CONT_2_SITE, Z63_OG_PRORES_RAW_CONT_2_STOCK},
    /* af.* (30) */
    {Z63_OG_AF_FAMILY_0_SITE,       Z63_OG_AF_FAMILY_0_STOCK},
    {Z63_OG_AF_FAMILY_1_SITE,       Z63_OG_AF_FAMILY_1_STOCK},
    {Z63_OG_AF_FAMILY_2_SITE,       Z63_OG_AF_FAMILY_2_STOCK},
    {Z63_OG_AF_FAMILY_3_SITE,       Z63_OG_AF_FAMILY_3_STOCK},
    {Z63_OG_AF_FAMILY_4_SITE,       Z63_OG_AF_FAMILY_4_STOCK},
    {Z63_OG_AF_FAMILY_5_SITE,       Z63_OG_AF_FAMILY_5_STOCK},
    {Z63_OG_AF_FAMILY_6_SITE,       Z63_OG_AF_FAMILY_6_STOCK},
    {Z63_OG_AF_AREA_GET_SITE,       Z63_OG_AF_AREA_GET_STOCK},
    {Z63_OG_AF_GRID_0_SITE,         Z63_OG_AF_GRID_0_STOCK},
    {Z63_OG_AF_GRID_1_SITE,         Z63_OG_AF_GRID_1_STOCK},
    {Z63_OG_AF_GRID_2_SITE,         Z63_OG_AF_GRID_2_STOCK},
    {Z63_OG_AF_GRID_3_SITE,         Z63_OG_AF_GRID_3_STOCK},
    {Z63_OG_AF_GRID_4_SITE,         Z63_OG_AF_GRID_4_STOCK},
    {Z63_OG_AF_GRID_5_SITE,         Z63_OG_AF_GRID_5_STOCK},
    {Z63_OG_AF_GRID_6_SITE,         Z63_OG_AF_GRID_6_STOCK},
    {Z63_OG_AF_GRID_7_SITE,         Z63_OG_AF_GRID_7_STOCK},
    {Z63_OG_AF_GRID_8_SITE,         Z63_OG_AF_GRID_8_STOCK},
    {Z63_OG_AF_GRID_9_SITE,         Z63_OG_AF_GRID_9_STOCK},
    {Z63_OG_AF_GRID_10_SITE,        Z63_OG_AF_GRID_10_STOCK},
    {Z63_OG_AF_GRID_11_SITE,        Z63_OG_AF_GRID_11_STOCK},
    {Z63_OG_AF_GRID_12_SITE,        Z63_OG_AF_GRID_12_STOCK},
    {Z63_OG_AF_ZOOM_0_SITE,         Z63_OG_AF_ZOOM_0_STOCK},
    {Z63_OG_AF_ZOOM_1_SITE,         Z63_OG_AF_ZOOM_1_STOCK},
    {Z63_OG_AF_ZOOM_2_SITE,         Z63_OG_AF_ZOOM_2_STOCK},
    {Z63_OG_AF_ZOOM_3_SITE,         Z63_OG_AF_ZOOM_3_STOCK},
    {Z63_OG_AF_ZOOM_4_SITE,         Z63_OG_AF_ZOOM_4_STOCK},
    {Z63_OG_AF_BOUNDS_0_SITE,       Z63_OG_AF_BOUNDS_0_STOCK},
    {Z63_OG_AF_BOUNDS_1_SITE,       Z63_OG_AF_BOUNDS_1_STOCK},
    {Z63_OG_AF_DISPLAY_SITE,        Z63_OG_AF_DISPLAY_STOCK},
    {Z63_OG_AF_LIT_SITE,            Z63_OG_AF_LIT_STOCK},
};

uint32_t fx_z63_opengate_routes_check(int32_t *detail) {
    for (uint32_t i = 0u; i < (uint32_t)(sizeof(k_og_sites) / sizeof(k_og_sites[0])); ++i) {
        const uint32_t r = fw_route(k_og_sites[i].at, k_og_sites[i].stock);
        if (r == FW_ROUTE_READY)
            continue;
        if (detail)
            *detail = (int32_t)i + 1;
        return r;
    }
    if (detail)
        *detail = 0;
    return FW_ROUTE_READY;
}

/* --- Geometry record helpers --- */
uint32_t og_i_plan_path(uintptr_t spec, const FxZ63OpenGatePolicy *p) {
    if (!spec || og_i_ld32(spec + 4u) != p->plan_area)
        return 0u;
    uint32_t type = og_i_ld32(spec);
    uint32_t bit = type < 32u ? (1u << type) : 0u;
    if (bit & p->plan_6k_mask) return FX_Z63_OG_KIND_6K;
    if (bit & p->plan_4k_mask) return FX_Z63_OG_KIND_4K;
    return 0u;
}

int og_i_block_known(uintptr_t dst, uintptr_t stock, uintptr_t open) {
    for (uint32_t off = 0u; off < 16u; off += 2u) {
        uint16_t v = og_i_ld16(dst + off);
        if (v != og_i_ld16(stock + off) && v != og_i_ld16(open + off))
            return 0;
    }
    return 1;
}

void og_i_put_block(uintptr_t to, uintptr_t from) {
    for (uint32_t off = 0u; off < 16u; off += 2u)
        og_i_st16(to + off, og_i_ld16(from + off));
}

int og_i_row_mixed(uintptr_t address) {
    uint16_t v = og_i_ld16(address);
    return v == 3432u || v == 4040u;
}

static int og_rec6_known(void) {
    return og_i_ld16(Z63_OG_REC6 + 6u) == 6064u && og_i_row_mixed(Z63_OG_REC6 + 2u) &&
           og_i_row_mixed(Z63_OG_REC6 + 0x19eu) && og_i_row_mixed(Z63_OG_REC6 + 0x1f4u) &&
           og_i_block_known(Z63_OG_REC6 + OG_RECORD_BLOCK_OFF,
                            Z63_OG_BLOCK_STOCK, Z63_OG_BLOCK_OPEN);
}

static void og_rec6_rows(uint16_t value) {
    og_i_st16(Z63_OG_REC6 + 2u, value);
    og_i_st16(Z63_OG_REC6 + 0x19eu, value);
    og_i_st16(Z63_OG_REC6 + 0x1f4u, value);
}

/* The plan records are separate from the sync table. Only retire our own
 * unmodified projections, under the same fix lock used by the plan hook. */
static uint32_t owned_plans;

void og_i_restore_plans(uint32_t keep_kind) {
    if (!owned_plans || og_i_record_busy()) return;
    for (uint32_t kind = FX_Z63_OG_KIND_4K; kind <= FX_Z63_OG_KIND_6K; kind += 2u) {
        if (kind == keep_kind || !(owned_plans & (1u << kind))) continue;
        owned_plans &= ~(1u << kind);
        uintptr_t record = kind == FX_Z63_OG_KIND_6K ? Z63_OG_REC6 : Z63_OG_REC4;
        if (!og_i_block_known(record + OG_RECORD_BLOCK_OFF, Z63_OG_BLOCK_OPEN, Z63_OG_BLOCK_OPEN))
            continue;
        if (kind == FX_Z63_OG_KIND_6K) {
            if (!og_rec6_known()) continue;
            og_rec6_rows(3432u);
        }
        og_i_put_block(record + OG_RECORD_BLOCK_OFF, Z63_OG_BLOCK_STOCK);
    }
}

int fx_z63_opengate_fix_plan_record(uintptr_t record, uintptr_t stock_block,
                                    uintptr_t open_block, uint32_t kind) {
    if (!record || !stock_block || !open_block || !og_i_policy_ready() ||
        (kind != FX_Z63_OG_KIND_4K && kind != FX_Z63_OG_KIND_6K))
        return 0;
    if (!og_i_block_known(record + OG_RECORD_BLOCK_OFF, stock_block, open_block))
        return 0;
    if (kind == FX_Z63_OG_KIND_6K) {
        if (record != Z63_OG_REC6 || !og_rec6_known())
            return 0;
        og_rec6_rows(4040u);
    }
    if (record == (kind == FX_Z63_OG_KIND_6K ? Z63_OG_REC6 : Z63_OG_REC4) &&
        stock_block == Z63_OG_BLOCK_STOCK && open_block == Z63_OG_BLOCK_OPEN)
        owned_plans |= 1u << kind;
    og_i_put_block(record + OG_RECORD_BLOCK_OFF, open_block);
    return 1;
}

/* --- N-RAW header helpers --- */
typedef struct {
    uint8_t *rows;
    uint8_t *ratio;
    uint8_t *ifd;
} OgNrawAtoms;

static uint32_t og_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint32_t og_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t og_le16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static void og_put_le16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static uint32_t og_ifd_type_size(uint16_t type) {
    if (type == 1u || type == 2u || type == 6u || type == 7u) return 1u;
    if (type == 3u || type == 8u) return 2u;
    if (type == 4u || type == 9u || type == 11u) return 4u;
    if (type == 5u || type == 10u || type == 12u) return 8u;
    return 0u;
}

static int og_nraw_ifd(uint8_t *value, uint32_t bytes, uint32_t kind, uint8_t **out) {
    if (bytes < 3u || value[0] != 0u || value[1] != 'I' || value[2] != 'I')
        return 0;
    uint32_t pos = 3u;
    uint8_t *found = 0;
    while (pos < bytes) {
        if (bytes - pos < 8u)
            return 0;
        uint16_t tag = og_le16(value + pos);
        uint16_t type = og_le16(value + pos + 2u);
        uint32_t count = og_le32(value + pos + 4u);
        uint32_t unit = og_ifd_type_size(type);
        if (!unit || !count || count > OG_NRAW_BUFFER_SIZE ||
            unit > (bytes - pos - 8u) / count)
            return 0;
        uint32_t span = 8u + unit * count;
        if (tag == 0x45u) {
            if (found || type != 3u || count != 4u)
                return 0;
            found = value + pos + 8u;
        }
        pos += span;
    }
    if (!found || pos != bytes)
        return 0;
    uint16_t area = og_le16(found), ratio = og_le16(found + 2u);
    uint16_t width = og_le16(found + 4u), rows = og_le16(found + 6u);
    if (ratio != 4u)
        return 0;
    const uint16_t want_a = (kind == FX_Z63_OG_KIND_6K) ? 6u : 4u;
    const uint16_t want_w = (kind == FX_Z63_OG_KIND_6K) ? 6048u : 4032u;
    const uint16_t want_r = (kind == FX_Z63_OG_KIND_6K) ? 3402u : 2268u;
    if (area != want_a || width != want_w || rows != want_r)
        return 0;
    *out = found;
    return 1;
}

static int og_nraw_check_preamble(const uint8_t *buf, uint32_t bytes, uint32_t *end_out) {
    uint32_t box = og_be32(buf);
    if (box < OG_NRAW_BUFFER_SIZE ||
        og_be32(buf + 4u) != OG_FOURCC('N', 'R', 'A', 'W') ||
        og_be32(buf + 8u) != 12u ||
        og_be32(buf + 12u) != OG_FOURCC('N', 'R', 'F', 'M'))
        return 0;
    uint32_t fh = og_be32(buf + 0x14u);
    if (og_be32(buf + 0x18u) != OG_FOURCC('N', 'R', 'F', 'H') ||
        fh < 8u || fh > bytes - 0x14u || fh > box - 0x14u ||
        fh > OG_NRAW_BUFFER_SIZE - 0x14u)
        return 0;
    *end_out = 0x14u + fh;
    return 1;
}

static int og_nraw_match_atom(uint8_t *value, uint32_t value_len, uint32_t tag,
                              uint32_t kind, uint32_t *seen, OgNrawAtoms *atoms) {
    if (tag == 0x01100101u) {
        if ((*seen & 1u) || value_len != 5u)
            return 0;
        uint16_t h = (uint16_t)(((uint16_t)value[3] << 8) | value[4]);
        if (value[0] || value[1] || value[2] ||
            h != (kind == FX_Z63_OG_KIND_6K ? 3410u : 2276u))
            return 0;
        atoms->rows = value;
        *seen |= 1u;
    } else if (tag == 0x0190000bu) {
        uint8_t a = (uint8_t)(kind == FX_Z63_OG_KIND_6K ? 6u : 4u);
        if ((*seen & 2u) || value_len != 5u || value[0] != 0u ||
            value[1] != a || value[2] != a || value[3] != 4u || value[4] != 4u)
            return 0;
        atoms->ratio = value;
        *seen |= 2u;
    } else if (tag == 0x02000001u) {
        if ((*seen & 4u) || !og_nraw_ifd(value, value_len, kind, &atoms->ifd))
            return 0;
        *seen |= 4u;
    }
    return 1;
}

static int og_nraw_apply_patch(const OgNrawAtoms *atoms, uint32_t kind) {
    uint16_t open_rows = (uint16_t)(kind == FX_Z63_OG_KIND_6K ? 4040u : 2692u);
    if (kind == FX_Z63_OG_KIND_4K && atoms->ratio[1] != 4u)
        return 0;
    atoms->rows[3] = (uint8_t)(open_rows >> 8);
    atoms->rows[4] = (uint8_t)open_rows;
    if (kind == FX_Z63_OG_KIND_4K) {
        atoms->ratio[1] = 6u;
        atoms->ratio[2] = 6u;
        og_put_le16(atoms->ifd, 6u);
        og_put_le16(atoms->ifd + 6u, 2688u);
    } else {
        og_put_le16(atoms->ifd + 6u, 4032u);
    }
    return 1;
}

int fx_z63_opengate_fix_nraw_header(uintptr_t address, uint32_t kind) {
    return fx_z63_opengate_fix_nraw_header_bytes(address, OG_NRAW_BUFFER_SIZE, kind);
}

int fx_z63_opengate_fix_nraw_header_bytes(uintptr_t address, uint32_t bytes, uint32_t kind) {
    if (!address || bytes < OG_NRAW_BUFFER_SIZE || !og_i_policy_ready() ||
        (kind != FX_Z63_OG_KIND_4K && kind != FX_Z63_OG_KIND_6K))
        return 0;
    uint8_t *buf = (uint8_t *)og_i_addr(address);
    uint32_t end = 0u, pos = 0x1cu, seen = 0u;
    if (!og_nraw_check_preamble(buf, bytes, &end))
        return 0;
    OgNrawAtoms atoms = {0, 0, 0};
    while (pos < end) {
        if (end - pos < 8u)
            return 0;
        uint32_t size = og_be32(buf + pos);
        if (size < 8u || size > end - pos)
            return 0;
        if (og_be32(buf + pos + 4u) == OG_FOURCC('N', 'R', 'M', 'T') && size >= 12u) {
            uint32_t tag = og_be32(buf + pos + 8u);
            if (!og_nraw_match_atom(buf + pos + 12u, size - 12u, tag, kind, &seen, &atoms))
                return 0;
        }
        pos += size;
    }
    if (pos != end || seen != 7u)
        return 0;
    return og_nraw_apply_patch(&atoms, kind);
}
