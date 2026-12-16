#!/bin/sh
# Builds the cartoon lab's viewer and materials for this Mac.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"; F="$HERE/../assets/filament/filament"
for m in "$HERE"/materials/*.mat; do "$F/bin/matc" -p desktop -a metal -o "${m%.mat}.filamat" "$m"; done
[ "$1" = materials ] && exit 0
clang++ -std=c++20 -O2 -fno-rtti -I"$F/include" "$HERE/viewer.cpp" -o "$HERE/viewer" -L"$F/lib/arm64" -lfilament -lbackend -lbluegl -lbluevk -lfilabridge -lfilaflat -lutils -lgeometry \
  -lsmol-v -libl -lktxreader -limage -lbasis_transcoder -lzstd -lperfetto -labseil -lmikktspace -framework Cocoa -framework Metal -framework CoreVideo -framework QuartzCore -framework IOKit -framework CoreFoundation
