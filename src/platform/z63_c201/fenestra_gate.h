#ifndef FENESTRA_Z63_FENESTRA_GATE_H
#define FENESTRA_Z63_FENESTRA_GATE_H

#include "port.h"

int fx_z63_fenestra_gate_boot(FxZ63PortState *port);
int fx_z63_fenestra_gate_boot_defer_font(FxZ63PortState *port);
void fx_z63_font_boot_if_attached(FxZ63PortState *port);
void fx_z63_font_boot_request(FxZ63PortState *port);
int fx_z63_fenestra_gate_persist_pending(FxZ63PortState *port);
/* Schedule GATE.CFG persistence from the settings worker without doing card I/O
 * on the UI thread. Safe before and after APP_READY. */
void fx_z63_fenestra_gate_mark_dirty(FxZ63PortState *port);
void fx_z63_fenestra_gate_verify(FxZ63PortState *port);
int fx_z63_fenestra_gate_r3d_retry(FxZ63PortState *port);
int fx_z63_fenestra_gate_r3d_clear(FxZ63PortState *port);
int fx_z63_fenestra_gate_r3d_restore(FxZ63PortState *port);
int fx_z63_fenestra_gate_set_master(FxZ63PortState *port, int on);
int fx_z63_fenestra_gate_set_feature(FxZ63PortState *port, uint32_t id_code, int on);
int fx_z63_fenestra_gate_feature_enabled(const FxZ63PortState *port, uint32_t id_code);
int fx_z63_fenestra_gate_restore_factory(FxZ63PortState *port);
/* A plugin was unloaded while its switch stays on (present = 0), or is back
 * (present = 1): undoes or repeats the native part. The switch is not changed. */
void fx_z63_fenestra_gate_module(FxZ63PortState *port, uint32_t id_code, int present);
int fx_z63_fenestra_gate_dispatch(FxZ63PortState *port, void *row_handle,
                                  uint32_t event, uint32_t value);
int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id);

#endif
