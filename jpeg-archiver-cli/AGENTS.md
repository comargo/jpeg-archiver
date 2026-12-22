# jpeg-archiver-cli

A one-file C++23 driver (`main.cpp`) on top of the core API: `jpeg-archiver-cli <input> <output> [attempts]`. It starts from the default `core::Options` and overrides only `attempts`: the whole argument must parse as a positive `int` (`std::from_chars`), anything else keeps the default.

- It writes the output first and then one status line to stderr, so `DONE`/`COPY` always means the file was written: `DONE` (with quality, sizes and ratio; `q=` is parsed by the tests), `COPY` (any outcome other than `Recompressed`: the input is written to the output unchanged) or `ERR` (cannot read or write the file, or `core::Error`).
- The exit code is 1 after `ERR` and 0 otherwise.
- The tests in `tests/cli_test.cpp` run it as a black box; keep the status words and the `q=` format.
