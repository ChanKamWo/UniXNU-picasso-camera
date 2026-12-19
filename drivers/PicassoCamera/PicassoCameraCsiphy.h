// SPDX-License-Identifier: BSD-2-Clause-Patent
// SM7250 CSIPHY Gen2 v1.2.2 D-PHY (2PH) and C-PHY (3PH) register sequences.
#pragma once
#include <stdint.h>

namespace picasso_camera {

constexpr uint32_t kCsiphyCommonCtrl0 = 0x0800u;
constexpr uint32_t kCsiphyCommonCtrl5 = 0x0814u;
constexpr uint32_t kCsiphyCommonCtrl6 = 0x0818u;
constexpr uint32_t kCsiphyCommonCtrl7 = 0x081cu;
constexpr uint32_t kCsiphyCommonCtrl6ShowRevId = 0x01u;
constexpr uint32_t kCsiphyCommonCtrl5ClkEnable = 1u << 7;
constexpr uint32_t kCsiphyGlblIrqCmd = 0x0828u;
constexpr uint32_t kCsiphyIrqClear0 = 0x0858u;
constexpr uint32_t kCsiphyIrqStatus0 = 0x08b0u;
constexpr uint32_t kCsiphyTimerDefaultHz = 300000000u;

enum CsiphyParamKind : uint8_t {
    kCsiphyDefault = 0,
    kCsiphySettleLo = 1,
    kCsiphySettleHi = 2,
    kCsiphyDnp = 3,
};

struct CsiphyRegEntry {
    uint16_t addr;
    uint8_t val;
    CsiphyParamKind kind;
};

// Verbatim SM7250 Gen2 1.2.2 2PH (D-PHY) table from vendor 13-media.patch.
constexpr CsiphyRegEntry kCsiphySm7250Dphy[] = {
    {0x0800u, 0x02u, kCsiphyDefault}, {0x0884u, 0x01u, kCsiphyDefault},
    // Data lane 0
    {0x0030u, 0x00u, kCsiphyDefault}, {0x002cu, 0x01u, kCsiphyDefault},
    {0x0034u, 0x0fu, kCsiphyDefault}, {0x0010u, 0x52u, kCsiphyDefault},
    {0x001cu, 0x0au, kCsiphyDefault}, {0x0014u, 0x60u, kCsiphyDefault},
    {0x0028u, 0x00u, kCsiphyDnp},     {0x003cu, 0xb8u, kCsiphyDefault},
    {0x0000u, 0x91u, kCsiphyDefault}, {0x0004u, 0x0cu, kCsiphyDefault},
    {0x0020u, 0x00u, kCsiphyDefault}, {0x0024u, 0x00u, kCsiphyDefault},
    {0x0008u, 0x10u, kCsiphySettleLo},{0x000cu, 0x00u, kCsiphyDnp},
    {0x0038u, 0xfeu, kCsiphyDefault}, {0x005cu, 0xc0u, kCsiphyDefault},
    {0x0060u, 0x0du, kCsiphyDefault}, {0x0064u, 0x7fu, kCsiphyDnp},
    // Clock lane
    {0x0730u, 0x00u, kCsiphyDefault}, {0x072cu, 0x01u, kCsiphyDefault},
    {0x0734u, 0x0fu, kCsiphyDefault}, {0x0710u, 0x52u, kCsiphyDefault},
    {0x071cu, 0x0au, kCsiphyDefault}, {0x0714u, 0x60u, kCsiphyDefault},
    {0x0728u, 0x04u, kCsiphyDefault}, {0x073cu, 0xb8u, kCsiphyDefault},
    {0x0700u, 0x80u, kCsiphyDefault}, {0x0704u, 0x0cu, kCsiphyDefault},
    {0x0720u, 0x00u, kCsiphyDefault}, {0x0724u, 0x00u, kCsiphyDefault},
    {0x0708u, 0x10u, kCsiphySettleLo},{0x070cu, 0xffu, kCsiphyDefault},
    {0x0738u, 0x1fu, kCsiphyDefault},
    // Data lane 1
    {0x0230u, 0x00u, kCsiphyDefault}, {0x022cu, 0x01u, kCsiphyDefault},
    {0x0234u, 0x0fu, kCsiphyDefault}, {0x0210u, 0x52u, kCsiphyDefault},
    {0x021cu, 0x0au, kCsiphyDefault}, {0x0214u, 0x60u, kCsiphyDefault},
    {0x0228u, 0x00u, kCsiphyDnp},     {0x023cu, 0xb8u, kCsiphyDefault},
    {0x0200u, 0x91u, kCsiphyDefault}, {0x0204u, 0x0cu, kCsiphyDefault},
    {0x0220u, 0x00u, kCsiphyDefault}, {0x0224u, 0x00u, kCsiphyDefault},
    {0x0208u, 0x10u, kCsiphySettleLo},{0x020cu, 0x00u, kCsiphyDnp},
    {0x0238u, 0xfeu, kCsiphyDefault}, {0x025cu, 0xc0u, kCsiphyDefault},
    {0x0260u, 0x0du, kCsiphyDefault}, {0x0264u, 0x7fu, kCsiphyDnp},
    // Data lane 2
    {0x0430u, 0x00u, kCsiphyDefault}, {0x042cu, 0x01u, kCsiphyDefault},
    {0x0434u, 0x0fu, kCsiphyDefault}, {0x0410u, 0x52u, kCsiphyDefault},
    {0x041cu, 0x0au, kCsiphyDefault}, {0x0414u, 0x60u, kCsiphyDefault},
    {0x0428u, 0x00u, kCsiphyDnp},     {0x043cu, 0xb8u, kCsiphyDefault},
    {0x0400u, 0x91u, kCsiphyDefault}, {0x0404u, 0x0cu, kCsiphyDefault},
    {0x0420u, 0x00u, kCsiphyDefault}, {0x0424u, 0x00u, kCsiphyDefault},
    {0x0408u, 0x10u, kCsiphySettleLo},{0x040cu, 0x00u, kCsiphyDnp},
    {0x0438u, 0xfeu, kCsiphyDefault}, {0x045cu, 0xc0u, kCsiphyDefault},
    {0x0460u, 0x0du, kCsiphyDefault}, {0x0464u, 0x7fu, kCsiphyDnp},
    // Data lane 3
    {0x0630u, 0x00u, kCsiphyDefault}, {0x062cu, 0x01u, kCsiphyDefault},
    {0x0634u, 0x0fu, kCsiphyDefault}, {0x0610u, 0x52u, kCsiphyDefault},
    {0x061cu, 0x0au, kCsiphyDefault}, {0x0614u, 0x60u, kCsiphyDefault},
    {0x0628u, 0x00u, kCsiphyDnp},     {0x063cu, 0xb8u, kCsiphyDefault},
    {0x0600u, 0x91u, kCsiphyDefault}, {0x0604u, 0x0cu, kCsiphyDefault},
    {0x0620u, 0x00u, kCsiphyDefault}, {0x0624u, 0x00u, kCsiphyDefault},
    {0x0608u, 0x10u, kCsiphySettleLo},{0x060cu, 0x00u, kCsiphyDnp},
    {0x0638u, 0xfeu, kCsiphyDefault}, {0x065cu, 0xc0u, kCsiphyDefault},
    {0x0660u, 0x0du, kCsiphyDefault}, {0x0664u, 0x7fu, kCsiphyDnp},
};

// Verbatim SM7250 Gen2 1.2.2 3PH (C-PHY) table from picasso 0024 patch.
constexpr CsiphyRegEntry kCsiphySm7250Cphy[] = {
    {0x0800u, 0x02u, kCsiphyDefault}, {0x0884u, 0x01u, kCsiphyDefault},
    // Trio 0
    {0x015cu, 0x46u, kCsiphyDefault}, {0x0990u, 0x00u, kCsiphyDefault},
    {0x0994u, 0x00u, kCsiphyDefault}, {0x0998u, 0x00u, kCsiphyDefault},
    {0x0990u, 0x08u, kCsiphyDefault}, {0x0994u, 0x08u, kCsiphyDefault},
    {0x0998u, 0x1au, kCsiphyDefault}, {0x098cu, 0xafu, kCsiphyDefault},
    {0x0168u, 0xa0u, kCsiphyDefault}, {0x016cu, 0x25u, kCsiphyDefault},
    {0x0104u, 0x06u, kCsiphyDefault}, {0x010cu, 0x12u, kCsiphySettleLo},
    {0x0108u, 0x00u, kCsiphySettleHi},{0x0114u, 0x20u, kCsiphyDefault},
    {0x0150u, 0x00u, kCsiphyDefault}, {0x0188u, 0x00u, kCsiphyDefault},
    {0x018cu, 0x7fu, kCsiphyDefault}, {0x0190u, 0x7fu, kCsiphyDefault},
    {0x0118u, 0x3eu, kCsiphyDefault}, {0x011cu, 0x41u, kCsiphyDefault},
    {0x0120u, 0x41u, kCsiphyDefault}, {0x0124u, 0x7fu, kCsiphyDefault},
    {0x0128u, 0x00u, kCsiphyDefault}, {0x012cu, 0x00u, kCsiphyDefault},
    {0x0144u, 0x22u, kCsiphyDefault}, {0x0160u, 0x02u, kCsiphyDefault},
    {0x01ccu, 0x41u, kCsiphyDefault}, {0x0164u, 0x33u, kCsiphyDefault},
    {0x01dcu, 0x50u, kCsiphyDefault}, {0x09b0u, 0x01u, kCsiphyDefault},
    {0x0800u, 0x0eu, kCsiphyDefault}, {0x0984u, 0x20u, kCsiphyDefault},
    {0x09b4u, 0x03u, kCsiphyDefault},
    // Trio 1
    {0x035cu, 0x46u, kCsiphyDefault}, {0x0a90u, 0x00u, kCsiphyDefault},
    {0x0a94u, 0x00u, kCsiphyDefault}, {0x0a98u, 0x00u, kCsiphyDefault},
    {0x0a90u, 0x08u, kCsiphyDefault}, {0x0a94u, 0x08u, kCsiphyDefault},
    {0x0a98u, 0x1au, kCsiphyDefault}, {0x0a8cu, 0xafu, kCsiphyDefault},
    {0x0368u, 0xa0u, kCsiphyDefault}, {0x036cu, 0x25u, kCsiphyDefault},
    {0x0304u, 0x06u, kCsiphyDefault}, {0x030cu, 0x12u, kCsiphySettleLo},
    {0x0308u, 0x00u, kCsiphySettleHi},{0x0314u, 0x20u, kCsiphyDefault},
    {0x0350u, 0x00u, kCsiphyDefault}, {0x0388u, 0x00u, kCsiphyDefault},
    {0x038cu, 0x7fu, kCsiphyDefault}, {0x0390u, 0x7fu, kCsiphyDefault},
    {0x0318u, 0x3eu, kCsiphyDefault}, {0x031cu, 0x41u, kCsiphyDefault},
    {0x0320u, 0x41u, kCsiphyDefault}, {0x0324u, 0x7fu, kCsiphyDefault},
    {0x0328u, 0x00u, kCsiphyDefault}, {0x032cu, 0x00u, kCsiphyDefault},
    {0x0344u, 0x22u, kCsiphyDefault}, {0x0360u, 0x02u, kCsiphyDefault},
    {0x03ccu, 0x41u, kCsiphyDefault}, {0x0364u, 0x33u, kCsiphyDefault},
    {0x03dcu, 0x50u, kCsiphyDefault}, {0x0ab0u, 0x01u, kCsiphyDefault},
    {0x0800u, 0x0eu, kCsiphyDefault}, {0x0a84u, 0x20u, kCsiphyDefault},
    {0x0ab4u, 0x03u, kCsiphyDefault},
    // Trio 2
    {0x055cu, 0x46u, kCsiphyDefault}, {0x0b90u, 0x00u, kCsiphyDefault},
    {0x0b94u, 0x00u, kCsiphyDefault}, {0x0b98u, 0x00u, kCsiphyDefault},
    {0x0b90u, 0x08u, kCsiphyDefault}, {0x0b94u, 0x08u, kCsiphyDefault},
    {0x0b98u, 0x1au, kCsiphyDefault}, {0x0b8cu, 0xafu, kCsiphyDefault},
    {0x0568u, 0xa0u, kCsiphyDefault}, {0x056cu, 0x25u, kCsiphyDefault},
    {0x0504u, 0x06u, kCsiphyDefault}, {0x050cu, 0x12u, kCsiphySettleLo},
    {0x0508u, 0x00u, kCsiphySettleHi},{0x0514u, 0x20u, kCsiphyDefault},
    {0x0550u, 0x00u, kCsiphyDefault}, {0x0588u, 0x00u, kCsiphyDefault},
    {0x058cu, 0x7fu, kCsiphyDefault}, {0x0590u, 0x7fu, kCsiphyDefault},
    {0x0518u, 0x3eu, kCsiphyDefault}, {0x051cu, 0x41u, kCsiphyDefault},
    {0x0520u, 0x41u, kCsiphyDefault}, {0x0524u, 0x7fu, kCsiphyDefault},
    {0x0528u, 0x00u, kCsiphyDefault}, {0x052cu, 0x00u, kCsiphyDefault},
    {0x0544u, 0x22u, kCsiphyDefault}, {0x0560u, 0x02u, kCsiphyDefault},
    {0x05ccu, 0x41u, kCsiphyDefault}, {0x0564u, 0x33u, kCsiphyDefault},
    {0x05dcu, 0x50u, kCsiphyDefault}, {0x0bb0u, 0x01u, kCsiphyDefault},
    {0x0800u, 0x0eu, kCsiphyDefault}, {0x0b84u, 0x20u, kCsiphyDefault},
    {0x0bb4u, 0x03u, kCsiphyDefault},
};

static inline uint8_t csiphy_settle_cnt_calc(uint64_t linkFreqHz, uint32_t timerClkHz) {
    if (!linkFreqHz || !timerClkHz) return 0x10u;
    const uint64_t bitRateHz = linkFreqHz * 2ULL;
    const uint64_t num = 85000ULL * bitRateHz + 6000000000000ULL;
    const uint64_t den = 1000000000000ULL / uint64_t(timerClkHz);
    const uint64_t ticks = (num / bitRateHz) / (den ? den : 1ULL);
    const uint64_t settled = (ticks > 6ULL) ? (ticks - 6ULL) : 1ULL;
    return uint8_t(settled > 0xffULL ? 0xffULL : settled);
}

static inline uint8_t csiphy_common_ctrl5(bool isCphy, uint8_t numLanesOrTrios) {
    uint8_t val = isCphy ? 0u : uint8_t(kCsiphyCommonCtrl5ClkEnable);
    const uint8_t n = numLanesOrTrios > 4u ? 4u : numLanesOrTrios;
    for (uint8_t pos = 0; pos < n; ++pos) {
        val |= isCphy ? uint8_t(1u << (pos * 2u + 1u)) : uint8_t(1u << (pos * 2u));
    }
    return val;
}

template <class Io>
static inline int csiphy_configure(Io &io, uint32_t phyIdx, bool isCphy, uint8_t numLanesOrTrios,
                                   uint64_t linkFreqHz, uint32_t timerClkHz = kCsiphyTimerDefaultHz) {
    if (phyIdx > 2u || !numLanesOrTrios || (isCphy && numLanesOrTrios > 3u) || (!isCphy && numLanesOrTrios > 4u)) {
        return -22;
    }

    // Soft reset pulse on COMMON_CTRL0.
    io.csiphy_write(phyIdx, kCsiphyCommonCtrl0, 0x01u);
    io.delay_us(10u);
    io.csiphy_write(phyIdx, kCsiphyCommonCtrl0, 0x00u);

    const uint8_t ctrl5 = csiphy_common_ctrl5(isCphy, numLanesOrTrios);
    const uint8_t ctrl7 = isCphy ? 0x5au : 0x02u;
    io.csiphy_write(phyIdx, kCsiphyCommonCtrl5, ctrl5);
    io.csiphy_write(phyIdx, kCsiphyCommonCtrl6, kCsiphyCommonCtrl6ShowRevId);
    io.csiphy_write(phyIdx, kCsiphyCommonCtrl7, ctrl7);
    io.csiphy_write(phyIdx, kCsiphyCommonCtrl0, 0x00u);

    const uint8_t settle = csiphy_settle_cnt_calc(linkFreqHz, timerClkHz);
    const CsiphyRegEntry *table = isCphy ? kCsiphySm7250Cphy : kCsiphySm7250Dphy;
    const uint32_t count = isCphy
        ? uint32_t(sizeof(kCsiphySm7250Cphy) / sizeof(kCsiphySm7250Cphy[0]))
        : uint32_t(sizeof(kCsiphySm7250Dphy) / sizeof(kCsiphySm7250Dphy[0]));

    for (uint32_t i = 0; i < count; ++i) {
        if (table[i].kind == kCsiphyDnp) continue;
        uint8_t v = table[i].val;
        if (table[i].kind == kCsiphySettleLo) v = settle;
        else if (table[i].kind == kCsiphySettleHi) v = 0u;
        io.csiphy_write(phyIdx, table[i].addr, v);
    }

    // Clear any stale PHY IRQ status latches.
    for (uint32_t i = 0; i < 11u; ++i) {
        const uint32_t st = io.csiphy_read(phyIdx, kCsiphyIrqStatus0 + 4u * i);
        io.csiphy_write(phyIdx, kCsiphyIrqClear0 + 4u * i, st);
        io.csiphy_write(phyIdx, kCsiphyIrqClear0 + 4u * i, 0u);
    }
    io.csiphy_write(phyIdx, kCsiphyGlblIrqCmd, 1u);
    io.csiphy_write(phyIdx, kCsiphyGlblIrqCmd, 0u);
    return 0;
}

template <class Io>
static inline void csiphy_stop(Io &io, uint32_t phyIdx) {
    io.csiphy_write(phyIdx, kCsiphyCommonCtrl5, 0x00u);
    io.csiphy_write(phyIdx, kCsiphyCommonCtrl6, 0x00u);
    io.csiphy_write(phyIdx, kCsiphyCommonCtrl7, 0x00u);
    io.csiphy_write(phyIdx, kCsiphyCommonCtrl0, 0x01u);
    io.delay_us(10u);
    io.csiphy_write(phyIdx, kCsiphyCommonCtrl0, 0x00u);
}

}  // namespace picasso_camera
