// SPDX-License-Identifier: BSD-2-Clause-Patent
// PM8150L SID5 0xd300 MVFLASH_3CH (PPID 0x5d3) flash/torch core logic.
// Header-only integer implementation shared cleanly between XNU and host tests.
#pragma once
#include <stdint.h>

namespace picasso_flash {

constexpr unsigned kPpid = 0x5d3;
constexpr uint8_t kChanMask = 0x03;

constexpr uint8_t kRegType = 0x04;
constexpr uint8_t kTypeVal = 0x18;
constexpr uint8_t kRegSubtype = 0x05;
constexpr uint8_t kSubtype3ChPm8150 = 0x04;

constexpr uint8_t kRegStatus1 = 0x08;
constexpr uint8_t kRegStatus2 = 0x09;
constexpr uint8_t kRegStatus3 = 0x0a;

constexpr uint8_t kRegChanTimer0 = 0x40;
constexpr uint8_t kRegItarget0 = 0x43;
constexpr uint8_t kRegModuleEn = 0x46;
constexpr uint8_t kRegIresolution = 0x47;
constexpr uint8_t kRegChanStrobe0 = 0x49;
constexpr uint8_t kRegChanEn = 0x4c;

constexpr uint8_t kOtst1 = 0x01;
constexpr uint8_t kOtst2 = 0x02;
constexpr uint8_t kOtst3 = 0x04;
constexpr uint8_t kOtstMask = 0x07;

constexpr uint32_t kMaxTorchMa = 300;
constexpr uint32_t kMaxFlashMa = 1500;
constexpr uint32_t kOtst2TorchCapMa = 200;
constexpr uint32_t kOtst2FlashCapMa = 500;
constexpr uint32_t kMinTimeoutMs = 10;
constexpr uint32_t kMaxTimeoutMs = 1280;
constexpr uint32_t kDefaultFlashMs = 600;
constexpr uint32_t kLowResMaxPerChUa = 640000;

enum Mode : uint32_t {
    kOff = 0,
    kTorch = 1,
    kStrobe = 2,
};

constexpr int kErrMismatch = -2;
constexpr int kErrConfig = -3;
constexpr int kErrThermal = -4;
constexpr int kErrShutdown = -5;

template <class T>
constexpr T clamp_u32(T v, T lo, T hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

template <class Bus>
inline int checked_write(Bus &bus, uint8_t reg, uint8_t value) {
    int error = bus.write(reg, value);
    uint8_t actual = 0;
    if (!error) error = bus.read(reg, actual);
    return error ? error : (actual == value ? 0 : kErrMismatch);
}

// SPMI PMIC Arbiter v5 EE=0 unique APID lookup by PPID (sid<<8 | pid).
template <class Read>
inline int find_apid(Read read, unsigned ppid = kPpid) {
    int found = -1;
    for (unsigned i = 0; i < 512; ++i) {
        uint32_t map = read(false, 0x900u + i * 4u);
        if (map && ((map >> 8) & 0xfffu) == ppid && (read(true, 0x700u + i * 4u) & 7u) == 0u) {
            if (found != -1) return -2;
            found = int(i);
        }
    }
    return found;
}

inline void compute_current_regs(uint32_t total_ma, uint8_t &itarget, uint8_t &ires_low4) {
    uint32_t per_ch_ua = total_ma * 500u;
    uint32_t step_ua = 0;
    if (per_ch_ua <= kLowResMaxPerChUa) {
        step_ua = 5000u;
        ires_low4 = 0x0fu;
    } else {
        step_ua = 12500u;
        ires_low4 = 0x00u;
    }
    uint32_t code = (per_ch_ua > step_ua) ? ((per_ch_ua - 1u) / step_ua) : 0u;
    itarget = uint8_t(code > 0x7fu ? 0x7fu : code);
}

inline uint8_t compute_timer_reg(bool is_flash, uint32_t duration_ms) {
    if (!is_flash) return 0x00u;
    uint32_t ms = (duration_ms == 0u) ? kDefaultFlashMs : clamp_u32(duration_ms, kMinTimeoutMs, kMaxTimeoutMs);
    return uint8_t(0x80u | (((ms + 9u) / 10u) - 1u));
}

struct State {
    bool ready = false;
    bool failed = false;
    bool shutting_down = false;
    bool overheated = false;
    uint32_t mode = kOff;
    uint32_t current_ma = 0;
    uint32_t duration_ms = 0;
    uint8_t type_val = 0;
    uint8_t subtype_val = 0;
    uint8_t status1 = 0;
    uint8_t status2 = 0;
    uint8_t status3 = 0;

    template <class Bus>
    int disable_hw(Bus &bus) {
        int e1 = checked_write(bus, kRegChanEn, 0x00u);
        int e2 = checked_write(bus, kRegModuleEn, 0x00u);
        mode = kOff;
        current_ma = 0;
        duration_ms = 0;
        return e1 ? e1 : e2;
    }

    template <class Bus>
    int probe(Bus &bus) {
        ready = false;
        failed = false;
        int error = bus.read(kRegType, type_val);
        if (!error) error = bus.read(kRegSubtype, subtype_val);
        if (error) return error;
        if (type_val != kTypeVal || subtype_val != kSubtype3ChPm8150) return kErrConfig;
        if (!error) error = bus.read(kRegStatus1, status1);
        if (!error) error = bus.read(kRegStatus2, status2);
        if (!error) error = bus.read(kRegStatus3, status3);
        if (!error) error = disable_hw(bus);
        if (error) return error;
        overheated = (status2 & kOtstMask) != 0u;
        ready = true;
        return 0;
    }

    template <class Bus>
    int check_thermal(Bus &bus) {
        int error = bus.read(kRegStatus2, status2);
        if (!error) overheated = (status2 & kOtstMask) != 0u;
        return error;
    }

    template <class Bus>
    int set(Bus &bus, uint32_t req_mode, uint32_t req_ma, uint32_t req_ms) {
        if (!ready || failed) return kErrConfig;
        if (shutting_down) return kErrShutdown;
        if (req_mode == kOff || req_ma == 0u) {
            int error = disable_hw(bus);
            if (error) failed = true;
            return error;
        }
        if (req_mode != kTorch && req_mode != kStrobe) return kErrConfig;

        int error = check_thermal(bus);
        if (error) {
            (void)disable_hw(bus);
            failed = true;
            return error;
        }
        if (status2 & kOtst3) {
            (void)disable_hw(bus);
            return kErrThermal;
        }

        uint32_t ma = req_ma;
        uint32_t ms = 0u;
        bool is_flash = (req_mode == kStrobe);
        if (is_flash) {
            ma = ma > kMaxFlashMa ? kMaxFlashMa : ma;
            if (status2 & kOtst2) ma = ma > kOtst2FlashCapMa ? kOtst2FlashCapMa : ma;
            ms = req_ms ? clamp_u32(req_ms, kMinTimeoutMs, kMaxTimeoutMs) : kDefaultFlashMs;
        } else {
            ma = ma > kMaxTorchMa ? kMaxTorchMa : ma;
            if (status2 & kOtst2) ma = ma > kOtst2TorchCapMa ? kOtst2TorchCapMa : ma;
            ms = 0u;
        }

        uint8_t itarget = 0u, ires_low4 = 0u;
        compute_current_regs(ma, itarget, ires_low4);
        uint8_t timer = compute_timer_reg(is_flash, ms);

        uint8_t orig_ires = 0u;
        error = checked_write(bus, kRegChanEn, 0x00u);
        if (!error) error = checked_write(bus, kRegChanTimer0 + 0u, timer);
        if (!error) error = checked_write(bus, kRegChanTimer0 + 1u, timer);
        if (!error) error = bus.read(kRegIresolution, orig_ires);
        if (!error) error = checked_write(bus, kRegIresolution, uint8_t((orig_ires & 0xf0u) | ires_low4));
        if (!error) error = checked_write(bus, kRegItarget0 + 0u, itarget);
        if (!error) error = checked_write(bus, kRegItarget0 + 1u, itarget);
        if (!error) error = checked_write(bus, kRegChanStrobe0 + 0u, 0x01u);
        if (!error) error = checked_write(bus, kRegChanStrobe0 + 1u, 0x01u);
        if (!error) error = checked_write(bus, kRegModuleEn, 0x80u);
        if (!error) error = checked_write(bus, kRegChanEn, kChanMask);
        if (error) {
            (void)disable_hw(bus);
            return error;
        }

        mode = req_mode;
        current_ma = ma;
        duration_ms = ms;
        return 0;
    }

    template <class Bus>
    int shutdown(Bus &bus) {
        shutting_down = true;
        if (!ready) {
            mode = kOff;
            current_ma = 0;
            duration_ms = 0;
            return 0;
        }
        return disable_hw(bus);
    }
};

}  // namespace picasso_flash
