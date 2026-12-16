#!/bin/sh
# Builds the core's test programs for this Mac: core/build/{fit_cli,texture_cli,avatar_cli,capture_cli,hair_cli,speech_cli,mood_cli,quality_cli}
set -e
cd "$(dirname "$0")"
mkdir -p build
FLAGS="-std=c++17 -O2 -Wall -Wextra -Iinclude -Isrc"
clang++ $FLAGS src/avatar_core.cpp src/fixture.cpp tools/fit_cli.cpp -o build/fit_cli
clang++ $FLAGS src/avatar_core.cpp src/texture.cpp tools/texture_cli.cpp -o build/texture_cli
clang++ $FLAGS src/avatar_core.cpp src/texture.cpp src/avatar.cpp src/skin_grain.cpp tools/avatar_cli.cpp -o build/avatar_cli
clang++ $FLAGS src/avatar_core.cpp src/fixture.cpp src/texture.cpp src/avatar.cpp src/skin_grain.cpp src/hair.cpp src/capture.cpp tools/capture_cli.cpp -o build/capture_cli
clang++ $FLAGS src/avatar_core.cpp src/hair.cpp tools/hair_cli.cpp -o build/hair_cli
clang++ $FLAGS src/speech.cpp src/control.cpp tools/speech_cli.cpp -o build/speech_cli
clang++ $FLAGS src/control.cpp tools/mood_cli.cpp -o build/mood_cli
clang++ $FLAGS src/quality.cpp tools/quality_cli.cpp -o build/quality_cli
echo "built core/build/fit_cli, texture_cli, avatar_cli, capture_cli, hair_cli, speech_cli, mood_cli and quality_cli"
