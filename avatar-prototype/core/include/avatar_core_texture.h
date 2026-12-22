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
                  // the face from further to the sides can use more (0.05, with below_chin: the outside of the jaw back
                  // to the ear; from about 0.065 on the ears come too, smeared); its skin masks should then count the
                  // neck as skin too.
    double below_chin; // with a reach beyond the face itself: how far under the jaw line (the face outline from one jaw
                       // corner over the chin to the other; metres along the head's up axis) the photos are still used,
                       // fading out over the centimetre above that. What lies straight under the jaw no photo sees well,
                       // so the front of the neck would come as a strip of its own under an empty band, with the collar
                       // on it. Negative: no such limit (the default).
    double detail_sigma; // 0 (the default): a texel is the weighted mean of the photos that see it. The photos never lie
                         // on the head to the hair's width, so with more than three of them that mean smears a beard.
                         // Above 0 the photos are blended in two bands: what is left of each after a blur of this many
                         // texels (8) is blended as before, the fine detail above it is taken almost wholly from the
                         // photo that sees the texel best.
    double below_fade;   // over how much of its lower end below_chin fades out, metres (0.01)
    int plain_tone;      // 1: beyond the photos nothing but the one tone, also where hair hid the face (the caller sees to it); 0
    double detail_power; // the fine detail's weights are the blend weights to this power (8)
} avc_texture_options;

typedef struct {
    int size;
    unsigned char* rgb;     // size x size x 3, row 0 = top of the texture image (v = 1)
    float coverage;         // share of the skin's texels taken from the photos
    double seconds;
    float skin_tone[3];     // the person's median skin colour, 0..255
    unsigned char* reached; // size x size, as rgb: the photos' share of each texel (255 all photo, 0 all skin tone);
                            // avc_add_skin_grain lays the person's skin grain where it is low
} avc_texture;

avc_texture_options avc_default_texture_options(void);

// `points`: vertex_count x 3, the fitted head (avc_result.points). Returns 0 on success.
int avc_bake_texture(const avc_template* tpl, const float* points, const avc_texture_view* views, int view_count,
                     const avc_texture_options* options, avc_texture* out, char* error, size_t error_size);
void avc_texture_free(avc_texture* texture);

#ifdef __cplusplus
}
#endif
