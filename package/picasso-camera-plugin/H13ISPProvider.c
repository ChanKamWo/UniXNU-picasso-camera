// SPDX-License-Identifier: BSD-2-Clause-Patent
// FigCapture provider bundle for AppleH13CamIn (H13ISP.mediacapture on SM7250 picasso).
#if !defined(__APPLE__) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef PICASSO_H13ISP_HOST_TEST
#include "PicassoH13IspTestEnv.h"
#else
#include <CoreFoundation/CoreFoundation.h>
#include <CoreMedia/CoreMedia.h>
#include <CoreVideo/CoreVideo.h>
#include <dlfcn.h>
#include <pthread.h>
#endif

#include "PicassoCameraClient.h"
#include "PicassoCameraRaw10.h"

enum {
    kPicassoFlashModeOff = 0u,
    kPicassoFlashModeTorch = 1u,
    kPicassoFlashModeFlash = 2u,
};

enum {
    kPicassoFigErrParam = -12780,
    kPicassoFigErrUnsupported = -12782,
    kPicassoFigErrAlloc = -12781,
    kPicassoFigErrPropNotFound = -12784,
};

/* Exact CMBase/FigCapture vtable layouts verified from 20H392 H10ISP.mediacapture. */
struct PicassoCMBaseVTable {
    uintptr_t version;
    const void *baseClass;
    const void *derivedClass;
};

struct PicassoCMBaseClass {
    uintptr_t version;
    uintptr_t derivedSize;
    void *derivedClassID;
    void (*invalidate)(void *obj);
    void (*finalize)(void *obj);
    CFStringRef (*copyDebugDescription)(void *obj);
    int32_t (*copyProperty)(void *obj, CFStringRef key, CFAllocatorRef alloc, void *outVal);
    int32_t (*setProperty)(void *obj, CFStringRef key, CFTypeRef val);
    void *copyFormattingDesc;
    void *reserved0;
    void *reserved1;
};

struct PicassoFigCaptureDeviceClass {
    uintptr_t version;
    int32_t (*processingSessionCreate)(void *dev, CFAllocatorRef alloc, CFDictionaryRef opts, void **out);
    int32_t (*requestStreams)(void *dev, CFArrayRef streams, CFDictionaryRef opts);
    int32_t (*relinquishStreams)(void *dev, CFArrayRef streams, CFDictionaryRef opts);
    void *performPearlCalibration;
};

struct PicassoFigCaptureStreamClass {
    uintptr_t version;
    int32_t (*start)(void *stream);
    int32_t (*stop)(void *stream);
    int32_t (*addAttachmentsToSampleBuffer)(void *stream, void *sbuf, CFDictionaryRef opts);
};

_Static_assert(sizeof(struct PicassoCMBaseVTable) == 24u, "CMBaseVTable size mismatch");
_Static_assert(offsetof(struct PicassoCMBaseClass, invalidate) == 0x18u, "CMBaseClass invalidate offset");
_Static_assert(offsetof(struct PicassoCMBaseClass, finalize) == 0x20u, "CMBaseClass finalize offset");
_Static_assert(offsetof(struct PicassoCMBaseClass, copyProperty) == 0x30u, "CMBaseClass copyProperty offset");
_Static_assert(offsetof(struct PicassoCMBaseClass, setProperty) == 0x38u, "CMBaseClass setProperty offset");
_Static_assert(sizeof(struct PicassoCMBaseClass) == 88u, "CMBaseClass size mismatch");
_Static_assert(offsetof(struct PicassoFigCaptureDeviceClass, processingSessionCreate) == 0x08u, "DeviceClass proc offset");
_Static_assert(offsetof(struct PicassoFigCaptureDeviceClass, requestStreams) == 0x10u, "DeviceClass req offset");
_Static_assert(offsetof(struct PicassoFigCaptureDeviceClass, relinquishStreams) == 0x18u, "DeviceClass rel offset");
_Static_assert(sizeof(struct PicassoFigCaptureDeviceClass) == 40u, "FigCaptureDeviceClass size mismatch");
_Static_assert(offsetof(struct PicassoFigCaptureStreamClass, start) == 0x08u, "StreamClass start offset");
_Static_assert(offsetof(struct PicassoFigCaptureStreamClass, stop) == 0x10u, "StreamClass stop offset");
_Static_assert(sizeof(struct PicassoFigCaptureStreamClass) == 32u, "FigCaptureStreamClass size mismatch");

struct PicassoStreamFormatSpec {
    uint32_t width;
    uint32_t height;
    uint32_t maxFps;
    uint32_t binned;
};

static const struct PicassoStreamFormatSpec kBackFormats[3] = {
    {4032u, 3024u, 30u, 0u},
    {4224u, 2376u, 30u, 0u},
    {2112u, 1512u, 30u, 1u},
};

static const struct PicassoStreamFormatSpec kFrontFormats[2] = {
    {3088u, 2320u, 30u, 0u},
    {3840u, 2160u, 30u, 0u},
};

struct PicassoCaptureDevice;

struct PicassoCaptureStream {
    struct PicassoCaptureDevice *device;
    void *figStream;
    uint32_t streamIndex;
    uint32_t sensorId;
    uint32_t isFront;
    uint32_t bayerOrder;
    uint32_t rawW;
    uint32_t rawH;
    uint32_t formatIndex;
    uint32_t outW;
    uint32_t outH;
    uint32_t minFps;
    uint32_t maxFps;
    float torchLevel;
    int torchActive;
    uint32_t flashMode;
    int running;
    int threadStarted;
    int stillPending;
    pthread_t thread;
    pthread_mutex_t lock;
    void *bufferQueue;
    void *stillBufferQueue;
    struct PicassoSoftIspAeState ae;
    uint32_t lastSentExp;
    uint32_t lastSentGain;
};

struct PicassoCaptureDevice {
    struct PicassoCamClient cam;
    int camOpen;
    struct PicassoCameraInfoResp info;
    pthread_mutex_t lock;
    void *streams[2];
    CFArrayRef streamArray;
    uint32_t streamCount;
    int invalidated;
};

/* Dynamic CoreMedia / CMCapture bindings */
static pthread_once_t gSymOnce = PTHREAD_ONCE_INIT;

static int32_t (*pCMDerivedObjectCreate)(CFAllocatorRef, const struct PicassoCMBaseVTable *, uint64_t, void **);
static void *(*pCMBaseObjectGetDerivedStorage)(void *);
static uint64_t (*pFigCaptureDeviceGetClassID)(void);
static uint64_t (*pFigCaptureStreamGetClassID)(void);
static void *(*pCMNotificationCenterGetDefaultLocalCenter)(void);
static void (*pCMNotificationCenterPostNotification)(void *, CFStringRef, const void *, CFDictionaryRef);
static int32_t (*pCMBufferQueueEnqueue)(void *, CMSampleBufferRef);
static CMClockRef (*pCMClockGetHostTimeClock)(void);

static CFStringRef *pPortTypeBack;
static CFStringRef *pPortTypeFront;
static CFStringRef *pDevPropStreamArray;
static CFStringRef *pStrPropClock;
static CFStringRef *pStrPropBufferQueue;
static CFStringRef *pStrPropStillQueue;
static CFStringRef *pStrPropSupportedFormats;
static CFStringRef *pStrPropFormatIndex;
static CFStringRef *pStrPropStillNow;
static CFStringRef *pStrPropUniqueID;
static CFStringRef *pStrPropLocalizedName;
static CFStringRef *pStrPropMinFps;
static CFStringRef *pStrPropMaxFps;
static CFStringRef *pStrNotifStarted;
static CFStringRef *pStrNotifStopped;

#ifdef PICASSO_H13ISP_HOST_TEST
static void resolve_cm_syms(void) {
    pCMDerivedObjectCreate = picasso_test_CMDerivedObjectCreate;
    pCMBaseObjectGetDerivedStorage = picasso_test_CMBaseObjectGetDerivedStorage;
    pFigCaptureDeviceGetClassID = picasso_test_FigCaptureDeviceGetClassID;
    pFigCaptureStreamGetClassID = picasso_test_FigCaptureStreamGetClassID;
    pCMNotificationCenterGetDefaultLocalCenter = picasso_test_CMNotificationCenterGetDefaultLocalCenter;
    pCMNotificationCenterPostNotification = picasso_test_CMNotificationCenterPostNotification;
    pCMBufferQueueEnqueue = picasso_test_CMBufferQueueEnqueue;
    pCMClockGetHostTimeClock = picasso_test_CMClockGetHostTimeClock;
}
#else
static CFStringRef *sym_cfstr(const char *name) {
    return (CFStringRef *)dlsym(RTLD_DEFAULT, name);
}

static void resolve_cm_syms(void) {
    pCMDerivedObjectCreate =
        (int32_t (*)(CFAllocatorRef, const struct PicassoCMBaseVTable *, uint64_t, void **))
            dlsym(RTLD_DEFAULT, "CMDerivedObjectCreate");
    pCMBaseObjectGetDerivedStorage = (void *(*)(void *))dlsym(RTLD_DEFAULT, "CMBaseObjectGetDerivedStorage");
    pFigCaptureDeviceGetClassID = (uint64_t (*)(void))dlsym(RTLD_DEFAULT, "FigCaptureDeviceGetClassID");
    pFigCaptureStreamGetClassID = (uint64_t (*)(void))dlsym(RTLD_DEFAULT, "FigCaptureStreamGetClassID");
    pCMNotificationCenterGetDefaultLocalCenter =
        (void *(*)(void))dlsym(RTLD_DEFAULT, "CMNotificationCenterGetDefaultLocalCenter");
    pCMNotificationCenterPostNotification =
        (void (*)(void *, CFStringRef, const void *, CFDictionaryRef))
            dlsym(RTLD_DEFAULT, "CMNotificationCenterPostNotification");
    pCMBufferQueueEnqueue = (int32_t (*)(void *, CMSampleBufferRef))dlsym(RTLD_DEFAULT, "CMBufferQueueEnqueue");
    pCMClockGetHostTimeClock = (CMClockRef (*)(void))dlsym(RTLD_DEFAULT, "CMClockGetHostTimeClock");

    pPortTypeBack = sym_cfstr("kFigCapturePortType_BackFacingCamera");
    pPortTypeFront = sym_cfstr("kFigCapturePortType_FrontFacingCamera");
    pDevPropStreamArray = sym_cfstr("kFigCaptureDeviceProperty_StreamArray");
    pStrPropClock = sym_cfstr("kFigCaptureStreamProperty_Clock");
    pStrPropBufferQueue = sym_cfstr("kFigCaptureStreamProperty_BufferQueue");
    pStrPropStillQueue = sym_cfstr("kFigCaptureStreamProperty_StillImageBufferQueue");
    pStrPropSupportedFormats = sym_cfstr("kFigCaptureStreamProperty_SupportedFormatsArray");
    pStrPropFormatIndex = sym_cfstr("kFigCaptureStreamProperty_FormatIndex");
    pStrPropStillNow = sym_cfstr("kFigCaptureStreamProperty_StillImageCaptureNow");
    pStrPropUniqueID = sym_cfstr("kFigCaptureStreamProperty_UniqueID");
    pStrPropLocalizedName = sym_cfstr("kFigCaptureStreamProperty_LocalizedName");
    pStrPropMinFps = sym_cfstr("kFigCaptureStreamProperty_MinimumFrameRate");
    pStrPropMaxFps = sym_cfstr("kFigCaptureStreamProperty_MaximumFrameRate");
    pStrNotifStarted = sym_cfstr("kFigCaptureStreamNotification_StreamStarted");
    pStrNotifStopped = sym_cfstr("kFigCaptureStreamNotification_StreamStopped");
}
#endif

static void ensure_syms(void) {
    (void)pthread_once(&gSymOnce, resolve_cm_syms);
}

static int key_matches(CFStringRef key, CFStringRef *sym, CFStringRef fallbackA, CFStringRef fallbackB) {
    if (!key) return 0;
    if (sym && *sym && (key == *sym || CFEqual(key, *sym))) return 1;
    if (fallbackA && (key == fallbackA || CFEqual(key, fallbackA))) return 1;
    if (fallbackB && (key == fallbackB || CFEqual(key, fallbackB))) return 1;
    return 0;
}

static void post_notif(void *sender, CFStringRef *sym, CFStringRef fallback) {
    if (!sender || !pCMNotificationCenterGetDefaultLocalCenter || !pCMNotificationCenterPostNotification) return;
    CFStringRef name = (sym && *sym) ? *sym : fallback;
    if (!name) return;
    void *center = pCMNotificationCenterGetDefaultLocalCenter();
    if (center) {
        pCMNotificationCenterPostNotification(center, name, sender, NULL);
    }
}

static void dict_set_i32(CFMutableDictionaryRef dict, CFStringRef key, int32_t value) {
    CFNumberRef num = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &value);
    if (num) {
        CFDictionarySetValue(dict, key, num);
        CFRelease(num);
    }
}

static CFDictionaryRef build_format_dict(const struct PicassoStreamFormatSpec *spec, uint32_t idx) {
    CFMutableDictionaryRef d = CFDictionaryCreateMutable(
        kCFAllocatorDefault, 8, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (!d) return NULL;
    dict_set_i32(d, CFSTR("SensorWidth"), (int32_t)spec->width);
    dict_set_i32(d, CFSTR("SensorHeight"), (int32_t)spec->height);
    dict_set_i32(d, CFSTR("Width"), (int32_t)spec->width);
    dict_set_i32(d, CFSTR("Height"), (int32_t)spec->height);
    dict_set_i32(d, CFSTR("MaxFrameRate"), (int32_t)spec->maxFps);
    dict_set_i32(d, CFSTR("MinFrameRate"), 15);
    dict_set_i32(d, CFSTR("FormatIndex"), (int32_t)idx);
    dict_set_i32(d, CFSTR("PixelFormat"), (int32_t)kCVPixelFormatType_420YpCbCr8BiPlanarFullRange);
    CFDictionarySetValue(d, CFSTR("Binned"), spec->binned ? kCFBooleanTrue : kCFBooleanFalse);
    CFDictionarySetValue(d, CFSTR("VideoSupported"), kCFBooleanTrue);
    CFDictionarySetValue(d, CFSTR("StillImageSupported"), kCFBooleanTrue);
    return d;
}

static CFArrayRef build_supported_formats(const struct PicassoCaptureStream *st) {
    const struct PicassoStreamFormatSpec *specs = st->isFront ? kFrontFormats : kBackFormats;
    const uint32_t count = st->isFront ? 2u : 3u;
    CFMutableArrayRef arr = CFArrayCreateMutable(kCFAllocatorDefault, (CFIndex)count, &kCFTypeArrayCallBacks);
    if (!arr) return NULL;
    for (uint32_t i = 0; i < count; ++i) {
        CFDictionaryRef fd = build_format_dict(&specs[i], i);
        if (fd) {
            CFArrayAppendValue(arr, fd);
            CFRelease(fd);
        }
    }
    return arr;
}

static void stream_turn_off_torch_locked(struct PicassoCaptureStream *st) {
    if (st->torchActive && st->device && st->device->camOpen) {
        (void)picasso_cam_client_set_flash(&st->device->cam, kPicassoFlashModeOff, 0u, 0u, NULL);
    }
    st->torchActive = 0;
    st->torchLevel = 0.0f;
}

static void sleep_ms(uint32_t ms) {
    struct timespec ts;
    ts.tv_sec = (time_t)(ms / 1000u);
    ts.tv_nsec = (long)((ms % 1000u) * 1000000u);
    (void)nanosleep(&ts, NULL);
}

static int emit_nv12_sample_buffer(struct PicassoCaptureStream *st, const uint8_t *raw10,
                                   uint32_t rawW, uint32_t rawH, uint32_t rawStride,
                                   uint32_t bayer, uint64_t tsNs, void *targetQueue) {
    if (!raw10 || !targetQueue || !pCMBufferQueueEnqueue) return -1;

    CFMutableDictionaryRef attrs = CFDictionaryCreateMutable(
        kCFAllocatorDefault, 4, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (!attrs) return -1;
    CFMutableDictionaryRef ioProps = CFDictionaryCreateMutable(
        kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (ioProps) {
        CFDictionarySetValue(attrs, kCVPixelBufferIOSurfacePropertiesKey, ioProps);
        CFRelease(ioProps);
    }

    CVPixelBufferRef pb = NULL;
    CVReturn cvr = CVPixelBufferCreate(
        kCFAllocatorDefault, (size_t)st->outW, (size_t)st->outH,
        kCVPixelFormatType_420YpCbCr8BiPlanarFullRange, attrs, &pb);
    CFRelease(attrs);
    if (cvr != kCVReturnSuccess || !pb) return -1;

    CVPixelBufferLockBaseAddress(pb, 0);
    uint8_t *dstY = (uint8_t *)CVPixelBufferGetBaseAddressOfPlane(pb, 0);
    uint8_t *dstUV = (uint8_t *)CVPixelBufferGetBaseAddressOfPlane(pb, 1);
    uint32_t strideY = (uint32_t)CVPixelBufferGetBytesPerRowOfPlane(pb, 0);
    uint32_t strideUV = (uint32_t)CVPixelBufferGetBytesPerRowOfPlane(pb, 1);

    int rc = -1;
    if (dstY && dstUV) {
        rc = picasso_softisp_raw10_to_nv12(
            raw10, rawW, rawH, rawStride, bayer, st->sensorId,
            dstY, strideY, dstUV, strideUV, st->outW, st->outH, &st->ae);
    }
    CVPixelBufferUnlockBaseAddress(pb, 0);
    if (rc != 0) {
        CFRelease(pb);
        return -1;
    }

    CMVideoFormatDescriptionRef fmt = NULL;
    OSStatus stFmt = CMVideoFormatDescriptionCreateForImageBuffer(kCFAllocatorDefault, pb, &fmt);
    if (stFmt != 0 || !fmt) {
        CFRelease(pb);
        return -1;
    }

    CMSampleTimingInfo timing;
    memset(&timing, 0, sizeof(timing));
    timing.duration = CMTimeMake(1, (int32_t)(st->maxFps ? st->maxFps : 30u));
    timing.presentationTimeStamp = CMTimeMake((int64_t)(tsNs ? tsNs : 1u), 1000000000);
    timing.decodeTimeStamp = kCMTimeInvalid;

    CMSampleBufferRef sbuf = NULL;
    OSStatus stSb = CMSampleBufferCreateReadyWithImageBuffer(kCFAllocatorDefault, pb, fmt, &timing, &sbuf);
    CFRelease(fmt);
    CFRelease(pb);
    if (stSb != 0 || !sbuf) return -1;

    int32_t eq = pCMBufferQueueEnqueue(targetQueue, sbuf);
    CFRelease(sbuf);
    return eq;
}

static void *stream_worker(void *arg) {
    struct PicassoCaptureStream *st = (struct PicassoCaptureStream *)arg;
    struct PicassoCaptureDevice *dev = st->device;

    while (1) {
        pthread_mutex_lock(&st->lock);
        int running = st->running;
        void *previewQ = st->bufferQueue ? (void *)(uintptr_t)CFRetain((CFTypeRef)st->bufferQueue) : NULL;
        void *stillQ = st->stillBufferQueue ? (void *)(uintptr_t)CFRetain((CFTypeRef)st->stillBufferQueue) : NULL;
        int wantStill = st->stillPending;
        uint32_t flashMode = st->flashMode;
        pthread_mutex_unlock(&st->lock);

        if (!running) {
            if (previewQ) CFRelease((CFTypeRef)previewQ);
            if (stillQ) CFRelease((CFTypeRef)stillQ);
            break;
        }

        struct PicassoCameraDequeueReq dreq = {.timeoutMs = 50u, .flags = 0u};
        struct PicassoCameraDequeueResp dresp;
        memset(&dresp, 0, sizeof(dresp));
        int drc = picasso_cam_client_dequeue_frame(&dev->cam, &dreq, &dresp);
        if (drc == 0 && dresp.hasFrame && dev->cam.ringAddress != 0u &&
            (uint64_t)dresp.slotOffset + dresp.filledBytes <= dev->cam.ringBytes) {

            if (wantStill && !st->isFront && flashMode != kPicassoFlashModeOff) {
                (void)picasso_cam_client_set_flash(&dev->cam, kPicassoFlashModeFlash, 500u, 300u, NULL);
            }

            const uint8_t *rawPtr = (const uint8_t *)(uintptr_t)(dev->cam.ringAddress + dresp.slotOffset);
            const uint32_t rw = dresp.width ? dresp.width : st->rawW;
            const uint32_t rh = dresp.height ? dresp.height : st->rawH;
            const uint32_t rstride = dresp.stride ? dresp.stride : (((rw + 3u) / 4u) * 5u);

            if (previewQ) {
                (void)emit_nv12_sample_buffer(st, rawPtr, rw, rh, rstride, st->bayerOrder, dresp.timestampNs, previewQ);
            }
            if (wantStill) {
                if (stillQ) {
                    (void)emit_nv12_sample_buffer(st, rawPtr, rw, rh, rstride, st->bayerOrder, dresp.timestampNs, stillQ);
                }
                pthread_mutex_lock(&st->lock);
                st->stillPending = 0;
                pthread_mutex_unlock(&st->lock);
            }

            (void)picasso_cam_client_release_frame(&dev->cam, dresp.slotIndex);

            if (st->ae.exposureLines != st->lastSentExp || st->ae.gainQ8 != st->lastSentGain) {
                st->lastSentExp = st->ae.exposureLines;
                st->lastSentGain = st->ae.gainQ8;
                (void)picasso_cam_client_set_ae(&dev->cam, st->ae.exposureLines, st->ae.gainQ8);
            }
        } else {
            sleep_ms(5u);
        }

        if (previewQ) CFRelease((CFTypeRef)previewQ);
        if (stillQ) CFRelease((CFTypeRef)stillQ);
    }

    return NULL;
}

/* FigCaptureStream methods */
static void picasso_stream_finalize(void *obj) {
    struct PicassoCaptureStream *st = (struct PicassoCaptureStream *)pCMBaseObjectGetDerivedStorage(obj);
    if (!st) return;

    pthread_mutex_lock(&st->lock);
    st->running = 0;
    int joinable = st->threadStarted;
    st->threadStarted = 0;
    pthread_mutex_unlock(&st->lock);

    if (joinable) {
        (void)pthread_join(st->thread, NULL);
    }

    pthread_mutex_lock(&st->lock);
    stream_turn_off_torch_locked(st);
    if (st->bufferQueue) {
        CFRelease((CFTypeRef)st->bufferQueue);
        st->bufferQueue = NULL;
    }
    if (st->stillBufferQueue) {
        CFRelease((CFTypeRef)st->stillBufferQueue);
        st->stillBufferQueue = NULL;
    }
    pthread_mutex_unlock(&st->lock);
    (void)pthread_mutex_destroy(&st->lock);
}

static int32_t picasso_stream_copy_property(void *obj, CFStringRef key, CFAllocatorRef alloc, void *outVal) {
    (void)alloc;
    struct PicassoCaptureStream *st = (struct PicassoCaptureStream *)pCMBaseObjectGetDerivedStorage(obj);
    if (!st || !key || !outVal) return kPicassoFigErrParam;

    if (key_matches(key, pStrPropSupportedFormats, CFSTR("SupportedFormatsArray"), NULL)) {
        CFArrayRef arr = build_supported_formats(st);
        *(CFTypeRef *)outVal = arr;
        return arr ? 0 : kPicassoFigErrAlloc;
    }
    if (key_matches(key, NULL, CFSTR("PortType"), NULL)) {
        CFStringRef pt = st->isFront
                             ? ((pPortTypeFront && *pPortTypeFront) ? *pPortTypeFront : CFSTR("PortTypeFront"))
                             : ((pPortTypeBack && *pPortTypeBack) ? *pPortTypeBack : CFSTR("PortTypeBack"));
        *(CFTypeRef *)outVal = CFRetain(pt);
        return 0;
    }
    if (key_matches(key, NULL, CFSTR("SensorIDString"), NULL)) {
        CFStringRef sid = st->isFront ? CFSTR("0x0354") : CFSTR("0x0343");
        *(CFTypeRef *)outVal = CFRetain(sid);
        return 0;
    }
    if (key_matches(key, pStrPropUniqueID, CFSTR("UniqueID"), NULL)) {
        CFStringRef uid = st->isFront ? CFSTR("com.apple.isp.front") : CFSTR("com.apple.isp.back");
        *(CFTypeRef *)outVal = CFRetain(uid);
        return 0;
    }
    if (key_matches(key, pStrPropLocalizedName, CFSTR("LocalizedName"), NULL)) {
        CFStringRef nm = st->isFront ? CFSTR("Front Camera") : CFSTR("Back Camera");
        *(CFTypeRef *)outVal = CFRetain(nm);
        return 0;
    }
    if (key_matches(key, NULL, CFSTR("TorchAvailable"), NULL)) {
        *(CFTypeRef *)outVal = CFRetain(st->isFront ? kCFBooleanFalse : kCFBooleanTrue);
        return 0;
    }
    if (key_matches(key, NULL, CFSTR("TorchActive"), NULL)) {
        pthread_mutex_lock(&st->lock);
        int active = st->torchActive;
        pthread_mutex_unlock(&st->lock);
        *(CFTypeRef *)outVal = CFRetain(active ? kCFBooleanTrue : kCFBooleanFalse);
        return 0;
    }
    if (key_matches(key, NULL, CFSTR("TorchLevel"), NULL)) {
        pthread_mutex_lock(&st->lock);
        float lvl = st->torchLevel;
        pthread_mutex_unlock(&st->lock);
        *(CFTypeRef *)outVal = CFNumberCreate(kCFAllocatorDefault, kCFNumberFloatType, &lvl);
        return *(CFTypeRef *)outVal ? 0 : kPicassoFigErrAlloc;
    }
    if (key_matches(key, pStrPropFormatIndex, CFSTR("FormatIndex"), NULL)) {
        int32_t idx = (int32_t)st->formatIndex;
        *(CFTypeRef *)outVal = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &idx);
        return *(CFTypeRef *)outVal ? 0 : kPicassoFigErrAlloc;
    }
    if (key_matches(key, pStrPropMinFps, CFSTR("MinimumFrameRate"), NULL)) {
        int32_t f = (int32_t)st->minFps;
        *(CFTypeRef *)outVal = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &f);
        return *(CFTypeRef *)outVal ? 0 : kPicassoFigErrAlloc;
    }
    if (key_matches(key, pStrPropMaxFps, CFSTR("MaximumFrameRate"), NULL)) {
        int32_t f = (int32_t)st->maxFps;
        *(CFTypeRef *)outVal = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &f);
        return *(CFTypeRef *)outVal ? 0 : kPicassoFigErrAlloc;
    }
    if (key_matches(key, pStrPropClock, CFSTR("Clock"), NULL)) {
        if (pCMClockGetHostTimeClock) {
            CMClockRef clk = pCMClockGetHostTimeClock();
            if (clk) {
                *(CFTypeRef *)outVal = CFRetain((CFTypeRef)clk);
                return 0;
            }
        }
        return kPicassoFigErrPropNotFound;
    }
    if (key_matches(key, NULL, CFSTR("FocalLength"), NULL)) {
        float fl = st->isFront ? 2.8f : 4.2f;
        *(CFTypeRef *)outVal = CFNumberCreate(kCFAllocatorDefault, kCFNumberFloatType, &fl);
        return *(CFTypeRef *)outVal ? 0 : kPicassoFigErrAlloc;
    }
    if (key_matches(key, NULL, CFSTR("LensFNumber"), NULL)) {
        float fn = st->isFront ? 2.2f : 1.89f;
        *(CFTypeRef *)outVal = CFNumberCreate(kCFAllocatorDefault, kCFNumberFloatType, &fn);
        return *(CFTypeRef *)outVal ? 0 : kPicassoFigErrAlloc;
    }
    return kPicassoFigErrPropNotFound;
}

static int32_t picasso_stream_set_property(void *obj, CFStringRef key, CFTypeRef val) {
    struct PicassoCaptureStream *st = (struct PicassoCaptureStream *)pCMBaseObjectGetDerivedStorage(obj);
    if (!st || !key) return kPicassoFigErrParam;

    if (key_matches(key, NULL, CFSTR("TorchLevel"), NULL)) {
        float level = 0.0f;
        if (val && CFGetTypeID(val) == CFNumberGetTypeID()) {
            (void)CFNumberGetValue((CFNumberRef)val, kCFNumberFloatType, &level);
        }
        if (level < 0.0f) level = 0.0f;
        if (level > 1.0f) level = 1.0f;

        pthread_mutex_lock(&st->lock);
        int rc = 0;
        if (level <= 0.001f) {
            rc = picasso_cam_client_set_flash(&st->device->cam, kPicassoFlashModeOff, 0u, 0u, NULL);
            if (rc == 0) {
                st->torchActive = 0;
                st->torchLevel = 0.0f;
            }
        } else {
            const uint32_t ma = (uint32_t)(50.0f + level * 200.0f);
            rc = picasso_cam_client_set_flash(&st->device->cam, kPicassoFlashModeTorch, ma, 1500u, NULL);
            if (rc == 0) {
                st->torchActive = 1;
                st->torchLevel = level;
            }
        }
        pthread_mutex_unlock(&st->lock);
        return rc ? kPicassoFigErrUnsupported : 0;
    }
    if (key_matches(key, NULL, CFSTR("FlashMode"), NULL)) {
        int32_t fm = 0;
        if (val && CFGetTypeID(val) == CFNumberGetTypeID()) {
            (void)CFNumberGetValue((CFNumberRef)val, kCFNumberSInt32Type, &fm);
        }
        pthread_mutex_lock(&st->lock);
        st->flashMode = (fm >= 0 && fm <= 2) ? (uint32_t)fm : kPicassoFlashModeOff;
        pthread_mutex_unlock(&st->lock);
        return 0;
    }
    if (key_matches(key, pStrPropBufferQueue, CFSTR("BufferQueue"), NULL)) {
        pthread_mutex_lock(&st->lock);
        if (st->bufferQueue) CFRelease((CFTypeRef)st->bufferQueue);
        st->bufferQueue = val ? (void *)CFRetain(val) : NULL;
        pthread_mutex_unlock(&st->lock);
        return 0;
    }
    if (key_matches(key, pStrPropStillQueue, CFSTR("StillImageBufferQueue"), NULL)) {
        pthread_mutex_lock(&st->lock);
        if (st->stillBufferQueue) CFRelease((CFTypeRef)st->stillBufferQueue);
        st->stillBufferQueue = val ? (void *)CFRetain(val) : NULL;
        pthread_mutex_unlock(&st->lock);
        return 0;
    }
    if (key_matches(key, pStrPropFormatIndex, CFSTR("FormatIndex"), NULL)) {
        int32_t idx = 0;
        if (val && CFGetTypeID(val) == CFNumberGetTypeID()) {
            (void)CFNumberGetValue((CFNumberRef)val, kCFNumberSInt32Type, &idx);
        }
        pthread_mutex_lock(&st->lock);
        st->formatIndex = (idx >= 0) ? (uint32_t)idx : 0u;
        st->outW = 1280u;
        st->outH = 960u;
        pthread_mutex_unlock(&st->lock);
        return 0;
    }
    if (key_matches(key, pStrPropStillNow, CFSTR("StillImageCaptureNow"), NULL)) {
        pthread_mutex_lock(&st->lock);
        st->stillPending = 1;
        pthread_mutex_unlock(&st->lock);
        return 0;
    }
    if (key_matches(key, pStrPropMinFps, CFSTR("MinimumFrameRate"), NULL) ||
        key_matches(key, pStrPropMaxFps, CFSTR("MaximumFrameRate"), NULL)) {
        return 0;
    }
    return 0;
}

static int32_t picasso_stream_start(void *streamObj) {
    struct PicassoCaptureStream *st = (struct PicassoCaptureStream *)pCMBaseObjectGetDerivedStorage(streamObj);
    if (!st || !st->device) return kPicassoFigErrParam;

    pthread_mutex_lock(&st->lock);
    if (st->running) {
        pthread_mutex_unlock(&st->lock);
        return 0;
    }

    struct PicassoCameraStartReq sreq;
    memset(&sreq, 0, sizeof(sreq));
    sreq.sensorId = st->sensorId;
    sreq.width = st->rawW;
    sreq.height = st->rawH;
    sreq.fps = st->maxFps ? st->maxFps : 30u;
    sreq.ringSlots = kPicassoCameraMaxRingSlots;

    struct PicassoCameraStartResp sresp;
    memset(&sresp, 0, sizeof(sresp));
    int rc = picasso_cam_client_start_stream(&st->device->cam, &sreq, &sresp);
    if (rc != 0) {
        pthread_mutex_unlock(&st->lock);
        return kPicassoFigErrUnsupported;
    }

    st->rawW = sresp.width ? sresp.width : st->rawW;
    st->rawH = sresp.height ? sresp.height : st->rawH;
    st->bayerOrder = sresp.bayerOrder;
    picasso_softisp_init_ae(&st->ae, st->sensorId);
    st->lastSentExp = st->ae.exposureLines;
    st->lastSentGain = st->ae.gainQ8;
    st->running = 1;

    if (pthread_create(&st->thread, NULL, stream_worker, st) != 0) {
        st->running = 0;
        pthread_mutex_unlock(&st->lock);
        (void)picasso_cam_client_stop_stream(&st->device->cam);
        return kPicassoFigErrAlloc;
    }
    st->threadStarted = 1;
    pthread_mutex_unlock(&st->lock);

    post_notif(streamObj, pStrNotifStarted, CFSTR("StreamStarted"));
    return 0;
}

static int32_t picasso_stream_stop(void *streamObj) {
    struct PicassoCaptureStream *st = (struct PicassoCaptureStream *)pCMBaseObjectGetDerivedStorage(streamObj);
    if (!st || !st->device) return kPicassoFigErrParam;

    pthread_mutex_lock(&st->lock);
    st->running = 0;
    int joinable = st->threadStarted;
    st->threadStarted = 0;
    pthread_mutex_unlock(&st->lock);

    if (joinable) {
        (void)pthread_join(st->thread, NULL);
    }

    (void)picasso_cam_client_stop_stream(&st->device->cam);
    pthread_mutex_lock(&st->lock);
    stream_turn_off_torch_locked(st);
    pthread_mutex_unlock(&st->lock);

    post_notif(streamObj, pStrNotifStopped, CFSTR("StreamStopped"));
    return 0;
}

static int32_t picasso_stream_add_attachments(void *streamObj, void *sbuf, CFDictionaryRef opts) {
    (void)streamObj;
    (void)sbuf;
    (void)opts;
    return 0;
}

static const struct PicassoCMBaseClass kPicassoStreamBaseClass = {
    .version = 1u,
    .derivedSize = sizeof(struct PicassoCaptureStream),
    .derivedClassID = NULL,
    .invalidate = NULL,
    .finalize = picasso_stream_finalize,
    .copyDebugDescription = NULL,
    .copyProperty = picasso_stream_copy_property,
    .setProperty = picasso_stream_set_property,
    .copyFormattingDesc = NULL,
    .reserved0 = NULL,
    .reserved1 = NULL,
};

static const struct PicassoFigCaptureStreamClass kPicassoStreamClass = {
    .version = 2u,
    .start = picasso_stream_start,
    .stop = picasso_stream_stop,
    .addAttachmentsToSampleBuffer = picasso_stream_add_attachments,
};

static const struct PicassoCMBaseVTable kPicassoStreamVTable = {
    .version = 0u,
    .baseClass = &kPicassoStreamBaseClass,
    .derivedClass = &kPicassoStreamClass,
};

/* FigCaptureDevice methods */
static void picasso_device_invalidate(void *obj) {
    struct PicassoCaptureDevice *dev = (struct PicassoCaptureDevice *)pCMBaseObjectGetDerivedStorage(obj);
    if (!dev) return;

    pthread_mutex_lock(&dev->lock);
    if (!dev->invalidated) {
        dev->invalidated = 1;
        for (uint32_t i = 0; i < dev->streamCount; ++i) {
            if (dev->streams[i]) {
                struct PicassoCaptureStream *st =
                    (struct PicassoCaptureStream *)pCMBaseObjectGetDerivedStorage(dev->streams[i]);
                if (st) {
                    pthread_mutex_lock(&st->lock);
                    st->running = 0;
                    stream_turn_off_torch_locked(st);
                    pthread_mutex_unlock(&st->lock);
                }
            }
        }
        if (dev->camOpen) {
            (void)picasso_cam_client_set_flash(&dev->cam, kPicassoFlashModeOff, 0u, 0u, NULL);
        }
    }
    pthread_mutex_unlock(&dev->lock);
}

static void picasso_device_finalize(void *obj) {
    struct PicassoCaptureDevice *dev = (struct PicassoCaptureDevice *)pCMBaseObjectGetDerivedStorage(obj);
    if (!dev) return;

    picasso_device_invalidate(obj);

    if (dev->streamArray) {
        CFRelease(dev->streamArray);
        dev->streamArray = NULL;
    }
    for (uint32_t i = 0; i < dev->streamCount; ++i) {
        if (dev->streams[i]) {
            CFRelease((CFTypeRef)dev->streams[i]);
            dev->streams[i] = NULL;
        }
    }
    if (dev->camOpen) {
        picasso_cam_client_close(&dev->cam);
        dev->camOpen = 0;
    }
    (void)pthread_mutex_destroy(&dev->lock);
}

static int32_t picasso_device_copy_property(void *obj, CFStringRef key, CFAllocatorRef alloc, void *outVal) {
    (void)alloc;
    struct PicassoCaptureDevice *dev = (struct PicassoCaptureDevice *)pCMBaseObjectGetDerivedStorage(obj);
    if (!dev || !key || !outVal) return kPicassoFigErrParam;

    if (key_matches(key, pDevPropStreamArray, CFSTR("StreamArray"), NULL)) {
        if (!dev->streamArray) return kPicassoFigErrPropNotFound;
        *(CFTypeRef *)outVal = CFRetain(dev->streamArray);
        return 0;
    }
    return kPicassoFigErrPropNotFound;
}

static int32_t picasso_device_set_property(void *obj, CFStringRef key, CFTypeRef val) {
    (void)obj;
    (void)key;
    (void)val;
    return 0;
}

static int32_t picasso_processing_session_create(void *dev, CFAllocatorRef alloc, CFDictionaryRef opts, void **out) {
    (void)dev;
    (void)alloc;
    (void)opts;
    (void)out;
    return kPicassoFigErrUnsupported;
}

static int32_t picasso_request_streams(void *dev, CFArrayRef streams, CFDictionaryRef opts) {
    (void)dev;
    (void)streams;
    (void)opts;
    return 0;
}

static int32_t picasso_relinquish_streams(void *dev, CFArrayRef streams, CFDictionaryRef opts) {
    (void)dev;
    (void)streams;
    (void)opts;
    return 0;
}

static const struct PicassoCMBaseClass kPicassoDeviceBaseClass = {
    .version = 1u,
    .derivedSize = sizeof(struct PicassoCaptureDevice),
    .derivedClassID = NULL,
    .invalidate = picasso_device_invalidate,
    .finalize = picasso_device_finalize,
    .copyDebugDescription = NULL,
    .copyProperty = picasso_device_copy_property,
    .setProperty = picasso_device_set_property,
    .copyFormattingDesc = NULL,
    .reserved0 = NULL,
    .reserved1 = NULL,
};

static const struct PicassoFigCaptureDeviceClass kPicassoDeviceClass = {
    .version = 3u,
    .processingSessionCreate = picasso_processing_session_create,
    .requestStreams = picasso_request_streams,
    .relinquishStreams = picasso_relinquish_streams,
    .performPearlCalibration = NULL,
};

static const struct PicassoCMBaseVTable kPicassoDeviceVTable = {
    .version = 0u,
    .baseClass = &kPicassoDeviceBaseClass,
    .derivedClass = &kPicassoDeviceClass,
};

static int create_stream(CFAllocatorRef allocator, struct PicassoCaptureDevice *dev, void *figDev,
                         uint32_t idx, uint32_t sensorId, uint32_t isFront, void **outStream) {
    (void)figDev;
    void *obj = NULL;
    const uint64_t cid = pFigCaptureStreamGetClassID ? pFigCaptureStreamGetClassID() : 0u;
    int32_t rc = pCMDerivedObjectCreate(allocator, &kPicassoStreamVTable, cid, &obj);
    if (rc != 0 || !obj) return rc ? rc : kPicassoFigErrAlloc;

    struct PicassoCaptureStream *st = (struct PicassoCaptureStream *)pCMBaseObjectGetDerivedStorage(obj);
    if (!st) {
        CFRelease((CFTypeRef)obj);
        return kPicassoFigErrAlloc;
    }
    memset(st, 0, sizeof(*st));
    (void)pthread_mutex_init(&st->lock, NULL);
    st->device = dev;
    st->figStream = obj;
    st->streamIndex = idx;
    st->sensorId = sensorId;
    st->isFront = isFront;
    st->minFps = 15u;
    st->maxFps = 30u;
    st->outW = 1280u;
    st->outH = 960u;

    if (sensorId < kPicassoSensorCount && dev->info.sensors[sensorId].width) {
        st->rawW = dev->info.sensors[sensorId].width;
        st->rawH = dev->info.sensors[sensorId].height;
        st->bayerOrder = dev->info.sensors[sensorId].bayerOrder;
    } else if (isFront) {
        st->rawW = 2592u;
        st->rawH = 1940u;
        st->bayerOrder = kPicassoBayerGrbg;
    } else if (sensorId == kPicassoSensorRearUltraWide) {
        st->rawW = 3280u;
        st->rawH = 2464u;
        st->bayerOrder = kPicassoBayerBggr;
    } else {
        st->rawW = 4624u;
        st->rawH = 3472u;
        st->bayerOrder = kPicassoBayerRggb;
    }

    *outStream = obj;
    return 0;
}

__attribute__((visibility("default")))
int32_t H13ISPCaptureDeviceCreate(CFAllocatorRef allocator, CFDictionaryRef options, void **outDevice) {
    (void)options;
    if (!outDevice) return kPicassoFigErrParam;
    *outDevice = NULL;

    ensure_syms();
    if (!pCMDerivedObjectCreate || !pCMBaseObjectGetDerivedStorage) {
        return kPicassoFigErrUnsupported;
    }

    void *figDev = NULL;
    const uint64_t cid = pFigCaptureDeviceGetClassID ? pFigCaptureDeviceGetClassID() : 0u;
    int32_t rc = pCMDerivedObjectCreate(allocator, &kPicassoDeviceVTable, cid, &figDev);
    if (rc != 0 || !figDev) return rc ? rc : kPicassoFigErrAlloc;

    struct PicassoCaptureDevice *dev = (struct PicassoCaptureDevice *)pCMBaseObjectGetDerivedStorage(figDev);
    if (!dev) {
        CFRelease((CFTypeRef)figDev);
        return kPicassoFigErrAlloc;
    }
    memset(dev, 0, sizeof(*dev));
    (void)pthread_mutex_init(&dev->lock, NULL);

    if (picasso_cam_client_open(&dev->cam, kPicassoCameraConnectCamera) != 0) {
        CFRelease((CFTypeRef)figDev);
        return kPicassoFigErrUnsupported;
    }
    dev->camOpen = 1;
    (void)picasso_cam_client_get_info(&dev->cam, &dev->info);

    uint32_t backSensor = kPicassoSensorRearWide;
    const char *envSensor = getenv("PICASSO_BACK_SENSOR_ID");
    if (envSensor && (envSensor[0] == '0') && envSensor[1] == '\0') {
        backSensor = kPicassoSensorRearUltraWide;
    }

    rc = create_stream(allocator, dev, figDev, 0u, backSensor, 0u, &dev->streams[0]);
    if (rc == 0) {
        rc = create_stream(allocator, dev, figDev, 1u, kPicassoSensorFront, 1u, &dev->streams[1]);
    }
    if (rc != 0) {
        CFRelease((CFTypeRef)figDev);
        return rc;
    }
    dev->streamCount = 2u;

    CFMutableArrayRef arr = CFArrayCreateMutable(allocator ? allocator : kCFAllocatorDefault, 2, &kCFTypeArrayCallBacks);
    if (!arr) {
        CFRelease((CFTypeRef)figDev);
        return kPicassoFigErrAlloc;
    }
    CFArrayAppendValue(arr, (const void *)dev->streams[0]);
    CFArrayAppendValue(arr, (const void *)dev->streams[1]);
    dev->streamArray = arr;

    *outDevice = figDev;
    return 0;
}
