#!/bin/sh
# The installer inside jpeg-archiver-<version>-linux-x86_64.run: makeself unpacks
# the archive into a temporary directory and runs this script there; the
# arguments after `--` on the command line of the .run arrive here:
#
#   sh jpeg-archiver-<version>-linux-x86_64.run [-- <prefix>]
#
# Default prefix: ~/.local/opt/jpeg-archiver (user), /opt/jpeg-archiver (root).
# Links to both programs go to ~/.local/bin (root: /usr/local/bin) and the
# desktop file, with absolute Exec and Icon paths, to ~/.local/share/applications
# (root: /usr/local/share/applications).
#
# The contract (the invariants in packaging/AGENTS.md, checked by
# check-install.sh): the prefix is a directory this script creates, or an
# existing complete installation of ours, which is replaced (its uninstall.sh
# runs first). Outside the prefix nothing is overwritten unless it already is
# exactly what we write. Every check comes before the first change. There is no
# rollback and no repair of an interrupted run: the script stops and prints the
# command that cleans up. See "Packages" in docs/dev/build.md.

set -eu
umask 022

die() {
    echo "jpeg-archiver installer: error: $*" >&2
    exit 1
}

here=$(pwd)
desktop_id=ru.pp.tower.jpeg-archiver.desktop
[ -d "$here/app/bin" ] && [ -f "$here/uninstall.sh" ] && [ -f "$here/app/share/applications/$desktop_id" ] ||
    die "run this script through the .run file"

home=${HOME:-}
while [ "${home%/}" != "$home" ]; do home=${home%/}; done

if [ "$(id -u)" -eq 0 ]; then
    default_prefix=/opt/jpeg-archiver
    bin_dir=/usr/local/bin
    apps_dir=/usr/local/share/applications
else
    [ -n "$home" ] || die "HOME is not set or is the root directory"
    default_prefix=$home/.local/opt/jpeg-archiver
    bin_dir=$home/.local/bin
    data_home=$home/.local/share
    case ${XDG_DATA_HOME:-} in
    /*)
        data_home=$XDG_DATA_HOME
        while [ "${data_home%/}" != "$data_home" ]; do data_home=${data_home%/}; done
        ;;
    esac
    apps_dir=$data_home/applications
fi

# plain_path <path>: absolute, no ".", ".." or "//", and only characters that
# need no quoting in the desktop file's Exec line or in a printed command.
plain_path() {
    case $1 in
    /*) ;;
    *) return 1 ;;
    esac
    case $1 in
    *[!A-Za-z0-9._/+-]*) return 1 ;;
    esac
    case $1/ in
    */../* | */./* | *//*) return 1 ;;
    esac
}
# The physical path (symbolic links in the existing part resolved, the missing
# part kept): the links point to it, and the uninstaller compares their
# targets with the physical path of its own directory.
canon() {
    c_path=$1
    c_rest=
    while [ ! -d "$c_path" ]; do
        c_rest=/$(basename -- "$c_path")$c_rest
        c_path=$(dirname -- "$c_path")
    done
    c_base=$(cd -P -- "$c_path" && pwd) || return 1
    [ "$c_base" != / ] || c_base=
    printf '%s%s\n' "$c_base" "$c_rest"
}
# The same rules as for a prefix: the paths go into printed commands, and the
# checks of the prefix compare them as they are.
case $bin_dir$apps_dir in
*[!A-Za-z0-9._/+-]*) die "$bin_dir or $apps_dir has characters the installer does not support (only A-Z a-z 0-9 . _ / + - are allowed)" ;;
esac
for d in "$bin_dir" "$apps_dir"; do
    plain_path "$d" || die "$d is not a plain absolute path (no ., .. or // in it)"
done
home_phys=
[ -z "$home" ] || home_phys=$(cd -P -- "$home" 2>/dev/null && pwd) || home_phys=
bin_phys=$(canon "$bin_dir") || die "cannot resolve $bin_dir"
apps_phys=$(canon "$apps_dir") || die "cannot resolve $apps_dir"
magic="jpeg-archiver-install-manifest 2"
# The last line of uninstall.sh: only a file written to its end is ours.
uninstaller_end="# end of the jpeg-archiver uninstaller"
programs="jpeg-archiver jpeg-archiver-cli"

prefix=${1:-$default_prefix}
case $prefix in
/*) ;;
*) prefix=${USER_PWD:-$here}/$prefix ;; # makeself: USER_PWD is where the .run was started
esac
while [ "$prefix" != / ] && [ "${prefix%/}" != "$prefix" ]; do prefix=${prefix%/}; done

# The uninstaller deletes the prefix: only plain paths, and never a system
# directory, the home directory, the directories of the links and the desktop
# file, a directory above one of them, or a path inside the directories of the
# links and the desktop file.
check_prefix() {
    plain_path "$1" || return 1
    for protected in / /bin /boot /dev /etc /home /lib /lib32 /lib64 /media /mnt /opt /proc /root /run \
        /sbin /srv /sys /tmp /usr /var "${home:-/}" "${home:-}/.local" "$bin_dir" "$apps_dir" \
        "$home_phys" "$home_phys/.local" "$bin_phys" "$apps_phys"; do
        [ -n "$protected" ] || continue
        case $protected/ in
        "$1"/*) return 1 ;; # the prefix is this directory or contains it
        esac
    done
    for outside in "$bin_dir" "$apps_dir" "$bin_phys" "$apps_phys"; do
        case $1/ in
        "$outside"/*) return 1 ;; # the prefix is inside it
        esac
    done
    return 0
}
check_prefix "$prefix" || die "refusing the prefix '$prefix' (use a plain absolute path that is not a system directory, your home directory, or in or above the directories the links and the desktop file go to)"
[ ! -L "$prefix" ] || die "$prefix is a symbolic link"
prefix=$(canon "$prefix") || die "cannot resolve $prefix"
check_prefix "$prefix" || die "refusing the prefix '$prefix'"

manifest=$prefix/.install-manifest
ref_desktop=$prefix/share/applications/$desktop_id

# same <file> <file>: whether the contents are equal, byte for byte, with od
# (POSIX, coreutils; cmp is in diffutils, which a minimal system may lack). A
# file that cannot be read is an error, not a difference.
same() {
    s_a=$(od -An -v -tx1 -- "$1") || die "cannot read $1"
    s_b=$(od -An -v -tx1 -- "$2") || die "cannot read $2"
    [ "$s_a" = "$s_b" ]
}

# What we write to the desktop file: the one of the archive with absolute paths.
new_desktop=$here/desktop.new
sed -e "s|^Exec=.*|Exec=$prefix/bin/jpeg-archiver|" \
    -e "s|^Icon=.*|Icon=$prefix/share/icons/hicolor/256x256/apps/jpeg-archiver.png|" \
    "$here/app/share/applications/$desktop_id" >"$new_desktop"

# --- The state of the prefix: new, or a complete installation of ours. ---
upgrade=
if [ -e "$prefix" ]; then
    [ -d "$prefix" ] || die "$prefix exists and is not a directory"
    if ! { [ -f "$manifest" ] && [ ! -L "$manifest" ] && [ "$(head -n 1 "$manifest")" = "$magic" ]; }; then
        # A cleanup command only for what is recognisably the start of an
        # installation of ours: an empty directory, or our uninstall.sh with at
        # most a manifest that a cut-off write left (empty, or the start of the
        # magic line). Anything else is not ours.
        ours=1
        entries=
        has_uninstaller=
        for e in "$prefix"/* "$prefix"/.[!.]* "$prefix"/..?*; do
            [ -e "$e" ] || [ -L "$e" ] || continue
            entries=1
            case ${e##*/} in
            uninstall.sh)
                if [ -f "$e" ] && [ ! -L "$e" ] && [ "$(tail -n 1 -- "$e")" = "$uninstaller_end" ]; then has_uninstaller=1; else ours=; fi
                ;;
            .install-manifest)
                if [ -f "$e" ] && [ ! -L "$e" ] && [ "$(wc -l <"$e")" -eq 0 ]; then
                    m_start=$(cat -- "$e") || m_start=x
                    case $magic in
                    "$m_start"*) ;;
                    *) ours= ;;
                    esac
                else
                    ours=
                fi
                ;;
            *) ours= ;;
            esac
        done
        [ -r "$prefix" ] && [ -x "$prefix" ] || ours=
        [ -z "$entries" ] || [ -n "$has_uninstaller" ] || ours=
        msg="$prefix exists and is not an installation of jpeg-archiver; the installer only installs into a new directory or over its own installation. Choose another prefix"
        if [ -n "$ours" ] && [ -z "$entries" ]; then
            die "$msg (if it is the leftover of an interrupted installation, remove it: rmdir -- '$prefix')"
        elif [ -n "$ours" ]; then
            die "$msg (it is the leftover of an interrupted installation; remove it: rm -rf -- '$prefix')"
        fi
        die "$msg"
    fi
    # As root, never run an uninstaller, or print commands from a manifest,
    # that someone else could have changed.
    root_owned() {
        [ "$(id -u)" -ne 0 ] || [ -n "$(find "$1" -prune -user 0 ! -perm -020 ! -perm -002)" ] ||
            die "$1 is not owned by root or is writable by others; as root, the installer neither runs $prefix/uninstall.sh nor prints removal commands from its manifest. Check the installation, fix the ownership and permissions, then run the installer again"
    }
    root_owned "$prefix"
    root_owned "$manifest"
    if ! { [ -f "$prefix/uninstall.sh" ] && [ ! -L "$prefix/uninstall.sh" ]; }; then
        echo "jpeg-archiver installer: error: the installation in $prefix has no uninstall.sh. Remove it by hand:" >&2
        tab=$(printf '\t')
        skipped=
        while IFS= read -r line; do
            path=${line#*"$tab"}
            case $line in
            link"$tab"*/jpeg-archiver | link"$tab"*/jpeg-archiver-cli)
                if ! plain_path "$path"; then
                    skipped=1
                elif [ -L "$path" ] && [ "$(readlink "$path")" = "$prefix/bin/${path##*/}" ]; then
                    echo "  rm -f -- '$path'" >&2
                fi
                ;;
            file"$tab"*/"$desktop_id")
                if ! plain_path "$path"; then
                    skipped=1
                elif [ -f "$path" ] && [ ! -L "$path" ] && [ -f "$ref_desktop" ] && same "$path" "$ref_desktop"; then
                    echo "  rm -f -- '$path'" >&2
                fi
                ;;
            esac
        done <"$manifest"
        echo "  rm -rf -- '$prefix'" >&2
        [ -z "$skipped" ] ||
            echo "jpeg-archiver installer: the manifest also lists paths that are not plain (only A-Z a-z 0-9 . _ / + - are allowed); they are not shown, check them by hand" >&2
        exit 1
    fi
    root_owned "$prefix/uninstall.sh"
    grep -qx complete "$manifest" ||
        die "$prefix holds an interrupted installation; remove it with '$prefix/uninstall.sh', then run the installer again"
    upgrade=1
fi

# --- Outside the prefix: only what we write, or exactly that already. ---
# Every existing part of the directories to be made is a directory (symbolic
# links to directories are fine), so that making them cannot fail half way.
check_dir_path() {
    cd_path=$1
    while [ -n "$cd_path" ] && [ "$cd_path" != / ]; do
        if [ -e "$cd_path" ] || [ -L "$cd_path" ]; then
            [ -d "$cd_path" ] || die "$cd_path is in the way: it is not a directory, and the installer needs the directory $1"
        fi
        cd_path=$(dirname -- "$cd_path")
    done
}
check_dir_path "$(dirname -- "$prefix")"
check_dir_path "$bin_dir"
check_dir_path "$apps_dir"
for p in $programs; do
    l=$bin_dir/$p
    if [ -L "$l" ]; then
        t=$(readlink "$l") || die "cannot read the link $l"
        [ "$t" = "$prefix/bin/$p" ] ||
            die "$l exists and points to $t, not to this installation (remove it, or uninstall the installation it belongs to, then run the installer again)"
    elif [ -e "$l" ]; then
        die "$l exists and was not installed by jpeg-archiver into $prefix (remove it, then run the installer again)"
    fi
done
d=$apps_dir/$desktop_id
if [ -L "$d" ]; then
    die "$d is a symbolic link (remove it, then run the installer again)"
elif [ -e "$d" ]; then
    if [ -f "$d" ] && same "$d" "$new_desktop"; then
        :
    elif [ -n "$upgrade" ] && [ -f "$d" ] && [ -f "$ref_desktop" ] &&
        grep -qxF "$(printf 'file\t%s' "$d")" "$manifest" && same "$d" "$ref_desktop"; then
        : # the desktop file of the installation that is replaced: its uninstaller removes it
    else
        die "$d exists and is not the desktop file of jpeg-archiver in $prefix (remove it, then run the installer again)"
    fi
fi

# --- Changes from here on. ---
if [ -n "$upgrade" ]; then
    echo "Replacing the installation in $prefix"
    "$prefix/uninstall.sh" --quiet ||
        die "the uninstaller of the installation in $prefix failed; fix the errors above, run '$prefix/uninstall.sh', then the installer again"
    [ ! -e "$prefix" ] || die "$prefix is still there after its uninstaller ran"
fi

# A failure from here on leaves what was made: say how to remove it.
on_exit() {
    st=$?
    if [ "$st" -ne 0 ]; then
        if [ -f "$manifest" ] && [ "$(head -n 1 "$manifest" 2>/dev/null)" = "$magic" ]; then
            echo "jpeg-archiver installer: the installation failed; remove what was installed with: $prefix/uninstall.sh" >&2
        elif [ -d "$prefix" ]; then
            echo "jpeg-archiver installer: the installation failed; remove what was installed with: rm -rf -- '$prefix'" >&2
        fi
    fi
}
trap on_exit EXIT
trap 'exit 1' HUP INT TERM

# The missing parents of the prefix, outermost first.
parents=
d=$(dirname -- "$prefix")
while [ ! -d "$d" ]; do
    parents="$d
$parents"
    d=$(dirname -- "$d")
done
mkdir -p -- "$prefix"
# The uninstaller, then the manifest: a manifest always has its uninstaller.
cp "$here/uninstall.sh" "$prefix/uninstall.sh"
chmod 755 "$prefix/uninstall.sh"
{
    echo "$magic"
    printf '%s' "$parents" | while IFS= read -r d; do
        [ -z "$d" ] || printf 'dir\t%s\n' "$d"
    done
} >"$manifest"
cp -R "$here/app/." "$prefix/"
# The reference copy of the desktop file: the uninstaller compares with it.
cat "$new_desktop" >"$ref_desktop"

# Creates a directory and its missing parents, each recorded before it is made.
mkdir_rec() {
    [ -d "$1" ] && return 0
    mkdir_rec "$(dirname -- "$1")"
    printf 'dir\t%s\n' "$1" >>"$manifest"
    mkdir -- "$1"
}

mkdir_rec "$bin_dir"
for p in $programs; do
    printf 'link\t%s\n' "$bin_dir/$p" >>"$manifest"
    # Already there means ours (checked above); ln without -f never replaces.
    [ -L "$bin_dir/$p" ] || ln -s "$prefix/bin/$p" "$bin_dir/$p"
done

mkdir_rec "$apps_dir"
printf 'file\t%s\n' "$apps_dir/$desktop_id" >>"$manifest"
if [ -e "$apps_dir/$desktop_id" ] && same "$apps_dir/$desktop_id" "$ref_desktop"; then
    :
else
    # The old desktop file of a replaced installation is gone with its
    # uninstaller; noclobber: never replace a file that appeared meanwhile.
    (set -C && cat "$ref_desktop" >"$apps_dir/$desktop_id")
fi

echo complete >>"$manifest"
trap - EXIT
echo "jpeg-archiver is installed in $prefix"
echo "  programs: $bin_dir/jpeg-archiver, $bin_dir/jpeg-archiver-cli"
echo "  menu entry: $apps_dir/$desktop_id"
echo "  uninstall: $prefix/uninstall.sh"
case ":$PATH:" in
*":$bin_dir:"*) ;;
*) echo "  note: $bin_dir is not in your PATH" ;;
esac
