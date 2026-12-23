// Offscreen Filament renderer for an avatar stored as plain arrays (Mac test program).
//
//   filament_render <job file> <output .rgba>
//
// The job file (written by avatarproto/filament_scene.py) names the avatar's array files,
// the materials, the lighting preset and one line per frame with a camera yaw and the
// blendshape weights. Frames are appended to the output as raw RGBA8, top row first.
// The drawing itself is avatar_renderer.cpp, shared with the phone apps.
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>

#include "avatar_renderer.h"

int main(int argc, char** argv) {
    if (argc < 3) { std::cerr << "usage: filament_render <job> <out.rgba>\n"; return 1; }
    std::ifstream file(argv[1]);
    if (!file) { std::cerr << "cannot read job " << argv[1] << "\n"; return 1; }
    std::stringstream text;
    text << file.rdbuf();
    avatar::Job job;
    std::string error;
    if (!job.parse(text.str(), error) || job.frames.empty()) {
        std::cerr << (error.empty() ? "job has no frames" : error) << "\n";
        return 1;
    }
    avatar::Renderer renderer(nullptr, job.width, job.height);
    if (!renderer.load(job, error)) { std::cerr << error << "\n"; return 1; }
    float lipGap = 0, lipDose = 0;
    renderer.lipSeal(lipGap, lipDose);
    std::cout << "lips at rest " << lipGap << " mm apart; mouthClose added to every pose: " << lipDose << "\n";
    if (job.meshView)
        for (const auto& p : renderer.meshParts())
            std::cout << "mesh " << p.name << " vertices " << p.vertices << " points " << p.points << " triangles " << p.triangles << " moved " << p.moved << "\n";
    FILE* out = std::fopen(argv[2], "wb");
    if (!out) { std::cerr << "cannot write " << argv[2] << "\n"; return 1; }
    std::vector<uint8_t> pixels;
    const std::vector<std::string> controls = job.bodyDir.empty() ? std::vector<std::string>() : avatar::bodyControlNames(job.bodyDir);
    const std::vector<std::string> gestures = job.bodyDir.empty() ? std::vector<std::string>() : avatar::bodyGestureNames(job.bodyDir);
    for (size_t f = 0; f < job.frames.size(); f++) {
        avatar::BodyMotion& motion = job.frames[f].motion;
        for (size_t k = 0; k < gestures.size(); k++) if (gestures[k] == job.frames[f].gesture) motion.gesture = (int) k;
        renderer.setWeights(job.frames[f].weights.data(), job.frames[f].weights.size());
        renderer.setYaw(job.frames[f].yaw);
        std::vector<float> body(controls.size(), 0.0f);
        for (const auto& [name, weight] : job.frames[f].body) {
            size_t k = 0;
            while (k < controls.size() && controls[k] != name) k++;
            if (k == controls.size()) { std::cerr << "the body has no control " << name << "\n"; return 1; }
            body[k] = weight;
        }
        float head[3] = {0, 0, 0};
        if (job.frames[f].seconds > 0) renderer.moveBody(motion, body.data(), body.size(), job.frames[f].seconds, head);
        else renderer.setBodyWeights(body.data(), body.size());
        renderer.setHeadPose(job.frames[f].head[0] + head[0], job.frames[f].head[1] + head[1], job.frames[f].head[2] + head[2]);
        if (!renderer.drawAndRead(pixels)) { std::cerr << "frame " << f << ": read-back timed out\n"; return 1; }
        std::fwrite(pixels.data(), 1, pixels.size(), out);
    }
    std::fclose(out);
    std::cout << "rendered " << job.frames.size() << " frame(s) " << job.width << "x" << job.height << "\n";
    return 0;
}
