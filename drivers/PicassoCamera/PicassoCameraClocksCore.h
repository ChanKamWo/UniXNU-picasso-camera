// SPDX-License-Identifier: BSD-2-Clause-Patent
// Pure header-only SM7250 GCC + CAMCC v2.0 (Lucid/Zonda/GDSC/RCG2/CBCR) sequence.
#pragma once
#include <stdint.h>
#include "PicassoCameraRegs.h"

namespace picasso_camera {

constexpr uint32_t kPllModeOutCtrl = 1u << 0;
constexpr uint32_t kPllModeBypassNl = 1u << 1;
constexpr uint32_t kPllModeResetN = 1u << 2;
constexpr uint32_t kPllModeVoteFsm = 1u << 20;
constexpr uint32_t kPllModeUpdateBypass = 1u << 23;
constexpr uint32_t kPllModeLockDet = 1u << 31;

constexpr uint32_t kPllOutMask = 0x7u;
constexpr uint32_t kZondaPllOutMask = 0xfu;
constexpr uint32_t kPllStandby = 0x0u;
constexpr uint32_t kPllRun = 0x1u;
constexpr uint32_t kTrionPllCalVal = 0x44u;

constexpr uint32_t kCbcrEnableBit = 1u << 0;
constexpr uint32_t kCbcrClkOffBit = 1u << 31;

constexpr uint32_t kGdscSwCollapseBit = 1u << 0;
constexpr uint32_t kGdscPwrOnBit = 1u << 31;

constexpr uint32_t kRcgCmdUpdateBit = 1u << 0;

struct LucidPllConfig {
    uint32_t l;
    uint32_t alpha;
    uint32_t config_ctl;
    uint32_t config_ctl_hi;
    uint32_t config_ctl_hi1;
    uint32_t user_ctl;
    uint32_t user_ctl_hi;
    uint32_t user_ctl_hi1;
    uint32_t test_ctl;
    uint32_t test_ctl_hi;
    uint32_t test_ctl_hi1;
};

// Verified from sm7250 camcc-sm7250.c
constexpr LucidPllConfig kCamCcPll0Cfg = {
    0x3eu, 0x8000u, 0x20485699u, 0x00002261u, 0x329a699cu,
    0x00000001u, 0x00000805u, 0x00000000u, 0x00000000u, 0x00000000u, 0x01800000u,
};
constexpr LucidPllConfig kCamCcPll3Cfg = {
    0x27u, 0x9555u, 0x20485699u, 0x00002261u, 0x329a699cu,
    0x00000001u, 0x00000805u, 0x00000000u, 0x00000000u, 0x00000000u, 0x01800000u,
};

// Zonda v2.0 silicon values (0023-clk-qcom-camcc-sm7250-pll2-v2.patch)
constexpr uint32_t kPll2ZondaL = 0x32u;
constexpr uint32_t kPll2ZondaConfigCtl = 0x38200920u;
constexpr uint32_t kPll2ZondaConfigCtlHi = 0x15002001u;
constexpr uint32_t kPll2ZondaConfigCtlHi1 = 0x80000000u;
constexpr uint32_t kPll2ZondaUserCtl = 0xe0000101u;
constexpr uint32_t kPll2ZondaTestCtl = 0x00000000u;

template <class Io>
inline bool gcc_enable_cbcr(Io &io, uint32_t off) {
    uint32_t v = io.gcc_read(off);
    io.gcc_write(off, v | kCbcrEnableBit);
    for (unsigned i = 0; i < 500u; ++i) {
        if ((io.gcc_read(off) & kCbcrClkOffBit) == 0u) return true;
        io.delay_us(1u);
    }
    return (io.gcc_read(off) & kCbcrClkOffBit) == 0u;
}

template <class Io>
inline bool gcc_enable_camera(Io &io) {
    return gcc_enable_cbcr(io, kGccCameraAhbClk) &&
           gcc_enable_cbcr(io, kGccCameraXoClk) &&
           gcc_enable_cbcr(io, kGccQmipCameraNrtAhbClk) &&
           gcc_enable_cbcr(io, kGccQmipCameraRtAhbClk) &&
           gcc_enable_cbcr(io, kGccCameraHfAxiClk) &&
           gcc_enable_cbcr(io, kGccCameraSfAxiClk);
}

template <class Io>
inline bool camcc_enable_gdsc(Io &io, uint32_t gdscr) {
    uint32_t v = io.camcc_read(gdscr);
    io.camcc_write(gdscr, v & ~kGdscSwCollapseBit);
    for (unsigned i = 0; i < 500u; ++i) {
        if (io.camcc_read(gdscr) & kGdscPwrOnBit) {
            io.delay_us(1u);
            return true;
        }
        io.delay_us(1u);
    }
    return (io.camcc_read(gdscr) & kGdscPwrOnBit) != 0u;
}

template <class Io>
inline bool camcc_disable_gdsc(Io &io, uint32_t gdscr) {
    uint32_t v = io.camcc_read(gdscr);
    io.camcc_write(gdscr, v | kGdscSwCollapseBit);
    for (unsigned i = 0; i < 500u; ++i) {
        if ((io.camcc_read(gdscr) & kGdscPwrOnBit) == 0u) return true;
        io.delay_us(1u);
    }
    return (io.camcc_read(gdscr) & kGdscPwrOnBit) == 0u;
}

template <class Io>
inline void camcc_write_nz(Io &io, uint32_t off, uint32_t val) {
    if (val) io.camcc_write(off, val);
}

template <class Io>
inline bool camcc_enable_lucid_pll(Io &io, uint32_t base, const LucidPllConfig &cfg) {
    // [CLK_ALPHA_PLL_TYPE_TRION] offsets: L=0x04 CAL_L=0x08 USER=0x0c..0x14 CFG=0x18..0x20 TEST=0x24..0x2c OPMODE=0x38 ALPHA=0x40
    uint32_t mode = io.camcc_read(base + 0x00u);
    uint32_t op = io.camcc_read(base + 0x38u);
    if (mode & kPllModeVoteFsm) return false;
    if ((op & kPllRun) && (mode & kPllModeOutCtrl) && (mode & kPllModeLockDet)) return true;

    camcc_write_nz(io, base + 0x04u, cfg.l);
    io.camcc_write(base + 0x08u, kTrionPllCalVal);
    camcc_write_nz(io, base + 0x40u, cfg.alpha);
    camcc_write_nz(io, base + 0x18u, cfg.config_ctl);
    camcc_write_nz(io, base + 0x1cu, cfg.config_ctl_hi);
    camcc_write_nz(io, base + 0x20u, cfg.config_ctl_hi1);
    camcc_write_nz(io, base + 0x0cu, cfg.user_ctl);
    camcc_write_nz(io, base + 0x10u, cfg.user_ctl_hi);
    camcc_write_nz(io, base + 0x14u, cfg.user_ctl_hi1);
    camcc_write_nz(io, base + 0x24u, cfg.test_ctl);
    camcc_write_nz(io, base + 0x28u, cfg.test_ctl_hi);
    camcc_write_nz(io, base + 0x2cu, cfg.test_ctl_hi1);

    mode = io.camcc_read(base + 0x00u);
    mode = (mode | kPllModeUpdateBypass) & ~kPllModeOutCtrl;
    io.camcc_write(base + 0x00u, mode);
    io.camcc_write(base + 0x38u, kPllStandby);
    io.camcc_write(base + 0x00u, mode | kPllModeResetN);

    io.camcc_write(base + 0x38u, kPllRun);
    bool locked = false;
    for (unsigned i = 0; i < 1000u; ++i) {
        if (io.camcc_read(base + 0x00u) & kPllModeLockDet) {
            locked = true;
            break;
        }
        io.delay_us(1u);
    }
    if (!locked) return false;

    io.camcc_write(base + 0x0cu, io.camcc_read(base + 0x0cu) | kPllOutMask);
    io.camcc_write(base + 0x00u, io.camcc_read(base + 0x00u) | kPllModeOutCtrl);
    return true;
}

template <class Io>
inline bool camcc_enable_zonda_pll2_v2(Io &io) {
    // [CLK_ALPHA_PLL_TYPE_ZONDA] offsets: L=0x04 ALPHA=0x08 USER=0x0c CFG=0x10..0x18 TEST=0x1c..0x24 OPMODE=0x28
    constexpr uint32_t base = kCamCcPll2;
    uint32_t mode = io.camcc_read(base + 0x00u);
    uint32_t op = io.camcc_read(base + 0x28u);
    if (mode & kPllModeVoteFsm) return false;
    if ((op & kPllRun) && (mode & kPllModeOutCtrl) && (mode & kPllModeLockDet)) return true;

    io.camcc_write(base + 0x04u, kPll2ZondaL);
    io.camcc_write(base + 0x10u, kPll2ZondaConfigCtl);
    io.camcc_write(base + 0x14u, kPll2ZondaConfigCtlHi);
    io.camcc_write(base + 0x18u, kPll2ZondaConfigCtlHi1);
    io.camcc_write(base + 0x0cu, kPll2ZondaUserCtl);
    io.camcc_write(base + 0x1cu, kPll2ZondaTestCtl);

    mode = io.camcc_read(base + 0x00u) & ~(kPllModeBypassNl | kPllModeOutCtrl);
    io.camcc_write(base + 0x00u, mode);
    io.camcc_write(base + 0x00u, mode | kPllModeBypassNl);
    io.delay_us(1u);
    io.camcc_write(base + 0x00u, mode | kPllModeBypassNl | kPllModeResetN);
    io.camcc_write(base + 0x28u, kPllRun);

    bool locked = false;
    for (unsigned i = 0; i < 1000u; ++i) {
        if (io.camcc_read(base + 0x00u) & kPllModeLockDet) {
            locked = true;
            break;
        }
        io.delay_us(1u);
    }
    if (!locked) return false;

    io.camcc_write(base + 0x0cu, io.camcc_read(base + 0x0cu) | kZondaPllOutMask);
    io.camcc_write(base + 0x00u, io.camcc_read(base + 0x00u) | kPllModeOutCtrl);
    return true;
}

template <class Io>
inline bool camcc_set_rcg(Io &io, uint32_t cmd_rcgr, uint32_t src_sel, uint32_t hid_div, bool clear_mnd = false) {
    uint32_t cfg = io.camcc_read(cmd_rcgr + 4u);
    uint32_t mask = (0x7u << 8) | 0x1fu | (clear_mnd ? (0x3u << 12) : 0u);
    cfg = (cfg & ~mask) | ((src_sel & 0x7u) << 8) | (hid_div & 0x1fu);
    io.camcc_write(cmd_rcgr + 4u, cfg);
    io.camcc_write(cmd_rcgr, io.camcc_read(cmd_rcgr) | kRcgCmdUpdateBit);
    for (unsigned i = 0; i < 500u; ++i) {
        if ((io.camcc_read(cmd_rcgr) & kRcgCmdUpdateBit) == 0u) return true;
        io.delay_us(1u);
    }
    return (io.camcc_read(cmd_rcgr) & kRcgCmdUpdateBit) == 0u;
}

template <class Io>
inline bool camcc_enable_cbcr(Io &io, uint32_t cbcr) {
    io.camcc_write(cbcr, io.camcc_read(cbcr) | kCbcrEnableBit);
    for (unsigned i = 0; i < 500u; ++i) {
        if ((io.camcc_read(cbcr) & kCbcrClkOffBit) == 0u) return true;
        io.delay_us(1u);
    }
    return (io.camcc_read(cbcr) & kCbcrClkOffBit) == 0u;
}

template <class Io>
inline void camcc_disable_cbcr(Io &io, uint32_t cbcr) {
    io.camcc_write(cbcr, io.camcc_read(cbcr) & ~kCbcrEnableBit);
}

template <class Io>
inline bool camcc_power_up_core(Io &io) {
    if (!gcc_enable_camera(io)) return false;
    if (!camcc_enable_lucid_pll(io, kCamCcPll0, kCamCcPll0Cfg)) return false;
    if (!camcc_enable_zonda_pll2_v2(io)) return false;
    if (!camcc_enable_lucid_pll(io, kCamCcPll3, kCamCcPll3Cfg)) return false;
    if (!camcc_set_rcg(io, kRcgSlowAhb, 3u, 9u)) return false;
    if (!camcc_set_rcg(io, kRcgFastAhb, 2u, 7u)) return false;
    if (!camcc_set_rcg(io, kRcgCamnocAxi, 5u, 3u)) return false;
    if (!camcc_enable_gdsc(io, kGdscTitanTop)) return false;
    return camcc_enable_cbcr(io, kCbcrCoreAhb) &&
           camcc_enable_cbcr(io, kCbcrCpasAhb) &&
           camcc_enable_cbcr(io, kCbcrCamnocAxi);
}

template <class Io>
inline bool camcc_enable_cci(Io &io, uint8_t cci_bus) {
    if (cci_bus > 1u) return false;
    uint32_t rcg = cci_bus ? kRcgCci1 : kRcgCci0;
    uint32_t cbcr = cci_bus ? kCbcrCci1 : kCbcrCci0;
    // PLL0_OUT_EVEN (600 MHz) / 16 -> 37.5 MHz (hid_div = 31)
    return camcc_set_rcg(io, rcg, 2u, 31u) && camcc_enable_cbcr(io, cbcr);
}

template <class Io>
inline bool camcc_enable_mclk(Io &io, uint8_t idx) {
    static constexpr uint32_t kRcgs[3] = {kRcgMclk0, kRcgMclk1, kRcgMclk2};
    static constexpr uint32_t kCbcrs[3] = {kCbcrMclk0, kCbcrMclk1, kCbcrMclk2};
    if (idx > 2u) return false;
    // 19.2 MHz BI_TCXO bypass (src=0, hid_div=1, clear MND mode bits)
    return camcc_set_rcg(io, kRcgs[idx], 0u, 1u, true) && camcc_enable_cbcr(io, kCbcrs[idx]);
}

template <class Io>
inline bool camcc_enable_csiphy(Io &io, uint8_t idx) {
    static constexpr uint32_t kTimerRcgs[3] = {kRcgCsi0PhyTimer, kRcgCsi1PhyTimer, kRcgCsi2PhyTimer};
    static constexpr uint32_t kTimerCbcrs[3] = {kCbcrCsi0PhyTimer, kCbcrCsi1PhyTimer, kCbcrCsi2PhyTimer};
    static constexpr uint32_t kPhyCbcrs[3] = {kCbcrCsiphy0, kCbcrCsiphy1, kCbcrCsiphy2};
    if (idx > 2u) return false;
    return camcc_set_rcg(io, kRcgCphyRx, 5u, 4u) &&
           camcc_set_rcg(io, kTimerRcgs[idx], 2u, 3u) &&
           camcc_enable_cbcr(io, kTimerCbcrs[idx]) &&
           camcc_enable_cbcr(io, kPhyCbcrs[idx]);
}

template <class Io>
inline bool camcc_enable_vfe_pipe(Io &io, uint8_t vfe_idx) {
    if (vfe_idx == 0u) {
        return camcc_enable_gdsc(io, kGdscIfe0) &&
               camcc_set_rcg(io, kRcgIfe0, 6u, 1u) &&
               camcc_set_rcg(io, kRcgIfe0Csid, 5u, 4u) &&
               camcc_enable_cbcr(io, kCbcrIfe0Axi) &&
               camcc_enable_cbcr(io, kCbcrIfe0CphyRx) &&
               camcc_enable_cbcr(io, kCbcrIfe0Csid) &&
               camcc_enable_cbcr(io, kCbcrIfe0);
    }
    if (vfe_idx == 1u) {
        return camcc_enable_gdsc(io, kGdscIfe1) &&
               camcc_set_rcg(io, kRcgIfe1, 6u, 1u) &&
               camcc_set_rcg(io, kRcgIfe1Csid, 5u, 4u) &&
               camcc_enable_cbcr(io, kCbcrIfe1Axi) &&
               camcc_enable_cbcr(io, kCbcrIfe1CphyRx) &&
               camcc_enable_cbcr(io, kCbcrIfe1Csid) &&
               camcc_enable_cbcr(io, kCbcrIfe1);
    }
    if (vfe_idx == 2u) {
        return camcc_set_rcg(io, kRcgIfeLite, 3u, 1u) &&
               camcc_set_rcg(io, kRcgIfeLiteCsid, 5u, 4u) &&
               camcc_enable_cbcr(io, kCbcrIfeLiteCphyRx) &&
               camcc_enable_cbcr(io, kCbcrIfeLiteCsid) &&
               camcc_enable_cbcr(io, kCbcrIfeLite);
    }
    return false;
}

}  // namespace picasso_camera
