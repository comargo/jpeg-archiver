// Tests of the core API (recompress() and the metadata helpers). Each test
// below the first group pins a bug of the old jpeg_recompress().
#include "jpeg_test_utils.h"

#include <metadata.h>
#include <recompressor.h>

#include <gtest/gtest.h>
#include <jpeglib.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

namespace core = jpeg_archiver::core;
using namespace testutil;

namespace {

Bytes bytesOf(std::string_view s)
{
    return Bytes(s.begin(), s.end());
}

Bytes processedComment()
{
    return bytesOf(core::kProcessedComment);
}

long countMarkers(const JpegInfo& info, int code, std::string_view prefix = {})
{
    return std::count_if(info.markers.begin(), info.markers.end(), [&](const Marker& m) {
        return m.code == code && m.data.size() >= prefix.size() &&
               std::equal(prefix.begin(), prefix.end(), m.data.begin(),
                          [](char a, unsigned char b) { return static_cast<unsigned char>(a) == b; });
    });
}

const Marker* findMarker(const JpegInfo& info, int code, std::string_view prefix)
{
    for(const Marker& m : info.markers) {
        if(m.code == code && m.data.size() >= prefix.size() &&
           std::equal(prefix.begin(), prefix.end(), m.data.begin(),
                      [](char a, unsigned char b) { return static_cast<unsigned char>(a) == b; }))
            return &m;
    }
    return nullptr;
}

core::Result recompressOk(const Bytes& input, const core::Options& options = {})
{
    auto result = core::recompress(input, options);
    if(!result) {
        ADD_FAILURE() << "recompress failed: " << result.error().message;
        return {};
    }
    return *result;
}

// The fake ICC payload is not a real profile; the core copies it as bytes.
Bytes iccPayload()
{
    Bytes data = bytesOf(std::string_view("ICC_PROFILE\0\1\1", 14));
    for(int i = 0; i < 200; ++i)
        data.push_back(static_cast<unsigned char>(i));
    return data;
}

Bytes xmpPayload()
{
    return bytesOf(std::string_view("http://ns.adobe.com/xap/1.0/\0<x:xmpmeta/>", 41));
}

// --- the contract -----------------------------------------------------------

TEST(CoreRecompress, RgbImageIsRecompressed)
{
    const Bytes input = encodeJpeg(makeImage(Pattern::Shapes, 640, 480, 1), 98);
    const core::Result r = recompressOk(input);
    ASSERT_EQ(r.outcome, core::Outcome::Recompressed);
    EXPECT_GE(r.quality, 40);
    EXPECT_LE(r.quality, 95);
    EXPECT_LT(r.data.size(), input.size());

    const JpegInfo info = inspectJpeg(r.data);
    EXPECT_EQ(info.width, 640);
    EXPECT_EQ(info.height, 480);
    EXPECT_TRUE(info.progressive);
    EXPECT_EQ(countMarkers(info, JPEG_COM, core::kProcessedComment), 1);
}

TEST(CoreRecompress, OutputIsRecognisedAsProcessed)
{
    const Bytes input = encodeJpeg(makeImage(Pattern::Texture, 320, 240, 2), 97);
    const core::Result first = recompressOk(input);
    ASSERT_EQ(first.outcome, core::Outcome::Recompressed);

    const core::Result second = recompressOk(first.data);
    EXPECT_EQ(second.outcome, core::Outcome::AlreadyProcessed);
    EXPECT_EQ(second.quality, 0);
    EXPECT_TRUE(second.data.empty());
}

TEST(CoreRecompress, NonProgressiveOption)
{
    core::Options options;
    options.progressive = false;
    const core::Result r = recompressOk(encodeJpeg(makeImage(Pattern::Shapes, 320, 240, 1), 98), options);
    ASSERT_EQ(r.outcome, core::Outcome::Recompressed);
    EXPECT_FALSE(inspectJpeg(r.data).progressive);
}

TEST(CoreRecompress, InvalidOptionsAreAnError)
{
    const Bytes input = encodeJpeg(makeImage(Pattern::Shapes, 64, 64, 1), 90);
    core::Options options;
    options.attempts = 0;
    auto r = core::recompress(input, options);
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code, core::ErrorCode::InvalidOptions);

    options = {};
    options.qualityMin = 90;
    options.qualityMax = 80;
    r = core::recompress(input, options);
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code, core::ErrorCode::InvalidOptions);
}

TEST(CoreRecompress, InvalidTargetIsAnError)
{
    const Bytes input = encodeJpeg(makeImage(Pattern::Shapes, 64, 64, 1), 90);
    for(double target : {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(), 1.5}) {
        core::Options options;
        options.target = target;
        auto r = core::recompress(input, options);
        ASSERT_FALSE(r) << target;
        EXPECT_EQ(r.error().code, core::ErrorCode::InvalidOptions) << target;
    }
}

TEST(CoreRecompress, InvalidQualityGivesAnInvalidTarget)
{
    core::Options options;
    options.target = core::defaultTarget(static_cast<core::Quality>(4), core::Method::Ssim);
    EXPECT_TRUE(std::isnan(options.target));
    auto r = core::recompress(encodeJpeg(makeImage(Pattern::Shapes, 64, 64, 1), 90), options);
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code, core::ErrorCode::InvalidOptions);
}

TEST(CoreRecompress, DefaultTargets)
{
    EXPECT_EQ(core::defaultTarget(core::Quality::Medium, core::Method::Ssim), 0.9999);
    EXPECT_EQ(core::defaultTarget(core::Quality::Low, core::Method::MsSsim), 0.85);
    EXPECT_EQ(core::defaultTarget(core::Quality::VeryHigh, core::Method::Ssim), 0.99999);
    const core::Options defaults;
    EXPECT_EQ(defaults.qualityMin, 40);
    EXPECT_EQ(defaults.qualityMax, 95);
    EXPECT_EQ(defaults.attempts, 6);
    EXPECT_EQ(defaults.method, core::Method::Ssim);
    EXPECT_EQ(defaults.target, 0.9999);
}

// --- bad input: the old library threw through its C API ----------------------

TEST(CoreRecompress, EmptyInputIsAnError)
{
    auto r = core::recompress({}, {});
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code, core::ErrorCode::JpegError);
}

TEST(CoreRecompress, NotAJpegIsAnError)
{
    const Bytes input = bytesOf("this is not a JPEG file at all");
    auto r = core::recompress(input, {});
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code, core::ErrorCode::JpegError);
}

// Old: libjpeg only warned about the premature end and the truncated image was
// recompressed with grey filler.
TEST(CoreRecompress, TruncatedInputIsAnError)
{
    Bytes input = encodeJpeg(makeImage(Pattern::Texture, 320, 240, 4), 95);
    input.resize(input.size() / 2);
    auto r = core::recompress(input, {});
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code, core::ErrorCode::JpegError);
}

// Old: libjpeg cannot convert CMYK to RGB and threw.
TEST(CoreRecompress, CmykIsUnsupported)
{
    EncodeOptions o;
    o.quality = 95;
    o.colorSpace = ColorSpace::Cmyk;
    const Bytes input = encodeJpeg(makeImage(Pattern::Shapes, 200, 150, 1), o);
    ASSERT_EQ(inspectJpeg(input).jpegColorSpace, JCS_CMYK);
    EXPECT_EQ(recompressOk(input).outcome, core::Outcome::Unsupported);
}

// Old: on an image smaller than its 8x8 window iqa_ssim returned 0 and the
// search ran on a meaningless score.
TEST(CoreRecompress, ImageTooSmallForSsimIsUnsupported)
{
    for(const auto& [w, h] : {std::pair{1, 1}, std::pair{7, 64}, std::pair{64, 7}}) {
        const Bytes input = encodeJpeg(makeImage(Pattern::Texture, w, h, 1), 95);
        EXPECT_EQ(recompressOk(input).outcome, core::Outcome::Unsupported) << w << "x" << h;
    }
}

TEST(CoreRecompress, ImageTooSmallForMsSsimIsUnsupported)
{
    core::Options options;
    options.method = core::Method::MsSsim;
    options.target = core::defaultTarget(core::Quality::Medium, core::Method::MsSsim);
    const Bytes input = encodeJpeg(makeImage(Pattern::Texture, 64, 64, 1), 95);
    EXPECT_EQ(recompressOk(input, options).outcome, core::Outcome::Unsupported);
}

// --- search and size ----------------------------------------------------------

// Old: the size was compared only when the last attempt missed the target, so
// this input (q=80 re-encoded at q=100) came back almost three times larger.
TEST(CoreRecompress, LargerResultIsNoGain)
{
    const Bytes input = encodeJpeg(makeImage(Pattern::Shapes, 320, 240, 1), 80);
    core::Options options;
    options.qualityMin = 100;
    options.qualityMax = 100;
    options.target = 0.5;
    const core::Result r = recompressOk(input, options);
    EXPECT_EQ(r.outcome, core::Outcome::NoGain);
    EXPECT_EQ(r.quality, 0);
    EXPECT_TRUE(r.data.empty());
}

// Old: a trial that missed the target but was already no smaller ended the
// search with a copy of the input, reported with a quality as if recompressed.
TEST(CoreRecompress, LowQualityInputIsNoGain)
{
    const Bytes input = encodeJpeg(makeImage(Pattern::Smooth, 128, 96, 3), 50);
    const core::Result r = recompressOk(input);
    EXPECT_EQ(r.outcome, core::Outcome::NoGain);
    EXPECT_EQ(r.quality, 0);
}

// Old: decoded to RGB and written with three components.
TEST(CoreRecompress, GrayImageIsEncodedWithOneChannel)
{
    EncodeOptions o;
    o.quality = 98;
    o.colorSpace = ColorSpace::Gray;
    const Bytes input = encodeJpeg(makeImage(Pattern::Shapes, 320, 240, 1), o);
    const core::Result r = recompressOk(input);
    ASSERT_EQ(r.outcome, core::Outcome::Recompressed);
    const JpegInfo info = inspectJpeg(r.data);
    EXPECT_EQ(info.components, 1);
    EXPECT_EQ(info.jpegColorSpace, JCS_GRAYSCALE);
}

// --- metadata -----------------------------------------------------------------

// Old: the density came from the decoder after it had read a trial encode
// (always 1:1), and the source JFIF marker was copied next to libjpeg's own.
TEST(CoreRecompress, OneJfifMarkerWithTheSourceDensity)
{
    EncodeOptions o;
    o.quality = 98;
    o.densityUnit = 1;
    o.xDensity = 300;
    o.yDensity = 150;
    const Bytes input = encodeJpeg(makeImage(Pattern::Shapes, 320, 240, 1), o);
    const core::Result r = recompressOk(input);
    ASSERT_EQ(r.outcome, core::Outcome::Recompressed);
    const JpegInfo info = inspectJpeg(r.data);
    EXPECT_EQ(countMarkers(info, JPEG_APP0, std::string_view("JFIF\0", 5)), 1);
    EXPECT_EQ(info.densityUnit, 1);
    EXPECT_EQ(info.xDensity, 300);
    EXPECT_EQ(info.yDensity, 150);
}

TEST(CoreRecompress, AdobeMarkerIsNotDuplicated)
{
    EncodeOptions o;
    o.quality = 98;
    o.adobeMarker = true;
    const Bytes input = encodeJpeg(makeImage(Pattern::Shapes, 320, 240, 1), o);
    ASSERT_EQ(countMarkers(inspectJpeg(input), JPEG_APP0 + 14, "Adobe"), 1);
    const core::Result r = recompressOk(input);
    ASSERT_EQ(r.outcome, core::Outcome::Recompressed);
    EXPECT_EQ(countMarkers(inspectJpeg(r.data), JPEG_APP0 + 14, "Adobe"), 1);
}

TEST(CoreRecompress, MetadataIsCopiedWithoutStrip)
{
    EncodeOptions o;
    o.quality = 98;
    o.markers = {{JPEG_APP0 + 1, makeExifPayload(6)},
                 {JPEG_APP0 + 1, xmpPayload()},
                 {JPEG_APP0 + 2, iccPayload()},
                 {JPEG_COM, bytesOf("a user comment")}};
    const Bytes input = encodeJpeg(makeImage(Pattern::Shapes, 320, 240, 1), o);
    const core::Result r = recompressOk(input);
    ASSERT_EQ(r.outcome, core::Outcome::Recompressed);
    const JpegInfo info = inspectJpeg(r.data);
    EXPECT_EQ(countMarkers(info, JPEG_APP0 + 1), 2);
    ASSERT_NE(findMarker(info, JPEG_APP0 + 2, "ICC_PROFILE"), nullptr);
    EXPECT_EQ(findMarker(info, JPEG_APP0 + 2, "ICC_PROFILE")->data, iccPayload());
    // Source comments are dropped; only the "processed" one is written.
    EXPECT_EQ(countMarkers(info, JPEG_COM), 1);
    EXPECT_EQ(countMarkers(info, JPEG_COM, core::kProcessedComment), 1);
}

// Old: strip dropped every marker, including the ICC profile (wrong colours)
// and the EXIF orientation (rotated image).
TEST(CoreRecompress, StripKeepsIccDensityAndOrientation)
{
    EncodeOptions o;
    o.quality = 98;
    o.densityUnit = 1;
    o.xDensity = 72;
    o.yDensity = 72;
    o.markers = {{JPEG_APP0 + 1, makeExifPayload(6)},
                 {JPEG_APP0 + 1, xmpPayload()},
                 {JPEG_APP0 + 2, iccPayload()},
                 {JPEG_APP0 + 13, bytesOf("Photoshop 3.0")}};
    const Bytes input = encodeJpeg(makeImage(Pattern::Shapes, 320, 240, 1), o);
    core::Options options;
    options.strip = true;
    const core::Result r = recompressOk(input, options);
    ASSERT_EQ(r.outcome, core::Outcome::Recompressed);

    const JpegInfo info = inspectJpeg(r.data);
    EXPECT_EQ(info.densityUnit, 1);
    EXPECT_EQ(info.xDensity, 72);
    const Marker* icc = findMarker(info, JPEG_APP0 + 2, "ICC_PROFILE");
    ASSERT_NE(icc, nullptr);
    EXPECT_EQ(icc->data, iccPayload());
    ASSERT_EQ(countMarkers(info, JPEG_APP0 + 1), 1);
    const Marker* exif = findMarker(info, JPEG_APP0 + 1, "Exif");
    ASSERT_NE(exif, nullptr);
    EXPECT_EQ(core::exifOrientation(exif->data), 6);
    EXPECT_EQ(countMarkers(info, JPEG_APP0 + 13), 0);
}

TEST(CoreRecompress, StripWithoutExifWritesNoExif)
{
    const Bytes input = encodeJpeg(makeImage(Pattern::Shapes, 320, 240, 1), 98);
    core::Options options;
    options.strip = true;
    const core::Result r = recompressOk(input, options);
    ASSERT_EQ(r.outcome, core::Outcome::Recompressed);
    EXPECT_EQ(countMarkers(inspectJpeg(r.data), JPEG_APP0 + 1), 0);
}

// Old: strncmp over strlen(COMMENT) bytes read past a shorter comment.
TEST(CoreRecompress, ShortCommentIsNotProcessed)
{
    const std::string_view prefix = core::kProcessedComment.substr(0, core::kProcessedComment.size() - 1);
    const Bytes input = encodeJpeg(makeImage(Pattern::Shapes, 320, 240, 1), 98,
                                   {{JPEG_COM, bytesOf(prefix)}});
    EXPECT_EQ(recompressOk(input).outcome, core::Outcome::Recompressed);
}

TEST(CoreRecompress, EmptyMarkersAreAccepted)
{
    const Bytes input = encodeJpeg(makeImage(Pattern::Shapes, 320, 240, 1), 98,
                                   {{JPEG_COM, {}}, {JPEG_APP0 + 5, {}}});
    const core::Result r = recompressOk(input);
    ASSERT_EQ(r.outcome, core::Outcome::Recompressed);
    EXPECT_EQ(countMarkers(inspectJpeg(r.data), JPEG_APP0 + 5), 1);
}

TEST(CoreRecompress, CommentWithSuffixIsProcessed)
{
    Bytes comment = processedComment();
    comment.push_back('!');
    const Bytes input = encodeJpeg(makeImage(Pattern::Shapes, 64, 64, 1), 98, {{JPEG_COM, comment}});
    EXPECT_EQ(recompressOk(input).outcome, core::Outcome::AlreadyProcessed);
}

TEST(CoreMetadata, ProcessedCommentNeedsTheWholeText)
{
    core::Marker marker{JPEG_COM, bytesOf("Comp")};
    EXPECT_FALSE(core::isProcessedComment(marker));
    marker.data = processedComment();
    EXPECT_TRUE(core::isProcessedComment(marker));
    marker.code = JPEG_APP0 + 1;
    EXPECT_FALSE(core::isProcessedComment(marker));
}

TEST(CoreMetadata, ExifOrientation)
{
    EXPECT_EQ(core::exifOrientation(makeExifPayload(3)), 3);  // little-endian
    EXPECT_EQ(core::exifOrientation(core::makeOrientationExif(8)), 8);  // big-endian
    EXPECT_EQ(core::exifOrientation(makeExifPayload(0)), std::nullopt);
    EXPECT_EQ(core::exifOrientation(makeExifPayload(9)), std::nullopt);
    EXPECT_EQ(core::exifOrientation(xmpPayload()), std::nullopt);
}

TEST(CoreMetadata, TruncatedExifIsIgnored)
{
    // The Orientation value ends at byte 26 of the payload.
    const Bytes exif = makeExifPayload(6);
    ASSERT_EQ(core::exifOrientation(Bytes(exif.begin(), exif.begin() + 26)), 6);
    for(std::size_t size = 0; size < 26; ++size) {
        const Bytes cut(exif.begin(), exif.begin() + static_cast<std::ptrdiff_t>(size));
        EXPECT_EQ(core::exifOrientation(cut), std::nullopt) << "size " << size;
    }
}

}  // namespace
