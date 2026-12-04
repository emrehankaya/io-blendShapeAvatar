// Runs the fitting core on a recorded capture ("fixture", written by tools/export_core.py).
// Used by the test program on the Mac and by the speed test inside the phone app, so both
// measure exactly the same work.
#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    double seconds_load_template; // reading the template pack and preparing it
    double seconds_fit;           // identity fit (best of `repeat` runs)
    double seconds_refine;        // free surface step (0 without depth)
    int vertex_count, view_count;
    double coefficient_rms;       // size of the fitted identity coefficients, as a sanity value
} avc_fixture_timing;

// use_depth 0 = photos only (the Android path), 1 = with the depth maps (iPhone TrueDepth).
// output_path may be NULL; otherwise the fitted arrays are written there as a pack.
// Returns 0 on success.
int avc_run_fixture(const char* template_path, const char* fixture_path, int use_depth, int repeat,
                    const char* output_path, avc_fixture_timing* timing, char* error, size_t error_size);

// Writes what went into a fit and what came out as one pack file, in the fixture's layout
// (v0_landmarks, v0_depth, ... plus points, coefficients, R, t), so a run on the phone can be
// replayed and checked on the Mac (tools/compare_device.py). `result` may be NULL.
#include "avatar_core.h"
int avc_save_capture(const char* path, const avc_view* views, int view_count, const avc_result* result,
                     char* error, size_t error_size);

#ifdef __cplusplus
}
#endif
