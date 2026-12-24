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

// Adds a frame (what is needed of it is copied). May be called from several threads at once, and with the frames in any order:
// they are put in the order of their seconds before the avatar is made. pixels: upright, red green blue first, `channels` (3 or 4; -4: blue green red first, as
// Apple's video pictures are) bytes a pixel, `row_bytes` a row.
// clothes, others: the segmenter's two further classes, or NULL: what is worn in the hair (a bow, a clip) is among them and stays with the hair.
// landmarks: AVC_LANDMARKS x 2, pixels. hair, body, face: how surely each cell is hair, skin of the body and skin of the
// face (the phones' segmenter), mask_width x mask_height each. All frames are of one size. sharpness: avc_measure_photo's.
// seconds: when in the video. landmarks NULL: a frame that shows no usable face, taken while the head is bent down to show
// its top, or turned away (avc_film_choose_top): only the hair is made with it.
// eyes: MediaPipe's eyeLookDown, eyeLookUp and eyeBlink in this frame, each the mean of both eyes' (they say whether the person looks
// into the lens with open eyes: how far the avatar's lids rest is read from such frames), or NULL when they are not known.
// Some fifty frames that see the head from as many sides as the video has (avc_film_choose_spread). Returns 0, or 1.
int avc_maker_add(avc_maker* maker, const unsigned char* pixels, int width, int height, int channels, int row_bytes, const float* landmarks,
                  const float* hair, const float* body, const float* face, const float* clothes, const float* others, int mask_width, int mask_height,
                  float sharpness, double seconds, const float* eyes);

// A frame between two of those that show no face (avc_film_choose_links): nothing of its picture is kept but the points of detail by
// which the camera is followed from one to the next (some 0.4 MB). As avc_maker_add otherwise.
int avc_maker_add_link(avc_maker* maker, const unsigned char* pixels, int width, int height, int channels, int row_bytes,
                       const float* hair, const float* body, const float* face, const float* clothes, const float* others, int mask_width, int mask_height, double seconds);

// A further frame that sees the face from straight on (avc_film_choose_ahead), for the lids alone: among the frames of all sides there may
// be too few of them. landmarks and eyes as above. May be called from several threads at once.
void avc_maker_add_look(avc_maker* maker, const float* landmarks, const float* eyes);

// A frame in which the person bares their teeth (avc_film_choose_teeth), for the avatar's gums (tools/teeth_from_video.py does the same
// for the Mac): how much of the teeth shows is measured in it and nothing else is kept. jaw_open: MediaPipe's jawOpen. May be called
// from several threads at once. Returns 1 when the frame showed it: the face towards the camera, the teeth together, the lips well apart.
int avc_maker_add_teeth(avc_maker* maker, const unsigned char* pixels, int width, int height, int channels, int row_bytes, const float* landmarks, float jaw_open);

enum { AVC_MAKE_CAMERAS, AVC_MAKE_SURFACE, AVC_MAKE_SHAPE, AVC_MAKE_SKIN, AVC_MAKE_HAIR, AVC_MAKE_STEPS };

typedef struct {
    int surface_views;              // frames the surface is measured from (48: all that are given)
    int surface_grid;               // cells along the head's longest side (256)
    int thorough;                   // 0: the surface with fewer passes, about three times as fast (1)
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
    int eye_frames, looking;        // frames that see the face from straight on; of those, the ones that look into the lens
    double eyes_person, eyes_avatar;    // how far open the eyes are (the lids' gap over the eye's width): in those frames; the avatar's own
    double lids;                    // how much of the blink shapes the avatar holds at rest for its eyes to be the person's
    int teeth_frames;               // that showed the teeth
    double teeth_mm[2];             // how much of the upper and of the lower front teeth the gums leave bare; 0: too few frames, the usual
    double seconds[AVC_MAKE_STEPS];
    int away_placed;                // of top_placed, the frames that show the head from its side or from behind
} avc_make_report;

// Makes the avatar in out_dir (as avc_write_avatar does, with the eyes and the skin's grain). points, when not NULL, receives
// the finished head, avc_template_vertex_count x 3. Returns 0, or 1 with the reason in error.
int avc_maker_make(avc_maker* maker, const avc_template* tpl, const char* static_dir, const char* out_dir, const avc_make_options* options,
                   float* points, avc_make_report* report, char* error, size_t error_size);

#ifdef __cplusplus
}
#endif
