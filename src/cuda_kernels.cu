#include "cuda_kernels.h"
#include <cuda_runtime.h>
#include <math.h>

static __device__ __forceinline__ float clampf(float x, float a, float b)
{
    return x < a ? a : (x > b ? b : x);
}

static __device__ __forceinline__ int clampi(int x, int a, int b)
{
    return x < a ? a : (x > b ? b : x);
}

// Pure-ALU 4x4 ordered Bayer dithering offset with zero mean in [-15/32, +15/32].
static __device__ __forceinline__ float bayer4x4(int x, int y)
{
    int x0 = x & 1;
    int y0 = y & 1;
    int x1 = (x >> 1) & 1;
    int y1 = (y >> 1) & 1;
    int v = (((x0 ^ y0) << 3) | (y0 << 2) | ((x1 ^ y1) << 1) | y1);
    return ((float)v + 0.5f) * (1.0f / 16.0f) - 0.5f;
}

static __device__ __forceinline__ void get_luma_coeffs(ColorMatrix matrix, float &Kr, float &Kb, float &Kg)
{
    if (matrix == ColorMatrix::BT2020)
    {
        Kr = 0.2627f;
        Kb = 0.0593f;
    }
    else if (matrix == ColorMatrix::BT601)
    {
        Kr = 0.2990f;
        Kb = 0.1140f;
    }
    else // BT709
    {
        Kr = 0.2126f;
        Kb = 0.0722f;
    }
    Kg = 1.0f - Kr - Kb;
}

static __device__ __forceinline__ void yuv_to_rgb(float Yp, float Uc, float Vc, ColorMatrix matrix,
                                                  float &R, float &G, float &B)
{
    if (matrix == ColorMatrix::BT2020)
    {
        // ITU-R BT.2020 NCL: Kr=0.2627, Kb=0.0593, Kg=0.6780
        R = Yp + 1.4746f * Vc;
        G = Yp - 0.16455313f * Uc - 0.57135313f * Vc;
        B = Yp + 1.8814f * Uc;
    }
    else if (matrix == ColorMatrix::BT601)
    {
        // ITU-R BT.601 (SMPTE170M / BT470BG): Kr=0.299, Kb=0.114, Kg=0.587
        R = Yp + 1.402f * Vc;
        G = Yp - 0.34413629f * Uc - 0.71413629f * Vc;
        B = Yp + 1.772f * Uc;
    }
    else
    {
        // ITU-R BT.709: Kr=0.2126, Kb=0.0722, Kg=0.7152
        R = Yp + 1.5748f * Vc;
        G = Yp - 0.18732427f * Uc - 0.46812427f * Vc;
        B = Yp + 1.8556f * Uc;
    }
}

static __device__ __forceinline__ void rgb_to_yuv_pixel(const float4 &px, float Kr, float Kg, float Kb,
                                                        float invOneMinusKb, float invOneMinusKr,
                                                        float &Yp, float &Cb, float &Cr)
{
    Yp = Kr * px.x + Kg * px.y + Kb * px.z;
    Cb = 0.5f * (px.z - Yp) * invOneMinusKb;
    Cr = 0.5f * (px.x - Yp) * invOneMinusKr;
}

static __device__ __forceinline__ void rgb_to_cbcr_only(const float4 &px, float Kr, float Kg, float Kb,
                                                        float invOneMinusKb, float invOneMinusKr,
                                                        float &Cb, float &Cr)
{
    float Yp = Kr * px.x + Kg * px.y + Kb * px.z;
    Cb = 0.5f * (px.z - Yp) * invOneMinusKb;
    Cr = 0.5f * (px.x - Yp) * invOneMinusKr;
}

static __device__ __forceinline__ void compute_chroma_coords(int x, int y, ChromaSiting siting,
                                                             float &u_coord, float &v_coord)
{
    if (siting == ChromaSiting::TOPLEFT)
    {
        u_coord = 0.5f * (float)x;
        v_coord = 0.5f * (float)y;
    }
    else if (siting == ChromaSiting::CENTER)
    {
        u_coord = 0.5f * (float)x - 0.25f;
        v_coord = 0.5f * (float)y - 0.25f;
    }
    else // ChromaSiting::LEFT
    {
        u_coord = 0.5f * (float)x;
        v_coord = 0.5f * (float)y - 0.25f;
    }
}

// Bilinear chroma sample from interleaved NV12 UV plane (uchar2 per chroma sample)
static __device__ __forceinline__ void sample_nv12_uv_bilinear(
    const uint8_t *__restrict__ d_uv, int pitchUV,
    int x, int y, int w, int h, ChromaSiting siting,
    float &U, float &V)
{
    int cw = (w >> 1) > 0 ? (w >> 1) : 1;
    int ch = (h >> 1) > 0 ? (h >> 1) : 1;
    float uc, vc;
    compute_chroma_coords(x, y, siting, uc, vc);

    int x0 = (int)floorf(uc);
    int y0 = (int)floorf(vc);
    float fx = uc - (float)x0;
    float fy = vc - (float)y0;

    int cx0 = clampi(x0, 0, cw - 1);
    int cx1 = clampi(x0 + 1, 0, cw - 1);
    int cy0 = clampi(y0, 0, ch - 1);
    int cy1 = clampi(y0 + 1, 0, ch - 1);

    const uchar2 *row0 = (const uchar2 *)(d_uv + (size_t)cy0 * pitchUV);
    const uchar2 *row1 = (const uchar2 *)(d_uv + (size_t)cy1 * pitchUV);

    uchar2 s00 = row0[cx0];
    uchar2 s10 = row0[cx1];
    uchar2 s01 = row1[cx0];
    uchar2 s11 = row1[cx1];

    float w00 = (1.0f - fx) * (1.0f - fy);
    float w10 = fx * (1.0f - fy);
    float w01 = (1.0f - fx) * fy;
    float w11 = fx * fy;

    U = w00 * (float)s00.x + w10 * (float)s10.x + w01 * (float)s01.x + w11 * (float)s11.x;
    V = w00 * (float)s00.y + w10 * (float)s10.y + w01 * (float)s01.y + w11 * (float)s11.y;
}

// Bilinear chroma sample from interleaved P010 UV plane (ushort2 per chroma sample, 10-bit in upper bits)
static __device__ __forceinline__ void sample_p010_uv_bilinear(
    const uint8_t *__restrict__ d_uv, int pitchUV,
    int x, int y, int w, int h, ChromaSiting siting,
    float &U10, float &V10)
{
    int cw = (w >> 1) > 0 ? (w >> 1) : 1;
    int ch = (h >> 1) > 0 ? (h >> 1) : 1;
    float uc, vc;
    compute_chroma_coords(x, y, siting, uc, vc);

    int x0 = (int)floorf(uc);
    int y0 = (int)floorf(vc);
    float fx = uc - (float)x0;
    float fy = vc - (float)y0;

    int cx0 = clampi(x0, 0, cw - 1);
    int cx1 = clampi(x0 + 1, 0, cw - 1);
    int cy0 = clampi(y0, 0, ch - 1);
    int cy1 = clampi(y0 + 1, 0, ch - 1);

    const ushort2 *row0 = (const ushort2 *)(d_uv + (size_t)cy0 * pitchUV);
    const ushort2 *row1 = (const ushort2 *)(d_uv + (size_t)cy1 * pitchUV);

    ushort2 s00 = row0[cx0];
    ushort2 s10 = row0[cx1];
    ushort2 s01 = row1[cx0];
    ushort2 s11 = row1[cx1];

    float w00 = (1.0f - fx) * (1.0f - fy);
    float w10 = fx * (1.0f - fy);
    float w01 = (1.0f - fx) * fy;
    float w11 = fx * fy;

    U10 = w00 * (float)(s00.x >> 6) + w10 * (float)(s10.x >> 6) +
          w01 * (float)(s01.x >> 6) + w11 * (float)(s11.x >> 6);
    V10 = w00 * (float)(s00.y >> 6) + w10 * (float)(s10.y >> 6) +
          w01 * (float)(s01.y >> 6) + w11 * (float)(s11.y >> 6);
}

static __device__ __forceinline__ void normalize_yuv8(float Y, float U, float V, bool fullRange,
                                                      float &Yp, float &Uc, float &Vc)
{
    if (fullRange)
    {
        Yp = Y * (1.0f / 255.0f);
        Uc = (U - 128.0f) * (1.0f / 255.0f);
        Vc = (V - 128.0f) * (1.0f / 255.0f);
    }
    else
    {
        Yp = (Y - 16.0f) * (1.0f / 219.0f);
        Uc = (U - 128.0f) * (1.0f / 224.0f);
        Vc = (V - 128.0f) * (1.0f / 224.0f);
    }
}

static __device__ __forceinline__ void normalize_yuv10(float Y10, float U10, float V10, bool fullRange,
                                                       float &Yp, float &Uc, float &Vc)
{
    if (fullRange)
    {
        Yp = Y10 * (1.0f / 1023.0f);
        Uc = (U10 - 512.0f) * (1.0f / 1023.0f);
        Vc = (V10 - 512.0f) * (1.0f / 1023.0f);
    }
    else
    {
        Yp = (Y10 - 64.0f) * (1.0f / 876.0f);
        Uc = (U10 - 512.0f) * (1.0f / 896.0f);
        Vc = (V10 - 512.0f) * (1.0f / 896.0f);
    }
}

// ============================================================================
// Input Kernels: YUV (NV12 / P010) -> CUDA Surface (RGBA8 / R10G10B10A2)
// ============================================================================

__global__ void k_nv12_to_rgba8_surf(const uint8_t *__restrict__ d_y, int pitchY,
                                     const uint8_t *__restrict__ d_uv, int pitchUV,
                                     cudaSurfaceObject_t dstSurf,
                                     int w, int h, ColorConvParams params)
{
    int x = blockIdx.x * blockDim.x + threadIdx.x;
    int y = blockIdx.y * blockDim.y + threadIdx.y;
    if (x >= w || y >= h)
        return;

    float Y = (float)d_y[(size_t)y * pitchY + x];
    float U, V;
    sample_nv12_uv_bilinear(d_uv, pitchUV, x, y, w, h, params.chromaSiting, U, V);

    float Yp, Uc, Vc;
    normalize_yuv8(Y, U, V, params.fullRange, Yp, Uc, Vc);

    float R, G, B;
    yuv_to_rgb(Yp, Uc, Vc, params.matrix, R, G, B);
    R = clampf(R, 0.0f, 1.0f);
    G = clampf(G, 0.0f, 1.0f);
    B = clampf(B, 0.0f, 1.0f);

    // Keep 8-bit NV12 -> RGBA8 clean (no synthetic dither pattern) before RTX VSR inference
    uchar4 out;
    out.x = (uint8_t)clampi((int)lrintf(R * 255.0f), 0, 255);
    out.y = (uint8_t)clampi((int)lrintf(G * 255.0f), 0, 255);
    out.z = (uint8_t)clampi((int)lrintf(B * 255.0f), 0, 255);
    out.w = 255;

    surf2Dwrite(out, dstSurf, x * (int)sizeof(uchar4), y);
}

__global__ void k_p010_to_rgba8_surf(const uint8_t *__restrict__ d_y, int pitchY,
                                     const uint8_t *__restrict__ d_uv, int pitchUV,
                                     cudaSurfaceObject_t dstSurf,
                                     int w, int h, ColorConvParams params)
{
    int x = blockIdx.x * blockDim.x + threadIdx.x;
    int y = blockIdx.y * blockDim.y + threadIdx.y;
    if (x >= w || y >= h)
        return;

    const uint16_t *yRow = (const uint16_t *)(d_y + (size_t)y * pitchY);
    float Y10 = (float)(yRow[x] >> 6);
    float U10, V10;
    sample_p010_uv_bilinear(d_uv, pitchUV, x, y, w, h, params.chromaSiting, U10, V10);

    float Yp, Uc, Vc;
    normalize_yuv10(Y10, U10, V10, params.fullRange, Yp, Uc, Vc);

    float R, G, B;
    yuv_to_rgb(Yp, Uc, Vc, params.matrix, R, G, B);
    R = clampf(R, 0.0f, 1.0f);
    G = clampf(G, 0.0f, 1.0f);
    B = clampf(B, 0.0f, 1.0f);

    // Preserve 10-bit tonal smoothness when quantizing to 8-bit SDR surface for TrueHDR
    // Keep 8-bit NV12 -> RGBA8 clean (no synthetic dither pattern) before RTX VSR inference
    uchar4 out;
    out.x = (uint8_t)clampi((int)lrintf(R * 255.0f), 0, 255);
    out.y = (uint8_t)clampi((int)lrintf(G * 255.0f), 0, 255);
    out.z = (uint8_t)clampi((int)lrintf(B * 255.0f), 0, 255);
    out.w = 255;

    surf2Dwrite(out, dstSurf, x * (int)sizeof(uchar4), y);
}

__global__ void k_p010_to_rgb10_surf(const uint8_t *__restrict__ d_y, int pitchY,
                                     const uint8_t *__restrict__ d_uv, int pitchUV,
                                     cudaSurfaceObject_t dstSurf,
                                     int w, int h, ColorConvParams params)
{
    int x = blockIdx.x * blockDim.x + threadIdx.x;
    int y = blockIdx.y * blockDim.y + threadIdx.y;
    if (x >= w || y >= h)
        return;

    const uint16_t *yRow = (const uint16_t *)(d_y + (size_t)y * pitchY);
    float Y10 = (float)(yRow[x] >> 6);
    float U10, V10;
    sample_p010_uv_bilinear(d_uv, pitchUV, x, y, w, h, params.chromaSiting, U10, V10);

    float Yp, Uc, Vc;
    normalize_yuv10(Y10, U10, V10, params.fullRange, Yp, Uc, Vc);

    float R, G, B;
    yuv_to_rgb(Yp, Uc, Vc, params.matrix, R, G, B);
    R = clampf(R, 0.0f, 1.0f);
    G = clampf(G, 0.0f, 1.0f);
    B = clampf(B, 0.0f, 1.0f);

    unsigned int r10 = (unsigned int)clampi((int)lrintf(R * 1023.0f), 0, 1023);
    unsigned int g10 = (unsigned int)clampi((int)lrintf(G * 1023.0f), 0, 1023);
    unsigned int b10 = (unsigned int)clampi((int)lrintf(B * 1023.0f), 0, 1023);
    // R10G10B10A2 (X2BGR10LE): bits 0..9 R, 10..19 G, 20..29 B, 30..31 A=3
    unsigned int packed = r10 | (g10 << 10) | (b10 << 20) | (3u << 30);

    surf2Dwrite(packed, dstSurf, x * (int)sizeof(unsigned int), y);
}

__global__ void k_nv12_to_rgb10_surf(const uint8_t *__restrict__ d_y, int pitchY,
                                     const uint8_t *__restrict__ d_uv, int pitchUV,
                                     cudaSurfaceObject_t dstSurf,
                                     int w, int h, ColorConvParams params)
{
    int x = blockIdx.x * blockDim.x + threadIdx.x;
    int y = blockIdx.y * blockDim.y + threadIdx.y;
    if (x >= w || y >= h)
        return;

    float Y = (float)d_y[(size_t)y * pitchY + x];
    float U, V;
    sample_nv12_uv_bilinear(d_uv, pitchUV, x, y, w, h, params.chromaSiting, U, V);

    float Yp, Uc, Vc;
    normalize_yuv8(Y, U, V, params.fullRange, Yp, Uc, Vc);

    float R, G, B;
    yuv_to_rgb(Yp, Uc, Vc, params.matrix, R, G, B);
    R = clampf(R, 0.0f, 1.0f);
    G = clampf(G, 0.0f, 1.0f);
    B = clampf(B, 0.0f, 1.0f);

    unsigned int r10 = (unsigned int)clampi((int)lrintf(R * 1023.0f), 0, 1023);
    unsigned int g10 = (unsigned int)clampi((int)lrintf(G * 1023.0f), 0, 1023);
    unsigned int b10 = (unsigned int)clampi((int)lrintf(B * 1023.0f), 0, 1023);
    unsigned int packed = r10 | (g10 << 10) | (b10 << 20) | (3u << 30);

    surf2Dwrite(packed, dstSurf, x * (int)sizeof(unsigned int), y);
}

// ============================================================================
// Output Kernels: CUDA Texture (RGBA8 / R10G10B10A2) -> YUV (P010 / NV12)
// ============================================================================

static __device__ __forceinline__ void downsample_chroma_from_tex(
    cudaTextureObject_t srcTex, int x, int y, ChromaSiting siting,
    float Kr, float Kg, float Kb, float invOneMinusKb, float invOneMinusKr,
    float cb00, float cr00, float cb10, float cr10,
    float cb01, float cr01, float cb11, float cr11,
    float &outCb, float &outCr)
{
    if (siting == ChromaSiting::CENTER)
    {
        outCb = 0.25f * (cb00 + cb10 + cb01 + cb11);
        outCr = 0.25f * (cr00 + cr10 + cr01 + cr11);
    }
    else if (siting == ChromaSiting::TOPLEFT)
    {
        // Separable 3x3 [1, 2, 1] / 4 centered at (x, y) - exact Type 2 HDR10 siting
        float cbm1m1, crm1m1, cb0m1, cr0m1, cb1m1, cr1m1;
        float cbm10, crm10, cbm11, crm11;

        rgb_to_cbcr_only(tex2D<float4>(srcTex, (float)x - 0.5f, (float)y - 0.5f),
                         Kr, Kg, Kb, invOneMinusKb, invOneMinusKr, cbm1m1, crm1m1);
        rgb_to_cbcr_only(tex2D<float4>(srcTex, (float)x + 0.5f, (float)y - 0.5f),
                         Kr, Kg, Kb, invOneMinusKb, invOneMinusKr, cb0m1, cr0m1);
        rgb_to_cbcr_only(tex2D<float4>(srcTex, (float)x + 1.5f, (float)y - 0.5f),
                         Kr, Kg, Kb, invOneMinusKb, invOneMinusKr, cb1m1, cr1m1);
        rgb_to_cbcr_only(tex2D<float4>(srcTex, (float)x - 0.5f, (float)y + 0.5f),
                         Kr, Kg, Kb, invOneMinusKb, invOneMinusKr, cbm10, crm10);
        rgb_to_cbcr_only(tex2D<float4>(srcTex, (float)x - 0.5f, (float)y + 1.5f),
                         Kr, Kg, Kb, invOneMinusKb, invOneMinusKr, cbm11, crm11);

        float rowTopCb = 0.25f * cbm1m1 + 0.5f * cb0m1 + 0.25f * cb1m1;
        float rowMidCb = 0.25f * cbm10  + 0.5f * cb00  + 0.25f * cb10;
        float rowBotCb = 0.25f * cbm11  + 0.5f * cb01  + 0.25f * cb11;

        float rowTopCr = 0.25f * crm1m1 + 0.5f * cr0m1 + 0.25f * cr1m1;
        float rowMidCr = 0.25f * crm10  + 0.5f * cr00  + 0.25f * cr10;
        float rowBotCr = 0.25f * crm11  + 0.5f * cr01  + 0.25f * cr11;

        outCb = 0.25f * rowTopCb + 0.5f * rowMidCb + 0.25f * rowBotCb;
        outCr = 0.25f * rowTopCr + 0.5f * rowMidCr + 0.25f * rowBotCr;
    }
    else // ChromaSiting::LEFT
    {
        // Horizontal [1, 2, 1]/4 centered at x, vertical [1, 1]/2 across (y, y+1)
        float cbm10, crm10, cbm11, crm11;
        rgb_to_cbcr_only(tex2D<float4>(srcTex, (float)x - 0.5f, (float)y + 0.5f),
                         Kr, Kg, Kb, invOneMinusKb, invOneMinusKr, cbm10, crm10);
        rgb_to_cbcr_only(tex2D<float4>(srcTex, (float)x - 0.5f, (float)y + 1.5f),
                         Kr, Kg, Kb, invOneMinusKb, invOneMinusKr, cbm11, crm11);

        outCb = 0.125f * (cbm10 + cb10 + cbm11 + cb11) + 0.25f * (cb00 + cb01);
        outCr = 0.125f * (crm10 + cr10 + crm11 + cr11) + 0.25f * (cr00 + cr01);
    }
}

static __device__ __forceinline__ uint16_t quantize_y10(float Y, bool fullRange)
{
    if (fullRange)
    {
        int vi = (int)lrintf(Y * 1023.0f);
        return (uint16_t)(clampi(vi, 0, 1023) << 6);
    }
    int vi = (int)lrintf(64.0f + Y * 876.0f);
    return (uint16_t)(clampi(vi, 64, 940) << 6);
}

static __device__ __forceinline__ uint16_t quantize_c10(float C, bool fullRange)
{
    if (fullRange)
    {
        int vi = (int)lrintf(512.0f + C * 1023.0f);
        return (uint16_t)(clampi(vi, 0, 1023) << 6);
    }
    int vi = (int)lrintf(512.0f + C * 896.0f);
    return (uint16_t)(clampi(vi, 64, 960) << 6);
}

static __device__ __forceinline__ uint8_t quantize_y8(float Y, int px, int py, bool fullRange)
{
    float d = bayer4x4(px, py);
    if (fullRange)
    {
        int vi = (int)lrintf(Y * 255.0f + d);
        return (uint8_t)clampi(vi, 0, 255);
    }
    int vi = (int)lrintf(16.0f + Y * 219.0f + d);
    return (uint8_t)clampi(vi, 16, 235);
}

static __device__ __forceinline__ uint8_t quantize_c8(float C, float d, bool fullRange)
{
    if (fullRange)
    {
        int vi = (int)lrintf(128.0f + C * 255.0f + d);
        return (uint8_t)clampi(vi, 0, 255);
    }
    int vi = (int)lrintf(128.0f + C * 224.0f + d);
    return (uint8_t)clampi(vi, 16, 240);
}

__global__ void k_tex_to_p010(cudaTextureObject_t srcTex,
                              uint8_t *__restrict__ outY, int pitchY,
                              uint8_t *__restrict__ outUV, int pitchUV,
                              int w, int h, ColorConvParams params)
{
    int ux = blockIdx.x * blockDim.x + threadIdx.x;
    int uy = blockIdx.y * blockDim.y + threadIdx.y;
    int x = ux << 1;
    int y = uy << 1;
    if (x + 1 >= w || y + 1 >= h)
        return;

    float Kr, Kb, Kg;
    get_luma_coeffs(params.matrix, Kr, Kb, Kg);
    float invOneMinusKb = 1.0f / (1.0f - Kb);
    float invOneMinusKr = 1.0f / (1.0f - Kr);

    float4 p00 = tex2D<float4>(srcTex, (float)x + 0.5f, (float)y + 0.5f);
    float4 p10 = tex2D<float4>(srcTex, (float)x + 1.5f, (float)y + 0.5f);
    float4 p01 = tex2D<float4>(srcTex, (float)x + 0.5f, (float)y + 1.5f);
    float4 p11 = tex2D<float4>(srcTex, (float)x + 1.5f, (float)y + 1.5f);

    float y00, cb00, cr00;
    float y10, cb10, cr10;
    float y01, cb01, cr01;
    float y11, cb11, cr11;
    rgb_to_yuv_pixel(p00, Kr, Kg, Kb, invOneMinusKb, invOneMinusKr, y00, cb00, cr00);
    rgb_to_yuv_pixel(p10, Kr, Kg, Kb, invOneMinusKb, invOneMinusKr, y10, cb10, cr10);
    rgb_to_yuv_pixel(p01, Kr, Kg, Kb, invOneMinusKb, invOneMinusKr, y01, cb01, cr01);
    rgb_to_yuv_pixel(p11, Kr, Kg, Kb, invOneMinusKb, invOneMinusKr, y11, cb11, cr11);

    float avgCb, avgCr;
    downsample_chroma_from_tex(srcTex, x, y, params.chromaSiting,
                               Kr, Kg, Kb, invOneMinusKb, invOneMinusKr,
                               cb00, cr00, cb10, cr10, cb01, cr01, cb11, cr11,
                               avgCb, avgCr);

    // Vectorized 32-bit stores for Y pairs and UV pair
    ushort2 *yRow0 = (ushort2 *)(outY + (size_t)y * pitchY);
    ushort2 *yRow1 = (ushort2 *)(outY + (size_t)(y + 1) * pitchY);
    yRow0[ux] = make_ushort2(quantize_y10(y00, params.fullRange), quantize_y10(y10, params.fullRange));
    yRow1[ux] = make_ushort2(quantize_y10(y01, params.fullRange), quantize_y10(y11, params.fullRange));

    ushort2 *uvRow = (ushort2 *)(outUV + (size_t)uy * pitchUV);
    uvRow[ux] = make_ushort2(quantize_c10(avgCb, params.fullRange), quantize_c10(avgCr, params.fullRange));
}

__global__ void k_tex_to_nv12(cudaTextureObject_t srcTex,
                              uint8_t *__restrict__ outY, int pitchY,
                              uint8_t *__restrict__ outUV, int pitchUV,
                              int w, int h, ColorConvParams params)
{
    int ux = blockIdx.x * blockDim.x + threadIdx.x;
    int uy = blockIdx.y * blockDim.y + threadIdx.y;
    int x = ux << 1;
    int y = uy << 1;
    if (x + 1 >= w || y + 1 >= h)
        return;

    float Kr, Kb, Kg;
    get_luma_coeffs(params.matrix, Kr, Kb, Kg);
    float invOneMinusKb = 1.0f / (1.0f - Kb);
    float invOneMinusKr = 1.0f / (1.0f - Kr);

    float4 p00 = tex2D<float4>(srcTex, (float)x + 0.5f, (float)y + 0.5f);
    float4 p10 = tex2D<float4>(srcTex, (float)x + 1.5f, (float)y + 0.5f);
    float4 p01 = tex2D<float4>(srcTex, (float)x + 0.5f, (float)y + 1.5f);
    float4 p11 = tex2D<float4>(srcTex, (float)x + 1.5f, (float)y + 1.5f);

    float y00, cb00, cr00;
    float y10, cb10, cr10;
    float y01, cb01, cr01;
    float y11, cb11, cr11;
    rgb_to_yuv_pixel(p00, Kr, Kg, Kb, invOneMinusKb, invOneMinusKr, y00, cb00, cr00);
    rgb_to_yuv_pixel(p10, Kr, Kg, Kb, invOneMinusKb, invOneMinusKr, y10, cb10, cr10);
    rgb_to_yuv_pixel(p01, Kr, Kg, Kb, invOneMinusKb, invOneMinusKr, y01, cb01, cr01);
    rgb_to_yuv_pixel(p11, Kr, Kg, Kb, invOneMinusKb, invOneMinusKr, y11, cb11, cr11);

    float avgCb, avgCr;
    downsample_chroma_from_tex(srcTex, x, y, params.chromaSiting,
                               Kr, Kg, Kb, invOneMinusKb, invOneMinusKr,
                               cb00, cr00, cb10, cr10, cb01, cr01, cb11, cr11,
                               avgCb, avgCr);

    uchar2 *yRow0 = (uchar2 *)(outY + (size_t)y * pitchY);
    uchar2 *yRow1 = (uchar2 *)(outY + (size_t)(y + 1) * pitchY);
    yRow0[ux] = make_uchar2(quantize_y8(y00, x, y, params.fullRange), quantize_y8(y10, x + 1, y, params.fullRange));
    yRow1[ux] = make_uchar2(quantize_y8(y01, x, y + 1, params.fullRange), quantize_y8(y11, x + 1, y + 1, params.fullRange));

    float dc = bayer4x4(ux, uy);
    uchar2 *uvRow = (uchar2 *)(outUV + (size_t)uy * pitchUV);
    uvRow[ux] = make_uchar2(quantize_c8(avgCb, dc, params.fullRange), quantize_c8(avgCr, dc, params.fullRange));
}

// ============================================================================
// Direct YUV Bit-Depth Conversion Kernels (Bypass Mode)
// ============================================================================

__global__ void k_p010_to_nv12(const uint8_t *__restrict__ d_yIn, int pitchYIn,
                               const uint8_t *__restrict__ d_uvIn, int pitchUVIn,
                               uint8_t *__restrict__ d_yOut, int pitchYOut,
                               uint8_t *__restrict__ d_uvOut, int pitchUVOut,
                               int w, int h)
{
    int x = blockIdx.x * blockDim.x + threadIdx.x;
    int y = blockIdx.y * blockDim.y + threadIdx.y;

    if (x < w && y < h)
    {
        const uint16_t *yInRow = (const uint16_t *)(d_yIn + (size_t)y * pitchYIn);
        float y8f = (float)(yInRow[x] >> 6) * 0.25f + bayer4x4(x, y);
        d_yOut[(size_t)y * pitchYOut + x] = (uint8_t)clampi((int)lrintf(y8f), 0, 255);
    }

    // Both x and y must be even so each chroma sample is processed exactly once (fixes race/2x write)
    if ((x & 1) == 0 && (y & 1) == 0)
    {
        int ux = x >> 1;
        int uy = y >> 1;
        if (ux < (w >> 1) && uy < (h >> 1))
        {
            const ushort2 *uvInRow = (const ushort2 *)(d_uvIn + (size_t)uy * pitchUVIn);
            ushort2 uv16 = uvInRow[ux];
            float d = bayer4x4(ux, uy);
            uint8_t u8 = (uint8_t)clampi((int)lrintf((float)(uv16.x >> 6) * 0.25f + d), 0, 255);
            uint8_t v8 = (uint8_t)clampi((int)lrintf((float)(uv16.y >> 6) * 0.25f + d), 0, 255);
            uchar2 *uvOutRow = (uchar2 *)(d_uvOut + (size_t)uy * pitchUVOut);
            uvOutRow[ux] = make_uchar2(u8, v8);
        }
    }
}

__global__ void k_nv12_to_p010(const uint8_t *__restrict__ d_yIn, int pitchYIn,
                               const uint8_t *__restrict__ d_uvIn, int pitchUVIn,
                               uint8_t *__restrict__ d_yOut, int pitchYOut,
                               uint8_t *__restrict__ d_uvOut, int pitchUVOut,
                               int w, int h, bool fullRange)
{
    int x = blockIdx.x * blockDim.x + threadIdx.x;
    int y = blockIdx.y * blockDim.y + threadIdx.y;

    if (x < w && y < h)
    {
        uint32_t y8 = d_yIn[(size_t)y * pitchYIn + x];
        uint16_t y16 = fullRange
                           ? (uint16_t)(((y8 * 1023u + 127u) / 255u) << 6)
                           : (uint16_t)(y8 << 8);
        ((uint16_t *)(d_yOut + (size_t)y * pitchYOut))[x] = y16;
    }

    if ((x & 1) == 0 && (y & 1) == 0)
    {
        int ux = x >> 1;
        int uy = y >> 1;
        if (ux < (w >> 1) && uy < (h >> 1))
        {
            uchar2 uv8 = ((const uchar2 *)(d_uvIn + (size_t)uy * pitchUVIn))[ux];
            uint16_t u16, v16;
            if (fullRange)
            {
                u16 = (uint16_t)((((uint32_t)uv8.x * 1023u + 127u) / 255u) << 6);
                v16 = (uint16_t)((((uint32_t)uv8.y * 1023u + 127u) / 255u) << 6);
            }
            else
            {
                u16 = (uint16_t)((uint32_t)uv8.x << 8);
                v16 = (uint16_t)((uint32_t)uv8.y << 8);
            }
            ((ushort2 *)(d_uvOut + (size_t)uy * pitchUVOut))[ux] = make_ushort2(u16, v16);
        }
    }
}

// ============================================================================
// Launch Wrappers
// ============================================================================

void launch_nv12_to_rgba8_surf(const uint8_t *d_y, int pitchY,
                                const uint8_t *d_uv, int pitchUV,
                                cudaSurfaceObject_t dstSurf,
                                int w, int h,
                                ColorConvParams params,
                                cudaStream_t stream)
{
    dim3 block(32, 16);
    dim3 grid((w + block.x - 1) / block.x, (h + block.y - 1) / block.y);
    k_nv12_to_rgba8_surf<<<grid, block, 0, stream>>>(d_y, pitchY, d_uv, pitchUV, dstSurf, w, h, params);
}

void launch_p010_to_rgba8_surf(const uint8_t *d_y, int pitchY,
                                const uint8_t *d_uv, int pitchUV,
                                cudaSurfaceObject_t dstSurf,
                                int w, int h,
                                ColorConvParams params,
                                cudaStream_t stream)
{
    dim3 block(32, 16);
    dim3 grid((w + block.x - 1) / block.x, (h + block.y - 1) / block.y);
    k_p010_to_rgba8_surf<<<grid, block, 0, stream>>>(d_y, pitchY, d_uv, pitchUV, dstSurf, w, h, params);
}

void launch_p010_to_rgb10_surf(const uint8_t *d_y, int pitchY,
                                const uint8_t *d_uv, int pitchUV,
                                cudaSurfaceObject_t dstSurf,
                                int w, int h,
                                ColorConvParams params,
                                cudaStream_t stream)
{
    dim3 block(32, 16);
    dim3 grid((w + block.x - 1) / block.x, (h + block.y - 1) / block.y);
    k_p010_to_rgb10_surf<<<grid, block, 0, stream>>>(d_y, pitchY, d_uv, pitchUV, dstSurf, w, h, params);
}

void launch_nv12_to_rgb10_surf(const uint8_t *d_y, int pitchY,
                                const uint8_t *d_uv, int pitchUV,
                                cudaSurfaceObject_t dstSurf,
                                int w, int h,
                                ColorConvParams params,
                                cudaStream_t stream)
{
    dim3 block(32, 16);
    dim3 grid((w + block.x - 1) / block.x, (h + block.y - 1) / block.y);
    k_nv12_to_rgb10_surf<<<grid, block, 0, stream>>>(d_y, pitchY, d_uv, pitchUV, dstSurf, w, h, params);
}

void launch_tex_to_p010(cudaTextureObject_t srcTex,
                        uint8_t *outY, int pitchY,
                        uint8_t *outUV, int pitchUV,
                        int w, int h,
                        ColorConvParams params,
                        cudaStream_t stream)
{
    dim3 block(16, 16);
    dim3 grid(((w >> 1) + block.x - 1) / block.x, ((h >> 1) + block.y - 1) / block.y);
    k_tex_to_p010<<<grid, block, 0, stream>>>(srcTex, outY, pitchY, outUV, pitchUV, w, h, params);
}

void launch_tex_to_nv12(cudaTextureObject_t srcTex,
                        uint8_t *outY, int pitchY,
                        uint8_t *outUV, int pitchUV,
                        int w, int h,
                        ColorConvParams params,
                        cudaStream_t stream)
{
    dim3 block(16, 16);
    dim3 grid(((w >> 1) + block.x - 1) / block.x, ((h >> 1) + block.y - 1) / block.y);
    k_tex_to_nv12<<<grid, block, 0, stream>>>(srcTex, outY, pitchY, outUV, pitchUV, w, h, params);
}

void launch_p010_to_nv12(const uint8_t *d_yIn, int pitchYIn,
                         const uint8_t *d_uvIn, int pitchUVIn,
                         uint8_t *d_yOut, int pitchYOut,
                         uint8_t *d_uvOut, int pitchUVOut,
                         int w, int h,
                         cudaStream_t stream)
{
    dim3 block(32, 16);
    dim3 grid((w + block.x - 1) / block.x, (h + block.y - 1) / block.y);
    k_p010_to_nv12<<<grid, block, 0, stream>>>(d_yIn, pitchYIn, d_uvIn, pitchUVIn,
                                               d_yOut, pitchYOut, d_uvOut, pitchUVOut,
                                               w, h);
}

void launch_nv12_to_p010(const uint8_t *d_yIn, int pitchYIn,
                         const uint8_t *d_uvIn, int pitchUVIn,
                         uint8_t *d_yOut, int pitchYOut,
                         uint8_t *d_uvOut, int pitchUVOut,
                         int w, int h,
                         bool fullRange,
                         cudaStream_t stream)
{
    dim3 block(32, 16);
    dim3 grid((w + block.x - 1) / block.x, (h + block.y - 1) / block.y);
    k_nv12_to_p010<<<grid, block, 0, stream>>>(d_yIn, pitchYIn, d_uvIn, pitchUVIn,
                                               d_yOut, pitchYOut, d_uvOut, pitchUVOut,
                                               w, h, fullRange);
}
