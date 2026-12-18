// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "PicassoCameraRaw10.h"
#include "PicassoCameraCalib.h"

static void pack_raw10_pixel(uint8_t *row, uint32_t x, uint16_t val10) {
    const uint32_t grp = x >> 2;
    const uint32_t idx = x & 3u;
    uint8_t *g = row + grp * 5u;
    g[idx] = (uint8_t)((val10 >> 2) & 0xffu);
    g[4] = (uint8_t)((g[4] & ~(3u << (idx * 2u))) | ((val10 & 3u) << (idx * 2u)));
}

static void fill_bayer_raw10(uint8_t *buf, uint32_t w, uint32_t h, uint32_t stride,
                             uint32_t bayerOrder, uint16_t rVal, uint16_t gVal, uint16_t bVal) {
    memset(buf, 0, (size_t)stride * h);
    for (uint32_t y = 0; y < h; ++y) {
        uint8_t *row = buf + (size_t)y * stride;
        for (uint32_t x = 0; x < w; ++x) {
            const uint32_t pos = ((y & 1u) << 1) | (x & 1u); /* 0=tl,1=tr,2=bl,3=br */
            uint16_t v = gVal;
            if (bayerOrder == 0u) {        /* BGGR */
                v = (pos == 0u) ? bVal : ((pos == 3u) ? rVal : gVal);
            } else if (bayerOrder == 1u) { /* GBRG */
                v = (pos == 1u) ? bVal : ((pos == 2u) ? rVal : gVal);
            } else if (bayerOrder == 2u) { /* GRBG */
                v = (pos == 1u) ? rVal : ((pos == 2u) ? bVal : gVal);
            } else {                       /* RGGB */
                v = (pos == 0u) ? rVal : ((pos == 3u) ? bVal : gVal);
            }
            pack_raw10_pixel(row, x, v);
        }
    }
}

static void test_raw10_pack_roundtrip(void) {
    uint8_t row[15] = {0};
    const uint16_t vals[12] = {0u, 64u, 255u, 513u, 777u, 1023u, 17u, 333u, 600u, 888u, 1001u, 42u};
    for (uint32_t i = 0; i < 12u; ++i) pack_raw10_pixel(row, i, vals[i]);
    for (uint32_t grp = 0; grp < 3u; ++grp) {
        const uint8_t *g = row + grp * 5u;
        for (uint32_t idx = 0; idx < 4u; ++idx) {
            uint16_t got = (uint16_t)(((uint32_t)g[idx] << 2) | ((g[4] >> (idx * 2u)) & 3u));
            assert(got == vals[grp * 4u + idx]);
        }
    }
}

static void test_bayer_colors(void) {
    const uint32_t w = 64u, h = 64u, stride = 80u;
    const uint32_t ow = 32u, oh = 32u;
    uint8_t raw[80u * 64u];
    uint8_t outY[32u * 32u];
    uint8_t outUV[32u * 16u];

    for (uint32_t bayer = 0u; bayer < 4u; ++bayer) {
        /* Pure Red */
        fill_bayer_raw10(raw, w, h, stride, bayer, 820u, 64u, 64u);
        assert(picasso_softisp_raw10_to_nv12(raw, w, h, stride, bayer, 2u, outY, ow, outUV, ow, ow, oh, NULL) == 0);
        uint8_t cb = outUV[(8u * ow) + 16u];
        uint8_t cr = outUV[(8u * ow) + 17u];
        assert(cr > 200u && cr > cb + 60u);

        /* Pure Green */
        fill_bayer_raw10(raw, w, h, stride, bayer, 64u, 820u, 64u);
        assert(picasso_softisp_raw10_to_nv12(raw, w, h, stride, bayer, 2u, outY, ow, outUV, ow, ow, oh, NULL) == 0);
        uint8_t y = outY[16u * ow + 16u];
        cb = outUV[(8u * ow) + 16u];
        cr = outUV[(8u * ow) + 17u];
        assert(y > 100u && cb < 120u && cr < 120u);

        /* Pure Blue */
        fill_bayer_raw10(raw, w, h, stride, bayer, 64u, 64u, 820u);
        assert(picasso_softisp_raw10_to_nv12(raw, w, h, stride, bayer, 2u, outY, ow, outUV, ow, ow, oh, NULL) == 0);
        cb = outUV[(8u * ow) + 16u];
        cr = outUV[(8u * ow) + 17u];
        assert(cb > 200u && cb > cr + 50u);

        /* Calibrated neutral gray (5000K R/B ratio ~0.48/0.54 on IMX686) */
        fill_bayer_raw10(raw, w, h, stride, bayer, 240u, 430u, 265u);
        assert(picasso_softisp_raw10_to_nv12(raw, w, h, stride, bayer, 2u, outY, ow, outUV, ow, ow, oh, NULL) == 0);
        cb = outUV[(8u * ow) + 16u];
        cr = outUV[(8u * ow) + 17u];
        assert(cb >= 108u && cb <= 148u && cr >= 108u && cr <= 148u);
    }
}

static void test_lsc_calibration(void) {
    for (uint32_t s = 0u; s < kPicassoCalibSensorCount; ++s) {
        const struct PicassoSensorCalib *cal = &kPicassoCalib[s];
        assert(cal->blackLevel == 64u);
        assert(cal->lscG[0][0] > cal->lscG[6][8]);
        assert(cal->lscR[6][8] >= 250u && cal->lscR[6][8] <= 270u);
    }
    const uint32_t w = 64u, h = 64u, stride = 80u, ow = 32u, oh = 32u;
    uint8_t raw[80u * 64u];
    uint8_t outY[32u * 32u];
    uint8_t outUV[32u * 16u];
    fill_bayer_raw10(raw, w, h, stride, 3u, 150u, 200u, 160u);
    assert(picasso_softisp_raw10_to_nv12(raw, w, h, stride, 3u, 2u, outY, ow, outUV, ow, ow, oh, NULL) == 0);
    /* Corner pixels receive stronger LSC gain than center on a flat optical field */
    assert(outY[0] > outY[(oh / 2u) * ow + (ow / 2u)]);
}

static void test_ae_convergence(void) {
    const uint32_t w = 64u, h = 64u, stride = 80u, ow = 32u, oh = 32u;
    uint8_t raw[80u * 64u];
    uint8_t outY[32u * 32u];
    uint8_t outUV[32u * 16u];

    struct PicassoSoftIspAeState ae;
    picasso_softisp_init_ae(&ae, 2u);
    const uint32_t startExp = ae.exposureLines;

    /* Dark frame -> exposure increases up to maxExp, then gain increases */
    fill_bayer_raw10(raw, w, h, stride, 3u, 80u, 90u, 85u);
    for (int i = 0; i < 12; ++i) {
        assert(picasso_softisp_raw10_to_nv12(raw, w, h, stride, 3u, 2u, outY, ow, outUV, ow, ow, oh, &ae) == 0);
    }
    assert(ae.avgLuma < 102u);
    assert(ae.exposureLines == ae.maxExp && ae.gainQ8 > 256u);

    /* Bright frame -> gain reduces first, then exposure reduces below startExp */
    fill_bayer_raw10(raw, w, h, stride, 3u, 900u, 950u, 920u);
    for (int i = 0; i < 20; ++i) {
        assert(picasso_softisp_raw10_to_nv12(raw, w, h, stride, 3u, 2u, outY, ow, outUV, ow, ow, oh, &ae) == 0);
    }
    assert(ae.avgLuma > 134u);
    assert(ae.gainQ8 == ae.minGainQ8 && ae.exposureLines < startExp);

    /* Target gray inside [102, 134] deadband -> exposure & gain stay locked */
    picasso_softisp_init_ae(&ae, 0u);
    fill_bayer_raw10(raw, w, h, stride, 0u, 90u, 115u, 95u);
    assert(picasso_softisp_raw10_to_nv12(raw, w, h, stride, 0u, 0u, outY, ow, outUV, ow, ow, oh, &ae) == 0);
    assert(ae.avgLuma >= 102u && ae.avgLuma <= 134u);
    assert(ae.exposureLines == 1200u && ae.gainQ8 == 256u);
}

static void test_sensor_geometries(void) {
    struct {
        uint32_t sensorId, rawW, rawH, rawStride, bayer, outW, outH;
    } cases[3] = {
        {0u, 3280u, 2464u, 4112u, 0u, 1280u, 960u},
        {1u, 2592u, 1940u, 3248u, 2u, 1280u, 960u},
        {2u, 4624u, 3472u, 5792u, 3u, 1920u, 1440u},
    };
    for (int c = 0; c < 3; ++c) {
        const size_t rawSz = (size_t)cases[c].rawStride * cases[c].rawH;
        const size_t ySz = (size_t)cases[c].outW * cases[c].outH;
        const size_t uvSz = (size_t)cases[c].outW * (cases[c].outH / 2u);
        uint8_t *raw = (uint8_t *)malloc(rawSz);
        uint8_t *outY = (uint8_t *)malloc(ySz);
        uint8_t *outUV = (uint8_t *)malloc(uvSz);
        assert(raw && outY && outUV);
        memset(raw, 0x55, rawSz);
        struct PicassoSoftIspAeState ae;
        picasso_softisp_init_ae(&ae, cases[c].sensorId);
        int rc = picasso_softisp_raw10_to_nv12(
            raw, cases[c].rawW, cases[c].rawH, cases[c].rawStride, cases[c].bayer, cases[c].sensorId,
            outY, cases[c].outW, outUV, cases[c].outW, cases[c].outW, cases[c].outH, &ae);
        assert(rc == 0);
        free(raw);
        free(outY);
        free(outUV);
    }

    uint8_t dummy[16] = {0};
    assert(picasso_softisp_raw10_to_nv12(NULL, 64u, 64u, 80u, 0u, 0u, dummy, 32u, dummy, 32u, 32u, 32u, NULL) == -22);
    assert(picasso_softisp_raw10_to_nv12(dummy, 63u, 64u, 80u, 0u, 0u, dummy, 32u, dummy, 32u, 32u, 32u, NULL) == -22);
    assert(picasso_softisp_raw10_to_nv12(dummy, 64u, 64u, 70u, 0u, 0u, dummy, 32u, dummy, 32u, 32u, 32u, NULL) == -22);
}

int main(void) {
    test_raw10_pack_roundtrip();
    test_bayer_colors();
    test_lsc_calibration();
    test_ae_convergence();
    test_sensor_geometries();
    printf("PASS: PicassoSoftISP host tests (all 5 suites passed)\n");
    return 0;
}
