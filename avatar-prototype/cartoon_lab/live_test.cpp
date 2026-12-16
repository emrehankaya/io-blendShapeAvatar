// Draws a baked hero in a few poses off screen and times the work: live_test <hero folder> <materials> <scene text file> <out.rgba>
#include "hero_renderer.h"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <sstream>
int main(int c, char** v) {
    std::ifstream f(v[3]); std::stringstream t; t << f.rdbuf(); std::string err; hero::Renderer r(nullptr, 760, 860); auto a = std::chrono::steady_clock::now();
    if (!r.load("hero " + std::string(v[1]) + "\nmaterials " + v[2] + "\n" + t.str(), err)) { printf("%s\n", err.c_str()); return 1; }
    auto ms = [](auto x) { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - x).count(); }; printf("load %.0f ms\n", ms(a));
    std::ifstream h(std::string(v[1]) + "/hero.txt"); std::string line, w; std::vector<std::string> names; while (std::getline(h, line)) if (line.rfind("names ", 0) == 0) { std::istringstream s(line.substr(6)); while (s >> w) names.push_back(w); }
    auto set = [&](std::vector<std::pair<const char*, float>> p) { std::vector<float> q(names.size(), 0); for (auto& [n, x] : p) for (size_t i = 0; i < names.size(); i++) if (names[i] == n) q[i] = x; r.setWeights(q.data(), q.size()); };
    FILE* o = fopen(v[4], "wb"); std::vector<uint8_t> px; auto shot = [&] { r.drawAndRead(px); fwrite(px.data(), 1, px.size(), o); };
    r.setYaw(8); shot(); set({{"mouthSmileLeft", .8f}, {"mouthSmileRight", .8f}, {"cheekSquintLeft", .5f}, {"cheekSquintRight", .5f}, {"jawOpen", .08f}}); shot(); set({{"jawOpen", .55f}, {"browInnerUp", .7f}, {"eyeWideLeft", .6f}, {"eyeWideRight", .6f}}); shot();
    set({{"eyeBlinkLeft", 1}, {"eyeBlinkRight", 1}}); shot(); set({{"eyeBlinkLeft", .5f}, {"eyeBlinkRight", .5f}, {"eyeLookOutLeft", .7f}, {"eyeLookInRight", .7f}}); r.setHeadPose(25, 8, 6); shot(); set({}); r.setHeadPose(-35, -8, 0); shot(); fclose(o);
    a = std::chrono::steady_clock::now(); for (int i = 0; i < 100; i++) { set({{"jawOpen", (i % 50) / 60.f}, {"mouthSmileLeft", (i % 37) / 50.f}, {"browInnerUp", (i % 29) / 40.f}}); r.setHeadPose(i * .3f, 0, 0); r.drawAndRead(px); } printf("a frame, worked out, drawn and read (3 passes): %.1f ms\n", ms(a) / 100); return 0;
}
