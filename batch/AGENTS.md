# batch

The file layer, CMake target `jpeg-archiver-batch` (static, C++23, namespace `jpeg_archiver::batch`). It uses `std::filesystem` and the core API (`recompressor.h`), no Qt. Front ends (CLI, later the GUI) call only this layer, not `core::recompress()` directly.

## Modules

- `batch_options.h`: `BatchOptions`: `core::Options recompress` and `overwrite` (default `false`; the CLI sets it).
- `scanner`: `scan(input, output) noexcept → ScanResult` (`jobs`: input → output pairs sorted by input; `errors`: path and message).
  - A file input gives one job, to `output`, or to `output / filename` if `output` is an existing directory or ends with a separator. Its extension is not checked.
  - A directory input is walked recursively for `.jpg`/`.jpeg` in any letter case (`hasJpegExtension`), each file mapped to the same relative path under `output`. Directory symlinks are followed, but every directory is walked once by its canonical path, so a link loop ends. The real tree is walked first and symlinked directories afterwards, in sorted order, so when two names lead to one directory the real name wins regardless of the file system's listing order. The output directory is not walked when it lies inside the input; `output == input` (in place) walks everything.
  - A missing input, or a directory input with an output that is an existing non-directory, gives only an error. An unreadable subdirectory is an error and the walk goes on.
- `file_processor`: `processFile(job, options) noexcept → FileReport` (`Status`: `Recompressed`, `Copied`, `Failed`).
  - Reads the input, calls `core::recompress()`. `Recompressed` writes the new data; `AlreadyProcessed`, `NoGain`, `Unsupported` write a byte-identical copy (`Copied`, the reason in `message`); a `core::Error` (not a JPEG, corrupt, truncated) is `Failed` and writes nothing.
  - Missing parent directories are created.
  - Without `overwrite`: an existing output (even a broken symlink) is `Failed` before the input is read, and the output is then created exclusively (`"wbx"`), so a file that appears meanwhile is not replaced either; on a write failure only this new file is removed.
  - With `overwrite`: the data goes to a new temporary file next to the output (`.jpa-<random>.tmp`, short so that long names still fit, opened with `"wbx"`), is flushed to disk (`fsync` / `_commit`) and renamed over the output. The old file's permissions are copied to it; its owner is not kept, and a symlink or hard link at the output becomes a regular file. On any failure the temporary is removed and the existing output is left as it was.
  - Processing in place (input == output) needs `overwrite`.
  - `quality` is set only for `Recompressed`, `outSize` only for `Recompressed` and `Copied`.

## Rules

- Both entry points are `noexcept`: they catch `std::exception` (allocation, `std::random_device`, path conversion) and report it. Keep new code inside their `try`.
- Files are opened with `_wfopen_s` on Windows and `fopen` elsewhere (`openFile` in `file_processor.cpp`) so that non-ASCII names work; do not use narrow `path::string()` for file access.
- No shared mutable state: `processFile` will run on several threads at once in the GUI.
- `tests/batch_test.cpp` covers this layer; tests that need read-only directories or symlinks skip themselves where the platform does not allow them (root, Windows without the symlink privilege).
