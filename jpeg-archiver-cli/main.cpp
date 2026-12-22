// jpeg-archiver-cli <input> <output> [attempts]
// Recompresses one file. One status line goes to stderr: DONE (recompressed),
// COPY (the input was copied unchanged) or ERR.
#include <recompressor.h>

#include <charconv>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace core = jpeg_archiver::core;

namespace {

using Bytes = std::vector<unsigned char>;

struct FileCloser {
    void operator()(std::FILE* f) const { std::fclose(f); }
};
using FilePtr = std::unique_ptr<std::FILE, FileCloser>;

void report(const std::string& line)
{
    std::fputs(line.c_str(), stderr);
}

std::string errnoText()
{
    return std::strerror(errno);
}

std::optional<Bytes> readFile(const char* path, std::string& error)
{
    FilePtr file(std::fopen(path, "rb"));
    if(!file) {
        error = errnoText();
        return std::nullopt;
    }
    Bytes data;
    unsigned char buffer[64 * 1024];
    std::size_t n = 0;
    while((n = std::fread(buffer, 1, sizeof buffer, file.get())) > 0)
        data.insert(data.end(), buffer, buffer + n);
    if(std::ferror(file.get())) {
        error = errnoText();
        return std::nullopt;
    }
    return data;
}

bool writeFile(const char* path, const Bytes& data, std::string& error)
{
    std::FILE* file = std::fopen(path, "wb");
    if(!file) {
        error = errnoText();
        return false;
    }
    const bool written = std::fwrite(data.data(), 1, data.size(), file) == data.size();
    const int writeErrno = errno;
    const bool closed = std::fclose(file) == 0;
    if(!written || !closed) {
        error = std::strerror(written ? errno : writeErrno);
        return false;
    }
    return true;
}

bool processFile(const char* inPath, const char* outPath, int attempts)
{
    std::string error;
    const std::optional<Bytes> input = readFile(inPath, error);
    if(!input) {
        report(std::format("ERR  {} {}\n", inPath, error));
        return false;
    }

    core::Options options;
    if(attempts > 0)
        options.attempts = attempts;

    const auto result = core::recompress(*input, options);
    if(!result) {
        report(std::format("ERR  {} {}\n", inPath, result.error().message));
        return false;
    }

    // Every outcome but Recompressed leaves the file as it is: copy it.
    const Bytes& output = result->outcome == core::Outcome::Recompressed ? result->data : *input;
    // The status is printed only once the output is written.
    if(!writeFile(outPath, output, error)) {
        report(std::format("ERR  {} {}\n", inPath, error));
        return false;
    }
    if(result->outcome == core::Outcome::Recompressed) {
        report(std::format("DONE {}, q={}, original={}, new={}, ratio={}%\n", inPath, result->quality,
                           input->size(), output.size(), 100 * output.size() / input->size()));
    }
    else {
        report(std::format("COPY {}\n", inPath));
    }
    return true;
}

// Parses a positive number; anything else (0, junk, out of range) gives 0,
// which keeps the default.
int parseAttempts(const char* text)
{
    const std::string_view s(text);
    int value = 0;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
    if(ec != std::errc() || end != s.data() + s.size() || value < 1)
        return 0;
    return value;
}

}  // namespace

int main(int argc, char* argv[])
{
    if(argc < 3) {
        std::fputs("Not enough parameters\n"
                   "jpeg-archiver-cli <input> <output> [attempts]\n",
                   stderr);
        return EXIT_FAILURE;
    }

    const int attempts = argc >= 4 ? parseAttempts(argv[3]) : 0;

    try {
        return processFile(argv[1], argv[2], attempts) ? EXIT_SUCCESS : EXIT_FAILURE;
    }
    catch(const std::exception& e) {  // std::bad_alloc while reading the input
        std::fprintf(stderr, "ERR  %s %s\n", argv[1], e.what());
        return EXIT_FAILURE;
    }
}
