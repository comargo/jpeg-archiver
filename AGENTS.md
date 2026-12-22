# AGENTS.md

Instructions for AI coding agents working in this repository.

## Project

A GUI (and minimal CLI) front-end that recompresses JPEGs to the lowest quality that still meets a perceptual-similarity target. It re-implements the `jpeg-recompress` algorithm from the jpeg-archive project as an in-process library on top of libjpeg-turbo.

Three CMake targets, configured from the top-level `CMakeLists.txt`:

- `jpeg-recompress/`: the recompression library. Its public API is C; the implementation is C++.
- `jpeg-archiver-cli/`: a one-file C11 driver.
- `jpeg-archiver-gui/`: a Qt 6 / C++17 dialog. The executable target is `jpeg-archiver`.

## Where the instructions live

- `docs/dev/build.md`: building, dependencies and checking a change. Read it before building or checking a change.
- `jpeg-recompress/AGENTS.md`: the library's algorithm, return contract and error handling. Read it before working in `jpeg-recompress/`.
- `jpeg-archiver-cli/AGENTS.md`: read it before working in `jpeg-archiver-cli/`.
- `jpeg-archiver-gui/AGENTS.md`: read it before working in `jpeg-archiver-gui/`.
- `docs/dev/plan-step.md`: the fixed stages for one step of a multi-step plan, and its roles: the main session orchestrates, an implementer, a verifier and a reviewer do the work.
- `docs/dev/review-jpeg-recompress.md`: the review checklist for the library and its callers.
- `scripts/check.sh`: runs the checks of "Checking a change" in `docs/dev/build.md` with short output.

Put a new module-specific instruction in that module's `AGENTS.md`, not here. A module that gets its first `AGENTS.md` also needs a `CLAUDE.md` next to it containing only `@AGENTS.md`; without it Claude Code does not read the module's instructions.

Claude Code reads these files through `CLAUDE.md` wrappers that import them. `.claude/skills/plan-step/` wraps `docs/dev/plan-step.md`; the subagents in `.claude/agents/` are its roles and set each role's model: `implementer` (sonnet), `verifier` (haiku) and `jpeg-recompress-reviewer` (opus, wraps the review checklist). `.claude/settings.json` holds shared permissions; personal overrides go in `.claude/settings.local.json`, which git ignores.

## Working through a plan

Carry out a multi-step plan one step per session, following `docs/dev/plan-step.md` (in Claude Code: the `/plan-step <plan-file> [step]` skill):

- Do only the current step in this session; do not start the next one.
- Follow the stages in order, and stop where they say to wait for the user.
- When the step is done and all its checks have passed (stage 10), suggest the next one as a new session. Do not continue in the current session, even if the user agrees to the next step.
