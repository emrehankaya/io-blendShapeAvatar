// How good a photo of a face is for making the avatar from, as numbers: so that of several photos
// taken of the same pose the best can be kept (the capture screens take a few at each pose).
//
// Three things are measured, all from the photo and the face landmarks found in it:
//   sharpness   how much fine detail the face holds. The face (the landmarks' box) is brought to a
//               fixed width of 512 cells, so that the number does not depend on how large the face is
//               in the photo; within the landmarks' outline the root mean square of the Laplacian is
//               taken and divided by the mean brightness, times 100. A photo blurred by movement or
//               missed focus scores lower. Photos of one pose can be compared; photos in different
//               light or of different people only roughly.
//   eyes_open   the lids' opening over the eye's width, the mean of the two eyes. Resting open eyes: 0.20 and
//               more; shut: 0.10 and less.
//   mouth_open  the gap between the lips over the mouth's width. Shut: 0.03 and less; clearly open: 0.12 and more.
//               Both widths are taken as fixed shares of the face's height along its midline (forehead to chin:
//               0.162 for an eye, 0.294 for the mouth, what they are seen from the front), not as seen in the
//               photo: a width narrows as the head turns, the midline and the openings do not, so the two
//               numbers mean the same in the front and the side views of a capture.
// score puts them together: the sharpness, lessened to a fifth as the eyes shut and to a half as the
// mouth opens (the avatar is fitted to a resting face and takes its eyes' picture from the photos).
#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float sharpness;
    float eyes_open;
    float mouth_open;
    float score;
    int face_width;     // the landmarks' box in the photo, pixels
} avc_photo_quality;

// pixels: the upright photo, row by row, `channels` bytes a pixel (1: grey; 3 or 4: red, green, blue first).
// landmarks: AVC_LANDMARKS (478) x 2, x and y in photo pixels, as the fit takes them.
// Returns 0 on success; otherwise the reason is in `error`.
int avc_measure_photo(const unsigned char* pixels, int width, int height, int channels, const float* landmarks,
                      avc_photo_quality* quality, char* error, size_t error_size);

// The score for the three measures (what avc_measure_photo puts in `score`).
float avc_quality_score(float sharpness, float eyes_open, float mouth_open);

// Which of `count` photos of one pose to keep: the highest score, the earliest among equals. -1 for none.
int avc_best_photo(const avc_photo_quality* candidates, int count);

#ifdef __cplusplus
}
#endif
