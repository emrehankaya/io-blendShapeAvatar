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

// The person's own skin grain where no photo reached (port of tools/skin_detail.py; README, "Boyun ve omuz derisi"),
// added to an avatar that avc_write_avatar has written to out_dir. Past the photos' reach the skin is one smooth
// tone (the neck, the throat, the shoulders; the back of the head is drawn in it), and a neck without a pore looks
// like plastic. From the middle of the forehead's plain skin it takes the grain (the colour, in log, less its 3 mm
// blur) and faint blotches (3 to 14 mm), makes random-phase tiles with their spectrum (the same in every direction),
// their distribution of values and their colour, and lays these where the photos did not reach, at their true size
// in mm (a texel's size along both of the picture's axes, from where the texels lie on the avatar), blended so that
// they keep their strength (Heitz and Neyret). Rewrites out_dir/M_Face.rgba from texture->rgb, writes
// out_dir/M_BackHead.rgba (the tone with the grain) and points the M_BackHead line of out_dir/avatar.job at it.
// The drawing data (uvs.f32, indices.u32, parts.txt) is read from static_dir, the avatar's positions.f32 from out_dir.
typedef struct {
    double strength;      // 1.5: the grain's strength against the forehead's (whose calm middle is fainter than the face's skin overall)
    double mottle_gain;   // 0.15: the blotches' (they also carry the forehead's light and lines; more read as stains)
    int back_size;        // 1024: the side of the back of the head's picture
    const unsigned char* back_base;   // the back of the head before the grain, back_base_size a side, red green blue; NULL: the
    int back_base_size;               // texture's one tone
    unsigned int seed;    // 0: the same avatar always gets the same grain
} avc_skin_grain_options;

typedef struct {
    int laid;             // 1 the grain was laid; 0 too little plain skin on the forehead (nothing written)
    int patches, left_out, blotches;  // patches of plain skin the grain came from, those left out as odd, blotch patches
    int plain_texels;     // texels of plain forehead skin
    double source_mm;     // the forehead's texel, mm
    double grain_log;     // the grain's strength there (standard deviation, in log)
    int face_texels, back_texels;     // texels the grain went over
    double seconds;
} avc_skin_grain_report;

avc_skin_grain_options avc_default_skin_grain_options(void);

// `options` may be NULL (the defaults), `report` too. Returns 0 on success, also when nothing was laid.
int avc_add_skin_grain(const avc_texture* texture, const avc_skin_grain_options* options, const char* static_dir,
                       const char* out_dir, avc_skin_grain_report* report, char* error, size_t error_size);

#ifdef __cplusplus
}
#endif
