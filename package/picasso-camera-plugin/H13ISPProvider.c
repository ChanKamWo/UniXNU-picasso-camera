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
#include <Block.h>
#include <CoreFoundation/CoreFoundation.h>
#include <CoreMedia/CoreMedia.h>
#include <CoreVideo/CoreVideo.h>
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <pthread.h>
#include <unistd.h>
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
    uint32_t autoFocusSystem;
    uint32_t cropW;
    uint32_t cropH;
    uint32_t fes;
    uint32_t fesW;
    uint32_t fesH;
    uint32_t fesBinH;
};

/* Exact FigCaptureStreamFormats from 20H392 D22/AVCaptureSession.plist (lines 669-752). */
static const struct PicassoStreamFormatSpec kBackFormats[10] = {
    {4032u, 3024u, 30u, 0u, 2u, 0u, 0u, 0u, 0u, 0u, 0u},           /* Photo */
    {4224u, 2376u, 60u, 0u, 2u, 0u, 0u, 0u, 0u, 0u, 0u},           /* Video-60 */
    {4032u, 3024u, 60u, 0u, 2u, 0u, 0u, 1u, 1008u, 756u, 0u},      /* Video-4by3-Low-Resolution */
    {4032u, 3024u, 60u, 0u, 2u, 0u, 0u, 1u, 1232u, 924u, 0u},      /* Video-4by3-1232x924 */
    {4224u, 2376u, 60u, 0u, 2u, 0u, 0u, 1u, 2304u, 1296u, 0u},     /* Video-FES-60 */
    {2112u, 1512u, 60u, 1u, 0u, 2016u, 1512u, 0u, 0u, 0u, 0u},     /* LowPower-Binned-4by3 */
    {2112u, 1512u, 60u, 1u, 0u, 2016u, 1512u, 1u, 1440u, 1080u, 0u}, /* LowPower-Binned-FES-1440x1080 */
    {4224u, 2376u, 120u, 0u, 2u, 0u, 0u, 1u, 2112u, 2376u, 2u},    /* Video-120 */
    {2112u, 1188u, 240u, 1u, 0u, 0u, 0u, 0u, 0u, 0u, 0u},          /* Video-Binned-240 */
    {2112u, 1188u, 240u, 1u, 0u, 0u, 0u, 1u, 1536u, 864u, 0u},     /* Video-Binned-FES-240 */
};

/* Exact FigCaptureStreamFormats from 20H392 D22/AVCaptureSession.plist (lines 1103-1129). */
static const struct PicassoStreamFormatSpec kFrontFormats[4] = {
    {3088u, 2320u, 30u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u},           /* Photo */
    {3840u, 2160u, 30u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u},           /* Video-30 */
    {3856u, 1170u, 60u, 1u, 0u, 3840u, 1080u, 0u, 0u, 0u, 0u},     /* Video-60-Binned */
    {3856u, 1170u, 60u, 1u, 0u, 2880u, 1080u, 1u, 1440u, 1080u, 0u}, /* LowPower-FES-60-Binned */
};

struct PicassoCaptureDevice;

struct PicassoOutputSlot {
    const char *name;
    CFDictionaryRef config;
    int enabled;
    void *handlerBlock;
};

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
    struct PicassoOutputSlot outputs[4];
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
static OSStatus (*pCMVideoFormatDescriptionCreate)(CFAllocatorRef, uint32_t, int32_t, int32_t,
                                                   CFDictionaryRef, CMVideoFormatDescriptionRef *);

static CFStringRef *pPortTypeBack;
static CFStringRef *pPortTypeFront;
static CFStringRef *pPropSupportedPropsDict;
static CFStringRef *pPropTypeKey;
static CFStringRef *pPropTypeBoolean;
static CFStringRef *pPropTypeNumber;
static CFStringRef *pPropTypeString;
static CFStringRef *pPropTypeCollection;
static CFStringRef *pPropTypeClock;
static CFStringRef *pPropTypeBufferQueue;
static CFStringRef *pPropTypeFormatDesc;
static CFStringRef *pPropTypeEnum;
static CFStringRef *pDevPropStreamArray;
static CFStringRef *pDevPropClock;
static CFStringRef *pStrPropClock;
static CFStringRef *pStrPropBufferQueue;
static CFStringRef *pStrPropStillQueue;
static CFStringRef *pStrPropSupportedFormats;
static CFStringRef *pStrPropFormatIndex;
static CFStringRef *pStrPropFormatDesc;
static CFStringRef *pStrPropStillNow;
static CFStringRef *pStrPropUniqueID;
static CFStringRef *pStrPropModelID;
static CFStringRef *pStrPropManufacturer;
static CFStringRef *pStrPropLocalizedName;
static CFStringRef *pStrPropNonLocalizedName;
static CFStringRef *pStrPropMinFps;
static CFStringRef *pStrPropMaxFps;
static CFStringRef *pStrPropMaxAllowedFps;
static CFStringRef *pStrPropSuspendedByUser;
static CFStringRef *pStrPropDeferAttachments;
static CFStringRef *pStrNotifStarted;
static CFStringRef *pStrNotifStopped;
#ifndef PICASSO_H13ISP_HOST_TEST
static CFStringRef *pAttMetaDict;
static CFStringRef *pAttOrigPts;
static CFStringRef *pMetaPortType;
static CFStringRef *pMetaExpTime;
static CFStringRef *pMetaAgc;
static CFStringRef *pMetaIsoBase;
static CFStringRef *pMetaCurFps;
static CFStringRef *pMetaAeStable;
static CFStringRef *pMetaAwbStable;
static CFStringRef *pMetaZoomFactor;
#endif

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
    pCMVideoFormatDescriptionCreate = picasso_test_CMVideoFormatDescriptionCreate;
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
    pCMVideoFormatDescriptionCreate =
        (OSStatus (*)(CFAllocatorRef, uint32_t, int32_t, int32_t, CFDictionaryRef, CMVideoFormatDescriptionRef *))
            dlsym(RTLD_DEFAULT, "CMVideoFormatDescriptionCreate");

    pPortTypeBack = sym_cfstr("kFigCapturePortType_BackFacingCamera");
    pPortTypeFront = sym_cfstr("kFigCapturePortType_FrontFacingCamera");
    pPropSupportedPropsDict = sym_cfstr("kFigCaptureProperty_SupportedPropertiesDictionary");
    pPropTypeKey = sym_cfstr("kFigCapturePropertyTypeKey");
    pPropTypeBoolean = sym_cfstr("kFigCapturePropertyType_Boolean");
    pPropTypeNumber = sym_cfstr("kFigCapturePropertyType_Number");
    pPropTypeString = sym_cfstr("kFigCapturePropertyType_String");
    pPropTypeCollection = sym_cfstr("kFigCapturePropertyType_Collection");
    pPropTypeClock = sym_cfstr("kFigCapturePropertyType_Clock");
    pPropTypeBufferQueue = sym_cfstr("kFigCapturePropertyType_BufferQueue");
    pPropTypeFormatDesc = sym_cfstr("kFigCapturePropertyType_FormatDescription");
    pPropTypeEnum = sym_cfstr("kFigCapturePropertyType_Enumeration");
    pDevPropStreamArray = sym_cfstr("kFigCaptureDeviceProperty_StreamArray");
    pDevPropClock = sym_cfstr("kFigCaptureDeviceProperty_Clock");
    pStrPropClock = sym_cfstr("kFigCaptureStreamProperty_Clock");
    pStrPropBufferQueue = sym_cfstr("kFigCaptureStreamProperty_BufferQueue");
    pStrPropStillQueue = sym_cfstr("kFigCaptureStreamProperty_StillImageBufferQueue");
    pStrPropSupportedFormats = sym_cfstr("kFigCaptureStreamProperty_SupportedFormatsArray");
    pStrPropFormatIndex = sym_cfstr("kFigCaptureStreamProperty_FormatIndex");
    pStrPropFormatDesc = sym_cfstr("kFigCaptureStreamProperty_FormatDescription");
    pStrPropStillNow = sym_cfstr("kFigCaptureStreamProperty_StillImageCaptureNow");
    pStrPropUniqueID = sym_cfstr("kFigCaptureStreamProperty_UniqueID");
    pStrPropModelID = sym_cfstr("kFigCaptureStreamProperty_ModelID");
    pStrPropManufacturer = sym_cfstr("kFigCaptureStreamProperty_Manufacturer");
    pStrPropLocalizedName = sym_cfstr("kFigCaptureStreamProperty_LocalizedName");
    pStrPropNonLocalizedName = sym_cfstr("kFigCaptureStreamProperty_NonLocalizedName");
    pStrPropMinFps = sym_cfstr("kFigCaptureStreamProperty_MinimumFrameRate");
    pStrPropMaxFps = sym_cfstr("kFigCaptureStreamProperty_MaximumFrameRate");
    pStrPropMaxAllowedFps = sym_cfstr("kFigCaptureStreamProperty_MaximumAllowedFrameRate");
    pStrPropSuspendedByUser = sym_cfstr("kFigCaptureStreamProperty_SuspendedByUser");
    pStrPropDeferAttachments = sym_cfstr("kFigCaptureStreamProperty_DeferAdditionOfAttachments");
    pStrNotifStarted = sym_cfstr("kFigCaptureStreamNotification_StreamStarted");
    pStrNotifStopped = sym_cfstr("kFigCaptureStreamNotification_StreamStopped");
    pAttMetaDict = sym_cfstr("kFigCaptureSampleBufferAttachmentKey_MetadataDictionary");
    pAttOrigPts = sym_cfstr("kFigCaptureSampleBufferAttachmentKey_OriginalPresentationTimeStamp");
    pMetaPortType = sym_cfstr("kFigCaptureStreamMetadata_PortType");
    pMetaExpTime = sym_cfstr("kFigCaptureStreamMetadata_ExposureTime");
    pMetaAgc = sym_cfstr("kFigCaptureStreamMetadata_AGC");
    pMetaIsoBase = sym_cfstr("kFigCaptureStreamMetadata_ISOBase");
    pMetaCurFps = sym_cfstr("kFigCaptureStreamMetadata_CurrentFrameRate");
    pMetaAeStable = sym_cfstr("kFigCaptureStreamMetadata_AEStable");
    pMetaAwbStable = sym_cfstr("kFigCaptureStreamMetadata_AWBStable");
    pMetaZoomFactor = sym_cfstr("kFigCaptureStreamMetadata_ZoomFactor");
}
#endif

static void ensure_syms(void) {
    (void)pthread_once(&gSymOnce, resolve_cm_syms);
}

static CFStringRef sym_or(CFStringRef *sym, CFStringRef fallback) {
    return (sym && *sym) ? *sym : fallback;
}

static void trace_cfkey(struct PicassoCamClient *cam, uint32_t stage, uint32_t a0, uint32_t a1,
                        int32_t rc, CFStringRef key) {
    if (!cam) return;
    char buf[33];
    memset(buf, 0, sizeof(buf));
    if (key) {
        if (!CFStringGetCString(key, buf, sizeof(buf), kCFStringEncodingUTF8)) {
            strncpy(buf, "<non-utf8>", sizeof(buf) - 1u);
        }
    } else {
        strncpy(buf, "<null>", sizeof(buf) - 1u);
    }
    (void)picasso_cam_client_trace(cam, stage, a0, a1, (uint32_t)rc, buf);
}

static void trace_tag(struct PicassoCamClient *cam, uint32_t stage, uint32_t a0, uint32_t a1,
                      int32_t rc, const char *tag) {
    if (!cam) return;
    (void)picasso_cam_client_trace(cam, stage, a0, a1, (uint32_t)rc, tag ? tag : "");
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

static void dict_set_f64(CFMutableDictionaryRef dict, CFStringRef key, double value) {
    CFNumberRef num = CFNumberCreate(kCFAllocatorDefault, kCFNumberFloat64Type, &value);
    if (num) {
        CFDictionarySetValue(dict, key, num);
        CFRelease(num);
    }
}

static void add_supported_prop_rw(CFMutableDictionaryRef dict, CFStringRef key,
                                  CFStringRef propType, CFStringRef access) {
    if (!dict || !key || !propType) return;
    CFMutableDictionaryRef meta = CFDictionaryCreateMutable(
        kCFAllocatorDefault, 3, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (!meta) return;
    CFDictionarySetValue(meta, sym_or(pPropTypeKey, CFSTR("Type")), propType);
    CFDictionarySetValue(meta, CFSTR("PropertyType"), propType);
    if (access) {
        CFDictionarySetValue(meta, CFSTR("ReadWriteStatus"), access);
    }
    CFDictionarySetValue(dict, key, meta);
    CFRelease(meta);
}

static void add_supported_prop(CFMutableDictionaryRef dict, CFStringRef key, CFStringRef propType) {
    add_supported_prop_rw(dict, key, propType, CFSTR("ReadOnly"));
}

static CFDictionaryRef build_device_supported_props(void) {
    CFMutableDictionaryRef d = CFDictionaryCreateMutable(
        kCFAllocatorDefault, 8, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (!d) return NULL;
    CFStringRef tColl = sym_or(pPropTypeCollection, CFSTR("Collection"));
    add_supported_prop(d, sym_or(pDevPropStreamArray, CFSTR("StreamArray")), tColl);
    add_supported_prop(d, sym_or(pDevPropClock, CFSTR("Clock")),
                       sym_or(pPropTypeClock, CFSTR("Clock")));
    add_supported_prop(d, CFSTR("SynchronizedStreamsGroups"), tColl);
    add_supported_prop(d, CFSTR("UnitInfo"), tColl);
    return d;
}

static CFDictionaryRef build_stream_supported_props(void) {
    CFMutableDictionaryRef d = CFDictionaryCreateMutable(
        kCFAllocatorDefault, 56, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (!d) return NULL;
    CFStringRef tBool = sym_or(pPropTypeBoolean, CFSTR("Boolean"));
    CFStringRef tNum = sym_or(pPropTypeNumber, CFSTR("Number"));
    CFStringRef tStr = sym_or(pPropTypeString, CFSTR("String"));
    CFStringRef tColl = sym_or(pPropTypeCollection, CFSTR("Collection"));
    CFStringRef tClk = sym_or(pPropTypeClock, CFSTR("Clock"));
    CFStringRef tBq = sym_or(pPropTypeBufferQueue, CFSTR("BufferQueue"));
    CFStringRef tFmt = sym_or(pPropTypeFormatDesc, CFSTR("FormatDescription"));
    CFStringRef tEnum = sym_or(pPropTypeEnum, CFSTR("Enumeration"));
    CFStringRef aRO = CFSTR("ReadOnly");
    CFStringRef aRW = CFSTR("ReadWrite");
    CFStringRef aWO = CFSTR("WriteOnly");

    add_supported_prop_rw(d, sym_or(pStrPropSupportedFormats, CFSTR("SupportedFormatsArray")), tColl, aRO);
    add_supported_prop_rw(d, CFSTR("PortType"), tStr, aRO);
    add_supported_prop_rw(d, CFSTR("ModuleInfo"), tColl, aRO);
    add_supported_prop_rw(d, CFSTR("SensorID"), tNum, aRO);
    add_supported_prop_rw(d, CFSTR("SensorIDString"), tStr, aRO);
    add_supported_prop_rw(d, sym_or(pStrPropUniqueID, CFSTR("UniqueID")), tStr, aRO);
    add_supported_prop_rw(d, sym_or(pStrPropModelID, CFSTR("ModelID")), tStr, aRO);
    add_supported_prop_rw(d, sym_or(pStrPropManufacturer, CFSTR("Manufacturer")), tStr, aRO);
    add_supported_prop_rw(d, sym_or(pStrPropLocalizedName, CFSTR("LocalizedName")), tStr, aRO);
    add_supported_prop_rw(d, sym_or(pStrPropNonLocalizedName, CFSTR("NonLocalizedName")), tStr, aRO);
    add_supported_prop_rw(d, sym_or(pStrPropFormatIndex, CFSTR("FormatIndex")), tNum, aRW);
    add_supported_prop_rw(d, sym_or(pStrPropFormatDesc, CFSTR("FormatDescription")), tFmt, aRO);
    add_supported_prop_rw(d, sym_or(pStrPropMinFps, CFSTR("MinimumFrameRate")), tNum, aRW);
    add_supported_prop_rw(d, sym_or(pStrPropMaxFps, CFSTR("MaximumFrameRate")), tNum, aRW);
    add_supported_prop_rw(d, sym_or(pStrPropMaxAllowedFps, CFSTR("MaximumAllowedFrameRate")), tNum, aRO);
    add_supported_prop_rw(d, sym_or(pStrPropClock, CFSTR("Clock")), tClk, aRO);
    add_supported_prop_rw(d, sym_or(pStrPropBufferQueue, CFSTR("BufferQueue")), tBq, aRW);
    add_supported_prop_rw(d, sym_or(pStrPropStillQueue, CFSTR("StillImageBufferQueue")), tBq, aRW);
    add_supported_prop_rw(d, sym_or(pStrPropStillNow, CFSTR("StillImageCaptureNow")), tBool, aWO);
    add_supported_prop_rw(d, sym_or(pStrPropSuspendedByUser, CFSTR("SuspendedByUser")), tBool, aRW);
    add_supported_prop_rw(d, sym_or(pStrPropDeferAttachments, CFSTR("DeferAdditionOfAttachments")), tBool, aRW);
    add_supported_prop_rw(d, CFSTR("VideoOutputConfigurations"), tColl, aRW);
    add_supported_prop_rw(d, CFSTR("VideoOutputsEnabled"), tColl, aRW);
    add_supported_prop_rw(d, CFSTR("VideoOutputHandlers"), tColl, aWO);
    add_supported_prop_rw(d, CFSTR("VideoOutputsColorInfo"), tColl, aRO);
    add_supported_prop_rw(d, CFSTR("MultiOutputSupport"), tBool, aRO);
    add_supported_prop_rw(d, CFSTR("SupportedColorSpaces"), tColl, aRO);
    add_supported_prop_rw(d, CFSTR("HasAutoFocusPositionSensor"), tBool, aRO);
    add_supported_prop_rw(d, CFSTR("TorchAvailable"), tBool, aRO);
    add_supported_prop_rw(d, CFSTR("TorchSupported"), tBool, aRO);
    add_supported_prop_rw(d, CFSTR("TorchActive"), tBool, aRO);
    add_supported_prop_rw(d, CFSTR("TorchLevel"), tNum, aRW);
    add_supported_prop_rw(d, CFSTR("TorchOverheated"), tBool, aRO);
    add_supported_prop_rw(d, CFSTR("HasTorch"), tBool, aRO);
    add_supported_prop_rw(d, CFSTR("HasFlash"), tBool, aRO);
    add_supported_prop_rw(d, CFSTR("FlashSupported"), tBool, aRO);
    add_supported_prop_rw(d, CFSTR("FlashActive"), tBool, aRO);
    add_supported_prop_rw(d, CFSTR("FlashOverheated"), tBool, aRO);
    add_supported_prop_rw(d, CFSTR("FlashMode"), tEnum, aRW);
    add_supported_prop_rw(d, CFSTR("PixelSize"), tNum, aRO);
    add_supported_prop_rw(d, CFSTR("ZoomFactor"), tNum, aRW);
    add_supported_prop_rw(d, CFSTR("MaxZoomFactor"), tNum, aRO);
    add_supported_prop_rw(d, CFSTR("FocalLength"), tNum, aRO);
    add_supported_prop_rw(d, CFSTR("LensFNumber"), tNum, aRO);
    return d;
}

static CFDictionaryRef build_format_dict(const struct PicassoStreamFormatSpec *spec, uint32_t idx, uint32_t isFront) {
    CFMutableDictionaryRef d = CFDictionaryCreateMutable(
        kCFAllocatorDefault, 32, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (!d) return NULL;
    const int32_t outW = (int32_t)(spec->cropW ? spec->cropW : spec->width);
    const int32_t outH = (int32_t)(spec->cropH ? spec->cropH : spec->height);
    if (pCMVideoFormatDescriptionCreate) {
        CMVideoFormatDescriptionRef fmtDesc = NULL;
        if (pCMVideoFormatDescriptionCreate(
                kCFAllocatorDefault, (uint32_t)kCVPixelFormatType_420YpCbCr8BiPlanarFullRange,
                outW, outH, NULL, &fmtDesc) == 0 && fmtDesc) {
            CFDictionarySetValue(d, CFSTR("FormatDescription"), fmtDesc);
            CFRelease(fmtDesc);
        }
    }
    dict_set_i32(d, CFSTR("SensorWidth"), (int32_t)spec->width);
    dict_set_i32(d, CFSTR("SensorHeight"), (int32_t)spec->height);
    dict_set_i32(d, CFSTR("Width"), (int32_t)spec->width);
    dict_set_i32(d, CFSTR("Height"), (int32_t)spec->height);
    dict_set_i32(d, CFSTR("VideoMaxWidth"), outW);
    dict_set_i32(d, CFSTR("VideoMaxHeight"), outH);
    dict_set_i32(d, CFSTR("HighResStillImageWidth"), outW);
    dict_set_i32(d, CFSTR("HighResStillImageHeight"), outH);
    dict_set_i32(d, CFSTR("MaxFrameRate"), (int32_t)spec->maxFps);
    dict_set_i32(d, CFSTR("MinFrameRate"), 15);
    dict_set_f64(d, CFSTR("VideoMinFrameRate"), 15.0);
    dict_set_f64(d, CFSTR("VideoMaxFrameRate"), (double)spec->maxFps);
    dict_set_f64(d, CFSTR("VideoFieldOfView"), isFront ? 78.0 : 76.0);
    dict_set_i32(d, CFSTR("VideoMinIntegrationTime"), 100);
    dict_set_i32(d, CFSTR("VideoMaxIntegrationTime"), 66666);
    dict_set_i32(d, CFSTR("VideoRawBitDepth"), 10);
    dict_set_f64(d, CFSTR("ISOBase"), 50.0);
    dict_set_f64(d, CFSTR("DefaultAEMaxGain"), 16.0);
    dict_set_i32(d, CFSTR("FormatIndex"), (int32_t)idx);
    dict_set_i32(d, CFSTR("PixelFormat"), (int32_t)kCVPixelFormatType_420YpCbCr8BiPlanarFullRange);
    CFBooleanRef binned = spec->binned ? kCFBooleanTrue : kCFBooleanFalse;
    CFDictionarySetValue(d, CFSTR("Binned"), binned);
    CFDictionarySetValue(d, CFSTR("VideoIsBinned"), binned);
    dict_set_i32(d, CFSTR("VideoBinningFactorHorizontal"), spec->binned ? 2 : 1);
    dict_set_i32(d, CFSTR("VideoBinningFactorVertical"), spec->binned ? 2 : 1);
    if (spec->autoFocusSystem) {
        dict_set_i32(d, CFSTR("AutoFocusSystem"), (int32_t)spec->autoFocusSystem);
    }
    if (spec->cropW && spec->cropH) {
        dict_set_i32(d, CFSTR("SensorCropWidth"), (int32_t)spec->cropW);
        dict_set_i32(d, CFSTR("SensorCropHeight"), (int32_t)spec->cropH);
    }
    if (spec->fes) {
        CFDictionarySetValue(d, CFSTR("FES"), kCFBooleanTrue);
        if (spec->fesW) dict_set_i32(d, CFSTR("FESWidth"), (int32_t)spec->fesW);
        if (spec->fesH) dict_set_i32(d, CFSTR("FESHeight"), (int32_t)spec->fesH);
        if (spec->fesBinH) dict_set_i32(d, CFSTR("FESBinningFactorHorizontal"), (int32_t)spec->fesBinH);
    }
    CFDictionarySetValue(d, CFSTR("VideoSupported"), kCFBooleanTrue);
    CFDictionarySetValue(d, CFSTR("StillImageSupported"), kCFBooleanTrue);
    return d;
}

static CFArrayRef build_supported_formats(const struct PicassoCaptureStream *st) {
    const struct PicassoStreamFormatSpec *specs = st->isFront ? kFrontFormats : kBackFormats;
    const uint32_t count = st->isFront ? 4u : 10u;
    CFMutableArrayRef arr = CFArrayCreateMutable(kCFAllocatorDefault, (CFIndex)count, &kCFTypeArrayCallBacks);
    if (!arr) return NULL;
    for (uint32_t i = 0; i < count; ++i) {
        CFDictionaryRef fd = build_format_dict(&specs[i], i, st->isFront);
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

static int find_output_slot_idx(CFStringRef key) {
    if (!key) return -1;
    if (CFEqual(key, CFSTR("PrimaryScaler"))) return 0;
    if (CFEqual(key, CFSTR("SecondaryScaler"))) return 1;
    if (CFEqual(key, CFSTR("StillImage"))) return 2;
    if (CFEqual(key, CFSTR("StillImageRaw"))) return 3;
    return -1;
}

static void attach_frame_metadata(const struct PicassoCaptureStream *st, CVPixelBufferRef pb,
                                  CMSampleBufferRef sbuf, CMTime pts) {
#ifdef PICASSO_H13ISP_HOST_TEST
    (void)st; (void)pb; (void)sbuf; (void)pts;
#else
    if (!pb) return;
    CVBufferSetAttachment(pb, kCVImageBufferColorPrimariesKey,
                          kCVImageBufferColorPrimaries_ITU_R_709_2, kCVAttachmentMode_ShouldPropagate);
    CVBufferSetAttachment(pb, kCVImageBufferTransferFunctionKey,
                          kCVImageBufferTransferFunction_ITU_R_709_2, kCVAttachmentMode_ShouldPropagate);
    CVBufferSetAttachment(pb, kCVImageBufferYCbCrMatrixKey,
                          kCVImageBufferYCbCrMatrix_ITU_R_709_2, kCVAttachmentMode_ShouldPropagate);

    CFMutableDictionaryRef meta = CFDictionaryCreateMutable(
        kCFAllocatorDefault, 10, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (!meta) return;

    CFStringRef pt = st->isFront
        ? sym_or(pPortTypeFront, CFSTR("PortTypeFront"))
        : sym_or(pPortTypeBack, CFSTR("PortTypeBack"));
    CFDictionarySetValue(meta, sym_or(pMetaPortType, CFSTR("PortType")), pt);
    dict_set_f64(meta, sym_or(pMetaExpTime, CFSTR("ExposureTime")), 0.016);
    dict_set_f64(meta, sym_or(pMetaAgc, CFSTR("AGC")), (double)(st->ae.gainQ8 ? st->ae.gainQ8 : 256u) / 256.0);
    dict_set_f64(meta, sym_or(pMetaIsoBase, CFSTR("ISOBase")), 50.0);
    dict_set_f64(meta, sym_or(pMetaCurFps, CFSTR("CurrentFrameRate")), (double)(st->maxFps ? st->maxFps : 30u));
    CFDictionarySetValue(meta, sym_or(pMetaAeStable, CFSTR("AEStable")), kCFBooleanTrue);
    CFDictionarySetValue(meta, sym_or(pMetaAwbStable, CFSTR("AWBStable")), kCFBooleanTrue);
    dict_set_f64(meta, sym_or(pMetaZoomFactor, CFSTR("ZoomFactor")), 1.0);

    CFDictionaryRef ptsDict = CMTimeCopyAsDictionary(pts, kCFAllocatorDefault);
    if (ptsDict) {
        CFStringRef kOrigPts = sym_or(pAttOrigPts, CFSTR("OriginalPresentationTimeStamp"));
        CVBufferSetAttachment(pb, kOrigPts, ptsDict, kCVAttachmentMode_ShouldPropagate);
        CFDictionarySetValue(meta, kOrigPts, ptsDict);
        if (sbuf) CMSetAttachment(sbuf, kOrigPts, ptsDict, kCMAttachmentMode_ShouldPropagate);
        CFRelease(ptsDict);
    }

    CFStringRef kMeta = sym_or(pAttMetaDict, CFSTR("MetadataDictionary"));
    CVBufferSetAttachment(pb, kMeta, meta, kCVAttachmentMode_ShouldPropagate);
    if (sbuf) CMSetAttachment(sbuf, kMeta, meta, kCMAttachmentMode_ShouldPropagate);
    CFRelease(meta);
#endif
}

static int emit_nv12_sample_buffer(struct PicassoCaptureStream *st, const uint8_t *raw10,
                                   uint32_t rawW, uint32_t rawH, uint32_t rawStride,
                                   uint32_t bayer, uint64_t tsNs, void *targetQueue,
                                   void *handlerBlockCopy) {
    if (!raw10 || (!targetQueue && !handlerBlockCopy)) return -1;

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

    CMSampleTimingInfo timing;
    memset(&timing, 0, sizeof(timing));
    timing.duration = CMTimeMake(1, (int32_t)(st->maxFps ? st->maxFps : 30u));
    timing.presentationTimeStamp = CMTimeMake((int64_t)(tsNs ? tsNs : 1u), 1000000000);
    timing.decodeTimeStamp = kCMTimeInvalid;

    int eq = 0;
    if (handlerBlockCopy) {
        attach_frame_metadata(st, pb, NULL, timing.presentationTimeStamp);
#ifndef PICASSO_H13ISP_HOST_TEST
        typedef void (^PicassoPBHandler)(CVPixelBufferRef, CMTime, OSStatus);
        PicassoPBHandler blk = (PicassoPBHandler)handlerBlockCopy;
        blk(pb, timing.presentationTimeStamp, 0);
#endif
    }

    if (targetQueue && pCMBufferQueueEnqueue) {
        CMVideoFormatDescriptionRef fmt = NULL;
        OSStatus stFmt = CMVideoFormatDescriptionCreateForImageBuffer(kCFAllocatorDefault, pb, &fmt);
        if (stFmt == 0 && fmt) {
            CMSampleBufferRef sbuf = NULL;
            OSStatus stSb = CMSampleBufferCreateReadyWithImageBuffer(kCFAllocatorDefault, pb, fmt, &timing, &sbuf);
            CFRelease(fmt);
            if (stSb == 0 && sbuf) {
                attach_frame_metadata(st, pb, sbuf, timing.presentationTimeStamp);
                eq = pCMBufferQueueEnqueue(targetQueue, sbuf);
                CFRelease(sbuf);
            } else {
                eq = -1;
            }
        } else {
            eq = -1;
        }
    }

    CFRelease(pb);
    return eq;
}

static void *stream_worker(void *arg) {
    struct PicassoCaptureStream *st = (struct PicassoCaptureStream *)arg;
    struct PicassoCaptureDevice *dev = st->device;
    uint32_t emitted = 0u;
    int loggedDeqErr = 0;

    while (1) {
        pthread_mutex_lock(&st->lock);
        int running = st->running;
        void *previewQ = st->bufferQueue ? (void *)(uintptr_t)CFRetain((CFTypeRef)st->bufferQueue) : NULL;
        void *stillQ = st->stillBufferQueue ? (void *)(uintptr_t)CFRetain((CFTypeRef)st->stillBufferQueue) : NULL;
        void *previewBlk = NULL;
        void *stillBlk = NULL;
#ifndef PICASSO_H13ISP_HOST_TEST
        if (st->outputs[0].enabled && st->outputs[0].handlerBlock) {
            previewBlk = Block_copy(st->outputs[0].handlerBlock);
        }
        if (st->outputs[2].enabled && st->outputs[2].handlerBlock) {
            stillBlk = Block_copy(st->outputs[2].handlerBlock);
        }
#endif
        int wantStill = st->stillPending;
        uint32_t flashMode = st->flashMode;
        pthread_mutex_unlock(&st->lock);

        if (!running) {
            if (previewQ) CFRelease((CFTypeRef)previewQ);
            if (stillQ) CFRelease((CFTypeRef)stillQ);
#ifndef PICASSO_H13ISP_HOST_TEST
            if (previewBlk) Block_release(previewBlk);
            if (stillBlk) Block_release(stillBlk);
#endif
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

            int previewEq = -1;
            if (previewQ || previewBlk) {
                previewEq = emit_nv12_sample_buffer(st, rawPtr, rw, rh, rstride, st->bayerOrder,
                                                    dresp.timestampNs, previewQ, previewBlk);
            }
            if (emitted < 3u && dev->camOpen) {
                trace_tag(&dev->cam, 22u, emitted, dresp.frameSeq, previewEq, "EmitFrame");
            }
            ++emitted;
            if (wantStill) {
                if (stillQ || stillBlk) {
                    (void)emit_nv12_sample_buffer(st, rawPtr, rw, rh, rstride, st->bayerOrder,
                                                  dresp.timestampNs, stillQ, stillBlk);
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
            if (!loggedDeqErr && drc != 0 && dev->camOpen) {
                loggedDeqErr = 1;
                trace_tag(&dev->cam, 23u, st->sensorId, 0u, drc, "DequeueErr");
            }
            sleep_ms(5u);
        }

        if (previewQ) CFRelease((CFTypeRef)previewQ);
        if (stillQ) CFRelease((CFTypeRef)stillQ);
#ifndef PICASSO_H13ISP_HOST_TEST
        if (previewBlk) Block_release(previewBlk);
        if (stillBlk) Block_release(stillBlk);
#endif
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
    for (int i = 0; i < 4; ++i) {
        if (st->outputs[i].config) {
            CFRelease(st->outputs[i].config);
            st->outputs[i].config = NULL;
        }
#ifndef PICASSO_H13ISP_HOST_TEST
        if (st->outputs[i].handlerBlock) {
            Block_release(st->outputs[i].handlerBlock);
            st->outputs[i].handlerBlock = NULL;
        }
#endif
    }
    pthread_mutex_unlock(&st->lock);
    (void)pthread_mutex_destroy(&st->lock);
}

static int32_t picasso_stream_copy_property(void *obj, CFStringRef key, CFAllocatorRef alloc, void *outVal) {
    (void)alloc;
    struct PicassoCaptureStream *st = (struct PicassoCaptureStream *)pCMBaseObjectGetDerivedStorage(obj);
    if (!st || !key || !outVal) return kPicassoFigErrParam;

    int32_t rc = kPicassoFigErrPropNotFound;
    if (key_matches(key, pPropSupportedPropsDict, CFSTR("SupportedPropertiesDictionary"), NULL)) {
        CFDictionaryRef dict = build_stream_supported_props();
        *(CFTypeRef *)outVal = dict;
        rc = dict ? 0 : kPicassoFigErrAlloc;
    } else if (key_matches(key, pStrPropSupportedFormats, CFSTR("SupportedFormatsArray"), NULL)) {
        CFArrayRef arr = build_supported_formats(st);
        *(CFTypeRef *)outVal = arr;
        rc = arr ? 0 : kPicassoFigErrAlloc;
    } else if (key_matches(key, NULL, CFSTR("PortType"), NULL)) {
        CFStringRef pt = st->isFront
                             ? ((pPortTypeFront && *pPortTypeFront) ? *pPortTypeFront : CFSTR("PortTypeFront"))
                             : ((pPortTypeBack && *pPortTypeBack) ? *pPortTypeBack : CFSTR("PortTypeBack"));
        *(CFTypeRef *)outVal = CFRetain(pt);
        rc = 0;
    } else if (key_matches(key, NULL, CFSTR("ModuleInfo"), NULL)) {
        CFMutableDictionaryRef mi = CFDictionaryCreateMutable(
            kCFAllocatorDefault, 8, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        if (mi) {
            int32_t sidNum = st->isFront ? 0x0354 : 0x0343;
            CFStringRef sidStr = st->isFront ? CFSTR("0x0354") : CFSTR("0x0343");
            CFStringRef ptStr = st->isFront ? CFSTR("PortTypeFront") : CFSTR("PortTypeBack");
            CFBooleanRef hasRearLight = st->isFront ? kCFBooleanFalse : kCFBooleanTrue;
            dict_set_i32(mi, CFSTR("SensorID"), sidNum);
            CFDictionarySetValue(mi, CFSTR("SensorIDString"), sidStr);
            CFDictionarySetValue(mi, CFSTR("PortType"), ptStr);
            CFDictionarySetValue(mi, CFSTR("HasFlash"), hasRearLight);
            CFDictionarySetValue(mi, CFSTR("HasTorch"), hasRearLight);
            CFDictionarySetValue(mi, CFSTR("TorchSupported"), hasRearLight);
            *(CFTypeRef *)outVal = mi;
            rc = 0;
        } else {
            rc = kPicassoFigErrAlloc;
        }
    } else if (key_matches(key, NULL, CFSTR("SensorID"), NULL)) {
        int32_t sidNum = st->isFront ? 0x0354 : 0x0343;
        *(CFTypeRef *)outVal = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &sidNum);
        rc = *(CFTypeRef *)outVal ? 0 : kPicassoFigErrAlloc;
    } else if (key_matches(key, NULL, CFSTR("SensorIDString"), NULL)) {
        CFStringRef sid = st->isFront ? CFSTR("0x0354") : CFSTR("0x0343");
        *(CFTypeRef *)outVal = CFRetain(sid);
        rc = 0;
    } else if (key_matches(key, pStrPropUniqueID, CFSTR("UniqueID"), NULL) ||
               key_matches(key, pStrPropModelID, CFSTR("ModelID"), NULL)) {
        CFStringRef uid = st->isFront
                              ? CFSTR("com.apple.avfoundation.avcapturedevice.built-in_video:1")
                              : CFSTR("com.apple.avfoundation.avcapturedevice.built-in_video:0");
        *(CFTypeRef *)outVal = CFRetain(uid);
        rc = 0;
    } else if (key_matches(key, pStrPropManufacturer, CFSTR("Manufacturer"), NULL)) {
        *(CFTypeRef *)outVal = CFRetain(CFSTR("Apple Inc."));
        rc = 0;
    } else if (key_matches(key, pStrPropLocalizedName, CFSTR("LocalizedName"), NULL) ||
               key_matches(key, pStrPropNonLocalizedName, CFSTR("NonLocalizedName"), NULL)) {
        CFStringRef nm = st->isFront ? CFSTR("Front Camera") : CFSTR("Back Camera");
        *(CFTypeRef *)outVal = CFRetain(nm);
        rc = 0;
    } else if (key_matches(key, NULL, CFSTR("TorchAvailable"), NULL) ||
               key_matches(key, NULL, CFSTR("TorchSupported"), NULL) ||
               key_matches(key, NULL, CFSTR("HasTorch"), NULL) ||
               key_matches(key, NULL, CFSTR("HasFlash"), NULL) ||
               key_matches(key, NULL, CFSTR("FlashSupported"), NULL)) {
        *(CFTypeRef *)outVal = CFRetain(st->isFront ? kCFBooleanFalse : kCFBooleanTrue);
        rc = 0;
    } else if (key_matches(key, NULL, CFSTR("TorchOverheated"), NULL) ||
               key_matches(key, NULL, CFSTR("FlashActive"), NULL) ||
               key_matches(key, NULL, CFSTR("FlashOverheated"), NULL) ||
               key_matches(key, pStrPropSuspendedByUser, CFSTR("SuspendedByUser"), NULL) ||
               key_matches(key, pStrPropDeferAttachments, CFSTR("DeferAdditionOfAttachments"), NULL)) {
        *(CFTypeRef *)outVal = CFRetain(kCFBooleanFalse);
        rc = 0;
    } else if (key_matches(key, NULL, CFSTR("TorchActive"), NULL)) {
        pthread_mutex_lock(&st->lock);
        int active = st->torchActive;
        pthread_mutex_unlock(&st->lock);
        *(CFTypeRef *)outVal = CFRetain(active ? kCFBooleanTrue : kCFBooleanFalse);
        rc = 0;
    } else if (key_matches(key, NULL, CFSTR("TorchLevel"), NULL)) {
        pthread_mutex_lock(&st->lock);
        float lvl = st->torchLevel;
        pthread_mutex_unlock(&st->lock);
        *(CFTypeRef *)outVal = CFNumberCreate(kCFAllocatorDefault, kCFNumberFloatType, &lvl);
        rc = *(CFTypeRef *)outVal ? 0 : kPicassoFigErrAlloc;
    } else if (key_matches(key, pStrPropFormatIndex, CFSTR("FormatIndex"), NULL)) {
        int32_t idx = (int32_t)st->formatIndex;
        *(CFTypeRef *)outVal = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &idx);
        rc = *(CFTypeRef *)outVal ? 0 : kPicassoFigErrAlloc;
    } else if (key_matches(key, pStrPropFormatDesc, CFSTR("FormatDescription"), NULL)) {
        if (pCMVideoFormatDescriptionCreate) {
            CMVideoFormatDescriptionRef fmt = NULL;
            OSStatus stFmt = pCMVideoFormatDescriptionCreate(
                kCFAllocatorDefault, (uint32_t)kCVPixelFormatType_420YpCbCr8BiPlanarFullRange,
                (int32_t)st->outW, (int32_t)st->outH, NULL, &fmt);
            if (stFmt == 0 && fmt) {
                *(CFTypeRef *)outVal = fmt;
                rc = 0;
            }
        }
    } else if (key_matches(key, pStrPropMinFps, CFSTR("MinimumFrameRate"), NULL)) {
        int32_t f = (int32_t)st->minFps;
        *(CFTypeRef *)outVal = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &f);
        rc = *(CFTypeRef *)outVal ? 0 : kPicassoFigErrAlloc;
    } else if (key_matches(key, pStrPropMaxFps, CFSTR("MaximumFrameRate"), NULL)) {
        int32_t f = (int32_t)st->maxFps;
        *(CFTypeRef *)outVal = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &f);
        rc = *(CFTypeRef *)outVal ? 0 : kPicassoFigErrAlloc;
    } else if (key_matches(key, pStrPropMaxAllowedFps, CFSTR("MaximumAllowedFrameRate"), NULL)) {
        int32_t f = st->isFront ? 30 : 60;
        *(CFTypeRef *)outVal = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &f);
        rc = *(CFTypeRef *)outVal ? 0 : kPicassoFigErrAlloc;
    } else if (key_matches(key, pStrPropClock, CFSTR("Clock"), NULL)) {
        if (pCMClockGetHostTimeClock) {
            CMClockRef clk = pCMClockGetHostTimeClock();
            if (clk) {
                *(CFTypeRef *)outVal = CFRetain((CFTypeRef)clk);
                rc = 0;
            }
        }
    } else if (key_matches(key, NULL, CFSTR("PixelSize"), NULL)) {
        float ps = 1.22f;
        *(CFTypeRef *)outVal = CFNumberCreate(kCFAllocatorDefault, kCFNumberFloatType, &ps);
        rc = *(CFTypeRef *)outVal ? 0 : kPicassoFigErrAlloc;
    } else if (key_matches(key, NULL, CFSTR("ZoomFactor"), NULL)) {
        float zf = 1.0f;
        *(CFTypeRef *)outVal = CFNumberCreate(kCFAllocatorDefault, kCFNumberFloatType, &zf);
        rc = *(CFTypeRef *)outVal ? 0 : kPicassoFigErrAlloc;
    } else if (key_matches(key, NULL, CFSTR("MaxZoomFactor"), NULL)) {
        float mz = 10.0f;
        *(CFTypeRef *)outVal = CFNumberCreate(kCFAllocatorDefault, kCFNumberFloatType, &mz);
        rc = *(CFTypeRef *)outVal ? 0 : kPicassoFigErrAlloc;
    } else if (key_matches(key, NULL, CFSTR("FocalLength"), NULL)) {
        float fl = st->isFront ? 2.8f : 4.2f;
        *(CFTypeRef *)outVal = CFNumberCreate(kCFAllocatorDefault, kCFNumberFloatType, &fl);
        rc = *(CFTypeRef *)outVal ? 0 : kPicassoFigErrAlloc;
    } else if (key_matches(key, NULL, CFSTR("LensFNumber"), NULL)) {
        float fn = st->isFront ? 2.2f : 1.89f;
        *(CFTypeRef *)outVal = CFNumberCreate(kCFAllocatorDefault, kCFNumberFloatType, &fn);
        rc = *(CFTypeRef *)outVal ? 0 : kPicassoFigErrAlloc;
    } else if (key_matches(key, NULL, CFSTR("MultiOutputSupport"), NULL)) {
        *(CFTypeRef *)outVal = CFRetain(kCFBooleanTrue);
        rc = 0;
    } else if (key_matches(key, NULL, CFSTR("HasAutoFocusPositionSensor"), NULL)) {
        *(CFTypeRef *)outVal = CFRetain(kCFBooleanFalse);
        rc = 0;
    } else if (key_matches(key, NULL, CFSTR("SupportedColorSpaces"), NULL)) {
        CFMutableArrayRef cs = CFArrayCreateMutable(kCFAllocatorDefault, 1, &kCFTypeArrayCallBacks);
        if (cs) {
            int32_t srgb = 0;
            CFNumberRef n = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &srgb);
            if (n) { CFArrayAppendValue(cs, n); CFRelease(n); }
            *(CFTypeRef *)outVal = cs;
            rc = 0;
        } else {
            rc = kPicassoFigErrAlloc;
        }
    } else if (key_matches(key, NULL, CFSTR("VideoOutputConfigurations"), NULL) ||
               key_matches(key, NULL, CFSTR("VideoOutputsEnabled"), NULL)) {
        int isEn = key_matches(key, NULL, CFSTR("VideoOutputsEnabled"), NULL);
        CFMutableDictionaryRef d = CFDictionaryCreateMutable(
            kCFAllocatorDefault, 4, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        if (d) {
            pthread_mutex_lock(&st->lock);
            for (int i = 0; i < 4; ++i) {
                if (!st->outputs[i].name) continue;
                CFStringRef ok = CFStringCreateWithCString(kCFAllocatorDefault, st->outputs[i].name, kCFStringEncodingUTF8);
                if (ok) {
                    if (isEn) CFDictionarySetValue(d, ok, st->outputs[i].enabled ? kCFBooleanTrue : kCFBooleanFalse);
                    else if (st->outputs[i].config) CFDictionarySetValue(d, ok, st->outputs[i].config);
                    CFRelease(ok);
                }
            }
            pthread_mutex_unlock(&st->lock);
            *(CFTypeRef *)outVal = d;
            rc = 0;
        } else {
            rc = kPicassoFigErrAlloc;
        }
    } else if (key_matches(key, NULL, CFSTR("VideoOutputsColorInfo"), NULL)) {
        CFMutableDictionaryRef ci = CFDictionaryCreateMutable(
            kCFAllocatorDefault, 3, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        if (ci) {
#ifndef PICASSO_H13ISP_HOST_TEST
            CFDictionarySetValue(ci, CFSTR("CVImageBufferColorPrimaries"), kCVImageBufferColorPrimaries_ITU_R_709_2);
            CFDictionarySetValue(ci, CFSTR("CVImageBufferTransferFunction"), kCVImageBufferTransferFunction_ITU_R_709_2);
            CFDictionarySetValue(ci, CFSTR("CVImageBufferYCbCrMatrix"), kCVImageBufferYCbCrMatrix_ITU_R_709_2);
#endif
            *(CFTypeRef *)outVal = ci;
            rc = 0;
        } else {
            rc = kPicassoFigErrAlloc;
        }
    }
    if (st->device && st->device->camOpen) {
        trace_cfkey(&st->device->cam, 4u, st->streamIndex, st->isFront, rc, key);
    }
    return rc;
}

static int32_t picasso_stream_set_property(void *obj, CFStringRef key, CFTypeRef val) {
    struct PicassoCaptureStream *st = (struct PicassoCaptureStream *)pCMBaseObjectGetDerivedStorage(obj);
    if (!st || !key) return kPicassoFigErrParam;

    int32_t rc = 0;
    if (key_matches(key, NULL, CFSTR("TorchLevel"), NULL)) {
        float level = 0.0f;
        if (val && CFGetTypeID(val) == CFNumberGetTypeID()) {
            (void)CFNumberGetValue((CFNumberRef)val, kCFNumberFloatType, &level);
        }
        if (level < 0.0f) level = 0.0f;
        if (level > 1.0f) level = 1.0f;

        pthread_mutex_lock(&st->lock);
        int frc = 0;
        if (level <= 0.001f) {
            frc = picasso_cam_client_set_flash(&st->device->cam, kPicassoFlashModeOff, 0u, 0u, NULL);
            if (frc == 0) {
                st->torchActive = 0;
                st->torchLevel = 0.0f;
            }
        } else {
            const uint32_t ma = (uint32_t)(50.0f + level * 200.0f);
            frc = picasso_cam_client_set_flash(&st->device->cam, kPicassoFlashModeTorch, ma, 1500u, NULL);
            if (frc == 0) {
                st->torchActive = 1;
                st->torchLevel = level;
            }
        }
        pthread_mutex_unlock(&st->lock);
        rc = frc ? kPicassoFigErrUnsupported : 0;
    } else if (key_matches(key, NULL, CFSTR("FlashMode"), NULL)) {
        int32_t fm = 0;
        if (val && CFGetTypeID(val) == CFNumberGetTypeID()) {
            (void)CFNumberGetValue((CFNumberRef)val, kCFNumberSInt32Type, &fm);
        }
        pthread_mutex_lock(&st->lock);
        st->flashMode = (fm >= 0 && fm <= 2) ? (uint32_t)fm : kPicassoFlashModeOff;
        pthread_mutex_unlock(&st->lock);
    } else if (key_matches(key, pStrPropBufferQueue, CFSTR("BufferQueue"), NULL)) {
        pthread_mutex_lock(&st->lock);
        if (st->bufferQueue) CFRelease((CFTypeRef)st->bufferQueue);
        st->bufferQueue = val ? (void *)CFRetain(val) : NULL;
        pthread_mutex_unlock(&st->lock);
    } else if (key_matches(key, pStrPropStillQueue, CFSTR("StillImageBufferQueue"), NULL)) {
        pthread_mutex_lock(&st->lock);
        if (st->stillBufferQueue) CFRelease((CFTypeRef)st->stillBufferQueue);
        st->stillBufferQueue = val ? (void *)CFRetain(val) : NULL;
        pthread_mutex_unlock(&st->lock);
    } else if (key_matches(key, pStrPropFormatIndex, CFSTR("FormatIndex"), NULL)) {
        int32_t idx = 0;
        if (val && CFGetTypeID(val) == CFNumberGetTypeID()) {
            (void)CFNumberGetValue((CFNumberRef)val, kCFNumberSInt32Type, &idx);
        }
        pthread_mutex_lock(&st->lock);
        st->formatIndex = (idx >= 0) ? (uint32_t)idx : 0u;
        st->outW = 1280u;
        st->outH = 960u;
        pthread_mutex_unlock(&st->lock);
    } else if (key_matches(key, pStrPropStillNow, CFSTR("StillImageCaptureNow"), NULL)) {
        pthread_mutex_lock(&st->lock);
        st->stillPending = 1;
        pthread_mutex_unlock(&st->lock);
    } else if (key_matches(key, NULL, CFSTR("VideoOutputConfigurations"), NULL) ||
               key_matches(key, NULL, CFSTR("VideoOutputsEnabled"), NULL) ||
               key_matches(key, NULL, CFSTR("VideoOutputHandlers"), NULL)) {
        if (val && CFGetTypeID(val) == CFDictionaryGetTypeID()) {
            CFDictionaryRef d = (CFDictionaryRef)val;
            CFIndex cnt = CFDictionaryGetCount(d);
            if (cnt > 0) {
                const void **keys = (const void **)calloc((size_t)cnt, sizeof(void *));
                const void **vals = (const void **)calloc((size_t)cnt, sizeof(void *));
                if (keys && vals) {
                    int isCfg = key_matches(key, NULL, CFSTR("VideoOutputConfigurations"), NULL);
                    int isEn = key_matches(key, NULL, CFSTR("VideoOutputsEnabled"), NULL);
                    CFDictionaryGetKeysAndValues(d, keys, vals);
                    pthread_mutex_lock(&st->lock);
                    for (CFIndex i = 0; i < cnt; ++i) {
                        if (!keys[i] || CFGetTypeID(keys[i]) != CFStringGetTypeID()) continue;
                        int sidx = find_output_slot_idx((CFStringRef)keys[i]);
                        if (sidx < 0 || !vals[i]) continue;
                        if (isCfg && CFGetTypeID(vals[i]) == CFDictionaryGetTypeID()) {
                            if (st->outputs[sidx].config) CFRelease(st->outputs[sidx].config);
                            st->outputs[sidx].config = (CFDictionaryRef)CFRetain(vals[i]);
                        } else if (isEn && CFGetTypeID(vals[i]) == CFBooleanGetTypeID()) {
                            st->outputs[sidx].enabled = CFBooleanGetValue((CFBooleanRef)vals[i]) ? 1 : 0;
                        } else if (!isCfg && !isEn && CFGetTypeID(vals[i]) == CFDictionaryGetTypeID()) {
#ifndef PICASSO_H13ISP_HOST_TEST
                            CFTypeRef blk = CFDictionaryGetValue((CFDictionaryRef)vals[i], CFSTR("PixelBufferHandler"));
                            if (st->outputs[sidx].handlerBlock) {
                                Block_release(st->outputs[sidx].handlerBlock);
                                st->outputs[sidx].handlerBlock = NULL;
                            }
                            if (blk && blk != kCFNull && CFGetTypeID(blk) != CFNullGetTypeID()) {
                                st->outputs[sidx].handlerBlock = Block_copy((void *)blk);
                            }
#endif
                        }
                    }
                    pthread_mutex_unlock(&st->lock);
                }
                free(keys);
                free(vals);
            }
        }
    } else if (key_matches(key, pStrPropMinFps, CFSTR("MinimumFrameRate"), NULL) ||
               key_matches(key, pStrPropMaxFps, CFSTR("MaximumFrameRate"), NULL)) {
        rc = 0;
    }
    if (st->device && st->device->camOpen) {
        trace_cfkey(&st->device->cam, 5u, st->streamIndex, st->isFront, rc, key);
    }
    return rc;
}

static int32_t picasso_stream_start(void *streamObj) {
    struct PicassoCaptureStream *st = (struct PicassoCaptureStream *)pCMBaseObjectGetDerivedStorage(streamObj);
    if (!st || !st->device) return kPicassoFigErrParam;

    if (st->device->camOpen) {
        trace_tag(&st->device->cam, 7u, st->streamIndex, st->sensorId, 0, "StreamStart");
    }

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
    if (st->device->camOpen) {
        trace_tag(&st->device->cam, 21u, st->sensorId, sresp.width, rc, "StartStreamRC");
    }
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

    if (st->device->camOpen) {
        trace_tag(&st->device->cam, 8u, st->streamIndex, st->sensorId, 0, "StreamStop");
    }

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

static int32_t picasso_stream_add_attachments(void *streamObj, void *sbufVoid, CFDictionaryRef opts) {
    (void)streamObj;
    (void)opts;
#ifdef PICASSO_H13ISP_HOST_TEST
    (void)sbufVoid;
#else
    CMSampleBufferRef sbuf = (CMSampleBufferRef)sbufVoid;
    CVImageBufferRef pb = sbuf ? CMSampleBufferGetImageBuffer(sbuf) : NULL;
    if (pb && sbuf) {
        CFStringRef kMeta = sym_or(pAttMetaDict, CFSTR("MetadataDictionary"));
        CFStringRef kOrigPts = sym_or(pAttOrigPts, CFSTR("OriginalPresentationTimeStamp"));
        CFTypeRef meta = CVBufferCopyAttachment(pb, kMeta, NULL);
        if (meta) {
            CMSetAttachment(sbuf, kMeta, meta, kCMAttachmentMode_ShouldPropagate);
            CFRelease(meta);
        }
        CFTypeRef origPts = CVBufferCopyAttachment(pb, kOrigPts, NULL);
        if (origPts) {
            CMSetAttachment(sbuf, kOrigPts, origPts, kCMAttachmentMode_ShouldPropagate);
            CFRelease(origPts);
        }
    }
#endif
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
        if (dev->camOpen) {
            trace_tag(&dev->cam, 9u, dev->streamCount, 0u, 0, "DeviceInvalidate");
        }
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

    int32_t rc = kPicassoFigErrPropNotFound;
    if (key_matches(key, pPropSupportedPropsDict, CFSTR("SupportedPropertiesDictionary"), NULL)) {
        CFDictionaryRef dict = build_device_supported_props();
        *(CFTypeRef *)outVal = dict;
        rc = dict ? 0 : kPicassoFigErrAlloc;
    } else if (key_matches(key, pDevPropStreamArray, CFSTR("StreamArray"), NULL)) {
        if (dev->streamArray) {
            *(CFTypeRef *)outVal = CFRetain(dev->streamArray);
            rc = 0;
        }
    } else if (key_matches(key, pDevPropClock, CFSTR("Clock"), NULL)) {
        if (pCMClockGetHostTimeClock) {
            CMClockRef clk = pCMClockGetHostTimeClock();
            if (clk) {
                *(CFTypeRef *)outVal = CFRetain((CFTypeRef)clk);
                rc = 0;
            }
        }
    } else if (key_matches(key, NULL, CFSTR("SynchronizedStreamsGroups"), NULL)) {
        CFArrayRef arr = CFArrayCreateMutable(kCFAllocatorDefault, 0, &kCFTypeArrayCallBacks);
        *(CFTypeRef *)outVal = arr;
        rc = arr ? 0 : kPicassoFigErrAlloc;
    } else if (key_matches(key, NULL, CFSTR("UnitInfo"), NULL)) {
        CFMutableDictionaryRef ui = CFDictionaryCreateMutable(
            kCFAllocatorDefault, 4, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        if (ui) {
            dict_set_i32(ui, CFSTR("ISPVersion"), 13);
            dict_set_i32(ui, CFSTR("SensorCount"), (int32_t)dev->streamCount);
            *(CFTypeRef *)outVal = ui;
            rc = 0;
        } else {
            rc = kPicassoFigErrAlloc;
        }
    }
    if (dev->camOpen) {
        trace_cfkey(&dev->cam, 2u, dev->streamCount, 0u, rc, key);
    }
    return rc;
}

static int32_t picasso_device_set_property(void *obj, CFStringRef key, CFTypeRef val) {
    (void)val;
    struct PicassoCaptureDevice *dev = (struct PicassoCaptureDevice *)pCMBaseObjectGetDerivedStorage(obj);
    if (dev && dev->camOpen) {
        trace_cfkey(&dev->cam, 3u, dev->streamCount, 0u, 0, key);
    }
    return 0;
}

static int32_t picasso_processing_session_create(void *dev, CFAllocatorRef alloc, CFDictionaryRef opts, void **out) {
    (void)dev;
    (void)alloc;
    (void)opts;
    (void)out;
    return kPicassoFigErrUnsupported;
}

static int32_t picasso_request_streams(void *obj, CFArrayRef streams, CFDictionaryRef opts) {
    (void)opts;
    struct PicassoCaptureDevice *dev = (struct PicassoCaptureDevice *)pCMBaseObjectGetDerivedStorage(obj);
    if (dev && dev->camOpen) {
        uint32_t cnt = streams ? (uint32_t)CFArrayGetCount(streams) : 0u;
        trace_tag(&dev->cam, 6u, cnt, dev->streamCount, 0, "RequestStreams");
    }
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
    st->outputs[0].name = "PrimaryScaler";
    st->outputs[1].name = "SecondaryScaler";
    st->outputs[2].name = "StillImage";
    st->outputs[3].name = "StillImageRaw";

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

#ifndef PICASSO_H13ISP_HOST_TEST
typedef void *(*PicassoCiClsOptsImp)(void *self, void *cmd, CFDictionaryRef opts);
typedef void *(*PicassoCiClsNoArgImp)(void *self, void *cmd);
typedef void *(*PicassoCiEaglImp)(void *self, void *cmd, void *eaglCtx);
typedef void *(*PicassoCiEaglOptsImp)(void *self, void *cmd, void *eaglCtx, CFDictionaryRef opts);
typedef void *(*PicassoEaglInitApiImp)(void *self, void *cmd, uintptr_t api);
typedef void *(*PicassoEaglInitSgImp)(void *self, void *cmd, uintptr_t api, void *sg);

static struct PicassoCamClient gHookTraceCam;
static int gHookTraceOpen;
static uint32_t gHookHitMask;

static PicassoCiClsOptsImp gCiOrigClsWithOpts;
static PicassoCiClsNoArgImp gCiOrigClsNoArg;
static PicassoCiClsOptsImp gCiOrigInstInitWithOpts;
static PicassoCiClsNoArgImp gCiOrigInstInit;
static PicassoCiEaglImp gCiOrigClsEagl;
static PicassoCiEaglOptsImp gCiOrigClsEaglOpts;
static PicassoCiEaglImp gCiOrigInstEagl;
static PicassoCiEaglOptsImp gCiOrigInstEaglOpts;
static PicassoEaglInitApiImp gEaglOrigInitApi;
static PicassoEaglInitSgImp gEaglOrigInitSg;

static void *gSelCiCtxWithOpts;
static void *gSelCiInitWithOpts;
static CFStringRef *gCiSwKey;

static void trace_hook_once(uint32_t bit, const char *tag) {
    if (gHookTraceOpen && bit < 32u && !(gHookHitMask & (1u << bit))) {
        gHookHitMask |= (1u << bit);
        trace_tag(&gHookTraceCam, 20u, bit, gHookHitMask, 0, tag);
    }
}

static void trace_ci_opts_once(uint32_t bit, const char *tag, CFDictionaryRef opts) {
    if (!gHookTraceOpen || bit >= 32u || (gHookHitMask & (1u << bit))) return;
    gHookHitMask |= (1u << bit);
    uint32_t cnt = opts ? (uint32_t)CFDictionaryGetCount(opts) : 0u;
    trace_tag(&gHookTraceCam, 20u, bit, cnt, 0, tag);
    if (opts && cnt > 0u) {
        const CFIndex n = (cnt > 4u) ? 4 : (CFIndex)cnt;
        const void *keys[4] = {0, 0, 0, 0};
        CFDictionaryGetKeysAndValues(opts, keys, NULL);
        for (CFIndex i = 0; i < n; ++i) {
            if (keys[i] && CFGetTypeID(keys[i]) == CFStringGetTypeID()) {
                trace_cfkey(&gHookTraceCam, 20u, bit, (uint32_t)(i + 1), 0, (CFStringRef)keys[i]);
            }
        }
    }
}

static void *picasso_ci_cls_with_opts(void *cls, void *cmd, CFDictionaryRef opts) {
    (void)cls;
    (void)cmd;
    trace_ci_opts_once(0u, "CI_CLS_OPTS", opts);
    return NULL;
}

static void *picasso_ci_cls_noarg(void *cls, void *cmd) {
    (void)cls;
    (void)cmd;
    trace_hook_once(1u, "CI_CLS_NOARG");
    return NULL;
}

static void *picasso_ci_inst_init_with_opts(void *self, void *cmd, CFDictionaryRef opts) {
    (void)self;
    (void)cmd;
    trace_ci_opts_once(2u, "CI_INIT_OPTS", opts);
    return NULL;
}

static void *picasso_ci_cls_eagl_opts(void *cls, void *cmd, void *eaglCtx, CFDictionaryRef opts) {
    (void)cls;
    (void)cmd;
    (void)eaglCtx;
    trace_ci_opts_once(3u, "CI_CLS_EAGL_O", opts);
    return NULL;
}

static void *picasso_ci_inst_init(void *self, void *cmd) {
    (void)self;
    (void)cmd;
    trace_hook_once(4u, "CI_INIT");
    return NULL;
}

static void *picasso_ci_cls_eagl(void *cls, void *cmd, void *eaglCtx) {
    (void)cls;
    (void)cmd;
    (void)eaglCtx;
    trace_hook_once(5u, "CI_CLS_EAGL");
    return NULL;
}

static void *picasso_ci_inst_eagl(void *self, void *cmd, void *eaglCtx) {
    (void)self;
    (void)cmd;
    (void)eaglCtx;
    trace_hook_once(6u, "CI_INST_EAGL");
    return NULL;
}

static void *picasso_ci_inst_eagl_opts(void *self, void *cmd, void *eaglCtx, CFDictionaryRef opts) {
    (void)self;
    (void)cmd;
    (void)eaglCtx;
    trace_ci_opts_once(7u, "CI_INST_EAGL_O", opts);
    return NULL;
}

static void *picasso_eagl_init_api(void *self, void *cmd, uintptr_t api) {
    (void)self;
    (void)cmd;
    (void)api;
    trace_hook_once(8u, "EAGL_INIT_API");
    return NULL;
}

static void *picasso_eagl_init_sg(void *self, void *cmd, uintptr_t api, void *sg) {
    (void)self;
    (void)cmd;
    (void)api;
    (void)sg;
    trace_hook_once(9u, "EAGL_INIT_SG");
    return NULL;
}
#endif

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

    trace_tag(&dev->cam, 1u, dev->streamCount, backSensor, 0, "DeviceCreate");
#ifndef PICASSO_H13ISP_HOST_TEST
    static int gDiagOnce = 0;
    if (!gDiagOnce) {
        gDiagOnce = 1;
        void *mgHandle = NULL;
        uint8_t (*pMGGetBoolAnswer)(CFStringRef) =
            (uint8_t (*)(CFStringRef))dlsym(RTLD_DEFAULT, "MGGetBoolAnswer");
        if (!pMGGetBoolAnswer) {
            mgHandle = dlopen("/usr/lib/libMobileGestalt.dylib", RTLD_LAZY | RTLD_NOLOAD);
            if (mgHandle) {
                pMGGetBoolAnswer = (uint8_t (*)(CFStringRef))dlsym(mgHandle, "MGGetBoolAnswer");
            }
        }
        uint32_t mgMask = 0u;
        if (pMGGetBoolAnswer) {
            mgMask |= (1u << 7);
            if (pMGGetBoolAnswer(CFSTR("camera-flash"))) mgMask |= (1u << 0);
            if (pMGGetBoolAnswer(CFSTR("rear-facing-camera"))) mgMask |= (1u << 1);
            if (pMGGetBoolAnswer(CFSTR("front-facing-camera"))) mgMask |= (1u << 2);
            if (pMGGetBoolAnswer(CFSTR("still-camera"))) mgMask |= (1u << 3);
            if (pMGGetBoolAnswer(CFSTR("video-camera"))) mgMask |= (1u << 4);
            if (pMGGetBoolAnswer(CFSTR("flashlight"))) mgMask |= (1u << 5);
            if (pMGGetBoolAnswer(CFSTR("auto-focus-camera"))) mgMask |= (1u << 6);
        }
        uint32_t symMask = 0u;
        if (pPropSupportedPropsDict && *pPropSupportedPropsDict) symMask |= (1u << 0);
        if (pPropTypeKey && *pPropTypeKey) symMask |= (1u << 1);
        if (pDevPropStreamArray && *pDevPropStreamArray) symMask |= (1u << 2);
        if (pDevPropClock && *pDevPropClock) symMask |= (1u << 3);
        if (pStrPropSupportedFormats && *pStrPropSupportedFormats) symMask |= (1u << 4);
        if (pStrPropClock && *pStrPropClock) symMask |= (1u << 5);
        if (pPortTypeBack && *pPortTypeBack) symMask |= (1u << 6);
        if (pPortTypeFront && *pPortTypeFront) symMask |= (1u << 7);
        trace_tag(&dev->cam, 10u, mgMask, symMask, 0, "MG_AND_SYMS");
        if (pStrPropSupportedFormats && *pStrPropSupportedFormats) {
            trace_cfkey(&dev->cam, 11u, 0u, 0u, 0, *pStrPropSupportedFormats);
        }

        CFTypeRef (*pMGCopyAnswer)(CFStringRef) =
            (CFTypeRef (*)(CFStringRef))dlsym(RTLD_DEFAULT, "MGCopyAnswer");
        if (!pMGCopyAnswer) {
            if (!mgHandle) {
                mgHandle = dlopen("/usr/lib/libMobileGestalt.dylib", RTLD_LAZY | RTLD_NOLOAD);
            }
            if (mgHandle) {
                pMGCopyAnswer = (CFTypeRef (*)(CFStringRef))dlsym(mgHandle, "MGCopyAnswer");
            }
        }
        if (pMGCopyAnswer) {
            CFTypeRef v = pMGCopyAnswer(CFSTR("HWModelStr"));
            if (v && CFGetTypeID(v) == CFStringGetTypeID()) {
                trace_cfkey(&dev->cam, 12u, 1u, 0u, 0, (CFStringRef)v);
            } else {
                trace_tag(&dev->cam, 12u, 1u, v ? 1u : 0u, 0, "<no-hwmodel>");
            }
            if (v) CFRelease(v);

            v = pMGCopyAnswer(CFSTR("ProductType"));
            if (v && CFGetTypeID(v) == CFStringGetTypeID()) {
                trace_cfkey(&dev->cam, 12u, 2u, 0u, 0, (CFStringRef)v);
            } else {
                trace_tag(&dev->cam, 12u, 2u, v ? 1u : 0u, 0, "<no-prod>");
            }
            if (v) CFRelease(v);
        } else {
            trace_tag(&dev->cam, 12u, 0u, 0u, -1, "<no-mgcopy>");
        }

        uint32_t accMask = 0u;
        if (access("/System/Library/PrivateFrameworks/CMCapture.framework/D22/AVCaptureSession.plist", R_OK) == 0) {
            accMask |= (1u << 0);
        }
        if (access("/System/Library/PrivateFrameworks/CMCapture.framework/D22/CameraSetup.plist", R_OK) == 0) {
            accMask |= (1u << 1);
        }
        if (access("/System/Library/MediaCapture/H13ISP.mediacapture", R_OK) == 0) {
            accMask |= (1u << 2);
        }
        trace_tag(&dev->cam, 13u, accMask, 0u, 0, "CAM_PATHS");

        uintptr_t cacheSlide = 0u;
        uint32_t icnt = _dyld_image_count();
        for (uint32_t i = 0; i < icnt; ++i) {
            const char *nm = _dyld_get_image_name(i);
            if (nm && strstr(nm, "CMCapture")) {
                cacheSlide = (uintptr_t)_dyld_get_image_vmaddr_slide(i);
                break;
            }
        }
        if (cacheSlide == 0u) {
            for (uint32_t i = 0; i < icnt; ++i) {
                const char *nm = _dyld_get_image_name(i);
                if (nm && strstr(nm, "CoreMedia")) {
                    cacheSlide = (uintptr_t)_dyld_get_image_vmaddr_slide(i);
                    break;
                }
            }
        }
        trace_tag(&dev->cam, 14u, (uint32_t)((uint64_t)cacheSlide >> 32),
                  (uint32_t)((uint64_t)cacheSlide & 0xffffffffu), 0, "CACHE_SLIDE");

        if (!gHookTraceOpen && picasso_cam_client_open(&gHookTraceCam, kPicassoCameraConnectControl) == 0) {
            gHookTraceOpen = 1;
        }

        void *(*pMTLCreate)(void) = (void *(*)(void))dlsym(RTLD_DEFAULT, "MTLCreateSystemDefaultDevice");
        void *mtl = pMTLCreate ? pMTLCreate() : NULL;
        int hasMtl = (mtl != NULL);
        if (mtl) CFRelease((CFTypeRef)mtl);

        uint32_t hookMask = 0u;
        if (!hasMtl) {
            void *(*pObjcGetClass)(const char *) = (void *(*)(const char *))dlsym(RTLD_DEFAULT, "objc_getClass");
            void *(*pSelRegisterName)(const char *) = (void *(*)(const char *))dlsym(RTLD_DEFAULT, "sel_registerName");
            void *(*pClassGetClassMethod)(void *, void *) =
                (void *(*)(void *, void *))dlsym(RTLD_DEFAULT, "class_getClassMethod");
            void *(*pClassGetInstMethod)(void *, void *) =
                (void *(*)(void *, void *))dlsym(RTLD_DEFAULT, "class_getInstanceMethod");
            void *(*pMethodGetImp)(void *) = (void *(*)(void *))dlsym(RTLD_DEFAULT, "method_getImplementation");
            void *(*pMethodSetImp)(void *, void *) =
                (void *(*)(void *, void *))dlsym(RTLD_DEFAULT, "method_setImplementation");

            if (pObjcGetClass && pSelRegisterName && pClassGetClassMethod &&
                pClassGetInstMethod && pMethodGetImp && pMethodSetImp) {
                void *ciHandle = dlopen("/System/Library/Frameworks/CoreImage.framework/CoreImage", RTLD_LAZY | RTLD_GLOBAL);
                void *ciCls = pObjcGetClass("CIContext");
                if (ciCls) {
                    gCiSwKey = ciHandle ? (CFStringRef *)dlsym(ciHandle, "kCIContextUseSoftwareRenderer") : NULL;
                    if (!gCiSwKey) {
                        gCiSwKey = (CFStringRef *)dlsym(RTLD_DEFAULT, "kCIContextUseSoftwareRenderer");
                    }
                    gSelCiCtxWithOpts = pSelRegisterName("contextWithOptions:");
                    gSelCiInitWithOpts = pSelRegisterName("initWithOptions:");

                    void *mClsOpts = pClassGetClassMethod(ciCls, gSelCiCtxWithOpts);
                    if (mClsOpts) {
                        gCiOrigClsWithOpts = (PicassoCiClsOptsImp)pMethodGetImp(mClsOpts);
                        if (gCiOrigClsWithOpts) {
                            (void)pMethodSetImp(mClsOpts, (void *)picasso_ci_cls_with_opts);
                            hookMask |= (1u << 0);
                        }
                    }

                    void *mClsNoArg = pClassGetClassMethod(ciCls, pSelRegisterName("context"));
                    if (mClsNoArg) {
                        gCiOrigClsNoArg = (PicassoCiClsNoArgImp)pMethodGetImp(mClsNoArg);
                        if (gCiOrigClsNoArg) {
                            (void)pMethodSetImp(mClsNoArg, (void *)picasso_ci_cls_noarg);
                            hookMask |= (1u << 1);
                        }
                    }

                    void *mInstInitOpts = pClassGetInstMethod(ciCls, gSelCiInitWithOpts);
                    if (mInstInitOpts) {
                        gCiOrigInstInitWithOpts = (PicassoCiClsOptsImp)pMethodGetImp(mInstInitOpts);
                        if (gCiOrigInstInitWithOpts) {
                            (void)pMethodSetImp(mInstInitOpts, (void *)picasso_ci_inst_init_with_opts);
                            hookMask |= (1u << 2);
                        }
                    }

                    void *mClsEaglOpts = pClassGetClassMethod(ciCls, pSelRegisterName("contextWithEAGLContext:options:"));
                    if (mClsEaglOpts) {
                        gCiOrigClsEaglOpts = (PicassoCiEaglOptsImp)pMethodGetImp(mClsEaglOpts);
                        if (gCiOrigClsEaglOpts) {
                            (void)pMethodSetImp(mClsEaglOpts, (void *)picasso_ci_cls_eagl_opts);
                            hookMask |= (1u << 3);
                        }
                    }

                    void *mInstInit = pClassGetInstMethod(ciCls, pSelRegisterName("init"));
                    if (mInstInit) {
                        gCiOrigInstInit = (PicassoCiClsNoArgImp)pMethodGetImp(mInstInit);
                        if (gCiOrigInstInit) {
                            (void)pMethodSetImp(mInstInit, (void *)picasso_ci_inst_init);
                            hookMask |= (1u << 4);
                        }
                    }

                    void *mClsEagl = pClassGetClassMethod(ciCls, pSelRegisterName("contextWithEAGLContext:"));
                    if (mClsEagl) {
                        gCiOrigClsEagl = (PicassoCiEaglImp)pMethodGetImp(mClsEagl);
                        if (gCiOrigClsEagl) {
                            (void)pMethodSetImp(mClsEagl, (void *)picasso_ci_cls_eagl);
                            hookMask |= (1u << 5);
                        }
                    }

                    void *mInstEagl = pClassGetInstMethod(ciCls, pSelRegisterName("initWithEAGLContext:"));
                    if (mInstEagl) {
                        gCiOrigInstEagl = (PicassoCiEaglImp)pMethodGetImp(mInstEagl);
                        if (gCiOrigInstEagl) {
                            (void)pMethodSetImp(mInstEagl, (void *)picasso_ci_inst_eagl);
                            hookMask |= (1u << 6);
                        }
                    }

                    void *mInstEaglOpts = pClassGetInstMethod(ciCls, pSelRegisterName("initWithEAGLContext:options:"));
                    if (mInstEaglOpts) {
                        gCiOrigInstEaglOpts = (PicassoCiEaglOptsImp)pMethodGetImp(mInstEaglOpts);
                        if (gCiOrigInstEaglOpts) {
                            (void)pMethodSetImp(mInstEaglOpts, (void *)picasso_ci_inst_eagl_opts);
                            hookMask |= (1u << 7);
                        }
                    }
                }

                void *eaglCls = pObjcGetClass("EAGLContext");
                if (!eaglCls) {
                    (void)dlopen("/System/Library/Frameworks/OpenGLES.framework/OpenGLES", RTLD_LAZY | RTLD_GLOBAL);
                    eaglCls = pObjcGetClass("EAGLContext");
                }
                if (eaglCls) {
                    void *mEaglApi = pClassGetInstMethod(eaglCls, pSelRegisterName("initWithAPI:"));
                    if (mEaglApi) {
                        gEaglOrigInitApi = (PicassoEaglInitApiImp)pMethodGetImp(mEaglApi);
                        if (gEaglOrigInitApi) {
                            (void)pMethodSetImp(mEaglApi, (void *)picasso_eagl_init_api);
                            hookMask |= (1u << 8);
                        }
                    }

                    void *mEaglSg = pClassGetInstMethod(eaglCls, pSelRegisterName("initWithAPI:sharegroup:"));
                    if (mEaglSg) {
                        gEaglOrigInitSg = (PicassoEaglInitSgImp)pMethodGetImp(mEaglSg);
                        if (gEaglOrigInitSg) {
                            (void)pMethodSetImp(mEaglSg, (void *)picasso_eagl_init_sg);
                            hookMask |= (1u << 9);
                        }
                    }
                }
            }
        }
        trace_tag(&dev->cam, 19u, hookMask, (uint32_t)hasMtl, gHookTraceOpen, "CI_SW_HOOK");
        trace_cfkey(&dev->cam, 19u, 1u, gCiSwKey ? 1u : 0u, 0,
                    (gCiSwKey && *gCiSwKey) ? *gCiSwKey : CFSTR("<null-swkey>"));
    }
#endif
    *outDevice = figDev;
    return 0;
}
