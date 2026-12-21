#ifndef FENESTRA_Z63_LOG_INTERLOCK_H
#define FENESTRA_Z63_LOG_INTERLOCK_H

#include <stdint.h>

#define FX_Z63_LOG_FILE_TYPE_KEY UINT32_C(0x06000f06)
#define FX_Z63_LOG_TONE_KEY_H265 UINT32_C(0x06000f3e)
#define FX_Z63_LOG_TONE_KEY_PRORES UINT32_C(0x06000f3d)
#define FX_Z63_LOG_FILE_H265_10 UINT32_C(3)
#define FX_Z63_LOG_FILE_PRORES UINT32_C(4)
#define FX_Z63_LOG_TONE_SDR UINT32_C(0)
#define FX_Z63_LOG_TONE_HLG UINT32_C(1)
#define FX_Z63_LOG_TONE_NLOG UINT32_C(2)
#define FX_Z63_LOG_TONE_LOG3G10 UINT32_C(3)

/* Interlock matrix:
 *   SDR / HLG / other codecs : custom Log off, custom View Assist off, Log icon off.
 *   tone 2 + N-Log           : stock N-Log View Assist (no custom table).
 *   tone 2 + S-Log3/Log3G10  : custom curves; View Assist tables only when VA is On.
 */
static inline uint32_t fx_z63_log_tone_key(uint32_t file_type)
{
    if (file_type == FX_Z63_LOG_FILE_H265_10)
        return FX_Z63_LOG_TONE_KEY_H265;
    if (file_type == FX_Z63_LOG_FILE_PRORES)
        return FX_Z63_LOG_TONE_KEY_PRORES;
    return 0u;
}

static inline int fx_z63_log_tone_gate(uint32_t file_type, uint32_t tone)
{
    return fx_z63_log_tone_key(file_type) != 0u &&
           tone == FX_Z63_LOG_TONE_NLOG;
}

static inline uint32_t fx_z63_log_expected_tone(uint32_t file_type,
                                                uint32_t log_type)
{
    /* Both custom Logs ride the stock N-Log carrier (tone 2): C2.01 only
     * accepts 1 (HLG) and 2 (N-Log) here and any other value falls to the
     * AUTO template, which records SDR. The curve rows are swapped at the
     * curve producer, not through the tone key. */
    if (fx_z63_log_tone_key(file_type) != 0u && log_type == 0u)
        return FX_Z63_LOG_TONE_NLOG;
    /* Only H.265 10-bit has proven tone2/N-Log carrier + curve hooks on
     * C2.01. ProRes and every other format refuse custom Logs instead of
     * silently recording SDR. */
    if (file_type == FX_Z63_LOG_FILE_H265_10 &&
        (log_type == 1u || log_type == 2u))
        return FX_Z63_LOG_TONE_NLOG;
    return UINT32_MAX;
}

static inline int fx_z63_log_custom_supported(uint32_t file_type,
                                              uint32_t log_type)
{
    if (log_type == 0u)
        return fx_z63_log_tone_key(file_type) != 0u;
    return file_type == FX_Z63_LOG_FILE_H265_10 &&
           (log_type == 1u || log_type == 2u);
}

static inline int fx_z63_log_custom_allowed(uint32_t file_type, uint32_t tone,
                                             uint32_t log_type)
{
    return tone == fx_z63_log_expected_tone(file_type, log_type);
}

#endif
