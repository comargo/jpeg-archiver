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

Run `scripts/check.sh` (from any directory; Linux and macOS only, it expects GCC or Clang). It prints one line per stage (`PASS`, `FAIL` or `SKIP`), the failing lines of a failed stage, the compiler warnings and a final `RESULT` line, and exits non-zero if any stage failed. Full logs go to `build-check/<stage>.log`. The stages:

- with a `conanfile.py`: `conan install . --build=missing -s build_type=Debug`, and the next builds use its toolchain;
- `build-asan/`: a Debug build with `-Wall -Wextra -fsanitize=address,undefined`, rebuilt from clean so the warning list is complete, then `ctest` (UBSan stops at the first error; a build without registered tests reports the test stage as `SKIP`, not `PASS`);
- `build-nogui/`: a Debug build with `-DBUILD_GUI=OFF` and its `ctest`, if the top-level `CMakeLists.txt` has that option.

The script prints the warnings with their count but does not judge them: a change must not add warnings, so compare with the base branch.

There are no automated tests or CI yet, so also check a change by hand: run the CLI on one file:

```sh
build/jpeg-archiver-cli/jpeg-archiver-cli <in.jpg> <out.jpg> [attempts]
```

Running it again on its own output must report `COPY` or `SKIP`, because the file already carries the "processed" marker.
