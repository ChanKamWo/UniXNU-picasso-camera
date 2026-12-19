// SPDX-License-Identifier: BSD-2-Clause-Patent
// Minimal host test shims for compiling H13ISPProvider.c on Linux C11.
#pragma once
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef const void *CFTypeRef;
typedef const struct MockCFAllocator *CFAllocatorRef;
typedef struct MockCFObj *CFStringRef;
typedef struct MockCFObj *CFNumberRef;
typedef struct MockCFObj *CFBooleanRef;
typedef struct MockCFObj *CFArrayRef;
typedef struct MockCFObj *CFMutableArrayRef;
typedef struct MockCFObj *CFDictionaryRef;
typedef struct MockCFObj *CFMutableDictionaryRef;
typedef long CFIndex;
typedef unsigned long CFTypeID;
typedef int32_t OSStatus;
typedef int32_t CVReturn;
typedef uint32_t FourCharCode;
typedef struct MockCFObj *CVPixelBufferRef;
typedef struct MockCFObj *CVPixelBufferPoolRef;
typedef struct MockCFObj *CMSampleBufferRef;
typedef struct MockCFObj *CMVideoFormatDescriptionRef;
typedef struct MockCFObj *CMClockRef;

typedef struct {
    int64_t value;
    int32_t timescale;
    uint32_t flags;
    int64_t epoch;
} CMTime;

typedef struct {
    CMTime duration;
    CMTime presentationTimeStamp;
    CMTime decodeTimeStamp;
} CMSampleTimingInfo;

#define kCFAllocatorDefault ((CFAllocatorRef)0)
#define kCVReturnSuccess 0
#define kCVPixelFormatType_420YpCbCr8BiPlanarFullRange ((FourCharCode)0x34323066u)
#define kCFNumberSInt32Type 3
#define kCFNumberFloatType 12
#define kCFNumberFloat64Type 13
#define kCFStringEncodingUTF8 0x08000100u

extern const CFBooleanRef kCFBooleanTrue;
extern const CFBooleanRef kCFBooleanFalse;
extern const int kCFTypeArrayCallBacks;
extern const int kCFTypeDictionaryKeyCallBacks;
extern const int kCFTypeDictionaryValueCallBacks;
extern const CFStringRef kCVPixelBufferIOSurfacePropertiesKey;
extern const CMTime kCMTimeInvalid;

CFStringRef picasso_mock_cfstr(const char *s);
#define CFSTR(x) picasso_mock_cfstr(x)

CFTypeRef CFRetain(CFTypeRef obj);
void CFRelease(CFTypeRef obj);
CFTypeID CFGetTypeID(CFTypeRef obj);
CFTypeID CFNumberGetTypeID(void);
CFTypeID CFStringGetTypeID(void);
CFTypeID CFBooleanGetTypeID(void);
CFTypeID CFDictionaryGetTypeID(void);
int CFBooleanGetValue(CFBooleanRef b);
CFStringRef CFStringCreateWithCString(CFAllocatorRef alloc, const char *cStr, uint32_t encoding);
int CFEqual(CFTypeRef a, CFTypeRef b);
int CFStringGetCString(CFStringRef str, char *buffer, CFIndex bufferSize, uint32_t encoding);

CFNumberRef CFNumberCreate(CFAllocatorRef alloc, int theType, const void *valuePtr);
int CFNumberGetValue(CFNumberRef num, int theType, void *valuePtr);

CFMutableArrayRef CFArrayCreateMutable(CFAllocatorRef alloc, CFIndex capacity, const void *cb);
void CFArrayAppendValue(CFMutableArrayRef arr, const void *val);
CFIndex CFArrayGetCount(CFArrayRef arr);
const void *CFArrayGetValueAtIndex(CFArrayRef arr, CFIndex idx);

CFMutableDictionaryRef CFDictionaryCreateMutable(CFAllocatorRef alloc, CFIndex cap, const void *kcb, const void *vcb);
void CFDictionarySetValue(CFMutableDictionaryRef d, const void *k, const void *v);
const void *CFDictionaryGetValue(CFDictionaryRef d, const void *k);
CFIndex CFDictionaryGetCount(CFDictionaryRef d);
void CFDictionaryGetKeysAndValues(CFDictionaryRef d, const void **keys, const void **values);

CVReturn CVPixelBufferCreate(CFAllocatorRef alloc, size_t width, size_t height,
                             FourCharCode pixelFormatType, CFDictionaryRef attrs, CVPixelBufferRef *out);
CVReturn CVPixelBufferLockBaseAddress(CVPixelBufferRef pb, uint64_t flags);
CVReturn CVPixelBufferUnlockBaseAddress(CVPixelBufferRef pb, uint64_t flags);
void *CVPixelBufferGetBaseAddressOfPlane(CVPixelBufferRef pb, size_t planeIndex);
size_t CVPixelBufferGetBytesPerRowOfPlane(CVPixelBufferRef pb, size_t planeIndex);

OSStatus CMVideoFormatDescriptionCreateForImageBuffer(CFAllocatorRef alloc, CVPixelBufferRef pb,
                                                      CMVideoFormatDescriptionRef *out);
OSStatus CMVideoFormatDescriptionCreate(CFAllocatorRef alloc, uint32_t codecType,
                                        int32_t width, int32_t height,
                                        CFDictionaryRef extensions,
                                        CMVideoFormatDescriptionRef *out);
CMTime CMTimeMake(int64_t value, int32_t timescale);
OSStatus CMSampleBufferCreateReadyWithImageBuffer(CFAllocatorRef alloc, CVPixelBufferRef pb,
                                                  CMVideoFormatDescriptionRef fmt,
                                                  const CMSampleTimingInfo *timing,
                                                  CMSampleBufferRef *out);

struct PicassoCMBaseVTable;
int32_t picasso_test_CMDerivedObjectCreate(CFAllocatorRef alloc, const struct PicassoCMBaseVTable *vt,
                                           uint64_t cid, void **out);
void *picasso_test_CMBaseObjectGetDerivedStorage(void *obj);
uint64_t picasso_test_FigCaptureDeviceGetClassID(void);
uint64_t picasso_test_FigCaptureStreamGetClassID(void);
void *picasso_test_CMNotificationCenterGetDefaultLocalCenter(void);
void picasso_test_CMNotificationCenterPostNotification(void *center, CFStringRef name, const void *obj, CFDictionaryRef info);
int32_t picasso_test_CMBufferQueueEnqueue(void *q, CMSampleBufferRef sbuf);
CMClockRef picasso_test_CMClockGetHostTimeClock(void);
OSStatus picasso_test_CMVideoFormatDescriptionCreate(CFAllocatorRef alloc, uint32_t codecType,
                                                     int32_t width, int32_t height,
                                                     CFDictionaryRef extensions,
                                                     CMVideoFormatDescriptionRef *out);

#ifdef __cplusplus
}
#endif
