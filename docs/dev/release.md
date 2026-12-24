# Releasing

A release is a tag `vX.Y.Z` on `main`; the workflow does not check the branch (a test pre-release tag may sit on any branch), so the person tagging must tag `main`. `.github/workflows/release.yml` builds every package from it and makes a draft GitHub release; a person publishes it. Workflow details: "CI" in `docs/dev/build.md`.

## Procedure

1. **Version bump** (a pull request to `dev`): change `VERSION` in the `project()` call of `CMakeLists.txt` and, in the same change, `pkgver` in `packaging/arch/PKGBUILD` (`pkgrel=1`) with `sha256sums=('SKIP')`, and regenerate `packaging/arch/.SRCINFO` with the container command below (with `VERIFY` unset). The `arch` job fails when `pkgver` differs from `project()` or `.SRCINFO` is stale.
2. **Merge** `dev` into `main` (a pull request); wait for its checks.
3. **Tag** the merge commit on `main` and push the tag:

   ```sh
   git tag -a vX.Y.Z -m "jpeg-archiver X.Y.Z" <commit>
   git push origin vX.Y.Z
   ```

4. **Review and publish the draft** (Releases on GitHub): the assets (DEB, RPM, Windows ZIP and installer, `.run`, Arch package, source tarball `jpeg-archiver-X.Y.Z.tar.gz`, `SHA256SUMS`), the checksums (`sha256sum -c --ignore-missing SHA256SUMS` checks a single downloaded file) and the generated notes; edit the notes, then publish. Only a final `vX.Y.Z` tag goes on to step 5; a pre-release (`vX.Y.Z-<suffix>`) is only reviewed and published (or deleted), with no PKGBUILD or AUR change. If the review finds a problem, delete the draft and the tag (as in "Test tags"), fix it through the normal pull request flow and tag again. Generated notes start from the previous published release: if a pre-release was published, edit the notes or on the draft's page pick "Previous tag" and "Generate release notes". When publishing a non-pre-release that is older than the current latest (a patch `v0.1.1` after `v0.2.0`), clear "Set as the latest release".
5. **After publishing** (the final tag only), in the `dev` checkout that the pull request is based on: put the sha256 of GitHub's tag tarball (what `source` downloads; not the `git archive` asset, whose gzip stream can differ) into `sha256sums` of `packaging/arch/PKGBUILD` by hand, with the tarball kept outside the checkout:

   ```sh
   d=$(mktemp -d)
   curl -fsSL -o "$d/vX.Y.Z.tar.gz" https://github.com/comargo/jpeg-archiver/archive/refs/tags/vX.Y.Z.tar.gz
   sha256sum "$d/vX.Y.Z.tar.gz"
   ```

   Run the container command below with `VERIFY=1` as a prefix of the `podman run` line (`VERIFY=1 podman run ...`; a separate line would not export it) and confirm that `sha256 verified` is printed (CI always builds with `--skipchecksums`, so `makepkg --verifysource` is the only check of the hash), commit `PKGBUILD` and `.SRCINFO` through a pull request to `dev` (it reaches `main` with the next merge, so the branches do not diverge), then push both to the AUR repository (`ssh://aur@aur.archlinux.org/jpeg-archiver.git`, `PKGBUILD` and `.SRCINFO` at its top level). Nothing else changes in that pull request (the next bump resets `sha256sums`).

## Regenerating .SRCINFO (steps 1 and 5)

`makepkg` refuses root and the checkout is mounted read-only (see "The Arch package" in `docs/dev/build.md`), so the container works on a copy and hands `.SRCINFO` back through a writable scratch mount. From the checkout root:

```sh
out=$(mktemp -d)
podman run --rm -e VERIFY -v "$PWD":/src:ro -v "$out":/out archlinux:base-devel bash -ec '
  useradd -m builder
  install -o builder -m 644 /src/packaging/arch/PKGBUILD /home/builder/PKGBUILD
  runuser -u builder -- bash -ec "cd ~ && { [ -z \"\$VERIFY\" ] || { makepkg --verifysource && echo \"sha256 verified\"; }; } && makepkg --printsrcinfo > .SRCINFO"
  cp /home/builder/.SRCINFO /out/'
cp "$out/.SRCINFO" packaging/arch/.SRCINFO
```

## What release.yml does

On a pushed tag `v[0-9]*`:

- `check` reads the version from the `project()` call and accepts `vX.Y.Z` (a release) or `vX.Y.Z-<suffix>` (a pre-release; the suffix is dot-separated identifiers of `[0-9A-Za-z-]`, e.g. `rc.1`). Anything else fails with an `::error::` that names the expected tag. When it fails, nothing was released: delete the tag (`git push --delete origin <tag>` and `git tag -d <tag>`), fix the version (or tag name) and tag again.
- `package` runs every job of `package.yml` (build, install and smoke test on clean systems).
- `release` (the only job with `contents: write`) downloads the `jpeg-archiver-*` artifacts, checks that each package kind is there exactly once with the project version in its name, makes the source tarball with `git archive` of the commit that started the run (`jpeg-archiver-<tag without v>.tar.gz`), writes `SHA256SUMS` (all assets, sorted by name), refuses to go on when a release of the tag already exists, checks through the API that the tag still points to that commit (last, right before the release is made) and creates the draft (`--prerelease` for a pre-release) with generated notes.

Package file names carry the `project()` version without the suffix, so for `vX.Y.Z-rc.1` the packages are `...X.Y.Z...` and only the tarball and the release are `X.Y.Z-rc.1`.

## Repository setup (once)

In the repository settings add a tag ruleset for `v*`: only admins may create the tags, and updates and deletions are blocked. This closes both a tag on a non-`main` commit that runs a modified `release.yml` with `contents: write` and a tag moved between the SHA check and `gh release create`. Test tags (`vX.Y.Z-test`) match `v*` too, so an admin has to delete them.

## Test tags

To try the workflow, push `vX.Y.Z-test` (the version of `project()` plus a suffix): it makes a draft pre-release. Delete the draft and the tag afterwards:

```sh
gh release delete vX.Y.Z-test --cleanup-tag --yes   # the draft and the remote tag
git tag -d vX.Y.Z-test                               # the local tag
```

(Without a release: `git push --delete origin vX.Y.Z-test`.) A failed `gh release create` (an upload failure, say) can leave a partial draft: delete it (`gh release delete <tag>`, keeping the tag) before "Re-run failed jobs", or the rerun stops at "a release already exists".
