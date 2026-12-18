// SPDX-License-Identifier: BSD-2-Clause-Patent
// Shared userspace/kernel transport ABI for AppleH13CamIn (SM7250 picasso).
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define kPicassoCameraServiceName "AppleH13CamIn"
#define kPicassoCameraUserClientClass "AppleH13CamInUserClient"
#define kPicassoCameraAbiVersion 1u
#define kPicassoCameraConnectCamera 0u
#define kPicassoCameraConnectControl 0x5043414du
#define kPicassoCameraMaxRingSlots 4u
#define kPicassoCameraMemRing 0u

enum PicassoCameraSensorId {
    kPicassoSensorRearUltraWide = 0,  // OV8856 8MP
    kPicassoSensorFront = 1,          // S5K3T2 20MP (4-in-1 binned)
    kPicassoSensorRearWide = 2,       // IMX686 64MP (4-in-1 binned)
    kPicassoSensorCount = 3,
};

enum PicassoCameraBayerOrder {
    kPicassoBayerBggr = 0,
    kPicassoBayerGbrg = 1,
    kPicassoBayerGrbg = 2,
    kPicassoBayerRggb = 3,
};

enum PicassoCameraSelector {
    kPicassoCamSelGetInfo = 0,
    kPicassoCamSelStartStream = 1,
    kPicassoCamSelStopStream = 2,
    kPicassoCamSelDequeueFrame = 3,
    kPicassoCamSelReleaseFrame = 4,
    kPicassoCamSelGetStatus = 5,
    kPicassoCamSelSetAe = 6,
    kPicassoCamSelSetFocus = 7,
    kPicassoCamSelSetFlash = 8,
    kPicassoCamSelGetFlashStatus = 9,
    kPicassoCamSelTrace = 10,
};

struct PicassoCameraSensorInfo {
    uint32_t sensorId;
    uint32_t width;
    uint32_t height;
    uint32_t rawStride;
    uint32_t rawBpp;
    uint32_t bayerOrder;
    uint32_t flags;
    uint32_t maxFps;
    uint32_t minExposureLines;
    uint32_t maxExposureLines;
    uint32_t minGainQ8;
    uint32_t maxGainQ8;
    uint32_t hasAf;
    uint32_t reserved[3];
};

struct PicassoCameraInfoResp {
    uint32_t abiVersion;
    uint32_t flags;
    uint32_t sensorCount;
    uint32_t camssReady;
    uint32_t flashReady;
    uint32_t flashMaxTorchMa;
    uint32_t flashMaxFlashMa;
    uint32_t reserved;
    struct PicassoCameraSensorInfo sensors[kPicassoSensorCount];
};

struct PicassoCameraStartReq {
    uint32_t sensorId;
    uint32_t width;
    uint32_t height;
    uint32_t fps;
    uint32_t ringSlots;
    uint32_t flags;
};

struct PicassoCameraStartResp {
    int32_t status;
    uint32_t ringBytes;
    uint32_t slotBytes;
    uint32_t slotCount;
    uint32_t width;
    uint32_t height;
    uint32_t stride;
    uint32_t bayerOrder;
};

struct PicassoCameraDequeueReq {
    uint32_t timeoutMs;
    uint32_t flags;
};

struct PicassoCameraDequeueResp {
    int32_t status;
    uint32_t hasFrame;
    uint32_t slotIndex;
    uint32_t slotOffset;
    uint32_t filledBytes;
    uint32_t width;
    uint32_t height;
    uint32_t stride;
    uint32_t frameSeq;
    uint32_t exposureLines;
    uint32_t gainQ8;
    uint32_t reserved;
    uint64_t timestampNs;
};

struct PicassoCameraReleaseReq {
    uint32_t slotIndex;
    uint32_t flags;
};

struct PicassoCameraStatusResp {
    uint32_t abiVersion;
    uint32_t active;
    uint32_t activeSensor;
    uint32_t camssReady;
    uint32_t flashMode;
    uint32_t flashCurrentMa;
    uint32_t flashOverheated;
    uint32_t reserved;
    uint32_t framesCaptured;
    uint32_t framesDropped;
    uint32_t irqCount;
    uint32_t errorCount;
    int32_t lastError;
    uint32_t reserved2;
};

struct PicassoCameraAeReq {
    uint32_t exposureLines;
    uint32_t gainQ8;
};

struct PicassoCameraFocusReq {
    uint32_t vcmPos;
    uint32_t flags;
};

struct PicassoCameraFlashReq {
    uint32_t mode;
    uint32_t totalMa;
    uint32_t durationMs;
    uint32_t flags;
};

struct PicassoCameraFlashResp {
    int32_t status;
    uint32_t mode;
    uint32_t currentMa;
    uint32_t overheated;
};

struct PicassoCameraTraceReq {
    uint32_t stage;
    uint32_t arg0;
    uint32_t arg1;
    uint32_t arg2;
    char tag[32];
};

#ifdef __cplusplus
}
#endif
