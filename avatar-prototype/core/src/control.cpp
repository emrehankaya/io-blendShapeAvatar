// Layered blendshape control. See avatar_core_control.h.
#include "avatar_core_control.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <string>
#include <vector>

namespace {

struct Layer {
    enum Kind { Clip, Blink, Values, Live } kind = Clip;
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
    bool brows_seen = false;            // Live: a picture of the face says how far each brow is up
    float brow_left = 0, brow_right = 0;    // that rise, for the avatar's left and right
    int yields_to = -1;                 // a layer that silences this one in proportion to its activity (blinks under a live face)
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
// BROW_NONE is the measurement's own unrest, one of BROW_FULL a brow raised as far as it goes.
const float BROW_NONE = 0.015f, BROW_FULL = 0.14f;

float smoothstep(float x) {
    x = std::min(std::max(x, 0.0f), 1.0f);
    return x * x * (3 - 2 * x);
}

} // namespace

struct avc_controller {
    std::vector<std::string> names;
    std::map<std::string, int> index;
    std::vector<Layer> layers;
    int blink_left = -1, blink_right = -1;
    int inner_left = -1, inner_right = -1, outer_left = -1, outer_right = -1;      // the brows' shapes, where the avatar has them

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
    return c;
}

void avc_controller_free(avc_controller* controller) { delete controller; }

avc_controller* avc_controller_create_face(const char* const* shape_names, int shape_count, int* speech_layer) {
    avc_controller* c = avc_controller_create(shape_names, shape_count);
    int speech = avc_controller_add_clip(c, AVC_BLEND_REPLACE);                 // AVC_FACE_SPEECH
    int live = avc_controller_add_live(c, AVC_BLEND_REPLACE, 0.05);             // AVC_FACE_LIVE
    int blink = avc_controller_add_blink(c, 3.2, 0.16);                         // AVC_FACE_BLINK
    c->layers[size_t(blink)].yields_to = live;      // a face that is followed live blinks when the person does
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
        l->values[size_t(it->second)] = value * l->gain[size_t(it->second)];
    }
    if (l->brows_seen) {
        // The picture says which brow is up and how far; the tracker's value counts on the side that is up.
        float left = std::max(l->brow_left - BROW_NONE, 0.0f), right = std::max(l->brow_right - BROW_NONE, 0.0f);
        float top = std::max(left, right), seen = smoothstep(top / 0.03f);
        auto share = [&](float rise) { return top > 0 ? 1 - seen * (1 - smoothstep(rise / top / 0.8f)) : 1.0f; };
        auto own = [](float rise) { return std::min(rise / (BROW_FULL - BROW_NONE), 1.0f); };
        if (controller->outer_left >= 0)
            l->values[size_t(controller->outer_left)] = std::max(outer_left * share(left), own(left)) * l->gain[size_t(controller->outer_left)];
        if (controller->outer_right >= 0)
            l->values[size_t(controller->outer_right)] = std::max(outer_right * share(right), own(right)) * l->gain[size_t(controller->outer_right)];
        if (two_inner_brows) {
            size_t il = size_t(controller->inner_left), ir = size_t(controller->inner_right);
            if (sides_given) {      // back to before the gain
                float gl = l->gain[il], gr = l->gain[ir];
                l->values[il] = std::max((gl > 0 ? l->values[il] / gl : 0) * share(left), own(left)) * gl;
                l->values[ir] = std::max((gr > 0 ? l->values[ir] / gr : 0) * share(right), own(right)) * gr;
            } else {
                float both = std::max(inner, 0.0f);
                l->values[il] = std::max(both * share(left), own(left)) * l->inner_gain;
                l->values[ir] = std::max(both * share(right), own(right)) * l->inner_gain;
            }
        }
    } else if (inner >= 0 && !sides_given) {
        // The tracker cannot tell which inner brow went up; the outer brows can. The higher side gets all of it.
        float top = std::max(outer_left, outer_right) + 0.15f;
        l->values[size_t(controller->inner_left)] = inner * l->inner_gain * std::min((outer_left + 0.15f) / top, 1.0f);
        l->values[size_t(controller->inner_right)] = inner * l->inner_gain * std::min((outer_right + 0.15f) / top, 1.0f);
    }
    l->fresh = true;
}

void avc_controller_set_live_brows(avc_controller* controller, int layer, float rise_left, float rise_right, int seen, int mirror) {
    Layer* l = controller ? controller->layer(layer, Layer::Live) : nullptr;
    if (!l) return;
    l->brows_seen = seen != 0 && std::isfinite(rise_left) && std::isfinite(rise_right);
    l->brow_left = mirror ? rise_right : rise_left;
    l->brow_right = mirror ? rise_left : rise_right;
}

int avc_brow_heights(const float* p, float heights[2]) {
    if (!p || !heights) return 1;
    // MediaPipe's numbers. "Right" is the person's own right.
    static const int brow_right[] = {70, 63, 105, 66, 107, 46, 53, 52, 65, 55}, brow_left[] = {300, 293, 334, 296, 336, 276, 283, 282, 295, 285};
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
        auto b = middle(brow, 10);
        return float(((b[0] - eye[0]) * up[0] + (b[1] - eye[1]) * up[1] + (b[2] - eye[2]) * up[2]) / between);
    };
    heights[0] = height(brow_left, el);
    heights[1] = height(brow_right, er);
    return std::isfinite(heights[0]) && std::isfinite(heights[1]) ? 0 : 1;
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
    for (const Layer& l : controller->layers) {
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
            int frame = int(std::min(std::floor(l.time * l.fps), double(l.frame_count - 1)));
            const float* row = l.frames.data() + size_t(frame) * size_t(n);
            for (int i = 0; i < n; ++i) blend(i, row[i]);
            break;
        }
        case Layer::Blink: {
            double phase = std::fmod(std::max(now, 0.0), l.period);
            float closed = phase < l.duration ? float(std::sin(phase / l.duration * 3.14159265358979323846)) : 0.0f;
            if (controller->blink_left >= 0) blend(controller->blink_left, closed);
            if (controller->blink_right >= 0) blend(controller->blink_right, closed);
            break;
        }
        case Layer::Values:
            for (int i = 0; i < n; ++i)
                if (l.set[size_t(i)]) blend(i, l.values[size_t(i)]);
            break;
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
