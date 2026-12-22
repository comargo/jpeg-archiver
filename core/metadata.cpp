#include "metadata.h"

#include "recompressor.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <jpeglib.h>
#include <string_view>

namespace jpeg_archiver::core {

namespace {

bool startsWith(const Marker &marker, std::string_view prefix)
{
    return marker.data.size() >= prefix.size()
           && std::equal(
               prefix.begin(), prefix.end(), marker.data.begin(),
               [](char a, unsigned char b) { return static_cast<unsigned char>(a) == b; });
}

using namespace std::string_view_literals;
constexpr auto kExifHeader = "Exif\0\0"sv;
constexpr std::uint16_t kOrientationTag = 0x0112;
constexpr std::uint16_t kTypeShort = 3;

// Reads integers from a TIFF block in its byte order, with bounds checks.
class TiffReader
{
public:
    explicit TiffReader(std::span<const unsigned char> tiff)
        : tiff_(tiff)
    {}

    bool readByteOrder()
    {
        if (tiff_.size() < 8)
            return false;
        if (tiff_[0] == 'I' && tiff_[1] == 'I')
            littleEndian_ = true;
        else if (tiff_[0] == 'M' && tiff_[1] == 'M')
            littleEndian_ = false;
        else
            return false;
        return u16(2) == std::optional<std::uint32_t>(42);
    }

    std::optional<std::uint32_t> u16(std::size_t offset) const { return read(offset, 2); }
    std::optional<std::uint32_t> u32(std::size_t offset) const { return read(offset, 4); }

private:
    std::optional<std::uint32_t> read(std::size_t offset, std::size_t size) const
    {
        if (offset > tiff_.size() || tiff_.size() - offset < size)
            return std::nullopt;
        std::uint32_t value = 0;
        for (std::size_t i = 0; i < size; ++i) {
            const std::size_t index = littleEndian_ ? offset + size - 1 - i : offset + i;
            value = (value << 8) | tiff_[index];
        }
        return value;
    }

    std::span<const unsigned char> tiff_;
    bool littleEndian_ = false;
};

} // namespace

bool isProcessedComment(const Marker &marker)
{
    return marker.code == JPEG_COM && startsWith(marker, kProcessedComment);
}

bool isJfif(const Marker &marker)
{
    return marker.code == JPEG_APP0 && startsWith(marker, "JFIF\0"sv);
}

bool isAdobe(const Marker &marker)
{
    return marker.code == JPEG_APP0 + 14 && startsWith(marker, "Adobe"sv);
}

bool isIccProfile(const Marker &marker)
{
    return marker.code == JPEG_APP0 + 2 && startsWith(marker, "ICC_PROFILE\0"sv);
}

std::optional<int> exifOrientation(std::span<const unsigned char> app1)
{
    if (app1.size() < kExifHeader.size()
        || !std::equal(
            kExifHeader.begin(), kExifHeader.end(), app1.begin(),
            [](char a, unsigned char b) { return static_cast<unsigned char>(a) == b; }))
        return std::nullopt;

    TiffReader tiff(app1.subspan(kExifHeader.size()));
    if (!tiff.readByteOrder())
        return std::nullopt;
    const auto ifd = tiff.u32(4);
    if (!ifd)
        return std::nullopt;
    const auto count = tiff.u16(*ifd);
    if (!count)
        return std::nullopt;
    for (std::uint32_t i = 0; i < *count; ++i) {
        const std::size_t entry = std::size_t{*ifd} + 2 + std::size_t{i} * 12;
        const auto tag = tiff.u16(entry);
        if (!tag)
            return std::nullopt;
        if (*tag != kOrientationTag)
            continue;
        const auto type = tiff.u16(entry + 2);
        const auto n = tiff.u32(entry + 4);
        const auto value = tiff.u16(entry + 8);
        if (type != std::optional<std::uint32_t>(kTypeShort) || n != std::optional<std::uint32_t>(1)
            || !value || *value < 1 || *value > 8)
            return std::nullopt;
        return static_cast<int>(*value);
    }
    return std::nullopt;
}

std::vector<unsigned char> makeOrientationExif(int orientation)
{
    const auto o = static_cast<unsigned char>(orientation);
    // clang-format off: one row per EXIF field
    return {
        'E', 'x', 'i', 'f', 0, 0,
        'M', 'M', 0x00, 0x2A, 0x00, 0x00, 0x00, 0x08,  // big-endian TIFF, IFD0 at 8
        0x00, 0x01,                                    // one entry
        0x01, 0x12, 0x00, kTypeShort, 0x00, 0x00, 0x00, 0x01,  // Orientation, SHORT, count 1
        0x00, o, 0x00, 0x00,                           // value, padded to 4 bytes
        0x00, 0x00, 0x00, 0x00,                        // no next IFD
    };
    // clang-format on
}

std::vector<Marker> markersToCopy(std::span<const Marker> source, bool strip)
{
    std::vector<Marker> result;
    std::optional<int> orientation;
    for (const Marker &marker : source) {
        if (marker.code == JPEG_COM || isJfif(marker) || isAdobe(marker))
            continue;
        if (!strip || isIccProfile(marker)) {
            result.push_back(marker);
            continue;
        }
        if (marker.code == JPEG_APP0 + 1 && !orientation)
            orientation = exifOrientation(marker.data);
    }
    if (orientation)
        result.insert(result.begin(), Marker{JPEG_APP0 + 1, makeOrientationExif(*orientation)});
    return result;
}

} // namespace jpeg_archiver::core
