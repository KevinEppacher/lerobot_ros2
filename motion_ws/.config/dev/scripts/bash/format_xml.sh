#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 1 || ! -d "$1" ]]; then
    echo "Usage: $0 <directory>" >&2
    exit 1
fi

find "$1" -regextype posix-extended -type f \
    -regex '.*\.(xml|urdf|xacro)$' \
    -print0 | while IFS= read -r -d '' file; do
    xmllint --format "$file" --output "$file"
    echo "Formatted: $file"
done
