// The default body under an avatar's head, its joints moved by named weights as the face is by its blendshapes
// (README, "Beden"). Only the arithmetic: avatar_renderer.cpp draws it. The files are tools/body/dress.py's:
// body.txt and what it names.
#pragma once

#include <math/mat3.h>
#include <math/quat.h>
#include <math/vec3.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace avatar {

struct Body {
    using float3 = filament::math::float3;
    using quatf = filament::math::quatf;

    struct Bone { std::string name; int parent = -1; float3 joint{0}; };
    // A control's part in one bone: the bone turned about an axis (the avatar's axes, the body at rest), by `plus` degrees
    // at a weight of 1 and `minus` at -1. bone -1: the whole body moved along the axis, in metres.
    struct Turn { int control = 0, bone = -1; float3 axis{0}; float plus = 0, minus = 0; };
    struct Placed { quatf turn{1, 0, 0, 0}; float3 move{0}; };         // a bone's: p -> turn * p + move
    // An arm or a leg twists along its length: `bone` is drawn turned as `base` is, and by a share of how far `whose` is
    // turned about the limb.
    struct Twist { int bone = -1, whose = -1, base = -1; float share = 0; float3 axis{0}; };
    // The clothes' folds in one pose, and what brings them on: a bone's direction seen from another (Dir), a joint's angle
    // (Bend), how a bone is turned beside another (Turned: axis times degrees). rest: the direction at rest.
    struct Shape { enum Kind { Dir, Bend, Turned } kind = Dir; int bone = -1, over = -1; float3 at{0}, rest{0}; };

    std::vector<Bone> bones;
    std::vector<std::string> controls;
    std::vector<Turn> turns;
    std::vector<std::pair<int, uint32_t>> soles;                         // where the feet stand: bone, vertex
    std::vector<std::pair<uint32_t, float3>> neck;                       // the template's neck and shoulders: avatar vertex, place
    float ground = 0;                                                    // the ground's height
    float3 skin{0.7f, 0.5f, 0.4f};                                       // the picture's usual skin colour, sRGB
    std::string colourFile, bumpFile;
    int pictureSide = 0;
    std::string weaveFiles[2];                                           // the T-shirt's and the jeans' own weave, a tile each
    int weaveSide = 0;
    float weaveTimes[2] = {1, 1};                                        // how often it is repeated over the picture
    std::vector<Twist> twists;
    std::vector<Shape> shapes;
    std::vector<int16_t> folds;                                          // a shape after the other: for each of the first foldPoints points how
    size_t foldPoints = 0;                                               // far it is moved (32767: foldMost metres) and its normal
    float foldMost = 0;
    float whole = 1, narrow = 1;                                         // fit(): how large it is drawn, how narrow in the shoulders,
    float3 closer{0};                                                    // and how much nearer to the head than the neck lies
    int chest = -1;                                                      // the bone the head's shoulders lie on

    std::vector<float3> points, normals;
    std::vector<float> uvs;
    std::vector<uint16_t> boneOf;                                        // four a vertex
    std::vector<float> weightOf;
    std::vector<uint32_t> indices;
    std::vector<uint8_t> open;                                           // a vertex' colour: how much of the room's light gets there;
                                                                         // how much it is held back under the hem (body.mat)
    size_t under[2] = {0, 0};                                            // the jeans' vertices, held back whole over the one height, not under the other
    float underFrom = 0, underTo = -1;
    float size = 1;                                                      // how large this person's is beside the default's

    static std::vector<uint8_t> file(const std::string& path) {
        std::ifstream f(path, std::ios::binary | std::ios::ate);
        if (!f) throw std::runtime_error("cannot read " + path);
        std::vector<uint8_t> data((size_t) f.tellg());
        f.seekg(0);
        f.read((char*) data.data(), (std::streamsize) data.size());
        return data;
    }

    static std::vector<std::string> controlNames(const std::string& folder) {
        std::vector<std::string> names;
        std::ifstream text(folder + "/body.txt");
        for (std::string line; std::getline(text, line);) {
            std::istringstream in(line);
            std::string key, name;
            if (in >> key >> name && key == "control" && std::find(names.begin(), names.end(), name) == names.end()) names.push_back(name);
        }
        return names;
    }

    void read(const std::string& folder) {
        std::ifstream text(folder + "/body.txt");
        if (!text) throw std::runtime_error("cannot read " + folder + "/body.txt");
        auto boneNamed = [&](const std::string& name) {
            for (size_t i = 0; i < bones.size(); i++) if (bones[i].name == name) return (int) i;
            return -1;
        };
        std::string mesh;
        size_t n = 0, m = 0;
        for (std::string line; std::getline(text, line);) {
            std::istringstream in(line);
            std::string key, name, other;
            in >> key;
            if (key == "mesh") in >> mesh >> n >> m;
            else if (key == "picture") in >> colourFile >> bumpFile >> pictureSide;
            else if (key == "weave") in >> weaveFiles[0] >> weaveFiles[1] >> weaveSide >> weaveTimes[0] >> weaveTimes[1];
            else if (key == "under") in >> under[0] >> under[1] >> underFrom >> underTo;
            else if (key == "fit") in >> whole >> narrow >> closer.x >> closer.y >> closer.z;
            else if (key == "twist") {
                Twist t;
                std::string base;
                in >> name >> other >> base >> t.share >> t.axis.x >> t.axis.y >> t.axis.z;
                t.bone = boneNamed(name); t.whose = boneNamed(other); t.base = boneNamed(base);
                if (t.bone < 0 || t.whose < 0 || t.base < 0) throw std::runtime_error("body.txt: a twist of an unknown bone");
                twists.push_back(t);
            } else if (key == "shape") {
                Shape t;
                std::string kind, bone;
                in >> name >> kind >> bone >> other >> t.at.x >> t.at.y >> t.at.z >> t.rest.x >> t.rest.y >> t.rest.z;
                t.kind = kind == "dir" ? Shape::Dir : kind == "bend" ? Shape::Bend : Shape::Turned;
                t.bone = boneNamed(bone); t.over = boneNamed(other);
                if (t.bone < 0 || t.over < 0) throw std::runtime_error("body.txt: folds of an unknown bone");
                shapes.push_back(t);
            } else if (key == "folds") {
                size_t count = 0;
                in >> name >> foldPoints >> count >> foldMost;
                const std::vector<uint8_t> data = file(folder + "/" + name);
                if (data.size() != foldPoints * count * 12) throw std::runtime_error("the body's folds do not match body.txt");
                folds.resize(data.size() / 2);
                std::memcpy(folds.data(), data.data(), data.size());
            }
            else if (key == "skin") in >> skin.x >> skin.y >> skin.z;
            else if (key == "bone") {
                Bone b;
                in >> b.name >> other >> b.joint.x >> b.joint.y >> b.joint.z;
                b.parent = boneNamed(other);
                bones.push_back(b);
            } else if (key == "control") {
                Turn t;
                in >> name >> other >> t.axis.x >> t.axis.y >> t.axis.z >> t.plus >> t.minus;
                auto at = std::find(controls.begin(), controls.end(), name);
                t.control = (int) (at - controls.begin());
                if (at == controls.end()) controls.push_back(name);
                t.bone = other == "move" ? -1 : boneNamed(other);
                if (other != "move" && t.bone < 0) throw std::runtime_error("body.txt: control " + name + " turns an unknown bone " + other);
                turns.push_back(t);
            } else if (key == "sole") { uint32_t v; in >> other >> v; soles.emplace_back(boneNamed(other), v); }
            else if (key == "ground") in >> ground;
            else if (key == "neck") { uint32_t v; float3 p; in >> v >> p.x >> p.y >> p.z; neck.emplace_back(v, p); }
        }
        // Every bone after the one it hangs from.
        for (size_t i = 0; i < bones.size(); i++)
            if (bones[i].parent >= (int) i) throw std::runtime_error("body.txt: the bones are out of order");
        chest = boneNamed("Spine2");
        if (folds.size() != foldPoints * shapes.size() * 6 || foldPoints > n) throw std::runtime_error("the body's folds do not match body.txt");
        groupShapes();
        const std::vector<uint8_t> data = file(folder + "/" + mesh);
        if (!n || !m || chest < 0 || data.size() != n * (12 + 12 + 8 + 8 + 16) + m * 4) throw std::runtime_error("the body's files do not match body.txt");
        const uint8_t* at = data.data();
        auto take = [&](auto& into, size_t count) { into.resize(count); std::memcpy(into.data(), at, count * sizeof(into[0])); at += count * sizeof(into[0]); };
        take(points, n); take(normals, n); take(uvs, n * 2); take(boneOf, n * 4); take(weightOf, n * 4); take(indices, m);
    }

    // ---- fitted to a head --------------------------------------------------------------------------------------------
    // The point of a triangle nearest to p.
    static float3 nearest(const float3& p, const float3& a, const float3& b, const float3& c) {
        const float3 ab = b - a, ac = c - a, ap = p - a;
        const float d1 = dot(ab, ap), d2 = dot(ac, ap);
        if (d1 <= 0 && d2 <= 0) return a;
        const float3 bp = p - b;
        const float d3 = dot(ab, bp), d4 = dot(ac, bp);
        if (d3 >= 0 && d4 <= d3) return b;
        const float vc = d1 * d4 - d3 * d2;
        if (vc <= 0 && d1 >= 0 && d3 <= 0) return a + ab * (d1 / (d1 - d3));
        const float3 cp = p - c;
        const float d5 = dot(ab, cp), d6 = dot(ac, cp);
        if (d6 >= 0 && d5 <= d6) return c;
        const float vb = d5 * d2 - d1 * d6;
        if (vb <= 0 && d2 >= 0 && d6 <= 0) return a + ac * (d2 / (d2 - d6));
        const float va = d3 * d6 - d5 * d4;
        if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
        const float s = 1.0f / (va + vb + vc);
        return a + ab * (vb * s) + ac * (vc * s);
    }

    // A surface asked for the place on it nearest to a point: its triangles, each with the ball round it.
    struct Surface {
        struct Face { float3 a, b, c, na, nb, nc, middle; float reach; };
        std::vector<Face> faces;
        void add(const float3& a, const float3& b, const float3& c, const float3& na, const float3& nb, const float3& nc) {
            const float3 m = (a + b + c) / 3.0f;
            faces.push_back({a, b, c, na, nb, nc, m, std::sqrt(std::max({dot(a - m, a - m), dot(b - m, b - m), dot(c - m, c - m)}))});
        }
        // False when nothing is within `within`. facing: the surface's normal there. like: only what faces about that way
        // (the collar's edge is turned in, and its inside faces the neck: taken for the shirt's outside, it pushed the
        // skin out through the collar as a flap on both sides of the neck).
        bool at(const float3& p, float within, float3& place, float3& facing, const float3* like = nullptr) const {
            float best = within;
            const Face* on = nullptr;
            for (const Face& f : faces) {
                const float3 d = p - f.middle;
                const float reach = best + f.reach;
                if (dot(d, d) > reach * reach) continue;
                if (like && dot(f.na + f.nb + f.nc, *like) < 0.9f) continue;
                const float3 q = nearest(p, f.a, f.b, f.c);
                const float far = length(p - q);
                if (far < best) { best = far; place = q; on = &f; }
            }
            if (!on) return false;
            const float wa = 1 / (length(place - on->a) + 1e-5f), wb = 1 / (length(place - on->b) + 1e-5f), wc = 1 / (length(place - on->c) + 1e-5f);
            facing = normalize(on->na * wa + on->nb * wb + on->nc * wc);
            return true;
        }
    };

    // Puts the body under an avatar's head. positions, normals: the avatar's vertices at rest; triangles: its skin's.
    // 1. The whole body is moved and scaled as this person's neck and shoulders lie beside the template's, for which the
    //    body was made (over 17 people: 0.96 to 1.05 times, some millimetres). The head keeps its own size.
    //    Then it is brought `closer` to the head, and drawn `whole` of its fitted size, its shoulders `narrow` of that
    //    (body.txt, `fit`: the body of 22 Dec 2026 needed it, the one made since is made so).
    // 2. The collar is drawn in to COLLAR off the neck. Then the shirt is laid over the person's own shoulders: where they
    //    come out through it (or nearer than CLOTH_OVER) it is moved out, and its neighbourhood with it, less and less.
    // 3. The skin under the shirt is sunk below it, deeper the further it is from the collar's edge: nobody sees it, and it
    //    would come through where the cloth's triangles are longer than the skin's, or when the chest or the head turns.
    void fit(float3* positions, const float3* headNormals, size_t count, const std::vector<uint32_t>& triangles, float eyeHeight) {
        constexpr float CLOTH_OVER = 0.003f, DEEP = 0.012f, COLLAR = 0.006f;
        float3 a{0}, b{0};
        size_t pairs = 0;
        for (const auto& [v, p] : neck) if (v < count) { a += p; b += positions[v]; pairs++; }
        if (!pairs) throw std::runtime_error("the body's neck does not fit the avatar's vertices");
        a /= (float) pairs; b /= (float) pairs;
        float over = 0, under = 0;
        for (const auto& [v, p] : neck) if (v < count) { over += dot(p - a, positions[v] - b); under += dot(p - a, p - a); }
        size = std::min(std::max(over / under, 0.93f), 1.08f) * whole;
        auto place = [&](float3& p) { p = b + (p - a) * size + closer; };
        for (float3& p : points) place(p);
        for (Bone& bone : bones) place(bone.joint);
        ground = b.y + (ground - a.y) * size + closer.y;

        // The shoulders brought in: the trunk narrowed about its middle, wholly from the chest up and less and less down to
        // the hips; the arms go in with their joints and keep their thickness.
        {
            std::vector<int> arm(bones.size(), 0);                       // 1 the left arm's bones, -1 the right's
            float out = 0, chestAt = 0, hipsAt = 0;
            for (size_t i = 0; i < bones.size(); i++) {
                const Bone& bone = bones[i];
                if (bone.name == "LUpperArm") arm[i] = 1;
                else if (bone.name == "RUpperArm") arm[i] = -1;
                else if (bone.parent >= 0) arm[i] = arm[(size_t) bone.parent];
                if (bone.name == "LUpperArm" || bone.name == "RUpperArm") out += std::fabs(bone.joint.x - b.x) / 2;
                if (bone.name == "Spine1") chestAt = bone.joint.y;
                if (bone.name == "Pelvis") hipsAt = bone.joint.y;
            }
            auto trunk = [&](const float3& p) {
                const float up = std::min(std::max((p.y - hipsAt) / (chestAt - hipsAt), 0.0f), 1.0f);
                return -std::min(std::max(p.x - b.x, -out), out) * (1 - narrow) * up * up * (3 - 2 * up);
            };
            for (size_t i = 0; i < points.size(); i++) {
                float in = 0;
                for (size_t c = 0; c < 4; c++) {
                    const int side = arm[boneOf[i * 4 + c]];
                    in += weightOf[i * 4 + c] * (side ? -out * (1 - narrow) * (float) side : trunk(points[i]));
                }
                points[i].x += in;
            }
            for (size_t i = 0; i < bones.size(); i++) bones[i].joint.x += arm[i] ? -out * (1 - narrow) * (float) arm[i] : trunk(bones[i].joint);
        }

        // Vertices at one place (split where the picture has a seam) move as one.
        std::map<std::array<float, 3>, uint32_t> places;
        std::vector<uint32_t> weld(points.size());
        std::vector<float3> at;
        for (size_t i = 0; i < points.size(); i++) {
            auto [it, fresh] = places.try_emplace({points[i].x, points[i].y, points[i].z}, (uint32_t) at.size());
            if (fresh) at.push_back(points[i]);
            weld[i] = it->second;
        }
        const float top = eyeHeight - 0.10f, bottom = eyeHeight - 0.36f;
        Surface shoulders;
        for (size_t t = 0; t + 2 < triangles.size(); t += 3) {
            const uint32_t i = triangles[t], j = triangles[t + 1], k = triangles[t + 2];
            if (std::max({positions[i].y, positions[j].y, positions[k].y}) < top)
                shoulders.add(positions[i], positions[j], positions[k], headNormals[i], headNormals[j], headNormals[k]);
        }
        // Whether what lies between a place on a surface and a point stands on it, not beside its edge.
        auto across = [](const float3& gap, const float3& facing) {
            const float far = length(gap);
            return far < 0.002f || std::fabs(dot(gap, facing)) > 0.8f * far;
        };
        std::vector<std::vector<uint32_t>> beside(at.size());
        std::map<std::pair<uint32_t, uint32_t>, int> edges;
        for (size_t t = 0; t + 2 < indices.size(); t += 3)
            for (int c = 0; c < 3; c++) {
                const uint32_t i = weld[indices[t + c]], j = weld[indices[t + (c + 1) % 3]];
                beside[i].push_back(j); beside[j].push_back(i);
                edges[{std::min(i, j), std::max(i, j)}]++;
            }
        // The collar drawn in to this person's neck, COLLAR off it, and the shirt round it with it, less and less.
        {
            std::vector<uint8_t> edge(at.size(), 0);
            std::vector<float3> in(at.size(), float3{0});
            for (const auto& [e, times] : edges)
                if (times == 1)
                    for (uint32_t i : {e.first, e.second}) {
                        float3 q, n;
                        if (edge[i] || at[i].y < bottom + 0.1f || std::fabs(at[i].x - b.x) > 0.14f || !shoulders.at(at[i], 0.08f, q, n)) continue;
                        edge[i] = 1;
                        const float3 gap = at[i] - q;
                        const float off = dot(gap, n) < 0 ? 0.0f : length(gap);
                        if (off > COLLAR) in[i] = float3{-gap.x, 0, -gap.z} * (1 - COLLAR / off);
                    }
            for (int round = 0; round < 60; round++) {
                std::vector<float3> next = in;
                for (size_t i = 0; i < at.size(); i++) {
                    if (at[i].y < bottom - 0.1f || beside[i].empty()) continue;
                    float3 sum{0};
                    for (uint32_t j : beside[i]) sum += in[j];
                    sum /= (float) beside[i].size();
                    next[i] = edge[i] ? in[i] : sum * 0.985f;
                }
                in.swap(next);
            }
            for (size_t i = 0; i < at.size(); i++) at[i] += in[i];
        }
        std::vector<float> need(at.size(), 0);
        std::vector<float3> out(at.size(), float3{0}), way(at.size(), float3{0});
        for (size_t i = 0; i < at.size(); i++) {
            if (at[i].y < bottom || std::fabs(at[i].x - b.x) > 0.2f) continue;
            float3 q, n;
            if (!shoulders.at(at[i], 0.05f, q, n) || !across(at[i] - q, n)) continue;
            need[i] = std::max(CLOTH_OVER - dot(at[i] - q, n), 0.0f);
            way[i] = n;
        }
        for (int round = 0; round < 40; round++) {
            std::vector<float3> next(out.size(), float3{0});
            for (size_t i = 0; i < at.size(); i++) {
                if (at[i].y < bottom - 0.1f || beside[i].empty()) continue;
                float3 sum{0};
                for (uint32_t j : beside[i]) sum += out[j];
                float3 v = sum * (0.93f / (float) beside[i].size());
                if (need[i] > 0) v += way[i] * std::max(need[i] - dot(v, way[i]), 0.0f);
                next[i] = v;
            }
            out.swap(next);
        }
        for (size_t i = 0; i < at.size(); i++) at[i] += out[i];
        for (size_t i = 0; i < points.size(); i++) points[i] = at[weld[i]];

        // The shirt's normals as it lies now.
        std::vector<float3> turned(at.size(), float3{0});
        for (size_t t = 0; t + 2 < indices.size(); t += 3) {
            const uint32_t i = weld[indices[t]], j = weld[indices[t + 1]], k = weld[indices[t + 2]];
            const float3 n = cross(at[j] - at[i], at[k] - at[i]);
            turned[i] += n; turned[j] += n; turned[k] += n;
        }
        for (size_t i = 0; i < points.size(); i++) {
            const float3 n = turned[weld[i]];
            const float far = length(n);
            if (far > 1e-12f) normals[i] = n / far;
        }

        // The armpits lie in the arm's shade, which the room's light (it has no shadows of its own) does not know: with
        // an arm raised forward the fold behind it shone in the light of the window at the wearer's back.
        open.assign(points.size() * 4, 255);
        for (const Bone& bone : bones) {
            if (bone.name != "LUpperArm" && bone.name != "RUpperArm") continue;
            const float side = bone.joint.x > b.x ? 1.0f : -1.0f;
            const float3 pit = bone.joint + float3{-0.042f * side, -0.095f, 0.0f} * size;
            for (size_t i = 0; i < points.size(); i++) {
                const float3 d = (points[i] - pit) / (float3{0.045f, 0.055f, 0.08f} * size);
                const float shade = 1 - 0.6f * std::min(1.3f * std::exp(-dot(d, d)), 1.0f);
                open[i * 4] = std::min(open[i * 4], (uint8_t) (255 * shade));
            }
        }
        for (size_t i = 0; i < points.size(); i++) {
            const float t = i >= this->under[0] && i < this->under[1] ? std::min(std::max((points[i].y - underTo) / (underFrom - underTo), 0.0f), 1.0f) : 0.0f;
            open[i * 4 + 1] = (uint8_t) (255 * t * t * (3 - 2 * t));
        }

        // The skin under it.
        Surface shirt;
        for (size_t t = 0; t + 2 < indices.size(); t += 3) {
            const uint32_t i = indices[t], j = indices[t + 1], k = indices[t + 2];
            if (std::min({points[i].y, points[j].y, points[k].y}) > bottom) shirt.add(points[i], points[j], points[k], normals[i], normals[j], normals[k]);
        }
        std::vector<float3> hem;                                         // the collar's edge
        for (const auto& [e, times] : edges)
            if (times == 1 && at[e.first].y > bottom + 0.1f && std::fabs(at[e.first].x - b.x) < 0.14f) { hem.push_back(at[e.first]); hem.push_back((at[e.first] + at[e.second]) * 0.5f); }
        std::vector<uint8_t> used(count, 0);
        for (uint32_t v : triangles) used[v] = 1;
        std::vector<float3> sunk(count, float3{0});
        for (size_t v = 0; v < count; v++) {
            if (!used[v] || positions[v].y > top) continue;
            float3 q, n;
            if (!shirt.at(positions[v], 0.05f, q, n, &headNormals[v])) continue;
            // Under the cloth, not beside or above its edge: there the skin is seen (drawn in with the rest, it stood on
            // the neck as wedges). From one to the other little by little.
            const float3 gap = positions[v] - q;
            const float far = length(gap);
            const float square = far < 0.0005f ? 1.0f : std::min(std::max((std::fabs(dot(gap, n)) / far - 0.85f) / 0.12f, 0.0f), 1.0f);
            // Nor anything higher than the collar's edge beside it.
            float nearHem = 1e9f, edgeY = 0;
            for (const float3& h : hem) { const float d = dot(positions[v] - h, positions[v] - h); if (d < nearHem) { nearHem = d; edgeY = h.y; } }
            const float below = std::min(std::max((edgeY + 0.004f - positions[v].y) / 0.008f, 0.0f), 1.0f);
            if (square == 0 || below == 0) continue;
            float off = 1;
            for (const float3& h : hem) off = std::min(off, length(q - h));
            const float t = std::min(off / 0.04f, 1.0f);
            const float wanted = CLOTH_OVER * std::min(off / 0.01f, 1.0f) + DEEP * t * t * (3 - 2 * t);
            const float depth = dot(q - positions[v], n);
            if (depth < wanted) sunk[v] = n * (-(wanted - depth) * below * square * square * (3 - 2 * square));
        }
        // Evened out with the skin round it: a vertex drawn in alone, just over the collar, stood in the neck as a notch.
        std::map<std::array<float, 3>, uint32_t> skinPlaces;
        std::vector<uint32_t> skinWeld(count);
        std::vector<float3> move;
        for (size_t v = 0; v < count; v++) {
            auto [it, fresh] = skinPlaces.try_emplace({positions[v].x, positions[v].y, positions[v].z}, (uint32_t) move.size());
            if (fresh) move.push_back(sunk[v]);
            else if (dot(sunk[v], sunk[v]) > dot(move[it->second], move[it->second])) move[it->second] = sunk[v];
            skinWeld[v] = it->second;
        }
        for (int round = 0; round < 4; round++) {
            std::vector<float3> sum(move.size(), float3{0});
            std::vector<int> around(move.size(), 0);
            for (size_t t = 0; t + 2 < triangles.size(); t += 3)
                for (int c = 0; c < 3; c++) {
                    const uint32_t i = skinWeld[triangles[t + c]], j = skinWeld[triangles[t + (c + 1) % 3]];
                    sum[i] += move[j]; sum[j] += move[i];
                    around[i]++; around[j]++;
                }
            for (size_t i = 0; i < move.size(); i++) if (around[i]) move[i] = move[i] * 0.4f + sum[i] * (0.6f / (float) around[i]);
        }
        for (size_t v = 0; v < count; v++) if (used[v]) positions[v] += move[skinWeld[v]];
    }

    // ---- posed -------------------------------------------------------------------------------------------------------
    // Every bone's place for the controls' weights (-1 to 1, in their order). The body stands on the ground whatever its
    // legs do: after the bones are turned it is lowered or raised until its lowest sole is where it was at rest, so that
    // bent knees make it crouch; moveUp then lifts it off (a jump).
    std::vector<Placed> pose(const std::vector<float>& weights) const {
        std::vector<quatf> own(bones.size(), quatf{1, 0, 0, 0});
        float3 moved{0};
        for (const Turn& t : turns) {
            const float w = (size_t) t.control < weights.size() ? std::min(std::max(weights[(size_t) t.control], -1.0f), 1.0f) : 0.0f;
            if (w == 0) continue;
            const float by = w > 0 ? w * t.plus : -w * t.minus;
            if (t.bone < 0) moved += t.axis * by;
            else own[(size_t) t.bone] = own[(size_t) t.bone] * quatf::fromAxisAngle(t.axis, by * (float) M_PI / 180.0f);
        }
        std::vector<Placed> out(bones.size());
        for (size_t i = 0; i < bones.size(); i++) {
            const float3 j = bones[i].joint;
            const Placed up = bones[i].parent >= 0 ? out[(size_t) bones[i].parent] : Placed{};
            out[i].turn = normalize(up.turn * own[i]);
            out[i].move = up.turn * j + up.move - out[i].turn * j;
        }
        // The limbs' twists: worked out from the bones as they are, then drawn over them.
        std::vector<Placed> drawn(twists.size());
        for (size_t i = 0; i < twists.size(); i++) {
            const Twist& t = twists[i];
            const quatf q = own[(size_t) t.whose];
            const float far = 2 * std::atan2(dot(q.xyz, t.axis) * (q.w < 0 ? -1.0f : 1.0f), std::fabs(q.w));
            const Placed& base = out[(size_t) t.base];
            const float3 pivot = bones[(size_t) t.base].joint;
            drawn[i].turn = normalize(base.turn * quatf::fromAxisAngle(t.axis, far * t.share));
            drawn[i].move = base.turn * pivot + base.move - drawn[i].turn * pivot;
        }
        for (size_t i = 0; i < twists.size(); i++) out[(size_t) twists[i].bone] = drawn[i];
        float low = 1e9f, was = 1e9f;
        for (const auto& [bone, v] : soles) {
            low = std::min(low, (out[(size_t) bone].turn * points[v] + out[(size_t) bone].move).y);
            was = std::min(was, points[v].y);
        }
        if (!soles.empty()) moved.y += was - low;
        for (Placed& p : out) p.move += moved;
        return out;
    }

    // How much of each shape's folds belongs to a pose. Between a joint's shapes (and its rest, which has none) evenly from one to the
    // next, so that the cloth moves as steadily as the joint; at a shape's own pose it is there alone. (Weights by the nearness'
    // third power threw a shirt's hem from one pose to the other while a thigh went from 14 to 21 degrees: like rubber.)
    std::vector<float> folded(const std::vector<Placed>& placed) const {
        std::vector<float> out(shapes.size(), 0.0f);
        constexpr float DEG = 180.0f / (float) M_PI;
        for (const Group& g : groups) {
            const Shape& first = shapes[g.members[0]];
            const quatf turn = inverse(placed[(size_t) first.over].turn) * placed[(size_t) first.bone].turn;
            const float side = turn.w < 0 ? -1.0f : 1.0f, s = length(turn.xyz), angle = 2 * std::atan2(s, std::fabs(turn.w)) * DEG;
            const float3 way = first.kind == Shape::Dir ? turn * first.rest : first.kind == Shape::Bend ? float3{angle, 0, 0}
                                                                                                     : s > 1e-6f ? turn.xyz * (side * angle / s) : float3{0};
            const size_t n = g.members.size() + 1;
            std::vector<float> near(n + 1, 1.0f);
            near[0] = spread(first.kind, way, first.kind == Shape::Dir ? first.rest : float3{0});
            for (size_t k = 1; k < n; k++) near[k] = spread(first.kind, way, shapes[g.members[k - 1]].at);
            for (size_t k = 1; k < n; k++) {
                float w = 0;
                for (size_t j = 0; j <= n; j++) w += g.solved[k * (n + 1) + j] * near[j];
                out[g.members[k - 1]] = w < 0.002f ? 0.0f : std::min(w, 1.0f);
            }
        }
        return out;
    }

private:
    // The shapes one joint brings on, and what takes how far a pose is from each of them (and from rest, the first) to their weights.
    struct Group { std::vector<size_t> members; std::vector<float> solved; };
    std::vector<Group> groups;

    // How far apart two poses of a joint are, degrees, rounded off at 0.
    static float spread(Shape::Kind kind, const float3& a, const float3& b) {
        const float far = kind == Shape::Dir ? std::acos(std::min(std::max(dot(a, b), -1.0f), 1.0f)) * 180.0f / (float) M_PI : length(a - b);
        return std::sqrt(far * far + 25.0f);
    }

    void groupShapes() {
        std::vector<uint8_t> done(shapes.size(), 0);
        for (size_t i = 0; i < shapes.size(); i++) {
            if (done[i]) continue;
            Group g;
            for (size_t k = i; k < shapes.size(); k++) if (shapes[k].kind == shapes[i].kind && shapes[k].bone == shapes[i].bone) { g.members.push_back(k); done[k] = 1; }
            const size_t n = g.members.size() + 1, m = n + 1;
            auto at = [&](size_t k) { return k ? shapes[g.members[k - 1]].at : shapes[i].kind == Shape::Dir ? shapes[i].rest : float3{0}; };
            std::vector<double> A(m * 2 * m, 0.0);
            for (size_t a = 0; a < m; a++) {
                for (size_t b = 0; b < m; b++) A[a * 2 * m + b] = a < n && b < n ? spread(shapes[i].kind, at(a), at(b)) : a == b ? 0.0 : 1.0;
                A[a * 2 * m + m + a] = 1;
            }
            for (size_t c = 0; c < m; c++) {
                size_t best = c;
                for (size_t r = c; r < m; r++) if (std::fabs(A[r * 2 * m + c]) > std::fabs(A[best * 2 * m + c])) best = r;
                for (size_t k = 0; k < 2 * m; k++) std::swap(A[c * 2 * m + k], A[best * 2 * m + k]);
                const double by = A[c * 2 * m + c];
                if (std::fabs(by) < 1e-9) throw std::runtime_error("body.txt: two shapes of folds at one pose");
                for (size_t k = 0; k < 2 * m; k++) A[c * 2 * m + k] /= by;
                for (size_t r = 0; r < m; r++) if (r != c) { const double f = A[r * 2 * m + c]; for (size_t k = 0; k < 2 * m; k++) A[r * 2 * m + k] -= f * A[c * 2 * m + k]; }
            }
            g.solved.resize(m * m);
            for (size_t a = 0; a < m; a++) for (size_t b = 0; b < m; b++) g.solved[a * m + b] = (float) A[a * 2 * m + m + b];
            groups.push_back(std::move(g));
        }
    }
};

} // namespace avatar
