# batch

The file layer, CMake target `jpeg-archiver-batch` (static, C++23, namespace `jpeg_archiver::batch`). It uses `std::filesystem` and the core API (`recompressor.h`), no Qt. Front ends (CLI and GUI) call only this layer, not `core::recompress()` directly.

## Modules

- `batch_options.h`: `BatchOptions`: `core::Options recompress` and `overwrite` (default `false`; the CLI sets it).
- `scanner`: `scan(input, output, stop = {}) noexcept → ScanResult` (`jobs`: input → output pairs sorted by input; `errors`: path and message; `stopped`).
  - Only regular files are inputs: a FIFO or a device (as the input, or in a directory) is an error or skipped, since reading it could block or never end.
  - A file input gives one job, to `output`, or to `output / filename` if `output` is an existing directory or ends with a separator. Its extension is not checked.
  - A directory input is walked recursively for `.jpg`/`.jpeg` in any letter case (`hasJpegExtension`), each file mapped to the same relative path under `output`. Directory symlinks are followed, but every directory is walked once by its canonical path, so a link loop ends. The real tree is walked first and symlinked directories afterwards, in sorted order, so when two names lead to one directory the real name wins regardless of the file system's listing order. The output directory is not walked when it lies inside the input; `output == input` (in place) walks everything.
  - `stop` (a `std::stop_token`, never stopped by default) is checked before the scan, before each directory and between directory entries. Once it is requested the scan returns with `stopped` set, no jobs and no errors, never a partial list (a caller could take it for the whole tree); a stop that comes before the walk starts (or for a file input) or after it ends may be ignored, giving the normal result. The GUI requests it when a scan is abandoned.
  - A missing input, or a directory input with an output that is an existing non-directory, gives only an error. An unreadable subdirectory, or an entry whose status cannot be read (including a broken symlink named like a JPEG), is an error and the walk goes on; no JPEG is skipped silently. A broken link with another name is ignored.
- `file_processor`: `processFile(job, options) noexcept → FileReport` (`Status`: `Recompressed`, `Copied`, `Failed`).
  - Checks that the input is a regular file, reads it, calls `core::recompress()`. `Recompressed` writes the new data; `AlreadyProcessed`, `NoGain`, `Unsupported` write a byte-identical copy (`Copied`, the reason in `message`); a `core::Error` (not a JPEG, corrupt, truncated) is `Failed` and writes nothing.
  - Missing parent directories are created.
  - Without `overwrite`: an existing output (even a broken symlink) is `Failed` before the input is read, and the output is then created exclusively (`"wbx"`), so a file that appears meanwhile is not replaced either; on a write failure only this new file is removed.
  - With `overwrite`: the data goes to a new temporary file next to the output (`.jpa-<random>.tmp`, short so that long names still fit, opened with `"wbx"`), is flushed to disk (`fsync` / `_commit`) and renamed over the output. The old file's permissions are copied to it; its owner is not kept, and a symlink or hard link at the output becomes a regular file. On any failure the temporary is removed and the existing output is left as it was.
  - Processing in place (input == output) needs `overwrite`.
  - `quality` is set only for `Recompressed`, `outSize` only for `Recompressed` and `Copied`.

## Rules

- Both entry points are `noexcept`: they catch `std::exception` (allocation, `std::random_device`, path conversion) and report it. Keep new code inside their `try`.
- A file this call creates (the exclusive output or the temporary) is owned by `RemoveOnExit` until it is published, so an exception cannot leave it behind. Whatever can throw after a successful write (the report's message) is prepared before it, so a written file is never reported as `Failed`.
- Files are opened with `_wfopen_s` on Windows and `fopen` elsewhere (`openFile` in `file_processor.cpp`) so that non-ASCII names work; do not use narrow `path::string()` for file access.
- No shared mutable state: `processFile` runs on several threads at once in the GUI.
- `tests/batch_test.cpp` covers this layer; tests that need read-only directories or symlinks skip themselves where the platform does not allow them (root, Windows without the symlink privilege).
