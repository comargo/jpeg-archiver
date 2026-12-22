# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project

A GUI (and minimal CLI) front-end that recompresses JPEGs to the lowest quality that still meets a perceptual-similarity target. It re-implements the `jpeg-recompress` algorithm from the jpeg-archive project as an in-process library on top of libjpeg-turbo.

Three CMake targets, configured from the top-level `CMakeLists.txt`:

- `jpeg-recompress/`: the recompression library. Its public API is C; the implementation is C++.
- `jpeg-archiver-cli/`: a one-file C11 driver.
- `jpeg-archiver-gui/`: a Qt 6 / C++17 dialog. The executable target is `jpeg-archiver`.

## Where the instructions live

Detailed instructions are split into files under `.claude/`:

- `.claude/rules/build.md`: building, dependencies and checking a change. Always loaded.
- `.claude/rules/workflow.md`: carrying out a multi-step plan, one step per session, through `/plan-step`. Always loaded.
- `.claude/rules/jpeg-recompress.md`: the library's algorithm, return contract and error handling. Loaded when working in `jpeg-recompress/`.
- `.claude/rules/cli.md`: loaded when working in `jpeg-archiver-cli/`.
- `.claude/rules/gui.md`: loaded when working in `jpeg-archiver-gui/`.
- `.claude/skills/plan-step/`: the `/plan-step` skill, the fixed stages for one plan step.
- `.claude/agents/`: project subagents.
- `.claude/settings.json`: shared permissions. Personal overrides go in `.claude/settings.local.json`, which git ignores.

Put a new module-specific rule in the matching file under `.claude/rules/`, not here.
