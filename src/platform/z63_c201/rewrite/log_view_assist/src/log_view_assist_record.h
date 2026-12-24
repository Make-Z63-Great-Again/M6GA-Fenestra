/* The display records of View Assist, in the layout the camera reads (spec section 4). */
#ifndef LOG_VIEW_ASSIST_RECORD_H
#define LOG_VIEW_ASSIST_RECORD_H
#include "../../common/rw_base.h"

enum { RWVA_REAR = 0u, RWVA_VIEWFINDER = 1u, RWVA_SCREENS = 2u };
enum { RWVA_LOG_NONE = 0u, RWVA_LOG_SLOG3 = 1u, RWVA_LOG_LOG3G10 = 2u, RWVA_LOGS = 2u };
/* Same numbers as FX_Z63_VIEW_ASSIST_TABLE_* of the public SDK. */
enum { RWVA_MATRIX = 0u, RWVA_CURVE_A = 1u, RWVA_CURVE_B = 2u, RWVA_KINDS = 3u };

typedef struct {
    uint8_t lead[2];         /* both 1 */
    int16_t m[9];            /* rows R G B, unit 1/1024 */
    uint32_t tail;           /* 1 */
} RwvaMatrix;
typedef struct {
    uint16_t value[33];      /* 0..8192 */
    uint16_t node[31];       /* the first node (0) and the last (full range) are not stored */
} RwvaCurve;
/* One complete set. Also the 280-byte record of camera.video.color. A choice is always a whole set. */
typedef struct {
    _Alignas(8) RwvaMatrix matrix;
    RwvaCurve curve_a, curve_b;
} RwvaSet;
_Static_assert(sizeof(RwvaMatrix) == 0x18u && offsetof(RwvaMatrix, m) == 2u && offsetof(RwvaMatrix, tail) == 0x14u, "matrix record");
_Static_assert(sizeof(RwvaCurve) == 0x80u && offsetof(RwvaCurve, node) == 0x42u, "curve record");
_Static_assert(sizeof(RwvaSet) == 280u && offsetof(RwvaSet, curve_a) == 0x18u && offsetof(RwvaSet, curve_b) == 0x98u, "display record");

/* One array, so the two screens can never share an address even when their values are equal. */
extern const RwvaSet rwva_tables[RWVA_SCREENS][RWVA_LOGS];
extern const uint32_t rwva_tables_method;     /* 1: replaces curve A, 2: curve A equals the sRGB formula */
#endif
