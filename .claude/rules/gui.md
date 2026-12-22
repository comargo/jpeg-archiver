---
paths:
  - "jpeg-archiver-gui/**"
---

# jpeg-archiver-gui

A Qt 6 / C++17 dialog built with AUTOMOC, AUTOUIC and AUTORCC. The executable target is `jpeg-archiver`.

- `Config` wraps `jpeg_recompress_config_t` together with GUI-only settings such as overwrite, and converts implicitly to the C struct. Changing the quality or the method recomputes `target` from `jr_get_default_target()`.
- `MainDialog::scanDirs` walks the input directory recursively for `*.jpg`, `*.jpeg` and `*.JPG`, and maps each file to the same relative path under the output directory.
- `MainDialog::processFiles` runs `processFile` over the file list with `QtConcurrent::map` and calls `processEvents()` in a loop until it finishes. `processFile` runs on worker threads. Keep it free of UI access, and keep the `try`/`catch` that turns library exceptions into an error string.
- Results go to `ProcessLogModel`, a pimpl `QAbstractTableModel`, which is called from the worker threads.
- The dialog's settings persist through `QSettings`. Icons are listed in `jpeg-archiver.qrc`.
