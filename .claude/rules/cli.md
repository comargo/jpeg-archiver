---
paths:
  - "jpeg-archiver-cli/**"
---

# jpeg-archiver-cli

A one-file C11 driver: `jpeg-archiver-cli <input> <output> [attempts]`. It starts from `jr_default_config()` and overrides only `attempts`.

- It writes one status line per file to stderr: `DONE` (with quality, sizes and ratio), `COPY` (quality 0, the input was copied), `SKIP` (empty output) or `ERR`.
- It is plain C, so it cannot catch the C++ exceptions the library throws on corrupt input (see `.claude/rules/jpeg-recompress.md`).
- `getopt/` is a shim built only on Windows. On other platforms the system `<getopt.h>` is used.
