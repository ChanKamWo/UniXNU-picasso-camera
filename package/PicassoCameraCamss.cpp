// SPDX-License-Identifier: BSD-2-Clause-Patent
// Qualcomm SM7250 (picasso) CAMSS RAW10 capture engine (OV8856, S5K3T2, IMX686).
#include <IOKit/IOLib.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <kern/clock.h>
#include <kern/sched_prim.h>
#include <kern/thread.h>
#include <pexpert/pexpert.h>
#include <sys/errno.h>
#include <string.h>

#include "PicassoCameraRegs.h"
#include "PicassoCameraTransport.h"
#include "PicassoCameraBackend.h"
#include "PicassoCameraSmmu.h"
#include "PicassoCameraTlmmCore.h"
#include "PicassoCameraClocksCore.h"
#include "PicassoCameraCciCore.h"
#include "PicassoCameraPower.h"
#include "PicassoCameraCsiphy.h"
#include "PicassoCameraVfe.h"
#include "PicassoCameraSensors.h"
#include "PicassoRpmh.h"

extern "C" {
void picasso_camss_start(void);
kern_return_t thread_terminate(thread_t);
int picasso_rpmh_vote_venus_bcms(void) __attribute__((weak_import));
}

namespace {

using namespace picasso_camera;

constexpr uint32_t kSmmuL3Pages = 48u;  // 48 * 2 MiB = 96 MiB IOVA coverage in [0xc0000000, 0xd0000000)

struct DevMap {
    IOMemoryMap *map;
    volatile uint8_t *va;
    uint64_t bytes;
};

struct DmaBuf {
    IOBufferMemoryDescriptor *desc;
    uint8_t *va;
    uint32_t bytes;
    uint32_t pages;
    uint32_t iova;
};

bool mapDevice(uint64_t base, uint64_t bytes, DevMap *out) {
    *out = {};
    IODeviceMemory *m = IODeviceMemory::withRange(base, bytes);
    if (!m) return false;
    IOMemoryMap *mm = m->map(kIOMapAnywhere | kIOMapInhibitCache);
    m->release();
    if (!mm || !mm->getVirtualAddress()) {
        if (mm) mm->release();
        return false;
    }
    out->map = mm;
    out->va = reinterpret_cast<volatile uint8_t *>(mm->getVirtualAddress());
    out->bytes = bytes;
    return true;
}

inline uint32_t rd32(const DevMap &m, uint32_t off) {
    return *reinterpret_cast<const volatile uint32_t *>(m.va + off);
}

inline void wr32(const DevMap &m, uint32_t off, uint32_t val) {
    *reinterpret_cast<volatile uint32_t *>(m.va + off) = val;
}

inline void wr64(const DevMap &m, uint32_t off, uint64_t val) {
    *reinterpret_cast<volatile uint64_t *>(m.va + off) = val;
}

inline void dsbSy() {
#if defined(__aarch64__)
    __asm__ volatile("dsb sy" ::: "memory");
#endif
}

void cacheCleanInv(const void *ptr, size_t bytes) {
    if (!ptr || !bytes) return;
    dsbSy();
#if defined(__aarch64__)
    const uintptr_t start = reinterpret_cast<uintptr_t>(ptr) & ~uintptr_t(63u);
    const uintptr_t end = reinterpret_cast<uintptr_t>(ptr) + bytes;
    for (uintptr_t a = start; a < end; a += 64u) {
        __asm__ volatile("dc civac, %0" :: "r"(a) : "memory");
    }
    dsbSy();
#endif
}

bool dmaAlloc(uint32_t bytes, bool contiguous, DmaBuf *out) {
    *out = {};
    const uint32_t aligned = (bytes + 4095u) & ~4095u;
    if (!aligned) return false;
    IOOptionBits opts = static_cast<IOOptionBits>(kIODirectionInOut) | static_cast<IOOptionBits>(kIOMemoryMapperNone);
    if (contiguous) opts |= static_cast<IOOptionBits>(kIOMemoryPhysicallyContiguous);
    IOBufferMemoryDescriptor *desc =
        IOBufferMemoryDescriptor::inTaskWithPhysicalMask(kernel_task, opts, aligned, 0x0000000ffffff000ULL);
    if (!desc) return false;
    if (desc->prepare() != kIOReturnSuccess) {
        desc->release();
        return false;
    }
    uint8_t *va = static_cast<uint8_t *>(desc->getBytesNoCopy());
    if (!va) {
        desc->complete();
        desc->release();
        return false;
    }
    bzero(va, aligned);
    cacheCleanInv(va, aligned);
    out->desc = desc;
    out->va = va;
    out->bytes = aligned;
    out->pages = aligned / 4096u;
    return true;
}

void dmaFreeRaw(DmaBuf *b) {
    if (b->desc) {
        b->desc->complete();
        b->desc->release();
    }
    *b = {};
}

struct CamssState {
    IOLock *lock = nullptr;
    uint32_t started = 0;
    bool hwMapped = false;
    bool smmuReady = false;
    bool streaming = false;
    bool workerRunning = false;
    bool workerExited = true;
    int frameWaitEvent = 0;
    int stopWaitEvent = 0;

    DevMap gcc {};
    DevMap camcc {};
    DevMap tlmmEast {};
    DevMap tlmmWest {};
    DevMap cpas {};
    DevMap cci[2] {};
    DevMap csiphy[3] {};
    DevMap csid[3] {};
    DevMap vfe[3] {};
    DevMap smmu {};
    DevMap cmdDb {};

    CamSmmuPlan smmuPlan {};
    DmaBuf l1Tbl {};
    DmaBuf l2Tbl {};
    DmaBuf l3Tbl {};
    DmaBuf ringBuf {};

    uint32_t activeCamId = 0;
    uint32_t activeSensorId = 0;
    uint32_t slotBytes = 0;
    uint32_t slotCount = 0;
    uint32_t frameBytes = 0;
    uint32_t exposureLines = 1800u;
    uint32_t gainQ8 = 256u;

    VfeRingState<kPicassoCameraMaxRingSlots> vfeRing {};
    bool slotUserHeld[kPicassoCameraMaxRingSlots] {};
    bool hasPendingFrame = false;
    uint32_t latestSlot = 0;
    uint32_t latestSeq = 0;
    uint64_t latestTsNs = 0;

    uint32_t framesCaptured = 0;
    uint32_t framesDropped = 0;
    uint32_t irqCount = 0;
    uint32_t errorCount = 0;
    int32_t lastError = 0;
    uint32_t diagCsi2Irq = 0;
    uint32_t diagRdiIrq = 0;
    uint32_t diagVfeSt0 = 0;
    uint32_t diagBus1 = 0;
};

CamssState gC;

struct HwIo {
    uint32_t activeCciBus = 0;

    uint32_t gcc_read(uint32_t off) const { return rd32(gC.gcc, off); }
    void gcc_write(uint32_t off, uint32_t v) { wr32(gC.gcc, off, v); dsbSy(); }

    uint32_t camcc_read(uint32_t off) const { return rd32(gC.camcc, off); }
    void camcc_write(uint32_t off, uint32_t v) { wr32(gC.camcc, off, v); dsbSy(); }

    uint32_t tlmm_read(TlmmTile tile, uint32_t off) const {
        return rd32(tile == kTileWest ? gC.tlmmWest : gC.tlmmEast, off);
    }
    void tlmm_write(TlmmTile tile, uint32_t off, uint32_t v) {
        wr32(tile == kTileWest ? gC.tlmmWest : gC.tlmmEast, off, v);
        dsbSy();
    }

    uint32_t cci_read(uint32_t off) const { return rd32(gC.cci[activeCciBus], off); }
    void cci_write(uint32_t off, uint32_t v) { wr32(gC.cci[activeCciBus], off, v); dsbSy(); }

    uint32_t csiphy_read(uint32_t idx, uint32_t off) const { return rd32(gC.csiphy[idx], off); }
    void csiphy_write(uint32_t idx, uint32_t off, uint32_t v) { wr32(gC.csiphy[idx], off, v); dsbSy(); }

    uint32_t csid_read(uint32_t idx, uint32_t off) const { return rd32(gC.csid[idx], off); }
    void csid_write(uint32_t idx, uint32_t off, uint32_t v) { wr32(gC.csid[idx], off, v); dsbSy(); }

    uint32_t vfe_read(uint32_t idx, uint32_t off) const { return rd32(gC.vfe[idx], off); }
    void vfe_write(uint32_t idx, uint32_t off, uint32_t v) { wr32(gC.vfe[idx], off, v); dsbSy(); }

    void delay_us(unsigned us) const { IODelay(us); }
};

uint32_t transportToCameraId(uint32_t sensorId) {
    if (sensorId == kPicassoSensorRearUltraWide) return kCameraRearUltraWide;
    if (sensorId == kPicassoSensorFront) return kCameraFront;
    return kCameraRearMain;
}

uint32_t transportBayerForCam(uint32_t camId) {
    if (camId == kCameraRearUltraWide) return kPicassoBayerBggr;
    if (camId == kCameraFront) return kPicassoBayerGrbg;
    return kPicassoBayerRggb;
}

bool ensureMmioLocked() {
    if (gC.hwMapped) return true;
    bool ok = mapDevice(kGccBase, kGccBytes, &gC.gcc) &&
              mapDevice(kCamCcBase, kCamCcBytes, &gC.camcc) &&
              mapDevice(kTlmmWestBase, kTlmmTileBytes, &gC.tlmmWest) &&
              mapDevice(kTlmmEastBase, kTlmmTileBytes, &gC.tlmmEast) &&
              mapDevice(kCpasBase, kCpasBytes, &gC.cpas) &&
              mapDevice(kCci0Base, kCciBytes, &gC.cci[0]) &&
              mapDevice(kCci1Base, kCciBytes, &gC.cci[1]) &&
              mapDevice(kCsiphy0Base, kCsiphyBytes, &gC.csiphy[0]) &&
              mapDevice(kCsiphy1Base, kCsiphyBytes, &gC.csiphy[1]) &&
              mapDevice(kCsiphy2Base, kCsiphyBytes, &gC.csiphy[2]) &&
              mapDevice(kCsid0Base, kCsidBytes, &gC.csid[0]) &&
              mapDevice(kCsid1Base, kCsidBytes, &gC.csid[1]) &&
              mapDevice(kCsidLite0Base, kCsidBytes, &gC.csid[2]) &&
              mapDevice(kVfe0Base, kVfe0Bytes, &gC.vfe[0]) &&
              mapDevice(kVfe1Base, kVfe1Bytes, &gC.vfe[1]) &&
              mapDevice(kVfeLite0Base, kVfeLite0Bytes, &gC.vfe[2]) &&
              mapDevice(kCamSmmuBase, kCamSmmuBytes, &gC.smmu) &&
              mapDevice(kCmdDbPhysBase, kCmdDbSpan, &gC.cmdDb);
    if (ok) gC.hwMapped = true;
    return ok;
}

bool ensureSmmuLocked() {
    if (gC.smmuReady) return true;
    if (!ensureMmioLocked()) return false;

    if (!dmaAlloc(4096u, true, &gC.l1Tbl) ||
        !dmaAlloc(4096u, true, &gC.l2Tbl) ||
        !dmaAlloc(kSmmuL3Pages * 4096u, false, &gC.l3Tbl)) {
        return false;
    }

    IOByteCount segLen = 0;
    const addr64_t l1Pa = gC.l1Tbl.desc->getPhysicalSegment(0u, &segLen, kIOMemoryMapperNone);
    const addr64_t l2Pa = gC.l2Tbl.desc->getPhysicalSegment(0u, &segLen, kIOMemoryMapperNone);
    uint64_t l3Pas[kSmmuL3Pages] = {};
    for (uint32_t i = 0; i < kSmmuL3Pages; ++i) {
        l3Pas[i] = gC.l3Tbl.desc->getPhysicalSegment(IOByteCount(i) * 4096u, &segLen, kIOMemoryMapperNone);
        if (!l3Pas[i] || (l3Pas[i] & 4095ull) || segLen < 4096u) return false;
    }

    int e = picasso_cam_smmu_init_tables(
        reinterpret_cast<uint64_t *>(gC.l1Tbl.va), l1Pa,
        reinterpret_cast<uint64_t *>(gC.l2Tbl.va), l2Pa,
        reinterpret_cast<uint64_t *>(gC.l3Tbl.va), l3Pas, kSmmuL3Pages);
    if (e) return false;

    cacheCleanInv(gC.l1Tbl.va, gC.l1Tbl.bytes);
    cacheCleanInv(gC.l2Tbl.va, gC.l2Tbl.bytes);
    cacheCleanInv(gC.l3Tbl.va, gC.l3Tbl.bytes);

    auto smmuRd = [](unsigned off) -> uint32_t { return rd32(gC.smmu, off); };
    auto smmuWr = [](unsigned off, uint32_t v) { wr32(gC.smmu, off, v); dsbSy(); };
    auto smmuWr64 = [](unsigned off, uint64_t v) { wr64(gC.smmu, off, v); dsbSy(); };

    gC.smmuPlan = picasso_cam_smmu_plan(smmuRd);
    if (!gC.smmuPlan.error) {
        gC.smmuPlan.error = picasso_cam_smmu_program(gC.smmuPlan, l1Pa, smmuRd, smmuWr, smmuWr64);
    }
    IOLog("PICASSO_CAMSS smmu phase=%s bank=%u slot=%u asid=%x err=%d\n",
          gC.smmuPlan.phase ? gC.smmuPlan.phase : "?",
          gC.smmuPlan.bank, gC.smmuPlan.slot, gC.smmuPlan.asid, gC.smmuPlan.error);
    if (gC.smmuPlan.error) return false;
    gC.smmuReady = true;
    return true;
}

bool mapRingInSmmuLocked(uint32_t slotBytes, uint32_t slotCount) {
    const uint32_t totalBytes = slotBytes * slotCount;
    const uint32_t maxBytes = kSmmuL3Pages * 512u * 4096u;
    if (!totalBytes || totalBytes > maxBytes) return false;
    if (!dmaAlloc(totalBytes, false, &gC.ringBuf)) return false;

    auto *l3 = reinterpret_cast<uint64_t *>(gC.l3Tbl.va);
    const uint32_t totalPages = gC.ringBuf.pages;
    IOByteCount offset = 0;
    uint32_t mapped = 0;
    while (offset < gC.ringBuf.bytes && mapped < totalPages) {
        IOByteCount segLen = 0;
        const addr64_t pa = gC.ringBuf.desc->getPhysicalSegment(offset, &segLen, kIOMemoryMapperNone);
        if (!pa || (pa & 4095ull) || pa >= (1ull << 36) || segLen < 4096u) {
            for (uint32_t k = 0; k < mapped; ++k) l3[k] = 0ULL;
            cacheCleanInv(l3, size_t(totalPages) * sizeof(uint64_t));
            dmaFreeRaw(&gC.ringBuf);
            return false;
        }
        uint32_t segPages = uint32_t(segLen / 4096u);
        for (uint32_t k = 0; k < segPages && mapped < totalPages; ++k, ++mapped) {
            l3[mapped] = picasso_cam_smmu_leaf_pte(pa + uint64_t(k) * 4096ULL);
        }
        offset += IOByteCount(segPages) * 4096u;
    }
    cacheCleanInv(l3, size_t(totalPages) * sizeof(uint64_t));
    gC.ringBuf.iova = kCamIovaBase;
    (void)picasso_cam_smmu_tlbi(
        gC.smmuPlan,
        [](unsigned o) -> uint32_t { return rd32(gC.smmu, o); },
        [](unsigned o, uint32_t v) { wr32(gC.smmu, o, v); dsbSy(); });
    return true;
}

void unmapRingInSmmuLocked() {
    if (gC.ringBuf.iova && gC.ringBuf.pages && gC.l3Tbl.va) {
        auto *l3 = reinterpret_cast<uint64_t *>(gC.l3Tbl.va);
        for (uint32_t i = 0; i < gC.ringBuf.pages; ++i) l3[i] = 0ULL;
        cacheCleanInv(l3, size_t(gC.ringBuf.pages) * sizeof(uint64_t));
        if (gC.smmuReady) {
            (void)picasso_cam_smmu_tlbi(
                gC.smmuPlan,
                [](unsigned o) -> uint32_t { return rd32(gC.smmu, o); },
                [](unsigned o, uint32_t v) { wr32(gC.smmu, o, v); dsbSy(); });
        }
    }
    dmaFreeRaw(&gC.ringBuf);
}

void dumpCmdDbVrmNames(const uint8_t *db, uint32_t size) {
    if (!db || size < 144u || cmd_db_le32(db + 4u) != kCmdDbMagic) return;
    char line[128];
    unsigned lineLen = 0;
    unsigned inLine = 0;
    for (unsigned r = 0; r < 8u; ++r) {
        const uint8_t *slave = db + 8u + r * 16u;
        const uint16_t slv = cmd_db_le16(slave);
        if (slv != kCmdDbSlvVrm) continue;
        const uint32_t headers = 144u + cmd_db_le16(slave + 2u);
        const uint32_t count = cmd_db_le16(slave + 6u);
        if (headers > size || count > (size - headers) / 24u) return;
        for (uint32_t j = 0; j < count; ++j) {
            const uint8_t *entry = db + headers + j * 24u;
            char name[9];
            unsigned k = 0;
            for (; k < 8u && entry[k]; ++k) name[k] = char(entry[k]);
            name[k] = '\0';
            if (!k) continue;
            if (inLine > 0u && lineLen + 1u + k >= sizeof(line) - 1u) {
                line[lineLen] = '\0';
                IOLog("PICASSO_CAMSS cmddb-vrm: %s\n", line);
                lineLen = 0;
                inLine = 0;
            }
            if (inLine > 0u) line[lineLen++] = ' ';
            memcpy(line + lineLen, name, k);
            lineLen += k;
            ++inLine;
            if (inLine == 8u) {
                line[lineLen] = '\0';
                IOLog("PICASSO_CAMSS cmddb-vrm: %s\n", line);
                lineLen = 0;
                inLine = 0;
            }
        }
    }
    if (inLine > 0u) {
        line[lineLen] = '\0';
        IOLog("PICASSO_CAMSS cmddb-vrm: %s\n", line);
    }
}

int enableParentVrmRailsLocked() {
    const uint32_t fullLen = uint32_t(gC.cmdDb.bytes);
    uint8_t *buf = static_cast<uint8_t *>(IOMalloc(fullLen));
    if (!buf) return ENOMEM;
    for (uint32_t i = 0; i < fullLen; i += 4u) {
        const uint32_t w = rd32(gC.cmdDb, i);
        buf[i + 0u] = uint8_t(w & 0xffu);
        buf[i + 1u] = uint8_t((w >> 8) & 0xffu);
        buf[i + 2u] = uint8_t((w >> 16) & 0xffu);
        buf[i + 3u] = uint8_t((w >> 24) & 0xffu);
    }
    auto vrmWrite = [](uint32_t addr, uint32_t val) -> int {
        return picasso_rpmh_active_write(addr, val);
    };
    int rc = 0;
    bool dumpedVrm = false;
    for (const auto &rail : kParentVrmRails) {
        uint32_t addr = 0u;
        int e = picasso_vrm_lookup(buf, fullLen, rail.name, &addr);
        if (e == -2) {
            IOLog("PICASSO_CAMSS vrm rail=%s missing-in-cmddb (skip)\n", rail.name);
            if (!dumpedVrm) {
                dumpedVrm = true;
                dumpCmdDbVrmNames(buf, fullLen);
            }
            continue;
        }
        if (e != 0) {
            IOLog("PICASSO_CAMSS vrm rail=%s lookup-err=%d\n", rail.name, e);
            rc = EIO;
            break;
        }
        e = vrm_enable_rail(vrmWrite, addr, rail.mv, rail.mode);
        IOLog("PICASSO_CAMSS vrm rail=%s addr=%x mv=%u err=%d\n", rail.name, addr, rail.mv, e);
        if (e != 0) {
            rc = EIO;
            break;
        }
    }
    IOFree(buf, fullLen);
    if (!rc && picasso_rpmh_vote_venus_bcms) {
        int bcmErr = picasso_rpmh_vote_venus_bcms();
        IOLog("PICASSO_CAMSS bcm-vote err=%d\n", bcmErr);
    }
    return rc;
}

bool enableGccCameraBranch(HwIo &io, uint32_t off, const char *name,
                           bool clearHwcg, bool allowHwcg, bool allowDeferred) {
    const uint32_t before = io.gcc_read(off);
    const uint32_t target = (clearHwcg && (before & 2u)) ? ((before & ~2u) | 1u) : (before | 1u);
    io.gcc_write(off, target);
    const uint32_t after = io.gcc_read(off);
    if (allowHwcg && (after & 2u) != 0u) {
        IOLog("PICASSO_CAMSS gcc-hwcg %s off=%x before=%x after=%x\n", name, off, before, after);
        return true;
    }
    bool ok = false;
    for (unsigned i = 0; i < 5000u; ++i) {
        if ((io.gcc_read(off) & kCbcrClkOffBit) == 0u) {
            ok = true;
            break;
        }
        io.delay_us(1u);
    }
    const uint32_t finalVal = io.gcc_read(off);
    IOLog("PICASSO_CAMSS gcc-cbcr %s off=%x before=%x after=%x ok=%u\n",
          name, off, before, finalVal, ok ? 1u : 0u);
    return ok || allowDeferred;
}

const char *powerUpCamccCoreLogged(HwIo &io) {
    if (!enableGccCameraBranch(io, kGccCameraAhbClk, "cam_ahb", true, true, false)) return "gcc_cam_ahb";
    if (!enableGccCameraBranch(io, kGccCameraXoClk, "cam_xo", false, true, false)) return "gcc_cam_xo";
    (void)enableGccCameraBranch(io, kGccQmipCameraNrtAhbClk, "qmip_nrt", false, true, true);
    (void)enableGccCameraBranch(io, kGccQmipCameraRtAhbClk, "qmip_rt", false, true, true);
    const bool hfOk = enableGccCameraBranch(io, kGccCameraHfAxiClk, "hf_axi", false, true, true);
    const bool sfOk = enableGccCameraBranch(io, kGccCameraSfAxiClk, "sf_axi", false, true, true);
    (void)hfOk;
    (void)sfOk;
    if (!camcc_enable_lucid_pll(io, kCamCcPll0, kCamCcPll0Cfg)) {
        IOLog("PICASSO_CAMSS pll-fail name=pll0 mode=%x op=%x\n",
              io.camcc_read(kCamCcPll0), io.camcc_read(kCamCcPll0 + 0x38u));
        return "pll0";
    }
    if (!camcc_enable_zonda_pll2_v2(io)) {
        IOLog("PICASSO_CAMSS pll-fail name=pll2 mode=%x op=%x\n",
              io.camcc_read(kCamCcPll2), io.camcc_read(kCamCcPll2 + 0x28u));
        return "pll2";
    }
    if (!camcc_enable_lucid_pll(io, kCamCcPll3, kCamCcPll3Cfg)) {
        IOLog("PICASSO_CAMSS pll-fail name=pll3 mode=%x op=%x\n",
              io.camcc_read(kCamCcPll3), io.camcc_read(kCamCcPll3 + 0x38u));
        return "pll3";
    }
    if (!camcc_enable_lucid_pll(io, kCamCcPll4, kCamCcPll3Cfg)) {
        IOLog("PICASSO_CAMSS pll-fail name=pll4 mode=%x op=%x\n",
              io.camcc_read(kCamCcPll4), io.camcc_read(kCamCcPll4 + 0x38u));
        return "pll4";
    }
    if (!camcc_set_rcg(io, kRcgSlowAhb, 3u, 9u)) return "rcg_slow_ahb";
    if (!camcc_set_rcg(io, kRcgFastAhb, 2u, 7u)) return "rcg_fast_ahb";
    if (!camcc_set_rcg(io, kRcgCamnocAxi, 5u, 3u)) return "rcg_camnoc_axi";
    const uint32_t gv = io.camcc_read(kGdscTitanTop);
    if (gv & 2u) {
        io.camcc_write(kGdscTitanTop, gv & ~2u);
    }
    if (!camcc_enable_gdsc(io, kGdscTitanTop)) {
        IOLog("PICASSO_CAMSS gdsc-fail name=titan_top val=%x\n", io.camcc_read(kGdscTitanTop));
        return "gdsc_titan_top";
    }
    if (!camcc_enable_cbcr(io, kCbcrCoreAhb)) return "cbcr_core_ahb";
    if (!camcc_enable_cbcr(io, kCbcrCpasAhb)) return "cbcr_cpas_ahb";
    if (!camcc_enable_cbcr(io, kCbcrCamnocAxi)) return "cbcr_camnoc_axi";
    const uint32_t hfPost = io.gcc_read(kGccCameraHfAxiClk);
    const uint32_t sfPost = io.gcc_read(kGccCameraSfAxiClk);
    if ((hfPost & kCbcrClkOffBit) || (sfPost & kCbcrClkOffBit)) {
        IOLog("PICASSO_CAMSS gcc-axi-post hf=%x sf=%x\n", hfPost, sfPost);
    }
    return nullptr;
}

const char *enableCsiphyClocksLogged(HwIo &io, uint8_t idx) {
    static constexpr uint32_t kTimerRcgs[3] = {kRcgCsi0PhyTimer, kRcgCsi1PhyTimer, kRcgCsi2PhyTimer};
    static constexpr uint32_t kTimerCbcrs[3] = {kCbcrCsi0PhyTimer, kCbcrCsi1PhyTimer, kCbcrCsi2PhyTimer};
    static constexpr uint32_t kPhyCbcrs[3] = {kCbcrCsiphy0, kCbcrCsiphy1, kCbcrCsiphy2};
    if (idx > 2u) {
        IOLog("PICASSO_CAMSS csiphy-clk-fail idx=%u sub=bad_idx\n", idx);
        return "csiphy_bad_idx";
    }
    const char *sub = nullptr;
    if (!camcc_set_rcg(io, kRcgCphyRx, 5u, 4u)) sub = "rcg_cphy_rx";
    else if (!camcc_set_rcg(io, kTimerRcgs[idx], 2u, 3u)) sub = "rcg_csi_timer";
    else if (!camcc_enable_cbcr(io, kTimerCbcrs[idx])) sub = "cbcr_csi_timer";
    else if (!camcc_enable_cbcr(io, kPhyCbcrs[idx])) sub = "cbcr_csiphy";
    if (sub) {
        IOLog("PICASSO_CAMSS csiphy-clk-fail idx=%u sub=%s\n", idx, sub);
    }
    return sub;
}

const char *enableVfePipeLogged(HwIo &io, uint8_t vfe_idx) {
    const char *sub = nullptr;
    uint32_t regOff = 0u;
    if (vfe_idx == 0u) {
        const uint32_t gv = io.camcc_read(kGdscIfe0);
        if (gv & 2u) io.camcc_write(kGdscIfe0, gv & ~2u);
        if (!camcc_enable_gdsc(io, kGdscIfe0)) { sub = "gdsc_ife0"; regOff = kGdscIfe0; }
        else if (!camcc_set_rcg(io, kRcgIfe0, 6u, 1u)) { sub = "rcg_ife0"; regOff = kRcgIfe0; }
        else if (!camcc_set_rcg(io, kRcgIfe0Csid, 5u, 4u)) { sub = "rcg_ife0_csid"; regOff = kRcgIfe0Csid; }
        else if (!camcc_enable_cbcr(io, kCbcrIfe0Axi)) { sub = "cbcr_ife0_axi"; regOff = kCbcrIfe0Axi; }
        else if (!camcc_enable_cbcr(io, kCbcrIfe0CphyRx)) { sub = "cbcr_ife0_cphy_rx"; regOff = kCbcrIfe0CphyRx; }
        else if (!camcc_enable_cbcr(io, kCbcrIfe0Csid)) { sub = "cbcr_ife0_csid"; regOff = kCbcrIfe0Csid; }
        else if (!camcc_enable_cbcr(io, kCbcrIfe0)) { sub = "cbcr_ife0"; regOff = kCbcrIfe0; }
    } else if (vfe_idx == 1u) {
        const uint32_t gv = io.camcc_read(kGdscIfe1);
        if (gv & 2u) io.camcc_write(kGdscIfe1, gv & ~2u);
        if (!camcc_enable_gdsc(io, kGdscIfe1)) { sub = "gdsc_ife1"; regOff = kGdscIfe1; }
        else if (!camcc_set_rcg(io, kRcgIfe1, 6u, 1u)) { sub = "rcg_ife1"; regOff = kRcgIfe1; }
        else if (!camcc_set_rcg(io, kRcgIfe1Csid, 5u, 3u)) { sub = "rcg_ife1_csid"; regOff = kRcgIfe1Csid; }
        else if (!camcc_enable_cbcr(io, kCbcrIfe1Axi)) { sub = "cbcr_ife1_axi"; regOff = kCbcrIfe1Axi; }
        else if (!camcc_enable_cbcr(io, kCbcrIfe1CphyRx)) { sub = "cbcr_ife1_cphy_rx"; regOff = kCbcrIfe1CphyRx; }
        else if (!camcc_enable_cbcr(io, kCbcrIfe1Csid)) { sub = "cbcr_ife1_csid"; regOff = kCbcrIfe1Csid; }
        else if (!camcc_enable_cbcr(io, kCbcrIfe1)) { sub = "cbcr_ife1"; regOff = kCbcrIfe1; }
    } else if (vfe_idx == 2u) {
        if (!camcc_set_rcg(io, kRcgIfeLite, 3u, 1u)) { sub = "rcg_ife_lite"; regOff = kRcgIfeLite; }
        else if (!camcc_set_rcg(io, kRcgIfeLiteCsid, 5u, 4u)) { sub = "rcg_ife_lite_csid"; regOff = kRcgIfeLiteCsid; }
        else if (!camcc_enable_cbcr(io, kCbcrIfeLiteCphyRx)) { sub = "cbcr_ife_lite_cphy_rx"; regOff = kCbcrIfeLiteCphyRx; }
        else if (!camcc_enable_cbcr(io, kCbcrIfeLiteCsid)) { sub = "cbcr_ife_lite_csid"; regOff = kCbcrIfeLiteCsid; }
        else if (!camcc_enable_cbcr(io, kCbcrIfeLite)) { sub = "cbcr_ife_lite"; regOff = kCbcrIfeLite; }
    } else {
        sub = "vfe_bad_idx";
    }
    if (sub) {
        const uint32_t regVal = regOff ? io.camcc_read(regOff) : 0u;
        IOLog("PICASSO_CAMSS vfe-clk-fail vfe=%u sub=%s val=%x\n", vfe_idx, sub, regVal);
    }
    return sub;
}

void configureSensorTlmmMux(HwIo &io, const SensorHardwareSpec &spec) {
    static constexpr uint8_t kMclkPins[3] = {kGpioMclk0, kGpioMclk1, kGpioMclk2};
    static constexpr uint32_t kMclkDriveMa[3] = {4u, 4u, 6u};
    (void)tlmm_config_mux(io, kMclkPins[spec.mclk_idx], 1u, kMclkDriveMa[spec.mclk_idx], kTlmmPullNone);
    if (spec.cci_bus == 0u && spec.cci_master == 0u) {
        (void)tlmm_config_mux(io, kGpioCci0Sda0, 1u, 2u, kTlmmPullUp);
        (void)tlmm_config_mux(io, kGpioCci0Scl0, 1u, 2u, kTlmmPullUp);
    } else if (spec.cci_bus == 0u && spec.cci_master == 1u) {
        (void)tlmm_config_mux(io, kGpioCci0Sda1, 1u, 2u, kTlmmPullUp);
        (void)tlmm_config_mux(io, kGpioCci0Scl1, 1u, 2u, kTlmmPullUp);
    } else {
        (void)tlmm_config_mux(io, kGpioCci1Sda0, 1u, 2u, kTlmmPullUp);
        (void)tlmm_config_mux(io, kGpioCci1Scl0, 1u, 2u, kTlmmPullUp);
    }
}

void framePollWorker(void *, wait_result_t) {
    IOLockLock(gC.lock);
    const SensorHardwareSpec &spec = kSensorSpecs[gC.activeCamId];
    HwIo io {};
    io.activeCciBus = spec.cci_bus;
    while (gC.workerRunning && gC.streaming) {
        uint32_t csi2Irq = 0u, rdiIrq = 0u, vfeSt0 = 0u, bus1 = 0u;
        csid_ack_irq(io, spec.csid_idx, &csi2Irq, &rdiIrq);
        vfe_ack_irq(io, spec.vfe_idx, &vfeSt0, &bus1);
        gC.diagCsi2Irq |= csi2Irq;
        gC.diagRdiIrq |= rdiIrq;
        gC.diagVfeSt0 |= vfeSt0;
        gC.diagBus1 |= bus1;

        if ((csi2Irq & kCsidCsi2Errors) || (rdiIrq & kCsidRdiOverflow)) {
            ++gC.errorCount;
            gC.lastError = EIO;
        }
        if (bus1 & kBusIrq1Wm0Done) {
            ++gC.irqCount;
            const uint32_t doneSlot = gC.vfeRing.on_wm_done();
            const uint32_t nextIova = gC.ringBuf.iova + gC.vfeRing.queued[1] * gC.slotBytes;
            vfe_queue_rdi0_slot(io, spec.vfe_idx, nextIova, gC.frameBytes);
            cacheCleanInv(gC.ringBuf.va + doneSlot * gC.slotBytes, gC.frameBytes);

            uint64_t ns = 0;
            absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
            if (gC.hasPendingFrame) {
                ++gC.framesDropped;
            }
            gC.latestSlot = doneSlot;
            gC.latestSeq = ++gC.framesCaptured;
            gC.latestTsNs = ns;
            gC.hasPendingFrame = true;
            thread_wakeup(&gC.frameWaitEvent);
        }

        IOLockUnlock(gC.lock);
        IOSleep(1);
        IOLockLock(gC.lock);
    }
    gC.workerExited = true;
    thread_wakeup(&gC.stopWaitEvent);
    IOLockUnlock(gC.lock);
    thread_terminate(current_thread());
}

void shutdownActivePipelineLocked() {
    gC.workerRunning = false;
    thread_wakeup(&gC.frameWaitEvent);
    while (!gC.workerExited) {
        (void)IOLockSleep(gC.lock, &gC.stopWaitEvent, THREAD_UNINT);
    }

    if (gC.streaming) {
        const SensorHardwareSpec &spec = kSensorSpecs[gC.activeCamId];
        HwIo io {};
        io.activeCciBus = spec.cci_bus;
        (void)sensor_stop_stream(io, spec.cci_master, gC.activeCamId);
        vfe_stop(io, spec.vfe_idx);
        csid_stop_rdi0(io, spec.csid_idx);
        csiphy_stop(io, spec.csiphy_idx);
        (void)sensor_power_off(io, gC.activeCamId);
        gC.streaming = false;
    }
    unmapRingInSmmuLocked();
    gC.hasPendingFrame = false;
}

int camssIsReady() {
    return 1;
}

int camssStopStream() {
    if (!gC.lock) return ENODEV;
    IOLockLock(gC.lock);
    shutdownActivePipelineLocked();
    IOLockUnlock(gC.lock);
    IOLog("PICASSO_CAMSS stop cam=%u cap=%u drop=%u err=%u\n",
          gC.activeCamId, gC.framesCaptured, gC.framesDropped, gC.errorCount);
    return 0;
}

int camssStartStream(const PicassoCameraStartReq *req, PicassoCameraStartResp *resp, IOMemoryDescriptor **ringDescOut) {
    if (!gC.lock || !req || !resp || !ringDescOut) return EINVAL;
    *ringDescOut = nullptr;
    if (req->sensorId >= kPicassoSensorCount) return EINVAL;

    IOLockLock(gC.lock);
    shutdownActivePipelineLocked();

    const uint32_t camId = transportToCameraId(req->sensorId);
    const SensorHardwareSpec &spec = kSensorSpecs[camId];
    const uint32_t slots = (req->ringSlots >= 3u && req->ringSlots <= kPicassoCameraMaxRingSlots)
        ? req->ringSlots : kPicassoCameraMaxRingSlots;
    const uint32_t frameBytes = spec.rdi_stride * spec.active_height;
    const uint32_t slotBytes = (frameBytes + 4095u) & ~4095u;

    int err = 0;
    const char *failStage = "none";
    if (!ensureSmmuLocked()) { err = EIO; failStage = "smmu"; }
    if (!err && (err = enableParentVrmRailsLocked())) { failStage = "vrm"; }

    HwIo io {};
    io.activeCciBus = spec.cci_bus;
    bool csiphyClkOk = false;
    bool vfeClkOk = false;
    bool sensorPowered = false;
    bool csiphyConfigured = false;
    bool csidConfigured = false;
    bool vfeConfigured = false;
    if (!err) {
        const char *ccFail = powerUpCamccCoreLogged(io);
        if (ccFail) {
            err = EIO;
            failStage = ccFail;
        }
    }
    if (!err && !camcc_enable_cci(io, spec.cci_bus)) {
        err = EIO;
        failStage = "camcc_cci";
    }
    if (!err && !camcc_enable_mclk(io, spec.mclk_idx)) {
        err = EIO;
        failStage = "camcc_mclk";
    }
    if (!err) {
        const char *f = enableCsiphyClocksLogged(io, spec.csiphy_idx);
        if (f) {
            err = EIO;
            failStage = f;
        } else {
            csiphyClkOk = true;
        }
    }
    if (!err) {
        const char *f = enableVfePipeLogged(io, spec.vfe_idx);
        if (f) {
            err = EIO;
            failStage = f;
        } else {
            vfeClkOk = true;
        }
    }

    if (!err) {
        configureSensorTlmmMux(io, spec);
        if (sensor_power_on(io, camId)) { err = EIO; failStage = "power"; }
        else { sensorPowered = true; }
    }
    if (!err && (!cci_reset(io) || cci_init_master(io, spec.cci_master, true))) {
        err = EIO;
        failStage = "cci";
    }
    uint32_t chipId = 0;
    if (!err && sensor_identify(io, spec.cci_master, camId, &chipId)) {
        err = ENODEV;
        failStage = "id";
    }
    if (!err && !mapRingInSmmuLocked(slotBytes, slots)) {
        err = ENOMEM;
        failStage = "ring";
    }
    if (!err) {
        const uint64_t linkHz = sensor_link_freq_hz(camId);
        if (csiphy_configure(io, spec.csiphy_idx, spec.is_cphy, spec.lanes_or_trios, linkHz)) {
            err = EIO;
            failStage = "csiphy_cfg";
        } else {
            csiphyConfigured = true;
            if (!csid_reset(io, spec.csid_idx)) {
                err = EIO;
                failStage = "csid_rst";
            } else if (csid_configure_rdi0(io, spec.csid_idx, spec.csiphy_idx, spec.is_cphy, spec.lanes_or_trios)) {
                err = EIO;
                failStage = "csid_cfg";
            } else {
                csidConfigured = true;
                if (!vfe_reset(io, spec.vfe_idx)) {
                    err = EIO;
                    failStage = "vfe_rst";
                }
            }
        }
    }
    if (!err) {
        gC.vfeRing.reset(slots);
        if (vfe_configure_rdi0_wm(io, spec.vfe_idx, gC.ringBuf.iova,
                                  gC.ringBuf.iova + slotBytes, frameBytes)) {
            err = EIO;
            failStage = "vfe";
        } else {
            vfeConfigured = true;
        }
    }
    if (!err) {
        csid_start_rdi0(io, spec.csid_idx);
        const bool colorBar = (req->flags & 1u) != 0u;
        if (sensor_start_stream(io, spec.cci_master, camId, colorBar)) {
            err = EIO;
            failStage = "stream";
        }
    }
    if (err) {
        if (vfeClkOk && vfeConfigured) vfe_stop(io, spec.vfe_idx);
        if (vfeClkOk && csidConfigured) csid_stop_rdi0(io, spec.csid_idx);
        if (csiphyClkOk && csiphyConfigured) csiphy_stop(io, spec.csiphy_idx);
        if (sensorPowered) (void)sensor_power_off(io, camId);
        unmapRingInSmmuLocked();
        gC.lastError = err;
        ++gC.errorCount;
        IOLockUnlock(gC.lock);
        IOLog("PICASSO_CAMSS start fail stage=%s cam=%s chip=%x err=%d\n", failStage, spec.name, chipId, err);
        return err;
    }

    gC.activeCamId = camId;
    gC.activeSensorId = req->sensorId;
    gC.slotBytes = slotBytes;
    gC.slotCount = slots;
    gC.frameBytes = frameBytes;
    gC.streaming = true;
    gC.hasPendingFrame = false;
    gC.framesCaptured = 0;
    gC.framesDropped = 0;
    gC.irqCount = 0;
    gC.diagCsi2Irq = 0;
    gC.diagRdiIrq = 0;
    gC.diagVfeSt0 = 0;
    gC.diagBus1 = 0;
    bzero(gC.slotUserHeld, sizeof(gC.slotUserHeld));

    gC.workerExited = false;
    gC.workerRunning = true;
    thread_t t = nullptr;
    if (kernel_thread_start(framePollWorker, nullptr, &t) == KERN_SUCCESS) {
        thread_deallocate(t);
    } else {
        gC.workerRunning = false;
        gC.workerExited = true;
    }

    gC.ringBuf.desc->retain();
    *ringDescOut = gC.ringBuf.desc;

    bzero(resp, sizeof(*resp));
    resp->ringBytes = gC.ringBuf.bytes;
    resp->slotBytes = slotBytes;
    resp->slotCount = slots;
    resp->width = spec.active_width;
    resp->height = spec.active_height;
    resp->stride = spec.rdi_stride;
    resp->bayerOrder = transportBayerForCam(camId);
    const uint32_t csidHw = io.csid_read(spec.csid_idx, kCsidHwVersion);
    const uint32_t vfeHw = io.vfe_read(spec.vfe_idx, kVfeHwVersion);
    const uint32_t cpasHw = rd32(gC.cpas, 0u);
    IOLockUnlock(gC.lock);

    IOLog("PICASSO_CAMSS start ok sensor=%s chip=%x %ux%u stride=%u slots=%u ring=%u cpas=%x csid_hw=%x vfe_hw=%x\n",
          spec.name, chipId, resp->width, resp->height, resp->stride, slots, resp->ringBytes, cpasHw, csidHw, vfeHw);
    return 0;
}

int camssDequeueFrame(const PicassoCameraDequeueReq *req, PicassoCameraDequeueResp *resp) {
    if (!gC.lock || !req || !resp) return EINVAL;
    IOLockLock(gC.lock);
    if (!gC.streaming) {
        IOLockUnlock(gC.lock);
        return ECANCELED;
    }
    const uint32_t toMs = req->timeoutMs ? req->timeoutMs : 200u;
    uint64_t dl = 0;
    clock_interval_to_deadline(toMs, kMillisecondScale, &dl);
    while (gC.streaming && !gC.hasPendingFrame) {
        wait_result_t wr = IOLockSleepDeadline(gC.lock, &gC.frameWaitEvent, dl, THREAD_INTERRUPTIBLE);
        if (wr == THREAD_TIMED_OUT || wr == THREAD_INTERRUPTED) break;
    }
    int err = 0;
    if (!gC.streaming) {
        err = ECANCELED;
    } else if (gC.hasPendingFrame) {
        const SensorHardwareSpec &spec = kSensorSpecs[gC.activeCamId];
        resp->hasFrame = 1u;
        resp->slotIndex = gC.latestSlot;
        resp->slotOffset = gC.latestSlot * gC.slotBytes;
        resp->filledBytes = gC.frameBytes;
        resp->width = spec.active_width;
        resp->height = spec.active_height;
        resp->stride = spec.rdi_stride;
        resp->frameSeq = gC.latestSeq;
        resp->exposureLines = gC.exposureLines;
        resp->gainQ8 = gC.gainQ8;
        resp->timestampNs = gC.latestTsNs;
        gC.hasPendingFrame = false;
        if (resp->slotIndex < gC.slotCount) gC.slotUserHeld[resp->slotIndex] = true;
    } else {
        resp->hasFrame = 0u;
        err = ETIMEDOUT;
    }
    IOLockUnlock(gC.lock);
    return err;
}

int camssReleaseFrame(uint32_t slotIndex) {
    if (!gC.lock) return ENODEV;
    IOLockLock(gC.lock);
    int err = (slotIndex < gC.slotCount) ? 0 : EINVAL;
    if (!err) gC.slotUserHeld[slotIndex] = false;
    IOLockUnlock(gC.lock);
    return err;
}

int camssSetAe(uint32_t exposureLines, uint32_t gainQ8) {
    if (!gC.lock) return ENODEV;
    IOLockLock(gC.lock);
    if (!gC.streaming) {
        IOLockUnlock(gC.lock);
        return ENODEV;
    }
    const SensorHardwareSpec &spec = kSensorSpecs[gC.activeCamId];
    HwIo io {};
    io.activeCciBus = spec.cci_bus;
    int rc = sensor_set_ae(io, spec.cci_master, gC.activeCamId, exposureLines, gainQ8);
    if (!rc) {
        gC.exposureLines = exposureLines;
        gC.gainQ8 = gainQ8;
    }
    IOLockUnlock(gC.lock);
    return rc ? EIO : 0;
}

int camssSetFocus(uint32_t vcmPos) {
    if (!gC.lock) return ENODEV;
    IOLockLock(gC.lock);
    if (!gC.streaming || gC.activeCamId != kCameraRearMain) {
        IOLockUnlock(gC.lock);
        return gC.streaming ? ENOTSUP : ENODEV;
    }
    const SensorHardwareSpec &spec = kSensorSpecs[gC.activeCamId];
    HwIo io {};
    io.activeCciBus = spec.cci_bus;
    int rc = dw9807_init_and_set_focus(io, spec.cci_master, vcmPos);
    IOLockUnlock(gC.lock);
    return rc ? EIO : 0;
}

void camssGetStats(uint32_t *framesCaptured, uint32_t *framesDropped,
                   uint32_t *irqCount, uint32_t *errorCount, int32_t *lastError) {
    if (!gC.lock) return;
    IOLockLock(gC.lock);
    if (framesCaptured) *framesCaptured = gC.framesCaptured;
    if (framesDropped) *framesDropped = gC.framesDropped;
    if (irqCount) *irqCount = gC.irqCount;
    if (errorCount) *errorCount = gC.errorCount;
    if (lastError) *lastError = gC.lastError;
    IOLockUnlock(gC.lock);
}

void probeAllSensorsWorker(void *arg, wait_result_t) {
    const unsigned probeMode = static_cast<unsigned>(reinterpret_cast<uintptr_t>(arg));
    IOSleep(3000);
    IOLockLock(gC.lock);
    bool i2cOk = false;
    if (gC.streaming) {
        IOLog("PICASSO_CAMSS probe skip stage=streaming\n");
    } else if (!ensureMmioLocked()) {
        IOLog("PICASSO_CAMSS probe fail stage=mmio\n");
    } else {
        int vrmErr = enableParentVrmRailsLocked();
        IOLog("PICASSO_CAMSS probe stage=vrm err=%d\n", vrmErr);
        if (!vrmErr) {
            HwIo io {};
            const char *ccFail = powerUpCamccCoreLogged(io);
            if (ccFail) {
                IOLog("PICASSO_CAMSS probe fail stage=camcc sub=%s\n", ccFail);
            } else {
                IOLog("PICASSO_CAMSS probe stage=camcc ok\n");
                for (uint32_t camId = 0; camId < kCameraCount; ++camId) {
                    const SensorHardwareSpec &spec = kSensorSpecs[camId];
                    io.activeCciBus = spec.cci_bus;
                    uint32_t chipId = 0;
                    int err = 0;
                    if (!camcc_enable_cci(io, spec.cci_bus)) err = -1;
                    else if (!camcc_enable_mclk(io, spec.mclk_idx)) err = -2;
                    configureSensorTlmmMux(io, spec);
                    if (!err && sensor_power_on(io, camId)) err = -3;
                    if (!err && (!cci_reset(io) || cci_init_master(io, spec.cci_master, true))) err = -4;
                    if (!err) err = sensor_identify(io, spec.cci_master, camId, &chipId);
                    (void)sensor_power_off(io, camId);
                    IOLog("PICASSO_CAMSS probe sensor=%s cci=%u.%u addr=%02x chip=%x err=%d\n",
                          spec.name, spec.cci_bus, spec.cci_master, spec.i2c_addr, chipId, err);
                }
                i2cOk = true;
            }
        }
    }
    IOLockUnlock(gC.lock);

    if (i2cOk && probeMode == 2u) {
        static constexpr uint32_t kTestOrder[3] = {
            kPicassoSensorRearUltraWide,  // OV8856 (D-PHY 2-lane, VFE0)
            kPicassoSensorFront,          // S5K3T2 (D-PHY 4-lane, VFE1)
            kPicassoSensorRearWide,       // IMX686 (C-PHY 3-trio, VFE-Lite0)
        };
        for (uint32_t ti = 0; ti < 3u; ++ti) {
            const uint32_t sid = kTestOrder[ti];
            const uint32_t camId = transportToCameraId(sid);
            const SensorHardwareSpec &spec = kSensorSpecs[camId];

            PicassoCameraStartReq req {};
            req.sensorId = sid;
            req.ringSlots = 3u;
            req.flags = 0u;
            PicassoCameraStartResp resp {};
            IOMemoryDescriptor *ringDesc = nullptr;

            int src = camssStartStream(&req, &resp, &ringDesc);
            if (src != 0) {
                IOLog("PICASSO_CAMSS selftest start-fail sid=%u err=%d\n", sid, src);
                continue;
            }

            for (uint32_t f = 0; f < 3u; ++f) {
                PicassoCameraDequeueReq dreq {};
                dreq.timeoutMs = 1500u;
                dreq.flags = 0u;
                PicassoCameraDequeueResp dresp {};
                int drc = camssDequeueFrame(&dreq, &dresp);
                if (drc == 0 && dresp.hasFrame && ringDesc && dresp.filledBytes >= 16u) {
                    static constexpr uint32_t kChunks = 64u;
                    static constexpr uint32_t kChunkLen = 16u;
                    uint8_t chunk[kChunkLen];
                    uint32_t nz = 0u;
                    uint32_t totalSamples = 0u;
                    uint32_t minB = 255u;
                    uint32_t maxB = 0u;
                    uint64_t sumB = 0u;
                    const uint32_t span = dresp.filledBytes - kChunkLen;
                    for (uint32_t c = 0; c < kChunks; ++c) {
                        const uint32_t pos = (kChunks > 1u)
                            ? static_cast<uint32_t>((uint64_t(span) * c) / (kChunks - 1u))
                            : 0u;
                        const IOByteCount got = ringDesc->readBytes(
                            IOByteCount(dresp.slotOffset) + pos, chunk, kChunkLen);
                        for (IOByteCount k = 0; k < got; ++k) {
                            const uint32_t v = chunk[k];
                            if (v != 0u) ++nz;
                            if (v < minB) minB = v;
                            if (v > maxB) maxB = v;
                            sumB += v;
                            ++totalSamples;
                        }
                    }
                    const uint32_t mean = totalSamples ? static_cast<uint32_t>(sumB / totalSamples) : 0u;
                    if (!totalSamples) minB = 0u;
                    IOLog("PICASSO_CAMSS selftest frame sid=%u seq=%u slot=%u bytes=%u nz=%u/%u min=%u max=%u mean=%u\n",
                          sid, dresp.frameSeq, dresp.slotIndex, dresp.filledBytes,
                          nz, totalSamples, minB, maxB, mean);
                    (void)camssReleaseFrame(dresp.slotIndex);
                } else {
                    IOLog("PICASSO_CAMSS selftest dequeue sid=%u iter=%u err=%d\n", sid, f, drc);
                    break;
                }
            }

            IOLockLock(gC.lock);
            const uint32_t cap = gC.framesCaptured;
            const uint32_t irq = gC.irqCount;
            const uint32_t errs = gC.errorCount;
            const uint32_t csi2 = gC.diagCsi2Irq;
            const uint32_t rdi = gC.diagRdiIrq;
            const uint32_t vfe0 = gC.diagVfeSt0;
            const uint32_t bus1 = gC.diagBus1;
            const uint32_t phy0 = gC.csiphy[spec.csiphy_idx].va ? rd32(gC.csiphy[spec.csiphy_idx], kCsiphyIrqStatus0) : 0u;
            const uint32_t wm0St = gC.vfe[spec.vfe_idx].va ? rd32(gC.vfe[spec.vfe_idx], kWm0Status0) : 0u;
            uint32_t fsr = 0u;
            uint64_t far = 0u;
            if (gC.smmuReady && gC.smmu.va) {
                const unsigned cb = (gC.smmuPlan.pages + gC.smmuPlan.bank) * 4096u;
                fsr = rd32(gC.smmu, cb + 0x58u);
                far = uint64_t(rd32(gC.smmu, cb + 0x60u)) |
                      (uint64_t(rd32(gC.smmu, cb + 0x64u)) << 32);
            }
            IOLockUnlock(gC.lock);

            IOLog("PICASSO_CAMSS selftest summary sid=%u cap=%u irq=%u err=%u phy0=%x csi2=%x rdi=%x vfe0=%x bus1=%x wm0=%x smmu_fsr=%x smmu_far=%llx\n",
                  sid, cap, irq, errs, phy0, csi2, rdi, vfe0, bus1, wm0St, fsr,
                  static_cast<unsigned long long>(far));

            if (ringDesc) ringDesc->release();
            (void)camssStopStream();
        }
    }
    thread_terminate(current_thread());
}

constexpr PicassoCameraBackendOps kCamssOps = {
    camssIsReady,
    camssStartStream,
    camssStopStream,
    camssDequeueFrame,
    camssReleaseFrame,
    camssSetAe,
    camssSetFocus,
    camssGetStats,
};

}  // namespace

extern "C" void picasso_camss_start(void) {
    if (__atomic_exchange_n(&gC.started, 1u, __ATOMIC_ACQ_REL)) return;
    gC.lock = IOLockAlloc();
    if (!gC.lock) return;
    picasso_camera_register_backend(&kCamssOps);

    unsigned probe = 0;
    PE_parse_boot_argn("picasso-cam-probe", &probe, sizeof(probe));
    if (probe == 1u || probe == 2u) {
        thread_t t = nullptr;
        if (kernel_thread_start(probeAllSensorsWorker,
                                reinterpret_cast<void *>(uintptr_t(probe)), &t) == KERN_SUCCESS) {
            thread_deallocate(t);
        }
    }
    IOLog("PICASSO_CAMSS registered probe=%u\n", probe);
}
