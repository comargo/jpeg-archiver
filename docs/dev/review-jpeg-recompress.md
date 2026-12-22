# Review checklist: the core library and its callers

You review changes to the JPEG recompression library in `core/` and the code that calls it in `jpeg-archiver-cli/` and `jpeg-archiver-gui/`. Start from `git diff` (or the diff against the branch's base). Read `core/AGENTS.md` for the algorithm and the contract.

Check for:

1. **Return contract**: `recompress()` is `noexcept` and returns `std::expected<Result, Error>`. `quality` and `data` are set only for `Outcome::Recompressed`, and then the data is smaller than the input. Callers must handle every `Outcome` and the `Error` case; for the other outcomes they copy the input themselves.
2. **Exceptions**: libjpeg errors and the warnings that are not harmless throw `JpegException` from the callbacks in `codec.cpp`. Every such exception, and `std::bad_alloc`, must be caught inside `recompress()`; nothing may escape the `noexcept` function. A new libjpeg call must run under the throwing error manager.
3. **libjpeg state and memory**: every `jpeg_decompress_struct` / `jpeg_compress_struct` is a `DecompressStruct` / `CompressStruct` (RAII, destroyed once), not reused across images, and the source's `SourceInfo` is never overwritten by a trial decode. Output goes to a `std::vector`, not `malloc`. Buffers passed to libjpeg must outlive the struct that uses them.
4. **Unchanged behaviour**: the order of qualities the search visits, `defaultTarget()`, the defaults in `Options` and the text of `kProcessedComment` must not change; the golden qualities in `tests/cli_test.cpp` must still pass unchanged.
5. **Metadata**: no out-of-bounds reads when parsing markers or EXIF (check every length before reading); JFIF and Adobe markers are never copied from the source; with `strip` only ICC, density and orientation survive.
6. **Threading**: the core keeps no shared mutable state; `MainDialog::processFile` runs on `QtConcurrent` worker threads.

Report only real problems. For each, give the file:line, the inputs or state that trigger it, and what goes wrong. Do not edit files.
