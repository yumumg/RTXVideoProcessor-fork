#pragma once

extern "C"
{
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/pixfmt.h>
#include <libavutil/frame.h>
#include <libswscale/swscale.h>
}

#include <memory>
#include <stdexcept>

#include "color_utils.h"
#include "rtx_processor.h"
#include "frame_pool.h"
#include "logger.h"

class IProcessor
{
public:
    virtual ~IProcessor() = default;
    // Produces an encoder-ready frame (GPU: AV_PIX_FMT_CUDA NV12/P010; CPU: AV_PIX_FMT_NV12/P010LE)
    // Returns false on failure.
    virtual bool process(const AVFrame *decframe, AVFrame *&outFrame) = 0;
    // Called right after avcodec_send_frame() so GPU pools can release wrapper references immediately.
    virtual void releaseFrame() {}
    virtual void shutdown() = 0;
};

class GpuProcessor : public IProcessor
{
public:
    GpuProcessor(RTXProcessor &rtx, CudaFramePool &pool,
                 const AVCodecParameters *inCodecPar,
                 const OutputColorSpec &outColorSpec,
                 bool inputIsHDR)
        : m_rtx(rtx),
          m_pool(pool),
          m_inCodecPar(inCodecPar),
          m_outColorSpec(outColorSpec),
          m_inputIsHDR(inputIsHDR) {}

    bool process(const AVFrame *decframe, AVFrame *&outFrame) override
    {
        if (!decframe || decframe->format != AV_PIX_FMT_CUDA)
            return false;

#ifdef AV_FRAME_FLAG_INTERLACED
        if (!m_warnedInterlaced && (decframe->flags & AV_FRAME_FLAG_INTERLACED))
        {
            LOG_WARN("Interlaced video frame detected! Pipeline has no GPU deinterlacer; "
                     "deinterlace source before VSR to avoid combing/chroma artifacts.");
            m_warnedInterlaced = true;
        }
#endif

        // Dynamically resolve input colorimetry from decoded frame VUI (with codecpar/SD/HDR fallbacks)
        ColorConvParams inColor = resolve_input_color_params(decframe, m_inCodecPar, m_inputIsHDR);

        AVFrame *enc_hw = m_pool.acquire();
        if (!m_rtx.processGpuFrame(decframe, enc_hw, inColor, m_outColorSpec.convParams))
        {
            LOG_ERROR("GpuProcessor: %s", m_rtx.lastError().c_str());
            m_pool.release();
            return false;
        }

        // Propagate resolved output colorimetry onto the encoder frame
        enc_hw->colorspace = m_outColorSpec.colorspace;
        enc_hw->color_primaries = m_outColorSpec.primaries;
        enc_hw->color_trc = m_outColorSpec.trc;
        enc_hw->color_range = m_outColorSpec.range;
        enc_hw->chroma_location = m_outColorSpec.chromaLocation;

        outFrame = enc_hw;
        return true;
    }

    void releaseFrame() override
    {
        m_pool.release();
    }

    void shutdown() override { /* RTX owned by caller */ }

private:
    RTXProcessor &m_rtx;
    CudaFramePool &m_pool;
    const AVCodecParameters *m_inCodecPar = nullptr;
    OutputColorSpec m_outColorSpec{};
    bool m_inputIsHDR = false;
    bool m_warnedInterlaced = false;
};

class CpuProcessor : public IProcessor
{
public:
    CpuProcessor(RTXProcessor &rtx,
                 int srcW, int srcH,
                 int dstW, int dstH,
                 const AVCodecParameters *inCodecPar,
                 const OutputColorSpec &outColorSpec,
                 bool output10Bit,
                 bool inputIsHDR)
        : m_rtx(rtx),
          m_srcW(srcW),
          m_srcH(srcH),
          m_dstW(dstW),
          m_dstH(dstH),
          m_inCodecPar(inCodecPar),
          m_outColorSpec(outColorSpec),
          m_output10Bit(output10Bit),
          m_inputIsHDR(inputIsHDR)
    {
        // Match RTXProcessor's actual source surface bit depth (10-bit X2BGR10LE vs 8-bit RGBA)
        m_srcRgbFmt = m_rtx.srcIs10Bit() ? AV_PIX_FMT_X2BGR10LE : AV_PIX_FMT_RGBA;
        m_dstRgbFmt = m_rtx.dstIs10Bit() ? AV_PIX_FMT_X2BGR10LE : AV_PIX_FMT_RGBA;

        m_rgbIn.reset(av_frame_alloc());
        if (!m_rgbIn)
            throw std::runtime_error("CpuProcessor: alloc rgbIn frame failed");
        m_rgbIn->format = m_srcRgbFmt;
        m_rgbIn->width = m_srcW;
        m_rgbIn->height = m_srcH;
        if (av_frame_get_buffer(m_rgbIn.get(), 32) < 0)
            throw std::runtime_error("CpuProcessor: alloc rgbIn buffer failed");

        m_out.reset(av_frame_alloc());
        if (!m_out)
            throw std::runtime_error("CpuProcessor: alloc out frame failed");
        m_out->format = m_output10Bit ? AV_PIX_FMT_P010LE : AV_PIX_FMT_NV12;
        m_out->width = m_dstW;
        m_out->height = m_dstH;
        if (av_frame_get_buffer(m_out.get(), 32) < 0)
            throw std::runtime_error("CpuProcessor: alloc out buffer failed");

        m_sws_to_yuv = sws_getContext(
            m_dstW, m_dstH, m_dstRgbFmt,
            m_dstW, m_dstH, (AVPixelFormat)m_out->format,
            SWS_BICUBIC | SWS_ACCURATE_RND | SWS_FULL_CHR_H_INT,
            nullptr, nullptr, nullptr);
        if (!m_sws_to_yuv)
            throw std::runtime_error("CpuProcessor: sws_to_yuv alloc failed");

        const int *outCoeffs = sws_getCoefficients(color_matrix_to_sws_cs(m_outColorSpec.convParams.matrix));
        // Source is full-range RGB from RTX; destination YUV is limited-range (MPEG)
        sws_setColorspaceDetails(m_sws_to_yuv,
                                 outCoeffs, 1,
                                 outCoeffs, m_outColorSpec.convParams.fullRange ? 1 : 0,
                                 0, 1 << 16, 1 << 16);
    }

    bool process(const AVFrame *decframe, AVFrame *&outFrame) override
    {
        if (!decframe)
            return false;

#ifdef AV_FRAME_FLAG_INTERLACED
        if (!m_warnedInterlaced && (decframe->flags & AV_FRAME_FLAG_INTERLACED))
        {
            LOG_WARN("Interlaced video frame detected! Pipeline has no deinterlacer; "
                     "deinterlace source before VSR to avoid combing/chroma artifacts.");
            m_warnedInterlaced = true;
        }
#endif

        ColorConvParams inColor = resolve_input_color_params(decframe, m_inCodecPar, m_inputIsHDR);
        int srcSwsCs = color_matrix_to_sws_cs(inColor.matrix);
        int srcRange = inColor.fullRange ? 1 : 0;

        // Build/update sws_to_rgb if pixel format, dimensions, or colorimetry changed
        if (!m_sws_to_rgb ||
            m_last_src_format != decframe->format ||
            m_last_src_w != decframe->width ||
            m_last_src_h != decframe->height ||
            m_last_src_cs != srcSwsCs ||
            m_last_src_range != srcRange)
        {
            if (m_sws_to_rgb)
                sws_freeContext(m_sws_to_rgb);
            m_sws_to_rgb = sws_getContext(
                decframe->width, decframe->height, (AVPixelFormat)decframe->format,
                m_srcW, m_srcH, m_srcRgbFmt,
                SWS_BICUBIC | SWS_ACCURATE_RND | SWS_FULL_CHR_H_INT,
                nullptr, nullptr, nullptr);
            if (!m_sws_to_rgb)
                return false;

            const int *coeffs = sws_getCoefficients(srcSwsCs);
            sws_setColorspaceDetails(m_sws_to_rgb, coeffs, srcRange, coeffs, 1, 0, 1 << 16, 1 << 16);
            m_last_src_format = decframe->format;
            m_last_src_w = decframe->width;
            m_last_src_h = decframe->height;
            m_last_src_cs = srcSwsCs;
            m_last_src_range = srcRange;
        }

        const uint8_t *srcData[AV_NUM_DATA_POINTERS] = {decframe->data[0], decframe->data[1], decframe->data[2], decframe->data[3]};
        int srcLines[AV_NUM_DATA_POINTERS] = {decframe->linesize[0], decframe->linesize[1], decframe->linesize[2], decframe->linesize[3]};
        if (av_frame_make_writable(m_rgbIn.get()) < 0)
            return false;
        sws_scale(m_sws_to_rgb, srcData, srcLines, 0, decframe->height, m_rgbIn->data, m_rgbIn->linesize);

        // RTX host->GPU->host process (RGBA8 or X2BGR10LE)
        const uint8_t *rtx_data = nullptr;
        uint32_t rtxW = 0, rtxH = 0;
        size_t rtxPitch = 0;
        if (!m_rtx.process(m_rgbIn->data[0], (size_t)m_rgbIn->linesize[0], rtx_data, rtxW, rtxH, rtxPitch))
            return false;
        if (rtxW != (uint32_t)m_dstW || rtxH != (uint32_t)m_dstH)
            return false;

        if (!m_out)
            return false;
        if (av_frame_make_writable(m_out.get()) < 0)
            return false;

        const uint8_t *in_planes[1] = {rtx_data};
        int in_lines[1] = {static_cast<int>(rtxPitch)};
        sws_scale(m_sws_to_yuv, in_planes, in_lines, 0, m_dstH, m_out->data, m_out->linesize);

        m_out->colorspace = m_outColorSpec.colorspace;
        m_out->color_primaries = m_outColorSpec.primaries;
        m_out->color_trc = m_outColorSpec.trc;
        m_out->color_range = m_outColorSpec.range;
        m_out->chroma_location = m_outColorSpec.chromaLocation;

        outFrame = m_out.get();
        return true;
    }

    void shutdown() override
    {
        if (m_sws_to_rgb)
        {
            sws_freeContext(m_sws_to_rgb);
            m_sws_to_rgb = nullptr;
        }
        if (m_sws_to_yuv)
        {
            sws_freeContext(m_sws_to_yuv);
            m_sws_to_yuv = nullptr;
        }
    }

private:
    RTXProcessor &m_rtx;
    int m_srcW = 0, m_srcH = 0;
    int m_dstW = 0, m_dstH = 0;
    const AVCodecParameters *m_inCodecPar = nullptr;
    OutputColorSpec m_outColorSpec{};
    bool m_output10Bit = false;
    bool m_inputIsHDR = false;
    bool m_warnedInterlaced = false;

    AVPixelFormat m_srcRgbFmt = AV_PIX_FMT_RGBA;
    AVPixelFormat m_dstRgbFmt = AV_PIX_FMT_RGBA;

    SwsContext *m_sws_to_rgb = nullptr;
    SwsContext *m_sws_to_yuv = nullptr;
    int m_last_src_format = AV_PIX_FMT_NONE;
    int m_last_src_w = 0, m_last_src_h = 0;
    int m_last_src_cs = -1;
    int m_last_src_range = -1;

    FramePtr m_rgbIn{nullptr, &av_frame_free_single_fp};
    FramePtr m_out{nullptr, &av_frame_free_single_fp};
};
