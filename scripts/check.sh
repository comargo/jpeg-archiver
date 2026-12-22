#!/usr/bin/env bash
# Runs the checks of "Checking a change" in docs/dev/build.md with quiet output:
# one line per stage, the failing lines of a failed stage, and the compiler
# warnings of the -Wall -Wextra build. Also checks the formatting and runs
# clang-tidy and clazy (scripts/lint.sh). Full logs go to build-check/<stage>.log.
# Exit status: 0 if every stage passed, 1 otherwise.
set -uo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
cd "$root" || exit 1

logdir=build-check
mkdir -p "$logdir"
rm -f "$logdir"/*.log
# English compiler and tool messages, so the patterns below match.
export LC_ALL=C
export CMAKE_BUILD_PARALLEL_LEVEL=${CMAKE_BUILD_PARALLEL_LEVEL:-$(nproc 2>/dev/null || echo 4)}

status=0

# Prints the lines that explain a failure: compiler and CMake errors, failed
# tests with their assertion lines, sanitizer reports. Falls back to the tail.
failing_lines() {
    local log=$1 lines
    lines=$(grep -E -A4 \
        -e ': (fatal )?error[: ]' -e '^CMake Error' -e 'ERROR: ' \
        -e ': Failure$' -e '\[  FAILED  \]' -e '\*\*\*(Failed|Exception)' \
        -e 'runtime error:' -e '^SUMMARY: ' -e 'No such file' "$log" |
        grep -v -E '^\[[0-9]+/[0-9]+\] ' | head -n 40)
    if [[ -n $lines ]]; then
        printf '%s\n' "$lines"
    else
        tail -n 20 "$log"
    fi | sed 's/^/    /'
}

# run <stage> <command...>: runs the command with output to the stage's log.
run() {
    local stage=$1; shift
    local log=$logdir/$stage.log
    if "$@" >"$log" 2>&1; then
        echo "PASS $stage"
        return 0
    fi
    echo "FAIL $stage (log: $log)"
    failing_lines "$log"
    status=1
    return 1
}

skip() { echo "SKIP $1: $2"; }

# run_lint <stage> <scripts/lint.sh arguments...>: exit status 2 (the tool is
# missing or has the wrong version) is SKIP; a failure prints the findings.
run_lint() {
    local stage=$1; shift
    local log=$logdir/$stage.log rc
    "$root/scripts/lint.sh" "$@" >"$log" 2>&1
    rc=$?
    case $rc in
    0) echo "PASS $stage" ;;
    2) skip "$stage" "$(head -n 1 "$log")" ;;
    *)
        echo "FAIL $stage (log: $log)"
        head -n 40 "$log" | sed 's/^/    /'
        status=1
        ;;
    esac
}

finish() {
    if [[ $status -eq 0 ]]; then echo "RESULT PASS"; else echo "RESULT FAIL"; fi
    exit $status
}

# run_tests <stage> <build dir>: runs ctest, or reports SKIP if no test is
# registered, so an empty suite never counts as a pass.
run_tests() {
    local stage=$1 dir=$2 line
    if ! grep -q -E 'Total Tests: [1-9]' <<<"$(ctest -N --test-dir "$dir" 2>/dev/null)"; then
        skip "$stage" "no tests registered"
        return
    fi
    run "$stage" ctest --test-dir "$dir" --output-on-failure
    line=$(grep -E 'tests passed' "$logdir/$stage.log" | tail -n 1)
    [[ -n $line ]] && echo "     $line"
}

# 0. Formatting: needs no build.
run_lint format format

toolchain=()
if [[ -f conanfile.py ]]; then
    if ! command -v conan >/dev/null 2>&1; then
        echo "FAIL conan-install: conan is not on PATH (see docs/dev/build.md)"
        status=1
    elif run conan-install conan install . --build=missing -s build_type=Debug; then
        toolchain=(-DCMAKE_TOOLCHAIN_FILE="$root/build/Debug/generators/conan_toolchain.cmake")
    fi
    if [[ $status -ne 0 ]]; then
        skip "all other stages" "conan install failed"
        finish
    fi
fi

# 1. Warnings and sanitizers. --clean-first rebuilds every file, so the
#    warning list is complete, not only the files changed since the last run.
#    The compilation database is for clang-tidy and clazy.
flags="-Wall -Wextra -fsanitize=address,undefined"
export ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=1}
export UBSAN_OPTIONS=${UBSAN_OPTIONS:-halt_on_error=1:print_stacktrace=1}
if run configure-asan cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug "${toolchain[@]}" \
        -DCMAKE_C_FLAGS="$flags" -DCMAKE_CXX_FLAGS="$flags" -DCMAKE_EXPORT_COMPILE_COMMANDS=ON; then
    build_ok=0
    run build-asan cmake --build build-asan --clean-first || build_ok=1
    warnings=$(grep -E ': warning: ' "$logdir/build-asan.log" | sed "s|^$root/||" | sort -u)
    count=$(printf '%s' "$warnings" | grep -c '' || true)
    echo "WARNINGS $count (-Wall -Wextra build)"
    [[ -n $warnings ]] && printf '%s\n' "$warnings" | sed 's/^/    /'
    if [[ $build_ok -eq 0 ]]; then
        run_tests test-asan build-asan
        # Static analysis needs the build: the ui_*.h headers are generated.
        run_lint tidy tidy build-asan
        run_lint clazy clazy build-asan
    else
        skip test-asan "build failed"
        skip tidy "build failed"
        skip clazy "build failed"
    fi
else
    skip build-asan "configure failed"
    skip test-asan "configure failed"
    skip tidy "configure failed"
    skip clazy "configure failed"
fi

# 2. Build without the GUI, if the project has the option.
if grep -q 'BUILD_GUI' CMakeLists.txt; then
    if ! run configure-nogui cmake -S . -B build-nogui -DCMAKE_BUILD_TYPE=Debug -DBUILD_GUI=OFF \
            "${toolchain[@]}"; then
        skip build-nogui "configure failed"
        skip test-nogui "configure failed"
    elif ! run build-nogui cmake --build build-nogui; then
        skip test-nogui "build failed"
    else
        run_tests test-nogui build-nogui
    fi
else
    skip nogui "CMakeLists.txt has no BUILD_GUI option"
fi

finish
