# JPEG archiver

A GUI and a command-line tool that recompress JPEGs to the lowest quality that still meets a perceptual-similarity (SSIM) target. They re-implement the `jpeg-recompress` algorithm of the jpeg-archive project in-process on libjpeg-turbo.

## Installing a release

Download a package from [GitHub Releases](https://github.com/comargo/jpeg-archiver/releases). All packages are for x86_64 and contain both programs, `jpeg-archiver` (GUI) and `jpeg-archiver-cli`.

| System | File | Install |
|---|---|---|
| Debian, Ubuntu (built on Ubuntu 24.04) | `jpeg-archiver_<version>_amd64.deb` | `sudo apt install ./jpeg-archiver_<version>_amd64.deb` |
| Fedora (built on the latest Fedora) | `jpeg-archiver-<version>-1.x86_64.rpm` | `sudo dnf install ./jpeg-archiver-<version>-1.x86_64.rpm` |
| Arch Linux | `jpeg-archiver-<version>-1-x86_64.pkg.tar.zst` | `sudo pacman -U jpeg-archiver-<version>-1-x86_64.pkg.tar.zst` |
| Any Linux with glibc 2.35 or newer | `jpeg-archiver-<version>-linux-x86_64.run` | `sh jpeg-archiver-<version>-linux-x86_64.run` (see below) |
| Windows | `jpeg-archiver-<version>-win64.exe` | Run the installer. |
| Windows, portable | `jpeg-archiver-<version>-win64.zip` | Unpack it anywhere and run `jpeg-archiver.exe`. |

On Arch Linux the package `jpeg-archiver` will also be on the AUR after the first release.

The release also has the source tarball `jpeg-archiver-<version>.tar.gz` and `SHA256SUMS`. Check a downloaded file with `sha256sum -c --ignore-missing SHA256SUMS` in the folder that holds both.

The `.run` bundles Qt and installs without root into `~/.local/opt/jpeg-archiver` (as root: `/opt/jpeg-archiver`), with links in `~/.local/bin` (`/usr/local/bin`) and a menu entry. `sh jpeg-archiver-<version>-linux-x86_64.run -- <prefix>` installs into another prefix, `<prefix>/uninstall.sh` removes the installation. It needs the system's OpenGL, EGL, fontconfig and FreeType, which a desktop has, and runs on X11 or XWayland.

The Windows installer installs into `C:\Program Files\jpeg-archiver` and adds a Start menu shortcut. Adding `jpeg-archiver-cli` to `PATH` is an option of the installer, off by default; an upgrade removes the old PATH entry, so select the option again.

Details on each package: "Packages" in [docs/dev/build.md](docs/dev/build.md).

## Building

Requirements:

- CMake 3.23 or newer and a C++23 compiler (CI uses GCC 13 and MSVC 2022).
- [Conan 2](https://conan.io) for libjpeg-turbo and GoogleTest (for example `pipx install conan`).
- Qt 6 (Widgets, Concurrent) for the GUI: from the system packages (Debian/Ubuntu: `qt6-base-dev`, which pulls in the OpenGL headers and `qt6-qpa-plugins`, the offscreen plugin the GUI tests need) or the official Qt installer, or from Conan (see below).

```sh
conan profile detect                      # once, creates the default profile
conan install . --build=missing -s build_type=Debug
cmake --preset conan-debug
cmake --build --preset conan-debug
ctest --preset conan-debug --output-on-failure
```

The binaries are `build/Debug/gui/jpeg-archiver` (GUI) and `build/Debug/cli/jpeg-archiver-cli` (CLI). For a release build use `-s build_type=Release` and the `conan-release` preset.

With MSVC (a multi-config generator) the configure preset is `conan-default`, and the build and test presets are `conan-debug` / `conan-release`. The profile that `conan profile detect` creates for MSVC uses C++14, which is too old for GoogleTest: add `-s compiler.cppstd=17` to `conan install`.

### Installing

`cmake --install build/Release --prefix <dir>` (a multi-config generator such as MSVC: `cmake --install build --config Release --prefix <dir>`) installs the programs into `<dir>/bin` (on Windows, into `<dir>` itself), plus, on non-Windows systems and only with the GUI, the `.desktop` file and icons under `<dir>/share`, and the license files (`share/licenses/jpeg-archiver/`, on Windows `licenses/`). See "Installing" in [docs/dev/build.md](docs/dev/build.md) for the full layout.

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

## GUI

Start `jpeg-archiver` (`build/Debug/gui/jpeg-archiver` after a build). The dialog has these fields:

- Input: a JPEG file or a folder (processed recursively), typed or picked with the browse buttons.
- Output: a file or a folder. For a folder input it is the root of the same tree.
- Quality: Low, Medium (default), High or Very high: how close the result must be to the original.
- Strip metadata: drop metadata except the colour profile, density and orientation.
- Overwrite existing files: off by default, unlike the CLI, which always replaces. An existing output is then kept (the file is reported as an error). Processing in place (output equal to input) needs it.

The last folders and the Overwrite choice are remembered. The log shows one row per file: `DONE` (recompressed), `COPY` (copied unchanged) or `ERR` (nothing written), with the sizes (an `ERR` row has no new size or ratio, and shows the original size when it is known). While the input is being searched for JPEG files the window stays responsive, and closing it then closes it at once, since nothing has been written yet. During a run the OK button is replaced by Stop, which asks for confirmation and keeps the window open: while searching it stops at once; while processing no new files start, the files already being processed finish (and are written and listed), and the progress bar shows how many were done. The finished rows stay in the log and a new run can be started. Closing the window while files are being processed also asks for confirmation; after that no new files start, the files already being processed finish (and are written), and then the window closes.

## Command line

```sh
jpeg-archiver-cli <input> <output> [attempts]
```

`<input>` is a JPEG file or a directory. A directory is processed recursively (`.jpg` and `.jpeg` in any letter case) into the same tree under `<output>`; a file goes to `<output>`, or into it if it is an existing directory. An `<output>` that ends in a path separator (`out/`) is a directory even if it does not exist yet. Missing output directories are created and existing output files are replaced. Each file prints one line to stderr: `DONE` (recompressed, with the chosen quality), `COPY` (copied unchanged: already processed, no gain or unsupported) or `ERR` (nothing written). A file that was already recompressed by this tool (it carries a marker comment) is copied unchanged. The exit code is 1 if any file failed and for wrong usage (fewer than two arguments). `jpeg-archiver-cli --version` prints the version and exits 0.

`[attempts]` is the maximum number of steps of the quality search (default 6; the last step is the final encode, and the search ends earlier when the quality bounds meet). A value that is not a whole number of at least 1 keeps the default. Everything else is fixed: JPEG quality between 40 and 95, SSIM as the metric, the Medium target, metadata kept, progressive output.

## Development

See [AGENTS.md](AGENTS.md) and [docs/dev/build.md](docs/dev/build.md).

## License

MIT, see [LICENSE](LICENSE). Third-party notices:

- `third_party/iqa/` is vendored and has its own BSD license, [third_party/iqa/LICENSE](third_party/iqa/LICENSE).
- The toolbar icons are Fugue Icons by Yusuke Kamiyamane (CC BY 3.0), see [gui/icons/NOTICE.md](gui/icons/NOTICE.md).
- libjpeg-turbo is linked statically in Conan builds; its license is installed with the program.
