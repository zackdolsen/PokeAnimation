#!/bin/bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"
INPUT_DIR="input"
INTERMEDIATE_DIR="output"
FINAL_OUTPUT_DIR="../docs"
TEMP_DIR="$(mktemp -d ./tmp.XXXXXX)"
GIF2APNG="./gif2apng"

mkdir -p "$INTERMEDIATE_DIR" "$FINAL_OUTPUT_DIR"

for GIF in "$INPUT_DIR"/*.gif; do
    [ -e "$GIF" ] || continue

    NAME="$(basename "$GIF" .gif)"
    TEMP_GIF="$TEMP_DIR/$NAME.gif"
    INTERMEDIATE_PNG="$INTERMEDIATE_DIR/$NAME.png"
    FINAL_PNG="$FINAL_OUTPUT_DIR/$NAME.png"

    echo "Converting $NAME..."

    magick "$GIF" \
        -coalesce \
        -filter point \
        -resize 200% \
        -loop 1 \
        "$TEMP_GIF"

    "$GIF2APNG" -z2 "$TEMP_GIF" "$INTERMEDIATE_PNG"
    mv -f "$INTERMEDIATE_PNG" "$FINAL_PNG"
    rm -f "$INTERMEDIATE_PNG"

done

rm -rf "$TEMP_DIR"

echo "Done! APNG files are in $FINAL_OUTPUT_DIR"
