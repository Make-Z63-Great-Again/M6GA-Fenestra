#ifndef FX_Z63_GYRO_RATIO_H
#define FX_Z63_GYRO_RATIO_H
#include <stdint.h>

/* Unshifted GVR flags[10:8]. Zero means unavailable. The pairs below
 * are scale factors of the EVR branch, not measured motion or position. */
enum {
    GYRO_RATIO_NONE = 0,
    GYRO_RATIO_UNIT = 1,
    GYRO_RATIO_1_3 = 2,   /* (1, 1/3) */
    GYRO_RATIO_3_3 = 3,   /* (1/3, 1/3) */
    GYRO_RATIO_3_6 = 4,   /* (1/3, 1/6) */
    GYRO_RATIO_3_24 = 5,  /* (1/3, 1/24) */
    GYRO_RATIO_2_OVER_3 = 6 /* (2/3, 2/3) */
};

static inline uint32_t gyro_ratio_word(const volatile uint8_t *p)
{
    typedef uint32_t Word __attribute__((may_alias));
    return *(const volatile Word *)(const volatile void *)p;
}

/* C2.01 EVR object, 4-byte aligned. Fold selectors with identical ratios.
 * This is the EVR-only path through the pair combiner, never the other input. */
static inline uint32_t gyro_ratio_code(const volatile uint8_t *obj)
{
    if (!obj) return GYRO_RATIO_NONE;
    if (gyro_ratio_word(obj + 4u) || obj[0x14u]) return GYRO_RATIO_UNIT;
    uint32_t kind = gyro_ratio_word(obj);
    if (kind == 2u) return GYRO_RATIO_UNIT;
    if (kind == 4u || kind == 5u) return GYRO_RATIO_3_24;
    if (kind == 1u) {
        if (gyro_ratio_word(obj + 0x390u) != 4u) return GYRO_RATIO_UNIT;
        uint32_t fmt = gyro_ratio_word(obj + 0x394u);
        uint32_t group = gyro_ratio_word(obj + 0x3a4u);
        if (group == 5u || group == 6u) {
            if (fmt == 2u || fmt == 4u || fmt == 5u) return GYRO_RATIO_2_OVER_3;
            return fmt == 6u ? GYRO_RATIO_UNIT : GYRO_RATIO_1_3;
        }
        uint32_t alt = gyro_ratio_word(obj + 0x380u);
        if (fmt == 1u && alt) return GYRO_RATIO_UNIT;
        if (fmt == 2u || fmt == 7u)
            return obj[12] ? GYRO_RATIO_1_3 : GYRO_RATIO_UNIT;
        return GYRO_RATIO_1_3;
    }
    if (kind == 0u || kind == 3u) {
        uint32_t state = gyro_ratio_word(obj + 8u);
        if (state == 8u) return GYRO_RATIO_3_6;
        if (kind == 3u && (state == 1u || state == 2u)) {
            uint32_t variant = gyro_ratio_word(obj + 0x4cu);
            if (variant == 3u || variant == 5u || (variant == 4u && state == 2u) ||
                (variant == 6u && gyro_ratio_word(obj + 0x390u) < 2u))
                return GYRO_RATIO_UNIT;
        }
    }
    return GYRO_RATIO_3_3;
}
#endif
