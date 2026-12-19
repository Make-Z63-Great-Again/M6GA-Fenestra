#ifndef Z63_FENESTRA_ADAPTER_H
#define Z63_FENESTRA_ADAPTER_H

#include "../../core/extension_gate/z63_extension_gate.h"
#include "zh_font_loader.h"

#ifdef __cplusplus
extern "C" {
#endif

#define Z63_FENESTRA_FONT_PATH "A:\\FENESTRA\\FONTS\\ZH_CN.HIF"

/*
 * Thin boundary to the Fenestra C2.01 Port. The Port owns verified stock menu
 * profiles, native menu construction/publishing, provider routing, and menu
 * library persistence. This adapter owns the total-switch policy and default
 * MiSans font activation.
 */
typedef struct z63_fenestra_host {
    void *ctx;
    int (*feature_arm)(void *ctx, const z63_extension_desc_t *desc);
    int (*feature_rollback)(void *ctx, const z63_extension_desc_t *desc);
    int (*feature_reset)(void *ctx, const z63_extension_desc_t *desc);
    int (*menu_register)(void *ctx, const z63_extension_desc_t *desc,
                         void **out_handle);
    int (*menu_show)(void *ctx, void *handle, int visible);
    int (*menu_unregister)(void *ctx, void *handle);
    int (*menu_event)(void *ctx, void *handle, uint32_t event, uint32_t value);
    int (*state_load)(void *ctx, int *out_master_on, uint32_t *out_enabled_mask);
    int (*state_save)(void *ctx, int master_on, uint32_t enabled_mask);
} z63_fenestra_host_t;

typedef struct z63_fenestra_adapter {
    z63_extension_gate_t gate;
    z63_fenestra_host_t host;
    const struct z63_font_ops *font;
    const char *font_path;
    int initialized;
    int font_armed;
    int font_last_result;
    int init_result;
    int last_result;
} z63_fenestra_adapter_t;

int z63_fenestra_adapter_init(z63_fenestra_adapter_t *adapter,
                              const z63_fenestra_host_t *host,
                              const struct z63_font_ops *font,
                              const char *font_path);

/*
 * First boot defaults the total switch to on, which auto-enables MiSans
 * ZH_CN.HIF. A saved off state keeps both rows and font on stock. Runtime
 * feature/font failures are recorded in the masks/status and never abort boot.
 */
int z63_fenestra_adapter_boot(z63_fenestra_adapter_t *adapter);
int z63_fenestra_adapter_set_master(z63_fenestra_adapter_t *adapter, int on);
int z63_fenestra_adapter_set_feature(z63_fenestra_adapter_t *adapter,
                                     uint32_t id_code, int on);
int z63_fenestra_adapter_restore_factory(z63_fenestra_adapter_t *adapter);
int z63_fenestra_adapter_dispatch(z63_fenestra_adapter_t *adapter,
                                  void *row_handle, uint32_t event,
                                  uint32_t value);
int z63_fenestra_adapter_feature_allowed(const z63_fenestra_adapter_t *adapter,
                                         const char *id);
int z63_fenestra_adapter_feature_enabled(const z63_fenestra_adapter_t *adapter,
                                         uint32_t id_code);

#ifdef __cplusplus
}
#endif

#endif /* Z63_FENESTRA_ADAPTER_H */
