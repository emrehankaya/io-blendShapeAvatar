// What the avatar's face does at a given moment: a stack of layers that each say something about
// some blendshapes, blended in order into one row of weights for the renderer. The same on iOS,
// Android and the Mac, and independent of where a layer's numbers come from (a lip-sync model's
// take, a timer, the app itself).
//
//   avc_controller* c = avc_controller_create(names, count);          // the avatar's shapes, in drawing order
//   int speech = avc_controller_add_clip(c, AVC_BLEND_REPLACE);        // a take, played against the audio's clock
//   int blink  = avc_controller_add_blink(c, 3.2, 0.16);               // on top: eyes close now and then
//   ...
//   avc_controller_set_clip(c, speech, take.avatar_frames, take.frame_count, 30);
//   every screen refresh:
//       avc_controller_set_clip_time(c, speech, seconds_of_audio_heard);   // negative while nothing plays
//       avc_controller_evaluate(c, seconds_since_start, weights);
//
// A controller is not thread safe: use it from one thread (the one that draws).
#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct avc_controller avc_controller;

enum {
    AVC_BLEND_REPLACE = 0,      // the layer's value takes the place of what is below (faded by its strength)
    AVC_BLEND_ADD = 1,          // added to what is below
    AVC_BLEND_MAX = 2,          // the larger of the two
};

avc_controller* avc_controller_create(const char* const* shape_names, int shape_count);
void avc_controller_free(avc_controller* controller);

// The stack the apps use: a speech clip (layer AVC_FACE_SPEECH), the person's own face followed
// live (AVC_FACE_LIVE), and blinks on top (AVC_FACE_BLINK: every 3.2 s, 0.16 s long). While the live
// layer is fed it takes the face over, blinks included; when it is no longer fed the face goes back
// to the speech clip and the timed blinks. *speech_layer, when given, receives AVC_FACE_SPEECH.
enum { AVC_FACE_SPEECH = 0, AVC_FACE_LIVE = 1, AVC_FACE_BLINK = 2 };
avc_controller* avc_controller_create_face(const char* const* shape_names, int shape_count, int* speech_layer);
int avc_controller_shape_count(const avc_controller* controller);
int avc_controller_shape_index(const avc_controller* controller, const char* name);      // -1 when the avatar has no such shape

// Each add_* returns the layer's number (layers are applied in the order they were added), or -1.

// A table of weights over time (one row per frame, in the avatar's order), e.g. a speech take.
// It contributes nothing until it has frames and its time is zero or more.
int avc_controller_add_clip(avc_controller* controller, int blend);
// Copies the frames in. frame_count 0 empties the layer. Returns 0 on success.
int avc_controller_set_clip(avc_controller* controller, int layer, const float* frames, int frame_count, double fps);
// More frames at the end of the clip, for a take that is still being made (streamed speech). Returns 0 on success.
int avc_controller_append_clip(avc_controller* controller, int layer, const float* frames, int frame_count, double fps);
// Where in the clip to be: frame floor(seconds * fps), held at the last frame beyond the end; negative = not playing.
void avc_controller_set_clip_time(avc_controller* controller, int layer, double seconds);

// Blinks: every `period` seconds of the controller's clock both eyes close and open within `duration` seconds.
int avc_controller_add_blink(avc_controller* controller, double period, double duration);

// Values the app sets by hand, by shape name (an expression, a test pose). Only the shapes that
// were set take part. Returns 0 when the avatar has that shape.
int avc_controller_add_values(avc_controller* controller, int blend);
int avc_controller_set_value(avc_controller* controller, int layer, const char* shape_name, float value);
void avc_controller_clear_values(avc_controller* controller, int layer);

// A layer fed live, by a face tracker for one: every update gives the whole face anew, and the layer
// follows it with a short lag (smooth_seconds, e.g. 0.05) so that a jittery tracker does not make the
// face tremble. It counts only while it is being fed: after about 0.4 s without an update it fades out.
int avc_controller_add_live(avc_controller* controller, int blend, double smooth_seconds);
// The face as the tracker sees it now. names: the tracker's own names for its values, either as the
// avatar spells them ("eyeBlinkLeft") or as ARKit does ("eyeBlink_L"); values the avatar has no shape
// for are ignored, shapes the tracker does not give rest at 0. mirror != 0 swaps left and right, for an
// avatar that faces the person like a mirror.
void avc_controller_set_live(avc_controller* controller, int layer, const char* const* names, const float* values, int count, int mirror);
// The tracker's values while the person's face is at rest. A tracker seldom reports 0 for a resting face
// (a jaw a little open, brows a little down, differently for every person and camera angle), and the
// avatar would rest with that expression. With the rest known, every value given to set_live afterwards
// counts from its rest: (value - rest) / (1 - rest), not below 0, so that rest is 0 and full is still 1.
// Same names and mirror as set_live. A rest above 0.6 is taken as 0.6. count 0 forgets the rest.
void avc_controller_set_live_rest(avc_controller* controller, int layer, const char* const* names, const float* values, int count, int mirror);
// How strongly the avatar answers the tracker, per value: what set_live is given (after its rest is taken off)
// is multiplied by the gain before it becomes the shape's weight; a weight may then pass 1. For a tracker whose
// value 1 means more or less movement than the avatar's shape makes at weight 1 (ARKit's brows move its own
// face mesh up to twice as far as this rig's brow shapes move the avatar: tools/eval_live_shapes.py).
// Same names and mirror as set_live; values not named keep a gain of 1. count 0 puts every gain back to 1.
void avc_controller_set_live_gains(avc_controller* controller, int layer, const char* const* names, const float* gains, int count, int mirror);
// One value for both inner brows. ARKit and MediaPipe measure "browInnerUp" once for the two sides, so a person
// who raises one brow is reported as raising both inner brows and one outer brow. When the tracker gives
// "browInnerUp", does not give the two sides separately, and the avatar has browInnerUpLeft and browInnerUpRight,
// set_live shares the value between the sides by how far each side's outer brow is up: the side whose outer brow
// is higher gets all of it, the other (its + 0.15) / (the higher one's + 0.15) of it. Both get all of it when
// the outer brows are level, so raising both brows is unchanged.
// 0..1: how much the live layer counts right now (0 when it is not being fed).
float avc_controller_live_activity(const avc_controller* controller, int layer);

// How strongly a layer counts, 0..1 (1 when added); for fading a layer in and out.
void avc_controller_set_strength(avc_controller* controller, int layer, float strength);

// The weights for this moment: `now` is the controller's own clock in seconds (it drives the
// blinks); `weights` receives shape_count values.
void avc_controller_evaluate(const avc_controller* controller, double now, float* weights);

#ifdef __cplusplus
}
#endif
