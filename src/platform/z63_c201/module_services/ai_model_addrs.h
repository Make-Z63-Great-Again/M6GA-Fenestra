/* Verified Nikon Z6III C2.01 addresses for camera.ai.model v1 (EXPEED 7 IPU).
 * All raw firmware hex addresses live strictly in this camera-private header
 * so R-ARCH-11 sees zero raw firmware addresses inside ai_model.c.
 * Sources:
 *   - origin/dev-all-features-20261224 include/z63_fw_addrs.h
 *   - origin/dev-all-features-20261224 host/z63_c6_preimages.py
 *   - targets/z63-c201.json (camera.card.seek64) */
#ifndef FENESTRA_Z63_AI_MODEL_ADDRS_H
#define FENESTRA_Z63_AI_MODEL_ADDRS_H

#ifdef __ASSEMBLER__
#define AI_U64(x) x
#define AI_U32(x) x
#else
#include <stdint.h>
#define AI_U64(x) UINT64_C(x)
#define AI_U32(x) UINT32_C(x)
#endif

/* EXPEED 7 IPU Subject-Detection Model Pool (PCNNP) globals & OS mutexes */
#define Z63_AI_IPU_POOL_BASE_PTR  AI_U64(0x0A02FC43F0)
#define Z63_AI_IPU_DESC_PTR       AI_U64(0x0A02FC4470)
#define Z63_AI_IPU_LOAD_COUNT     AI_U64(0x0A02FC4478)
#define Z63_AI_IPU_MTX_SVC        AI_U64(0x0A02FC16C0)

#define Z63_AI_OS_MTX_UNLOCK      AI_U64(0x40D32F60)
#define Z63_AI_OS_MTX_LOCK        AI_U64(0x40D32F74)
#define Z63_AI_OS_MTX_TRYLOCK     AI_U64(0x40D32F98)

/* C2.01 dcache_clean_inv(x0=addr, w1=len) */
#define Z63_AI_DCACHE_CLEAN       AI_U64(0x40D322DC)

/* C2.01 camera.card.seek64(int32_t fd, int64_t off, uint32_t whence, uint64_t *pos) */
#define Z63_AI_CARD_SEEK64        AI_U64(0x402E65D8)

/* Stock 0x40c9a708 lays out the 10 model spans through pool+0x134c000. */
#define Z63_AI_IPU_POOL_MAX_BYTES AI_U32(0x0134C000)
#define Z63_AI_IPU_POOL_LO        AI_U64(0x0A00000000)
#define Z63_AI_IPU_POOL_HI        AI_U64(0x0A20000000)
#define Z63_AI_SLOT_MAX_BYTES     AI_U32(0x00180000)

/* Verified C2.01 Stock ROM PCNNP models (XIP read-only DRAM backup) */
#define Z63_AI_PCNNP_700          AI_U64(0x42230000) /* People   */
#define Z63_AI_PCNNP_740          AI_U64(0x42420000) /* Animal   */
#define Z63_AI_PCNNP_744          AI_U64(0x42540000) /* Bird     */
#define Z63_AI_PCNNP_750          AI_U64(0x426C0000) /* Vehicle  */
#define Z63_AI_PCNNP_754          AI_U64(0x427E0000) /* Airplane */

#endif /* FENESTRA_Z63_AI_MODEL_ADDRS_H */
