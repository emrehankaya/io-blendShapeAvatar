#!/bin/sh
# Builds the core's test programs for this Mac: core/build/{fit_cli,texture_cli,avatar_cli,capture_cli,hair_cli,speech_cli,mood_cli,quality_cli,film_cli,scan_cli,cameras_cli,make_cli}
set -e
cd "$(dirname "$0")"
mkdir -p build
FLAGS="-std=c++17 -O2 -Wall -Wextra -Iinclude -Isrc"
# Side by side; the first that fails is reported at the end.
pids=""
build() { clang++ "$@" & pids="$pids $!"; }
build $FLAGS src/avatar_core.cpp src/fixture.cpp tools/fit_cli.cpp -o build/fit_cli
build $FLAGS src/avatar_core.cpp src/texture.cpp tools/texture_cli.cpp -o build/texture_cli
build $FLAGS src/avatar_core.cpp src/texture.cpp src/avatar.cpp src/skin_grain.cpp tools/avatar_cli.cpp -o build/avatar_cli
build $FLAGS src/avatar_core.cpp src/fixture.cpp src/texture.cpp src/avatar.cpp src/skin_grain.cpp src/hair.cpp src/capture.cpp tools/capture_cli.cpp -o build/capture_cli
build $FLAGS src/avatar_core.cpp src/hair.cpp tools/hair_cli.cpp -o build/hair_cli
build $FLAGS src/speech.cpp src/control.cpp tools/speech_cli.cpp -o build/speech_cli
build $FLAGS src/control.cpp tools/mood_cli.cpp -o build/mood_cli
build $FLAGS src/quality.cpp tools/quality_cli.cpp -o build/quality_cli
build $FLAGS src/film.cpp src/quality.cpp tools/film_cli.cpp -o build/film_cli
build -std=c++20 -O3 -ffast-math -Wall -Wextra -Iinclude -Isrc src/head_scan.cpp tools/scan_cli.cpp -o build/scan_cli
build -std=c++20 -O3 -ffast-math -Wall -Wextra -Iinclude -Isrc src/avatar_core.cpp src/head_cameras.cpp tools/cameras_cli.cpp -o build/cameras_cli
build -std=c++20 -O3 -Wall -Wextra -Iinclude -Isrc src/head_make.cpp src/head_track.cpp src/head_hair.cpp src/head_cameras.cpp src/head_scan.cpp src/avatar_core.cpp src/texture.cpp src/avatar.cpp src/skin_grain.cpp tools/make_cli.cpp -o build/make_cli
for pid in $pids; do wait "$pid"; done
echo "built core/build/fit_cli, texture_cli, avatar_cli, capture_cli, hair_cli, speech_cli, mood_cli, quality_cli, film_cli, scan_cli, cameras_cli and make_cli"
