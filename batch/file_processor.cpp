#include "file_processor.h"

#include <recompressor.h>

#include <cerrno>
#include <cstdio>
#include <exception>
#include <format>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <system_error>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace jpeg_archiver::batch {

namespace {

using Bytes = std::vector<unsigned char>;

struct FileCloser
{
    void operator()(std::FILE *f) const { std::fclose(f); }
};
using FilePtr = std::unique_ptr<std::FILE, FileCloser>;

// fopen with a wide path on Windows, so that any file name works. "x":
// fail if the file exists. Sets errno on failure.
std::FILE *openFile(const fs::path &path, bool write)
{
#ifdef _WIN32
    std::FILE *file = nullptr;
    const errno_t error = _wfopen_s(&file, path.c_str(), write ? L"wbx" : L"rb");
    if (error != 0)
        errno = error;
    return file;
#else
    return std::fopen(path.c_str(), write ? "wbx" : "rb");
#endif
}

std::string errnoMessage(int error)
{
    return std::generic_category().message(error);
}

std::optional<Bytes> readFile(const fs::path &path, std::string &error)
{
    // Only regular files: opening a FIFO blocks, and a device may never end.
    std::error_code ec;
    const fs::file_status status = fs::status(path, ec);
    if (ec) {
        error = ec.message();
        return std::nullopt;
    }
    if (!fs::is_regular_file(status)) {
        error = "not a regular file";
        return std::nullopt;
    }
    errno = 0;
    FilePtr file(openFile(path, false));
    if (!file) {
        error = errnoMessage(errno);
        return std::nullopt;
    }
    Bytes data;
    unsigned char buffer[64 * 1024];
    std::size_t n = 0;
    while ((n = std::fread(buffer, 1, sizeof buffer, file.get())) > 0)
        data.insert(data.end(), buffer, buffer + n);
    if (std::ferror(file.get())) {
        error = errnoMessage(errno);
        return std::nullopt;
    }
    return data;
}

// Writes all of `data` and makes it durable before the file is published.
bool writeAndClose(FilePtr file, std::span<const unsigned char> data, std::string &error)
{
    errno = 0;
    bool ok = std::fwrite(data.data(), 1, data.size(), file.get()) == data.size()
              && std::fflush(file.get()) == 0;
#ifdef _WIN32
    ok = ok && _commit(_fileno(file.get())) == 0;
#else
    ok = ok && fsync(fileno(file.get())) == 0;
#endif
    int lastErrno = errno;
    errno = 0;
    if (std::fclose(file.release()) != 0 && ok) {
        ok = false;
        lastErrno = errno;
    }
    if (!ok)
        error = errnoMessage(lastErrno);
    return ok;
}

// Creates a new file in `dir` with a short random name (the output's own
// name could push it over the length limit). Exclusive, so another writer's
// temporary is never reused.
FilePtr createTemporary(const fs::path &dir, fs::path &tempPath, std::string &error)
{
    std::random_device seed;
    std::mt19937 random(seed());
    for (int i = 0; i < 100; ++i) {
        // Starts with a dot and ends in .tmp: never picked up by the scanner.
        tempPath = dir / std::format(".jpa-{:08x}.tmp", random());
        errno = 0;
        FilePtr file(openFile(tempPath, true));
        if (file)
            return file;
        if (errno != EEXIST) {
            error = errnoMessage(errno);
            return nullptr;
        }
    }
    error = errnoMessage(EEXIST);
    return nullptr;
}

// Removes a file this call created unless disarmed: also when an exception
// unwinds, so neither a partial output nor a temporary is left behind.
class RemoveOnExit
{
public:
    explicit RemoveOnExit(fs::path path) noexcept
        : path_(std::move(path))
    {}
    RemoveOnExit(const RemoveOnExit &) = delete;
    RemoveOnExit &operator=(const RemoveOnExit &) = delete;
    ~RemoveOnExit()
    {
        if (armed_) {
            std::error_code ec;
            fs::remove(path_, ec);
        }
    }
    void disarm() noexcept { armed_ = false; }

private:
    fs::path path_;
    bool armed_ = true;
};

// Without overwrite: creates `output` exclusively, so a file that appeared
// since the check is never replaced. On failure only this new file is removed.
bool writeNew(const fs::path &output, std::span<const unsigned char> data, std::string &error)
{
    errno = 0;
    FilePtr file(openFile(output, true));
    if (!file) {
        error = errnoMessage(errno);
        return false;
    }
    RemoveOnExit created(output);
    if (!writeAndClose(std::move(file), data, error))
        return false;
    created.disarm();
    return true;
}

// With overwrite: writes `data` to a temporary file next to `output` and
// renames it over `output`, so that an existing output is replaced only by a
// complete file. The replaced file's permissions are kept; its owner, a
// symlink or a hard link are not (the output becomes a new regular file).
bool replaceFile(const fs::path &output, std::span<const unsigned char> data, std::string &error)
{
    fs::path tempPath;
    FilePtr file = createTemporary(output.parent_path(), tempPath, error);
    if (!file)
        return false;
    RemoveOnExit temporary(tempPath);

    std::error_code ec;
    const fs::file_status existing = fs::status(output, ec);
    if (!ec && fs::is_regular_file(existing))
        fs::permissions(tempPath, existing.permissions(), ec); // best effort

    if (!writeAndClose(std::move(file), data, error))
        return false;
    fs::rename(tempPath, output, ec);
    if (ec) {
        error = ec.message();
        return false;
    }
    temporary.disarm();
    return true;
}

bool writeFile(
    const fs::path &output, std::span<const unsigned char> data, bool overwrite, std::string &error)
{
    const fs::path dir = output.parent_path();
    if (!dir.empty()) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        if (ec) {
            error = ec.message();
            return false;
        }
    }
    return overwrite ? replaceFile(output, data, error) : writeNew(output, data, error);
}

const char *copyReason(core::Outcome outcome)
{
    switch (outcome) {
    case core::Outcome::AlreadyProcessed:
        return "already processed";
    case core::Outcome::NoGain:
        return "recompression would not make the file smaller";
    case core::Outcome::Unsupported:
        return "unsupported image";
    case core::Outcome::Recompressed:
        break;
    }
    return "";
}

} // namespace

FileReport processFile(const Job &job, const BatchOptions &options) noexcept
{
    FileReport report;
    try {
        report.input = job.input;
        report.output = job.output;

        if (!options.overwrite) {
            std::error_code ec;
            if (fs::exists(fs::symlink_status(job.output, ec))) {
                report.message = errnoMessage(EEXIST);
                return report;
            }
        }

        const std::optional<Bytes> input = readFile(job.input, report.message);
        if (!input)
            return report;
        report.inSize = input->size();

        const auto result = core::recompress(*input, options.recompress);
        if (!result) {
            report.message = result.error().message;
            return report;
        }

        const bool recompressed = result->outcome == core::Outcome::Recompressed;
        // The core never returns a copy of the input: copy it here.
        const Bytes &output = recompressed ? result->data : *input;
        // Everything that can throw happens before the write: once the
        // output is written, the report must say so.
        std::string reason = copyReason(result->outcome);
        if (!writeFile(job.output, output, options.overwrite, report.message))
            return report;

        report.status = recompressed ? Status::Recompressed : Status::Copied;
        report.quality = recompressed ? result->quality : 0;
        report.outSize = output.size();
        report.message = std::move(reason);
    } catch (const std::exception &e) { // std::bad_alloc, std::random_device, path conversion
        report.status = Status::Failed;
        report.quality = 0;
        report.outSize = 0;
        report.message = e.what();
    }
    return report;
}

} // namespace jpeg_archiver::batch
