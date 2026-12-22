# core

The recompression library, CMake target `jpeg-archiver-core` (static, C++23, namespace `jpeg_archiver::core`). It works on bytes in memory: no file access and no Qt. It depends only on libjpeg (`JPEG::JPEG`) and the vendored `third_party/iqa`.

## Modules

- `options.h`, `recompressor.h`: the public API. Front ends include only these two.
- `codec`: RAII wrappers for the libjpeg structs (`DecompressStruct`, `CompressStruct`), the error manager, `readHeader`, `decode` and `encode`. The encoder writes into a `std::vector` through its own destination manager.
- `metadata`: marker rules (processed comment, JFIF, Adobe, ICC), the EXIF orientation reader and writer, and `markersToCopy`.
- `metric`: SSIM and MS-SSIM through iqa, returning `std::optional<double>`.

The internal headers sit next to the sources and are reachable for `tests/core_test.cpp`, but front ends must not use them.

## Algorithm

`recompress(jpeg, options)`:

1. Reads the header once into `SourceInfo`: size, colour space, precision, JFIF density, Adobe flag and every APPn/COM marker. Trial encodes are decoded with their own objects and never touch it.
2. A `COM` marker starting with `kProcessedComment` gives `AlreadyProcessed`. CMYK, YCCK, unknown colour spaces and precision other than 8 bits give `Unsupported`.
3. Decodes the source: a grayscale source once to gray (it is both the pixels and the reference), a colour source to RGB for the encoder and once more to gray for the reference.
4. Binary search over `options.attempts`, between `qualityMin` and `qualityMax`: `q = (min + max) / 2`. Every attempt except the last is a trial: baseline, no metadata, decoded to gray and scored against the reference. Above or at the target sets `max = max(q - 1, min)`, below it sets `min = min(q + 1, max)`. A trial that misses the target and is already no smaller than the input ends the search with `NoGain`. An empty metric (the image is too small for the metric's window) gives `Unsupported`.
5. The last attempt (or the one where `min == max`) is the final encode at its `q`: progressive unless disabled, the source density and Adobe flag, the markers from `markersToCopy`, then the `COM` marker `kProcessedComment`. If it is no smaller than the input the outcome is `NoGain`.

Do not change the order of qualities this search visits, the default targets in `defaultTarget()`, the defaults in `Options` (40–95, 6 attempts, SSIM, Medium) or the text of `kProcessedComment`: files already processed are recognised by it. `tests/cli_test.cpp` pins the chosen quality for a set of images.

## Return contract

- `std::expected<Result, Error>`; `recompress` is `noexcept`.
- `Error`: `InvalidOptions` (quality range outside 1–100 or reversed, `attempts < 1`, a `target` that is not finite or above 1, an unknown method; `defaultTarget()` returns NaN for an invalid enum, so it ends up here), `JpegError` (not a JPEG, corrupt or truncated data), `OutOfMemory`.
- `Result::quality` and `Result::data` are set only for `Outcome::Recompressed`, and then `data.size()` is smaller than the input. For `AlreadyProcessed`, `NoGain` and `Unsupported` they are `0` and empty: the core never returns a copy of the input, the caller copies it if it wants to.

## Errors

The libjpeg `error_exit` throws `JpegException`. So does `emit_message` for warnings (corrupt data, premature end of file), except the harmless ones listed in `isHarmlessWarning()` in `codec.cpp` (`JWRN_EXTRANEOUS_DATA`, `JWRN_JFIF_MAJOR`, `JWRN_ADOBE_XFORM`). The exception unwinds through libjpeg's C frames to `recompress()`, which turns it into `Error` (also for `std::bad_alloc`; even building the `Error` cannot throw). On MSVC the core is compiled with `/EHc-` so that calls into libjpeg are not assumed to be `nothrow`; keep it. Everything libjpeg allocates belongs to the RAII wrappers, and the encoder's output is a `std::vector`, so every path frees it. Keep all libjpeg objects owned by these wrappers.

## Metadata

`markersToCopy` always drops `COM`, `APP0 "JFIF"` and `APP14 "Adobe"`: libjpeg writes its own JFIF and Adobe markers, and copying the source's would duplicate them. With `strip`, only `APP2 "ICC_PROFILE"` chunks and a minimal EXIF with the source orientation (built by `makeOrientationExif`) remain; the JFIF density is always kept by the encoder.

## Metrics

Only SSIM and MS-SSIM. iqa's SSIM returns 0, not an error, for an image smaller than its 8×8 window, so `metric.cpp` checks the size itself; MS-SSIM checks its own and returns `INFINITY`, which becomes an empty result.

`third_party/iqa/` is vendored. Leave its code unchanged.
