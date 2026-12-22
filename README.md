# JPEG archiver

A GUI and a command-line tool that recompress JPEGs to the lowest quality that still meets a perceptual-similarity (SSIM) target. They re-implement the `jpeg-recompress` algorithm of the jpeg-archive project in-process on libjpeg-turbo.

## Building

Requirements:

- CMake 3.23 or newer and a C++23 compiler (CI uses GCC 13 and MSVC 2022).
- [Conan 2](https://conan.io) for libjpeg-turbo and GoogleTest (for example `pipx install conan`).
- Qt 6 (Widgets, Concurrent) for the GUI: from the system packages (Debian/Ubuntu: `qt6-base-dev`, and `qt6-qpa-plugins` for the offscreen plugin of the GUI tests when installing without recommended packages) or the official Qt installer, or from Conan (see below).

```sh
conan profile detect                      # once, creates the default profile
conan install . --build=missing -s build_type=Debug
cmake --preset conan-debug
cmake --build --preset conan-debug
ctest --preset conan-debug --output-on-failure
```

The binaries are `build/Debug/gui/jpeg-archiver` (GUI) and `build/Debug/cli/jpeg-archiver-cli` (CLI). For a release build use `-s build_type=Release` and the `conan-release` preset.

With MSVC (a multi-config generator) the configure preset is `conan-default`, and the build and test presets are `conan-debug` / `conan-release`. The profile that `conan profile detect` creates for MSVC uses C++14, which is too old for GoogleTest: add `-s compiler.cppstd=17` to `conan install`.

### Options

| Conan option | CMake option | Default | Meaning |
|---|---|---|---|
| `build_gui` | `BUILD_GUI` | `True` / `ON` | Build the Qt GUI. Without it Qt is not needed at all. |
| `build_tests` | `BUILD_TESTS` | `True` / `ON` | Build the GoogleTest suite and enable `ctest`. Without it GoogleTest is not installed. |
| `with_qt` | — | `False` | Install Qt 6 with Conan instead of finding it in the system. |

Pass Conan options as `-o "&:build_gui=False"`; Conan writes the matching CMake option into the preset. For example, a CLI-only build:

```sh
conan install . --build=missing -s build_type=Release -o "&:build_gui=False"
cmake --preset conan-release
cmake --build --preset conan-release
```

`-o "&:with_qt=True"` installs `qt/6.8.5` from ConanCenter. ConanCenter has no prebuilt Qt for many compilers, and building it from source can take hours.

### Without Conan

The CMake project uses plain `find_package` for `JPEG`, `GTest` and `Qt6`, so it also builds with dependencies installed in the system:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
```

## Command line

```sh
jpeg-archiver-cli <input> <output> [attempts]
```

`<input>` is a JPEG file or a directory. A directory is processed recursively (`.jpg` and `.jpeg` in any letter case) into the same tree under `<output>`; a file goes to `<output>`, or into it if it is an existing directory. Missing output directories are created and existing output files are replaced. Each file prints one line to stderr: `DONE` (recompressed, with the chosen quality), `COPY` (copied unchanged: already processed, no gain or unsupported) or `ERR` (nothing written). The exit code is 1 if any file failed.
