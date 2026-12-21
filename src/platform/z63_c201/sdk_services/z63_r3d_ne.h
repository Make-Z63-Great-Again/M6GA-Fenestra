#ifndef FENESTRA_Z63_SDK_R3D_NE_H
#define FENESTRA_Z63_SDK_R3D_NE_H

#include "fenestra.h"
#include "fenestra_platform.h"

/*
 * camera.video.r3d_ne v1 primitives. The WLM owns revision, observation
 * planning, retries, menu and card config; Port owns only the bounded native
 * selector/patch operations needed by the privileged R3D hooks.
 */
#define FX_Z63_R3D_NE_BINDING "camera.video.r3d_ne"
#define FX_Z63_R3D_NE_VERSION 1u
#define FX_Z63_R3D_NE_FILE_TYPE_KEY UINT32_C(0x06000f06)
#define FX_Z63_R3D_NE_FILE_TYPE_NRAW 6u
#define FX_Z63_R3D_NE_FILE_TYPE_NEV 7u
#define FX_Z63_R3D_NE_FLAG_BUSY UINT32_C(1)
#define FX_Z63_R3D_NE_FLAG_READY UINT32_C(2)
enum { FX_Z63_R3D_NE_STATUS=0u,FX_Z63_R3D_NE_SET=1u,FX_Z63_R3D_NE_CLEAR=2u };
typedef struct {
    uint32_t revision,state,enabled,mode_id,last_result,flags;
} FxZ63R3dNeStatus;
typedef struct {
    uint32_t expected_revision,enabled,mode_selector,flags;
} FxZ63R3dNeSet;
_Static_assert(sizeof(FxZ63R3dNeStatus)==24u,"Z63 R3D status ABI");
_Static_assert(sizeof(FxZ63R3dNeSet)==16u,"Z63 R3D set ABI");
FxResult z63_svc_r3d_ne_resource(uint32_t op, FxPlatformOwner *owner,
                                 uint64_t token, uint64_t *cookie,
                                 const FxServiceRequest *request,
                                 FxServiceReply *reply);

#endif
