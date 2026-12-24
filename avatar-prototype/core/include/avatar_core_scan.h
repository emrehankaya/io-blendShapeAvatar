// The surface of a head from the frames of a video taken round it, whose cameras are known: what Apple's Object Capture
// does for the Mac app, in the shared code, so that a phone can do it by itself (README, "3B model telefonda").
//
//   1. a depth for every pixel of every view, by matching small patches with the views beside it (PatchMatch stereo:
//      each pixel holds a small plane; good planes spread to their neighbours and are refined);
//   2. a depth that the other views' depths do not agree with is thrown away;
//   3. what is left goes into one grid of distances to the surface, together with the masks (nothing of the head lies
//      where a view sees background), and the closed surface is read from the grid.
//
// No library is needed. The views are worked on side by side, on as many threads as asked for.
#pragma once

#include <stddef.h>

#include "avatar_core.h"

#ifdef __cplusplus
extern "C" {
#endif

// What a view cannot tell: its clothes hide the hair that hangs down the back. Nothing is concluded from such a pixel, where background
// says that no head is there. (Long hair ended at the shoulders: the views from the front cut off all below.)
#define AVC_SCAN_COVERED 64

typedef struct {
    const unsigned char* rgb;       // width x height x 3, top row first
    const unsigned char* mask;      // width x height, over 127 where the head is, AVC_SCAN_COVERED where something may stand before it
    int width, height;
    double fx, fy, cx, cy;          // pixels
    double R[9], t[3];              // world -> camera, row by row; the camera looks along +z, y down
    int picture;                    // which picture this is, for avc_scan_options.memory: over 0 (0: not remembered)
} avc_scan_view;

// The depths of the pictures measured so far, for a second scan with some of the same pictures: they are what takes the time. Each is
// kept in some 1 MB. When the world has been given another size in between (every camera moved with it), its scale has to be told.
typedef struct avc_scan_memory avc_scan_memory;
avc_scan_memory* avc_scan_memory_create(void);
void avc_scan_memory_scale(avc_scan_memory* memory, double scale);
int avc_scan_memory_has(const avc_scan_memory* memory, int picture);
void avc_scan_memory_free(avc_scan_memory* memory);

// Where the cameras stood, from the frames themselves. The face's landmarks give a first guess (avc_fit: the template's
// head and a camera for every frame). Then small patches of skin, their shape in every frame known from that head, are
// looked for in the frames that see them, and cameras, places and lens are solved together until they agree (bundle
// adjustment), a few times over with an ever smaller search.
typedef struct {
    const unsigned char* rgb;       // width x height x 3
    const unsigned char* mask;      // width x height, over 127 where the head is
    const float* landmarks;         // AVC_LANDMARKS x 2, pixels
    int width, height;
    int x, y, held_width, held_height;      // when rgb holds only the part round the head: where in the frame it is (held_width 0: all of it)
    int mask_half;                  // 1: the mask is half the frame's size
} avc_scan_frame;

typedef struct {
    double focal, cx, cy, k1;       // the lens, one for all frames, pixels; k1: radial distortion of (x/z, y/z)
    double* rotations;              // frame_count x 9, translations frame_count x 3: head -> camera, in the template's
    double* translations;           // axes and size (metres)
    int* placed;                    // frame_count: 1 where enough patches were found for the camera to be trusted
    float* points;                  // the head the landmarks gave (avc_result.points): vertex_count x 3
    int frame_count, vertex_count, patches;
    double error;                   // the patches' median distance from where the cameras put them, pixels
    double seconds;
} avc_scan_cameras;

// focal: the lens as the camera reports it, pixels, or 0 when it is not known. Returns 0, or 1 with the reason in error.
int avc_scan_find_cameras(const avc_template* tpl, const avc_scan_frame* frames, int frame_count, double focal, int threads,
                          avc_scan_cameras* out, char* error, size_t error_size);
void avc_scan_cameras_free(avc_scan_cameras* cameras);

// Only the lens, for a video whose camera is not known: the same, over frames of one size that lie one after the other in
// rgb (count x height x width x 3), masks (count x height x width) and landmarks (count x AVC_LANDMARKS x 2). focal: in
// pixels of these frames. Returns 0, or 1 with the reason in error when too few of the cameras could be placed.
int avc_scan_find_focal(const avc_template* tpl, const unsigned char* rgb, const unsigned char* masks, const float* landmarks,
                        int count, int width, int height, int threads, double* focal, int* placed, char* error, size_t error_size);

// Where the head is in a picture, from what the phones' segmenter gives (selfie_multiclass: how surely each cell is hair,
// skin of the body and skin of the face; mask_width x mask_height each): the largest piece of the three together, its
// edge drawn in a little, 255 inside and 0 outside, width x height.
void avc_scan_head_mask(const float* hair, const float* body, const float* face, int mask_width, int mask_height, int width, int height,
                        unsigned char* mask);

typedef struct {
    int neighbours;                 // views each one is matched with (5)
    int iterations;                 // of the spreading and refining, at each of the two sizes (3)
    int window;                     // half the patch's width in pixels (5: 11 x 11)
    int agree;                      // how many other views have to agree with a depth (2)
    int grid;                       // cells along the longest side (256)
    int threads;                    // 0: as many as the processor has
    int covered;                    // 1: nothing is concluded from AVC_SCAN_COVERED; 0: it is background (0)
    avc_scan_memory* memory;        // depths known from it are taken, new ones added (NULL)
} avc_scan_options;
avc_scan_options avc_scan_default_options(void);

typedef struct {
    float* positions; float* normals; unsigned char* colors;     // vertex_count x 3 each
    int vertex_count;
    int* triangles;                 // triangle_count x 3
    int triangle_count;
    double seconds_depth, seconds_check, seconds_fuse, seconds_mesh;
    double kept;                    // share of the masks' pixels whose depth the other views agreed with
    double cell;                    // the grid's cell, in the world's units
} avc_scan_mesh;

// Returns 0, or 1 with the reason in error. debug_folder, when not null, receives each view's depth as raw floats.
int avc_scan_head(const avc_scan_view* views, int view_count, const avc_scan_options* options, avc_scan_mesh* out,
                  const char* debug_folder, char* error, size_t error_size);
void avc_scan_mesh_free(avc_scan_mesh* mesh);

#ifdef __cplusplus
}
#endif
