// jpeg-archiver-cli <input> <output> [attempts]
// Recompresses one file, or every JPEG under a directory into the same tree
// under the output directory. One status line per file goes to stderr:
// DONE (recompressed), COPY (the input was copied unchanged) or ERR.
#include <file_processor.h>
#include <scanner.h>

#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <system_error>

namespace batch = jpeg_archiver::batch;

namespace {

void report(const std::string &line)
{
    std::fputs(line.c_str(), stderr);
}

// path::string() throws on Windows for names the narrow code page cannot
// hold; fall back to the UTF-8 bytes.
std::string displayPath(const std::filesystem::path &path)
{
    try {
        return path.string();
    } catch (const std::exception &) {
        const std::u8string u8 = path.u8string();
        return {u8.begin(), u8.end()};
    }
}

// Prints the status line of one file.
void printReport(const batch::FileReport &r)
{
    const std::string in = displayPath(r.input);
    switch (r.status) {
    case batch::Status::Recompressed:
        report(
            std::format(
                "DONE {}, q={}, original={}, new={}, ratio={}%\n", in, r.quality, r.inSize,
                r.outSize, 100 * r.outSize / r.inSize));
        return;
    case batch::Status::Copied:
        report(std::format("COPY {}\n", in));
        return;
    case batch::Status::Failed:
        break;
    }
    report(std::format("ERR  {} {}\n", in, r.message));
}

// Parses a positive number; anything else (0, junk, out of range) gives 0,
// which keeps the default.
int parseAttempts(const char *text)
{
    const std::string_view s(text);
    int value = 0;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
    if (ec != std::errc() || end != s.data() + s.size() || value < 1)
        return 0;
    return value;
}

int run(const char *input, const char *output, int attempts)
{
    batch::BatchOptions options;
    options.overwrite = true;
    if (attempts > 0)
        options.recompress.attempts = attempts;

    bool ok = true;
    const batch::ScanResult scan = batch::scan(input, output);
    for (const batch::ScanError &e : scan.errors) {
        report(std::format("ERR  {} {}\n", displayPath(e.path), e.message));
        ok = false;
    }
    for (const batch::Job &job : scan.jobs) {
        const batch::FileReport r = batch::processFile(job, options);
        if (r.status == batch::Status::Failed)
            ok = false;
        // A status line that cannot be formatted (std::bad_alloc) must not
        // stop the remaining files.
        try {
            printReport(r);
        } catch (const std::exception &e) {
            std::fprintf(stderr, "ERR  (status of a file not printed: %s)\n", e.what());
            ok = false;
        }
    }
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}

} // namespace

int main(int argc, char *argv[])
{
    if (argc < 3) {
        std::fputs(
            "Not enough parameters\n"
            "jpeg-archiver-cli <input> <output> [attempts]\n"
            "  <input> and <output> are files, or directories to process recursively\n",
            stderr);
        return EXIT_FAILURE;
    }

    const int attempts = argc >= 4 ? parseAttempts(argv[3]) : 0;

    try {
        return run(argv[1], argv[2], attempts);
    } catch (const std::exception &e) { // std::bad_alloc while formatting
        std::fprintf(stderr, "ERR  %s %s\n", argv[1], e.what());
        return EXIT_FAILURE;
    }
}
