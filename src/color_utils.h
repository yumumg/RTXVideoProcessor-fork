#pragma once

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
#include <libavutil/pixdesc.h>
#include <libavutil/pixfmt.h>
#include <libswscale/swscale.h>
}

#include "cuda_kernels.h"

struct OutputColorSpec
{
    AVColorSpace colorspace = AVCOL_SPC_BT709;
    AVColorPrimaries primaries = AVCOL_PRI_BT709;
    AVColorTransferCharacteristic trc = AVCOL_TRC_BT709;
    AVColorRange range = AVCOL_RANGE_MPEG;
    AVChromaLocation chromaLocation = AVCHROMA_LOC_LEFT;
    ColorConvParams convParams{};
};

inline bool is_10bit_or_higher_pix_fmt(AVPixelFormat fmt)
{
    if (fmt == AV_PIX_FMT_NONE)
        return false;
    const AVPixFmtDescriptor *desc = av_pix_fmt_desc_get(fmt);
    if (!desc || desc->nb_components <= 0)
        return false;
    return desc->comp[0].depth > 8;
}

inline int color_matrix_to_sws_cs(ColorMatrix matrix)
{
    switch (matrix)
    {
    case ColorMatrix::BT2020:
        return SWS_CS_BT2020;
    case ColorMatrix::BT601:
        return SWS_CS_ITU601;
    case ColorMatrix::BT709:
    default:
        return SWS_CS_ITU709;
    }
}

inline const char *color_matrix_name(ColorMatrix matrix)
{
    switch (matrix)
    {
    case ColorMatrix::BT2020:
        return "BT.2020";
    case ColorMatrix::BT601:
        return "BT.601";
    case ColorMatrix::BT709:
    default:
        return "BT.709";
    }
}

// Resolve actual input colorimetry dynamically from decoded AVFrame (VUI bitstream) with fallback
// to container AVCodecParameters and ITU standard defaults (SD -> BT.601, HDR -> BT.2020).
inline ColorConvParams resolve_input_color_params(const AVFrame *frame,
                                                  const AVCodecParameters *codecpar,
                                                  bool inputIsHDR)
{
    ColorConvParams p{};

    AVColorSpace spc = (frame && frame->colorspace != AVCOL_SPC_UNSPECIFIED)
                           ? frame->colorspace
                           : (codecpar ? codecpar->color_space : AVCOL_SPC_UNSPECIFIED);

    int w = frame ? frame->width : (codecpar ? codecpar->width : 0);
    int h = frame ? frame->height : (codecpar ? codecpar->height : 0);

    if (spc == AVCOL_SPC_BT2020_NCL || spc == AVCOL_SPC_BT2020_CL)
    {
        p.matrix = ColorMatrix::BT2020;
    }
    else if (spc == AVCOL_SPC_SMPTE170M || spc == AVCOL_SPC_BT470BG || spc == AVCOL_SPC_SMPTE240M)
    {
        p.matrix = ColorMatrix::BT601;
    }
    else if (spc == AVCOL_SPC_BT709)
    {
        p.matrix = ColorMatrix::BT709;
    }
    else // AVCOL_SPC_UNSPECIFIED or unknown
    {
        if (inputIsHDR)
            p.matrix = ColorMatrix::BT2020;
        else if (w > 0 && h > 0 && w < 1280 && h < 720)
            p.matrix = ColorMatrix::BT601;
        else
            p.matrix = ColorMatrix::BT709;
    }

    AVColorRange rng = (frame && frame->color_range != AVCOL_RANGE_UNSPECIFIED)
                           ? frame->color_range
                           : (codecpar ? codecpar->color_range : AVCOL_RANGE_UNSPECIFIED);
    p.fullRange = (rng == AVCOL_RANGE_JPEG);

    AVChromaLocation loc = (frame && frame->chroma_location != AVCHROMA_LOC_UNSPECIFIED)
                               ? frame->chroma_location
                               : (codecpar ? codecpar->chroma_location : AVCHROMA_LOC_UNSPECIFIED);
    if (loc == AVCHROMA_LOC_TOPLEFT)
    {
        p.chromaSiting = ChromaSiting::TOPLEFT;
    }
    else if (loc == AVCHROMA_LOC_CENTER)
    {
        p.chromaSiting = ChromaSiting::CENTER;
    }
    else if (loc == AVCHROMA_LOC_LEFT)
    {
        p.chromaSiting = ChromaSiting::LEFT;
    }
    else // AVCHROMA_LOC_UNSPECIFIED
    {
        // HEVC HDR10 (BT.2020 PQ/HLG) defaults to Type 2 top-left co-sited chroma; SDR uses left
        p.chromaSiting = (inputIsHDR && p.matrix == ColorMatrix::BT2020)
                             ? ChromaSiting::TOPLEFT
                             : ChromaSiting::LEFT;
    }

    return p;
}

// Single source of truth for output color metadata AND pixel-conversion matrix/siting.
// Guarantees encoder VUI/container tags ALWAYS match the exact matrix/siting written by kernels/swscale.
inline OutputColorSpec resolve_output_color_spec(const AVCodecParameters *inpar,
                                                 bool inputIsHDR,
                                                 bool enableTHDR,
                                                 bool enableVSR,
                                                 int dstW,
                                                 int dstH)
{
    OutputColorSpec out{};
    out.range = AVCOL_RANGE_MPEG;
    out.convParams.fullRange = false;

    const bool outputHDR = enableTHDR || inputIsHDR;
    if (outputHDR)
    {
        if (inputIsHDR)
        {
            out.trc = (inpar && (inpar->color_trc == AVCOL_TRC_SMPTE2084 ||
                                 inpar->color_trc == AVCOL_TRC_ARIB_STD_B67))
                          ? inpar->color_trc
                          : AVCOL_TRC_SMPTE2084;
            out.primaries = (inpar && inpar->color_primaries != AVCOL_PRI_UNSPECIFIED)
                                ? inpar->color_primaries
                                : AVCOL_PRI_BT2020;
            if (inpar && inpar->color_space == AVCOL_SPC_BT709)
            {
                out.colorspace = AVCOL_SPC_BT709;
                out.convParams.matrix = ColorMatrix::BT709;
                out.chromaLocation = AVCHROMA_LOC_LEFT;
                out.convParams.chromaSiting = ChromaSiting::LEFT;
            }
            else
            {
                // Normalize unspecified or BT2020_CL to standard BT2020_NCL matching our NCL kernel
                out.colorspace = AVCOL_SPC_BT2020_NCL;
                out.convParams.matrix = ColorMatrix::BT2020;
                out.chromaLocation = AVCHROMA_LOC_TOPLEFT;
                out.convParams.chromaSiting = ChromaSiting::TOPLEFT;
            }
        }
        else
        {
            // SDR -> HDR10 via RTX TrueHDR
            out.trc = AVCOL_TRC_SMPTE2084;
            out.primaries = AVCOL_PRI_BT2020;
            out.colorspace = AVCOL_SPC_BT2020_NCL;
            out.chromaLocation = AVCHROMA_LOC_TOPLEFT;
            out.convParams.matrix = ColorMatrix::BT2020;
            out.convParams.chromaSiting = ChromaSiting::TOPLEFT;
        }
    }
    else
    {
        // SDR output
        if (inpar && (inpar->color_space == AVCOL_SPC_BT2020_NCL || inpar->color_space == AVCOL_SPC_BT2020_CL))
        {
            out.colorspace = AVCOL_SPC_BT2020_NCL;
            out.primaries = (inpar->color_primaries != AVCOL_PRI_UNSPECIFIED)
                                ? inpar->color_primaries
                                : AVCOL_PRI_BT2020;
            out.trc = (inpar->color_trc != AVCOL_TRC_UNSPECIFIED)
                          ? inpar->color_trc
                          : AVCOL_TRC_BT709;
            out.chromaLocation = AVCHROMA_LOC_LEFT;
            out.convParams.matrix = ColorMatrix::BT2020;
            out.convParams.chromaSiting = ChromaSiting::LEFT;
        }
        else if (!enableVSR && dstW < 1280 && dstH < 720 && inpar &&
                 (inpar->color_space == AVCOL_SPC_SMPTE170M || inpar->color_space == AVCOL_SPC_BT470BG))
        {
            // Keep SD BT.601 untouched when not upscaling so bypass can stay lossless bit-exact
            out.colorspace = inpar->color_space;
            out.primaries = (inpar->color_primaries != AVCOL_PRI_UNSPECIFIED)
                                ? inpar->color_primaries
                                : AVCOL_PRI_SMPTE170M;
            out.trc = (inpar->color_trc != AVCOL_TRC_UNSPECIFIED)
                          ? inpar->color_trc
                          : AVCOL_TRC_SMPTE170M;
            out.chromaLocation = AVCHROMA_LOC_LEFT;
            out.convParams.matrix = ColorMatrix::BT601;
            out.convParams.chromaSiting = ChromaSiting::LEFT;
        }
        else
        {
            // Standard HD/UHD SDR BT.709
            out.colorspace = AVCOL_SPC_BT709;
            out.primaries = AVCOL_PRI_BT709;
            out.trc = AVCOL_TRC_BT709;
            out.chromaLocation = AVCHROMA_LOC_LEFT;
            out.convParams.matrix = ColorMatrix::BT709;
            out.convParams.chromaSiting = ChromaSiting::LEFT;
        }
    }

    return out;
}
