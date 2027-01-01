/* Every operation in the still-colour path must have its own installed
 * entrance. A stock word or a branch to another handler cannot authorize it. */
#ifndef FX_Z63_PHOTO_SDR_ROUTES_H
#define FX_Z63_PHOTO_SDR_ROUTES_H
#include "photo_sdr_frame_addrs.h"
#include "photo_sdr_codec_addrs.h"

static int pt_color_installed(void)
{
    static const struct { uint64_t address; uint32_t word, link; } routes[] = {
        {Z63_PTF_RECYCLE_SITE, Z63_PTF_RECYCLE_WORD, 0u},
        {Z63_PTF_PREPARE_SITE, Z63_PTF_PREPARE_WORD, 1u},
        {Z63_PTF_ISP_COLOR_SITE, Z63_PTF_ISP_COLOR_WORD, 0u},
        {Z63_PTF_ISP_TONE_SITE, Z63_PTF_ISP_TONE_WORD, 0u},
        {Z63_PTF_EXIF_SPACE_SITE, Z63_PTF_EXIF_SPACE_WORD, 0u},
        {Z63_PTF_MAKER_SPACE_SITE, Z63_PTF_MAKER_SPACE_WORD, 0u},
        {Z63_PTF_MAKER_TONE_SITE, Z63_PTF_MAKER_TONE_WORD, 0u},
        {Z63_PTF_INTEROP_SITE, Z63_PTF_INTEROP_WORD, 0u},
        {Z63_PTF_GAMMA_SITE, Z63_PTF_GAMMA_WORD, 0u},
        {Z63_PTF_EMBEDDED_SITE, Z63_PTF_EMBEDDED_WORD, 0u},
        {Z63_PTF_CACHE_SPACE_SITE, Z63_PTF_CACHE_SPACE_WORD, 0u},
        {Z63_PTF_CACHE_TONE_SITE, Z63_PTF_CACHE_TONE_WORD, 0u},
        {Z63_PTC_QUALITY_SITE, Z63_PTC_QUALITY_WORD, 1u},
        {Z63_PTC_QUALITY_AGAIN_SITE, Z63_PTC_QUALITY_AGAIN_WORD, 1u},
        {Z63_PTC_PREP_SITE, Z63_PTC_PREP_WORD, 1u},
        {Z63_PT_SDR_ENC_PREP_SITE, Z63_PT_SDR_ENC_PREP_WORD, 1u},
        {Z63_PTC_WAIT_SITE, Z63_PTC_WAIT_WORD, 1u},
        {Z63_PTC_WAIT_1_SITE, Z63_PTC_WAIT_1_WORD, 1u},
        {Z63_PTC_WAIT_2_SITE, Z63_PTC_WAIT_2_WORD, 1u},
        {Z63_PTC_FINISH_SITE, Z63_PTC_FINISH_WORD, 1u},
        {Z63_PT_SDR_WRK_LOOP_SITE, Z63_PT_SDR_WRK_LOOP_WORD, 1u},
        {Z63_PT_SDR_STRM_COPY_SITE, Z63_PT_SDR_STRM_COPY_WORD, 1u},
        {Z63_PTC_RAW_SITE, Z63_PTC_RAW_WORD, 1u},
        {Z63_PT_SDR_BMFF_INIT_SITE, Z63_PT_SDR_BMFF_INIT_WORD, 1u},
        {Z63_PTC_NCLX_SITE, Z63_PTC_NCLX_WORD, 1u},
        {Z63_PTC_RELEASE_SITE, Z63_PTC_RELEASE_WORD, 1u},
        {Z63_PTC_RELEASE_1_SITE, Z63_PTC_RELEASE_1_WORD, 1u},
        {Z63_PTC_RELEASE_2_SITE, Z63_PTC_RELEASE_2_WORD, 1u},
        {Z63_PTC_ENTRY_SITE, Z63_PTC_ENTRY_WORD, 1u},
        {Z63_PTC_ENTRY_1_SITE, Z63_PTC_ENTRY_1_WORD, 1u},
        {Z63_PTC_FREE_SITE, Z63_PTC_FREE_WORD, 1u},
    };
    static const struct { uint64_t address; uint32_t word; } snapshot[] = {
        {Z63_PTF_SNAP_ENTER_SITE, Z63_PTF_SNAP_ENTER_WORD},
        {Z63_PTF_SNAP_LR_SITE, Z63_PTF_SNAP_LR_WORD},
        {Z63_PTF_SNAP_JOB_SITE, Z63_PTF_SNAP_JOB_WORD},
        {Z63_PTF_SNAP_BIND_SITE, Z63_PTF_SNAP_BIND_WORD},
        {Z63_PTF_SNAP_CALL_SITE, Z63_PTF_SNAP_CALL_WORD},
    };
    for (unsigned i = 0; i < sizeof snapshot / sizeof snapshot[0]; ++i)
        if (FW_AT(uint32_t, snapshot[i].address) != snapshot[i].word) return 0;
    for (unsigned i = 0; i < sizeof routes / sizeof routes[0]; ++i)
        if (!pt_installed(routes[i].address, routes[i].word, routes[i].link)) return 0;
    return 1;
}

/* Only these former preimage probes now cover an installed call. */
static int pt_color_routed_probe(uint64_t site, uint32_t before)
{
    if (site != Z63_PT_SDR_WRK_LOOP_SITE && site != Z63_PT_SDR_ENC_PREP_SITE &&
        site != Z63_PT_SDR_STRM_COPY_SITE && site != Z63_PT_SDR_BMFF_INIT_SITE) return 0;
    return pt_installed(site, before, 1u);
}
#endif
