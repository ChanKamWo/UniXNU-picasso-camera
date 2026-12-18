// SPDX-License-Identifier: BSD-2-Clause-Patent
// Picasso rear dual-LED flash/torch driver: PM8150L SID5 0xd300 (PPID 0x5d3).
#include <IOKit/IOLib.h>
#include <IOKit/IODeviceMemory.h>
#include <pexpert/pexpert.h>
#include <sys/errno.h>
#include "PicassoButtonsCore.h"
#include "PicassoFlashCore.h"
#include "PicassoFlash.h"
#include "PicassoSpmi.h"

namespace {

struct Window {
    IOMemoryMap *map = nullptr;
    volatile uint32_t *va = nullptr;
    bool open(uint64_t base, uint64_t size) {
        IODeviceMemory *memory = IODeviceMemory::withRange(base, size);
        map = memory ? memory->map(kIOMapAnywhere | kIOMapInhibitCache) : nullptr;
        OSSafeReleaseNULL(memory);
        va = map ? reinterpret_cast<volatile uint32_t *>(map->getVirtualAddress()) : nullptr;
        return va != nullptr;
    }
    ~Window() { OSSafeReleaseNULL(map); }
};

struct Backend {
    Window observer, writer;
    IOLock *lock = nullptr;
    picasso_flash::State state;
    int apid = -1;
    int lastError = 0;

    int read(uint8_t reg, uint8_t &value) {
        int error = picasso_spmi_read8(observer.va, reg, value);
        lastError = error;
        return error;
    }
    int write(uint8_t reg, uint8_t value) {
        int error = picasso_spmi_write8(writer.va, reg, value);
        lastError = error;
        return error;
    }
};

Backend *g_flash_backend = nullptr;

int map_errno(int err) {
    if (err == 0) return 0;
    if (err == picasso_flash::kErrConfig) return EINVAL;
    if (err == picasso_flash::kErrThermal || err == picasso_flash::kErrShutdown) return EBUSY;
    return EIO;
}

}  // namespace

extern "C" void picasso_flash_start(void) {
    if (__atomic_load_n(&g_flash_backend, __ATOMIC_ACQUIRE)) return;
    if (!picasso_spmi_init()) {
        IOLog("PICASSO_FLASH refused spmi-lock\n");
        return;
    }

    Window core, owners;
    if (!core.open(0x0c440000ULL, 0x2000ULL) || !owners.open(0x0c40a000ULL, 0x1000ULL)) {
        IOLog("PICASSO_FLASH refused MMIO mapping\n");
        return;
    }

    uint32_t version = core.va[0];
    if (!picasso_buttons::version_supported(version)) {
        IOLog("PICASSO_FLASH refused version=%08x\n", version);
        return;
    }

    auto read = [&](bool owner, uint32_t offset) {
        return (owner ? owners.va : core.va)[offset / 4u];
    };
    int apid = picasso_flash::find_apid(read, picasso_flash::kPpid);
    if (apid < 0) {
        IOLog("PICASSO_FLASH refused owner ppid=%03x apid=%d\n", picasso_flash::kPpid, apid);
        return;
    }

    Backend *next = new Backend;
    if (!next) return;
    next->lock = IOLockAlloc();
    next->apid = apid;
    bool mapped = next->lock != nullptr &&
        next->observer.open(0x0e600000ULL + uint64_t(apid) * 0x80ULL, 0x80ULL) &&
        next->writer.open(0x0c600000ULL + uint64_t(apid) * 0x10000ULL, 0x1000ULL);
    int error = mapped ? next->state.probe(*next) : picasso_flash::kErrConfig;
    IOLog("PICASSO_FLASH probe version=%08x apid=%d type=%02x subtype=%02x st=%02x,%02x,%02x error=%d\n",
        version, apid, next->state.type_val, next->state.subtype_val,
        next->state.status1, next->state.status2, next->state.status3, error);
    if (error) {
        if (next->lock) IOLockFree(next->lock);
        delete next;
        return;
    }

    __atomic_store_n(&g_flash_backend, next, __ATOMIC_RELEASE);

    unsigned diag = 0;
    PE_parse_boot_argn("picasso-flash-test", &diag, sizeof(diag));
    if (diag == 1u) {
        int rc_on = picasso_flash_set(picasso_flash::kTorch, 100u, 0u);
        IOSleep(150);
        int rc_off = picasso_flash_set(picasso_flash::kOff, 0u, 0u);
        IOLog("PICASSO_FLASH diag-pulse ma=100 ms=150 on=%d off=%d\n", rc_on, rc_off);
    }
}

extern "C" int picasso_flash_set(uint32_t mode, uint32_t total_ma, uint32_t duration_ms) {
    Backend *b = __atomic_load_n(&g_flash_backend, __ATOMIC_ACQUIRE);
    if (!b) return ENODEV;
    IOLockLock(b->lock);
    int err = b->state.set(*b, mode, total_ma, duration_ms);
    int rc = map_errno(err);
    IOLog("PICASSO_FLASH set mode=%u ma=%u ms=%u -> applied_ma=%u err=%d rc=%d\n",
        mode, total_ma, duration_ms, b->state.current_ma, err, rc);
    IOLockUnlock(b->lock);
    return rc;
}

extern "C" bool picasso_flash_status(uint32_t *mode, uint32_t *current_ma, uint32_t *overheated) {
    Backend *b = __atomic_load_n(&g_flash_backend, __ATOMIC_ACQUIRE);
    if (!b) return false;
    IOLockLock(b->lock);
    (void)b->state.check_thermal(*b);
    if (mode) *mode = b->state.mode;
    if (current_ma) *current_ma = b->state.current_ma;
    if (overheated) *overheated = b->state.overheated ? 1u : 0u;
    bool ok = b->state.ready && !b->state.failed && !b->state.shutting_down;
    IOLockUnlock(b->lock);
    return ok;
}

extern "C" void picasso_flash_shutdown(void) {
    Backend *b = __atomic_load_n(&g_flash_backend, __ATOMIC_ACQUIRE);
    if (!b) return;
    IOLockLock(b->lock);
    if (!b->state.shutting_down) {
        int err = b->state.shutdown(*b);
        IOLog("PICASSO_FLASH shutdown err=%d\n", err);
    }
    IOLockUnlock(b->lock);
}
