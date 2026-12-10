// A person's own hair, from the capture itself (port of avatarproto/hair.py; the reasons are written there and in
// the README, "Saç").
//
// The fitted head is the template's bald one. What the capture holds of the hair is enough for a surface: where the
// hair is (the segmenter the skin texture already uses marks it in every photo), how far it stands off the scalp
// (the depth sensor measures the hair's surface and the fitted skull says where the scalp is under it; where the hair
// shows beyond the skull's outline in a photo, the outline says the same without any depth), and what it looks like
// (the photos). So:
//
//   the shell    the scalp's own triangles pushed out along their normals by a thickness for every vertex, measured
//                where a photo sees it and carried smoothly over the top and the back of the head, which no photo of
//                a capture sees. Its texture's alpha is the photos' own hairline.
//   the curtain  hair that hangs down beside the neck, as a surface of its own round the neck: for every direction
//                round the head's upright axis and every height from the ears down, how far out the depth sensor
//                measured the hair's outer face; carried round the back from the two sides. Only with depth: without
//                it hair that hangs down is carried by the neck and the shoulders, like the scalp carries the rest.
//
// Both are surfaces, not strands.
#pragma once

#include <stddef.h>

#include "avatar_core.h"

#ifdef __cplusplus
extern "C" {
#endif

// One photo of the capture, as the skin texture takes it (avc_texture_view), with what the hair needs besides.
// The masks are the segmenter's confidences (MediaPipe's multiclass selfie segmenter: 1 hair, 2 body skin, 3 face
// skin), each in its own size and stretched over the photo; a pixel belongs to a class where that is above a half.
typedef struct {
    int width, height;           // photo size, pixels
    double fx, fy, cx, cy;       // photo intrinsics
    const double* R;             // 9, row-major: x_camera = R * X + t (avc_result.rotations)
    const double* t;             // 3
    const unsigned char* pixels; // height x width x channels, red green blue first
    int channels;                // 3 or 4
    const float* landmarks;      // AVC_LANDMARKS x 2, photo pixels; may be NULL (the first view that has them gives the
                                 // heights of the mouth and of the brows on the head: give the front photo first)
    const float* hair_mask;      // hh x hw
    int hw, hh;
    const float* face_mask;      // fh x fw: facial skin
    int fw, fh;
    const float* body_mask;      // bh x bw: skin of the body (the neck); may be NULL
    int bw, bh;
    const float* depth;          // dh x dw, metres along the optical axis, 0 or NaN where nothing was measured; may be
    int dw, dh;                  // NULL. Covers the photo's whole field of view (it is stretched over the photo).
} avc_hair_view;

typedef struct {
    int texture_size; // the shell's texture is 2 * size wide and size high, the curtain's size wide and size / 2 high (1024)
    int use_depth;    // 0: as on a phone without a depth sensor, the thickness from the hair's outline alone (1)
    int carried;      // 1: hair that hangs down is carried by the neck and the shoulders even when there is depth (0)
} avc_hair_options;

typedef struct {
    int made;                // 1: hair was found and written
    int hangs_down;          // the hair hangs down below the mouth's height (long hair)
    int curtain;             // ...and a curtain carries it
    int head_vertices, hair_vertices, measured_vertices;
    int shell_vertices, shell_triangles, curtain_vertices, curtain_triangles;
    double typical_mm, most_mm;                     // the shell's thickness: the median of what was measured, and the greatest
    float shell_from_photos, curtain_from_photos;   // the share of each texture's hair that a photo gave the colour of
    double seconds;
} avc_hair_report;

avc_hair_options avc_default_hair_options(void);

// Adds the hair to an avatar that avc_write_avatar has written to out_dir. `points` is the fitted head. Writes
// hair_shell.u8 and hair_shell.rgba (and hair_curtain.u8, hair_curtain.rgba when a curtain was made), and one line
// for each at the end of out_dir/avatar.job:
//     hair <mesh file> <vertices> <indices> <texture file> <width> <height>
// The mesh file holds, one after the other: positions (float32 x 3 a vertex, the renderer's axes), normals (the
// same), texture coordinates (float32 x 2, across and down the picture), for every vertex the drawn vertex of the
// avatar it moves with (int32; -1: it stands still) and the triangles (uint32 x 3). The texture is RGBA8, top row
// first; its alpha says where there is hair (cut at a half).
// A head on which no hair is found (shaven, or the segmenter saw none) gets no files and no lines: made = 0.
// Returns 0 on success. `report` may be NULL.
int avc_add_hair(const avc_template* tpl, const float* points, const avc_hair_view* views, int view_count,
                 const avc_hair_options* options, const char* out_dir, avc_hair_report* report, char* error, size_t error_size);

#ifdef __cplusplus
}
#endif
