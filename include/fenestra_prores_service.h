#ifndef FENESTRA_PRO_RES_SERVICE_H
#define FENESTRA_PRO_RES_SERVICE_H

#include <stdint.h>

/* z63.prores v2. The WLM owns grade policy, writer strings/FourCC/NCTG,
 * bitrate scaling and restore decisions; Port keeps the native primitives. */
#define FX_Z63_PRO_RES_BINDING "z63.prores"
#define FX_Z63_PRO_RES_VERSION 2u
#define FX_Z63_PRO_RES_GRADE_COUNT 4u
#define FX_Z63_PRO_RES_TEMPLATE_MAX 86u
#define FX_Z63_PRO_RES_NAME_MAX 24u
#define FX_Z63_PRO_RES_FOURCC_MAX 4u
#define FX_Z63_PRO_RES_RATE_ROWS_MAX 12u

enum {
    FX_Z63_PRO_RES_STATUS = 0u,
    FX_Z63_PRO_RES_POLICY = 1u,
    FX_Z63_PRO_RES_APPLY = 2u,
    FX_Z63_PRO_RES_RESTORE = 3u,
};
enum {
    FX_Z63_PRO_RES_GRADE_HQ = 0u,
    FX_Z63_PRO_RES_GRADE_422 = 1u,
    FX_Z63_PRO_RES_GRADE_LT = 2u,
    FX_Z63_PRO_RES_GRADE_PROXY = 3u,
};
enum {
    FX_Z63_PRO_RES_APPLY_CAPTURE = 1u << 0,
    FX_Z63_PRO_RES_APPLY_SET_TYPE = 1u << 1,
    FX_Z63_PRO_RES_APPLY_RESET_TONE = 1u << 2,
    FX_Z63_PRO_RES_APPLY_WRITER_INSTALL = 1u << 3,
    FX_Z63_PRO_RES_APPLY_WRITER_RESTORE = 1u << 4,
};
enum {
    FX_Z63_PRO_RES_RESTORE_TYPE = 1u << 0,
    FX_Z63_PRO_RES_RESTORE_TONE = 1u << 1,
    FX_Z63_PRO_RES_RESTORE_WRITER_RESTORE = 1u << 2,
    FX_Z63_PRO_RES_RESTORE_CLEAR_CAPTURE = 1u << 3,
    FX_Z63_PRO_RES_RESTORE_RESET_GRADE = 1u << 4,
};
enum {
    FX_Z63_PRO_RES_SLOT_STOCK = 0u,
    FX_Z63_PRO_RES_SLOT_OWN = 1u,
    FX_Z63_PRO_RES_SLOT_FOREIGN = 2u,
};

typedef struct {
    uint32_t expected_revision;
    uint32_t file_type_prores, file_type_max, tone_max, grade_count;
    uint32_t template_len, name_len_off, name_off, name_capacity;
    uint32_t fourcc_tail[FX_Z63_PRO_RES_GRADE_COUNT];
    uint32_t type_value[FX_Z63_PRO_RES_GRADE_COUNT];
    uint32_t name_len[FX_Z63_PRO_RES_GRADE_COUNT];
    uint8_t names[FX_Z63_PRO_RES_GRADE_COUNT][FX_Z63_PRO_RES_NAME_MAX];
    uint32_t fourcc_count;
    uint32_t fourcc_from[FX_Z63_PRO_RES_FOURCC_MAX];
    uint32_t fourcc_to[FX_Z63_PRO_RES_FOURCC_MAX];
    uint32_t rate_rows, rate_den;
    uint32_t rate_num[FX_Z63_PRO_RES_GRADE_COUNT];
    uint32_t rate_round, rate_unit;
    uint32_t nctg_grade, nctg_file_type, nctg_from_class, nctg_to_class;
    uint32_t type_min_grade, type_max_grade, type_stock_value;
    uint32_t reserved[3];
} FxZ63ProResPolicySet;

typedef struct {
    uint32_t expected_revision, grade, flags, saved_type, saved_tone;
} FxZ63ProResApply;

typedef struct {
    uint32_t expected_revision, flags, saved_type, saved_tone;
} FxZ63ProResRestore;

typedef struct {
    uint32_t revision, file_type, tone, grade, movie;
    uint32_t writer_slot, writer_ready, writer_active;
    uint32_t captured, pending, saved_type, saved_tone;
    uint32_t owner, generation, bound, active;
    uint32_t restore_state, last_result, reserved0, reserved1;
} FxZ63ProResStatus;

_Static_assert(sizeof(FxZ63ProResPolicySet) == 288u, "Z63 ProRes policy ABI");
_Static_assert(sizeof(FxZ63ProResApply) == 20u, "Z63 ProRes apply ABI");
_Static_assert(sizeof(FxZ63ProResRestore) == 16u, "Z63 ProRes restore ABI");
_Static_assert(sizeof(FxZ63ProResStatus) == 80u, "Z63 ProRes status ABI");

#endif
