#pragma once
#include <cstdint>
#include <cuda_runtime_api.h>

enum class ColorMatrix : int
{
    BT709 = 0,
    BT601 = 1,
    BT2020 = 2
};

enum class ChromaSiting : int
{
    LEFT = 0,    // MPEG-2 / H.264 / HEVC BT.709 & BT.601 default (x=0, y=0.5)
    TOPLEFT = 1, // BT.2020 HDR10 Type 2 (x=0, y=0)
    CENTER = 2   // MPEG-1 / JPEG (x=0.5, y=0.5)
};

struct ColorConvParams
{
    ColorMatrix matrix = ColorMatrix::BT709;
    bool fullRange = false;
    ChromaSiting chromaSiting = ChromaSiting::LEFT;
};

// Zero-copy GPU input conversions: write directly into CUDA 2D surface (m_srcSurf)
// Eliminates intermediate device staging buffers and cuMemcpy2D D2D copies.
// All input kernels perform chroma-siting-aware bilinear chroma upsampling before YUV->RGB.

// NV12 (8-bit 4:2:0) -> RGBA8 surface (CU_AD_FORMAT_UNSIGNED_INT8 x4)
void launch_nv12_to_rgba8_surf(const uint8_t *d_y, int pitchY,
                                const uint8_t *d_uv, int pitchUV,
                                cudaSurfaceObject_t dstSurf,
                                int w, int h,
                                ColorConvParams params,
                                cudaStream_t stream);

// P010 (10-bit 4:2:0) -> RGBA8 surface (CU_AD_FORMAT_UNSIGNED_INT8 x4)
// Single-pass 10-bit YUV -> float RGB -> 4x4 Bayer dithered 8-bit RGBA (for TrueHDR on 10-bit SDR)
void launch_p010_to_rgba8_surf(const uint8_t *d_y, int pitchY,
                                const uint8_t *d_uv, int pitchUV,
                                cudaSurfaceObject_t dstSurf,
                                int w, int h,
                                ColorConvParams params,
                                cudaStream_t stream);

// P010 (10-bit 4:2:0) -> R10G10B10A2 surface (CU_AD_FORMAT_UNORM_INT_101010_2)
void launch_p010_to_rgb10_surf(const uint8_t *d_y, int pitchY,
                                const uint8_t *d_uv, int pitchUV,
                                cudaSurfaceObject_t dstSurf,
                                int w, int h,
                                ColorConvParams params,
                                cudaStream_t stream);

// NV12 (8-bit 4:2:0) -> R10G10B10A2 surface (CU_AD_FORMAT_UNORM_INT_101010_2)
// Supports 8-bit HDR (e.g. 8-bit HLG/PQ) without pixel-format corruption.
void launch_nv12_to_rgb10_surf(const uint8_t *d_y, int pitchY,
                                const uint8_t *d_uv, int pitchUV,
                                cudaSurfaceObject_t dstSurf,
                                int w, int h,
                                ColorConvParams params,
                                cudaStream_t stream);

// Zero-copy GPU output conversions: read directly from CUDA 2D texture (m_dstTex) via hardware tex2D<float4>.
// Works transparently for both CU_AD_FORMAT_UNSIGNED_INT8 x4 and CU_AD_FORMAT_UNORM_INT_101010_2.
// Performs chroma-siting-aware downsampling (LEFT 3x2, TOPLEFT 3x3, CENTER 2x2).

// Texture (RGBA8 or R10G10B10A2 normalized float4) -> P010 (10-bit 4:2:0)
void launch_tex_to_p010(cudaTextureObject_t srcTex,
                        uint8_t *outY, int pitchY,
                        uint8_t *outUV, int pitchUV,
                        int w, int h,
                        ColorConvParams params,
                        cudaStream_t stream);

// Texture (RGBA8 or R10G10B10A2 normalized float4) -> NV12 (8-bit 4:2:0, 4x4 Bayer dithered)
void launch_tex_to_nv12(cudaTextureObject_t srcTex,
                        uint8_t *outY, int pitchY,
                        uint8_t *outUV, int pitchUV,
                        int w, int h,
                        ColorConvParams params,
                        cudaStream_t stream);

// Direct YUV bit-depth conversions for lossless/fast bypass mode (no RGB roundtrip)

// P010 (10-bit 4:2:0) -> NV12 (8-bit 4:2:0) with 4x4 Bayer dithering (no truncation bias)
void launch_p010_to_nv12(const uint8_t *d_yIn, int pitchYIn,
                         const uint8_t *d_uvIn, int pitchUVIn,
                         uint8_t *d_yOut, int pitchYOut,
                         uint8_t *d_uvOut, int pitchUVOut,
                         int w, int h,
                         cudaStream_t stream);

// NV12 (8-bit 4:2:0) -> P010 (10-bit 4:2:0) exact bit expansion
void launch_nv12_to_p010(const uint8_t *d_yIn, int pitchYIn,
                         const uint8_t *d_uvIn, int pitchUVIn,
                         uint8_t *d_yOut, int pitchYOut,
                         uint8_t *d_uvOut, int pitchUVOut,
                         int w, int h,
                         bool fullRange,
                         cudaStream_t stream);
