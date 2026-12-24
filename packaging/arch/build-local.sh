#!/usr/bin/env bash
# Builds the Arch package from the current checkout, without a tag: used by the
# `arch` job of .github/workflows/package.yml and by the local checks in
# docs/dev/build.md, so that the two do not diverge.
#
#   packaging/arch/build-local.sh <work dir> [<makepkg option>...]
#
# <work dir> must not overlap the checkout (not inside it, not a parent of it,
# not the same: makepkg deletes and writes there). Must not run as root
# (makepkg refuses). The dependencies must be installed (makepkg is run
# without -s). Copies the PKGBUILD to <work dir>, packs the files of the
# checkout (tracked and untracked, not ignored) as the tarball the PKGBUILD
# names in `source` and runs `makepkg -f -C --skipchecksums` (-f -C: a second
# run in the same directory rebuilds from a clean src/), so nothing is
# downloaded. Fails if the pkgver of the PKGBUILD differs from the version of
# project() in CMakeLists.txt or if .SRCINFO is not what `makepkg
# --printsrcinfo` makes of the PKGBUILD. The package is left in <work dir>
# (with the default makepkg.conf, as in the containers: PKGDEST, BUILDDIR and
# PKGEXT there change that).

set -euo pipefail

[[ $# -ge 1 ]] || {
    echo "usage: $0 <work dir> [<makepkg option>...]" >&2
    exit 2
}
work=$1
shift

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
root=$(cd "$here/../.." && pwd)

pkgver=$(sed -n 's/^pkgver=//p' "$here/PKGBUILD")
cmake_ver=$(sed -n '/^project(/,/)/{s/^[[:space:]]*VERSION[[:space:]]\{1,\}\([0-9][0-9.]*\).*/\1/p}' "$root/CMakeLists.txt")
[[ -n $pkgver && -n $cmake_ver ]] || {
    echo "FAIL: cannot read pkgver ('$pkgver') or the project() version ('$cmake_ver')" >&2
    exit 1
}
[[ $pkgver == "$cmake_ver" ]] || {
    echo "FAIL: pkgver $pkgver in packaging/arch/PKGBUILD differs from the project() version $cmake_ver" >&2
    exit 1
}

# The files come from git: a checkout without a usable .git cannot be packed.
git -c safe.directory='*' -C "$root" rev-parse --is-inside-work-tree >/dev/null || {
    echo "FAIL: $root is not a git checkout (git ls-files lists the files to pack)" >&2
    exit 1
}

# A work dir inside the checkout would be packed into the next tarball; makepkg
# deletes and writes in the work dir, which must not contain the checkout either.
work=$(realpath -m -- "$work")
root=$(cd "$root" && pwd -P)
# With a trailing slash on both ("/" stays "/"), overlap is a prefix either way.
work_slash=${work%/}/
root_slash=${root%/}/
if [[ $work_slash == "$root_slash"* || $root_slash == "$work_slash"* ]]; then
    echo "FAIL: the work dir $work overlaps the checkout $root (inside it, a parent of it or the same): use a separate directory" >&2
    exit 1
fi
mkdir -p "$work"

cp "$here/PKGBUILD" "$work/"
# The committed .SRCINFO must be what makepkg makes of the PKGBUILD (in the
# work dir: makepkg wants to write to the directory it runs in).
(cd "$work" && makepkg --printsrcinfo >.SRCINFO.new) || {
    echo "FAIL: 'makepkg --printsrcinfo' failed (see above)" >&2
    exit 1
}
diff -u "$here/.SRCINFO" "$work/.SRCINFO.new" || {
    echo "FAIL: packaging/arch/.SRCINFO is out of date: run 'makepkg --printsrcinfo > .SRCINFO' in packaging/arch/ (above: committed vs. generated)" >&2
    exit 1
}
rm "$work/.SRCINFO.new"
# The name of the first source entry, before "::".
tarball="jpeg-archiver-$pkgver.tar.gz"
# safe.directory: the checkout may belong to another user (a container job).
# --ignore-failed-read: a tracked file deleted in the working tree.
git -c safe.directory='*' -C "$root" ls-files -z --cached --others --exclude-standard |
    tar -C "$root" --null -T - --ignore-failed-read \
        --transform "s,^,jpeg-archiver-$pkgver/,S" -czf "$work/$tarball"

cd "$work"
makepkg -f -C --skipchecksums "$@"
