// An avatar from the frames of a video taken round the head, on the phone alone (README, "3B model telefonda"): what the Mac
// does with Object Capture and tools/avatar_from_video.py, in the shared code and without the detour over a textured
// model. The cameras are found from the frames themselves and the head's surface is measured (avatar_core_scan.h);
// the template's head is fitted to real frames with that surface as their depth, then its ears, sides, jaw and
// throat are brought to it; and the skin's colours come straight from the frames, whose cameras are known.
// Under hair the skull keeps the fitted head's shape. The hair is the measured surface's own, with the frames on it as its
// texture; its top comes from frames of the bent head, its back, which no frame shows, from the sides (short hair only).
#pragma once

#include <stddef.h>

#include "avatar_core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct avc_maker avc_maker;

// focal: the lens as the camera reports it, in pixels of the upright frames, or 0 when it is not known.
avc_maker* avc_maker_create(double focal);
void avc_maker_free(avc_maker* maker);

// Adds a frame (copied). pixels: upright, red green blue first, `channels` (3 or 4; -4: blue green red first, as
// Apple's video pictures are) bytes a pixel, `row_bytes` a row.
// landmarks: AVC_LANDMARKS x 2, pixels. hair, body, face: how surely each cell is hair, skin of the body and skin of the
// face (the phones' segmenter), mask_width x mask_height each. All frames are of one size. sharpness: avc_measure_photo's.
// seconds: when in the video. landmarks NULL: a frame that shows no usable face, taken while the head is bent down to show
// its top (avc_film_choose_top): only the hair is made with it.
// Some fifty frames that see the head from as many sides as the video has (avc_film_choose_spread). Returns 0, or 1.
int avc_maker_add(avc_maker* maker, const unsigned char* pixels, int width, int height, int channels, int row_bytes, const float* landmarks,
                  const float* hair, const float* body, const float* face, int mask_width, int mask_height, float sharpness, double seconds);

enum { AVC_MAKE_CAMERAS, AVC_MAKE_SURFACE, AVC_MAKE_SHAPE, AVC_MAKE_SKIN, AVC_MAKE_HAIR, AVC_MAKE_STEPS };

typedef struct {
    int surface_views;              // frames the surface is measured from (24)
    int surface_grid;               // cells along the head's longest side (170)
    int thorough;                   // 0: the surface with fewer passes, about three times as fast (0)
    int hair;                       // 1: with the hair (1)
    int threads;                    // 0: as many as the processor has
    void (*progress)(void* user, int step);     // called as each step begins; may be NULL
    void* user;
    const char* debug_folder;       // where to leave the surface and the cameras for looking at; may be NULL
} avc_make_options;
avc_make_options avc_make_default_options(void);

typedef struct {
    int frames, placed;             // given; whose cameras were found
    int surface_views, fit_views, skin_views;
    int hair;                       // 0: none; 1: without a cap for the top and the back; 2: with it
    int hair_triangles;
    int top_frames, top_placed;     // frames of the bent head given; whose cameras were found
    double focal;
    double camera_error, top_error; // pixels, median
    double surface_mm;              // the finished face from the measured surface, median
    double ears_mm[2];              // each ear from it, median; negative when it was left as it was
    int surface_vertices;
    double coverage;                // of the skin's texels taken from the frames
    double seconds[AVC_MAKE_STEPS];
} avc_make_report;

// Makes the avatar in out_dir (as avc_write_avatar does, with the eyes and the skin's grain). points, when not NULL, receives
// the finished head, avc_template_vertex_count x 3. Returns 0, or 1 with the reason in error.
int avc_maker_make(avc_maker* maker, const avc_template* tpl, const char* static_dir, const char* out_dir, const avc_make_options* options,
                   float* points, avc_make_report* report, char* error, size_t error_size);

#ifdef __cplusplus
}
#endif
