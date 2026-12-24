#include "prores_grades_rate.h"

uint64_t rwpr_scale_rate(uint64_t stock, uint32_t weight, uint32_t hq_weight) {
    if (!weight || weight >= hq_weight) return stock;
    /* Split first: whole * weight <= stock, and rest * weight < 2^64 because
     * both are below 2^32. Rounding to nearest is the smallest possible error,
     * at most half a bit per second. */
    uint64_t whole = stock / hq_weight, rest = stock % hq_weight;
    uint64_t scaled = whole * weight + (rest * weight + hq_weight / 2u) / hq_weight;
    return scaled ? scaled : stock;
}

uint64_t rwpr_rate_for_grade(const RwprPolicyRecord *policy, uint64_t stock, uint32_t grade) {
    if (grade == RWPR_HQ || !rwpr_policy_valid(policy) || !rwpr_policy_offers(policy, grade)) return stock;
    return rwpr_scale_rate(stock, policy->row[grade].rate_weight, policy->row[RWPR_HQ].rate_weight);
}
