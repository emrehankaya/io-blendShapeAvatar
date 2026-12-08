#!/bin/sh
# Copies one avatar (a folder written by the phone or by core/build/avatar_cli) and the drawing data all avatars
# share into Assets/Resources/avatar, as .bytes files Unity packs into the player.
#   sh prepare.sh <avatar folder> [mouthClose added to every pose, as the app's log line "AVATAR lips at rest" gives it]
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
dst="$here/Assets/Resources/avatar"
mkdir -p "$dst"
for f in positions.f32 normals.f32; do cp "$1/$f" "$dst/$(basename "$f" .f32).bytes"; done
cp "$1/M_Face.rgba" "$dst/face.bytes"
cp "$1/avatar.job" "$dst/job.txt"
cp "$root/assets/core/render_ict/uvs.f32" "$dst/uvs.bytes"
cp "$root/assets/core/render_ict/indices.u32" "$dst/indices.bytes"
cp "$root/assets/core/render_ict/deltas.f32" "$dst/deltas.bytes"
cp "$root/assets/core/render_ict/blendshapes.txt" "$dst/names.txt"
echo "lipdose ${2:-0}" > "$dst/config.txt"
mkdir -p "$here/Assets/Env"
cp "$root/assets/hdri/reading_room_2k.hdr" "$here/Assets/Env/sky.hdr"
cp "$root/assets/hdri/reading_room_2k.hdr" "$here/Assets/Env/reflection.hdr"
ls -la "$dst"
