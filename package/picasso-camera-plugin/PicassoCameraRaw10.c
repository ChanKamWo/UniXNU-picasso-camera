// SPDX-License-Identifier: BSD-2-Clause-Patent
// Pure C11 MIPI RAW10 -> NV12 SoftISP (bilinear 17x13 LSC, AWB, 3x3 CCM, sRGB gamma, AE/AWB).
#include "PicassoCameraRaw10.h"
#include "PicassoCameraCalib.h"
#include <stddef.h>
#if defined(__APPLE__) && !defined(PICASSO_H13ISP_HOST_TEST)
#include <dispatch/dispatch.h>
#endif
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

static const uint8_t kSrgbGammaLut[1024] = {
    0, 11, 18, 22, 26, 29, 31, 34, 36, 38, 40, 42, 43, 45, 47, 48,
    50, 51, 52, 54, 55, 56, 57, 58, 60, 61, 62, 63, 64, 65, 66, 67,
    68, 69, 70, 71, 72, 73, 73, 74, 75, 76, 77, 78, 79, 79, 80, 81,
    82, 83, 83, 84, 85, 86, 86, 87, 88, 88, 89, 90, 91, 91, 92, 93,
    93, 94, 95, 95, 96, 97, 97, 98, 98, 99, 100, 100, 101, 102, 102, 103,
    103, 104, 104, 105, 106, 106, 107, 107, 108, 108, 109, 110, 110, 111, 111, 112,
    112, 113, 113, 114, 114, 115, 115, 116, 116, 117, 117, 118, 118, 119, 119, 120,
    120, 121, 121, 122, 122, 123, 123, 124, 124, 125, 125, 126, 126, 127, 127, 128,
    128, 128, 129, 129, 130, 130, 131, 131, 132, 132, 132, 133, 133, 134, 134, 135,
    135, 135, 136, 136, 137, 137, 138, 138, 138, 139, 139, 140, 140, 140, 141, 141,
    142, 142, 142, 143, 143, 144, 144, 144, 145, 145, 146, 146, 146, 147, 147, 148,
    148, 148, 149, 149, 149, 150, 150, 151, 151, 151, 152, 152, 152, 153, 153, 153,
    154, 154, 155, 155, 155, 156, 156, 156, 157, 157, 157, 158, 158, 158, 159, 159,
    160, 160, 160, 161, 161, 161, 162, 162, 162, 163, 163, 163, 164, 164, 164, 165,
    165, 165, 166, 166, 166, 167, 167, 167, 168, 168, 168, 169, 169, 169, 169, 170,
    170, 170, 171, 171, 171, 172, 172, 172, 173, 173, 173, 174, 174, 174, 174, 175,
    175, 175, 176, 176, 176, 177, 177, 177, 177, 178, 178, 178, 179, 179, 179, 180,
    180, 180, 180, 181, 181, 181, 182, 182, 182, 182, 183, 183, 183, 184, 184, 184,
    184, 185, 185, 185, 186, 186, 186, 186, 187, 187, 187, 188, 188, 188, 188, 189,
    189, 189, 189, 190, 190, 190, 191, 191, 191, 191, 192, 192, 192, 192, 193, 193,
    193, 193, 194, 194, 194, 195, 195, 195, 195, 196, 196, 196, 196, 197, 197, 197,
    197, 198, 198, 198, 198, 199, 199, 199, 199, 200, 200, 200, 200, 201, 201, 201,
    201, 202, 202, 202, 202, 203, 203, 203, 203, 204, 204, 204, 204, 205, 205, 205,
    205, 206, 206, 206, 206, 207, 207, 207, 207, 208, 208, 208, 208, 208, 209, 209,
    209, 209, 210, 210, 210, 210, 211, 211, 211, 211, 212, 212, 212, 212, 212, 213,
    213, 213, 213, 214, 214, 214, 214, 215, 215, 215, 215, 215, 216, 216, 216, 216,
    217, 217, 217, 217, 217, 218, 218, 218, 218, 219, 219, 219, 219, 219, 220, 220,
    220, 220, 221, 221, 221, 221, 221, 222, 222, 222, 222, 223, 223, 223, 223, 223,
    224, 224, 224, 224, 224, 225, 225, 225, 225, 226, 226, 226, 226, 226, 227, 227,
    227, 227, 227, 228, 228, 228, 228, 228, 229, 229, 229, 229, 229, 230, 230, 230,
    230, 231, 231, 231, 231, 231, 232, 232, 232, 232, 232, 233, 233, 233, 233, 233,
    234, 234, 234, 234, 234, 235, 235, 235, 235, 235, 236, 236, 236, 236, 236, 237,
    237, 237, 237, 237, 237, 238, 238, 238, 238, 238, 239, 239, 239, 239, 239, 240,
    240, 240, 240, 240, 241, 241, 241, 241, 241, 242, 242, 242, 242, 242, 242, 243,
    243, 243, 243, 243, 244, 244, 244, 244, 244, 244, 245, 245, 245, 245, 245, 246,
    246, 246, 246, 246, 246, 247, 247, 247, 247, 247, 248, 248, 248, 248, 248, 248,
    249, 249, 249, 249, 249, 250, 250, 250, 250, 250, 250, 251, 251, 251, 251, 251,
    251, 252, 252, 252, 252, 252, 253, 253, 253, 253, 253, 253, 254, 254, 254, 254,
    254, 254, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255
};

static inline int32_t clamp_i32(int32_t v, int32_t lo, int32_t hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline uint32_t clamp_u32(uint32_t v, uint32_t lo, uint32_t hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline void unpack_raw10_pair(const uint8_t *row, uint32_t x, uint32_t *p0, uint32_t *p1) {
    const uint32_t grp = x >> 2;
    const uint32_t idx = x & 3u;
    const uint8_t *g = row + grp * 5u;
    const uint8_t lsb = g[4];
    *p0 = ((uint32_t)g[idx] << 2) | ((uint32_t)(lsb >> (idx * 2u)) & 3u);
    *p1 = ((uint32_t)g[idx + 1u] << 2) | ((uint32_t)(lsb >> ((idx + 1u) * 2u)) & 3u);
}

static inline uint32_t bilerp_lsc(const uint16_t grid[kPicassoLscH][kPicassoLscW],
                                    uint32_t gx, uint32_t fxQ8, uint32_t gy, uint32_t fyQ8) {
    const uint32_t gx1 = (gx + 1u < kPicassoLscW) ? (gx + 1u) : gx;
    const uint32_t gy1 = (gy + 1u < kPicassoLscH) ? (gy + 1u) : gy;
    const uint32_t a = grid[gy][gx];
    const uint32_t b = grid[gy][gx1];
    const uint32_t c = grid[gy1][gx];
    const uint32_t d = grid[gy1][gx1];
    const uint32_t top = (a * (256u - fxQ8) + b * fxQ8) >> 8;
    const uint32_t bot = (c * (256u - fxQ8) + d * fxQ8) >> 8;
    return (top * (256u - fyQ8) + bot * fyQ8) >> 8;
}

void picasso_softisp_init_ae(struct PicassoSoftIspAeState *ae, uint32_t sensorId) {
    if (!ae) return;
    const uint32_t s = (sensorId < kPicassoCalibSensorCount) ? sensorId : 0u;
    const struct PicassoSensorCalib *cal = &kPicassoCalib[s];
    ae->minGainQ8 = 256u;
    ae->maxGainQ8 = 4096u;
    ae->gainQ8 = 256u;
    ae->avgLuma = 0u;
    ae->rGainQ8 = cal->defaultRGainQ8;
    ae->bGainQ8 = cal->defaultBGainQ8;
    if (s == 0u) {
        ae->minExp = 4u;
        ae->maxExp = 2480u;
        ae->exposureLines = 1200u;
    } else if (s == 1u) {
        ae->minExp = 4u;
        ae->maxExp = 2000u;
        ae->exposureLines = 1000u;
    } else {
        ae->minExp = 8u;
        ae->maxExp = 3424u;
        ae->exposureLines = 1600u;
    }
}

static void update_ae_awb(struct PicassoSoftIspAeState *ae, uint64_t sumY, uint64_t sumR,
                          uint64_t sumG, uint64_t sumB, uint32_t count) {
    if (!ae || !count) return;
    const uint32_t avgY = (uint32_t)(sumY / count);
    ae->avgLuma = avgY;

    // Closed-loop AE with [102, 134] deadband around target 118.
    if (avgY < 102u) {
        if (ae->exposureLines < ae->maxExp) {
            uint32_t step = ae->exposureLines / 6u;
            if (step < 8u) step = 8u;
            ae->exposureLines = clamp_u32(ae->exposureLines + step, ae->minExp, ae->maxExp);
        } else {
            uint32_t step = ae->gainQ8 / 6u;
            if (step < 16u) step = 16u;
            ae->gainQ8 = clamp_u32(ae->gainQ8 + step, ae->minGainQ8, ae->maxGainQ8);
        }
    } else if (avgY > 134u) {
        if (ae->gainQ8 > ae->minGainQ8) {
            uint32_t step = ae->gainQ8 / 6u;
            if (step < 16u) step = 16u;
            ae->gainQ8 = (ae->gainQ8 > ae->minGainQ8 + step) ? (ae->gainQ8 - step) : ae->minGainQ8;
        } else {
            uint32_t step = ae->exposureLines / 6u;
            if (step < 8u) step = 8u;
            ae->exposureLines = (ae->exposureLines > ae->minExp + step) ? (ae->exposureLines - step) : ae->minExp;
        }
    }

    if (sumR > count * 8u && sumB > count * 8u && sumG > count * 8u) {
        const uint32_t targetR = clamp_u32((uint32_t)((sumG * 256ULL) / sumR), 180u, 768u);
        const uint32_t targetB = clamp_u32((uint32_t)((sumG * 256ULL) / sumB), 180u, 768u);
        ae->rGainQ8 = (ae->rGainQ8 * 3u + targetR) >> 2;
        ae->bGainQ8 = (ae->bGainQ8 * 3u + targetB) >> 2;
    }
}

#if defined(__ARM_NEON)
static inline void rgb_to_y8_neon(const uint8_t *r, const uint8_t *g, const uint8_t *b, uint8_t *y) {
    const uint8x8_t vr = vld1_u8(r);
    const uint8x8_t vg = vld1_u8(g);
    const uint8x8_t vb = vld1_u8(b);
    uint16x8_t acc = vmull_u8(vr, vdup_n_u8(77u));
    acc = vmlal_u8(acc, vg, vdup_n_u8(150u));
    acc = vmlal_u8(acc, vb, vdup_n_u8(29u));
    acc = vaddq_u16(acc, vdupq_n_u16(128u));
    vst1_u8(y, vshrn_n_u16(acc, 8));
}
#endif

struct PicassoRaw10SliceCtx {
    const uint8_t *raw10;
    uint32_t rawW, rawH, rawStride;
    uint32_t bayer;
    const struct PicassoSensorCalib *cal;
    uint32_t black, span, rGainQ8, bGainQ8;
    const int32_t *ccm;
    uint32_t quadW, quadH;
    uint8_t *outY;
    uint32_t outYStride;
    uint8_t *outUV;
    uint32_t outUVStride;
    uint32_t outW, outH;
    int collectStats;
    uint32_t slices;
    uint64_t sumY[4], sumR[4], sumG[4], sumB[4];
    uint32_t statCount[4];
};

static void picasso_raw10_slice_fn(void *ctxVoid, size_t sliceIdx) {
    struct PicassoRaw10SliceCtx *c = (struct PicassoRaw10SliceCtx *)ctxVoid;
    const uint32_t pairRows = c->outH >> 1;
    const uint32_t yPairStart = (uint32_t)(((uint64_t)pairRows * (uint32_t)sliceIdx) / c->slices);
    const uint32_t yPairEnd = (uint32_t)(((uint64_t)pairRows * ((uint32_t)sliceIdx + 1u)) / c->slices);
    const struct PicassoSensorCalib *cal = c->cal;
    const uint32_t black = c->black;
    const uint32_t span = c->span;
    const uint32_t rGainQ8 = c->rGainQ8;
    const uint32_t bGainQ8 = c->bGainQ8;
    const int32_t *ccm = c->ccm;
    const uint32_t bayer = c->bayer;
    const uint32_t quadW = c->quadW;
    const uint32_t quadH = c->quadH;
    const uint32_t outW = c->outW;
    const uint32_t outH = c->outH;
    const uint32_t rawStride = c->rawStride;
    const uint32_t outYStride = c->outYStride;
    const uint32_t outUVStride = c->outUVStride;
    const uint8_t *raw10 = c->raw10;
    uint8_t *outY = c->outY;
    uint8_t *outUV = c->outUV;

    uint64_t sumY = 0u, sumR = 0u, sumG = 0u, sumB = 0u;
    uint32_t statCount = 0u;

    for (uint32_t yp = yPairStart; yp < yPairEnd; ++yp) {
        const uint32_t oy = yp << 1;
        uint8_t *uvDst = outUV + (size_t)yp * outUVStride;
        const uint32_t qy0 = (uint32_t)(((uint64_t)oy * quadH) / outH);
        const uint32_t qy1 = (uint32_t)(((uint64_t)(oy + 1u) * quadH) / outH);
        const uint32_t sy0 = ((qy0 < quadH ? qy0 : quadH - 1u) << 1);
        const uint32_t sy1 = ((qy1 < quadH ? qy1 : quadH - 1u) << 1);
        const uint8_t *row0a = raw10 + (size_t)sy0 * rawStride;
        const uint8_t *row0b = raw10 + (size_t)(sy0 + 1u) * rawStride;
        const uint8_t *row1a = raw10 + (size_t)sy1 * rawStride;
        const uint8_t *row1b = raw10 + (size_t)(sy1 + 1u) * rawStride;
        uint8_t *yDst0 = outY + (size_t)oy * outYStride;
        uint8_t *yDst1 = outY + (size_t)(oy + 1u) * outYStride;

        const uint32_t lscY0 = (uint32_t)(((uint64_t)oy * ((kPicassoLscH - 1u) << 8)) / (outH - 1u));
        const uint32_t lscY1 = (uint32_t)(((uint64_t)(oy + 1u) * ((kPicassoLscH - 1u) << 8)) / (outH - 1u));
        const uint32_t gy[2] = {lscY0 >> 8, lscY1 >> 8};
        const uint32_t fy[2] = {lscY0 & 255u, lscY1 & 255u};

        uint32_t ox = 0u;
#if defined(__ARM_NEON)
        uint8_t nr0[8], ng0[8], nb0[8], nr1[8], ng1[8], nb1[8];
        uint32_t neonIdx = 0u;
#endif
        for (; ox < outW; ox += 2u) {
            const uint32_t qx0 = (uint32_t)(((uint64_t)ox * quadW) / outW);
            const uint32_t qx1 = (uint32_t)(((uint64_t)(ox + 1u) * quadW) / outW);
            const uint32_t qxs[2] = {
                (qx0 < quadW ? qx0 : quadW - 1u) << 1,
                (qx1 < quadW ? qx1 : quadW - 1u) << 1,
            };
            const uint32_t lscX0 = (uint32_t)(((uint64_t)ox * ((kPicassoLscW - 1u) << 8)) / (outW - 1u));
            const uint32_t lscX1 = (uint32_t)(((uint64_t)(ox + 1u) * ((kPicassoLscW - 1u) << 8)) / (outW - 1u));
            const uint32_t gx[2] = {lscX0 >> 8, lscX1 >> 8};
            const uint32_t fx[2] = {lscX0 & 255u, lscX1 & 255u};

            int32_t blockR = 0, blockG = 0, blockB = 0;
            for (uint32_t dy = 0; dy < 2u; ++dy) {
                const uint8_t *ra = dy ? row1a : row0a;
                const uint8_t *rb = dy ? row1b : row0b;

                for (uint32_t dx = 0; dx < 2u; ++dx) {
                    uint32_t tl = 0u, tr = 0u, bl = 0u, br = 0u;
                    unpack_raw10_pair(ra, qxs[dx], &tl, &tr);
                    unpack_raw10_pair(rb, qxs[dx], &bl, &br);

                    uint32_t rawR = 0u, rawG = 0u, rawB = 0u;
                    if (bayer == 0u) {
                        rawB = tl; rawG = (tr + bl) >> 1; rawR = br;
                    } else if (bayer == 1u) {
                        rawG = (tl + br) >> 1; rawB = tr; rawR = bl;
                    } else if (bayer == 2u) {
                        rawG = (tl + br) >> 1; rawR = tr; rawB = bl;
                    } else {
                        rawR = tl; rawG = (tr + bl) >> 1; rawB = br;
                    }

                    uint32_t rLin = rawR > black ? ((rawR - black) * 1023u) / span : 0u;
                    uint32_t gLin = rawG > black ? ((rawG - black) * 1023u) / span : 0u;
                    uint32_t bLin = rawB > black ? ((rawB - black) * 1023u) / span : 0u;
                    if (rLin > 1023u) rLin = 1023u;
                    if (gLin > 1023u) gLin = 1023u;
                    if (bLin > 1023u) bLin = 1023u;

                    rLin = (rLin * bilerp_lsc(cal->lscR, gx[dx], fx[dx], gy[dy], fy[dy])) >> 8;
                    gLin = (gLin * bilerp_lsc(cal->lscG, gx[dx], fx[dx], gy[dy], fy[dy])) >> 8;
                    bLin = (bLin * bilerp_lsc(cal->lscB, gx[dx], fx[dx], gy[dy], fy[dy])) >> 8;

                    if (c->collectStats && ((ox + dx) & 7u) == 0u && ((oy + dy) & 7u) == 0u) {
                        if (gLin > 10u && gLin < 980u) {
                            sumR += rLin;
                            sumG += gLin;
                            sumB += bLin;
                        }
                    }

                    const int32_t rWb = clamp_i32((int32_t)((rLin * rGainQ8) >> 8), 0, 1023);
                    const int32_t gWb = clamp_i32((int32_t)gLin, 0, 1023);
                    const int32_t bWb = clamp_i32((int32_t)((bLin * bGainQ8) >> 8), 0, 1023);

                    const int32_t rCcm = clamp_i32((ccm[0] * rWb + ccm[1] * gWb + ccm[2] * bWb + 512) >> 10, 0, 1023);
                    const int32_t gCcm = clamp_i32((ccm[3] * rWb + ccm[4] * gWb + ccm[5] * bWb + 512) >> 10, 0, 1023);
                    const int32_t bCcm = clamp_i32((ccm[6] * rWb + ccm[7] * gWb + ccm[8] * bWb + 512) >> 10, 0, 1023);

                    const uint8_t sr = kSrgbGammaLut[rCcm];
                    const uint8_t sg = kSrgbGammaLut[gCcm];
                    const uint8_t sb = kSrgbGammaLut[bCcm];

                    const uint8_t yVal = (uint8_t)clamp_i32((77 * sr + 150 * sg + 29 * sb + 128) >> 8, 0, 255);
#if defined(__ARM_NEON)
                    if (dy == 0u) {
                        nr0[neonIdx + dx] = sr;
                        ng0[neonIdx + dx] = sg;
                        nb0[neonIdx + dx] = sb;
                    } else {
                        nr1[neonIdx + dx] = sr;
                        ng1[neonIdx + dx] = sg;
                        nb1[neonIdx + dx] = sb;
                    }
                    (void)yVal;
#else
                    uint8_t *yDst = dy ? yDst1 : yDst0;
                    yDst[ox + dx] = yVal;
#endif
                    if (c->collectStats && ((ox + dx) & 7u) == 0u && ((oy + dy) & 7u) == 0u) {
                        sumY += yVal;
                        ++statCount;
                    }
                    blockR += sr;
                    blockG += sg;
                    blockB += sb;
                }
            }

            const int32_t ar = (blockR + 2) >> 2;
            const int32_t ag = (blockG + 2) >> 2;
            const int32_t ab = (blockB + 2) >> 2;
            const int32_t cb = clamp_i32(((-43 * ar - 85 * ag + 128 * ab + 128) >> 8) + 128, 0, 255);
            const int32_t cr = clamp_i32(((128 * ar - 107 * ag - 21 * ab + 128) >> 8) + 128, 0, 255);
            uvDst[ox + 0u] = (uint8_t)cb;
            uvDst[ox + 1u] = (uint8_t)cr;

#if defined(__ARM_NEON)
            neonIdx += 2u;
            if (neonIdx == 8u) {
                rgb_to_y8_neon(nr0, ng0, nb0, yDst0 + ox - 6u);
                rgb_to_y8_neon(nr1, ng1, nb1, yDst1 + ox - 6u);
                neonIdx = 0u;
            }
#endif
        }
#if defined(__ARM_NEON)
        for (uint32_t rem = 0u; rem < neonIdx; ++rem) {
            const uint32_t x = outW - neonIdx + rem;
            yDst0[x] = (uint8_t)clamp_i32((77 * nr0[rem] + 150 * ng0[rem] + 29 * nb0[rem] + 128) >> 8, 0, 255);
            yDst1[x] = (uint8_t)clamp_i32((77 * nr1[rem] + 150 * ng1[rem] + 29 * nb1[rem] + 128) >> 8, 0, 255);
        }
#endif
    }

    c->sumY[sliceIdx] = sumY;
    c->sumR[sliceIdx] = sumR;
    c->sumG[sliceIdx] = sumG;
    c->sumB[sliceIdx] = sumB;
    c->statCount[sliceIdx] = statCount;
}

int picasso_softisp_raw10_to_nv12(
    const uint8_t *raw10, uint32_t rawW, uint32_t rawH, uint32_t rawStride,
    uint32_t bayerOrder, uint32_t sensorId,
    uint8_t *outY, uint32_t outYStride, uint8_t *outUV, uint32_t outUVStride,
    uint32_t outW, uint32_t outH, struct PicassoSoftIspAeState *ae) {

    if (!raw10 || !outY || !outUV) return -22;
    if (rawW < 4u || rawH < 4u || (rawW & 1u) || (rawH & 1u)) return -22;
    if (outW < 2u || outH < 2u || (outW & 1u) || (outH & 1u)) return -22;
    const uint32_t minRawStride = ((rawW + 3u) / 4u) * 5u;
    if (rawStride < minRawStride || outYStride < outW || outUVStride < outW) return -22;

    const struct PicassoSensorCalib *cal = &kPicassoCalib[sensorId < kPicassoCalibSensorCount ? sensorId : 0u];
    const uint32_t black = cal->blackLevel;
    struct PicassoRaw10SliceCtx ctx = {
        raw10, rawW, rawH, rawStride,
        bayerOrder & 3u,
        cal,
        black,
        (cal->whiteLevel > black) ? (cal->whiteLevel - black) : 1u,
        (ae && ae->rGainQ8) ? ae->rGainQ8 : cal->defaultRGainQ8,
        (ae && ae->bGainQ8) ? ae->bGainQ8 : cal->defaultBGainQ8,
        cal->ccm5000Q10,
        rawW >> 1, rawH >> 1,
        outY, outYStride,
        outUV, outUVStride,
        outW, outH,
        ae != NULL,
#if defined(__APPLE__) && !defined(PICASSO_H13ISP_HOST_TEST)
        (outH >= 128u) ? 4u : 1u,
#else
        1u,
#endif
        {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0},
    };

#if defined(__APPLE__) && !defined(PICASSO_H13ISP_HOST_TEST)
    if (ctx.slices > 1u) {
        dispatch_apply_f(ctx.slices, dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0),
                         &ctx, picasso_raw10_slice_fn);
    } else {
        picasso_raw10_slice_fn(&ctx, 0u);
    }
#else
    picasso_raw10_slice_fn(&ctx, 0u);
#endif

    uint64_t sumY = 0u, sumR = 0u, sumG = 0u, sumB = 0u;
    uint32_t statCount = 0u;
    for (uint32_t s = 0u; s < ctx.slices; ++s) {
        sumY += ctx.sumY[s];
        sumR += ctx.sumR[s];
        sumG += ctx.sumG[s];
        sumB += ctx.sumB[s];
        statCount += ctx.statCount[s];
    }
    update_ae_awb(ae, sumY, sumR, sumG, sumB, statCount);
    return 0;
}
