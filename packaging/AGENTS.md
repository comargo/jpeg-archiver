# packaging

Everything that turns the install tree into packages. How to build and check a package: "Packages" and "Installing" in `docs/dev/build.md`.

- `CPack.cmake`: the CPack settings, included last from the top-level `CMakeLists.txt`. Common (name, vendor, contact, version from `project()`, description, license, `CPACK_SOURCE_IGNORE_FILES` anchored to the source directory, stripping, directory permissions), DEB (`dpkg-shlibdeps` dependencies plus `qt6-qpa-plugins` (only with `BUILD_GUI`), which is loaded at run time and invisible to it, section `graphics`, `DEB-DEFAULT` file name) and RPM (automatic `Requires`, license expression, a one-entry `%changelog` generated at cpack time, `RPM-DEFAULT` file name, directories of other packages excluded from the file list). A new CPack generator gets its section here.
- `cpack-generator.cmake`: `CPACK_PROJECT_CONFIG_FILE`, run per generator; sets the install prefix `/usr` for DEB and RPM only and writes the RPM `%changelog` file (dated at cpack time, `SOURCE_DATE_EPOCH` honoured) (a global prefix would put the source tarball under `usr/`).
- `deb/add-docs.cmake`, `deb/copyright`: a CPack pre-build script that puts the DEP-5 `copyright` and a generated `changelog.gz` into `share/doc/jpeg-archiver/` of the DEB only, and sets explicit permissions on the staging tree (the result must not depend on umask or a setgid build directory). Licenses stay in `share/licenses/jpeg-archiver/` for every package (`cmake/InstallExtras.cmake`); when a license of a bundled component changes, update both that file and `deb/copyright` (statically linked libjpeg-turbo has its own stanza and license names, `BSD-3-clause~libjpeg-turbo` and `BSD-3-clause~iqa`: the two BSD texts differ).
- `smoke-test.sh <version> [<bin dir>]`: the smoke test of an installed package (version, `ldd`, recompression that must end in `DONE`, the GUI offscreen for 5 s). Shared by CI and the local checks; later packages reuse it. Keep it free of distribution-specific code; the caller installs the JPEG tool.
- `README.md`: the lintian tags that remain and why. Update it when a tag appears or disappears.
- `icons/`, `linux/`: the application icon and the `.desktop` file (see "Installing").

Rules:

- The RPM must not own directories of other packages (`/usr/share/applications`, `/usr/share/licenses`, `/usr/share/icons/hicolor/...`): add every new installed directory of a shared tree to `CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION`.
- A plain `cmake --install` must stay as "Installing" in `docs/dev/build.md` describes; package-only files go through CPack scripts.
- The CI jobs are in `.github/workflows/package.yml`: new package jobs go there (not in `build.yml`), as `workflow_call`-able jobs that upload an artifact named `jpeg-archiver-<kind>`; check the file with `actionlint`.
