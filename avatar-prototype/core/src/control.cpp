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

struct Layer {
    enum Kind { Clip, Blink, Values, Live, Mood } kind = Clip;
    int blend = AVC_BLEND_REPLACE;
    float strength = 1;
    // Clip
    std::vector<float> frames;
    int frame_count = 0;
    double fps = 30, time = -1;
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
    // Mood (avc_controller_set_mood): the feeling asked for, and how much of each feeling the face shows now (it goes
    // over to the one asked for in about a second); off until a mood is first set. `values` here: per shape, the five
    // feelings' weights for it at full intensity (shape * MOOD_COUNT + mood). `set`: how far the shape is the mouth's
    // and left to the speech while it talks (2: all of it, 1: a third of it, 0: none).
    bool mood_on = false;
    int mood = 0;
    float intensity = 1;
    mutable float mix[5] = {0, 0, 0, 0, 0};
    mutable float talk = 0;              // 0..1: how much a clip below this layer is playing (eases in and out)
    mutable double mood_seen = -1e9;     // the clock at the last evaluate
    // Where the eyes look (x: to the avatar's left, y: up, as eyeLook weights) and the glance under way.
    mutable float gaze_from[2] = {0, 0}, gaze_to[2] = {0, 0};
    mutable double glance_at = -1e9, next_glance = 0;
    mutable unsigned int seed = 0x9e3779b9u;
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

// ---- moods (avc_controller_set_mood) ---------------------------------------------------------------------------------
// Each feeling's face at full intensity, from the Facial Action Coding System's prototypes of the basic emotions
// (Ekman and Friesen), in this rig's shapes, kept short of the extremes so that the face still reads as a resting one:
//   happy: the cheeks raised and the lids narrowed with the smile (AU6 + AU12; a smile without the eyes reads as polite);
//   sad: the inner brows up and drawn together, the mouth's corners down, the chin up a little, lids heavy, eyes lowered
//        (AU1 + AU4 + AU15 + AU17);
//   angry: brows down and together, lids tight, the upper lid raised into a stare, nostrils up, lips pressed (AU4 + AU5 +
//        AU7 + AU9 + AU23/24). This rig's noseSneer lifts the upper lip too (3 mm per unit), and with 0.3 of it the
//        pressed lips stood apart over the teeth: so little of it, and a little mouthClose to keep the lips together;
//   surprised: brows up, eyes wide, jaw dropped a little, lips parted (AU1 + AU2 + AU5 + AU26).
// Neutral has no shapes of its own, only the life below. Left and right sides alike; the face's own unrest makes them
// differ.
struct MoodShape { const char* name; float weight; };
const MoodShape MOOD_HAPPY[] = {
    {"mouthSmileLeft", 0.68f}, {"mouthSmileRight", 0.68f}, {"cheekSquintLeft", 0.55f}, {"cheekSquintRight", 0.55f},
    {"eyeSquintLeft", 0.3f}, {"eyeSquintRight", 0.3f}, {"mouthDimpleLeft", 0.15f}, {"mouthDimpleRight", 0.15f},
    {"browOuterUpLeft", 0.08f}, {"browOuterUpRight", 0.08f}, {nullptr, 0}};
const MoodShape MOOD_SAD[] = {
    {"browInnerUpLeft", 0.6f}, {"browInnerUpRight", 0.6f}, {"browDownLeft", 0.18f}, {"browDownRight", 0.18f},
    {"mouthFrownLeft", 0.5f}, {"mouthFrownRight", 0.5f}, {"mouthShrugLower", 0.3f}, {"mouthPressLeft", 0.12f},
    {"mouthPressRight", 0.12f}, {"eyeBlinkLeft", 0.18f}, {"eyeBlinkRight", 0.18f}, {"eyeSquintLeft", 0.1f},
    {"eyeSquintRight", 0.1f}, {nullptr, 0}};
const MoodShape MOOD_ANGRY[] = {
    {"browDownLeft", 0.75f}, {"browDownRight", 0.75f}, {"eyeSquintLeft", 0.35f}, {"eyeSquintRight", 0.35f},
    {"eyeWideLeft", 0.18f}, {"eyeWideRight", 0.18f}, {"noseSneerLeft", 0.14f}, {"noseSneerRight", 0.14f},
    {"mouthPressLeft", 0.4f}, {"mouthPressRight", 0.4f}, {"mouthFrownLeft", 0.18f}, {"mouthFrownRight", 0.18f},
    {"mouthClose", 0.06f}, {nullptr, 0}};
const MoodShape MOOD_SURPRISED[] = {
    {"browInnerUpLeft", 0.8f}, {"browInnerUpRight", 0.8f}, {"browOuterUpLeft", 0.75f}, {"browOuterUpRight", 0.75f},
    {"eyeWideLeft", 0.7f}, {"eyeWideRight", 0.7f}, {"jawOpen", 0.2f}, {"mouthLowerDownLeft", 0.12f},
    {"mouthLowerDownRight", 0.12f}, {"mouthFunnel", 0.1f}, {nullptr, 0}};
const MoodShape* const MOOD_FACES[5] = {nullptr, MOOD_HAPPY, MOOD_SAD, MOOD_ANGRY, MOOD_SURPRISED};

// The face's own life while it idles, per feeling (neutral, happy, sad, angry, surprised):
//   breath: seconds a breath takes, and how far the nostrils flare with it (noseSneer);
//   unrest: how much each of the feeling's shapes wanders about its weight (a share of it), and how far the brows and
//           the mouth's corners wander on their own (weight);
//   glances: seconds between them (the least and the most), how far they go (eyeLook weight), where the eyes rest up
//            or down (+ up), and how often a glance comes back to the one looked at (eye contact);
//   speed: how quickly the face goes over to the feeling (seconds to most of the way).
struct MoodLife { float breath, nostril, wander, drift, glance_min, glance_max, reach, rest_y, contact, speed; };
const MoodLife MOOD_LIFE[5] = {
    {4.2f, 0.05f, 0.10f, 0.05f, 1.2f, 3.6f, 0.22f, 0.00f, 0.45f, 0.35f},
    {3.8f, 0.05f, 0.12f, 0.06f, 1.0f, 3.0f, 0.24f, 0.02f, 0.50f, 0.30f},
    {5.4f, 0.04f, 0.08f, 0.04f, 2.4f, 5.5f, 0.14f, -0.32f, 0.20f, 0.55f},
    {3.2f, 0.08f, 0.07f, 0.03f, 2.8f, 6.0f, 0.08f, 0.00f, 0.80f, 0.25f},
    {3.4f, 0.07f, 0.10f, 0.06f, 0.6f, 1.8f, 0.28f, 0.04f, 0.40f, 0.12f},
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
    int jaw_open = -1, lower_down_left = -1, lower_down_right = -1, upper_up_left = -1, upper_up_right = -1;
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
    l.values.assign(size_t(n) * AVC_MOOD_COUNT, 0.0f);
    l.set.assign(size_t(n), 0);
    for (int m = 0; m < AVC_MOOD_COUNT; ++m)
        for (const MoodShape* s = MOOD_FACES[m]; s && s->name; ++s) {
            int k = avc_controller_shape_index(controller, s->name);
            if (k >= 0) l.values[size_t(k) * AVC_MOOD_COUNT + size_t(m)] = s->weight;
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

void avc_controller_clear_mood(avc_controller* controller, int layer) {
    if (Layer* l = controller ? controller->layer(layer, Layer::Mood) : nullptr) l->mood_on = false;
}

int avc_controller_mood(const avc_controller* controller, int layer) {
    if (!controller || layer < 0 || layer >= int(controller->layers.size())) return -1;
    const Layer& l = controller->layers[size_t(layer)];
    return l.kind == Layer::Mood && l.mood_on ? l.mood : -1;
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
    float voiced = 0, stress = 0;
    for (int k = -2; k <= 2; ++k) {
        double at = t + 0.05 * k;
        float phrase = voice_between(controller, l, at - 0.7, at);
        float syllable = voice_between(controller, l, at - 0.15, at + 0.05);
        float weight = k == 0 ? 0.3f : std::abs(k) == 1 ? 0.2f : 0.15f;
        voiced += weight * smoothstep(phrase / 0.15f);
        stress += weight * smoothstep((syllable - phrase) / 0.12f);
    }
    double w = t * s.tempo;
    float yaw = s.yaw * float(0.65 * std::sin(tau * w / 6.1 + 0.6) + 0.35 * std::sin(tau * w / 2.9 + 2.0)) * (0.55f + 0.45f * voiced);
    float pitch = s.pitch * float(0.6 * std::sin(tau * w / 4.3 + 1.9) + 0.4 * std::sin(tau * w / 2.3 + 0.4)) * (0.6f + 0.4f * voiced);
    float roll = s.roll * float(0.7 * std::sin(tau * w / 5.3 + 0.3) + 0.3 * std::sin(tau * w / 3.1 + 2.6)) * (0.6f + 0.4f * voiced);
    pitch += s.nod * stress + s.chin;
    pitch += s.bob * voiced * float(std::sin(tau * t * 2.3));
    yaw += s.shake * stress * float(std::sin(tau * t * 3.1 + 1.0));
    float k = in * std::max(amount, 0.0f);
    pose[0] = yaw * k;
    pose[1] = pitch * k;
    pose[2] = roll * k;
}

float avc_controller_live_activity(const avc_controller* controller, int layer) {
    if (!controller || layer < 0 || layer >= int(controller->layers.size())) return 0;
    const Layer& l = controller->layers[size_t(layer)];
    return l.kind == Layer::Live ? l.activity : 0;
}

void avc_controller_set_strength(avc_controller* controller, int layer, float strength) {
    if (controller && layer >= 0 && layer < int(controller->layers.size())) controller->layers[size_t(layer)].strength = std::min(std::max(strength, 0.0f), 1.0f);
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
            int frame = int(std::min(std::floor(l.time * l.fps), double(l.frame_count - 1)));
            const float* row = l.frames.data() + size_t(frame) * size_t(n);
            for (int i = 0; i < n; ++i) blend(i, row[i]);
            break;
        }
        case Layer::Blink: {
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
            // The feelings shown go over to the one asked for (none while the layer is off), the speech's share likewise.
            float total = 0;
            for (int m = 0; m < AVC_MOOD_COUNT; ++m) total += l.mix[m];
            float speed = 0;
            for (int m = 0; m < AVC_MOOD_COUNT; ++m) speed += l.mix[m] * MOOD_LIFE[m].speed;
            speed = total > 0.01f ? speed / total : MOOD_LIFE[l.mood].speed;
            float follow = float(1 - std::exp(-dt / std::max(speed, 0.05f)));
            for (int m = 0; m < AVC_MOOD_COUNT; ++m) {
                float want = l.mood_on && m == l.mood ? 1.0f : 0.0f;
                l.mix[m] += follow * (want - l.mix[m]);
            }
            l.talk += float(1 - std::exp(-dt / 0.15)) * ((talking ? 1.0f : 0.0f) - l.talk);
            total = 0;
            for (int m = 0; m < AVC_MOOD_COUNT; ++m) total += l.mix[m];
            if (total < 1e-4f) break;
            // This moment's life: the feelings' own, in the share each is shown.
            MoodLife life{};
            float* field[] = {&life.breath, &life.nostril, &life.wander, &life.drift, &life.glance_min, &life.glance_max,
                              &life.reach, &life.rest_y, &life.contact, &life.speed};
            for (int m = 0; m < AVC_MOOD_COUNT; ++m) {
                const float* from[] = {&MOOD_LIFE[m].breath, &MOOD_LIFE[m].nostril, &MOOD_LIFE[m].wander, &MOOD_LIFE[m].drift,
                                       &MOOD_LIFE[m].glance_min, &MOOD_LIFE[m].glance_max, &MOOD_LIFE[m].reach, &MOOD_LIFE[m].rest_y,
                                       &MOOD_LIFE[m].contact, &MOOD_LIFE[m].speed};
                for (int f = 0; f < 10; ++f) *field[f] += *from[f] * l.mix[m] / total;
            }
            // The eyes of a blink layer that comes after: a wide or narrowed eye shuts all the same.
            float shut[2] = {0, 0};
            for (const Layer& b : controller->layers)
                if (b.kind == Layer::Blink) {
                    float s = blink_closed(b, now) * (b.yields_to >= 0 ? 1 - controller->layers[size_t(b.yields_to)].activity : 1.0f);
                    shut[0] = shut[1] = std::max(shut[0], s * b.strength);
                }
            const float amount = strength * l.intensity;
            auto add = [&](int shape, float value) { if (shape >= 0) weights[shape] += strength * total * value; };
            // The feeling's face, each shape wandering a little about its weight.
            for (int k = 0; k < n; ++k) {
                float w = 0;
                for (int m = 0; m < AVC_MOOD_COUNT; ++m) w += l.mix[m] * l.values[size_t(k) * AVC_MOOD_COUNT + size_t(m)];
                if (w == 0) continue;
                w *= 1 + life.wander * wander(now, 2.6f, unsigned(k) + 11u);
                unsigned char mouth = l.set[size_t(k)];
                if (mouth == 2) w *= 1 - l.talk;
                else if (mouth == 1) w *= 1 - l.talk / 3;
                if (k == controller->wide_left || k == controller->squint_left) w *= 1 - shut[0];
                if (k == controller->wide_right || k == controller->squint_right) w *= 1 - shut[1];
                weights[k] += amount * w;
            }
            // Breathing: the nostrils flare a little as the breath comes in.
            float breath = 0.5f - 0.5f * float(std::cos(2 * 3.14159265358979323846 * now / std::max(life.breath, 1.0f)));
            breath = breath * breath;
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
            // Glances: now and then the eyes go somewhere else, quickly (a saccade, about 70 ms), and stay there; often
            // back to the one looked at.
            if (now >= l.next_glance || now < l.glance_at) {
                for (int a = 0; a < 2; ++a) {
                    float t = smoothstep(float((now - l.glance_at) / 0.07));
                    l.gaze_from[a] = l.gaze_from[a] + (l.gaze_to[a] - l.gaze_from[a]) * t;
                }
                bool contact = next_random(l.seed) < life.contact;
                float x = contact ? 0.0f : (2 * next_random(l.seed) - 1) * life.reach;
                float y = contact ? 0.0f : (2 * next_random(l.seed) - 1) * life.reach * 0.6f;
                l.gaze_to[0] = x;
                l.gaze_to[1] = y;
                l.glance_at = now;
                l.next_glance = now + life.glance_min + (life.glance_max - life.glance_min) * next_random(l.seed);
            }
            float t = smoothstep(float((now - l.glance_at) / 0.07));
            float gx = l.gaze_from[0] + (l.gaze_to[0] - l.gaze_from[0]) * t + 0.012f * wander(now, 0.45f, 9u);
            float gy = l.gaze_from[1] + (l.gaze_to[1] - l.gaze_from[1]) * t + life.rest_y + 0.012f * wander(now, 0.5f, 10u);
            // x > 0: to the avatar's left: its left eye looks out, its right eye in.
            add(controller->look[0], std::max(gx, 0.0f));
            add(controller->look[5], std::max(gx, 0.0f));
            add(controller->look[1], std::max(-gx, 0.0f));
            add(controller->look[4], std::max(-gx, 0.0f));
            add(controller->look[2], std::max(gy, 0.0f));
            add(controller->look[6], std::max(gy, 0.0f));
            add(controller->look[3], std::max(-gy, 0.0f));
            add(controller->look[7], std::max(-gy, 0.0f));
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
