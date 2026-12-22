// Settings of the quality search. Public part of the core API.
#pragma once

#include <limits>

namespace jpeg_archiver::core {

// Perceptual metric the search compares against the target.
enum class Method { Ssim, MsSsim };

// Named target levels; defaultTarget() maps them to a metric value.
enum class Quality { Low, Medium, High, VeryHigh };

// The target each metric must reach for a quality level (higher is better
// for both metrics). The values come from jpeg-archive's jpeg-recompress.
// A value outside the enums gives NaN, which recompress() rejects.
constexpr double defaultTarget(Quality quality, Method method)
{
    constexpr double ssim[] = {0.999, 0.9999, 0.99995, 0.99999};
    constexpr double msSsim[] = {0.85, 0.94, 0.96, 0.98};
    const auto i = static_cast<int>(quality);
    if (i < 0 || i > 3)
        return std::numeric_limits<double>::quiet_NaN();
    switch (method) {
    case Method::Ssim:
        return ssim[i];
    case Method::MsSsim:
        return msSsim[i];
    }
    return std::numeric_limits<double>::quiet_NaN();
}

struct Options
{
    Method method = Method::Ssim;
    double target = defaultTarget(Quality::Medium, Method::Ssim); // finite, <= 1
    int qualityMin = 40;                                          // 1..100, <= qualityMax
    int qualityMax = 95;                                          // 1..100
    int attempts = 6;        // >= 1: steps of the binary search, the last one is the final encode
    bool progressive = true; // only the final encode is progressive
    bool strip = false;      // drop metadata except ICC, density and EXIF orientation
};

} // namespace jpeg_archiver::core
