// SPDX-License-Identifier: BSD-2-Clause-Patent
// SM7250 (picasso) cmd-db VRM lookup, RPMh parent rails, and TLMM sensor power sequencing.
#pragma once
#include <stdint.h>
#include "PicassoCameraRegs.h"
#include "PicassoCameraTlmmCore.h"

namespace picasso_camera {

constexpr uint64_t kCmdDbPhysBase = 0x80860000ULL;
constexpr uint32_t kCmdDbSpan = 0x20000u;
constexpr uint32_t kCmdDbMagic = 0x0c0330dbu;
constexpr uint16_t kCmdDbSlvVrm = 4u;

constexpr uint32_t kVrmRegVoltage = 0x0u;
constexpr uint32_t kVrmRegEnable = 0x4u;
constexpr uint32_t kVrmRegMode = 0x8u;

constexpr uint32_t kVrmModeAuto = 2u;
constexpr uint32_t kVrmModeLpm = 4u;
constexpr uint32_t kVrmModeHpm = 7u;

struct ParentVrmRail {
    const char *name;
    uint32_t mv;
    uint32_t mode;
};

constexpr ParentVrmRail kParentVrmRails[] = {
    {"ldoa5", 880u, kVrmModeHpm},    // vdd-csiphy-0p9-supply
    {"ldoa16", 2800u, kVrmModeHpm},  // vreg_l16a_2p8 (VAF / DW9807)
    {"smpa5", 1800u, kVrmModeHpm},   // vreg_s5a_1p8 (VIO parent)
    {"bobc1", 3296u, kVrmModeAuto},  // vreg_bob (VANA parent)
    {"smpc8", 1200u, kVrmModeHpm},   // vreg_s8c_1p2 (VDIG parent)
};

static inline uint16_t cmd_db_le16(const uint8_t *p) {
    return uint16_t(p[0]) | (uint16_t(p[1]) << 8);
}

static inline uint32_t cmd_db_le32(const uint8_t *p) {
    return uint32_t(cmd_db_le16(p)) | (uint32_t(cmd_db_le16(p + 2)) << 16);
}

static inline int picasso_vrm_lookup(const uint8_t *db, uint32_t size, const char *name, uint32_t *addrOut) {
    if (!db || !name || !addrOut || size < 144u || cmd_db_le32(db + 4u) != kCmdDbMagic) {
        return -22;
    }
    uint8_t query[8] = {};
    unsigned len = 0;
    while (len < 8u && name[len]) {
        query[len] = uint8_t(name[len]);
        ++len;
    }
    if (!len || (len == 8u && name[len])) return -22;

    for (unsigned r = 0; r < 8u; ++r) {
        const uint8_t *slave = db + 8u + r * 16u;
        const uint16_t slv = cmd_db_le16(slave);
        if (!slv) continue;
        if (slv != kCmdDbSlvVrm) continue;
        const uint32_t headers = 144u + cmd_db_le16(slave + 2u);
        const uint32_t count = cmd_db_le16(slave + 6u);
        if (headers > size || count > (size - headers) / 24u) return -22;
        for (uint32_t j = 0; j < count; ++j) {
            const uint8_t *entry = db + headers + j * 24u;
            bool match = true;
            for (unsigned k = 0; k < 8u; ++k) {
                if (entry[k] != query[k]) {
                    match = false;
                    break;
                }
            }
            if (!match) continue;
            const uint32_t addr = cmd_db_le32(entry + 16u);
            if (!addr || (addr & 3u)) return -22;
            *addrOut = addr;
            return 0;
        }
    }
    return -2;
}

template <class WriteFn>
static inline int vrm_enable_rail(WriteFn writeFn, uint32_t addr, uint32_t mv, uint32_t mode) {
    if (!addr || (addr & 3u) || !mv || mode > 7u) return -22;
    int e = writeFn(addr + kVrmRegVoltage, mv);
    if (!e) e = writeFn(addr + kVrmRegMode, mode);
    if (!e) e = writeFn(addr + kVrmRegEnable, 1u);
    return e;
}

template <class WriteFn>
static inline int vrm_enable_all(const uint8_t *db, uint32_t size, WriteFn writeFn) {
    for (const auto &rail : kParentVrmRails) {
        uint32_t addr = 0u;
        int e = picasso_vrm_lookup(db, size, rail.name, &addr);
        if (e) return e;
        e = vrm_enable_rail(writeFn, addr, rail.mv, rail.mode);
        if (e) return e;
    }
    return 0;
}

static inline int sensor_reset_gpio(uint32_t cameraId, uint8_t *gpioOut) {
    if (!gpioOut || cameraId >= kCameraCount) return -22;
    *gpioOut = kSensorSpecs[cameraId].reset_gpio;
    return 0;
}

template <class Io>
static inline int sensor_power_on(Io &io, uint32_t cameraId) {
    uint8_t resetGpio = 0;
    int e = sensor_reset_gpio(cameraId, &resetGpio);
    if (e) return e;

    // Hold reset asserted (active low) before bringing up supply rails.
    e = tlmm_set_output(io, resetGpio, false);
    if (e) return e;
    io.delay_us(100u);

    e = tlmm_set_output(io, kGpioSharedVioEn, true);
    if (e) return e;
    io.delay_us(200u);

    if (cameraId == kCameraRearUltraWide) {
        if ((e = tlmm_set_output(io, kGpioUwVanaEn, true))) return e;
        if ((e = tlmm_set_output(io, kGpioUwVdigEn, true))) return e;
    } else if (cameraId == kCameraFront) {
        if ((e = tlmm_set_output(io, kGpioFrontLdoEn, true))) return e;
        if ((e = tlmm_set_output(io, kGpioUwVanaEn, true))) return e;    // custom1-supply
        if ((e = tlmm_set_output(io, kGpioMacroVanaEn, true))) return e; // custom2-supply
    } else if (cameraId == kCameraRearMain) {
        if ((e = tlmm_set_output(io, kGpioWideVanaEn, true))) return e;
        if ((e = tlmm_set_output(io, kGpioWideVdigEn, true))) return e;
        if ((e = tlmm_set_output(io, kGpioUwVanaEn, true))) return e;    // custom2-supply
        if ((e = tlmm_set_output(io, kGpioMacroVanaEn, true))) return e; // custom3-supply
    } else {
        return -22;
    }

    io.delay_us(1500u);
    e = tlmm_set_output(io, resetGpio, true);
    if (!e) io.delay_us(2000u);
    return e;
}

template <class Io>
static inline int sensor_power_off(Io &io, uint32_t cameraId) {
    uint8_t resetGpio = 0;
    int e = sensor_reset_gpio(cameraId, &resetGpio);
    if (e) return e;

    (void)tlmm_set_output(io, resetGpio, false);
    io.delay_us(200u);

    if (cameraId == kCameraRearUltraWide) {
        (void)tlmm_set_output(io, kGpioUwVdigEn, false);
        (void)tlmm_set_output(io, kGpioUwVanaEn, false);
    } else if (cameraId == kCameraFront) {
        (void)tlmm_set_output(io, kGpioMacroVanaEn, false);
        (void)tlmm_set_output(io, kGpioUwVanaEn, false);
        (void)tlmm_set_output(io, kGpioFrontLdoEn, false);
    } else if (cameraId == kCameraRearMain) {
        (void)tlmm_set_output(io, kGpioMacroVanaEn, false);
        (void)tlmm_set_output(io, kGpioUwVanaEn, false);
        (void)tlmm_set_output(io, kGpioWideVdigEn, false);
        (void)tlmm_set_output(io, kGpioWideVanaEn, false);
    }
    return tlmm_set_output(io, kGpioSharedVioEn, false);
}

}  // namespace picasso_camera
