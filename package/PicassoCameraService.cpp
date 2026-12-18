// SPDX-License-Identifier: BSD-2-Clause-Patent
// AppleH13CamIn IOKit camera + PM8150L flash service for Redmi K30 5G (picasso).
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <libkern/c++/OSMetaClass.h>
#include <mach/kmod.h>
#include <pexpert/pexpert.h>
#include <sys/codesign.h>
#include <sys/errno.h>
#include <sys/proc.h>
#include <sys/sysctl.h>
#include <string.h>
#include "PicassoCameraRegs.h"
#include "PicassoCameraTransport.h"
#include "PicassoFlash.h"
#include "PicassoFlashCore.h"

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

extern "C" {
extern kmod_info_t g_kernel_kmod_info;
void picasso_camera_static_init(void) __asm__("__GLOBAL__sub_I_PicassoCameraService.cpp");
void picasso_camera_service_start(void);
void picasso_camera_register_backend(const PicassoCameraBackendOps *ops);
}

class AppleH13CamInUserClient;

namespace {

struct CameraServiceState {
    IOLock *lock = nullptr;
    uint32_t started = 0;
    uint32_t published = 0;
    const PicassoCameraBackendOps *ops = nullptr;
    AppleH13CamInUserClient *streamOwner = nullptr;
    AppleH13CamInUserClient *flashOwner = nullptr;
    IOMemoryDescriptor *ringDesc = nullptr;
    uint32_t active = 0;
    uint32_t activeSensor = 0;
    uint32_t traceLogs = 0;
};

CameraServiceState gCam;

const PicassoCameraBackendOps *currentOps() {
    return __atomic_load_n(&gCam.ops, __ATOMIC_ACQUIRE);
}

bool camssBackendReady() {
    const auto *ops = currentOps();
    return ops && ops->isReady && ops->isReady() != 0;
}

void fillSensorInfo(PicassoCameraSensorInfo *out, uint32_t sensorId) {
    uint32_t specIdx = picasso_camera::kCameraRearMain;
    uint32_t bayer = kPicassoBayerRggb;
    uint32_t minExp = 4u, maxExp = 3500u, minGain = 256u, maxGain = 4096u, hasAf = 1u;
    if (sensorId == kPicassoSensorRearUltraWide) {
        specIdx = picasso_camera::kCameraRearUltraWide;
        bayer = kPicassoBayerBggr;
        maxExp = 2500u;
        maxGain = 3968u;
        hasAf = 0u;
    } else if (sensorId == kPicassoSensorFront) {
        specIdx = picasso_camera::kCameraFront;
        bayer = kPicassoBayerGrbg;
        maxExp = 2000u;
        maxGain = 4096u;
        hasAf = 0u;
    }
    const auto &spec = picasso_camera::kSensorSpecs[specIdx];
    out->sensorId = sensorId;
    out->width = spec.active_width;
    out->height = spec.active_height;
    out->rawStride = spec.rdi_stride;
    out->rawBpp = 10u;
    out->bayerOrder = bayer;
    out->flags = spec.is_cphy ? 1u : 0u;
    out->maxFps = 30u;
    out->minExposureLines = minExp;
    out->maxExposureLines = maxExp;
    out->minGainQ8 = minGain;
    out->maxGainQ8 = maxGain;
    out->hasAf = hasAf;
}

void fillStatus(PicassoCameraStatusResp *st) {
    bzero(st, sizeof(*st));
    st->abiVersion = kPicassoCameraAbiVersion;
    st->camssReady = camssBackendReady() ? 1u : 0u;
    if (gCam.lock) {
        IOLockLock(gCam.lock);
        st->active = gCam.active;
        st->activeSensor = gCam.activeSensor;
        IOLockUnlock(gCam.lock);
    }
    (void)picasso_flash_status(&st->flashMode, &st->flashCurrentMa, &st->flashOverheated);
    const auto *ops = currentOps();
    if (ops && ops->getStats) {
        ops->getStats(&st->framesCaptured, &st->framesDropped,
                      &st->irqCount, &st->errorCount, &st->lastError);
    }
}

int cameraStatsSysctl SYSCTL_HANDLER_ARGS {
#pragma unused(oidp, arg1, arg2)
    if (req->newptr) return EPERM;
    PicassoCameraStatusResp st {};
    fillStatus(&st);
    uint32_t fMode = 0, fMa = 0, fHot = 0;
    bool flashReady = picasso_flash_status(&fMode, &fMa, &fHot);
    char buf[256];
    int len = snprintf(buf, sizeof(buf),
        "pub=%u camss=%u flash=%u fmode=%u fma=%u fhot=%u active=%u sensor=%u cap=%u drop=%u irq=%u err=%u last=%d",
        gCam.published, st.camssReady, flashReady ? 1u : 0u,
        fMode, fMa, fHot, st.active, st.activeSensor,
        st.framesCaptured, st.framesDropped, st.irqCount, st.errorCount, st.lastError);
    if (len < 0) return EINVAL;
    size_t outLen = size_t(len) < sizeof(buf) ? size_t(len) + 1u : sizeof(buf);
    return SYSCTL_OUT(req, buf, outLen);
}
SYSCTL_OID_MANUAL(_kern, OID_AUTO, camera_stats, CTLTYPE_STRING | CTLFLAG_RD | CTLFLAG_LOCKED,
                  NULL, 0, cameraStatsSysctl, "A", "Qualcomm SM7250 camera and flash status");

}  // namespace

class AppleH13CamIn : public IOService {
    OSDeclareDefaultStructors(AppleH13CamIn)
public:
    bool start(IOService *provider) override {
        if (!IOService::start(provider)) return false;
        if (!setProperty("IOUserClientClass", kPicassoCameraUserClientClass) ||
            !setProperty("NativeSandboxGrantProcess",
                "mediaserverd,SpringBoard,Camera,backboardd,coremediaiod,cameratest") ||
            !setProperty("PicassoCameraABIVersion", uint64_t(kPicassoCameraAbiVersion), 32)) {
            return false;
        }
        registerService();
        return true;
    }
};
OSDefineMetaClassAndStructors(AppleH13CamIn, IOService)

class AppleH13CamInUserClient : public IOUserClient {
    OSDeclareDefaultStructors(AppleH13CamInUserClient)
    uint32_t connType = 0;
    bool closed = false;
    bool ownsStream = false;

    void releaseOwnershipLocked(const char *reason) {
        if (gCam.flashOwner == this) {
            gCam.flashOwner = nullptr;
            (void)picasso_flash_set(picasso_flash::kOff, 0u, 0u);
            IOLog("PICASSO_CAM flash auto-off (%s)\n", reason);
        }
        if (ownsStream || gCam.streamOwner == this) {
            ownsStream = false;
            if (gCam.streamOwner == this) {
                gCam.streamOwner = nullptr;
                gCam.active = 0;
                OSSafeReleaseNULL(gCam.ringDesc);
                const auto *ops = currentOps();
                if (ops && ops->stopStream) {
                    (void)ops->stopStream();
                }
                IOLog("PICASSO_CAM stream closed (%s)\n", reason);
            }
        }
    }

public:
    bool initWithTask(task_t task, void *security, UInt32 type, OSDictionary *props) override {
        if (type != kPicassoCameraConnectCamera && type != kPicassoCameraConnectControl) {
            return false;
        }
        IOReturn priv = clientHasPrivilege(task, kIOClientPrivilegeAdministrator);
        proc_t p = proc_self();
        bool plat = p && proc_task(p) == task && csproc_get_platform_binary(p);
        unsigned injectApps = 0;
        (void)PE_parse_boot_argn("picasso_inject_apps", &injectApps, sizeof(injectApps));
        if (p) proc_rele(p);
        if (priv != kIOReturnSuccess && !plat && injectApps != 1u) {
            return false;
        }
        connType = type;
        return IOUserClient::initWithTask(task, security, type, props);
    }

    bool start(IOService *provider) override {
        return OSDynamicCast(AppleH13CamIn, provider) && IOUserClient::start(provider);
    }

    IOReturn clientClose() override {
        if (gCam.lock) {
            IOLockLock(gCam.lock);
            closed = true;
            releaseOwnershipLocked("clientClose");
            IOLockUnlock(gCam.lock);
        }
        terminate();
        return kIOReturnSuccess;
    }

    IOReturn clientDied() override { return clientClose(); }

    void free() override {
        if (gCam.lock) {
            IOLockLock(gCam.lock);
            releaseOwnershipLocked("free");
            IOLockUnlock(gCam.lock);
        }
        IOUserClient::free();
    }

    IOReturn clientMemoryForType(UInt32 type, IOOptionBits *options, IOMemoryDescriptor **memory) override {
        if (!options || !memory) return kIOReturnBadArgument;
        *memory = nullptr;
        if (type != kPicassoCameraMemRing) return kIOReturnUnsupported;
        if (!gCam.lock) return kIOReturnNotReady;
        IOLockLock(gCam.lock);
        IOMemoryDescriptor *desc = nullptr;
        if (!closed && ownsStream && gCam.streamOwner == this) {
            desc = gCam.ringDesc;
        }
        if (desc) desc->retain();
        IOLockUnlock(gCam.lock);
        if (!desc) return kIOReturnNotReady;
        *memory = desc;
        *options = (*options & ~kIOMapCacheMask) | kIOMapDefaultCache;
        return kIOReturnSuccess;
    }

    IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *a,
                            IOExternalMethodDispatch *, OSObject *, void *) override {
        if (!a || a->scalarInputCount || a->scalarOutputCount ||
            a->structureInputDescriptor || a->structureOutputDescriptor || a->asyncWakePort) {
            return kIOReturnBadArgument;
        }
        if (!gCam.lock) return kIOReturnNotReady;

        if (selector == kPicassoCamSelGetInfo) {
            if (a->structureInputSize || !a->structureOutput ||
                a->structureOutputSize != sizeof(PicassoCameraInfoResp)) {
                return kIOReturnBadArgument;
            }
            auto *rp = static_cast<PicassoCameraInfoResp *>(a->structureOutput);
            bzero(rp, sizeof(*rp));
            rp->abiVersion = kPicassoCameraAbiVersion;
            rp->sensorCount = kPicassoSensorCount;
            rp->camssReady = camssBackendReady() ? 1u : 0u;
            rp->flashReady = picasso_flash_status(nullptr, nullptr, nullptr) ? 1u : 0u;
            rp->flashMaxTorchMa = picasso_flash::kMaxTorchMa;
            rp->flashMaxFlashMa = picasso_flash::kMaxFlashMa;
            for (uint32_t i = 0; i < kPicassoSensorCount; ++i) {
                fillSensorInfo(&rp->sensors[i], i);
            }
            return kIOReturnSuccess;
        }

        if (selector == kPicassoCamSelGetStatus) {
            if (a->structureInputSize || !a->structureOutput ||
                a->structureOutputSize != sizeof(PicassoCameraStatusResp)) {
                return kIOReturnBadArgument;
            }
            fillStatus(static_cast<PicassoCameraStatusResp *>(a->structureOutput));
            return kIOReturnSuccess;
        }

        if (selector == kPicassoCamSelGetFlashStatus) {
            if (a->structureInputSize || !a->structureOutput ||
                a->structureOutputSize != sizeof(PicassoCameraFlashResp)) {
                return kIOReturnBadArgument;
            }
            auto *rp = static_cast<PicassoCameraFlashResp *>(a->structureOutput);
            bzero(rp, sizeof(*rp));
            bool ok = picasso_flash_status(&rp->mode, &rp->currentMa, &rp->overheated);
            rp->status = ok ? 0 : ENODEV;
            return kIOReturnSuccess;
        }

        IOLockLock(gCam.lock);
        if (closed) {
            IOLockUnlock(gCam.lock);
            return kIOReturnNotOpen;
        }

        IOReturn ret = kIOReturnBadArgument;
        switch (selector) {
        case kPicassoCamSelSetFlash: {
            if (a->structureInputSize != sizeof(PicassoCameraFlashReq) || !a->structureInput ||
                a->structureOutputSize != sizeof(PicassoCameraFlashResp) || !a->structureOutput) {
                break;
            }
            const auto *rq = static_cast<const PicassoCameraFlashReq *>(a->structureInput);
            auto *rp = static_cast<PicassoCameraFlashResp *>(a->structureOutput);
            bzero(rp, sizeof(*rp));
            int err = picasso_flash_set(rq->mode, rq->totalMa, rq->durationMs);
            (void)picasso_flash_status(&rp->mode, &rp->currentMa, &rp->overheated);
            if (!err) {
                gCam.flashOwner = (rp->mode != picasso_flash::kOff && rp->currentMa > 0u) ? this : nullptr;
            }
            rp->status = err;
            ret = kIOReturnSuccess;
            break;
        }
        case kPicassoCamSelTrace: {
            if (a->structureInputSize != sizeof(PicassoCameraTraceReq) || !a->structureInput ||
                a->structureOutputSize) {
                break;
            }
            const auto *rq = static_cast<const PicassoCameraTraceReq *>(a->structureInput);
            char tag[33];
            memcpy(tag, rq->tag, 32);
            tag[32] = '\0';
            if (gCam.traceLogs < 128u) {
                ++gCam.traceLogs;
                IOLog("PICASSO_CAM_TRACE #%u stage=%u args=%x,%x,%x tag=\"%s\"\n",
                      gCam.traceLogs, rq->stage, rq->arg0, rq->arg1, rq->arg2, tag);
            }
            ret = kIOReturnSuccess;
            break;
        }
        case kPicassoCamSelStartStream: {
            if (connType != kPicassoCameraConnectCamera) {
                ret = kIOReturnNotPrivileged;
                break;
            }
            if (a->structureInputSize != sizeof(PicassoCameraStartReq) || !a->structureInput ||
                a->structureOutputSize != sizeof(PicassoCameraStartResp) || !a->structureOutput) {
                break;
            }
            const auto *rq = static_cast<const PicassoCameraStartReq *>(a->structureInput);
            auto *rp = static_cast<PicassoCameraStartResp *>(a->structureOutput);
            bzero(rp, sizeof(*rp));
            if (rq->sensorId >= kPicassoSensorCount) {
                rp->status = EINVAL;
                ret = kIOReturnSuccess;
                break;
            }
            const auto *ops = currentOps();
            if (!ops || !ops->startStream) {
                rp->status = ENOTSUP;
                ret = kIOReturnUnsupported;
                break;
            }
            if (gCam.streamOwner && gCam.streamOwner != this) {
                rp->status = EBUSY;
                ret = kIOReturnBusy;
                break;
            }
            if (gCam.streamOwner == this) {
                OSSafeReleaseNULL(gCam.ringDesc);
                if (ops->stopStream) (void)ops->stopStream();
                gCam.streamOwner = nullptr;
                gCam.active = 0;
                ownsStream = false;
            }
            IOMemoryDescriptor *desc = nullptr;
            int err = ops->startStream(rq, rp, &desc);
            rp->status = err;
            if (!err && desc) {
                gCam.streamOwner = this;
                gCam.ringDesc = desc;
                gCam.active = 1u;
                gCam.activeSensor = rq->sensorId;
                ownsStream = true;
            } else if (desc) {
                desc->release();
            }
            ret = kIOReturnSuccess;
            break;
        }
        case kPicassoCamSelStopStream: {
            if (a->structureInputSize || a->structureOutputSize) break;
            if (connType != kPicassoCameraConnectCamera || gCam.streamOwner != this) {
                ret = kIOReturnNotOpen;
                break;
            }
            ownsStream = false;
            gCam.streamOwner = nullptr;
            gCam.active = 0;
            OSSafeReleaseNULL(gCam.ringDesc);
            const auto *ops = currentOps();
            int err = (ops && ops->stopStream) ? ops->stopStream() : 0;
            ret = err ? kIOReturnError : kIOReturnSuccess;
            break;
        }
        case kPicassoCamSelDequeueFrame: {
            if (a->structureInputSize != sizeof(PicassoCameraDequeueReq) || !a->structureInput ||
                a->structureOutputSize != sizeof(PicassoCameraDequeueResp) || !a->structureOutput) {
                break;
            }
            if (connType != kPicassoCameraConnectCamera || !ownsStream || gCam.streamOwner != this) {
                ret = kIOReturnNotOpen;
                break;
            }
            const auto *ops = currentOps();
            if (!ops || !ops->dequeueFrame) {
                ret = kIOReturnUnsupported;
                break;
            }
            const PicassoCameraDequeueReq rqCopy = *static_cast<const PicassoCameraDequeueReq *>(a->structureInput);
            auto *rp = static_cast<PicassoCameraDequeueResp *>(a->structureOutput);
            bzero(rp, sizeof(*rp));
            IOLockUnlock(gCam.lock);
            int err = ops->dequeueFrame(&rqCopy, rp);
            rp->status = err;
            return kIOReturnSuccess;
        }
        case kPicassoCamSelReleaseFrame: {
            if (a->structureInputSize != sizeof(PicassoCameraReleaseReq) || !a->structureInput ||
                a->structureOutputSize) {
                break;
            }
            if (connType != kPicassoCameraConnectCamera || !ownsStream || gCam.streamOwner != this) {
                ret = kIOReturnNotOpen;
                break;
            }
            const auto *ops = currentOps();
            if (!ops || !ops->releaseFrame) {
                ret = kIOReturnUnsupported;
                break;
            }
            const auto *rq = static_cast<const PicassoCameraReleaseReq *>(a->structureInput);
            int err = ops->releaseFrame(rq->slotIndex);
            ret = err ? kIOReturnBadArgument : kIOReturnSuccess;
            break;
        }
        case kPicassoCamSelSetAe: {
            if (a->structureInputSize != sizeof(PicassoCameraAeReq) || !a->structureInput ||
                a->structureOutputSize) {
                break;
            }
            if (connType != kPicassoCameraConnectCamera || !ownsStream || gCam.streamOwner != this) {
                ret = kIOReturnNotOpen;
                break;
            }
            const auto *ops = currentOps();
            if (!ops || !ops->setAe) {
                ret = kIOReturnUnsupported;
                break;
            }
            const auto *rq = static_cast<const PicassoCameraAeReq *>(a->structureInput);
            int err = ops->setAe(rq->exposureLines, rq->gainQ8);
            ret = err ? kIOReturnError : kIOReturnSuccess;
            break;
        }
        case kPicassoCamSelSetFocus: {
            if (a->structureInputSize != sizeof(PicassoCameraFocusReq) || !a->structureInput ||
                a->structureOutputSize) {
                break;
            }
            if (connType != kPicassoCameraConnectCamera || !ownsStream || gCam.streamOwner != this) {
                ret = kIOReturnNotOpen;
                break;
            }
            const auto *ops = currentOps();
            if (!ops || !ops->setFocus) {
                ret = kIOReturnUnsupported;
                break;
            }
            const auto *rq = static_cast<const PicassoCameraFocusReq *>(a->structureInput);
            int err = ops->setFocus(rq->vcmPos);
            ret = err ? kIOReturnError : kIOReturnSuccess;
            break;
        }
        default:
            ret = kIOReturnBadArgument;
            break;
        }
        IOLockUnlock(gCam.lock);
        return ret;
    }
};
OSDefineMetaClassAndStructors(AppleH13CamInUserClient, IOUserClient)

extern "C" void picasso_camera_register_backend(const PicassoCameraBackendOps *ops) {
    __atomic_store_n(&gCam.ops, ops, __ATOMIC_RELEASE);
}

extern "C" void picasso_camera_service_start(void) {
    if (__atomic_exchange_n(&gCam.started, 1u, __ATOMIC_ACQ_REL)) return;
    gCam.lock = IOLockAlloc();
    if (!gCam.lock) return;

    void *load = OSMetaClass::preModLoad(g_kernel_kmod_info.name);
    if (load) {
        picasso_camera_static_init();
        OSReturn mr = OSMetaClass::postModLoad(load);
        if (!mr) {
            auto *provider = IOService::getResourceService();
            auto *svc = OSTypeAlloc(AppleH13CamIn);
            bool ok = svc && svc->init() && provider && svc->attach(provider) && svc->start(provider);
            if (!ok && svc) svc->detach(provider);
            if (svc) svc->release();
            gCam.published = ok ? 1u : 0u;
        }
    }
    sysctl_register_oid(&sysctl__kern_camera_stats);
    IOLog("PICASSO_CAM published=%u camss=%u\n", gCam.published, camssBackendReady() ? 1u : 0u);
}
