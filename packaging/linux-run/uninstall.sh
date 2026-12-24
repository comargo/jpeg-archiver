#!/bin/sh
# Removes an installation of jpeg-archiver made by the .run installer. The prefix
# is the directory of this script; its manifest .install-manifest lists what the
# installer made outside it:
#
# - each link and the desktop file, removed only while it still is exactly what
#   the installer wrote (a link to <prefix>/bin/<name>; a regular file equal to
#   <prefix>/share/applications/<desktop file>); anything else there is left
#   alone and reported;
# - the directories the installer created, removed only if they are empty.
#
# Then the prefix goes, as a whole: the installer always creates it. The
# manifest and this script are removed after everything else that can fail, so
# that a run that failed can be repeated; only the empty directories of the
# manifest (the prefix's parents) are removed after them. See "Packages" in
# docs/dev/build.md.
#
#   <prefix>/uninstall.sh [--quiet]

set -u

die() {
    echo "jpeg-archiver uninstaller: error: $*" >&2
    exit 1
}

quiet=
[ "${1:-}" = --quiet ] && quiet=1

prefix=$(cd "$(dirname -- "$0")" && pwd -P) || die "cannot find the installation directory"
manifest=$prefix/.install-manifest
magic="jpeg-archiver-install-manifest 2"
desktop_id=ru.pp.tower.jpeg-archiver.desktop
ref_desktop=$prefix/share/applications/$desktop_id

[ -f "$manifest" ] && [ ! -L "$manifest" ] && [ "$(head -n 1 "$manifest")" = "$magic" ] ||
    die "$manifest is missing or not a manifest of this installer; nothing was removed"
# The same rule as the installer's: never a system directory or the home directory.
home_phys=
[ -z "${HOME:-}" ] || home_phys=$(cd -P -- "$HOME" 2>/dev/null && pwd) || home_phys=
case $prefix in
*[!A-Za-z0-9._/+-]*) die "refusing the directory '$prefix'" ;;
esac
for protected in / /bin /boot /dev /etc /home /lib /lib32 /lib64 /media /mnt /opt /proc /root /run \
    /sbin /srv /sys /tmp /usr /var "${HOME:-/}" "${HOME:-}/.local" "$home_phys" "$home_phys/.local"; do
    [ -n "$protected" ] || continue
    case $protected/ in
    "$prefix"/*) die "refusing the directory '$prefix'" ;;
    esac
done

# The prefix is removed last; if that could not happen, nothing is removed
# (without the manifest and this script a run could not be repeated).
[ -w "$(dirname -- "$prefix")" ] ||
    die "the directory $(dirname -- "$prefix") is not writable, so $prefix cannot be removed; nothing was removed"

failed=
fail() {
    echo "jpeg-archiver uninstaller: error: $*" >&2
    failed=1
}
# same <file> <file>: whether the contents are equal, byte for byte, with od
# (POSIX, coreutils; cmp is in diffutils). Status 2: a file cannot be read.
same() {
    s_a=$(od -An -v -tx1 -- "$1") || return 2
    s_b=$(od -An -v -tx1 -- "$2") || return 2
    [ "$s_a" = "$s_b" ]
}
keep() {
    echo "jpeg-archiver uninstaller: not removing $1: $2" >&2
}

dirs=
tab=$(printf '\t')
while IFS= read -r line; do
    path=${line#*"$tab"}
    case $line in
    link"$tab"/*/jpeg-archiver | link"$tab"/*/jpeg-archiver-cli)
        if [ -L "$path" ]; then
            if [ "$(readlink "$path")" = "$prefix/bin/${path##*/}" ]; then
                rm -f -- "$path" || fail "cannot remove $path"
            else
                keep "$path" "it no longer points into $prefix"
            fi
        elif [ -e "$path" ]; then
            keep "$path" "it is not the link the installer made"
        fi
        ;;
    file"$tab"/*/"$desktop_id")
        if [ -L "$path" ] || { [ -e "$path" ] && [ ! -f "$path" ]; }; then
            keep "$path" "it is not the desktop file the installer wrote"
        elif [ -f "$path" ] && [ ! -f "$ref_desktop" ]; then
            keep "$path" "$ref_desktop, the copy to compare it with, is missing"
        elif [ -f "$path" ]; then
            same "$path" "$ref_desktop"
            case $? in
            0) rm -f -- "$path" || fail "cannot remove $path" ;;
            1) keep "$path" "it differs from the desktop file the installer wrote" ;;
            *) fail "cannot compare $path with $ref_desktop" ;;
            esac
        fi
        ;;
    dir"$tab"/*) dirs="$path
$dirs" ;; # innermost first
    esac
done <"$manifest"

# A failure outside the prefix stops here: the prefix (with the reference copy
# of the desktop file) stays, so that a second run can do the rest.
if [ -n "$failed" ]; then
    echo "jpeg-archiver uninstaller: nothing in $prefix was removed; fix the errors above and run $prefix/uninstall.sh again" >&2
    exit 1
fi

# The prefix: everything but the manifest and this script, then those two.
for e in "$prefix"/* "$prefix"/.[!.]* "$prefix"/..?*; do
    [ -e "$e" ] || [ -L "$e" ] || continue
    case ${e##*/} in
    .install-manifest | uninstall.sh) continue ;;
    esac
    rm -rf -- "$e" || fail "cannot remove $e"
done
if [ -n "$failed" ]; then
    echo "jpeg-archiver uninstaller: not everything was removed; fix the errors above and run $prefix/uninstall.sh again" >&2
    exit 1
fi
{ rm -f -- "$manifest" "$prefix/uninstall.sh" && rmdir -- "$prefix"; } ||
    die "cannot remove $prefix; remove it by hand: rm -rf -- '$prefix'"

# The directories the installer created, if nothing else is in them now.
printf '%s' "$dirs" | while IFS= read -r d; do
    [ -n "$d" ] && [ -d "$d" ] && [ ! -L "$d" ] && rmdir -- "$d" 2>/dev/null
done

[ -n "$quiet" ] || echo "jpeg-archiver was removed from $prefix"
exit 0
# The installer recognises this file by its last line: keep it last.
# end of the jpeg-archiver uninstaller
