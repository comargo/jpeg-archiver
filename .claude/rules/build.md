# Build and verification

CMake, out-of-source (`.gitignore` ignores any `*build*/` directory). Always configure from the top-level directory:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build
# binaries: build/jpeg-archiver-gui/jpeg-archiver, build/jpeg-archiver-cli/jpeg-archiver-cli
```

`jpeg-recompress/CMakeLists.txt` declares `LANGUAGES C` but contains `.cpp` files. It builds only because the top-level project enables C++, so do not configure that subdirectory on its own.

## Dependencies

- **Qt 6** (Widgets, Concurrent) for the GUI.
- **libjpeg / libjpeg-turbo**: found with `find_package(JPEG)` everywhere except Windows. On Windows, `jpeg-recompress/FindJpegTurbo.cmake` uses `ExternalProject` to download libjpeg-turbo 3.0.2 and build it statically, so the build needs network access. The result is aliased to `JPEG::JPEG`.
- On Windows the CLI also links the bundled `jpeg-archiver-cli/getopt` shim.

## Checking a change

There are no automated tests, lint configuration or CI. To check a change by hand, run the CLI on one file:

```sh
build/jpeg-archiver-cli/jpeg-archiver-cli <in.jpg> <out.jpg> [attempts]
```

Running it again on its own output must report `COPY` or `SKIP`, because the file already carries the "processed" marker.
