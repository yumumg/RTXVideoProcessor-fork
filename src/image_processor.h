#pragma once

#include "config_parser.h"
#include <string>
#include <vector>
#include <cstdint>

// Run image super-resolution pipeline
int run_image_pipeline(const PipelineConfig &cfg);

// Load an image into contiguous 32-bit RGBA host memory (stb_image with FFmpeg fallback)
bool load_image(const std::string &path, std::vector<uint8_t> &outRgba, int &width, int &height);

// Save 32-bit RGBA image to file (PNG, JPG, BMP, TGA)
bool save_image(const std::string &path, const uint8_t *rgbaData, int width, int height, int quality = 95);
