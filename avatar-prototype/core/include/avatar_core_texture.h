// Bakes the photos into the template's skin texture (port of avatarproto/texture.py).
//
// For every texel of the skin's UV map the 3D point on the fitted head is known. That point is
// projected into each photo; a photo contributes where the point is visible, faces the camera
// and shows facial skin. The photos' smooth lighting is divided out, their exposures are
// matched, and texels no photo sees well fall back to the person's average skin tone.
#pragma once

#include <stddef.h>

#include "avatar_core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int width, height;           // photo size, pixels
    double fx, fy, cx, cy;       // photo intrinsics
    const double* R;             // 9, row-major: x_camera = R * X + t (avc_result.rotations)
    const double* t;             // 3
    const unsigned char* pixels; // height x width x channels, red green blue first
    int channels;                // 3 or 4
    const float* landmarks;      // AVC_LANDMARKS x 2, photo pixels (used to paint over the eye openings)
    const float* skin_mask;      // mh x mw, 0..1: how surely a pixel is facial skin; may be NULL
    int mw, mh;                  // the mask may be smaller than the photo; it is stretched over it
    const float* hair_mask;      // hh x hw, 0..1: how surely a pixel is hair of the head (not a beard, not brows); may be NULL.
    int hw, hh;                  // Nothing is taken from a photo on that hair or close beside it.
} avc_texture_view;

typedef struct {
    int size;    // texture is size x size (2048)
    int delight; // divide out the photos' smooth lighting (1)
    double reach; // how far from a face landmark, in metres, a texel may still be taken from the photos (0.024, fading out
                  // over the last centimetre). Beyond it the skin is the person's median tone. A capture that also sees
                  // the face from further to the sides and from below can use more (0.07: the outside of the jaw, under
                  // the chin); its skin masks should then count the neck as skin too.
} avc_texture_options;

typedef struct {
    int size;
    unsigned char* rgb;     // size x size x 3, row 0 = top of the texture image (v = 1)
    float coverage;         // share of the skin's texels taken from the photos
    double seconds;
    float skin_tone[3];     // the person's median skin colour, 0..255
} avc_texture;

avc_texture_options avc_default_texture_options(void);

// `points`: vertex_count x 3, the fitted head (avc_result.points). Returns 0 on success.
int avc_bake_texture(const avc_template* tpl, const float* points, const avc_texture_view* views, int view_count,
                     const avc_texture_options* options, avc_texture* out, char* error, size_t error_size);
void avc_texture_free(avc_texture* texture);

#ifdef __cplusplus
}
#endif
