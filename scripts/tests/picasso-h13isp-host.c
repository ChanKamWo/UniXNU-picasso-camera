// SPDX-License-Identifier: BSD-2-Clause-Patent
// Host unit tests for H13ISPProvider.c (vtables, torch, streaming + SoftISP + still capture).
#if !defined(__APPLE__) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "PicassoH13IspTestEnv.h"
#include "PicassoCameraClient.h"

struct MockCMBaseVTable {
    uintptr_t version;
    const void *baseClass;
    const void *derivedClass;
};

struct MockCMBaseClass {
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

struct MockFigCaptureDeviceClass {
    uintptr_t version;
    int32_t (*processingSessionCreate)(void *dev, CFAllocatorRef alloc, CFDictionaryRef opts, void **out);
    int32_t (*requestStreams)(void *dev, CFArrayRef streams, CFDictionaryRef opts);
    int32_t (*relinquishStreams)(void *dev, CFArrayRef streams, CFDictionaryRef opts);
    void *performPearlCalibration;
};

struct MockFigCaptureStreamClass {
    uintptr_t version;
    int32_t (*start)(void *stream);
    int32_t (*stop)(void *stream);
    int32_t (*addAttachmentsToSampleBuffer)(void *stream, void *sbuf, CFDictionaryRef opts);
};

enum MockCfKind {
    kCfStr = 1,
    kCfNum = 2,
    kCfBool = 3,
    kCfArr = 4,
    kCfDict = 5,
    kCfCmObj = 6,
    kCfPb = 7,
    kCfFmt = 8,
    kCfSb = 9,
    kCfQueue = 10,
};

struct MockCFObj {
    enum MockCfKind kind;
    int32_t refCount;
    int staticConst;
    char str[128];
    int32_t numI32;
    float numF;
    int isFloat;
    const void *items[64];
    const void *keys[64];
    int32_t count;
    const struct MockCMBaseVTable *vt;
    void *derived;
    size_t width, height, strideY, strideUV;
    uint8_t *planeY, *planeUV;
    int enqueued;
};

static struct MockCFObj gTrueObj = {.kind = kCfBool, .refCount = 1, .staticConst = 1, .numI32 = 1};
static struct MockCFObj gFalseObj = {.kind = kCfBool, .refCount = 1, .staticConst = 1, .numI32 = 0};
static struct MockCFObj gIoSurfKey = {.kind = kCfStr, .refCount = 1, .staticConst = 1, .str = "IOSurfaceProperties"};
static struct MockCFObj gHostClock = {.kind = kCfStr, .refCount = 1, .staticConst = 1, .str = "HostClock"};
static struct MockCFObj gNotifCenter = {.kind = kCfStr, .refCount = 1, .staticConst = 1, .str = "NotifCenter"};

const CFBooleanRef kCFBooleanTrue = &gTrueObj;
const CFBooleanRef kCFBooleanFalse = &gFalseObj;
const int kCFTypeArrayCallBacks = 1;
const int kCFTypeDictionaryKeyCallBacks = 1;
const int kCFTypeDictionaryValueCallBacks = 1;
const CFStringRef kCVPixelBufferIOSurfacePropertiesKey = &gIoSurfKey;
const CMTime kCMTimeInvalid = {0, 0, 0, 0};

static struct MockCFObj gCfStrPool[256];
static uint32_t gCfStrPoolCount = 0;

CFStringRef picasso_mock_cfstr(const char *s) {
    for (uint32_t i = 0; i < gCfStrPoolCount; ++i) {
        if (strcmp(gCfStrPool[i].str, s) == 0) return &gCfStrPool[i];
    }
    assert(gCfStrPoolCount < 256u);
    struct MockCFObj *o = &gCfStrPool[gCfStrPoolCount++];
    memset(o, 0, sizeof(*o));
    o->kind = kCfStr;
    o->refCount = 1;
    o->staticConst = 1;
    strncpy(o->str, s, sizeof(o->str) - 1u);
    return o;
}

CFTypeRef CFRetain(CFTypeRef obj) {
    if (!obj) return NULL;
    struct MockCFObj *o = (struct MockCFObj *)(uintptr_t)obj;
    if (!o->staticConst) __atomic_add_fetch(&o->refCount, 1, __ATOMIC_SEQ_CST);
    return obj;
}

void CFRelease(CFTypeRef obj) {
    if (!obj) return;
    struct MockCFObj *o = (struct MockCFObj *)(uintptr_t)obj;
    if (o->staticConst) return;
    int32_t r = __atomic_sub_fetch(&o->refCount, 1, __ATOMIC_SEQ_CST);
    if (r > 0) return;
    if (o->kind == kCfArr) {
        for (int32_t i = 0; i < o->count; ++i) CFRelease((CFTypeRef)o->items[i]);
    } else if (o->kind == kCfDict) {
        for (int32_t i = 0; i < o->count; ++i) {
            CFRelease((CFTypeRef)o->keys[i]);
            CFRelease((CFTypeRef)o->items[i]);
        }
    } else if (o->kind == kCfCmObj) {
        const struct MockCMBaseClass *bc = (const struct MockCMBaseClass *)o->vt->baseClass;
        if (bc->finalize) bc->finalize(o);
        free(o->derived);
    } else if (o->kind == kCfPb) {
        free(o->planeY);
        free(o->planeUV);
    } else if (o->kind == kCfSb) {
        if (o->items[0]) CFRelease((CFTypeRef)o->items[0]);
    }
    free(o);
}

CFTypeID CFGetTypeID(CFTypeRef obj) { return obj ? (CFTypeID)((const struct MockCFObj *)obj)->kind : 0u; }
CFTypeID CFNumberGetTypeID(void) { return (CFTypeID)kCfNum; }
CFTypeID CFStringGetTypeID(void) { return (CFTypeID)kCfStr; }
CFTypeID CFBooleanGetTypeID(void) { return (CFTypeID)kCfBool; }
CFTypeID CFDictionaryGetTypeID(void) { return (CFTypeID)kCfDict; }
int CFBooleanGetValue(CFBooleanRef b) { return (b && b->numI32) ? 1 : 0; }
CFStringRef CFStringCreateWithCString(CFAllocatorRef alloc, const char *cStr, uint32_t encoding) {
    (void)alloc; (void)encoding;
    return picasso_mock_cfstr(cStr ? cStr : "");
}
int CFEqual(CFTypeRef a, CFTypeRef b) {
    if (a == b) return 1;
    const struct MockCFObj *oa = (const struct MockCFObj *)a;
    const struct MockCFObj *ob = (const struct MockCFObj *)b;
    if (!oa || !ob || oa->kind != ob->kind) return 0;
    if (oa->kind == kCfStr) return strcmp(oa->str, ob->str) == 0;
    return 0;
}

int CFStringGetCString(CFStringRef str, char *buffer, CFIndex bufferSize, uint32_t encoding) {
    (void)encoding;
    if (!str || str->kind != kCfStr || !buffer || bufferSize <= 0) return 0;
    size_t len = strlen(str->str);
    if (len >= (size_t)bufferSize) len = (size_t)bufferSize - 1u;
    memcpy(buffer, str->str, len);
    buffer[len] = '\0';
    return 1;
}

CFNumberRef CFNumberCreate(CFAllocatorRef alloc, int theType, const void *valuePtr) {
    (void)alloc;
    struct MockCFObj *o = (struct MockCFObj *)calloc(1, sizeof(*o));
    o->kind = kCfNum;
    o->refCount = 1;
    if (theType == kCFNumberFloatType) {
        o->isFloat = 1;
        o->numF = *(const float *)valuePtr;
    } else if (theType == kCFNumberFloat64Type) {
        o->isFloat = 1;
        o->numF = (float)(*(const double *)valuePtr);
    } else {
        o->numI32 = *(const int32_t *)valuePtr;
    }
    return o;
}

int CFNumberGetValue(CFNumberRef num, int theType, void *valuePtr) {
    if (!num || num->kind != kCfNum) return 0;
    if (theType == kCFNumberFloatType) {
        *(float *)valuePtr = num->isFloat ? num->numF : (float)num->numI32;
        return 1;
    }
    *(int32_t *)valuePtr = num->isFloat ? (int32_t)num->numF : num->numI32;
    return 1;
}

CFMutableArrayRef CFArrayCreateMutable(CFAllocatorRef alloc, CFIndex capacity, const void *cb) {
    (void)alloc; (void)capacity; (void)cb;
    struct MockCFObj *o = (struct MockCFObj *)calloc(1, sizeof(*o));
    o->kind = kCfArr;
    o->refCount = 1;
    return o;
}

void CFArrayAppendValue(CFMutableArrayRef arr, const void *val) {
    assert(arr->count < 64);
    arr->items[arr->count++] = CFRetain(val);
}

CFIndex CFArrayGetCount(CFArrayRef arr) { return arr ? arr->count : 0; }
const void *CFArrayGetValueAtIndex(CFArrayRef arr, CFIndex idx) { return arr->items[idx]; }

CFMutableDictionaryRef CFDictionaryCreateMutable(CFAllocatorRef alloc, CFIndex cap, const void *kcb, const void *vcb) {
    (void)alloc; (void)cap; (void)kcb; (void)vcb;
    struct MockCFObj *o = (struct MockCFObj *)calloc(1, sizeof(*o));
    o->kind = kCfDict;
    o->refCount = 1;
    return o;
}

void CFDictionarySetValue(CFMutableDictionaryRef d, const void *k, const void *v) {
    assert(d->count < 64);
    d->keys[d->count] = CFRetain(k);
    d->items[d->count] = CFRetain(v);
    d->count++;
}

const void *CFDictionaryGetValue(CFDictionaryRef d, const void *k) {
    for (int32_t i = 0; i < d->count; ++i) {
        if (CFEqual(d->keys[i], k)) return d->items[i];
    }
    return NULL;
}

CFIndex CFDictionaryGetCount(CFDictionaryRef d) { return d ? d->count : 0; }
void CFDictionaryGetKeysAndValues(CFDictionaryRef d, const void **keys, const void **values) {
    if (!d) return;
    for (int32_t i = 0; i < d->count; ++i) {
        if (keys) keys[i] = d->keys[i];
        if (values) values[i] = d->items[i];
    }
}

CVReturn CVPixelBufferCreate(CFAllocatorRef alloc, size_t width, size_t height,
                             FourCharCode pixelFormatType, CFDictionaryRef attrs, CVPixelBufferRef *out) {
    (void)alloc; (void)pixelFormatType; (void)attrs;
    struct MockCFObj *o = (struct MockCFObj *)calloc(1, sizeof(*o));
    o->kind = kCfPb;
    o->refCount = 1;
    o->width = width;
    o->height = height;
    o->strideY = width;
    o->strideUV = width;
    o->planeY = (uint8_t *)calloc(width, height);
    o->planeUV = (uint8_t *)calloc(width, height / 2u);
    *out = o;
    return kCVReturnSuccess;
}

CVReturn CVPixelBufferLockBaseAddress(CVPixelBufferRef pb, uint64_t flags) { (void)pb; (void)flags; return 0; }
CVReturn CVPixelBufferUnlockBaseAddress(CVPixelBufferRef pb, uint64_t flags) { (void)pb; (void)flags; return 0; }
void *CVPixelBufferGetBaseAddressOfPlane(CVPixelBufferRef pb, size_t planeIndex) {
    return planeIndex == 0u ? pb->planeY : pb->planeUV;
}
size_t CVPixelBufferGetBytesPerRowOfPlane(CVPixelBufferRef pb, size_t planeIndex) {
    return planeIndex == 0u ? pb->strideY : pb->strideUV;
}

OSStatus CMVideoFormatDescriptionCreateForImageBuffer(CFAllocatorRef alloc, CVPixelBufferRef pb,
                                                      CMVideoFormatDescriptionRef *out) {
    (void)alloc; (void)pb;
    struct MockCFObj *o = (struct MockCFObj *)calloc(1, sizeof(*o));
    o->kind = kCfFmt;
    o->refCount = 1;
    *out = o;
    return 0;
}

OSStatus picasso_test_CMVideoFormatDescriptionCreate(CFAllocatorRef alloc, uint32_t codecType,
                                                     int32_t width, int32_t height,
                                                     CFDictionaryRef extensions,
                                                     CMVideoFormatDescriptionRef *out) {
    (void)alloc; (void)codecType; (void)width; (void)height; (void)extensions;
    struct MockCFObj *o = (struct MockCFObj *)calloc(1, sizeof(*o));
    o->kind = kCfFmt;
    o->refCount = 1;
    *out = o;
    return 0;
}

OSStatus CMVideoFormatDescriptionCreate(CFAllocatorRef alloc, uint32_t codecType,
                                        int32_t width, int32_t height,
                                        CFDictionaryRef extensions,
                                        CMVideoFormatDescriptionRef *out) {
    return picasso_test_CMVideoFormatDescriptionCreate(alloc, codecType, width, height, extensions, out);
}

CMTime CMTimeMake(int64_t value, int32_t timescale) {
    CMTime t = {value, timescale, 1u, 0};
    return t;
}

OSStatus CMSampleBufferCreateReadyWithImageBuffer(CFAllocatorRef alloc, CVPixelBufferRef pb,
                                                  CMVideoFormatDescriptionRef fmt,
                                                  const CMSampleTimingInfo *timing,
                                                  CMSampleBufferRef *out) {
    (void)alloc; (void)fmt; (void)timing;
    struct MockCFObj *o = (struct MockCFObj *)calloc(1, sizeof(*o));
    o->kind = kCfSb;
    o->refCount = 1;
    o->items[0] = CFRetain(pb);
    *out = o;
    return 0;
}

int32_t picasso_test_CMDerivedObjectCreate(CFAllocatorRef alloc, const struct PicassoCMBaseVTable *vt,
                                           uint64_t cid, void **out) {
    (void)alloc; (void)cid;
    const struct MockCMBaseVTable *mvt = (const struct MockCMBaseVTable *)(const void *)vt;
    const struct MockCMBaseClass *bc = (const struct MockCMBaseClass *)mvt->baseClass;
    struct MockCFObj *o = (struct MockCFObj *)calloc(1, sizeof(*o));
    o->kind = kCfCmObj;
    o->refCount = 1;
    o->vt = mvt;
    o->derived = calloc(1, bc->derivedSize);
    *out = o;
    return 0;
}

void *picasso_test_CMBaseObjectGetDerivedStorage(void *obj) {
    return obj ? ((struct MockCFObj *)obj)->derived : NULL;
}

uint64_t picasso_test_FigCaptureDeviceGetClassID(void) { return 101u; }
uint64_t picasso_test_FigCaptureStreamGetClassID(void) { return 102u; }
void *picasso_test_CMNotificationCenterGetDefaultLocalCenter(void) { return &gNotifCenter; }
void picasso_test_CMNotificationCenterPostNotification(void *c, CFStringRef n, const void *o, CFDictionaryRef i) {
    (void)c; (void)n; (void)o; (void)i;
}
int32_t picasso_test_CMBufferQueueEnqueue(void *q, CMSampleBufferRef sbuf) {
    (void)sbuf;
    __atomic_add_fetch(&((struct MockCFObj *)q)->enqueued, 1, __ATOMIC_SEQ_CST);
    return 0;
}
CMClockRef picasso_test_CMClockGetHostTimeClock(void) { return &gHostClock; }

/* Mock PicassoCameraClient implementation */
static struct {
    int openCalls;
    int closeCalls;
    uint32_t lastFlashMode;
    uint32_t lastFlashMa;
    uint32_t lastFlashMs;
    int flashCalls;
    int flashStrobeSeen;
    int streaming;
    uint32_t delivered;
    uint32_t aeUpdates;
    uint8_t fakeRing[80u * 64u];
} gMockCam;

int picasso_cam_client_open(struct PicassoCamClient *c, uint32_t connectType) {
    (void)connectType;
    memset(c, 0, sizeof(*c));
    c->service = 1u;
    c->connect = 2u;
    gMockCam.openCalls++;
    return 0;
}

void picasso_cam_client_close(struct PicassoCamClient *c) {
    c->service = 0u;
    c->connect = 0u;
    gMockCam.closeCalls++;
}

int picasso_cam_client_get_info(struct PicassoCamClient *c, struct PicassoCameraInfoResp *out) {
    (void)c;
    memset(out, 0, sizeof(*out));
    out->abiVersion = 1u;
    out->sensorCount = 3u;
    out->camssReady = 1u;
    out->flashReady = 1u;
    out->sensors[2].sensorId = 2u;
    out->sensors[2].width = 64u;
    out->sensors[2].height = 64u;
    out->sensors[2].rawStride = 80u;
    out->sensors[2].bayerOrder = kPicassoBayerRggb;
    return 0;
}

int picasso_cam_client_start_stream(struct PicassoCamClient *c, const struct PicassoCameraStartReq *req,
                                    struct PicassoCameraStartResp *resp) {
    (void)req;
    memset(gMockCam.fakeRing, 0x55, sizeof(gMockCam.fakeRing));
    c->ringAddress = (uint64_t)(uintptr_t)gMockCam.fakeRing;
    c->ringBytes = sizeof(gMockCam.fakeRing);
    resp->status = 0;
    resp->width = 64u;
    resp->height = 64u;
    resp->stride = 80u;
    resp->bayerOrder = kPicassoBayerRggb;
    resp->slotCount = 1u;
    resp->slotBytes = sizeof(gMockCam.fakeRing);
    gMockCam.streaming = 1;
    return 0;
}

int picasso_cam_client_stop_stream(struct PicassoCamClient *c) {
    c->ringAddress = 0;
    c->ringBytes = 0;
    gMockCam.streaming = 0;
    return 0;
}

int picasso_cam_client_dequeue_frame(struct PicassoCamClient *c, const struct PicassoCameraDequeueReq *req,
                                     struct PicassoCameraDequeueResp *resp) {
    (void)c; (void)req;
    if (!gMockCam.streaming) return -1;
    uint32_t seq = __atomic_add_fetch(&gMockCam.delivered, 1u, __ATOMIC_SEQ_CST);
    memset(resp, 0, sizeof(*resp));
    resp->hasFrame = 1u;
    resp->slotIndex = 0u;
    resp->slotOffset = 0u;
    resp->filledBytes = sizeof(gMockCam.fakeRing);
    resp->width = 64u;
    resp->height = 64u;
    resp->stride = 80u;
    resp->frameSeq = seq;
    resp->timestampNs = seq * 33333333ULL;
    return 0;
}

int picasso_cam_client_release_frame(struct PicassoCamClient *c, uint32_t slotIndex) {
    (void)c; (void)slotIndex;
    return 0;
}

int picasso_cam_client_set_ae(struct PicassoCamClient *c, uint32_t exposureLines, uint32_t gainQ8) {
    (void)c; (void)exposureLines; (void)gainQ8;
    __atomic_add_fetch(&gMockCam.aeUpdates, 1, __ATOMIC_SEQ_CST);
    return 0;
}

int picasso_cam_client_set_flash(struct PicassoCamClient *c, uint32_t mode, uint32_t totalMa,
                                 uint32_t durationMs, struct PicassoCameraFlashResp *resp) {
    (void)c; (void)resp;
    gMockCam.flashCalls++;
    gMockCam.lastFlashMode = mode;
    gMockCam.lastFlashMa = totalMa;
    gMockCam.lastFlashMs = durationMs;
    if (mode == 2u) gMockCam.flashStrobeSeen = 1;
    return 0;
}

int picasso_cam_client_trace(struct PicassoCamClient *c, uint32_t stage, uint32_t arg0,
                             uint32_t arg1, uint32_t arg2, const char *tag) {
    (void)c; (void)stage; (void)arg0; (void)arg1; (void)arg2; (void)tag;
    return 0;
}

int32_t H13ISPCaptureDeviceCreate(CFAllocatorRef allocator, CFDictionaryRef options, void **outDevice);

int main(void) {
    void *dev = NULL;
    assert(H13ISPCaptureDeviceCreate(kCFAllocatorDefault, NULL, &dev) == 0);
    assert(dev != NULL);
    assert(gMockCam.openCalls == 1);

    struct MockCFObj *devObj = (struct MockCFObj *)dev;
    const struct MockCMBaseClass *devBase = (const struct MockCMBaseClass *)devObj->vt->baseClass;
    const struct MockFigCaptureDeviceClass *devCls = (const struct MockFigCaptureDeviceClass *)devObj->vt->derivedClass;
    assert(devBase->version == 1u && devCls->version == 3u);

    CFArrayRef streams = NULL;
    assert(devCls->requestStreams(dev, NULL, NULL) == 0);
    assert(devBase->copyProperty(dev, CFSTR("StreamArray"), kCFAllocatorDefault, &streams) == 0);
    assert(streams && CFArrayGetCount(streams) == 2);

    void *back = (void *)(uintptr_t)CFArrayGetValueAtIndex(streams, 0);
    void *front = (void *)(uintptr_t)CFArrayGetValueAtIndex(streams, 1);
    struct MockCFObj *backObj = (struct MockCFObj *)back;
    struct MockCFObj *frontObj = (struct MockCFObj *)front;
    const struct MockCMBaseClass *stBase = (const struct MockCMBaseClass *)backObj->vt->baseClass;
    const struct MockFigCaptureStreamClass *stCls = (const struct MockFigCaptureStreamClass *)backObj->vt->derivedClass;
    assert(stBase->version == 1u && stCls->version == 2u);
    assert(frontObj->vt == backObj->vt);

    CFTypeRef devProps = NULL;
    assert(devBase->copyProperty(dev, CFSTR("SupportedPropertiesDictionary"), kCFAllocatorDefault, &devProps) == 0);
    assert(devProps && CFDictionaryGetValue((CFDictionaryRef)devProps, CFSTR("StreamArray")) != NULL);
    assert(CFDictionaryGetValue((CFDictionaryRef)devProps, CFSTR("Clock")) != NULL);
    CFRelease(devProps);

    CFTypeRef devClk = NULL;
    assert(devBase->copyProperty(dev, CFSTR("Clock"), kCFAllocatorDefault, &devClk) == 0);
    assert(devClk != NULL);
    CFRelease(devClk);

    CFTypeRef syncGroups = NULL;
    assert(devBase->copyProperty(dev, CFSTR("SynchronizedStreamsGroups"), kCFAllocatorDefault, &syncGroups) == 0);
    assert(syncGroups && CFArrayGetCount((CFArrayRef)syncGroups) == 0);
    CFRelease(syncGroups);

    CFTypeRef unitInfo = NULL;
    assert(devBase->copyProperty(dev, CFSTR("UnitInfo"), kCFAllocatorDefault, &unitInfo) == 0);
    assert(unitInfo && CFDictionaryGetValue((CFDictionaryRef)unitInfo, CFSTR("ISPVersion")) != NULL);
    CFRelease(unitInfo);

    CFTypeRef pt = NULL;
    assert(stBase->copyProperty(back, CFSTR("PortType"), kCFAllocatorDefault, &pt) == 0);
    assert(CFEqual(pt, CFSTR("PortTypeBack")));
    CFRelease(pt);

    CFTypeRef modInfo = NULL;
    assert(stBase->copyProperty(back, CFSTR("ModuleInfo"), kCFAllocatorDefault, &modInfo) == 0);
    assert(modInfo && CFDictionaryGetValue((CFDictionaryRef)modInfo, CFSTR("SensorID")) != NULL);
    CFRelease(modInfo);

    CFTypeRef sensorIdNum = NULL;
    int32_t sidVal = 0;
    assert(stBase->copyProperty(back, CFSTR("SensorID"), kCFAllocatorDefault, &sensorIdNum) == 0);
    assert(CFNumberGetValue((CFNumberRef)sensorIdNum, kCFNumberSInt32Type, &sidVal) && sidVal == 0x0343);
    CFRelease(sensorIdNum);

    CFTypeRef torchSup = NULL;
    assert(stBase->copyProperty(back, CFSTR("TorchSupported"), kCFAllocatorDefault, &torchSup) == 0);
    assert(torchSup == kCFBooleanTrue);
    CFRelease(torchSup);

    CFTypeRef flashSup = NULL;
    assert(stBase->copyProperty(back, CFSTR("FlashSupported"), kCFAllocatorDefault, &flashSup) == 0);
    assert(flashSup == kCFBooleanTrue);
    CFRelease(flashSup);

    CFTypeRef uid = NULL;
    assert(stBase->copyProperty(back, CFSTR("UniqueID"), kCFAllocatorDefault, &uid) == 0);
    assert(CFEqual(uid, CFSTR("com.apple.avfoundation.avcapturedevice.built-in_video:0")));
    CFRelease(uid);

    CFTypeRef stProps = NULL;
    assert(stBase->copyProperty(back, CFSTR("SupportedPropertiesDictionary"), kCFAllocatorDefault, &stProps) == 0);
    assert(stProps && CFDictionaryGetValue((CFDictionaryRef)stProps, CFSTR("SupportedFormatsArray")) != NULL);
    assert(CFDictionaryGetValue((CFDictionaryRef)stProps, CFSTR("TorchLevel")) != NULL);
    assert(CFDictionaryGetValue((CFDictionaryRef)stProps, CFSTR("FormatDescription")) != NULL);
    CFRelease(stProps);

    CFTypeRef stFmt = NULL;
    assert(stBase->copyProperty(back, CFSTR("FormatDescription"), kCFAllocatorDefault, &stFmt) == 0);
    assert(stFmt != NULL);
    CFRelease(stFmt);

    CFTypeRef fmts = NULL;
    assert(stBase->copyProperty(back, CFSTR("SupportedFormatsArray"), kCFAllocatorDefault, &fmts) == 0);
    assert(CFArrayGetCount((CFArrayRef)fmts) == 10);
    CFRelease(fmts);

    CFTypeRef frontFmts = NULL;
    assert(stBase->copyProperty(front, CFSTR("SupportedFormatsArray"), kCFAllocatorDefault, &frontFmts) == 0);
    assert(CFArrayGetCount((CFArrayRef)frontFmts) == 4);
    CFRelease(frontFmts);

    /* Torch ON (0.5 -> 150 mA) & OFF */
    float lvl = 0.5f;
    CFNumberRef nLvl = CFNumberCreate(kCFAllocatorDefault, kCFNumberFloatType, &lvl);
    assert(stBase->setProperty(back, CFSTR("TorchLevel"), nLvl) == 0);
    CFRelease(nLvl);
    assert(gMockCam.lastFlashMode == 1u && gMockCam.lastFlashMa == 150u && gMockCam.lastFlashMs == 1500u);

    lvl = 0.0f;
    nLvl = CFNumberCreate(kCFAllocatorDefault, kCFNumberFloatType, &lvl);
    assert(stBase->setProperty(back, CFSTR("TorchLevel"), nLvl) == 0);
    CFRelease(nLvl);
    assert(gMockCam.lastFlashMode == 0u && gMockCam.lastFlashMa == 0u);

    /* Stream preview + still capture with strobe */
    struct MockCFObj *prevQ = (struct MockCFObj *)calloc(1, sizeof(*prevQ));
    prevQ->kind = kCfQueue; prevQ->refCount = 1;
    struct MockCFObj *stillQ = (struct MockCFObj *)calloc(1, sizeof(*stillQ));
    stillQ->kind = kCfQueue; stillQ->refCount = 1;

    assert(stBase->setProperty(back, CFSTR("BufferQueue"), prevQ) == 0);
    assert(stBase->setProperty(back, CFSTR("StillImageBufferQueue"), stillQ) == 0);

    int32_t fmode = 1;
    CFNumberRef nFm = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &fmode);
    assert(stBase->setProperty(back, CFSTR("FlashMode"), nFm) == 0);
    CFRelease(nFm);

    assert(stCls->start(back) == 0);
    assert(stBase->setProperty(back, CFSTR("StillImageCaptureNow"), kCFBooleanTrue) == 0);

    for (int i = 0; i < 200; ++i) {
        if (__atomic_load_n(&prevQ->enqueued, __ATOMIC_SEQ_CST) >= 2 &&
            __atomic_load_n(&stillQ->enqueued, __ATOMIC_SEQ_CST) >= 1) {
            break;
        }
        struct timespec ts = {0, 10000000L};
        (void)nanosleep(&ts, NULL);
    }
    assert(prevQ->enqueued >= 2);
    assert(stillQ->enqueued >= 1);
    assert(gMockCam.flashStrobeSeen == 1);

    assert(stCls->stop(back) == 0);
    assert(devCls->relinquishStreams(dev, NULL, NULL) == 0);
    devBase->invalidate(dev);

    CFRelease(prevQ);
    CFRelease(stillQ);
    CFRelease(streams);
    CFRelease(dev);
    assert(gMockCam.closeCalls == 1);
    assert(gMockCam.lastFlashMode == 0u);

    printf("PASS: H13ISPProvider host tests (vtables, torch, stream, still+flash)\n");
    return 0;
}
