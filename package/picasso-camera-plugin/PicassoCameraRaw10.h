// SPDX-License-Identifier: BSD-2-Clause-Patent
// Pure C11 MIPI RAW10 -> NV12 (420f) SoftISP with Chromatix7 LSC/AWB/CCM and AE/AWB loop.
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct PicassoSoftIspAeState {
    uint32_t exposureLines;
    uint32_t gainQ8;
    uint32_t minExp;
    uint32_t maxExp;
    uint32_t minGainQ8;
    uint32_t maxGainQ8;
    uint32_t avgLuma;
    uint32_t rGainQ8;
    uint32_t bGainQ8;
};

void picasso_softisp_init_ae(struct PicassoSoftIspAeState *ae, uint32_t sensorId);

int picasso_softisp_raw10_to_nv12(
    const uint8_t *raw10, uint32_t rawW, uint32_t rawH, uint32_t rawStride,
    uint32_t bayerOrder, uint32_t sensorId,
    uint8_t *outY, uint32_t outYStride, uint8_t *outUV, uint32_t outUVStride,
    uint32_t outW, uint32_t outH, struct PicassoSoftIspAeState *ae);

#ifdef __cplusplus
}
#endif
