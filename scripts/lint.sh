#!/usr/bin/env bash
# Formatting and static analysis of our code (core/, batch/, cli/, gui/,
# tests/); third_party/ and the files Qt generates are never touched.
#
#   scripts/lint.sh format              check the formatting (clang-format 23)
#   scripts/lint.sh format-fix          reformat the files in place
#   scripts/lint.sh tidy <build dir>    clang-tidy 23 with .clang-tidy
#   scripts/lint.sh clazy <build dir>   clazy on the Qt code
#
# tidy and clazy need <build dir>/compile_commands.json (configure with
# -DCMAKE_EXPORT_COMPILE_COMMANDS=ON) and a finished build, so that the ui_*.h
# headers exist. The tools are taken from PATH, or from $CLANG_FORMAT,
# $CLANG_TIDY and $CLAZY.
#
# Prints the findings. Exit status: 0 clean, 1 findings or a tool error,
# 2 the tool is missing or has the wrong version (scripts/check.sh reports
# that as SKIP).
set -uo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
cd "$root" || exit 1
export LC_ALL=C

# The major versions the configuration is checked with: other versions format
# some lines differently or have other checks.
format_major=23
tidy_major=23

# clazy's level0 and level1 checks (clazy 1.17), listed so that a newer clazy
# does not add checks by itself.
clazy_checks=auto-unexpected-qstringbuilder,child-event-qobject-cast,connect-3arg-lambda,\
connect-by-name,connect-non-signal,connect-not-normalized,const-signal-or-slot,\
container-anti-pattern,detaching-temporary,empty-qstringliteral,foreach,\
fully-qualified-moc-types,incorrect-emit,install-event-filter,lambda-in-connect,\
lambda-unique-connection,lowercase-qml-type-name,mutable-container-key,no-module-include,\
non-pod-global-static,overloaded-signal,overridden-signal,post-event,qcolor-from-literal,\
qdatetime-utc,qdeleteall,qenums,qfileinfo-exists,qgetenv,qhash-namespace,\
qlatin1string-non-ascii,qmap-with-pointer-key,qproperty-without-notify,qstring-arg,\
qstring-comparison-to-implicit-char,qstring-insensitive-allocation,qstring-left,qt-macros,\
range-loop-detach,range-loop-reference,readlock-detaching,returning-data-from-temporary,\
rule-of-two-soft,skipped-base-method,strict-iterators,temporary-iterator,\
unused-non-trivial-variable,use-static-qregularexpression,virtual-signal,\
writing-to-temporary,wrong-qevent-cast,wrong-qglobalstatic

jobs=$(nproc 2>/dev/null || echo 4)

usage() {
    sed -n '5,8p' "${BASH_SOURCE[0]}" | sed 's/^# *//' >&2
    exit 1
}

# need <tool> [major]: exits with 2 if the tool is missing or its major
# version differs.
need() {
    local tool=$1 major=${2:-} version
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "$tool is not on PATH"
        exit 2
    fi
    [[ -z $major ]] && return
    version=$("$tool" --version | grep -oE 'version [0-9]+' | head -n 1 | grep -oE '[0-9]+')
    if [[ $version != "$major" ]]; then
        echo "$tool is version ${version:-unknown}, the configuration needs $major"
        exit 2
    fi
}

# Our C++ sources and headers, NUL-separated: tracked and new (untracked, not
# ignored) files that exist in the working tree.
sources() {
    local file
    git ls-files -z --cached --others --exclude-standard -- '*.cpp' '*.h' ':!:third_party/**' |
        sort -zu |
        while IFS= read -r -d '' file; do
            if [[ -f $file ]]; then printf '%s\0' "$file"; fi
        done
}

# compdb <build dir>: prepares a compilation database for clang-based tools
# in <build dir>/lint/ and prints its directory. Drops GCC-only flags that
# clang rejects (Qt 6 adds -mno-direct-extern-access with GCC).
compdb() {
    local dir=$1
    if [[ ! -f $dir/compile_commands.json ]]; then
        echo "$dir/compile_commands.json is missing: configure with -DCMAKE_EXPORT_COMPILE_COMMANDS=ON" >&2
        exit 1
    fi
    mkdir -p "$dir/lint"
    # Written to a temporary file and renamed, so that a run in parallel never
    # reads a half-written database.
    local tmp
    tmp=$(mktemp "$dir/lint/compile_commands.XXXXXX") || exit 1
    if ! sed -e 's/ -mno-direct-extern-access//g' "$dir/compile_commands.json" >"$tmp" ||
        ! mv -f "$tmp" "$dir/lint/compile_commands.json"; then
        rm -f "$tmp"
        exit 1
    fi
    echo "$dir/lint"
}

# units <compdb dir> [pattern]: our translation units in the database whose
# command matches the pattern, one per line.
units() {
    local db=$1/compile_commands.json pattern=${2:-}
    python3 - "$db" "$root" "$pattern" <<'EOF'
import json, os, re, sys
db, root, pattern = sys.argv[1], sys.argv[2], sys.argv[3]
ours = re.compile(r'(core|batch|cli|gui|tests)/[^/]+\.cpp$')
seen = set()
for entry in json.load(open(db)):
    path = os.path.normpath(os.path.join(entry['directory'], entry['file']))
    rel = os.path.relpath(path, root)
    command = entry.get('command') or ' '.join(entry.get('arguments', []))
    if rel.startswith('..') or not ours.fullmatch(rel) or rel in seen:
        continue
    if pattern and not re.search(pattern, command):
        continue
    seen.add(rel)
    print(path)
EOF
}

# check_units <list>: fails if no translation unit was selected, so that a
# wrong build directory never passes as "no findings".
check_units() {
    if [[ -z $1 ]]; then
        echo "no translation units of ours in the compilation database" >&2
        exit 1
    fi
    echo "checking $(printf '%s\n' "$1" | grep -c '') translation units"
}

# report <log>: prints the findings of a clang tool with paths relative to the
# repository, and fails if there are any.
report() {
    local log=$1 findings count
    findings=$(grep -E ': (warning|error|fatal error): ' "$log" | sed "s|^$root/||" | sort -u)
    count=$(printf '%s' "$findings" | grep -c '' || true)
    if [[ $count -eq 0 ]]; then
        echo "no findings"
        return 0
    fi
    printf '%s\n' "$findings"
    echo "$count findings"
    return 1
}

[[ $# -ge 1 ]] || usage
command=$1
shift

case $command in
format | format-fix)
    tool=${CLANG_FORMAT:-clang-format}
    need "$tool" "$format_major"
    if [[ $command == format-fix ]]; then
        sources | xargs -0 "$tool" -i
        exit
    fi
    # --dry-run prints a warning for each line that would change.
    log=$(mktemp)
    trap 'rm -f "$log"' EXIT
    if sources | xargs -0 "$tool" --dry-run --Werror >"$log" 2>&1; then
        echo "formatting is clean"
        exit 0
    fi
    files=$(grep -oE '^[^:]+:[0-9]+:[0-9]+: (warning|error): ' "$log" | cut -d: -f1 |
        sed "s|^$root/||" | sort -u)
    if [[ -z $files ]]; then
        tail -n 20 "$log"
        exit 1
    fi
    echo "not formatted (run scripts/lint.sh format-fix):"
    printf '    %s\n' $files
    exit 1
    ;;
tidy)
    [[ $# -eq 1 ]] || usage
    tool=${CLANG_TIDY:-clang-tidy}
    need "$tool" "$tidy_major"
    db=$(compdb "$1") || exit 1
    log=$(mktemp)
    trap 'rm -f "$log"' EXIT
    list=$(units "$db") || exit 1
    check_units "$list"
    printf '%s\n' "$list" | tr '\n' '\0' |
        xargs -0 -P "$jobs" -n 1 "$tool" -p "$db" --quiet >"$log" 2>&1
    status=$?
    report "$log" || exit 1
    # A tool failure without a finding (for example a crash) still fails.
    [[ $status -eq 0 ]] || { tail -n 20 "$log"; exit 1; }
    ;;
clazy)
    [[ $# -eq 1 ]] || usage
    tool=${CLAZY:-clazy-standalone}
    need "$tool"
    db=$(compdb "$1") || exit 1
    log=$(mktemp)
    trap 'rm -f "$log"' EXIT
    # Only the translation units that use Qt; headers only from gui/.
    list=$(units "$db" 'QT_CORE_LIB') || exit 1
    check_units "$list"
    printf '%s\n' "$list" | tr '\n' '\0' |
        xargs -0 -P "$jobs" -n 1 "$tool" -p "$db" -checks="$clazy_checks" \
            --header-filter='.*/gui/[^/]*\.h$' --ignore-dirs='_autogen' >"$log" 2>&1
    status=$?
    report "$log" || exit 1
    [[ $status -eq 0 ]] || { tail -n 20 "$log"; exit 1; }
    ;;
*)
    usage
    ;;
esac
