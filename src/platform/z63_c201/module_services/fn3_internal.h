/* Internal cross-TU interface for camera.controls.fn3 v1 module service. */
#ifndef FX_Z63_FN3_INTERNAL_H
#define FX_Z63_FN3_INTERNAL_H

#include "services.h"
#include "firmware.h"
#include "fn3_addrs.h"
#include "port_fn3.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

typedef struct {
    uint32_t va;
    uint32_t stock;
    uint32_t target;
} FxZ63Fn3Site;

#ifdef FX_CARD_PORT_INPUTS
FxResult fxi_fn3_check_report(const FxZ63Fn3Ops *ops, uint32_t ops_set);
FxResult fxi_fn3_assign(const FxZ63Fn3Ops *ops, uint32_t ops_set, uint32_t slot,
                       uint32_t index, FxZ63Fn3SaveDiag *diag, FxServiceReply *a);
#endif

#define FN3_SAVED_WORDS 32u
#define FN3_LOCK_TRIES  200000u

__attribute__((visibility("hidden"))) int fxi_fn3_read_address_ok(uint64_t va, uint32_t bytes);
__attribute__((visibility("hidden"))) uint32_t fxi_fn3_report_size(void);
__attribute__((visibility("hidden"))) const uint8_t *fxi_fn3_report_bytes(void);
__attribute__((visibility("hidden"))) int fxi_fn3_app_ready(const FxZ63Fn3Ops *ops, uint32_t ops_set);
__attribute__((visibility("hidden"))) int fxi_fn3_code_writable(const FxZ63Fn3Ops *ops, uint32_t ops_set,
                                                                uint64_t va, uint32_t bytes);
__attribute__((visibility("hidden"))) FxResult fxi_fn3_code_write(const FxZ63Fn3Ops *ops, uint32_t ops_set,
                                                                  uint64_t va, const void *data, uint32_t bytes);

__attribute__((visibility("hidden"))) FxResult fxi_fn3_op_read_words(const FxServiceRequest *q, FxServiceReply *a);
__attribute__((visibility("hidden"))) FxResult fxi_fn3_op_code_writable(const FxZ63Fn3Ops *ops, uint32_t ops_set,
                                                                        const FxServiceRequest *q, FxServiceReply *a);
__attribute__((visibility("hidden"))) FxResult fxi_fn3_op_set_report(_Atomic uint32_t report_slot[2],
                                                                     const FxServiceRequest *q);
__attribute__((visibility("hidden"))) FxResult fxi_fn3_op_cfg_load(const FxZ63Fn3Ops *ops, uint32_t ops_set,
                                                                   const FxServiceRequest *q, FxServiceReply *a);
__attribute__((visibility("hidden"))) FxResult fxi_fn3_op_cfg_store(const FxZ63Fn3Ops *ops, uint32_t ops_set,
                                                                    FxZ63Fn3SaveDiag *save_diag,
                                                                    const FxServiceRequest *q);
__attribute__((visibility("hidden"))) FxResult fxi_fn3_restore_settings(const FxZ63Fn3Ops *ops, uint32_t ops_set);
__attribute__((visibility("hidden"))) int fxi_fn3_settings_held(void);
__attribute__((visibility("hidden"))) FxResult fxi_fn3_op_settings_get(const FxZ63Fn3Ops *ops, uint32_t ops_set,
                                                                       const FxServiceRequest *q, FxServiceReply *a);
__attribute__((visibility("hidden"))) FxResult fxi_fn3_op_settings_set(const FxZ63Fn3Ops *ops, uint32_t ops_set,
                                                                       const FxServiceRequest *q);
__attribute__((visibility("hidden"))) FxResult fxi_fn3_op_publish_status(FxZ63Fn3Status *status_out,
                                                                         FxZ63Fn3SaveDiag *save_diag,
                                                                         const FxServiceRequest *q);
__attribute__((visibility("hidden"))) FxResult fxi_fn3_op_block_state(const FxServiceRequest *q, FxServiceReply *a);
__attribute__((visibility("hidden"))) FxResult fxi_fn3_op_report_state(const FxServiceRequest *q, FxServiceReply *a);

#endif
