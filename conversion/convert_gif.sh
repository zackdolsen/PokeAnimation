#!/bin/bash

INPUT="$1"
OUTPUT="$2"

magick "$INPUT" \
  -coalesce \
  -filter point \
  -resize 200% \
  -loop 1 \
  temp.gif

gif2apng temp.gif "$OUTPUT"

rm temp.gif
