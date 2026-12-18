#ifndef FENESTRA_Z63_SDK_H
#define FENESTRA_Z63_SDK_H

#include "fenestra_platform.h"

#define FX_Z63_SDK_CAPS (FX_SDK_QUERY | FX_SDK_MEMORY | FX_SDK_MENU | FX_SDK_BINDING | FX_SDK_FILES)
const FxPlatform *fx_z63_sdk_platform(void);

#endif
