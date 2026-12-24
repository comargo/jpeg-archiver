#!/usr/bin/env bash
# Builds the generic Linux installer jpeg-archiver-<version>-linux-x86_64.run
# (makeself, Qt bundled). Runs as root in an ubuntu:22.04 container (glibc 2.35,
# so the result runs on anything newer); the single source of the build steps
# for CI and for local builds. See "Packages" in docs/dev/build.md.
#
#   podman run --rm -v "$PWD":/src:ro -v "$PWD/out":/out ubuntu:22.04 \
#       /src/packaging/linux-run/build.sh
#
# SRC_DIR (default /src) is only read; it is copied to WORK_DIR (without build
# directories and .git) and built there. The package is written to OUT_DIR
# (default /out). Mount volumes at /root/.conan2 and /opt/qt to keep the Conan
# packages and the Qt installation between runs.
#
# Every downloaded tool and Python package is pinned below (apt packages from
# Ubuntu and the toolchain PPA are not pinned); every file that is downloaded
# directly is checked against a sha256, and the Python packages (with their
# dependencies) against the hashes of requirements.txt. Qt itself comes from
# aqtinstall, which checks the archives against the hashes published by
# download.qt.io.

set -euo pipefail

# ---- pins ------------------------------------------------------------------
# Keep QT_VERSION equal to `version:` of the windows job of package.yml and to
# the version packaging/licenses/qt/THIRD-PARTY.md was generated from.
QT_VERSION=6.8.3
# Conan, aqtinstall, CMake and Ninja (versions in requirements.in) are
# installed from requirements.txt, which pins every package with its hashes.
GCC_VERSION=13
LINUXDEPLOY_URL=https://github.com/linuxdeploy/linuxdeploy/releases/download/1-alpha-20251107-1/linuxdeploy-x86_64.AppImage
LINUXDEPLOY_SHA256=c20cd71e3a4e3b80c3483cef793cda3f4e990aca14014d23c544ca3ce1270b4d
LINUXDEPLOY_QT_URL=https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/1-alpha-20250213-1/linuxdeploy-plugin-qt-x86_64.AppImage
LINUXDEPLOY_QT_SHA256=15106be885c1c48a021198e7e1e9a48ce9d02a86dd0a1848f00bdbf3c1c92724
MAKESELF_URL=https://github.com/megastep/makeself/releases/download/release-2.7.1/makeself-2.7.1.run
MAKESELF_SHA256=42f51a114ff671623e689ac4b74c444e9fc5bf8906dd88c82dc9e04e0b3938d1
# The ICU that the Qt binaries of aqtinstall bundle (lib/libicu*.so.<major>),
# and its license at the matching release tag.
ICU_MAJOR=73
ICU_LICENSE_URL=https://raw.githubusercontent.com/unicode-org/icu/release-73-2/icu4c/LICENSE
ICU_LICENSE_SHA256=f3005e195ff74d8812cc1f182a1c446fab678d70a10e3dada497585befee5416

SRC_DIR=${SRC_DIR:-/src}
OUT_DIR=${OUT_DIR:-/out}
WORK_DIR=${WORK_DIR:-/work}
QT_ROOT=${QT_ROOT:-/opt/qt}
TOOLS=/opt/tools

say() { printf '\n==> %s\n' "$*"; }
die() {
    echo "build.sh: error: $*" >&2
    exit 1
}

fetch() { # <url> <sha256> <file>
    curl -fsSL --retry 3 -o "$3" "$1"
    echo "$2  $3" | sha256sum -c --quiet - || die "checksum mismatch: $1"
}

[[ $(uname -m) == x86_64 ]] || die "x86_64 only"
[[ -f $SRC_DIR/CMakeLists.txt ]] || die "no source in $SRC_DIR"

# ---- build tools -----------------------------------------------------------
say "System packages"
export DEBIAN_FRONTEND=noninteractive
apt-get update
apt-get install -y --no-install-recommends ca-certificates curl gnupg software-properties-common
# GCC 13 (std::format): Ubuntu 22.04 has none. The PPA cannot be pinned; the
# executables link libstdc++ and libgcc statically (below), so the PPA's
# runtime is not needed on the target.
add-apt-repository -y ppa:ubuntu-toolchain-r/test
apt-get update
# The -dev packages are what Qt's CMake packages (Gui, Widgets) look up. The
# others are what the xcb platform plugin needs at run time: linuxdeploy
# bundles those that are not on its exclude list, and the licenses of the
# bundled ones are collected from these packages.
apt-get install -y --no-install-recommends \
    "gcc-$GCC_VERSION" "g++-$GCC_VERSION" make patchelf file binutils \
    python3 python3-pip python3-venv \
    libgl-dev libglx-dev libopengl-dev libegl1 libxkbcommon-dev libxkbcommon-x11-0 libfontconfig1 \
    libfreetype6 libglib2.0-0 libdbus-1-3 libxcb-cursor0 libxcb-icccm4 libxcb-image0 \
    libxcb-keysyms1 libxcb-randr0 libxcb-render-util0 libxcb-shape0 libxcb-sync1 \
    libxcb-xfixes0 libxcb-xinerama0 libxcb-xkb1 libx11-xcb1 libsm6 libice6

say "Python tools (Conan, aqtinstall, CMake, Ninja: requirements.txt, every package with hashes)"
python3 -m venv /opt/venv
/opt/venv/bin/pip install --no-cache-dir --require-hashes --only-binary :all: \
    -r "$SRC_DIR/packaging/linux-run/requirements.txt" >/dev/null
export PATH="/opt/venv/bin:$TOOLS:$PATH"

say "linuxdeploy, its Qt plugin, makeself"
mkdir -p "$TOOLS"
fetch "$LINUXDEPLOY_URL" "$LINUXDEPLOY_SHA256" "$TOOLS/linuxdeploy-x86_64.AppImage"
fetch "$LINUXDEPLOY_QT_URL" "$LINUXDEPLOY_QT_SHA256" "$TOOLS/linuxdeploy-plugin-qt-x86_64.AppImage"
fetch "$MAKESELF_URL" "$MAKESELF_SHA256" "$TOOLS/makeself-installer.run"
chmod +x "$TOOLS"/*
ln -sf linuxdeploy-x86_64.AppImage "$TOOLS/linuxdeploy"
# No FUSE in a container: the AppImages unpack themselves and run.
export APPIMAGE_EXTRACT_AND_RUN=1
"$TOOLS/makeself-installer.run" --noexec --target "$TOOLS/makeself" >/dev/null
MAKESELF=$TOOLS/makeself/makeself.sh

# ---- Qt --------------------------------------------------------------------
QT_DIR=$QT_ROOT/$QT_VERSION/gcc_64
if [[ ! -x $QT_DIR/bin/qmake || ! -e $QT_DIR/lib/libicuuc.so.$ICU_MAJOR ]]; then
    say "Qt $QT_VERSION"
    # Only qtbase (Core, Gui, Widgets, Concurrent and their plugins) and the
    # ICU libraries it is linked with.
    aqt install-qt linux desktop "$QT_VERSION" linux_gcc_64 --archives qtbase icu -O "$QT_ROOT"
fi

# ---- The build ----------------------------------------------------------------
say "Build"
rm -rf "${WORK_DIR:?}"
mkdir -p "$WORK_DIR/src"
tar -C "$SRC_DIR" --exclude='./.git' --exclude='./build*' --exclude='./CMakeUserPresets.json' -cf - . |
    tar -C "$WORK_DIR/src" -xf -
cd "$WORK_DIR/src"

export CC=gcc-$GCC_VERSION CXX=g++-$GCC_VERSION
conan profile detect --force >/dev/null
conan install . --build=missing -s build_type=Release -s "compiler.version=$GCC_VERSION" \
    -s compiler.libcxx=libstdc++11 -o "&:build_tests=False" \
    -c tools.cmake.cmaketoolchain:generator=Ninja
# The static runtime only for our executables (Qt is linked dynamically and
# uses the libstdc++ of the target).
cmake --preset conan-release -DCMAKE_PREFIX_PATH="$QT_DIR" \
    -DCMAKE_EXE_LINKER_FLAGS="-static-libstdc++ -static-libgcc"
cmake --build --preset conan-release

version=$(sed -n 's/^CMAKE_PROJECT_VERSION:STATIC=//p' build/Release/CMakeCache.txt)
[[ -n $version ]] || die "cannot read the project version"
echo "version: $version"
[[ $(build/Release/cli/jpeg-archiver-cli --version) == "jpeg-archiver-cli $version" ]] || die "wrong --version"

# ---- AppDir and linuxdeploy -------------------------------------------------
say "Install and collect the libraries"
APPDIR=$WORK_DIR/AppDir
cmake --install build/Release --prefix "$APPDIR/usr"

# The platform plugins: xcb (the default of linuxdeploy-plugin-qt) and
# offscreen (the smoke test). NO_STRIP: Qt's libraries use ELF sections that
# the strip of this old binutils does not know.
# DISABLE_COPYRIGHT_FILES_DEPLOYMENT: linuxdeploy would copy the copyright
# files of the bundled libraries into share/doc; they are collected below
# (with a check that none is missing) into share/licenses/jpeg-archiver.
export QMAKE=$QT_DIR/bin/qmake NO_STRIP=1 EXTRA_PLATFORM_PLUGINS=libqoffscreen.so
export DISABLE_COPYRIGHT_FILES_DEPLOYMENT=1
export LD_LIBRARY_PATH=$QT_DIR/lib
linuxdeploy --appdir "$APPDIR" --plugin qt \
    --executable "$APPDIR/usr/bin/jpeg-archiver" \
    --executable "$APPDIR/usr/bin/jpeg-archiver-cli"
unset LD_LIBRARY_PATH

# The executables link libstdc++ and libgcc statically, and Qt uses the ones of
# the target. A bundled (older) libstdc++ would be loaded instead of the system's
# and break what needs the newer one (Mesa's drivers): it must not be bundled.
for lib in libstdc++.so.6 libgcc_s.so.1; do
    [[ ! -e $APPDIR/usr/lib/$lib ]] || die "linuxdeploy bundled $lib: it must come from the target system"
done

# ---- The payload: the AppDir's usr/ is the installation prefix --------------
STAGE=$WORK_DIR/stage
mkdir -p "$STAGE/app"
cp -a "$APPDIR/usr/." "$STAGE/app/"
APP=$STAGE/app
LICENSES=$APP/share/licenses/jpeg-archiver

# qt.conf: where the plugins are, relative to the executable.
if [[ ! -f $APP/bin/qt.conf ]]; then
    printf '[Paths]\nPrefix = ..\nPlugins = plugins\n' >"$APP/bin/qt.conf"
fi
[[ -f $APP/plugins/platforms/libqxcb.so ]] || die "the xcb platform plugin was not deployed"
[[ -f $APP/plugins/platforms/libqoffscreen.so ]] || die "the offscreen platform plugin was not deployed"

# ---- Licenses ---------------------------------------------------------------
say "Licenses"
mkdir -p "$LICENSES/qt" "$LICENSES/bundled"
cp "$SRC_DIR/packaging/licenses/qt/LGPL-3.0.txt" "$SRC_DIR/packaging/licenses/qt/THIRD-PARTY.md" "$LICENSES/qt/"
IFS=. read -r qt_major qt_minor _ <<<"$QT_VERSION"
sed -e "s/@Qt6_VERSION@/$QT_VERSION/g" -e "s/@Qt6_VERSION_MAJOR@/$qt_major/g" \
    -e "s/@Qt6_VERSION_MINOR@/$qt_minor/g" \
    "$SRC_DIR/packaging/licenses/qt/NOTICE-linux.md.in" >"$LICENSES/qt/NOTICE.md"
! grep -q '@' "$LICENSES/qt/NOTICE.md" || die "unreplaced @variable@ in the Qt notice"

# Every bundled ELF file (not our own executables) comes from the Qt
# installation (libQt6*: the Qt notice; ICU: its license) or from a dpkg
# package of this container (that package's copyright file). Anything else
# stops the build.
icu_done=
find "$APP/lib" "$APP/plugins" "$APP/bin" -type f -print0 >"$WORK_DIR/bundled-files" || die "find failed"
while IFS= read -r -d '' f; do
    kind=$(file -b "$f") || die "file failed on $f"
    [[ $kind == ELF* ]] || continue
    name=$(basename "$f")
    rel=${f#"$APP"/}
    case $rel in
    bin/*) continue ;;
    lib/*) in_qt=$QT_DIR/lib/$name ;;
    plugins/*) in_qt=$QT_DIR/$rel ;;
    *) die "unexpected ELF file $rel" ;;
    esac
    if [[ -e $in_qt ]]; then
        case $name in
        libQt6*) ;; # Qt: the Qt notice
        libicu*.so."$ICU_MAJOR")
            if [[ -z $icu_done ]]; then
                fetch "$ICU_LICENSE_URL" "$ICU_LICENSE_SHA256" "$WORK_DIR/icu-LICENSE"
                mkdir -p "$LICENSES/bundled/icu"
                cp "$WORK_DIR/icu-LICENSE" "$LICENSES/bundled/icu/LICENSE"
                icu_done=1
            fi
            ;;
        libicu*) die "$name: ICU other than $ICU_MAJOR; update the ICU pin" ;;
        *) [[ $rel == plugins/* ]] || die "$rel is in the Qt installation, but is not a Qt library: no license known" ;;
        esac
        continue
    fi
    # dpkg -S prints "pkg[:arch][, pkg2[:arch]]: path" and, for a diverted file,
    # "diversion by ..." lines.
    # No owner is not an error of the pipeline: the die below says so.
    owners=$(dpkg -S "*/$name" 2>/dev/null | grep -v '^diversion by' | sed -n 's/: \/.*$//p' |
        tr ',' '\n' | sed -e 's/^ *//' -e 's/:[a-z0-9]*$//' | sort -u) || owners=
    [[ -n $owners ]] || die "$rel: no dpkg package owns it and it is not from Qt: no license to ship"
    for pkg in $owners; do
        copyright=/usr/share/doc/$pkg/copyright
        [[ -s $copyright ]] || die "$rel ($pkg): $copyright is missing"
        mkdir -p "$LICENSES/bundled/$pkg"
        cp -L "$copyright" "$LICENSES/bundled/$pkg/copyright"
        echo "license: $rel <- $pkg"
    done
done <"$WORK_DIR/bundled-files"


# ---- makeself ---------------------------------------------------------------
say "makeself"
cp "$SRC_DIR/packaging/linux-run/install.sh" "$SRC_DIR/packaging/linux-run/uninstall.sh" "$STAGE/"
chmod 755 "$STAGE/install.sh" "$STAGE/uninstall.sh"
# Permissions do not depend on the umask of the build.
find "$APP" -type d -exec chmod 755 {} +
find "$APP" -type f -exec chmod u+rw,go+r,go-w {} +
mkdir -p "$OUT_DIR"
name=jpeg-archiver-$version-linux-x86_64.run
rm -f "${OUT_DIR:?}/${name:?}"
"$MAKESELF" --gzip --nox11 --tar-extra "--owner=0 --group=0" \
    "$STAGE" "$OUT_DIR/$name" "jpeg-archiver $version" ./install.sh | tail -n 4
echo "$version" >"$OUT_DIR/version.txt"
ls -l "$OUT_DIR/$name"
