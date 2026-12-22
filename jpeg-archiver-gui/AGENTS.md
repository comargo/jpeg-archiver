# jpeg-archiver-gui

A Qt 6 / C++23 dialog built with AUTOMOC, AUTOUIC and AUTORCC. The executable target is `jpeg-archiver`.

- `Config` holds `core::Options` (returned by `options()`) together with GUI-only settings: overwrite and copy. Changing the quality level or the method recomputes `Options::target` from `core::defaultTarget()`.
- `MainDialog::scanDirs` walks the input directory recursively for `*.jpg`, `*.jpeg` and `*.JPG`, and maps each file to the same relative path under the output directory.
- `MainDialog::processFiles` runs `processFile` over the file list with `QtConcurrent::map` and calls `processEvents()` in a loop until it finishes. `processFile` runs on worker threads. Keep it free of UI access. It calls `core::recompress()`, turns `core::Error` into the error string, and for any outcome other than `Recompressed` writes the input unchanged with quality 0 when `Config::copy()` is set (the default), otherwise reports the outcome as an error. Its `try`/`catch` stays for exceptions from Qt and allocation.
- Results go to `ProcessLogModel`, a pimpl `QAbstractTableModel`, which is called from the worker threads.
- The dialog's settings persist through `QSettings`. Icons are listed in `jpeg-archiver.qrc`.
