// SPDX-License-Identifier: BSD-2-Clause-Patent
// Userspace IOKit wrapper for AppleH13CamInUserClient.
#include "PicassoCameraClient.h"
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <mach/mach.h>
#include <string.h>

static int call_struct(struct PicassoCamClient *c, uint32_t sel,
                       const void *inBuf, size_t inSz, void *outBuf, size_t outSz) {
    if (!c || !c->connect) return KERN_INVALID_ARGUMENT;
    size_t actualOut = outSz;
    return (int)IOConnectCallStructMethod(c->connect, sel, inBuf, inSz, outBuf, outSz ? &actualOut : NULL);
}

int picasso_cam_client_open(struct PicassoCamClient *c, uint32_t connectType) {
    if (!c) return KERN_INVALID_ARGUMENT;
    memset(c, 0, sizeof(*c));
    CFMutableDictionaryRef match = IOServiceMatching(kPicassoCameraServiceName);
    if (!match) return KERN_FAILURE;
    io_service_t svc = IOServiceGetMatchingService(0u, match);
    if (!svc) return KERN_NOT_FOUND;

    io_connect_t conn = 0;
    kern_return_t kr = IOServiceOpen(svc, mach_task_self(), connectType, &conn);
    if (kr != KERN_SUCCESS || !conn) {
        IOObjectRelease(svc);
        return (int)(kr ? kr : KERN_FAILURE);
    }
    c->service = svc;
    c->connect = conn;
    c->connectType = connectType;
    return 0;
}

void picasso_cam_client_close(struct PicassoCamClient *c) {
    if (!c) return;
    if (c->connect && c->ringAddress) {
        (void)IOConnectUnmapMemory64(c->connect, kPicassoCameraMemRing, mach_task_self(), c->ringAddress);
        c->ringAddress = 0;
        c->ringBytes = 0;
    }
    if (c->connect) {
        (void)IOServiceClose(c->connect);
        c->connect = 0;
    }
    if (c->service) {
        IOObjectRelease(c->service);
        c->service = 0;
    }
}

int picasso_cam_client_get_info(struct PicassoCamClient *c, struct PicassoCameraInfoResp *out) {
    if (!out) return KERN_INVALID_ARGUMENT;
    return call_struct(c, kPicassoCamSelGetInfo, NULL, 0, out, sizeof(*out));
}

int picasso_cam_client_get_status(struct PicassoCamClient *c, struct PicassoCameraStatusResp *out) {
    if (!out) return KERN_INVALID_ARGUMENT;
    return call_struct(c, kPicassoCamSelGetStatus, NULL, 0, out, sizeof(*out));
}

int picasso_cam_client_start_stream(struct PicassoCamClient *c, const struct PicassoCameraStartReq *req,
                                    struct PicassoCameraStartResp *resp) {
    if (!c || !req || !resp) return KERN_INVALID_ARGUMENT;
    if (c->ringAddress) {
        (void)IOConnectUnmapMemory64(c->connect, kPicassoCameraMemRing, mach_task_self(), c->ringAddress);
        c->ringAddress = 0;
        c->ringBytes = 0;
    }
    int kr = call_struct(c, kPicassoCamSelStartStream, req, sizeof(*req), resp, sizeof(*resp));
    if (kr || resp->status) return kr ? kr : resp->status;

    mach_vm_address_t addr = 0;
    mach_vm_size_t sz = 0;
    kr = (int)IOConnectMapMemory64(c->connect, kPicassoCameraMemRing, mach_task_self(), &addr, &sz, kIOMapAnywhere);
    if (kr || !addr) {
        (void)call_struct(c, kPicassoCamSelStopStream, NULL, 0, NULL, 0);
        return kr ? kr : KERN_MEMORY_ERROR;
    }
    c->ringAddress = (uint64_t)addr;
    c->ringBytes = (uint64_t)sz;
    return 0;
}

int picasso_cam_client_stop_stream(struct PicassoCamClient *c) {
    if (!c || !c->connect) return KERN_INVALID_ARGUMENT;
    if (c->ringAddress) {
        (void)IOConnectUnmapMemory64(c->connect, kPicassoCameraMemRing, mach_task_self(), c->ringAddress);
        c->ringAddress = 0;
        c->ringBytes = 0;
    }
    return call_struct(c, kPicassoCamSelStopStream, NULL, 0, NULL, 0);
}

int picasso_cam_client_dequeue_frame(struct PicassoCamClient *c, const struct PicassoCameraDequeueReq *req,
                                     struct PicassoCameraDequeueResp *resp) {
    if (!req || !resp) return KERN_INVALID_ARGUMENT;
    return call_struct(c, kPicassoCamSelDequeueFrame, req, sizeof(*req), resp, sizeof(*resp));
}

int picasso_cam_client_release_frame(struct PicassoCamClient *c, uint32_t slotIndex) {
    struct PicassoCameraReleaseReq req = {.slotIndex = slotIndex, .flags = 0u};
    return call_struct(c, kPicassoCamSelReleaseFrame, &req, sizeof(req), NULL, 0);
}

int picasso_cam_client_set_ae(struct PicassoCamClient *c, uint32_t exposureLines, uint32_t gainQ8) {
    struct PicassoCameraAeReq req = {.exposureLines = exposureLines, .gainQ8 = gainQ8};
    return call_struct(c, kPicassoCamSelSetAe, &req, sizeof(req), NULL, 0);
}

int picasso_cam_client_set_focus(struct PicassoCamClient *c, uint32_t vcmPos) {
    struct PicassoCameraFocusReq req = {.vcmPos = vcmPos, .flags = 0u};
    return call_struct(c, kPicassoCamSelSetFocus, &req, sizeof(req), NULL, 0);
}

int picasso_cam_client_set_flash(struct PicassoCamClient *c, uint32_t mode, uint32_t totalMa,
                                 uint32_t durationMs, struct PicassoCameraFlashResp *resp) {
    struct PicassoCameraFlashReq req = {.mode = mode, .totalMa = totalMa, .durationMs = durationMs, .flags = 0u};
    struct PicassoCameraFlashResp tmp = {0};
    struct PicassoCameraFlashResp *out = resp ? resp : &tmp;
    int kr = call_struct(c, kPicassoCamSelSetFlash, &req, sizeof(req), out, sizeof(*out));
    return kr ? kr : out->status;
}

int picasso_cam_client_get_flash_status(struct PicassoCamClient *c, struct PicassoCameraFlashResp *resp) {
    if (!resp) return KERN_INVALID_ARGUMENT;
    return call_struct(c, kPicassoCamSelGetFlashStatus, NULL, 0, resp, sizeof(*resp));
}

int picasso_cam_client_trace(struct PicassoCamClient *c, uint32_t stage, uint32_t arg0,
                             uint32_t arg1, uint32_t arg2, const char *tag) {
    struct PicassoCameraTraceReq req;
    memset(&req, 0, sizeof(req));
    req.stage = stage;
    req.arg0 = arg0;
    req.arg1 = arg1;
    req.arg2 = arg2;
    if (tag) {
        size_t len = strlen(tag);
        if (len > 31u) len = 31u;
        memcpy(req.tag, tag, len);
    }
    return call_struct(c, kPicassoCamSelTrace, &req, sizeof(req), NULL, 0);
}
