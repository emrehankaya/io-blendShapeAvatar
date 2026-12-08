#!/bin/sh
# Runs a main class compiled by kotlinc.sh:  kotlin.sh <output folder> <main class> [arguments]
set -e
OUT="$1"; MAIN="$2"; shift; shift
STD="$(find "$HOME/.gradle/caches/modules-2/files-2.1/org.jetbrains.kotlin/kotlin-stdlib/2.4.21" -name 'kotlin-stdlib-*.jar' ! -name '*sources*' | tail -1)"
exec java -Xmx4g -cp "$OUT:$STD" "$MAIN" "$@"
