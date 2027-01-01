/* camera.photo.tools v2 on Z6III C2.01 (PIE-safe FxZ63ModuleService).
 * Ported from origin/dev-all-features-20261224 sdk_services/z63_photo_tools.c
 * and photo_tools.c.
 *
 * Key compatibility guarantee:
 *  - photo_enhance legitimately routes Z63_PT_STOCK_SETTING_SET
 *    to fx_z63_photo_exposure_gate.
 *  - r3d_ne legitimately patches Z63_PT_SDR_NAMING_RANGE_SITE
 *    to branch to its DCF stub in the cave (Z63_PT_R3D_STUB_DCF).
 * Both checks honor optional weak callbacks (fx_z63_route_site_ok and
 * fx_z63_r3d_ne_site_intact) and fall back to verified built-in checks so
 * legitimate patches NEVER silently force photo_tools back to JPEG, while
 * foreign/unknown words still fail closed.
 *
 * Raw firmware hex addresses live solely in photo_tools_addrs.h (R-ARCH-11). */
#include "photo_tools_internal.h"
#include "photo_ready.h"
#include "photo_sdr_frame.h"
#include "photo_sdr_frame_addrs.h"
#include "ms_addrs.h"

extern const FxZ63ModuleService fx_z63_photo_tools_service;

/* Weak compatibility callbacks and sibling gate target. */
__attribute__((weak)) extern void fx_z63_photo_exposure_gate(void);
__attribute__((weak)) extern int fx_z63_route_site_ok(const volatile uint32_t *site,
                                                      uint32_t stock, uintptr_t gate);
__attribute__((weak)) extern int fx_z63_r3d_ne_site_intact(uint64_t va, uint32_t stock);
__attribute__((weak)) extern int fx_z63_item51_record_busy(void);

PhotoToolsState fx_z63_pt_state = {
    .feature_on = 1u,
    .wide_rollback = 1u,
};

/* --- Route-site & R3D-NE compatibility helpers --- */

#if defined(__aarch64__) && defined(FX_FREESTANDING) && defined(FX_CARD_PORT_INPUTS)
#include "installed_route.h"
static int pt_installed(uint64_t site, uint32_t stock, uint32_t link)
{
    return fw_installed_route(site, FW_AT(uint32_t, site), stock, link);
}
#else
static int pt_installed(uint64_t site, uint32_t stock, uint32_t link)
{
    (void)site; (void)stock; (void)link;
    return 0;
}
#endif

static int pt_check_route_site(const volatile uint32_t *site, uint32_t stock, uintptr_t gate)
{
    if (!site)
        return 0;
    if (fx_z63_route_site_ok)
        return fx_z63_route_site_ok(site, stock, gate) != 0;
    if (*site == stock)
        return 1;
    return gate != 0u && pt_installed((uintptr_t)site, stock, 0u);
}

static int pt_cave_nonzero(void)
{
    const volatile uint8_t *p = fw_view(Z63_PT_R3D_CAVE_BASE, Z63_PT_R3D_CAVE_BYTES);
    if (!p)
        return 0;
    for (uint32_t i = 0u; i < Z63_PT_R3D_CAVE_BYTES; ++i) {
        if (p[i] != 0u)
            return 1;
    }
    return 0;
}

static int pt_check_r3d_ne_site(uint64_t va, uint32_t stock)
{
    if (fx_z63_r3d_ne_site_intact)
        return fx_z63_r3d_ne_site_intact(va, stock) != 0;
    const uint32_t word = FW_AT(uint32_t, va);
    if (word == stock)
        return 1;
    if (va == Z63_PT_SDR_NAMING_RANGE_SITE && stock == Z63_PT_SDR_NAMING_RANGE_WORD &&
        word == Z63_PT_R3D_NE_NAMING_WORD && pt_cave_nonzero())
        return 1;
    return 0;
}

#if defined(__aarch64__) && defined(FX_FREESTANDING)
uint32_t pt_i_setting_get(uint32_t key)
{
    return ((uint32_t (*)(uint32_t))(uintptr_t)Z63_PT_STOCK_SETTING_GET)(key);
}

uint32_t pt_i_setting_set(uint32_t key, uint32_t value)
{
    return ((uint32_t (*)(uint32_t, uint32_t))(uintptr_t)Z63_PT_STOCK_SETTING_SET)(key, value);
}

void *fx_z63_photo_tools_alloc(uint32_t bytes, uint32_t align)
{
    return ((void *(*)(uint32_t, uint32_t))(uintptr_t)Z63_PT_RB_ALLOC)(bytes, align);
}

void fx_z63_photo_tools_release(void *ptr)
{
    if (ptr)
        ((void (*)(void *))(uintptr_t)Z63_PT_RB_RELEASE)(ptr);
}

static int pt_menu_preimage_hw(void)
{
    if (FW_AT(uint32_t, Z63_PT_STOCK_SETTING_GET) != Z63_PT_MENU_GET_WORD)
        return 0;
    const volatile uint32_t *set_site =
        (const volatile uint32_t *)(uintptr_t)Z63_PT_STOCK_SETTING_SET;
    if (!pt_check_route_site(set_site, Z63_PT_MENU_SET_WORD,
                             (uintptr_t)fx_z63_photo_exposure_gate))
        return 0;
    static const struct { uint64_t va; uint32_t word; } k_menu_words[] = {
        {Z63_PT_LEAF_GET_SITE,  Z63_PT_LEAF_GET_WORD},
        {Z63_PT_LEAF_SET_SITE,  Z63_PT_LEAF_SET_WORD},
        {Z63_PT_UI_FIND_SITE,   Z63_PT_UI_FIND_WORD},
        {Z63_PT_UI_SELECT_SITE, Z63_PT_UI_SELECT_WORD},
        {Z63_PT_UI_STATE_SITE,  Z63_PT_UI_STATE_WORD},
        {Z63_PT_UI_ITEM_SITE,   Z63_PT_UI_ITEM_WORD},
        {Z63_PT_UI_FOCUS_SITE,  Z63_PT_UI_FOCUS_WORD},
        {Z63_PT_UI_ENTER_SITE,  Z63_PT_UI_ENTER_WORD},
    };
    for (uint32_t i = 0u; i < (uint32_t)(sizeof(k_menu_words) / sizeof(k_menu_words[0])); ++i) {
        if (FW_AT(uint32_t, k_menu_words[i].va) != k_menu_words[i].word)
            return 0;
    }
    return 1;
}

#include "photo_sdr_routes.h"

static int pt_sdr_route_ok(void)
{
    return pt_color_installed() &&
           pt_installed(Z63_PT_STOCK_SETTING_SET, Z63_PT_MENU_SET_WORD, 0u) &&
           pt_installed(Z63_PT_SDR_CTX_SITE, Z63_PT_SDR_CTX_STOCK, 1u) &&
           pt_installed(Z63_PT_SDR_SHOT_SITE, Z63_PT_SDR_SHOT_STOCK, 1u) &&
           pt_installed(Z63_PT_SDR_JOB_DISP_SITE, Z63_PT_SDR_JOB_DISP_WORD, 1u) &&
           pt_installed(Z63_PT_SDR_JOB_COPY_SITE, Z63_PT_SDR_JOB_COPY_WORD, 1u);
}

static int pt_sdr_preimage_hw(void)
{
    if (!pt_check_r3d_ne_site(Z63_PT_SDR_NAMING_RANGE_SITE, Z63_PT_SDR_NAMING_RANGE_WORD))
        return 0;
    static const struct { uint64_t va; uint32_t word; } k_sdr_words[] = {
        {Z63_PT_SDR_SHOT_ID_SITE, Z63_PT_SDR_SHOT_ID_WORD},
        {Z63_PT_SDR_SHOT_OK_SITE, Z63_PT_SDR_SHOT_OK_WORD},
        {Z63_PT_SDR_SHOT_CHECK_SITE, Z63_PT_SDR_SHOT_CHECK_WORD},
        {Z63_PT_SDR_CONTAINER_SITE, Z63_PT_SDR_CONTAINER_WORD},
        {Z63_PT_SDR_CONTAINER_ST_SITE, Z63_PT_SDR_CONTAINER_ST_WORD},
        {Z63_PT_SDR_JOB_LOAD_SITE, Z63_PT_SDR_JOB_LOAD_WORD},
        {Z63_PT_SDR_JOB_CTX_SITE, Z63_PT_SDR_JOB_CTX_WORD},
        {Z63_PT_SDR_SYNC_RC_SITE, Z63_PT_SDR_SYNC_RC_WORD},
        {Z63_PT_SDR_COPY_RC_SITE, Z63_PT_SDR_COPY_RC_WORD},
        {Z63_PT_SDR_PARAM_BASE_SITE, Z63_PT_SDR_PARAM_BASE_WORD},
        {Z63_PT_SDR_PARAM_CALL_SITE, Z63_PT_SDR_PARAM_CALL_WORD},
        {Z63_PT_SDR_PARAM_LOAD_SITE, Z63_PT_SDR_PARAM_LOAD_WORD},
        {Z63_PT_SDR_SHOT_BIND_SITE, Z63_PT_SDR_SHOT_BIND_WORD},
        {Z63_PT_SDR_SHOT_ARG_SITE, Z63_PT_SDR_SHOT_ARG_WORD},
        {Z63_PT_SDR_SHOT_READ_SITE, Z63_PT_SDR_SHOT_READ_WORD},
        {Z63_PT_SDR_SHOT_COMBO_SITE, Z63_PT_SDR_SHOT_COMBO_WORD},
        {Z63_PT_SDR_SHOT_MODE_SITE, Z63_PT_SDR_SHOT_MODE_WORD},
        {Z63_PT_SDR_SHOT_KIND_SITE, Z63_PT_SDR_SHOT_KIND_WORD},
        {Z63_PT_SDR_FMT_SITE, Z63_PT_SDR_FMT_WORD},
        {Z63_PT_SDR_SYNC_PREP_SITE, Z63_PT_SDR_SYNC_PREP_WORD},
        {Z63_PT_SDR_PARAM_INIT_SITE, Z63_PT_SDR_PARAM_INIT_WORD},
        {Z63_PT_SDR_SYNC_DONE_SITE, Z63_PT_SDR_SYNC_DONE_WORD},
        {Z63_PT_SDR_DESC_COMBO_SITE,    Z63_PT_SDR_DESC_COMBO_WORD},
        {Z63_PT_SDR_DESC_MODE_SITE,     Z63_PT_SDR_DESC_MODE_WORD},
        {Z63_PT_SDR_DESC_CMP_SITE,      Z63_PT_SDR_DESC_CMP_WORD},
        {Z63_PT_SDR_ADM_A_SITE,         Z63_PT_SDR_ADM_MODE_WORD},
        {Z63_PT_SDR_ADM_B_SITE,         Z63_PT_SDR_ADM_MODE_WORD},
        {Z63_PT_SDR_ADM_TRUE_SITE,      Z63_PT_SDR_ADM_TRUE_WORD},
        {Z63_PT_SDR_CAP_A_SITE,         Z63_PT_SDR_CAP_A_WORD},
        {Z63_PT_SDR_CAP_B_SITE,         Z63_PT_SDR_CAP_B_WORD},
        {Z63_PT_SDR_CTX_LOAD_SITE,      Z63_PT_SDR_CTX_LOAD_WORD},
        {Z63_PT_SDR_CTX_STORE_SITE,     Z63_PT_SDR_CTX_STORE_WORD},
        {Z63_PT_SDR_PLAN_MODE_SITE,     Z63_PT_SDR_PLAN_MODE_WORD},
        {Z63_PT_SDR_PLAN_CMP_SITE,      Z63_PT_SDR_PLAN_CMP_WORD},
        {Z63_PT_SDR_PLAN_CSET_SITE,     Z63_PT_SDR_PLAN_CSET_WORD},
        {Z63_PT_SDR_NAMING_HIF_SITE,    Z63_PT_SDR_NAMING_HIF_WORD},
        {Z63_PT_SDR_CONT_DISP_SITE,     Z63_PT_SDR_CONT_DISP_WORD},
        {Z63_PT_SDR_HIF_SUFFIX_SITE,    Z63_PT_SDR_HIF_SUFFIX_WORD},
        {Z63_PT_SDR_JOB_MODE_READ_SITE, Z63_PT_SDR_JOB_MODE_READ_WORD},
        {Z63_PT_SDR_JOB_MODE_CMP_SITE,  Z63_PT_SDR_JOB_MODE_CMP_WORD},
        {Z63_PT_SDR_JOB_MODE_BR_SITE,   Z63_PT_SDR_JOB_MODE_BR_WORD},
        {Z63_PT_SDR_JOB_STAT_LD_SITE,   Z63_PT_SDR_JOB_STAT_LD_WORD},
        {Z63_PT_SDR_JOB_STAT_CMP_SITE,  Z63_PT_SDR_JOB_STAT_CMP_WORD},
        {Z63_PT_SDR_JOB_STAT_BR_SITE,   Z63_PT_SDR_JOB_STAT_BR_WORD},
        {Z63_PT_SDR_WRK_LOOP_SITE,      Z63_PT_SDR_WRK_LOOP_WORD},
        {Z63_PT_SDR_WRK_A_SITE,         Z63_PT_SDR_WRK_A_WORD},
        {Z63_PT_SDR_WRK_B_SITE,         Z63_PT_SDR_WRK_B_WORD},
        {Z63_PT_SDR_ENC_PREP_SITE,      Z63_PT_SDR_ENC_PREP_WORD},
        {Z63_PT_SDR_ENC_DESC_SITE,      Z63_PT_SDR_ENC_DESC_WORD},
        {Z63_PT_SDR_ENC_CMP_SITE,       Z63_PT_SDR_ENC_CMP_WORD},
        {Z63_PT_SDR_ENC_CSET_SITE,      Z63_PT_SDR_ENC_CSET_WORD},
        {Z63_PT_SDR_ENC_STORE_SITE,     Z63_PT_SDR_ENC_STORE_WORD},
        {Z63_PT_SDR_ENC_CFG_SITE,       Z63_PT_SDR_ENC_CFG_WORD},
        {Z63_PT_SDR_ENC_SUB_SITE,       Z63_PT_SDR_ENC_SUB_WORD},
        {Z63_PT_SDR_ENC_TAIL_SITE,      Z63_PT_SDR_ENC_TAIL_WORD},
        {Z63_PT_SDR_SUB_TYPE_LD_SITE,   Z63_PT_SDR_SUB_TYPE_LD_WORD},
        {Z63_PT_SDR_SUB_TYPE_CMP_SITE,  Z63_PT_SDR_SUB_TYPE_CMP_WORD},
        {Z63_PT_SDR_SUB_TYPE_BR_SITE,   Z63_PT_SDR_SUB_TYPE_BR_WORD},
        {Z63_PT_SDR_SUB_TAIL_SITE,      Z63_PT_SDR_SUB_TAIL_WORD},
        {Z63_PT_SDR_SUB_REG_A_SITE,     Z63_PT_SDR_SUB_REG_A_WORD},
        {Z63_PT_SDR_SUB_REG_B_SITE,     Z63_PT_SDR_SUB_REG_B_WORD},
        {Z63_PT_SDR_SUB_REG_C_SITE,     Z63_PT_SDR_SUB_REG_C_WORD},
        {Z63_PT_SDR_SUB_WAIT_SITE,      Z63_PT_SDR_SUB_WAIT_WORD},
        {Z63_PT_SDR_SUB_LEN_SITE,       Z63_PT_SDR_SUB_LEN_WORD},
        {Z63_PT_SDR_STRM_COPY_SITE,     Z63_PT_SDR_STRM_COPY_WORD},
        {Z63_PT_SDR_BMFF_INIT_SITE,     Z63_PT_SDR_BMFF_INIT_WORD},
        {Z63_PT_SDR_BMFF_ADD_SITE,      Z63_PT_SDR_BMFF_ADD_WORD},
        {Z63_PT_SDR_BMFF_TAIL_SITE,     Z63_PT_SDR_BMFF_TAIL_WORD},
    };
    for (uint32_t i = 0u; i < (uint32_t)(sizeof(k_sdr_words) / sizeof(k_sdr_words[0])); ++i) {
        if (FW_AT(uint32_t, k_sdr_words[i].va) != k_sdr_words[i].word &&
            !pt_color_routed_probe(k_sdr_words[i].va, k_sdr_words[i].word))
            return 0;
    }
    return 1;
}

#if FX_Z63_ROUTE_B_PRODUCTION
static int pt_routeb_preimage_hw(void)
{
    if (!pt_installed(Z63_PT_RB_JPEG_SITE, Z63_PT_RB_JPEG_WORD, 1u)) return 0;
    if (!pt_installed(Z63_PT_RB_HEIF_SITE, Z63_PT_RB_HEIF_WORD, 1u)) return 0;
    if (!pt_installed(Z63_PT_RB_LV_SITE, Z63_PT_RB_LV_WORD, 1u)) return 0;
    if (!pt_installed(Z63_PT_RB_AF_SITE, Z63_PT_RB_AF_WORD, 1u)) return 0;
    static const struct { uint64_t va; uint32_t word; } k_rb_words[] = {
        {Z63_PT_RB_P00_SITE, Z63_PT_RB_P00_WORD}, {Z63_PT_RB_P01_SITE, Z63_PT_RB_P01_WORD},
        {Z63_PT_RB_P02_SITE, Z63_PT_RB_P02_WORD}, {Z63_PT_RB_P03_SITE, Z63_PT_RB_P03_WORD},
        {Z63_PT_RB_P04_SITE, Z63_PT_RB_P04_WORD}, {Z63_PT_RB_P05_SITE, Z63_PT_RB_P05_WORD},
        {Z63_PT_RB_P06_SITE, Z63_PT_RB_P06_WORD}, {Z63_PT_RB_P07_SITE, Z63_PT_RB_P07_WORD},
        {Z63_PT_RB_P08_SITE, Z63_PT_RB_P08_WORD}, {Z63_PT_RB_P09_SITE, Z63_PT_RB_P09_WORD},
        {Z63_PT_RB_P10_SITE, Z63_PT_RB_P10_WORD}, {Z63_PT_RB_P11_SITE, Z63_PT_RB_P11_WORD},
        {Z63_PT_RB_P12_SITE, Z63_PT_RB_P12_WORD}, {Z63_PT_RB_P13_SITE, Z63_PT_RB_P13_WORD},
        {Z63_PT_RB_P14_SITE, Z63_PT_RB_P14_WORD}, {Z63_PT_RB_P15_SITE, Z63_PT_RB_P15_WORD},
        {Z63_PT_RB_P16_SITE, Z63_PT_RB_P16_WORD}, {Z63_PT_RB_P17_SITE, Z63_PT_RB_P17_WORD},
        {Z63_PT_RB_P18_SITE, Z63_PT_RB_P18_WORD}, {Z63_PT_RB_P19_SITE, Z63_PT_RB_P19_WORD},
        {Z63_PT_RB_P20_SITE, Z63_PT_RB_P20_WORD}, {Z63_PT_RB_P21_SITE, Z63_PT_RB_P21_WORD},
        {Z63_PT_RB_P22_SITE, Z63_PT_RB_P22_WORD}, {Z63_PT_RB_P23_SITE, Z63_PT_RB_P23_WORD},
        {Z63_PT_RB_P24_SITE, Z63_PT_RB_P24_WORD}, {Z63_PT_RB_P25_SITE, Z63_PT_RB_P25_WORD},
        {Z63_PT_RB_P26_SITE, Z63_PT_RB_P26_WORD},
    };
    for (uint32_t i = 0u; i < (uint32_t)(sizeof(k_rb_words) / sizeof(k_rb_words[0])); ++i) {
        if (FW_AT(uint32_t, k_rb_words[i].va) != k_rb_words[i].word)
            return 0;
    }
    return 1;
}
#endif
#else
extern uint32_t fx_test_z63_pt_setting_get(uint32_t key);
extern uint32_t fx_test_z63_pt_setting_set(uint32_t key, uint32_t value);
extern int fx_test_z63_pt_menu_preimage_ok(void);
extern int fx_test_z63_pt_sdr_preimage_ok(void);
extern int fx_test_z63_pt_routeb_preimage_ok(void);
extern int fx_test_z63_pt_sdr_wired(void);
extern void *fx_test_z63_pt_alloc(uint32_t bytes, uint32_t align);
extern void fx_test_z63_pt_release(void *ptr);

__attribute__((weak)) uint32_t fx_test_z63_pt_setting_get(uint32_t key) { (void)key; return 0u; }
__attribute__((weak)) uint32_t fx_test_z63_pt_setting_set(uint32_t key, uint32_t value) { (void)key; (void)value; return 1u; }
__attribute__((weak)) int fx_test_z63_pt_menu_preimage_ok(void) { return 1; }
__attribute__((weak)) int fx_test_z63_pt_sdr_preimage_ok(void)
{
    /* Host check exercises the compatibility callbacks directly when mapped. */
    const volatile uint8_t *set_p = fw_view(Z63_PT_STOCK_SETTING_SET, 4u);
    if (set_p && !pt_check_route_site((const volatile uint32_t *)(const volatile void *)set_p,
                                      Z63_PT_MENU_SET_WORD,
                                      (uintptr_t)fx_z63_photo_exposure_gate))
        return 0;
    const volatile uint8_t *nam_p = fw_view(Z63_PT_SDR_NAMING_RANGE_SITE, 4u);
    if (nam_p && !pt_check_r3d_ne_site(Z63_PT_SDR_NAMING_RANGE_SITE, Z63_PT_SDR_NAMING_RANGE_WORD))
        return 0;
    return 1;
}
__attribute__((weak)) int fx_test_z63_pt_routeb_preimage_ok(void) { return 0; }
__attribute__((weak)) int fx_test_z63_pt_sdr_wired(void) { return 1; }
__attribute__((weak)) void *fx_test_z63_pt_alloc(uint32_t bytes, uint32_t align) { (void)bytes; (void)align; return 0; }
__attribute__((weak)) void fx_test_z63_pt_release(void *ptr) { (void)ptr; }

uint32_t pt_i_setting_get(uint32_t key) { return fx_test_z63_pt_setting_get(key); }
uint32_t pt_i_setting_set(uint32_t key, uint32_t value) { return fx_test_z63_pt_setting_set(key, value); }
#define pt_menu_preimage_hw() (fx_test_z63_pt_menu_preimage_ok() != 0)
#define pt_sdr_preimage_hw()  (fx_test_z63_pt_sdr_preimage_ok() != 0)
#if FX_Z63_ROUTE_B_PRODUCTION
#define pt_routeb_preimage_hw() (fx_test_z63_pt_routeb_preimage_ok() != 0)
#endif

void *fx_z63_photo_tools_alloc(uint32_t bytes, uint32_t align)
{
    return fx_test_z63_pt_alloc(bytes, align);
}

void fx_z63_photo_tools_release(void *ptr)
{
    fx_test_z63_pt_release(ptr);
}
#endif

/* --- Public predicate & query APIs --- */

void fx_z63_photo_tools_set_enabled(int enabled)
{
    atomic_store_explicit(&fx_z63_pt_state.feature_on, enabled ? 1u : 0u, memory_order_release);
    if (!enabled) fx_z63_photo_tools_sdr_revoke();
}

int fx_z63_photo_tools_record_busy(void)
{
    if (fx_z63_recording_phase() != FX_Z63_RECORDING_IDLE)
        return 1;
    if (fx_z63_item51_record_busy)
        return fx_z63_item51_record_busy() != 0;
    return 0;
}

int fx_z63_photo_tools_admitted(void)
{
    return !fx_z63_pt_state.stop_pending && photo_feature_on(Z63_FEATURE_PHOTO_TOOLS) &&
           atomic_load_explicit(&fx_z63_pt_state.feature_on, memory_order_acquire) != 0u;
}

int fx_z63_photo_tools_menu_preimage_ok(void)
{
    return pt_menu_preimage_hw() != 0;
}

int fx_z63_photo_tools_sdr_preimage_ok(void)
{
    return pt_sdr_preimage_hw() != 0;
}

int fx_z63_photo_tools_routeb_preimage_ok(void)
{
#if FX_Z63_ROUTE_B_PRODUCTION
    return pt_routeb_preimage_hw() != 0;
#else
    return 0;
#endif
}

int fx_z63_photo_tools_sdr_wired(void)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return pt_sdr_route_ok();
#else
    return fx_test_z63_pt_sdr_wired() != 0;
#endif
}

uint32_t fx_z63_photo_tools_release_mode(void)
{
    /* A video standby shot also has an idle recorder. Keep its stock format. */
    const volatile uint8_t *movie = fw_view(Z63_GRID_MODE_ADDR, 1u);
    if (!movie || *movie) return UINT32_MAX;
    const uint32_t drive = pt_i_setting_get(Z63_PT_KEY_DRIVE);
    if (!drive) return 0u;
    return drive == 1u ? pt_i_setting_get(Z63_PT_KEY_RELEASE) : UINT32_MAX;
}

const FxZ63PhotoToolsReport *fx_z63_photo_tools_report(void)
{
    return atomic_load_explicit(&fx_z63_pt_state.report_valid, memory_order_acquire)
               ? &fx_z63_pt_state.report : 0;
}

const FxZ63PhotoToolsRouteB *fx_z63_photo_tools_routeb(void)
{
    return atomic_load_explicit(&fx_z63_pt_state.routeb_valid, memory_order_acquire)
               ? &fx_z63_pt_state.routeb : 0;
}

const uint8_t *fx_z63_photo_tools_xmp_packet(uint32_t *bytes, uint32_t *aspect)
{
    if (!atomic_load_explicit(&fx_z63_pt_state.xmp_committed, memory_order_acquire))
        return 0;
    if (bytes)
        *bytes = atomic_load_explicit(&fx_z63_pt_state.xmp_total, memory_order_acquire);
    if (aspect)
        *aspect = atomic_load_explicit(&fx_z63_pt_state.xmp_aspect, memory_order_acquire);
    return fx_z63_pt_state.xmp_packet;
}

int pt_i_sdr_compressed(void)
{
    const uint32_t quality = pt_i_setting_get(Z63_PT_KEY_QUALITY);
    return quality == 0u || quality == 3u;
}

void fx_z63_photo_tools_sdr_revoke(void)
{
    fx_z63_pt_state.sdr_revoked = 1u;
    atomic_fetch_add(&fx_z63_pt_state.sdr_epoch, 1u);
    fx_z63_pt_state.sdr_arm = 0u;
    fx_z63_pt_state.sdr_paused = 0u;
    if (!fx_z63_photo_tools_admitted()) pt_i_revoke_wide();
}

#if defined(__aarch64__) && defined(FX_FREESTANDING)
/* Existing stock setter notification, before the write. Never read settings
 * or take the menu mutex here. Even a failed switch may safely revoke HEIF. */
void z63_svc_gate_publish_setting(uint32_t key, uint32_t value)
{
    if ((key == Z63_PT_KEY_QUALITY && value != 0u && value != 3u) ||
        (key == Z63_PT_KEY_TONE_MODE && value != 0u))
        fx_z63_photo_tools_sdr_revoke();
}
#endif

static int pt_sdr_heif_now(uint32_t combo, uint32_t burst)
{
    if (!fx_z63_photo_tools_admitted() || !fx_z63_photo_tools_sdr_wired() ||
        !fx_z63_photo_tools_menu_preimage_ok() || !fx_z63_photo_tools_sdr_preimage_ok()) {
        fx_z63_photo_tools_sdr_revoke();
        return 0;
    }
    const uint32_t quality = pt_i_setting_get(Z63_PT_KEY_QUALITY);
    if ((quality != 0u && quality != 3u) || pt_i_setting_get(Z63_PT_KEY_TONE_MODE) != 0u) {
        fx_z63_photo_tools_sdr_revoke();
        return 0;
    }
    const uint32_t release = fx_z63_photo_tools_release_mode();
    return quality == combo &&
           pt_i_stock_area_valid(pt_i_setting_get(Z63_PT_KEY_IMAGE_AREA)) &&
           (burst ? release == burst : release <= 2u) &&
           !fx_z63_photo_tools_record_busy() && !fx_z63_pt_state.stop_pending &&
           !fx_z63_pt_state.raw_uncropped;
}

/* The UI can revoke the last selection immediately, but only the serialized
 * WLM report after delivery can authorize a new one. No settings I/O here. */
void fx_z63_photo_tools_sdr_input(int queued)
{
    if (queued) fx_z63_pt_state.sdr_queued = 1u;
    fx_z63_pt_state.sdr_arm = 0u;
    fx_z63_pt_state.sdr_paused = 0u;
    if (!queued) fx_z63_pt_state.sdr_queued = 0u;
}

/* A retained format page must not survive a hide, unload or an off/on cycle. */
void fx_z63_photo_tools_sdr_detach(void)
{
    atomic_fetch_add(&fx_z63_pt_state.sdr_epoch, 1u);
    fx_z63_photo_tools_sdr_input(0);
}

uint32_t fx_z63_photo_tools_sdr_epoch(void)
{
    const uint32_t epoch = fx_z63_pt_state.sdr_epoch;
    if (!fx_z63_photo_tools_admitted() || fx_z63_pt_state.sdr_revoked ||
        !fx_z63_photo_tools_sdr_wired() || !fx_z63_photo_tools_menu_preimage_ok() ||
        !fx_z63_photo_tools_sdr_preimage_ok() || !pt_i_sdr_compressed()) return 0u;
    return epoch + 1u;
}

int fx_z63_photo_tools_sdr_shown(void)
{
    uint64_t arm = fx_z63_pt_state.sdr_arm;
    if ((!arm && !fx_z63_pt_state.sdr_paused) || fx_z63_pt_state.sdr_queued ||
        arm == PT_SDR_FAILED || !fx_z63_photo_tools_sdr_epoch() ||
        pt_i_setting_get(Z63_PT_KEY_TONE_MODE) != 0u) return 0;
    if (fx_z63_pt_state.sdr_paused) return FX_Z63_PT_SDR_PAUSED;
    const uint32_t release = fx_z63_photo_tools_release_mode();
    return arm && !fx_z63_photo_tools_record_busy() &&
           ((arm & PT_SDR_BURST) ? release - 3u < 4u : release <= 2u);
}

void fx_z63_photo_tools_sdr_failed(uint32_t sequence)
{
    uint64_t expected = fx_z63_pt_state.sdr_arm;
    if (sequence && (expected & ~PT_SDR_OPTIONS) == sequence)
        (void)atomic_compare_exchange_strong(&fx_z63_pt_state.sdr_arm, &expected, PT_SDR_FAILED);
}

static uint32_t pt_sdr_apply(void *ctx, uint32_t sequence, uint32_t burst)
{
    if (!ctx)
        return FX_Z63_PHOTO_SDR_MODE_JPEG;
    uint8_t *base = (uint8_t *)ctx;
    volatile uint32_t *combo = (volatile uint32_t *)(void *)(base + FX_Z63_PHOTO_CTX_COMBO_OFFSET);
    volatile uint32_t *mode = (volatile uint32_t *)(void *)(base + FX_Z63_PHOTO_CTX_MODE_OFFSET);
    const uint32_t stock = *mode;
    const uint32_t combo_value = *combo;
    uint64_t arm = fx_z63_pt_state.sdr_arm;
    /* A shot can be the only observation of RAW-only or HLG between polls,
     * including while the click is queued, being applied, or paused. */
    if (!arm && fx_z63_pt_state.report_valid &&
        ((combo_value != 0u && combo_value != 3u) || stock != FX_Z63_PHOTO_SDR_MODE_JPEG) &&
        fx_z63_photo_tools_admitted() &&
        (!pt_i_sdr_compressed() || pt_i_setting_get(Z63_PT_KEY_TONE_MODE) != 0u))
        fx_z63_photo_tools_sdr_revoke();
    int ready = arm && arm != PT_SDR_FAILED && !fx_z63_pt_state.sdr_queued &&
                !fx_z63_pt_state.sdr_revoked && !!(arm & PT_SDR_BURST) == !!burst &&
                pt_sdr_heif_now(combo_value, burst) &&
                stock == FX_Z63_PHOTO_SDR_MODE_JPEG;
    /* A withdrawal or an error during the stock probes wins over this shot. */
    const uint64_t options = arm & PT_SDR_OPTIONS;
    if (ready) {
        const uint64_t next = sequence ? (sequence | options) : arm;
        ready = atomic_compare_exchange_strong(&fx_z63_pt_state.sdr_arm, &arm, next);
    }
    if (ready && !pt_sdr_track_quality((uintptr_t)ctx, sequence, combo_value, !!(options & PT_SDR_ULTRA))) {
        ready = 0;
        fx_z63_photo_tools_sdr_failed(sequence);
    }
    const uint32_t effective = ready ? FX_Z63_PHOTO_SDR_MODE_HEIF : stock;
    atomic_fetch_add_explicit(&fx_z63_pt_state.diag_ctx_callbacks, 1u, memory_order_relaxed);
    atomic_store_explicit(&fx_z63_pt_state.diag_last_ctx_combo, combo_value, memory_order_relaxed);
    atomic_store_explicit(&fx_z63_pt_state.diag_last_ctx_mode, stock, memory_order_relaxed);
    atomic_store_explicit(&fx_z63_pt_state.diag_last_ctx_effective, effective, memory_order_relaxed);
    atomic_store_explicit(&fx_z63_pt_state.diag_last_route_ready, ready ? 1u : 0u, memory_order_relaxed);
    if (effective != stock)
        *mode = effective;
    return effective;
}

/* HSFC forces JPEG in the early builder. Only the subsequent stock DCF
 * request has both the release record and the admitted RAW pairing.
 * Its caller validates both address ranges and the request identity. */
int pt_sdr_burst_shot(uintptr_t ctx, uintptr_t job, uint32_t release)
{
    const uint64_t arm = fx_z63_pt_state.sdr_arm;
    if (!(arm & PT_SDR_BURST) || arm == PT_SDR_FAILED || release - 3u >= 4u ||
        !ctx || !job || *(const uintptr_t *)(job + 0x710u) != ctx) return 0;
    const uint32_t *shot = (const uint32_t *)ctx;
    const uint32_t sequence = *(const uint32_t *)job;
    if (!sequence || sequence == UINT32_MAX || shot[0] != 3u ||
        shot[0x24a4/4] != release || shot[0x2498/4] || shot[0x2fc/4] ||
        *(const uint8_t *)(job + 0x397u) || !pt_sdr_regular(ctx) ||
        !pt_i_stock_area_valid(shot[0x26c/4])) return 0;
    /* The pre-release queue can recycle a cancelled builder without a
     * writer callback. Only a new JPEG context reaches this point. */
    pt_sdr_forget(ctx);
    return pt_sdr_apply((void *)ctx, sequence, release) == FX_Z63_PHOTO_SDR_MODE_HEIF;
}

void pt_sdr_snapshot(void *ctx, const uint64_t *job, uintptr_t return_pc)
{
    pt_sdr_forget((uintptr_t)ctx);
    if (!ctx || return_pc != Z63_PTF_SNAP_CALL_SITE + 4u || !job ||
        job[0x710 / 8] != (uintptr_t)ctx || !(uint32_t)job[0] ||
        !pt_sdr_regular((uintptr_t)ctx)) return;
    (void)pt_sdr_apply(ctx, (uint32_t)job[0], 0u);
}

uint32_t fx_z63_photo_tools_sdr_apply_ctx(void *ctx)
{
    pt_sdr_forget((uintptr_t)ctx);
    return pt_sdr_apply(ctx, 0u, 0u);
}

void fx_z63_photo_tools_sdr_apply_shot(void *ctx, const uint64_t *job)
{
    /* Only the freshly bound context, before either file or input is attached. */
    if (!ctx || !job || job[0x710/8] != (uintptr_t)ctx || job[0x600/8] || job[0x620/8]) return;
    pt_sdr_forget((uintptr_t)ctx);
    if (!fx_z63_pt_state.sdr_arm && !fx_z63_pt_state.report_valid) return;
    const uint32_t sequence = (uint32_t)job[0];
    const uint32_t *shot = ctx;
    if (!sequence || shot[0] || !pt_sdr_regular((uintptr_t)ctx) ||
        !pt_i_stock_area_valid(shot[0x26c/4])) return;
    (void)pt_sdr_apply(ctx, sequence, 0u);
}

const FxZ63ModuleService fx_z63_photo_tools_service = {
    .call = pt_i_call,
    .stop = pt_i_stop,
};
