// libjpeg wrappers: RAII structs, an error manager that throws, and decode /
// encode helpers. Internal to the core; recompress() turns the exceptions
// into Error.
#pragma once

#include "metadata.h"

#include <cstdio> // jpeglib.h needs FILE and size_t
#include <jpeglib.h>

#include <jerror.h> // message codes (JWRN_*), after jpeglib.h

#include <span>
#include <stdexcept>
#include <vector>

namespace jpeg_archiver::core {

// Thrown from libjpeg callbacks; caught in recompress().
class JpegException : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

// error_exit throws JpegException. Warnings about corrupt or truncated data
// (anything except the harmless ones listed in codec.cpp) throw as well,
// because libjpeg would otherwise decode garbage and carry on.
struct ErrorManager : jpeg_error_mgr
{
    ErrorManager();
};

struct DecompressStruct : jpeg_decompress_struct
{
    DecompressStruct();
    ~DecompressStruct();
    DecompressStruct(const DecompressStruct &) = delete;
    DecompressStruct &operator=(const DecompressStruct &) = delete;

private:
    ErrorManager errorManager_;
};

struct CompressStruct : jpeg_compress_struct
{
    CompressStruct();
    ~CompressStruct();
    CompressStruct(const CompressStruct &) = delete;
    CompressStruct &operator=(const CompressStruct &) = delete;

private:
    ErrorManager errorManager_;
};

struct Pixels
{
    int width = 0;
    int height = 0;
    int components = 0;              // 3 (RGB) or 1 (grayscale)
    std::vector<unsigned char> data; // row-major, width * height * components
};

// What the header says about the source. Read once and kept for the final
// encode, so trial decodes cannot overwrite it.
struct SourceInfo
{
    int width = 0;
    int height = 0;
    int dataPrecision = 8;
    J_COLOR_SPACE colorSpace = JCS_UNKNOWN; // colour space of the stored data
    bool sawJfif = false;
    UINT8 densityUnit = 0;
    UINT16 xDensity = 1;
    UINT16 yDensity = 1;
    bool sawAdobe = false;
    std::vector<Marker> markers; // APPn and COM, in file order
};

SourceInfo readHeader(std::span<const unsigned char> jpeg);

// Decodes the whole image to RGB or grayscale.
Pixels decode(std::span<const unsigned char> jpeg, J_COLOR_SPACE outColorSpace);

struct EncodeSettings
{
    int quality = 75;
    bool progressive = false;
    // Set only for the final encode: JFIF density, the Adobe marker and the
    // markers to copy (written after the JFIF/Adobe headers libjpeg writes).
    const SourceInfo *source = nullptr;
    std::span<const Marker> markers;
};

std::vector<unsigned char> encode(const Pixels &pixels, const EncodeSettings &settings);

} // namespace jpeg_archiver::core
