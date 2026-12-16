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
// A mood (AVC_FACE_MOOD, avc_controller_set_mood) goes on the speech, under the live face and the blinks; it is
// off, and the face as above, until one is set.
enum { AVC_FACE_SPEECH = 0, AVC_FACE_LIVE = 1, AVC_FACE_BLINK = 2, AVC_FACE_MOOD = 3 };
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

// A mood: a feeling on the face, and the face's own life while it idles. Off until set (it adds nothing). Once set:
//   - the feeling's expression (none for neutral; happy, sad, angry and surprised as the Facial Action Coding System
//     describes them), times `intensity` (0..1), the face going over to it in about a second when the mood changes;
//   - the life, in every mood, the feeling's own: breathing (the nostrils flare a little), the brows and the mouth's
//     corners wandering slowly, and glances (the eyes go elsewhere every second or few, often back to the one looked
//     at): down for sad, a fixed stare for angry, quick and frequent for surprised.
// While a clip below it plays (speech), the speech decides the jaw and how the lips part, press and round, and the
// feeling keeps two thirds of the mouth's corners and cheeks. A blink after it shuts wide or narrowed eyes all the same.
// The same moments give the same face: the life is worked out from the clock, the glances from a fixed seed.
enum { AVC_MOOD_NEUTRAL = 0, AVC_MOOD_HAPPY = 1, AVC_MOOD_SAD = 2, AVC_MOOD_ANGRY = 3, AVC_MOOD_SURPRISED = 4, AVC_MOOD_COUNT = 5 };
int avc_controller_add_mood(avc_controller* controller);                                   // AVC_BLEND_ADD
// Returns 0, or 1 for no such layer or mood.
int avc_controller_set_mood(avc_controller* controller, int layer, int mood, float intensity);
// Off again: the face goes back to no mood over about a second.
void avc_controller_clear_mood(avc_controller* controller, int layer);
// The mood set (AVC_MOOD_*), or -1 while off.
int avc_controller_mood(const avc_controller* controller, int layer);

// The head while the speech clip plays: how it turns (yaw, to the avatar's left), nods (pitch, down) and tilts (roll, to
// its right shoulder), degrees, for avatar::Renderer::setHeadPose. Worked out from the clip itself at its time
// (avc_controller_set_clip_time): a small dip of the head on each stressed syllable (where the jaw opens more than it
// has lately), slow turns, nods and tilts that widen while the voice goes on, and for the livelier styles a bounce with
// the syllables and quick small turns on the strongest stresses. In over the clip's first half second, out over its last;
// 0, 0, 0 while the clip does not play (the head is still when the avatar is silent). amount scales it all (1 = as made).
//   calm: nearly still, turns of up to 6 degrees, the head a little lowered;
//   happy: up to 12, tilted more (a tilted head reads as friendly), the chin up;
//   excited: up to 19, faster, bouncing with the syllables;
//   super excited: up to 28, twice as fast as happy, bouncing more and shaking on the stresses.
// The same clip time gives the same pose.
enum { AVC_HEAD_CALM = 0, AVC_HEAD_HAPPY = 1, AVC_HEAD_EXCITED = 2, AVC_HEAD_SUPER_EXCITED = 3, AVC_HEAD_STYLE_COUNT = 4 };
void avc_controller_head_pose(const avc_controller* controller, int clip_layer, int style, float amount, float pose[3]);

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
// The lids are the exception: eyeBlinkLeft and eyeBlinkRight stop at 1, a shut eye, whatever their gain (for a
// tracker that never reports a shut eye as 1: MediaPipe's blink is 0.5 to 0.75 for an eye that is shut).
// Same names and mirror as set_live; values not named keep a gain of 1. count 0 puts every gain back to 1.
void avc_controller_set_live_gains(avc_controller* controller, int layer, const char* const* names, const float* gains, int count, int mirror);
// Lips that part further than the tracker means. Some of the avatar's shapes part its lips although the same value
// does not part the lips of the tracker's own face (this rig's noseSneer lifts the upper lip 3 mm per unit, ARKit's
// does not; mouthFunnel parts the lips 13.6 mm where ARKit's parts them 9.2): with the person's mouth shut the
// tracker reports a little of each, and the avatar's lips stand 1 to 2.4 mm apart. close_per_unit: per named value,
// how much mouthClose undoes that per unit of the value (tools/eval_live_shapes.py lip_seal); set_live adds the
// sum, weighted by the values it has just been given (rest taken off, gain applied), to the avatar's mouthClose,
// but never more than `most`: this is for a mouth that is shut. A mouth that bares its teeth has a lot of the same
// shapes, and there the sum would shut lips that are meant to be apart (6 mm in one recording); 0.04 of mouthClose
// is about 1.5 mm of lips, enough for a shut mouth and nothing to an open one.
// Same names and mirror as set_live. count 0 forgets them. Nothing happens on an avatar without mouthClose.
void avc_controller_set_live_seal(avc_controller* controller, int layer, const char* const* names, const float* close_per_unit, int count, float most, int mirror);
// One value for both inner brows. ARKit and MediaPipe measure "browInnerUp" once for the two sides, so a person
// who raises one brow is reported as raising both inner brows and one outer brow. When the tracker gives
// "browInnerUp", does not give the two sides separately, and the avatar has browInnerUpLeft and browInnerUpRight,
// set_live shares the value between the sides by how far each side's outer brow is up: the side whose outer brow
// is higher gets all of it, the other (its + 0.15) / (the higher one's + 0.15) of it. Both get all of it when
// the outer brows are level, so raising both brows is unchanged.
//
// The brows, one side at a time, from a picture of the face. A face tracker's brow values need not tell the sides
// apart: ARKit on an iPhone 13 gave the two outer brows the same value whichever brow the person raised, missed
// some one-brow raises altogether, and no arithmetic on its values can undo that. The picture can.
//
// avc_brow_heights: how high each brow stands above its own eye, from the 478 points of MediaPipe's face
// landmarker given as x, y, z in one unit (pixels: x * width, y * height, z * width). Each brow is measured in two
// halves, because they move apart (a brow raised alone arches: its outer half goes as high as when both are
// raised, its inner half about half as far). heights: the person's own left brow's outer half, its inner half,
// the right brow's outer half, its inner half: the distance from the line of that eye's corners to the middle of
// that half of the brow, along the face's own up (measured in three dimensions, so a turned or tilted head changes
// it little), as a fraction of the distance between the eyes. Returns 0, or 1 when the points cannot be a face.
int avc_brow_heights(const float* landmarks_xyz, float heights[4]);
// Where a value rests, from what it has been lately: the value its lower three fifths crowd around most closely
// (the mean of the densest stretch 0.016 wide). For a brow's height: brows rest most of the time; a raise is
// among the upper values and is left out, a frown or a grin pulls the brow down only for a while. Measured once
// at the start instead, the rest is whatever the brows happened to be doing then (in one session 0.04 too high for
// one brow, a third of its whole rise). Returns 0 when count is 0.
float avc_resting_value(const float* values, int count);
// The lips' rounding, from a picture of the face. MediaPipe's own values for it fall short: on the 259 pictures of
// two iPhone recordings, against ARKit's values at the same moments, its mouthFunnel never rose (0.07 at most
// where ARKit gave up to 0.52) and its mouthPucker stayed at 0.03 to 0.18 for the light rounding of speech that
// ARKit calls 0.3 to 0.44. (A pucker made on purpose it reports in full, 0.85 to 0.97.) Rounded lips are narrower
// than resting ones, and the points show that.
//
// avc_mouth_measure: from the same 478 points as avc_brow_heights, measure[0] the mouth's width (corner to
// corner) and measure[1] how far the lips are apart in the middle (inner edges), both in three dimensions and as
// fractions of the distance between the outer eye corners, so a turned head changes them little. Returns 0, or 1
// when the points cannot be a face.
int avc_mouth_measure(const float* landmarks_xyz, float measure[2]);

// The teeth in a picture of the face, from its colours, at the middle of the mouth, as fractions of the distance between
// the outer eye corners. measure[0]: how far the two rows are apart: the longest stretch between the lips' inner edges
// that is neither row (the tongue, the dark behind the teeth), less about 3 mm for the lower lip's edge; 0 with the teeth
// together or the lips shut. measure[1]: how much of the upper teeth shows below the upper lip (with the teeth together,
// where the two rows cannot be told apart, about half of what shows of both); 0 when none does. rgb: 8 bits a channel,
// row_bytes from one row to the next; points: MediaPipe's 478 landmarks, x, y, z in that picture's pixels. Returns 0, or 1
// when the picture cannot say (the face too small, too dark, the mouth off the picture). A pale tongue put out between the
// teeth can be taken for teeth.
int avc_mouth_teeth(const unsigned char* rgb, int width, int height, int row_bytes, const float* points, float measure[2]);
// avc_lip_rounding: what the measure says of mouthPucker (rounding[0]) and mouthFunnel (rounding[1]), to be set
// beside the tracker's own two values (the larger of each is what the face does). rest_width: the mouth's width
// on the person's resting face. The mouth narrower than that by more than a hundredth counts as rounded: as a
// pucker while the lips are together, as a funnel as they part (all of it a funnel from a tenth of the eyes'
// distance apart). Nothing counts while the tracker says the mouth is pulled to one side (mouth_left,
// mouth_right: gone from 0.4), which narrows it too, and only what the tracker's own pucker leaves room for.
// Neither goes above 0.5: ARKit gave no more than 0.36 and 0.46 above rest in the pictures the gains were set on
// (3.5 and 8 per unit of narrowing), so the measure is not trusted further.
void avc_lip_rounding(float width, float opening, float rest_width, float mouth_left, float mouth_right, float tracker_pucker, float rounding[2]);
// How far each half of each brow is above where it rests (avc_brow_heights now, less its resting height), in the
// order of avc_brow_heights, for every set_live from now on; seen 0 = the picture says nothing (no face found,
// or not yet), and set_live does as described above. With it, set_live gives each side
//     max(the tracker's value * that side's share, the picture's own value) * gain
// for the outer brow (from the outer halves) and for the inner brow (from the inner halves; the avatar's two
// inner shapes, or the tracker's one value shared): a rise below 0.015 counts as none; the share is 1 for the
// brow that is up further and falls to 0 for one that is up less than a fifth as far (1 for both while neither
// is up); the picture's own value goes from 0 to 1 as the rise goes from 0.015 to 0.115 (outer) or 0.16 (inner),
// which is about what a fully raised brow measures. mirror as in set_live.
void avc_controller_set_live_brows(avc_controller* controller, int layer, const float* rise, int seen, int mirror);
// The lips' opening, from a picture of the face. MediaPipe reads lips bared over shut teeth as the upper lip raised:
// in three iPhone recordings (352 pictures, one person) against ARKit at the same moments, where ARKit gave
// mouthUpperUp 0.41 and mouthLowerDown 0.76 with the lips 16 mm apart, MediaPipe gave 0.85 and 0.14 to 0.22, and its
// jawOpen 0.04; the avatar then parted its lips about 8 mm less than the person did and showed no lower teeth. How
// far the lips are apart in the picture (avc_mouth_measure's measure[1]) follows ARKit's own mesh to 1.6 mm on average.
// avc_controller_set_live_lip_opening: how far each of the avatar's shapes parts its inner lips at the midline, mm per
// unit, in the avatar's order (avatar::Renderer::lipOpening); count 0 forgets it.
// avc_controller_set_live_lips: how far the person's lips are apart in the picture above their resting opening, as
// avc_mouth_measure gives it (a fraction of the distance between the outer eye corners; 83.6 mm per unit, fitted on
// those recordings); seen 0 = the picture says nothing. With both, set_live parts the avatar's lips as far as the
// person's where they part less: while the jaw is nearly shut (all of it at a live jawOpen weight of 0.05 or less, none
// from 0.15) with mouthLowerDownLeft and Right (to at most 1.4), then mouthUpperUpLeft and Right (to at most 0.8, where
// the template's upper lip reaches its gum line; what they cannot take is left: shut teeth do not part), and with
// jawOpen (to at most 1) for the rest. The shortfall is never taken back: lips that part further than the person's
// stay so; a value the tracker gave above those limits stays as given.
void avc_controller_set_live_lip_opening(avc_controller* controller, int layer, const float* mm_per_unit, int count);
void avc_controller_set_live_lips(avc_controller* controller, int layer, float opening, int seen);
// The person's teeth in the picture, as avc_mouth_teeth gives them (fractions of the distance between the outer eye
// corners): how far the two rows are apart, and how much of the upper one shows; seen 0 = the picture says nothing. With
// avc_controller_set_live_lips and avc_controller_set_live_lip_opening, set_live opens the avatar's jaw at least as far as
// the rows are apart before it looks at what the lips' opening still lacks (at 0 the teeth are together and the jaw stays).
// With avc_controller_set_live_upper_teeth too, it raises or lowers the upper lip (mouthUpperUpLeft and Right, 0 to 0.7)
// until as much of the avatar's upper incisors shows as of the person's.
void avc_controller_set_live_teeth(avc_controller* controller, int layer, float apart, float upper, int seen);
// How much of the avatar's upper incisors each of its shapes uncovers, mm per unit, in the avatar's order, and how much
// the resting lip leaves bare (avatar::Renderer::upperTeeth); count 0 forgets it.
void avc_controller_set_live_upper_teeth(avc_controller* controller, int layer, const float* mm_per_unit, int count, float rest_mm);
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
