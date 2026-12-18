// SPDX-License-Identifier: BSD-2-Clause-Patent
// Diagnostic CLI for AppleH13CamIn (info, flash, and RAW10 + SoftISP capture).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "PicassoCameraClient.h"
#include "PicassoCameraRaw10.h"

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s --info | --flash <mode> <ma> <ms> | --stream <sensorId> <frames> [--colorbar]\n", argv[0]);
        return 2;
    }

    struct PicassoCamClient cli;
    const uint32_t connType = strcmp(argv[1], "--stream") == 0 ? kPicassoCameraConnectCamera : kPicassoCameraConnectControl;
    int rc = picasso_cam_client_open(&cli, connType);
    if (rc) {
        fprintf(stderr, "open AppleH13CamIn failed: %d\n", rc);
        return 1;
    }

    if (strcmp(argv[1], "--info") == 0) {
        struct PicassoCameraInfoResp info;
        struct PicassoCameraStatusResp st;
        rc = picasso_cam_client_get_info(&cli, &info);
        if (!rc) rc = picasso_cam_client_get_status(&cli, &st);
        if (!rc) {
            printf("abi=%u sensors=%u camss=%u flash=%u (torchMax=%u flashMax=%u)\n",
                   info.abiVersion, info.sensorCount, info.camssReady, info.flashReady,
                   info.flashMaxTorchMa, info.flashMaxFlashMa);
            for (uint32_t i = 0; i < info.sensorCount && i < kPicassoSensorCount; ++i) {
                const struct PicassoCameraSensorInfo *s = &info.sensors[i];
                printf("  sensor[%u]: %ux%u stride=%u bayer=%u af=%u\n",
                       s->sensorId, s->width, s->height, s->rawStride, s->bayerOrder, s->hasAf);
            }
            printf("status: active=%u sensor=%u fmode=%u fma=%u fhot=%u cap=%u drop=%u err=%u last=%d\n",
                   st.active, st.activeSensor, st.flashMode, st.flashCurrentMa,
                   st.flashOverheated, st.framesCaptured, st.framesDropped, st.errorCount, st.lastError);
        }
    } else if (strcmp(argv[1], "--flash") == 0 && argc >= 5) {
        uint32_t mode = (uint32_t)strtoul(argv[2], NULL, 0);
        uint32_t ma = (uint32_t)strtoul(argv[3], NULL, 0);
        uint32_t ms = (uint32_t)strtoul(argv[4], NULL, 0);
        struct PicassoCameraFlashResp rp;
        rc = picasso_cam_client_set_flash(&cli, mode, ma, ms, &rp);
        printf("flash rc=%d mode=%u ma=%u hot=%u\n", rc, rp.mode, rp.currentMa, rp.overheated);
    } else if (strcmp(argv[1], "--stream") == 0 && argc >= 4) {
        uint32_t sid = (uint32_t)strtoul(argv[2], NULL, 0);
        uint32_t n = (uint32_t)strtoul(argv[3], NULL, 0);
        uint32_t flags = (argc >= 5 && strcmp(argv[4], "--colorbar") == 0) ? 1u : 0u;
        struct PicassoCameraStartReq rq = {sid, 0u, 0u, 30u, kPicassoCameraMaxRingSlots, flags};
        struct PicassoCameraStartResp sr;
        rc = picasso_cam_client_start_stream(&cli, &rq, &sr);
        printf("start rc=%d %ux%u stride=%u ring=%llu\n", rc, sr.width, sr.height, sr.stride, (unsigned long long)cli.ringBytes);
        if (!rc) {
            const uint32_t ow = 1280u, oh = 960u;
            uint8_t *y = (uint8_t *)malloc((size_t)ow * oh);
            uint8_t *uv = (uint8_t *)malloc((size_t)ow * (oh / 2u));
            struct PicassoSoftIspAeState ae;
            picasso_softisp_init_ae(&ae, sid);
            for (uint32_t i = 0; i < n && y && uv; ++i) {
                struct PicassoCameraDequeueReq dr = {1000u, 0u};
                struct PicassoCameraDequeueResp dp;
                rc = picasso_cam_client_dequeue_frame(&cli, &dr, &dp);
                if (rc || !dp.hasFrame) {
                    printf("  frame %u timeout/err rc=%d\n", i, rc);
                    continue;
                }
                const uint8_t *raw = (const uint8_t *)(uintptr_t)(cli.ringAddress + dp.slotOffset);
                picasso_softisp_raw10_to_nv12(raw, dp.width, dp.height, dp.stride, sr.bayerOrder,
                                              sid, y, ow, uv, ow, ow, oh, &ae);
                printf("  frame %u seq=%u slot=%u avgY=%u\n", i, dp.frameSeq, dp.slotIndex, ae.avgLuma);
                (void)picasso_cam_client_release_frame(&cli, dp.slotIndex);
            }
            free(y);
            free(uv);
            (void)picasso_cam_client_stop_stream(&cli);
        }
    } else {
        rc = 2;
    }

    picasso_cam_client_close(&cli);
    return rc ? 1 : 0;
}
