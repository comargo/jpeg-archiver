// Public API of the core: recompress one JPEG held in memory.
// No file access and no Qt; errors are returned, never thrown.
#pragma once

#include "options.h"

#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace jpeg_archiver::core {

// The COM marker written into every recompressed file. A file that carries it
// is recognised as already processed, so the text must never change.
inline constexpr std::string_view kProcessedComment = "Compressed by jpeg-recompress";

enum class Outcome {
    Recompressed,      // quality and data are set
    AlreadyProcessed,  // the input carries kProcessedComment
    NoGain,            // the result would not be smaller than the input
    Unsupported,       // CMYK/YCCK, not 8-bit, or too small for the metric
};

struct Result {
    Outcome outcome = Outcome::Unsupported;
    int quality = 0;                  // only for Recompressed
    std::vector<unsigned char> data;  // only for Recompressed: the new JPEG
};

enum class ErrorCode {
    InvalidOptions,  // Options out of range
    JpegError,       // not a JPEG, corrupt or truncated data
    OutOfMemory,
};

struct Error {
    ErrorCode code;
    std::string message;
};

// For every outcome other than Recompressed the caller keeps (or copies) the
// input itself; the core never returns a copy of it.
std::expected<Result, Error> recompress(std::span<const unsigned char> jpeg,
                                        const Options& options) noexcept;

}  // namespace jpeg_archiver::core
