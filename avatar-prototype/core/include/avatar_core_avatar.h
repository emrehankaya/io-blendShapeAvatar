// Writes a fitted, textured head as the files the renderer draws (filament_renderer/).
//
// What differs from person to person is written to `out_dir`: positions.f32, normals.f32,
// M_Face.rgba (the skin texture) and avatar.job (the avatar's lines of a render job: where
// its files are, the mesh size, the look-at point and one line per part with its colour).
// What is the same for everyone (texture coordinates, triangles, blendshape deltas, ambient
// occlusion, the list of parts) is read from `static_dir`, exported once per template by
// tools/export_core.py.
#pragma once

#include <stddef.h>

#include "avatar_core.h"
#include "avatar_core_texture.h"

#ifdef __cplusplus
extern "C" {
#endif

// The person's eye colour (0..255), from the iris ring in the most frontal photo.
void avc_iris_color(const avc_texture_view* views, int view_count, float rgb[3]);

// The person's own eyes, added to an avatar that avc_write_avatar has written to out_dir (port of
// avatarproto/texture.py eye_picture): the iris as a round picture and the colour of the white of the eye,
// both read from the most frontal photo, and how large the iris is. Writes out_dir/iris.rgba and the lines
// "iris iris.rgba <side> <radius in metres>" and "sclera r g b" (0..1) at the end of out_dir/avatar.job; the
// renderer paints an iris from the iris part's colour when the iris line is missing (too little of the eyes
// showed in the photo). `points` is the fitted head. Returns 0 on success; `made_picture` (may be NULL) tells
// whether the photo gave a picture.
int avc_add_eyes(const avc_template* tpl, const float* points, const avc_texture_view* views, int view_count,
                 const char* out_dir, int* made_picture, char* error, size_t error_size);

// texture_rgb: size x size x 3, as avc_bake_texture returns it. skin_tone and iris_rgb: 0..255.
// Returns 0 on success.
int avc_write_avatar(const avc_template* tpl, const float* points, const unsigned char* texture_rgb, int texture_size,
                     const float skin_tone[3], const float iris_rgb[3], const char* static_dir, const char* out_dir,
                     char* error, size_t error_size);

#ifdef __cplusplus
}
#endif
