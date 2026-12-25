// Layered blendshape control. See avatar_core_control.h.
#include "avatar_core_control.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace {

// ---- a round of the waiting (see "waiting" below) ---------------------------------------------------------------------
// Where the eyes go and the head after them, from `at` seconds into the round until the next look.
struct IdleLook {
    double at = 0;
    float sacc = 0;                                     // seconds the eyes take to get there
    float gaze_from[2] = {0, 0}, gaze_to[2] = {0, 0};   // where they look, degrees: x to the avatar's left, y up
    double head_at = 0;                                 // when the head sets off after them
    float head_for = 0.5f;                              // and how long it takes
    float head_from[3] = {0, 0, 0}, head_to[3] = {0, 0, 0};   // the head's share of the look: yaw, pitch (down), roll
    int kind = 0;                                       // AVC_IDLE_LOOK ... AVC_IDLE_UP
};
// A moment of the face: in over `attack` seconds, held, out over `release`.
struct IdleMoment { double at = 0; float attack = 0, hold = 0, release = 0, amount = 1; int kind = 0, side = 0; };
// A blink: shut over `close` seconds (`depth` of the way), held, open over `open`.
struct IdleBlink { double at = 0; float depth = 1, close = 0.08f, hold = 0.03f, open = 0.17f; };
// The head held a new way: from `from` to `to` (yaw, pitch, roll) over `lasts` seconds.
struct IdleHold { double at = 0; float lasts = 0; float from[3] = {0, 0, 0}, to[3] = {0, 0, 0}; };
struct IdleScript {
    int mood = -1, round = -1;
    std::vector<IdleLook> looks;
    std::vector<IdleMoment> moments;
    std::vector<IdleBlink> blinks;
    std::vector<IdleHold> holds;
};
// Shape lists beyond the kinds' own: the smile to the right, and the sad's brows (inner brows up, not a flash).
// The face's action units this controller drives (see "feelings").
enum { AU1, AU2, AU4, AU5, AU6, AU7, AU9, AU10, AU12, AU14, AU15, AU17, AU20, AU23, AU24, AU25, AU26, AU43, AU_COUNT };
// A feeling on the face: since when it comes (on) and since when it is let go (off, or never), where each of its
// muscles was when it came (start: what was left of it from before), its own noise (seed) and which side leads.
struct Feeling {
    bool ever = false, held = false;
    double on = -1e9, off = 1e18;
    float start[AU_COUNT] = {};
    unsigned int seed = 1;
    float side = 0;
    // How slowly it comes and lives, and how slowly it goes (avc_controller_set_mood_feel): as they were when it was asked for and when
    // it was let go. Read anew in every picture, a face half way through a change jumped when the pace was changed (25 Dec 2026).
    float pace = 1, leaving = 1;
};
const int IDLE_SMIRK_RIGHT = AVC_IDLE_KIND_COUNT, IDLE_SAD_BROWS = AVC_IDLE_KIND_COUNT + 1, IDLE_LISTS = AVC_IDLE_KIND_COUNT + 2;

struct Layer {
    enum Kind { Clip, Blink, Values, Live, Mood } kind = Clip;
    int blend = AVC_BLEND_REPLACE;
    float strength = 1;
    // Clip
    std::vector<float> frames;
    int frame_count = 0;
    double fps = 30, time = -1;
    std::vector<float> teeth_mm, parts_mm;     // avc_controller_set_speech_teeth
    float teeth_rest = 0;
    // The head with the speech (avc_controller_head_pose) through its spring: where it is and how fast it goes, at which
    // clip time and in which style it was last asked for.
    mutable float talk_head[3] = {0, 0, 0}, talk_speed[3] = {0, 0, 0};
    mutable double talk_seen = -1;
    mutable int talk_style = -1;
    // Blink
    double period = 3.2, duration = 0.16;
    // Values
    std::vector<float> values;
    std::vector<unsigned char> set;
    // Live: `values` is where the tracker says the face is; `shown` follows it; `activity` fades the layer in and out.
    double smooth = 0.05;
    mutable std::vector<float> shown;
    mutable float activity = 0;
    mutable bool fresh = false;         // fed since the last evaluate
    mutable double fed_at = -1e9, seen_at = -1e9;
    std::vector<float> rest;            // Live: the tracker's value for each shape while the person's face rests
    std::vector<float> gain;            // Live: what a shape's value is multiplied by after its rest is taken off
    float inner_rest = 0, inner_gain = 1;   // the same two for the tracker's one value for both inner brows
    std::vector<float> seal;            // Live: mouthClose to add per unit of a shape whose avatar version parts the lips too far
    float seal_most = 0;                // and the most of it
    bool brows_seen = false;            // Live: a picture of the face says how far each brow is up
    float brow_rise[4] = {0, 0, 0, 0};  // that rise, for the avatar's left brow (outer half, inner half) and its right
    std::vector<float> lip_mm;          // Live: mm each avatar shape parts the inner lips per unit (avc_controller_set_live_lip_opening)
    bool lips_seen = false;             // Live: a picture of the face says how far the lips are apart
    float lip_open = 0;                 // that opening above the person's resting one, a fraction of the eyes' distance
    bool teeth_seen = false;            // Live: the picture says how far the two rows of teeth are apart
    float teeth_apart = 0;              // that distance, a fraction of the eyes' distance
    float upper_shown = 0;              // how much of the upper teeth shows in the picture, likewise
    std::vector<float> upper_mm;        // Live: mm of the upper incisors each avatar shape uncovers per unit
    float upper_rest = 0;               // and how much of them the avatar's lip leaves bare at rest
    int yields_to = -1;                 // a layer that silences this one in proportion to its activity (blinks under a live face)
    // Mood (avc_controller_set_mood): the feeling asked for, and each feeling's share of the face's life now (the
    // waiting, the breath); off until a mood is first set. The feelings' faces: `feelings` below. `set`: how far a shape
    // is the mouth's and left to the speech while it talks (2: all of it, 1: a third of it, 0: none).
    bool mood_on = false;
    int mood = 0;
    float intensity = 1;
    mutable float mix[5] = {0, 0, 0, 0, 0};
    mutable float talk = 0;              // 0..1: how much a clip below this layer is playing (eases in and out)
    mutable double mood_seen = -1e9;     // the clock at the last evaluate
    // Waiting: per kind of moment its shapes (shape, weight); each feeling's round, made when first needed; when the
    // waiting began on the controller's clock; and what it gave at the last evaluate.
    std::vector<std::pair<int, float>> idle_face[IDLE_LISTS];
    mutable IdleScript scripts[5];
    mutable double idle_origin = -1, idle_now = -1;
    mutable int idle_round = 0;
    mutable float idle_head[3] = {0, 0, 0};
    mutable float idle_share = 0;        // how far the waiting's blinks stand in for a blink layer's
    mutable float settle = 0;            // 0..1: the speech under way, eased over half a second (eyes back, head to rest)
    // The feelings on the face (see "feelings"): each one's performance, the action units' shapes on each side and on
    // both, the feeling asked for last and its intensity (and the intensity shown, following it); the feelings' shares
    // of the life; and the blink, the head's gesture and the eyes' jump that come with a change.
    mutable Feeling feelings[5];
    std::vector<std::pair<int, float>> au_left[AU_COUNT], au_right[AU_COUNT], au_both[AU_COUNT];
    mutable int face_mood = -1;
    mutable float face_amount = 0, amount_shown = 1;
    mutable double mix_at = -1e9;
    mutable float mix_for = 1, mix_from[5] = {0, 0, 0, 0, 0};
    mutable unsigned int change_seed = 0x2545f491u;
    mutable double change_at = -1e9, change_blink = -1e9;
    mutable int change_to = -1;
    mutable float change_side = 1, change_blink_for = 1;
    mutable int gaze_owner = -1;         // the feeling whose round the eyes follow, and when they last jumped to another's
    mutable double gaze_switch = -1e9;
    mutable float gaze_switch_from[2] = {0, 0}, gaze_last[2] = {0, 0};
    float pace = 1, noise = 1;           // avc_controller_set_mood_feel
    mutable float head_at[3] = {0, 0, 0}, head_speed[3] = {0, 0, 0};    // the waiting's head through its spring
    mutable bool head_sprung = false;
    mutable double breath_phase = 0;     // breaths so far (each feeling breathes at its own pace; the phase goes on)
};

// "eyeBlink_L" (ARKit's spelling) -> "eyeBlinkLeft"; with mirror, left and right change places.
std::string avatar_name(std::string name, bool mirror) {
    auto ends = [&](const char* tail) {
        size_t n = std::char_traits<char>::length(tail);
        return name.size() >= n && name.compare(name.size() - n, n, tail) == 0;
    };
    if (ends("_L")) name.replace(name.size() - 2, 2, "Left");
    else if (ends("_R")) name.replace(name.size() - 2, 2, "Right");
    if (mirror) {
        if (ends("Left")) name.replace(name.size() - 4, 4, "Right");
        else if (ends("Right")) name.replace(name.size() - 5, 5, "Left");
    }
    return name;
}

// The brows in a picture (avc_brow_heights), as a fraction of the distance between the eyes: a rise below
// BROW_NONE is the measurement's own unrest; a brow raised as far as it goes rises by BROW_FULL_OUTER at its
// outer half and BROW_FULL_INNER at its inner half (one person, both brows up: 0.103 and 0.149 where ARKit
// said 0.89 and 0.94).
const float BROW_NONE = 0.015f, BROW_FULL_OUTER = 0.115f, BROW_FULL_INNER = 0.16f;

// The lips' opening in the picture (avc_mouth_measure) in mm: 83.6 mm per unit of the eyes' distance (a straight-line
// fit against ARKit's mesh on 352 pictures, mean error 1.6 mm). While the live jawOpen weight is at most LIP_JAW_SHUT
// the shortfall goes to the lips, none of it from LIP_JAW_OPEN, and the rest to the jaw. Less than LIP_MM_NONE is not
// counted.
const float LIP_MM_PER_EYES = 83.6f, LIP_JAW_SHUT = 0.05f, LIP_JAW_OPEN = 0.15f, LIP_MM_NONE = 0.5f;
// The most the upper lip is raised to make up an opening: mouthUpperUp raises its inner edge 8.2 mm per unit (both
// sides). At 0.8, the cap until 14 Dec 2026, the lip went up to the gum line the renderer now pulls back to the
// person's (avatar::Renderer's retractGums, about 10 mm from the biting edge), and the whole of the upper teeth showed:
// the user found them too long, where in the same grin their own lip covered part of theirs. At 0.5 the lip stays
// some 4 mm under that line, as on the user's (drawn and compared, 14 Dec 2026). The lower lip may go past its
// shape's 1, to LIP_LOWER_MOST: at 1 the lower teeth showed as a thin band under the upper ones where the user's showed
// about as much as the upper ones; at 1.3 to 1.5 the shape still looks right (drawn and compared, 14 Dec 2026).
const float LIP_UPPER_MOST = 0.5f, LIP_LOWER_MOST = 1.4f;

// The teeth in the picture (avc_mouth_teeth). Teeth are less red than everything else between the lips: in two
// recordings of one person (15 Dec 2026; a laptop's camera in an office, a phone's at arm's length) the share of red
// over green, (R - G) / R, was 0.25 to 0.40 on the teeth and 0.45 to 1 on the tongue, in the dark behind the teeth and
// on the lips; their skin was 0.31 to 0.37 in both. So a tooth is at most TOOTH_REDDER redder than the skin, which holds
// in a redder light too. Darker than INSIDE_DARK of the skin is never a tooth. The line where shut teeth meet and the lower
// lip's own edge look like the inside too, so INSIDE_MARGIN of the eyes' distance (about 3 mm) does not count.
const float TOOTH_REDDER = 0.08f, INSIDE_DARK = 0.35f, INSIDE_MARGIN = 0.036f;
// The upper teeth that show, as fractions of the eyes' distance: how far above the lip's found edge the search starts
// (2.5 mm), and, with the teeth together, up to which length a stretch of teeth is the upper row alone (6 mm) and from
// which it is both (9 mm).
const float UPPER_ABOVE = 0.03f, UPPER_ALONE = 0.072f, UPPER_BOTH = 0.108f;
// The most the upper lip is raised for the teeth the picture shows.
const float UPPER_SHOW_MOST = 0.7f;
// mm between the avatar's upper and lower incisors at jawOpen 1: the lower row comes down 34.4 mm, and the renderer
// brings the two rows some 5.5 mm nearer (avatar::Renderer's teethWithLips).
const float JAW_TEETH_MM = 29.0f;

float smoothstep(float x) {
    x = std::min(std::max(x, 0.0f), 1.0f);
    return x * x * (3 - 2 * x);
}

// ---- feelings (avc_controller_set_mood) -------------------------------------------------------------------------------
// A feeling is not a pose but a performance: the face's muscles (the Facial Action Coding System's action units, AU)
// each come on in their own time, rise to a peak, relax to what the face holds while the feeling lasts, and keep
// living there: the whole expression swelling and easing together in slow waves, each muscle a little on its own, the
// two sides not quite alike; and now and then the feeling's own moments (a smile that comes back stronger, a silent
// laugh; a wave of grief with a trembling chin; a flare of anger at the nose and lips; surprise looking again). Going
// over to another feeling, the face first lets the old one go (each muscle relaxing in its own time) and, for a
// moment, rests; the new one comes after (surprise does not wait). Built here from scratch over this rig's 51 shapes.
//
// The action units, as this rig's shapes (weights at the unit's full strength; L/R: the unit's side).
struct AUShape { const char* name; float weight; };
struct AUDef { AUShape left[4], right[4], both[3]; };
const AUDef AU_DEFS[AU_COUNT] = {
    // AU1 inner brow raiser
    {{{"browInnerUpLeft", 1}}, {{"browInnerUpRight", 1}}, {}},
    // AU2 outer brow raiser
    {{{"browOuterUpLeft", 1}}, {{"browOuterUpRight", 1}}, {}},
    // AU4 brow lowerer
    {{{"browDownLeft", 1}}, {{"browDownRight", 1}}, {}},
    // AU5 upper lid raiser
    {{{"eyeWideLeft", 1}}, {{"eyeWideRight", 1}}, {}},
    // AU6 cheek raiser (and the lower lid with it)
    {{{"cheekSquintLeft", 1}, {"eyeSquintLeft", 0.35f}}, {{"cheekSquintRight", 1}, {"eyeSquintRight", 0.35f}}, {}},
    // AU7 lid tightener
    {{{"eyeSquintLeft", 1}}, {{"eyeSquintRight", 1}}, {}},
    // AU9 nose wrinkler (this rig's noseSneer lifts the upper lip 3 mm per unit: half of it, the lips kept together)
    {{{"noseSneerLeft", 0.5f}}, {{"noseSneerRight", 0.5f}}, {{"mouthClose", 0.06f}}},
    // AU10 upper lip raiser
    {{{"mouthUpperUpLeft", 0.6f}}, {{"mouthUpperUpRight", 0.6f}}, {}},
    // AU12 lip corner puller
    {{{"mouthSmileLeft", 1}}, {{"mouthSmileRight", 1}}, {}},
    // AU14 dimpler
    {{{"mouthDimpleLeft", 1}}, {{"mouthDimpleRight", 1}}, {}},
    // AU15 lip corner depressor
    {{{"mouthFrownLeft", 1}}, {{"mouthFrownRight", 1}}, {}},
    // AU17 chin raiser
    {{}, {}, {{"mouthShrugLower", 1}, {"mouthShrugUpper", 0.25f}}},
    // AU20 lip stretcher
    {{{"mouthStretchLeft", 1}}, {{"mouthStretchRight", 1}}, {}},
    // AU23 lip tightener
    {{}, {}, {{"mouthRollLower", 0.4f}, {"mouthRollUpper", 0.3f}, {"mouthPucker", 0.1f}}},
    // AU24 lip pressor
    {{{"mouthPressLeft", 1}}, {{"mouthPressRight", 1}}, {{"mouthClose", 0.05f}}},
    // AU25 lips part
    {{{"mouthLowerDownLeft", 0.5f}, {"mouthUpperUpLeft", 0.15f}}, {{"mouthLowerDownRight", 0.5f}, {"mouthUpperUpRight", 0.15f}}, {}},
    // AU26 jaw drop
    {{}, {}, {{"jawOpen", 1}}},
    // AU43 lids drooping
    {{{"eyeBlinkLeft", 1}}, {{"eyeBlinkRight", 1}}, {}},
};
// A muscle's part in a feeling: its peak and what it holds (strength), and when (seconds, at pace 1): after the feeling
// begins (delay), rising to the peak (rise), staying there (hold), easing to what it holds (settle); how much it
// swells and eases with the feeling's waves (wave, a share), and how long it takes to let go (release).
struct AUPart { int au; float peak, keep, delay, rise, hold, settle, wave, release; };
struct FeelingDef {
    AUPart parts[9];
    int count;
    float rest_before;              // seconds the face rests between letting the last feeling go and this one coming
};
const FeelingDef FEELINGS[5] = {
    // neutral: nothing of its own; the face at rest (the waiting's life goes on).
    {{}, 0, 0.4f},
    // happy: a felt smile. The corners first, the cheeks and the eyes after (the Duchenne smile: without the eyes it
    // reads as polite); at the peak the lips part and the brows lift a little; then a softer smile that keeps coming back.
    {{{AU12, 0.78f, 0.55f, 0.00f, 1.3f, 1.0f, 2.8f, 0.30f, 2.2f},
      {AU6, 0.62f, 0.42f, 0.25f, 1.4f, 1.0f, 2.8f, 0.30f, 2.6f},
      {AU25, 0.30f, 0.06f, 0.35f, 0.9f, 0.7f, 1.8f, 0.40f, 1.2f},
      {AU26, 0.05f, 0.00f, 0.40f, 0.9f, 0.6f, 1.6f, 0.40f, 1.0f},
      {AU14, 0.18f, 0.12f, 0.15f, 1.2f, 1.0f, 2.5f, 0.30f, 2.0f},
      {AU2, 0.12f, 0.05f, 0.30f, 1.0f, 0.8f, 2.0f, 0.30f, 1.5f},
      {AU10, 0.08f, 0.02f, 0.35f, 1.0f, 0.6f, 1.8f, 0.30f, 1.2f}}, 7, 0.4f},
    // sad: the inner brows up and drawn in (the grief muscles) first, the lids heavy, then the corners down and the chin
    // up, the lips pressed a little; slowly.
    {{{AU1, 0.70f, 0.50f, 0.00f, 2.2f, 1.6f, 3.2f, 0.35f, 2.8f},
      {AU4, 0.30f, 0.20f, 0.25f, 2.2f, 1.6f, 3.0f, 0.30f, 2.6f},
      {AU43, 0.24f, 0.18f, 0.50f, 2.6f, 1.5f, 3.0f, 0.20f, 2.4f},
      {AU15, 0.55f, 0.40f, 0.70f, 2.6f, 1.5f, 3.0f, 0.30f, 3.0f},
      {AU17, 0.40f, 0.25f, 0.90f, 2.4f, 1.5f, 3.0f, 0.35f, 2.6f},
      {AU24, 0.15f, 0.10f, 1.10f, 2.0f, 1.5f, 3.0f, 0.30f, 2.2f}}, 6, 0.9f},
    // angry: brows down at once, a hard stare (the upper lids up, then tightening), the nose and upper lip up, the lips
    // pressed and tightened.
    {{{AU4, 0.85f, 0.65f, 0.00f, 1.0f, 1.2f, 2.2f, 0.25f, 2.4f},
      {AU5, 0.28f, 0.08f, 0.10f, 0.7f, 0.8f, 1.6f, 0.30f, 1.2f},
      {AU7, 0.50f, 0.36f, 0.20f, 1.0f, 1.2f, 2.0f, 0.30f, 2.0f},
      {AU9, 0.22f, 0.08f, 0.25f, 0.9f, 0.7f, 1.8f, 0.40f, 1.6f},
      {AU10, 0.12f, 0.05f, 0.30f, 0.9f, 0.7f, 1.8f, 0.40f, 1.4f},
      {AU24, 0.55f, 0.40f, 0.35f, 1.1f, 1.2f, 2.0f, 0.30f, 2.0f},
      {AU23, 0.30f, 0.20f, 0.45f, 1.1f, 1.2f, 2.0f, 0.30f, 2.0f},
      {AU17, 0.20f, 0.15f, 0.50f, 1.2f, 1.2f, 2.0f, 0.30f, 2.0f}}, 8, 0.5f},
    // surprised: brows and lids up at once, the jaw dropping after; held only a moment, then easing to an amazed,
    // interested face.
    {{{AU1, 0.90f, 0.35f, 0.00f, 0.38f, 1.0f, 2.6f, 0.30f, 2.0f},
      {AU2, 0.85f, 0.30f, 0.00f, 0.38f, 1.0f, 2.6f, 0.30f, 2.0f},
      {AU5, 0.75f, 0.15f, 0.03f, 0.32f, 0.8f, 2.0f, 0.30f, 1.6f},
      {AU26, 0.28f, 0.06f, 0.12f, 0.45f, 0.9f, 2.2f, 0.30f, 1.6f},
      {AU25, 0.30f, 0.10f, 0.10f, 0.40f, 0.9f, 2.2f, 0.30f, 1.6f},
      {AU20, 0.10f, 0.03f, 0.15f, 0.45f, 0.8f, 2.0f, 0.30f, 1.4f}}, 6, 0.0f},
};
// The feelings' own moments, coming every so often while the feeling lasts (seconds, at pace 1): in, held (least to
// most), out; and what they add to the muscles. Happy: the smile comes back stronger (and one time in four a silent
// laugh: the jaw and the head bobbing four times a second); sad: a wave of grief, the inner brows and the chin rising, the
// chin trembling; angry: a flare at the nose and lips; surprised: looking again.
struct FeelingMoment { float every_min, every_max, in, hold_min, hold_max, out, head; struct { int au; float add; } adds[5]; };
const FeelingMoment FEELING_MOMENTS[5] = {
    {0, 0, 0, 0, 0, 0, 0, {}},
    {5.0f, 12.0f, 0.7f, 0.8f, 2.0f, 1.6f, -0.8f, {{AU12, 0.25f}, {AU6, 0.28f}, {AU25, 0.12f}, {AU26, 0.03f}, {AU2, 0.05f}}},
    {6.0f, 14.0f, 1.1f, 1.0f, 2.2f, 2.2f, 1.2f, {{AU1, 0.30f}, {AU4, 0.15f}, {AU17, 0.25f}, {AU15, 0.15f}, {AU43, 0.10f}}},
    {5.0f, 11.0f, 0.45f, 0.6f, 1.2f, 1.6f, 1.0f, {{AU4, 0.15f}, {AU9, 0.25f}, {AU10, 0.10f}, {AU24, 0.20f}, {AU7, 0.15f}}},
    {3.5f, 8.0f, 0.3f, 0.3f, 0.6f, 1.3f, -1.0f, {{AU1, 0.25f}, {AU2, 0.25f}, {AU5, 0.30f}, {AU26, 0.04f}, {AU25, 0.05f}}},
};

// The face's own life while it idles, per feeling (neutral, happy, sad, angry, surprised):
//   breath: seconds a breath takes, and how far the nostrils flare with it (noseSneer);
//   unrest: how much each of the feeling's shapes wanders about its weight (a share of it), and how far the brows and
//           the mouth's corners wander on their own (weight);
//   rest_y: where the eyes rest up or down from the one looked at (+ up, degrees);
//   speed: seconds the feeling's share of the life (the waiting, the breath, where the eyes rest) takes to come in.
struct MoodLife { float breath, nostril, wander, drift, rest_y, speed; };
const MoodLife MOOD_LIFE[5] = {
    {4.2f, 0.05f, 0.10f, 0.04f, 0.0f, 2.5f},
    {3.8f, 0.05f, 0.12f, 0.05f, 0.5f, 2.2f},
    {5.4f, 0.04f, 0.08f, 0.03f, -7.5f, 3.2f},
    {3.2f, 0.08f, 0.07f, 0.03f, 0.0f, 2.0f},
    {3.4f, 0.07f, 0.10f, 0.05f, 1.0f, 1.4f},
};

// With a new feeling the head moves too, and comes back to how the feeling holds it: down (+) or up, tilted to one side
// or the other; seconds in, held, out. Surprise pulls the head back quickly; joy lifts and tilts it; sadness lowers it
// slowly; anger lowers the chin. And often a blink (seconds after the change; its length; how often).
struct Gesture { float pitch, roll, in, hold, out, blink_after, blink_for, blink_chance; };
const Gesture FEELING_GESTURE[5] = {
    {0.6f, 1.0f, 1.6f, 1.0f, 2.6f, 0.30f, 1.0f, 0.6f},
    {-1.4f, 2.0f, 1.6f, 1.2f, 2.8f, 0.40f, 1.0f, 0.6f},
    {1.8f, 1.5f, 2.6f, 2.0f, 3.8f, 0.50f, 1.5f, 0.8f},
    {1.4f, 0.5f, 1.2f, 1.2f, 2.8f, 0.30f, 0.9f, 0.5f},
    {-2.5f, 0.6f, 0.8f, 0.6f, 2.6f, 1.20f, 1.0f, 0.5f},
};

// Smooth noise in -1..1: values at whole seconds / period, eased between them. Each `channel` its own.
float hash01(unsigned int x) {
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return float(x & 0xffffff) / float(0xffffff);
}
float wander(double t, float period, unsigned int channel) {
    double s = t / period;
    double k = std::floor(s);
    float f = smoothstep(float(s - k));
    unsigned int i = unsigned(int64_t(k) & 0x7fffffff);
    float a = hash01(i * 7919u + channel * 104729u), b = hash01((i + 1) * 7919u + channel * 104729u);
    return 2 * (a + (b - a) * f) - 1;
}
float next_random(unsigned int& seed) {
    seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
    return float(seed & 0xffffff) / float(0xffffff);
}

// ---- waiting (avc_controller_idle_*) ---------------------------------------------------------------------------------
// A person waiting for someone, from what is known of how people look and move when nothing is asked of them:
//   - Gaze: they look at the one in front of them most of the time, moving between that person's eyes and mouth in
//     steps of a degree or two, and look away every several seconds for one to four (gaze aversion; longer and more
//     often down when sad, seldom and briefly when angry). The eyes jump to the new place in a saccade that takes
//     about 21 ms plus 2.2 ms per degree; for a shift of more than about ten degrees the head follows 30 to 100 ms
//     later and takes much of it (more the wider it is), over 0.3 to 0.8 s, while the eyes turn back in their
//     sockets to keep on the target (the vestibulo-ocular reflex). So the eyes lead and the head settles after them.
//   - Blinks: about 15 to 20 a minute at rest, at uneven intervals (never two the same), each about a quarter of a
//     second, the lid coming down faster than it goes up; wide shifts of the gaze bring a blink with them more often
//     than not; now and then two close together, or one that does not shut the eye fully. Fewer when angry or startled
//     (a stare), slower when sad.
//   - The head: never still (a slow sway of a degree or so, and the breath lifting the chin a little), and every
//     half minute or so it settles a new way: turned or tilted a few degrees, the chin up or down.
//   - The face: small moments that come and go, a soft smile (often on looking back at the one waited for), a quick
//     raise of the brows, the lips pressed or rolled in (moistened), a swallow, a sigh (a deeper breath in, the brows
//     up a little, the lips parting as it goes out), a smile to one side; and the feelings' own.
// Per feeling (neutral, happy, sad, angry, surprised):
//   look_min, look_max: seconds on the one looked at before looking elsewhere;
//   glance, away, down, up: how often each kind of look elsewhere comes (shares);
//   reach: how far those looks go (1 = as made below); head: the head's share of them (1 = as made below);
//   tempo: how slowly the head moves (1 = as made below); chin: the head held lower (+) or higher (-), degrees;
//   tilt: how far it tilts each time it settles a new way, degrees;
//   blink_every: mean seconds between blinks; blink_for: how long they take (1 = about 0.27 s);
//   rate: per minute, the face's moments by kind (AVC_IDLE_SMILE ... AVC_IDLE_SQUINT; looks and posture unused);
//   back_smile, back_brows: the chance of a smile, a flash of the brows, on looking back at the one waited for.
struct IdleStyle {
    float look_min, look_max, glance, away, down, up, reach, head, tempo, chin, tilt, blink_every, blink_for;
    float rate[AVC_IDLE_KIND_COUNT];
    float back_smile, back_brows;
};
const IdleStyle IDLE_STYLES[5] = {
    // neutral: calm; looks at the one waited for, now and then about the room.
    {3.5f, 9.0f, 0.30f, 0.35f, 0.22f, 0.13f, 1.0f, 1.0f, 1.1f, 0.0f, 3.0f, 4.3f, 1.0f,
     {0, 0, 0, 0, 0, 0.6f, 0.7f, 1.2f, 1.0f, 0.7f, 0.8f, 0, 0, 0.6f, 0.3f, 0}, 0.12f, 0.12f},
    // happy: smiles come often, mostly on looking back; the head held higher and tilted more.
    {3.0f, 8.0f, 0.35f, 0.35f, 0.15f, 0.15f, 1.0f, 1.1f, 0.95f, -1.5f, 4.5f, 4.0f, 0.95f,
     {0, 0, 0, 0, 0, 1.6f, 1.0f, 0.4f, 0.7f, 0.4f, 0.6f, 0, 0, 0.8f, 0.2f, 0}, 0.45f, 0.25f},
    // sad: looks down most of the time it looks away, and back for short; slow; sighs and swallows.
    {1.8f, 4.5f, 0.10f, 0.20f, 0.62f, 0.08f, 0.8f, 0.85f, 1.45f, 4.0f, 3.5f, 4.4f, 1.3f,
     {0, 0, 0, 0, 0, 0, 1.0f, 1.4f, 0.8f, 2.0f, 1.2f, 0, 0, 0.1f, 0, 0}, 0, 0},
    // angry: stares long, glances off briefly with little of the head, blinks seldom; presses the lips, sneers.
    {6.0f, 14.0f, 0.55f, 0.30f, 0.15f, 0.0f, 0.7f, 0.6f, 0.85f, 1.5f, 1.5f, 5.5f, 0.9f,
     {0, 0, 0, 0, 0, 0, 0, 2.4f, 0.4f, 1.0f, 0.5f, 1.4f, 0, 0, 0.6f, 0}, 0, 0},
    // surprised: looks about quickly and often, brows up again and again, eyes widening, few blinks.
    {2.0f, 5.0f, 0.50f, 0.38f, 0.06f, 0.06f, 1.1f, 1.0f, 0.8f, -1.0f, 2.5f, 6.5f, 0.9f,
     {0, 0, 0, 0, 0, 0.3f, 2.0f, 0.5f, 0.7f, 0.5f, 0.9f, 0, 1.4f, 0.2f, 0.2f, 0}, 0.1f, 0.35f},
};
// The face's moments: their shapes at full amount (left and right alike unless said), and how they go
// (attack, the least and the most held, release; seconds). The sigh is worked out on its own (idle_moment).
struct IdleShape { const char* name; float weight; };
const IdleShape IDLE_SMILE_SHAPES[] = {{"mouthSmileLeft", 0.3f}, {"mouthSmileRight", 0.3f}, {"cheekSquintLeft", 0.15f},
    {"cheekSquintRight", 0.15f}, {"eyeSquintLeft", 0.06f}, {"eyeSquintRight", 0.06f}, {"mouthDimpleLeft", 0.05f},
    {"mouthDimpleRight", 0.05f}, {nullptr, 0}};
const IdleShape IDLE_BROWS_SHAPES[] = {{"browInnerUpLeft", 0.32f}, {"browInnerUpRight", 0.32f}, {"browOuterUpLeft", 0.3f},
    {"browOuterUpRight", 0.3f}, {"eyeWideLeft", 0.08f}, {"eyeWideRight", 0.08f}, {nullptr, 0}};
const IdleShape IDLE_PRESS_SHAPES[] = {{"mouthPressLeft", 0.32f}, {"mouthPressRight", 0.32f}, {"mouthShrugLower", 0.1f},
    {"mouthClose", 0.02f}, {nullptr, 0}};
const IdleShape IDLE_LIPS_SHAPES[] = {{"mouthRollLower", 0.38f}, {"mouthRollUpper", 0.12f}, {nullptr, 0}};
const IdleShape IDLE_SWALLOW_SHAPES[] = {{"mouthRollLower", 0.14f}, {"mouthPressLeft", 0.18f}, {"mouthPressRight", 0.18f},
    {"mouthShrugLower", 0.16f}, {nullptr, 0}};
// This rig's noseSneer lifts the upper lip (see the angry face): little of it, and the lips kept together.
const IdleShape IDLE_SNEER_SHAPES[] = {{"noseSneerLeft", 0.12f}, {"noseSneerRight", 0.12f}, {"browDownLeft", 0.15f},
    {"browDownRight", 0.15f}, {"mouthClose", 0.04f}, {"mouthPressLeft", 0.1f}, {"mouthPressRight", 0.1f}, {nullptr, 0}};
const IdleShape IDLE_WIDE_SHAPES[] = {{"eyeWideLeft", 0.3f}, {"eyeWideRight", 0.3f}, {"browOuterUpLeft", 0.12f},
    {"browOuterUpRight", 0.12f}, {"browInnerUpLeft", 0.1f}, {"browInnerUpRight", 0.1f}, {nullptr, 0}};
const IdleShape IDLE_SMIRK_SHAPES[] = {{"mouthSmileLeft", 0.2f}, {"mouthDimpleLeft", 0.12f}, {"cheekSquintLeft", 0.08f},
    {"mouthLeft", 0.05f}, {nullptr, 0}};
const IdleShape IDLE_SMIRK_RIGHT_SHAPES[] = {{"mouthSmileRight", 0.2f}, {"mouthDimpleRight", 0.12f}, {"cheekSquintRight", 0.08f},
    {"mouthRight", 0.05f}, {nullptr, 0}};
const IdleShape IDLE_SQUINT_SHAPES[] = {{"eyeSquintLeft", 0.16f}, {"eyeSquintRight", 0.16f}, {"browDownLeft", 0.08f},
    {"browDownRight", 0.08f}, {"cheekSquintLeft", 0.04f}, {"cheekSquintRight", 0.04f}, {nullptr, 0}};
const IdleShape IDLE_SAD_BROWS_SHAPES[] = {{"browInnerUpLeft", 0.35f}, {"browInnerUpRight", 0.35f}, {"browDownLeft", 0.1f},
    {"browDownRight", 0.1f}, {nullptr, 0}};
const IdleShape IDLE_SIGH_SHAPES[] = {{nullptr, 0}};
const IdleShape* const IDLE_SHAPES[IDLE_LISTS] = {
    nullptr, nullptr, nullptr, nullptr, nullptr, IDLE_SMILE_SHAPES, IDLE_BROWS_SHAPES, IDLE_PRESS_SHAPES, IDLE_LIPS_SHAPES,
    IDLE_SIGH_SHAPES, IDLE_SWALLOW_SHAPES, IDLE_SNEER_SHAPES, IDLE_WIDE_SHAPES, IDLE_SMIRK_SHAPES, IDLE_SQUINT_SHAPES, nullptr,
    IDLE_SMIRK_RIGHT_SHAPES, IDLE_SAD_BROWS_SHAPES};
struct IdleTiming { float attack, hold_min, hold_max, release; };
const IdleTiming IDLE_TIMING[AVC_IDLE_KIND_COUNT] = {
    {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0},
    {0.5f, 1.0f, 3.5f, 0.9f},       // smile
    {0.12f, 0.15f, 0.3f, 0.35f},    // brows (sad: below)
    {0.25f, 0.5f, 1.8f, 0.5f},      // press
    {0.2f, 0.25f, 0.6f, 0.35f},     // lips
    {1.2f, 0.2f, 0.3f, 2.0f},       // sigh: in, held, out
    {0.15f, 0.2f, 0.3f, 0.3f},      // swallow
    {0.2f, 0.3f, 0.8f, 0.6f},       // sneer
    {0.15f, 0.3f, 0.6f, 0.6f},      // wide
    {0.4f, 0.8f, 2.0f, 0.7f},       // smirk
    {0.3f, 0.8f, 2.0f, 0.5f},       // squint
    {0, 0, 0, 0}};
const IdleTiming IDLE_SAD_BROWS_TIMING = {0.6f, 1.5f, 3.0f, 1.0f};

float minimum_jerk(float x) {
    x = std::min(std::max(x, 0.0f), 1.0f);
    return x * x * x * (10 + x * (6 * x - 15));
}
unsigned int idle_seed(int mood, int round, unsigned int salt) {
    unsigned int x = unsigned(mood) * 0x9e3779b9u ^ unsigned(round) * 0x85ebca6bu ^ salt * 0xc2b2ae35u;
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return x ? x : 1u;
}
float uniform(unsigned int& seed, float a, float b) { return a + (b - a) * next_random(seed); }

// How long the eyes take to jump `amplitude` degrees. A real saccade takes about 21 ms plus 2.2 ms a degree (up to 600
// degrees a second); drawn at 30 to 60 frames a second that is one or two pictures, and the eyes seemed to jump about
// (17 Dec 2026). So: 80 ms plus 6 ms a degree (a 20-degree look in 0.2 s, at most about 190 degrees a second).
float saccade_time(float amplitude) { return 0.08f + 0.006f * amplitude; }

// Where a look has the head (its share of the look) at `u`.
void idle_look_head(const IdleLook& k, double u, float head[3]) {
    float f = k.head_for > 0 ? minimum_jerk(float((u - k.head_at) / k.head_for)) : 1.0f;
    for (int a = 0; a < 3; ++a) head[a] = k.head_from[a] + (k.head_to[a] - k.head_from[a]) * f;
}

// A feeling's round of the waiting. The same feeling and round give the same round.
IdleScript make_idle(int mood, int round) {
    const IdleStyle& st = IDLE_STYLES[mood];
    const double length = AVC_IDLE_SECONDS;
    unsigned int s = idle_seed(mood, round, 1);
    IdleScript sc;
    sc.mood = mood;
    sc.round = round;

    // The head's ways of holding itself: the round's first (the last one of the round before), a new one every half
    // minute or so, and near the end the next round's first.
    auto held = [&](unsigned int seed, float out[3]) {
        out[0] = uniform(seed, -3.0f, 3.0f);
        out[1] = st.chin + uniform(seed, -1.2f, 1.8f);
        out[2] = uniform(seed, -st.tilt, st.tilt);
    };
    IdleHold first;
    held(idle_seed(mood, round, 2), first.from);
    std::copy(first.from, first.from + 3, first.to);
    sc.holds.push_back(first);
    for (double t = uniform(s, 14, 30); t < length - 30; t += uniform(s, 18, 38)) {
        IdleHold h;
        h.at = t;
        h.lasts = uniform(s, 1.4f, 2.4f) * st.tempo;
        std::copy(sc.holds.back().to, sc.holds.back().to + 3, h.from);
        held(s, h.to);
        next_random(s); next_random(s); next_random(s);
        sc.holds.push_back(h);
    }
    IdleHold last;
    last.at = length - uniform(s, 10, 16);
    last.lasts = 2.0f * st.tempo;
    std::copy(sc.holds.back().to, sc.holds.back().to + 3, last.from);
    held(idle_seed(mood, round + 1, 2), last.to);
    sc.holds.push_back(last);

    // The looks: on the one waited for, elsewhere, back.
    auto look = [&](double at, float gx, float gy, float yaw_share, float pitch_share, float roll, int kind) {
        IdleLook k;
        k.at = at;
        k.kind = kind;
        if (!sc.looks.empty()) {
            const IdleLook& before = sc.looks.back();
            std::copy(before.gaze_to, before.gaze_to + 2, k.gaze_from);
        }
        k.gaze_to[0] = gx;
        k.gaze_to[1] = gy;
        float amplitude = std::hypot(gx - k.gaze_from[0], gy - k.gaze_from[1]);
        k.sacc = sc.looks.empty() ? 0.0f : saccade_time(amplitude);
        k.head_at = at + (amplitude > 4 ? uniform(s, 0.08f, 0.25f) : 0.0f);
        if (!sc.looks.empty()) idle_look_head(sc.looks.back(), k.head_at, k.head_from);
        k.head_to[0] = yaw_share * gx;
        k.head_to[1] = -pitch_share * gy;
        k.head_to[2] = roll;
        float move = std::sqrt((k.head_to[0] - k.head_from[0]) * (k.head_to[0] - k.head_from[0]) +
                               (k.head_to[1] - k.head_from[1]) * (k.head_to[1] - k.head_from[1]) +
                               (k.head_to[2] - k.head_from[2]) * (k.head_to[2] - k.head_from[2]));
        // Unhurried: a 20-degree turn over about 1.4 s (at first 0.55 s: up to 104 degrees a second, too abrupt for
        // someone waiting, 17 Dec 2026).
        k.head_for = std::min(std::max((0.7f + 0.035f * move) * st.tempo, 0.6f), 2.4f);
        sc.looks.push_back(k);
        // Wide shifts of the gaze bring a blink more often than not (it starts with the eyes).
        if (amplitude > 12 && next_random(s) < std::min((amplitude - 10) / 25.0f, 0.85f)) {
            IdleBlink b;
            b.at = at - 0.01;
            sc.blinks.push_back(b);
        }
    };
    auto moment = [&](unsigned int& r, double at, int kind, float amount) {
        IdleMoment m;
        const IdleTiming& tm = kind == AVC_IDLE_BROWS && mood == AVC_MOOD_SAD ? IDLE_SAD_BROWS_TIMING : IDLE_TIMING[kind];
        m.at = at;
        m.kind = kind;
        m.attack = tm.attack;
        m.hold = uniform(r, tm.hold_min, tm.hold_max);
        m.release = tm.release;
        m.amount = amount;
        m.side = next_random(r) < 0.5f ? 0 : 1;
        if (at > 0.5 && at + m.attack + m.hold + m.release < length - 0.5) sc.moments.push_back(m);
    };
    look(0, 0, 0, 0, 0, 0, AVC_IDLE_LOOK);
    float side = next_random(s) < 0.5f ? 1.0f : -1.0f;
    double t = 0;
    for (;;) {
        double until = t + uniform(s, st.look_min, st.look_max);
        if (until > length - 4) break;
        // On the one waited for: small steps between their eyes and mouth.
        for (double u = t + uniform(s, 1.5f, 3.5f); u < until - 1.0; u += uniform(s, 2.0f, 5.0f))
            look(u, uniform(s, -1.0f, 1.0f), uniform(s, -1.6f, 0.4f), 0, 0, 0, AVC_IDLE_LOOK);
        // Elsewhere: which way and how.
        float pick = next_random(s) * (st.glance + st.away + st.down + st.up);
        int kind = pick < st.glance ? AVC_IDLE_GLANCE : pick < st.glance + st.away ? AVC_IDLE_AWAY
                 : pick < st.glance + st.away + st.down ? AVC_IDLE_DOWN : AVC_IDLE_UP;
        if (next_random(s) < 0.62f) side = -side;
        float gx = 0, gy = 0, yaw_share = 0, pitch_share = 0, roll = 0, stay = 0;
        switch (kind) {
        case AVC_IDLE_GLANCE:
            gx = side * uniform(s, 6, 13) * st.reach; gy = uniform(s, -3, 3);
            yaw_share = 0.12f * st.head; pitch_share = 0.1f * st.head; stay = uniform(s, 0.5f, 1.4f);
            break;
        case AVC_IDLE_AWAY:
            gx = side * uniform(s, 12, 24) * st.reach; gy = uniform(s, -5, 4);
            yaw_share = 0.5f * st.head; pitch_share = 0.3f * st.head; roll = -side * uniform(s, 0, 2.0f);
            stay = uniform(s, 1.4f, 4.0f);
            break;
        case AVC_IDLE_DOWN:
            gx = side * uniform(s, 0, 10) * st.reach; gy = -uniform(s, 8, 15) * std::max(st.reach, 0.9f);
            yaw_share = 0.25f * st.head; pitch_share = 0.35f * st.head; roll = side * uniform(s, 0, 1.5f);
            stay = uniform(s, 1.5f, 4.5f) * (mood == AVC_MOOD_SAD ? 1.3f : 1.0f);
            break;
        default:
            gx = side * uniform(s, 6, 13) * st.reach; gy = uniform(s, 5, 10);
            yaw_share = 0.2f * st.head; pitch_share = 0.12f * st.head; stay = uniform(s, 0.9f, 2.2f);
            break;
        }
        double back = until + stay;
        if (back > length - 3) break;
        look(until, gx, gy, yaw_share, pitch_share, roll, kind);
        if (kind == AVC_IDLE_DOWN) {
            float r = next_random(s);
            if (r < 0.35f) moment(s, until + uniform(s, 0.2f, 0.8f), AVC_IDLE_PRESS, uniform(s, 0.7f, 1.0f));
            else if (r < 0.55f) moment(s, until + uniform(s, 0.2f, 0.8f), AVC_IDLE_LIPS, uniform(s, 0.7f, 1.0f));
        } else if (kind == AVC_IDLE_AWAY && st.rate[AVC_IDLE_SQUINT] > 0 && next_random(s) < 0.25f) {
            moment(s, until + 0.2, AVC_IDLE_SQUINT, uniform(s, 0.7f, 1.0f));
        }
        // Now and then a look away goes on: to the other side (looking about), or further the same way.
        if (kind == AVC_IDLE_AWAY && next_random(s) < 0.35f) {
            bool across = next_random(s) < 0.5f;
            float gx2 = across ? -side * uniform(s, 10, 20) * st.reach : gx + side * uniform(s, 3, 6) * st.reach;
            float more = uniform(s, 1.0f, 2.6f);
            if (back + more < length - 3) {
                look(back, gx2, uniform(s, -6, 4), yaw_share, pitch_share, across ? side * uniform(s, 0, 2.2f) : roll, AVC_IDLE_AWAY);
                back += more;
            }
        }
        // Back on the one waited for, often with a smile or the brows.
        look(back, uniform(s, -1, 1), uniform(s, -1.5f, 0.3f), 0, 0, 0, AVC_IDLE_LOOK);
        if (next_random(s) < st.back_smile) moment(s, back + uniform(s, 0.1f, 0.5f), AVC_IDLE_SMILE, uniform(s, 0.6f, 1.0f));
        if (next_random(s) < st.back_brows) moment(s, back + 0.05, AVC_IDLE_BROWS, uniform(s, 0.6f, 1.0f));
        t = back;
    }

    // The face's other moments, at their own rates, no two of a kind within 9 s.
    for (int kind = AVC_IDLE_SMILE; kind <= AVC_IDLE_SQUINT; ++kind) {
        float rate = st.rate[kind];
        if (rate <= 0) continue;
        unsigned int k = idle_seed(mood, round, 10u + unsigned(kind));
        for (double at = uniform(k, 2, 60 / rate); at < length - 5; at += std::max(9.0, -std::log(double(std::max(1e-4f, next_random(k)))) * 60 / rate))
            moment(k, at, kind, uniform(k, 0.7f, 1.05f));
    }
    std::sort(sc.moments.begin(), sc.moments.end(), [](const IdleMoment& a, const IdleMoment& b) { return a.at < b.at; });

    // Blinks between the looks' own: at uneven intervals (a skewed spread about the mean, none sooner than 0.9 s), not
    // within a second of one that came with the eyes; a few in pairs, a few not all the way.
    std::vector<IdleBlink> looked = sc.blinks;
    unsigned int b = idle_seed(mood, round, 3);
    for (double at = uniform(b, 0.4f, 2.0f); at < length - 0.5;) {
        bool near = false;
        for (const IdleBlink& o : looked) near = near || std::abs(o.at - at) < 1.0;
        if (!near) {
            IdleBlink one;
            one.at = at;
            if (next_random(b) < 0.15f) one.depth = uniform(b, 0.55f, 0.8f);
            sc.blinks.push_back(one);
            if (next_random(b) < 0.07f) {
                IdleBlink two;
                two.at = at + uniform(b, 0.3f, 0.45f);
                sc.blinks.push_back(two);
            }
        }
        float spread = (next_random(b) + next_random(b) + next_random(b) - 1.5f) * 0.9f;    // about -1.35 .. 1.35
        at += std::max(0.9, double(st.blink_every) * double(std::exp(spread * 0.5f)) * 0.92);
    }
    for (IdleBlink& one : sc.blinks) {
        float f = st.blink_for * uniform(b, 0.85f, 1.2f);
        one.close = 0.075f * f;
        one.hold = 0.03f * f;
        one.open = 0.165f * f;
    }
    std::sort(sc.blinks.begin(), sc.blinks.end(), [](const IdleBlink& x, const IdleBlink& y) { return x.at < y.at; });
    return sc;
}

// How far a moment is in (0..1) at `u`.
float idle_envelope(const IdleMoment& m, double u) {
    double v = u - m.at;
    if (v <= 0 || v >= m.attack + m.hold + m.release) return 0;
    if (v < m.attack) return smoothstep(float(v / m.attack));
    if (v < m.attack + m.hold) return 1;
    return 1 - smoothstep(float((v - m.attack - m.hold) / m.release));
}

// What a round has the eyes, the head and the lids do at `u`: gaze (degrees, x to the avatar's left, y up), head
// (yaw, pitch down, roll; degrees) and how far the blinks shut the eyes.
void idle_pose(const IdleScript& sc, double u, float gaze[2], float head[3], float& shut) {
    auto k = std::upper_bound(sc.looks.begin(), sc.looks.end(), u, [](double v, const IdleLook& x) { return v < x.at; });
    const IdleLook& now = k == sc.looks.begin() ? sc.looks.front() : *(k - 1);
    float f = now.sacc > 0 ? minimum_jerk(float((u - now.at) / now.sacc)) : 1.0f;
    for (int a = 0; a < 2; ++a) gaze[a] = now.gaze_from[a] + (now.gaze_to[a] - now.gaze_from[a]) * f;
    idle_look_head(now, u, head);
    auto h = std::upper_bound(sc.holds.begin(), sc.holds.end(), u, [](double v, const IdleHold& x) { return v < x.at; });
    const IdleHold& hold = h == sc.holds.begin() ? sc.holds.front() : *(h - 1);
    float g = hold.lasts > 0 ? minimum_jerk(float((u - hold.at) / hold.lasts)) : 1.0f;
    for (int a = 0; a < 3; ++a) head[a] += hold.from[a] + (hold.to[a] - hold.from[a]) * g;
    shut = 0;
    auto b = std::upper_bound(sc.blinks.begin(), sc.blinks.end(), u, [](double v, const IdleBlink& x) { return v < x.at; });
    for (auto i = b; i != sc.blinks.begin();) {
        const IdleBlink& one = *--i;
        double v = u - one.at;
        if (v > 1.0) break;
        float c = v < one.close ? smoothstep(float(v / one.close))
                : v < one.close + one.hold ? 1.0f
                : 1 - smoothstep(float((v - one.close - one.hold) / one.open));
        shut = std::max(shut, one.depth * c);
    }
}

// The feeling's own moment under way at `now` (see FEELING_MOMENTS): how far in (0..1), when it began, and whether it is
// a silent laugh. Worked out from the feeling's seed, so the same moments give the same face.
float feeling_moment(const Feeling& f, int m, double now, double* began, bool* laugh) {
    const float pace = f.pace;
    const FeelingMoment& mo = FEELING_MOMENTS[m];
    *began = 0;
    *laugh = false;
    if (mo.every_max <= 0 || !f.ever) return 0;
    unsigned int r = f.seed * 977u + 5u;
    double t = f.on + double(uniform(r, mo.every_min * 0.6f, mo.every_max)) * pace;
    for (int k = 0; k < 400 && t <= now; ++k) {
        float in = mo.in * pace, hold = uniform(r, mo.hold_min, mo.hold_max) * pace, out = mo.out * pace;
        bool laughs = m == AVC_MOOD_HAPPY && next_random(r) < 0.25f;
        double v = now - t;
        if (v < in + hold + out) {
            *began = t;
            *laugh = laughs;
            return v < in ? minimum_jerk(float(v / in)) : v < in + hold ? 1.0f : 1 - minimum_jerk(float((v - in - hold) / out));
        }
        t += in + hold + out + double(uniform(r, mo.every_min, mo.every_max)) * pace;
    }
    return 0;
}

// How strongly feeling `m` works muscle `a` at `now` (0..1 before the intensity): its curve (from where the muscle was,
// up to the peak, easing to what it keeps), the feeling's waves and the muscle's own, its moment, and its letting go.
// `moment`, `began` and `laugh` from feeling_moment.
float feeling_level(const Feeling& f, int m, int a, double now, float noise, float moment, double began, bool laugh) {
    const float pace = f.pace;
    if (!f.ever) return 0;
    const FeelingDef& def = FEELINGS[m];
    const AUPart* p = nullptr;
    for (int i = 0; i < def.count; ++i) if (def.parts[i].au == a) p = &def.parts[i];
    // This muscle's own timing this time: up to 0.3 s later, a quarter quicker or slower (at noise 1).
    const float late = hash01(f.seed * 31u + unsigned(a)) * 0.3f * noise;
    const float rate = 1 + (hash01(f.seed * 37u + unsigned(a)) - 0.5f) * 0.5f * noise;
    const double u = now - f.on;
    float level;
    if (p) {
        const float delay = (p->delay + late) * pace, rise = p->rise * rate * pace, hold = p->hold * pace, settle = p->settle * rate * pace;
        const float start = f.start[a];
        if (u < delay) level = start;
        else if (u < delay + rise) level = start + (p->peak - start) * minimum_jerk(float((u - delay) / rise));
        else if (u < delay + rise + hold) level = p->peak;
        else if (u < delay + rise + hold + settle) level = p->peak + (p->keep - p->peak) * minimum_jerk(float((u - delay - rise - hold) / settle));
        else level = p->keep;
        // The feeling swells and eases as a whole (slow, and a little quicker), each muscle a little on its own.
        if (u > delay) {
            float in = minimum_jerk(float((u - delay) / rise));
            float together = wander(now, 6.5f, f.seed) + 0.5f * wander(now, 2.9f, f.seed + 1u);
            float alone = wander(now, 1.9f, f.seed * 7u + unsigned(a));
            level *= 1 + noise * in * (0.6f * p->wave * together + 0.08f * alone);
        }
    } else {
        level = f.start[a] * (1 - minimum_jerk(float(u / (1.2 * pace))));     // what was left of it from before
    }
    // The feeling's moment.
    if (moment > 0) {
        for (const auto& add : FEELING_MOMENTS[m].adds)
            if (add.au == a && add.add > 0) level += add.add * moment * (0.6f + 0.4f * noise);
        double v = now - began;
        if (laugh) {                                  // a silent laugh: the jaw and the cheeks, four times a second
            float beat = float(std::abs(std::sin(2 * 3.14159265358979323846 * 4.2 * v)));
            if (a == AU26) level += 0.09f * beat * moment;
            if (a == AU25) level += 0.12f * beat * moment;
            if (a == AU6) level += 0.12f * moment;
        }
        if (m == AVC_MOOD_SAD && (a == AU17 || a == AU15))      // the chin trembling with grief
            level += 0.05f * (0.5f + noise) * moment * float(std::sin(2 * 3.14159265358979323846 * 6.3 * v + a));
    }
    // Letting go: each muscle in its own time.
    if (now > f.off) {
        const float release = (p ? p->release : 1.2f) * rate * f.leaving;
        const float wait = hash01(f.seed * 41u + unsigned(a)) * 0.25f * noise * f.leaving;
        level *= 1 - minimum_jerk(float((now - f.off - wait) / release));
    }
    return std::max(level, 0.0f);
}

// ---- the head while it talks (avc_controller_head_pose) --------------------------------------------------------------
// People move their heads with their speech: small nods on the stressed syllables (the head dips as the voice rises),
// slow turns and tilts between phrases, more of all of it the livelier they are, and stillness when they stop. Per style:
//   yaw, pitch, roll: the slow turns, nods and tilts at their widest (degrees); tempo: how fast they go (1 = a turn every
//   six seconds or so); nod: the dip on a stressed syllable (degrees); bob: a rhythmic bounce with the syllables
//   (degrees); shake: quick small turns on the strongest stresses (degrees); chin: the head held up (-) or down (+).
// Calm keeps the head nearly still and a little lowered; happy tilts it more (a tilted head reads as friendly) and holds
// the chin up; excited and super excited move wider and faster, bounce with the syllables and, at the top, shake.
struct HeadStyle { float yaw, pitch, roll, tempo, nod, bob, shake, chin; };
const HeadStyle HEAD_STYLES[4] = {
    {6.0f, 2.5f, 2.5f, 0.6f, 1.8f, 0.0f, 0.0f, 1.0f},          // calm
    {12.0f, 4.5f, 7.0f, 1.0f, 3.5f, 0.6f, 0.0f, -1.5f},        // happy
    {19.0f, 7.0f, 8.0f, 1.5f, 6.0f, 1.8f, 1.5f, -2.0f},        // excited
    {28.0f, 10.0f, 11.0f, 2.1f, 9.0f, 3.2f, 4.0f, -3.0f},      // super excited
};

// How far a blink layer shuts the eyes now (0..1).
float blink_closed(const Layer& l, double now) {
    double phase = std::fmod(std::max(now, 0.0), l.period);
    return phase < l.duration ? float(std::sin(phase / l.duration * 3.14159265358979323846)) : 0.0f;
}

} // namespace

struct avc_controller {
    std::vector<std::string> names;
    std::map<std::string, int> index;
    std::vector<Layer> layers;
    int blink_left = -1, blink_right = -1;
    int inner_left = -1, inner_right = -1, outer_left = -1, outer_right = -1;      // the brows' shapes, where the avatar has them
    int mouth_close = -1;
    int jaw_open = -1, lower_down_left = -1, lower_down_right = -1, upper_up_left = -1, upper_up_right = -1, shrug_upper = -1, roll_upper = -1;
    int look[8] = {-1, -1, -1, -1, -1, -1, -1, -1};   // eyeLook Out, In, Up, Down: left eye, then right eye
    int sneer_left = -1, sneer_right = -1, smile_left = -1, smile_right = -1, mouth_left = -1, mouth_right = -1;
    int wide_left = -1, wide_right = -1, squint_left = -1, squint_right = -1;
    std::vector<int> order;             // the layers in the order they are applied, when not the order they were added

    int count() const { return int(names.size()); }
    Layer* layer(int i, Layer::Kind kind) {
        return i >= 0 && i < int(layers.size()) && layers[size_t(i)].kind == kind ? &layers[size_t(i)] : nullptr;
    }
    int add(Layer::Kind kind, int blend) {
        Layer l;
        l.kind = kind;
        l.blend = blend;
        layers.push_back(std::move(l));
        return int(layers.size()) - 1;
    }
};

avc_controller* avc_controller_create(const char* const* shape_names, int shape_count) {
    auto* c = new avc_controller();
    for (int i = 0; i < shape_count; ++i) {
        c->names.emplace_back(shape_names && shape_names[i] ? shape_names[i] : "");
        c->index.emplace(c->names.back(), i);
    }
    c->blink_left = avc_controller_shape_index(c, "eyeBlinkLeft");
    c->blink_right = avc_controller_shape_index(c, "eyeBlinkRight");
    c->inner_left = avc_controller_shape_index(c, "browInnerUpLeft");
    c->inner_right = avc_controller_shape_index(c, "browInnerUpRight");
    c->outer_left = avc_controller_shape_index(c, "browOuterUpLeft");
    c->outer_right = avc_controller_shape_index(c, "browOuterUpRight");
    c->mouth_close = avc_controller_shape_index(c, "mouthClose");
    c->jaw_open = avc_controller_shape_index(c, "jawOpen");
    c->lower_down_left = avc_controller_shape_index(c, "mouthLowerDownLeft");
    c->lower_down_right = avc_controller_shape_index(c, "mouthLowerDownRight");
    c->upper_up_left = avc_controller_shape_index(c, "mouthUpperUpLeft");
    c->shrug_upper = avc_controller_shape_index(c, "mouthShrugUpper");
    c->roll_upper = avc_controller_shape_index(c, "mouthRollUpper");
    c->upper_up_right = avc_controller_shape_index(c, "mouthUpperUpRight");
    const char* looks[8] = {"eyeLookOutLeft", "eyeLookInLeft", "eyeLookUpLeft", "eyeLookDownLeft",
                            "eyeLookOutRight", "eyeLookInRight", "eyeLookUpRight", "eyeLookDownRight"};
    for (int k = 0; k < 8; ++k) c->look[k] = avc_controller_shape_index(c, looks[k]);
    c->sneer_left = avc_controller_shape_index(c, "noseSneerLeft");
    c->sneer_right = avc_controller_shape_index(c, "noseSneerRight");
    c->smile_left = avc_controller_shape_index(c, "mouthSmileLeft");
    c->smile_right = avc_controller_shape_index(c, "mouthSmileRight");
    c->mouth_left = avc_controller_shape_index(c, "mouthLeft");
    c->mouth_right = avc_controller_shape_index(c, "mouthRight");
    c->wide_left = avc_controller_shape_index(c, "eyeWideLeft");
    c->wide_right = avc_controller_shape_index(c, "eyeWideRight");
    c->squint_left = avc_controller_shape_index(c, "eyeSquintLeft");
    c->squint_right = avc_controller_shape_index(c, "eyeSquintRight");
    return c;
}

void avc_controller_free(avc_controller* controller) { delete controller; }

avc_controller* avc_controller_create_face(const char* const* shape_names, int shape_count, int* speech_layer) {
    avc_controller* c = avc_controller_create(shape_names, shape_count);
    int speech = avc_controller_add_clip(c, AVC_BLEND_REPLACE);                 // AVC_FACE_SPEECH
    int live = avc_controller_add_live(c, AVC_BLEND_REPLACE, 0.05);             // AVC_FACE_LIVE
    int blink = avc_controller_add_blink(c, 3.2, 0.16);                         // AVC_FACE_BLINK
    c->layers[size_t(blink)].yields_to = live;      // a face that is followed live blinks when the person does
    int mood = avc_controller_add_mood(c);                                       // AVC_FACE_MOOD
    c->layers[size_t(mood)].yields_to = live;       // and shows the person's feelings, not the one set
    // The mood goes on the speech (the face talks with the feeling on it) and under the live face and the blinks.
    c->order = {speech, mood, live, blink};
    if (speech_layer) *speech_layer = speech;
    return c;
}

int avc_controller_shape_count(const avc_controller* controller) { return controller ? controller->count() : 0; }

int avc_controller_shape_index(const avc_controller* controller, const char* name) {
    if (!controller || !name) return -1;
    auto it = controller->index.find(name);
    return it == controller->index.end() ? -1 : it->second;
}

int avc_controller_add_clip(avc_controller* controller, int blend) { return controller ? controller->add(Layer::Clip, blend) : -1; }

int avc_controller_set_clip(avc_controller* controller, int layer, const float* frames, int frame_count, double fps) {
    Layer* l = controller ? controller->layer(layer, Layer::Clip) : nullptr;
    if (!l || frame_count < 0 || (frame_count > 0 && (!frames || !(fps > 0)))) return 1;
    l->frames.assign(frames, frames + size_t(frame_count) * size_t(controller->count()));
    l->frame_count = frame_count;
    l->fps = fps;
    return 0;
}

int avc_controller_append_clip(avc_controller* controller, int layer, const float* frames, int frame_count, double fps) {
    Layer* l = controller ? controller->layer(layer, Layer::Clip) : nullptr;
    if (!l || frame_count < 0 || (frame_count > 0 && (!frames || !(fps > 0)))) return 1;
    if (frame_count == 0) return 0;
    l->frames.insert(l->frames.end(), frames, frames + size_t(frame_count) * size_t(controller->count()));
    l->frame_count += frame_count;
    l->fps = fps;
    return 0;
}

void avc_controller_set_speech_teeth(avc_controller* controller, int layer, const float* upper_mm, const float* lip_mm, int count, float upper_rest) {
    Layer* l = controller ? controller->layer(layer, Layer::Clip) : nullptr;
    if (!l) return;
    l->teeth_mm.clear();
    l->parts_mm.clear();
    if (!upper_mm || !lip_mm || count != controller->count() || !std::isfinite(upper_rest)) return;
    l->teeth_mm.assign(upper_mm, upper_mm + count);
    l->parts_mm.assign(lip_mm, lip_mm + count);
    l->teeth_rest = upper_rest;
}

void avc_controller_set_clip_time(avc_controller* controller, int layer, double seconds) {
    if (Layer* l = controller ? controller->layer(layer, Layer::Clip) : nullptr) l->time = seconds;
}

int avc_controller_add_blink(avc_controller* controller, double period, double duration) {
    if (!controller || !(period > 0) || !(duration > 0)) return -1;
    int i = controller->add(Layer::Blink, AVC_BLEND_MAX);
    controller->layers[size_t(i)].period = period;
    controller->layers[size_t(i)].duration = duration;
    return i;
}

int avc_controller_add_values(avc_controller* controller, int blend) {
    if (!controller) return -1;
    int i = controller->add(Layer::Values, blend);
    controller->layers[size_t(i)].values.assign(size_t(controller->count()), 0.0f);
    controller->layers[size_t(i)].set.assign(size_t(controller->count()), 0);
    return i;
}

int avc_controller_set_value(avc_controller* controller, int layer, const char* shape_name, float value) {
    Layer* l = controller ? controller->layer(layer, Layer::Values) : nullptr;
    int i = avc_controller_shape_index(controller, shape_name);
    if (!l || i < 0) return 1;
    l->values[size_t(i)] = value;
    l->set[size_t(i)] = 1;
    return 0;
}

void avc_controller_clear_values(avc_controller* controller, int layer) {
    if (Layer* l = controller ? controller->layer(layer, Layer::Values) : nullptr) std::fill(l->set.begin(), l->set.end(), 0);
}

int avc_controller_add_live(avc_controller* controller, int blend, double smooth_seconds) {
    if (!controller) return -1;
    int i = controller->add(Layer::Live, blend);
    Layer& l = controller->layers[size_t(i)];
    l.smooth = std::max(smooth_seconds, 0.0);
    l.values.assign(size_t(controller->count()), 0.0f);
    l.shown.assign(size_t(controller->count()), 0.0f);
    l.rest.assign(size_t(controller->count()), 0.0f);
    l.gain.assign(size_t(controller->count()), 1.0f);
    l.seal.assign(size_t(controller->count()), 0.0f);
    return i;
}

void avc_controller_set_live_rest(avc_controller* controller, int layer, const char* const* names, const float* values, int count, int mirror) {
    Layer* l = controller ? controller->layer(layer, Layer::Live) : nullptr;
    if (!l) return;
    std::fill(l->rest.begin(), l->rest.end(), 0.0f);
    l->inner_rest = 0;
    if (!names || !values) return;
    for (int k = 0; k < count; ++k) {
        if (!names[k]) continue;
        std::string name = avatar_name(names[k], mirror != 0);
        // A face that was not at rest when it was measured must not take most of a shape's range away.
        float rest = std::min(std::max(values[k], 0.0f), 0.6f);
        if (name == "browInnerUp") l->inner_rest = rest;
        auto it = controller->index.find(name);
        if (it != controller->index.end()) l->rest[size_t(it->second)] = rest;
    }
}

void avc_controller_set_live_gains(avc_controller* controller, int layer, const char* const* names, const float* gains, int count, int mirror) {
    Layer* l = controller ? controller->layer(layer, Layer::Live) : nullptr;
    if (!l) return;
    std::fill(l->gain.begin(), l->gain.end(), 1.0f);
    l->inner_gain = 1;
    if (!names || !gains) return;
    for (int k = 0; k < count; ++k) {
        if (!names[k]) continue;
        std::string name = avatar_name(names[k], mirror != 0);
        float gain = std::max(gains[k], 0.0f);
        if (name == "browInnerUp") l->inner_gain = gain;
        auto it = controller->index.find(name);
        if (it != controller->index.end()) l->gain[size_t(it->second)] = gain;
    }
}

void avc_controller_set_live_seal(avc_controller* controller, int layer, const char* const* names, const float* close_per_unit, int count, float most, int mirror) {
    Layer* l = controller ? controller->layer(layer, Layer::Live) : nullptr;
    if (!l) return;
    std::fill(l->seal.begin(), l->seal.end(), 0.0f);
    l->seal_most = std::max(most, 0.0f);
    if (!names || !close_per_unit) return;
    for (int k = 0; k < count; ++k) {
        if (!names[k]) continue;
        auto it = controller->index.find(avatar_name(names[k], mirror != 0));
        if (it != controller->index.end() && it->second != controller->mouth_close) l->seal[size_t(it->second)] = std::max(close_per_unit[k], 0.0f);
    }
}

void avc_controller_set_live(avc_controller* controller, int layer, const char* const* names, const float* values, int count, int mirror) {
    Layer* l = controller ? controller->layer(layer, Layer::Live) : nullptr;
    if (!l || !names || !values) return;
    std::fill(l->values.begin(), l->values.end(), 0.0f);
    // From the value at rest (0) to the tracker's full value (1).
    auto from_rest = [](float value, float rest) { return rest > 0 ? std::max((value - rest) / (1 - rest), 0.0f) : value; };
    const bool two_inner_brows = controller->inner_left >= 0 && controller->inner_right >= 0;
    float inner = -1, outer_left = 0, outer_right = 0;          // one value for both inner brows; the outer brows, before their gain
    bool sides_given = false;
    for (int k = 0; k < count; ++k) {
        if (!names[k]) continue;
        std::string name = avatar_name(names[k], mirror != 0);
        if (two_inner_brows && name == "browInnerUp") {
            inner = from_rest(values[k], l->inner_rest);
            continue;
        }
        auto it = controller->index.find(name);
        if (it == controller->index.end()) continue;
        float value = from_rest(values[k], l->rest[size_t(it->second)]);
        if (it->second == controller->inner_left || it->second == controller->inner_right) sides_given = true;
        if (it->second == controller->outer_left) outer_left = value;
        if (it->second == controller->outer_right) outer_right = value;
        float weight = value * l->gain[size_t(it->second)];
        // A lid cannot shut further than shut, whatever its gain says.
        if (it->second == controller->blink_left || it->second == controller->blink_right) weight = std::min(weight, 1.0f);
        l->values[size_t(it->second)] = weight;
    }
    if (l->brows_seen) {
        // The picture says which brow is up and how far; the tracker's value counts on the side that is up.
        // One pair of halves (the two outer, or the two inner): the tracker's values for the left and the right, and
        // what each becomes.
        auto pair = [&](float rise_left, float rise_right, float full, float tracked_left, float tracked_right, float& out_left, float& out_right) {
            float left = std::max(rise_left - BROW_NONE, 0.0f), right = std::max(rise_right - BROW_NONE, 0.0f);
            float top = std::max(left, right), seen = smoothstep(top / 0.03f);
            auto share = [&](float rise) { return top > 0 ? 1 - seen * (1 - smoothstep(rise / top / 0.8f)) : 1.0f; };
            auto own = [&](float rise) { return std::min(rise / (full - BROW_NONE), 1.0f); };
            out_left = std::max(tracked_left * share(left), own(left));
            out_right = std::max(tracked_right * share(right), own(right));
        };
        float left = 0, right = 0;
        pair(l->brow_rise[0], l->brow_rise[2], BROW_FULL_OUTER, outer_left, outer_right, left, right);
        if (controller->outer_left >= 0) l->values[size_t(controller->outer_left)] = left * l->gain[size_t(controller->outer_left)];
        if (controller->outer_right >= 0) l->values[size_t(controller->outer_right)] = right * l->gain[size_t(controller->outer_right)];
        if (two_inner_brows) {
            size_t il = size_t(controller->inner_left), ir = size_t(controller->inner_right);
            if (sides_given) {      // back to before the gain
                float gl = l->gain[il], gr = l->gain[ir];
                pair(l->brow_rise[1], l->brow_rise[3], BROW_FULL_INNER, gl > 0 ? l->values[il] / gl : 0, gr > 0 ? l->values[ir] / gr : 0, left, right);
                l->values[il] = left * gl;
                l->values[ir] = right * gr;
            } else {
                float both = std::max(inner, 0.0f);
                pair(l->brow_rise[1], l->brow_rise[3], BROW_FULL_INNER, both, both, left, right);
                l->values[il] = left * l->inner_gain;
                l->values[ir] = right * l->inner_gain;
            }
        }
    } else if (inner >= 0 && !sides_given) {
        // The tracker cannot tell which inner brow went up; the outer brows can. The higher side gets all of it.
        float top = std::max(outer_left, outer_right) + 0.15f;
        l->values[size_t(controller->inner_left)] = inner * l->inner_gain * std::min((outer_left + 0.15f) / top, 1.0f);
        l->values[size_t(controller->inner_right)] = inner * l->inner_gain * std::min((outer_right + 0.15f) / top, 1.0f);
    }
    if (controller->mouth_close >= 0) {
        // Shapes that part the avatar's lips further than the tracker means: shut the difference.
        float close = 0;
        for (size_t k = 0; k < l->values.size(); ++k) close += l->values[k] * l->seal[k];
        l->values[size_t(controller->mouth_close)] += std::min(close, l->seal_most);
    }
    if (l->lips_seen && l->lip_mm.size() == l->values.size() && controller->lower_down_left >= 0 && controller->lower_down_right >= 0) {
        // Part the avatar's lips as far as the person's (see avc_controller_set_live_lips).
        const float per_unit = l->lip_mm[size_t(controller->lower_down_left)] + l->lip_mm[size_t(controller->lower_down_right)];
        // Teeth the picture shows apart part the avatar's: the tracker reads a half open mouth whose upper lip is up as
        // a jaw all but shut (jawOpen 0.03 to 0.1 with the teeth 8 to 11 mm apart, 15 Dec 2026), and the avatar then
        // stood there with its teeth clenched.
        const float teeth_mm = l->teeth_seen ? l->teeth_apart * LIP_MM_PER_EYES : 0.0f;
        if (controller->jaw_open >= 0 && teeth_mm > 0) {
            float& jaw_weight = l->values[size_t(controller->jaw_open)];
            jaw_weight = std::max(jaw_weight, std::min(teeth_mm / JAW_TEETH_MM, 1.0f));
        }
        const float jaw = controller->jaw_open >= 0 ? l->values[size_t(controller->jaw_open)] : 0.0f;
        const float shut = 1 - smoothstep((jaw - LIP_JAW_SHUT) / (LIP_JAW_OPEN - LIP_JAW_SHUT));
        // As much of the avatar's upper teeth as of the person's: the template's smile raises the upper lip itself (3.5 mm
        // at 1), and with the tracker's mouthUpperUp on top the avatar showed 8 to 9 mm of them in every smile and open
        // mouth where the person showed 5 (two recordings, 15 Dec 2026): they looked too long. So the picture says how much
        // shows, and mouthUpperUp gives way or helps. Not while the lips are shut or all but shut: nothing shows then.
        bool upper_set = false;
        if (l->teeth_seen && l->lips_seen && l->upper_mm.size() == l->values.size() && controller->upper_up_left >= 0 && controller->upper_up_right >= 0) {
            float& left = l->values[size_t(controller->upper_up_left)];
            float& right = l->values[size_t(controller->upper_up_right)];
            const float per = l->upper_mm[size_t(controller->upper_up_left)] + l->upper_mm[size_t(controller->upper_up_right)];
            const float sure = smoothstep((l->lip_open * LIP_MM_PER_EYES - 2.0f) / 3.0f);
            if (per > 0.5f && sure > 0) {
                float shown = l->upper_rest;
                for (size_t k = 0; k < l->values.size(); ++k) shown += l->values[k] * l->upper_mm[k];
                const float before = (left + right) / 2;
                const float both = std::min(std::max(before + (l->upper_shown * LIP_MM_PER_EYES - shown) / per, 0.0f), std::max(UPPER_SHOW_MOST, before));
                const float after = before + sure * (both - before);
                // What one side is raised more than the other stays in proportion.
                left = before > 0.01f ? left * after / before : after;
                right = before > 0.01f ? right * after / before : after;
                upper_set = sure > 0.5f;
            }
        }
        float apart = 0;
        for (size_t k = 0; k < l->values.size(); ++k) apart += l->values[k] * l->lip_mm[k];
        float wanted = std::max(l->lip_open, 0.0f) * LIP_MM_PER_EYES;
        if (upper_set) {
            // A smile that shows the upper row alone: the lower lip lies at its edge, and what the lips are further apart is
            // that lip's own inside. Lowered by it too, the avatar's lip showed lower teeth the person's does not. With both
            // rows bared (the lips 9 mm and more apart) or the teeth apart the opening counts in full.
            const float both_rows = std::max(smoothstep((wanted - 8.5f) / 2.5f), std::min(teeth_mm / 3.0f, 1.0f));
            const float upper_alone = std::min(l->upper_shown * LIP_MM_PER_EYES + LIP_MM_NONE, wanted);
            wanted = upper_alone + both_rows * (wanted - upper_alone);
        }
        const float short_by = wanted - apart;
        if (per_unit > 0.5f && short_by > LIP_MM_NONE) {
            // With the teeth together the lips part on their own: the lower lip first, then the upper one, each to at
            // most its LIP_*_MOST (MediaPipe gives the lower lip far too little over shut teeth). With the jaw open, the jaw: in the
            // user's screen recording (14 Dec 2026) the lips were 21 mm apart where the avatar's were 11 mm. A pair of
            // shapes takes what it can of `mm` and returns what it could not.
            auto pair = [&](int left_shape, int right_shape, float mm, float most) {
                if (left_shape < 0 || right_shape < 0 || mm <= 0) return mm;
                const size_t left = size_t(left_shape), right = size_t(right_shape);
                const float per = l->lip_mm[left] + l->lip_mm[right];
                if (per <= 0.5f) return mm;
                const float before = std::max(l->values[left], l->values[right]);
                if (before >= most) return mm;
                const float both = std::min(before + mm / per, most);
                l->values[left] = std::max(l->values[left], both);
                l->values[right] = std::max(l->values[right], both);
                return mm - (both - before) * per;
            };
            float lips = short_by * shut;
            lips = pair(controller->lower_down_left, controller->lower_down_right, lips, LIP_LOWER_MOST);
            if (!upper_set) pair(controller->upper_up_left, controller->upper_up_right, lips, LIP_UPPER_MOST);
            // In the three ARKit recordings this put the avatar's lips within 4.5 mm of ARKit's on average where they
            // were more than 8 mm apart (9.6 mm with the lower lip alone).
            const float to_jaw = short_by * (1 - shut);
            if (controller->jaw_open >= 0 && l->lip_mm[size_t(controller->jaw_open)] > 1.0f && to_jaw > LIP_MM_NONE) {
                float& jaw_weight = l->values[size_t(controller->jaw_open)];
                jaw_weight = std::min(jaw_weight + to_jaw / l->lip_mm[size_t(controller->jaw_open)], 1.0f);
            }
        }
    }
    l->fresh = true;
}

void avc_controller_set_live_brows(avc_controller* controller, int layer, const float* rise, int seen, int mirror) {
    Layer* l = controller ? controller->layer(layer, Layer::Live) : nullptr;
    if (!l) return;
    l->brows_seen = seen != 0 && rise && std::isfinite(rise[0]) && std::isfinite(rise[1]) && std::isfinite(rise[2]) && std::isfinite(rise[3]);
    if (!l->brows_seen) return;
    for (int k = 0; k < 4; ++k) l->brow_rise[k] = rise[mirror ? (k + 2) % 4 : k];       // mirrored: the person's left is the avatar's right
}

void avc_controller_set_live_lip_opening(avc_controller* controller, int layer, const float* mm_per_unit, int count) {
    Layer* l = controller ? controller->layer(layer, Layer::Live) : nullptr;
    if (!l) return;
    l->lip_mm.clear();
    if (!mm_per_unit || count != controller->count()) return;
    l->lip_mm.assign(mm_per_unit, mm_per_unit + count);
}

void avc_controller_set_live_lips(avc_controller* controller, int layer, float opening, int seen) {
    Layer* l = controller ? controller->layer(layer, Layer::Live) : nullptr;
    if (!l) return;
    l->lips_seen = seen != 0 && std::isfinite(opening);
    l->lip_open = l->lips_seen ? opening : 0;
}

void avc_controller_set_live_upper_teeth(avc_controller* controller, int layer, const float* mm_per_unit, int count, float rest_mm) {
    Layer* l = controller ? controller->layer(layer, Layer::Live) : nullptr;
    if (!l) return;
    l->upper_mm.clear();
    l->upper_rest = rest_mm;
    if (!mm_per_unit || count != controller->count() || !std::isfinite(rest_mm)) return;
    l->upper_mm.assign(mm_per_unit, mm_per_unit + count);
}

void avc_controller_set_live_teeth(avc_controller* controller, int layer, float apart, float upper, int seen) {
    Layer* l = controller ? controller->layer(layer, Layer::Live) : nullptr;
    if (!l) return;
    l->teeth_seen = seen != 0 && std::isfinite(apart) && std::isfinite(upper);
    l->teeth_apart = l->teeth_seen ? std::max(apart, 0.0f) : 0;
    l->upper_shown = l->teeth_seen ? std::max(upper, 0.0f) : 0;
}

float avc_resting_value(const float* values, int count) {
    if (!values || count <= 0) return 0;
    std::vector<float> low(values, values + count);
    std::sort(low.begin(), low.end());
    low.resize(size_t(std::max(int(std::ceil(count * 0.6)), 1)));
    // The stretch 0.016 wide that holds most of them (two pointers over the sorted values), then its mean.
    const float width = 0.016f;
    size_t best_from = 0, best_count = 0;
    for (size_t from = 0, to = 0; from < low.size(); ++from) {
        while (to < low.size() && low[to] - low[from] <= width) ++to;
        if (to - from > best_count) { best_count = to - from; best_from = from; }
    }
    double sum = 0;
    for (size_t i = best_from; i < best_from + best_count; ++i) sum += low[i];
    return float(sum / double(best_count));
}

int avc_brow_heights(const float* p, float heights[4]) {
    if (!p || !heights) return 1;
    // MediaPipe's numbers. "Right" is the person's own right.
    // Each half: two points of the brow's upper edge and the two below them.
    static const int right_outer[] = {70, 63, 46, 53}, right_inner[] = {66, 107, 65, 55};
    static const int left_outer[] = {300, 293, 276, 283}, left_inner[] = {296, 336, 295, 285};
    auto at = [&](int i) { return std::array<double, 3>{p[3 * i], p[3 * i + 1], p[3 * i + 2]}; };
    auto middle = [&](const int* which, int n) {
        std::array<double, 3> m{0, 0, 0};
        for (int k = 0; k < n; ++k) for (int a = 0; a < 3; ++a) m[size_t(a)] += at(which[k])[size_t(a)] / n;
        return m;
    };
    const int eye_right[] = {33, 133}, eye_left[] = {362, 263};
    auto er = middle(eye_right, 2), el = middle(eye_left, 2);
    std::array<double, 3> across{el[0] - er[0], el[1] - er[1], el[2] - er[2]};
    double between = std::sqrt(across[0] * across[0] + across[1] * across[1] + across[2] * across[2]);
    if (!(between > 1e-6) || !std::isfinite(between)) return 1;
    for (double& a : across) a /= between;
    // Up: from under the nose (2) to between the eyes (168), two points no expression moves, less its part along the eyes' line.
    auto top = at(168), bottom = at(2);
    std::array<double, 3> up{top[0] - bottom[0], top[1] - bottom[1], top[2] - bottom[2]};
    double along = up[0] * across[0] + up[1] * across[1] + up[2] * across[2];
    for (int a = 0; a < 3; ++a) up[size_t(a)] -= along * across[size_t(a)];
    double length = std::sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
    if (!(length > 1e-6) || !std::isfinite(length)) return 1;
    for (double& a : up) a /= length;
    auto height = [&](const int* brow, const std::array<double, 3>& eye) {
        auto b = middle(brow, 4);
        return float(((b[0] - eye[0]) * up[0] + (b[1] - eye[1]) * up[1] + (b[2] - eye[2]) * up[2]) / between);
    };
    heights[0] = height(left_outer, el);
    heights[1] = height(left_inner, el);
    heights[2] = height(right_outer, er);
    heights[3] = height(right_inner, er);
    return std::isfinite(heights[0]) && std::isfinite(heights[1]) && std::isfinite(heights[2]) && std::isfinite(heights[3]) ? 0 : 1;
}

int avc_mouth_measure(const float* p, float measure[2]) {
    if (!p || !measure) return 1;
    // MediaPipe's numbers: the outer eye corners, the mouth's corners, the middle of the upper and the lower lip's inner edge.
    auto apart = [&](int a, int b) {
        double x = double(p[3 * a]) - p[3 * b], y = double(p[3 * a + 1]) - p[3 * b + 1], z = double(p[3 * a + 2]) - p[3 * b + 2];
        return std::sqrt(x * x + y * y + z * z);
    };
    double eyes = apart(33, 263);
    if (!(eyes > 1e-6) || !std::isfinite(eyes)) return 1;
    measure[0] = float(apart(61, 291) / eyes);
    measure[1] = float(apart(13, 14) / eyes);
    return std::isfinite(measure[0]) && std::isfinite(measure[1]) && measure[0] > 0 ? 0 : 1;
}

int avc_mouth_teeth(const unsigned char* rgb, int width, int height, int row_bytes, const float* p, float measure[2]) {
    if (!rgb || !p || !measure || width < 2 || height < 2) return 1;
    auto at = [&](int i) { return std::array<double, 2>{double(p[3 * i]), double(p[3 * i + 1])}; };
    const auto left = at(33), right = at(263), top = at(13), bottom = at(14);
    const double eyes = std::hypot(right[0] - left[0], right[1] - left[1]);
    if (!(eyes >= 20) || !std::isfinite(eyes)) return 1;
    const double gap = std::hypot(bottom[0] - top[0], bottom[1] - top[1]);
    // The mean colour of a small square about a point; false off the picture.
    const int half = std::max(int(eyes * 0.008), 0);
    auto colour = [&](double x, double y, std::array<double, 3>& c) {
        const int cx = int(std::lround(x)), cy = int(std::lround(y));
        if (cx - half < 0 || cy - half < 0 || cx + half >= width || cy + half >= height) return false;
        c = {0, 0, 0};
        for (int v = cy - half; v <= cy + half; ++v)
            for (int u = cx - half; u <= cx + half; ++u)
                for (int k = 0; k < 3; ++k) c[size_t(k)] += rgb[size_t(v) * size_t(row_bytes) + size_t(u) * 3 + size_t(k)];
        for (double& k : c) k /= (2 * half + 1) * (2 * half + 1);
        return true;
    };
    auto light = [](const std::array<double, 3>& c) { return 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2]; };
    auto red = [](const std::array<double, 3>& c) { return (c[0] - c[1]) / std::max(c[0], 1.0); };
    std::vector<double> skin, skin_reds;                    // the cheeks and the forehead
    for (int i : {50, 280, 205, 425, 151}) {
        std::array<double, 3> c;
        const auto q = at(i);
        if (colour(q[0], q[1], c)) { skin.push_back(light(c)); skin_reds.push_back(red(c)); }
    }
    if (skin.size() < 3) return 1;
    std::nth_element(skin.begin(), skin.begin() + long(skin.size() / 2), skin.end());
    std::nth_element(skin_reds.begin(), skin_reds.begin() + long(skin_reds.size() / 2), skin_reds.end());
    const double skin_light = skin[skin.size() / 2], tooth_red = skin_reds[skin_reds.size() / 2] + TOOTH_REDDER;
    if (skin_light < 15) return 1;                          // too dark a picture to tell
    measure[0] = measure[1] = 0;
    if (gap / eyes < INSIDE_MARGIN) return 0;
    // Nine lines from the upper lip's inner edge to the lower one's, about the middle of the mouth: on each the longest
    // stretch that is not teeth. The middle one of the nine counts (a gap between two teeth is on one or two).
    const int steps = std::max(std::min(int(gap), 64), 12);
    // The upper teeth: on the same lines the first stretch of teeth from the upper lip down. The lip's edge is found a
    // little too low or too high, so the line starts above it, in the lip.
    std::vector<double> runs, uppers;
    const double above = std::min(0.25 * gap, UPPER_ABOVE * eyes), step = std::max(gap / 64, 0.5);
    for (int line = -4; line <= 4; ++line) {
        const double aside = line * 0.025, ox = (right[0] - left[0]) * aside, oy = (right[1] - left[1]) * aside;
        int run = 0, longest = 0;
        for (int s = 0; s < steps; ++s) {
            const double t = (s + 0.5) / steps;
            std::array<double, 3> c;
            if (!colour(top[0] + (bottom[0] - top[0]) * t + ox, top[1] + (bottom[1] - top[1]) * t + oy, c)) return 1;
            const bool tooth = red(c) < tooth_red && light(c) > INSIDE_DARK * skin_light;
            run = tooth ? 0 : run + 1;
            longest = std::max(longest, run);
        }
        runs.push_back(gap * longest / steps);
        double first = -1, last = -1;
        for (double s = -above; s < gap * 1.05; s += step) {
            std::array<double, 3> c;
            if (!colour(top[0] + (bottom[0] - top[0]) * s / gap + ox, top[1] + (bottom[1] - top[1]) * s / gap + oy, c)) break;
            const bool tooth = red(c) < tooth_red && light(c) > INSIDE_DARK * skin_light;
            if (tooth && first < 0) first = s;
            if (tooth) last = s + step;
            if (!tooth && first >= 0) break;
        }
        uppers.push_back(first < 0 ? 0 : last - first);
    }
    std::nth_element(runs.begin(), runs.begin() + 4, runs.end());
    measure[0] = float(std::max(runs[4] / eyes - INSIDE_MARGIN, 0.0));
    std::nth_element(uppers.begin(), uppers.begin() + 4, uppers.end());
    double upper = uppers[4] / eyes;
    if (measure[0] <= 0 && upper > UPPER_ALONE) {
        // Teeth together: the line where the rows meet is too faint to find, and a long stretch is both rows, each about
        // half of it. In between, from one reading to the other without a jump.
        const double both = std::min((upper - UPPER_ALONE) / (UPPER_BOTH - UPPER_ALONE), 1.0);
        upper = upper * (1 - 0.5 * both);
    }
    measure[1] = float(upper);
    return 0;
}

void avc_lip_rounding(float width, float opening, float rest_width, float mouth_left, float mouth_right, float tracker_pucker, float rounding[2]) {
    if (!rounding) return;
    rounding[0] = rounding[1] = 0;
    if (!(rest_width > 0) || !std::isfinite(width) || !std::isfinite(opening)) return;
    auto unit = [](float v) { return std::isfinite(v) ? std::min(std::max(v, 0.0f), 1.0f) : 0.0f; };
    // See avatar_core_control.h for where the numbers come from.
    const float none = 0.01f, apart = 0.10f, aside = 0.4f, pucker_gain = 3.5f, funnel_gain = 8.0f, most = 0.5f;
    float narrower = std::max(1 - width / rest_width - none, 0.0f);
    narrower *= unit(1 - std::max(mouth_left, mouth_right) / aside) * (1 - unit(tracker_pucker));
    float open = unit(opening / apart);
    rounding[0] = std::min(pucker_gain * narrower * (1 - open), most);
    rounding[1] = std::min(funnel_gain * narrower * open, most);
}

int avc_controller_add_mood(avc_controller* controller) {
    if (!controller) return -1;
    int i = controller->add(Layer::Mood, AVC_BLEND_ADD);
    Layer& l = controller->layers[size_t(i)];
    int n = controller->count();
    l.set.assign(size_t(n), 0);
    // Each action unit's shapes in this avatar.
    auto resolve = [&](const AUShape* list, int most, std::vector<std::pair<int, float>>& out) {
        for (int i = 0; i < most && list[i].name; ++i) {
            int k = avc_controller_shape_index(controller, list[i].name);
            if (k >= 0) out.push_back({k, list[i].weight});
        }
    };
    for (int a = 0; a < AU_COUNT; ++a) {
        resolve(AU_DEFS[a].left, 4, l.au_left[a]);
        resolve(AU_DEFS[a].right, 4, l.au_right[a]);
        resolve(AU_DEFS[a].both, 3, l.au_both[a]);
    }
    for (int list = 0; list < IDLE_LISTS; ++list)
        for (const IdleShape* s = IDLE_SHAPES[list]; s && s->name; ++s) {
            int k = avc_controller_shape_index(controller, s->name);
            if (k >= 0) l.idle_face[list].push_back({k, s->weight});
        }
    // What of the mouth the speech decides while it talks: the jaw and how the lips part, round and press (all of it);
    // the corners and the cheeks the feeling keeps, at two thirds (a smile through speech; less of it, as the speech's
    // own mouth moves too).
    for (int k = 0; k < n; ++k) {
        const std::string& name = controller->names[size_t(k)];
        auto starts = [&](const char* head) { return name.rfind(head, 0) == 0; };
        if (starts("jaw") || starts("mouthClose") || starts("mouthFunnel") || starts("mouthPucker") || starts("mouthPress") ||
            starts("mouthRoll") || starts("mouthLowerDown") || starts("mouthUpperUp") || starts("mouthShrug"))
            l.set[size_t(k)] = 2;
        else if (starts("mouth") || starts("cheek"))
            l.set[size_t(k)] = 1;
    }
    return i;
}

int avc_controller_set_mood(avc_controller* controller, int layer, int mood, float intensity) {
    Layer* l = controller ? controller->layer(layer, Layer::Mood) : nullptr;
    if (!l || mood < 0 || mood >= AVC_MOOD_COUNT) return 1;
    l->mood_on = true;
    l->mood = mood;
    l->intensity = std::min(std::max(intensity, 0.0f), 1.0f);
    return 0;
}

int avc_controller_set_mood_feel(avc_controller* controller, int layer, float pace, float noise) {
    Layer* l = controller ? controller->layer(layer, Layer::Mood) : nullptr;
    if (!l) return 1;
    l->pace = std::min(std::max(std::isfinite(pace) ? pace : 1.0f, 0.25f), 4.0f);
    l->noise = std::min(std::max(std::isfinite(noise) ? noise : 1.0f, 0.0f), 2.0f);
    return 0;
}

void avc_controller_clear_mood(avc_controller* controller, int layer) {
    if (Layer* l = controller ? controller->layer(layer, Layer::Mood) : nullptr) l->mood_on = false;
}

int avc_controller_mood(const avc_controller* controller, int layer) {
    if (!controller || layer < 0 || layer >= int(controller->layers.size())) return -1;
    const Layer& l = controller->layers[size_t(layer)];
    return l.kind == Layer::Mood && l.mood_on ? l.mood : -1;
}

void avc_controller_idle_head_pose(const avc_controller* controller, int layer, float pose[3]) {
    if (!pose) return;
    pose[0] = pose[1] = pose[2] = 0;
    if (!controller || layer < 0 || layer >= int(controller->layers.size())) return;
    const Layer& l = controller->layers[size_t(layer)];
    if (l.kind == Layer::Mood) std::copy(l.idle_head, l.idle_head + 3, pose);
}

double avc_controller_idle_time(const avc_controller* controller, int layer, int* round) {
    if (round) *round = 0;
    if (!controller || layer < 0 || layer >= int(controller->layers.size())) return -1;
    const Layer& l = controller->layers[size_t(layer)];
    if (l.kind != Layer::Mood || l.idle_now < 0) return -1;
    if (round) *round = l.idle_round;
    return l.idle_now;
}

int avc_controller_idle_beats(const avc_controller* controller, int layer, int mood, int round, avc_idle_beat* beats, int most) {
    if (!controller || layer < 0 || layer >= int(controller->layers.size()) || mood < 0 || mood >= AVC_MOOD_COUNT || round < 0) return 0;
    const Layer& l = controller->layers[size_t(layer)];
    if (l.kind != Layer::Mood) return 0;
    IdleScript made;
    const IdleScript* sc = &l.scripts[mood];
    if (sc->mood != mood || sc->round != round) {
        made = make_idle(mood, round);
        sc = &made;
    }
    std::vector<avc_idle_beat> all;
    for (size_t k = 0; k < sc->looks.size(); ++k) {
        const IdleLook& look = sc->looks[k];
        if (look.kind == AVC_IDLE_LOOK) continue;
        double end = k + 1 < sc->looks.size() ? sc->looks[k + 1].at : AVC_IDLE_SECONDS;
        all.push_back({float(look.at), float(end - look.at), look.kind});
    }
    for (const IdleMoment& m : sc->moments) all.push_back({float(m.at), m.attack + m.hold + m.release, m.kind});
    for (size_t k = 1; k < sc->holds.size(); ++k) all.push_back({float(sc->holds[k].at), sc->holds[k].lasts, AVC_IDLE_POSTURE});
    std::stable_sort(all.begin(), all.end(), [](const avc_idle_beat& a, const avc_idle_beat& b) { return a.start < b.start; });
    for (int k = 0; k < std::min(most, int(all.size())); ++k) beats[k] = all[size_t(k)];
    return int(all.size());
}

// How much a frame of a clip speaks: the jaw and the lower lip, which open with the voice.
static float voice_of(const avc_controller* c, const Layer& l, int frame) {
    frame = std::min(std::max(frame, 0), l.frame_count - 1);
    const float* row = l.frames.data() + size_t(frame) * size_t(c->count());
    float v = c->jaw_open >= 0 ? row[c->jaw_open] : 0.0f;
    if (c->lower_down_left >= 0 && c->lower_down_right >= 0) v += 0.3f * (row[c->lower_down_left] + row[c->lower_down_right]);
    return v;
}
// The mean of that over the clip's frames from `from` to `to` seconds.
static float voice_between(const avc_controller* c, const Layer& l, double from, double to) {
    int a = int(std::floor(from * l.fps)), b = std::max(int(std::floor(to * l.fps)), a);
    float sum = 0;
    for (int f = a; f <= b; ++f) sum += voice_of(c, l, f);
    return sum / float(b - a + 1);
}

void avc_controller_head_pose(const avc_controller* controller, int clip_layer, int style, float amount, float pose[3]) {
    if (!pose) return;
    pose[0] = pose[1] = pose[2] = 0;
    if (!controller || clip_layer < 0 || clip_layer >= int(controller->layers.size()) || style < 0 || style >= AVC_HEAD_STYLE_COUNT) return;
    const Layer& l = controller->layers[size_t(clip_layer)];
    if (l.kind != Layer::Clip || l.frame_count == 0 || l.time < 0) return;
    const double t = l.time, length = l.frame_count / l.fps;
    if (t > length) return;
    const HeadStyle& s = HEAD_STYLES[style];
    const double tau = 2 * 3.14159265358979323846;
    // In over the first half second of the speech, out over the last; the waves start from the head at rest.
    float in = smoothstep(float(t / 0.5)) * smoothstep(float((length - t) / 0.6));
    // The voice: lately (the phrase) and now (the syllable); a stress is the syllable above the phrase.
    // Each looked at over a fifth of a second around now, so that a nod takes about as long as a syllable and does not
    // jump from frame to frame (taken at the frame alone, a calm head dipped at 36 degrees a second).
    // Over 0.4 s since 17 Dec 2026 (nine looks, weighted to the middle): over 0.2 s the nods still came and went in a
    // jolt, up to 1800 degrees a second squared.
    float voiced = 0, stress = 0, weights = 0;
    for (int k = -4; k <= 4; ++k) {
        double at = t + 0.05 * k;
        float phrase = voice_between(controller, l, at - 0.7, at);
        float syllable = voice_between(controller, l, at - 0.15, at + 0.05);
        float weight = 5.0f - float(std::abs(k));
        voiced += weight * smoothstep(phrase / 0.15f);
        stress += weight * smoothstep((syllable - phrase) / 0.12f);
        weights += weight;
    }
    voiced /= weights;
    stress /= weights;
    double w = t * s.tempo;
    float yaw = s.yaw * float(0.65 * std::sin(tau * w / 6.1 + 0.6) + 0.35 * std::sin(tau * w / 2.9 + 2.0)) * (0.55f + 0.45f * voiced);
    float pitch = s.pitch * float(0.6 * std::sin(tau * w / 4.3 + 1.9) + 0.4 * std::sin(tau * w / 2.3 + 0.4)) * (0.6f + 0.4f * voiced);
    float roll = s.roll * float(0.7 * std::sin(tau * w / 5.3 + 0.3) + 0.3 * std::sin(tau * w / 3.1 + 2.6)) * (0.6f + 0.4f * voiced);
    pitch += 1.5f * s.nod * stress + s.chin;      // half as much again: the spring below takes much of a quick nod
    pitch += s.bob * voiced * float(std::sin(tau * t * 1.5));               // 1.5 and 2 a second (were 2.3 and 3.1)
    yaw += s.shake * stress * float(std::sin(tau * t * 2.0 + 1.0));
    float k = in * std::max(amount, 0.0f);
    float want[3] = {yaw * k, pitch * k, roll * k};
    // A head is heavy: the pose goes through a critically damped spring, quicker the livelier the style, so that no nod
    // or turn starts or stops with a jolt. Anew when the clip starts again, jumps, or the style changes.
    const float stiffness[4] = {3.5f, 4.0f, 5.0f, 6.0f};
    double dt = t - l.talk_seen;
    if (l.talk_seen < 0 || dt < 0 || dt > 0.25 || l.talk_style != style) {
        std::copy(want, want + 3, l.talk_head);
        std::fill(l.talk_speed, l.talk_speed + 3, 0.0f);
        dt = 0;
    }
    l.talk_seen = t;
    l.talk_style = style;
    const float spring = stiffness[style];
    const int steps = std::max(1, int(std::ceil(dt * 240)));
    const float h = float(dt) / float(steps);
    for (int i = 0; i < steps; ++i)
        for (int a = 0; a < 3; ++a) {
            float accel = spring * spring * (want[a] - l.talk_head[a]) - 2 * spring * l.talk_speed[a];
            l.talk_speed[a] += accel * h;
            l.talk_head[a] += l.talk_speed[a] * h;
        }
    std::copy(l.talk_head, l.talk_head + 3, pose);
}

float avc_controller_live_activity(const avc_controller* controller, int layer) {
    if (!controller || layer < 0 || layer >= int(controller->layers.size())) return 0;
    const Layer& l = controller->layers[size_t(layer)];
    return l.kind == Layer::Live ? l.activity : 0;
}

void avc_controller_set_strength(avc_controller* controller, int layer, float strength) {
    if (controller && layer >= 0 && layer < int(controller->layers.size())) controller->layers[size_t(layer)].strength = std::min(std::max(strength, 0.0f), 1.0f);
}

// One picture of the speech with the upper lip brought down over the teeth (avc_controller_set_speech_teeth).
static void cover_teeth(const avc_controller* c, const Layer& l, float* row) {
    const float FROM = 1.0f, MOST = 2.4f, BELOW = 2.5f;                     // mm
    const int n = c->count(), left = c->upper_up_left, right = c->upper_up_right, jaw = c->jaw_open;
    if (int(l.teeth_mm.size()) != n || left < 0 || right < 0 || jaw < 0) return;
    float shown = l.teeth_rest, open = 0;
    for (int k = 0; k < n; ++k) { shown += l.teeth_mm[size_t(k)] * row[k]; open += l.parts_mm[size_t(k)] * row[k]; }
    if (shown <= FROM || open <= 0) return;
    // As far as the mouth is open: shut lips stay where they meet.
    float over = (shown - FROM - (MOST - FROM) * (1 - std::exp(-(shown - FROM) / (MOST - FROM)))) * smoothstep(open / 3);
    float down = 0;
    // First what only raises the lip is taken back, then the lip goes below its rest.
    float raised = 0;
    for (int k : {left, right, c->shrug_upper, c->roll_upper}) if (k >= 0) raised += std::max(l.teeth_mm[size_t(k)], 0.0f) * std::max(row[k], 0.0f);
    if (raised > 0) {
        const float off = std::min(over / raised, 1.0f);
        for (int k : {left, right, c->shrug_upper, c->roll_upper}) if (k >= 0 && l.teeth_mm[size_t(k)] > 0) { down += l.parts_mm[size_t(k)] * std::max(row[k], 0.0f) * off; row[k] -= std::max(row[k], 0.0f) * off; }
        over -= off * raised;
    }
    const float per = l.teeth_mm[size_t(left)] + l.teeth_mm[size_t(right)];
    if (over > 0 && per > 1) {
        const float w = std::min(over, BELOW) / per;
        row[left] -= w; row[right] -= w;
        down += w * (l.parts_mm[size_t(left)] + l.parts_mm[size_t(right)]);
    }
    if (down > 0 && l.parts_mm[size_t(jaw)] > 1) row[jaw] = std::max(std::min(row[jaw] + down / l.parts_mm[size_t(jaw)], 1.0f), row[jaw]);
}

void avc_controller_evaluate(const avc_controller* controller, double now, float* weights) {
    if (!controller || !weights) return;
    int n = controller->count();
    std::fill(weights, weights + n, 0.0f);
    std::vector<int> order = controller->order;
    for (int i = 0; i < int(controller->layers.size()); ++i)
        if (std::find(order.begin(), order.end(), i) == order.end()) order.push_back(i);
    bool talking = false;                // a clip applied before this layer is playing
    for (int index : order) {
        const Layer& l = controller->layers[size_t(index)];
        float strength = l.strength;
        if (l.yields_to >= 0) strength *= 1 - controller->layers[size_t(l.yields_to)].activity;
        auto blend = [&](int shape, float value) {
            float& w = weights[shape];
            switch (l.blend) {
            case AVC_BLEND_ADD: w += strength * value; break;
            case AVC_BLEND_MAX: w = std::max(w, strength * value); break;
            default: w += strength * (value - w); break;
            }
        };
        switch (l.kind) {
        case Layer::Clip: {
            if (l.frame_count == 0 || l.time < 0) break;
            talking = true;
            // Between two frames of the take the face is on its way from one to the other. Held until the next, a take of 30 frames a
            // second moved the mouth in every other picture of a screen that draws 60: it was seen as a stutter (25 Dec 2026).
            const double at = std::min(l.time * l.fps, double(l.frame_count - 1));
            const int frame = int(std::floor(at)), next = std::min(frame + 1, l.frame_count - 1);
            const float on = float(at - frame);
            const float* row = l.frames.data() + size_t(frame) * size_t(n);
            const float* to = l.frames.data() + size_t(next) * size_t(n);
            std::vector<float> face(row, row + n);
            for (int i = 0; i < n; ++i) face[size_t(i)] += on * (to[i] - row[i]);
            if (!l.teeth_mm.empty()) cover_teeth(controller, l, face.data());
            for (int i = 0; i < n; ++i) blend(i, face[size_t(i)]);
            break;
        }
        case Layer::Blink: {
            // While a mood's waiting blinks, its blinks stand in for these.
            for (const Layer& m : controller->layers)
                if (m.kind == Layer::Mood) strength *= 1 - m.idle_share;
            float closed = blink_closed(l, now);
            if (controller->blink_left >= 0) blend(controller->blink_left, closed);
            if (controller->blink_right >= 0) blend(controller->blink_right, closed);
            break;
        }
        case Layer::Values:
            for (int i = 0; i < n; ++i)
                if (l.set[size_t(i)]) blend(i, l.values[size_t(i)]);
            break;
        case Layer::Mood: {
            double dt = l.mood_seen > -1e8 ? std::min(std::max(now - l.mood_seen, 0.0), 0.25) : 0.0;
            l.mood_seen = now;
            // A change asked for (another feeling, another intensity, or none): each shape sets off towards it in its own
            // time (changing feeling, above), and the feelings' shares of the life go over in a smooth curve.
            const int want_mood = l.mood_on ? l.mood : -1;
            const float want_amount = l.mood_on ? l.intensity : 0.0f;
            if (want_mood != l.face_mood || want_amount != l.face_amount) {
                const bool new_feeling = want_mood != l.face_mood;
                unsigned int& r = l.change_seed;
                const float slow = l.pace, nz = l.noise;
                if (new_feeling) {
                    std::copy(l.mix, l.mix + 5, l.mix_from);
                    l.mix_at = now;
                    l.mix_for = (want_mood < 0 ? 3.0f : MOOD_LIFE[want_mood].speed) * slow;
                }
                if (new_feeling) {
                    // Let the feeling shown go; the new one comes once the face has rested a moment (not for surprise).
                    const int before = l.face_mood;
                    if (before >= 0 && l.feelings[before].held) {
                        l.feelings[before].held = false;
                        l.feelings[before].off = now;
                        l.feelings[before].leaving = slow;
                    }
                    if (want_mood >= 0) {
                        Feeling& f = l.feelings[want_mood];
                        float start[AU_COUNT];
                        double began;
                        bool laugh;
                        float moment = feeling_moment(f, want_mood, now, &began, &laugh);
                        for (int a = 0; a < AU_COUNT; ++a)
                            start[a] = f.ever ? feeling_level(f, want_mood, a, now, nz, moment, began, laugh) : 0.0f;
                        std::copy(start, start + AU_COUNT, f.start);
                        f.pace = slow;
                        const bool rests = before >= 0 && before != AVC_MOOD_NEUTRAL && before != want_mood;
                        f.on = now + (rests ? double(FEELINGS[want_mood].rest_before * uniform(r, 0.7f, 1.3f + 0.5f * nz) * slow) : 0.0);
                        f.off = 1e18;
                        f.held = true;
                        f.ever = true;
                        f.seed = idle_seed(want_mood, int(r & 0xffff), r);
                        next_random(r);
                        f.side = uniform(r, -0.1f, 0.1f) * nz;
                    }
                }
                if (new_feeling && want_mood >= 0) {
                    const Gesture& gesture = FEELING_GESTURE[want_mood];
                    l.change_at = l.feelings[want_mood].on;
                    l.change_to = want_mood;
                    l.change_side = next_random(r) < 0.5f ? -1.0f : 1.0f;
                    if (next_random(r) < gesture.blink_chance) {
                        l.change_blink = l.feelings[want_mood].on + (gesture.blink_after + uniform(r, 0.0f, 0.3f * nz)) * slow;
                        l.change_blink_for = gesture.blink_for;
                    }
                }
                l.face_mood = want_mood;
                l.face_amount = want_amount;
            }
            {
                float f = minimum_jerk(float((now - l.mix_at) / std::max(l.mix_for, 0.05f)));
                for (int m = 0; m < AVC_MOOD_COUNT; ++m) {
                    float want = m == l.face_mood ? 1.0f : 0.0f;
                    l.mix[m] = l.mix_from[m] + (want - l.mix_from[m]) * f;
                }
            }
            // The feelings' face now: each action unit on each side, and what their moments do to the head.
            if (l.face_mood >= 0) l.amount_shown += float(1 - std::exp(-dt / 0.35)) * (l.face_amount - l.amount_shown);
            float au_side[2][AU_COUNT] = {}, feeling_pitch = 0;
            bool face_left = false;
            for (int m = 0; m < AVC_MOOD_COUNT; ++m) {
                const Feeling& f = l.feelings[m];
                if (!f.ever || (!f.held && now > f.off + 10.0 * f.leaving)) continue;
                double began;
                bool laugh;
                float moment = feeling_moment(f, m, now, &began, &laugh);
                if (f.held || now < f.off + 3.0 * f.leaving) {
                    float fade = now > f.off ? 1 - minimum_jerk(float((now - f.off) / (2.0 * f.leaving))) : 1.0f;
                    feeling_pitch += FEELING_MOMENTS[m].head * moment * fade;
                    if (laugh) feeling_pitch += 0.5f * moment * fade * float(0.5 - 0.5 * std::cos(2 * 3.14159265358979323846 * 2.1 * (now - began)));
                }
                const float lean = f.side + 0.06f * l.noise * wander(now, 3.3f, f.seed + 9u);
                for (int a = 0; a < AU_COUNT; ++a) {
                    float v = feeling_level(f, m, a, now, l.noise, moment, began, laugh) * l.amount_shown;
                    au_side[0][a] += v * (1 + lean);
                    au_side[1][a] += v * (1 - lean);
                    face_left = face_left || v > 1e-4f;
                }
            }
            // The action units as this avatar's shapes; the mouth's given over to the speech while it plays, and a wide or
            // narrowed eye shut all the same by a blink.
            auto put_face = [&](const float shut[2]) {
                std::vector<float> face(size_t(n), 0.0f);
                for (int a = 0; a < AU_COUNT; ++a) {
                    float left = std::min(au_side[0][a], 1.0f), right = std::min(au_side[1][a], 1.0f);
                    for (const auto& [k, w] : l.au_left[a]) face[size_t(k)] += w * left;
                    for (const auto& [k, w] : l.au_right[a]) face[size_t(k)] += w * right;
                    for (const auto& [k, w] : l.au_both[a]) face[size_t(k)] += w * 0.5f * (left + right);
                }
                for (int k = 0; k < n; ++k) {
                    float w = std::min(face[size_t(k)], 1.0f);
                    if (w <= 0) continue;
                    unsigned char mouth = l.set[size_t(k)];
                    if (mouth == 2) w *= 1 - l.talk;
                    else if (mouth == 1) w *= 1 - l.talk / 3;
                    if (k == controller->wide_left || k == controller->squint_left) w *= 1 - shut[0];
                    if (k == controller->wide_right || k == controller->squint_right) w *= 1 - shut[1];
                    weights[k] += strength * w;
                }
            };
            float total = 0;
            l.talk += float(1 - std::exp(-dt / 0.15)) * ((talking ? 1.0f : 0.0f) - l.talk);
            l.settle += float(1 - std::exp(-dt / 0.45)) * ((talking ? 1.0f : 0.0f) - l.settle);
            total = 0;
            for (int m = 0; m < AVC_MOOD_COUNT; ++m) total += l.mix[m];
            if (total < 1e-4f && face_left) {
                // The feeling's face still letting go (it may outlast the life's share): it alone.
                const float open[2] = {0, 0};
                put_face(open);
                l.idle_share = 0;
                std::fill(l.idle_head, l.idle_head + 3, 0.0f);
                break;
            }
            if (total < 1e-4f) l.head_sprung = false;
            if (total < 1e-4f) {
                // Off: the waiting starts anew when a mood is next set.
                l.idle_share = 0;
                std::fill(l.idle_head, l.idle_head + 3, 0.0f);
                if (!l.mood_on) l.idle_origin = -1;
                l.idle_now = -1;
                break;
            }
            // This moment's life: the feelings' own, in the share each is shown.
            MoodLife life{};
            float* field[] = {&life.breath, &life.nostril, &life.wander, &life.drift, &life.rest_y, &life.speed};
            for (int m = 0; m < AVC_MOOD_COUNT; ++m) {
                const float* from[] = {&MOOD_LIFE[m].breath, &MOOD_LIFE[m].nostril, &MOOD_LIFE[m].wander, &MOOD_LIFE[m].drift,
                                       &MOOD_LIFE[m].rest_y, &MOOD_LIFE[m].speed};
                for (int f = 0; f < 6; ++f) *field[f] += *from[f] * l.mix[m] / total;
            }
            auto add = [&](int shape, float value) { if (shape >= 0) weights[shape] += strength * total * value; };
            // The waiting's moments of the face, added once the feeling's face is there, as far as there is room below 1
            // (a smile on a happy face, the brows raised on a surprised one).
            std::vector<float> extra(size_t(n), 0.0f);
            auto add_moment = [&](int shape, float value) { if (shape >= 0) extra[size_t(shape)] += value; };

            // The waiting: where this moment is in its round, and what each feeling shown has the eyes, the head, the
            // lids and the face do there.
            if (l.idle_origin < 0) l.idle_origin = now;
            const double since = std::max(now - l.idle_origin, 0.0);
            const int round = int(since / AVC_IDLE_SECONDS);
            const double u = since - round * AVC_IDLE_SECONDS;
            l.idle_now = u;
            l.idle_round = round;
            float gaze[2] = {0, 0}, head[3] = {0, 0, 0}, lid = 0;
            const float quiet = 1 - l.talk;          // the face's moments give way to the speech
            int dominant = 0;
            for (int m = 1; m < AVC_MOOD_COUNT; ++m) if (l.mix[m] > l.mix[dominant]) dominant = m;
            for (int m = 0; m < AVC_MOOD_COUNT; ++m) {
                if (l.mix[m] < 0.005f) continue;
                IdleScript& sc = l.scripts[m];
                if (sc.mood != m || sc.round != round) sc = make_idle(m, round);
                const float share = l.mix[m] / total;
                float g[2], h[3], s;
                idle_pose(sc, u, g, h, s);
                // The head goes over from one feeling's way of holding it to the other's; the eyes and the lids follow
                // one feeling's round, the one most shown (a blend of two would glide, and blink half way).
                for (int a = 0; a < 3; ++a) head[a] += share * h[a];
                if (m == dominant) {
                    std::copy(g, g + 2, gaze);
                    lid = s;
                }
                for (const IdleMoment& mo : sc.moments) {
                    if (mo.at > u) break;
                    float e = idle_envelope(mo, u) * mo.amount * share * quiet;
                    if (e <= 0) continue;
                    if (mo.kind == AVC_IDLE_SIGH) {
                        // In (the nostrils and the brows up a little, the chin with them), then out through lips just
                        // parted, the lids heavy for a moment, the head settling.
                        double v = u - mo.at;
                        float in = v < mo.attack + mo.hold ? smoothstep(float(v / mo.attack))
                                 : 1 - smoothstep(float((v - mo.attack - mo.hold) / (0.8f * mo.release)));
                        float out = float(std::sin(3.14159265358979323846 * std::min(std::max((v - mo.attack) / (mo.release + mo.hold), 0.0), 1.0)));
                        float k = mo.amount * share * quiet;
                        add_moment(controller->sneer_left, 0.1f * in * k);
                        add_moment(controller->sneer_right, 0.1f * in * k);
                        add_moment(controller->inner_left, 0.12f * in * k);
                        add_moment(controller->inner_right, 0.12f * in * k);
                        add_moment(controller->jaw_open, 0.035f * out * k);
                        add_moment(controller->blink_left, 0.12f * out * k);
                        add_moment(controller->blink_right, 0.12f * out * k);
                        head[1] += (-2.0f * in + 1.2f * out) * mo.amount * share;
                        continue;
                    }
                    int list = mo.kind;
                    if (mo.kind == AVC_IDLE_SMIRK && mo.side) list = IDLE_SMIRK_RIGHT;
                    if (mo.kind == AVC_IDLE_BROWS && m == AVC_MOOD_SAD) list = IDLE_SAD_BROWS;
                    for (const auto& [shape, w] : l.idle_face[list]) add_moment(shape, w * e);
                    if (mo.kind == AVC_IDLE_SWALLOW) head[1] += 0.9f * e;
                }
            }
            // When the eyes go over to another feeling's round they jump there, as in any saccade.
            if (dominant != l.gaze_owner) {
                if (l.gaze_owner >= 0) {
                    l.gaze_switch = now;
                    std::copy(l.gaze_last, l.gaze_last + 2, l.gaze_switch_from);
                }
                l.gaze_owner = dominant;
            }
            {
                float jump = std::hypot(gaze[0] - l.gaze_switch_from[0], gaze[1] - l.gaze_switch_from[1]);
                float f = minimum_jerk(float((now - l.gaze_switch) / saccade_time(jump)));
                for (int a = 0; a < 2; ++a) gaze[a] = l.gaze_switch_from[a] + (gaze[a] - l.gaze_switch_from[a]) * f;
                std::copy(gaze, gaze + 2, l.gaze_last);
            }
            // The blink and the head's gesture that come with a new feeling.
            {
                double v = now - l.change_blink;
                float f = l.change_blink_for, c = 0.075f * f, hold = 0.03f * f, open = 0.165f * f;
                if (v >= 0 && v < c + hold + open)
                    lid = std::max(lid, v < c ? smoothstep(float(v / c)) : v < c + hold ? 1.0f : 1 - smoothstep(float((v - c - hold) / open)));
                if (l.change_to >= 0) {
                    const Gesture& gesture = FEELING_GESTURE[l.change_to];
                    double w = (now - l.change_at) / std::max(l.feelings[l.change_to].pace, 0.2f);
                    float e = w < 0 || w > gesture.in + gesture.hold + gesture.out ? 0.0f
                            : w < gesture.in ? minimum_jerk(float(w / gesture.in))
                            : w < gesture.in + gesture.hold ? 1.0f
                            : 1 - minimum_jerk(float((w - gesture.in - gesture.hold) / gesture.out));
                    head[1] += gesture.pitch * e;
                    head[2] += gesture.roll * l.change_side * e;
                }
            }
            head[1] += feeling_pitch;
            // The head never quite still: a slow sway, and the chin rising a little with each breath in. The breath keeps
            // its phase when its pace changes with the feeling (worked out from the clock it jumped, and the nostrils
            // fluttered while the feelings changed over).
            l.breath_phase += dt / std::max(life.breath, 1.0f);
            float breath = 0.5f - 0.5f * float(std::cos(2 * 3.14159265358979323846 * l.breath_phase));
            breath = breath * breath;
            head[0] += 0.9f * wander(now, 4.7f, 31u) + 0.5f * wander(now, 11.3f, 32u);
            head[1] += 0.45f * wander(now, 3.9f, 33u) + 0.3f * wander(now, 9.1f, 34u) - 0.35f * breath;
            head[2] += 0.6f * wander(now, 5.3f, 35u) + 0.4f * wander(now, 12.7f, 36u);
            // A head is heavy: it follows all of the above through a critically damped spring (about 0.4 s to most of the
            // way), so that no turn, gesture or bob starts or stops with a jolt.
            if (!l.head_sprung) {
                std::copy(head, head + 3, l.head_at);
                std::fill(l.head_speed, l.head_speed + 3, 0.0f);
                l.head_sprung = true;
            }
            {
                const float w = 4.5f;
                const int steps = std::max(1, int(std::ceil(dt * 240)));
                const float h = float(dt) / float(steps);
                for (int i = 0; i < steps; ++i)
                    for (int a = 0; a < 3; ++a) {
                        float accel = w * w * (head[a] - l.head_at[a]) - 2 * w * l.head_speed[a];
                        l.head_speed[a] += accel * h;
                        l.head_at[a] += l.head_speed[a] * h;
                    }
                std::copy(l.head_at, l.head_at + 3, head);
            }
            // While the speech plays the eyes come back to the one looked at and the head to rest.
            for (int a = 0; a < 2; ++a) gaze[a] *= 1 - l.settle;
            for (int a = 0; a < 3; ++a) {
                head[a] *= 1 - l.settle;
                l.idle_head[a] = head[a] * total;
            }
            l.idle_share = std::min(total, 1.0f) * quiet;

            // The eyes of a blink layer that comes after, and the waiting's own: a wide or narrowed eye shuts all the same.
            float shut[2] = {lid * l.idle_share, lid * l.idle_share};
            for (const Layer& b : controller->layers)
                if (b.kind == Layer::Blink) {
                    float s = blink_closed(b, now) * (b.yields_to >= 0 ? 1 - controller->layers[size_t(b.yields_to)].activity : 1.0f);
                    s *= b.strength * (1 - l.idle_share);
                    shut[0] = shut[1] = std::max(shut[0], s);
                }
            put_face(shut);
            // Breathing: the nostrils flare a little as the breath comes in.
            add(controller->sneer_left, life.nostril * breath);
            add(controller->sneer_right, life.nostril * breath);
            // The brows and the mouth's corners wander on their own, slowly and not quite together.
            float brow = life.drift * (0.6f + 0.4f * wander(now, 3.7f, 1u));
            add(controller->inner_left, std::max(brow + life.drift * 0.5f * wander(now, 2.9f, 2u), 0.0f));
            add(controller->inner_right, std::max(brow + life.drift * 0.5f * wander(now, 3.1f, 3u), 0.0f));
            add(controller->outer_left, std::max(life.drift * wander(now, 4.3f, 4u), 0.0f));
            add(controller->outer_right, std::max(life.drift * wander(now, 4.1f, 5u), 0.0f));
            float corners = (1 - l.talk / 3) * life.drift;
            add(controller->smile_left, std::max(corners * (0.5f + wander(now, 5.3f, 6u)), 0.0f));
            add(controller->smile_right, std::max(corners * (0.5f + wander(now, 5.7f, 7u)), 0.0f));
            float side = 0.6f * corners * wander(now, 6.1f, 8u);
            add(controller->mouth_left, std::max(side, 0.0f));
            add(controller->mouth_right, std::max(-side, 0.0f));
            for (int k = 0; k < n; ++k)
                if (extra[size_t(k)] > 0) weights[k] += std::min(strength * total * extra[size_t(k)], std::max(1 - weights[k], 0.0f));
            // The eyes: where the waiting looks, less the head's own turn (they stay on the target as the head comes
            // round), lower or higher as the feeling rests them, with the small drift of a held gaze; within the eyes'
            // reach, in this rig's eyeLook weights (avatar::Renderer turns an eye 30 degrees out or in, 25 up and 30 down
            // at a weight of 1).
            float ex = gaze[0] - head[0] + 0.35f * wander(now, 0.45f, 9u);
            float ey = gaze[1] + head[1] + life.rest_y * (1 - l.settle) + 0.35f * wander(now, 0.5f, 10u);
            // Within the eyes' comfortable reach, coming to its edge gently rather than stopping there.
            ex = 22.0f * std::tanh(ex / 22.0f);
            ey = ey > 0 ? 17.0f * std::tanh(ey / 17.0f) : 21.0f * std::tanh(ey / 21.0f);
            float gx = ex / 30, gy = ey > 0 ? ey / 25 : ey / 30;
            // x > 0: to the avatar's left: its left eye looks out, its right eye in.
            add(controller->look[0], std::max(gx, 0.0f));
            add(controller->look[5], std::max(gx, 0.0f));
            add(controller->look[1], std::max(-gx, 0.0f));
            add(controller->look[4], std::max(-gx, 0.0f));
            add(controller->look[2], std::max(gy, 0.0f));
            add(controller->look[6], std::max(gy, 0.0f));
            add(controller->look[3], std::max(-gy, 0.0f));
            add(controller->look[7], std::max(-gy, 0.0f));
            // The waiting's blinks, over what is below (as a blink layer's would be).
            for (int eye : {controller->blink_left, controller->blink_right})
                if (eye >= 0) weights[eye] += strength * l.idle_share * std::max(lid - weights[eye], 0.0f);
            break;
        }
        case Layer::Live: {
            if (l.fresh) {
                l.fresh = false;
                l.fed_at = now;
            }
            // Time since the last look (none on the first, and none if the clock went back).
            double dt = l.seen_at > -1e8 ? std::min(std::max(now - l.seen_at, 0.0), 0.25) : 0.0;
            l.seen_at = now;
            bool fed = now - l.fed_at < 0.4 && now >= l.fed_at;
            // In and out over about a fifth of a second.
            float step = float(dt / 0.2);
            l.activity = fed ? std::min(l.activity + step, 1.0f) : std::max(l.activity - step, 0.0f);
            float follow = l.smooth > 0 ? float(1 - std::exp(-dt / l.smooth)) : 1.0f;
            if (l.activity <= 0 && !fed) {
                l.shown = l.values;         // start from where the tracker is when it comes back
                break;
            }
            strength *= l.activity;
            for (int i = 0; i < n; ++i) {
                l.shown[size_t(i)] += follow * (l.values[size_t(i)] - l.shown[size_t(i)]);
                blend(i, l.shown[size_t(i)]);
            }
            break;
        }
        }
    }
}
