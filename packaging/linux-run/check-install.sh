#!/usr/bin/env bash
# Checks the .run installer on a clean system: install into the default prefix of
# the current user (root: /opt/jpeg-archiver), smoke test, the links on PATH, the
# desktop file, installing over the installation, a prefix given as an argument,
# and one case or more for each invariant of the installer (packaging/AGENTS.md,
# "linux-run/"), each ending with the file tree as it was at the start. Used by the
# run-install job of .github/workflows/package.yml and by the local checks
# ("Packages" in docs/dev/build.md).
#
#   packaging/linux-run/check-install.sh <jpeg-archiver-...-linux-x86_64.run> <version>
#
# Needs diff, ImageMagick or cjpeg (smoke-test.sh), desktop-file-validate and, for
# the xcb platform plugin, xvfb-run (skipped without it). Run it in a clean
# environment (a fresh container or user): no installation of jpeg-archiver, no
# jpeg-archiver* in ~/.local/bin (root: /usr/local/bin) and XDG_DATA_HOME unset;
# the cases expect the default directories.

set -euo pipefail

[[ $# -eq 2 ]] || {
    echo "usage: $0 <.run file> <version>" >&2
    exit 2
}
run=$(realpath "$1")
version=$2
smoke=$(cd "$(dirname "$0")/.." && pwd)/smoke-test.sh

fail() {
    echo "FAIL: $*" >&2
    exit 1
}

if [[ $(id -u) -eq 0 ]]; then
    prefix=/opt/jpeg-archiver
    bin_dir=/usr/local/bin
    apps_dir=/usr/local/share/applications
    roots=(/opt /usr/local)
else
    prefix=$HOME/.local/opt/jpeg-archiver
    bin_dir=$HOME/.local/bin
    apps_dir=$HOME/.local/share/applications
    roots=("$HOME")
fi
desktop=$apps_dir/ru.pp.tower.jpeg-archiver.desktop

# ~/.cache: the font cache that Qt writes while the GUI runs.
snapshot() { find "${roots[@]}" -path "$HOME/.cache" -prune -o -printf '%p %y %l\n' | sort; }
work=$(mktemp -d)
trap 'rm -rf "${work:?}"' EXIT

before=$(snapshot)
assert_clean() {
    local after
    after=$(snapshot)
    [[ $after == "$before" ]] || fail "$1: files remain or are gone:
$(diff <(echo "$before") <(echo "$after") || true)"
    echo "ok: $1: nothing remains"
}

install_run() { # <what> [<prefix>]
    sh "$run" ${2:+-- "$2"} >"$work/install.log" 2>&1 || fail "$1: the installer failed: $(cat "$work/install.log")"
}

check_installed() { # <prefix>
    local p=$1
    for prog in jpeg-archiver jpeg-archiver-cli; do
        [[ -x $p/bin/$prog ]] || fail "$p/bin/$prog is missing"
        [[ -L $bin_dir/$prog && $(readlink "$bin_dir/$prog") == "$p/bin/$prog" ]] ||
            fail "$bin_dir/$prog is not a link to $p/bin/$prog"
    done
    [[ -x $p/uninstall.sh ]] || fail "no uninstall.sh"
    for f in LICENSE qt/LGPL-3.0.txt qt/NOTICE.md qt/THIRD-PARTY.md iqa/LICENSE libjpeg-turbo/LICENSE.md; do
        [[ -s $p/share/licenses/jpeg-archiver/$f ]] || fail "the license file $f is missing"
    done
    # The smoke test runs the real binaries: ldd of a link with an $ORIGIN
    # RUNPATH could print a false "not found".
    "$smoke" "$version" "$p/bin" || fail "smoke test"
    # The links on PATH.
    local found
    found=$(PATH=$bin_dir:$PATH command -v jpeg-archiver-cli)
    [[ $found == "$bin_dir/jpeg-archiver-cli" ]] || fail "jpeg-archiver-cli on PATH is '$found'"
    [[ $(PATH=$bin_dir:$PATH jpeg-archiver-cli --version) == "jpeg-archiver-cli $version" ]] ||
        fail "jpeg-archiver-cli --version through the link"
    QT_QPA_PLATFORM=offscreen "$bin_dir/jpeg-archiver" >"$work/gui.log" 2>&1 &
    local pid=$!
    sleep 3
    kill -0 "$pid" 2>/dev/null || fail "the GUI started through its link exited: $(cat "$work/gui.log")"
    kill "$pid"
    wait "$pid" 2>/dev/null || true
    echo "ok: the links in $bin_dir run"
    # The desktop file.
    command -v desktop-file-validate >/dev/null || fail "desktop-file-validate is not installed"
    desktop-file-validate "$desktop" || fail "desktop-file-validate"
    grep -qx "Exec=$p/bin/jpeg-archiver" "$desktop" || fail "Exec of the desktop file: $(grep '^Exec=' "$desktop")"
    grep -qx "Icon=$p/share/icons/hicolor/256x256/apps/jpeg-archiver.png" "$desktop" || fail "Icon of the desktop file"
    [[ -f $p/share/icons/hicolor/256x256/apps/jpeg-archiver.png ]] || fail "the icon is missing"
    echo "ok: the desktop file is valid"
    # The xcb platform plugin, the one that real desktops use.
    if command -v xvfb-run >/dev/null; then
        QT_QPA_PLATFORM=xcb xvfb-run -a "$p/bin/jpeg-archiver" >"$work/xcb.log" 2>&1 &
        pid=$!
        sleep 6
        kill -0 "$pid" 2>/dev/null || fail "the GUI on the xcb platform exited: $(cat "$work/xcb.log")"
        pkill -P "$pid" 2>/dev/null || true
        kill "$pid" 2>/dev/null || true
        wait "$pid" 2>/dev/null || true
        grep -qi "could not load the Qt platform plugin\|no Qt platform plugin could be initialized" "$work/xcb.log" &&
            fail "xcb: $(cat "$work/xcb.log")"
        echo "ok: the GUI runs on the xcb platform"
    else
        echo "skip: no xvfb-run, the xcb platform plugin is not tried"
    fi
}

echo "== install into $prefix"
install_run "install"
check_installed "$prefix"
echo "== install over the installation (through its uninstaller: a stray file goes)"
touch "$prefix/stray"
install_run "reinstall"
check_installed "$prefix"
[[ ! -e $prefix/stray ]] || fail "the reinstall did not remove the old installation"
"$prefix/uninstall.sh" >/dev/null || fail "uninstall.sh"
assert_clean "uninstall"

echo "== a prefix given as an argument"
custom=$work/custom/jpeg-archiver
install_run "install into a prefix" "$custom"
check_installed "$custom"
(cd "$work" && sh "$run" -- custom/jpeg-archiver >"$work/install.log" 2>&1) || fail "install over a relative prefix: $(cat "$work/install.log")"
check_installed "$custom"
"$custom/uninstall.sh" >/dev/null || fail "uninstall.sh of the custom prefix"
[[ ! -e $custom ]] || fail "$custom remains"
assert_clean "uninstall of the custom prefix"

echo "== symbolic links in the parents of the prefix and of the link directory"
mkdir -p "$work/real" "$work/realbin"
ln -s "$work/real" "$work/lnk"
linked_bin=
if [[ ! -e $bin_dir ]]; then
    # A user: ~/.local/bin does not exist yet; make it a link.
    mkdir -p "$(dirname "$bin_dir")"
    ln -s "$work/realbin" "$bin_dir"
    linked_bin=1
fi
for round in first second; do
    install_run "install through a link ($round)" "$work/lnk/p"
    check_installed "$work/real/p"
    "$work/lnk/p/uninstall.sh" >/dev/null || fail "uninstall.sh through a link ($round)"
    [[ ! -e $work/real/p ]] || fail "$work/real/p remains ($round)"
    [[ -z $(ls -A "$work/realbin") ]] || fail "links remain in the linked $bin_dir ($round): $(ls -A "$work/realbin")"
    ! compgen -G "$bin_dir/jpeg-archiver*" >/dev/null || fail "links remain in $bin_dir ($round)"
done
if [[ -n $linked_bin ]]; then
    rm "$bin_dir"
    d=$(dirname "$bin_dir")
    until grep -q "^$d d " <<<"$before"; do
        rmdir "$d"
        d=$(dirname "$d")
    done
fi
assert_clean "install and uninstall through symbolic links"

if [[ $(id -u) -ne 0 ]]; then
    echo "== a HOME with a trailing slash, XDG_DATA_HOME"
    HOME="$HOME/" install_run "install with a trailing slash in HOME"
    [[ -x $prefix/bin/jpeg-archiver ]] || fail "no installation with a trailing slash in HOME"
    "$prefix/uninstall.sh" >/dev/null || fail "uninstall.sh"
    assert_clean "uninstall (HOME with a trailing slash)"
    XDG_DATA_HOME="$work/xdg" install_run "install with XDG_DATA_HOME"
    [[ -f $work/xdg/applications/ru.pp.tower.jpeg-archiver.desktop ]] || fail "no desktop file in XDG_DATA_HOME"
    "$prefix/uninstall.sh" >/dev/null || fail "uninstall.sh"
    [[ ! -e $work/xdg ]] || fail "XDG_DATA_HOME: $(find "$work/xdg")"
    assert_clean "uninstall (XDG_DATA_HOME)"
fi

# Removes the directories from <dir> up that did not exist at the start.
rmdir_made() {
    local d=$1
    until grep -q "^$d d " <<<"$before"; do
        rmdir "$d" 2>/dev/null || return 0
        d=$(dirname "$d")
    done
}
# Removes what a test put outside the prefixes, then the directories it made.
clean_outside() {
    rm -f "$bin_dir/jpeg-archiver" "$bin_dir/jpeg-archiver-cli" "$desktop"
    rmdir_made "$apps_dir"
    rmdir_made "$bin_dir"
}
# refused <what> [<prefix>]: the installer must fail and leave $work (where the
# refused directories of the cases are; the snapshot covers only the default
# directories) as it was: names, types, link targets, sizes, modes, times (not
# of $work itself, which gets bad.log).
work_tree() { find "$work" -mindepth 1 ! -path "$work/bad.log" -printf '%p %y %l %s %m %T@\n' | sort; }
refused() {
    local w0 w1
    w0=$(work_tree)
    if sh "$run" ${2:+-- "$2"} >"$work/bad.log" 2>&1; then fail "$1: the installer did not refuse"; fi
    w1=$(work_tree)
    [[ $w1 == "$w0" ]] || fail "$1: the refusal changed $work:
$(diff <(echo "$w0") <(echo "$w1") || true)"
}

echo "== invariant 1: only a new directory or an installation of ours"
mkdir -p "$work/empty" "$work/other" "$work/dot" "$work/symtarget"
echo data >"$work/other/file"
echo data >"$work/dot/.hidden"
echo data >"$work/afile"
ln -s "$work/symtarget" "$work/symprefix"
for bad in "$work/other" "$work/dot" "$work/afile" "$work/symprefix"; do
    refused "an existing directory that is not ours ($bad)" "$bad"
    # Never a removal command for something that is not ours.
    grep -q "rm -\|rmdir" "$work/bad.log" && fail "a cleanup command for $bad: $(cat "$work/bad.log")"
done
refused "an existing empty directory" "$work/empty"
grep -q "rm -rf" "$work/bad.log" && fail "rm -rf for an empty directory: $(cat "$work/bad.log")"
[[ -z $(ls -A "$work/empty") && -z $(ls -A "$work/symtarget") ]] || fail "a refused empty directory was changed"
[[ $(cat "$work/other/file") == data && $(cat "$work/dot/.hidden") == data && $(cat "$work/afile") == data ]] ||
    fail "a file in a refused prefix changed"
assert_clean "existing directories refused"

echo "== invariant 2: plain paths, no system or home directory"
# The paths that do not exist (also as root, where the others exist and are
# refused by invariant 1 as well): in the directories of the links and the
# desktop file, or the paths of the links themselves.
for bad in / /usr /opt "${HOME:-/root}" "$bin_dir" "$(dirname "$bin_dir")" "relative/../x" "$work/with space" "$work/a'b" \
    "$bin_dir/jpeg-archiver" "$bin_dir/sub/p" "$apps_dir/sub/p" "$desktop"; do
    refused "the prefix '$bad'" "$bad"
    # The rule of invariant 2 itself, not the one for existing paths.
    grep -q "refusing the prefix" "$work/bad.log" || fail "the prefix '$bad' is not refused by its path: $(cat "$work/bad.log")"
done
for made in "$work/with space" "$work/a'b" "$bin_dir/jpeg-archiver" "$bin_dir/sub" "$apps_dir/sub" "$desktop"; do
    [[ ! -e $made && ! -L $made ]] || fail "the refused prefix $made was created"
done
assert_clean "refused prefixes"
# A plain path whose parent is a symbolic link to the directory of the links, or
# to the home directory: refused by the check of the resolved path.
mkdir -p "$bin_dir"
ln -s "$bin_dir" "$work/binlink"
ln -s "${HOME:-/root}" "$work/homelink"
for case in "$work/binlink/p $(cd -P "$bin_dir" && pwd)/p" "$work/homelink/.local $(cd -P "${HOME:-/root}" && pwd)/.local"; do
    bad=${case% *}
    resolved=${case##* }
    refused "the prefix '$bad' through a symbolic link" "$bad"
    grep -qF "refusing the prefix '$resolved'" "$work/bad.log" ||
        fail "the prefix '$bad' is not refused by its resolved path: $(cat "$work/bad.log")"
done
[[ ! -e $bin_dir/p ]] || fail "the refused prefix $bin_dir/p was created"
rm "$work/binlink" "$work/homelink"
rmdir_made "$bin_dir"
assert_clean "refused prefixes through a symbolic link"

echo "== invariant 3: outside the prefix, nothing of anyone else is replaced"
# A foreign file where a link goes.
mkdir -p "$bin_dir"
echo mine >"$bin_dir/jpeg-archiver-cli"
refused "a foreign $bin_dir/jpeg-archiver-cli"
[[ $(cat "$bin_dir/jpeg-archiver-cli") == mine && ! -e $prefix ]] || fail "a foreign file changed or the prefix was made"
clean_outside
assert_clean "a foreign file where a link goes"
# A link into another installation of ours, live and then deleted by hand
# (its desktop file removed: only the links are in the way).
install_run "install" "$work/A"
rm "$desktop"
refused "a link of another installation"
grep -q "$work/A" "$work/bad.log" || fail "the message does not name the other installation: $(cat "$work/bad.log")"
[[ ! -e $prefix && $(readlink "$bin_dir/jpeg-archiver") == "$work/A/bin/jpeg-archiver" ]] ||
    fail "the refusal changed something"
chmod -R u+w "$work/A"
rm -rf "$work/A"
refused "dangling links of another, deleted installation"
[[ ! -e $prefix ]] || fail "$prefix was made"
clean_outside
assert_clean "links of another installation"
# A symbolic link where the desktop file goes: never written through.
mkdir -p "$apps_dir"
echo precious >"$work/target"
ln -s "$work/target" "$desktop"
refused "a link in place of the desktop file"
[[ $(cat "$work/target") == precious && ! -e $prefix ]] || fail "the link target changed or the prefix was made"
# A desktop file with other content.
rm "$desktop"
echo "[Desktop Entry]" >"$desktop"
refused "a foreign desktop file"
[[ $(cat "$desktop") == "[Desktop Entry]" && ! -e $prefix ]] || fail "a foreign desktop file changed or the prefix was made"
clean_outside
assert_clean "a foreign desktop file"
if [[ $(id -u) -ne 0 ]]; then
    # A desktop file that cannot be read is an error, not a difference.
    mkdir -p "$apps_dir"
    echo unreadable >"$desktop"
    chmod 000 "$desktop"
    refused "an unreadable desktop file"
    chmod 644 "$desktop"
    grep -q "cannot read $desktop" "$work/bad.log" || fail "an unreadable desktop file is not an error: $(cat "$work/bad.log")"
    [[ $(cat "$desktop") == unreadable && ! -e $prefix ]] || fail "the unreadable desktop file changed or the prefix was made"
    clean_outside
    assert_clean "an unreadable desktop file"
    # A file in the way of the desktop file directory: refused before any change.
    echo data >"$work/xdgfile"
    if XDG_DATA_HOME="$work/xdgfile" sh "$run" >"$work/bad.log" 2>&1; then fail "a file in place of XDG_DATA_HOME was accepted"; fi
    grep -q "is in the way" "$work/bad.log" || fail "no message for a file in the way: $(cat "$work/bad.log")"
    [[ ! -e $prefix ]] || fail "the prefix was made before the refusal"
    assert_clean "a file in the way of the desktop file directory"
    # A quote in the directory of the desktop file: refused before any change.
    if XDG_DATA_HOME="$work/x'y" sh "$run" >"$work/bad.log" 2>&1; then fail "XDG_DATA_HOME with a quote was accepted"; fi
    grep -q "characters the installer does not support" "$work/bad.log" || fail "no message for a quote: $(cat "$work/bad.log")"
    [[ ! -e $prefix && ! -e "$work/x'y" ]] || fail "something was made before the refusal"
    assert_clean "a quote in XDG_DATA_HOME"
    # A desktop file directory that is not a plain path (the comparisons with
    # the prefix would use the wrong path, and making it would fail half way).
    for xdg in "$work/new/../share2" "$work//share2" "$work/./share2"; do
        XDG_DATA_HOME=$xdg refused "XDG_DATA_HOME=$xdg"
        grep -q "is not a plain absolute path" "$work/bad.log" || fail "no message for XDG_DATA_HOME=$xdg: $(cat "$work/bad.log")"
        [[ ! -e $prefix && ! -e $work/new && ! -e $work/share2 ]] || fail "something was made before the refusal of XDG_DATA_HOME=$xdg"
    done
    assert_clean "XDG_DATA_HOME that is not a plain path"
fi
# A file in the way of the parent of the prefix.
refused "a file in place of a parent of the prefix" "$work/afile/p"
grep -q "is in the way" "$work/bad.log" || fail "no message for a file in the way: $(cat "$work/bad.log")"
[[ $(cat "$work/afile") == data ]] || fail "the file in the way changed"
# Contents are compared without diffutils (missing on a minimal system): a cmp
# and a diff that fail are first on PATH for the installer and the uninstaller
# in the cases that compare (this script's own diff keeps the real PATH).
mkdir -p "$work/nocmp"
for tool in cmp diff; do
    printf '#!/bin/sh\nexit 127\n' >"$work/nocmp/$tool"
    chmod +x "$work/nocmp/$tool"
done
nocmp=$work/nocmp:$PATH
# Exactly what the installer writes is accepted: the leftovers of an
# installation in the same prefix whose prefix was deleted by hand.
install_run "install"
rm -rf "$prefix"
PATH=$nocmp install_run "install over its own leftovers"
check_installed "$prefix"
PATH=$nocmp "$prefix/uninstall.sh" >/dev/null || fail "uninstall.sh"
# The directories of the first installation (its uninstaller did not run).
rmdir_made "$(dirname "$prefix")"
clean_outside
assert_clean "install over its own leftovers"
# On a reinstall, the desktop file of the old installation (equal to its
# reference copy, not to the new one) is replaced.
install_run "install"
echo "X-Old=1" >>"$desktop"
echo "X-Old=1" >>"$prefix/share/applications/ru.pp.tower.jpeg-archiver.desktop"
PATH=$nocmp install_run "reinstall over the old installation's desktop file"
diff -q "$desktop" "$prefix/share/applications/ru.pp.tower.jpeg-archiver.desktop" >/dev/null ||
    fail "the desktop file is not the new one"
grep -q X-Old "$desktop" && fail "the old desktop file was kept"
PATH=$nocmp "$prefix/uninstall.sh" >/dev/null || fail "uninstall.sh"
[[ ! -e $desktop ]] || fail "the uninstaller did not remove the desktop file"
assert_clean "the old installation's desktop file replaced"
# A copy of the old desktop file where the new one goes, but the old installation
# wrote its desktop file elsewhere (as with another XDG_DATA_HOME): its
# uninstaller would leave the copy, so the reinstall is refused before any change.
install_run "install"
echo "X-Old=1" >>"$desktop"
echo "X-Old=1" >>"$prefix/share/applications/ru.pp.tower.jpeg-archiver.desktop"
mkdir -p "$work/xdg/applications"
cp "$desktop" "$work/xdg/applications/ru.pp.tower.jpeg-archiver.desktop"
sed -i "s|^file\t.*|file\t$work/xdg/applications/ru.pp.tower.jpeg-archiver.desktop|" "$prefix/.install-manifest"
grep -qxF "$(printf 'file\t%s' "$work/xdg/applications/ru.pp.tower.jpeg-archiver.desktop")" "$prefix/.install-manifest" ||
    fail "the manifest was not rewritten"
cp "$prefix/.install-manifest" "$work/manifest.saved"
refused "a reinstall over an old desktop file that the old installation did not write"
grep -q "is not the desktop file of jpeg-archiver" "$work/bad.log" || fail "no message for the desktop file: $(cat "$work/bad.log")"
{ grep -q X-Old "$desktop" && [[ -x $prefix/bin/jpeg-archiver ]] &&
    diff -q "$prefix/.install-manifest" "$work/manifest.saved" >/dev/null; } || fail "the refused reinstall changed the installation"
PATH=$nocmp "$prefix/uninstall.sh" >/dev/null || fail "uninstall.sh"
[[ ! -e $work/xdg/applications/ru.pp.tower.jpeg-archiver.desktop ]] || fail "the uninstaller did not remove its desktop file"
rm -rf "$work/xdg"
clean_outside
assert_clean "an old desktop file the old installation did not write"

echo "== invariant 4: an installation of ours is replaced through its uninstaller"
# The reinstall of the default prefix above removed a stray file; here the old
# uninstaller fails: the installer stops and the installation is untouched.
install_run "install" "$work/U"
cp "$work/U/uninstall.sh" "$work/uninstall.sh.saved"
printf '#!/bin/sh\nexit 1\n' >"$work/U/uninstall.sh"
refused "a reinstall whose uninstaller fails" "$work/U"
grep -q "$work/U/uninstall.sh" "$work/bad.log" || fail "the failed reinstall does not name the uninstaller: $(cat "$work/bad.log")"
[[ -x $work/U/bin/jpeg-archiver && $(readlink "$bin_dir/jpeg-archiver") == "$work/U/bin/jpeg-archiver" && -f $desktop ]] ||
    fail "a failed reinstall changed the installation"
cp "$work/uninstall.sh.saved" "$work/U/uninstall.sh"
"$work/U/uninstall.sh" >/dev/null || fail "uninstall.sh"
[[ ! -e $work/U ]] || fail "$work/U remains"
assert_clean "a reinstall whose uninstaller fails"
if [[ $(id -u) -eq 0 ]]; then
    # As root, an uninstaller that others can change is not run.
    install_run "install" "$work/W"
    chmod g+w "$work/W/uninstall.sh"
    cp "$work/W/.install-manifest" "$work/manifest.saved"
    refused "a reinstall as root with a group-writable uninstall.sh" "$work/W"
    grep -q "$work/W/uninstall.sh" "$work/bad.log" || fail "the message does not name the uninstaller: $(cat "$work/bad.log")"
    { [[ -x $work/W/bin/jpeg-archiver ]] && diff -q "$work/W/.install-manifest" "$work/manifest.saved" >/dev/null; } ||
        fail "the refused reinstall changed the installation"
    chmod g-w "$work/W/uninstall.sh"
    "$work/W/uninstall.sh" >/dev/null || fail "uninstall.sh"
    assert_clean "an uninstaller writable by others, as root"
fi

echo "== invariant 5: no repair of an interrupted installation, a cleanup command instead"
# Interrupted before its end: no "complete" line.
install_run "install" "$work/I"
sed -i '/^complete$/d' "$work/I/.install-manifest"
cp "$work/I/.install-manifest" "$work/manifest.saved"
refused "an interrupted installation" "$work/I"
grep -q "$work/I/uninstall.sh" "$work/bad.log" || fail "no cleanup command: $(cat "$work/bad.log")"
diff -q "$work/I/.install-manifest" "$work/manifest.saved" >/dev/null || fail "the refusal changed the manifest"
cp "$work/I/uninstall.sh" "$work/our-uninstall.sh"
"$work/I/uninstall.sh" >/dev/null || fail "uninstall.sh of an interrupted installation"
[[ ! -e $work/I ]] || fail "$work/I remains"
assert_clean "an interrupted installation"
# Interrupted before the manifest: only our uninstall.sh in the prefix. The
# printed command removes it (an empty directory: rmdir, invariant 1).
mkdir -p "$work/P"
cp "$work/our-uninstall.sh" "$work/P/uninstall.sh"
refused "a prefix with only our uninstall.sh" "$work/P"
grep -qF "rm -rf -- '$work/P'" "$work/bad.log" || fail "no cleanup command for a leftover prefix: $(cat "$work/bad.log")"
rm -rf -- "$work/P"
refused "an empty directory" "$work/empty"
grep -qF "rmdir -- '$work/empty'" "$work/bad.log" || fail "no rmdir for an empty directory: $(cat "$work/bad.log")"
# A cut-off uninstall.sh (empty, or written only up to a line past the first
# mention of its name), alone or with an empty manifest: not recognised as ours,
# no cleanup command.
for t in T1 T2 T3 T4; do mkdir -p "$work/$t"; done
: >"$work/T1/uninstall.sh"
head -n 30 "$work/our-uninstall.sh" >"$work/T2/uninstall.sh"
: >"$work/T3/uninstall.sh"
: >"$work/T3/.install-manifest"
head -n 30 "$work/our-uninstall.sh" >"$work/T4/uninstall.sh"
: >"$work/T4/.install-manifest"
for t in T1 T2 T3 T4; do
    refused "a prefix with a cut-off uninstall.sh ($t)" "$work/$t"
    grep -q "rm -\|rmdir" "$work/bad.log" && fail "a cleanup command for a cut-off uninstall.sh ($t): $(cat "$work/bad.log")"
done
rm -rf -- "$work/T1" "$work/T2" "$work/T3" "$work/T4"
# A manifest that is not ours, alone or next to our uninstall.sh: no cleanup command.
mkdir -p "$work/F1" "$work/F2"
echo "some other tool's state" >"$work/F1/.install-manifest"
echo "some other tool's state" >"$work/F2/.install-manifest"
cp "$work/our-uninstall.sh" "$work/F2/uninstall.sh"
for f in F1 F2; do
    refused "a foreign one-line manifest ($f)" "$work/$f"
    grep -q "rm -\|rmdir" "$work/bad.log" && fail "a cleanup command for $work/$f: $(cat "$work/bad.log")"
    [[ $(cat "$work/$f/.install-manifest") == "some other tool's state" ]] || fail "the foreign manifest changed"
done
# A manifest cut off in its magic line, next to our uninstall.sh: rm -rf.
mkdir -p "$work/F3"
printf 'jpeg-archiver-inst' >"$work/F3/.install-manifest"
cp "$work/our-uninstall.sh" "$work/F3/uninstall.sh"
refused "a cut-off manifest" "$work/F3"
grep -qF "rm -rf -- '$work/F3'" "$work/bad.log" || fail "no cleanup command for a cut-off manifest: $(cat "$work/bad.log")"
assert_clean "interrupted before the manifest"
# A manifest without its uninstaller: the printed commands clean up.
install_run "install" "$work/M"
rm "$work/M/uninstall.sh"
refused "an installation without uninstall.sh" "$work/M"
grep '^  rm ' "$work/bad.log" >"$work/cleanup.sh" || fail "no cleanup commands: $(cat "$work/bad.log")"
{ grep -qF "rm -f -- '$bin_dir/jpeg-archiver-cli'" "$work/cleanup.sh" && grep -qF "rm -f -- '$desktop'" "$work/cleanup.sh" &&
    grep -qF "rm -rf -- '$work/M'" "$work/cleanup.sh"; } || fail "incomplete cleanup commands: $(cat "$work/cleanup.sh")"
sh "$work/cleanup.sh"
rmdir_made "$apps_dir"
rmdir_made "$bin_dir"
assert_clean "the printed cleanup commands"
# Paths that are not plain in a manifest without its uninstaller: never put into
# a printed command, even when they are a link to the installation and a copy of
# its desktop file (a crafted manifest must not make anyone run its commands).
install_run "install" "$work/M2"
rm "$work/M2/uninstall.sh"
evil_link="$work/l';touch pwned;'/jpeg-archiver"
evil_file="$work/d;'q/ru.pp.tower.jpeg-archiver.desktop"
mkdir -p "$(dirname "$evil_link")" "$(dirname "$evil_file")"
ln -s "$work/M2/bin/jpeg-archiver" "$evil_link"
cp "$work/M2/share/applications/ru.pp.tower.jpeg-archiver.desktop" "$evil_file"
printf 'link\t%s\nfile\t%s\n' "$evil_link" "$evil_file" >>"$work/M2/.install-manifest"
refused "an installation without uninstall.sh and with paths that are not plain" "$work/M2"
grep -qF "pwned" "$work/bad.log" && fail "a command with a path that is not plain: $(cat "$work/bad.log")"
grep -qF "$work/d;" "$work/bad.log" && fail "a command with a path that is not plain: $(cat "$work/bad.log")"
grep -q "not plain" "$work/bad.log" || fail "the skipped manifest lines are not reported: $(cat "$work/bad.log")"
grep -qF "rm -rf -- '$work/M2'" "$work/bad.log" || fail "no cleanup command for the prefix: $(cat "$work/bad.log")"
rm -rf -- "$(dirname "$evil_link")" "$(dirname "$evil_file")" "$work/M2"
clean_outside
assert_clean "paths that are not plain in a manifest"
if [[ $(id -u) -eq 0 ]]; then
    # As root, no commands from a manifest that others could have changed: a
    # group-writable manifest, then a prefix owned by another user.
    install_run "install" "$work/M3"
    rm "$work/M3/uninstall.sh"
    chmod g+w "$work/M3/.install-manifest"
    refused "as root, a group-writable manifest without uninstall.sh" "$work/M3"
    grep -q "rm -" "$work/bad.log" && fail "removal commands from a group-writable manifest: $(cat "$work/bad.log")"
    grep -qF "$work/M3/.install-manifest" "$work/bad.log" || fail "the message does not name the manifest: $(cat "$work/bad.log")"
    chmod g-w "$work/M3/.install-manifest"
    chown 65534 "$work/M3"
    refused "as root, a prefix of another user without uninstall.sh" "$work/M3"
    grep -q "rm -" "$work/bad.log" && fail "removal commands from a prefix of another user: $(cat "$work/bad.log")"
    grep -q "not owned by root" "$work/bad.log" || fail "the message does not say why: $(cat "$work/bad.log")"
    chown 0 "$work/M3"
    rm -rf -- "$work/M3"
    clean_outside
    assert_clean "a manifest without uninstall.sh that others could have changed, as root"
fi
if [[ $(id -u) -ne 0 ]]; then
    # A failure half way: no rollback, the message names the uninstaller, which
    # removes what was made (the links are already there).
    mkdir -p "$apps_dir"
    chmod 555 "$apps_dir"
    refused "an installation into a read-only applications directory"
    chmod 755 "$apps_dir"
    grep -q "$prefix/uninstall.sh" "$work/bad.log" || fail "no cleanup command after a failure: $(cat "$work/bad.log")"
    [[ -L $bin_dir/jpeg-archiver ]] || fail "the links were not made before the failure"
    "$prefix/uninstall.sh" >/dev/null || fail "uninstall.sh after a failed installation"
    rmdir_made "$apps_dir"
    assert_clean "a failed installation"
fi

echo "== invariant 6: the uninstaller removes only what still is ours"
install_run "install" "$work/D"
sed -i 's|^Exec=.*|Exec=/usr/bin/other|' "$desktop"
rm "$bin_dir/jpeg-archiver"
ln -s /usr/bin/true "$bin_dir/jpeg-archiver"
"$work/D/uninstall.sh" >"$work/un.log" 2>&1 || fail "uninstall.sh with changed files: $(cat "$work/un.log")"
grep -q "^Exec=/usr/bin/other" "$desktop" || fail "the changed desktop file was removed"
[[ $(readlink "$bin_dir/jpeg-archiver") == /usr/bin/true ]] || fail "the changed link was removed"
[[ ! -e $bin_dir/jpeg-archiver-cli && ! -L $bin_dir/jpeg-archiver-cli ]] || fail "the unchanged link remains"
{ grep -q "not removing $desktop" "$work/un.log" && grep -q "not removing $bin_dir/jpeg-archiver:" "$work/un.log"; } ||
    fail "the changed files are not reported: $(cat "$work/un.log")"
[[ ! -e $work/D ]] || fail "$work/D remains"
clean_outside
assert_clean "changed files are left alone"
if [[ $(id -u) -ne 0 ]]; then
    # An uninstaller that fails half way keeps the manifest and itself; run
    # again, it finishes.
    install_run "install" "$work/R"
    chmod 555 "$work/R/lib"
    if "$work/R/uninstall.sh" >"$work/un.log" 2>&1; then fail "uninstall.sh did not report the failure"; fi
    [[ -x $work/R/uninstall.sh && -f $work/R/.install-manifest ]] || fail "the manifest or the uninstaller is gone after a failure"
    chmod 755 "$work/R/lib"
    "$work/R/uninstall.sh" >/dev/null || fail "uninstall.sh run again"
    [[ ! -e $work/R ]] || fail "$work/R remains"
    assert_clean "an uninstaller run again"
    # A failure outside the prefix: the prefix (and the copy the desktop file
    # is compared with) stays, and a second run removes the desktop file.
    install_run "install" "$work/R2"
    chmod 555 "$apps_dir"
    if "$work/R2/uninstall.sh" >"$work/un.log" 2>&1; then chmod 755 "$apps_dir"; fail "uninstall.sh did not report the failure"; fi
    chmod 755 "$apps_dir"
    [[ -f $work/R2/share/applications/ru.pp.tower.jpeg-archiver.desktop ]] || fail "the prefix was emptied after a failure outside it"
    "$work/R2/uninstall.sh" >/dev/null || fail "uninstall.sh run again"
    [[ ! -e $desktop && ! -e $work/R2 ]] || fail "the desktop file or $work/R2 remains after the second run"
    assert_clean "an uninstaller run again after a failure outside the prefix"
    # A desktop file that cannot be read is an error, not a difference: the
    # prefix (with the copy to compare with) and the desktop file stay.
    install_run "install" "$work/E"
    chmod 000 "$desktop"
    if "$work/E/uninstall.sh" >"$work/un.log" 2>&1; then chmod 644 "$desktop"; fail "uninstall.sh did not report an unreadable desktop file"; fi
    chmod 644 "$desktop"
    grep -q "cannot compare $desktop" "$work/un.log" || fail "no message for an unreadable desktop file: $(cat "$work/un.log")"
    [[ -x $work/E/uninstall.sh && -f $work/E/share/applications/ru.pp.tower.jpeg-archiver.desktop && -f $desktop ]] ||
        fail "the prefix or the desktop file is gone after an unreadable desktop file"
    "$work/E/uninstall.sh" >/dev/null || fail "uninstall.sh run again"
    [[ ! -e $desktop && ! -e $work/E ]] || fail "the desktop file or $work/E remains after the second run"
    assert_clean "an unreadable desktop file at uninstall"
    # A parent of the prefix that is not writable: nothing is removed.
    install_run "install" "$work/pp/p"
    chmod 555 "$work/pp"
    if "$work/pp/p/uninstall.sh" >"$work/un.log" 2>&1; then chmod 755 "$work/pp"; fail "uninstall.sh did not refuse a read-only parent"; fi
    chmod 755 "$work/pp"
    grep -q "nothing was removed" "$work/un.log" || fail "no message for a read-only parent: $(cat "$work/un.log")"
    [[ -x $work/pp/p/bin/jpeg-archiver && -x $work/pp/p/uninstall.sh && -L $bin_dir/jpeg-archiver && -f $desktop ]] ||
        fail "the refused uninstall removed something"
    "$work/pp/p/uninstall.sh" >/dev/null || fail "uninstall.sh after restoring the parent"
    [[ ! -e $work/pp ]] || fail "$work/pp remains"
    assert_clean "a read-only parent of the prefix"
fi

echo "PASS: install check of $run"
