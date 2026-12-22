#!/usr/bin/env bash
# Smoke test of an installed jpeg-archiver on Linux. Used by the package jobs
# of .github/workflows/package.yml and by the local checks in docs/dev/build.md.
#
#   packaging/smoke-test.sh <expected version> [<bin dir>]
#
# Without <bin dir> the programs are taken from PATH. Needs one of ImageMagick
# (magick or convert) or cjpeg (libjpeg-turbo-progs, libjpeg-turbo-utils) to
# make a test JPEG, and ldd (libc-bin, glibc-common). Exits 0 if every check
# passes, otherwise prints "FAIL: <reason>" and exits 1.

set -u

fail() {
    echo "FAIL: $*" >&2
    exit 1
}

[[ $# -ge 1 && $# -le 2 ]] || {
    echo "usage: $0 <expected version> [<bin dir>]" >&2
    exit 2
}
expected_version=$1
bin_dir=${2:-}

find_program() {
    if [[ -n $bin_dir ]]; then
        [[ -x $bin_dir/$1 ]] && echo "$bin_dir/$1"
    else
        command -v "$1"
    fi
}

cli=$(find_program jpeg-archiver-cli) || fail "jpeg-archiver-cli not found (${bin_dir:-PATH})"
gui=$(find_program jpeg-archiver) || fail "jpeg-archiver not found (${bin_dir:-PATH})"

work=$(mktemp -d) || fail "cannot create a temporary directory"
gui_pid=
cleanup() {
    [[ -n $gui_pid ]] && kill "$gui_pid" 2>/dev/null
    rm -rf "$work"
}
trap cleanup EXIT

# 1. The version.
actual=$("$cli" --version) || fail "'$cli --version' exited with status $?"
[[ $actual == "jpeg-archiver-cli $expected_version" ]] ||
    fail "'$cli --version' printed '$actual', expected 'jpeg-archiver-cli $expected_version'"
echo "ok: $actual"

# 2. No missing libraries.
for program in "$cli" "$gui"; do
    libs=$(ldd "$program" 2>&1) || fail "ldd failed on $program: $libs"
    if grep -q "not found" <<<"$libs"; then
        fail "$program has missing libraries: $(grep 'not found' <<<"$libs" | tr -s ' \t\n' ' ')"
    fi
    echo "ok: ldd $program"
done

# 3. Recompress a JPEG made on this system.
input=$work/in.jpg
if command -v magick >/dev/null; then
    magick -size 640x480 plasma:fractal -quality 98 "$input"
elif command -v convert >/dev/null; then
    convert -size 640x480 plasma:fractal -quality 98 "$input"
elif command -v cjpeg >/dev/null; then
    # A plain-text PPM with some texture: smooth enough to recompress.
    awk 'BEGIN {
        print "P3\n512 512\n255"
        for (y = 0; y < 512; y++)
            for (x = 0; x < 512; x++)
                printf "%d %d %d\n", (x / 2 + (x * y) % 16) % 256, (y / 2 + (x * y) % 24) % 256, ((x + y) / 4 + (x * y) % 32) % 256
    }' | cjpeg -quality 98 >"$input"
else
    fail "no tool to make a JPEG: install ImageMagick or cjpeg"
fi
[[ -s $input ]] || fail "the test JPEG '$input' was not created"
"$cli" "$input" "$work/out.jpg" 2>"$work/cli.log" ||
    fail "jpeg-archiver-cli exited with status $?: $(cat "$work/cli.log")"
[[ -s $work/out.jpg ]] || fail "jpeg-archiver-cli wrote no output ($(cat "$work/cli.log"))"
# DONE, not COPY: the test image must really be recompressed.
[[ $(head -n 1 "$work/cli.log") == "DONE "* ]] ||
    fail "jpeg-archiver-cli did not recompress the test JPEG: $(cat "$work/cli.log")"
echo "ok: recompressed: $(cat "$work/cli.log")"

# 4. The GUI starts and keeps running.
QT_QPA_PLATFORM=offscreen "$gui" >"$work/gui.log" 2>&1 &
gui_pid=$!
sleep 5
kill -0 "$gui_pid" 2>/dev/null || {
    wait "$gui_pid"
    fail "jpeg-archiver exited within 5 s with status $?: $(cat "$work/gui.log")"
}
kill "$gui_pid"
wait "$gui_pid" 2>/dev/null
gui_pid=
echo "ok: the GUI was still running after 5 s"

echo "PASS: smoke test of jpeg-archiver $expected_version"
