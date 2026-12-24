/* Rate side: pure functions, no state, no firmware access. */
#ifndef RWPR_RATE_H
#define RWPR_RATE_H
#include "../record.h"

/* stock * weight / hq_weight, rounded to nearest. Returns `stock` when the ratio
 * is missing or not below 1, and when the result would be 0. */
uint64_t rwpr_scale_rate(uint64_t stock, uint32_t weight, uint32_t hq_weight);

/* Bit rate to use for `grade` instead of the stock HQ rate. Returns `stock` for
 * HQ, an invalid policy, or a grade it does not offer. */
uint64_t rwpr_rate_for_grade(const RwprPolicyRecord *policy, uint64_t stock, uint32_t grade);
#endif
