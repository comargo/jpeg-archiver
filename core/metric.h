// Perceptual similarity of two grayscale images through the vendored iqa
// library. Internal to the core.
#pragma once

#include "options.h"

#include <optional>
#include <span>

namespace jpeg_archiver::core {

// Compares two grayscale images of width x height bytes. Empty when the metric
// cannot be computed, for example when the image is smaller than the metric's
// window (iqa then returns INFINITY).
std::optional<double> compare(std::span<const unsigned char> reference,
                              std::span<const unsigned char> distorted,
                              int width, int height, Method method);

}  // namespace jpeg_archiver::core
