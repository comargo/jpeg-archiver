#include "scanner.h"

#include <algorithm>
#include <exception>
#include <set>
#include <stop_token>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>

namespace fs = std::filesystem;

namespace jpeg_archiver::batch {

namespace {

char asciiLower(char c)
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

bool equalsIgnoreCase(const fs::path::string_type &a, std::string_view b)
{
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto c = static_cast<std::make_unsigned_t<fs::path::value_type>>(a[i]);
        // Non-ASCII characters never match the ASCII extensions.
        if (c > 0x7f || asciiLower(static_cast<char>(c)) != b[i])
            return false;
    }
    return true;
}

class Walker
{
public:
    Walker(ScanResult &result, fs::path outputCanonical, std::stop_token stop)
        : result_(result)
        , outputCanonical_(std::move(outputCanonical))
        , stop_(std::move(stop))
    {}

    // A stop was requested; the walk then ends without visiting anything else.
    bool stopped() const { return stop_.stop_requested(); }

    // `dir` is visited once by its canonical path; its JPEG files map to
    // `outDir`. Real subdirectories are walked at once, symlinked ones are
    // left to walkAll().
    void walk(const fs::path &dir, const fs::path &outDir, bool isRoot)
    {
        if (stopped())
            return;
        std::error_code ec;
        const fs::path canonical = fs::canonical(dir, ec);
        if (stopped())
            return; // do not start another call that may block
        if (ec) {
            addError(dir, ec);
            return;
        }
        if (!visited_.insert(canonical).second)
            return; // already walked: a symlink loop or a second link to it
        if (!isRoot && canonical == outputCanonical_)
            return; // the output directory inside the input

        fs::directory_iterator it(dir, ec);
        if (ec) {
            addError(dir, ec);
            return;
        }
        std::vector<fs::path> subdirs;
        for (const fs::directory_iterator end; it != end; it.increment(ec)) {
            if (stopped())
                return;
            const fs::directory_entry &entry = *it;
            // status() follows symlinks. A failed lookup is reported, so that
            // no JPEG is skipped silently; only a broken link that does not
            // look like a JPEG is ignored.
            std::error_code statusEc;
            const fs::file_status status = entry.status(statusEc);
            if (statusEc) {
                if (statusEc != std::errc::no_such_file_or_directory
                    || hasJpegExtension(entry.path()))
                    addError(entry.path(), statusEc);
                continue;
            }
            if (fs::is_directory(status)) {
                std::error_code linkEc;
                if (entry.is_symlink(linkEc))
                    deferred_.emplace_back(entry.path(), outDir / entry.path().filename());
                else
                    subdirs.push_back(entry.path());
            } else if (fs::is_regular_file(status) && hasJpegExtension(entry.path()))
                result_.jobs.push_back({entry.path(), outDir / entry.path().filename()});
        }
        if (ec)
            addError(dir, ec);
        std::ranges::sort(subdirs);
        for (const fs::path &subdir : subdirs)
            walk(subdir, outDir / subdir.filename(), false);
    }

    // Walks the whole real tree first and the directories behind symlinks
    // afterwards (in sorted order, level by level): when two names lead to
    // one directory, the real one wins, whatever order the file system
    // lists them in.
    void walkAll(const fs::path &root, const fs::path &outRoot)
    {
        walk(root, outRoot, true);
        while (!deferred_.empty() && !stopped()) {
            std::vector<std::pair<fs::path, fs::path>> links;
            links.swap(deferred_);
            std::ranges::sort(links);
            for (const auto &[dir, outDir] : links)
                walk(dir, outDir, false);
        }
    }

private:
    void addError(const fs::path &path, const std::error_code &ec)
    {
        result_.errors.push_back({path, ec.message()});
    }

    ScanResult &result_;
    fs::path outputCanonical_;
    std::stop_token stop_;
    std::set<fs::path> visited_;
    std::vector<std::pair<fs::path, fs::path>> deferred_; // symlinked directories: (path, output)
};

} // namespace

bool hasJpegExtension(const fs::path &path)
{
    const fs::path::string_type ext = path.extension().native();
    return equalsIgnoreCase(ext, ".jpg") || equalsIgnoreCase(ext, ".jpeg");
}

ScanResult scan(const fs::path &input, const fs::path &output, const std::stop_token &stop) noexcept
{
    // A stopped scan hands back nothing: a partial job list could be taken
    // for the whole tree.
    const auto stoppedResult = [] {
        ScanResult r;
        r.stopped = true;
        return r;
    };
    if (stop.stop_requested())
        return stoppedResult();
    ScanResult result;
    try {
        std::error_code ec;
        const fs::file_status inputStatus = fs::status(input, ec);
        if (ec || !fs::exists(inputStatus)) {
            result.errors.push_back(
                {input,
                 (ec ? ec : std::make_error_code(std::errc::no_such_file_or_directory)).message()});
            return result;
        }

        if (!fs::is_directory(inputStatus) && !fs::is_regular_file(inputStatus)) {
            // A FIFO or a device could block the read or never end.
            result.errors.push_back({input, "not a regular file"});
            return result;
        }
        if (fs::is_regular_file(inputStatus)) {
            // "out/" names a directory even before it exists.
            const bool toDirectory = !output.has_filename() || fs::is_directory(output, ec);
            result.jobs.push_back({input, toDirectory ? output / input.filename() : output});
            return result;
        }

        const fs::file_status outputStatus = fs::status(output, ec);
        if (fs::exists(outputStatus) && !fs::is_directory(outputStatus)) {
            result.errors.push_back(
                {output, std::make_error_code(std::errc::not_a_directory).message()});
            return result;
        }
        // The output may not exist yet; then nothing inside the input can be it.
        const fs::path outputCanonical = fs::weakly_canonical(output, ec);
        Walker walker(result, ec ? fs::path() : outputCanonical, stop);
        walker.walkAll(input, output);
        if (walker.stopped())
            return stoppedResult();
        std::ranges::sort(result.jobs, {}, &Job::input);
    } catch (const std::exception &e) { // std::bad_alloc, or a path conversion
        result.jobs.clear();
        result.errors.push_back({{}, e.what()});
    }
    return result;
}

} // namespace jpeg_archiver::batch
