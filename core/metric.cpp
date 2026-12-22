#include "metric.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstddef>

extern "C" {
#include <iqa.h>
}

namespace jpeg_archiver::core {

namespace {

// iqa_ssim uses an 8x8 window (SQUARE_LEN in ssim.h). On a smaller image its
// convolution sizes go negative and it returns 0 instead of an error, so the
// size is checked here. Its own downscaling (by round(min(w, h) / 256)) keeps
// any image whose shorter side is at least 8 above the window size.
constexpr int kSsimWindow = 8;

}  // namespace

std::optional<double> compare(std::span<const unsigned char> reference,
                              std::span<const unsigned char> distorted,
                              int width, int height, Method method)
{
    const auto size = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    if(width <= 0 || height <= 0 || reference.size() != size || distorted.size() != size)
        return std::nullopt;
    // iqa computes buffer sizes as int (w * h * sizeof(float)).
    if(size > static_cast<std::size_t>(INT_MAX) / sizeof(float))
        return std::nullopt;

    float value = INFINITY;
    switch(method) {
    case Method::Ssim:
        if(std::min(width, height) < kSsimWindow)
            return std::nullopt;
        value = iqa_ssim(reference.data(), distorted.data(), width, height, width, 0, nullptr);
        break;
    case Method::MsSsim:
        // iqa_ms_ssim checks its own minimum size and returns INFINITY.
        value = iqa_ms_ssim(reference.data(), distorted.data(), width, height, width, nullptr);
        break;
    }
    if(!std::isfinite(value))
        return std::nullopt;
    return static_cast<double>(value);
}

}  // namespace jpeg_archiver::core
