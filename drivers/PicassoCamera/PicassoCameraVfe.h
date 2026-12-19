// SPDX-License-Identifier: BSD-2-Clause-Patent
// Spectra 3xx Gen2 (SM7250) CSID 170 + VFE 170 / VFE-Lite0 RDI0 RAW10 DMA helpers.
#pragma once
#include <stdint.h>

namespace picasso_camera {

// ---- CSID 170 (csid0/csid1/csid_lite0) ----
constexpr uint32_t kCsidHwVersion = 0x000u;
constexpr uint32_t kCsidRstStrobes = 0x010u;
constexpr uint32_t kCsidCsi2IrqStatus = 0x020u;
constexpr uint32_t kCsidCsi2IrqMask = 0x024u;
constexpr uint32_t kCsidCsi2IrqClear = 0x028u;
constexpr uint32_t kCsidIppIrqMask = 0x034u;
constexpr uint32_t kCsidIppIrqClear = 0x038u;
constexpr uint32_t kCsidTopIrqStatus = 0x070u;
constexpr uint32_t kCsidTopIrqMask = 0x074u;
constexpr uint32_t kCsidTopIrqClear = 0x078u;
constexpr uint32_t kCsidIrqCmd = 0x080u;
constexpr uint32_t kCsidRxCfg0 = 0x100u;
constexpr uint32_t kCsidRxCfg1 = 0x104u;
constexpr uint32_t kCsidRxCaptureCtrl = 0x108u;
constexpr uint32_t kCsidIppCfg0 = 0x200u;

static inline constexpr bool csid_is_lite(uint32_t csidIdx) { return csidIdx == 2u; }
static inline constexpr uint32_t csid_rdi_irq_status(uint32_t n) { return 0x040u + 0x10u * n; }
static inline constexpr uint32_t csid_rdi_irq_mask(uint32_t n) { return 0x044u + 0x10u * n; }
static inline constexpr uint32_t csid_rdi_irq_clear(uint32_t n) { return 0x048u + 0x10u * n; }
static inline constexpr uint32_t csid_rdi_cfg0(uint32_t n) { return 0x300u + 0x100u * n; }
static inline constexpr uint32_t csid_rdi_cfg1(uint32_t n) { return 0x304u + 0x100u * n; }
static inline constexpr uint32_t csid_rdi_ctrl(uint32_t n) { return 0x308u + 0x100u * n; }
static inline constexpr uint32_t csid_rdi_frm_drop_pattern(uint32_t n) { return 0x30cu + 0x100u * n; }
static inline constexpr uint32_t csid_rdi_frm_drop_period(uint32_t n) { return 0x310u + 0x100u * n; }
static inline constexpr uint32_t csid_rdi_irq_sub_pattern(uint32_t n) { return 0x314u + 0x100u * n; }
static inline constexpr uint32_t csid_rdi_irq_sub_period(uint32_t n) { return 0x318u + 0x100u * n; }
static inline constexpr uint32_t csid_rdi_pix_drop_pattern(uint32_t n) { return 0x324u + 0x100u * n; }
static inline constexpr uint32_t csid_rdi_pix_drop_period(uint32_t n) { return 0x328u + 0x100u * n; }
static inline constexpr uint32_t csid_rdi_line_drop_pattern(uint32_t n) { return 0x32cu + 0x100u * n; }
static inline constexpr uint32_t csid_rdi_line_drop_period(uint32_t n) { return 0x330u + 0x100u * n; }

static inline constexpr uint32_t csid_rdi_irq_status(uint32_t csidIdx, uint32_t n) {
    return (csid_is_lite(csidIdx) ? 0x030u : 0x040u) + 0x10u * n;
}
static inline constexpr uint32_t csid_rdi_irq_mask(uint32_t csidIdx, uint32_t n) {
    return (csid_is_lite(csidIdx) ? 0x034u : 0x044u) + 0x10u * n;
}
static inline constexpr uint32_t csid_rdi_irq_clear(uint32_t csidIdx, uint32_t n) {
    return (csid_is_lite(csidIdx) ? 0x038u : 0x048u) + 0x10u * n;
}
static inline constexpr uint32_t csid_rdi_cfg0(uint32_t csidIdx, uint32_t n) {
    return (csid_is_lite(csidIdx) ? 0x200u : 0x300u) + 0x100u * n;
}
static inline constexpr uint32_t csid_rdi_cfg1(uint32_t csidIdx, uint32_t n) {
    return (csid_is_lite(csidIdx) ? 0x204u : 0x304u) + 0x100u * n;
}
static inline constexpr uint32_t csid_rdi_ctrl(uint32_t csidIdx, uint32_t n) {
    return (csid_is_lite(csidIdx) ? 0x208u : 0x308u) + 0x100u * n;
}
static inline constexpr uint32_t csid_rdi_frm_drop_pattern(uint32_t csidIdx, uint32_t n) {
    return (csid_is_lite(csidIdx) ? 0x20cu : 0x30cu) + 0x100u * n;
}
static inline constexpr uint32_t csid_rdi_frm_drop_period(uint32_t csidIdx, uint32_t n) {
    return (csid_is_lite(csidIdx) ? 0x210u : 0x310u) + 0x100u * n;
}
static inline constexpr uint32_t csid_rdi_irq_sub_pattern(uint32_t csidIdx, uint32_t n) {
    return (csid_is_lite(csidIdx) ? 0x214u : 0x314u) + 0x100u * n;
}
static inline constexpr uint32_t csid_rdi_irq_sub_period(uint32_t csidIdx, uint32_t n) {
    return (csid_is_lite(csidIdx) ? 0x218u : 0x318u) + 0x100u * n;
}
static inline constexpr uint32_t csid_rdi_pix_drop_pattern(uint32_t csidIdx, uint32_t n) {
    return (csid_is_lite(csidIdx) ? 0x224u : 0x324u) + 0x100u * n;
}
static inline constexpr uint32_t csid_rdi_pix_drop_period(uint32_t csidIdx, uint32_t n) {
    return (csid_is_lite(csidIdx) ? 0x228u : 0x328u) + 0x100u * n;
}
static inline constexpr uint32_t csid_rdi_line_drop_pattern(uint32_t csidIdx, uint32_t n) {
    return (csid_is_lite(csidIdx) ? 0x22cu : 0x32cu) + 0x100u * n;
}
static inline constexpr uint32_t csid_rdi_line_drop_period(uint32_t csidIdx, uint32_t n) {
    return (csid_is_lite(csidIdx) ? 0x230u : 0x330u) + 0x100u * n;
}

constexpr uint32_t kCsidRxCfg0PhyTypeCphy = 1u << 24;
constexpr uint32_t kCsidCsi2RstDone = 1u << 27;
constexpr uint32_t kCsidCsi2Errors = 0x05ffb800u;
constexpr uint32_t kCsidRdiRstDone = 1u << 1;
constexpr uint32_t kCsidRdiOverflow = 1u << 2;
constexpr uint32_t kCsidRdiEof = 1u << 9;
constexpr uint32_t kCsidRdiSof = 1u << 12;
constexpr uint32_t kCsidResumeAtFrameBoundary = 1u;
constexpr uint32_t kCsidHaltImmediately = 2u;
constexpr uint32_t kCsidTimestampStbPostIrq = 2u;
constexpr uint32_t kMipiDtRaw10 = 0x2bu;
constexpr uint32_t kCsidDecodePayload = 0xfu;

// ---- VFE 170 (vfe0/vfe1/vfe_lite0) ----
constexpr uint32_t kVfeHwVersion = 0x0000u;
constexpr uint32_t kVfeResetCmd = 0x0018u;
constexpr uint32_t kVfeResetHwAndReg = 0x3f9fu;
constexpr uint32_t kVfeIrqGlobalClear = 0x0058u;
constexpr uint32_t kVfeIrqMask0 = 0x005cu;
constexpr uint32_t kVfeIrqMask1 = 0x0060u;
constexpr uint32_t kVfeIrqClear0 = 0x0064u;
constexpr uint32_t kVfeIrqClear1 = 0x0068u;
constexpr uint32_t kVfeIrqStatus0 = 0x006cu;
constexpr uint32_t kVfeIrqStatus1 = 0x0070u;
constexpr uint32_t kVfeRegUpdate = 0x04acu;
constexpr uint32_t kVfeRdi0RegUpdate = 0x2u;
constexpr uint32_t kVfeIrq0Reset = 1u << 31;
constexpr uint32_t kVfeIrq0Bus = 1u << 9;
constexpr uint32_t kVfeIrq0Rdi0Sof = 1u << 27;

constexpr uint32_t kBusCgcOvd = 0x200cu;
static inline constexpr uint32_t vfe_bus_irq_mask(uint32_t n) { return 0x2044u + 4u * n; }
static inline constexpr uint32_t vfe_bus_irq_clear(uint32_t n) { return 0x2050u + 4u * n; }
static inline constexpr uint32_t vfe_bus_irq_status(uint32_t n) { return 0x205cu + 4u * n; }
constexpr uint32_t kBusIrqGlobalClear = 0x2068u;
constexpr uint32_t kBusAddrSyncFrameHdr = 0x2080u;
constexpr uint32_t kBusAddrNoSync = 0x2084u;
constexpr uint32_t kBusTestCtrl = 0x211cu;
constexpr uint32_t kBusDebugCfg = 0x226cu;

constexpr uint32_t kWm0Status0 = 0x2200u;
constexpr uint32_t kWm0Cfg = 0x2208u;
constexpr uint32_t kWm0ImageAddr = 0x2214u;
constexpr uint32_t kWm0Width = 0x221cu;
constexpr uint32_t kWm0Height = 0x2220u;
constexpr uint32_t kWm0Packer = 0x2224u;
constexpr uint32_t kWm0Stride = 0x2228u;
constexpr uint32_t kWm0IrqSubPeriod = 0x2248u;
constexpr uint32_t kWm0IrqSubPattern = 0x224cu;
constexpr uint32_t kWm0FrmdropPeriod = 0x2250u;
constexpr uint32_t kWm0FrmdropPattern = 0x2254u;
constexpr uint32_t kWm0FrameInc = 0x2258u;
constexpr uint32_t kWm0BurstLimit = 0x225cu;
constexpr uint32_t kWmRdiDefault = 0xff01u;
constexpr uint32_t kWmEnFrameBased = 0x3u;
constexpr uint32_t kBusIrq1Wm0Done = 1u << 0;

template <class Io>
static inline bool csid_poll(Io &io, uint32_t csidIdx, uint32_t off, uint32_t mask, uint32_t want, unsigned us) {
    for (unsigned i = 0; i < us; ++i) {
        if ((io.csid_read(csidIdx, off) & mask) == want) return true;
        io.delay_us(1u);
    }
    return (io.csid_read(csidIdx, off) & mask) == want;
}

template <class Io>
static inline bool vfe_poll(Io &io, uint32_t vfeIdx, uint32_t off, uint32_t mask, uint32_t want, unsigned us) {
    for (unsigned i = 0; i < us; ++i) {
        if ((io.vfe_read(vfeIdx, off) & mask) == want) return true;
        io.delay_us(1u);
    }
    return (io.vfe_read(vfeIdx, off) & mask) == want;
}

static inline uint32_t csid_lane_assign_for_count(uint8_t lanesOrTrios) {
    if (lanesOrTrios <= 2u) return 0x0010u;
    if (lanesOrTrios == 3u) return 0x0210u;
    return 0x3210u;
}

template <class Io>
static inline bool csid_reset(Io &io, uint32_t csidIdx) {
    io.csid_write(csidIdx, kCsidCsi2IrqMask, 0u);
    if (!csid_is_lite(csidIdx)) io.csid_write(csidIdx, kCsidIppIrqMask, 0u);
    for (uint32_t n = 0; n < 3u; ++n) io.csid_write(csidIdx, csid_rdi_irq_mask(csidIdx, n), 0u);
    io.csid_write(csidIdx, kCsidTopIrqClear, 1u);
    io.csid_write(csidIdx, kCsidCsi2IrqClear, 0x0fffffffu);
    if (!csid_is_lite(csidIdx)) io.csid_write(csidIdx, kCsidIppIrqClear, 0x7fffu);
    for (uint32_t n = 0; n < 3u; ++n) io.csid_write(csidIdx, csid_rdi_irq_clear(csidIdx, n), 0x7fffu);
    io.csid_write(csidIdx, kCsidIrqCmd, 1u);
    io.csid_write(csidIdx, kCsidRxCfg1, 0x80u);
    if (!csid_is_lite(csidIdx)) io.csid_write(csidIdx, kCsidIppCfg0, 1u);
    for (uint32_t n = 0; n < 3u; ++n) io.csid_write(csidIdx, csid_rdi_cfg0(csidIdx, n), 2u);
    io.csid_write(csidIdx, kCsidRstStrobes, 0x1eu);
    bool hw = csid_poll(io, csidIdx, kCsidTopIrqStatus, 1u, 1u, 1000u);
    io.csid_write(csidIdx, kCsidRstStrobes, 1u);
    bool reg = csid_poll(io, csidIdx, kCsidTopIrqStatus, 1u, 1u, 1000u);
    io.delay_us(100u);
    return hw && reg;
}

template <class Io>
static inline int csid_configure_rdi0(Io &io, uint32_t csidIdx, uint32_t phyIdx, bool isCphy,
                                      uint8_t lanesOrTrios, uint32_t vc = 0u, uint32_t dt = kMipiDtRaw10) {
    if (csidIdx > 2u || phyIdx > 2u || !lanesOrTrios || lanesOrTrios > 4u || vc > 3u) return -22;
    const uint32_t laneAssign = csid_lane_assign_for_count(lanesOrTrios);
    uint32_t rxCfg0 = uint32_t(lanesOrTrios - 1u) | (laneAssign << 4) | ((phyIdx & 0x3u) << 20);
    if (isCphy) rxCfg0 |= kCsidRxCfg0PhyTypeCphy;
    io.csid_write(csidIdx, kCsidRxCfg0, rxCfg0);
    io.csid_write(csidIdx, kCsidRxCfg1, (1u << 6) | 1u);
    io.csid_write(csidIdx, kCsidCsi2IrqMask, kCsidCsi2RstDone | kCsidCsi2Errors);

    const uint32_t rdiCfg0 = (vc << 22) | ((dt & 0x3fu) << 16) | (kCsidDecodePayload << 12) | (1u << 2) | 3u;
    io.csid_write(csidIdx, csid_rdi_cfg0(csidIdx, 0u), rdiCfg0);
    io.csid_write(csidIdx, csid_rdi_cfg1(csidIdx, 0u), kCsidTimestampStbPostIrq);
    io.csid_write(csidIdx, csid_rdi_frm_drop_period(csidIdx, 0u), 1u);
    io.csid_write(csidIdx, csid_rdi_frm_drop_pattern(csidIdx, 0u), 0u);
    io.csid_write(csidIdx, csid_rdi_irq_sub_period(csidIdx, 0u), 1u);
    io.csid_write(csidIdx, csid_rdi_irq_sub_pattern(csidIdx, 0u), 0u);
    io.csid_write(csidIdx, csid_rdi_pix_drop_pattern(csidIdx, 0u), 0u);
    io.csid_write(csidIdx, csid_rdi_pix_drop_period(csidIdx, 0u), 1u);
    io.csid_write(csidIdx, csid_rdi_line_drop_pattern(csidIdx, 0u), 0u);
    io.csid_write(csidIdx, csid_rdi_line_drop_period(csidIdx, 0u), 1u);
    io.csid_write(csidIdx, csid_rdi_ctrl(csidIdx, 0u), 0u);
    io.csid_write(csidIdx, csid_rdi_cfg0(csidIdx, 0u), rdiCfg0 | (1u << 31));
    io.csid_write(csidIdx, kCsidRxCaptureCtrl, 0u);
    return 0;
}

template <class Io>
static inline void csid_start_rdi0(Io &io, uint32_t csidIdx) {
    io.csid_write(csidIdx, csid_rdi_ctrl(csidIdx, 0u), kCsidResumeAtFrameBoundary);
    io.csid_write(csidIdx, csid_rdi_irq_mask(csidIdx, 0u),
                  kCsidRdiRstDone | kCsidRdiOverflow | kCsidRdiEof | kCsidRdiSof);
}

template <class Io>
static inline void csid_stop_rdi0(Io &io, uint32_t csidIdx) {
    io.csid_write(csidIdx, csid_rdi_irq_mask(csidIdx, 0u), 0u);
    io.csid_write(csidIdx, csid_rdi_ctrl(csidIdx, 0u), kCsidHaltImmediately);
    const uint32_t cfg = io.csid_read(csidIdx, csid_rdi_cfg0(csidIdx, 0u));
    io.csid_write(csidIdx, csid_rdi_cfg0(csidIdx, 0u), cfg & ~(1u << 31));
    io.csid_write(csidIdx, kCsidCsi2IrqMask, 0u);
    io.csid_write(csidIdx, kCsidRxCfg0, 0u);
}

template <class Io>
static inline void csid_ack_irq(Io &io, uint32_t csidIdx, uint32_t *csi2Out, uint32_t *rdiOut) {
    const uint32_t top = io.csid_read(csidIdx, kCsidTopIrqStatus);
    const uint32_t csi2 = io.csid_read(csidIdx, kCsidCsi2IrqStatus);
    const uint32_t rdi = io.csid_read(csidIdx, csid_rdi_irq_status(csidIdx, 0u));
    if (csi2) io.csid_write(csidIdx, kCsidCsi2IrqClear, csi2);
    if (rdi) io.csid_write(csidIdx, csid_rdi_irq_clear(csidIdx, 0u), rdi);
    if (top) io.csid_write(csidIdx, kCsidTopIrqClear, top);
    io.csid_write(csidIdx, kCsidIrqCmd, 1u);
    if (csi2Out) *csi2Out = csi2;
    if (rdiOut) *rdiOut = rdi;
}

template <class Io>
static inline bool vfe_reset(Io &io, uint32_t vfeIdx) {
    io.vfe_write(vfeIdx, kVfeIrqMask0, kVfeIrq0Reset);
    io.vfe_write(vfeIdx, kVfeResetCmd, kVfeResetHwAndReg);
    bool done = vfe_poll(io, vfeIdx, kVfeIrqStatus0, kVfeIrq0Reset, kVfeIrq0Reset, 1000u);
    io.vfe_write(vfeIdx, kVfeIrqClear0, kVfeIrq0Reset);
    io.vfe_write(vfeIdx, kVfeIrqGlobalClear, 1u);
    return done;
}

template <class Io>
static inline void vfe_queue_rdi0_slot(Io &io, uint32_t vfeIdx, uint32_t iova, uint32_t frameBytes) {
    io.vfe_write(vfeIdx, kWm0ImageAddr, iova);
    io.vfe_write(vfeIdx, kWm0FrameInc, frameBytes);
    io.vfe_write(vfeIdx, kVfeRegUpdate, kVfeRdi0RegUpdate);
}

template <class Io>
static inline int vfe_configure_rdi0_wm(Io &io, uint32_t vfeIdx, uint32_t iova0,
                                        uint32_t iova1, uint32_t frameBytes) {
    if (vfeIdx > 2u || !frameBytes || (iova0 & 15u) || (iova1 & 15u)) return -22;
    io.vfe_write(vfeIdx, kBusDebugCfg, 0x82u);
    io.vfe_write(vfeIdx, kBusAddrSyncFrameHdr, 0u);
    io.vfe_write(vfeIdx, kBusCgcOvd, 0xfffffu);
    io.vfe_write(vfeIdx, kBusTestCtrl, 0u);
    io.vfe_write(vfeIdx, kBusAddrNoSync, (1u << 24) - 1u);
    for (uint32_t n = 0; n < 3u; ++n) io.vfe_write(vfeIdx, vfe_bus_irq_clear(n), 0xffffffffu);
    io.vfe_write(vfeIdx, kBusIrqGlobalClear, 1u);
    io.vfe_write(vfeIdx, vfe_bus_irq_mask(1u), kBusIrq1Wm0Done);
    io.vfe_write(vfeIdx, kVfeIrqMask0, kVfeIrq0Reset | kVfeIrq0Bus | kVfeIrq0Rdi0Sof);

    io.vfe_write(vfeIdx, kWm0FrmdropPeriod, 0u);
    io.vfe_write(vfeIdx, kWm0FrmdropPattern, 1u);
    io.vfe_write(vfeIdx, kWm0IrqSubPeriod, 0u);
    io.vfe_write(vfeIdx, kWm0IrqSubPattern, 1u);
    io.vfe_write(vfeIdx, kWm0BurstLimit, 0xfu);
    io.vfe_write(vfeIdx, kWm0Width, kWmRdiDefault);
    io.vfe_write(vfeIdx, kWm0Height, 0u);
    io.vfe_write(vfeIdx, kWm0Packer, 0u);
    io.vfe_write(vfeIdx, kWm0Stride, kWmRdiDefault);
    io.vfe_write(vfeIdx, kWm0Cfg, kWmEnFrameBased);

    vfe_queue_rdi0_slot(io, vfeIdx, iova0, frameBytes);
    vfe_queue_rdi0_slot(io, vfeIdx, iova1, frameBytes);
    return 0;
}

template <class Io>
static inline void vfe_ack_irq(Io &io, uint32_t vfeIdx, uint32_t *st0Out, uint32_t *bus1Out) {
    const uint32_t st0 = io.vfe_read(vfeIdx, kVfeIrqStatus0);
    const uint32_t st1 = io.vfe_read(vfeIdx, kVfeIrqStatus1);
    const uint32_t bus0 = io.vfe_read(vfeIdx, vfe_bus_irq_status(0u));
    const uint32_t bus1 = io.vfe_read(vfeIdx, vfe_bus_irq_status(1u));
    const uint32_t bus2 = io.vfe_read(vfeIdx, vfe_bus_irq_status(2u));
    if (bus0) io.vfe_write(vfeIdx, vfe_bus_irq_clear(0u), bus0);
    if (bus1) io.vfe_write(vfeIdx, vfe_bus_irq_clear(1u), bus1);
    if (bus2) io.vfe_write(vfeIdx, vfe_bus_irq_clear(2u), bus2);
    if (bus0 || bus1 || bus2) io.vfe_write(vfeIdx, kBusIrqGlobalClear, 1u);
    if (st0) io.vfe_write(vfeIdx, kVfeIrqClear0, st0);
    if (st1) io.vfe_write(vfeIdx, kVfeIrqClear1, st1);
    if (st0 || st1) io.vfe_write(vfeIdx, kVfeIrqGlobalClear, 1u);
    if (st0Out) *st0Out = st0;
    if (bus1Out) *bus1Out = bus1;
}

template <class Io>
static inline void vfe_stop(Io &io, uint32_t vfeIdx) {
    io.vfe_write(vfeIdx, kWm0Cfg, 0u);
    io.vfe_write(vfeIdx, kVfeRegUpdate, kVfeRdi0RegUpdate);
    io.vfe_write(vfeIdx, vfe_bus_irq_mask(1u), 0u);
    io.vfe_write(vfeIdx, kVfeIrqMask0, 0u);
}

// Tracks VFE's 2-deep write-master FIFO across a N-slot ring (N >= 3).
template <uint32_t MaxSlots>
struct VfeRingState {
    uint32_t slotCount = 0;
    uint32_t queued[2] = {};
    uint32_t nextIdx = 0;

    void reset(uint32_t count) {
        slotCount = (count >= 2u && count <= MaxSlots) ? count : MaxSlots;
        queued[0] = 0u;
        queued[1] = 1u % slotCount;
        nextIdx = 2u % slotCount;
    }

    uint32_t on_wm_done() {
        const uint32_t completed = queued[0];
        queued[0] = queued[1];
        queued[1] = nextIdx;
        nextIdx = (nextIdx + 1u) % slotCount;
        return completed;
    }
};

}  // namespace picasso_camera
