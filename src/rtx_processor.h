#pragma once

#include <cstdint>
#include <string>

#include <cuda.h>
#include <cuda_runtime.h>

#include "cuda_kernels.h"
#include "rtx_video_api.h"

extern "C"
{
    struct AVFrame; // forward declaration to avoid pulling FFmpeg headers into this header
}

struct RTXProcessConfig
{
    bool enableVSR = true;
    bool enableTHDR = true;
    bool inputIsHDR = false;   // True for PQ/HLG transfer (HDR10, Dolby Vision, HLG)
    bool inputIs10Bit = false; // True for 10-bit input (HDR10 or Main10 SDR)
    int vsrQuality = 4;        // 1..4 (4=highest)
    float scaleFactor = 2.0f;  // Scale factor (e.g. 1.0, 1.5, 2.0)
    // TrueHDR defaults per sample
    int thdrContrast = 100;
    int thdrSaturation = 100;
    int thdrMiddleGray = 50;
    int thdrMaxLuminance = 1000; // nits
};

struct FrameDesc
{
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t pitch = 0; // bytes per row
    // RGBA8 or R10G10B10A2 depending on config/output
};

// Thin wrapper around RTX Video SDK CUDA API with zero-copy surface/texture pipeline
class RTXProcessor
{
public:
    RTXProcessor();
    ~RTXProcessor();

    // Initializes standalone CUDA context and RTX API (CPU video path & image mode).
    bool initialize(int gpuIndex, const RTXProcessConfig &cfg, uint32_t srcW, uint32_t srcH);

    // Initializes using an existing CUDA context (e.g., FFmpeg's AVHWDeviceContext CUDA context).
    // externalStream: FFmpeg's AVCUDADeviceContext->stream (may be nullptr for default stream 0).
    bool initializeWithContext(CUcontext externalCtx, const RTXProcessConfig &cfg, uint32_t srcW, uint32_t srcH,
                               cudaStream_t externalStream = nullptr);

    // Process one frame from host RGBA8 (or X2BGR10LE when srcIs10Bit) into pinned host output buffer.
    // Provides a pointer to the internal pinned output buffer to avoid extra copies.
    bool process(const uint8_t *inPixels, size_t inPitchBytes,
                 const uint8_t *&outData, uint32_t &outWidth, uint32_t &outHeight, size_t &outPitchBytes);

    // Unified fully-GPU zero-copy path:
    // Consumes a CUDA AVFrame (NV12 or P010LE from NVDEC) and writes directly into an encoder CUDA AVFrame
    // (NV12 or P010LE for NVENC) via surf2Dwrite + RTX evaluate + tex2D<float4>.
    // Uses GPU-only CUDA events for synchronization with FFmpeg's stream (no per-frame host sync stalls).
    bool processGpuFrame(const AVFrame *decFrame,
                         AVFrame *encFrame,
                         const ColorConvParams &inColor,
                         const ColorConvParams &outColor);

    void shutdown();

    // Synchronize the RTX processor's CUDA stream (only needed on shutdown or explicit barrier).
    void syncStream() const
    {
        if (m_stream)
        {
            cudaStreamSynchronize(m_stream);
        }
    }

    cudaStream_t stream() const { return m_stream; }
    bool srcIs10Bit() const { return m_srcIs10Bit; }
    bool dstIs10Bit() const { return m_dstIs10Bit; }
    uint32_t dstWidth() const { return m_dstW; }
    uint32_t dstHeight() const { return m_dstH; }

    // Returns a human-readable description of the last error (if any initialize/process failed)
    const std::string &lastError() const { return m_lastError; }

private:
    bool initCuda(int gpuIndex);
    void deinitCuda();

    bool createStreamAndEvents();
    void destroyStreamAndEvents();

    bool createRTX(bool thdr, bool vsr);
    void destroyRTX();

    bool allocSurfaces(bool dst10Bit, bool src10Bit);
    void freeSurfaces();

    void setError(const std::string &msg) { m_lastError = msg; }

private:
    RTXProcessConfig m_cfg{};

    CUdevice m_device = 0;
    CUcontext m_ctx = nullptr;
    cudaStream_t m_stream = nullptr;
    cudaStream_t m_externalStream = nullptr; // FFmpeg's AVCUDADeviceContext->stream
    cudaEvent_t m_inEvent = nullptr;         // GPU handoff: externalStream -> m_stream
    cudaEvent_t m_outEvent = nullptr;        // GPU handoff: m_stream -> externalStream
    bool m_externalCtx = false;              // whether m_ctx is owned externally
    bool m_rtxCreated = false;               // whether rtx_video_api_cuda_create succeeded

    // CUDA 2D arrays (allocated with CUDA_ARRAY3D_SURFACE_LDST)
    CUarray m_srcArray = nullptr;
    CUarray m_dstArray = nullptr;
    CUtexObject m_srcTex = 0;      // Linear normalized texture for RTX evaluate input
    CUtexObject m_srcTexPoint = 0; // Point unnormalized texture for bypass color conversion
    CUsurfObject m_srcSurf = 0;    // Direct surface target for input YUV->RGB kernels
    CUsurfObject m_dstSurf = 0;    // RTX evaluate output surface
    CUtexObject m_dstTex = 0;      // Point unnormalized texture for output RGB->YUV kernels

    // Pinned host staging buffer (only allocated in CPU/image initialize() mode)
    uint8_t *m_hostOut = nullptr;
    size_t m_hostOutSize = 0;

    // Sizes and bit-depth flags
    uint32_t m_srcW = 0, m_srcH = 0;
    uint32_t m_dstW = 0, m_dstH = 0;
    size_t m_inPitch = 0;  // bytes
    size_t m_outPitch = 0; // bytes
    bool m_srcIs10Bit = false;
    bool m_dstIs10Bit = false;

    bool m_initialized = false;

    std::string m_lastError;
};
