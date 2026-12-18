// SPDX-License-Identifier: BSD-2-Clause-Patent
// Pure header-only SM7250 TLMM EAST/WEST helper with WEST eGPIO ownership bit.
#pragma once
#include <stdint.h>
#include "PicassoCameraRegs.h"

namespace picasso_camera {

constexpr uint32_t kTlmmRegCfg = 0x00u;
constexpr uint32_t kTlmmRegInOut = 0x04u;

constexpr uint32_t kTlmmPullNone = 0u;
constexpr uint32_t kTlmmPullDown = 1u;
constexpr uint32_t kTlmmPullKeeper = 2u;
constexpr uint32_t kTlmmPullUp = 3u;

constexpr uint32_t kTlmmOeBit = 1u << 9;
constexpr uint32_t kTlmmEgpioPresentBit = 1u << 11;
constexpr uint32_t kTlmmEgpioEnableBit = 1u << 12;
constexpr uint32_t kTlmmOutValBit = 1u << 1;

struct CamGpioInfo {
    uint8_t gpio;
    TlmmTile tile;
    bool is_egpio;
};

constexpr CamGpioInfo kCameraGpioMap[] = {
    {kGpioMclk0, kTileEast, false},
    {kGpioMclk1, kTileEast, false},
    {kGpioMclk2, kTileEast, false},
    {kGpioCci0Sda0, kTileEast, false},
    {kGpioCci0Scl0, kTileEast, false},
    {kGpioCci0Sda1, kTileEast, false},
    {kGpioCci0Scl1, kTileEast, false},
    {kGpioCci1Sda0, kTileEast, false},
    {kGpioCci1Scl0, kTileEast, false},
    {kGpioWideReset, kTileEast, false},
    {kGpioUwReset, kTileEast, false},
    {kGpioFrontReset, kTileEast, false},
    {kGpioWideVdigEn, kTileEast, false},
    {kGpioMacroVanaEn, kTileWest, false},
    {kGpioSharedVioEn, kTileEast, false},
    {kGpioUwVanaEn, kTileWest, true},
    {kGpioFrontLdoEn, kTileWest, true},
    {kGpioUwVdigEn, kTileWest, true},
    {kGpioWideVanaEn, kTileWest, true},
};

static inline bool tlmm_lookup(uint8_t gpio, TlmmTile &tile, bool &is_egpio) {
    for (const auto &entry : kCameraGpioMap) {
        if (entry.gpio == gpio) {
            tile = entry.tile;
            is_egpio = entry.is_egpio;
            return true;
        }
    }
    return false;
}

static inline uint32_t tlmm_drive_bits(uint32_t drive_ma) {
    if (drive_ma <= 2u) return 0u;
    if (drive_ma >= 16u) return 7u;
    return (drive_ma / 2u) - 1u;
}

template <class Io>
static inline int tlmm_config_mux(Io &io, uint8_t gpio, uint32_t func, uint32_t drive_ma, uint32_t pull) {
    TlmmTile tile = kTileSouth;
    bool is_egpio = false;
    if (!tlmm_lookup(gpio, tile, is_egpio) || func > 15u || pull > 3u) return -22;
    uint32_t base = uint32_t(gpio) * kTlmmPinStride;
    uint32_t orig = io.tlmm_read(tile, base + kTlmmRegCfg);
    uint32_t cfg = (pull & 3u) | ((func & 0xfu) << 2) | ((tlmm_drive_bits(drive_ma) & 7u) << 6);
    if (is_egpio || (orig & kTlmmEgpioPresentBit)) cfg |= kTlmmEgpioEnableBit;
    io.tlmm_write(tile, base + kTlmmRegCfg, cfg);
    return 0;
}

template <class Io>
static inline int tlmm_set_output(Io &io, uint8_t gpio, bool high, uint32_t drive_ma = 2u, uint32_t pull = kTlmmPullNone) {
    TlmmTile tile = kTileSouth;
    bool is_egpio = false;
    if (!tlmm_lookup(gpio, tile, is_egpio) || pull > 3u) return -22;
    uint32_t base = uint32_t(gpio) * kTlmmPinStride;
    uint32_t orig = io.tlmm_read(tile, base + kTlmmRegCfg);
    // Program output data BEFORE asserting OE to avoid a glitch edge.
    io.tlmm_write(tile, base + kTlmmRegInOut, high ? kTlmmOutValBit : 0u);
    uint32_t cfg = (pull & 3u) | ((tlmm_drive_bits(drive_ma) & 7u) << 6) | kTlmmOeBit;
    if (is_egpio || (orig & kTlmmEgpioPresentBit)) cfg |= kTlmmEgpioEnableBit;
    io.tlmm_write(tile, base + kTlmmRegCfg, cfg);
    return 0;
}

}  // namespace picasso_camera
