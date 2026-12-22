#include "recompressor.h"

#include "codec.h"
#include "metadata.h"
#include "metric.h"

#include <algorithm>
#include <cmath>
#include <new>

namespace jpeg_archiver::core {

namespace {

// The source, decoded once per colour space and never touched again: trial
// encodes are decoded with their own decompress objects.
struct SourceImage {
    SourceInfo info;
    Pixels pixels;                    // what the encoder gets: RGB, or gray for a gray source
    std::vector<unsigned char> luma;  // grayscale reference for the metric
};

bool isGray(const SourceInfo& info)
{
    return info.colorSpace == JCS_GRAYSCALE;
}

bool isSupported(const SourceInfo& info)
{
    if(info.dataPrecision != 8)
        return false;
    switch(info.colorSpace) {
    case JCS_GRAYSCALE:
    case JCS_YCbCr:
    case JCS_RGB:
        return true;
    default:  // CMYK, YCCK and anything unknown
        return false;
    }
}

std::optional<Error> validate(const Options& o)
{
    if(o.qualityMin < 1 || o.qualityMax > 100 || o.qualityMin > o.qualityMax)
        return Error{ErrorCode::InvalidOptions, "qualityMin and qualityMax must satisfy 1 <= min <= max <= 100"};
    if(o.attempts < 1)
        return Error{ErrorCode::InvalidOptions, "attempts must be at least 1"};
    // NaN would make every trial "meet" the target; above 1 none can.
    if(!std::isfinite(o.target) || o.target > 1.0)
        return Error{ErrorCode::InvalidOptions, "target must be a finite number not above 1"};
    if(o.method != Method::Ssim && o.method != Method::MsSsim)
        return Error{ErrorCode::InvalidOptions, "unknown method"};
    return std::nullopt;
}

Result outcome(Outcome o)
{
    return Result{o, 0, {}};
}

Result run(std::span<const unsigned char> jpeg, const Options& options)
{
    SourceImage source;
    source.info = readHeader(jpeg);
    if(std::any_of(source.info.markers.begin(), source.info.markers.end(), isProcessedComment))
        return outcome(Outcome::AlreadyProcessed);
    if(!isSupported(source.info))
        return outcome(Outcome::Unsupported);

    // A gray source is encoded with one channel, and its decode is already
    // the metric's reference.
    if(isGray(source.info)) {
        source.pixels = decode(jpeg, JCS_GRAYSCALE);
        source.luma = source.pixels.data;
    }
    else {
        source.pixels = decode(jpeg, JCS_RGB);
        source.luma = decode(jpeg, JCS_GRAYSCALE).data;
    }

    // Binary search over the quality. Every attempt but the last is a trial
    // (baseline, no metadata) scored against the reference; the last one
    // (or the one where the range has closed) is the final encode.
    int qualityMin = options.qualityMin;
    int qualityMax = options.qualityMax;
    for(int attempt = 0; attempt < options.attempts; ++attempt) {
        const int quality = (qualityMin + qualityMax) / 2;
        const bool last = attempt + 1 == options.attempts || qualityMin == qualityMax;

        if(last) {
            std::vector<Marker> markers = markersToCopy(source.info.markers, options.strip);
            markers.push_back({JPEG_COM, std::vector<unsigned char>(kProcessedComment.begin(),
                                                                    kProcessedComment.end())});
            std::vector<unsigned char> data =
                encode(source.pixels, {quality, options.progressive, &source.info, markers});
            if(data.size() >= jpeg.size())
                return outcome(Outcome::NoGain);
            return Result{Outcome::Recompressed, quality, std::move(data)};
        }

        const std::vector<unsigned char> trial = encode(source.pixels, {quality, false, nullptr, {}});
        const Pixels trialLuma = decode(trial, JCS_GRAYSCALE);
        const std::optional<double> metric = compare(source.luma, trialLuma.data,
                                                     source.pixels.width, source.pixels.height,
                                                     options.method);
        if(!metric)
            return outcome(Outcome::Unsupported);

        if(*metric < options.target) {
            // Too low a quality and already no smaller than the input: a
            // higher quality cannot shrink it either.
            if(trial.size() >= jpeg.size())
                return outcome(Outcome::NoGain);
            qualityMin = std::min(quality + 1, qualityMax);
        }
        else {
            qualityMax = std::max(quality - 1, qualityMin);
        }
    }
    return outcome(Outcome::Unsupported);  // unreachable: attempts >= 1
}

}  // namespace

namespace {

// Builds an Error without letting an allocation failure escape: the message
// is dropped if it cannot be copied.
Error makeError(ErrorCode code, const char* message) noexcept
{
    Error error{code, {}};
    try {
        error.message = message;
    }
    catch(...) {
    }
    return error;
}

}  // namespace

std::expected<Result, Error> recompress(std::span<const unsigned char> jpeg, const Options& options) noexcept
{
    try {
        if(auto error = validate(options))
            return std::unexpected(std::move(*error));
        return run(jpeg, options);
    }
    catch(const JpegException& e) {
        return std::unexpected(makeError(ErrorCode::JpegError, e.what()));
    }
    catch(const std::bad_alloc&) {
        return std::unexpected(makeError(ErrorCode::OutOfMemory, "Out of memory"));
    }
    catch(const std::exception& e) {
        return std::unexpected(makeError(ErrorCode::JpegError, e.what()));
    }
    catch(...) {
        return std::unexpected(makeError(ErrorCode::JpegError, "Unknown error"));
    }
}

}  // namespace jpeg_archiver::core
