// From a prepared capture to a drawable avatar in one call: fit, texture, eye colour, avatar files.
//
// The capture comes as one pack file (see avatarproto/pack.py for the container) that the
// phone app writes after it has made the photos upright and found the face in them:
//   view_count              int32 [1]
//   v{i}_size               int32 [2]        photo width, height
//   v{i}_K                  float32 [4]      fx, fy, cx, cy
//   v{i}_landmarks          float32 [478,2]  MediaPipe face landmarks, pixels
//   v{i}_image              uint8 [h,w,3|4]  the photo, red green blue first
//   v{i}_skin_mask          float32 [mh,mw]  optional: how surely a pixel is facial skin
//   v{i}_hair_mask          float32 [hh,hw]  optional: how surely a pixel is hair of the head (kept out of the skin texture)
//   v{i}_normals, v{i}_normal_mask, v{i}_normal_rect   optional: surface normals (see avatar_core.h)
//   v{i}_depth, v{i}_depth_K                           optional: measured depth
//   texture_reach           float32 [1]      optional: avc_texture_options.reach, metres (0.024 when absent)
//   texture_below_chin      float32 [1]      optional: avc_texture_options.below_chin, metres (no limit when absent)
//   texture_detail_sigma    float32 [1]      optional: avc_texture_options.detail_sigma, texels (0, one band, when absent)
//   texture_detail_power    float32 [1]      optional: avc_texture_options.detail_power (8 when absent)
// The same file can be copied to the Mac and run there (core/tools/capture_cli) to check a phone's result.
#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int view_count, with_depth, with_normals;
    double seconds_read, seconds_fit, seconds_refine, seconds_texture, seconds_write;
    double coefficient_rms;
    float texture_coverage;
} avc_capture_report;

// result_pack_path may be NULL; otherwise the fit's inputs (without the images) and results are
// written there in the layout tools/compare_device.py reads. Returns 0 on success.
int avc_avatar_from_capture(const char* template_path, const char* capture_pack_path, const char* static_dir, const char* out_dir,
                            const char* result_pack_path, avc_capture_report* report, char* error, size_t error_size);

#ifdef __cplusplus
}
#endif
