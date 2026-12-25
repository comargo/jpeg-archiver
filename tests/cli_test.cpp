// Black-box tests of jpeg-archiver-cli. They run it as a separate process and
// only look at files, the exit code and the "q=" value in stderr, never at
// the library's API.
#include "jpeg_test_utils.h"

#include <gtest/gtest.h>
#ifndef _WIN32
#include <sys/wait.h>
#endif
#include <jpeglib.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>

namespace fs = std::filesystem;
using namespace testutil;

namespace {

const char kComment[] = "Compressed by jpeg-recompress";

bool hasRecompressComment(const JpegInfo &info)
{
    const size_t len = std::strlen(kComment);
    return std::ranges::any_of(info.markers, [&](const Marker &m) {
        return m.code == JPEG_COM && m.data.size() >= len
               && std::memcmp(m.data.data(), kComment, len) == 0;
    });
}

class CliTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        const auto *info = ::testing::UnitTest::GetInstance()->current_test_info();
        std::string name = std::string(info->test_suite_name()) + "_" + info->name();
        std::ranges::replace(name, '/', '_');
        dir_ = fs::temp_directory_path() / ("jpeg-archiver-tests") / name;
        fs::remove_all(dir_);
        fs::create_directories(dir_);
    }

    void TearDown() override
    {
        if (!HasFailure())
            fs::remove_all(dir_);
    }

    fs::path dir_;
};

TEST_F(CliTest, RgbImageIsRecompressed)
{
    const Bytes input = encodeJpeg(makeImage(Pattern::Shapes, 640, 480, 1), 98);
    writeFile(dir_ / "in.jpg", input);

    const RunResult r = runCli(dir_ / "in.jpg", dir_ / "out.jpg", dir_);
    ASSERT_EQ(r.exitCode, 0) << r.stderrText;
    EXPECT_EQ(r.stderrText.rfind("DONE", 0), 0u) << r.stderrText;

    const int q = parseQuality(r.stderrText);
    EXPECT_GE(q, 40);
    EXPECT_LE(q, 95);

    const Bytes output = readFile(dir_ / "out.jpg");
    EXPECT_LT(output.size(), input.size());

    const JpegInfo info = inspectJpeg(output);
    EXPECT_EQ(info.width, 640);
    EXPECT_EQ(info.height, 480);
    EXPECT_EQ(info.components, 3);
    EXPECT_TRUE(hasRecompressComment(info));
}

TEST_F(CliTest, SecondRunCopiesFileByteForByte)
{
    writeFile(dir_ / "in.jpg", encodeJpeg(makeImage(Pattern::Texture, 320, 240, 2), 97));

    const RunResult first = runCli(dir_ / "in.jpg", dir_ / "once.jpg", dir_);
    ASSERT_EQ(first.exitCode, 0) << first.stderrText;
    const Bytes once = readFile(dir_ / "once.jpg");

    const RunResult second = runCli(dir_ / "once.jpg", dir_ / "twice.jpg", dir_);
    ASSERT_EQ(second.exitCode, 0) << second.stderrText;
    EXPECT_EQ(second.stderrText.rfind("COPY", 0), 0u) << second.stderrText;

    const Bytes twice = readFile(dir_ / "twice.jpg");
    EXPECT_TRUE(once == twice) << "sizes: " << once.size() << " vs " << twice.size();
}

TEST_F(CliTest, ExifIsPreserved)
{
    const Bytes exif = makeExifPayload(6);
    const Bytes input
        = encodeJpeg(makeImage(Pattern::Shapes, 400, 300, 3), 98, {{JPEG_APP0 + 1, exif}});
    writeFile(dir_ / "in.jpg", input);

    const RunResult r = runCli(dir_ / "in.jpg", dir_ / "out.jpg", dir_);
    ASSERT_EQ(r.exitCode, 0) << r.stderrText;
    ASSERT_GT(parseQuality(r.stderrText), 0) << r.stderrText;

    const Bytes output = readFile(dir_ / "out.jpg");
    ASSERT_LT(output.size(), input.size());

    const JpegInfo info = inspectJpeg(output);
    const auto app1 = std::count_if(info.markers.begin(), info.markers.end(), [](const Marker &m) {
        return m.code == JPEG_APP0 + 1;
    });
    EXPECT_EQ(app1, 1);
    const auto it = std::ranges::find_if(info.markers, [](const Marker &m) {
        return m.code == JPEG_APP0 + 1;
    });
    ASSERT_NE(it, info.markers.end());
    EXPECT_TRUE(it->data == exif);
}

// Old: the C CLI could not catch the library's exceptions and aborted.
TEST_F(CliTest, CorruptInputIsAnError)
{
    Bytes truncated = encodeJpeg(makeImage(Pattern::Texture, 320, 240, 4), 95);
    truncated.resize(truncated.size() / 2);
    const std::pair<const char *, Bytes> inputs[] = {
        {"empty", {}},
        {"not_jpeg", Bytes{'n', 'o', 't', ' ', 'a', ' ', 'j', 'p', 'e', 'g'}},
        {"truncated", truncated},
    };
    for (const auto &[name, data] : inputs) {
        const fs::path in = dir_ / (std::string(name) + ".jpg");
        const fs::path out = dir_ / (std::string(name) + "_out.jpg");
        writeFile(in, data);
        const RunResult r = runCli(in, out, dir_);
        EXPECT_EQ(r.exitCode, 1) << name << ": " << r.stderrText;
        EXPECT_EQ(r.stderrText.rfind("ERR", 0), 0u) << name << ": " << r.stderrText;
        EXPECT_FALSE(fs::exists(out)) << name;
    }
}

TEST_F(CliTest, MissingInputIsAnError)
{
    const RunResult r = runCli(dir_ / "missing.jpg", dir_ / "out.jpg", dir_);
    EXPECT_EQ(r.exitCode, 1) << r.stderrText;
    EXPECT_EQ(r.stderrText.rfind("ERR", 0), 0u) << r.stderrText;
}

// Old: libjpeg cannot convert CMYK to RGB; the exception aborted the CLI.
TEST_F(CliTest, CmykIsCopied)
{
    EncodeOptions o;
    o.quality = 95;
    o.colorSpace = ColorSpace::Cmyk;
    const Bytes input = encodeJpeg(makeImage(Pattern::Shapes, 200, 150, 1), o);
    writeFile(dir_ / "in.jpg", input);

    const RunResult r = runCli(dir_ / "in.jpg", dir_ / "out.jpg", dir_);
    ASSERT_EQ(r.exitCode, 0) << r.stderrText;
    EXPECT_EQ(r.stderrText.rfind("COPY", 0), 0u) << r.stderrText;
    EXPECT_TRUE(readFile(dir_ / "out.jpg") == input);
}

// Old: the search stopped with a copy of the input but the CLI printed
// "DONE ... q=67" as if it had recompressed the file.
TEST_F(CliTest, NoGainIsReportedAsCopy)
{
    const Bytes input = encodeJpeg(makeImage(Pattern::Smooth, 128, 96, 3), 50);
    writeFile(dir_ / "in.jpg", input);

    const RunResult r = runCli(dir_ / "in.jpg", dir_ / "out.jpg", dir_);
    ASSERT_EQ(r.exitCode, 0) << r.stderrText;
    EXPECT_EQ(r.stderrText.rfind("COPY", 0), 0u) << r.stderrText;
    EXPECT_EQ(parseQuality(r.stderrText), -1) << r.stderrText;
    EXPECT_TRUE(readFile(dir_ / "out.jpg") == input);
}

// Old: the status was printed before the output was written, so a failed
// write showed DONE followed by ERR. Missing output directories are created
// since step 4, so the write fails here because the parent is a file.
TEST_F(CliTest, WriteFailureReportsOnlyErr)
{
    writeFile(dir_ / "in.jpg", encodeJpeg(makeImage(Pattern::Shapes, 320, 240, 1), 98));
    writeFile(dir_ / "not-a-dir", Bytes{1});
    const RunResult r = runCli(dir_ / "in.jpg", dir_ / "not-a-dir" / "out.jpg", dir_);
    EXPECT_EQ(r.exitCode, 1) << r.stderrText;
    EXPECT_EQ(r.stderrText.rfind("ERR", 0), 0u) << r.stderrText;
    EXPECT_EQ(r.stderrText.find("DONE"), std::string::npos) << r.stderrText;
}

TEST_F(CliTest, MissingOutputDirectoriesAreCreated)
{
    writeFile(dir_ / "in.jpg", encodeJpeg(makeImage(Pattern::Shapes, 320, 240, 1), 98));
    const RunResult r = runCli(dir_ / "in.jpg", dir_ / "new" / "dir" / "out.jpg", dir_);
    ASSERT_EQ(r.exitCode, 0) << r.stderrText;
    EXPECT_EQ(r.stderrText.rfind("DONE", 0), 0u) << r.stderrText;
    EXPECT_NO_THROW(inspectJpeg(readFile(dir_ / "new" / "dir" / "out.jpg")));
}

// The CLI replaces an existing output, as before step 4.
TEST_F(CliTest, ExistingOutputIsReplaced)
{
    writeFile(dir_ / "in.jpg", encodeJpeg(makeImage(Pattern::Shapes, 320, 240, 1), 98));
    writeFile(dir_ / "out.jpg", Bytes{'o', 'l', 'd'});
    const RunResult r = runCli(dir_ / "in.jpg", dir_ / "out.jpg", dir_);
    ASSERT_EQ(r.exitCode, 0) << r.stderrText;
    EXPECT_NO_THROW(inspectJpeg(readFile(dir_ / "out.jpg")));
}

TEST_F(CliTest, FileIntoExistingDirectory)
{
    writeFile(dir_ / "in.jpg", encodeJpeg(makeImage(Pattern::Shapes, 320, 240, 1), 98));
    fs::create_directories(dir_ / "out");
    const RunResult r = runCli(dir_ / "in.jpg", dir_ / "out", dir_);
    ASSERT_EQ(r.exitCode, 0) << r.stderrText;
    EXPECT_NO_THROW(inspectJpeg(readFile(dir_ / "out" / "in.jpg")));
}

// A directory is processed recursively into the same tree; one status line
// per file, exit code 1 if any file failed, and the rest still processed.
TEST_F(CliTest, DirectoryIsProcessedRecursively)
{
    const fs::path in = dir_ / "in";
    const fs::path out = dir_ / "out";
    fs::create_directories(in / "sub");
    const Bytes good = encodeJpeg(makeImage(Pattern::Shapes, 320, 240, 1), 98);
    const Bytes noGain = encodeJpeg(makeImage(Pattern::Smooth, 128, 96, 3), 50);
    writeFile(in / "a.jpg", good);
    writeFile(in / "sub" / "b.JPEG", good);
    writeFile(in / "sub" / "c.jpg", noGain);
    writeFile(in / "notes.txt", Bytes{1});

    const RunResult ok = runCli(in, out, dir_);
    ASSERT_EQ(ok.exitCode, 0) << ok.stderrText;
    EXPECT_NE(ok.stderrText.find("DONE " + (in / "a.jpg").string() + ","), std::string::npos)
        << ok.stderrText;
    EXPECT_NE(ok.stderrText.find("DONE " + (in / "sub" / "b.JPEG").string() + ","), std::string::npos)
        << ok.stderrText;
    EXPECT_NE(ok.stderrText.find("COPY " + (in / "sub" / "c.jpg").string()), std::string::npos)
        << ok.stderrText;
    EXPECT_NO_THROW(inspectJpeg(readFile(out / "a.jpg")));
    EXPECT_NO_THROW(inspectJpeg(readFile(out / "sub" / "b.JPEG")));
    EXPECT_TRUE(readFile(out / "sub" / "c.jpg") == noGain);
    EXPECT_FALSE(fs::exists(out / "notes.txt"));

    writeFile(in / "sub" / "broken.jpg", Bytes{'n', 'o', 'p', 'e'});
    const RunResult bad = runCli(in, dir_ / "out2", dir_);
    EXPECT_EQ(bad.exitCode, 1) << bad.stderrText;
    EXPECT_NE(bad.stderrText.find("ERR  " + (in / "sub" / "broken.jpg").string()), std::string::npos)
        << bad.stderrText;
    EXPECT_FALSE(fs::exists(dir_ / "out2" / "sub" / "broken.jpg"));
    EXPECT_TRUE(fs::exists(dir_ / "out2" / "a.jpg"));
    EXPECT_TRUE(fs::exists(dir_ / "out2" / "sub" / "c.jpg"));
}

// Issue #11: on Windows the paths came from the narrow argv, so a name
// outside the ANSI code page (Cyrillic and CJK together are outside every one)
// was lost before the scan. The names are escapes, not source text, so they
// do not depend on the compiler's source encoding. Status lines print paths
// in UTF-8 on every platform.
TEST_F(CliTest, NonAsciiPaths)
{
    auto utf8 = [](const fs::path &p) {
        const std::u8string s = p.u8string();
        return std::string(s.begin(), s.end());
    };
    // "тест 文字", "фото 写真.jpg", "выход 出力", "нет 无.jpg"
    const fs::path in = dir_ / fs::path(u"\u0442\u0435\u0441\u0442 \u6587\u5b57");
    const fs::path name(u"\u0444\u043e\u0442\u043e \u5199\u771f.jpg");
    const fs::path out = dir_ / fs::path(u"\u0432\u044b\u0445\u043e\u0434 \u51fa\u529b");
    writeFile(dir_ / "plain.jpg", encodeJpeg(makeImage(Pattern::Shapes, 320, 240, 3), 98));
    fs::create_directories(in);
    fs::copy_file(dir_ / "plain.jpg", in / name);

    // A directory.
    const RunResult dirRun = runCli(in, out, dir_);
    ASSERT_EQ(dirRun.exitCode, 0) << dirRun.stderrText;
    EXPECT_NE(dirRun.stderrText.find("DONE " + utf8(in / name) + ","), std::string::npos)
        << dirRun.stderrText;
    EXPECT_NO_THROW(inspectJpeg(readFile(out / name)));

    // A single file into a new non-ASCII name.
    const fs::path single = out / fs::path(u"\u5355 \u043e\u0434\u0438\u043d.jpg");
    const RunResult fileRun = runCli(in / name, single, dir_);
    ASSERT_EQ(fileRun.exitCode, 0) << fileRun.stderrText;
    EXPECT_NO_THROW(inspectJpeg(readFile(single)));

    // A missing input is reported under its own name.
    const fs::path missing = in / fs::path(u"\u043d\u0435\u0442 \u65e0.jpg");
    const RunResult missingRun = runCli(missing, dir_ / "x.jpg", dir_);
    EXPECT_EQ(missingRun.exitCode, 1) << missingRun.stderrText;
    EXPECT_EQ(missingRun.stderrText.rfind("ERR  " + utf8(missing) + " ", 0), 0u)
        << missingRun.stderrText;
}

// Old: atoi() took the numeric prefix, so "2x" meant 2 attempts.
TEST_F(CliTest, InvalidAttemptsKeepTheDefault)
{
    // smooth_320x240_q100 below: q=95 with the default 6 attempts, q=81 with 2.
    writeFile(dir_ / "in.jpg", encodeJpeg(makeImage(Pattern::Smooth, 320, 240, 10), 100));
    for (const char *arg : {"2x", "abc", "-2", "99999999999"}) {
        const RunResult r = runCli(dir_ / "in.jpg", dir_ / "out.jpg", dir_, std::string(arg));
        ASSERT_EQ(r.exitCode, 0) << arg << ": " << r.stderrText;
        EXPECT_EQ(parseQuality(r.stderrText), 95) << arg << ": " << r.stderrText;
    }
}

// The quality the search picks for a fixed set of images, recorded from the
// current implementation. A change here means the search itself changed.
struct QualityCase
{
    const char *name;
    Pattern pattern;
    int width;
    int height;
    std::uint32_t seed;
    int inputQuality;
    int attempts; // 0 = CLI default
    int expectedQuality;
};

class CliQualityTest : public CliTest, public ::testing::WithParamInterface<QualityCase>
{};

TEST_P(CliQualityTest, ChosenQualityIsStable)
{
    const QualityCase &c = GetParam();
    const Bytes input = encodeJpeg(makeImage(c.pattern, c.width, c.height, c.seed), c.inputQuality);
    writeFile(dir_ / "in.jpg", input);

    const RunResult r = runCli(dir_ / "in.jpg", dir_ / "out.jpg", dir_, c.attempts);
    ASSERT_EQ(r.exitCode, 0) << r.stderrText;

    // Only cases where recompression really wins are recorded; files that
    // would not shrink go through a different (and currently buggy) path.
    const Bytes output = readFile(dir_ / "out.jpg");
    ASSERT_LT(output.size(), input.size()) << r.stderrText;

    EXPECT_EQ(parseQuality(r.stderrText), c.expectedQuality) << r.stderrText;
}

const QualityCase kQualityCases[] = {
    {"blocks_400x304_q85", Pattern::Blocks, 400, 304, 5, 85, 0, 73},
    {"blocks_400x304_q100", Pattern::Blocks, 400, 304, 5, 100, 0, 71},
    {"blocks_640x480_q96", Pattern::Blocks, 640, 480, 21, 96, 0, 61},
    {"blocks_on_gradient_400x304_q92", Pattern::BlocksOnGradient, 400, 304, 5, 92, 0, 89},
    {"blocks_on_gradient_800x600_q92", Pattern::BlocksOnGradient, 800, 600, 22, 92, 0, 85},
    {"blurred_400x300_q92", Pattern::Blurred, 400, 300, 7, 92, 0, 91},
    {"blurred_400x300_q94", Pattern::Blurred, 400, 300, 7, 94, 0, 93},
    {"blurred_320x240_q98", Pattern::Blurred, 320, 240, 23, 98, 0, 95},
    {"shapes_640x480_q98", Pattern::Shapes, 640, 480, 14, 98, 0, 95},
    {"texture_256x256_q100", Pattern::Texture, 256, 256, 12, 100, 0, 95},
    {"smooth_320x240_q100", Pattern::Smooth, 320, 240, 10, 100, 0, 95},
    {"smooth_320x240_q100_2attempts", Pattern::Smooth, 320, 240, 10, 100, 2, 81},
    {"texture_400x300_q96_3attempts", Pattern::Texture, 400, 300, 13, 96, 3, 88},
    {"blocks_400x304_q100_4attempts", Pattern::Blocks, 400, 304, 5, 100, 4, 70},
    {"blurred_400x300_q94_10attempts", Pattern::Blurred, 400, 300, 7, 94, 10, 93},
};

INSTANTIATE_TEST_SUITE_P(
    Golden, CliQualityTest, ::testing::ValuesIn(kQualityCases),
    [](const ::testing::TestParamInfo<QualityCase> &info) { return std::string(info.param.name); });

// --version prints "jpeg-archiver-cli <project version>" to stdout and exits 0.
TEST_F(CliTest, VersionPrintsProjectVersion)
{
    const fs::path outPath = dir_ / "stdout.txt";
    std::string cmd = std::string("\"") + JPEG_ARCHIVER_CLI + "\" --version > \"" + outPath.string()
                      + "\"";
#ifdef _WIN32
    cmd = "\"" + cmd + "\""; // cmd.exe strips the outer quotes
#endif
    // NOLINTNEXTLINE(bugprone-command-processor): runs the CLI under test
    const int status = std::system(cmd.c_str());
    ASSERT_EQ(status, 0);

    std::ifstream in(outPath, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::erase(text, '\r'); // the Windows CRT writes stdout in text mode
    EXPECT_EQ(text, std::string("jpeg-archiver-cli ") + JPEG_ARCHIVER_EXPECTED_VERSION + "\n");
}

// A failed write of the version (a full disk) is an error.
TEST_F(CliTest, VersionWriteFailureExitsNonZero)
{
#ifdef _WIN32
    GTEST_SKIP() << "no /dev/full on Windows";
#else
    if (!fs::exists("/dev/full"))
        GTEST_SKIP() << "no /dev/full";
    const std::string cmd = std::string("\"") + JPEG_ARCHIVER_CLI + "\" --version > /dev/full";
    // NOLINTNEXTLINE(bugprone-command-processor): runs the CLI under test
    const int status = std::system(cmd.c_str());
    ASSERT_TRUE(WIFEXITED(status));
    EXPECT_NE(WEXITSTATUS(status), 0);
#endif
}

} // namespace
