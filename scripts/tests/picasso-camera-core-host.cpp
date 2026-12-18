// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <unordered_map>
#include <vector>

#include "PicassoCameraRegs.h"
#include "PicassoCameraSmmu.h"
#include "PicassoCameraTlmmCore.h"
#include "PicassoCameraClocksCore.h"
#include "PicassoCameraCciCore.h"
#include "PicassoCameraTransport.h"

static_assert(sizeof(PicassoCameraSensorInfo) == 64u, "SensorInfo ABI size");
static_assert(sizeof(PicassoCameraInfoResp) == 224u, "InfoResp ABI size");
static_assert(sizeof(PicassoCameraStartReq) == 24u, "StartReq ABI size");
static_assert(sizeof(PicassoCameraStartResp) == 32u, "StartResp ABI size");
static_assert(sizeof(PicassoCameraDequeueReq) == 8u, "DequeueReq ABI size");
static_assert(sizeof(PicassoCameraDequeueResp) == 56u, "DequeueResp ABI size");
static_assert(sizeof(PicassoCameraReleaseReq) == 8u, "ReleaseReq ABI size");
static_assert(sizeof(PicassoCameraStatusResp) == 56u, "StatusResp ABI size");
static_assert(sizeof(PicassoCameraAeReq) == 8u, "AeReq ABI size");
static_assert(sizeof(PicassoCameraFocusReq) == 8u, "FocusReq ABI size");
static_assert(sizeof(PicassoCameraFlashReq) == 16u, "FlashReq ABI size");
static_assert(sizeof(PicassoCameraFlashResp) == 16u, "FlashResp ABI size");
static_assert(sizeof(PicassoCameraTraceReq) == 48u, "TraceReq ABI size");

using namespace picasso_camera;

namespace {

void test_smmu() {
    static constexpr uint16_t kIfeSids[] = {
        0x900, 0x880, 0x820, 0x920, 0x8a0, 0x940, 0x8c0,
        0xd00, 0xc80, 0xc20, 0xd20, 0xca0, 0xd40, 0xcc0,
    };
    const uint32_t ifeSmr = 0x80000000u | (uint32_t(kCamSmmuIfeMask) << 16) | kCamSmmuIfeSid;
    assert(ifeSmr == 0x85e00800u);
    for (uint16_t sid : kIfeSids) {
        assert(cam_smr_overlaps(ifeSmr, sid, 0u));
        assert(cam_smr_overlaps(ifeSmr, sid, kCamSmmuIfeMask));
    }

    static constexpr uint16_t kOtherSids[] = {0xb40, 0x1380, 0x1360, 0x1403, 0x1404, 0x0e0, 0x0c0, 0x020};
    for (uint16_t sid : kOtherSids) {
        assert(!cam_smr_overlaps(ifeSmr, sid, 0u));
    }

    std::unordered_map<uint32_t, uint32_t> regs;
    // Standard APPS SMMU geometry: 128 SMRs, 32 banks, 32 global pages, s2_idx = 2
    regs[0x20] = (1u << 30) | (1u << 27) | 128u;
    regs[0x24] = (4u << 28) | (2u << 16) | 32u;
    regs[0x28] = (1u << 12);
    // Existing streams: DPU 0xb40, Venus 0x1380/0x60 & 0x1360, ADSP 0x1403/0x1404
    regs[0x800 + 0 * 4] = 0x80000000u | 0x0b40u; regs[0xc00 + 0 * 4] = 1u;
    regs[0x800 + 1 * 4] = 0x80601380u;            regs[0xc00 + 1 * 4] = 2u;
    regs[0x800 + 2 * 4] = 0x80001360u;            regs[0xc00 + 2 * 4] = 2u;
    regs[0x800 + 3 * 4] = 0x80001403u;            regs[0xc00 + 3 * 4] = 3u;
    regs[(32 + 2) * 4096u + 0x24] = (0x1c0u << 16); // test ASID collision avoidance

    auto read = [&](uint32_t off) -> uint32_t {
        auto it = regs.find(off);
        return it == regs.end() ? 0u : it->second;
    };
    auto write = [&](uint32_t off, uint32_t val) { regs[off] = val; };
    auto write64 = [&](uint32_t off, uint64_t val) {
        regs[off] = uint32_t(val);
        regs[off + 4] = uint32_t(val >> 32);
    };

    CamSmmuPlan plan = picasso_cam_smmu_plan(read);
    assert(plan.error == 0);
    assert(plan.slot == 4u);
    assert(plan.bank == 4u);
    assert(plan.asid == 0x1c1u);

    alignas(4096) uint64_t l1[512] = {};
    alignas(4096) uint64_t l2[512] = {};
    alignas(4096) uint64_t l3[4 * 512] = {};
    const uint64_t l3Pas[4] = {0x90000000ULL, 0x90001000ULL, 0x90002000ULL, 0x90003000ULL};
    assert(picasso_cam_smmu_init_tables(l1, 0x8fff0000ULL, l2, 0x8fff1000ULL, l3, l3Pas, 4) == 0);
    assert(l1[3] == (0x8fff1000ULL | 3ull));
    assert(l1[0] == 0 && l1[1] == 0 && l1[2] == 0);
    for (unsigned p = 0; p < 4; ++p) assert(l2[p] == (l3Pas[p] | 3ull));

    assert(picasso_cam_smmu_program(plan, 0x8fff0000ULL, read, write, write64) == 0);
    assert(regs[0x800 + 4 * 4] == ifeSmr);
    assert(regs[0xc00 + 4 * 4] == 4u);
    uint32_t cb = (plan.pages + plan.bank) * 4096u;
    assert((regs[cb] & 0xfffu) == 0x127u);
    assert(regs[cb + 0x20] == 0x8fff0000u);
    assert(regs[cb + 0x24] == (0x01c1u << 16));
    assert(picasso_cam_smmu_tlbi(plan, read, write) == 0);
    assert(picasso_cam_smmu_leaf_pte(0xa8001000ULL) == 0xa8001e43ULL);

    // Reject conflicting SMR on re-plan
    CamSmmuPlan conflict = picasso_cam_smmu_plan(read);
    assert(conflict.error == -16);
    assert(conflict.conflictVal == ifeSmr);
}

struct MockTlmm {
    std::unordered_map<uint64_t, uint32_t> regs;
    struct Write { TlmmTile tile; uint32_t off; uint32_t val; };
    std::vector<Write> history;

    uint64_t key(TlmmTile t, uint32_t o) { return (uint64_t(t) << 32) | o; }
    uint32_t tlmm_read(TlmmTile t, uint32_t o) { return regs[key(t, o)]; }
    void tlmm_write(TlmmTile t, uint32_t o, uint32_t v) {
        regs[key(t, o)] = v;
        history.push_back({t, o, v});
    }
};

void test_tlmm() {
    MockTlmm io;
    // Set WEST eGPIO 122 HIGH -> must target kTileWest, write IN_OUT before CFG, and set BIT(12)
    assert(tlmm_set_output(io, kGpioUwVanaEn, true) == 0);
    assert(io.history.size() == 2u);
    assert(io.history[0].tile == kTileWest && io.history[0].off == (122u * kTlmmPinStride + kTlmmRegInOut));
    assert(io.history[0].val == kTlmmOutValBit);
    assert(io.history[1].tile == kTileWest && io.history[1].off == (122u * kTlmmPinStride + kTlmmRegCfg));
    assert((io.history[1].val & kTlmmOeBit) != 0);
    assert((io.history[1].val & kTlmmEgpioEnableBit) != 0);

    for (uint8_t eg : {kGpioUwVanaEn, kGpioFrontLdoEn, kGpioUwVdigEn, kGpioWideVanaEn}) {
        assert(tlmm_set_output(io, eg, true) == 0);
        uint32_t cfg = io.tlmm_read(kTileWest, uint32_t(eg) * kTlmmPinStride + kTlmmRegCfg);
        assert((cfg & kTlmmEgpioEnableBit) != 0);
        assert((cfg & kTlmmOeBit) != 0);
    }

    // Non-eGPIO WEST pin 56 and EAST pins 45, 68, 29, 30, 32 do not set BIT(12) unless BIT(11) present
    assert(tlmm_set_output(io, kGpioMacroVanaEn, true) == 0);
    assert((io.tlmm_read(kTileWest, 56u * kTlmmPinStride) & kTlmmEgpioEnableBit) == 0);
    for (uint8_t ep : {kGpioWideVdigEn, kGpioSharedVioEn, kGpioWideReset, kGpioUwReset, kGpioFrontReset}) {
        assert(tlmm_set_output(io, ep, false) == 0);
        uint32_t cfg = io.tlmm_read(kTileEast, uint32_t(ep) * kTlmmPinStride + kTlmmRegCfg);
        assert((cfg & kTlmmEgpioEnableBit) == 0);
        assert((cfg & kTlmmOeBit) != 0);
    }

    // MCLK and CCI muxes -> func 1 on kTileEast
    for (uint8_t p : {kGpioMclk0, kGpioMclk1, kGpioMclk2}) {
        assert(tlmm_config_mux(io, p, 1u, 4u, kTlmmPullNone) == 0);
        uint32_t cfg = io.tlmm_read(kTileEast, uint32_t(p) * kTlmmPinStride);
        assert(((cfg >> 2) & 0xfu) == 1u);
        assert(((cfg >> 6) & 7u) == 1u); // 4 mA -> 1
    }
    for (uint8_t p : {kGpioCci0Sda0, kGpioCci0Scl0, kGpioCci0Sda1, kGpioCci0Scl1, kGpioCci1Sda0, kGpioCci1Scl0}) {
        assert(tlmm_config_mux(io, p, 1u, 2u, kTlmmPullUp) == 0);
        uint32_t cfg = io.tlmm_read(kTileEast, uint32_t(p) * kTlmmPinStride);
        assert(((cfg >> 2) & 0xfu) == 1u);
        assert((cfg & 3u) == kTlmmPullUp);
    }
}

struct MockClocks {
    std::unordered_map<uint32_t, uint32_t> gcc;
    std::unordered_map<uint32_t, uint32_t> camcc;
    void delay_us(unsigned) {}

    uint32_t gcc_read(uint32_t off) { return gcc[off]; }
    void gcc_write(uint32_t off, uint32_t v) {
        if (v & kCbcrEnableBit) v &= ~kCbcrClkOffBit;
        else v |= kCbcrClkOffBit;
        gcc[off] = v;
    }

    uint32_t camcc_read(uint32_t off) { return camcc[off]; }
    void camcc_write(uint32_t off, uint32_t v) {
        // Auto-model lock/pwr/update completions
        if ((off == kCamCcPll0 + 0x38u || off == kCamCcPll3 + 0x38u) && v == kPllRun) {
            camcc[off - 0x38u] |= kPllModeLockDet;
        }
        if (off == kCamCcPll2 + 0x28u && v == kPllRun) {
            camcc[kCamCcPll2] |= kPllModeLockDet;
        }
        if (off == kGdscTitanTop || off == kGdscIfe0 || off == kGdscIfe1) {
            if (v & kGdscSwCollapseBit) v &= ~kGdscPwrOnBit;
            else v |= kGdscPwrOnBit;
        }
        if (off == kRcgSlowAhb || off == kRcgFastAhb || off == kRcgCamnocAxi ||
            off == kRcgCci0 || off == kRcgCci1 || off == kRcgMclk0 ||
            off == kRcgMclk1 || off == kRcgMclk2 || off == kRcgCphyRx ||
            off == kRcgCsi0PhyTimer || off == kRcgCsi1PhyTimer || off == kRcgCsi2PhyTimer ||
            off == kRcgIfe0 || off == kRcgIfe0Csid || off == kRcgIfe1 ||
            off == kRcgIfe1Csid || off == kRcgIfeLite || off == kRcgIfeLiteCsid) {
            v &= ~kRcgCmdUpdateBit;
        }
        if (off == kCbcrCoreAhb || off == kCbcrCpasAhb || off == kCbcrCamnocAxi ||
            off == kCbcrCci0 || off == kCbcrCci1 || off == kCbcrMclk0 ||
            off == kCbcrMclk1 || off == kCbcrMclk2 || off == kCbcrCsi0PhyTimer ||
            off == kCbcrCsiphy0 || off == kCbcrCsi1PhyTimer || off == kCbcrCsiphy1 ||
            off == kCbcrCsi2PhyTimer || off == kCbcrCsiphy2 || off == kCbcrIfe0Axi ||
            off == kCbcrIfe0CphyRx || off == kCbcrIfe0Csid || off == kCbcrIfe0 ||
            off == kCbcrIfe1Axi || off == kCbcrIfe1CphyRx || off == kCbcrIfe1Csid ||
            off == kCbcrIfe1 || off == kCbcrIfeLiteCphyRx || off == kCbcrIfeLiteCsid ||
            off == kCbcrIfeLite) {
            if (v & kCbcrEnableBit) v &= ~kCbcrClkOffBit;
            else v |= kCbcrClkOffBit;
        }
        camcc[off] = v;
    }
};

void test_clocks() {
    MockClocks io;
    // Start with all CBCRs OFF and GDSCs collapsed
    for (uint32_t g : {kGccCameraAhbClk, kGccCameraXoClk, kGccQmipCameraNrtAhbClk,
                       kGccQmipCameraRtAhbClk, kGccCameraHfAxiClk, kGccCameraSfAxiClk}) {
        io.gcc[g] = kCbcrClkOffBit;
    }
    for (uint32_t g : {kGdscTitanTop, kGdscIfe0, kGdscIfe1}) {
        io.camcc[g] = kGdscSwCollapseBit;
    }

    assert(camcc_power_up_core(io));
    for (uint32_t g : {kGccCameraAhbClk, kGccCameraXoClk, kGccQmipCameraNrtAhbClk,
                       kGccQmipCameraRtAhbClk, kGccCameraHfAxiClk, kGccCameraSfAxiClk}) {
        assert((io.gcc[g] & (kCbcrEnableBit | kCbcrClkOffBit)) == kCbcrEnableBit);
    }

    // Verify PLL2 v2.0 silicon values
    assert(io.camcc[kCamCcPll2 + 0x04u] == 0x32u);
    assert(io.camcc[kCamCcPll2 + 0x10u] == 0x38200920u);
    assert(io.camcc[kCamCcPll2 + 0x14u] == 0x15002001u);
    assert(io.camcc[kCamCcPll2 + 0x18u] == 0x80000000u);
    assert((io.camcc[kCamCcPll2 + 0x0cu] & 0xf000010fu) == 0xe000010fu);
    // Verify Lucid PLL0 CAL_L and ALPHA offsets
    assert(io.camcc[kCamCcPll0 + 0x08u] == 0x44u);
    assert(io.camcc[kCamCcPll0 + 0x40u] == 0x8000u);

    // CCI0 / CCI1 -> src=2 (PLL0_EVEN), hid_div=31 (37.5 MHz)
    assert(camcc_enable_cci(io, 0u));
    assert(camcc_enable_cci(io, 1u));
    assert((io.camcc[kRcgCci0 + 4u] & 0x71fu) == ((2u << 8) | 31u));
    assert((io.camcc[kRcgCci1 + 4u] & 0x71fu) == ((2u << 8) | 31u));

    // MCLK0/1/2 -> src=0 (XO 19.2 MHz)
    for (uint8_t m = 0; m < 3u; ++m) assert(camcc_enable_mclk(io, m));
    assert((io.camcc[kRcgMclk0 + 4u] & 0x71fu) == 1u);
    assert((io.camcc[kRcgMclk1 + 4u] & 0x71fu) == 1u);
    assert((io.camcc[kRcgMclk2 + 4u] & 0x71fu) == 1u);

    for (uint8_t p = 0; p < 3u; ++p) {
        assert(camcc_enable_csiphy(io, p));
        assert(camcc_enable_vfe_pipe(io, p));
    }
    assert(camcc_disable_gdsc(io, kGdscIfe0));
    assert((io.camcc[kGdscIfe0] & kGdscPwrOnBit) == 0u);
}

struct MockCci {
    std::unordered_map<uint32_t, uint32_t> regs;
    std::vector<uint32_t> qwords[2][2];
    uint8_t mock_read_bytes[4] = {};
    bool force_nack = false;
    void delay_us(unsigned) {}

    uint32_t cci_read(uint32_t off) {
        for (uint32_t m = 0; m < 2; ++m) {
            for (uint32_t q = 0; q < 2; ++q) {
                if (off == cci_cur_words(m, q)) return uint32_t(qwords[m][q].size());
            }
            if (off == cci_read_level(m)) return 1u;
            if (off == cci_read_data(m)) {
                return (uint32_t(mock_read_bytes[0]) << 8) | (uint32_t(mock_read_bytes[1]) << 16);
            }
        }
        return regs[off];
    }

    void cci_write(uint32_t off, uint32_t v) {
        regs[off] = v;
        for (uint32_t m = 0; m < 2; ++m) {
            for (uint32_t q = 0; q < 2; ++q) {
                if (off == cci_load(m, q)) {
                    qwords[m][q].push_back(v);
                    return;
                }
            }
        }
        if (off == kCciResetCmd && (v == kCciResetAll || v == 1u)) {
            regs[kCciIrqStatus] |= kCciResetDone;
        }
        if (off == kCciIrqClear) regs[kCciIrqStatus] &= ~v;
        if (off == kCciQueueStart) {
            for (uint32_t m = 0; m < 2; ++m) {
                if (v & (3u << (m * 2u))) {
                    regs[kCciIrqStatus] |= force_nack ? cci_st_nack(m) : cci_st_done(m);
                }
            }
        }
    }
};

void test_cci() {
    MockCci io;
    assert(cci_reset(io));
    assert(cci_init_master(io, 0u, true) == 0);
    assert(cci_init_master(io, 1u, true) == 0);
    assert(io.regs[cci_scl_ctl(0)] == ((38u << 16) | 56u));
    assert(io.regs[cci_scl_ctl(1)] == ((38u << 16) | 56u));
    assert(io.regs[cci_misc_ctl(0)] == ((1u << 8) | (6u << 4) | 3u));

    // Write reg 0x0100 = 0x01 (mode select) to IMX686 (master 1, slave 0x1a)
    io.qwords[1][0].clear();
    const uint8_t val = 0x01u;
    assert(cci_write_reg16(io, 1u, 0x1au, 0x0100u, &val, 1u) == 0);
    // Expected queue 0 words: SET_PARAM(0x1a), LOCK, CMD_WRITE(len=3) + 0x01 + 0x00 + 0x01, UNLOCK, REPORT
    assert(io.qwords[1][0].size() == 5u);
    assert(io.qwords[1][0][0] == (kCciCmdSetParam | (0x1au << 4) | (3u << 16)));
    assert(io.qwords[1][0][1] == kCciCmdLock);
    assert(io.qwords[1][0][2] == ((kCciCmdWrite | (3u << 4)) | (0x01u << 8) | (0x00u << 16) | (0x01u << 24)));
    assert(io.qwords[1][0][3] == kCciCmdUnlock);
    assert(io.qwords[1][0][4] == (kCciCmdReport | kCciCmdReportIrq));

    // Read 2-byte chip ID 0x0686, 0x3142, 0x885a
    struct { uint8_t slave; uint16_t reg; uint8_t b0; uint8_t b1; } cases[] = {
        {0x1au, 0x0016u, 0x06u, 0x86u},
        {0x56u, 0x0000u, 0x31u, 0x42u},
        {0x10u, 0x300bu, 0x88u, 0x5au},
    };
    for (const auto &c : cases) {
        io.qwords[0][1].clear();
        io.mock_read_bytes[0] = c.b0;
        io.mock_read_bytes[1] = c.b1;
        uint8_t out[2] = {};
        assert(cci_read_reg16(io, 0u, c.slave, c.reg, out, 2u) == 0);
        assert(out[0] == c.b0 && out[1] == c.b1);
        assert(io.qwords[0][1][2] == (kCciCmdWriteDisableP | (2u << 4) | (uint32_t(c.reg >> 8) << 8) | (uint32_t(c.reg & 0xffu) << 16)));
        assert(io.qwords[0][1][3] == (kCciCmdRead | (2u << 4)));
    }

    // NACK triggers reset and returns kCciErrNack
    io.force_nack = true;
    uint8_t dummy[2] = {};
    assert(cci_read_reg16(io, 0u, 0x1au, 0x0016u, dummy, 2u) == kCciErrNack);
}

void test_transport_abi() {
    assert(kPicassoCameraAbiVersion == 1u);
    assert(kPicassoCameraMaxRingSlots == 4u);
    assert(kPicassoSensorRearUltraWide == 0u);
    assert(kPicassoSensorFront == 1u);
    assert(kPicassoSensorRearWide == 2u);
    assert(kPicassoSensorCount == 3u);
    const uint32_t selectors[] = {
        kPicassoCamSelGetInfo, kPicassoCamSelStartStream, kPicassoCamSelStopStream,
        kPicassoCamSelDequeueFrame, kPicassoCamSelReleaseFrame, kPicassoCamSelGetStatus,
        kPicassoCamSelSetAe, kPicassoCamSelSetFocus, kPicassoCamSelSetFlash,
        kPicassoCamSelGetFlashStatus, kPicassoCamSelTrace,
    };
    assert(sizeof(selectors) / sizeof(selectors[0]) == 11u);
    for (uint32_t i = 0; i < 11u; ++i) {
        assert(selectors[i] == i);
    }
    assert(offsetof(PicassoCameraDequeueResp, timestampNs) == 48u);
    assert(offsetof(PicassoCameraInfoResp, sensors) == 32u);
}

}  // namespace

int main() {
    test_smmu();
    test_tlmm();
    test_clocks();
    test_cci();
    test_transport_abi();
    printf("PASS: PicassoCameraCore host tests (SMMU, TLMM, CAMCC, CCI, Transport ABI all passed)\n");
    return 0;
}
