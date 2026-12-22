---
paths:
  - "jpeg-recompress/**"
---

# jpeg-recompress library

The public API is C (`jpeg-recompress.h` and `image_compare.h`, wrapped in `extern "C"`), and both front ends depend on it. Keep the headers valid C.

## Algorithm

`jpeg_recompress()`:

1. Decodes the input once to RGB and once to grayscale.
2. Over `config->attempts` iterations, binary-searches the quality between `quality_min` and `quality_max`. Each attempt re-encodes the image, decodes the result to grayscale and scores it against the original with `image_compare()`.
3. Only the final attempt writes progressive scans, density and Adobe info, the saved APPn markers, and a `COM` marker `"Compressed by jpeg-recompress"`.

The default target for each metric and quality level is in the table in `jr_get_default_target()`. With MPE a lower score is better, so the binary search runs the other way.

## Return contract

Both front ends rely on this:

- The return value is the chosen quality.
- If the input already carries the `COM` marker, the function returns `0`. When `config->copy` is set, it also returns a copy of the input; otherwise `*out_jpeg_size == 0`, which callers treat as "already processed" and skip.
- If the recompressed file would be no smaller than the original, the function copies the input when `copy` is set and otherwise returns size 0.
- The caller frees `*out_jpeg` with `free()`, so allocate the output with `malloc` (libjpeg's `jpeg_mem_dest` does).

## Errors

libjpeg's `error_exit` is replaced so that it does `throw std::runtime_error`, which means errors leave through the C API as C++ exceptions. The GUI catches them in `MainDialog::processFile`. The C CLI cannot catch them, so a corrupt input terminates it.

The marker lists are copied with `malloc` and freed with `destroy_marker_list`. Check that every exit path frees them, including the paths taken when an exception is thrown. Memory leaks and crashes have been fixed here before.

`jpeglib_cpp.h` provides RAII wrappers for the libjpeg compress and decompress structs.

## Metrics

In `image_compare.cpp`, only SSIM and MS-SSIM are implemented, through the vendored `iqa/` library. `SMALLFRY` and `MPE` are stubs that return 0.

`iqa/` is a vendored third-party library. Leave it unchanged unless a change there is needed.
