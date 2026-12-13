#include "output_config.h"
#include "logger.h"
#include "utils.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <system_error>

extern "C"
{
#include <libavutil/opt.h>
#include <libavutil/hwcontext.h>
#include <libavutil/hwcontext_cuda.h>
#include <libavutil/mastering_display_metadata.h>
}

// Check if HLS output will be used
bool will_use_hls_output(const PipelineConfig &cfg)
{
    const bool format_requests_hls = !cfg.outputFormatName.empty() && lowercase_copy(cfg.outputFormatName) == "hls";

    if (cfg.outputPath && *cfg.outputPath)
    {
        std::filesystem::path playlistPath(cfg.outputPath);
        const std::string extLower = lowercase_copy(playlistPath.extension().string());
        return format_requests_hls || (extLower == ".m3u8" || extLower == ".m3u");
    }

    return format_requests_hls;
}

// Configure HLS muxing options
void finalize_hls_options(PipelineConfig *cfg, OutputContext *out)
{
    HlsMuxOptions hlsOpts;

    const bool format_requests_hls = !cfg->outputFormatName.empty() && lowercase_copy(cfg->outputFormatName) == "hls";

    if (cfg->outputPath && *cfg->outputPath)
    {
        std::filesystem::path playlistPath(cfg->outputPath);
        const std::string extLower = lowercase_copy(playlistPath.extension().string());

        if (format_requests_hls && (extLower != ".m3u8" && extLower != ".m3u"))
        {
            throw std::runtime_error("Output path must have .m3u8 or .m3u extension when HLS is requested");
        }
        else if (!format_requests_hls && (extLower != ".m3u8" && extLower != ".m3u"))
        {
            return;
        }
    }

    hlsOpts.enabled = true;
    hlsOpts.overwrite = cfg->overwrite;
    hlsOpts.autoDiscontinuity = !cfg->ffCompatible;

    // Parse playlist path (skip directory creation for pipe output)
    std::filesystem::path playlistPath(cfg->outputPath);
    std::filesystem::path playlistDir = playlistPath.parent_path();

    if (!is_pipe_output(cfg->outputPath))
    {
        if (!playlistDir.empty())
        {
            std::error_code ec;
            std::filesystem::create_directories(playlistDir, ec);
            if (ec)
            {
                throw std::runtime_error("Failed to create HLS output directory: " + playlistDir.string() + " (" + ec.message() + ")");
            }
        }
    }
    std::string playlistStem = playlistPath.stem().string();

    // Set the segment type to fmp4 if it's not set
    std::string segmentTypeLower = lowercase_copy(cfg->hlsSegmentType);
    if (segmentTypeLower.empty())
    {
        cfg->hlsSegmentType = "fmp4";
        segmentTypeLower = "fmp4";
    }
    bool useFmp4 = (segmentTypeLower == "fmp4");
    if (!useFmp4 && segmentTypeLower != "mpegts")
    {
        cfg->hlsSegmentType = "mpegts";
        segmentTypeLower = "mpegts";
        useFmp4 = false;
    }
    hlsOpts.segmentType = segmentTypeLower;

    if (!cfg->hlsSegmentFilename.empty())
    {
        hlsOpts.segmentFilename = cfg->hlsSegmentFilename;
    }
    else
    {
        const std::string segmentExt = useFmp4 ? ".m4s" : ".ts";
        const std::string pattern = playlistStem.empty() ? (std::string("segment_%05d") + segmentExt)
                                                         : (playlistStem + "_%05d" + segmentExt);
        std::filesystem::path segPath = playlistDir.empty() ? std::filesystem::path(pattern) : (playlistDir / pattern);
        hlsOpts.segmentFilename = segPath.string();
    }

    if (useFmp4 && !cfg->hlsInitFilename.empty())
    {
        hlsOpts.initFilename = cfg->hlsInitFilename;
    }
    else if (useFmp4)
    {
        const std::string initName = playlistStem.empty() ? "init.mp4" : (playlistStem + "_init.mp4");
        std::filesystem::path initPath = playlistDir.empty() ? std::filesystem::path(initName) : (playlistDir / initName);
        hlsOpts.initFilename = initPath.string();
    }

    if (cfg->hlsTime <= 0)
        hlsOpts.hlsTime = 4;
    else
        hlsOpts.hlsTime = cfg->hlsTime;

    if (cfg->hlsListSize < 0)
        hlsOpts.listSize = 0;
    else
        hlsOpts.listSize = cfg->hlsListSize;

    if (cfg->hlsStartNumber < 0)
        hlsOpts.startNumber = 0;
    else
        hlsOpts.startNumber = cfg->hlsStartNumber;

    if (cfg->maxDelay >= 0)
        hlsOpts.maxDelay = cfg->maxDelay;

    if (cfg->hlsPlaylistType.empty())
        hlsOpts.playlistType = "";
    else
        hlsOpts.playlistType = cfg->hlsPlaylistType;

    hlsOpts.customFlags = cfg->hlsFlags;
    hlsOpts.segmentOptions = cfg->hlsSegmentOptions;

    out->hlsOptions = hlsOpts;
}

// Calculate smart bitrate based on codec, features, and config
static int64_t calculate_smart_bitrate(const InputContext &in, const PipelineConfig &cfg, bool inputIsHDR)
{
    // Check for user override
    if (cfg.targetBitrate > 0) {
        LOG_VERBOSE("Using user-specified bitrate: %.2f Mbps", cfg.targetBitrate / 1000000.0);
        return cfg.targetBitrate;
    }

    // Detect input codec
    bool is_h265 = (in.vst->codecpar->codec_id == AV_CODEC_ID_HEVC ||
                    in.vst->codecpar->codec_id == AV_CODEC_ID_H265);

    // Check features
    bool has_upscale = cfg.rtxCfg.enableVSR && (cfg.rtxCfg.scaleFactor > 1.05f);
    bool has_thdr = cfg.rtxCfg.enableTHDR;

    // Base multiplier from config (supports fractional values like 1.5, 2.5)
    double multiplier = cfg.targetBitrateMultiplier;

    // Apply codec and feature-aware scaling
    double feature_scale = 1.0;
    if (has_upscale && has_thdr) {
        feature_scale = is_h265 ? 1.5 : 2.0;
    } else if (has_upscale) {
        feature_scale = is_h265 ? 1.2 : 1.5;
    } else if (has_thdr) {
        feature_scale = is_h265 ? 1.1 : 1.3;
    } else {
        feature_scale = is_h265 ? 0.8 : 1.0;
    }

    // Scale continuously with custom --scale factor (normalized around 2.0x baseline)
    if (has_upscale) {
        double scale_adj = std::pow((double)cfg.rtxCfg.scaleFactor / 2.0, 1.5);
        scale_adj = std::max(0.5, std::min(2.5, scale_adj));
        feature_scale *= scale_adj;
    }

    multiplier *= feature_scale;

    // HDR input adjustment
    if (inputIsHDR) {
        multiplier *= 0.8;
    }

    // Prefer video stream bitrate over container bitrate (avoids inflating bitrate due to TrueHD/DTS-HD audio)
    int64_t input_bitrate = (in.vst && in.vst->codecpar && in.vst->codecpar->bit_rate > 0)
                                ? in.vst->codecpar->bit_rate
                                : in.fmt->bit_rate;
    int64_t target_bitrate;

    if (input_bitrate > 0) {
        target_bitrate = (int64_t)(input_bitrate * multiplier);
    } else {
        target_bitrate = 25000000; // 25 Mbps fallback
    }

    // Detailed logging
    LOG_VERBOSE("Bitrate calc: codec=%s, upscale=%d (%.2fx), thdr=%d, inputHDR=%d",
                is_h265 ? "H265" : "H264/other", has_upscale, cfg.rtxCfg.scaleFactor, has_thdr, inputIsHDR);
    LOG_VERBOSE("  base_mult=%.2f, feature_scale=%.2f, final_mult=%.2f",
                cfg.targetBitrateMultiplier, feature_scale, multiplier);
    LOG_VERBOSE("  input=%.2f Mbps, target=%.2f Mbps",
                input_bitrate / 1000000.0, target_bitrate / 1000000.0);

    return target_bitrate;
}

// Configure video encoder
AVBufferRef *configure_video_encoder(PipelineConfig &cfg, InputContext &in, OutputContext &out,
                                     bool inputIsHDR, bool output10Bit,
                                     const OutputColorSpec &outColorSpec,
                                     bool use_cuda_path, int dstW, int dstH,
                                     const AVRational &fr, bool hls_enabled, bool mux_is_isobmff)
{
    LOG_DEBUG("Configuring HEVC encoder...");
    out.venc->codec_id = AV_CODEC_ID_HEVC;
    out.venc->width = dstW;
    out.venc->height = dstH;

    // Preserve Sample Aspect Ratio (SAR) for anamorphic videos (DVD, 1440x1080 Blu-ray, etc.)
    AVRational sar = (in.vst && in.vst->sample_aspect_ratio.num > 0 && in.vst->sample_aspect_ratio.den > 0)
                         ? in.vst->sample_aspect_ratio
                         : in.vdec->sample_aspect_ratio;
    if (sar.num > 0 && sar.den > 0)
    {
        out.venc->sample_aspect_ratio = sar;
        out.vstream->sample_aspect_ratio = sar;
        LOG_DEBUG("Preserved video SAR: %d:%d", sar.num, sar.den);
    }

    // Encoder timebase configuration:
    // Priority: If CFR is enabled, use 1/fr so encoder emits timestamps in CFR ticks.
    // Otherwise: HLS keeps framerate-based TB (set earlier), Non-HLS uses input stream TB for -copyts compat.
    bool cfr_enabled = (cfg.vsync == "cfr" || cfg.vsync == "0");
    if (cfr_enabled)
    {
        // Prefer input timebase if it produces an integer ticks-per-frame for CFR
        // Condition: (tb_den * fr.den) % fr.num == 0
        int tb_den = in.vst->time_base.den;
        if (tb_den > 0 && ( (int64_t)tb_den * fr.den ) % fr.num == 0)
        {
            out.venc->time_base = in.vst->time_base;
            out.vstream->time_base = out.venc->time_base;
            int64_t tpf = ((int64_t)tb_den * fr.den) / fr.num;
            LOG_INFO("CFR: Using input timebase %d/%d with ticks_per_frame=%lld", out.venc->time_base.num, out.venc->time_base.den, (long long)tpf);
        }
        else
        {
            // Fallback: integer timescale so each frame maps to an exact integer number of ticks
            // For fr=num/den, choose timescale=num*den and ticks_per_frame=den*den (exact integer)
            int64_t timescale = (int64_t)fr.num * fr.den;
            out.venc->time_base = {1, (int)timescale};
            out.vstream->time_base = out.venc->time_base;
            LOG_INFO("CFR: Using integer timescale, encoder/stream time_base %d/%d", out.venc->time_base.num, out.venc->time_base.den);
        }
    }
    else if (!hls_enabled)
    {
        // Non-HLS: Override to use input stream timebase
        out.venc->time_base = in.vst->time_base;
        out.vstream->time_base = out.venc->time_base;
        LOG_DEBUG("Non-HLS: Using input stream timebase %d/%d for encoder",
                  out.venc->time_base.num, out.venc->time_base.den);
    }
    else
    {
        // HLS without CFR: Keep the framerate-based timebase (set earlier)
        LOG_INFO("HLS: Using framerate-based encoder timebase %d/%d",
                 out.venc->time_base.num, out.venc->time_base.den);
    }
    out.venc->framerate = fr;

    if (use_cuda_path)
    {
        out.venc->pix_fmt = AV_PIX_FMT_CUDA;
    }
    else
    {
        out.venc->pix_fmt = output10Bit ? AV_PIX_FMT_P010LE : AV_PIX_FMT_NV12;
    }

    // For HLS, align GOP with segment duration
    // If -g was used (gopFrames >= 0), use frames directly; otherwise convert seconds to frames
    int gop_duration_sec = cfg.gop;
    int gop_size_frames;

    if (cfg.gopFrames >= 0)
    {
        // FFmpeg-compatible -g flag was used (GOP in frames)
        gop_size_frames = cfg.gopFrames;
        gop_duration_sec = (int)((double)gop_size_frames * fr.den / fr.num);
    }
    else
    {
        // --nvenc-gop was used (GOP in seconds)
        gop_size_frames = cfg.gop * fr.num / std::max(1, fr.den);
    }

    if (hls_enabled && out.hlsOptions.hlsTime > 0 && cfg.gopFrames < 0)
    {
        gop_duration_sec = out.hlsOptions.hlsTime;

        // Calculate GOP size using integer rescaling for precision
        // For 23.976fps (24000/1001): av_rescale(3, 24000, 1001) = 72
        // Formula: (duration_sec * framerate.num + framerate.den/2) / framerate.den
        gop_size_frames = av_rescale(gop_duration_sec, fr.num, fr.den);

        // Calculate FPS for warning message (display only, not used in timestamp calculations)
        double fps = (double)fr.num / fr.den;
        if (fps > 50 && gop_duration_sec > 2)
        {
            LOG_WARN("High frame rate (%.1f fps) with %d-sec segments may cause periodic slowdowns",
                     fps, gop_duration_sec);
            LOG_WARN("Consider using -hls_time 2 for better performance at high FPS");
        }

        LOG_INFO("Aligning GOP size (%d sec = %d frames) with HLS segment duration",
                 gop_duration_sec, gop_size_frames);
    }

    out.venc->gop_size = gop_size_frames;
    out.venc->max_b_frames = cfg.bframes;
    if (cfg.keyintMin >= 0)
    {
        // keyint_min is an AVCodecContext field, not an NVENC priv_data option
        out.venc->keyint_min = cfg.keyintMin;
        LOG_VERBOSE("Set keyint_min=%d frames", cfg.keyintMin);
    }

    // Apply unified output colorimetry (guaranteed to match CUDA/SWS conversion kernels)
    out.venc->color_range = outColorSpec.range;
    out.venc->color_trc = outColorSpec.trc;
    out.venc->color_primaries = outColorSpec.primaries;
    out.venc->colorspace = outColorSpec.colorspace;
    out.venc->chroma_sample_location = outColorSpec.chromaLocation;

    if ((out.fmt->oformat->flags & AVFMT_GLOBALHEADER) || !mux_is_isobmff || hls_enabled)
    {
        out.venc->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    }

    int64_t target_bitrate = calculate_smart_bitrate(in, cfg, inputIsHDR);

    // If explicit target bitrate was provided while rate control is quality-based (cq/constqp), switch to VBR
    if (cfg.targetBitrate > 0 && (cfg.rc == "constqp" || cfg.rc == "cq" || cfg.rc == "vbr_cq"))
    {
        cfg.rc = "vbr";
        LOG_INFO("Explicit target bitrate (%.2f Mbps) specified, switching rate control to VBR",
                 cfg.targetBitrate / 1000000.0);
    }

    if (cfg.gopFrames >= 0)
    {
        LOG_VERBOSE("Encoder settings - tune: %s, preset: %s, rc: %s, qp/cq: %d, gop: %d frames (via -g), bframes: %d, 10bit: %d",
                    cfg.tune.c_str(), cfg.preset.c_str(), cfg.rc.c_str(), cfg.qp, gop_size_frames, cfg.bframes, output10Bit ? 1 : 0);
    }
    else
    {
        LOG_VERBOSE("Encoder settings - tune: %s, preset: %s, rc: %s, qp/cq: %d, gop: %d sec (%d frames), bframes: %d, 10bit: %d",
                    cfg.tune.c_str(), cfg.preset.c_str(), cfg.rc.c_str(), cfg.qp, cfg.gop, gop_size_frames, cfg.bframes, output10Bit ? 1 : 0);
    }

    const bool is_nvenc = (out.venc->codec && out.venc->codec->name &&
                           std::strstr(out.venc->codec->name, "nvenc") != nullptr);
    const bool is_above_4k = ((int64_t)dstW * dstH) > (4096LL * 2160LL);
    int effective_async_depth = is_above_4k ? 2 : 4;
    int effective_lookahead = 0;

    if (is_nvenc)
    {
        av_opt_set(out.venc->priv_data, "tune", cfg.tune.c_str(), 0);
        av_opt_set(out.venc->priv_data, "preset", cfg.preset.c_str(), 0);

        const bool is_cq_mode = (cfg.rc == "cq" || cfg.rc == "vbr_cq");
        const bool is_cbr_mode = (cfg.rc == "cbr");
        const bool is_vbr_mode = (cfg.rc == "vbr" || cfg.rc == "vbr_hq");
        const bool is_constqp_mode = (cfg.rc == "constqp");

        if (is_cq_mode)
        {
            // Constant Quality VBR (-rc vbr -cq <val> -b:v 0): enables spatial-aq, temporal-aq, lookahead & multipass
            av_opt_set(out.venc->priv_data, "rc", "vbr", 0);
            av_opt_set_int(out.venc->priv_data, "cq", cfg.qp, 0);
            out.venc->bit_rate = 0;
            if (cfg.maxBitrate > 0)
            {
                out.venc->rc_max_rate = cfg.maxBitrate;
                out.venc->rc_buffer_size = (int)std::min<int64_t>(cfg.maxBitrate * 2, (int64_t)INT_MAX);
                LOG_VERBOSE("VBR CQ: cq=%d, maxrate=%.2f Mbps", cfg.qp, cfg.maxBitrate / 1000000.0);
            }
            else
            {
                LOG_VERBOSE("VBR CQ: cq=%d (unconstrained quality target)", cfg.qp);
            }
        }
        else if (is_cbr_mode)
        {
            av_opt_set(out.venc->priv_data, "rc", "cbr", 0);
            out.venc->bit_rate = target_bitrate;
            // rc_max_rate & rc_buffer_size are AVCodecContext fields (NOT NVENC priv_data options!)
            out.venc->rc_max_rate = target_bitrate;
            int64_t bufsize = target_bitrate * 2;
            out.venc->rc_buffer_size = (int)std::min<int64_t>(bufsize, (int64_t)INT_MAX);
            LOG_VERBOSE("CBR: bitrate=%.2f Mbps, bufsize=%.2f Mbps",
                        target_bitrate / 1000000.0, bufsize / 1000000.0);
        }
        else if (is_vbr_mode)
        {
            av_opt_set(out.venc->priv_data, "rc", cfg.rc.c_str(), 0);
            out.venc->bit_rate = target_bitrate;

            int64_t maxrate = (cfg.maxBitrate > 0) ? cfg.maxBitrate : (int64_t)(target_bitrate * 3.0);
            if (maxrate < target_bitrate)
            {
                LOG_WARN("VBR maxrate (%.2f Mbps) < target (%.2f Mbps), adjusting to target",
                         maxrate / 1000000.0, target_bitrate / 1000000.0);
                maxrate = target_bitrate;
            }
            int64_t bufsize = maxrate * 2;
            out.venc->rc_max_rate = maxrate;
            out.venc->rc_buffer_size = (int)std::min<int64_t>(bufsize, (int64_t)INT_MAX);

            double variance_pct = ((double)(maxrate - target_bitrate) / target_bitrate) * 100.0;
            LOG_VERBOSE("VBR: target=%.2f Mbps, maxrate=%.2f Mbps (+%.1f%%), bufsize=%.2f Mbps",
                        target_bitrate / 1000000.0, maxrate / 1000000.0, variance_pct, bufsize / 1000000.0);
        }
        else
        {
            // Explicit constqp (or user-specified rc mode)
            av_opt_set(out.venc->priv_data, "rc", cfg.rc.c_str(), 0);
            av_opt_set_int(out.venc->priv_data, "qp", cfg.qp, 0);
            out.venc->bit_rate = 0;
        }

        // Enable psychovisual AQ, lookahead, and 2-pass rate control for non-constqp modes
        // (NVENC ignores/disables temporal-aq and lookahead in constqp mode)
        if (!is_constqp_mode)
        {
            av_opt_set(out.venc->priv_data, "spatial-aq", "1", 0);
            av_opt_set_int(out.venc->priv_data, "aq-strength", 8, 0);
            av_opt_set(out.venc->priv_data, "temporal-aq", "1", 0);
            av_opt_set(out.venc->priv_data, "multipass", "qres", 0);

            int desired_lookahead = is_above_4k ? 8 : 20;
            if (gop_size_frames > 1)
                desired_lookahead = std::min(desired_lookahead, gop_size_frames - 1);
            effective_lookahead = std::max(0, desired_lookahead);
            if (effective_lookahead > 0)
            {
                av_opt_set_int(out.venc->priv_data, "rc-lookahead", effective_lookahead, 0);
            }
        }

        av_opt_set_int(out.venc->priv_data, "async_depth", effective_async_depth, 0);

        // Enable B-frame as reference when >= 2 B-frames are configured (improves HEVC compression efficiency)
        if (cfg.bframes >= 2)
        {
            av_opt_set(out.venc->priv_data, "b_ref_mode", "middle", 0);
        }

        // Apply no-scenecut if explicitly requested OR for HLS mode
        if (cfg.noScenecut || hls_enabled)
        {
            av_opt_set(out.venc->priv_data, "no-scenecut", "1", 0);
            LOG_VERBOSE("Set no-scenecut=1 (disables adaptive I-frame insertion)");
        }

        // Apply forced-idr if explicitly requested OR for HLS mode
        if (cfg.forcedIdr || hls_enabled)
        {
            av_opt_set(out.venc->priv_data, "forced-idr", "1", 0);
            LOG_VERBOSE("Set forced-idr=1 (forces IDR frames at GOP boundaries)");
        }

        // HLS-specific: always enable strict_gop for segment alignment
        if (hls_enabled)
        {
            av_opt_set(out.venc->priv_data, "strict_gop", "1", 0);
            LOG_INFO("HLS: GOP size=%d frames (%.2f sec), forced-idr=1, strict_gop=1, no-scenecut=1",
                     gop_size_frames, (double)gop_size_frames * fr.den / fr.num);
            LOG_INFO("Expected: I-frame every %d frames, P/B-frames in between (max_b_frames=%d)",
                     gop_size_frames, cfg.bframes);
        }

        av_opt_set(out.venc->priv_data, "profile", output10Bit ? "main10" : "main", 0);
    }
    else
    {
        // Software fallback (e.g., libx265)
        out.venc->bit_rate = target_bitrate;
        if (cfg.scThreshold >= 0)
        {
            av_opt_set_int(out.venc->priv_data, "sc_threshold", cfg.scThreshold, 0);
        }
        av_opt_set(out.venc->priv_data, "profile", output10Bit ? "main10" : "main", 0);
    }

    AVBufferRef *enc_hw_frames = nullptr;
    if (use_cuda_path)
    {
        enc_hw_frames = av_hwframe_ctx_alloc(in.hw_device_ctx);
        if (!enc_hw_frames)
            throw std::runtime_error("av_hwframe_ctx_alloc failed for encoder");
        AVHWFramesContext *fctx = (AVHWFramesContext *)enc_hw_frames->data;
        fctx->format = AV_PIX_FMT_CUDA;
        fctx->sw_format = output10Bit ? AV_PIX_FMT_P010LE : AV_PIX_FMT_NV12;
        fctx->width = dstW;
        fctx->height = dstH;
        // Ensure surface pool covers lookahead + B-frame reorder + async_depth + headroom
        int required_pool = effective_lookahead + std::max(0, cfg.bframes) + effective_async_depth + 8;
        fctx->initial_pool_size = std::max(required_pool, is_above_4k ? 20 : 32);
        ff_check(av_hwframe_ctx_init(enc_hw_frames), "init encoder hwframe ctx");
        out.venc->hw_frames_ctx = av_buffer_ref(enc_hw_frames);
    }

    ff_check(avcodec_open2(out.venc, out.venc->codec, nullptr), "open encoder");
    LOG_VERBOSE("Pipeline: decode=%s, colorspace+scale+pack=%s, out_format=%s, matrix=%s",
                (in.vdec->hw_device_ctx ? "GPU(NVDEC)" : "CPU"),
                (use_cuda_path ? "GPU(RTX/CUDA zero-copy)" : "CPU(SWS)"),
                (output10Bit ? "P010(10-bit)" : "NV12(8-bit)"),
                color_matrix_name(outColorSpec.convParams.matrix));

    return enc_hw_frames;
}

// Configure stream metadata
void configure_stream_metadata(InputContext &in, OutputContext &out, PipelineConfig &cfg,
                               bool inputIsHDR, const OutputColorSpec &outColorSpec,
                               bool mux_is_isobmff, bool hls_enabled)
{
    bool outputHDR = cfg.rtxCfg.enableTHDR || inputIsHDR;

    ff_check(avcodec_parameters_from_context(out.vstream->codecpar, out.venc), "enc params to stream");
    if (out.vstream->codecpar->extradata_size == 0 || out.vstream->codecpar->extradata == nullptr)
    {
        throw std::runtime_error("HEVC encoder did not provide extradata; required for Matroska outputs");
    }
    LOG_DEBUG("Encoder extradata size: %d bytes", out.vstream->codecpar->extradata_size);
    if (out.vstream->codecpar->extradata_size >= 4)
    {
        const uint8_t *ed = out.vstream->codecpar->extradata;
        LOG_DEBUG("Extradata head: %02X %02X %02X %02X", ed[0], ed[1], ed[2], ed[3]);
    }

    if (out.vstream->codecpar)
    {
        if (mux_is_isobmff)
        {
            out.vstream->codecpar->codec_tag = MKTAG('h', 'v', 'c', '1');
        }
        else
        {
            out.vstream->codecpar->codec_tag = 0;
        }
        out.vstream->codecpar->color_range = outColorSpec.range;
        out.vstream->codecpar->color_trc = outColorSpec.trc;
        out.vstream->codecpar->color_primaries = outColorSpec.primaries;
        out.vstream->codecpar->color_space = outColorSpec.colorspace;
        out.vstream->codecpar->chroma_location = outColorSpec.chromaLocation;

        if (out.venc->sample_aspect_ratio.num > 0 && out.venc->sample_aspect_ratio.den > 0)
        {
            out.vstream->sample_aspect_ratio = out.venc->sample_aspect_ratio;
            out.vstream->codecpar->sample_aspect_ratio = out.venc->sample_aspect_ratio;
        }
    }

    // Preserve display rotation/orientation matrix (e.g., portrait smartphone videos)
    copy_stream_display_matrix(in.vst, out.vstream);

    if (outputHDR)
    {
        if (inputIsHDR)
        {
            // HDR→HDR passthrough: Preserve original mastering display metadata
            LOG_INFO("Preserving HDR mastering metadata from input stream");
            bool metadata_preserved = copy_stream_hdr_metadata(in.vst, out.vstream);

            // Fallback: If no metadata found in input, generate conservative defaults
            if (!metadata_preserved)
            {
                LOG_WARN("HDR input lacks mastering metadata, generating conservative defaults");
                add_mastering_and_cll(out.vstream, 4000);
            }
        }
        else
        {
            // SDR→HDR (THDR): Generate synthetic metadata based on tone mapping target
            LOG_INFO("Generating HDR mastering metadata for THDR tone mapping (target: %d nits)",
                     cfg.rtxCfg.thdrMaxLuminance);
            add_mastering_and_cll(out.vstream, cfg.rtxCfg.thdrMaxLuminance);
        }
    }
}
