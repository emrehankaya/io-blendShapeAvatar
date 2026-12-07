// Layered blendshape control. See avatar_core_control.h.
#include "avatar_core_control.h"

#include <algorithm>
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
            inner = from_rest(values[k], l->inner_rest) * l->inner_gain;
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
    if (inner >= 0 && !sides_given) {
        // The tracker cannot tell which inner brow went up; the outer brows can. The higher side gets all of it.
        float top = std::max(outer_left, outer_right) + 0.15f;
        l->values[size_t(controller->inner_left)] = inner * std::min((outer_left + 0.15f) / top, 1.0f);
        l->values[size_t(controller->inner_right)] = inner * std::min((outer_right + 0.15f) / top, 1.0f);
    }
    l->fresh = true;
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
