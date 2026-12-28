#ifndef COLOR_CONVERT_H
#define COLOR_CONVERT_H

#include <cstdint>
#include <cstddef>
#include <algorithm>

#if defined(__AVX2__)
#include <immintrin.h>
#endif

namespace color_convert {

inline void rgbx_pixel_bt709(uint8_t r, uint8_t g, uint8_t b, uint8_t &y_out) {
    int y = ((47 * r + 157 * g + 16 * b + 128) >> 8) + 16;
    y_out = static_cast<uint8_t>(std::clamp(y, 16, 235));
}

inline void rgbx_2x2_uv_bt709(int r_avg, int g_avg, int b_avg, uint8_t &u_out, uint8_t &v_out) {
    int u = ((-26 * r_avg - 86 * g_avg + 112 * b_avg + 128) >> 8) + 128;
    int v = ((112 * r_avg - 102 * g_avg - 10 * b_avg + 128) >> 8) + 128;
    u_out = static_cast<uint8_t>(std::clamp(u, 16, 240));
    v_out = static_cast<uint8_t>(std::clamp(v, 16, 240));
}

template <bool IsRGB0>
inline void convert_row_pair_scalar(const uint8_t *s0, const uint8_t *s1,
                                    uint8_t *dy0, uint8_t *dy1,
                                    uint8_t *du, uint8_t *dv,
                                    int x_start, int width) {
    for (int x = x_start; x + 1 < width; x += 2) {
        const uint8_t *p00 = s0 + x * 4;
        const uint8_t *p01 = s0 + (x + 1) * 4;
        const uint8_t *p10 = s1 + x * 4;
        const uint8_t *p11 = s1 + (x + 1) * 4;

        uint8_t r00 = IsRGB0 ? p00[0] : p00[2];
        uint8_t g00 = p00[1];
        uint8_t b00 = IsRGB0 ? p00[2] : p00[0];

        uint8_t r01 = IsRGB0 ? p01[0] : p01[2];
        uint8_t g01 = p01[1];
        uint8_t b01 = IsRGB0 ? p01[2] : p01[0];

        uint8_t r10 = IsRGB0 ? p10[0] : p10[2];
        uint8_t g10 = p10[1];
        uint8_t b10 = IsRGB0 ? p10[2] : p10[0];

        uint8_t r11 = IsRGB0 ? p11[0] : p11[2];
        uint8_t g11 = p11[1];
        uint8_t b11 = IsRGB0 ? p11[2] : p11[0];

        rgbx_pixel_bt709(r00, g00, b00, dy0[x]);
        rgbx_pixel_bt709(r01, g01, b01, dy0[x + 1]);
        rgbx_pixel_bt709(r10, g10, b10, dy1[x]);
        rgbx_pixel_bt709(r11, g11, b11, dy1[x + 1]);

        int r_avg = (r00 + r01 + r10 + r11 + 2) >> 2;
        int g_avg = (g00 + g01 + g10 + g11 + 2) >> 2;
        int b_avg = (b00 + b01 + b10 + b11 + 2) >> 2;
        rgbx_2x2_uv_bt709(r_avg, g_avg, b_avg, du[x >> 1], dv[x >> 1]);
    }
}

template <bool IsRGB0>
inline void rgbx_to_yuv420p_bt709(const uint8_t *src, int src_stride,
                                  uint8_t *y_dst, int y_stride,
                                  uint8_t *u_dst, int u_stride,
                                  uint8_t *v_dst, int v_stride,
                                  int width, int height, bool y_invert) {
#if defined(__AVX2__)
    const __m256i c_yb = _mm256_set1_epi16(16);
    const __m256i c_yg = _mm256_set1_epi16(157);
    const __m256i c_yr = _mm256_set1_epi16(47);
    const __m256i c_y_add = _mm256_set1_epi16((16 << 8) + 128);

    const __m128i c_ub = _mm_set1_epi16(112);
    const __m128i c_ug = _mm_set1_epi16(-86);
    const __m128i c_ur = _mm_set1_epi16(-26);

    const __m128i c_vb = _mm_set1_epi16(-10);
    const __m128i c_vg = _mm_set1_epi16(-102);
    const __m128i c_vr = _mm_set1_epi16(112);

    const __m128i c_128 = _mm_set1_epi16(128);
    const __m256i c_2 = _mm256_set1_epi16(2);
    const __m256i mask_ff = _mm256_set1_epi32(0xFF);
    const __m256i zero = _mm256_setzero_si256();

    auto load_rgb16 = [&](const uint8_t *p, __m256i &r16, __m256i &g16, __m256i &b16) {
        __m256i p0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p));
        __m256i p1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + 32));

        __m256i c0_lo = _mm256_and_si256(p0, mask_ff);
        __m256i c0_hi = _mm256_and_si256(p1, mask_ff);
        __m256i ch0 = _mm256_permute4x64_epi64(_mm256_packus_epi32(c0_lo, c0_hi), 0xD8);

        __m256i g0_lo = _mm256_and_si256(_mm256_srli_epi32(p0, 8), mask_ff);
        __m256i g0_hi = _mm256_and_si256(_mm256_srli_epi32(p1, 8), mask_ff);
        g16 = _mm256_permute4x64_epi64(_mm256_packus_epi32(g0_lo, g0_hi), 0xD8);

        __m256i c2_lo = _mm256_and_si256(_mm256_srli_epi32(p0, 16), mask_ff);
        __m256i c2_hi = _mm256_and_si256(_mm256_srli_epi32(p1, 16), mask_ff);
        __m256i ch2 = _mm256_permute4x64_epi64(_mm256_packus_epi32(c2_lo, c2_hi), 0xD8);

        if constexpr (IsRGB0) {
            r16 = ch0;
            b16 = ch2;
        } else {
            b16 = ch0;
            r16 = ch2;
        }
    };

    const int w16 = width & ~15;

    for (int y = 0; y + 1 < height; y += 2) {
        int sy0 = y_invert ? (height - 1 - y) : y;
        int sy1 = y_invert ? (height - 2 - y) : (y + 1);
        const uint8_t *s0 = src + static_cast<size_t>(sy0) * src_stride;
        const uint8_t *s1 = src + static_cast<size_t>(sy1) * src_stride;
        uint8_t *dy0 = y_dst + static_cast<size_t>(y) * y_stride;
        uint8_t *dy1 = y_dst + static_cast<size_t>(y + 1) * y_stride;
        uint8_t *du = u_dst + static_cast<size_t>(y >> 1) * u_stride;
        uint8_t *dv = v_dst + static_cast<size_t>(y >> 1) * v_stride;

        for (int x = 0; x < w16; x += 16) {
            __m256i r0, g0, b0, r1, g1, b1;
            load_rgb16(s0 + x * 4, r0, g0, b0);
            load_rgb16(s1 + x * 4, r1, g1, b1);

            __m256i y0_16 = _mm256_srli_epi16(
                _mm256_add_epi16(_mm256_add_epi16(_mm256_mullo_epi16(r0, c_yr),
                                                  _mm256_mullo_epi16(g0, c_yg)),
                                 _mm256_add_epi16(_mm256_mullo_epi16(b0, c_yb), c_y_add)), 8);

            __m256i y1_16 = _mm256_srli_epi16(
                _mm256_add_epi16(_mm256_add_epi16(_mm256_mullo_epi16(r1, c_yr),
                                                  _mm256_mullo_epi16(g1, c_yg)),
                                 _mm256_add_epi16(_mm256_mullo_epi16(b1, c_yb), c_y_add)), 8);

            __m256i y0_8 = _mm256_permute4x64_epi64(_mm256_packus_epi16(y0_16, zero), 0xD8);
            __m256i y1_8 = _mm256_permute4x64_epi64(_mm256_packus_epi16(y1_16, zero), 0xD8);
            _mm_storeu_si128(reinterpret_cast<__m128i*>(dy0 + x), _mm256_castsi256_si128(y0_8));
            _mm_storeu_si128(reinterpret_cast<__m128i*>(dy1 + x), _mm256_castsi256_si128(y1_8));

            __m256i r_avg256 = _mm256_srli_epi16(_mm256_add_epi16(_mm256_hadd_epi16(_mm256_add_epi16(r0, r1), zero), c_2), 2);
            __m256i g_avg256 = _mm256_srli_epi16(_mm256_add_epi16(_mm256_hadd_epi16(_mm256_add_epi16(g0, g1), zero), c_2), 2);
            __m256i b_avg256 = _mm256_srli_epi16(_mm256_add_epi16(_mm256_hadd_epi16(_mm256_add_epi16(b0, b1), zero), c_2), 2);

            __m128i r_avg = _mm256_castsi256_si128(_mm256_permute4x64_epi64(r_avg256, 0xD8));
            __m128i g_avg = _mm256_castsi256_si128(_mm256_permute4x64_epi64(g_avg256, 0xD8));
            __m128i b_avg = _mm256_castsi256_si128(_mm256_permute4x64_epi64(b_avg256, 0xD8));

            __m128i u16 = _mm_add_epi16(_mm_srai_epi16(
                _mm_add_epi16(_mm_add_epi16(_mm_mullo_epi16(r_avg, c_ur),
                                            _mm_mullo_epi16(g_avg, c_ug)),
                              _mm_add_epi16(_mm_mullo_epi16(b_avg, c_ub), c_128)), 8), c_128);

            __m128i v16 = _mm_add_epi16(_mm_srai_epi16(
                _mm_add_epi16(_mm_add_epi16(_mm_mullo_epi16(r_avg, c_vr),
                                            _mm_mullo_epi16(g_avg, c_vg)),
                              _mm_add_epi16(_mm_mullo_epi16(b_avg, c_vb), c_128)), 8), c_128);

            __m128i uv8 = _mm_packus_epi16(u16, v16);
            _mm_storel_epi64(reinterpret_cast<__m128i*>(du + (x >> 1)), uv8);
            _mm_storeh_pi(reinterpret_cast<__m64*>(dv + (x >> 1)), _mm_castsi128_ps(uv8));
        }

        if (w16 < width) {
            convert_row_pair_scalar<IsRGB0>(s0, s1, dy0, dy1, du, dv, w16, width);
        }
    }
#else
    for (int y = 0; y + 1 < height; y += 2) {
        int sy0 = y_invert ? (height - 1 - y) : y;
        int sy1 = y_invert ? (height - 2 - y) : (y + 1);
        const uint8_t *s0 = src + static_cast<size_t>(sy0) * src_stride;
        const uint8_t *s1 = src + static_cast<size_t>(sy1) * src_stride;
        uint8_t *dy0 = y_dst + static_cast<size_t>(y) * y_stride;
        uint8_t *dy1 = y_dst + static_cast<size_t>(y + 1) * y_stride;
        uint8_t *du = u_dst + static_cast<size_t>(y >> 1) * u_stride;
        uint8_t *dv = v_dst + static_cast<size_t>(y >> 1) * v_stride;
        convert_row_pair_scalar<IsRGB0>(s0, s1, dy0, dy1, du, dv, 0, width);
    }
#endif
}

}

#endif
