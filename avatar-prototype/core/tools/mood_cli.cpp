// The face controller's moods (avatar_core_control.h, avc_controller_set_mood) over time, for videos and checks on the Mac:
//
//     mood_cli <blendshapes.txt> <out.f32> <fps> <script> [<clip.f32>|- [<head style>|none <head.f32>]]
//
// script: moods one after another, "neutral:5,happy@0.7:4,sad:5" (name, optional @intensity, optional ~pace
// from there on, seconds; "off" for none).
// The controller is the apps' own stack (avc_controller_create_face): blinks, and the mood on what clip.f32 gives as the
// speech layer (rows of weights in the avatar's order at `fps`, played from the start; its blinks are its own, so the
// controller's are turned off when a clip is given; "-" for none). Writes one row of weights per frame at `fps`, float32,
// for as long as the clip, or without one the script (the last mood lasts to the clip's end; a script longer than the clip
// is cut).
// With head.f32, the head's pose per frame, yaw, pitch and roll in degrees, float32: the waiting's while a mood is set
// (avc_controller_idle_head_pose), and with a head style (calm, happy, excited, super; avc_controller_head_pose) the
// head's motion while the clip plays on top of it; "none" for the waiting's alone.
// The environment's AVC_MOOD_PACE and AVC_MOOD_NOISE, when set, go to avc_controller_set_mood_feel.
#include "avatar_core_control.h"

#include <cstdio>
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    if (argc < 5) {
        std::fprintf(stderr, "usage: mood_cli <blendshapes.txt> <out.f32> <fps> <script> [<clip.f32>|- [<head style>|none <head.f32>]]\n");
        return 2;
    }
    std::ifstream in(argv[1]);
    std::vector<std::string> names;
    for (std::string s; in >> s;) names.push_back(s);
    std::vector<const char*> pointers;
    for (auto& n : names) pointers.push_back(n.c_str());
    const int n = int(names.size());
    const double fps = std::atof(argv[3]);
    struct Part { int mood; float intensity; double seconds; float pace; };
    std::vector<Part> parts;
    const char* known[] = {"neutral", "happy", "sad", "angry", "surprised"};
    std::stringstream script(argv[4]);
    for (std::string item; std::getline(script, item, ',');) {
        size_t colon = item.rfind(':');
        if (colon == std::string::npos) { std::fprintf(stderr, "no seconds in '%s'\n", item.c_str()); return 2; }
        std::string name = item.substr(0, colon);
        float intensity = 1, slow = 0;
        size_t wave = name.find('~');
        if (wave != std::string::npos) { slow = float(std::atof(name.c_str() + wave + 1)); name = name.substr(0, wave); }
        size_t at = name.find('@');
        if (at != std::string::npos) { intensity = float(std::atof(name.c_str() + at + 1)); name = name.substr(0, at); }
        int mood = -1;
        for (int m = 0; m < 5; ++m) if (name == known[m]) mood = m;
        if (mood < 0 && name != "off") { std::fprintf(stderr, "unknown mood '%s'\n", name.c_str()); return 2; }
        parts.push_back({mood, intensity, std::atof(item.c_str() + colon + 1), slow});
    }
    // Read the clip as floats.
    std::vector<float> frames;
    if (argc > 5 && std::string(argv[5]) != "-") {
        std::ifstream c(argv[5], std::ios::binary | std::ios::ate);
        size_t size = size_t(c.tellg());
        c.seekg(0);
        frames.resize(size / sizeof(float));
        c.read(reinterpret_cast<char*>(frames.data()), std::streamsize(frames.size() * sizeof(float)));
    }
    const int clip_frames = int(frames.size() / size_t(n));
    int head_style = -1;
    const bool head_out = argc > 7;
    if (head_out) {
        const char* styles[] = {"calm", "happy", "excited", "super"};
        for (int s = 0; s < 4; ++s) if (std::string(argv[6]) == styles[s]) head_style = s;
        if (head_style < 0 && std::string(argv[6]) != "none") { std::fprintf(stderr, "unknown head style '%s'\n", argv[6]); return 2; }
    }
    double length = 0;
    for (auto& p : parts) length += p.seconds;
    const int count = clip_frames > 0 ? clip_frames : int(length * fps + 0.5);

    avc_controller* c = avc_controller_create_face(pointers.data(), n, nullptr);
    const char* pace = std::getenv("AVC_MOOD_PACE");
    const char* noise = std::getenv("AVC_MOOD_NOISE");
    avc_controller_set_mood_feel(c, AVC_FACE_MOOD, pace ? float(std::atof(pace)) : 1.0f, noise ? float(std::atof(noise)) : 1.0f);
    if (clip_frames > 0) {
        avc_controller_set_clip(c, AVC_FACE_SPEECH, frames.data(), clip_frames, fps);
        avc_controller_set_strength(c, AVC_FACE_BLINK, 0);
    }
    std::vector<float> out(size_t(count) * size_t(n)), head(size_t(count) * 3, 0.0f);
    size_t part = 0;
    double part_end = parts.empty() ? 1e9 : parts[0].seconds;
    int shown = -2;
    for (int f = 0; f < count; ++f) {
        double t = f / fps;
        while (part + 1 < parts.size() && t >= part_end) part_end += parts[++part].seconds;
        int want = parts.empty() ? -1 : parts[part].mood;
        if (int(part) != shown) {
            shown = int(part);
            if (!parts.empty() && parts[part].pace > 0) avc_controller_set_mood_feel(c, AVC_FACE_MOOD, parts[part].pace, noise ? float(std::atof(noise)) : 1.0f);
            if (want < 0) avc_controller_clear_mood(c, AVC_FACE_MOOD);
            else avc_controller_set_mood(c, AVC_FACE_MOOD, want, parts[part].intensity);
        }
        avc_controller_set_clip_time(c, AVC_FACE_SPEECH, clip_frames > 0 ? t : -1);
        avc_controller_evaluate(c, t, out.data() + size_t(f) * size_t(n));
        float* pose = head.data() + size_t(f) * 3;
        avc_controller_idle_head_pose(c, AVC_FACE_MOOD, pose);
        if (head_style >= 0) {
            float talk[3];
            avc_controller_head_pose(c, AVC_FACE_SPEECH, head_style, 1.0f, talk);
            for (int a = 0; a < 3; ++a) pose[a] += talk[a];
        }
    }
    avc_controller_free(c);
    std::ofstream o(argv[2], std::ios::binary);
    o.write(reinterpret_cast<const char*>(out.data()), std::streamsize(out.size() * sizeof(float)));
    if (head_out) {
        std::ofstream h(argv[7], std::ios::binary);
        h.write(reinterpret_cast<const char*>(head.data()), std::streamsize(head.size() * sizeof(float)));
    }
    std::printf("mood_cli: %d frames of %d shapes at %.0f fps (%.1f s)%s\n", count, n, fps, count / fps, clip_frames ? ", on the clip" : "");
    return 0;
}
