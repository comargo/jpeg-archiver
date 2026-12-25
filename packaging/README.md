# Packaging notes

## lintian (DEB)

The DEB is checked with `lintian --fail-on error,warning` in `.github/workflows/package.yml` (Ubuntu 24.04's lintian). Two tags are suppressed there, for these reasons:

- `embedded-library libjpeg` (error): libjpeg-turbo is linked statically on purpose, from the Conan package, so the version is the same in every package and the build does not depend on the distribution's libjpeg (the quality values the tests check depend on the encoder). Its licenses are shipped (`share/licenses/jpeg-archiver/libjpeg-turbo/`, and the DEP-5 `copyright`).
- `no-manual-page` (warning, for both programs): the project has no man pages yet. Adding them removes the suppression.

Everything else is clean, including the `copyright` file (DEP-5) and `changelog.gz`. The changelog is generated at package time, one entry that points to the GitHub releases: the project keeps no Debian changelog.

## RPM

No rpmlint run yet. The license field is `MIT AND BSD-3-Clause AND IJG AND Zlib AND CC-BY-3.0`: our code (MIT), IQA (BSD-3-Clause), the statically linked libjpeg-turbo (IJG, BSD-3-Clause, Zlib) and the toolbar icons (Fugue Icons, CC-BY-3.0).

## namcap (Arch)

The `arch` job runs `namcap` on `packaging/arch/PKGBUILD` and on the package and fails on any `E:` or `W:` line: nothing remains. The `-debug` package that makepkg also makes is neither checked nor uploaded. `glibc`, `libgcc` and `libstdc++` are listed in `depends` because namcap asks for them.
