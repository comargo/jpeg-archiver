# Build and verification

CMake ≥ 3.23, out-of-source (`.gitignore` ignores any `*build*/` directory and the `CMakeUserPresets.json` that Conan writes). C++23 is required for every C++ target (`CMAKE_CXX_STANDARD 23`, no extensions); the vendored `third_party/iqa/` stays C. Dependencies come from Conan 2 (`conanfile.py`, generators `CMakeDeps` and `CMakeToolchain`); CMake finds them with plain `find_package`. Always configure from the top-level directory:

```sh
conan install . --build=missing -s build_type=Debug
cmake --preset conan-debug
cmake --build --preset conan-debug
ctest --preset conan-debug --output-on-failure
# binaries: build/Debug/gui/jpeg-archiver, build/Debug/cli/jpeg-archiver-cli
```

`cmake_layout` puts each build type in `build/<BuildType>/`, with the toolchain in `build/<BuildType>/generators/conan_toolchain.cmake`. `conan` may not be on `PATH`: check `conan --version` first, and if it is missing ask before installing it (a virtualenv in the scratchpad works; set `CONAN_HOME` there too to keep the user's `~/.conan2` untouched, and run `conan profile detect` before `conan install`, since a new `CONAN_HOME` has no default profile).

Options (CMake option / Conan option, both `ON` / `True` by default):

- `BUILD_GUI` / `build_gui`: build the Qt GUI. Off: Qt is not looked up at all.
- `BUILD_TESTS` / `build_tests`: build the GoogleTest suite in `tests/` and enable `ctest`. Off: Conan does not install GoogleTest.
- Conan option `with_qt` (default `False`): Qt 6 from Conan (`qt/6.8.5`, Widgets and Concurrent) instead of the system. ConanCenter has no prebuilt Qt for most compilers, so it is built from source and takes hours.

The Conan options reach CMake as cache variables in the preset. The toolchain does not set the C++ standard (`tc.blocks.remove("cppstd")`), so the profile's `compiler.cppstd` only affects how dependencies are built; GoogleTest needs at least 17 (MSVC's detected profile has 14: pass `-s compiler.cppstd=17`).

libjpeg is looked up once, in the top-level `CMakeLists.txt` (`find_package(JPEG)`, target `JPEG::JPEG`, which Conan's libjpeg-turbo package provides), so the core and the tests share one target. Do not configure a subdirectory on its own. Without Conan, the same `find_package` calls find system packages (`cmake -S . -B build`).

## Dependencies

- **libjpeg-turbo** (`libjpeg-turbo/3.2.2`, static): always. The quality reference values in the tests depend on the libjpeg encoder; when the version changes and a test's quality moves, find out why instead of updating the reference.
- **GoogleTest** (`gtest/1.18.0`): only with tests.
- **Qt 6** (Widgets, Concurrent): only with the GUI; from the system (Windows: the official installer or install-qt-action) unless `with_qt`.

## Tests

Four GoogleTest suites in `tests/`; all generate their input images with libjpeg (`jpeg_test_utils`), so no binary images are committed:

- `cli_tests` runs `jpeg-archiver-cli` as a separate process (black box): `--version` printing the project version (passed in by CMake) and failing with a non-zero exit code when stdout cannot be written (`/dev/full`, skipped where it does not exist), recompression of an ordinary RGB image, a byte-identical copy on the second pass (the "processed" marker), EXIF preservation, `ERR` and exit code 1 on corrupt or missing input and on a failed write, `COPY` for CMYK and for a file that would not shrink, missing output directories created, an existing output replaced, a file into an existing directory, directories processed recursively, Cyrillic and CJK file and directory names (input, output and the `ERR` line), an invalid `[attempts]` keeping the default, and the quality chosen for a fixed set of images.
- `batch_tests` calls the batch layer: the scanner (letter case, symlink loops, output inside the input, unreadable directories, a non-regular input, a stop requested before or during the walk) and `processFile()` (copies, corrupt or missing input, overwrite and permissions kept, in place, long output names, a failed rename or write keeps the existing output, an output parent that is a file). Tests that need symlinks or read-only directories skip themselves where the platform or root does not allow them.
- `gui_tests` (only with `BUILD_GUI`) runs the dialog and the log model on Qt's offscreen platform (`QT_QPA_PLATFORM=offscreen`, set by ctest and by its `main`), driving the dialog through its widgets: a single file, a directory, Cyrillic and non-UTF-8 file names, empty or missing paths, surrounding spaces trimmed, in place without overwrite, an existing output kept without overwrite, the overwrite choice persisted, a failed file logged while the others go on, rows in scan order, scan errors (an unreadable subdirectory) logged as `ERR` rows first while the jobs still run, a refused attempt clearing the log, the scan and the files run on the application's worker pool, not Qt's global one, the scan off the main thread (Start returns in the scanning state with the controls disabled, and the run then goes on), closing during the scan (closes at once without asking; the scan's result, files or refusal, is ignored, also by a later run; and when the dialog is destroyed; the scan is told to stop), closing during the processing (also declined, when the run finishes while the confirmation is open, and when the dialog is destroyed), Stop during the processing and during the scan (asks, the dialog stays open, the scan is told to stop, no new files start, the running ones finish with their rows, the controls come back, a new run works; also declined, when the run finishes while asking, while the close confirmation is open, and closing after Stop), the size units and message encoding of the log.
- `core_tests` calls the core API: the outcomes and errors of `recompress()`, grayscale, metadata (JFIF density, Adobe, ICC, strip) and the EXIF helpers.

Every fixed bug gets a test.

## Installing

`cmake --install build/Debug --prefix <dir>` installs with `GNUInstallDirs` (try it with a temporary prefix); with a multi-config generator (MSVC) pass the configuration: `cmake --install build --config Release --prefix <dir>`. The rules are in `cli/CMakeLists.txt`, `gui/CMakeLists.txt` and `cmake/InstallExtras.cmake`. The version comes from `project(jpeg-archiver VERSION ...)` in the top-level `CMakeLists.txt`, the only place it is written; `jpeg_archiver_version.h.in` turns it into the generated `<jpeg_archiver_version.h>` (`jpeg-archiver-version` target).

Linux and other non-Windows systems (`BUILD_GUI` on):

```
bin/jpeg-archiver, bin/jpeg-archiver-cli
share/applications/ru.pp.tower.jpeg-archiver.desktop      (desktop-file-validate must pass)
share/icons/hicolor/scalable/apps/jpeg-archiver.svg
share/icons/hicolor/{16,24,32,48,64,128,256}x*/apps/jpeg-archiver.png
share/licenses/jpeg-archiver/{LICENSE,iqa/LICENSE,libjpeg-turbo/*,fugue-icons/NOTICE.md}
```

Windows: the top-level `CMakeLists.txt` sets `CMAKE_INSTALL_BINDIR` to `.` (overriding any `-D` value), so `jpeg-archiver.exe`, `jpeg-archiver-cli.exe` and `licenses/` (the same subfolders) end up in the install root; no `.desktop` file and no icon files (the `.ico` is inside the exe). Without the GUI, the desktop file, the icons and the Fugue notice are not installed.

Licenses: our `LICENSE` (MIT); `third_party/iqa/LICENSE` (the BSD text of the IQA headers, verbatim); libjpeg-turbo's `licenses/` folder from the Conan package (found through `libjpeg-turbo_PACKAGE_FOLDER_<CONFIG>`, per configuration; skipped for a system libjpeg; with a Conan libjpeg but no license folder for the installed configuration, configure (single-config) or install prints a warning instead of skipping silently); the attribution of the toolbar icons of `gui/icons/` (Fugue Icons, CC BY 3.0), which the README links to.

`JPEG_ARCHIVER_DEPLOY_QT` (CMake option, default `OFF`; configuring with it `ON` fails unless the system is Windows (x64 only: the packages are named `-win64` and install under `$PROGRAMFILES64`) and `BUILD_GUI` is on) adds what a package without a Qt on the target system needs, so that a plain `cmake --install` stays as above. Rules in `cmake/DeployQt.cmake` (included from `gui/CMakeLists.txt`):

- the Qt libraries and plugins, from an `install(SCRIPT)` that runs `windeployqt` (`qt_generate_deploy_app_script`, without translations, which the application does not load, without the compiler runtime and without `opengl32sw.dll`): the DLLs next to the executables, the plugins in `plugins/`, and a `qt.conf` that points there;
- the MSVC runtime (`InstallRequiredSystemLibraries`) next to the executables;
- `licenses/qt/`: `LGPL-3.0.txt` (the SPDX text, which includes the GPLv3, copied verbatim from `packaging/licenses/qt/`), a `THIRD-PARTY.md` (the notices and full license texts of the third-party components of Qt: PCRE2, zlib, libpng, FreeType, HarfBuzz and others; generated from the `qt_attribution.json` files of the qtbase source, over-inclusive, for every platform) and a `NOTICE.md` (generated from `NOTICE.md.in` with the Qt version): the bundled Qt is used under the LGPLv3, linked dynamically and replaceable, with the link to its source. The Qt version is pinned in the `windows` job of `package.yml` (`version: '6.8.3'`, not `6.8.*`: Qt's open-source online repository, which install-qt-action uses, has no 6.8 binaries after 6.8.3) and `THIRD-PARTY.md` is generated from that version's source: move them together (the `.run` of a later step uses the same version). Regenerate `THIRD-PARTY.md` whenever the pinned version changes: download `qtbase-everywhere-src-<version>.tar.xz` (newer patch releases are named `qtbase-everywhere-opensource-src-<version>.tar.xz`) from `https://download.qt.io/archive/qt/<major.minor>/<version>/submodules/`, check its published sha256, extract it and run `python3 -I packaging/licenses/qt/generate-third-party.py <extracted dir> packaging/licenses/qt/THIRD-PARTY.md`; commit the result.

The application icon is `packaging/icons/jpeg-archiver.svg` (our own, MIT). The PNGs (`packaging/icons/<N>x<N>/jpeg-archiver.png`, N = 16, 24, 32, 48, 64, 128, 256) and `jpeg-archiver.ico` are generated from it and committed, so the build needs no SVG tool. After changing the SVG run `packaging/icons/generate.sh` (needs `rsvg-convert` and ImageMagick `magick`) and commit the result.

## Packages

The Windows ZIP and installer (NSIS) are built on Windows only, and the CI job is the only check of them. Both come from the install tree with `JPEG_ARCHIVER_DEPLOY_QT=ON` ("Installing"): the executables, the Qt and MSVC runtime and `licenses/` in one root. File names: `jpeg-archiver-<version>-win64.zip` (one top-level folder `jpeg-archiver-<version>-win64/`, portable) and `jpeg-archiver-<version>-win64.exe`. The installer puts the files into `C:\Program Files\jpeg-archiver` (`/D=<dir>` changes it, `/S` installs silently), adds a Start menu shortcut for the GUI and an uninstaller (`Uninstall.exe`; an older version is uninstalled first), and offers an optional PATH entry for `jpeg-archiver-cli`, off by default (and off with `/S`). The settings per generator are in `packaging/cpack-generator.cmake`. Build both in a Developer Prompt with Qt 6 (the 6.8 of install-qt-action, or the official installer; `windeployqt` must be in its `bin/`), CMake, Conan and NSIS (`makensis`):

```sh
conan install . --build=missing -s build_type=Release -s compiler.cppstd=17 -o "&:build_tests=False"
cmake --preset conan-default -DJPEG_ARCHIVER_DEPLOY_QT=ON
cmake --build --preset conan-release
(cd build && cpack -G "ZIP;NSIS" -C Release)   # the packages are in build/
```

The DEB and the RPM are built with CPack (`packaging/CPack.cmake`, included last from the top-level `CMakeLists.txt`) from the install tree of "Installing", with the distribution's Qt 6 and libjpeg-turbo from Conan (static), in Release without tests (the Windows packages above bundle Qt). File names: `jpeg-archiver_<version>_<arch>.deb` and `jpeg-archiver-<version>-1.<arch>.rpm` (the RPM release is CPack's default, `1`). Dependencies are found automatically: `dpkg-shlibdeps` for the DEB (plus an explicit `qt6-qpa-plugins`, the run-time platform plugins), `rpmbuild` for the RPM (`qt6-qtbase-gui`, which has the plugins, comes with `libQt6Gui.so.6`). The DEB alone also gets `share/doc/jpeg-archiver/copyright` (DEP-5) and `changelog.gz`, added by a CPack pre-build script (`packaging/deb/add-docs.cmake`), so a plain `cmake --install` is unchanged. The RPM does not own `/usr/share/applications`, `/usr/share/licenses`, `/usr/share/icons/hicolor/...`.

Build a package locally on a matching system (a container works; the host's Qt is of no use for another distribution):

```sh
conan install . --build=missing -s build_type=Release -o "&:build_tests=False" \
  -c tools.cmake.cmaketoolchain:generator=Ninja
cmake --preset conan-release
cmake --build --preset conan-release
(cd build/Release && cpack -G DEB)   # or -G RPM; the package is in build/Release/
```

- DEB, on Ubuntu 24.04 (`podman run --rm -it -v "$PWD":/src:ro ubuntu:24.04`, set `DEBIAN_FRONTEND=noninteractive`, work on a copy of `/src` without `build*/` and `CMakeUserPresets.json`): `apt-get update`, `apt-get install -y --no-install-recommends ninja-build cmake g++ git ca-certificates pipx qt6-base-dev qt6-qpa-plugins libgl-dev dpkg-dev lintian`, `pipx install "conan>=2.0,<3"`, `export PATH="$HOME/.local/bin:$PATH"` (where pipx puts `conan`), `conan profile detect`, then the commands above. Check it with `lintian --fail-on error,warning --suppress-tags embedded-library,no-manual-page <deb>` (the suppressed tags are explained in `packaging/README.md`).
- RPM, on Fedora (`fedora:latest`): `dnf install -y cmake ninja-build gcc-c++ git make rpm-build python3-pip qt6-qtbase-devel mesa-libGL-devel tar`, `pip install "conan>=2.0,<3"` (as root `conan` lands in `/usr/local/bin`, already on `PATH`), `conan profile detect`, then the commands above.
- Smoke test, in a clean container of the same distribution: install the package (`apt install ./jpeg-archiver_0.1.0_amd64.deb`, `dnf install ./jpeg-archiver-0.1.0-1.x86_64.rpm`) and ImageMagick (the test JPEG) and run `packaging/smoke-test.sh 0.1.0`. It checks `jpeg-archiver-cli --version`, `ldd` of both programs (no `not found`), a recompression of a JPEG made on the system (exit 0 and a `DONE` status line, not `COPY`) and that the GUI (`QT_QPA_PLATFORM=offscreen`) is still running after 5 s. On Windows (Git Bash) it looks for `<name>.exe`, checks that `qt.conf`, `plugins/platforms/qwindows.dll`, the Qt6 Core, Gui and Widgets DLLs and the MSVC runtime DLLs are in the bin dir (a GUI with a missing DLL shows an error box and stays alive) instead of `ldd`, and starts the GUI (`QT_FORCE_STDERR_LOGGING=1`; a log with "Could not find the Qt platform plugin" fails the test) on the real platform plugin, then ends it with `taskkill`.

`.github/workflows/package.yml` does the same on pull requests and pushes to `main` and `dev`, and builds the Windows packages: `windows` (windows-latest: Qt 6.8.3 from install-qt-action, `conan install` as above, configure with `JPEG_ARCHIVER_DEPLOY_QT=ON`, `cpack -G "ZIP;NSIS" -C Release`, upload `jpeg-archiver-windows`) and `windows-install` (a fresh windows-latest runner without Qt: unzip, check the single top-level folder, smoke test; install the exe with `/S`, check the Start menu shortcut, smoke test the install directory; uninstall with `/S` and wait until the directory is gone). The Linux jobs: `deb` (ubuntu-24.04: build, `cpack -G DEB`, lintian, upload `jpeg-archiver-deb`), `deb-install` (`ubuntu:24.04` container: install the artifact, smoke test), `rpm` (`fedora:latest` container: build, `cpack -G RPM`, upload `jpeg-archiver-rpm`) and `rpm-install` (`fedora:latest` container: install, smoke test). The workflow is also callable (`workflow_call`) for the release workflow.

## Formatting and static analysis

`scripts/lint.sh` checks our code (`core/`, `batch/`, `cli/`, `gui/`, `tests/`); `third_party/` and the files Qt generates (`*_autogen/`) are never checked or changed. It needs `bash`, `git` and `python3`.

- `scripts/lint.sh format` checks and `scripts/lint.sh format-fix` applies the formatting of `.clang-format`: Qt Creator's own configuration with dense argument lists. `third_party/.clang-format` turns formatting off there. Keep a table whose layout carries meaning between `// clang-format off` and `// clang-format on`. The reformatting commit is listed in `.git-blame-ignore-revs` (`git config blame.ignoreRevsFile .git-blame-ignore-revs`); add any later reformatting commit to it as well.
- `scripts/lint.sh tidy <build dir>` runs clang-tidy with `.clang-tidy` (bugprone, modernize, performance and a set of readability checks; the file says which are left out and why).
- `scripts/lint.sh clazy <build dir>` runs clazy's level0 and level1 checks, listed in the script, on the translation units that use Qt.

tidy and clazy read `<build dir>/compile_commands.json` (configure with `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`) and need a finished build for the generated `ui_*.h`; the script drops GCC-only flags that clang rejects. Any finding fails. Suppress one only where the code is right as it is, with `// NOLINT(<check>): <reason>` or `// clazy:exclude=<check>`.

Versions: clang-format and clang-tidy must be major version 23 (other versions break some lines differently and have other checks); the script reports a different version or a missing tool with exit status 2. On a distribution without version 23, `pip install clang-format==23.1.8 clang-tidy==23.1.8` in a virtualenv works. clazy has no fixed version (1.17 is checked); Ubuntu 24.04's clazy 1.11 is too old for the C++23 build.

## Checking a change

Run `scripts/check.sh` (from any directory; Linux and macOS only, it expects GCC or Clang). It checks the formatting, builds with warnings and sanitizers, runs the tests, clang-tidy and clazy on that build, then checks a build without the GUI. Both builds reuse the toolchain from `conan install` (flags only for the project, not the dependencies). These are its commands:

```sh
scripts/lint.sh format
conan install . --build=missing -s build_type=Debug
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_TOOLCHAIN_FILE=build/Debug/generators/conan_toolchain.cmake \
  -DCMAKE_C_FLAGS="-Wall -Wextra -fsanitize=address,undefined" \
  -DCMAKE_CXX_FLAGS="-Wall -Wextra -fsanitize=address,undefined" \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build-asan && ctest --test-dir build-asan --output-on-failure
scripts/lint.sh tidy build-asan
scripts/lint.sh clazy build-asan

cmake -S . -B build-nogui -DCMAKE_BUILD_TYPE=Debug -DBUILD_GUI=OFF \
  -DCMAKE_TOOLCHAIN_FILE=build/Debug/generators/conan_toolchain.cmake
cmake --build build-nogui && ctest --test-dir build-nogui --output-on-failure
```

The script differs from these commands in a few ways: it rebuilds `build-asan` from clean (`--clean-first`) so the warning list is complete; UBSan stops at the first error (`halt_on_error=1`); a build without registered tests reports its test stage as `SKIP`, not `PASS`; a missing linter or a clang-format or clang-tidy of another major version gives `SKIP` for its stage (CI runs all three); and it skips the no-GUI build if the top-level `CMakeLists.txt` has no `BUILD_GUI` option. It stops at once with `FAIL conan-install: conan is not on PATH` when `conanfile.py` exists and `conan` is missing, and runs ASan with `detect_leaks=1`. It sets `ASAN_OPTIONS` and `UBSAN_OPTIONS` only when they are not already set, so a caller's own values are kept. It prints one line per stage (`PASS`, `FAIL` or `SKIP`), the failing lines of a failed stage, the compiler warnings with their count and a final `RESULT` line, and exits non-zero if any stage failed. Full logs go to `build-check/<stage>.log`.

The script lists the warnings but does not judge them. `-Wall -Wextra` currently reports 2 warnings, both in `third_party/iqa/` (an unused parameter in `convolve.c`). A change must not add new ones.

## CI

`.github/workflows/build.yml` runs on push and pull requests to `main` and `dev`, and by hand (`workflow_dispatch`). Actions are pinned to commit SHAs; keep them pinned when updating. Check the workflow with `actionlint`.

- Format (ubuntu-24.04): `clang-format==23.1.8` from PyPI (pipx), then `scripts/lint.sh format`. No dependencies.
- Clazy (container `archlinux:base`, not pinned: `pacman -Syu` updates every package anyway): clazy, Qt 6, libjpeg-turbo and GoogleTest from pacman, no Conan; a Debug build with the compilation database, then `scripts/lint.sh clazy build`. Ubuntu 24.04's clazy is too old for C++23.

The Linux and Windows jobs install Conan with `pipx`, cache `~/.conan2/p` with `actions/cache` (key: OS and the hash of `conanfile.py`), run `conan install` with `build_type=Release` and then build and test through the Conan presets.

- Linux (ubuntu-24.04, GCC 13, Ninja): packages from apt, installed with `--no-install-recommends`: `ninja-build`, `qt6-base-dev`, `qt6-qpa-plugins` (the offscreen plugin of `gui_tests`) and `libgl-dev`. On 24.04 `libgl-dev` and `qt6-qpa-plugins` are dependencies of `qt6-base-dev` that the workflow lists explicitly. It configures with `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON` and, after the tests, runs `scripts/lint.sh tidy build/Release` with `clang-tidy==23.1.8` from PyPI.
- Windows (MSVC, Visual Studio generator): Qt 6.8 from install-qt-action, `-s compiler.cppstd=17` for GoogleTest; presets `conan-default` (configure) and `conan-release` (build, test). Windows cannot be checked locally.

`.github/workflows/package.yml` (pull requests, pushes to `main` and `dev`, `workflow_dispatch`, `workflow_call`) builds the packages and installs them on a clean system: see "Packages". Its jobs are separate from `build.yml`; the Conan cache keys start with `conan-package-`.
