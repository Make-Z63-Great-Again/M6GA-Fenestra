#ifndef FENESTRA_MODULE_H
#define FENESTRA_MODULE_H
#include "fenestra.h"

#define FX_MODULE_HEADER 128u
#define FX_MODULE_HEADER_EXT_MIN 144u
#define FX_MODULE_HEADER_EXT_SCHED 152u
#define FX_MODULE_HEADER_EXT_INIT 160u
#define FX_MODULE_HEADER_EXT_PORT 168u
#define FX_MODULE_HEADER_MAX 256u
#define FX_MODULE_HEADER_FLAG_INIT_ARRAY (UINT32_C(1) << 1)
#define FX_MODULE_HEADER_FLAG_MIN_PORT (UINT32_C(1) << 2)
#define FX_MODULE_HEADER_FLAG_SCHEDULE (UINT32_C(1) << 17)
#define FX_MODULE_HEADER_FLAG_KNOWN_MANDATORY \
    (FX_MODULE_HEADER_FLAG_INIT_ARRAY | FX_MODULE_HEADER_FLAG_MIN_PORT)
#define FX_MODULE_HEADER_FLAG_MANDATORY_MASK UINT32_C(0x0000ffff)
#define FX_MODULE_INIT_ARRAY_MAX 1024u
#define FX_MODULE_PERIOD_DEFAULT 33u
#define FX_MODULE_PERIOD_MIN 8u
#define FX_MODULE_PERIOD_MAX 5000u
#define FX_MODULE_BUDGET_DEFAULT 100u
#define FX_MODULE_BUDGET_MIN 10u
#define FX_MODULE_BUDGET_MAX 2000u
#define FX_MODULE_SEGMENTS 64u
#define FX_MODULE_RELOCATIONS 262144u
#define FX_MODULE_MEMORY_LIMIT (64u * 1024u * 1024u)
/* Native package/image ceilings match the format; allocations use actual
 * preflight sizes, never a maximum-size buffer for every installed file. */
#define FX_NATIVE_MODULE_PACKAGE_LIMIT (64u * 1024u * 1024u)
#define FX_RESIDENT_IMAGE_LIMIT (128u * 1024u * 1024u)
#define FX_RESIDENT_RELOCATIONS 262144u
#define FX_NATIVE_MODULE_IMAGE_LIMIT (64u * 1024u * 1024u)
#define FX_ISA_AARCH64 1u
#define FX_MODULE_STACK_DEFAULT 65536u
#define FX_MODULE_NATIVE_STACK_MIN 32768u
#define FX_MODULE_USER_STACK_MIN 4096u
#define FX_MODULE_STACK_MAX (8u * 1024u * 1024u)
typedef struct {uint32_t native_bytes,user_bytes;} FxModuleStacks;
static inline int fx_module_stacks_valid(FxModuleStacks s) {
    return s.native_bytes>=FX_MODULE_NATIVE_STACK_MIN && s.native_bytes<=FX_MODULE_STACK_MAX &&
        s.user_bytes>=FX_MODULE_USER_STACK_MIN && s.user_bytes<=FX_MODULE_STACK_MAX &&
        !((s.native_bytes|s.user_bytes)&4095u);
}
enum {FX_MODULE_ENTRY_LEGACY=0u,FX_MODULE_ENTRY_SERVICES=1u,FX_MODULE_ENTRY_NATIVE=2u};
/* v2/v3 declare the copied-service entry ABI at byte116. v3 declares RTOS
 * and EL0 stack bytes at120/124; v1/v2 retain the original 64KiB defaults.
 * v4 selects native resident entry ABI2 with both stack fields zero.
 * v1 SDK packages can
 * be recognized by their original service capability bits, never filename.
 * Zero-capability compute-only SDK modules must use the explicit v2 tag. */
static inline uint32_t fx_module_header_entry(const uint8_t *p,uint32_t bytes) {
    if(!p || bytes<FX_MODULE_HEADER)return UINT32_MAX;
    uint32_t version=(uint32_t)p[8]|(uint32_t)p[9]<<8|(uint32_t)p[10]<<16|(uint32_t)p[11]<<24;
    if(version!=1u && version!=2u && version!=3u && version!=4u)return UINT32_MAX;
    if(version<3u)for(uint32_t i=version==2u?120u:116u;i<FX_MODULE_HEADER;++i)if(p[i])return UINT32_MAX;
    if(version==4u) {
        if(p[120] || p[121] || p[122] || p[123] || p[124] || p[125] || p[126] || p[127])return UINT32_MAX;
        return ((uint32_t)p[116]|(uint32_t)p[117]<<8|(uint32_t)p[118]<<16|(uint32_t)p[119]<<24)==FX_MODULE_ENTRY_NATIVE?FX_MODULE_ENTRY_NATIVE:UINT32_MAX;
    }
    if(version>=2u) {
        uint32_t kind=(uint32_t)p[116]|(uint32_t)p[117]<<8|(uint32_t)p[118]<<16|(uint32_t)p[119]<<24;
        return kind==FX_MODULE_ENTRY_SERVICES?kind:UINT32_MAX;
    }
    return ((uint32_t)p[110]|(uint32_t)p[111]<<8)&0x3fu?FX_MODULE_ENTRY_SERVICES:FX_MODULE_ENTRY_LEGACY;
}
enum {
    FX_READ = 1u,
    FX_WRITE = 2u,
    FX_EXECUTE = 4u,
    FX_SEG_NOR_DECL = 8u
};
#define FX_SEG_PERM_MASK 7u
#define FX_SEG_FLAG_MASK 15u

typedef struct {
    uint32_t image_offset, file_offset, file_bytes, memory_bytes, flags, alignment;
} FxSegment;

typedef struct {
    uint32_t abi, isa, bytes, entry_offset, segment_count, relocation_count;
    uint64_t required_capabilities;
    uint64_t optional_capabilities;
    uint32_t header_bytes, header_flags;
    uint32_t period_ms, budget_ms;
    uint32_t init_array_offset, init_array_count;
    uint32_t min_port_version; /* packed major<<24|minor<<16|patch<<8|pre; 0 = unspecified */
    FxSegment segments[FX_MODULE_SEGMENTS];
    uint32_t prepared;
    uint32_t entry_abi;
    FxModuleStacks stacks;
} FxModule;

/* Run validated .init_array constructors in an already-relocated, sealed image. */
FxResult fx_module_run_init_array(const FxModule *module, const uint8_t *image);

/* Well-known 32-byte module identity SHA256("fenestra.portable-sdk/v1") for
 * target-independent EL0 service-ABI modules (no FX_SDK_NATIVE, no FND1 .nor). */
#define FX_MODULE_PORTABLE_IDENTITY_INIT { \
    0x29u,0x19u,0x35u,0x34u,0x06u,0x88u,0xd8u,0x4au, \
    0xd8u,0x05u,0xadu,0xe4u,0x15u,0xedu,0x1eu,0x13u, \
    0xc1u,0x8fu,0x76u,0x01u,0x29u,0xbfu,0x3du,0x2fu, \
    0x22u,0x8au,0x91u,0x18u,0x3du,0x42u,0x81u,0xc7u  \
}
extern const uint8_t fx_module_portable_identity[32];
int fx_module_is_foreign_target(const uint8_t *package, uint32_t package_bytes, const uint8_t firmware[32]);

/* SemVer comparison/format/parse for packed Port version (matches FX_LOADER_VERSION_PACK):
 * bits [31:24]=major, [23:16]=minor, [15:8]=patch, [7:0]=pre
 * (0 = final release, 1..63 = alpha.N, 64..127 = beta.N, 128..191 = rc.N). */
static inline int fx_port_version_compare(uint32_t a, uint32_t b) {
    uint32_t am = a >> 8u, bm = b >> 8u;
    if (am != bm) return am < bm ? -1 : 1;
    uint32_t ap = a & 0xffu, bp = b & 0xffu;
    uint32_t ar = ap == 0u ? 255u : ap;
    uint32_t br = bp == 0u ? 255u : bp;
    return ar < br ? -1 : (ar > br ? 1 : 0);
}

static inline uint32_t fx_port_version_u32_put(char *out, uint32_t cap, uint32_t pos, uint32_t v) {
    char d[10];
    uint32_t n = 0u;
    do { d[n++] = (char)('0' + (v % 10u)); v /= 10u; } while (v && n < 10u);
    while (n && pos + 1u < cap) out[pos++] = d[--n];
    return pos;
}

static inline uint32_t fx_port_version_format(uint32_t v, char *out, uint32_t cap) {
    if (!out || !cap) return 0u;
    uint32_t pos = 0u;
    if (pos + 1u < cap) out[pos++] = 'v';
    pos = fx_port_version_u32_put(out, cap, pos, (v >> 24u) & 0xffu);
    if (pos + 1u < cap) out[pos++] = '.';
    pos = fx_port_version_u32_put(out, cap, pos, (v >> 16u) & 0xffu);
    if (pos + 1u < cap) out[pos++] = '.';
    pos = fx_port_version_u32_put(out, cap, pos, (v >> 8u) & 0xffu);
    uint32_t pre = v & 0xffu;
    if (pre) {
        const char *tag = pre <= 63u ? "-alpha." : (pre <= 127u ? "-beta." : "-rc.");
        uint32_t pnum = pre <= 63u ? pre : (pre <= 127u ? pre - 63u : pre - 127u);
        for (uint32_t i = 0u; tag[i] && pos + 1u < cap; ++i) out[pos++] = tag[i];
        pos = fx_port_version_u32_put(out, cap, pos, pnum);
    }
    out[pos] = '\0';
    return pos;
}

static inline int fx_port_version_parse_num(const char *s, uint32_t *pos, uint32_t max_val, uint32_t *out) {
    uint32_t i = *pos, v = 0u, digits = 0u;
    while (s[i] >= '0' && s[i] <= '9') {
        uint32_t d = (uint32_t)(s[i] - '0');
        if (v > (max_val - d) / 10u) return 0;
        v = v * 10u + d;
        ++digits;
        ++i;
    }
    if (!digits) return 0;
    *pos = i;
    *out = v;
    return 1;
}

static inline int fx_port_version_parse(const char *s, uint32_t *out) {
    if (!s || !out) return 0;
    uint32_t pos = 0u, maj = 0u, min = 0u, pat = 0u, pre = 0u;
    if (s[pos] == 'v' || s[pos] == 'V') ++pos;
    if (!fx_port_version_parse_num(s, &pos, 255u, &maj) || s[pos++] != '.') return 0;
    if (!fx_port_version_parse_num(s, &pos, 255u, &min) || s[pos++] != '.') return 0;
    if (!fx_port_version_parse_num(s, &pos, 255u, &pat)) return 0;
    if (s[pos] == '-') {
        ++pos;
        uint32_t base = 0u, num = 0u;
        if (s[pos]=='a' && s[pos+1]=='l' && s[pos+2]=='p' && s[pos+3]=='h' && s[pos+4]=='a' && s[pos+5]=='.') {
            base = 0u; pos += 6u;
        } else if (s[pos]=='b' && s[pos+1]=='e' && s[pos+2]=='t' && s[pos+3]=='a' && s[pos+4]=='.') {
            base = 63u; pos += 5u;
        } else if (s[pos]=='r' && s[pos+1]=='c' && s[pos+2]=='.') {
            base = 127u; pos += 3u;
        } else {
            return 0;
        }
        if (!fx_port_version_parse_num(s, &pos, 63u, &num) || num == 0u) return 0;
        pre = base + num;
    }
    if (s[pos] != '\0') return 0;
    uint32_t packed = (maj << 24u) | (min << 16u) | (pat << 8u) | pre;
    if (!packed) return 0;
    *out = packed;
    return 1;
}

/* Read-only 128-byte header preflight before allocating or reading a full
 * multi-MB package. Checks magic, version, header_bytes, size, ABI/ISA, target
 * identity, capabilities, and entry ABI without hashing the body. */
FxResult fx_module_preflight_header(const uint8_t header[FX_MODULE_HEADER], uint64_t package_size,
                                    const uint8_t firmware[32], uint64_t verified_capabilities,
                                    uint32_t *entry_abi_out, int *foreign_out);

/* Extended header-only preflight (up to FX_MODULE_HEADER_MAX = 256 bytes):
 * validates header/target/capabilities/stacks/schedule without reading or
 * hashing the full package body, populating metadata in *out (SL-11). */
FxResult fx_module_preflight_metadata(const uint8_t *header, uint32_t header_avail, uint64_t package_size,
                                      const uint8_t firmware[32], uint64_t verified_capabilities,
                                      FxModule *out, int *foreign_out);

/* Read-only package preflight against a page-aligned prospective image.
 * Returns the same descriptor/relocation metadata with prepared=0. Callers
 * must independently bind the full package digest before later execution. */
FxResult fx_module_inspect(const uint8_t *,uint32_t package_bytes,const uint8_t firmware[32],
                           uint64_t verified_capabilities,uint32_t image_capacity,FxModule *out);

/* Single-pass package preflight that also computes the full-package SHA-256
 * when whole_digest_out is non-NULL (skipping the second hash pass when NULL). */
FxResult fx_module_inspect_digest(const uint8_t *, uint32_t package_bytes, const uint8_t firmware[32],
                                  uint64_t verified_capabilities, uint32_t image_capacity,
                                  FxModule *out, uint8_t *whole_digest_out);

/* Copy and relocate an already-inspected package buffer into private aligned
 * image memory without repeating SHA-256 verification. Caller must hold a
 * private immutable copy of package verified by fx_module_inspect_digest(). */
FxResult fx_module_load_inspected(const uint8_t *package, uint32_t package_bytes,
                                  const FxModule *inspected, uint8_t *image,
                                  uint32_t capacity, FxModule *out);

/* Unpinned EL0 input. Validate structure, permissions and relocations in the
 * same immutable view used for loading. Never accept native entries here. */
FxResult fx_module_prepare_service_view(const uint8_t *package, uint32_t bytes,
    const uint8_t firmware[32], uint64_t caps, uint8_t *image, uint32_t capacity, FxModule *out);

/* Validates/copies/relocates into private memory. Does not create executable
 * mappings or invoke the entry. Caller must supply the independently verified
 * package digest, target identity and verified capability set. */
FxResult fx_module_prepare(const uint8_t *package, uint32_t package_bytes,
                          const uint8_t expected_package_sha256[32],
                          const uint8_t expected_firmware_sha256[32],
                          uint64_t verified_capabilities, uint8_t *image,
                          uint32_t capacity, FxModule *out);
#endif
