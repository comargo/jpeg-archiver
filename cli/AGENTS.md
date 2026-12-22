# cli (`jpeg-archiver-cli`)

A one-file C++23 driver (`main.cpp`) on top of the batch layer (`batch/`): `jpeg-archiver-cli <input> <output> [attempts]`. `<input>` and `<output>` are files, or directories processed recursively (`batch::scan`). It starts from the default `core::Options`, sets `BatchOptions::overwrite` (an existing output is replaced) and overrides only `attempts`: the whole argument must parse as a positive `int` (`std::from_chars`), anything else keeps the default.

- One line per scan error (`ERR  <path> <message>`) and then, per file, `batch::processFile` followed by one status line to stderr. The output is written before the line, so `DONE`/`COPY` always means the file was written: `DONE` (with quality, sizes and ratio; `q=` is parsed by the tests), `COPY` (`Status::Copied`: the input written unchanged) or `ERR` (`Status::Failed`: nothing written; this includes a corrupt input).
- The exit code is 1 if any line was `ERR`, otherwise 0 (also for a directory with no JPEGs). A status line that cannot be formatted is replaced by a short `ERR` line and the remaining files are still processed.
- Missing output directories are created.
- The tests in `tests/cli_test.cpp` run it as a black box; keep the status words, the `<status> <path>` prefix and the `q=` format.
