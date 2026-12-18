// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <vector>
#include "PicassoFlashCore.h"

namespace {

struct WriteRecord {
    uint8_t reg;
    uint8_t val;
};

struct MockFlashBus {
    uint8_t regs[256] = {};
    std::vector<WriteRecord> writes;
    int fail_on_reg = -1;
    uint8_t fail_on_val = 0;
    bool fail_match_val = false;
    bool fail_once = false;

    void reset() {
        memset(regs, 0, sizeof(regs));
        regs[picasso_flash::kRegType] = picasso_flash::kTypeVal;
        regs[picasso_flash::kRegSubtype] = picasso_flash::kSubtype3ChPm8150;
        regs[picasso_flash::kRegIresolution] = 0xa0u;
        writes.clear();
        fail_on_reg = -1;
        fail_on_val = 0;
        fail_match_val = false;
        fail_once = false;
    }

    int read(uint8_t reg, uint8_t &value) {
        value = regs[reg];
        return 0;
    }

    int write(uint8_t reg, uint8_t value) {
        writes.push_back({reg, value});
        if (fail_on_reg == int(reg) && (!fail_match_val || fail_on_val == value)) {
            if (fail_once) {
                fail_on_reg = -1;
            }
            return -1;
        }
        regs[reg] = value;
        return 0;
    }
};

void test_find_apid() {
    uint32_t core[512] = {};
    uint32_t own[512] = {};
    auto read = [&](bool is_owner, uint32_t offset) -> uint32_t {
        if (!is_owner) {
            uint32_t idx = (offset - 0x900u) / 4u;
            return core[idx];
        }
        uint32_t idx = (offset - 0x700u) / 4u;
        return own[idx];
    };

    // Missing PPID -> -1
    assert(picasso_flash::find_apid(read, picasso_flash::kPpid) == -1);

    // Wrong owner (EE=2) ignored
    core[12] = (picasso_flash::kPpid << 8) | 1u;
    own[12] = 2u;
    assert(picasso_flash::find_apid(read, picasso_flash::kPpid) == -1);

    // Unique EE=0 match -> 37
    core[37] = (picasso_flash::kPpid << 8) | 1u;
    own[37] = 0u;
    assert(picasso_flash::find_apid(read, picasso_flash::kPpid) == 37);

    // Duplicate EE=0 -> -2
    core[99] = (picasso_flash::kPpid << 8) | 1u;
    own[99] = 0u;
    assert(picasso_flash::find_apid(read, picasso_flash::kPpid) == -2);
}

void test_probe() {
    MockFlashBus bus;
    bus.reset();
    bus.regs[picasso_flash::kRegChanEn] = 0x03u;
    bus.regs[picasso_flash::kRegModuleEn] = 0x80u;

    picasso_flash::State st;
    assert(st.probe(bus) == 0);
    assert(st.ready);
    assert(st.type_val == 0x18u);
    assert(st.subtype_val == 0x04u);
    assert(bus.regs[picasso_flash::kRegChanEn] == 0x00u);
    assert(bus.regs[picasso_flash::kRegModuleEn] == 0x00u);

    // Invalid type
    bus.reset();
    bus.regs[picasso_flash::kRegType] = 0x19u;
    picasso_flash::State bad_type;
    assert(bad_type.probe(bus) == picasso_flash::kErrConfig);
    assert(!bad_type.ready);

    // Invalid subtype
    bus.reset();
    bus.regs[picasso_flash::kRegSubtype] = 0x07u;
    picasso_flash::State bad_sub;
    assert(bad_sub.probe(bus) == picasso_flash::kErrConfig);
    assert(!bad_sub.ready);
}

void test_torch_and_sequence() {
    MockFlashBus bus;
    bus.reset();
    picasso_flash::State st;
    assert(st.probe(bus) == 0);

    bus.writes.clear();
    assert(st.set(bus, picasso_flash::kTorch, 100u, 0u) == 0);
    assert(st.mode == picasso_flash::kTorch);
    assert(st.current_ma == 100u);
    assert(st.duration_ms == 0u);

    // Verify registers: 100 mA -> 50 mA/ch -> 5 mA/step -> IRES low4=0x0f (0xa0->0xaf), ITARGET=9
    assert(bus.regs[picasso_flash::kRegIresolution] == 0xafu);
    assert(bus.regs[picasso_flash::kRegItarget0 + 0] == 9u);
    assert(bus.regs[picasso_flash::kRegItarget0 + 1] == 9u);
    assert(bus.regs[picasso_flash::kRegChanTimer0 + 0] == 0x00u);
    assert(bus.regs[picasso_flash::kRegChanTimer0 + 1] == 0x00u);
    assert(bus.regs[picasso_flash::kRegChanStrobe0 + 0] == 0x01u);
    assert(bus.regs[picasso_flash::kRegChanStrobe0 + 1] == 0x01u);
    assert(bus.regs[picasso_flash::kRegModuleEn] == 0x80u);
    assert(bus.regs[picasso_flash::kRegChanEn] == 0x03u);

    // Exact write ordering: CHAN_EN=0 first, CHAN_EN=3 last, MODULE_EN=0x80 immediately prior
    assert(!bus.writes.empty());
    assert(bus.writes.front().reg == picasso_flash::kRegChanEn && bus.writes.front().val == 0x00u);
    assert(bus.writes.back().reg == picasso_flash::kRegChanEn && bus.writes.back().val == 0x03u);
    assert(bus.writes[bus.writes.size() - 2].reg == picasso_flash::kRegModuleEn &&
           bus.writes[bus.writes.size() - 2].val == 0x80u);

    // Torch clamp: 500 mA -> 300 mA -> 150 mA/ch -> ITARGET=29, IRES=0x0f
    assert(st.set(bus, picasso_flash::kTorch, 500u, 100u) == 0);
    assert(st.current_ma == 300u);
    assert(st.duration_ms == 0u);
    assert(bus.regs[picasso_flash::kRegIresolution] == 0xafu);
    assert(bus.regs[picasso_flash::kRegItarget0 + 0] == 29u);
    assert(bus.regs[picasso_flash::kRegItarget0 + 1] == 29u);

    // 0 mA turns LED OFF
    assert(st.set(bus, picasso_flash::kTorch, 0u, 0u) == 0);
    assert(st.mode == picasso_flash::kOff);
    assert(st.current_ma == 0u);
    assert(bus.regs[picasso_flash::kRegChanEn] == 0x00u);
    assert(bus.regs[picasso_flash::kRegModuleEn] == 0x00u);
}

void test_strobe_and_clamps() {
    MockFlashBus bus;
    bus.reset();
    picasso_flash::State st;
    assert(st.probe(bus) == 0);

    // 1500 mA, duration=0 -> 600 ms (TIMER = 0x80 | 59 = 0xbb), 750 mA/ch -> 12.5 mA/step (IRES=0x00 -> 0xa0), ITARGET=59
    assert(st.set(bus, picasso_flash::kStrobe, 1500u, 0u) == 0);
    assert(st.mode == picasso_flash::kStrobe);
    assert(st.current_ma == 1500u);
    assert(st.duration_ms == 600u);
    assert(bus.regs[picasso_flash::kRegChanTimer0 + 0] == 0xbbu);
    assert(bus.regs[picasso_flash::kRegChanTimer0 + 1] == 0xbbu);
    assert(bus.regs[picasso_flash::kRegIresolution] == 0xa0u);
    assert(bus.regs[picasso_flash::kRegItarget0 + 0] == 59u);
    assert(bus.regs[picasso_flash::kRegItarget0 + 1] == 59u);

    // 2500 mA, 5000 ms clamped to 1500 mA, 1280 ms (TIMER=0xff)
    assert(st.set(bus, picasso_flash::kStrobe, 2500u, 5000u) == 0);
    assert(st.current_ma == 1500u);
    assert(st.duration_ms == 1280u);
    assert(bus.regs[picasso_flash::kRegChanTimer0 + 0] == 0xffu);

    // 10 ms -> TIMER=0x80; minimum non-zero clamping below 10ms -> 10ms (0x80)
    assert(st.set(bus, picasso_flash::kStrobe, 100u, 10u) == 0);
    assert(st.duration_ms == 10u);
    assert(bus.regs[picasso_flash::kRegChanTimer0 + 0] == 0x80u);
    assert(st.set(bus, picasso_flash::kStrobe, 100u, 3u) == 0);
    assert(st.duration_ms == 10u);
    assert(bus.regs[picasso_flash::kRegChanTimer0 + 0] == 0x80u);
}

void test_thermal_and_shutdown() {
    MockFlashBus bus;
    bus.reset();
    picasso_flash::State st;
    assert(st.probe(bus) == 0);

    // OTST2 caps torch to 200 mA and flash to 500 mA while setting overheated
    bus.regs[picasso_flash::kRegStatus2] = picasso_flash::kOtst2;
    assert(st.set(bus, picasso_flash::kTorch, 300u, 0u) == 0);
    assert(st.overheated);
    assert(st.current_ma == 200u);
    assert(bus.regs[picasso_flash::kRegItarget0 + 0] == 19u);

    assert(st.set(bus, picasso_flash::kStrobe, 1200u, 200u) == 0);
    assert(st.overheated);
    assert(st.current_ma == 500u);
    assert(bus.regs[picasso_flash::kRegIresolution] == 0xafu);
    assert(bus.regs[picasso_flash::kRegItarget0 + 0] == 49u);

    // OTST3 refuses flash and turns LED OFF
    bus.regs[picasso_flash::kRegStatus2] = picasso_flash::kOtst3;
    assert(st.set(bus, picasso_flash::kTorch, 100u, 0u) == picasso_flash::kErrThermal);
    assert(st.overheated);
    assert(st.mode == picasso_flash::kOff);
    assert(st.current_ma == 0u);
    assert(bus.regs[picasso_flash::kRegChanEn] == 0x00u);
    assert(bus.regs[picasso_flash::kRegModuleEn] == 0x00u);

    // Shutdown latch
    bus.regs[picasso_flash::kRegStatus2] = 0u;
    assert(st.set(bus, picasso_flash::kTorch, 100u, 0u) == 0);
    assert(st.shutdown(bus) == 0);
    assert(st.shutting_down);
    assert(st.mode == picasso_flash::kOff);
    assert(bus.regs[picasso_flash::kRegChanEn] == 0x00u);
    assert(bus.regs[picasso_flash::kRegModuleEn] == 0x00u);

    bus.writes.clear();
    assert(st.set(bus, picasso_flash::kTorch, 100u, 0u) == picasso_flash::kErrShutdown);
    assert(bus.writes.empty());
}

void test_bus_error_recovery() {
    MockFlashBus bus;
    bus.reset();
    picasso_flash::State st;
    assert(st.probe(bus) == 0);

    // Fail once specifically when writing CHAN_EN=0x03
    bus.fail_on_reg = picasso_flash::kRegChanEn;
    bus.fail_on_val = picasso_flash::kChanMask;
    bus.fail_match_val = true;
    bus.fail_once = true;

    assert(st.set(bus, picasso_flash::kTorch, 100u, 0u) == -1);
    assert(st.mode == picasso_flash::kOff);
    assert(st.current_ma == 0u);
    assert(bus.regs[picasso_flash::kRegChanEn] == 0x00u);
    assert(bus.regs[picasso_flash::kRegModuleEn] == 0x00u);
}

}  // namespace

int main() {
    test_find_apid();
    test_probe();
    test_torch_and_sequence();
    test_strobe_and_clamps();
    test_thermal_and_shutdown();
    test_bus_error_recovery();
    printf("PASS: PicassoFlashCore host tests (all 6 suites passed)\n");
    return 0;
}
