#ifndef FENESTRA_Z63_SDK_CARD_CONFIG_H
#define FENESTRA_Z63_SDK_CARD_CONFIG_H

#include <stdint.h>
#include "fenestra_platform.h"
#include "fenestra_z63_sdk.h"

/*
 * camera.card.config v1: bounded Read/Write of one 248-byte record, either
 * A:\FENESTRA\LUT.CFG or the calling module's own A:\FENESTRA\P_<ID>.CFG.
 * The path is an enum; no generic card write path is opened. Requires APP_READY, a mounted card and an idle
 * recorder, and verifies every write by reading the record back. The store
 * uses the same fx_z63_cfg_store journal path and step diagnostics as the
 * legacy LUT save.
 */
FxResult z63_svc_card_config_resource(uint32_t op, FxPlatformOwner *owner,
                                      uint64_t token,
                                      const FxServiceRequest *q,
                                      FxServiceReply *a);

#endif
