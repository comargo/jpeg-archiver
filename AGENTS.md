# AGENTS.md

Instructions for AI coding agents working in this repository.

## Project

A GUI (and minimal CLI) front-end that recompresses JPEGs to the lowest quality that still meets a perceptual-similarity target. It re-implements the `jpeg-recompress` algorithm from the jpeg-archive project as an in-process library on top of libjpeg-turbo.

CMake targets, configured from the top-level `CMakeLists.txt`:

- `core/`: the recompression library `jpeg-archiver-core` (C++23, no Qt, no file access). Public API: `recompress()` in `recompressor.h`.
- `batch/`: the file layer `jpeg-archiver-batch` (C++23, `std::filesystem`, no Qt): `scan()` builds input → output jobs from a file or a directory tree, `processFile()` reads, recompresses and writes one file.
- `cli/`: the executable `jpeg-archiver-cli`, a one-file C++23 driver on top of `batch/`.
- `gui/`: a Qt 6 / C++23 dialog on top of `batch/`, as the static library `jpeg-archiver-gui-lib` plus the executable `jpeg-archiver`.
- `packaging/`: the application icon (SVG, generated PNGs and `.ico`), the Linux `.desktop` file, the CPack settings for the DEB and RPM (`CPack.cmake`, `deb/`), the Windows ZIP and NSIS installer (`cpack-generator.cmake`, `cmake/DeployQt.cmake`), the generic Linux `.run` (`linux-run/`), the Arch package (`arch/`: `PKGBUILD`, `.SRCINFO`, `build-local.sh`) and the smoke test of an installed package (`smoke-test.sh`); the CI workflows are `.github/workflows/package.yml` (the packages) and `release.yml` (the draft release, calls `package.yml`); install rules are in `cli/CMakeLists.txt`, `gui/CMakeLists.txt` and `cmake/InstallExtras.cmake` (and, with `JPEG_ARCHIVER_DEPLOY_QT`, `cmake/DeployQt.cmake`); see "Installing" and "Packages" in `docs/dev/build.md`.
- `third_party/iqa/`: the vendored image-quality library (C), used by `core/` for SSIM and MS-SSIM. Do not change its code.
- `tests/`: GoogleTest suites `core_tests` (the core API), `batch_tests` (the batch layer), `cli_tests` (the CLI as a black box) and `gui_tests` (the GUI, with `BUILD_GUI`).

Dependencies: `cli/` (`jpeg-archiver-cli`) → `batch` → `core` → `iqa`, libjpeg. `gui/` (`jpeg-archiver-gui-lib`, `jpeg-archiver`) → `batch` → `core`, plus Qt 6.

## Essentials

Build and test from the top-level directory (details, packages and CI: `docs/dev/build.md`; read it before changing the build, the packaging or CI):

```sh
conan install . --build=missing -s build_type=Debug
cmake --preset conan-debug && cmake --build --preset conan-debug
ctest --preset conan-debug --output-on-failure
```

- `conan` may not be on `PATH`: check `conan --version`; if it is missing, ask before installing it (a virtualenv in the scratchpad, with `CONAN_HOME` there too; a new `CONAN_HOME` has no default profile, so run `conan profile detect` before `conan install`).
- Check a change with `scripts/check.sh` (formatting, a build with sanitizers, tests, clang-tidy, clazy, a build without the GUI). It currently reports 2 compiler warnings, both in `third_party/iqa/`; a change must not add new ones.
- Every fixed bug gets a test. The quality reference values in the tests depend on the libjpeg encoder: when one moves, find out why instead of updating it.

## Where the instructions live

- `docs/dev/build.md`: building, dependencies and checking a change. Read it before building or checking a change.
- `core/AGENTS.md`: the library's modules, algorithm, return contract and error handling. Read it before working in `core/`.
- `batch/AGENTS.md`: the scanner and the file processor. Read it before working in `batch/`.
- `cli/AGENTS.md`: read it before working in `cli/`.
- `gui/AGENTS.md`: read it before working in `gui/`.
- `packaging/AGENTS.md`: the packages (CPack, the smoke test, lintian notes). Read it before working in `packaging/` or `.github/workflows/package.yml`.
- `docs/dev/release.md`: the release procedure (version bump, tag, the draft release made by `release.yml`, the AUR update). Read it before releasing or changing `release.yml`.
- `docs/dev/plan-step.md`: the fixed stages for one step of a multi-step plan, and its roles: the main session orchestrates, an implementer, a verifier and a reviewer do the work.
- `docs/dev/review-jpeg-recompress.md`: the review checklist for `core/`, `batch/` and the front ends (the file keeps its old name).
- `scripts/check.sh`: runs the checks of "Checking a change" in `docs/dev/build.md` with short output.
- `scripts/lint.sh`: formatting (`.clang-format`), clang-tidy (`.clang-tidy`) and clazy; see "Formatting and static analysis" in `docs/dev/build.md`.

Put a new module-specific instruction in that module's `AGENTS.md`, not here. A module that gets its first `AGENTS.md` also needs a `CLAUDE.md` next to it containing only `@AGENTS.md`; without it Claude Code does not read the module's instructions.

Claude Code reads these files through `CLAUDE.md` wrappers that import them. `.claude/skills/plan-step/` wraps `docs/dev/plan-step.md`; the subagents in `.claude/agents/` are its roles and set each role's model: `implementer` (sonnet), `verifier` (haiku) and `jpeg-recompress-reviewer` (opus, wraps the review checklist). `.claude/settings.json` holds shared permissions; personal overrides go in `.claude/settings.local.json`, which git ignores.

## Code style

- Format C++ with clang-format 23 (`scripts/lint.sh format-fix`); do not reformat code by hand against it.
- New code passes clang-tidy and clazy without findings. Fix a finding rather than suppressing it; suppress only where the code is right as it is, with `// NOLINT(<check>): <reason>` or `// clazy:exclude=<check>`.
- A commit that only reformats code goes into `.git-blame-ignore-revs`.

## Working through a plan

Carry out a multi-step plan one step per session, following `docs/dev/plan-step.md` (in Claude Code: the `/plan-step <plan-file> [step]` skill):

- Do only the current step in this session; do not start the next one.
- Follow the stages in order, and stop where they say to wait for the user.
- When the step is done and all its checks have passed (stage 9), suggest the next one as a new session. Do not continue in the current session, even if the user agrees to the next step.
