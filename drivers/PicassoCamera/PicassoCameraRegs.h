// SPDX-License-Identifier: BSD-2-Clause-Patent
// Verified SM7250 (picasso) CAMSS, GCC, CAMCC, TLMM, SMMU and sensor constants.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace picasso_camera {

// ---- GCC camera branches (0x00100000) ----
constexpr uint64_t kGccBase = 0x00100000ULL;
constexpr uint64_t kGccBytes = 0x00100000ULL;
constexpr uint32_t kGccCameraAhbClk = 0x0b008u;
constexpr uint32_t kGccQmipCameraNrtAhbClk = 0x0b018u;
constexpr uint32_t kGccQmipCameraRtAhbClk = 0x0b01cu;
constexpr uint32_t kGccCameraHfAxiClk = 0x0b028u;
constexpr uint32_t kGccCameraSfAxiClk = 0x0b02cu;
constexpr uint32_t kGccCameraXoClk = 0x0b03cu;

// ---- CAMCC (0x0ad00000) ----
constexpr uint64_t kCamCcBase = 0x0ad00000ULL;
constexpr uint64_t kCamCcBytes = 0x00010000ULL;

constexpr uint32_t kCamCcPll0 = 0x0000u;
constexpr uint32_t kCamCcPll1 = 0x1000u;
constexpr uint32_t kCamCcPll2 = 0x2000u;
constexpr uint32_t kCamCcPll3 = 0x3000u;
constexpr uint32_t kCamCcPll4 = 0x4000u;

constexpr uint32_t kGdscIfe0 = 0xa004u;
constexpr uint32_t kGdscIfe1 = 0xb004u;
constexpr uint32_t kGdscTitanTop = 0xc1c4u;

constexpr uint32_t kRcgMclk0 = 0x5004u;
constexpr uint32_t kRcgMclk1 = 0x5024u;
constexpr uint32_t kRcgMclk2 = 0x5044u;
constexpr uint32_t kRcgCsi0PhyTimer = 0x6004u;
constexpr uint32_t kRcgCsi1PhyTimer = 0x6028u;
constexpr uint32_t kRcgCsi2PhyTimer = 0x604cu;
constexpr uint32_t kRcgFastAhb = 0x703cu;
constexpr uint32_t kRcgSlowAhb = 0x7058u;
constexpr uint32_t kRcgIfe0 = 0xa010u;
constexpr uint32_t kRcgIfe0Csid = 0xa03cu;
constexpr uint32_t kRcgCphyRx = 0xa064u;
constexpr uint32_t kRcgIfe1 = 0xb010u;
constexpr uint32_t kRcgIfe1Csid = 0xb034u;
constexpr uint32_t kRcgIfeLite = 0xc004u;
constexpr uint32_t kRcgIfeLiteCsid = 0xc020u;
constexpr uint32_t kRcgCci0 = 0xc0c4u;
constexpr uint32_t kRcgCci1 = 0xc0e0u;
constexpr uint32_t kRcgCamnocAxi = 0xc12cu;

constexpr uint32_t kCbcrMclk0 = 0x501cu;
constexpr uint32_t kCbcrMclk1 = 0x503cu;
constexpr uint32_t kCbcrMclk2 = 0x505cu;
constexpr uint32_t kCbcrCsi0PhyTimer = 0x601cu;
constexpr uint32_t kCbcrCsiphy0 = 0x6020u;
constexpr uint32_t kCbcrCsi1PhyTimer = 0x6040u;
constexpr uint32_t kCbcrCsiphy1 = 0x6044u;
constexpr uint32_t kCbcrCsi2PhyTimer = 0x6064u;
constexpr uint32_t kCbcrCsiphy2 = 0x6068u;
constexpr uint32_t kCbcrIfe0 = 0xa028u;
constexpr uint32_t kCbcrIfe0Csid = 0xa054u;
constexpr uint32_t kCbcrIfe0CphyRx = 0xa07cu;
constexpr uint32_t kCbcrIfe0Axi = 0xa080u;
constexpr uint32_t kCbcrIfe1 = 0xb028u;
constexpr uint32_t kCbcrIfe1Csid = 0xb04cu;
constexpr uint32_t kCbcrIfe1CphyRx = 0xb054u;
constexpr uint32_t kCbcrIfe1Axi = 0xb058u;
constexpr uint32_t kCbcrIfeLite = 0xc01cu;
constexpr uint32_t kCbcrIfeLiteCsid = 0xc038u;
constexpr uint32_t kCbcrIfeLiteCphyRx = 0xc040u;
constexpr uint32_t kCbcrCci0 = 0xc0dcu;
constexpr uint32_t kCbcrCci1 = 0xc0f8u;
constexpr uint32_t kCbcrCpasAhb = 0xc124u;
constexpr uint32_t kCbcrCamnocAxi = 0xc148u;
constexpr uint32_t kCbcrCoreAhb = 0xc184u;

// ---- TLMM (0x0f000000) ----
constexpr uint64_t kTlmmSouthBase = 0x0f100000ULL;
constexpr uint64_t kTlmmWestBase = 0x0f500000ULL;
constexpr uint64_t kTlmmEastBase = 0x0f900000ULL;
constexpr uint64_t kTlmmTileBytes = 0x00100000ULL;
constexpr uint32_t kTlmmPinStride = 0x1000u;

enum TlmmTile : uint8_t {
    kTileSouth = 0,
    kTileWest = 1,
    kTileEast = 2,
};

enum CameraGpio : uint8_t {
    kGpioMclk0 = 13,
    kGpioMclk1 = 14,
    kGpioMclk2 = 15,
    kGpioCci0Sda0 = 17,
    kGpioCci0Scl0 = 18,
    kGpioCci0Sda1 = 19,
    kGpioCci0Scl1 = 20,
    kGpioCci1Sda0 = 27,
    kGpioCci1Scl0 = 28,
    kGpioWideReset = 29,
    kGpioUwReset = 30,
    kGpioFrontReset = 32,
    kGpioWideVdigEn = 45,
    kGpioMacroVanaEn = 56,
    kGpioSharedVioEn = 68,
    kGpioUwVanaEn = 122,
    kGpioFrontLdoEn = 125,
    kGpioUwVdigEn = 126,
    kGpioWideVanaEn = 127,
};

// ---- CAMSS & CCI MMIO ----
constexpr uint64_t kCpasBase = 0x0ac40000ULL;
constexpr uint64_t kCpasBytes = 0x00004000ULL;
constexpr uint64_t kCci0Base = 0x0ac4a000ULL;
constexpr uint64_t kCci1Base = 0x0ac4b000ULL;
constexpr uint64_t kCciBytes = 0x00001000ULL;

constexpr uint64_t kCsiphy0Base = 0x0ace0000ULL;
constexpr uint64_t kCsiphy1Base = 0x0ace2000ULL;
constexpr uint64_t kCsiphy2Base = 0x0ace4000ULL;
constexpr uint64_t kCsiphyStride = 0x00002000ULL;
constexpr uint64_t kCsiphyBytes = 0x00002000ULL;

constexpr uint64_t kCsid0Base = 0x0acb3000ULL;
constexpr uint64_t kCsid1Base = 0x0acba000ULL;
constexpr uint64_t kCsidLite0Base = 0x0acc8000ULL;
constexpr uint64_t kCsidBytes = 0x00001000ULL;

constexpr uint64_t kVfe0Base = 0x0acaf000ULL;
constexpr uint64_t kVfe0Bytes = 0x00005200ULL;
constexpr uint64_t kVfe1Base = 0x0acb6000ULL;
constexpr uint64_t kVfe1Bytes = 0x00005200ULL;
constexpr uint64_t kVfeLite0Base = 0x0acc4000ULL;
constexpr uint64_t kVfeLite0Bytes = 0x00004000ULL;

// ---- APPS SMMU (0x15000000) ----
// Fits inside picasso.dtb msm_cam_smmu_ife qcom,iommu-dma-addr-pool [0x7400000, 0xe0000000)
// using L1[3] -> L2[0..127] (256 MiB window).
constexpr uint64_t kCamSmmuBase = 0x15000000ULL;
constexpr uint64_t kCamSmmuBytes = 0x00100000ULL;
constexpr uint16_t kCamSmmuIfeSid = 0x0800u;
constexpr uint16_t kCamSmmuIfeMask = 0x05e0u;
constexpr uint32_t kCamIovaBase = 0xc0000000u;
constexpr uint32_t kCamIovaSpan = 0x10000000u;
constexpr uint32_t kCamIovaL2Count = 128u;
constexpr uint32_t kCamIovaPages = kCamIovaSpan / 4096u;

enum CameraId : uint32_t {
    kCameraRearMain = 0,       // IMX686 64MP binned 4624x3472 C-PHY
    kCameraFront = 1,          // S5K3T2 20MP binned 2592x1940 D-PHY
    kCameraRearUltraWide = 2,  // OV8856 8MP 3280x2464 D-PHY
    kCameraCount = 3,
};

struct SensorHardwareSpec {
    uint32_t id;
    const char *name;
    uint8_t cci_bus;
    uint8_t cci_master;
    uint8_t i2c_addr;
    uint8_t mclk_idx;
    uint8_t reset_gpio;
    uint8_t csiphy_idx;
    uint8_t csid_idx;
    uint8_t vfe_idx;
    bool is_cphy;
    uint8_t lanes_or_trios;
    uint32_t active_width;
    uint32_t active_height;
    uint32_t rdi_stride;
};

constexpr SensorHardwareSpec kSensorSpecs[kCameraCount] = {
    {
        kCameraRearMain, "IMX686",
        0u, 1u, 0x1au, 1u, kGpioWideReset, 1u, 2u, 2u, true, 3u,
        4624u, 3472u, 5792u,
    },
    {
        kCameraFront, "S5K3T2",
        0u, 0u, 0x56u, 0u, kGpioFrontReset, 2u, 1u, 1u, false, 4u,
        2592u, 1940u, 3248u,
    },
    {
        kCameraRearUltraWide, "OV8856",
        1u, 0u, 0x10u, 2u, kGpioUwReset, 0u, 0u, 0u, false, 2u,
        3280u, 2464u, 4112u,
    },
};

}  // namespace picasso_camera
