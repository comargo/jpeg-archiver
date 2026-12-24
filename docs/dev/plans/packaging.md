# Plan: installers and packages

- Tracking issue: #14 (Installers and packages: zip, exe, deb, rpm, .run, Arch Linux)
- Working branch: `feat/packaging`, from `origin/dev`
- One step per session: `/plan-step docs/dev/plans/packaging.md <step>` (see `docs/dev/plan-step.md`)

## Goal

Ship both front ends (`jpeg-archiver`, `jpeg-archiver-cli`) as ready-made packages: a portable zip and an NSIS installer for Windows, deb and rpm against the distribution's Qt 6, a self-contained `.run` for any Linux, and an Arch `PKGBUILD`. A tag `vX.Y.Z` builds every package in CI and attaches it to a GitHub release.

## Decisions (made with the user before step 1)

- **Windows installer: CPack NSIS.** Start menu shortcut, uninstaller, an optional PATH entry for the CLI through `CPACK_NSIS_MODIFY_PATH`. Not WiX, not Qt Installer Framework.
- **Application icon: our own SVG**, drawn in step 1 (an image being compressed; plain shapes, readable at 16×16), MIT like the rest of the project. The PNG sizes and the Windows `.ico` are generated from it once and committed, with the command that regenerates them, so the build needs no SVG tool.
- **Version: `project(jpeg-archiver VERSION 0.1.0 ...)` is the only source**, SemVer; a release is the tag `v<that version>`. The release job fails if the tag and the `project()` version differ. A build from a tarball without `.git` works.
- **`.run`: linuxdeploy + linuxdeploy-plugin-qt on an old base**: built in an `ubuntu:22.04` container (glibc 2.35) with the official Qt 6.8 from aqtinstall, packed with makeself. Not Conan `with_qt`, not the system Qt of a current distribution.
- libjpeg-turbo stays a static library from Conan in every package built with Conan (zip, exe, deb, rpm, `.run`); its license is shipped. The `PKGBUILD` builds without Conan against Arch's `libjpeg-turbo` and `qt6-base`.
- Qt comes from the distribution in deb, rpm and Arch, and is bundled in zip, exe and `.run`; bundled packages ship Qt's LGPLv3 license.
- Release builds: `build_type=Release`, `BUILD_TESTS=OFF` (Conan `-o "&:build_tests=False"`).

## Do not change

- `core/`, `batch/` and their behaviour; the recompression algorithm, `core::Options` defaults and the quality reference values in the tests.
- `third_party/iqa/` code (step 1 only adds a license file next to it, with text copied verbatim from its source headers).
- The CLI's arguments, status words, `q=` format and exit codes (step 1 only adds `--version`).
- The existing jobs of `.github/workflows/build.yml` (new jobs go into new workflow files); actions stay pinned to commit SHAs.
- `conanfile.py` defaults and the static libjpeg-turbo.
- `scripts/check.sh` and `scripts/lint.sh` behaviour.

## Verification (every step)

- `scripts/check.sh` passes; `-Wall -Wextra` adds no warning; `actionlint` when `.github/workflows/` changed.
- Every package a step adds is installed on a clean system (a container, or the Windows runner for steps 3 and 6) and checked with the **smoke test**: `jpeg-archiver-cli --version` prints the project version; `jpeg-archiver-cli` recompresses a JPEG made in that system (for example with ImageMagick or `cjpeg`) and exits 0; on Linux the GUI starts with `QT_QPA_PLATFORM=offscreen`, is still running after 5 s, and `ldd` shows no `not found` for either binary; on Windows the GUI starts and is still running after 5 s.
- A step that adds a package also adds its CI job, which builds the package, runs the smoke test on a clean system and uploads the package as a workflow artifact. Those jobs run on pull requests, so stage 9 of `plan-step` covers them; Windows can only be checked there.
- `docs/dev/build.md` (and `README.md` for user-facing build instructions) describe what the step added.

## Steps

### 1. Version, install rules, desktop file, icon, licenses — done (d2fc41e)

Done in d2fc41e. Notes for later steps: the Windows layout (executables and `licenses/` in the install root, the `.ico` in the exe) is not checked locally, only by the Windows package job of step 3; `jpeg-archiver.ico` is 372 KB because ImageMagick stores the 256×256 entry as BMP; the libjpeg-turbo license warning does not fire when a Conan package has no `licenses/` folder at all (never the case on ConanCenter).

- `project(jpeg-archiver VERSION 0.1.0 LANGUAGES C CXX)` plus `DESCRIPTION` and `HOMEPAGE_URL`; the version reaches the code through one generated header or compile definition.
- `jpeg-archiver-cli --version` (exact argument, as `argv[1]`) prints `jpeg-archiver-cli <version>` and exits 0; a `cli_tests` case for it. The GUI sets `QApplication::setApplicationVersion` and its window icon.
- Install rules with `GNUInstallDirs`: both executables (`install(TARGETS jpeg-archiver-cli)` in `cli/`); on Linux and other non-Windows systems the `.desktop` file (`share/applications/`, desktop ID `ru.pp.tower.jpeg-archiver`, from the organisation domain in `gui/main.cpp`; it must pass `desktop-file-validate`) and the icons in `share/icons/hicolor/` (scalable SVG and 16–256 PNG); licenses in `share/licenses/jpeg-archiver/` on Linux, `licenses/` beside the executables on Windows.
- Licenses installed: `LICENSE` (MIT); `third_party/iqa/LICENSE` (new file: the BSD text copied verbatim from the IQA headers); libjpeg-turbo's license files (from the Conan package's `licenses/` folder when it is static; skipped when libjpeg is a shared system library); the attribution of the toolbar icons in `gui/icons/` — find out where they come from (the names look like Fugue Icons, CC BY 3.0) and add a notice that the README links to.
- Icon: `packaging/icons/jpeg-archiver.svg`, the generated PNGs and `jpeg-archiver.ico`, and the command that regenerates them (in `packaging/README.md` or `docs/dev/build.md`). On Windows the `.ico` is embedded into `jpeg-archiver.exe` through an `.rc` file.
- Check: `cmake --install build --prefix <tmp>` (Linux) installs exactly the expected tree; `desktop-file-validate` passes; the installed binaries run (`--version`).
- Rules: `docs/dev/build.md` gets an "Installing" section (layout, licenses, the icon and how to regenerate it); `cli/AGENTS.md` mentions `--version`; `gui/AGENTS.md` mentions the version, the window icon and the `.desktop` file.

### 2. CPack: DEB and RPM — done (77451ec)

Done in 77451ec. Notes for later steps: `packaging/smoke-test.sh <version> [<bin dir>]` is the shared smoke test (steps 3–4 reuse it; it always checks the GUI, so packages are built with `BUILD_GUI` on, and a CLI-only package is not supported: its metadata would still name the Fugue icons' CC-BY-3.0); `packaging/cpack-generator.cmake` (`CPACK_PROJECT_CONFIG_FILE`) is where per-generator settings go (the `/usr` prefix of DEB and RPM; a global prefix breaks the source package); `cmake/InstallExtras.cmake`'s `install(CODE)` needed `cmake_policy(SET CMP0057 NEW)` for cpack; lintian suppresses only `embedded-library` and `no-manual-page` (reasons in `packaging/README.md`); no rpmlint run. The workflow itself has run only through `actionlint`: its first real run is on the pull request.

- A top-level `packaging/CPack.cmake` (included last from `CMakeLists.txt`): package name, version from `project()`, vendor, contact, description, license file, `CPACK_SOURCE_IGNORE_FILES` for the build directories.
- DEB: `CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON` (dependencies on the distribution's Qt 6 from `dpkg-shlibdeps`), section `graphics`, the `copyright` file Debian expects in `share/doc/jpeg-archiver/`; file name `jpeg-archiver_<version>_<arch>.deb` (`CPACK_DEBIAN_FILE_NAME DEB-DEFAULT`). Clean with `lintian` except for reasons written down in `packaging/README.md`.
- RPM: automatic `Requires` from rpmbuild, license `MIT and BSD-3-Clause` (plus libjpeg-turbo's), group/summary/URL; `CPACK_RPM_FILE_NAME RPM-DEFAULT`.
- New workflow `.github/workflows/package.yml` (on pull requests and pushes to `main` and `dev`, and `workflow_dispatch`; all jobs reusable through `workflow_call` for step 6): a deb job on ubuntu-24.04 and an rpm job in a `fedora:latest` container; each builds with Conan in Release without tests, runs `cpack -G DEB` or `-G RPM`, installs the package in a clean container of the same distribution (`apt install ./…deb`, `dnf install ./…rpm`), runs the smoke test and uploads the package.
- Check locally (podman or docker): build both packages, install each in a clean `ubuntu:24.04` / `fedora` container, smoke test.
- Rules: `docs/dev/build.md` gets a "Packages" section (how to build each package locally, what the CI job checks); a new `packaging/AGENTS.md` with its `CLAUDE.md` wrapper, listed in the root `AGENTS.md`.

### 3. Windows: Qt deployment, ZIP and NSIS — done (344acb5, 5df226c)

Done in 344acb5 (the generated `THIRD-PARTY.md` and the verbatim `LGPL-3.0.txt` are in 5df226c, split off for review); not built or run locally: the `windows` and `windows-install` jobs of `package.yml` are its first real check, on the pull request. Notes for later steps: Qt is pinned to 6.8.3 in the `windows` job (Qt's open-source online repository has no later 6.8 binaries); step 4's `.run` uses the same version. Added with the user beyond the step text: the notices of Qt's third-party components (`packaging/licenses/qt/THIRD-PARTY.md`, generated by `generate-third-party.py` from the qtbase source of the pinned version; `LGPL-3.0.txt` and `NOTICE.md.in` are shared with the `.run`); `.gitattributes` (`*.sh` LF for Git Bash). The packages are x64 only (`JPEG_ARCHIVER_DEPLOY_QT` fails on another architecture). To check on the first CI run: the deployed file list (whether windeployqt also ships `dxcompiler.dll`/`dxil.dll`, which `--no-system-dxc-compiler` could drop if windeployqt 6.8.3 has that option, and `Qt6Svg.dll` with its plugins), that `version: '6.8.3'` resolves in install-qt-action, and that the GUI starts on the runner's desktop.


- Qt runtime with `qt_generate_deploy_app_script` (it runs `windeployqt`) as an `install(SCRIPT)`, only on Windows and only for packaging (an option such as `JPEG_ARCHIVER_DEPLOY_QT`, off by default, so a plain `cmake --install` is unchanged); the MSVC runtime with `InstallRequiredSystemLibraries`; Qt's LGPLv3 notice into `licenses/`.
- CPack `ZIP` (portable: one top-level folder `jpeg-archiver-<version>-win64/`) and `NSIS`: Start menu shortcut for the GUI, uninstaller, `CPACK_NSIS_MODIFY_PATH ON` (optional PATH entry, off by default in the dialog), the app icon for the installer and the uninstaller, `CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL`.
- `package.yml`: a Windows job (the toolchain of `build.yml`: MSVC, Visual Studio generator, install-qt-action Qt 6.8, the same Conan settings) that builds both, unzips the zip into an empty directory and runs the smoke test there, installs the exe silently (`/S`), runs the smoke test from the install directory, uninstalls (`/S`) and checks the directory is gone, and uploads both.
- Not checkable locally: say so in the step report; the result is the CI job on the pull request.
- Rules: `docs/dev/build.md` and `packaging/AGENTS.md` describe the Windows packages.

### 4. Generic Linux `.run` (makeself, bundled Qt) — done (9416bcb, 5df226c)

- `packaging/linux-run/build.sh`: runs in `ubuntu:22.04` (podman or docker locally, a container job in CI): installs build tools, Qt 6.8 with aqtinstall, Conan; builds Release without tests; installs into an AppDir; `linuxdeploy --plugin qt` collects Qt (xcb platform plugin, image formats needed by the GUI) and the other non-system libraries; `makeself` packs `jpeg-archiver-<version>-linux-x86_64.run`. Tool versions and download checksums pinned in the script.
- The `.run` installs into `~/.local/opt/jpeg-archiver` by default (or a prefix given as an argument; `/opt/jpeg-archiver` with root), with wrappers or symlinks in `~/.local/bin`, the `.desktop` file and icon with absolute `Exec` paths, and an `uninstall.sh`. Licenses including Qt's LGPLv3 are in the installed tree.
- `package.yml`: a `.run` job; the smoke test runs in clean `debian:12` and `fedora:latest` containers with no Qt installed (CLI and `ldd`; GUI start offscreen).
- Rules: `docs/dev/build.md`, `packaging/AGENTS.md`.

### 5. Arch Linux `PKGBUILD` — done (99e60f8)

Done in 99e60f8; built, namcap-checked, installed and smoke-tested locally in podman (`archlinux:base-devel`, `archlinux:base`); the `arch` and `arch-install` jobs first run for real on the pull request. Notes for later steps: **for step 6**, `packaging/arch/build-local.sh` fails when `pkgver` differs from the `project()` version, so the version-bump PR changes `pkgver` together with `project()` (with `sha256sums` reset to `'SKIP'` and `.SRCINFO` regenerated); only `sha256sums` and `.SRCINFO` are filled in after the tag exists (the step 6 text below says "after tagging" for all three: follow this note). Added with the user beyond the step text: `depends` also has `hicolor-icon-theme`, `glibc`, `libgcc`, `libstdc++` (namcap is clean, no allow-list); the `-debug` split package is built but not checked or uploaded; `build-local.sh` is the shared build script (checks `pkgver` and `.SRCINFO`, refuses a work dir overlapping the checkout, `makepkg -f -C --skipchecksums`); the Maintainer line has no e-mail. Found and left out (outside the step): `qt_standard_project_setup()` gives the installed `jpeg-archiver` a RUNPATH `$ORIGIN:$ORIGIN/../lib` (also in the DEB and RPM; namcap does not flag it). The loop took 7 rounds (the 7th with the user's consent).

- `packaging/arch/PKGBUILD` (AUR-style, `pkgname=jpeg-archiver`): `source` is the GitHub tarball of tag `v$pkgver`; `depends=(qt6-base libjpeg-turbo)`, `makedepends=(cmake ninja)`, `checkdepends=(gtest)`; plain CMake without Conan (`find_package` finds the system packages); `check()` runs ctest with `QT_QPA_PLATFORM=offscreen`; licenses via `install -Dm644` into `/usr/share/licenses/$pkgname/` (our install rules already do this: no duplicates); `.SRCINFO` generated with `makepkg --printsrcinfo`.
- Until a tag exists, checksums cannot be final: the CI job builds the package from the current checkout (a `source` override in the job) in an `archlinux:base-devel` container as a non-root user, runs `namcap` on the PKGBUILD and the package, installs it in a clean `archlinux:base` and runs the smoke test. The release procedure (step 6) says how to update `pkgver`, `sha256sums` and `.SRCINFO` after tagging.
- Rules: `docs/dev/build.md`, `packaging/AGENTS.md`.

### 6. Release workflow — done (4d9d7d6)

Done in 4d9d7d6; checked with `actionlint`, reviewed, and run once on the test tag `v0.1.0-test` (every job passed; the draft pre-release had the 7 assets plus `SHA256SUMS`, which `sha256sum -c` confirmed; the draft and the tag were deleted afterwards, and `gh release delete --cleanup-tag` also removed the local tag). The branch was then split into five pull requests for review (the generated and verbatim files of steps 3 and 4 in 5df226c). Added with the user beyond the step text: tags `v<version>-<suffix>` are accepted and make a draft pre-release (so the plan's `v0.0.0-test`, which fails the version check, became `vX.Y.Z-test`); the trigger filter is `v[0-9]*`; the workflow does not check that the tag is on `main` (the tagger's duty, documented); the `release` job refuses an existing release of the tag and checks through the API that the tag has not moved (`actions/checkout` rewrites the local tag); the PKGBUILD checksum is filled in after publishing in the `dev` checkout, verified with `makepkg --verifysource` through the container command of `docs/dev/release.md`, and goes to `dev` by a pull request; pre-releases never touch the PKGBUILD or the AUR. Found and left out: the comment "No tag exists yet" in the `arch` job of `package.yml` is stale when `release.yml` calls it (behaviour correct; `package.yml` unchanged by decision); `build-local.sh` and "The Arch package" still show `makepkg --printsrcinfo` in the PKGBUILD directory (Arch host only) without pointing to the container command. The loop took 8 rounds (7 and 8 with the user's consent).

- `.github/workflows/release.yml` on `push` of tags `v*`: checks that the tag equals `v` + the `project()` version (fails otherwise); calls the package jobs of `package.yml` through `workflow_call`; collects the artifacts, writes `SHA256SUMS`, attaches everything plus the source tarball to a GitHub release (`gh release create`, as a draft so a person publishes it). `permissions: contents: write` only on the release job; actions pinned to SHAs.
- `docs/dev/release.md`: the release procedure (bump the version in `CMakeLists.txt` in a PR to `dev`, merge to `main`, tag `vX.Y.Z`, review and publish the draft release, update `PKGBUILD` `pkgver`/`sha256sums`/`.SRCINFO` and push to the AUR).
- Check: `actionlint`; the workflow run on a test tag in a fork or a `vX.Y.Z-test` tag (the `project()` version plus a suffix) deleted afterwards (ask the user before pushing any tag).
- Rules: `AGENTS.md` lists `docs/dev/release.md`; `docs/dev/build.md` CI section describes `package.yml` and `release.yml`.

When step 6 is done, every checkbox of #14 is covered; close the issue with the release.
