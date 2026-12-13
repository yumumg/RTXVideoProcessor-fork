#pragma once

extern "C"
{
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
}

#include <memory>
#include <stdexcept>
#include <cuda_runtime.h>

// RAII deleter helper
static inline void av_frame_free_single_fp(AVFrame *f)
{
    if (f)
        av_frame_free(&f);
}

using FramePtr = std::unique_ptr<AVFrame, void (*)(AVFrame *)>;

// Lightweight CUDA encoder frame wrapper backed by FFmpeg's AVHWFramesContext AVBufferPool.
// Unlike a ring-buffer holding stale AVFrame references (which wastes VRAM by pinning extra
// surfaces and stalls the GPU via per-frame cudaStreamSynchronize), this wrapper delegates
// surface pooling and refcount lifetime directly to FFmpeg's AVBufferPool:
//   - acquire() gets the next free GPU surface from hw_frames_ctx without stalling the host.
//   - release() drops this wrapper's reference right after avcodec_send_frame(), while NVENC
//     retains its own AVBufferRef until hardware encoding finishes with the surface.
class CudaFramePool
{
public:
    CudaFramePool() = default;

    void initialize(AVBufferRef *hw_frames_ctx, int width, int height, int /*pool_size*/ = 1, cudaStream_t /*stream*/ = nullptr)
    {
        if (!hw_frames_ctx)
            throw std::runtime_error("CudaFramePool: hw_frames_ctx is null");
        if (m_hw_frames_ctx)
            av_buffer_unref(&m_hw_frames_ctx);
        m_hw_frames_ctx = av_buffer_ref(hw_frames_ctx);
        if (!m_hw_frames_ctx)
            throw std::runtime_error("CudaFramePool: av_buffer_ref failed");
        m_width = width;
        m_height = height;
        m_frame.reset(av_frame_alloc());
        if (!m_frame)
            throw std::runtime_error("CudaFramePool: av_frame_alloc failed");
    }

    ~CudaFramePool()
    {
        m_frame.reset();
        if (m_hw_frames_ctx)
            av_buffer_unref(&m_hw_frames_ctx);
    }

    // Returns a fresh CUDA AVFrame ready for GPU kernel writes (non-blocking on host).
    AVFrame *acquire()
    {
        if (!m_hw_frames_ctx || !m_frame)
            throw std::runtime_error("CudaFramePool not initialized");

        av_frame_unref(m_frame.get());
        m_frame->format = AV_PIX_FMT_CUDA;
        m_frame->width = m_width;
        m_frame->height = m_height;
        int err = av_hwframe_get_buffer(m_hw_frames_ctx, m_frame.get(), 0);
        if (err < 0)
            throw std::runtime_error("CudaFramePool: av_hwframe_get_buffer failed in acquire (VRAM or pool exhausted)");
        return m_frame.get();
    }

    // Release our wrapper reference after avcodec_send_frame() so surfaces return promptly to the pool.
    void release()
    {
        if (m_frame)
            av_frame_unref(m_frame.get());
    }

private:
    AVBufferRef *m_hw_frames_ctx = nullptr;
    FramePtr m_frame{nullptr, &av_frame_free_single_fp};
    int m_width = 0;
    int m_height = 0;
};
