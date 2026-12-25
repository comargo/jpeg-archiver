# Review checklist: the core library and its callers

You review changes to the JPEG recompression library in `core/`, the file layer in `batch/` that calls it, and the front ends in `cli/` and `gui/`. Start from `git diff` (or the diff against the branch's base). Read `core/AGENTS.md` for the algorithm and the contract, and `batch/AGENTS.md` for the file layer.

Check for:

1. **Return contract**: `recompress()` is `noexcept` and returns `std::expected<Result, Error>`. `quality` and `data` are set only for `Outcome::Recompressed`, and then the data is smaller than the input. Callers must handle every `Outcome` and the `Error` case; for the other outcomes they copy the input themselves.
2. **Exceptions**: libjpeg errors and the warnings that are not harmless throw `JpegException` from the callbacks in `codec.cpp`. Every such exception, and `std::bad_alloc`, must be caught inside `recompress()`; nothing may escape the `noexcept` function. A new libjpeg call must run under the throwing error manager.
3. **libjpeg state and memory**: every `jpeg_decompress_struct` / `jpeg_compress_struct` is a `DecompressStruct` / `CompressStruct` (RAII, destroyed once), not reused across images, and the source's `SourceInfo` is never overwritten by a trial decode. Output goes to a `std::vector`, not `malloc`. Buffers passed to libjpeg must outlive the struct that uses them.
4. **Unchanged behaviour**: the order of qualities the search visits, `defaultTarget()`, the defaults in `Options` and the text of `kProcessedComment` must not change; the golden qualities in `tests/cli_test.cpp` must still pass unchanged.
5. **Metadata**: no out-of-bounds reads when parsing markers or EXIF (check every length before reading); JFIF and Adobe markers are never copied from the source; with `strip` only ICC, density and orientation survive.
6. **Files** (`batch/`): `scan()` and `processFile()` are `noexcept` and catch everything inside; a `core::Error` writes no output; with `overwrite` the write goes through a temporary file and `rename`, and a failure removes the temporary and leaves an existing output untouched; without `overwrite` the output is created exclusively and removed on failure, and an existing output is never replaced; file access uses wide paths on Windows. The scanner must not loop on directory symlinks or walk the output directory inside the input.
7. **Threading**: the core and `batch/` keep no shared mutable state; `batch::scan` (in `MainDialog::scanInput`) and `batch::processFile` run on `QtConcurrent` worker threads of `MainDialog::workerPool()` (never Qt's global pool, which Qt 6.4 uses for painting) and touch neither the UI nor the model; the GUI model is changed only in the main thread (`onScanFinished`, `resultReadyAt`); an abandoned scan's result must not reach the dialog.

Report only real problems. For each, give the file:line, the inputs or state that trigger it, and what goes wrong. Do not edit files.
