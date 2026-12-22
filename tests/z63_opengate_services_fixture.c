/* z63.opengate behind the dispatcher: the real item51/opengate/service
 * stack, so the master switch, the feature switch, the recording guard and
 * the rate policy are exercised as the camera runs them. */
#include <assert.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

#include "fenestra_z63_sdk.h"
#include "item51.h"
#include "port.h"
#include "sdk_services/z63_opengate.h"

static FxZ63PortState port_state;
uint32_t fx_test_z63_movie_state;
static int opengate_enabled;

FxZ63PortState *fx_z63_port_state(void) { return &port_state; }
FxZ63RecordSession *fx_z63_record_session_state(void) { return 0; }
/* opengate.c needs the stock memory span, which only its own fixture maps;
 * the service reads just the ProRes geometry table and the plan latch, so
 * those three stand in here with the table opengate.c carries. */
int fx_z63_opengate_prores_geometry(uint32_t file_type, uint32_t kind,
                                    uint32_t *stock_width, uint32_t *stock_height,
                                    uint32_t *open_height) {
    if (file_type == FX_Z63_OG_FILE_PRORES_422 && kind == FX_Z63_OG_KIND_6K) {
        *stock_width = 5376u; *stock_height = 3024u; *open_height = 3584u;
        return 1;
    }
    if (file_type == FX_Z63_OG_FILE_PRORES_422 && kind == FX_Z63_OG_KIND_4K) {
        *stock_width = 3840u; *stock_height = 2160u; *open_height = 2560u;
        return 1;
    }
    if (file_type == FX_Z63_OG_FILE_PRORES_RAW && kind == FX_Z63_OG_KIND_6K) {
        *stock_width = 6060u; *stock_height = 3410u; *open_height = 4040u;
        return 1;
    }
    if (file_type == FX_Z63_OG_FILE_PRORES_RAW && kind == FX_Z63_OG_KIND_4K) {
        *stock_width = 4040u; *stock_height = 2276u; *open_height = 2692u;
        return 1;
    }
    return 0;
}
static uint32_t latched_kind, latched_file_type;
uint32_t fx_z63_opengate_plan_kind(void) { return latched_kind; }
uint32_t fx_z63_opengate_latched_file_type(void) { return latched_file_type; }
int fx_z63_opengate_policy_rate_allowed(uint32_t file_type, uint32_t kind, uint32_t rate) {
    if (rate >= 32u) return 0;
    uint32_t bit = 1u << rate;
    uint32_t std = (1u << FX_Z63_OG_RATE_30) | (1u << FX_Z63_OG_RATE_25) |
                   (1u << FX_Z63_OG_RATE_24);
    uint32_t praw6 = (1u << FX_Z63_OG_RATE_25) | (1u << FX_Z63_OG_RATE_24);
    if (file_type == FX_Z63_OG_FILE_PRORES_RAW && kind == FX_Z63_OG_KIND_6K)
        return (praw6 & bit) != 0u;
    if (file_type == FX_Z63_OG_FILE_NRAW ||
        file_type == FX_Z63_OG_FILE_PRORES_422 ||
        file_type == FX_Z63_OG_FILE_PRORES_RAW)
        return (std & bit) != 0u &&
               (kind == FX_Z63_OG_KIND_6K || kind == FX_Z63_OG_KIND_4K);
    if (file_type == FX_Z63_OG_FILE_H265_8BIT ||
        file_type == FX_Z63_OG_FILE_H265_10BIT)
        return (std & bit) != 0u && kind == FX_Z63_OG_KIND_H265;
    return 0;
}

static int gate_feature(const z63_fenestra_adapter_t *adapter, const char *feature) {
    (void)adapter;
    return strcmp(feature, "nraw_opengate") != 0 || opengate_enabled;
}

static void reset(void) {
    memset(&port_state, 0, sizeof(port_state));
    fx_z63_item51_init(&port_state.item51);
    atomic_store_explicit(&port_state.fenestra_gate_enforced, 1u, memory_order_release);
    port_state.fenestra_allowed_fn = gate_feature;
    opengate_enabled = 0;
    fx_test_z63_movie_state = 0u;
    latched_kind = 0u;
    latched_file_type = 0u;
}

static void test_default_off_and_master_switch(void) {
    reset();
    /* Feature switch off (the catalog default): nothing is allowed. */
    assert(!z63_svc_opengate_file_allowed(&port_state, FX_Z63_OG_FILE_NRAW, 0u, 0u));
    assert(z63_svc_opengate_select(&port_state, FX_Z63_OG_FILE_NRAW, FX_Z63_OG_KIND_6K,
                                   FX_Z63_OG_RATE_25) == FX_CAPABILITY);
    assert(z63_svc_opengate_record_height(&port_state, FX_Z63_OG_FILE_PRORES_422,
                                          FX_Z63_OG_KIND_6K) == 0u);
    assert(z63_svc_opengate_prores_row_bps(&port_state, FX_Z63_OG_FILE_PRORES_422,
                                           FX_Z63_OG_KIND_6K, UINT64_C(1000)) == UINT64_C(1000));
    opengate_enabled = 1;
    /* Switch on but the item51 master switch off: still fail-closed. */
    assert(!z63_svc_opengate_file_allowed(&port_state, FX_Z63_OG_FILE_NRAW, 0u, 0u));
    assert(z63_svc_opengate_select(&port_state, FX_Z63_OG_FILE_NRAW, FX_Z63_OG_KIND_6K,
                                   FX_Z63_OG_RATE_25) == FX_CAPABILITY);
    atomic_store_explicit(&port_state.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    assert(z63_svc_opengate_file_allowed(&port_state, FX_Z63_OG_FILE_NRAW, 0u, 0u));
    assert(z63_svc_opengate_select(&port_state, FX_Z63_OG_FILE_NRAW, FX_Z63_OG_KIND_6K,
                                   FX_Z63_OG_RATE_25) == FX_OK);
    uint32_t kind = 99u, rate = 99u;
    assert(fx_z63_item51_opengate(&port_state, FX_Z63_OG_FILE_NRAW, &kind, &rate));
    assert(kind == FX_Z63_OG_KIND_6K && rate == FX_Z63_OG_RATE_25);
    /* Recording: SELECT and CLEAR refuse, read-only ops still answer. */
    fx_test_z63_movie_state = 2u;
    assert(z63_svc_opengate_select(&port_state, FX_Z63_OG_FILE_NRAW, FX_Z63_OG_KIND_4K,
                                   FX_Z63_OG_RATE_24) == FX_BUSY);
    assert(z63_svc_opengate_clear(&port_state) == FX_BUSY);
    FxZ63OpenGateStatus status;
    assert(z63_svc_opengate_status(&port_state, FX_Z63_OG_FILE_NRAW, &status) == FX_OK);
    assert(status.allowed == 1u && status.kind == FX_Z63_OG_KIND_6K &&
           status.rate == FX_Z63_OG_RATE_25 && status.reserved == 0u);
    fx_test_z63_movie_state = 0u;
    assert(z63_svc_opengate_clear(&port_state) == FX_OK);
    assert(!fx_z63_item51_opengate(&port_state, FX_Z63_OG_FILE_NRAW, &kind, &rate));
    /* A plan chosen for one file type does not answer for another. */
    assert(z63_svc_opengate_select(&port_state, FX_Z63_OG_FILE_PRORES_RAW, FX_Z63_OG_KIND_4K,
                                   FX_Z63_OG_RATE_30) == FX_OK);
    assert(!fx_z63_item51_opengate(&port_state, FX_Z63_OG_FILE_NRAW, &kind, &rate));
}

static void test_rate_policy(void) {
    reset();
    opengate_enabled = 1;
    atomic_store_explicit(&port_state.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    /* ProRes RAW 6K 30p stays closed; 25p and 24p stay open. */
    assert(!z63_svc_opengate_file_allowed(&port_state, FX_Z63_OG_FILE_PRORES_RAW,
                                          FX_Z63_OG_KIND_6K, FX_Z63_OG_RATE_30));
    assert(z63_svc_opengate_file_allowed(&port_state, FX_Z63_OG_FILE_PRORES_RAW,
                                         FX_Z63_OG_KIND_6K, FX_Z63_OG_RATE_25));
    assert(z63_svc_opengate_file_allowed(&port_state, FX_Z63_OG_FILE_PRORES_RAW,
                                         FX_Z63_OG_KIND_6K, FX_Z63_OG_RATE_24));
    /* 50p/60p are not admitted for any Open Gate type. */
    static const uint32_t types[] = {
        FX_Z63_OG_FILE_NRAW, FX_Z63_OG_FILE_PRORES_422, FX_Z63_OG_FILE_PRORES_RAW,
        FX_Z63_OG_FILE_H265_8BIT, FX_Z63_OG_FILE_H265_10BIT};
    for (size_t i = 0u; i < sizeof(types) / sizeof(types[0]); ++i) {
        const uint32_t kind = types[i] == FX_Z63_OG_FILE_H265_8BIT ||
                                      types[i] == FX_Z63_OG_FILE_H265_10BIT
                                  ? FX_Z63_OG_KIND_H265 : FX_Z63_OG_KIND_6K;
        assert(!z63_svc_opengate_file_allowed(&port_state, types[i], kind,
                                              FX_Z63_NRAW_RATE_50));
        assert(!z63_svc_opengate_file_allowed(&port_state, types[i], kind,
                                              FX_Z63_NRAW_RATE_59_94));
    }
    /* Unknown file type, wrong kind for the type, rate out of range. */
    assert(!z63_svc_opengate_file_allowed(&port_state, 1u, 0u, 0u));
    assert(!z63_svc_opengate_file_allowed(&port_state, FX_Z63_OG_FILE_H265_8BIT,
                                          FX_Z63_OG_KIND_6K, FX_Z63_OG_RATE_30));
    assert(!z63_svc_opengate_file_allowed(&port_state, FX_Z63_OG_FILE_NRAW,
                                          FX_Z63_OG_KIND_H265, FX_Z63_OG_RATE_30));
    assert(!z63_svc_opengate_file_allowed(&port_state, FX_Z63_OG_FILE_NRAW,
                                          FX_Z63_OG_KIND_6K, 0u));
    assert(z63_svc_opengate_select(&port_state, FX_Z63_OG_FILE_PRORES_RAW, FX_Z63_OG_KIND_6K,
                                   FX_Z63_OG_RATE_30) == FX_CAPABILITY);
    assert(z63_svc_opengate_select(&port_state, FX_Z63_OG_FILE_H265_10BIT, FX_Z63_OG_KIND_H265,
                                   FX_Z63_OG_RATE_24) == FX_OK);
    assert(z63_svc_opengate_select(NULL, FX_Z63_OG_FILE_NRAW, FX_Z63_OG_KIND_6K,
                                   FX_Z63_OG_RATE_25) == FX_ARGUMENT);
    assert(z63_svc_opengate_clear(NULL) == FX_ARGUMENT);
}

static void test_prores_numbers(void) {
    reset();
    opengate_enabled = 1;
    atomic_store_explicit(&port_state.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    /* Recording height is the full-height frame of the plan, 0 otherwise. */
    assert(z63_svc_opengate_record_height(&port_state, FX_Z63_OG_FILE_PRORES_422,
                                          FX_Z63_OG_KIND_6K) == 3584u);
    assert(z63_svc_opengate_record_height(&port_state, FX_Z63_OG_FILE_PRORES_422,
                                          FX_Z63_OG_KIND_4K) == 2560u);
    assert(z63_svc_opengate_record_height(&port_state, FX_Z63_OG_FILE_PRORES_RAW,
                                          FX_Z63_OG_KIND_6K) == 4040u);
    assert(z63_svc_opengate_record_height(&port_state, FX_Z63_OG_FILE_PRORES_RAW,
                                          FX_Z63_OG_KIND_4K) == 2692u);
    /* N-RAW and H.265 have no ProRes stock row, so the height is not served. */
    assert(z63_svc_opengate_record_height(&port_state, FX_Z63_OG_FILE_NRAW,
                                          FX_Z63_OG_KIND_6K) == 0u);
    assert(z63_svc_opengate_record_height(&port_state, FX_Z63_OG_FILE_H265_8BIT,
                                          FX_Z63_OG_KIND_H265) == 0u);
    assert(z63_svc_opengate_record_height(NULL, FX_Z63_OG_FILE_PRORES_422,
                                          FX_Z63_OG_KIND_6K) == 0u);
    /* The bitrate row is scaled from the stock 16:9 height to the full
     * height: 3024 -> 3584 for ProRes 422 6K. */
    const uint64_t stock = UINT64_C(1500000000);
    const uint64_t expected = stock / 3024u * 3584u + (stock % 3024u) * 3584u / 3024u;
    assert(expected > stock);
    assert(z63_svc_opengate_prores_row_bps(&port_state, FX_Z63_OG_FILE_PRORES_422,
                                           FX_Z63_OG_KIND_6K, stock) == expected);
    /* ProRes RAW 6K scales 3410 -> 4040 the same way; its 30p closure is a
     * rate policy that SELECT and FILE_ALLOWED enforce, not a row rule. */
    const uint64_t raw_6k = stock / 3410u * 4040u + (stock % 3410u) * 4040u / 3410u;
    assert(z63_svc_opengate_prores_row_bps(&port_state, FX_Z63_OG_FILE_PRORES_RAW,
                                           FX_Z63_OG_KIND_6K, stock) == raw_6k);
    /* A kind the type does not take: unchanged. */
    assert(z63_svc_opengate_prores_row_bps(&port_state, FX_Z63_OG_FILE_PRORES_422,
                                           FX_Z63_OG_KIND_H265, stock) == stock);
    assert(z63_svc_opengate_record_height(&port_state, FX_Z63_OG_FILE_PRORES_422,
                                          FX_Z63_OG_KIND_H265) == 0u);
    /* Unknown pair, zero bitrate, or the switch off: unchanged. */
    assert(z63_svc_opengate_prores_row_bps(&port_state, FX_Z63_OG_FILE_NRAW,
                                           FX_Z63_OG_KIND_6K, stock) == stock);
    assert(z63_svc_opengate_prores_row_bps(&port_state, FX_Z63_OG_FILE_PRORES_422,
                                           FX_Z63_OG_KIND_6K, 0u) == 0u);
    opengate_enabled = 0;
    assert(z63_svc_opengate_prores_row_bps(&port_state, FX_Z63_OG_FILE_PRORES_422,
                                           FX_Z63_OG_KIND_6K, stock) == stock);
}

int main(void) {
    test_default_off_and_master_switch();
    test_rate_policy();
    test_prores_numbers();
    return 0;
}
