// SPDX-License-Identifier: BSD-2-Clause-Patent
// Internal kernel interface between AppleH13CamIn service and SM7250 CAMSS backend.
#pragma once
#include <IOKit/IOMemoryDescriptor.h>
#include "PicassoCameraTransport.h"

struct PicassoCameraBackendOps {
    int (*isReady)(void);
    int (*startStream)(const PicassoCameraStartReq *, PicassoCameraStartResp *, IOMemoryDescriptor **ringDescOut);
    int (*stopStream)(void);
    int (*dequeueFrame)(const PicassoCameraDequeueReq *, PicassoCameraDequeueResp *);
    int (*releaseFrame)(uint32_t slotIndex);
    int (*setAe)(uint32_t exposureLines, uint32_t gainQ8);
    int (*setFocus)(uint32_t vcmPos);
    void (*getStats)(uint32_t *framesCaptured, uint32_t *framesDropped, uint32_t *irqCount, uint32_t *errorCount, int32_t *lastError);
};

#ifdef __cplusplus
extern "C" {
#endif
void picasso_camera_register_backend(const PicassoCameraBackendOps *ops);
#ifdef __cplusplus
}
#endif
