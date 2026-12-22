## What and why

<!-- What does this change do, and why is it needed? Link the issue if there is one: "Fixes #123". -->

## How it was checked

<!-- For example: built on Linux/Windows, ran jpeg-archiver-cli on sample files, checked the GUI on a folder. -->

## Checklist

- [ ] The target branch is right: `dev` for normal work, `main` only for releases and hotfixes
- [ ] If `jpeg_recompress()` changed, its return contract still holds (quality, `0` for an already processed file, size 0 for a skip)
- [ ] Every new allocation is freed on all paths, including the paths taken when libjpeg throws
