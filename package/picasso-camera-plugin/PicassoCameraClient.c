// SPDX-License-Identifier: BSD-2-Clause-Patent
// Userspace IOKit wrapper for AppleH13CamInUserClient (dynamically resolves IOKit.framework).
#include "PicassoCameraClient.h"
#include <CoreFoundation/CoreFoundation.h>
#include <dlfcn.h>
#include <mach/mach.h>
#include <pthread.h>
#include <string.h>

typedef uint32_t picasso_io_object_t;
typedef picasso_io_object_t picasso_io_service_t;
typedef picasso_io_object_t picasso_io_connect_t;

#ifndef kIOMapAnywhere
#define kIOMapAnywhere 0x00000001u
#endif
#ifndef KERN_NOT_FOUND
#define KERN_NOT_FOUND 4
#endif

static pthread_once_t gIokitOnce = PTHREAD_ONCE_INIT;
static CFMutableDictionaryRef (*pIOServiceMatching)(const char *name);
static picasso_io_service_t (*pIOServiceGetMatchingService)(mach_port_t mainPort, CFDictionaryRef matching);
static kern_return_t (*pIOServiceOpen)(picasso_io_service_t service, task_port_t owningTask,
                                       uint32_t type, picasso_io_connect_t *connect);
static kern_return_t (*pIOServiceClose)(picasso_io_connect_t connect);
static kern_return_t (*pIOObjectRelease)(picasso_io_object_t object);
static kern_return_t (*pIOConnectCallStructMethod)(picasso_io_connect_t connection, uint32_t selector,
                                                   const void *inputStruct, size_t inputStructCnt,
                                                   void *outputStruct, size_t *outputStructCnt);
static kern_return_t (*pIOConnectMapMemory64)(picasso_io_connect_t connect, uint32_t memoryType,
                                               task_port_t intoTask, mach_vm_address_t *atAddress,
                                               mach_vm_size_t *ofSize, uint32_t options);
static kern_return_t (*pIOConnectUnmapMemory64)(picasso_io_connect_t connect, uint32_t memoryType,
                                                 task_port_t fromTask, mach_vm_address_t address);

static void resolve_iokit(void) {
    void *h = dlopen("/System/Library/Frameworks/IOKit.framework/IOKit", RTLD_LAZY | RTLD_LOCAL);
    if (!h) {
        h = RTLD_DEFAULT;
    }
    pIOServiceMatching = (CFMutableDictionaryRef (*)(const char *))dlsym(h, "IOServiceMatching");
    pIOServiceGetMatchingService =
        (picasso_io_service_t (*)(mach_port_t, CFDictionaryRef))dlsym(h, "IOServiceGetMatchingService");
    pIOServiceOpen = (kern_return_t (*)(picasso_io_service_t, task_port_t, uint32_t, picasso_io_connect_t *))
        dlsym(h, "IOServiceOpen");
    pIOServiceClose = (kern_return_t (*)(picasso_io_connect_t))dlsym(h, "IOServiceClose");
    pIOObjectRelease = (kern_return_t (*)(picasso_io_object_t))dlsym(h, "IOObjectRelease");
    pIOConnectCallStructMethod =
        (kern_return_t (*)(picasso_io_connect_t, uint32_t, const void *, size_t, void *, size_t *))
            dlsym(h, "IOConnectCallStructMethod");
    pIOConnectMapMemory64 =
        (kern_return_t (*)(picasso_io_connect_t, uint32_t, task_port_t, mach_vm_address_t *, mach_vm_size_t *, uint32_t))
            dlsym(h, "IOConnectMapMemory64");
    pIOConnectUnmapMemory64 =
        (kern_return_t (*)(picasso_io_connect_t, uint32_t, task_port_t, mach_vm_address_t))
            dlsym(h, "IOConnectUnmapMemory64");
}

static int ensure_iokit(void) {
    (void)pthread_once(&gIokitOnce, resolve_iokit);
    return (pIOServiceMatching && pIOServiceGetMatchingService && pIOServiceOpen && pIOServiceClose &&
            pIOObjectRelease && pIOConnectCallStructMethod && pIOConnectMapMemory64 && pIOConnectUnmapMemory64)
               ? 0
               : -1;
}

static int call_struct(struct PicassoCamClient *c, uint32_t sel,
                       const void *inBuf, size_t inSz, void *outBuf, size_t outSz) {
    if (!c || !c->connect || ensure_iokit() != 0) return KERN_INVALID_ARGUMENT;
    size_t actualOut = outSz;
    return (int)pIOConnectCallStructMethod(c->connect, sel, inBuf, inSz, outBuf, outSz ? &actualOut : NULL);
}

int picasso_cam_client_open(struct PicassoCamClient *c, uint32_t connectType) {
    if (!c) return KERN_INVALID_ARGUMENT;
    memset(c, 0, sizeof(*c));
    if (ensure_iokit() != 0) return KERN_FAILURE;
    CFMutableDictionaryRef match = pIOServiceMatching(kPicassoCameraServiceName);
    if (!match) return KERN_FAILURE;
    picasso_io_service_t svc = pIOServiceGetMatchingService(0u, match);
    if (!svc) return KERN_NOT_FOUND;

    picasso_io_connect_t conn = 0;
    kern_return_t kr = pIOServiceOpen(svc, mach_task_self(), connectType, &conn);
    if (kr != KERN_SUCCESS || !conn) {
        pIOObjectRelease(svc);
        return (int)(kr ? kr : KERN_FAILURE);
    }
    c->service = svc;
    c->connect = conn;
    c->connectType = connectType;
    return 0;
}

void picasso_cam_client_close(struct PicassoCamClient *c) {
    if (!c) return;
    if (ensure_iokit() == 0) {
        if (c->connect && c->ringAddress) {
            (void)pIOConnectUnmapMemory64(c->connect, kPicassoCameraMemRing, mach_task_self(), c->ringAddress);
            c->ringAddress = 0;
            c->ringBytes = 0;
        }
        if (c->connect) {
            (void)pIOServiceClose(c->connect);
            c->connect = 0;
        }
        if (c->service) {
            (void)pIOObjectRelease(c->service);
            c->service = 0;
        }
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
    if (!c || !req || !resp || ensure_iokit() != 0) return KERN_INVALID_ARGUMENT;
    if (c->ringAddress) {
        (void)pIOConnectUnmapMemory64(c->connect, kPicassoCameraMemRing, mach_task_self(), c->ringAddress);
        c->ringAddress = 0;
        c->ringBytes = 0;
    }
    int kr = call_struct(c, kPicassoCamSelStartStream, req, sizeof(*req), resp, sizeof(*resp));
    if (kr || resp->status) return kr ? kr : resp->status;

    mach_vm_address_t addr = 0;
    mach_vm_size_t sz = 0;
    kr = (int)pIOConnectMapMemory64(c->connect, kPicassoCameraMemRing, mach_task_self(), &addr, &sz, kIOMapAnywhere);
    if (kr || !addr) {
        (void)call_struct(c, kPicassoCamSelStopStream, NULL, 0, NULL, 0);
        return kr ? kr : KERN_MEMORY_ERROR;
    }
    c->ringAddress = (uint64_t)addr;
    c->ringBytes = (uint64_t)sz;
    return 0;
}

int picasso_cam_client_stop_stream(struct PicassoCamClient *c) {
    if (!c || !c->connect || ensure_iokit() != 0) return KERN_INVALID_ARGUMENT;
    if (c->ringAddress) {
        (void)pIOConnectUnmapMemory64(c->connect, kPicassoCameraMemRing, mach_task_self(), c->ringAddress);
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
