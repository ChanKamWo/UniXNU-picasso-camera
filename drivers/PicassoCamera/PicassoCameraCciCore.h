// SPDX-License-Identifier: BSD-2-Clause-Patent
// Pure header-only Qualcomm CCI v2 I2C master engine (37.5 MHz 400k/100k modes).
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace picasso_camera {

constexpr uint32_t kCciHwVersion = 0x000u;
constexpr uint32_t kCciResetCmd = 0x004u;
constexpr uint32_t kCciQueueStart = 0x008u;

constexpr uint32_t kCciResetAll = 0x0f73f3f7u;
constexpr uint32_t kCciResetDone = 1u << 24;

constexpr uint32_t kCciIrqGlobalClear = 0xc00u;
constexpr uint32_t kCciIrqMask = 0xc04u;
constexpr uint32_t kCciIrqClear = 0xc08u;
constexpr uint32_t kCciIrqStatus = 0xc0cu;
constexpr uint32_t kCciIrqMask1 = 0xc10u;
constexpr uint32_t kCciIrqClear1 = 0xc14u;

constexpr uint32_t kCciIrqMask0All = 0x7fff7ff7u;
constexpr uint32_t kCciIrqMask1All = 0x00110000u;

constexpr uint32_t cci_scl_ctl(uint32_t m) { return 0x100u + 0x100u * m; }
constexpr uint32_t cci_sda_ctl0(uint32_t m) { return 0x104u + 0x100u * m; }
constexpr uint32_t cci_sda_ctl1(uint32_t m) { return 0x108u + 0x100u * m; }
constexpr uint32_t cci_sda_ctl2(uint32_t m) { return 0x10cu + 0x100u * m; }
constexpr uint32_t cci_misc_ctl(uint32_t m) { return 0x110u + 0x100u * m; }
constexpr uint32_t cci_read_data(uint32_t m) { return 0x118u + 0x100u * m; }
constexpr uint32_t cci_read_level(uint32_t m) { return 0x11cu + 0x100u * m; }

constexpr uint32_t cci_q(uint32_t m, uint32_t q) { return 0x300u + 0x200u * m + 0x100u * q; }
constexpr uint32_t cci_exec_words(uint32_t m, uint32_t q) { return cci_q(m, q) + 0x00u; }
constexpr uint32_t cci_cur_words(uint32_t m, uint32_t q) { return cci_q(m, q) + 0x04u; }
constexpr uint32_t cci_load(uint32_t m, uint32_t q) { return cci_q(m, q) + 0x10u; }

constexpr uint32_t kCciCmdSetParam = 1u;
constexpr uint32_t kCciCmdLock = 6u;
constexpr uint32_t kCciCmdUnlock = 7u;
constexpr uint32_t kCciCmdReport = 8u;
constexpr uint32_t kCciCmdReportIrq = 1u << 8;
constexpr uint32_t kCciCmdWrite = 9u;
constexpr uint32_t kCciCmdRead = 10u;
constexpr uint32_t kCciCmdWriteDisableP = 11u;
constexpr uint32_t kCciRetries = 3u;
constexpr size_t kCciMaxWriteBytes = 11u;
constexpr size_t kCciMaxReadBytes = 12u;

constexpr uint32_t cci_st_done(uint32_t m) {
    return m ? ((1u << 12) | (1u << 16) | (1u << 20)) : ((1u << 0) | (1u << 4) | (1u << 8));
}
constexpr uint32_t cci_st_err(uint32_t m) { return m ? 0x60ee6000u : 0x18000ee6u; }
constexpr uint32_t cci_st_nack(uint32_t m) {
    return m ? ((1u << 29) | (1u << 30)) : ((1u << 27) | (1u << 28));
}
constexpr uint32_t kCciMaskAll =
    cci_st_done(0) | cci_st_done(1) | kCciResetDone | (1u << 25) | (1u << 26) | cci_st_err(0) | cci_st_err(1);

constexpr int kCciErrNack = -1;
constexpr int kCciErrBus = -2;
constexpr int kCciErrTimeout = -3;
constexpr int kCciErrLen = -4;
constexpr int kCciErrArg = -5;

template <class Io>
inline bool cci_reset(Io &io) {
    io.cci_write(kCciIrqMask, kCciMaskAll);
    io.cci_write(kCciResetCmd, kCciResetAll);
    io.cci_write(kCciResetCmd, 1u);
    bool done = false;
    for (unsigned i = 0; i < 100000u; ++i) {
        if (io.cci_read(kCciIrqStatus) & kCciResetDone) {
            done = true;
            break;
        }
        io.delay_us(1u);
    }
    io.cci_write(kCciIrqMask, kCciIrqMask0All);
    io.cci_write(kCciIrqClear, kCciIrqMask0All);
    io.cci_write(kCciIrqMask1, kCciIrqMask1All);
    io.cci_write(kCciIrqClear1, kCciIrqMask1All);
    io.cci_write(kCciIrqGlobalClear, 1u);
    return done;
}

template <class Io>
inline int cci_init_master(Io &io, uint32_t master, bool fast_400k) {
    if (master > 1u) return kCciErrArg;
    // Exact Linux i2c-qcom-cci.c [CCI_CLK_RATE_37_5MHZ] timings
    if (fast_400k) {
        io.cci_write(cci_scl_ctl(master), (38u << 16) | 56u);
        io.cci_write(cci_sda_ctl0(master), (40u << 16) | 40u);
        io.cci_write(cci_sda_ctl1(master), (22u << 16) | 35u);
        io.cci_write(cci_sda_ctl2(master), 62u);
    } else {
        io.cci_write(cci_scl_ctl(master), (201u << 16) | 174u);
        io.cci_write(cci_sda_ctl0(master), (204u << 16) | 231u);
        io.cci_write(cci_sda_ctl1(master), (22u << 16) | 162u);
        io.cci_write(cci_sda_ctl2(master), 227u);
    }
    // bit 8: SCL_STRETCH_EN, trdhld=6, tsp=3
    io.cci_write(cci_misc_ctl(master), (1u << 8) | (6u << 4) | 3u);
    return 0;
}

template <class Io>
inline int cci_run(Io &io, uint32_t master, uint32_t queue) {
    io.cci_write(cci_exec_words(master, queue), io.cci_read(cci_cur_words(master, queue)));
    io.cci_write(kCciQueueStart, 1u << (master * 2u + queue));
    uint32_t st = 0u;
    for (unsigned i = 0; i < 100000u; ++i) {
        st = io.cci_read(kCciIrqStatus);
        if (st & (cci_st_done(master) | cci_st_err(master))) break;
        io.delay_us(1u);
    }
    io.cci_write(kCciIrqClear, st);
    io.cci_write(kCciIrqGlobalClear, 1u);
    if (st & cci_st_err(master)) {
        (void)cci_reset(io);
        return (st & cci_st_nack(master)) ? kCciErrNack : kCciErrBus;
    }
    if (!(st & cci_st_done(master))) {
        (void)cci_reset(io);
        return kCciErrTimeout;
    }
    return 0;
}

constexpr uint32_t cci_set_param_cmd(uint8_t slave7) {
    return kCciCmdSetParam | (uint32_t(slave7 & 0x7fu) << 4) | (kCciRetries << 16);
}

template <class Io>
inline int cci_write_raw(Io &io, uint32_t master, uint8_t slave7, const uint8_t *bytes, size_t len) {
    if (master > 1u || !bytes || !len || len > kCciMaxWriteBytes) return kCciErrArg;
    uint8_t load[16] = {};
    load[0] = uint8_t(kCciCmdWrite | (uint32_t(len) << 4));
    for (size_t i = 0; i < len; ++i) load[1u + i] = bytes[i];
    io.cci_write(cci_load(master, 0u), cci_set_param_cmd(slave7));
    io.cci_write(cci_load(master, 0u), kCciCmdLock);
    for (size_t j = 0; j < 1u + len; j += 4u) {
        uint32_t word = uint32_t(load[j]) |
                        (uint32_t(load[j + 1u]) << 8) |
                        (uint32_t(load[j + 2u]) << 16) |
                        (uint32_t(load[j + 3u]) << 24);
        io.cci_write(cci_load(master, 0u), word);
    }
    io.cci_write(cci_load(master, 0u), kCciCmdUnlock);
    io.cci_write(cci_load(master, 0u), kCciCmdReport | kCciCmdReportIrq);
    return cci_run(io, master, 0u);
}

template <class Io>
inline int cci_write_reg16(Io &io, uint32_t master, uint8_t slave7, uint16_t reg16,
                           const uint8_t *data, size_t len) {
    if (!data || !len || len + 2u > kCciMaxWriteBytes) return kCciErrArg;
    uint8_t buf[kCciMaxWriteBytes] = {};
    buf[0] = uint8_t(reg16 >> 8);
    buf[1] = uint8_t(reg16 & 0xffu);
    for (size_t i = 0; i < len; ++i) buf[2u + i] = data[i];
    return cci_write_raw(io, master, slave7, buf, 2u + len);
}

template <class Io>
inline int cci_read_reg16(Io &io, uint32_t master, uint8_t slave7, uint16_t reg16,
                          uint8_t *out, size_t len) {
    if (master > 1u || !out || !len || len > kCciMaxReadBytes) return kCciErrArg;
    io.cci_write(cci_load(master, 1u), cci_set_param_cmd(slave7));
    io.cci_write(cci_load(master, 1u), kCciCmdLock);
    uint32_t addr_cmd = kCciCmdWriteDisableP | (2u << 4) |
                        (uint32_t(reg16 >> 8) << 8) |
                        (uint32_t(reg16 & 0xffu) << 16);
    io.cci_write(cci_load(master, 1u), addr_cmd);
    io.cci_write(cci_load(master, 1u), kCciCmdRead | (uint32_t(len) << 4));
    io.cci_write(cci_load(master, 1u), kCciCmdUnlock);
    int rc = cci_run(io, master, 1u);
    if (rc) return rc;
    uint32_t words = io.cci_read(cci_read_level(master));
    uint32_t want = uint32_t(len / 4u + 1u);
    if (words != want) {
        for (uint32_t i = 0; i < words; ++i) (void)io.cci_read(cci_read_data(master));
        return kCciErrLen;
    }
    size_t got = 0u;
    for (uint32_t i = 0; i < words; ++i) {
        uint32_t v = io.cci_read(cci_read_data(master));
        for (uint32_t b = i ? 0u : 1u; b < 4u && got < len; ++b) {
            out[got++] = uint8_t(v >> (8u * b));
        }
    }
    return 0;
}

}  // namespace picasso_camera
