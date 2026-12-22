// Settings of a batch run. Public part of the batch API.
#pragma once

#include <options.h>

namespace jpeg_archiver::batch {

struct BatchOptions {
    core::Options recompress;  // passed to core::recompress() unchanged
    bool overwrite = false;    // replace an existing output file; otherwise it is an error
};

}  // namespace jpeg_archiver::batch
