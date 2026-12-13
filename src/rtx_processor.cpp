#include "rtx_processor.h"

#include <cstdio>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <stdexcept>

#include <cuda.h>
#include <cuda_runtime_api.h>

extern "C"
{
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
#include <libavutil/hwcontext_cuda.h>
#include <libavutil/pixdesc.h>
}

#include "cuda_kernels.h"
#include "logger.h"

// Compatibility with CUDA headers for 10:10:10:2 array format like in SDK sample
#define CUDA_VERSION_INT_101010_2_DEFINED 12080
#if (CUDA_VERSION < CUDA_VERSION_INT_101010_2_DEFINED)
#ifndef CU_AD_FORMAT_UNORM_INT_101010_2
#define CU_AD_FORMAT_UNORM_INT_101010_2 ((CUarray_format)0x50)
#endif
#endif

#define CUDADRV_CHECK(x)                                                                                \
    {                                                                                                   \
        CUresult rval;                                                                                  \
        if ((rval = (x)) != CUDA_SUCCESS)                                                               \
        {                                                                                               \
            const char *error_str = "unknown";                                                          \
            cuGetErrorString(rval, &error_str);                                                         \
            fprintf(stderr, "%s():%i: CUDA driver API error: %s\n", __FUNCTION__, __LINE__, error_str); \
            throw std::runtime_error(std::string("CUDA error: ") + error_str);                          \
        }                                                                                               \
    }

static inline uint32_t round_to_even(double v)
{
    uint32_t r = (uint32_t)std::max(2.0, std::round(v / 2.0) * 2.0);
    return r;
}

RTXProcessor::RTXProcessor() {}
RTXProcessor::~RTXProcessor() { shutdown(); }

bool RTXProcessor::createStreamAndEvents()
{
    // Use default stream flags (0) rather than cudaStreamNonBlocking:
    // - Still fully asynchronous with respect to the host CPU (zero CPU stalls).
    // - Safely synchronizes with legacy stream 0 if any driver/NGX/FFmpeg internal op touches stream 0.
    if (!m_stream)
    {
        if (cudaStreamCreate(&m_stream) != cudaSuccess)
        {
            setError("cudaStreamCreate failed");
            return false;
        }
    }
    if (!m_inEvent)
    {
        if (cudaEventCreateWithFlags(&m_inEvent, cudaEventDisableTiming) != cudaSuccess)
        {
            setError("cudaEventCreateWithFlags(m_inEvent) failed");
            return false;
        }
    }
    if (!m_outEvent)
    {
        if (cudaEventCreateWithFlags(&m_outEvent, cudaEventDisableTiming) != cudaSuccess)
        {
            setError("cudaEventCreateWithFlags(m_outEvent) failed");
            return false;
        }
    }
    return true;
}

void RTXProcessor::destroyStreamAndEvents()
{
    if (m_ctx)
    {
        cuCtxPushCurrent(m_ctx);
    }
    if (m_inEvent)
    {
        cudaEventDestroy(m_inEvent);
        m_inEvent = nullptr;
    }
    if (m_outEvent)
    {
        cudaEventDestroy(m_outEvent);
        m_outEvent = nullptr;
    }
    if (m_stream)
    {
        cudaStreamDestroy(m_stream);
        m_stream = nullptr;
    }
    if (m_ctx)
    {
        cuCtxPopCurrent(nullptr);
    }
}

bool RTXProcessor::initialize(int gpuIndex, const RTXProcessConfig &cfg, uint32_t srcW, uint32_t srcH)
{
    if (m_initialized)
        return true;

    m_cfg = cfg;
    m_srcW = srcW;
    m_srcH = srcH;
    float scale = cfg.enableVSR ? cfg.scaleFactor : 1.0f;
    m_dstW = round_to_even((double)srcW * scale);
    m_dstH = round_to_even((double)srcH * scale);

    if (!initCuda(gpuIndex))
    {
        setError("initCuda failed (check NVIDIA driver and CUDA installation)");
        return false;
    }

    // Create CUDA stream BEFORE createRTX so NGX evaluates on m_stream rather than nullptr!
    if (!createStreamAndEvents())
    {
        shutdown();
        return false;
    }

    if (cfg.enableTHDR || cfg.enableVSR)
    {
        if (!createRTX(cfg.enableTHDR, cfg.enableVSR))
        {
            setError(std::string("RTX API create failed (THDR=") + (cfg.enableTHDR ? "1" : "0") +
                     ", VSR=" + (cfg.enableVSR ? "1" : "0") + ")");
            shutdown();
            return false;
        }
    }

    // Preserve 10-bit surface for both HDR and 10-bit SDR when TrueHDR is disabled.
    // TrueHDR requires 8-bit SDR input and outputs 10-bit HDR.
    m_srcIs10Bit = (cfg.inputIsHDR || cfg.inputIs10Bit) && !cfg.enableTHDR;
    m_dstIs10Bit = cfg.enableTHDR || m_srcIs10Bit;

    if (!allocSurfaces(m_dstIs10Bit, m_srcIs10Bit))
    {
        if (m_dstIs10Bit)
            setError("allocSurfaces failed with 10-bit format (10:10:10:2 surface may be unsupported by driver/GPU)");
        else
            setError("allocSurfaces failed while creating surfaces");
        shutdown();
        return false;
    }

    m_inPitch = (size_t)m_srcW * 4;
    m_outPitch = (size_t)m_dstW * 4;
    m_hostOutSize = m_outPitch * m_dstH;

    // Pinned host memory enables fast async DMA for CPU/image mode
    if (cudaMallocHost(&m_hostOut, m_hostOutSize) != cudaSuccess)
    {
        setError("cudaMallocHost failed for host output buffer");
        shutdown();
        return false;
    }

    m_initialized = true;
    return true;
}

bool RTXProcessor::initializeWithContext(CUcontext externalCtx, const RTXProcessConfig &cfg,
                                         uint32_t srcW, uint32_t srcH, cudaStream_t externalStream)
{
    if (m_initialized)
        return true;

    m_cfg = cfg;
    m_srcW = srcW;
    m_srcH = srcH;
    float scale = cfg.enableVSR ? cfg.scaleFactor : 1.0f;
    m_dstW = round_to_even((double)srcW * scale);
    m_dstH = round_to_even((double)srcH * scale);

    m_ctx = externalCtx;
    m_externalCtx = true;
    m_externalStream = externalStream;
    CUDADRV_CHECK(cuCtxSetCurrent(m_ctx));

    // CRITICAL: Create CUDA stream BEFORE createRTX so NGX evaluates on m_stream,
    // avoiding cross-stream data races between stream 0 and our CUDA kernels!
    if (!createStreamAndEvents())
    {
        shutdown();
        return false;
    }

    if (cfg.enableTHDR || cfg.enableVSR)
    {
        if (!createRTX(cfg.enableTHDR, cfg.enableVSR))
        {
            setError(std::string("RTX API create failed (THDR=") + (cfg.enableTHDR ? "1" : "0") +
                     ", VSR=" + (cfg.enableVSR ? "1" : "0") + ")");
            shutdown();
            return false;
        }
    }

    // Preserve full 10-bit pipeline for both HDR input and 10-bit SDR (Main10) when THDR is off.
    // When THDR is on, RTX expects 8-bit SDR input and produces 10-bit HDR output.
    m_srcIs10Bit = (cfg.inputIsHDR || cfg.inputIs10Bit) && !cfg.enableTHDR;
    m_dstIs10Bit = cfg.enableTHDR || m_srcIs10Bit;

    if (!allocSurfaces(m_dstIs10Bit, m_srcIs10Bit))
    {
        setError("allocSurfaces failed in initializeWithContext");
        shutdown();
        return false;
    }

    m_initialized = true;
    return true;
}

bool RTXProcessor::processGpuFrame(const AVFrame *decFrame,
                                   AVFrame *encFrame,
                                   const ColorConvParams &inColor,
                                   const ColorConvParams &outColor)
{
    if (!m_initialized || !decFrame || !encFrame)
    {
        setError("processGpuFrame: invalid state or null frame");
        return false;
    }

    const uint8_t *d_y = decFrame->data[0];
    const uint8_t *d_uv = decFrame->data[1];
    int pitchY = decFrame->linesize[0];
    int pitchUV = decFrame->linesize[1];
    if (!d_y || !d_uv || pitchY <= 0 || pitchUV <= 0)
    {
        setError("processGpuFrame: invalid decoder CUDA frame planes");
        return false;
    }

    uint8_t *d_outY = encFrame->data[0];
    uint8_t *d_outUV = encFrame->data[1];
    int pitchOutY = encFrame->linesize[0];
    int pitchOutUV = encFrame->linesize[1];
    if (!d_outY || !d_outUV || pitchOutY <= 0 || pitchOutUV <= 0)
    {
        setError("processGpuFrame: invalid encoder CUDA frame planes");
        return false;
    }

    AVPixelFormat inSwFmt = AV_PIX_FMT_NONE;
    if (decFrame->hw_frames_ctx)
    {
        auto *fctx = (const AVHWFramesContext *)decFrame->hw_frames_ctx->data;
        inSwFmt = fctx->sw_format;
    }
    if (inSwFmt != AV_PIX_FMT_NV12 && inSwFmt != AV_PIX_FMT_P010LE)
    {
        const char *fmtName = av_get_pix_fmt_name(inSwFmt);
        setError(std::string("processGpuFrame: unsupported CUDA input sw_format '") +
                 (fmtName ? fmtName : "unknown") +
                 "' (only NV12 and P010LE are supported on GPU path; use --cpu for 4:4:4/12-bit sources)");
        return false;
    }

    AVPixelFormat outSwFmt = AV_PIX_FMT_NONE;
    if (encFrame->hw_frames_ctx)
    {
        auto *fctx = (const AVHWFramesContext *)encFrame->hw_frames_ctx->data;
        outSwFmt = fctx->sw_format;
    }
    if (outSwFmt != AV_PIX_FMT_NV12 && outSwFmt != AV_PIX_FMT_P010LE)
    {
        const char *fmtName = av_get_pix_fmt_name(outSwFmt);
        setError(std::string("processGpuFrame: unsupported CUDA output sw_format '") +
                 (fmtName ? fmtName : "unknown") + "'");
        return false;
    }

    CUDADRV_CHECK(cuCtxSetCurrent(m_ctx));

    // GPU-side synchronization: wait for NVDEC copy on m_externalStream without stalling CPU
    if (m_externalStream != m_stream)
    {
        cudaEventRecord(m_inEvent, m_externalStream);
        cudaStreamWaitEvent(m_stream, m_inEvent, 0);
    }

    // Bypass path when both VSR and TrueHDR are disabled
    if (!m_cfg.enableVSR && !m_cfg.enableTHDR)
    {
        const bool sameColor = (inColor.matrix == outColor.matrix) && (inColor.fullRange == outColor.fullRange);
        const bool sameSize = (m_srcW == m_dstW) && (m_srcH == m_dstH);

        if (sameColor && sameSize && inSwFmt == outSwFmt)
        {
            // Bit-exact direct GPU plane copy (zero color/chroma/quantization loss)
            size_t rowBytes = (inSwFmt == AV_PIX_FMT_P010LE) ? ((size_t)m_srcW * 2) : (size_t)m_srcW;
            cudaMemcpy2DAsync(d_outY, (size_t)pitchOutY, d_y, (size_t)pitchY,
                              rowBytes, m_srcH, cudaMemcpyDeviceToDevice, m_stream);
            cudaMemcpy2DAsync(d_outUV, (size_t)pitchOutUV, d_uv, (size_t)pitchUV,
                              rowBytes, m_srcH / 2, cudaMemcpyDeviceToDevice, m_stream);
        }
        else if (sameColor && sameSize && inSwFmt == AV_PIX_FMT_NV12 && outSwFmt == AV_PIX_FMT_P010LE)
        {
            // Lossless bit-depth expansion without RGB roundtrip
            launch_nv12_to_p010(d_y, pitchY, d_uv, pitchUV,
                                d_outY, pitchOutY, d_outUV, pitchOutUV,
                                (int)m_srcW, (int)m_srcH, inColor.fullRange, m_stream);
        }
        else if (sameColor && sameSize && inSwFmt == AV_PIX_FMT_P010LE && outSwFmt == AV_PIX_FMT_NV12)
        {
            // Bayer-dithered 10-bit -> 8-bit downsample without RGB roundtrip
            launch_p010_to_nv12(d_y, pitchY, d_uv, pitchUV,
                                d_outY, pitchOutY, d_outUV, pitchOutUV,
                                (int)m_srcW, (int)m_srcH, m_stream);
        }
        else
        {
            // Color matrix or range conversion required (e.g., Full->Limited or BT.601->BT.709)
            if (m_srcIs10Bit)
            {
                if (inSwFmt == AV_PIX_FMT_P010LE)
                    launch_p010_to_rgb10_surf(d_y, pitchY, d_uv, pitchUV, (cudaSurfaceObject_t)m_srcSurf,
                                              (int)m_srcW, (int)m_srcH, inColor, m_stream);
                else
                    launch_nv12_to_rgb10_surf(d_y, pitchY, d_uv, pitchUV, (cudaSurfaceObject_t)m_srcSurf,
                                              (int)m_srcW, (int)m_srcH, inColor, m_stream);
            }
            else
            {
                if (inSwFmt == AV_PIX_FMT_P010LE)
                    launch_p010_to_rgba8_surf(d_y, pitchY, d_uv, pitchUV, (cudaSurfaceObject_t)m_srcSurf,
                                              (int)m_srcW, (int)m_srcH, inColor, m_stream);
                else
                    launch_nv12_to_rgba8_surf(d_y, pitchY, d_uv, pitchUV, (cudaSurfaceObject_t)m_srcSurf,
                                              (int)m_srcW, (int)m_srcH, inColor, m_stream);
            }

            if (outSwFmt == AV_PIX_FMT_P010LE)
                launch_tex_to_p010((cudaTextureObject_t)m_srcTexPoint,
                                   d_outY, pitchOutY, d_outUV, pitchOutUV,
                                   (int)m_srcW, (int)m_srcH, outColor, m_stream);
            else
                launch_tex_to_nv12((cudaTextureObject_t)m_srcTexPoint,
                                   d_outY, pitchOutY, d_outUV, pitchOutUV,
                                   (int)m_srcW, (int)m_srcH, outColor, m_stream);
        }

        if (m_externalStream != m_stream)
        {
            cudaEventRecord(m_outEvent, m_stream);
            cudaStreamWaitEvent(m_externalStream, m_outEvent, 0);
        }
        return true;
    }

    // 1) Zero-copy input conversion: NV12/P010 -> m_srcSurf directly (bilinear siting-aware chroma upsample)
    if (m_srcIs10Bit)
    {
        if (inSwFmt == AV_PIX_FMT_P010LE)
            launch_p010_to_rgb10_surf(d_y, pitchY, d_uv, pitchUV, (cudaSurfaceObject_t)m_srcSurf,
                                      (int)m_srcW, (int)m_srcH, inColor, m_stream);
        else
            launch_nv12_to_rgb10_surf(d_y, pitchY, d_uv, pitchUV, (cudaSurfaceObject_t)m_srcSurf,
                                      (int)m_srcW, (int)m_srcH, inColor, m_stream);
    }
    else
    {
        if (inSwFmt == AV_PIX_FMT_P010LE)
            launch_p010_to_rgba8_surf(d_y, pitchY, d_uv, pitchUV, (cudaSurfaceObject_t)m_srcSurf,
                                      (int)m_srcW, (int)m_srcH, inColor, m_stream);
        else
            launch_nv12_to_rgba8_surf(d_y, pitchY, d_uv, pitchUV, (cudaSurfaceObject_t)m_srcSurf,
                                      (int)m_srcW, (int)m_srcH, inColor, m_stream);
    }

    // 2) RTX evaluate: m_srcTex -> m_dstSurf on m_stream
    API_RECT srcRect{0u, 0u, (uint32_t)m_srcW, (uint32_t)m_srcH};
    API_RECT dstRect{0u, 0u, (uint32_t)m_dstW, (uint32_t)m_dstH};
    API_VSR_Setting vsr{};
    vsr.QualityLevel = m_cfg.vsrQuality;
    API_THDR_Setting thdr{};
    thdr.Contrast = m_cfg.thdrContrast;
    thdr.Saturation = m_cfg.thdrSaturation;
    thdr.MiddleGray = m_cfg.thdrMiddleGray;
    thdr.MaxLuminance = m_cfg.thdrMaxLuminance;

    bool ok = rtx_video_api_cuda_evaluate(m_srcTex, m_dstSurf, srcRect, dstRect,
                                          m_cfg.enableVSR ? &vsr : nullptr,
                                          m_cfg.enableTHDR ? &thdr : nullptr);
    if (!ok)
    {
        setError("RTX evaluate failed");
        return false;
    }

    // 3) Zero-copy output conversion: m_dstTex (hardware tex2D<float4>) -> encFrame planes directly
    if (outSwFmt == AV_PIX_FMT_P010LE)
    {
        launch_tex_to_p010((cudaTextureObject_t)m_dstTex,
                           d_outY, pitchOutY, d_outUV, pitchOutUV,
                           (int)m_dstW, (int)m_dstH, outColor, m_stream);
    }
    else
    {
        launch_tex_to_nv12((cudaTextureObject_t)m_dstTex,
                           d_outY, pitchOutY, d_outUV, pitchOutUV,
                           (int)m_dstW, (int)m_dstH, outColor, m_stream);
    }

    // GPU-side synchronization: ensure m_externalStream (NVENC input & NVDEC buffer reuse) waits for m_stream
    if (m_externalStream != m_stream)
    {
        cudaEventRecord(m_outEvent, m_stream);
        cudaStreamWaitEvent(m_externalStream, m_outEvent, 0);
    }

    return true;
}

bool RTXProcessor::process(const uint8_t *inPixels, size_t inPitchBytes,
                           const uint8_t *&outData, uint32_t &outWidth, uint32_t &outHeight, size_t &outPitchBytes)
{
    if (!m_initialized || !inPixels || !m_hostOut)
        return false;

    // Bypass RTX if both VSR and THDR are disabled
    if (!m_cfg.enableVSR && !m_cfg.enableTHDR)
    {
        const size_t copyWidth = std::min(inPitchBytes, m_outPitch);
        const uint32_t copyHeight = std::min(m_srcH, m_dstH);
        for (uint32_t y = 0; y < copyHeight; ++y)
        {
            std::memcpy(m_hostOut + (size_t)y * m_outPitch,
                        inPixels + (size_t)y * inPitchBytes,
                        copyWidth);
        }
        outData = m_hostOut;
        outWidth = m_dstW;
        outHeight = m_dstH;
        outPitchBytes = m_outPitch;
        return true;
    }

    CUDADRV_CHECK(cuCtxSetCurrent(m_ctx));

    // Async copy input into CUDA array on m_stream
    CUDA_MEMCPY2D copyIn{};
    copyIn.srcMemoryType = CU_MEMORYTYPE_HOST;
    copyIn.srcHost = inPixels;
    copyIn.srcPitch = inPitchBytes;
    copyIn.dstMemoryType = CU_MEMORYTYPE_ARRAY;
    copyIn.dstArray = m_srcArray;
    copyIn.dstPitch = 0;
    copyIn.WidthInBytes = m_inPitch;
    copyIn.Height = m_srcH;
    CUDADRV_CHECK(cuMemcpy2DAsync(&copyIn, m_stream));

    API_RECT srcRect{0u, 0u, (uint32_t)m_srcW, (uint32_t)m_srcH};
    API_RECT dstRect{0u, 0u, (uint32_t)m_dstW, (uint32_t)m_dstH};

    API_VSR_Setting vsr{};
    vsr.QualityLevel = m_cfg.vsrQuality; // 1..4

    API_THDR_Setting thdr{};
    thdr.Contrast = m_cfg.thdrContrast;
    thdr.Saturation = m_cfg.thdrSaturation;
    thdr.MiddleGray = m_cfg.thdrMiddleGray;
    thdr.MaxLuminance = m_cfg.thdrMaxLuminance;

    bool ok = rtx_video_api_cuda_evaluate(m_srcTex, m_dstSurf, srcRect, dstRect,
                                          m_cfg.enableVSR ? &vsr : nullptr,
                                          m_cfg.enableTHDR ? &thdr : nullptr);
    if (!ok)
        return false;

    // Async copy CUDA dst array back to pinned host buffer on m_stream
    CUDA_MEMCPY2D copyOut{};
    copyOut.srcMemoryType = CU_MEMORYTYPE_ARRAY;
    copyOut.srcArray = m_dstArray;
    copyOut.dstMemoryType = CU_MEMORYTYPE_HOST;
    copyOut.dstHost = m_hostOut;
    copyOut.dstPitch = m_outPitch;
    copyOut.WidthInBytes = m_outPitch;
    copyOut.Height = m_dstH;
    CUDADRV_CHECK(cuMemcpy2DAsync(&copyOut, m_stream));

    // Single sync before returning host data to CPU caller
    cudaStreamSynchronize(m_stream);

    outData = m_hostOut;
    outWidth = m_dstW;
    outHeight = m_dstH;
    outPitchBytes = m_outPitch;
    return true;
}

void RTXProcessor::shutdown()
{
    destroyRTX();
    freeSurfaces();
    destroyStreamAndEvents();
    deinitCuda();
    m_initialized = false;
}

bool RTXProcessor::initCuda(int gpuIndex)
{
    CUDADRV_CHECK(cuInit(0));
    int count = 0;
    CUDADRV_CHECK(cuDeviceGetCount(&count));
    if (gpuIndex < 0 || gpuIndex >= count)
        gpuIndex = 0;
    CUDADRV_CHECK(cuDeviceGet(&m_device, gpuIndex));
    CUDADRV_CHECK(cuCtxCreate(&m_ctx, 0, m_device));
    return true;
}

void RTXProcessor::deinitCuda()
{
    if (!m_externalCtx && m_ctx)
    {
        cuCtxDestroy(m_ctx);
        m_ctx = nullptr;
    }
    else
    {
        m_ctx = nullptr;
    }
    m_externalStream = nullptr;
}

bool RTXProcessor::createRTX(bool thdr, bool vsr)
{
    m_rtxCreated = rtx_video_api_cuda_create(m_ctx, m_stream, 0, thdr, vsr);
    return m_rtxCreated;
}

void RTXProcessor::destroyRTX()
{
    if (!m_rtxCreated)
        return;

    if (m_ctx)
    {
        cuCtxPushCurrent(m_ctx);
        if (m_stream)
            cudaStreamSynchronize(m_stream);
        cudaDeviceSynchronize();
        cuCtxPopCurrent(nullptr);
    }

    rtx_video_api_cuda_shutdown();
    m_rtxCreated = false;
}

bool RTXProcessor::allocSurfaces(bool dst10Bit, bool src10Bit)
{
    // Allocate 2D CUDA arrays via cuArray3DCreate (Depth=0) with CUDA_ARRAY3D_SURFACE_LDST
    // so both texture reads (tex2D) and direct surface writes (surf2Dwrite) are supported.
    CUDA_ARRAY3D_DESCRIPTOR srcDesc{};
    srcDesc.Width = m_srcW;
    srcDesc.Height = m_srcH;
    srcDesc.Depth = 0; // 2D array
    srcDesc.Format = src10Bit ? CU_AD_FORMAT_UNORM_INT_101010_2 : CU_AD_FORMAT_UNSIGNED_INT8;
    srcDesc.NumChannels = 4;
    srcDesc.Flags = CUDA_ARRAY3D_SURFACE_LDST;

    CUresult cres = cuArray3DCreate(&m_srcArray, &srcDesc);
    if (cres != CUDA_SUCCESS)
    {
        const char *errStr = "unknown";
        cuGetErrorString(cres, &errStr);
        fprintf(stderr, "Failed to create source CUDA array (10bit=%d): %s\n", src10Bit ? 1 : 0, errStr);
        return false;
    }

    CUDA_RESOURCE_DESC srcRes{};
    srcRes.resType = CU_RESOURCE_TYPE_ARRAY;
    srcRes.res.array.hArray = m_srcArray;

    // Texture for RTX Video SDK input (normalized linear, matching SDK sample)
    CUDA_TEXTURE_DESC srcTexDesc{};
    srcTexDesc.addressMode[0] = CU_TR_ADDRESS_MODE_CLAMP;
    srcTexDesc.addressMode[1] = CU_TR_ADDRESS_MODE_CLAMP;
    srcTexDesc.filterMode = CU_TR_FILTER_MODE_LINEAR;
    srcTexDesc.flags = CU_TRSF_NORMALIZED_COORDINATES;
    CUDADRV_CHECK(cuTexObjectCreate(&m_srcTex, &srcRes, &srcTexDesc, nullptr));

    // Point-filtered unnormalized texture for bypass color conversion
    CUDA_TEXTURE_DESC pointTexDesc{};
    pointTexDesc.addressMode[0] = CU_TR_ADDRESS_MODE_CLAMP;
    pointTexDesc.addressMode[1] = CU_TR_ADDRESS_MODE_CLAMP;
    pointTexDesc.filterMode = CU_TR_FILTER_MODE_POINT;
    pointTexDesc.flags = 0; // unnormalized coords + float normalization [0..1]
    CUDADRV_CHECK(cuTexObjectCreate(&m_srcTexPoint, &srcRes, &pointTexDesc, nullptr));

    // Direct surface for zero-copy YUV->RGB input kernels
    CUDADRV_CHECK(cuSurfObjectCreate(&m_srcSurf, &srcRes));

    // Destination array for RTX output
    CUDA_ARRAY3D_DESCRIPTOR dstDesc{};
    dstDesc.Width = m_dstW;
    dstDesc.Height = m_dstH;
    dstDesc.Depth = 0; // 2D array
    dstDesc.Format = dst10Bit ? CU_AD_FORMAT_UNORM_INT_101010_2 : CU_AD_FORMAT_UNSIGNED_INT8;
    dstDesc.NumChannels = 4;
    dstDesc.Flags = CUDA_ARRAY3D_SURFACE_LDST;

    cres = cuArray3DCreate(&m_dstArray, &dstDesc);
    if (cres != CUDA_SUCCESS)
    {
        fprintf(stderr, "CUDA does not support the 10-bit surface format required. Update NVIDIA driver.\n");
        return false;
    }

    CUDA_RESOURCE_DESC dstRes{};
    dstRes.resType = CU_RESOURCE_TYPE_ARRAY;
    dstRes.res.array.hArray = m_dstArray;

    // Output surface for RTX evaluate
    CUDADRV_CHECK(cuSurfObjectCreate(&m_dstSurf, &dstRes));

    // Point-filtered unnormalized texture for zero-copy output RGB->YUV kernels
    CUDADRV_CHECK(cuTexObjectCreate(&m_dstTex, &dstRes, &pointTexDesc, nullptr));

    return true;
}

void RTXProcessor::freeSurfaces()
{
    if (m_ctx)
    {
        cuCtxPushCurrent(m_ctx);
        if (m_stream)
            cudaStreamSynchronize(m_stream);
        cudaDeviceSynchronize();
    }

    if (m_srcTex)
    {
        cuTexObjectDestroy(m_srcTex);
        m_srcTex = 0;
    }
    if (m_srcTexPoint)
    {
        cuTexObjectDestroy(m_srcTexPoint);
        m_srcTexPoint = 0;
    }
    if (m_srcSurf)
    {
        cuSurfObjectDestroy(m_srcSurf);
        m_srcSurf = 0;
    }
    if (m_dstTex)
    {
        cuTexObjectDestroy(m_dstTex);
        m_dstTex = 0;
    }
    if (m_dstSurf)
    {
        cuSurfObjectDestroy(m_dstSurf);
        m_dstSurf = 0;
    }
    if (m_srcArray)
    {
        cuArrayDestroy(m_srcArray);
        m_srcArray = nullptr;
    }
    if (m_dstArray)
    {
        cuArrayDestroy(m_dstArray);
        m_dstArray = nullptr;
    }
    if (m_hostOut)
    {
        cudaFreeHost(m_hostOut);
        m_hostOut = nullptr;
        m_hostOutSize = 0;
    }

    if (m_ctx)
    {
        cuCtxPopCurrent(nullptr);
    }
}
