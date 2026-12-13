#include "input_config.h"
#include "color_utils.h"
#include "logger.h"
#include "audio_config.h"

#include <cmath>
#include <cstring>

extern "C"
{
#include <libavutil/avutil.h>
#include <libavutil/dovi_meta.h>
#include <libavutil/rational.h>
}

// Check if input is a network URL
bool is_network_input(const char *input)
{
    if (!input)
        return false;
    return (std::strncmp(input, "http://", 7) == 0 ||
            std::strncmp(input, "https://", 8) == 0 ||
            std::strncmp(input, "rtmp://", 7) == 0 ||
            std::strncmp(input, "rtsp://", 7) == 0 ||
            std::strncmp(input, "tcp://", 6) == 0 ||
            std::strncmp(input, "udp://", 6) == 0);
}

// Configure input HDR & 10-bit detection without closing/reopening input
bool configure_input_hdr_detection(PipelineConfig &cfg, InputContext &in)
{
    bool inputIsHDR = false;
    bool inputIs10Bit = false;

    if (in.vst && in.vst->codecpar)
    {
        AVPixelFormat pixFmt = (AVPixelFormat)in.vst->codecpar->format;
        inputIs10Bit = is_10bit_or_higher_pix_fmt(pixFmt);
        if (!inputIs10Bit && in.vdec)
        {
            inputIs10Bit = is_10bit_or_higher_pix_fmt(in.vdec->sw_pix_fmt) ||
                           is_10bit_or_higher_pix_fmt(in.vdec->pix_fmt);
        }
        cfg.rtxCfg.inputIs10Bit = inputIs10Bit;

        AVColorTransferCharacteristic trc = in.vst->codecpar->color_trc;
        AVColorPrimaries primaries = in.vst->codecpar->color_primaries;
        AVColorSpace colorspace = in.vst->codecpar->color_space;
        AVColorRange colorRange = in.vst->codecpar->color_range;

        LOG_DEBUG("Input stream color properties: trc=%d, primaries=%d, colorspace=%d, range=%d, 10bit=%d",
                  trc, primaries, colorspace, colorRange, inputIs10Bit ? 1 : 0);

        // Primary detection: transfer characteristic (most reliable for HDR)
        inputIsHDR = (trc == AVCOL_TRC_SMPTE2084) ||  // PQ (HDR10 / DV)
                     (trc == AVCOL_TRC_ARIB_STD_B67); // HLG

        // Inspect stream side data for HDR10/Dolby Vision metadata (handles unspecified trc & DV Profile 5 warning)
        bool hasHdrSideData = false;
        for (int i = 0; i < in.vst->codecpar->nb_coded_side_data; ++i)
        {
            const AVPacketSideData *sd = &in.vst->codecpar->coded_side_data[i];
            if (sd->type == AV_PKT_DATA_MASTERING_DISPLAY_METADATA ||
                sd->type == AV_PKT_DATA_CONTENT_LIGHT_LEVEL)
            {
                hasHdrSideData = true;
            }
            else if (sd->type == AV_PKT_DATA_DOVI_CONF)
            {
                hasHdrSideData = true;
                if (sd->data && sd->size >= sizeof(AVDOVIDecoderConfigurationRecord))
                {
                    const auto *dovi = (const AVDOVIDecoderConfigurationRecord *)sd->data;
                    if (dovi->dv_profile == 5)
                    {
                        LOG_WARN("Dolby Vision Profile 5 (IPTPQc2) detected! Standard YUV BT.2020 conversion "
                                 "and NVENC cannot preserve Profile 5 colorspace or DV RPU.");
                    }
                    else
                    {
                        LOG_WARN("Dolby Vision Profile %u detected: base HDR10 layer will be preserved, "
                                 "but NVENC does not encode DV RPU dynamic metadata.",
                                 (unsigned)dovi->dv_profile);
                    }
                }
            }
        }

        // Secondary detection when transfer characteristic is unspecified in container
        if (!inputIsHDR && trc == AVCOL_TRC_UNSPECIFIED && hasHdrSideData)
        {
            LOG_INFO("Transfer characteristic unspecified, but HDR mastering/CLL/DV side data found; treating input as HDR.");
            inputIsHDR = true;
        }
    }

    if (inputIsHDR)
    {
        if (cfg.rtxCfg.enableTHDR)
        {
            LOG_INFO("Input content is HDR (transfer characteristic: %s). Disabling THDR to preserve HDR metadata.",
                     (in.vst && in.vst->codecpar && in.vst->codecpar->color_trc == AVCOL_TRC_ARIB_STD_B67)
                         ? "HLG"
                         : "PQ/HDR10");
            cfg.rtxCfg.enableTHDR = false;
        }
        // NOTE: Do NOT close & reopen input here! FFmpeg NVDEC automatically negotiates
        // properly aligned P010LE hardware frames for 10-bit streams without reopening connections.
        LOG_INFO("HDR input detected: preserving 10-bit HDR pipeline (no input reopen)");
    }
    else if (inputIs10Bit && !cfg.rtxCfg.enableTHDR)
    {
        LOG_INFO("10-bit SDR input detected (THDR disabled): preserving full 10-bit Main10 pipeline");
    }

    return inputIsHDR;
}

// Auto-disable VSR only when upscaling inputs that exceed 4K or would exceed HEVC 8K hardware limits
void configure_vsr_auto_disable(PipelineConfig &cfg, const InputContext &in)
{
    if (!cfg.rtxCfg.enableVSR)
        return;

    // Never auto-disable 1x AI repair/de-artifacting mode (--scale 1.0)
    if (cfg.rtxCfg.scaleFactor <= 1.05f)
        return;

    int w = in.vdec->width;
    int h = in.vdec->height;
    int dstW = (int)std::round((double)w * cfg.rtxCfg.scaleFactor);
    int dstH = (int)std::round((double)h * cfg.rtxCfg.scaleFactor);

    // Disable upscaling if source is already strictly larger than 4K (e.g. 5K/6K/8K)
    // or if target dimensions exceed NVENC HEVC 8K limits (8192x8192, max 8K UHD 7680x4320 / 4320x7680)
    bool gt4k = (w > 3840 && h > 2160) || (w > 2160 && h > 3840);
    bool exceeds8k = (dstW > 8192 || dstH > 8192 || (int64_t)dstW * dstH > 8192LL * 4320LL);
    if (gt4k || exceeds8k)
    {
        LOG_INFO("Input %dx%d with scale %.2fx (target %dx%d) exceeds VSR/8K upscale threshold; disabling VSR.",
                 w, h, cfg.rtxCfg.scaleFactor, dstW, dstH);
        cfg.rtxCfg.enableVSR = false;
    }
}

// Configure audio processing
void configure_audio_processing(PipelineConfig &cfg, InputContext &in, OutputContext &out)
{
    if (cfg.ffCompatible)
    {
        LOG_DEBUG("Compatibility mode enabled, configuring audio...");

        AudioParameters audioParams;
        audioParams.codec = cfg.audioCodec;
        audioParams.channels = cfg.audioChannels;
        audioParams.bitrate = cfg.audioBitrate;
        audioParams.sampleRate = cfg.audioSampleRate;
        audioParams.filter = cfg.audioFilter;
        audioParams.streamMaps = cfg.streamMaps;

        configure_audio_from_params(audioParams, out);
        LOG_DEBUG("Audio config completed, enabled=%s", out.audioConfig.enabled ? "true" : "false");

        if (out.audioConfig.enabled)
        {
            // Stream mappings are now applied in open_output(), no need to call here

            // Skip encoder setup for copy mode (audio will be copied directly)
            if (out.audioConfig.codec == "copy")
            {
                LOG_DEBUG("Audio copy mode enabled, skipping encoder setup");
            }
            else
            {
                // Setup encoders for all streams that need re-encoding
                LOG_DEBUG("Setting up multi-stream audio encoders...");
                if (!setup_audio_encoders(in, out))
                {
                    LOG_WARN("Failed to setup audio encoders, disabling audio processing");
                    out.audioConfig.enabled = false;
                }
                else
                {
                    LOG_DEBUG("Multi-stream audio encoder setup complete");

                    // Setup decoders for all streams marked PROCESS_AUDIO
                    LOG_DEBUG("Setting up audio decoders...");
                    if (!setup_audio_decoders(in, out))
                    {
                        LOG_WARN("Failed to setup audio decoders, disabling audio processing");
                        out.audioConfig.enabled = false;
                    }
                    else
                    {
                        LOG_DEBUG("Audio decoder setup complete");
                    }
                }
            }
        }
    }
    LOG_DEBUG("Audio configuration complete, proceeding...");
}

// Setup progress tracking
int64_t setup_progress_tracking(const InputContext &in, const AVRational &fr)
{
    int64_t total_frames = 0;
    if (in.vst->nb_frames > 0)
    {
        total_frames = in.vst->nb_frames;
    }
    else
    {
        int64_t duration_us = 0;
        if (in.vst->duration > 0 && in.vst->duration != AV_NOPTS_VALUE)
        {
            // Use integer rescaling instead of floating-point to avoid precision loss
            duration_us = av_rescale_q(in.vst->duration, in.vst->time_base, {1, AV_TIME_BASE});
        }
        else if (in.fmt->duration != AV_NOPTS_VALUE)
        {
            duration_us = in.fmt->duration;
        }

        // Account for input seeking: subtract seek offset from total duration
        if (in.seek_offset_us > 0)
        {
            duration_us -= in.seek_offset_us;
            if (duration_us < 0)
            {
                duration_us = 0;
            }
        }

        if (duration_us > 0 && fr.num > 0 && fr.den > 0)
        {
            // Calculate frames using integer rescaling: duration * framerate
            // av_rescale_q(duration_us, {1, AV_TIME_BASE}, frame_rate) gives frame count
            total_frames = av_rescale_q(duration_us, {1, AV_TIME_BASE}, av_inv_q(fr));
        }
    }
    return total_frames;
}
