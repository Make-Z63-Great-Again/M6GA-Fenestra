/* PIE-safe native video menu overrides for Z6III C2.01:
 *   - 0x116 (14 rows: stock file types + ProRes grades + single extra row e.g. R3D NE)
 *   - 0x117 (13 rows: stock SDR/N-Log + Log3G10/S-Log3 for ProRes and H.265 10-bit)
 *   - 0x10A / row 0x31B5 metadata pins live in video_native_pages_addrs.h.
 *
 * Zero dependency on legacy item51 structs. All feature coupling goes through
 * FxZ63VideoNativeCallbacks with safe stock fallback when unregistered or OFF. */
#ifndef FENESTRA_Z63_VIDEO_NATIVE_PAGES_H
#define FENESTRA_Z63_VIDEO_NATIVE_PAGES_H

#include "fenestra_native_menu.h"
#include "video_native_pages_addrs.h"
#include <stdint.h>

typedef struct FxZ63VideoNativeCallbacks {
    /* Optional global state hooks (fall back to weak fx_z63_port_master_on /
     * fx_z63_recording_phase when NULL). */
    int (*is_master_on)(void *owner);
    int (*is_record_busy)(void *owner);

    /* Optional host-test stand-ins for stock firmware setting access. */
    uint32_t (*get_setting)(uint32_t key);
    int (*set_pair)(uint32_t key0, uint32_t val0, uint32_t key1, uint32_t val1);
    uint32_t (*get_file_type)(void *owner);

    /* Optional availability queries for video module services. */
    int (*opengate_available)(void *owner, uint32_t file_type);
    int (*nraw_tier_available)(void *owner);
    int (*r3d_ne_available)(void *owner);

    /* Video file page (0x116) multi-option choice slot (e.g. ProRes grades). */
    int (*grades_available)(void *owner);
    uint32_t (*grades_current)(void *owner);
    int (*grades_apply)(void *owner, uint32_t grade);
    void (*grades_revert)(void *owner);
    uint32_t (*grades_option_text_id)(void *owner, uint32_t option_index);
    uint32_t (*grades_help_text_id)(void *owner);

    /* Video file page (0x116) single extra row slot (e.g. R3D NE). */
    int (*single_available)(void *owner);
    int (*single_apply)(void *owner);
    uint32_t (*single_title_text_id)(void *owner);
    uint32_t (*single_help_text_id)(void *owner);

    /* Tone mode page (0x117) log choice slot (e.g. video_color: N-Log/Log3G10/S-Log3). */
    int (*logs_mask)(void *owner);
    uint32_t (*logs_current)(void *owner);
    int (*logs_select)(void *owner, uint32_t log_id);
    int (*logs_stock_tone)(void *owner, uint32_t tone);
    uint32_t (*logs_option_text_id)(void *owner, uint32_t option_index);
    uint32_t (*logs_help_text_id)(void *owner);
    int (*logs_has_own_page)(void *owner);
    int (*logs_badge_label)(void *owner, uint32_t log_id, char *out, uint32_t cap);
    void (*logs_refresh_view)(void *owner, uint32_t file_type);

    /* Optional page ID for Right-press navigation from custom log rows on 0x117.
     * Defaults to Z63_VN_OWN_PAGE_DEFAULT (0x7014) when 0. */
    uint32_t own_page_id;
} FxZ63VideoNativeCallbacks;

/* Register page overrides for 0x116 and 0x117.
 * Returns 1 on success, 0 on failure (rolls back cleanly). */
int fx_z63_video_native_init(void);

/* Unregister overrides and clear cached projected pages. */
void fx_z63_video_native_stop(void);

/* Install or clear (NULL) runtime callbacks and reset cached projected pages. */
void fx_z63_video_native_set_callbacks(const FxZ63VideoNativeCallbacks *cbs);

/* Page override callback compatible with fx_z63_menu_register_page_override.
 * Fails closed to fx_z63_page_original() when master OFF, no plugin declared
 * rows, fault latched, or stock descriptor hash verification fails. */
FxNativePage *fx_z63_video_native_project(void *owner, uint32_t page_id);

/* Diagnostic helper: returns 1 if stock 0x116/0x117 descriptor hashes match. */
int fx_z63_video_native_descriptor_ok(const FxNativePage *page, int tone);

/* Diagnostic helper: returns non-zero if a fault latched on 0x116/0x117 apply. */
int fx_z63_video_native_faulted(void);

/* Current parent row selected on 0x116 when viewing 0x117 (0 if unavailable). */
uint32_t fx_z63_video_native_tone_parent(void);

#endif /* FENESTRA_Z63_VIDEO_NATIVE_PAGES_H */
