#include "opengate.h"
#include "item51.h"
#include "port.h"
#include "fenestra_memory.h"

extern uint32_t fx_z63_menu_file_type(void);
extern int fx_z63_menu_frame_row_allowed(void *, uint32_t);
extern uint32_t fx_z63_menu_frame_map_id(void *, uint32_t);

extern uint64_t fx_z63_og_stock_row_state(uint64_t, uint64_t, uint64_t, uint64_t,
                                          uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_og_stock_cursor(uint64_t, uint64_t, uint64_t, uint64_t,
                                       uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_og_stock_mark(uint64_t, uint64_t, uint64_t, uint64_t,
                                     uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_og_stock_lookup(uint64_t, uint64_t, uint64_t, uint64_t,
                                       uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_og_stock_plan(uint64_t, uint64_t, uint64_t, uint64_t,
                                     uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_og_stock_nraw_header(uint64_t, uint64_t, uint64_t, uint64_t,
                                            uint64_t, uint64_t, uint64_t, uint64_t);

#define OG_REC6 ((uintptr_t)UINT64_C(0xA0298ECA0))
#define OG_REC4 ((uintptr_t)UINT64_C(0xA0298EEBC))
#define OG_BLOCK_STOCK ((uintptr_t)UINT64_C(0xA02BC8090))
#define OG_BLOCK_OPEN ((uintptr_t)UINT64_C(0xA02BC8070))
#define OG_RECORD_BLOCK_OFF 0x202u
#define OG_NRAW_BUFFER_SIZE 0x400u

static uint16_t og_ld16(uintptr_t address) {
    return *(const volatile uint16_t *)address;
}

static uint32_t og_ld32(uintptr_t address) {
    return *(const volatile uint32_t *)address;
}

static void og_st16(uintptr_t address, uint16_t value) {
    *(volatile uint16_t *)address = value;
}

static uint32_t og_plan_path(uintptr_t spec) {
    if (!spec) return 0u;
    uint32_t type = og_ld32(spec);
    if (og_ld32(spec + 4u) != 4u) return 0u;
    if (type == 5u || type == 6u || type == 9u || type == 10u || type == 12u)
        return FX_Z63_NRAW_OPENGATE_6K;
    if (type == 11u || type == 13u)
        return FX_Z63_NRAW_OPENGATE_4K;
    return 0u;
}

static int og_block_known(uintptr_t dst, uintptr_t stock, uintptr_t open) {
    for (uint32_t off = 0u; off < 16u; off += 2u) {
        uint16_t value = og_ld16(dst + off);
        if (value != og_ld16(stock + off) && value != og_ld16(open + off))
            return 0;
    }
    return 1;
}

static int og_fix_rows6(uintptr_t record) {
    if (og_ld16(record + 6u) != 6064u) return 0;
    for (uint32_t off = 0u, i = 0u; i < 3u; ++i) {
        off = i == 0u ? 2u : i == 1u ? 0x19eu : 0x1f4u;
        uint16_t value = og_ld16(record + off);
        if (value != 3432u && value != 4040u) return 0;
    }
    for (uint32_t i = 0u; i < 3u; ++i) {
        uint32_t off = i == 0u ? 2u : i == 1u ? 0x19eu : 0x1f4u;
        og_st16(record + off, 4040u);
    }
    return 1;
}

static int og_fix_rows4(uintptr_t record) {
    static const uint16_t stock[3] = {3432u, 3432u, 2288u};
    static const uint16_t open[3] = {4038u, 4038u, 2692u};
    static const uint32_t offset[3] = {2u, 0x19eu, 0x1f4u};
    for (uint32_t i = 0u; i < 3u; ++i) {
        uint16_t value = og_ld16(record + offset[i]);
        if (value != stock[i] && value != open[i]) return 0;
    }
    for (uint32_t i = 0u; i < 3u; ++i)
        og_st16(record + offset[i], open[i]);
    return 1;
}

int fx_z63_opengate_fix_plan_record(uintptr_t record, uintptr_t stock_block,
                                    uintptr_t open_block, uint32_t kind) {
    if (!record || !stock_block || !open_block ||
        (kind != FX_Z63_NRAW_OPENGATE_4K && kind != FX_Z63_NRAW_OPENGATE_6K))
        return 0;
    if (!og_block_known(record + OG_RECORD_BLOCK_OFF, stock_block, open_block))
        return 0;
    if (!(kind == FX_Z63_NRAW_OPENGATE_6K ? og_fix_rows6(record) : og_fix_rows4(record)))
        return 0;
    for (uint32_t off = 0u; off < 16u; off += 2u)
        og_st16(record + OG_RECORD_BLOCK_OFF + off,
                og_ld16(open_block + off));
    return 1;
}

static uint32_t og_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint16_t og_le16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static void og_put_le16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static uint32_t og_fourcc(const uint8_t *p) {
    return og_be32(p);
}

#define OG_FOURCC(a, b, c, d) \
    (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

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
        if (bytes - pos < 8u) return 0;
        uint16_t tag = og_le16(value + pos);
        uint16_t type = og_le16(value + pos + 2u);
        uint32_t count = og_be32(value + pos + 4u);
        uint32_t unit = og_ifd_type_size(type);
        if (!unit || !count || count > OG_NRAW_BUFFER_SIZE ||
            unit > (bytes - pos - 8u) / count)
            return 0;
        uint32_t span = 8u + unit * count;
        if (tag == 0x45u) {
            if (found || type != 3u || count != 4u) return 0;
            found = value + pos + 8u;
        }
        pos += span;
    }
    if (!found || pos != bytes) return 0;
    uint16_t area = og_le16(found);
    uint16_t ratio = og_le16(found + 2u);
    uint16_t width = og_le16(found + 4u);
    uint16_t rows = og_le16(found + 6u);
    if (ratio != 4u) return 0;
    if (kind == FX_Z63_NRAW_OPENGATE_6K) {
        if (area != 6u || width != 6048u || rows != 3402u) return 0;
    } else {
        if (area != 4u || width != 4032u || rows != 2268u) return 0;
    }
    *out = found;
    return 1;
}

int fx_z63_opengate_fix_nraw_header(uintptr_t address, uint32_t kind) {
    if (!address || (kind != FX_Z63_NRAW_OPENGATE_4K &&
                     kind != FX_Z63_NRAW_OPENGATE_6K))
        return 0;
    uint8_t *buf = (uint8_t *)address;
    if (og_be32(buf) != OG_NRAW_BUFFER_SIZE ||
        og_fourcc(buf + 4u) != OG_FOURCC('N', 'R', 'A', 'W') ||
        og_be32(buf + 8u) != 12u ||
        og_fourcc(buf + 12u) != OG_FOURCC('N', 'R', 'F', 'M'))
        return 0;
    uint32_t fh = og_be32(buf + 0x14u);
    if (og_fourcc(buf + 0x18u) != OG_FOURCC('N', 'R', 'F', 'H') ||
        fh < 8u || fh > OG_NRAW_BUFFER_SIZE - 0x14u)
        return 0;
    uint32_t end = 0x14u + fh, pos = 0x1cu, seen = 0u;
    uint8_t *rows = 0, *ratio = 0, *ifd = 0;
    while (pos < end) {
        if (end - pos < 8u) return 0;
        uint32_t size = og_be32(buf + pos);
        if (size < 8u || size > end - pos) return 0;
        if (og_fourcc(buf + pos + 4u) == OG_FOURCC('N', 'R', 'M', 'T') &&
            size >= 12u) {
            uint32_t tag = og_be32(buf + pos + 8u);
            uint32_t value_len = size - 12u;
            uint8_t *value = buf + pos + 12u;
            if (tag == 0x01100101u) {
                uint16_t h;
                if ((seen & 1u) || value_len != 5u) return 0;
                h = (uint16_t)(((uint16_t)value[3] << 8) | value[4]);
                if (value[0] || value[1] || value[2] ||
                    h != (kind == 6u ? 3410u : 2276u))
                    return 0;
                rows = value;
                seen |= 1u;
            } else if (tag == 0x0190000bu) {
                uint8_t a = kind == 6u ? 6u : 4u;
                if ((seen & 2u) || value_len != 5u || value[0] != 0u ||
                    value[1] != a || value[2] != a || value[3] != 4u ||
                    value[4] != 4u)
                    return 0;
                ratio = value;
                seen |= 2u;
            } else if (tag == 0x02000001u) {
                if ((seen & 4u) || !og_nraw_ifd(value, value_len, kind, &ifd))
                    return 0;
                seen |= 4u;
            }
        }
        pos += size;
    }
    if (pos != end || seen != 7u) return 0;
    uint16_t open_rows = kind == 6u ? 4040u : 2692u;
    rows[3] = (uint8_t)(open_rows >> 8);
    rows[4] = (uint8_t)open_rows;
    if (kind == FX_Z63_NRAW_OPENGATE_4K) {
        if (ratio[1] != 4u) return 0;
        ratio[1] = 6u;
        ratio[2] = 6u;
        og_put_le16(ifd, 6u);
        og_put_le16(ifd + 6u, 2688u);
    } else {
        og_put_le16(ifd + 6u, 4032u);
    }
    return 1;
}

static int og_active(uint32_t *kind) {
    /*
     * shortcut: no C2.01 LV consumer trace proves these fixed record/header
     * writes safe; keep access to them disabled until that trace exists.
     */
    if (kind) *kind = 0u;
    return 0;
}

uint64_t fx_z63_frame_row_state(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    if ((uint32_t)a2 == 1u && fx_z63_menu_frame_row_allowed((void *)(uintptr_t)a0,
                                                            (uint32_t)a1))
        a2 = 0u;
    return fx_z63_og_stock_row_state(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_frame_cursor(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                             uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    a1 = fx_z63_menu_frame_map_id((void *)(uintptr_t)a0, (uint32_t)a1);
    return fx_z63_og_stock_cursor(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_frame_mark(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                           uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    a1 = fx_z63_menu_frame_map_id((void *)(uintptr_t)a0, (uint32_t)a1);
    return fx_z63_og_stock_mark(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_frame_select(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                             uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    FxZ63PortState *port = fx_z63_port_state();
    if (port)
        (void)fx_z63_item51_choose_opengate_row(port, fx_z63_menu_file_type(),
                                                (uint32_t)a3);
    return fx_z63_og_stock_lookup(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_opengate_plan(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uint32_t kind = 0u;
    int active = og_active(&kind) && og_plan_path((uintptr_t)a2) == kind;
    uint64_t result = fx_z63_og_stock_plan(a0, a1, a2, a3, a4, a5, a6, a7);
    if (active) {
        uintptr_t record = kind == 6u ? OG_REC6 : OG_REC4;
        if (result == (uint64_t)record)
            (void)fx_z63_opengate_fix_plan_record(record, OG_BLOCK_STOCK,
                                                  OG_BLOCK_OPEN, kind);
    }
    return result;
}

#if defined(__aarch64__)
#define OG_A3_RANGE(a) ((a) >= UINT64_C(0xa00000000) && (a) < UINT64_C(0xa40000000))
#else
#define OG_A3_RANGE(a) ((a) != 0u)
#endif

uint64_t fx_z63_opengate_nraw_header(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                     uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uint32_t kind = 0u;
    (void)og_active(&kind);
    uint64_t result = fx_z63_og_stock_nraw_header(a0, a1, a2, a3, a4, a5, a6, a7);
    if (kind && (uint32_t)a0 == 4u && OG_A3_RANGE(a3)) {
        uintptr_t out = (uintptr_t)a3;
        uintptr_t buffer = *(const volatile uint64_t *)(out + 0x18u);
        uint32_t bytes = *(const volatile uint32_t *)(out + 0x20u);
        if (buffer && bytes == OG_NRAW_BUFFER_SIZE)
            (void)fx_z63_opengate_fix_nraw_header(buffer, kind);
    }
    return result;
}
