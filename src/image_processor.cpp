#include "image_processor.h"
#include "logger.h"
#include "rtx_processor.h"
#include "utils.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <cmath>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

extern "C"
{
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <libavutil/imgutils.h>
}

static bool load_image_ffmpeg(const std::string &path, std::vector<uint8_t> &outRgba, int &width, int &height)
{
    AVFormatContext *fmt_ctx = nullptr;
    if (avformat_open_input(&fmt_ctx, path.c_str(), nullptr, nullptr) < 0)
        return false;

    if (avformat_find_stream_info(fmt_ctx, nullptr) < 0)
    {
        avformat_close_input(&fmt_ctx);
        return false;
    }

    int stream_idx = av_find_best_stream(fmt_ctx, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (stream_idx < 0)
    {
        avformat_close_input(&fmt_ctx);
        return false;
    }

    AVStream *st = fmt_ctx->streams[stream_idx];
    const AVCodec *decoder = avcodec_find_decoder(st->codecpar->codec_id);
    if (!decoder)
    {
        avformat_close_input(&fmt_ctx);
        return false;
    }

    AVCodecContext *dec_ctx = avcodec_alloc_context3(decoder);
    if (!dec_ctx)
    {
        avformat_close_input(&fmt_ctx);
        return false;
    }

    if (avcodec_parameters_to_context(dec_ctx, st->codecpar) < 0 || avcodec_open2(dec_ctx, decoder, nullptr) < 0)
    {
        avcodec_free_context(&dec_ctx);
        avformat_close_input(&fmt_ctx);
        return false;
    }

    AVPacket *pkt = av_packet_alloc();
    AVFrame *frame = av_frame_alloc();
    bool decoded = false;

    while (av_read_frame(fmt_ctx, pkt) >= 0)
    {
        if (pkt->stream_index == stream_idx)
        {
            if (avcodec_send_packet(dec_ctx, pkt) == 0)
            {
                if (avcodec_receive_frame(dec_ctx, frame) == 0)
                {
                    decoded = true;
                    av_packet_unref(pkt);
                    break;
                }
            }
        }
        av_packet_unref(pkt);
    }

    if (!decoded)
    {
        avcodec_send_packet(dec_ctx, nullptr);
        if (avcodec_receive_frame(dec_ctx, frame) == 0)
        {
            decoded = true;
        }
    }

    if (decoded)
    {
        width = frame->width;
        height = frame->height;
        outRgba.resize((size_t)width * height * 4);

        struct SwsContext *sws = sws_getContext(
            width, height, (AVPixelFormat)frame->format,
            width, height, AV_PIX_FMT_RGBA,
            SWS_BILINEAR, nullptr, nullptr, nullptr);

        if (sws)
        {
            uint8_t *dstData[4] = {outRgba.data(), nullptr, nullptr, nullptr};
            int dstLinesize[4] = {width * 4, 0, 0, 0};
            sws_scale(sws, frame->data, frame->linesize, 0, height, dstData, dstLinesize);
            sws_freeContext(sws);
        }
        else
        {
            decoded = false;
        }
    }

    av_frame_free(&frame);
    av_packet_free(&pkt);
    avcodec_free_context(&dec_ctx);
    avformat_close_input(&fmt_ctx);

    return decoded;
}

bool load_image(const std::string &path, std::vector<uint8_t> &outRgba, int &width, int &height)
{
    int w = 0, h = 0, channels = 0;
    // Force 4 channels (RGBA)
    stbi_uc *data = stbi_load(path.c_str(), &w, &h, &channels, 4);
    if (data)
    {
        width = w;
        height = h;
        outRgba.assign(data, data + (size_t)w * h * 4);
        stbi_image_free(data);
        return true;
    }

    LOG_DEBUG("stbi_load could not load %s, attempting FFmpeg decode fallback...", path.c_str());
    return load_image_ffmpeg(path, outRgba, width, height);
}

bool save_image(const std::string &path, const uint8_t *rgbaData, int width, int height, int quality)
{
    std::string lower = lowercase_copy(path);
    int ret = 0;

    if (endsWith(lower, ".jpg") || endsWith(lower, ".jpeg"))
    {
        if (quality < 1) quality = 1;
        if (quality > 100) quality = 100;
        ret = stbi_write_jpg(path.c_str(), width, height, 4, rgbaData, quality);
    }
    else if (endsWith(lower, ".bmp"))
    {
        ret = stbi_write_bmp(path.c_str(), width, height, 4, rgbaData);
    }
    else if (endsWith(lower, ".tga"))
    {
        ret = stbi_write_tga(path.c_str(), width, height, 4, rgbaData);
    }
    else
    {
        // Default to PNG
        ret = stbi_write_png(path.c_str(), width, height, 4, rgbaData, width * 4);
    }

    return ret != 0;
}

int run_image_pipeline(const PipelineConfig &cfg)
{
    std::string inputPath = cfg.inputPaths.empty() ? "" : cfg.inputPaths[0];
    std::string outputPath = cfg.outputPath ? cfg.outputPath : "";

    if (inputPath.empty())
    {
        LOG_ERROR("No input image specified");
        return 1;
    }
    if (outputPath.empty())
    {
        LOG_ERROR("No output image path specified");
        return 1;
    }

    std::filesystem::path inFs(inputPath);
    if (!std::filesystem::exists(inFs))
    {
        LOG_ERROR("Input image not found: %s", inputPath.c_str());
        return 1;
    }

    // Ensure output directory exists
    std::filesystem::path outFs(outputPath);
    if (outFs.has_parent_path())
    {
        std::error_code ec;
        std::filesystem::create_directories(outFs.parent_path(), ec);
        if (ec)
        {
            LOG_ERROR("Failed to create output directory: %s (%s)",
                      outFs.parent_path().string().c_str(), ec.message().c_str());
            return 1;
        }
    }

    LOG_INFO("Loading image: %s", inputPath.c_str());
    auto t_start = std::chrono::high_resolution_clock::now();

    std::vector<uint8_t> rawRgba;
    int srcW = 0, srcH = 0;
    if (!load_image(inputPath, rawRgba, srcW, srcH))
    {
        LOG_ERROR("Failed to decode image: %s", inputPath.c_str());
        return 1;
    }

    LOG_INFO("Loaded image: %dx%d (4 channels RGBA)", srcW, srcH);

    // Target output dimensions based on scale factor
    float scale = cfg.rtxCfg.enableVSR ? cfg.rtxCfg.scaleFactor : 1.0f;
    uint32_t targetW = (uint32_t)std::round(srcW * scale);
    uint32_t targetH = (uint32_t)std::round(srcH * scale);

    // RTX VSR requires even dimensions (divisible by 2)
    uint32_t procW = (srcW % 2 == 0) ? (uint32_t)srcW : (uint32_t)(srcW + 1);
    uint32_t procH = (srcH % 2 == 0) ? (uint32_t)srcH : (uint32_t)(srcH + 1);

    const uint8_t *inBuffer = rawRgba.data();
    std::vector<uint8_t> paddedBuffer;

    if (procW != (uint32_t)srcW || procH != (uint32_t)srcH)
    {
        paddedBuffer.resize((size_t)procW * procH * 4, 0);
        for (uint32_t y = 0; y < (uint32_t)srcH; ++y)
        {
            std::memcpy(&paddedBuffer[y * procW * 4], &rawRgba[y * srcW * 4], (size_t)srcW * 4);
            // Pad right border if needed
            if (procW > (uint32_t)srcW)
            {
                std::memcpy(&paddedBuffer[(y * procW + srcW) * 4],
                            &rawRgba[(y * srcW + srcW - 1) * 4], 4);
            }
        }
        // Pad bottom border if needed
        if (procH > (uint32_t)srcH)
        {
            std::memcpy(&paddedBuffer[srcH * procW * 4],
                        &paddedBuffer[(srcH - 1) * procW * 4], (size_t)procW * 4);
        }
        inBuffer = paddedBuffer.data();
    }

    // Initialize RTXProcessor
    RTXProcessor rtx;
    RTXProcessConfig rtxCfg = cfg.rtxCfg;
    // For standalone SDR images, TrueHDR is disabled by default to maintain original colors
    if (!cfg.hasExplicitThdr)
    {
        rtxCfg.enableTHDR = false;
    }

    LOG_INFO("Initializing RTX VSR (scale=%.2fx, quality=%d)...", rtxCfg.scaleFactor, rtxCfg.vsrQuality);
    if (!rtx.initialize(0, rtxCfg, procW, procH))
    {
        LOG_ERROR("Failed to initialize RTXProcessor: %s", rtx.lastError().c_str());
        return 1;
    }

    const uint8_t *outData = nullptr;
    uint32_t outW = 0, outH = 0;
    size_t outPitch = 0;

    auto t_proc_start = std::chrono::high_resolution_clock::now();
    if (!rtx.process(inBuffer, procW * 4, outData, outW, outH, outPitch))
    {
        LOG_ERROR("RTX evaluation failed: %s", rtx.lastError().c_str());
        rtx.shutdown();
        return 1;
    }

    auto t_proc_end = std::chrono::high_resolution_clock::now();
    double proc_ms = std::chrono::duration<double, std::milli>(t_proc_end - t_proc_start).count();
    LOG_INFO("GPU super-resolution finished in %.2f ms (output buffer: %dx%d)", proc_ms, outW, outH);

    // If padded or output dimensions need exact crop to targetW x targetH
    std::vector<uint8_t> croppedBuffer;
    const uint8_t *finalSaveData = outData;
    uint32_t finalSaveW = outW;
    uint32_t finalSaveH = outH;

    if (targetW != outW || targetH != outH || outPitch != outW * 4)
    {
        finalSaveW = std::min(targetW, outW);
        finalSaveH = std::min(targetH, outH);
        croppedBuffer.resize((size_t)finalSaveW * finalSaveH * 4);

        for (uint32_t y = 0; y < finalSaveH; ++y)
        {
            std::memcpy(&croppedBuffer[y * finalSaveW * 4],
                        &outData[y * outPitch],
                        (size_t)finalSaveW * 4);
        }
        finalSaveData = croppedBuffer.data();
    }

    LOG_INFO("Saving output image to %s...", outputPath.c_str());
    if (!save_image(outputPath, finalSaveData, (int)finalSaveW, (int)finalSaveH, cfg.imageQuality))
    {
        LOG_ERROR("Failed to save output image: %s", outputPath.c_str());
        rtx.shutdown();
        return 1;
    }

    rtx.shutdown();

    auto t_total_end = std::chrono::high_resolution_clock::now();
    double total_ms = std::chrono::duration<double, std::milli>(t_total_end - t_start).count();

    LOG_INFO("Image processing completed successfully: %dx%d -> %dx%d (total time: %.1f ms)",
             srcW, srcH, finalSaveW, finalSaveH, total_ms);

    return 0;
}
