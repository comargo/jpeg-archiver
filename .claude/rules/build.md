# Build and verification

CMake, out-of-source (`.gitignore` ignores any `*build*/` directory). Always configure from the top-level directory:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
# binaries: build/jpeg-archiver-gui/jpeg-archiver, build/jpeg-archiver-cli/jpeg-archiver-cli
```

Options (both `ON` by default):

- `BUILD_GUI`: build the Qt GUI. With `-DBUILD_GUI=OFF` Qt is not looked up at all.
- `BUILD_TESTS`: build the GoogleTest suite in `tests/` and enable `ctest`.

libjpeg is looked up once, in the top-level `CMakeLists.txt`, so the library and the tests share one `JPEG::JPEG` target. Do not configure a subdirectory on its own: it would have no `JPEG::JPEG`.

## Dependencies

- **Qt 6** (Widgets, Concurrent) for the GUI, only with `BUILD_GUI`.
- **libjpeg / libjpeg-turbo**: found with `find_package(JPEG)` everywhere except Windows. On Windows, `jpeg-recompress/FindJpegTurbo.cmake` uses `ExternalProject` to download libjpeg-turbo 3.0.2 and build it statically, so the build needs network access. The result is aliased to `JPEG::JPEG`.
- **GoogleTest**: found with `find_package(GTest)`, only with `BUILD_TESTS` (Debian/Ubuntu: `libgtest-dev`).
- On Windows the CLI also links the bundled `jpeg-archiver-cli/getopt` shim.

## Tests

`tests/` runs `jpeg-archiver-cli` as a separate process (black box) and uses libjpeg only to generate input images and inspect the output; no binary images are committed. The tests cover recompression of an ordinary RGB image, a byte-identical copy on the second pass (the "processed" marker), EXIF preservation and the quality chosen for a fixed set of images.

## Checking a change

Build with warnings and sanitizers, then run the tests; also check a build without the GUI:

```sh
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_FLAGS="-Wall -Wextra -fsanitize=address,undefined" \
  -DCMAKE_CXX_FLAGS="-Wall -Wextra -fsanitize=address,undefined"
cmake --build build-asan && ctest --test-dir build-asan --output-on-failure

cmake -S . -B build-nogui -DBUILD_GUI=OFF
cmake --build build-nogui && ctest --test-dir build-nogui --output-on-failure
```

## CI

`.github/workflows/build.yml` runs on push and pull requests to `main` and `dev`. Actions are pinned to commit SHAs; keep them pinned when updating.

- Linux (ubuntu-24.04, GCC): installs dependencies with apt, builds with tests and runs `ctest`.
- Windows (MSVC, Qt 6.8 from install-qt-action): builds with `-DBUILD_TESTS=OFF`, because GoogleTest is not available there yet. Windows cannot be checked locally.
