#!/bin/sh
# The clothes and their folds in every pose, three at a time (about four minutes): tools/body/clothes.sh
cd "$(dirname "$0")/../.." || exit 1
B="nice /Applications/Blender.app/Contents/MacOS/Blender -b --factory-startup --disable-autoexec -P tools/body/garments.py --"
run() { $B "$@" 2>&1 | grep "Error\|line [0-9]\|CLOTH"; }
# tools/body/clothes.sh shirt: only the shirt again
if [ "$1" != "shirt" ]; then run jeans; fi
run shirt
if [ "$1" != "shirt" ]; then
run jeans legForward35 legForward90 legBack20 &
run jeans legOut30 knee60 &
run jeans knee120 backBend &
wait
fi
run shirt armOut45 armOut90 armOut140 armForward45 armForward90 &
run shirt armForward150 armBack30 legForward35 legForward90 legBack20 &
run shirt legOut30 backTurn backLean backBend backArch &
wait
