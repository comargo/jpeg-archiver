## What and why

<!-- What does this change do, and why is it needed? Link the issue if there is one: "Fixes #123". -->

## How it was checked

<!-- For example: built on Linux/Windows, ran jpeg-archiver-cli on sample files, checked the GUI on a folder. -->

## Checklist

- [ ] The target branch is right: `dev` for normal work, `main` only for releases and hotfixes
- [ ] If `core::recompress()` changed, its contract still holds: no exception escapes, `quality` and `data` only for `Recompressed` (and smaller than the input), errors as `core::Error`
- [ ] The chosen quality for the golden images in `tests/cli_test.cpp` is unchanged, unless the change is meant to move it
- [ ] Every fixed bug has a test
