#!/bin/sh
# Builds the offscreen Filament renderer against the prebuilt macOS SDK in assets/filament.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
F="$HERE/../assets/filament/filament"
for m in skin eye mouth lash lidshade tear lidback hair hairscan mesh body ground place placeleaf; do
  "$F/bin/matc" -p desktop -a metal -o "$HERE/materials/$m.filamat" "$HERE/materials/$m.mat"
done
clang++ -std=c++20 -O2 -fno-rtti -I"$F/include" "$HERE/main.cpp" "$HERE/avatar_renderer.cpp" -o "$HERE/filament_render" \
  -L"$F/lib/arm64" -lfilament -lbackend -lbluegl -lbluevk -lfilabridge -lfilaflat -lutils -lgeometry \
  -lsmol-v -libl -lktxreader -limage -lbasis_transcoder -lzstd -lperfetto -labseil -lmikktspace \
  -framework Cocoa -framework Metal -framework CoreVideo -framework QuartzCore -framework IOKit -framework CoreFoundation
clang++ -std=c++20 -O2 -Wall -Wextra -isystem "$F/include" "$HERE/motion_cli.cpp" -o "$HERE/motion_cli" -L"$F/lib/arm64" -lutils
echo "built $HERE/filament_render and motion_cli"
