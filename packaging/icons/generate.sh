#!/usr/bin/env bash
# Regenerates the PNG sizes and the Windows .ico from jpeg-archiver.svg.
# Needs rsvg-convert (librsvg) and ImageMagick (magick). Commit the result.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"
sizes=(16 24 32 48 64 128 256)
files=()
for s in "${sizes[@]}"; do
    mkdir -p "${s}x${s}"
    rsvg-convert -w "$s" -h "$s" jpeg-archiver.svg -o "${s}x${s}/jpeg-archiver.png"
    files+=("${s}x${s}/jpeg-archiver.png")
done
magick "${files[@]}" jpeg-archiver.ico
