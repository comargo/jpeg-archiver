// Builds the list of files to process: input -> output pairs.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace jpeg_archiver::batch {

struct Job {
    std::filesystem::path input;
    std::filesystem::path output;
};

struct ScanError {
    std::filesystem::path path;
    std::string message;
};

struct ScanResult {
    std::vector<Job> jobs;  // sorted by input path
    std::vector<ScanError> errors;
};

// True for ".jpg" and ".jpeg" in any letter case.
bool hasJpegExtension(const std::filesystem::path& path);

// A file input gives one job: to `output`, or to `output / filename` when
// `output` is an existing directory or ends in a path separator ("out/" names
// a directory even before it exists). The file's extension is not checked. A
// non-regular input (FIFO, device) gives the ScanError "not a regular file"
// and no jobs.
//
// A directory input is walked recursively for JPEG files (hasJpegExtension);
// each maps to the same relative path under `output`. Directory symlinks are
// followed, but every directory is visited once (by canonical path), so links
// cannot loop. The output directory is not walked when it lies inside the
// input; `output == input` (in place) is allowed. A directory that cannot be
// read becomes a ScanError and the walk goes on.
//
// A missing input, or an output that exists and is not a directory for a
// directory input, gives a ScanError and no jobs.
ScanResult scan(const std::filesystem::path& input, const std::filesystem::path& output) noexcept;

}  // namespace jpeg_archiver::batch
