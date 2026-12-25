// jpeg-archiver-cli <input> <output> [attempts]
// jpeg-archiver-cli --version
// Recompresses one file, or every JPEG under a directory into the same tree
// under the output directory. One status line per file goes to stderr:
// DONE (recompressed), COPY (the input was copied unchanged) or ERR.
#include <file_processor.h>
#include <jpeg_archiver_version.h>
#include <scanner.h>

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace batch = jpeg_archiver::batch;
namespace fs = std::filesystem;

namespace {

#ifdef _WIN32
// Converts between a narrow code page and UTF-16; an empty result for an
// empty or unconvertible input.
std::wstring toWide(std::string_view text, UINT codePage)
{
    if (text.empty())
        return {};
    const int size = static_cast<int>(text.size());
    const int n = MultiByteToWideChar(codePage, 0, text.data(), size, nullptr, 0);
    if (n <= 0)
        return {};
    std::wstring wide(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(codePage, 0, text.data(), size, wide.data(), n);
    return wide;
}

std::string toUtf8(std::wstring_view wide)
{
    if (wide.empty())
        return {};
    const int size = static_cast<int>(wide.size());
    const int n = WideCharToMultiByte(CP_UTF8, 0, wide.data(), size, nullptr, 0, nullptr, nullptr);
    if (n <= 0)
        return {};
    std::string utf8(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), size, utf8.data(), n, nullptr, nullptr);
    return utf8;
}
#endif

// Writes one line. On Windows a console gets it as UTF-16 (WriteConsoleW), so
// any name is shown as far as the console's font can draw it, whatever the
// console's code page; a redirected stderr gets the bytes as they are.
void report(const std::string &line)
{
#ifdef _WIN32
    HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
    DWORD mode = 0;
    if (h != nullptr && h != INVALID_HANDLE_VALUE && GetConsoleMode(h, &mode)) {
        // CRLF as the CRT's text mode writes it, in case the console does
        // not return the cursor on LF (DISABLE_NEWLINE_AUTO_RETURN).
        std::string crlf;
        for (const char c : line) {
            if (c == '\n')
                crlf.push_back('\r');
            crlf.push_back(c);
        }
        const std::wstring wide = toWide(crlf, CP_UTF8);
        const wchar_t *data = wide.data();
        size_t left = wide.size();
        while (left > 0) {
            DWORD written = 0;
            if (!WriteConsoleW(h, data, static_cast<DWORD>(left), &written, nullptr) || written == 0)
                break;
            data += written;
            left -= written;
        }
        // Fall back to the bytes only if nothing reached the console, so that
        // no part of the line is printed twice.
        if (left < wide.size() || wide.empty())
            return;
    }
#endif
    std::fputs(line.c_str(), stderr);
}

// A path for the status line: UTF-8 on Windows (path::string() would be the
// ANSI code page, which loses or throws on other names), the native bytes
// elsewhere, as before (UTF-8 for UTF-8 names).
std::string displayPath(const fs::path &path)
{
#ifdef _WIN32
    return toUtf8(path.native());
#else
    return path.native();
#endif
}

// A message from batch or the standard library is in the native narrow
// encoding: the ANSI code page on Windows (MSVC localises system messages),
// UTF-8 elsewhere.
std::string displayMessage(const std::string &message)
{
#ifdef _WIN32
    return toUtf8(toWide(message, CP_ACP));
#else
    return message;
#endif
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
    report(std::format("ERR  {} {}\n", in, displayMessage(r.message)));
}

// Parses a positive number; anything else (0, junk, out of range) gives 0,
// which keeps the default. Only ASCII digits can be valid, so a wide argument
// is narrowed digit by digit.
template<typename Char>
int parseAttempts(std::basic_string_view<Char> text)
{
    std::string digits;
    for (const Char c : text) {
        if (c < Char('0') || c > Char('9'))
            return 0;
        digits.push_back(static_cast<char>(c));
    }
    int value = 0;
    const auto [end, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), value);
    if (ec != std::errc() || end != digits.data() + digits.size() || value < 1)
        return 0;
    return value;
}

int run(const fs::path &input, const fs::path &output, int attempts)
{
    batch::BatchOptions options;
    options.overwrite = true;
    if (attempts > 0)
        options.recompress.attempts = attempts;

    bool ok = true;
    const batch::ScanResult scan = batch::scan(input, output);
    for (const batch::ScanError &e : scan.errors) {
        report(std::format("ERR  {} {}\n", displayPath(e.path), displayMessage(e.message)));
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

// The paths are built from the command line's own strings: wide on Windows
// (wmain), so that names outside the ANSI code page survive.
template<typename Char>
int cliMain(int argc, Char *argv[])
{
    // Exactly "--version" as the first argument (whatever follows is ignored):
    // the version on stdout, exit code 0.
    // Compared per character: argv is wchar_t on Windows (wmain).
    if (argc >= 2
        && std::ranges::equal(std::basic_string_view<Char>(argv[1]), std::string_view("--version"))) {
        const bool failed = std::puts("jpeg-archiver-cli " JPEG_ARCHIVER_VERSION) < 0
                            || std::fflush(stdout) != 0 || std::ferror(stdout) != 0;
        return failed ? EXIT_FAILURE : EXIT_SUCCESS;
    }

    if (argc < 3) {
        std::fputs(
            "Not enough parameters\n"
            "jpeg-archiver-cli <input> <output> [attempts]\n"
            "jpeg-archiver-cli --version\n"
            "  <input> and <output> are files, or directories to process recursively\n",
            stderr);
        return EXIT_FAILURE;
    }

    try {
        const int attempts = argc >= 4 ? parseAttempts(std::basic_string_view<Char>(argv[3])) : 0;
        return run(fs::path(argv[1]), fs::path(argv[2]), attempts);
    } catch (const std::exception &e) { // std::bad_alloc while formatting
        try {
            report(
                std::format("ERR  {} {}\n", displayPath(fs::path(argv[1])), displayMessage(e.what())));
        } catch (const std::exception &) {
            std::fprintf(stderr, "ERR  %s\n", e.what());
        }
        return EXIT_FAILURE;
    }
}

} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t *argv[])
#else
int main(int argc, char *argv[])
#endif
{
    return cliMain(argc, argv);
}
