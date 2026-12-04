// Fits the head template to a person's photos (and depth maps, when the phone has a depth
// sensor). Plain C interface over a dependency-free C++17 implementation, so the same code
// is called from Swift on iOS and through JNI on Android.
//
// The reference implementation is avatarproto/fit.py; tools/compare_core.py checks this
// library against it on the same inputs.
#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AVC_LANDMARKS 478 /* MediaPipe Face Landmarker points, in its order */

typedef struct avc_template avc_template;

// One photograph of the person, upright.
typedef struct {
    int width, height;        // photo size, pixels
    double fx, fy, cx, cy;    // photo intrinsics, pixels
    const float* landmarks;   // AVC_LANDMARKS x 2: x, y in photo pixels

    // Optional: surface normals predicted for the photo, in camera axes (x right, y down,
    // z away from the camera). The map may cover only a rectangle of the photo:
    //   map pixel = (photo pixel - n_origin) * n_scale
    const float* normals;     // nh x nw x 3, or NULL
    const float* normal_mask; // nh x nw, 0..1 (how far to trust each pixel), or NULL
    int nw, nh;
    double n_origin_x, n_origin_y, n_scale;

    // Optional: measured depth (TrueDepth), metres along the optical axis; 0 or NaN where
    // the sensor saw nothing. Has its own pixel grid and intrinsics.
    const float* depth;       // dh x dw, or NULL
    int dw, dh;
    double dfx, dfy, dcx, dcy;
} avc_view;

typedef struct {
    int iterations;       // Gauss-Newton rounds (8)
    double prior_weight;  // pull towards the average face (10)
    double normal_weight; // surface-normal term, used when views carry normals (2)
    double depth_weight;  // measured-depth term, used when views carry depth (1)
    int refine_surface;   // after the fit, move the skin towards the measured depth (1)
    double smoothness;    // smoothness of that step (8)
} avc_options;

typedef struct {
    int vertex_count;
    float* points;        // vertex_count x 3: the person's neutral face, metres, template axes
    float* points_basis;  // the same before the free surface step (identity basis only)
    int mode_count;
    double* coefficients; // identity coefficients
    int view_count;
    double* rotations;    // view_count x 9, row-major: x_camera = R * X + t
    double* translations; // view_count x 3
    double seconds_fit, seconds_refine;
} avc_result;

// Returns NULL and fills `error` on failure.
avc_template* avc_template_load(const char* path, char* error, size_t error_size);
void avc_template_free(avc_template* tpl);
int avc_template_vertex_count(const avc_template* tpl);

avc_options avc_default_options(void);

// Returns 0 on success. `out` is filled with arrays owned by the library: release them with
// avc_result_free.
int avc_fit(const avc_template* tpl, const avc_view* views, int view_count, const avc_options* options,
            avc_result* out, char* error, size_t error_size);
void avc_result_free(avc_result* result);

#ifdef __cplusplus
}
#endif
