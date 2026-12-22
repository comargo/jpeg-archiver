// Processes one file: read, recompress, write.
#pragma once

#include "batch_options.h"
#include "scanner.h"

#include <cstdint>
#include <filesystem>
#include <string>

namespace jpeg_archiver::batch {

enum class Status {
    Recompressed,  // the output holds the recompressed image
    Copied,        // the output holds an unchanged copy of the input
    Failed,        // the output was not written; an existing one is untouched
};

struct FileReport {
    std::filesystem::path input;
    std::filesystem::path output;
    Status status = Status::Failed;
    int quality = 0;              // only for Recompressed
    std::uintmax_t inSize = 0;    // set once the input is read
    std::uintmax_t outSize = 0;   // only for Recompressed and Copied
    std::string message;          // Copied: why it was not recompressed; Failed: the error
};

// Reads job.input and recompresses it. Recompressed writes the new image,
// AlreadyProcessed / NoGain / Unsupported write a copy of the input, and a
// core::Error (not a JPEG, corrupt data) writes nothing. Missing parent
// directories are created.
//
// Without options.overwrite an existing output is an error, and the output is
// created exclusively, so a file that appears meanwhile is not replaced
// either. With it, the data goes to a temporary file next to the output that
// is renamed over it, keeping the old file's permissions (not its owner; a
// symlink or hard link is replaced by a regular file). Either way a failure
// leaves an existing output as it was. Processing in place (input == output)
// needs overwrite.
FileReport processFile(const Job& job, const BatchOptions& options) noexcept;

}  // namespace jpeg_archiver::batch
