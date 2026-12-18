// SPDX-License-Identifier: BSD-2-Clause-Patent
// Userspace IOKit client for AppleH13CamIn (SM7250 picasso).
#pragma once
#include <stdint.h>
#include "PicassoCameraTransport.h"

#ifdef __cplusplus
extern "C" {
#endif

struct PicassoCamClient {
    uint32_t service;
    uint32_t connect;
    uint32_t connectType;
    uint32_t reserved;
    uint64_t ringAddress;
    uint64_t ringBytes;
};

int picasso_cam_client_open(struct PicassoCamClient *c, uint32_t connectType);
void picasso_cam_client_close(struct PicassoCamClient *c);

int picasso_cam_client_get_info(struct PicassoCamClient *c, struct PicassoCameraInfoResp *out);
int picasso_cam_client_get_status(struct PicassoCamClient *c, struct PicassoCameraStatusResp *out);

int picasso_cam_client_start_stream(struct PicassoCamClient *c, const struct PicassoCameraStartReq *req,
                                    struct PicassoCameraStartResp *resp);
int picasso_cam_client_stop_stream(struct PicassoCamClient *c);
int picasso_cam_client_dequeue_frame(struct PicassoCamClient *c, const struct PicassoCameraDequeueReq *req,
                                     struct PicassoCameraDequeueResp *resp);
int picasso_cam_client_release_frame(struct PicassoCamClient *c, uint32_t slotIndex);

int picasso_cam_client_set_ae(struct PicassoCamClient *c, uint32_t exposureLines, uint32_t gainQ8);
int picasso_cam_client_set_focus(struct PicassoCamClient *c, uint32_t vcmPos);
int picasso_cam_client_set_flash(struct PicassoCamClient *c, uint32_t mode, uint32_t totalMa,
                                 uint32_t durationMs, struct PicassoCameraFlashResp *resp);
int picasso_cam_client_get_flash_status(struct PicassoCamClient *c, struct PicassoCameraFlashResp *resp);
int picasso_cam_client_trace(struct PicassoCamClient *c, uint32_t stage, uint32_t arg0,
                             uint32_t arg1, uint32_t arg2, const char *tag);

#ifdef __cplusplus
}
#endif
