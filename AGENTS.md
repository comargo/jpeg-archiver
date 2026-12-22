# AGENTS.md

Instructions for AI coding agents working in this repository.

## Project

A GUI (and minimal CLI) front-end that recompresses JPEGs to the lowest quality that still meets a perceptual-similarity target. It re-implements the `jpeg-recompress` algorithm from the jpeg-archive project as an in-process library on top of libjpeg-turbo.

CMake targets, configured from the top-level `CMakeLists.txt`:

- `core/`: the recompression library `jpeg-archiver-core` (C++23, no Qt, no file access). Public API: `recompress()` in `recompressor.h`.
- `batch/`: the file layer `jpeg-archiver-batch` (C++23, `std::filesystem`, no Qt): `scan()` builds input → output jobs from a file or a directory tree, `processFile()` reads, recompresses and writes one file.
- `jpeg-archiver-cli/`: a one-file C++23 driver on top of `batch/`.
- `jpeg-archiver-gui/`: a Qt 6 / C++23 dialog on top of `batch/`, as the static library `jpeg-archiver-gui-lib` plus the executable `jpeg-archiver`.
- `third_party/iqa/`: the vendored image-quality library (C), used by `core/` for SSIM and MS-SSIM. Do not change its code.
- `tests/`: GoogleTest suites `core_tests` (the core API), `batch_tests` (the batch layer), `cli_tests` (the CLI as a black box) and `gui_tests` (the GUI, with `BUILD_GUI`).

Dependencies: `jpeg-archiver-cli` → `batch` → `core` → `iqa`, libjpeg. `jpeg-archiver-gui` → `batch` → `core`, plus Qt 6.

## Where the instructions live

- `docs/dev/build.md`: building, dependencies and checking a change. Read it before building or checking a change.
- `core/AGENTS.md`: the library's modules, algorithm, return contract and error handling. Read it before working in `core/`.
- `batch/AGENTS.md`: the scanner and the file processor. Read it before working in `batch/`.
- `jpeg-archiver-cli/AGENTS.md`: read it before working in `jpeg-archiver-cli/`.
- `jpeg-archiver-gui/AGENTS.md`: read it before working in `jpeg-archiver-gui/`.
- `docs/dev/plan-step.md`: the fixed stages for one step of a multi-step plan, and its roles: the main session orchestrates, an implementer, a verifier and a reviewer do the work.
- `docs/dev/review-jpeg-recompress.md`: the review checklist for `core/`, `batch/` and the front ends (the file keeps its old name).
- `scripts/check.sh`: runs the checks of "Checking a change" in `docs/dev/build.md` with short output.

Put a new module-specific instruction in that module's `AGENTS.md`, not here. A module that gets its first `AGENTS.md` also needs a `CLAUDE.md` next to it containing only `@AGENTS.md`; without it Claude Code does not read the module's instructions.

Claude Code reads these files through `CLAUDE.md` wrappers that import them. `.claude/skills/plan-step/` wraps `docs/dev/plan-step.md`; the subagents in `.claude/agents/` are its roles and set each role's model: `implementer` (sonnet), `verifier` (haiku) and `jpeg-recompress-reviewer` (opus, wraps the review checklist). `.claude/settings.json` holds shared permissions; personal overrides go in `.claude/settings.local.json`, which git ignores.

## Working through a plan

Carry out a multi-step plan one step per session, following `docs/dev/plan-step.md` (in Claude Code: the `/plan-step <plan-file> [step]` skill):

- Do only the current step in this session; do not start the next one.
- Follow the stages in order, and stop where they say to wait for the user.
- When the step is done and all its checks have passed (stage 9), suggest the next one as a new session. Do not continue in the current session, even if the user agrees to the next step.
