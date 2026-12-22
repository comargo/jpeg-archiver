// Helpers for the black-box CLI tests: synthetic images, JPEG encoding and
// inspection through libjpeg, file I/O and running the CLI.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace testutil {

using Bytes = std::vector<unsigned char>;

enum class Pattern {
    Smooth,           // soft gradients, compresses very well
    Texture,          // gradients plus deterministic noise
    Shapes,           // flat shapes with hard edges over a gradient
    Blurred,          // smoothed random field, closest to a soft photo
    Blocks,           // random flat 8x8 blocks aligned to the JPEG grid
    BlocksOnGradient, // the same blocks blended with a horizontal gradient
};

struct Image
{
    int width = 0;
    int height = 0;
    Bytes rgb; // width * height * 3, row-major
};

// Deterministic: the same arguments always give the same pixels.
Image makeImage(Pattern pattern, int width, int height, std::uint32_t seed);

struct Marker
{
    int code; // e.g. JPEG_APP0 + 1
    Bytes data;
};

// Encodes as baseline RGB->YCbCr JPEG at the given quality and writes the
// extra markers right after the start of the image.
Bytes encodeJpeg(const Image &image, int quality, const std::vector<Marker> &markers = {});

enum class ColorSpace {
    Rgb,  // RGB input, stored as YCbCr
    Gray, // one channel: the R plane of the image
    Cmyk, // four channels, C = 255 - R, M = 255 - G, Y = 255 - B, K = 0
};

struct EncodeOptions
{
    int quality = 90;
    ColorSpace colorSpace = ColorSpace::Rgb;
    std::vector<Marker> markers; // written after the JFIF/Adobe headers
    int densityUnit = 0;         // JFIF density: 0 = aspect ratio, 1 = dpi, 2 = dpcm
    int xDensity = 1;
    int yDensity = 1;
    bool adobeMarker = false; // force an Adobe APP14 marker
    bool progressive = false;
};

Bytes encodeJpeg(const Image &image, const EncodeOptions &options);

struct JpegInfo
{
    int width = 0;
    int height = 0;
    int components = 0;     // output components with libjpeg's default colour space
    int jpegColorSpace = 0; // J_COLOR_SPACE of the stored data
    int densityUnit = 0;
    int xDensity = 0;
    int yDensity = 0;
    bool progressive = false;
    std::vector<Marker> markers; // all APPn and COM markers, in file order
};

// Throws std::runtime_error if the data is not a decodable JPEG.
JpegInfo inspectJpeg(const Bytes &jpeg);

// A minimal EXIF APP1 payload with an Orientation tag.
Bytes makeExifPayload(std::uint16_t orientation);

Bytes readFile(const std::filesystem::path &path);
void writeFile(const std::filesystem::path &path, const Bytes &data);

struct RunResult
{
    int exitCode = -1;
    std::string stderrText;
};

// Runs jpeg-archiver-cli <in> <out> [attempts] and captures stderr.
RunResult runCli(
    const std::filesystem::path &in, const std::filesystem::path &out,
    const std::filesystem::path &workDir, int attempts = 0);

// The same with the attempts argument passed verbatim.
RunResult runCli(
    const std::filesystem::path &in, const std::filesystem::path &out,
    const std::filesystem::path &workDir, const std::string &attemptsArg);

// Extracts N from "q=N" in the CLI output, or -1 if absent.
int parseQuality(const std::string &text);

} // namespace testutil
