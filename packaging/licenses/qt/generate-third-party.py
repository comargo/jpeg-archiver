#!/usr/bin/env python3
"""Writes THIRD-PARTY.md: the notices of the third-party components of Qt.

    python3 -I packaging/licenses/qt/generate-third-party.py <qtbase source dir> <output file>

Reads every qt_attribution.json under <qtbase source dir>/src (not tests/,
examples/ or doc/) and writes, per component, its name, version, copyright (also
the file named by CopyrightFile), SPDX license and the full text of the license
files it names (for a component without one: the texts of its SPDX ids from the
LICENSES/ folder of the Qt source). The result is deliberately over-inclusive
(every platform, every optional component): it is shipped with every package
that bundles Qt. Exits 1 if a file or text is missing. Regenerate it from the
source of the Qt version that is bundled whenever that version changes (see
"Installing" in docs/dev/build.md). The output is deterministic.
"""

import json
import re
import sys
from pathlib import Path

SKIP_DIRS = {"tests", "examples", "doc"}


def read_text(path):
    """Strict UTF-8: invalid bytes are an error, named by file."""
    try:
        return path.read_text(encoding="utf-8").replace("\r\n", "\n").strip("\n")
    except UnicodeDecodeError as error:
        sys.exit(f"error: {path} is not valid UTF-8: {error}")


def as_list(value):
    if value is None:
        return []
    return value if isinstance(value, list) else [value]


def qt_version(source):
    conf = (source / ".cmake.conf").read_text(encoding="utf-8")
    match = re.search(r'QT_REPO_MODULE_VERSION\s+"([^"]+)"', conf)
    if not match:
        sys.exit("no QT_REPO_MODULE_VERSION in " + str(source / ".cmake.conf"))
    return match.group(1)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    source = Path(sys.argv[1]).resolve()
    output = Path(sys.argv[2])
    src = source / "src"

    components = []  # (sort key, entry, directory)
    for path in sorted(src.rglob("qt_attribution.json")):
        rel = path.relative_to(source)
        if SKIP_DIRS & set(rel.parts):
            continue
        # strict=False: some files hold raw control characters in strings;
        # a repeated key (Version) keeps its last value.
        data = json.loads(read_text(path), strict=False)
        for entry in as_list(data):
            if not isinstance(entry, dict) or "Name" not in entry:
                continue
            components.append((entry["Name"].lower(), rel.as_posix(), entry, path.parent))
    components.sort(key=lambda c: (c[0], c[1]))

    texts = {}  # license text -> number
    text_order = []
    problems = []
    body = []
    for _, rel, entry, directory in components:
        lines = ["### " + entry["Name"], ""]
        if entry.get("Version"):
            lines.append("- Version: " + str(entry["Version"]))
        if entry.get("Homepage"):
            lines.append("- Homepage: <" + entry["Homepage"] + ">")
        lines.append("- Qt source: `" + str(Path(rel).parent.as_posix()) + "`")
        # A value may hold newlines: its continuation lines stay in the list item.
        copyright_lines = [str(c).strip() for c in as_list(entry.get("Copyright"))]
        copyright_files = []
        for name in as_list(entry.get("CopyrightFile")):
            file = (directory / str(name)).resolve()
            if file.is_file():
                copyright_files.append((str(name), read_text(file)))
            else:
                problems.append(f"{entry['Name']}: copyright file {name} not found ({rel})")
        if copyright_lines:
            lines.append("- Copyright:")
            for c in copyright_lines:
                first, *rest = [line.strip() for line in c.split("\n")]
                lines.append("  - " + first)
                lines.extend("    " + line for line in rest if line)
        for name, text in copyright_files:
            lines.append(f"- Copyright file {name}:")
            lines.append("")
            lines.append("  ```text")
            lines.extend(("  " + line).rstrip() for line in text.split("\n"))
            lines.append("  ```")
        lines.append("- License: " + str(entry.get("LicenseId", entry.get("License", "unknown"))))
        refs = []
        for key in ("LicenseFile", "LicenseFiles"):
            refs.extend(str(f) for f in as_list(entry.get(key)))
        for name in refs:
            file = (directory / name).resolve()
            if not file.is_file():
                problems.append(f"{entry['Name']}: license file {name} not found ({rel})")
                continue
            text = read_text(file)
            if text not in texts:
                texts[text] = len(texts) + 1
                text_order.append(text)
            lines.append(f"- License text: {name}, see [text {texts[text]}](#license-text-{texts[text]})")
        if not refs:
            # No license file of its own (the text is in the source files): use
            # the texts of its SPDX ids from the LICENSES/ folder of the Qt source.
            license_id = str(entry.get("LicenseId", ""))
            found = False
            for spdx in re.split(r"[\s()]+", license_id):
                file = source / "LICENSES" / (spdx + ".txt")
                if spdx in ("", "AND", "OR", "WITH") or not file.is_file():
                    continue
                text = read_text(file)
                if text not in texts:
                    texts[text] = len(texts) + 1
                    text_order.append(text)
                lines.append(f"- License text: {spdx}, see [text {texts[text]}](#license-text-{texts[text]})")
                found = True
            if not found:
                problems.append(f"{entry['Name']}: no license text ({rel})")
        lines.append("")
        body.append("\n".join(lines))

    if problems:
        print("\n".join("error: " + p for p in problems), file=sys.stderr)
        sys.exit(1)

    out = [
        "# Third-party components of Qt",
        "",
        f"The Qt libraries bundled in this package contain code of the components below, "
        f"under their own licenses. The list is generated from the `qt_attribution.json` "
        f"files of qtbase {qt_version(source)} by `packaging/licenses/qt/generate-third-party.py`; "
        f"it covers every platform and optional part of qtbase, so it names more components "
        f"than the bundled build uses. Qt itself is under the LGPLv3: see `LGPL-3.0.txt` and "
        f"`NOTICE.md`.",
        "",
        "## Components",
        "",
    ]
    out.extend(body)
    out.append("## License texts")
    out.append("")
    for number, text in enumerate(text_order, 1):
        out.append(f'<a id="license-text-{number}"></a>')
        out.append(f"### Text {number}")
        out.append("")
        out.append("```text")
        out.append(text)
        out.append("```")
        out.append("")
    # LF on every platform (bytes: no newline translation).
    output.write_bytes("\n".join(out).encode("utf-8"))


main()
