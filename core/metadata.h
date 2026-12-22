// JPEG markers: recognising the ones the core treats specially, choosing which
// to copy into the output, and the EXIF orientation. Internal to the core;
// pure byte handling, no libjpeg calls.
#pragma once

#include <optional>
#include <span>
#include <vector>

namespace jpeg_archiver::core {

struct Marker {
    int code = 0;  // JPEG_COM or JPEG_APP0 + n
    std::vector<unsigned char> data;
};

// COM marker that starts with kProcessedComment.
bool isProcessedComment(const Marker& marker);

// APP0 "JFIF\0" and APP14 "Adobe": libjpeg writes its own, never copy these.
bool isJfif(const Marker& marker);
bool isAdobe(const Marker& marker);
// APP2 "ICC_PROFILE\0" chunk.
bool isIccProfile(const Marker& marker);

// Orientation (1..8) from an APP1 EXIF payload, if it has a valid one.
std::optional<int> exifOrientation(std::span<const unsigned char> app1);

// An APP1 payload with only IFD0 and its Orientation tag.
std::vector<unsigned char> makeOrientationExif(int orientation);

// The markers to write into the output, in order. COM, JFIF and Adobe are
// always dropped. With strip only the ICC profile and a minimal EXIF with the
// orientation remain; JFIF density is kept separately by the encoder.
std::vector<Marker> markersToCopy(std::span<const Marker> source, bool strip);

}  // namespace jpeg_archiver::core
