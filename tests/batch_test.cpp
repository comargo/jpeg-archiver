// Tests of the batch layer: the scanner and processFile().
#include "jpeg_test_utils.h"

#include <file_processor.h>
#include <scanner.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <latch>
#include <stop_token>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <sys/stat.h>
#endif

namespace fs = std::filesystem;
namespace batch = jpeg_archiver::batch;
using namespace testutil;

namespace {

class BatchTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        const auto *info = ::testing::UnitTest::GetInstance()->current_test_info();
        std::string name = std::string(info->test_suite_name()) + "_" + info->name();
        std::ranges::replace(name, '/', '_');
        dir_ = fs::temp_directory_path() / "jpeg-archiver-tests" / name;
        resetPermissions();
        fs::remove_all(dir_);
        fs::create_directories(dir_);
    }

    void TearDown() override
    {
        resetPermissions();
        if (!HasFailure())
            fs::remove_all(dir_);
    }

    // Undoes the read-only directories some tests create.
    void resetPermissions()
    {
        std::error_code ec;
        if (!fs::exists(dir_, ec))
            return;
        fs::permissions(dir_, fs::perms::owner_all, fs::perm_options::add, ec);
        for (auto it = fs::recursive_directory_iterator(dir_, ec);
             !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            if (it->is_directory(ec))
                fs::permissions(it->path(), fs::perms::owner_all, fs::perm_options::add, ec);
        }
    }

    // Takes write permission away from `dir`; false if that does not stop
    // creating files there (root, or a file system without permissions).
    static bool makeReadOnly(const fs::path &dir)
    {
        fs::permissions(
            dir, fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write,
            fs::perm_options::remove);
        const fs::path probe = dir / "probe";
        if (std::ofstream(probe).is_open()) {
            fs::remove(probe);
            return false;
        }
        return true;
    }

    static Bytes jpeg(int seed = 1)
    {
        return encodeJpeg(makeImage(Pattern::Shapes, 320, 240, seed), 98);
    }

    static std::vector<std::string> fileNames(const fs::path &dir)
    {
        std::vector<std::string> names;
        for (const auto &e : fs::directory_iterator(dir))
            names.push_back(e.path().filename().string());
        std::ranges::sort(names);
        return names;
    }

    fs::path dir_;
};

std::vector<std::string> relativeInputs(const batch::ScanResult &r, const fs::path &root)
{
    std::vector<std::string> out;
    out.reserve(r.jobs.size());
    for (const batch::Job &j : r.jobs)
        out.push_back(j.input.lexically_relative(root).generic_string());
    return out;
}

TEST(HasJpegExtension, IgnoresCase)
{
    for (const char *name : {"a.jpg", "a.JPG", "a.Jpg", "a.jpeg", "a.JPEG", "a.b.JpEg"})
        EXPECT_TRUE(batch::hasJpegExtension(name)) << name;
    for (const char *name : {"a.png", "a.jpgx", "jpg", "a.", "a", ".jpg.tmp", "a.jpe"})
        EXPECT_FALSE(batch::hasJpegExtension(name)) << name;
}

// Old: MainDialog::scanDirs matched only *.jpg, *.jpeg and *.JPG, so on a
// case-sensitive file system "x.JPEG" or "x.Jpg" were skipped.
TEST_F(BatchTest, ScanFindsJpegsInAnyCaseAndMapsRelativePaths)
{
    const fs::path in = dir_ / "in";
    const fs::path out = dir_ / "out";
    fs::create_directories(in / "sub" / "deeper");
    for (const char *name :
         {"a.jpg", "B.JPG", "c.Jpeg", "notes.txt", "img.png", "sub/d.JPEG", "sub/deeper/e.jpg"})
        writeFile(in / name, Bytes{1});

    const batch::ScanResult r = batch::scan(in, out);
    EXPECT_TRUE(r.errors.empty());
    const std::vector<std::string> expected
        = {"B.JPG", "a.jpg", "c.Jpeg", "sub/d.JPEG", "sub/deeper/e.jpg"};
    EXPECT_EQ(relativeInputs(r, in), expected);
    for (const batch::Job &j : r.jobs)
        EXPECT_EQ(j.output, out / j.input.lexically_relative(in)) << j.input;
}

TEST_F(BatchTest, ScanSurvivesSymlinkLoops)
{
    const fs::path in = dir_ / "in";
    fs::create_directories(in / "sub");
    writeFile(in / "a.jpg", Bytes{1});
    writeFile(in / "sub" / "b.jpg", Bytes{1});
    std::error_code ec;
    fs::create_directory_symlink(in, in / "sub" / "loop", ec);
    if (ec)
        GTEST_SKIP() << "cannot create a directory symlink: " << ec.message();

    const batch::ScanResult r = batch::scan(in, dir_ / "out");
    EXPECT_TRUE(r.errors.empty());
    const std::vector<std::string> expected = {"a.jpg", "sub/b.jpg"};
    EXPECT_EQ(relativeInputs(r, in), expected);
}

TEST_F(BatchTest, ScanFollowsSymlinkToOutsideDirectory)
{
    const fs::path in = dir_ / "in";
    const fs::path other = dir_ / "other";
    fs::create_directories(in);
    fs::create_directories(other);
    writeFile(other / "x.jpg", Bytes{1});
    std::error_code ec;
    fs::create_directory_symlink(other, in / "link", ec);
    if (ec)
        GTEST_SKIP() << "cannot create a directory symlink: " << ec.message();

    const batch::ScanResult r = batch::scan(in, dir_ / "out");
    ASSERT_EQ(r.jobs.size(), 1u);
    EXPECT_EQ(r.jobs[0].output, dir_ / "out" / "link" / "x.jpg");
}

// Review of step 4: with a symlink to a sibling directory, the output tree
// depended on which name the file system listed first.
TEST_F(BatchTest, ScanPrefersRealNameOverSymlinkAlias)
{
    const fs::path in = dir_ / "in";
    fs::create_directories(in / "real");
    fs::create_directories(in / "a");
    writeFile(in / "real" / "x.jpg", Bytes{1});
    std::error_code ec;
    // Both names sort before "real": "alias" in the root, "a/link" deeper.
    fs::create_directory_symlink(in / "real", in / "alias", ec);
    if (!ec)
        fs::create_directory_symlink(in / "real", in / "a" / "link", ec);
    if (ec)
        GTEST_SKIP() << "cannot create a directory symlink: " << ec.message();

    const batch::ScanResult r = batch::scan(in, dir_ / "out");
    EXPECT_TRUE(r.errors.empty());
    ASSERT_EQ(r.jobs.size(), 1u);
    EXPECT_EQ(r.jobs[0].input, in / "real" / "x.jpg");
    EXPECT_EQ(r.jobs[0].output, dir_ / "out" / "real" / "x.jpg");
}

// A second run into an output directory inside the input must not pick up
// the results of the first run.
TEST_F(BatchTest, ScanSkipsOutputInsideInput)
{
    const fs::path in = dir_ / "in";
    fs::create_directories(in / "compressed");
    writeFile(in / "a.jpg", Bytes{1});
    writeFile(in / "compressed" / "a.jpg", Bytes{1});

    const batch::ScanResult r = batch::scan(in, in / "compressed");
    EXPECT_TRUE(r.errors.empty());
    const std::vector<std::string> expected = {"a.jpg"};
    EXPECT_EQ(relativeInputs(r, in), expected);

    // The same directory spelled differently is still recognised.
    const batch::ScanResult r2 = batch::scan(in, in / "." / "compressed");
    EXPECT_EQ(relativeInputs(r2, in), expected);
}

TEST_F(BatchTest, ScanInPlaceKeepsEveryFile)
{
    const fs::path in = dir_ / "in";
    fs::create_directories(in / "sub");
    writeFile(in / "a.jpg", Bytes{1});
    writeFile(in / "sub" / "b.jpg", Bytes{1});

    const batch::ScanResult r = batch::scan(in, in);
    ASSERT_EQ(r.jobs.size(), 2u);
    for (const batch::Job &j : r.jobs)
        EXPECT_EQ(j.input, j.output);
}

// Old: MainDialog::scanDirs checked the input line edit instead of the output
// one, so a file input with a directory output wrote to the directory path.
TEST_F(BatchTest, ScanFileIntoExistingDirectory)
{
    writeFile(dir_ / "a.jpg", Bytes{1});
    fs::create_directories(dir_ / "out");

    const batch::ScanResult toDir = batch::scan(dir_ / "a.jpg", dir_ / "out");
    ASSERT_EQ(toDir.jobs.size(), 1u);
    EXPECT_EQ(toDir.jobs[0].output, dir_ / "out" / "a.jpg");

    // Review of step 4: "newdir/" was taken as a file name, so the write
    // failed and left an empty directory.
    const batch::ScanResult toNewDir = batch::scan(dir_ / "a.jpg", dir_ / "newdir" / "");
    ASSERT_EQ(toNewDir.jobs.size(), 1u);
    EXPECT_EQ(toNewDir.jobs[0].output, dir_ / "newdir" / "a.jpg");

    const batch::ScanResult toFile = batch::scan(dir_ / "a.jpg", dir_ / "b.jpg");
    ASSERT_EQ(toFile.jobs.size(), 1u);
    EXPECT_EQ(toFile.jobs[0].output, dir_ / "b.jpg");
}

TEST_F(BatchTest, ScanErrors)
{
    const batch::ScanResult missing = batch::scan(dir_ / "missing", dir_ / "out");
    EXPECT_TRUE(missing.jobs.empty());
    ASSERT_EQ(missing.errors.size(), 1u);
    EXPECT_EQ(missing.errors[0].path, dir_ / "missing");

    fs::create_directories(dir_ / "in");
    writeFile(dir_ / "in" / "a.jpg", Bytes{1});
    writeFile(dir_ / "file", Bytes{1});
    const batch::ScanResult outIsFile = batch::scan(dir_ / "in", dir_ / "file");
    EXPECT_TRUE(outIsFile.jobs.empty());
    ASSERT_EQ(outIsFile.errors.size(), 1u);
    EXPECT_EQ(outIsFile.errors[0].path, dir_ / "file");
}

TEST_F(BatchTest, ScanReportsUnreadableDirectoryAndGoesOn)
{
    const fs::path in = dir_ / "in";
    fs::create_directories(in / "locked");
    writeFile(in / "a.jpg", Bytes{1});
    writeFile(in / "locked" / "b.jpg", Bytes{1});
    fs::permissions(in / "locked", fs::perms::none);
    std::error_code ec;
    if (fs::directory_iterator(in / "locked", ec); !ec)
        GTEST_SKIP() << "permissions do not stop reading (root?)";

    const batch::ScanResult r = batch::scan(in, dir_ / "out");
    const std::vector<std::string> expected = {"a.jpg"};
    EXPECT_EQ(relativeInputs(r, in), expected);
    ASSERT_EQ(r.errors.size(), 1u);
    EXPECT_EQ(r.errors[0].path, in / "locked");
}

// Sourcery review of PR #8: a status lookup error (here a broken link named
// like a JPEG) skipped the entry silently, so the CLI reported success.
TEST_F(BatchTest, ScanReportsBrokenJpegLink)
{
    const fs::path in = dir_ / "in";
    fs::create_directories(in);
    writeFile(in / "a.jpg", Bytes{1});
    std::error_code ec;
    fs::create_symlink(in / "missing.jpg", in / "broken.jpg", ec);
    if (!ec)
        fs::create_symlink(in / "missing.txt", in / "broken.txt", ec);
    if (ec)
        GTEST_SKIP() << "cannot create a symlink: " << ec.message();

    const batch::ScanResult r = batch::scan(in, dir_ / "out");
    const std::vector<std::string> expected = {"a.jpg"};
    EXPECT_EQ(relativeInputs(r, in), expected);
    ASSERT_EQ(r.errors.size(), 1u); // broken.txt does not count
    EXPECT_EQ(r.errors[0].path, in / "broken.jpg");
}

// Issue #22: a stop requested before the scan gives nothing, whatever the
// input: no jobs, no errors (not even for a missing input), `stopped` set.
// A token that is never stopped changes nothing.
TEST_F(BatchTest, ScanStoppedBeforeStartGivesNothing)
{
    const fs::path in = dir_ / "in";
    fs::create_directories(in / "sub");
    writeFile(in / "a.jpg", Bytes{1});
    writeFile(in / "sub" / "b.jpg", Bytes{1});

    std::stop_source stop;
    const batch::ScanResult running = batch::scan(in, dir_ / "out", stop.get_token());
    EXPECT_FALSE(running.stopped);
    EXPECT_EQ(relativeInputs(running, in), (std::vector<std::string>{"a.jpg", "sub/b.jpg"}));

    stop.request_stop();
    for (const fs::path &input : {in, in / "a.jpg", dir_ / "missing"}) {
        const batch::ScanResult r = batch::scan(input, dir_ / "out", stop.get_token());
        EXPECT_TRUE(r.stopped) << input;
        EXPECT_TRUE(r.jobs.empty()) << input;
        EXPECT_TRUE(r.errors.empty()) << input;
    }
}

// Issue #22: a stop requested from another thread while the tree is walked
// ends the walk; a stopped scan never hands back a partial job list. Which
// of the two outcomes a run gets depends on timing, so both are checked.
TEST_F(BatchTest, ScanStoppedDuringTheWalkGivesNoPartialList)
{
    const fs::path in = dir_ / "in";
    constexpr int dirs = 40;
    constexpr int filesPerDir = 50;
    for (int d = 0; d < dirs; ++d) {
        const fs::path sub = in / ("d" + std::to_string(d));
        fs::create_directories(sub);
        for (int f = 0; f < filesPerDir; ++f)
            writeFile(sub / ("f" + std::to_string(f) + ".jpg"), Bytes{1});
    }
    constexpr std::size_t all = std::size_t{dirs} * filesPerDir;
    const auto begin = std::chrono::steady_clock::now();
    ASSERT_EQ(batch::scan(in, dir_ / "out").jobs.size(), all);
    const auto whole = std::chrono::steady_clock::now() - begin;

    // The stop comes at spread points of a whole walk's time, so that most
    // rounds stop in the middle of it.
    constexpr int rounds = 10;
    int stopped = 0;
    for (int round = 0; round < rounds; ++round) {
        std::stop_source stop;
        std::latch started(1);
        std::jthread stopper([&] {
            started.wait();
            std::this_thread::sleep_for(whole * round / rounds);
            stop.request_stop();
        });
        started.count_down();
        const batch::ScanResult r = batch::scan(in, dir_ / "out", stop.get_token());
        if (r.stopped) {
            ++stopped;
            EXPECT_TRUE(r.jobs.empty()) << round;
            EXPECT_TRUE(r.errors.empty()) << round;
        } else {
            EXPECT_EQ(r.jobs.size(), all) << round;
        }
    }
    // Not asserted (timing): most rounds are expected to be stopped.
    RecordProperty("stopped_rounds", stopped);
}

// Sourcery review of PR #8: a FIFO input blocked the read forever (and a
// device could fill the memory).
TEST_F(BatchTest, NonRegularInputIsRejected)
{
#ifdef _WIN32
    GTEST_SKIP() << "no FIFOs";
#else
    const fs::path fifo = dir_ / "pipe.jpg";
    ASSERT_EQ(::mkfifo(fifo.c_str(), 0600), 0);

    const batch::ScanResult r = batch::scan(fifo, dir_ / "out.jpg");
    EXPECT_TRUE(r.jobs.empty());
    ASSERT_EQ(r.errors.size(), 1u);
    EXPECT_EQ(r.errors[0].path, fifo);

    fs::create_directories(dir_ / "in");
    ASSERT_EQ(::mkfifo((dir_ / "in" / "pipe.jpg").c_str(), 0600), 0);
    EXPECT_TRUE(batch::scan(dir_ / "in", dir_ / "out").jobs.empty());

    // processFile on its own (a job built by hand) must not block either.
    const batch::FileReport report = batch::processFile({fifo, dir_ / "out.jpg"}, {});
    EXPECT_EQ(report.status, batch::Status::Failed);
    EXPECT_EQ(report.message, "not a regular file");
    EXPECT_FALSE(fs::exists(dir_ / "out.jpg"));
#endif
}

TEST_F(BatchTest, ProcessRecompressesAndCreatesDirectories)
{
    const Bytes input = jpeg();
    writeFile(dir_ / "in.jpg", input);
    const fs::path out = dir_ / "new" / "dirs" / "out.jpg";

    const batch::FileReport r = batch::processFile({dir_ / "in.jpg", out}, {});
    ASSERT_EQ(r.status, batch::Status::Recompressed) << r.message;
    EXPECT_GT(r.quality, 0);
    EXPECT_EQ(r.inSize, input.size());
    const Bytes output = readFile(out);
    EXPECT_EQ(r.outSize, output.size());
    EXPECT_LT(output.size(), input.size());
    EXPECT_NO_THROW(inspectJpeg(output));
    EXPECT_EQ(fileNames(out.parent_path()), std::vector<std::string>{"out.jpg"}); // no temporary left
}

TEST_F(BatchTest, ProcessCopiesWhatIsNotRecompressed)
{
    const Bytes input = jpeg();
    writeFile(dir_ / "in.jpg", input);
    ASSERT_EQ(
        batch::processFile({dir_ / "in.jpg", dir_ / "once.jpg"}, {}).status,
        batch::Status::Recompressed);

    const batch::FileReport r = batch::processFile({dir_ / "once.jpg", dir_ / "twice.jpg"}, {});
    EXPECT_EQ(r.status, batch::Status::Copied);
    EXPECT_EQ(r.quality, 0);
    EXPECT_EQ(r.message, "already processed");
    EXPECT_TRUE(readFile(dir_ / "twice.jpg") == readFile(dir_ / "once.jpg"));
    EXPECT_EQ(r.outSize, r.inSize);
}

TEST_F(BatchTest, ProcessCopiesNoGainAndUnsupported)
{
    const Bytes noGain = encodeJpeg(makeImage(Pattern::Smooth, 128, 96, 3), 50);
    EncodeOptions cmyk;
    cmyk.quality = 95;
    cmyk.colorSpace = ColorSpace::Cmyk;
    const Bytes unsupported = encodeJpeg(makeImage(Pattern::Shapes, 200, 150, 1), cmyk);
    writeFile(dir_ / "nogain.jpg", noGain);
    writeFile(dir_ / "cmyk.jpg", unsupported);

    const batch::FileReport r1 = batch::processFile({dir_ / "nogain.jpg", dir_ / "out1.jpg"}, {});
    EXPECT_EQ(r1.status, batch::Status::Copied);
    EXPECT_EQ(r1.message, "recompression would not make the file smaller");
    EXPECT_TRUE(readFile(dir_ / "out1.jpg") == noGain);

    const batch::FileReport r2 = batch::processFile({dir_ / "cmyk.jpg", dir_ / "out2.jpg"}, {});
    EXPECT_EQ(r2.status, batch::Status::Copied);
    EXPECT_EQ(r2.message, "unsupported image");
    EXPECT_TRUE(readFile(dir_ / "out2.jpg") == unsupported);
}

// Decided in step 4: a corrupt input is an error and nothing is written.
TEST_F(BatchTest, ProcessCorruptInputWritesNothing)
{
    writeFile(dir_ / "in.jpg", Bytes{'n', 'o', 't', ' ', 'j', 'p', 'e', 'g'});
    const batch::FileReport r = batch::processFile({dir_ / "in.jpg", dir_ / "out.jpg"}, {});
    EXPECT_EQ(r.status, batch::Status::Failed);
    EXPECT_FALSE(r.message.empty());
    EXPECT_EQ(fileNames(dir_), std::vector<std::string>{"in.jpg"});
}

TEST_F(BatchTest, ProcessMissingInputFails)
{
    const batch::FileReport r = batch::processFile({dir_ / "missing.jpg", dir_ / "out.jpg"}, {});
    EXPECT_EQ(r.status, batch::Status::Failed);
    EXPECT_FALSE(r.message.empty());
    EXPECT_FALSE(fs::exists(dir_ / "out.jpg"));
}

TEST_F(BatchTest, ProcessKeepsExistingOutputWithoutOverwrite)
{
    writeFile(dir_ / "in.jpg", jpeg());
    const Bytes existing{'o', 'l', 'd'};
    writeFile(dir_ / "out.jpg", existing);

    const batch::FileReport r = batch::processFile({dir_ / "in.jpg", dir_ / "out.jpg"}, {});
    EXPECT_EQ(r.status, batch::Status::Failed);
    EXPECT_TRUE(readFile(dir_ / "out.jpg") == existing);

    batch::BatchOptions overwrite;
    overwrite.overwrite = true;
    const batch::FileReport r2 = batch::processFile({dir_ / "in.jpg", dir_ / "out.jpg"}, overwrite);
    EXPECT_EQ(r2.status, batch::Status::Recompressed) << r2.message;
    EXPECT_NO_THROW(inspectJpeg(readFile(dir_ / "out.jpg")));
}

// Review of step 4: replacing a file (in place, or overwrite) gave it the
// umask's default mode, so a private 0600 photo became readable by others.
TEST_F(BatchTest, OverwriteKeepsPermissions)
{
#ifdef _WIN32
    GTEST_SKIP() << "POSIX permissions";
#else
    writeFile(dir_ / "a.jpg", jpeg());
    const auto mode = fs::perms::owner_read | fs::perms::owner_write;
    fs::permissions(dir_ / "a.jpg", mode);
    batch::BatchOptions overwrite;
    overwrite.overwrite = true;

    const batch::FileReport r = batch::processFile({dir_ / "a.jpg", dir_ / "a.jpg"}, overwrite);
    ASSERT_EQ(r.status, batch::Status::Recompressed) << r.message;
    EXPECT_EQ(fs::status(dir_ / "a.jpg").permissions(), mode);
#endif
}

TEST_F(BatchTest, InPlaceNeedsOverwrite)
{
    const Bytes input = jpeg();
    writeFile(dir_ / "a.jpg", input);
    const batch::FileReport r = batch::processFile({dir_ / "a.jpg", dir_ / "a.jpg"}, {});
    EXPECT_EQ(r.status, batch::Status::Failed);
    EXPECT_TRUE(readFile(dir_ / "a.jpg") == input);
}

// The temporary is created and written, but the rename fails: it must be
// removed and the existing output (here a directory) left alone.
TEST_F(BatchTest, FailedRenameRemovesTemporary)
{
    writeFile(dir_ / "in.jpg", jpeg());
    fs::create_directories(dir_ / "out" / "a.jpg");
    writeFile(dir_ / "out" / "a.jpg" / "keep", Bytes{1});
    batch::BatchOptions overwrite;
    overwrite.overwrite = true;

    const batch::FileReport r
        = batch::processFile({dir_ / "in.jpg", dir_ / "out" / "a.jpg"}, overwrite);
    EXPECT_EQ(r.status, batch::Status::Failed);
    EXPECT_FALSE(r.message.empty());
    EXPECT_EQ(fileNames(dir_ / "out"), std::vector<std::string>{"a.jpg"});
    EXPECT_EQ(fileNames(dir_ / "out" / "a.jpg"), std::vector<std::string>{"keep"});
}

// Review of step 4: the temporary's name embedded the output's, so a name
// close to the length limit could not be written.
TEST_F(BatchTest, LongOutputNameFits)
{
#ifdef _WIN32
    GTEST_SKIP() << "the full path would exceed MAX_PATH";
#endif
    writeFile(dir_ / "in.jpg", jpeg());
    // 249 bytes: within NAME_MAX (255), but not with 16 more for a temporary.
    const std::string name = std::string(245, 'x') + ".jpg";
    writeFile(dir_ / name, Bytes{'o', 'l', 'd'});
    batch::BatchOptions overwrite;
    overwrite.overwrite = true;

    const batch::FileReport r = batch::processFile({dir_ / "in.jpg", dir_ / name}, overwrite);
    EXPECT_EQ(r.status, batch::Status::Recompressed) << r.message;
}

TEST_F(BatchTest, ProcessInPlace)
{
    const Bytes input = jpeg();
    writeFile(dir_ / "a.jpg", input);
    batch::BatchOptions overwrite;
    overwrite.overwrite = true;

    const batch::FileReport r = batch::processFile({dir_ / "a.jpg", dir_ / "a.jpg"}, overwrite);
    ASSERT_EQ(r.status, batch::Status::Recompressed) << r.message;
    EXPECT_LT(readFile(dir_ / "a.jpg").size(), input.size());
    EXPECT_EQ(fileNames(dir_), std::vector<std::string>{"a.jpg"});
}

// A write that fails must leave an existing output as it was.
TEST_F(BatchTest, WriteFailureKeepsExistingOutput)
{
    writeFile(dir_ / "in.jpg", jpeg());
    fs::create_directories(dir_ / "out");
    const Bytes existing{'o', 'l', 'd'};
    writeFile(dir_ / "out" / "a.jpg", existing);
    if (!makeReadOnly(dir_ / "out"))
        GTEST_SKIP() << "a read-only directory is still writable (root?)";

    batch::BatchOptions overwrite;
    overwrite.overwrite = true;
    const batch::FileReport r
        = batch::processFile({dir_ / "in.jpg", dir_ / "out" / "a.jpg"}, overwrite);
    EXPECT_EQ(r.status, batch::Status::Failed);
    EXPECT_FALSE(r.message.empty());
    EXPECT_TRUE(readFile(dir_ / "out" / "a.jpg") == existing);
    EXPECT_EQ(fileNames(dir_ / "out"), std::vector<std::string>{"a.jpg"});
}

TEST_F(BatchTest, OutputParentIsAFileFails)
{
    writeFile(dir_ / "in.jpg", jpeg());
    writeFile(dir_ / "file", Bytes{1});
    const batch::FileReport r = batch::processFile({dir_ / "in.jpg", dir_ / "file" / "out.jpg"}, {});
    EXPECT_EQ(r.status, batch::Status::Failed);
    EXPECT_FALSE(r.message.empty());
}

} // namespace
