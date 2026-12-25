#include "avatar_renderer.h"
#include "skin_surface.h"
#include "body.h"
#include "body_motion.h"
#include "../core/src/caught.h"

#include <filament/Camera.h>
#include <filament/ColorGrading.h>
#include <filament/Engine.h>
#include <filament/Fence.h>
#include <filament/IndexBuffer.h>
#include <filament/IndirectLight.h>
#include <filament/LightManager.h>
#include <filament/Material.h>
#include <filament/MaterialInstance.h>
#include <filament/MorphTargetBuffer.h>
#include <filament/Options.h>
#include <filament/RenderableManager.h>
#include <filament/Renderer.h>
#include <filament/Scene.h>
#include <filament/Skybox.h>
#include <filament/SwapChain.h>
#include <filament/Texture.h>
#include <filament/TextureSampler.h>
#include <filament/ToneMapper.h>
#include <filament/TransformManager.h>
#include <filament/VertexBuffer.h>
#include <filament/View.h>
#include <filament/Viewport.h>
#include <geometry/SurfaceOrientation.h>
#include <image/Ktx1Bundle.h>
#include <ktxreader/Ktx1Reader.h>
#include <ktxreader/Ktx2Reader.h>
#include <math/mat3.h>
#include <math/mat4.h>
#include <math/quat.h>
#include <math/vec3.h>
#include <math/vec4.h>
#include <utils/EntityManager.h>

#include <time.h>
#include <unistd.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <deque>
#include <map>
#include <memory>
#include <sstream>
#include <tuple>
#include <type_traits>
#include <stdexcept>
#include <thread>

using namespace filament;
using namespace filament::math;

namespace avatar {

static std::vector<uint8_t> readFile(const std::string& path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) throw std::runtime_error("cannot read " + path);
    std::vector<uint8_t> data((size_t) f.tellg());
    f.seekg(0);
    f.read((char*) data.data(), (std::streamsize) data.size());
    return data;
}

bool Job::parse(const std::string& text, std::string& error) {
    std::istringstream job(text);
    std::string line;
    float turn[3] = {0, 0, 0};          // the head's pose for the frames that follow (`turn` lines)
    std::vector<std::pair<std::string, float>> bodyPose;        // the body's (`pose` lines)
    BodyMotion motion;                                          // what it does by itself (`move` lines)
    std::string gesture;
    float seconds = 0;
    while (std::getline(job, line)) {
        std::istringstream in(line);
        std::string key;
        in >> key;
        if (key == "dir") in >> dir;
        else if (key == "static") in >> staticDir;
        else if (key == "shadowtype") in >> shadowType;
        else if (key == "shadowfar") in >> shadowFar;
        else if (key == "rest") { std::string shape; float dose = 0; if (in >> shape >> dose) rest.emplace_back(shape, dose); }
        else if (key == "target") in >> target[0] >> target[1] >> target[2];
        else if (key == "lens") in >> focal >> distance >> pitch;
        else if (key == "materials") in >> materials;
        else if (key == "size") in >> width >> height;
        else if (key == "msaa") in >> msaa;
        else if (key == "adapt") in >> adapt;
        else if (key == "farshadows") in >> farShadows;
        else if (key == "shadowmap") in >> shadowMap;
        else if (key == "mesh") in >> vertexCount >> shapeCount >> jawIndex;
        else if (key == "ibl") in >> ibl >> iblIntensity >> iblRotation;
        else if (key == "skybox") in >> skybox >> skyIntensity;
        else if (key == "background") in >> background[0] >> background[1] >> background[2];
        else if (key == "light") {
            Light l; int s = 0;
            in >> l.dir[0] >> l.dir[1] >> l.dir[2] >> l.color[0] >> l.color[1] >> l.color[2] >> l.intensity >> s;
            l.shadows = s != 0;
            lights.push_back(l);
        }
        else if (key == "camera") in >> focal >> distance >> pitch >> target[0] >> target[1] >> target[2];
        else if (key == "exposure") in >> aperture >> shutter >> iso;
        else if (key == "look") in >> toneName >> contrast >> saturation >> bloom >> vignette >> shadowSoftness;
        else if (key == "skin") in >> skinRoughness >> thickness >> sssColor[0] >> sssColor[1] >> sssColor[2] >> sssPower >> aoStrength;
        else if (key == "iris") in >> irisTexture >> irisSide >> irisRadius;
        else if (key == "sclera") in >> sclera[0] >> sclera[1] >> sclera[2];
        else if (key == "lashes") { int on = 1; in >> on; lashes = on != 0; }
        else if (key == "teeth") in >> teethMM[0] >> teethMM[1];
        else if (key == "meshview") in >> meshView;
        else if (key == "clay") { int on = 1; in >> on; clay = on != 0; }
        else if (key == "showhair") { int on = 1; in >> on; showHair = on != 0; }
        else if (key == "export") in >> exportDir;
        else if (key == "body") in >> bodyDir;
        else if (key == "place") in >> place;
        else if (key == "probes") { int on = 1; in >> on; probes = on != 0; }
        else if (key == "relief") in >> relief;
        else if (key == "shine") { int on = 1; in >> on; shine = on != 0; }
        else if (key == "bodylens") in >> bodyFocal;
        else if (key == "shot") { in >> shot; float times = 1; if (in >> times && times > 0) shotTimes = times; }
        else if (key == "move") { int walk = 0; in >> walk >> motion.speed >> motion.step >> motion.jumps >> motion.jumpHeight >> motion.home >> seconds; motion.walk = walk != 0;
            int alive = 1;
            motion.steer[0] = motion.steer[1] = 0;
            if (in >> alive >> motion.talk >> gesture >> motion.gestures) motion.alive = alive != 0;
            if (float right, ahead; in >> right >> ahead) { motion.steer[0] = right; motion.steer[1] = ahead; } }
        else if (key == "pose") {
            bodyPose.clear();
            std::string name; float w;
            while (in >> name >> w) bodyPose.emplace_back(name, w);
        }
        else if (key == "hair" || key == "scan") {
            Hair h;
            h.scanned = key == "scan";
            if (in >> h.mesh >> h.vertexCount >> h.indexCount >> h.texture >> h.texW >> h.texH) hair.push_back(h);
        }
        else if (key == "part") {
            Part p;
            in >> p.name >> p.material >> p.offset >> p.count >> p.color[0] >> p.color[1] >> p.color[2] >> p.roughness >> p.texture >> p.texW >> p.texH;
            parts.push_back(p);
        }
        else if (key == "turn") in >> turn[0] >> turn[1] >> turn[2];
        else if (key == "frame") {
            Frame f; float w;
            in >> f.yaw;
            for (int i = 0; i < 3; i++) f.head[i] = turn[i];
            f.body = bodyPose;
            f.motion = motion;
            f.gesture = gesture;
            f.seconds = seconds;
            while (in >> w) f.weights.push_back(w);
            frames.push_back(f);
        }
    }
    if (!vertexCount || parts.empty()) {
        error = "job is missing mesh or parts";
        return false;
    }
    if (clay) {
        for (Part& p : parts) {
            if (p.material != "skin") continue;
            p.color[0] = 0.74f; p.color[1] = 0.74f; p.color[2] = 0.76f;
            p.texture = "-";
            p.texW = p.texH = 0;
        }
    }
    return true;
}

struct Renderer::Impl {
    Engine* engine = nullptr;
    SwapChain* swapChain = nullptr;
    filament::Renderer* renderer = nullptr;
    Scene* scene = nullptr;
    View* view = nullptr;
    Camera* camera = nullptr;
    int width = 0, height = 0;
    Job job;
    bool loaded = false;
    float yaw = 0;
    float lookDown = 0, towardsFace = 0;    // setOrbit
    bool orbits = false;
    size_t shapeCount = 0;
    utils::Entity avatarEntity;
    // The eyelashes and the lids' shadow: a second mesh, tied to this avatar's lids when it is loaded (see lashes).
    utils::Entity lashEntity;
    bool hasLashes = false;
    std::vector<uint8_t> lashData;
    std::map<std::string, Material*> lashMaterials;
    std::vector<float> lashPositions;
    std::vector<int32_t> lashAnchors;       // per lash vertex: the avatar's vertices it is tied to (lashTies each), and
    std::vector<uint32_t> shellTriangles;   // the lids' shadow's shell, when tears are drawn on it (tear.filamat)
    std::vector<quatf> lashFrames;          // the same for every vertex: the axes themselves (tear.mat)
    float shellSide = 1;                    // -1 when its triangles are wound to face into the head
    std::vector<float> lashWeights;         // how much: where the lids slide over the eyeball, their lashes go with them
    size_t lashTies = 0;
    struct Hairs { size_t first, hairs, points; };      // lashes: `points` pairs of vertices each, root to tip
    std::vector<Hairs> lashHairs;
    // Blendshapes are applied here, on the processor, and the moved vertices handed to the graphics chip each time
    // the weights change. Filament can apply them itself (a morph target buffer), but then every shape with a weight
    // is looked up once per vertex in every pass, shadows included, and a face tracker or the speech model gives
    // nearly every shape a small weight: on a Galaxy A56 that was close to half of the whole frame (46 frames a
    // second with the shapes, 83 without). Per shape: the vertices it moves and how far (most shapes move a part of
    // the face only).
    struct Moves { std::vector<uint32_t> vertex; std::vector<float> by; };
    std::vector<Moves> avatarMoves, lashMoves;
    VertexBuffer* avatarVertices = nullptr;
    VertexBuffer* lashVertices = nullptr;
    // The person's hair (see hair): each piece a mesh of its own. A vertex of the shell on the head is tied to a vertex
    // of the avatar and moves as that one does (the scalp moves a little with the brows); the curtain stands still.
    struct HairPiece {
        utils::Entity entity;
        utils::Entity soft;                  // a scanned piece's second drawing: its thin edges (hairscan.mat)
        bool hasSoft = false;
        MaterialInstance* look = nullptr;       // the solid part's
        VertexBuffer* vertices = nullptr;
        std::vector<uint8_t> data, pixels;
        std::vector<float> rest;
        std::vector<quatf> quats;
        std::vector<Moves> moves;
        std::vector<uint8_t> share;          // its shares of the head's turn (see prepareTurn)
        bool moving = false;
    };
    std::vector<std::unique_ptr<HairPiece>> hairPieces;
    bool moved = false;         // the vertices have been handed over at least once
    // The weights or the head's pose changed since: the vertices are worked out once, for the picture that shows them (handOver).
    // Done at once in setWeights and again in setHeadPose, each frame took it twice: half of a phone's processor time for a
    // frame (25 Dec 2026).
    bool changed = false;
    void handOver() {
        if (!changed) return;
        changed = false;
        upload(lastWeights);
    }

    static std::vector<Moves> movesOf(const float* deltas, size_t shapes, size_t n) {
        std::vector<Moves> out(shapes);
        for (size_t k = 0; k < shapes; k++) {
            const float* d = deltas + k * n * 3;
            for (size_t i = 0; i < n; i++) {
                if (d[3 * i] == 0 && d[3 * i + 1] == 0 && d[3 * i + 2] == 0) continue;
                out[k].vertex.push_back((uint32_t) i);
                out[k].by.insert(out[k].by.end(), d + 3 * i, d + 3 * i + 3);
            }
        }
        return out;
    }

    // rest (x, y, z per vertex) moved by the shapes' weights, into the vertex buffer's positions; with eyes (the
    // avatar's own mesh), its eyeballs turned in their sockets (see gazed); then, where the mesh has shares of the
    // head's turn (see prepareTurn), turned with the head, and its tangent frames (frames, the rest ones, into buffer
    // frameBuffer) with it.
    void move(VertexBuffer* vertices, const float* rest, size_t n, const std::vector<Moves>& moves, const std::vector<float>& weights,
              const std::vector<uint8_t>* share = nullptr, const quatf* frames = nullptr, int frameBuffer = -1, bool eyes = false, bool lash = false) {
        auto* moved = new std::vector<float>(rest, rest + n * 3);
        float* p = moved->data();
        for (size_t k = 0; k < moves.size() && k < weights.size(); k++) {
            const float w = weights[k];
            if (w == 0) continue;
            const Moves& m = moves[k];
            const float* by = m.by.data();
            for (size_t j = 0; j < m.vertex.size(); j++) {
                float* at = p + 3 * (size_t) m.vertex[j];
                at[0] += w * by[3 * j]; at[1] += w * by[3 * j + 1]; at[2] += w * by[3 * j + 2];
            }
        }
        eyes = eyes && eyeOf.size() == n;
        const bool gazing = eyes && eyesTurned;
        if (gazing)
            for (size_t i = 0; i < n; i++) {
                const int e = eyeOf[i];
                if (e < 0) continue;
                const float3 v = eyeCentre[e] + eyeTurn[e] * (float3{p[3 * i], p[3 * i + 1], p[3 * i + 2]} - eyeCentre[e]);
                p[3 * i] = v.x; p[3 * i + 1] = v.y; p[3 * i + 2] = v.z;
            }
        if (eyes) { slideLids(p); gumsUnderSkin(p); }
        if (lash) lashesWithLids(p, n);
        const std::vector<quatf> folds = eyes ? foldTurns(p) : std::vector<quatf>();     // before the head's turn
        const bool turning = turned && share && share->size() == 2 * n;
        if (turning) {
            const uint8_t* sh = share->data();
            for (size_t i = 0; i < n; i++) {
                const uint8_t a = sh[2 * i], b = sh[2 * i + 1];
                if (!a && !b) continue;
                float3 v{p[3 * i], p[3 * i + 1], p[3 * i + 2]};
                if (b) v = headPivot + headSteps[b] * (v - headPivot);
                if (a) v = neckPivot + neckSteps[a] * (v - neckPivot);
                p[3 * i] = v.x; p[3 * i + 1] = v.y; p[3 * i + 2] = v.z;
            }
        }
        if (lash) vertices->setBufferAt(*engine, 3, lashDirections(p, n));
        vertices->setBufferAt(*engine, 0, VertexBuffer::BufferDescriptor(moved->data(), moved->size() * sizeof(float),
            [](void*, size_t, void* user) { delete (std::vector<float>*) user; }, moved));
        const bool headFrames = share && share->size() == 2 * n && (turning || turnShown);
        if (frames && frameBuffer >= 0 && (headFrames || !folds.empty() || (eyes && (gazing || eyesShown)))) {
            auto* q = new std::vector<quatf>(frames, frames + n);
            for (size_t j = 0; j < folds.size(); j++) {
                quatf& at = (*q)[foldVertex[j]];
                const quatf t = folds[j] * at;
                at = (t.w < 0) == (at.w < 0) ? t : -t;                  // the sign of w: see below
            }
            if (turning || gazing) {
                const uint8_t* sh = turning ? share->data() : nullptr;
                for (size_t i = 0; i < n; i++) {
                    const uint8_t a = sh ? sh[2 * i] : 0, b = sh ? sh[2 * i + 1] : 0;
                    const int e = gazing ? eyeOf[i] : -1;
                    if (!a && !b && e < 0) continue;
                    quatf t = (*q)[i];
                    if (e >= 0) t = eyeTurnQ[e] * t;
                    if (a || b) t = neckTurns[a] * headTurns[b] * t;
                    // The sign of w carries the frame's handedness (Filament's tangent quaternions): kept as it was.
                    (*q)[i] = (t.w < 0) == ((*q)[i].w < 0) ? t : -t;
                }
            }
            vertices->setBufferAt(*engine, (uint8_t) frameBuffer, VertexBuffer::BufferDescriptor(q->data(), q->size() * sizeof(quatf),
                [](void*, size_t, void* user) { delete (std::vector<quatf>*) user; }, q));
        }
    }

    // ---- the lids on the eyeballs (slideLids) ------------------------------------------------------------------------
    // A lid lies on the eyeball and slides over the cornea, which bulges 1.7 mm out of the globe. Fitted to a person the
    // lids come to lie up to 2 mm inside it, and the iris stood out in front of the lower lid: a dark jagged edge at rest,
    // the whole lower part of the iris when the eye looked down or was half shut (15 Dec 2026). So in every pose, after the
    // shapes and the gaze, the skin about the eye's opening that is nearer to the globe's centre than the eyeball's surface
    // in that direction is moved straight out to LID_OVER in front of it (softly: skin a little further out gives way too).
    // Straight out from the centre, so the opening stays as wide as the shapes make it. The eyeball's surface is its
    // furthest vertex by angle from the cornea's top, which turns with the gaze.
    static constexpr float LID_OVER = 0.00035f, LID_SOFT = 0.00025f, LID_STEP = 2.5f;
    static constexpr int LID_STEPS = 40;
    std::vector<uint32_t> lidVertex[2];     // per eye: the skin near its front
    std::vector<int32_t> lidPlace;          // per avatar vertex: its place in lidPush, or -1
    std::vector<float3> lidPush;            // how far each was moved in the pose last drawn
    float3 eyeAxis[2] = {{0, 0, 1}, {0, 0, 1}};
    float eyeSurface[2][LID_STEPS + 1] = {};

    void findLids() {
        const float* rest = (const float*) positions.data();
        const uint32_t* index = (const uint32_t*) indices.data();
        const size_t n = (size_t) job.vertexCount;
        lidPlace.assign(n, -1);
        lidPush.clear();
        for (int e = 0; e < 2; e++) lidVertex[e].clear();
        if (eyeOf.size() != n) return;
        std::vector<uint8_t> skin(n, 0);
        for (const Part& part : job.parts)
            if (part.material == "skin")
                for (size_t i = part.offset; i < part.offset + part.count && i < indices.size() / 4; i++) skin[index[i]] = 1;
        auto at = [&](size_t v) { return float3{rest[3 * v], rest[3 * v + 1], rest[3 * v + 2]}; };
        for (int e = 0; e < 2; e++) {
            if (!eyeFound[e]) continue;
            float far = 0;
            for (size_t v = 0; v < n; v++) if (eyeOf[v] == e) far = std::fmax(far, length(at(v) - eyeCentre[e]));
            float3 top{0, 0, 0};
            for (size_t v = 0; v < n; v++)
                if (eyeOf[v] == e && length(at(v) - eyeCentre[e]) > far - 0.0003f) top += at(v) - eyeCentre[e];
            if (length(top) < 1e-6f) continue;
            eyeAxis[e] = normalize(top);
            std::fill(eyeSurface[e], eyeSurface[e] + LID_STEPS + 1, 0.0f);
            for (size_t v = 0; v < n; v++) {
                if (eyeOf[v] != e) continue;
                const float3 d = at(v) - eyeCentre[e];
                const float r = length(d), angle = std::acos(std::fmin(std::fmax(dot(d, eyeAxis[e]) / r, -1.0f), 1.0f)) * 180.0f / (float) M_PI;
                const int k = (int) std::lround(angle / LID_STEP);
                if (k <= LID_STEPS) eyeSurface[e][k] = std::fmax(eyeSurface[e][k], r);
            }
            for (int k = 1; k <= LID_STEPS; k++)            // steps no vertex falls in take the one before
                if (eyeSurface[e][k] <= 0) eyeSurface[e][k] = eyeSurface[e][k - 1];
            for (int k = LID_STEPS - 1; k >= 0; k--)
                if (eyeSurface[e][k] <= 0) eyeSurface[e][k] = eyeSurface[e][k + 1];
            for (size_t v = 0; v < n; v++) {
                if (!skin[v]) continue;
                const float3 d = at(v) - eyeCentre[e];
                if (length(d) > far + 0.012f || d.z < 0 || lidPlace[v] >= 0) continue;
                lidPlace[v] = (int32_t) lidPush.size();
                lidPush.push_back(float3{0, 0, 0});
                lidVertex[e].push_back((uint32_t) v);
            }
        }
    }

    void slideLids(float* p) {
        for (int e = 0; e < 2; e++) {
            const float3 axis = eyesTurned ? eyeTurn[e] * eyeAxis[e] : eyeAxis[e];
            for (uint32_t v : lidVertex[e]) {
                float3& push = lidPush[(size_t) lidPlace[v]];
                push = float3{0, 0, 0};
                const float3 d = float3{p[3 * v], p[3 * v + 1], p[3 * v + 2]} - eyeCentre[e];
                const float r = length(d);
                if (r < 1e-5f) continue;
                const float angle = std::acos(std::fmin(std::fmax(dot(d, axis) / r, -1.0f), 1.0f)) * 180.0f / (float) M_PI / LID_STEP;
                const int k = std::min((int) angle, LID_STEPS - 1);
                const float f = std::fmin(angle - (float) k, 1.0f);
                const float surface = eyeSurface[e][k] * (1 - f) + eyeSurface[e][k + 1] * f + LID_OVER;
                const float over = (r - surface) / LID_SOFT;
                if (over > 12) continue;
                const float out = over < -12 ? surface : surface + LID_SOFT * std::log(1.0f + std::exp(over));
                // Only the skin in front: not what goes back into the socket round the globe.
                const float front = smooth(0.10f, 0.30f, d.z / r);
                push = d / r * ((out - r) * front);
                p[3 * v] += push.x; p[3 * v + 1] += push.y; p[3 * v + 2] += push.z;
            }
        }
    }

    // ---- the gums under the skin (gumsUnderSkin) ----------------------------------------------------------------------
    // The gums and the teeth's roots move with the jaw alone, the lips and the chin with every shape of the mouth. With
    // the lower lip drawn down, the skin of the hollow under it goes back into the head, and on an avatar whose hollow is
    // deep the lower gum came out through it: a dark red patch under the lip in a bared smile (the user, 16 Dec 2026). So
    // in every pose, after the shapes, whatever of the gums and the teeth lies behind the face's outer skin is kept
    // GUM_UNDER (the teeth TOOTH_UNDER) behind it, moved straight back. The skin in front is looked up in a grid of how
    // far forward it comes, seen from the front; where the mouth is open there is none, and what is seen there stays.
    static constexpr float GUM_UNDER = 0.0010f, TOOTH_UNDER = 0.0003f, GUM_CELL = 0.001f, GUM_REACH = 0.032f;
    static constexpr int GUM_GRID = 72;
    std::vector<uint32_t> gumVertex;        // of the gums and the teeth, those near the face's front
    std::vector<uint8_t> gumTooth;          // per gumVertex: a tooth's
    std::vector<uint32_t> gumCover;         // triangles of the outer skin round the mouth
    float gumMiddle[2] = {0, 0};            // the grid's middle: the incisors
    std::vector<float> gumFront;            // the grid

    void findGums() {
        gumVertex.clear(); gumTooth.clear(); gumCover.clear();
        const size_t n = (size_t) job.vertexCount, indexCount = indices.size() / 4;
        const float* p = (const float*) positions.data();
        const uint32_t* index = (const uint32_t*) indices.data();
        int tooth = -1;                                       // the tooth furthest forward
        std::vector<uint8_t> kind(n, 0);                      // 1: gums or tongue, 2: teeth
        for (const Part& part : job.parts) {
            if (part.material != "mouth") continue;
            const bool teeth = part.name.find("Teeth") != std::string::npos;
            for (size_t i = part.offset; i < part.offset + part.count && i < indexCount; i++) {
                const uint32_t v = index[i];
                kind[v] = teeth ? 2 : 1;
                if (teeth && (tooth < 0 || p[3 * (size_t) v + 2] > p[3 * (size_t) tooth + 2])) tooth = (int) v;
            }
        }
        if (tooth < 0) return;
        const float3 front{p[3 * (size_t) tooth], p[3 * (size_t) tooth + 1], p[3 * (size_t) tooth + 2]};
        gumMiddle[0] = 0; gumMiddle[1] = front.y;
        auto near = [&](uint32_t v) { return std::fabs(p[3 * (size_t) v]) < GUM_REACH && std::fabs(p[3 * (size_t) v + 1] - front.y) < GUM_REACH; };
        for (size_t v = 0; v < n; v++)
            if (kind[v] && near((uint32_t) v) && p[3 * v + 2] > front.z - 0.030f) { gumVertex.push_back((uint32_t) v); gumTooth.push_back(kind[v] == 2); }
        for (const Part& part : job.parts) {
            if (part.material != "skin") continue;
            for (size_t i = part.offset; i + 2 < part.offset + part.count && i + 2 < indexCount; i += 3) {
                bool outer = true;                            // not the lining (its share is in the colours: mouthLining)
                for (size_t k = i; k < i + 3; k++)
                    outer = outer && near(index[k]) && colors[4 * (size_t) index[k] + 1] < 8 && p[3 * (size_t) index[k] + 2] > front.z - 0.030f;
                if (outer) gumCover.insert(gumCover.end(), index + i, index + i + 3);
            }
        }
    }

    void gumsUnderSkin(float* p) {
        if (gumVertex.empty() || gumCover.empty()) return;
        constexpr float NONE = -1e9f;
        gumFront.assign(GUM_GRID * GUM_GRID, NONE);
        auto column = [&](float x) { return (x - gumMiddle[0]) / GUM_CELL + GUM_GRID * 0.5f; };
        auto row = [&](float y) { return (y - gumMiddle[1]) / GUM_CELL + GUM_GRID * 0.5f; };
        for (size_t t = 0; t < gumCover.size(); t += 3) {
            float x[3], y[3], z[3];
            for (int k = 0; k < 3; k++) { const float* v = p + 3 * (size_t) gumCover[t + k]; x[k] = column(v[0]); y[k] = row(v[1]); z[k] = v[2]; }
            const float area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
            if (std::fabs(area) < 1e-6f) continue;
            const int left = std::max((int) std::ceil(std::min({x[0], x[1], x[2]}) - 0.5f), 0), right = std::min((int) std::floor(std::max({x[0], x[1], x[2]}) - 0.5f), GUM_GRID - 1);
            const int low = std::max((int) std::ceil(std::min({y[0], y[1], y[2]}) - 0.5f), 0), high = std::min((int) std::floor(std::max({y[0], y[1], y[2]}) - 0.5f), GUM_GRID - 1);
            for (int j = low; j <= high; j++)
                for (int i = left; i <= right; i++) {
                    const float px = i + 0.5f, py = j + 0.5f;
                    const float b = ((px - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (py - y[0])) / area;
                    const float c = ((x[1] - x[0]) * (py - y[0]) - (px - x[0]) * (y[1] - y[0])) / area;
                    if (b < -1e-4f || c < -1e-4f || b + c > 1.0001f) continue;
                    float& at = gumFront[(size_t) (j * GUM_GRID + i)];
                    at = std::fmax(at, z[0] + b * (z[1] - z[0]) + c * (z[2] - z[0]));
                }
        }
        for (size_t g = 0; g < gumVertex.size(); g++) {
            float* v = p + 3 * (size_t) gumVertex[g];
            const int i = (int) std::floor(column(v[0])), j = (int) std::floor(row(v[1]));
            if (i < 1 || j < 1 || i >= GUM_GRID - 1 || j >= GUM_GRID - 1 || gumFront[(size_t) (j * GUM_GRID + i)] == NONE) continue;
            float skin = 1e9f;                                // the furthest back of the skin about it: the hollow is narrow
            for (int dj = -1; dj <= 1; dj++)
                for (int di = -1; di <= 1; di++) {
                    const float z = gumFront[(size_t) ((j + dj) * GUM_GRID + i + di)];
                    if (z != NONE) skin = std::fmin(skin, z);
                }
            v[2] = std::fmin(v[2], skin - (gumTooth[g] ? TOOTH_UNDER : GUM_UNDER));
        }
    }

    // The lashes and the lids' shadow go where the skin they are tied to was moved.
    void lashesWithLids(float* p, size_t n) const {
        if (lidPush.empty() || lashAnchors.size() != n * lashTies) return;
        for (size_t i = 0; i < n; i++)
            for (size_t j = 0; j < lashTies; j++) {
                const int32_t at = lidPlace[(size_t) lashAnchors[i * lashTies + j]];
                if (at < 0) continue;
                const float3 by = lidPush[(size_t) at] * lashWeights[i * lashTies + j];
                p[3 * i] += by.x; p[3 * i + 1] += by.y; p[3 * i + 2] += by.z;
            }
    }

    // Which way each lash runs at each of its points, as it is posed now: lash.mat spreads the hair to its width across
    // that and the line of sight.
    VertexBuffer::BufferDescriptor lashDirections(const float* p, size_t n) const {
        auto* out = new std::vector<float3>(n, float3{0, 0, 1});
        for (const Hairs& h : lashHairs)
            for (size_t i = 0; i < h.hairs; i++) {
                const size_t root = h.first + i * h.points * 2;
                for (size_t k = 0; k < h.points; k++) {
                    const size_t a = root + 2 * (k ? k - 1 : 0), b = root + 2 * std::min(k + 1, h.points - 1);
                    if (b >= n) return VertexBuffer::BufferDescriptor(out->data(), n * sizeof(float3), [](void*, size_t, void* u) { delete (std::vector<float3>*) u; }, out);
                    const float3 d{p[3 * b] - p[3 * a], p[3 * b + 1] - p[3 * a + 1], p[3 * b + 2] - p[3 * a + 2]};
                    const float len = length(d);
                    (*out)[root + 2 * k] = (*out)[root + 2 * k + 1] = len > 1e-9f ? d / len : float3{0, 0, 1};
                }
            }
        // The shell: the way it faces (for the tears along the lower lid).
        if (!shellTriangles.empty()) {
            auto at = [&](uint32_t v) { return float3{p[3 * v], p[3 * v + 1], p[3 * v + 2]}; };
            for (uint32_t v : shellTriangles) (*out)[v] = float3{0, 0, 0};
            for (size_t i = 0; i + 2 < shellTriangles.size(); i += 3) {
                const uint32_t* c = &shellTriangles[i];
                const float3 f = cross(at(c[1]) - at(c[0]), at(c[2]) - at(c[0])) * shellSide;
                for (int k = 0; k < 3; k++) (*out)[c[k]] += f;
            }
            for (uint32_t v : shellTriangles) {
                const float len = length((*out)[v]);
                (*out)[v] = len > 1e-20f ? (*out)[v] / len : float3{0, 0, 1};
            }
        }
        return VertexBuffer::BufferDescriptor(out->data(), n * sizeof(float3), [](void*, size_t, void* u) { delete (std::vector<float3>*) u; }, out);
    }

    // ---- the lips' frames as the mouth opens (foldTurns) -------------------------------------------------------------
    // The face is lit with the normals of its rest shape, which the blendshapes do not turn. On most of the face they
    // would turn little, but the lips' lining unrolls as the mouth opens: in the corners its normals turn by more than
    // a hundred degrees, and lit by the rest ones it counted as facing away from the camera, where a surface reflects
    // the most: a grey gleam in the corner (15 Dec 2026). So for the lining (foldVertex, found by mouthLining) the
    // normals are worked out anew from the moved mesh, and each frame is turned as its normal has turned since the rest
    // shape, by how much of the lining the vertex is. Not further out: with the lips rolled in, the corner's outside
    // folds so sharply that its own normals showed a white glint there.
    std::vector<uint32_t> foldVertex;
    std::vector<uint32_t> foldTriangles;    // the triangles around them: per corner the avatar's vertex
    std::vector<int32_t> foldCorner;        // and its place in foldVertex (-1: not one of them)
    std::vector<float> foldShare;
    std::vector<float3> foldRest;           // their normals at rest, worked out alike

    std::vector<float3> foldNormals(const float* p) const {
        std::vector<float3> out(foldVertex.size(), float3{0, 0, 0});
        auto at = [p](uint32_t v) { return float3{p[3 * (size_t) v], p[3 * (size_t) v + 1], p[3 * (size_t) v + 2]}; };
        for (size_t t = 0; t + 2 < foldTriangles.size(); t += 3) {
            const float3 a = at(foldTriangles[t]);
            const float3 face = cross(at(foldTriangles[t + 1]) - a, at(foldTriangles[t + 2]) - a);
            for (size_t k = t; k < t + 3; k++) if (foldCorner[k] >= 0) out[(size_t) foldCorner[k]] += face;
        }
        for (float3& v : out) { const float len = length(v); v = len > 1e-12f ? v / len : float3{0, 0, 0}; }
        return out;
    }
    std::vector<quatf> foldTurns(const float* p) const {
        std::vector<quatf> out(foldVertex.size(), quatf{1, 0, 0, 0});
        if (out.empty()) return out;
        const std::vector<float3> now = foldNormals(p);
        for (size_t j = 0; j < out.size(); j++) {
            const float along = dot(foldRest[j], now[j]);
            const float3 axis = cross(foldRest[j], now[j]);
            const float len = length(axis);
            if (len < 1e-5f) continue;                                // not turned (or no normal to go by)
            out[j] = quatf::fromAxisAngle(axis / len, foldShare[j] * std::atan2(len, along));
        }
        return out;
    }
    // lining: how much of the mouth's lining each vertex of the avatar is (0..1).
    void findFolds(const std::vector<float>& lining) {
        const uint32_t* index = (const uint32_t*) indices.data();
        std::vector<int32_t> place(lining.size(), -1);
        for (size_t v = 0; v < lining.size(); v++) {
            if (lining[v] <= 0) continue;
            place[v] = (int32_t) foldVertex.size();
            foldVertex.push_back((uint32_t) v);
            foldShare.push_back(lining[v]);
        }
        for (const Part& part : job.parts) {
            if (part.material != "skin") continue;
            for (size_t i = part.offset; i + 2 < part.offset + part.count && i + 2 < indices.size() / 4; i += 3) {
                const uint32_t* c = index + i;
                if (place[c[0]] < 0 && place[c[1]] < 0 && place[c[2]] < 0) continue;
                for (int k = 0; k < 3; k++) { foldTriangles.push_back(c[k]); foldCorner.push_back(place[c[k]]); }
            }
        }
        foldRest = foldNormals((const float*) positions.data());
    }

    // ---- the head on the neck (Renderer::setHeadPose) ----------------------------------------------------------------
    // Two joints: the head on the top of the spine (about level with the ear lobes, half way back in the head) and the
    // neck on the shoulders (at the neck's base). Every vertex has a share of each joint's turn, 0..1 in TURN_STEPS - 1
    // steps: the head's share is 1 above a line from the base of the skull at the back to below the chin in front and
    // goes over to 0 within 1.5 cm of it; the neck's share is 1 from there up and goes over to 0 down the neck to the
    // top of the shoulders, and to its sides (the shoulders themselves stay). A vertex is turned by its share of the
    // head's turn about the head's joint, then by its share of the neck's about the neck's: the head's joint goes with
    // the neck, as on a spine. Places are measured from the eyes and scaled by how far apart they are (6.2 cm on the
    // template), in metres with the head looking along +z and y up.
    static constexpr int TURN_STEPS = 64;
    bool canTurn = false, turned = false, turnShown = false;
    float pose[3] = {0, 0, 0};
    float3 eyesAt{0, 0, 0}, headPivot{0, 0, 0}, neckPivot{0, 0, 0};
    float eyeScale = 1;
    std::vector<uint8_t> avatarShare, lashShare;
    mat3f headSteps[TURN_STEPS], neckSteps[TURN_STEPS];
    quatf headTurns[TURN_STEPS], neckTurns[TURN_STEPS];

    static float smooth(float from, float to, float x) {
        float t = std::fmin(std::fmax((x - from) / (to - from), 0.0f), 1.0f);
        return t * t * (3 - 2 * t);
    }
    // The shares of a point at rest (x, y, z) in the neck's turn and in the head's.
    void sharesOf(const float* at, uint8_t& neck, uint8_t& head) const {
        const float x = (at[0] - eyesAt.x) / eyeScale, y = (at[1] - eyesAt.y) / eyeScale, z = (at[2] - eyesAt.z) / eyeScale;
        // The line between head and neck: 9 cm below the eyes at the back of the neck (16 cm behind them), 12.5 cm
        // below them under the chin (3 cm in front of them).
        const float line = -0.09f - 0.035f * std::fmin(std::fmax((z + 0.16f) / 0.19f, 0.0f), 1.0f);
        float h = smooth(line - 0.015f, line + 0.015f, y);
        float n = smooth(-0.185f, line + 0.005f, y);
        n *= 1.0f - (1.0f - h) * smooth(0.065f, 0.095f, std::fabs(x));      // the shoulders beside the neck stay
        neck = (uint8_t) std::lround(n * (TURN_STEPS - 1));
        head = (uint8_t) std::lround(h * (TURN_STEPS - 1));
    }
    std::vector<uint8_t> sharesOf(const float* rest, size_t n) const {
        std::vector<uint8_t> out(2 * n, 0);
        if (canTurn) for (size_t i = 0; i < n; i++) sharesOf(rest + 3 * i, out[2 * i], out[2 * i + 1]);
        return out;
    }
    void prepareTurn() {
        const float* rest = (const float*) positions.data();
        const uint32_t* index = (const uint32_t*) indices.data();
        double sum[2][3] = {{0}}; size_t count[2] = {0, 0};
        for (const Part& p : job.parts) {
            if (p.material != "eye") continue;
            const int side = p.name.find("Left") != std::string::npos ? 0 : p.name.find("Right") != std::string::npos ? 1 : -1;
            if (side < 0) continue;
            for (size_t i = p.offset; i < p.offset + p.count && i < indices.size() / 4; i++) {
                for (int d = 0; d < 3; d++) sum[side][d] += rest[3 * index[i] + d];
                count[side]++;
            }
        }
        canTurn = count[0] > 0 && count[1] > 0;
        if (!canTurn) return;
        float3 left{(float) (sum[0][0] / count[0]), (float) (sum[0][1] / count[0]), (float) (sum[0][2] / count[0])};
        float3 right{(float) (sum[1][0] / count[1]), (float) (sum[1][1] / count[1]), (float) (sum[1][2] / count[1])};
        eyesAt = 0.5f * (left + right);
        eyeScale = std::fmin(std::fmax(length(left - right) / 0.0623f, 0.7f), 1.4f);
        headPivot = eyesAt + eyeScale * float3{0, -0.075f, -0.085f};
        neckPivot = eyesAt + eyeScale * float3{0, -0.165f, -0.105f};
        avatarShare = sharesOf(rest, (size_t) job.vertexCount);
        if (hasLashes) lashShare = sharesOf(lashPositions.data(), lashPositions.size() / 3);
        for (auto& piece : hairPieces) piece->share = sharesOf(piece->rest.data(), piece->rest.size() / 3);
        posed();
    }
    // The joints' turns for the pose, in steps of their share. Of the turn to either side the head's joint takes a
    // little over half (most of it is between the first two vertebrae), of the nod 40 % (the rest is the neck bending),
    // of the tilt a third.
    void posed() {
        turned = canTurn && (pose[0] != 0 || pose[1] != 0 || pose[2] != 0);
        if (!turned) return;
        const float rad = (float) M_PI / 180.0f;
        auto joint = [&](float share[3]) {
            return quatf::fromAxisAngle(float3{0, 1, 0}, share[0] * pose[0] * rad)
                 * quatf::fromAxisAngle(float3{1, 0, 0}, share[1] * pose[1] * rad)
                 * quatf::fromAxisAngle(float3{0, 0, 1}, share[2] * pose[2] * rad);
        };
        float headShare[3] = {0.55f, 0.4f, 0.35f}, neckShare[3] = {0.45f, 0.6f, 0.65f};
        const quatf head = joint(headShare), neck = joint(neckShare);
        auto steps = [](const quatf& full, mat3f* m, quatf* q) {
            // A share t of the turn: the same axis, t of the angle.
            const float angle = 2.0f * std::acos(std::fmin(std::fmax(full.w, -1.0f), 1.0f));
            float3 axis = full.xyz;
            const float len = length(axis);
            axis = len > 1e-7f ? axis / len : float3{0, 1, 0};
            for (int k = 0; k < TURN_STEPS; k++) {
                q[k] = quatf::fromAxisAngle(axis, angle * (float) k / (TURN_STEPS - 1));
                m[k] = mat3f(q[k]);
            }
        };
        steps(head, headSteps, headTurns);
        steps(neck, neckSteps, neckTurns);
    }

    // ---- the eyes in their sockets (the eyeLook shapes) ----------------------------------------------------------
    // The template's eyeLook shapes move only the skin around the eyes (the lids follow the gaze); the eyeballs do
    // not move in them. So each eyeball is turned here, as a whole, about the centre of its globe (eyeCoordinates),
    // by the eyeLook weights of its own side: at a weight of 1 an eye turns GAZE_OUT degrees towards its own side
    // (eyeLookOut), GAZE_IN towards the nose, GAZE_UP up and GAZE_DOWN down; first up or down, then to the side.
    // ARKit and MediaPipe give no angles for their weights; these are within the range a person's eyes turn
    // without the head (about 45 degrees to the side, 35 down, 30 up). Its iris (vertex colours), its frame and
    // its occlusion go with it; the lashes and the lids' shadow belong to the lids and stay.
    // As the eye's lid shuts (eyeBlink, with its rest dose) the turn fades out: from GAZE_LID_FROM to GAZE_LID_TO,
    // smoothly, none left at a shut eye. A shut eye's gaze cannot be seen, and MediaPipe reads an eye that is shut as
    // one looking down (eyeLookDown 0.34 to 0.80 in the user's video): turned down, the iris sat in the gap of a lid
    // nearly shut and the eye looked open.
    static constexpr float GAZE_OUT = 30, GAZE_IN = 30, GAZE_UP = 25, GAZE_DOWN = 30;
    static constexpr float GAZE_LID_FROM = 0.35f, GAZE_LID_TO = 0.85f;
    int lidShape[2] = {-1, -1};                                     // per eye: eyeBlink
    std::vector<int8_t> eyeOf;              // per avatar vertex: 0 on the left eyeball, 1 on the right, -1 elsewhere
    float3 eyeCentre[2] = {{0, 0, 0}, {0, 0, 0}};
    bool eyeFound[2] = {false, false};
    int gazeShape[2][4] = {{-1, -1, -1, -1}, {-1, -1, -1, -1}};    // per eye: eyeLookOut, In, Up, Down
    mat3f eyeTurn[2];
    quatf eyeTurnQ[2] = {quatf{1, 0, 0, 0}, quatf{1, 0, 0, 0}};
    bool eyesTurned = false, eyesShown = false;

    void findGaze(const std::vector<std::string>& names) {
        const char* kinds[4] = {"eyeLookOut", "eyeLookIn", "eyeLookUp", "eyeLookDown"};
        const char* sides[2] = {"Left", "Right"};
        for (int e = 0; e < 2; e++) {
            lidShape[e] = -1;
            for (size_t i = 0; i < names.size() && i < shapeCount; i++)
                if (names[i] == std::string("eyeBlink") + sides[e]) lidShape[e] = (int) i;
        }
        for (int e = 0; e < 2; e++)
            for (int k = 0; k < 4; k++) {
                gazeShape[e][k] = -1;
                const std::string want = std::string(kinds[k]) + sides[e];
                for (size_t i = 0; i < names.size() && i < shapeCount; i++)
                    if (names[i] == want) gazeShape[e][k] = (int) i;
            }
    }
    // The eyes' turns for the weights w. The left eye is the one on +x (the avatar's own left).
    void gazed(const std::vector<float>& w) {
        eyesTurned = false;
        const float rad = (float) M_PI / 180.0f;
        for (int e = 0; e < 2; e++) {
            auto at = [&](int k) {
                const int i = gazeShape[e][k];
                return i >= 0 && (size_t) i < w.size() ? std::fmin(std::fmax(w[(size_t) i], 0.0f), 1.0f) : 0.0f;
            };
            const int lid = lidShape[e];
            const float open = 1.0f - smooth(GAZE_LID_FROM, GAZE_LID_TO, lid >= 0 && (size_t) lid < w.size() ? w[(size_t) lid] : 0.0f);
            const float out = open * (GAZE_OUT * at(0) - GAZE_IN * at(1));     // degrees towards the eye's own side
            const float side = e == 0 ? out : -out;                              // degrees towards +x
            const float up = open * (GAZE_UP * at(2) - GAZE_DOWN * at(3));
            eyeTurnQ[e] = quatf::fromAxisAngle(float3{0, 1, 0}, side * rad) * quatf::fromAxisAngle(float3{1, 0, 0}, -up * rad);
            eyeTurn[e] = mat3f(eyeTurnQ[e]);
            if (eyeFound[e] && (side != 0 || up != 0)) eyesTurned = true;
        }
    }

    // Every moving mesh, for the weights w (already with the rest doses): the avatar, the lashes, the hair.
    void upload(const std::vector<float>& w) {
        gazed(w);
        move(avatarVertices, (const float*) positions.data(), (size_t) job.vertexCount, avatarMoves, w, &avatarShare, quats.data(), 1, true);
        eyesShown = eyesTurned;
        if (hasLashes) move(lashVertices, lashPositions.data(), lashPositions.size() / 3, lashMoves, w, &lashShare, nullptr, -1, false, true);
        for (auto& piece : hairPieces)
            if (piece->moving || turned || turnShown)
                move(piece->vertices, piece->rest.data(), piece->rest.size() / 3, piece->moves, w, &piece->share, piece->quats.data(), 1);
        turnShown = turned;
        moved = true;
    }
    std::vector<MaterialInstance*> mouthInstances, instances;
    std::vector<bool> mouthIsTeeth;         // per mouth instance: teeth (lit as soon as the lips part) or gums and tongue
    std::vector<Material*> materialList;
    // What the GPU objects are made from. Filament copies a buffer when it runs the command that hands it over, so
    // the copies here are needed only until load has waited for that (see letGo); positions stay, the rest shape
    // the blendshapes move.
    std::vector<uint8_t> positions, normals, uvs, indices, deltas, colors, iblData, skyData;
    // Where the avatar can be: its rest shape's box, widened by 20 cm on every side for the head's turning and
    // nodding, the shapes and the hair. Given to the pieces that cast and take shadows, so that the light's shadow
    // map is fitted to it (see the light below); {centre, half extent}.
    Box reach{{0, 0, 0}, {1, 1, 1}};
    // The lights and the room's light, kept for setLighting.
    std::vector<utils::Entity> lightEntities;
    IndirectLight* indirect = nullptr;
    Texture* iblTexture = nullptr;
    float3 iblMiddle{1};                            // the scene's light from all round, over all directions
    std::vector<quatf> quats;
    std::vector<std::vector<uint8_t>> pixels;
    std::map<std::string, std::vector<uint8_t>> packages;
    PBRNeutralToneMapper neutral; AgxToneMapper agx; ACESToneMapper aces; FilmicToneMapper filmic; LinearToneMapper linear;
    int framesDrawn = 0;
    int framesAhead = 0;                    // most frames on their way at once (0: no limit); see setFramesAhead
    std::deque<Fence*> onTheirWay;          // one per frame asked for and not yet waited for
    std::vector<int> anchorVertex;          // per blendshape: the skin vertex it stands for, or -1
    std::vector<float> anchorNormal;        // per blendshape: its anchor vertex's normal (3 floats)
    std::vector<float> anchorDeltas;        // per blendshape k and shape j: how far j moves k's anchor vertex (3 floats)
    std::vector<float> lastWeights;
    float irisRadius = 0.6f;                // how far out on the eye's disc the iris ends (see eyeCoordinates)

    // Where every eyeball vertex is on a flat disc centred on the top of its cornea, written to the vertex
    // colours' green and blue (red is ambient occlusion): 0.5, 0.5 at the centre, the rim 45 degrees away.
    // The eye material looks the iris up there. The eyeball is a globe with the cornea bulging out of it:
    // the globe is found from the back seven tenths of its vertices, the cornea's top from the vertices
    // that stand furthest out of it. Also notes how far out the iris ends, from the parts' own iris band.
    void eyeCoordinates() {
        const float* rest = (const float*) positions.data();
        const uint32_t* index = (const uint32_t*) indices.data();
        std::map<std::string, std::vector<const Part*>> eyes;
        for (const Part& p : job.parts)
            if (p.material == "eye") eyes[p.name.substr(0, p.name.find(':'))].push_back(&p);
        double rimSum = 0, measured = 0;
        int rimCount = 0, globes = 0;
        eyeOf.assign((size_t) job.vertexCount, -1);
        eyeFound[0] = eyeFound[1] = false;
        for (const auto& [name, group] : eyes) {
            std::vector<uint32_t> verts;
            std::map<uint32_t, int> bands;          // bit 1: in the iris band, bit 2: in the white
            for (const Part* p : group)
                for (size_t i = p->offset; i < p->offset + p->count && i < indices.size() / 4; i++) {
                    verts.push_back(index[i]);
                    if (p->name.size() > 5 && p->name.compare(p->name.size() - 5, 5, ":iris") == 0) bands[index[i]] |= 1;
                    if (p->name.size() > 7 && p->name.compare(p->name.size() - 7, 7, ":sclera") == 0) bands[index[i]] |= 2;
                }
            std::sort(verts.begin(), verts.end());
            verts.erase(std::unique(verts.begin(), verts.end()), verts.end());
            if (verts.size() < 20) continue;
            // The globe: a sphere through the vertices at the back (smallest z; the head looks along +z).
            std::vector<float> depth;
            for (uint32_t v : verts) depth.push_back(rest[3 * v + 2]);
            std::sort(depth.begin(), depth.end());
            float back = depth[(size_t) (0.7 * (depth.size() - 1))];
            double m[4][5] = {{0}};                 // normal equations of |p|^2 = 2 c.p + k
            for (uint32_t v : verts) {
                if (rest[3 * v + 2] > back) continue;
                double p[3] = {rest[3 * v], rest[3 * v + 1], rest[3 * v + 2]};
                double row[5] = {2 * p[0], 2 * p[1], 2 * p[2], 1, p[0] * p[0] + p[1] * p[1] + p[2] * p[2]};
                for (int i = 0; i < 4; i++)
                    for (int j = 0; j < 5; j++) m[i][j] += row[i] * row[j];
            }
            bool solved = true;
            for (int i = 0; i < 4 && solved; i++) {     // Gauss-Jordan with pivoting
                int pivot = i;
                for (int r = i + 1; r < 4; r++)
                    if (std::fabs(m[r][i]) > std::fabs(m[pivot][i])) pivot = r;
                if (std::fabs(m[pivot][i]) < 1e-18) { solved = false; break; }
                for (int j = 0; j < 5; j++) std::swap(m[i][j], m[pivot][j]);
                for (int r = 0; r < 4; r++) {
                    if (r == i) continue;
                    double f = m[r][i] / m[i][i];
                    for (int j = i; j < 5; j++) m[r][j] -= f * m[i][j];
                }
            }
            if (!solved) continue;
            double c[3] = {m[0][4] / m[0][0], m[1][4] / m[1][1], m[2][4] / m[2][2]};
            double radius = std::sqrt(std::max(m[3][4] / m[3][3] + c[0] * c[0] + c[1] * c[1] + c[2] * c[2], 0.0));
            // The eye turns about the globe's centre (see gazed).
            const int side = name.find("Left") != std::string::npos ? 0 : name.find("Right") != std::string::npos ? 1 : -1;
            if (side >= 0) {
                eyeCentre[side] = float3{(float) c[0], (float) c[1], (float) c[2]};
                eyeFound[side] = true;
                for (uint32_t v : verts) eyeOf[v] = (int8_t) side;
            }
            if (job.irisRadius > 0 && radius > 0) {     // the person's own iris: so many metres across on this globe
                measured += std::asin(std::min(job.irisRadius / radius, 0.95)) / (M_PI / 4);
                globes++;
            }
            // The cornea's top: the middle of the vertices that stand at least six tenths as far out of the globe as the furthest.
            double most = 0;
            auto out = [&](uint32_t v) {
                double d[3] = {rest[3 * v] - c[0], rest[3 * v + 1] - c[1], rest[3 * v + 2] - c[2]};
                return std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) - radius;
            };
            for (uint32_t v : verts) most = std::max(most, out(v));
            double axis[3] = {0, 0, 0};
            for (uint32_t v : verts) {
                double o = out(v);
                if (o < 0.6 * most) continue;
                for (int d = 0; d < 3; d++) axis[d] += o * (rest[3 * v + d] - c[d]);
            }
            double length = std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
            if (length < 1e-12) continue;
            for (double& a : axis) a /= length;
            // Across the disc: "up" is the head's up made square to the axis, "right" completes the three.
            double up[3] = {-axis[1] * axis[0], 1 - axis[1] * axis[1], -axis[1] * axis[2]};
            length = std::sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
            for (double& u : up) u /= length;
            double right[3] = {up[1] * axis[2] - up[2] * axis[1], up[2] * axis[0] - up[0] * axis[2], up[0] * axis[1] - up[1] * axis[0]};
            for (uint32_t v : verts) {
                double d[3] = {rest[3 * v] - c[0], rest[3 * v + 1] - c[1], rest[3 * v + 2] - c[2]};
                length = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
                double along = (d[0] * axis[0] + d[1] * axis[1] + d[2] * axis[2]) / length;
                double theta = std::acos(std::min(std::max(along, -1.0), 1.0));
                double x = d[0] * right[0] + d[1] * right[1] + d[2] * right[2], y = d[0] * up[0] + d[1] * up[1] + d[2] * up[2];
                double across = std::sqrt(x * x + y * y), rho = std::min(theta / (M_PI / 4), 1.0);
                if (across < 1e-12) { x = 1; y = 0; across = 1; }
                colors[4 * v + 1] = (uint8_t) std::lround(255 * (0.5 + 0.5 * rho * x / across));
                colors[4 * v + 2] = (uint8_t) std::lround(255 * (0.5 + 0.5 * rho * y / across));
                if (bands[v] == 3) {                // on the line between the iris band and the white
                    rimSum += theta / (M_PI / 4);
                    rimCount++;
                }
            }
        }
        if (globes > 0) irisRadius = (float) std::min(std::max(measured / globes, 0.3), 0.95);
        else if (rimCount > 0) irisRadius = (float) std::min(std::max(rimSum / rimCount, 0.3), 0.95);
    }

    // An iris painted from one colour, for avatars that come without a picture of the person's own: a dark
    // pupil, the colour lighter around it and darker towards the edge, fine streaks, then the white.
    static std::vector<uint8_t> paintedIris(int side, const float iris[3], const float white[3]) {
        std::vector<uint8_t> out((size_t) side * side * 4, 255);
        auto smooth = [](double a, double b, double x) { double t = std::min(std::max((x - a) / (b - a), 0.0), 1.0); return t * t * (3 - 2 * t); };
        for (int r = 0; r < side; r++)
            for (int c = 0; c < side; c++) {
                double x = ((c + 0.5) / side * 2 - 1) * 1.3, y = ((r + 0.5) / side * 2 - 1) * 1.3;      // in iris radii
                double rho = std::sqrt(x * x + y * y), phi = std::atan2(y, x);
                double streaks = 1 + 0.07 * std::sin(19 * phi + 4 * rho) + 0.05 * std::sin(43 * phi - 7 * rho);
                double shade = (0.75 + 0.75 * smooth(0.3, 0.6, rho)) * (1 - 0.6 * smooth(0.72, 1.0, rho)) * streaks;
                double pupil = 1 - smooth(0.26, 0.34, rho), outside = smooth(0.96, 1.06, rho);
                for (int k = 0; k < 3; k++) {
                    double v = iris[k] * shade * (1 - pupil) + 0.01 * pupil;
                    v = v * (1 - outside) + white[k] * outside;
                    out[((size_t) r * side + c) * 4 + k] = (uint8_t) std::lround(255 * std::min(std::max(v, 0.0), 1.0));
                }
            }
        return out;
    }

    // The eyelashes and the lids' shadow (tools/export_lashes.py; lashes.txt and lashes.u8 beside the other
    // drawing data, lash.filamat and lidshade.filamat beside the other materials). The lashes are single hairs along the
    // lids' edges, the shadow the template's own shell, both with the template's blendshapes; what is worked out here is where they stand on this
    // avatar: every vertex is a weighted sum of vertices of this avatar's lids and eyeballs plus an offset, the
    // lashes' offsets scaled by the width of this eye. Without the files the avatar is drawn as before.
    void lashes(const std::string& shared, const std::string& materialDir) {
        std::ifstream text(shared + "/lashes.txt");
        std::ifstream lashMat(materialDir + "/lash.filamat"), shadeMat(materialDir + "/lidshade.filamat");
        if (!text || !lashMat || !shadeMat) return;
        size_t n = 0, indexCount = 0, shapes = 0, k = 0;
        lashHairs.clear();
        struct Range { std::string material; size_t offset, count; };
        struct Scale { size_t first, count; int a, b; float apart; };
        std::vector<Range> ranges;
        std::vector<Scale> scales;
        std::string line;
        while (std::getline(text, line)) {
            std::istringstream in(line);
            std::string key;
            in >> key;
            if (key == "mesh") in >> n >> indexCount >> shapes >> k;
            else if (key == "hairs") { Hairs h{0, 0, 0}; in >> h.first >> h.hairs >> h.points; if (h.points > 1) lashHairs.push_back(h); }
            else if (key == "part") { Range r; in >> r.material >> r.offset >> r.count; ranges.push_back(r); }
            else if (key == "scale") { Scale c; in >> c.first >> c.count >> c.a >> c.b >> c.apart; scales.push_back(c); }
        }
        lashData = readFile(shared + "/lashes.u8");
        const size_t offsetsAt = 0, anchorsAt = offsetsAt + n * 12, weightsAt = anchorsAt + n * k * 4, uvsAt = weightsAt + n * k * 4,
                     coloursAt = uvsAt + n * 8, indicesAt = coloursAt + n * 4, deltasAt = indicesAt + indexCount * 4,
                     endAt = deltasAt + shapes * n * 12;
        if (!n || shapes != shapeCount || lashData.size() != endAt)
            throw std::runtime_error("lashes.u8 does not match lashes.txt or the avatar's blendshapes");
        const float* offsets = (const float*) (lashData.data() + offsetsAt);
        const int32_t* anchors = (const int32_t*) (lashData.data() + anchorsAt);
        const float* weights = (const float*) (lashData.data() + weightsAt);
        const float* rest = (const float*) positions.data();
        const size_t drawn = (size_t) job.vertexCount;
        std::vector<float> scale(n, 1.0f);
        for (const Scale& c : scales) {
            if (c.a < 0 || c.b < 0 || (size_t) c.a >= drawn || (size_t) c.b >= drawn || c.apart <= 0) continue;
            float d[3] = {rest[3 * c.a] - rest[3 * c.b], rest[3 * c.a + 1] - rest[3 * c.b + 1], rest[3 * c.a + 2] - rest[3 * c.b + 2]};
            float ratio = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) / c.apart;
            ratio = std::fmin(std::fmax(ratio, 0.7f), 1.4f);
            for (size_t i = c.first; i < c.first + c.count && i < n; i++) scale[i] = ratio;
        }
        lashPositions.assign(n * 3, 0.0f);
        for (size_t i = 0; i < n; i++) {
            for (int d = 0; d < 3; d++) lashPositions[3 * i + d] = scale[i] * offsets[3 * i + d];
            for (size_t j = 0; j < k; j++) {
                int a = anchors[i * k + j];
                if (a < 0 || (size_t) a >= drawn) throw std::runtime_error("lashes.u8 names a vertex this avatar does not have");
                for (int d = 0; d < 3; d++) lashPositions[3 * i + d] += weights[i * k + j] * rest[3 * a + d];
            }
        }

        lashTies = k;
        lashAnchors.assign(anchors, anchors + n * k);
        lashWeights.assign(weights, weights + n * k);
        // The tears along the lower lid, and the tissue behind the gap beside the eyeball, on the shadow's shell once more.
        // Without their materials they are left out.
        shellTriangles.clear();
        if (std::ifstream tearMat(materialDir + "/tear.filamat"); tearMat) {
            for (size_t i = 0, end = ranges.size(); i < end; i++) {
                if (ranges[i].material != "lidshade") continue;
                const uint32_t* index = (const uint32_t*) (lashData.data() + indicesAt) + ranges[i].offset;
                shellTriangles.insert(shellTriangles.end(), index, index + ranges[i].count);
                const size_t offset = ranges[i].offset, count = ranges[i].count;
                ranges.push_back({"tear", offset, count});
                if (std::ifstream(materialDir + "/lidback.filamat")) ranges.push_back({"lidback", offset, count});
            }
            float forward = 0;                          // the sum of where its triangles face: out of the head is +z
            auto at = [&](uint32_t v) { return float3{lashPositions[3 * v], lashPositions[3 * v + 1], lashPositions[3 * v + 2]}; };
            for (size_t i = 0; i + 2 < shellTriangles.size(); i += 3)
                forward += cross(at(shellTriangles[i + 1]) - at(shellTriangles[i]), at(shellTriangles[i + 2]) - at(shellTriangles[i])).z;
            shellSide = forward < 0 ? -1.0f : 1.0f;
        }
        lashFrames.assign(n, quatf{1, 0, 0, 0});
        VertexBuffer* vb = VertexBuffer::Builder().vertexCount((uint32_t) n).bufferCount(5)
                .attribute(VertexAttribute::POSITION, 0, VertexBuffer::AttributeType::FLOAT3)
                .attribute(VertexAttribute::UV0, 1, VertexBuffer::AttributeType::FLOAT2)
                .attribute(VertexAttribute::COLOR, 2, VertexBuffer::AttributeType::UBYTE4).normalized(VertexAttribute::COLOR)
                .attribute(VertexAttribute::CUSTOM0, 3, VertexBuffer::AttributeType::FLOAT3)
                .attribute(VertexAttribute::TANGENTS, 4, VertexBuffer::AttributeType::FLOAT4)
                .build(*engine);
        vb->setBufferAt(*engine, 4, VertexBuffer::BufferDescriptor(lashFrames.data(), n * sizeof(quatf)));
        vb->setBufferAt(*engine, 3, lashDirections(lashPositions.data(), n));
        vb->setBufferAt(*engine, 0, VertexBuffer::BufferDescriptor(lashPositions.data(), lashPositions.size() * sizeof(float)));
        vb->setBufferAt(*engine, 1, VertexBuffer::BufferDescriptor(lashData.data() + uvsAt, n * 8));
        vb->setBufferAt(*engine, 2, VertexBuffer::BufferDescriptor(lashData.data() + coloursAt, n * 4));
        IndexBuffer* ib = IndexBuffer::Builder().indexCount((uint32_t) indexCount).bufferType(IndexBuffer::IndexType::UINT).build(*engine);
        ib->setBuffer(*engine, IndexBuffer::BufferDescriptor(lashData.data() + indicesAt, indexCount * 4));
        lashVertices = vb;
        lashMoves = movesOf((const float*) (lashData.data() + deltasAt), shapes, n);

        std::vector<MaterialInstance*> made;
        for (const Range& r : ranges) {
            const char* name = r.material == "lash" ? "lash" : r.material == "tear" ? "tear" : r.material == "lidback" ? "lidback" : "lidshade";
            if (!packages.count(name)) {
                packages[name] = readFile(materialDir + "/" + name + ".filamat");
                Material* m = Material::Builder().package(packages[name].data(), packages[name].size()).build(*engine);
                if (!m) throw std::runtime_error(std::string("material '") + name + "' was not built for this platform");
                materialList.push_back(m);
                lashMaterials[name] = m;
            }
            MaterialInstance* mi = lashMaterials[name]->createInstance(name);
            if (r.material == "lash") {
                mi->setParameter("baseColor", RgbType::sRGB, float3{0.06f, 0.042f, 0.035f});
            } else if (r.material == "lidback") {
                mi->setParameter("baseColor", RgbType::sRGB, float3{0.62f, 0.36f, 0.33f});
                mi->setParameter("back", 0.004f);
            } else if (r.material == "tear") {
                mi->setParameter("height", 0.55f);
                mi->setParameter("strength", 1.0f);
                mi->setParameter("lift", 0.0015f);
            } else {
                mi->setParameter("upper", 0.42f);
                mi->setParameter("upperReach", 1.5f);
                mi->setParameter("lower", 0.10f);
                mi->setParameter("lowerReach", 0.7f);
                mi->setParameter("lift", 0.0015f);
            }
            made.push_back(mi);
            instances.push_back(mi);
        }
        lashEntity = utils::EntityManager::get().create();
        RenderableManager::Builder rb(ranges.size());
        rb.boundingBox({{0, 0, 0}, {1, 1, 1}}).culling(false).castShadows(false).receiveShadows(false);
        for (size_t i = 0; i < ranges.size(); i++) {
            // The shadow first, the tears and the lashes over it.
            rb.geometry(i, RenderableManager::PrimitiveType::TRIANGLES, vb, ib, ranges[i].offset, ranges[i].count)
              .material(i, made[i]).blendOrder(i, ranges[i].material == "lash" ? 2 : ranges[i].material == "tear" ? 1 : 0);
        }
        rb.build(*engine, lashEntity);
        scene->addEntity(lashEntity);
        hasLashes = true;
    }

    // The person's own hair (the avatar's `hair` lines; hair.filamat beside the other materials). Without the material
    // (resources from before the hair existed) or with `showhair 0` the avatar is drawn bald, as before.
    void hair(const std::string& materialDir) {
        edgesDrawn = true;
        if (job.hair.empty() || !job.showHair) return;
        { std::ifstream f(materialDir + "/hair.filamat", std::ios::binary); if (!f) return; }
        packages["hair"] = readFile(materialDir + "/hair.filamat");
        Material* material = Material::Builder().package(packages["hair"].data(), packages["hair"].size()).build(*engine);
        if (!material) throw std::runtime_error("material 'hair' was not built for this platform");
        materialList.push_back(material);
        // Scanned pieces have a material of their own (hairscan.filamat); without it they are left out.
        Material* scanMaterial = nullptr;
        { std::ifstream f(materialDir + "/hairscan.filamat", std::ios::binary);
          if (f && std::any_of(job.hair.begin(), job.hair.end(), [](const Hair& h) { return h.scanned; })) {
              packages["hairscan"] = readFile(materialDir + "/hairscan.filamat");
              scanMaterial = Material::Builder().package(packages["hairscan"].data(), packages["hairscan"].size()).build(*engine);
              if (!scanMaterial) throw std::runtime_error("material 'hairscan' was not built for this platform");
              materialList.push_back(scanMaterial);
          } }
        const size_t drawn = (size_t) job.vertexCount;
        for (const Hair& h : job.hair) {
            if (h.scanned && !scanMaterial) continue;
            auto piece = std::make_unique<HairPiece>();
            const size_t n = (size_t) h.vertexCount, m = (size_t) h.indexCount;
            auto inFolder = [&](const std::string& name) { return name[0] == '/' ? name : job.dir + "/" + name; };
            piece->data = readFile(inFolder(h.mesh));
            piece->pixels = readFile(inFolder(h.texture));
            if (!n || !m || piece->data.size() != n * 36 + m * 4 || piece->pixels.size() != (size_t) h.texW * h.texH * 4)
                throw std::runtime_error("hair files do not match the job: " + h.mesh);
            const size_t normalsAt = n * 12, uvsAt = n * 24, anchorsAt = n * 32, indicesAt = n * 36;
            const float* positions = (const float*) piece->data.data();
            const int32_t* anchors = (const int32_t*) (piece->data.data() + anchorsAt);
            piece->rest.assign(positions, positions + n * 3);
            piece->quats.resize(n);
            auto* orientation = geometry::SurfaceOrientation::Builder().vertexCount(n)
                    .normals((const float3*) (piece->data.data() + normalsAt)).build();
            orientation->getQuats(piece->quats.data(), n);
            delete orientation;

            VertexBuffer* vb = VertexBuffer::Builder().vertexCount((uint32_t) n).bufferCount(3)
                    .attribute(VertexAttribute::POSITION, 0, VertexBuffer::AttributeType::FLOAT3)
                    .attribute(VertexAttribute::TANGENTS, 1, VertexBuffer::AttributeType::FLOAT4)
                    .attribute(VertexAttribute::UV0, 2, VertexBuffer::AttributeType::FLOAT2)
                    .build(*engine);
            vb->setBufferAt(*engine, 0, VertexBuffer::BufferDescriptor(piece->rest.data(), piece->rest.size() * sizeof(float)));
            vb->setBufferAt(*engine, 1, VertexBuffer::BufferDescriptor(piece->quats.data(), n * sizeof(quatf)));
            vb->setBufferAt(*engine, 2, VertexBuffer::BufferDescriptor(piece->data.data() + uvsAt, n * 8));
            IndexBuffer* ib = IndexBuffer::Builder().indexCount((uint32_t) m).bufferType(IndexBuffer::IndexType::UINT).build(*engine);
            ib->setBuffer(*engine, IndexBuffer::BufferDescriptor(piece->data.data() + indicesAt, m * 4));
            piece->vertices = vb;

            // Which of the piece's vertices each of the avatar's carries along, and so what every shape does to the piece.
            std::vector<std::vector<uint32_t>> tied(drawn);
            for (size_t i = 0; i < n; i++)
                if (anchors[i] >= 0 && (size_t) anchors[i] < drawn) { tied[(size_t) anchors[i]].push_back((uint32_t) i); piece->moving = true; }
            if (piece->moving) {
                piece->moves.resize(avatarMoves.size());
                for (size_t k = 0; k < avatarMoves.size(); k++) {
                    const Moves& from = avatarMoves[k];
                    for (size_t j = 0; j < from.vertex.size(); j++)
                        for (uint32_t i : tied[from.vertex[j]]) {
                            piece->moves[k].vertex.push_back(i);
                            piece->moves[k].by.insert(piece->moves[k].by.end(), from.by.begin() + 3 * j, from.by.begin() + 3 * j + 3);
                        }
                }
            }

            Texture* texture = Texture::Builder().width((uint32_t) h.texW).height((uint32_t) h.texH).levels(0xff)
                    .sampler(Texture::Sampler::SAMPLER_2D).format(Texture::InternalFormat::SRGB8_A8)
                    .usage(Texture::Usage::DEFAULT | Texture::Usage::GEN_MIPMAPPABLE).build(*engine);
            texture->setImage(*engine, 0, Texture::PixelBufferDescriptor(piece->pixels.data(), piece->pixels.size(), Texture::Format::RGBA, Texture::Type::UBYTE));
            texture->generateMipmaps(*engine);
            TextureSampler sampler(TextureSampler::MinFilter::LINEAR_MIPMAP_LINEAR, TextureSampler::MagFilter::LINEAR, TextureSampler::WrapMode::CLAMP_TO_EDGE);
            sampler.setAnisotropy(8);
            MaterialInstance* mi = (h.scanned ? scanMaterial : material)->createInstance("hair");
            mi->setParameter("albedo", texture, sampler);
            const float toe = job.toneName == "pbrNeutral" ? 1.0f : 0.0f;
            const float own = 0.6f;            // the share of a scanned hair's texture shown as filmed (hairscan.mat; skin.mat's HAIR_OWN_LIGHT)
            if (h.scanned) { mi->setParameter("neutralToe", toe); mi->setParameter("solid", 0.95f); piece->look = mi; mi->setParameter("ownLight", own); }
            else mi->setParameter("roughness", 0.62f);
            instances.push_back(mi);

            piece->entity = utils::EntityManager::get().create();
            RenderableManager::Builder(1).boundingBox(reach).culling(false).castShadows(true).receiveShadows(true)
                    .geometry(0, RenderableManager::PrimitiveType::TRIANGLES, vb, ib, 0, m).material(0, mi)
                    .build(*engine, piece->entity);
            scene->addEntity(piece->entity);
            if (h.scanned) {
                // All of the piece once more, after its solid part (a later priority is drawn later), with no depth written.
                MaterialInstance* soft = scanMaterial->createInstance("hair edges");
                soft->setParameter("albedo", texture, sampler);
                soft->setParameter("neutralToe", toe);
                soft->setParameter("solid", 0.03f);
                soft->setParameter("ownLight", own);
                soft->setDepthWrite(false);
                instances.push_back(soft);
                piece->soft = utils::EntityManager::get().create();
                piece->hasSoft = true;
                RenderableManager::Builder(1).boundingBox({{0, 0, 0}, {1, 1, 1}}).culling(false).castShadows(false).receiveShadows(false)
                        .priority(5)
                        .geometry(0, RenderableManager::PrimitiveType::TRIANGLES, vb, ib, 0, m).material(0, soft)
                        .build(*engine, piece->soft);
                scene->addEntity(piece->soft);
            }
            hairPieces.push_back(std::move(piece));
        }
    }

    // ---- the body (body.h; Renderer::setBodyWeights) -----------------------------------------------------------------
    // A mesh of its own, bent by the graphics chip (Filament's skinning): its bones' places are handed over when the
    // weights change. The head's meshes, which reach down over the shoulders, go with the chest as a whole.
    std::unique_ptr<Body> body;
    std::unique_ptr<BodyMover> mover;
    float followed[4] = {0, 0, 0, 0};          // where on the ground the camera looks, and the room it leaves above him
    utils::Entity bodyEntity, groundEntity;
    // The clothes' folds (Body::shapes) are worked out here and handed over as the clothes' own points: added up by the graphics chip, all 32 at
    // every corner in every picture, they took four fifths of a phone's time for corners (24 Dec 2026).
    VertexBuffer* bodyVertices = nullptr;
    std::vector<float3> clothNormals;            // of the clothes' points, without folds
    std::vector<quatf> clothFrames;
    std::vector<float> clothFolds;

    void foldBody(const std::vector<float>& folds) {
        const size_t n = clothNormals.size();
        if (!n || !bodyVertices) return;
        // He is never quite still while he breathes; a change that moves no cloth by a tenth of a millimetre waits for the next.
        if (clothFolds.size() == folds.size()) {
            float most = 0;
            for (size_t k = 0; k < folds.size(); k++) most = std::fmax(most, std::fabs(folds[k] - clothFolds[k]));
            if (most < 0.0015f) return;
        }
        clothFolds = folds;
        const Body& b = *body;
        auto* points = new std::vector<float3>(b.points.begin(), b.points.begin() + n);
        std::vector<float3> facing(clothNormals);
        for (size_t k = 0; k < folds.size() && k < b.shapes.size(); k++) {
            const float w = folds[k], by = w * b.foldMost / 32767.0f, turn = w / 32767.0f;
            if (std::fabs(w) < 1e-4f) continue;
            const int16_t* from = b.folds.data() + k * b.foldPoints * 6;
            float* p = &(*points)[0].x;
            float* f = &facing[0].x;
            const float* rest = &clothNormals[0].x;
            for (size_t i = 0; i < n; i++, from += 6, p += 3, f += 3, rest += 3)
                for (int c = 0; c < 3; c++) { p[c] += by * from[c]; f[c] += turn * from[3 + c] - w * rest[c]; }
        }
        auto* frames = new std::vector<quatf>(n);
        for (size_t i = 0; i < n; i++) {
            // The frame turned the shortest way from the old normal to the new one.
            const float3 a = clothNormals[i], c = facing[i];
            const float3 across = cross(a, c);
            quatf turn{std::sqrt(std::max(dot(a, a) * dot(c, c), 1e-12f)) + dot(a, c), across.x, across.y, across.z};
            const float size = std::sqrt(dot(across, across) + turn.w * turn.w);
            quatf q = size > 1e-6f ? (turn / size) * clothFrames[i] : clothFrames[i];
            (*frames)[i] = (q.w < 0) == (clothFrames[i].w < 0) ? q : -q;         // (its sign says which way round the picture lies)
        }
        bodyVertices->setBufferAt(*engine, 0, VertexBuffer::BufferDescriptor(points->data(), n * sizeof(float3), [](void*, size_t, void* user) { delete (std::vector<float3>*) user; }, points));
        bodyVertices->setBufferAt(*engine, 1, VertexBuffer::BufferDescriptor(frames->data(), n * sizeof(quatf), [](void*, size_t, void* user) { delete (std::vector<quatf>*) user; }, frames));
    }
    std::vector<quatf> bodyFrames;
    std::vector<float> bodyWeights;
    float3 stood{0};                        // where the hips are over the ground, from the middle
    Body::Placed chest;                     // how the chest, and so the head, stands now
    float highest = 0;                      // the top of the head with its hair, at rest

    // Before the head's own vertices are used for anything: the skin under the shirt is moved (Body::fit).
    void readBody() {
        if (job.bodyDir.empty() || !std::ifstream(job.bodyDir + "/body.txt") || !std::ifstream(job.materials + "/body.filamat")) return;
        auto made = std::make_unique<Body>();
        made->read(job.bodyDir);
        const uint32_t* index = (const uint32_t*) indices.data();
        const float3* p = (const float3*) positions.data();
        std::vector<uint32_t> skin;
        double eyes = 0; size_t count = 0;
        for (const Part& part : job.parts)
            for (size_t i = part.offset; i < part.offset + part.count && i < indices.size() / 4; i++) {
                if (part.material == "skin") skin.push_back(index[i]);
                else if (part.material == "eye") { eyes += p[index[i]].y; count++; }
            }
        if (!count) return;
        made->fit((float3*) positions.data(), (const float3*) normals.data(), (size_t) job.vertexCount, skin, (float) (eyes / (double) count));
        body = std::move(made);
        mover = std::make_unique<BodyMover>(*body, job.bodyDir);
        bodyWeights.assign(body->controls.size(), 0.0f);
    }

    // The usual colour of this person's skin, linear: what the hands are to look like. pictures: each skin part's texture.
    // Over the whole head, not the neck alone, which is redder than the face in the avatars; and a little paler than
    // that: a face has more blood under its skin than the back of a hand.
    float3 skinColour(const std::map<const Part*, const std::vector<uint8_t>*>& pictures) const {
        const uint32_t* index = (const uint32_t*) indices.data();
        const float* uv = (const float*) uvs.data();
        std::vector<float> found[3];
        for (const auto& [part, picture] : pictures)
            for (size_t i = part->offset; i < part->offset + part->count; i++) {
                const uint32_t v = index[i];
                const int x = std::min(std::max((int) (uv[2 * v] * part->texW), 0), part->texW - 1);
                const int y = std::min(std::max((int) ((1 - uv[2 * v + 1]) * part->texH), 0), part->texH - 1);
                const uint8_t* at = picture->data() + ((size_t) y * part->texW + x) * 4;
                if (at[3] < 250) continue;                       // hair painted on the skin
                for (int c = 0; c < 3; c++) found[c].push_back(at[c] / 255.0f);
            }
        if (found[0].size() < 20) return float3{-1};
        float3 middle;
        for (int c = 0; c < 3; c++) {
            std::nth_element(found[c].begin(), found[c].begin() + (long) found[c].size() / 2, found[c].end());
            middle[c] = found[c][found[c].size() / 2];
        }
        const float3 linear = Color::toLinear<ACCURATE>(sRGBColor(middle));
        return mix(linear, float3{dot(linear, float3{0.2126f, 0.7152f, 0.0722f})}, 0.12f);
    }

    // The body's pictures: packed for the graphics chip (.ktx2, unpacked side by side), or as they are (.rgba).
    std::map<std::string, std::vector<uint8_t>> bodyPictures;
    std::map<std::string, Texture*> loadBodyPictures(const std::vector<std::tuple<std::string, uint32_t, bool>>& wanted) {
        struct Loading { std::unique_ptr<ktxreader::Ktx2Reader> reader; ktxreader::Ktx2Reader::Async* async = nullptr; std::thread thread; bool good = false; };
        std::map<std::string, Loading> packed;
        std::map<std::string, Texture*> out;
        for (const auto& [name, side, colour] : wanted) {
            std::vector<uint8_t>& data = bodyPictures[name] = readFile(job.bodyDir + "/" + name);
            if (name.size() > 5 && name.substr(name.size() - 5) == ".ktx2") {
                Loading& l = packed[name];
                l.reader = std::make_unique<ktxreader::Ktx2Reader>(*engine, true);
                using Format = Texture::InternalFormat;
                for (Format f : colour ? std::vector<Format>{Format::SRGB8_ALPHA8_ASTC_4x4, Format::SRGB_ALPHA_BPTC_UNORM, Format::SRGB8_A8}
                                       : std::vector<Format>{Format::RGBA_ASTC_4x4, Format::RGBA_BPTC_UNORM, Format::RGBA8}) l.reader->requestFormat(f);
                l.async = l.reader->asyncCreate(data.data(), data.size(), colour ? ktxreader::Ktx2Reader::TransferFunction::sRGB : ktxreader::Ktx2Reader::TransferFunction::LINEAR);
                if (l.async) l.thread = std::thread([&l] { l.good = l.async->doTranscoding() == ktxreader::Ktx2Reader::Result::SUCCESS; });
                continue;
            }
            if (data.size() != (size_t) side * side * 4) throw std::runtime_error("the body's pictures do not match body.txt");
            Texture* t = Texture::Builder().width(side).height(side).levels(0xff).sampler(Texture::Sampler::SAMPLER_2D)
                    .format(colour ? Texture::InternalFormat::SRGB8_A8 : Texture::InternalFormat::RGBA8)
                    .usage(Texture::Usage::DEFAULT | Texture::Usage::GEN_MIPMAPPABLE).build(*engine);
            t->setImage(*engine, 0, Texture::PixelBufferDescriptor(data.data(), data.size(), Texture::Format::RGBA, Texture::Type::UBYTE));
            t->generateMipmaps(*engine);
            out[name] = t;
        }
        bool good = true;
        for (auto& entry : packed) { if (entry.second.thread.joinable()) entry.second.thread.join(); good = good && entry.second.good; }
        for (auto& [name, l] : packed) {
            if (!l.async) continue;
            if (l.good) l.async->uploadImages();
            out[name] = l.async->getTexture();
            l.reader->asyncDestroy(&l.async);
        }
        if (!good) throw std::runtime_error("the body's pictures could not be read");
        return out;
    }

    void buildBody(const float3& tone) {
        if (!body) return;
        auto material = [&](const char* name) {
            packages[name] = readFile(job.materials + "/" + name + ".filamat");
            Material* m = Material::Builder().package(packages[name].data(), packages[name].size()).build(*engine);
            if (!m) throw std::runtime_error(std::string("material '") + name + "' was not built for this platform");
            materialList.push_back(m);
            return m;
        };
        Body& b = *body;
        const size_t n = b.points.size();
        bodyFrames.resize(n);
        auto* orientation = geometry::SurfaceOrientation::Builder().vertexCount(n).normals(b.normals.data()).uvs((const float2*) b.uvs.data())
                .positions(b.points.data()).triangleCount(b.indices.size() / 3).triangles((const uint3*) b.indices.data()).build();
        orientation->getQuats(bodyFrames.data(), n);
        delete orientation;
        VertexBuffer* vb = VertexBuffer::Builder().vertexCount((uint32_t) n).bufferCount(6)
                .attribute(VertexAttribute::POSITION, 0, VertexBuffer::AttributeType::FLOAT3)
                .attribute(VertexAttribute::TANGENTS, 1, VertexBuffer::AttributeType::FLOAT4)
                .attribute(VertexAttribute::UV0, 2, VertexBuffer::AttributeType::FLOAT2)
                .attribute(VertexAttribute::BONE_INDICES, 3, VertexBuffer::AttributeType::USHORT4)
                .attribute(VertexAttribute::BONE_WEIGHTS, 4, VertexBuffer::AttributeType::FLOAT4)
                .attribute(VertexAttribute::COLOR, 5, VertexBuffer::AttributeType::UBYTE4).normalized(VertexAttribute::COLOR)
                .build(*engine);
        vb->setBufferAt(*engine, 0, VertexBuffer::BufferDescriptor(b.points.data(), n * 12));
        vb->setBufferAt(*engine, 1, VertexBuffer::BufferDescriptor(bodyFrames.data(), n * sizeof(quatf)));
        vb->setBufferAt(*engine, 2, VertexBuffer::BufferDescriptor(b.uvs.data(), n * 8));
        vb->setBufferAt(*engine, 3, VertexBuffer::BufferDescriptor(b.boneOf.data(), n * 8));
        vb->setBufferAt(*engine, 4, VertexBuffer::BufferDescriptor(b.weightOf.data(), n * 16));
        vb->setBufferAt(*engine, 5, VertexBuffer::BufferDescriptor(b.open.data(), n * 4));
        IndexBuffer* ib = IndexBuffer::Builder().indexCount((uint32_t) b.indices.size()).bufferType(IndexBuffer::IndexType::UINT).build(*engine);
        ib->setBuffer(*engine, IndexBuffer::BufferDescriptor(b.indices.data(), b.indices.size() * 4));
        const auto pictures = loadBodyPictures({{b.colourFile, b.pictureSide, true}, {b.bumpFile, b.pictureSide, false},
                                                {b.weaveFiles[0], b.weaveSide, false}, {b.weaveFiles[1], b.weaveSide, false}});
        MaterialInstance* mi = material("body")->createInstance("body");
        TextureSampler sampler(TextureSampler::MinFilter::LINEAR_MIPMAP_LINEAR, TextureSampler::MagFilter::LINEAR, TextureSampler::WrapMode::REPEAT);
        sampler.setAnisotropy(8);
        mi->setParameter("albedo", pictures.at(b.colourFile), sampler);
        mi->setParameter("bumps", pictures.at(b.bumpFile), sampler);
        mi->setParameter("jersey", pictures.at(b.weaveFiles[0]), sampler);
        mi->setParameter("twill", pictures.at(b.weaveFiles[1]), sampler);
        mi->setParameter("times", float2{b.weaveTimes[0], b.weaveTimes[1]});
        const float3 usual = Color::toLinear<ACCURATE>(sRGBColor(b.skin));
        mi->setParameter("skinGain", tone.x < 0 ? float3{1} : clamp(tone / usual, float3{0.05f}, float3{2.5f}));
        instances.push_back(mi);
        const std::vector<RenderableManager::Bone> still(b.bones.size());
        bodyEntity = utils::EntityManager::get().create();
        // The clothes' folds, moved in as the joints bend (foldBody).
        bodyVertices = vb;
        clothNormals.assign(b.normals.begin(), b.normals.begin() + (b.shapes.empty() ? 0 : std::min(b.foldPoints, n)));
        clothFrames.assign(bodyFrames.begin(), bodyFrames.begin() + clothNormals.size());
        clothFolds.clear();
        RenderableManager::Builder shape(1);
        shape.boundingBox(bodyReach()).culling(false).castShadows(true).receiveShadows(true)
                .skinning(still.size(), still.data())
                .geometry(0, RenderableManager::PrimitiveType::TRIANGLES, vb, ib, 0, b.indices.size()).material(0, mi)
                .build(*engine, bodyEntity);
        scene->addEntity(bodyEntity);

        // The ground, where the feet are in the picture. A place has a floor of its own.
        if (job.shot == "whole" && job.place.empty() && std::ifstream(job.materials + "/ground.filamat")) {
            constexpr float SIDE = 1.5f;
            const float y = b.ground - 0.001f;
            static const uint16_t corners[6] = {0, 1, 2, 2, 1, 3};
            auto* plane = new std::vector<float>{-SIDE, y, SIDE, -SIDE, SIDE, SIDE, y, SIDE, SIDE, SIDE, -SIDE, y, -SIDE, -SIDE, -SIDE, SIDE, y, -SIDE, SIDE, -SIDE};
            VertexBuffer* gv = VertexBuffer::Builder().vertexCount(4).bufferCount(1)
                    .attribute(VertexAttribute::POSITION, 0, VertexBuffer::AttributeType::FLOAT3, 0, 20)
                    .attribute(VertexAttribute::UV0, 0, VertexBuffer::AttributeType::FLOAT2, 12, 20).build(*engine);
            gv->setBufferAt(*engine, 0, VertexBuffer::BufferDescriptor(plane->data(), plane->size() * 4, [](void*, size_t, void* user) { delete (std::vector<float>*) user; }, plane));
            IndexBuffer* gi = IndexBuffer::Builder().indexCount(6).bufferType(IndexBuffer::IndexType::USHORT).build(*engine);
            gi->setBuffer(*engine, IndexBuffer::BufferDescriptor(corners, sizeof corners));
            MaterialInstance* look = material("ground")->createInstance("ground");
            look->setParameter("strength", 0.6f);
            instances.push_back(look);
            groundEntity = utils::EntityManager::get().create();
            RenderableManager::Builder(1).boundingBox({{0, y, 0}, {SIDE, 0.01f, SIDE}}).culling(false).castShadows(false).receiveShadows(true)
                    .geometry(0, RenderableManager::PrimitiveType::TRIANGLES, gv, gi, 0, 6).material(0, look).build(*engine, groundEntity);
            scene->addEntity(groundEntity);
        }
        // The head's meshes go with the chest.
        for (utils::Entity e : headEntities()) engine->getTransformManager().create(e);
    }

    // ---- the place he stands in (Job::place) --------------------------------------------------------------------------
    // Its light is in its pictures (tools/places.py bakes them): how bright each point is, and which share of that is the
    // key light's own, which his shadow takes away (materials/place.mat). So a room costs a few triangles and one lookup a
    // pixel, and looks as Blender drew it.
    std::vector<utils::Entity> placePieces;
    std::vector<MaterialInstance*> placeLooks, floorLooks;
    std::vector<uint8_t> placeMesh;
    float placeRoom[5] = {0, 0, 0, 0, 0};           // where the camera may stand: x from, to, z from, to, up to (over the floor)
    float lightSize = 0.02f;                        // the key light's radius over its distance: how fast a shadow grows soft
    float placeGround = 0;                          // the floor's height in the avatar's axes
    float ownKey = 0, ownRoom = 0, ownSoftness = 0;                  // the light the pictures were made with
    float3 ownColor{1};
    Texture* placeMirror = nullptr;                 // the room as its shining things show it

    // The shine of what a place is made of (materials/place.mat): `<place>_shine.ktx` and each picture's surface maps.
    struct Shine { bool on = false, box = false; float3 key{0}, low{0}, high{0}; std::vector<float4> lamps; };

    // The light on him where he stands (tools/bake_probes.py): the light from all round, kept for points over the ground at
    // two heights, and how much of the key light reaches where. Without them in the .place file he is lit as in the
    // middle everywhere.
    struct Probes {
        int side = 0, heights = 0, keySide = 0, keyLevels = 0;
        float reach = 1, from = 0, to = 1, keyFrom = 0, keyTo = 1;
        bool lamp = false;                          // the key light is a lamp in the place, at `at`, not the sun
        float3 at{0};
        std::vector<float> light;                   // [z][height][x][9][3], as IndirectLight takes an irradiance
        std::vector<uint8_t> seen;                  // [z][height][x]

        // The light from all round over the point: his whole body has one, the upper of the two heights (the face's) the most.
        void around(float x, float z, float3 sh[9]) const {
            for (int k = 0; k < 9; k++) sh[k] = float3{0};
            const float u = std::clamp((x / reach + 1) * 0.5f, 0.0f, 1.0f) * float(side - 1), v = std::clamp((z / reach + 1) * 0.5f, 0.0f, 1.0f) * float(side - 1);
            const int i = std::min(int(u), side - 2), j = std::min(int(v), side - 2);
            for (int h = 0; h < heights; h++) {
                const float share = heights == 1 ? 1.0f : h == heights - 1 ? 0.65f : 0.35f / float(heights - 1);
                for (int c = 0; c < 4; c++) {
                    const float w = share * (c & 1 ? u - float(i) : 1 - (u - float(i))) * (c & 2 ? v - float(j) : 1 - (v - float(j)));
                    const float* p = light.data() + (((j + (c >> 1)) * heights + h) * side + i + (c & 1)) * 27;
                    for (int k = 0; k < 9; k++) sh[k] += w * float3{p[3 * k], p[3 * k + 1], p[3 * k + 2]};
                }
            }
        }

        // How much of the key light falls on him there, 0..1: over his breadth and height, the face and chest counting most.
        float key(float x, float z) const {
            const float step = 2 * reach / float(keySide - 1);
            float sum = 0, all = 0;
            for (int j = 0; j < keySide; j++) {
                const float dz = -reach + float(j) * step - z;
                if (std::fabs(dz) > 0.4f) continue;
                for (int i = 0; i < keySide; i++) {
                    const float dx = -reach + float(i) * step - x;
                    if (std::fabs(dx) > 0.4f) continue;
                    const float near = std::exp(-(dx * dx + dz * dz) / (2 * 0.15f * 0.15f));
                    for (int h = 0; h < keyLevels; h++) {
                        const float y = keyFrom + (keyTo - keyFrom) * float(h) / float(std::max(keyLevels - 1, 1)), up = (y - 1.45f) / 0.5f, w = near * std::exp(-up * up);
                        sum += w * float(seen[size_t((j * keyLevels + h) * keySide + i)]) / 255.0f;
                        all += w;
                    }
                }
            }
            return all > 0 ? sum / all : 1;
        }
    } probes;
    float3 keyMade{0};                              // the scene's key light's direction, as the probes were made with
    float3 litAt{1e9f};                             // where he stood when his light was last worked out
    float litKey = 1;                               // how much of the key light he has there
    float3 litDir{0, -1, 0};                        // and the way it comes

    void readProbes(const std::vector<std::string>& lines) {
        Probes p;
        for (const std::string& line : lines) {
            std::istringstream in(line);
            std::string key;
            in >> key;
            if (key == "probes") in >> p.side >> p.heights >> p.reach >> p.from >> p.to;
            else if (key == "keyseen") in >> p.keySide >> p.keyLevels >> p.keyFrom >> p.keyTo;
            else if (key == "keyat") p.lamp = bool(in >> p.at.x >> p.at.y >> p.at.z);
        }
        if (!job.probes || p.side < 2 || p.heights < 1 || p.keySide < 2 || p.keyLevels < 1 || !(p.reach > 0)) return;
        if (!std::ifstream(job.place + "_probes.bin")) { std::cerr << "no " << job.place << "_probes.bin: lit as in the middle everywhere\n"; return; }
        const std::vector<uint8_t> file = readFile(job.place + "_probes.bin");
        const size_t numbers = size_t(p.side) * p.side * p.heights * 27, points = size_t(p.keySide) * p.keySide * p.keyLevels;
        if (file.size() != numbers * 4 + points) throw std::runtime_error("the place's light does not match " + job.place + ".place");
        p.light.resize(numbers);
        std::memcpy(p.light.data(), file.data(), numbers * 4);
        p.seen.assign(file.begin() + long(numbers * 4), file.end());
        probes = std::move(p);
        if (!job.lights.empty()) keyMade = normalize(float3{job.lights[0].dir[0], job.lights[0].dir[1], job.lights[0].dir[2]});
    }

    // His light, for where he stands now: again when he has moved, or the light panel changed (`again`).
    void lightHim(bool again = false) {
        if (probes.light.empty() || !indirect) return;
        if (!again && std::fabs(stood.x - litAt.x) + std::fabs(stood.z - litAt.z) < 0.01f) return;
        litAt = stood;
        float3 here[9];
        probes.around(stood.x, stood.z, here);
        // The reflections are the middle's, as bright as the light here is beside it.
        const float3 weigh{0.2126f, 0.7152f, 0.0722f};
        const float times = std::max(dot(here[0], weigh) / std::max(dot(iblMiddle, weigh), 1e-5f), 1e-3f);
        for (float3& v : here) v /= times;
        IndirectLight* now = IndirectLight::Builder().reflections(iblTexture).irradiance(3, here).intensity(job.iblIntensity * times)
                .rotation(mat3f::rotation(job.iblRotation * (float) M_PI / 180.0f, float3{0, 1, 0})).build(*engine);
        scene->setIndirectLight(now);
        engine->destroy(indirect);
        indirect = now;
        if (lightEntities.empty() || job.lights.empty()) return;
        // The key light: as much of it as reaches him; a lamp's from where it hangs, stronger the nearer he is. Turned by hand
        // to another side it is no longer the one the probes know, and is the same everywhere.
        const Light& key = job.lights[0];
        litDir = normalize(float3{key.dir[0], key.dir[1], key.dir[2]});
        litKey = 1;
        if (dot(litDir, keyMade) > 0.9999f) {
            litKey = probes.key(stood.x, stood.z);
            if (probes.lamp) {
                const float3 middle = float3{0, 1.3f, 0} - probes.at, to = float3{stood.x, 1.3f, stood.z} - probes.at;
                const float far = std::max(length(to), 0.8f);
                litKey *= dot(middle, middle) / (far * far);
                litDir = normalize(to);
            }
        }
        auto& lights = engine->getLightManager();
        const auto i = lights.getInstance(lightEntities[0]);
        lights.setDirection(i, litDir);
        lights.setIntensity(i, key.intensity * litKey);
        if (probes.lamp)
            for (MaterialInstance* mi : placeLooks)
                if (mi->getMaterial()->hasParameter("toLight")) {
                    mi->setParameter("toLight", -litDir);
                    const bool asMade = dot(normalize(float3{key.dir[0], key.dir[1], key.dir[2]}), keyMade) > 0.9999f;
                    mi->setParameter("lampAt", float4{probes.at + float3{0, placeGround, 0}, asMade ? 1.0f : 0.0f});
                }
    }

    void buildPlace() {
        std::ifstream about(job.place + ".place");
        if (!about) throw std::runtime_error("the place's files are missing: " + job.place + ".place");
        struct Piece { std::string picture, kind; size_t start, count; };
        std::vector<Piece> pieces;
        float range = 1;
        size_t vertices = 0, corners = 0;
        std::vector<std::string> lightLines;
        Shine shine;
        for (std::string line; std::getline(about, line);) {
            std::istringstream in(line);
            std::string key;
            in >> key;
            if (key == "range") in >> range;
            else if (key == "room") for (float& v : placeRoom) in >> v;
            else if (key == "light") in >> lightSize;
            else if (key == "made") { float3 c; if (in >> ownRoom >> ownKey >> c.x >> c.y >> c.z >> ownSoftness) ownColor = Color::toLinear<ACCURATE>(sRGBColor(c)); }
            else if (key == "probes" || key == "keyseen" || key == "keyat") lightLines.push_back(line);
            else if (key == "shine") {
                shine.on = bool(in >> shine.key.x >> shine.key.y >> shine.key.z);
                shine.box = bool(in >> shine.low.x >> shine.low.y >> shine.low.z >> shine.high.x >> shine.high.y >> shine.high.z);
            }
            else if (key == "lamp") {
                float4 at, much, way;
                if (in >> at.x >> at.y >> at.z >> at.w >> much.x >> much.y >> much.z >> way.x >> way.y >> way.z >> much.w >> way.w && shine.lamps.size() < 36) shine.lamps.insert(shine.lamps.end(), {at, much, way});
            }
            else if (key == "mesh") in >> vertices >> corners;
            else if (key == "piece") { Piece p; if (in >> p.picture >> p.kind >> p.start >> p.count && p.count) pieces.push_back(p); }
        }
        constexpr size_t STRIDE = 28;
        placeMesh = readFile(job.place + "_mesh.bin");
        if (pieces.empty() || placeMesh.size() != vertices * STRIDE + corners * 4) throw std::runtime_error("the place's mesh does not match " + job.place + ".place");

        // The pictures: unpacked for this graphics chip side by side, they take most of the loading time.
        // With them, for what shines, its surface maps: numbers, not colours.
        struct Loading { std::vector<uint8_t> file; std::unique_ptr<ktxreader::Ktx2Reader> reader; ktxreader::Ktx2Reader::Async* async = nullptr; std::thread thread; bool good = false, numbers = false; };
        std::map<std::string, Loading> pictures;
        for (const Piece& p : pieces) pictures[p.picture];
        shine.on = shine.on && job.shine && std::ifstream(job.place + "_shine.ktx");
        auto shines = [&](const Piece& p) { return shine.on && p.picture != "dome" && p.kind != "leaf"; };
        for (const Piece& p : pieces) if (shines(p)) pictures[p.picture + "_surface"].numbers = pictures[p.picture + "_cover"].numbers = true;
        for (auto& [name, l] : pictures) {
            l.file = readFile(job.place + "_" + name + ".ktx2");
            l.reader = std::make_unique<ktxreader::Ktx2Reader>(*engine, true);
            if (l.numbers) for (auto format : {Texture::InternalFormat::RGBA_ASTC_4x4, Texture::InternalFormat::RGBA_BPTC_UNORM, Texture::InternalFormat::RGBA8}) l.reader->requestFormat(format);
            else for (auto format : {Texture::InternalFormat::SRGB8_ALPHA8_ASTC_4x4, Texture::InternalFormat::SRGB_ALPHA_BPTC_UNORM, Texture::InternalFormat::SRGB8_A8}) l.reader->requestFormat(format);
            l.async = l.reader->asyncCreate(l.file.data(), l.file.size(), l.numbers ? ktxreader::Ktx2Reader::TransferFunction::LINEAR : ktxreader::Ktx2Reader::TransferFunction::sRGB);
        }
        for (auto& entry : pictures) { Loading* l = &entry.second; if (l->async) l->thread = std::thread([l] { l->good = l->async->doTranscoding() == ktxreader::Ktx2Reader::Result::SUCCESS; }); }
        bool good = true;
        for (auto& entry : pictures) { if (entry.second.thread.joinable()) entry.second.thread.join(); good = good && entry.second.good; }
        std::map<std::string, Texture*> textures;
        for (auto& [name, l] : pictures) {
            if (!l.async) continue;
            if (l.good) l.async->uploadImages();
            textures[name] = l.async->getTexture();
            l.reader->asyncDestroy(&l.async);
        }
        if (!good) throw std::runtime_error("the place's pictures could not be read: " + job.place);
        // (a room without surface maps, and the sky round it, are handed something all the same)
        Texture* nothing = textures.begin()->second;
        const std::vector<uint8_t> mirrorFile = readFile(shine.on ? job.place + "_shine.ktx" : job.ibl);
        placeMirror = ktxreader::Ktx1Reader::createTexture(engine, new image::Ktx1Bundle(mirrorFile.data(), (uint32_t) mirrorFile.size()), false);

        auto material = [&](const char* name) {
            packages[name] = readFile(job.materials + "/" + name + ".filamat");
            Material* m = Material::Builder().package(packages[name].data(), packages[name].size()).build(*engine);
            if (!m) throw std::runtime_error(std::string("material '") + name + "' was not built for this platform");
            materialList.push_back(m);
            return m;
        };
        Material* solid = material("place");
        Material* leaf = material("placeleaf");
        VertexBuffer* vb = VertexBuffer::Builder().vertexCount((uint32_t) vertices).bufferCount(1)
                .attribute(VertexAttribute::POSITION, 0, VertexBuffer::AttributeType::FLOAT3, 0, STRIDE)
                .attribute(VertexAttribute::UV0, 0, VertexBuffer::AttributeType::FLOAT2, 12, STRIDE)
                .attribute(VertexAttribute::TANGENTS, 0, VertexBuffer::AttributeType::SHORT4, 20, STRIDE).normalized(VertexAttribute::TANGENTS)
                .build(*engine);
        vb->setBufferAt(*engine, 0, VertexBuffer::BufferDescriptor(placeMesh.data(), vertices * STRIDE));
        IndexBuffer* ib = IndexBuffer::Builder().indexCount((uint32_t) corners).bufferType(IndexBuffer::IndexType::UINT).build(*engine);
        TextureSampler sampler(TextureSampler::MinFilter::LINEAR_MIPMAP_LINEAR, TextureSampler::MagFilter::LINEAR);
        sampler.setAnisotropy(8);
        const auto* at = (const uint8_t*) placeMesh.data();
        const auto* index = (const uint32_t*) (placeMesh.data() + vertices * STRIDE);
        placeGround = body ? body->ground : -1.66f;             // without a body: as high as most stand
        if (mover) {
            std::vector<uint32_t> floorOf, thingsOf;
            for (const Piece& p : pieces)
                if (p.picture != "dome" && p.start + p.count <= corners) { auto& to = p.kind == "floor" ? floorOf : thingsOf; to.insert(to.end(), index + p.start, index + p.start + p.count); }
            const std::function<void(const std::vector<uint32_t>&, size_t, float*)> corner = [&](const std::vector<uint32_t>& of, size_t i, float* p) {
                if (of[i] >= vertices) throw std::runtime_error("the place's mesh is broken: " + job.place);
                std::memcpy(p, at + (size_t) of[i] * STRIDE, 12);
            };
            const std::function<void(size_t, float*)> floorCorner = [&](size_t i, float* p) { corner(floorOf, i, p); }, thingCorner = [&](size_t i, float* p) { corner(thingsOf, i, p); };
            mover->ground = Ground(floorOf.size(), floorCorner, thingsOf.size(), thingCorner);
        }
        auto& transforms = engine->getTransformManager();
        Box ground;
        for (const Piece& p : pieces) {
            if (p.start + p.count > corners) throw std::runtime_error("the place's mesh does not match " + job.place + ".place");
            float3 lo{1e9f}, hi{-1e9f};
            for (size_t i = p.start; i < p.start + p.count; i++) {
                if (index[i] >= vertices) throw std::runtime_error("the place's mesh is broken: " + job.place);
                float3 v;
                std::memcpy(&v, at + (size_t) index[i] * STRIDE, 12);
                lo = min(lo, v); hi = max(hi, v);
            }
            const bool isLeaf = p.kind == "leaf", isFloor = p.kind == "floor", isDome = p.picture == "dome";
            // In blocks, so that what is not in the picture is not worked on: most of a phone's time for a room went into its triangles.
            struct Block { size_t start, count; float3 lo{1e9f}, hi{-1e9f}; };
            std::vector<Block> blocks;
            if (isFloor || p.count < 6000) blocks.push_back({p.start, p.count, lo, hi});
            else {
                const float side = isDome ? std::max({hi.x - lo.x, hi.y - lo.y, hi.z - lo.z}) / 4 : 1.8f;
                std::map<std::array<int, 3>, std::vector<uint32_t>> cells;
                for (size_t i = p.start; i + 2 < p.start + p.count; i += 3) {
                    float3 c[3];
                    for (int k = 0; k < 3; k++) std::memcpy(&c[k], at + (size_t) index[i + k] * STRIDE, 12);
                    const float3 m = (c[0] + c[1] + c[2]) / 3.0f - lo;
                    auto& cell = cells[{int(m.x / side), int(m.y / side), int(m.z / side)}];
                    cell.insert(cell.end(), index + i, index + i + 3);
                }
                size_t to = p.start;
                auto* all = (uint32_t*) (placeMesh.data() + vertices * STRIDE);
                for (const auto& entry : cells) {
                    const std::vector<uint32_t>& cell = entry.second;
                    if (blocks.empty() || blocks.back().count > 3000) blocks.push_back({to, 0});       // (a few triangles do not make a block)
                    Block& b = blocks.back();
                    for (uint32_t k : cell) { float3 v; std::memcpy(&v, at + (size_t) k * STRIDE, 12); b.lo = min(b.lo, v); b.hi = max(b.hi, v); }
                    std::copy(cell.begin(), cell.end(), all + to);
                    to += cell.size();
                    b.count += cell.size();
                }
            }
            MaterialInstance* mi = (isLeaf ? leaf : solid)->createInstance(p.picture.c_str());
            mi->setParameter("picture", textures[p.picture], sampler);
            mi->setParameter("range", range);
            mi->setParameter("room", 1.0f);
            if (!isLeaf) {
                mi->setParameter("key", float3{1});
                mi->setParameter("isGround", isFloor ? 1.0f : 0.0f);
                const float4 none[4] = {float4{0, 0, 1, 0}, float4{0, 0, 1, 0}, float4{0, 0, 1, 0}, float4{0, 0, 1, 0}};
                mi->setParameter("feet", none, 4);
                mi->setParameter("rods", 0);
                mi->setParameter("lightSize", lightSize);
                const float3 up{0, placeGround, 0};
                mi->setParameter("shines", shines(p) ? 1.0f : 0.0f);
                mi->setParameter("surface", shines(p) ? textures[p.picture + "_surface"] : nothing, sampler);
                mi->setParameter("cover", shines(p) ? textures[p.picture + "_cover"] : nothing, sampler);
                mi->setParameter("mirror", placeMirror, TextureSampler(TextureSampler::MinFilter::LINEAR_MIPMAP_LINEAR, TextureSampler::MagFilter::LINEAR));
                mi->setParameter("mirrorLevels", (float) placeMirror->getLevels() - 1.0f);
                mi->setParameter("boxLow", shine.box ? shine.low + up : float3{0});
                mi->setParameter("boxHigh", shine.box ? shine.high + up : float3{0});
                mi->setParameter("boxEye", float3{0, 1.35f, 0} + up);
                mi->setParameter("keyShine", shine.key);
                mi->setParameter("lampAt", float4{0});
                mi->setParameter("hisColor", float3{0.55f, 0.5f, 0.5f});
                mi->setParameter("lamps", (int) shine.lamps.size() / 3);
                std::vector<float4> lamps = shine.lamps;
                for (size_t k = 0; k < lamps.size(); k += 3) lamps[k].y += placeGround;
                lamps.resize(36);
                mi->setParameter("lamp", lamps.data(), lamps.size());
                if (isDome) mi->setCullingMode(MaterialInstance::CullingMode::NONE);
            }
            if (isFloor) floorLooks.push_back(mi);
            placeLooks.push_back(mi);
            instances.push_back(mi);
            if (isFloor) ground = Box{(lo + hi) * 0.5f, (hi - lo) * 0.5f + 0.01f};
            // None of it is shadowed by Filament (see place.mat); but only with a floor to fall on, in the box Filament fits the
            // shadow map to, does he have the shadows on himself (without one they went missing, 22 Dec 2026).
            // That box is only the ground about him, or the map's texels lie centimetres apart (steps along every shadow's edge).
            for (const Block& b : blocks) {
                utils::Entity e = utils::EntityManager::get().create();
                RenderableManager::Builder(1).boundingBox(isFloor ? underHim() : Box{(b.lo + b.hi) * 0.5f, (b.hi - b.lo) * 0.5f + 0.01f}).castShadows(false).receiveShadows(isFloor && job.shot != "face").culling(!isFloor)
                        .geometry(0, RenderableManager::PrimitiveType::TRIANGLES, vb, ib, b.start, b.count).material(0, mi).build(*engine, e);
                transforms.create(e);
                transforms.setTransform(transforms.getInstance(e), mat4f::translation(float3{0, placeGround, 0}));
                scene->addEntity(e);
                placePieces.push_back(e);
                if (isFloor) floors.push_back(e);
            }
        }
        // (handed over only now: the blocks have put the triangles in another order)
        ib->setBuffer(*engine, IndexBuffer::BufferDescriptor(placeMesh.data() + vertices * STRIDE, corners * 4));
        if (ownKey <= 0 && !job.lights.empty()) {                    // a .place without a `made` line: the scene's light as it comes
            ownRoom = job.iblIntensity;
            ownSoftness = job.shadowSoftness;
            const Light& key = job.lights[0];
            ownKey = key.intensity;
            ownColor = Color::toLinear<ACCURATE>(sRGBColor(key.color[0], key.color[1], key.color[2]));
        }
        readProbes(lightLines);
        lightPlace();
        lightHim(true);
    }

    // The light panel's changes, on the place: the room's light and the key light each stronger, weaker or of another colour.
    void lightPlace() {
        const float room = ownRoom > 0 ? job.iblIntensity / ownRoom : 1;
        float3 key{1};
        if (ownKey > 0 && !job.lights.empty()) {
            const Light& now = job.lights[0];
            key = Color::toLinear<ACCURATE>(sRGBColor(now.color[0], now.color[1], now.color[2])) / max(ownColor, float3{0.01f}) * (now.intensity / ownKey);
        }
        for (MaterialInstance* mi : placeLooks) {
            mi->setParameter("room", room);
            if (!mi->getMaterial()->hasParameter("key")) continue;
            mi->setParameter("key", key);
            if (job.lights.empty()) continue;
            const Light& now = job.lights[0];
            mi->setParameter("toLight", -normalize(float3{now.dir[0], now.dir[1], now.dir[2]}));
            mi->setParameter("lightSize", ownSoftness > 0 ? lightSize * job.shadowSoftness / ownSoftness : lightSize);
        }
    }

    // Where he is, for what he does to the light of the place (place.mat): his body as rods for its shadow, and his feet,
    // under and beside which the ground is darker as long as they stand there.
    void shadePlace(const std::vector<Body::Placed>& placed) {
        if (placeLooks.empty()) return;
        auto bone = [&](const char* name) {
            for (size_t i = 0; i < body->bones.size(); i++) if (body->bones[i].name == name) return i;
            throw std::runtime_error(std::string("the body has no bone ") + name);
        };
        auto at = [&](size_t i, const float3& p) { return placed[i].turn * p + placed[i].move; };
        float4 feet[4];
        int n = 0;
        for (const char* name : {"LFoot", "LToe0", "RFoot", "RToe0"}) {
            const size_t i = bone(name);
            const float3 p = at(i, body->bones[i].joint);
            const float up = std::fmax(p.y - body->bones[i].joint.y, 0.0f) / 0.07f;
            feet[n++] = float4{p.x, p.z, 0.085f, std::exp(-up * up)};
        }
        std::vector<float4> rods;
        const float s = body->size;
        auto rod = [&](const float3& a, float ra, const float3& b, float rb) { rods.push_back({a, ra * s}); rods.push_back({b, rb * s}); };
        auto limb = [&](const std::string& a, float ra, const std::string& b, float rb) {
            const size_t i = bone(a.c_str()), k = bone(b.c_str());
            rod(at(i, body->bones[i].joint), ra, at(k, body->bones[k].joint), rb);
        };
        const size_t pelvis = bone("Pelvis"), back = bone("Spine2"), head = bone("Head");
        const float3 low = body->bones[pelvis].joint, high = body->bones[back].joint, neck = body->bones[head].joint;
        for (float side : {-1.0f, 1.0f})
            rod(at(pelvis, low + float3{side * 0.07f, -0.05f, 0} * s), 0.115f, at(back, high + float3{side * 0.075f, 0.06f, 0} * s), 0.115f);
        limb("LUpperArm", 0.065f, "RUpperArm", 0.065f);
        limb("Neck", 0.065f, "Head", 0.06f);
        rod(at(head, float3{neck.x, neck.y + 0.03f * s, neck.z + 0.02f * s}), 0.075f, at(head, float3{neck.x, highest - 0.095f * s, neck.z}), 0.095f);
        for (const std::string side : {"L", "R"}) {
            limb(side + "UpperArm", 0.06f, side + "Forearm", 0.048f);
            limb(side + "Forearm", 0.048f, side + "Hand", 0.032f);
            limb(side + "Hand", 0.036f, side + "Finger22", 0.022f);
            limb(side + "Thigh", 0.092f, side + "Calf", 0.066f);
            limb(side + "Calf", 0.066f, side + "Foot", 0.058f);
            const size_t ball = bone((side + "Toe0").c_str());
            limb(side + "Foot", 0.045f, side + "Toe0", 0.036f);
            rod(at(ball, body->bones[ball].joint), 0.036f, at(ball, body->bones[ball].joint + float3{0, 0.01f, 0.06f} * s), 0.03f);
        }
        float3 lo{1e9f}, hi{-1e9f};
        for (const float4& p : rods) { lo = min(lo, p.xyz - p.w); hi = max(hi, p.xyz + p.w); }
        const float4 around{(lo + hi) * 0.5f, length(hi - lo) * 0.5f};
        const bool on = !job.lights.empty() && job.lights[0].shadows;
        for (MaterialInstance* mi : floorLooks) mi->setParameter("feet", feet, 4);
        for (MaterialInstance* mi : placeLooks) {
            if (!mi->getMaterial()->hasParameter("rod")) continue;
            mi->setParameter("rod", rods.data(), rods.size());
            mi->setParameter("rods", on ? (int) rods.size() / 2 : 0);
            mi->setParameter("around", around);
        }
    }

    // How much skin a texel of a part's picture covers, in millimetres: over most of it.
    float skinPerTexel(const Part& p) const {
        const auto* at = (const float3*) positions.data();
        const auto* uv = (const float2*) uvs.data();
        const auto* index = (const uint32_t*) indices.data();
        std::vector<float> all;
        for (size_t i = p.offset; i + 2 < p.offset + p.count; i += 3) {
            const uint32_t a = index[i], b = index[i + 1], c = index[i + 2];
            const float2 e = uv[b] - uv[a], f = uv[c] - uv[a];
            const float area = std::fabs(e.x * f.y - e.y * f.x) * (float) p.texW * (float) p.texH;
            if (area > 1e-3f) all.push_back(length(cross(at[b] - at[a], at[c] - at[a])) / area);
        }
        if (all.empty()) return 0.15f;
        std::nth_element(all.begin(), all.begin() + (long) all.size() / 2, all.end());
        return std::clamp(std::sqrt(all[all.size() / 2]) * 1000.0f, 0.03f, 2.0f);
    }

    float focalNow() const { return body && job.shot != "face" && job.bodyFocal > 0 ? job.bodyFocal : job.focal; }

    std::vector<utils::Entity> headEntities() const {
        std::vector<utils::Entity> all{avatarEntity};
        if (hasLashes) all.push_back(lashEntity);
        for (const auto& piece : hairPieces) { all.push_back(piece->entity); if (piece->hasSoft) all.push_back(piece->soft); }
        if (meshBuilt) for (utils::Entity e : {meshFill, meshLines, meshPoints}) all.push_back(e);
        return all;
    }

    // The box the light's shadow map is fitted to, for the body: only what of it is in the picture (and may throw a shadow
    // into it), so that the shadows on a face seen from near stay as fine as they were without a body.
    Box bodyReach() const {
        if (job.shot == "face") return Box{reach.center - float3{0, 0.05f, 0}, reach.halfExtent + float3{0.1f, 0.05f, 0}};
        const float from = job.shot == "whole" ? body->ground : highest - 1.15f;
        return Box{{0, (from + highest) / 2, 0}, {0.75f, (highest - from) / 2 + 0.15f, 0.6f}};
    }

    std::vector<utils::Entity> floors;                                   // the place's, among its pieces
    Box underHim() const { return Box{{stood.x, 0.0f, stood.z}, {0.8f, 0.01f, 0.8f}}; }       // (a place's heights are from its floor)

    void poseBody() {
        if (!body) return;
        const std::vector<Body::Placed> placed = body->pose(bodyWeights);
        std::vector<RenderableManager::Bone> now(placed.size());
        for (size_t i = 0; i < placed.size(); i++) { now[i].unitQuaternion = placed[i].turn; now[i].translation = placed[i].move; }
        auto& manager = engine->getRenderableManager();
        manager.setBones(manager.getInstance(bodyEntity), now.data(), now.size());
        if (!clothNormals.empty()) foldBody(body->folded(placed));
        chest = placed[(size_t) body->chest];
        placeHead();
        shadePlace(placed);
        // The light's shadows and the ground they fall on go where he goes.
        const Body::Bone& hips = body->bones[(size_t) mover->hips()];
        const float3 at = placed[(size_t) mover->hips()].turn * hips.joint + placed[(size_t) mover->hips()].move;
        const float3 gone{at.x - hips.joint.x, 0, at.z - hips.joint.z};
        if (gone != stood) {
            stood = gone;
            Box box = bodyReach();
            box.center += gone;
            manager.setAxisAlignedBoundingBox(manager.getInstance(bodyEntity), box);
            for (utils::Entity e : floors) manager.setAxisAlignedBoundingBox(manager.getInstance(e), underHim());
            if (groundEntity) {
                auto& transforms = engine->getTransformManager();
                if (!transforms.hasComponent(groundEntity)) transforms.create(groundEntity);
                transforms.setTransform(transforms.getInstance(groundEntity), mat4f::translation(gone));
            }
            lightHim();
        }
    }

    void placeHead() {
        if (!body) return;
        auto& transforms = engine->getTransformManager();
        const mat4f at(mat3f(chest.turn), chest.move);
        for (utils::Entity e : headEntities()) {
            if (!transforms.hasComponent(e)) transforms.create(e);
            transforms.setTransform(transforms.getInstance(e), at);
        }
    }

    // How much of the outside light reaches each vertex of the mouth's inside, written into its colour's green
    // (red is ambient occlusion): 1 for the front teeth, which stand right behind the lips and are lit as soon as
    // the lips part, falling to 0 at the back teeth and the throat, which stay dark until the mouth is wide open.
    // By how far a vertex is behind the frontmost point of the mouth's inside at rest: all within 12 mm
    // (incisors and canines), none beyond 40 mm (molars). The teeth sooner: from the canines (8 mm) on they stand in the cheek's
    // shade, and at 25 mm (the first molar) all of it is on them. Lit as far back as the gums, a lower molar showed in the
    // mouth's corner as a crumpled greenish lump as bright as the front teeth (23 Dec 2026).
    void mouthDepth() {
        const float* rest = (const float*) positions.data();
        const uint32_t* index = (const uint32_t*) indices.data();
        const size_t n = (size_t) job.vertexCount;
        const float* jaw = job.jawIndex >= 0 && (size_t) job.jawIndex < shapeCount ? (const float*) deltas.data() + (size_t) job.jawIndex * n * 3 : nullptr;
        float front = -1e30f;
        for (const Part& p : job.parts)
            if (p.material == "mouth")
                for (size_t i = p.offset; i < p.offset + p.count && i < indices.size() / 4; i++) front = std::fmax(front, rest[3 * index[i] + 2]);
        for (const Part& p : job.parts)
            if (p.material == "mouth")
                for (size_t i = p.offset; i < p.offset + p.count && i < indices.size() / 4; i++) {
                    uint32_t v = index[i];
                    const bool tooth = p.name.find("Teeth") != std::string::npos;
                    // The lower teeth (they go down with the jaw) sooner than the upper ones: they stand behind the lower lip, and one
                    // bright tip was left of the row beside the tongue.
                    const bool lower = tooth && jaw && jaw[3 * v + 1] < -0.004f;
                    float t = std::fmin(std::fmax(((front - rest[3 * v + 2]) * 1000.0f - (tooth ? 8.0f : 12.0f)) / (lower ? 10.0f : tooth ? 17.0f : 28.0f), 0.0f), 1.0f);
                    colors[4 * v + 1] = (uint8_t) std::lround(255 * (1 - t * t * (3 - 2 * t)));
                }
    }

    // ---- the mouth's lining (mouthLining) ---------------------------------------------------------------------------
    // The skin's mesh goes on past the lips into the mouth, and it took its colour from the face's texture, which is
    // made from pictures with the mouth shut: at the corners the shadow between the lips and the beard beside them were
    // painted on it as a grey brown patch, and what no picture saw was filled with the colour of the skin (seen from
    // the side with the mouth open, 15 Dec 2026). The lining is the lips' own tissue, so it takes the person's own lip
    // colour. Which vertices: the skin joined to the one behind the front teeth through vertices that the template's
    // ambient occlusion (ao.u8) puts under LINING_NONE; the lips' outside is above it, and so is the skin between the
    // mouth and the nostrils. How much of the lining a vertex is goes into its colour's green (0 for all other skin).
    static constexpr float LINING_FULL = 100, LINING_NONE = 200;
    std::vector<uint32_t> lipVertices;      // on the lips' front, about the midline: where the person's lip colour is read

    void mouthLining(const std::vector<uint8_t>& ao) {
        const size_t n = (size_t) job.vertexCount;
        const uint32_t* index = (const uint32_t*) indices.data();
        const size_t indexCount = indices.size() / 4;
        lipVertices.clear(); foldVertex.clear(); foldTriangles.clear(); foldCorner.clear(); foldShare.clear(); foldRest.clear();
        const float* p = (const float*) positions.data();
        for (const Part& part : job.parts)
            if (part.material == "skin")
                for (size_t i = part.offset; i < part.offset + part.count && i < indexCount; i++) colors[4 * (size_t) index[i] + 1] = 0;
        if (ao.size() != n) return;
        int tooth = -1;                                       // the tooth furthest forward
        for (const Part& part : job.parts)
            if (part.material == "mouth" && part.name.find("Teeth") != std::string::npos)
                for (size_t i = part.offset; i < part.offset + part.count && i < indexCount; i++)
                    if (tooth < 0 || p[3 * (size_t) index[i] + 2] > p[3 * (size_t) tooth + 2]) tooth = (int) index[i];
        if (tooth < 0) return;
        std::vector<uint32_t> triangles;                      // of the skin, with a corner that may be lining
        int seed = -1;
        float nearest = 0.020f;                               // m: nothing further from the teeth starts the search
        for (const Part& part : job.parts) {
            if (part.material != "skin") continue;
            for (size_t i = part.offset; i + 2 < part.offset + part.count && i + 2 < indexCount; i += 3) {
                if (ao[index[i]] >= LINING_NONE && ao[index[i + 1]] >= LINING_NONE && ao[index[i + 2]] >= LINING_NONE) continue;
                for (size_t k = i; k < i + 3; k++) {
                    const uint32_t v = index[k];
                    triangles.push_back(v);
                    if (ao[v] > 8) continue;
                    const float far = std::hypot(p[3 * (size_t) v] - p[3 * (size_t) tooth], p[3 * (size_t) v + 1] - p[3 * (size_t) tooth + 1],
                                                 p[3 * (size_t) v + 2] - p[3 * (size_t) tooth + 2]);
                    if (far < nearest) { nearest = far; seed = (int) v; }
                }
            }
        }
        if (seed < 0) return;
        std::vector<uint8_t> in(n, 0);
        in[(size_t) seed] = 1;
        for (bool grew = true; grew;) {                       // some twenty rounds
            grew = false;
            for (size_t t = 0; t < triangles.size(); t += 3) {
                const uint32_t* c = &triangles[t];
                if (!in[c[0]] && !in[c[1]] && !in[c[2]]) continue;
                for (int k = 0; k < 3; k++)
                    if (!in[c[k]] && ao[c[k]] < LINING_NONE) { in[c[k]] = 1; grew = true; }
            }
        }
        std::vector<float> lining(n, 0.0f);
        for (size_t v = 0; v < n; v++) {
            if (!in[v]) continue;
            lining[v] = 1.0f - smooth(LINING_FULL, LINING_NONE, ao[v]);
            colors[4 * v + 1] = (uint8_t) std::lround(255 * lining[v]);
            if (ao[v] >= 150 && std::fabs(p[3 * v]) < 0.010f) lipVertices.push_back((uint32_t) v);
        }
        findFolds(lining);
    }

    // The person's lip colour (linear): the middle value, channel by channel, of the texture at lipVertices. Below 0
    // (the lining keeps the texture's colour) where the part has no picture or does not hold those vertices.
    float3 lipColor(const Part& part, const std::vector<uint8_t>& picture) const {
        const uint32_t* index = (const uint32_t*) indices.data();
        const float* uv = (const float*) uvs.data();
        std::vector<uint8_t> held((size_t) job.vertexCount, 0);
        for (size_t i = part.offset; i < part.offset + part.count && i < indices.size() / 4; i++) held[index[i]] = 1;
        std::vector<uint8_t> seen[3];
        for (uint32_t v : lipVertices) {
            if (!held[v]) continue;
            const int x = std::min(std::max((int) (uv[2 * (size_t) v] * part.texW), 0), part.texW - 1);
            const int y = std::min(std::max((int) (uv[2 * (size_t) v + 1] * part.texH), 0), part.texH - 1);
            for (int c = 0; c < 3; c++) seen[c].push_back(picture[((size_t) y * part.texW + x) * 4 + c]);
        }
        if (seen[0].size() < 8) return float3{-1.0f};
        float middle[3];
        for (int c = 0; c < 3; c++) {
            std::nth_element(seen[c].begin(), seen[c].begin() + seen[c].size() / 2, seen[c].end());
            middle[c] = seen[c][seen[c].size() / 2] / 255.0f;
        }
        return Color::toLinear<ACCURATE>(sRGBColor(middle[0], middle[1], middle[2]));
    }

    // ---- the gums (retractGums) ---------------------------------------------------------------------------------------
    // The template's teeth are whole, crown and root (the upper central incisor 27.6 mm, its crown about 10 mm: the
    // tooth narrows past that), but its gums come far down them: at the midline they leave 5.8 mm of the upper
    // incisors bare and 4.4 mm of the lower ones, where a person's leave 9 to 10 and 8 to 9. With lips bared over shut
    // teeth the avatar then showed the upper gum, and a lower lip lowered all the way more lower gum than lower teeth
    // (the user's screen recording, 14 Dec 2026; in it the user's bare upper and lower teeth were 8.5 mm each).
    // Lengthening the teeth instead made them look too long. So the teeth stay as they are and the gums near them are
    // pulled back, away from the biting edge, until they leave job.teethMM bare at the midline: each gum vertex moves
    // by its share of the stretch from its arch's biting edge, all of it within 2 mm of a tooth of its arch, none from
    // 8 mm (the tongue and the palate stay). A vertex belongs to the lower arch when jawOpen moves it.
    void retractGums() {
        if (job.teethMM[0] <= 0 && job.teethMM[1] <= 0) return;
        if (job.jawIndex < 0 || (size_t) job.jawIndex >= shapeCount) return;
        const size_t n = (size_t) job.vertexCount;
        float* p = (float*) positions.data();
        float* nrm = (float*) normals.data();
        const float* jaw = (const float*) deltas.data() + (size_t) job.jawIndex * n * 3;
        const uint32_t* index = (const uint32_t*) indices.data();
        std::vector<uint8_t> kind(n, 0);                 // 1: teeth, 2: gums or tongue
        for (const Part& part : job.parts) {
            if (part.material != "mouth") continue;
            const uint8_t k = part.name.find("Teeth") != std::string::npos ? 1 : 2;
            for (size_t i = part.offset; i < part.offset + part.count && i < indices.size() / 4; i++) kind[index[i]] = std::max(kind[index[i]], k);
        }
        auto travel = [&](size_t v) { return std::sqrt(jaw[3 * v] * jaw[3 * v] + jaw[3 * v + 1] * jaw[3 * v + 1] + jaw[3 * v + 2] * jaw[3 * v + 2]); };
        float most = 0;
        for (size_t v = 0; v < n; v++) if (kind[v]) most = std::fmax(most, travel(v));
        if (most <= 0) return;
        auto lowerArch = [&](size_t v) { return travel(v) > 0.3f * most; };
        // Each arch: its biting edge at the midline (the upper teeth's lowest point, the lower ones' highest), the
        // front of its teeth there, and where its gums begin in front of them.
        float edge[2] = {1e9f, -1e9f}, front[2] = {-1e9f, -1e9f}, margin[2] = {-1e9f, 1e9f};
        for (size_t v = 0; v < n; v++) {
            if (kind[v] != 1 || std::fabs(p[3 * v]) > 0.003f) continue;
            const int a = lowerArch(v) ? 1 : 0;
            edge[a] = a == 0 ? std::fmin(edge[a], p[3 * v + 1]) : std::fmax(edge[a], p[3 * v + 1]);
            front[a] = std::fmax(front[a], p[3 * v + 2]);
        }
        for (size_t v = 0; v < n; v++) {
            if (kind[v] != 2 || std::fabs(p[3 * v]) > 0.003f) continue;
            const int a = lowerArch(v) ? 1 : 0;
            if (p[3 * v + 2] < front[a] - 0.003f) continue;          // behind the teeth: the palate, the tongue
            if (a == 0 && p[3 * v + 1] > edge[0]) margin[0] = margin[0] < -1e8f ? p[3 * v + 1] : std::fmin(margin[0], p[3 * v + 1]);
            if (a == 1 && p[3 * v + 1] < edge[1]) margin[1] = margin[1] > 1e8f ? p[3 * v + 1] : std::fmax(margin[1], p[3 * v + 1]);
        }
        float k[2] = {1, 1};
        for (int a = 0; a < 2; a++) {
            const float bare = std::fabs(margin[a] - edge[a]);
            if (edge[a] > 1e8f || edge[a] < -1e8f || margin[a] > 1e8f || margin[a] < -1e8f || bare < 1e-4f || job.teethMM[a] <= 0) continue;
            k[a] = std::fmin(std::fmax(job.teethMM[a] / 1000.0f / bare, 1.0f), 2.5f);
        }
        if (k[0] == 1 && k[1] == 1) return;
        // How far each gum vertex is from the nearest tooth of its arch, through a 4 mm grid of the teeth.
        const float cell = 0.004f;
        std::map<std::tuple<int, int, int, int>, std::vector<uint32_t>> grid;
        auto at = [&](float x) { return (int) std::floor(x / cell); };
        for (size_t v = 0; v < n; v++)
            if (kind[v] == 1) grid[{lowerArch(v) ? 1 : 0, at(p[3 * v]), at(p[3 * v + 1]), at(p[3 * v + 2])}].push_back((uint32_t) v);
        for (size_t v = 0; v < n; v++) {
            if (kind[v] != 2) continue;
            const int a = lowerArch(v) ? 1 : 0;
            if (k[a] == 1 || (a == 0 ? p[3 * v + 1] <= edge[0] : p[3 * v + 1] >= edge[1])) continue;
            float nearest = 1e9f;
            const int cx = at(p[3 * v]), cy = at(p[3 * v + 1]), cz = at(p[3 * v + 2]);
            for (int dx = -2; dx <= 2; dx++)
                for (int dy = -2; dy <= 2; dy++)
                    for (int dz = -2; dz <= 2; dz++) {
                        auto it = grid.find({a, cx + dx, cy + dy, cz + dz});
                        if (it == grid.end()) continue;
                        for (uint32_t t : it->second) {
                            const float ex = p[3 * t] - p[3 * v], ey = p[3 * t + 1] - p[3 * v + 1], ez = p[3 * t + 2] - p[3 * v + 2];
                            nearest = std::fmin(nearest, ex * ex + ey * ey + ez * ez);
                        }
                    }
            nearest = std::sqrt(nearest);
            const float share = 1.0f - smooth(0.002f, 0.008f, nearest);
            if (share <= 0) continue;
            const float stretch = 1.0f + share * (k[a] - 1.0f);
            p[3 * v + 1] = edge[a] + (p[3 * v + 1] - edge[a]) * stretch;
            float* m = nrm + 3 * v;
            m[1] /= stretch;
            const float len = std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
            if (len > 1e-12f) { m[0] /= len; m[1] /= len; m[2] /= len; }
        }
    }

    // ---- the teeth with the lips (teethWithLips) ---------------------------------------------------------------------
    // With the mouth open the avatar showed no front teeth, only the tongue and a few side teeth at the corners (the
    // user, in the Mac app's hand-set shapes, 14 Dec 2026). The template's jawOpen draws the upper lip down over the
    // upper incisors (on U2 their edge goes from 1.5 mm below the lip at 0 to 1.1 mm above it at 1) and leaves the
    // lower incisors just 1.1 mm above the lower lip and some 7 mm behind it, so that a face seen from a little above
    // hides them; the template's own face is no different. A person's teeth show more as the mouth opens, not less
    // (with relaxed lips apart a man's upper incisors show about 2 mm, a woman's 3.4: Vig and Brundo 1978).
    // So in jawOpen alone the mouth's inside follows the lips: the upper teeth, gums and palate move down and the
    // lower teeth, gums and tongue up, by what it takes for SHOW_UPPER and SHOW_LOWER mm of each row of incisors to
    // show at the midline at 1 (measured on the avatar: from the incisors' edges to the lowest point of the upper lip
    // in front of them, and to the highest of the lower lip). At rest, in a smile and with the jaw shut nothing moves.
    // A vertex's share of the lower row's move grows with how far jawOpen moves it (as retractGums tells the arches
    // apart), its share of the upper one's is the rest.
    static constexpr float SHOW_UPPER = 0.0025f, SHOW_LOWER = 0.003f, MOST_MOVE = 0.006f;
    void teethWithLips() {
        if (job.jawIndex < 0 || (size_t) job.jawIndex >= shapeCount) return;
        const size_t n = (size_t) job.vertexCount;
        if (deltas.size() != shapeCount * n * 12) return;
        const float* p = (const float*) positions.data();
        float* jaw = (float*) deltas.data() + (size_t) job.jawIndex * n * 3;
        const uint32_t* index = (const uint32_t*) indices.data();
        std::vector<uint8_t> kind(n, 0);                 // 1: teeth, 2: gums or tongue, 3: skin
        for (const Part& part : job.parts) {
            const uint8_t k = part.material == "skin" ? 3 : part.material != "mouth" ? 0 : part.name.find("Teeth") != std::string::npos ? 1 : 2;
            if (!k) continue;
            for (size_t i = part.offset; i < part.offset + part.count && i < indices.size() / 4; i++)
                if (!kind[index[i]] || k < kind[index[i]]) kind[index[i]] = k;
        }
        auto travel = [&](size_t v) { return std::sqrt(jaw[3 * v] * jaw[3 * v] + jaw[3 * v + 1] * jaw[3 * v + 1] + jaw[3 * v + 2] * jaw[3 * v + 2]); };
        float mouthMost = 0, skinMost = 0;
        for (size_t v = 0; v < n; v++) {
            if (kind[v] == 1 || kind[v] == 2) mouthMost = std::fmax(mouthMost, travel(v));
            if (kind[v] == 3) skinMost = std::fmax(skinMost, travel(v));
        }
        if (mouthMost <= 0 || skinMost <= 0) return;
        // The incisors at the midline with the jaw open at 1: the upper row's lowest point, the lower one's highest,
        // and how far forward each comes.
        float edge[2] = {1e9f, -1e9f}, front[2] = {-1e9f, -1e9f};
        for (size_t v = 0; v < n; v++) {
            if (kind[v] != 1 || std::fabs(p[3 * v]) > 0.004f) continue;
            const int a = travel(v) > 0.3f * mouthMost ? 1 : 0;
            const float y = p[3 * v + 1] + jaw[3 * v + 1], z = p[3 * v + 2] + jaw[3 * v + 2];
            edge[a] = a == 0 ? std::fmin(edge[a], y) : std::fmax(edge[a], y);
            front[a] = std::fmax(front[a], z);
        }
        if (edge[0] > 1e8f || edge[1] < -1e8f) return;
        // The lips in front of them at 1: the upper lip (skin jawOpen hardly moves) at its lowest, the lower one at its
        // highest, each within a few millimetres of its row's edge.
        float upperLip = 1e9f, lowerLip = -1e9f;
        for (size_t v = 0; v < n; v++) {
            if (kind[v] != 3 || std::fabs(p[3 * v]) > 0.004f) continue;
            const float y = p[3 * v + 1] + jaw[3 * v + 1], z = p[3 * v + 2] + jaw[3 * v + 2];
            if (travel(v) < 0.35f * skinMost) {
                if (z > front[0] && y > edge[0] - 0.010f && y < edge[0] + 0.015f) upperLip = std::fmin(upperLip, y);
            } else if (z > front[1] && y > edge[1] - 0.015f && y < edge[1] + 0.010f) {
                lowerLip = std::fmax(lowerLip, y);
            }
        }
        if (upperLip > 1e8f || lowerLip < -1e8f) return;
        const float down = std::fmin(std::fmax(SHOW_UPPER - (upperLip - edge[0]), 0.0f), MOST_MOVE);
        const float up = std::fmin(std::fmax(SHOW_LOWER - (edge[1] - lowerLip), 0.0f), MOST_MOVE);
        teethMoved[0] = down;
        teethMoved[1] = up;
        if (down <= 0 && up <= 0) return;
        for (size_t v = 0; v < n; v++) {
            if (kind[v] != 1 && kind[v] != 2) continue;
            const float lower = smooth(0.1f, 0.6f, travel(v) / mouthMost);
            jaw[3 * v + 1] += -down * (1 - lower) + up * lower;
        }
    }
    float teethMoved[2] = {0, 0};           // m the upper row moves down and the lower one up at jawOpen 1 (teethWithLips)

    // A nostril's inside moves, in every shape, as the nose's outer skin around it does. The template's mouthLeft and
    // mouthRight move the inside of a nostril up to a millimetre further sideways than the wing outside it, and on both
    // avatars of the Mac app the inside came through the wing as a dark patch above it when the person screwed their
    // nose to one side (the user's screen recording, 14 Dec 2026). Which vertices are inside: those of the skin around
    // the nose that the ambient occlusion darkens (ao.u8); from 160 up it is the outer skin, which keeps its own moves,
    // from 100 down the inside takes the moves of the four nearest outer vertices (by distance), in between a blend.
    void nostrilsWithWings(const std::vector<uint8_t>& ao) {
        const size_t n = (size_t) job.vertexCount;
        if (ao.size() != n || deltas.size() != shapeCount * n * 12) return;
        const float* p = (const float*) positions.data();
        float* d = (float*) deltas.data();
        const uint32_t* index = (const uint32_t*) indices.data();
        std::vector<uint8_t> skin(n, 0);
        for (const Part& part : job.parts)
            if (part.material == "skin")
                for (size_t i = part.offset; i < part.offset + part.count && i < indices.size() / 4; i++) skin[index[i]] = 1;
        int tip = -1;                                         // the nose's tip: the skin furthest forward on the midline
        for (size_t v = 0; v < n; v++)
            if (skin[v] && std::fabs(p[3 * v]) < 0.003f && (tip < 0 || p[3 * v + 2] > p[3 * (size_t) tip + 2])) tip = (int) v;
        if (tip < 0) return;
        const float* t = p + 3 * (size_t) tip;
        const float OUTER = 160, INNER = 100;
        std::vector<uint32_t> outer, inner;
        for (size_t v = 0; v < n; v++) {
            if (!skin[v] || std::fabs(p[3 * v]) > 0.022f || p[3 * v + 1] - t[1] < -0.014f || p[3 * v + 1] - t[1] > 0.015f ||
                p[3 * v + 2] - t[2] < -0.030f) continue;
            (ao[v] >= OUTER ? outer : inner).push_back((uint32_t) v);
        }
        if (outer.size() < 4) return;
        for (uint32_t v : inner) {
            const float w = std::fmin((OUTER - ao[v]) / (OUTER - INNER), 1.0f);
            uint32_t near[4];
            float far[4] = {1e9f, 1e9f, 1e9f, 1e9f};
            for (uint32_t o : outer) {
                const float dx = p[3 * o] - p[3 * v], dy = p[3 * o + 1] - p[3 * v + 1], dz = p[3 * o + 2] - p[3 * v + 2];
                float f = std::sqrt(dx * dx + dy * dy + dz * dz);
                uint32_t at = o;
                for (int j = 0; j < 4; j++)
                    if (f < far[j]) { std::swap(f, far[j]); std::swap(at, near[j]); }
            }
            float share[4], total = 0;
            for (int j = 0; j < 4; j++) total += share[j] = 1.0f / (far[j] + 1e-4f);
            for (size_t k = 0; k < shapeCount; k++) {
                float* own = d + (k * n + v) * 3;
                for (int c = 0; c < 3; c++) {
                    float around = 0;
                    for (int j = 0; j < 4; j++) around += share[j] / total * d[(k * n + near[j]) * 3 + c];
                    own[c] = (1 - w) * own[c] + w * around;
                }
            }
        }
    }

    int closeIndex = -1;                    // the mouthClose shape, when the shapes' names are known
    std::vector<std::pair<size_t, float>> restDoses;     // the job's `rest` lines, by the shapes' numbers
    float lipGapMM = 0, lipDose = 0;
    std::vector<float> lipPerShape;         // mm each blendshape opens the inner lips per unit (empty when not measured)
    std::vector<float> upperPerShape;       // mm of the upper incisors each blendshape uncovers per unit (upperTeeth)
    float upperRestMM = 0;                  // and how much the resting lip leaves bare

    // How far the inner lips are apart at rest, and how much mouthClose shuts them (see lipSeal in the header).
    // The two vertices are found as avatarproto/lips.py finds them: on the midline at the front of the
    // face, the lower one where jawOpen moves the skin most, the upper one where it hardly moves it,
    // and of those the pair that is closest together.
    // The mesh as drawn (Job::exportDir): positions.f32, normals.f32 and deltas.f32 as they are now, and doses.txt with
    // what every pose gets added (`close <shape> <dose>`: the lips' seal, see lipSeal; `rest <shape> <dose>`: the job's
    // rest lines, w drawn as dose + (1 - dose) * w).
    void exportMesh(const std::string& dir) {
        auto write = [&](const std::string& name, const std::vector<uint8_t>& bytes) {
            std::ofstream out(dir + "/" + name, std::ios::binary);
            if (!out.write((const char*) bytes.data(), (std::streamsize) bytes.size())) throw std::runtime_error("cannot write " + dir + "/" + name);
        };
        write("positions.f32", positions);
        write("normals.f32", normals);
        write("deltas.f32", deltas);
        std::ofstream doses(dir + "/doses.txt");
        if (closeIndex >= 0) doses << "close " << closeIndex << " " << lipDose << "\n";
        for (const auto& held : restDoses) doses << "rest " << held.first << " " << held.second << "\n";
        // `upper <mm of the upper incisors the resting lip leaves bare>`, `lips <shape> <mm of them it uncovers per unit> <mm it parts the lips>`.
        if (!upperPerShape.empty()) {
            doses << "upper " << upperRestMM << "\n";
            for (size_t k = 0; k < upperPerShape.size() && k < lipPerShape.size(); k++) doses << "lips " << k << " " << upperPerShape[k] << " " << lipPerShape[k] << "\n";
        }
        // The eyeballs, which this renderer turns for the eyeLook shapes (gazed) on top of the shapes' moves:
        // `eye <0 left | 1 right> <centre x y z>`, `gaze <out in up down degrees> <lid from> <lid to>` and eyes.i8,
        // the eye of every vertex (-1: none).
        for (int e = 0; e < 2; e++)
            if (eyeFound[e]) doses << "eye " << e << " " << eyeCentre[e].x << " " << eyeCentre[e].y << " " << eyeCentre[e].z << "\n";
        doses << "gaze " << GAZE_OUT << " " << GAZE_IN << " " << GAZE_UP << " " << GAZE_DOWN << " " << GAZE_LID_FROM << " " << GAZE_LID_TO << "\n";
        if (!doses) throw std::runtime_error("cannot write " + dir + "/doses.txt");
        std::vector<uint8_t> eyes(eyeOf.size());
        for (size_t i = 0; i < eyeOf.size(); i++) eyes[i] = (uint8_t) eyeOf[i];
        write("eyes.i8", eyes);
    }

    void measureLips(const std::string& shared) {
        closeIndex = -1;
        lipGapMM = lipDose = 0;
        lipPerShape.clear();
        upperPerShape.clear();
        upperRestMM = 0;
        std::vector<std::string> names = blendshapeNames(shared);
        restDoses.clear();
        for (const auto& held : job.rest)
            for (size_t k = 0; k < names.size() && k < shapeCount; k++)
                if (names[k] == held.first) restDoses.emplace_back(k, std::min(std::max(held.second, 0.0f), 0.9f));
        for (size_t k = 0; k < names.size() && k < shapeCount; k++)
            if (names[k] == "mouthClose") closeIndex = (int) k;
        if (closeIndex < 0 || job.jawIndex < 0 || (size_t) job.jawIndex >= shapeCount) return;
        const size_t n = (size_t) job.vertexCount;
        const float* rest = (const float*) positions.data();
        const uint32_t* index = (const uint32_t*) indices.data();
        const float* jaw = (const float*) deltas.data() + (size_t) job.jawIndex * n * 3;
        const float* shut = (const float*) deltas.data() + (size_t) closeIndex * n * 3;
        std::vector<uint8_t> skin(n, 0);
        for (const Part& p : job.parts)
            if (p.material == "skin")
                for (size_t i = p.offset; i < p.offset + p.count && i < indices.size() / 4; i++) skin[index[i]] = 1;
        std::vector<float> depth;
        for (size_t v = 0; v < n; v++)
            if (skin[v]) depth.push_back(rest[3 * v + 2]);
        if (depth.empty()) return;
        std::sort(depth.begin(), depth.end());
        float front = depth[(size_t) (0.75 * (depth.size() - 1))];        // the head looks along +z
        std::vector<int> middle;
        float most = 0;
        auto travel = [&](int v) { return std::sqrt(jaw[3 * v] * jaw[3 * v] + jaw[3 * v + 1] * jaw[3 * v + 1] + jaw[3 * v + 2] * jaw[3 * v + 2]); };
        for (size_t v = 0; v < n; v++)
            if (skin[v] && std::fabs(rest[3 * v]) < 0.003f && rest[3 * v + 2] > front) {
                middle.push_back((int) v);
                most = std::fmax(most, travel((int) v));
            }
        int upper = -1, lower = -1;
        float nearest = 1e30f;
        for (int a : middle) {
            if (travel(a) <= 0.6f * most) continue;                      // a: rides the jaw
            for (int b : middle) {
                if (travel(b) >= 0.08f * most) continue;                 // b: does not
                float dx = rest[3 * a] - rest[3 * b], dy = rest[3 * a + 1] - rest[3 * b + 1], dz = rest[3 * a + 2] - rest[3 * b + 2];
                float far = dx * dx + dy * dy + dz * dz;
                if (far < nearest) { nearest = far; lower = a; upper = b; }
            }
        }
        if (upper < 0) return;
        lipGapMM = (rest[3 * upper + 1] - rest[3 * lower + 1]) * 1000.0f;                 // y is up
        float perUnit = (shut[3 * upper + 1] - shut[3 * lower + 1]) * 1000.0f;            // mm one unit of mouthClose opens the lips (negative)
        if (lipGapMM > 0.1f && perUnit < -1e-3f) lipDose = (lipGapMM + 0.2f) / -perUnit;
        lipPerShape.resize(shapeCount);
        for (size_t k = 0; k < shapeCount; k++) {
            const float* d = (const float*) deltas.data() + k * n * 3;
            lipPerShape[k] = (d[3 * upper + 1] - d[3 * lower + 1]) * 1000.0f;
        }
        // The upper incisors' edge: the lowest point of the teeth the jaw does not carry, at the midline.
        int edge = -1;
        for (const Part& p : job.parts)
            if (p.material == "mouth" && p.name.find("Teeth") != std::string::npos)
                for (size_t i = p.offset; i < p.offset + p.count && i < indices.size() / 4; i++) {
                    const int v = (int) index[i];
                    if (std::fabs(rest[3 * v]) < 0.008f && travel(v) < 0.4f * most && (edge < 0 || rest[3 * v + 1] < rest[3 * edge + 1])) edge = v;
                }
        if (edge < 0) return;
        upperRestMM = (rest[3 * upper + 1] - rest[3 * edge + 1]) * 1000.0f;
        upperPerShape.resize(shapeCount);
        for (size_t k = 0; k < shapeCount; k++) {
            const float* d = (const float*) deltas.data() + k * n * 3;
            upperPerShape[k] = (d[3 * upper + 1] - d[3 * edge + 1]) * 1000.0f;
        }
    }

    // For every blendshape, one vertex that stands for where it acts: of the vertices it moves at least
    // half as far as the one it moves most, the one nearest their middle. Skin that faces forward is
    // preferred, so that the point is on the front of the face rather than under the chin (where the jaw
    // moves most), on the teeth or on the tongue; then any skin; then anything.
    void findAnchors() {
        const size_t n = (size_t) job.vertexCount;
        const float* rest = (const float*) positions.data();
        const float* facing = (const float*) normals.data();
        const uint32_t* index = (const uint32_t*) indices.data();
        std::vector<uint8_t> skin(n, 0);
        for (const Part& p : job.parts)
            if (p.material == "skin")
                for (size_t i = p.offset; i < p.offset + p.count && i < indices.size() / 4; i++) skin[index[i]] = 1;
        anchorVertex.assign(shapeCount, -1);
        std::vector<float> moved(n);
        for (size_t k = 0; k < shapeCount; k++) {
            const float* d = (const float*) deltas.data() + k * n * 3;
            for (int pass = 0; pass < 3 && anchorVertex[k] < 0; pass++) {
                float most = 0;
                for (size_t v = 0; v < n; v++) {
                    bool left_out = (pass < 2 && !skin[v]) || (pass == 0 && facing[3 * v + 2] < 0.3f);      // the head looks along +z
                    moved[v] = left_out ? 0.0f : d[3 * v] * d[3 * v] + d[3 * v + 1] * d[3 * v + 1] + d[3 * v + 2] * d[3 * v + 2];
                    most = std::fmax(most, moved[v]);
                }
                if (most < 1e-12f) continue;
                double middle[3] = {0, 0, 0}, total = 0;
                for (size_t v = 0; v < n; v++)
                    if (moved[v] >= 0.25f * most) {
                        for (int c = 0; c < 3; c++) middle[c] += (double) moved[v] * rest[3 * v + c];
                        total += moved[v];
                    }
                double best = 1e30;
                for (size_t v = 0; v < n; v++)
                    if (moved[v] >= 0.25f * most) {
                        double dx = rest[3 * v] - middle[0] / total, dy = rest[3 * v + 1] - middle[1] / total, dz = rest[3 * v + 2] - middle[2] / total;
                        double far = dx * dx + dy * dy + dz * dz;
                        if (far < best) { best = far; anchorVertex[k] = (int) v; }
                    }
            }
        }
    }

    // Once the avatar is on the graphics chip the processor keeps only what it uses while drawing: the rest shape and
    // its tangent frames (the blendshapes move them, see upload), the shapes' moves, the hair's rest shapes and, for
    // anchors, the anchor vertices' normals and how far each shape moves them. The rest was kept for as long as the
    // avatar was loaded: the textures as read from their files, the hair's and the lashes' files, every shape's
    // move of every vertex, the room's light. On the Mac, an avatar with scanned hair, that was some 60 MB
    // (14 Dec 2026). flushAndWait makes sure Filament has run the commands that copy them.
    void letGo() {
        const size_t n = (size_t) job.vertexCount;
        const float* normal = (const float*) normals.data();
        const float* delta = (const float*) deltas.data();
        anchorNormal.assign(shapeCount * 3, 0.0f);
        anchorDeltas.assign(shapeCount * shapeCount * 3, 0.0f);
        for (size_t k = 0; k < shapeCount; k++) {
            const int v = k < anchorVertex.size() ? anchorVertex[k] : -1;
            if (v < 0) continue;
            for (int c = 0; c < 3; c++) anchorNormal[3 * k + c] = normal[3 * (size_t) v + c];
            for (size_t j = 0; j < shapeCount; j++)
                for (int c = 0; c < 3; c++) anchorDeltas[(k * shapeCount + j) * 3 + c] = delta[(j * n + (size_t) v) * 3 + c];
        }
        engine->flushAndWait();
        auto drop = [](auto& v) { std::decay_t<decltype(v)>().swap(v); };      // clear() would keep the memory
        drop(normals); drop(uvs); drop(indices); drop(deltas); drop(colors); drop(iblData); drop(skyData);
        drop(pixels); drop(lashData);
        for (auto& piece : hairPieces) { drop(piece->data); drop(piece->pixels); }
        for (auto& entry : bodyPictures) drop(entry.second);
        drop(bodyFrames);
        if (body) { drop(body->normals); drop(body->uvs); drop(body->boneOf); drop(body->weightOf); drop(body->indices); }
    }

    // ---- the mesh itself (Renderer::setMeshView) -----------------------------------------------------------------------
    // Nothing of it exists until it is asked for: the indices are read from the avatar's files again then.
    struct MeshPiece { MeshPart about; VertexBuffer* vertices; std::vector<uint32_t> triangles; };
    std::vector<MeshPiece> mesh;
    utils::Entity meshFill, meshLines, meshPoints;
    std::vector<MaterialInstance*> lineLooks;
    bool meshBuilt = false;
    MeshView meshShown = MeshView::Off;

    void meshPieces() {
        if (!mesh.empty()) return;
        // Which vertices of a piece are drawn, at how many places, and how many of them the shapes move.
        auto count = [](MeshPiece& piece, const float* rest, size_t n, const std::vector<Moves>& moves) {
            std::vector<uint8_t> used(n, 0);
            for (uint32_t v : piece.triangles) used[v] = 1;
            std::map<std::tuple<float, float, float>, int> places;
            for (size_t v = 0; v < n; v++) if (used[v]) { piece.about.vertices++; places[{rest[3 * v], rest[3 * v + 1], rest[3 * v + 2]}]++; }
            for (const Moves& m : moves) for (uint32_t v : m.vertex) if (v < n && used[v] == 1) { used[v] = 2; piece.about.moved++; }
            piece.about.points = places.size();
            piece.about.triangles = piece.triangles.size() / 3;
        };
        auto add = [&](const char* name, float3 color, VertexBuffer* vertices) -> MeshPiece& {
            for (MeshPiece& piece : mesh) if (piece.about.name == name) return piece;
            mesh.push_back({});
            mesh.back().about.name = name;
            for (int k = 0; k < 3; k++) mesh.back().about.color[k] = color[k];
            mesh.back().vertices = vertices;
            return mesh.back();
        };
        const std::string& shared = job.staticDir.empty() ? job.dir : job.staticDir;
        const std::vector<uint8_t> file = readFile(shared + "/indices.u32");
        const uint32_t* index = (const uint32_t*) file.data();
        for (const Part& part : job.parts) {
            const bool eye = part.material == "eye", mouth = part.material == "mouth", teeth = part.name.find("Teeth") != std::string::npos;
            MeshPiece& piece = eye ? add("eyes", {0.45f, 0.85f, 1.0f}, avatarVertices) : teeth ? add("teeth", {1.0f, 0.95f, 0.75f}, avatarVertices)
                             : mouth ? add("gums", {1.0f, 0.42f, 0.50f}, avatarVertices)
                             : part.name.find("Face") != std::string::npos ? add("face", {0.38f, 0.90f, 0.55f}, avatarVertices)
                             : add("body", {0.98f, 0.72f, 0.35f}, avatarVertices);
            for (size_t i = part.offset; i < part.offset + part.count && i < file.size() / 4; i++) piece.triangles.push_back(index[i]);
        }
        for (MeshPiece& piece : mesh) count(piece, (const float*) positions.data(), (size_t) job.vertexCount, avatarMoves);
        if (hasLashes) {
            const size_t n = lashPositions.size() / 3;
            std::ifstream text(shared + "/lashes.txt");
            const std::vector<uint8_t> data = readFile(shared + "/lashes.u8");
            size_t indicesAt = n * 12 + n * lashTies * 8 + n * 12;
            for (std::string line; std::getline(text, line);) {
                std::istringstream in(line);
                std::string key, material;
                size_t offset, size;
                if (!(in >> key >> material >> offset >> size) || key != "part") continue;
                MeshPiece& piece = material == "lash" ? add("lashes", {0.80f, 0.62f, 1.0f}, lashVertices) : add("lidshade", {0.62f, 0.66f, 0.75f}, lashVertices);
                const uint32_t* at = (const uint32_t*) (data.data() + indicesAt);
                for (size_t i = offset; i < offset + size && indicesAt + (i + 1) * 4 <= data.size(); i++) piece.triangles.push_back(at[i]);
                count(piece, lashPositions.data(), n, lashMoves);
            }
        }
        size_t k = 0;
        for (const Hair& h : job.hair) {
            if (hairPieces.size() != job.hair.size()) break;             // (some were left out: their order is not known)
            HairPiece& from = *hairPieces[k];
            const std::vector<uint8_t> data = readFile(h.mesh[0] == '/' ? h.mesh : job.dir + "/" + h.mesh);
            MeshPiece& piece = add(k == 0 ? "hair" : "crown", k == 0 ? float3{0.95f, 0.55f, 0.95f} : float3{0.55f, 0.62f, 1.0f}, from.vertices);
            const uint32_t* at = (const uint32_t*) (data.data() + (size_t) h.vertexCount * 36);
            if (piece.triangles.empty()) piece.triangles.assign(at, at + h.indexCount);
            count(piece, from.rest.data(), (size_t) h.vertexCount, from.moves);
            if (++k == 2) break;
        }
    }

    IndexBuffer* indexBuffer(std::vector<uint32_t> values) {
        IndexBuffer* ib = IndexBuffer::Builder().indexCount((uint32_t) values.size()).bufferType(IndexBuffer::IndexType::UINT).build(*engine);
        auto* kept = new std::vector<uint32_t>(std::move(values));
        ib->setBuffer(*engine, IndexBuffer::BufferDescriptor(kept->data(), kept->size() * 4, [](void*, size_t, void* user) { delete (std::vector<uint32_t>*) user; }, kept));
        return ib;
    }

    bool buildMesh() {
        if (meshBuilt) return true;
        if (!std::ifstream(job.materials + "/mesh.filamat")) return false;
        meshPieces();
        packages["mesh"] = readFile(job.materials + "/mesh.filamat");
        Material* material = Material::Builder().package(packages["mesh"].data(), packages["mesh"].size()).build(*engine);
        if (!material) throw std::runtime_error("material 'mesh' was not built for this platform");
        materialList.push_back(material);
        auto drawn = [&](float3 color, float lift) {
            MaterialInstance* mi = material->createInstance("mesh");
            mi->setParameter("baseColor", RgbType::sRGB, color);
            mi->setParameter("alpha", 1.0f);
            mi->setParameter("lift", lift);
            mi->setParameter("size", 4.0f);
            instances.push_back(mi);
            return mi;
        };
        MaterialInstance* dark = drawn({0.11f, 0.12f, 0.14f}, 0.0f);
        dark->setDepthWrite(true);                  // (a transparent material's do not, left to themselves)
        // The lids' shadow is a shell in front of the eyes, seen by nobody: counted, not drawn.
        std::vector<MeshPiece> counted;
        for (size_t i = mesh.size(); i-- > 0;) if (mesh[i].about.name == "lidshade") { counted.push_back(std::move(mesh[i])); mesh.erase(mesh.begin() + (long) i); }
        auto entity = [&](utils::Entity& e, int order, auto add) {
            e = utils::EntityManager::get().create();
            RenderableManager::Builder rb(mesh.size());
            rb.boundingBox(reach).culling(false).castShadows(false).receiveShadows(false).priority((uint8_t) order);
            for (size_t i = 0; i < mesh.size(); i++) add(rb, i);
            rb.build(*engine, e);
        };
        using Kind = RenderableManager::PrimitiveType;
        entity(meshFill, 3, [&](RenderableManager::Builder& rb, size_t i) {
            rb.geometry(i, Kind::TRIANGLES, mesh[i].vertices, indexBuffer(mesh[i].triangles)).material(i, dark);
        });
        entity(meshLines, 7, [&](RenderableManager::Builder& rb, size_t i) {
            const std::vector<uint32_t>& t = mesh[i].triangles;
            std::vector<uint64_t> edges;
            edges.reserve(t.size());
            for (size_t k = 0; k + 2 < t.size(); k += 3)
                for (int c = 0; c < 3; c++) {
                    const uint64_t a = t[k + c], b = t[k + (c + 1) % 3];
                    edges.push_back(a < b ? a << 32 | b : b << 32 | a);
                }
            std::sort(edges.begin(), edges.end());
            edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
            std::vector<uint32_t> lines;
            lines.reserve(edges.size() * 2);
            for (uint64_t e : edges) { lines.push_back((uint32_t) (e >> 32)); lines.push_back((uint32_t) e); }
            const float* c = mesh[i].about.color;
            rb.geometry(i, Kind::LINES, mesh[i].vertices, indexBuffer(std::move(lines))).material(i, lineLooks.emplace_back(drawn({c[0], c[1], c[2]}, 0.0006f)));
        });
        entity(meshPoints, 7, [&](RenderableManager::Builder& rb, size_t i) {
            std::vector<uint32_t> v = mesh[i].triangles;
            std::sort(v.begin(), v.end());
            v.erase(std::unique(v.begin(), v.end()), v.end());
            const float* c = mesh[i].about.color;
            rb.geometry(i, Kind::POINTS, mesh[i].vertices, indexBuffer(std::move(v))).material(i, drawn({c[0], c[1], c[2]}, 0.0006f));
        });
        for (MeshPiece& piece : counted) mesh.push_back(std::move(piece));
        meshBuilt = true;
        placeHead();
        for (MeshPiece& piece : mesh) std::vector<uint32_t>().swap(piece.triangles);      // the GPU has its copy
        meshBuilt = true;
        return true;
    }

    bool showMesh(MeshView view) {
        if (view == meshShown) return true;
        if (view != MeshView::Off && !buildMesh()) return false;
        auto show = [&](utils::Entity e, bool on) { if (on) scene->addEntity(e); else scene->remove(e); };
        const bool avatar = view == MeshView::Off || view == MeshView::Over;
        show(avatarEntity, avatar);
        if (body) show(bodyEntity, avatar);
        if (hasLashes) show(lashEntity, avatar);
        for (auto& piece : hairPieces) { show(piece->entity, avatar); if (piece->hasSoft) show(piece->soft, avatar); }
        for (MaterialInstance* mi : lineLooks) mi->setParameter("alpha", view == MeshView::Over ? 0.38f : 1.0f);
        show(meshFill, !avatar);
        show(meshLines, view == MeshView::Over || view == MeshView::Edges);
        show(meshPoints, view == MeshView::Points);
        meshShown = view;
        return true;
    }

    // The hair's thin edges are drawn over its solid part in a second round (hairscan.mat). From so far that a hair's breadth is lost
    // in a pixel, one round cut at a half looks the same, and spares a phone a third of its triangles.
    void hairEdges(bool near) {
        if (near == edgesDrawn) return;
        edgesDrawn = near;
        for (auto& piece : hairPieces) if (piece->hasSoft) {
            piece->look->setParameter("solid", near ? 0.95f : 0.5f);
            if (near) scene->addEntity(piece->soft); else scene->remove(piece->soft);
        }
    }
    bool edgesDrawn = true;

    // `farshadows pcf`: from so far that the softness of a shadow's edge on him is not seen, plain filtered shadows. The soft ones took a
    // quarter of a Galaxy A56's time for a picture of the whole of him in a place (25 Dec 2026).
    void softShadows(bool near) {
        if (near == shadowsSoft || job.shadowType == "pcf") return;
        shadowsSoft = near;
        view->setShadowType(near ? ShadowType::PCSS : ShadowType::PCF);
    }
    bool shadowsSoft = true;

    void placeCamera() {
        float3 target{job.target[0], job.target[1], job.target[2]};
        float distance = job.distance;
        if (body && job.shot != "face") {
            // The whole person, or down to the hips, with a little air; as wide as the arms hang (the lens: 24 mm high).
            const float from = job.shot == "whole" ? body->ground - 0.09f : highest - 0.98f * body->size;
            const float to = highest + (job.shot == "whole" ? 0.10f : 0.07f);
            const float wide = job.shot == "whole" ? 0.85f : 0.72f;
            target = float3{0, (from + to) / 2, 0};
            distance = std::fmax(to - from, wide * (float) height / (float) std::max(width, 1)) * focalNow() / 24.0f * job.shotTimes;
        }
        // The camera follows him about the room. For the whole person it stands still and turns after him, so that the room
        // goes by behind; nearer views go along with him.
        // For a jump it draws back and looks up a little.
        const float3 him{followed[0], 0, followed[1]};
        if (body && job.shot != "face") {
            const float tall = job.shot == "whole" ? highest - body->ground : 0.98f * body->size;
            distance *= 1 + followed[2] / tall;
            target.y += followed[2] / 2;
        } else target.y += followed[2] * 0.8f;
        // Led about by the user he is followed in every view, or he would come too near or go too far off.
        const float along = job.shot == "whole" ? (mover ? mover->led * mover->led * (3 - 2 * mover->led) : 0) : 1;
        const float3 base = target + him * along;
        target += him * (0.8f + 0.2f * along);
        // As he is come nearer to, the camera looks up from his middle to his face.
        if (body && job.shot != "face" && towardsFace > 0) {
            const float lift = towardsFace * (job.target[1] - target.y);
            target.y += lift;
        }
        const float3 round{base.x, target.y, base.z};
        float y = yaw * (float) M_PI / 180.0f, pit = std::clamp(job.pitch + lookDown, -30.0f, 80.0f) * (float) M_PI / 180.0f;
        double3 eye{round.x + distance * std::sin(y) * std::cos(pit), round.y + distance * std::sin(pit),
                    round.z + distance * std::cos(y) * std::cos(pit)};
        double focal = focalNow();
        if (!job.place.empty()) {
            // Inside a room the camera stops at its walls, with a wider lens to keep him as large.
            const double3 way = eye - double3{round};
            double t = 1, near = 1;
            auto stop = [&](double from, double by, double low, double high) {
                if (from + by > high) t = std::min(t, (high - from) / by);
                if (from + by < low) t = std::min(t, (low - from) / by);
                // Led round by hand the camera draws in before a wall and lets go after it, instead of running into it with a jolt.
                if (std::fabs(by) > 1e-6) near += std::pow(std::max((by > 0 ? high - from : low - from) / by, 0.05), -8.0);
            };
            if (placeRoom[1] > placeRoom[0]) {
                stop(round.x, way.x, placeRoom[0], placeRoom[1]);
                stop(round.z, way.z, placeRoom[2], placeRoom[3]);
                stop(round.y, way.y, placeGround + 0.08, placeGround + placeRoom[4]);
            }
            if (orbits) t = std::min(t, std::pow(near, -1 / 8.0));
            t = std::clamp(t, orbits ? 0.12 : 0.3, 1.0);
            eye = double3{round} + way * t;
            focal *= t;
        }
        camera->setLensProjection(focal, (double) width / height, 0.05, job.place.empty() ? 50.0 : 150.0);
        camera->lookAt(eye, double3{target}, double3{0, 1, 0});
        // How many pixels the head is high (some 26 cm with its hair).
        const double head = 0.26 * focal / 24.0 / std::max(length(eye - double3{target}), 0.1) * height;
        hairEdges(edgesDrawn ? head > 330 : head > 380);
        if (job.farShadows == "pcf") softShadows(shadowsSoft ? head > 330 : head > 380);
    }
};

Renderer::Renderer(void* nativeLayer, int width, int height) : impl(new Impl) {
    impl->width = width;
    impl->height = height;
#if defined(__APPLE__)
    impl->engine = Engine::create(Engine::Backend::METAL);
#else
    impl->engine = Engine::create(Engine::Backend::OPENGL);        // OpenGL ES 3 on Android
#endif
    if (!impl->engine) throw std::runtime_error("the graphics engine could not be started");
    impl->swapChain = nativeLayer ? impl->engine->createSwapChain(nativeLayer)
                                  : impl->engine->createSwapChain((uint32_t) width, (uint32_t) height, 0);
    impl->renderer = impl->engine->createRenderer();
    impl->scene = impl->engine->createScene();
    impl->view = impl->engine->createView();
    impl->camera = impl->engine->createCamera(utils::EntityManager::get().create());
    impl->view->setScene(impl->scene);
    impl->view->setCamera(impl->camera);
    impl->view->setViewport({0, 0, (uint32_t) width, (uint32_t) height});
}

Renderer::~Renderer() {
    Impl& s = *impl;
    if (s.engine) {
        // Filament insists on this order: the renderable, then its material instances, then
        // the materials. The renderer, the view, the scene and the swap chain are destroyed here as well: left to the
        // engine, each avatar, scene or look shown left a window-sized block of the GPU's memory behind for as long as the
        // app ran (12.8 MB in a 1782 x 1794 window), and the old windows' surfaces stayed longer (16 Dec 2026). The engine
        // releases the rest (buffers, textures, lights).
        if (s.loaded) {
            s.scene->remove(s.avatarEntity);
            s.engine->destroy(s.avatarEntity);
        }
        if (s.hasLashes) {
            s.scene->remove(s.lashEntity);
            s.engine->destroy(s.lashEntity);
        }
        for (auto& piece : s.hairPieces) {
            s.scene->remove(piece->entity);
            s.engine->destroy(piece->entity);
            if (piece->hasSoft) { s.scene->remove(piece->soft); s.engine->destroy(piece->soft); }
        }
        for (utils::Entity e : s.placePieces) { s.scene->remove(e); s.engine->destroy(e); }
        for (utils::Entity e : {s.bodyEntity, s.groundEntity})
            if (!e.isNull()) { s.scene->remove(e); s.engine->destroy(e); }
        if (s.meshBuilt)
            for (utils::Entity e : {s.meshFill, s.meshLines, s.meshPoints}) { s.scene->remove(e); s.engine->destroy(e); }
        for (Fence* fence : s.onTheirWay) s.engine->destroy(fence);
        for (auto* mi : s.instances) s.engine->destroy(mi);
        for (auto* m : s.materialList) s.engine->destroy(m);
        s.engine->destroy(s.renderer);
        s.engine->destroy(s.view);
        s.engine->destroy(s.scene);
        s.engine->destroy(s.swapChain);
        s.engine->flushAndWait();
        Engine::destroy(&s.engine);
    }
    delete impl;
}

bool Renderer::setMeshView(MeshView view) {
    try { return impl->loaded && impl->showMesh(view); } catch (...) { return false; }
}

std::vector<Renderer::MeshPart> Renderer::meshParts() {
    std::vector<MeshPart> parts;
    if (!impl->loaded) return parts;
    try { impl->meshPieces(); } catch (...) { return parts; }
    for (const auto& piece : impl->mesh) parts.push_back(piece.about);
    return parts;
}

void Renderer::resize(int width, int height) {
    impl->width = width;
    impl->height = height;
    impl->view->setViewport({0, 0, (uint32_t) width, (uint32_t) height});
    if (impl->loaded) {
        impl->camera->setLensProjection(impl->job.focal, (double) width / height, 0.05, 50.0);
        impl->placeCamera();                    // a shot of the body depends on the picture's shape
    }
}

bool Renderer::load(const Job& jobIn, std::string& error) {
    try {
        Impl& s = *impl;
        s.job = jobIn;
        const Job& job = s.job;
        Engine* engine = s.engine;
        auto& em = utils::EntityManager::get();
        View* view = s.view;
        view->setPostProcessingEnabled(true);
        view->setShadowingEnabled(true);
        view->setMultiSampleAntiAliasingOptions({.enabled = job.msaa > 1, .sampleCount = (uint8_t) job.msaa});
        if (job.shadowType == "pcf") {
            view->setShadowType(ShadowType::PCF);
        } else {
            view->setShadowType(ShadowType::PCSS);
            view->setSoftShadowOptions({.penumbraScale = job.shadowSoftness, .penumbraRatioScale = 1.0f});
        }
        // Fewer pixels while the graphics chip does not keep up, as a phone that has grown warm; all of them as soon as it does.
        if (job.adapt > 0 && job.adapt < 1) {
            view->setDynamicResolutionOptions({.minScale = {job.adapt, job.adapt}, .maxScale = {1.0f, 1.0f}, .sharpness = 0.9f, .enabled = true, .homogeneousScaling = true, .quality = QualityLevel::HIGH});
        } else view->setDynamicResolutionOptions({.enabled = false});
        if (job.bloom > 0) view->setBloomOptions({.strength = job.bloom, .enabled = true});
        if (job.vignette > 0) view->setVignetteOptions({.midPoint = 0.6f, .roundness = 0.5f, .feather = 0.6f, .color = {0, 0, 0, 1}, .enabled = true});

        std::map<std::string, ToneMapper*> tones{{"pbrNeutral", &s.neutral}, {"agx", &s.agx}, {"aces", &s.aces}, {"filmic", &s.filmic}, {"linear", &s.linear}};
        ColorGrading* grading = ColorGrading::Builder().toneMapper(tones.count(job.toneName) ? tones[job.toneName] : &s.neutral)
                .contrast(job.contrast).saturation(job.saturation).build(*engine);
        view->setColorGrading(grading);
        s.camera->setLensProjection(job.focal, (double) s.width / s.height, 0.05, 50.0);
        s.camera->setExposure(job.aperture, job.shutter, job.iso);

        // ---- lighting -------------------------------------------------------------------------
        Skybox* sky = nullptr;
        if (!job.ibl.empty() && job.ibl != "-") {
            s.iblData = readFile(job.ibl);
            auto* bundle = new image::Ktx1Bundle(s.iblData.data(), (uint32_t) s.iblData.size());
            float3 sh[9];
            bool hasSh = bundle->getSphericalHarmonics(sh);
            Texture* iblTex = ktxreader::Ktx1Reader::createTexture(engine, bundle, false);     // takes ownership of the bundle
            IndirectLight::Builder b;
            b.reflections(iblTex).intensity(job.iblIntensity)
             .rotation(mat3f::rotation(job.iblRotation * (float) M_PI / 180.0f, float3{0, 1, 0}));
            if (hasSh) b.irradiance(3, sh);
            s.iblTexture = iblTex;
            if (hasSh) s.iblMiddle = sh[0];
            s.indirect = b.build(*engine);
            s.scene->setIndirectLight(s.indirect);
        }
        if (!job.skybox.empty() && job.skybox != "-") {
            s.skyData = readFile(job.skybox);
            auto* bundle = new image::Ktx1Bundle(s.skyData.data(), (uint32_t) s.skyData.size());
            Texture* skyTex = ktxreader::Ktx1Reader::createTexture(engine, bundle, false);
            sky = Skybox::Builder().environment(skyTex).showSun(false).intensity(job.skyIntensity).build(*engine);
        } else {
            sky = Skybox::Builder().color({job.background[0], job.background[1], job.background[2], 1.0f}).build(*engine);
        }
        s.scene->setSkybox(sky);
        for (auto const& l : job.lights) {
            utils::Entity e = em.create();
            // The shadow map is fitted to where the avatar can be (`reach`), which the light sees the same from any
            // camera: its texels lie about a third of a millimetre apart on the face. Fitted as before to all the
            // camera saw up to shadowFar ("stable"), they lay some 2.5 mm apart, and a shadow's edge (the jaw's on the
            // neck, the nose's on the cheek) came out in steps. No LiSPSM, which changes with the camera's direction
            // and would make the edges crawl as the camera turns.
            LightManager::ShadowOptions so; so.mapSize = job.shadowMap ? (uint32_t) job.shadowMap : job.place.empty() || job.shot == "face" ? 2048 : 4096; so.stable = false; so.lispsm = false;
            if (!job.place.empty() && job.shot != "face") so.normalBias = 3.0f;                            // light that grazes the chest speckled it
            so.shadowFar = job.shot == "face" ? job.shadowFar : std::fmax(job.shadowFar, 14.0f);       // the camera stands further off
            LightManager::Builder(LightManager::Type::DIRECTIONAL)
                    .color(Color::toLinear<ACCURATE>(sRGBColor(l.color[0], l.color[1], l.color[2])))
                    .intensity(l.intensity).direction(normalize(float3{l.dir[0], l.dir[1], l.dir[2]})).castShadows(l.shadows).shadowOptions(so)
                    .build(*engine, e);
            s.scene->addEntity(e);
            s.lightEntities.push_back(e);
        }

        // ---- mesh -----------------------------------------------------------------------------
        const std::string& dir = job.dir;
        s.positions = readFile(dir + "/positions.f32");
        {
            const float* p = reinterpret_cast<const float*>(s.positions.data());
            float3 lo{1e9f}, hi{-1e9f};
            for (size_t i = 0; i + 2 < s.positions.size() / 4; i += 3) {
                lo = min(lo, float3{p[i], p[i + 1], p[i + 2]});
                hi = max(hi, float3{p[i], p[i + 1], p[i + 2]});
            }
            if (lo.x <= hi.x) s.reach = Box{(lo + hi) * 0.5f, (hi - lo) * 0.5f + 0.2f};
        }
        s.normals = readFile(dir + "/normals.f32");
        const std::string& shared = job.staticDir.empty() ? dir : job.staticDir;
        // The colour of a part the template colours alike for everyone (its `fixed` parts: the teeth, the gums and
        // tongue, the pupils, the whites) is the template's as it is now, not the copy the avatar's job took when it
        // was made: an avatar made before the template's teeth were given an ivory colour (14 Dec 2026) gets it too.
        {
            std::ifstream templateParts(shared + "/parts.txt");
            for (std::string line; std::getline(templateParts, line);) {
                std::istringstream in(line);
                std::string name, material, kind;
                size_t offset, count;
                float color[3], roughness;
                if (!(in >> name >> material >> offset >> count >> color[0] >> color[1] >> color[2] >> roughness >> kind) || kind != "fixed") continue;
                for (Part& p : s.job.parts)
                    if (p.name == name) { for (int k = 0; k < 3; k++) p.color[k] = color[k]; p.roughness = roughness; }
            }
        }
        s.uvs = readFile(shared + "/uvs.f32");
        s.indices = readFile(shared + "/indices.u32");
        s.deltas = readFile(shared + "/deltas.f32");
        std::vector<uint8_t> ao, thick;
        { std::ifstream f(shared + "/ao.u8", std::ios::binary); if (f) ao = readFile(shared + "/ao.u8"); }
        // How thick the head is behind each vertex, for the light that passes through thin places (ears, the nose's
        // wings): 0 thin, 255 thick (tools/export_core.py, bake_thickness). In the colours' alpha; without the file
        // every vertex is thick and no light passes.
        { std::ifstream f(shared + "/thickness.u8", std::ios::binary); if (f) thick = readFile(shared + "/thickness.u8"); }
        const size_t n = (size_t) job.vertexCount;
        s.shapeCount = (size_t) job.shapeCount;
        if (s.positions.size() != n * 12 || s.normals.size() != n * 12 || s.uvs.size() != n * 8 || s.deltas.size() != s.shapeCount * n * 12)
            throw std::runtime_error("array sizes do not match the job");
        s.readBody();
        s.retractGums();
        s.teethWithLips();
        s.nostrilsWithWings(ao);
        // Filament wants the tangent frame as a quaternion per vertex.
        s.quats.resize(n);
        auto* orientation = geometry::SurfaceOrientation::Builder().vertexCount(n)
                .normals((const float3*) s.normals.data()).build();
        orientation->getQuats(s.quats.data(), n);
        delete orientation;
        s.findAnchors();
        s.measureLips(shared);
        s.findGaze(blendshapeNames(shared));
        s.lastWeights.assign(s.shapeCount, 0.0f);
        s.colors.assign(n * 4, 255);
        if (ao.size() == n) for (size_t i = 0; i < n; i++) s.colors[i * 4] = s.colors[i * 4 + 1] = s.colors[i * 4 + 2] = ao[i];
        if (thick.size() == n) for (size_t i = 0; i < n; i++) s.colors[i * 4 + 3] = thick[i];
        s.eyeCoordinates();
        s.findLids();
        s.mouthDepth();
        s.mouthLining(ao);
        s.findGums();
        if (!job.exportDir.empty()) s.exportMesh(job.exportDir);

        VertexBuffer* vb = VertexBuffer::Builder().vertexCount((uint32_t) n).bufferCount(4)
                .attribute(VertexAttribute::POSITION, 0, VertexBuffer::AttributeType::FLOAT3)
                .attribute(VertexAttribute::TANGENTS, 1, VertexBuffer::AttributeType::FLOAT4)
                .attribute(VertexAttribute::UV0, 2, VertexBuffer::AttributeType::FLOAT2)
                .attribute(VertexAttribute::COLOR, 3, VertexBuffer::AttributeType::UBYTE4).normalized(VertexAttribute::COLOR)
                .build(*engine);
        vb->setBufferAt(*engine, 0, VertexBuffer::BufferDescriptor(s.positions.data(), s.positions.size()));
        vb->setBufferAt(*engine, 1, VertexBuffer::BufferDescriptor(s.quats.data(), n * sizeof(quatf)));
        vb->setBufferAt(*engine, 2, VertexBuffer::BufferDescriptor(s.uvs.data(), s.uvs.size()));
        vb->setBufferAt(*engine, 3, VertexBuffer::BufferDescriptor(s.colors.data(), s.colors.size()));
        IndexBuffer* ib = IndexBuffer::Builder().indexCount((uint32_t) (s.indices.size() / 4))
                .bufferType(IndexBuffer::IndexType::UINT).build(*engine);
        ib->setBuffer(*engine, IndexBuffer::BufferDescriptor(s.indices.data(), s.indices.size()));

        // Blendshapes: applied on the processor when the weights are set (see Moves).
        s.avatarVertices = vb;
        s.avatarMoves = Impl::movesOf((const float*) s.deltas.data(), s.shapeCount, n);

        // ---- materials ------------------------------------------------------------------------
        std::map<std::string, Material*> mats;
        for (auto name : {"skin", "eye", "mouth"}) {
            s.packages[name] = readFile(job.materials + "/" + name + ".filamat");
            mats[name] = Material::Builder().package(s.packages[name].data(), s.packages[name].size()).build(*engine);
            if (!mats[name]) throw std::runtime_error(std::string("material '") + name + "' was not built for this platform");
            s.materialList.push_back(mats[name]);
        }
        std::vector<MaterialInstance*>& instances = s.instances;
        TextureSampler sampler(TextureSampler::MinFilter::LINEAR_MIPMAP_LINEAR, TextureSampler::MagFilter::LINEAR, TextureSampler::WrapMode::REPEAT);
        sampler.setAnisotropy(8);
        float3 sssColor{job.sssColor[0], job.sssColor[1], job.sssColor[2]};
        Texture* irisTexture = nullptr;
        float3 scleraColor{0.8f, 0.78f, 0.76f};
        std::map<const Part*, size_t> skinPictures;             // which of `pixels` each part of the skin has
        for (auto const& p : job.parts) {
            if (!mats.count(p.material)) throw std::runtime_error("unknown material " + p.material);
            MaterialInstance* mi = mats[p.material]->createInstance(p.name.c_str());
            float3 color{p.color[0], p.color[1], p.color[2]};
            if (p.material == "skin") {
                Texture* tex;
                float3 lips{-1.0f};
                if (p.texture != "-") {
                    s.pixels.push_back(readFile(p.texture));
                    if (s.pixels.back().size() != (size_t) p.texW * p.texH * 4) throw std::runtime_error("texture size does not match the job: " + p.texture);
                    lips = s.lipColor(p, s.pixels.back());
                    skinPictures[&p] = s.pixels.size() - 1;
                    tex = Texture::Builder().width((uint32_t) p.texW).height((uint32_t) p.texH).levels(0xff)
                            .sampler(Texture::Sampler::SAMPLER_2D).format(Texture::InternalFormat::SRGB8_A8)
                            .usage(Texture::Usage::DEFAULT | Texture::Usage::GEN_MIPMAPPABLE).build(*engine);
                    tex->setImage(*engine, 0, Texture::PixelBufferDescriptor(s.pixels.back().data(), s.pixels.back().size(),
                            Texture::Format::RGBA, Texture::Type::UBYTE));
                    tex->generateMipmaps(*engine);
                } else {            // a part of the skin without a photo texture: one flat texel
                    s.pixels.push_back({(uint8_t) (color.x * 255), (uint8_t) (color.y * 255), (uint8_t) (color.z * 255), 255});
                    tex = Texture::Builder().width(1).height(1).levels(1).sampler(Texture::Sampler::SAMPLER_2D)
                            .format(Texture::InternalFormat::SRGB8_A8).build(*engine);
                    tex->setImage(*engine, 0, Texture::PixelBufferDescriptor(s.pixels.back().data(), 4, Texture::Format::RGBA, Texture::Type::UBYTE));
                }
                mi->setParameter("albedo", tex, sampler);
                // Its relief and roughness, from the same picture.
                const bool relief = job.relief > 0 && p.texture != "-";
                const float mm = relief ? s.skinPerTexel(p) : 1;
                const int fineW = relief ? p.texW : 1, fineH = relief ? p.texH : 1;
                s.pixels.push_back(relief ? skinsurface::make(s.pixels.back().data(), p.texW, p.texH, mm, p.name == "M_Face") : std::vector<uint8_t>{128, 128, 128, 255});
                Texture* fine = Texture::Builder().width((uint32_t) fineW).height((uint32_t) fineH).levels(relief ? 0xff : 1).sampler(Texture::Sampler::SAMPLER_2D)
                        .format(Texture::InternalFormat::RGBA8).usage(Texture::Usage::DEFAULT | Texture::Usage::GEN_MIPMAPPABLE).build(*engine);
                fine->setImage(*engine, 0, Texture::PixelBufferDescriptor(s.pixels.back().data(), s.pixels.back().size(), Texture::Format::RGBA, Texture::Type::UBYTE));
                if (relief) fine->generateMipmaps(*engine);
                mi->setParameter("surface", fine, sampler);
                mi->setParameter("relief", float2{skinsurface::SLOPE * mm * (float) fineW, relief ? job.relief : 0.0f});
                mi->setParameter("lipColor", lips);
                mi->setParameter("roughness", job.skinRoughness);
                mi->setParameter("thickness", job.thickness);
                mi->setParameter("subsurfaceColor", RgbType::sRGB, sssColor);
                mi->setParameter("subsurfacePower", job.sssPower);
                mi->setParameter("aoStrength", job.aoStrength);
            } else if (p.material == "eye") {
                if (!irisTexture) {             // one picture of the iris for every part of both eyes
                    float white[3] = {0.80f, 0.78f, 0.76f}, iris[3] = {0.3f, 0.22f, 0.15f};
                    if (job.sclera[0] >= 0) for (int k = 0; k < 3; k++) white[k] = job.sclera[k];
                    for (const Part& q : job.parts)
                        if (q.name.size() > 5 && q.name.compare(q.name.size() - 5, 5, ":iris") == 0)
                            for (int k = 0; k < 3; k++) iris[k] = q.color[k];
                    int side = 128;
                    if (!job.irisTexture.empty() && job.irisSide > 0) {
                        s.pixels.push_back(readFile(job.irisTexture[0] == '/' ? job.irisTexture : job.dir + "/" + job.irisTexture));
                        side = job.irisSide;
                        if (s.pixels.back().size() != (size_t) side * side * 4) throw std::runtime_error("iris picture size does not match the job: " + job.irisTexture);
                    } else {
                        s.pixels.push_back(Impl::paintedIris(side, iris, white));
                    }
                    irisTexture = Texture::Builder().width((uint32_t) side).height((uint32_t) side).levels(0xff)
                            .sampler(Texture::Sampler::SAMPLER_2D).format(Texture::InternalFormat::SRGB8_A8)
                            .usage(Texture::Usage::DEFAULT | Texture::Usage::GEN_MIPMAPPABLE).build(*engine);
                    irisTexture->setImage(*engine, 0, Texture::PixelBufferDescriptor(s.pixels.back().data(), s.pixels.back().size(),
                            Texture::Format::RGBA, Texture::Type::UBYTE));
                    irisTexture->generateMipmaps(*engine);
                    for (int k = 0; k < 3; k++) scleraColor[k] = white[k];
                }
                mi->setParameter("iris", irisTexture, TextureSampler(TextureSampler::MinFilter::LINEAR_MIPMAP_LINEAR, TextureSampler::MagFilter::LINEAR,
                                                                    TextureSampler::WrapMode::CLAMP_TO_EDGE));
                mi->setParameter("irisRadius", s.irisRadius);
                mi->setParameter("scleraColor", RgbType::sRGB, scleraColor);
                mi->setParameter("roughness", p.roughness);
                mi->setParameter("aoStrength", job.aoStrength);
                if (mats["eye"]->hasParameter("groove")) mi->setParameter("groove", 0.28f);
            } else {
                // The person's own teeth (tools/own_teeth.py): a picture over the part, in its place of the one colour.
                Texture* picture;
                const bool own = p.texture != "-";
                if (own) {
                    s.pixels.push_back(readFile(p.texture));
                    if (s.pixels.back().size() != (size_t) p.texW * p.texH * 4) throw std::runtime_error("texture size does not match the job: " + p.texture);
                } else {
                    s.pixels.push_back({255, 255, 255, 255});
                }
                picture = Texture::Builder().width(own ? (uint32_t) p.texW : 1).height(own ? (uint32_t) p.texH : 1).levels(own ? 0xff : 1)
                        .sampler(Texture::Sampler::SAMPLER_2D).format(Texture::InternalFormat::SRGB8_A8)
                        .usage(own ? Texture::Usage::DEFAULT | Texture::Usage::GEN_MIPMAPPABLE : Texture::Usage::DEFAULT).build(*engine);
                picture->setImage(*engine, 0, Texture::PixelBufferDescriptor(s.pixels.back().data(), s.pixels.back().size(),
                        Texture::Format::RGBA, Texture::Type::UBYTE));
                if (own) picture->generateMipmaps(*engine);
                mi->setParameter("picture", picture, own ? sampler : TextureSampler(TextureSampler::MinFilter::NEAREST, TextureSampler::MagFilter::NEAREST));
                if (own) mi->setParameter("baseColor", float3{1.0f});
                else mi->setParameter("baseColor", RgbType::sRGB, color);
                mi->setParameter("roughness", p.roughness);
                mi->setParameter("shade", 1.0f);
                mi->setParameter("front", 1.0f);
                const bool teeth = p.name.find("Teeth") != std::string::npos || p.name.find("teeth") != std::string::npos;
                // The film of saliva (mouth.mat, 16 Dec 2026): smooth and full over the enamel, which mirrors small sharp
                // lights; rougher and less over the gums and the tongue, whose surface is soft and, on the tongue, furred.
                if (mats["mouth"]->hasParameter("bounce")) mi->setParameter("bounce", teeth ? float3{1.0f, 0.38f, 0.34f} : float3{1.0f});      // the gums and the tongue are red already
                if (mats["mouth"]->hasParameter("wet")) {
                    mi->setParameter("wet", teeth ? 1.0f : 0.7f);
                    mi->setParameter("film", teeth ? 0.06f : 0.2f);
                }
                s.mouthInstances.push_back(mi);
                s.mouthIsTeeth.push_back(teeth);
            }
            instances.push_back(mi);
        }

        s.avatarEntity = em.create();
        RenderableManager::Builder rb(job.parts.size());
        rb.boundingBox(s.reach).culling(false).castShadows(true).receiveShadows(true);
        for (size_t i = 0; i < job.parts.size(); i++) {
            rb.geometry(i, RenderableManager::PrimitiveType::TRIANGLES, vb, ib, job.parts[i].offset, job.parts[i].count)
              .material(i, instances[i]);
        }
        rb.build(*engine, s.avatarEntity);
        s.scene->addEntity(s.avatarEntity);
        if (job.lashes) s.lashes(shared, job.materials);
        s.hair(job.materials);
        s.highest = s.reach.center.y + s.reach.halfExtent.y - 0.2f;
        for (const auto& piece : s.hairPieces) for (size_t i = 1; i < piece->rest.size(); i += 3) s.highest = std::fmax(s.highest, piece->rest[i]);
        if (s.body) {
            std::map<const Part*, const std::vector<uint8_t>*> pictures;
            for (const auto& [part, k] : skinPictures) pictures[part] = &s.pixels[k];
            s.buildBody(s.skinColour(pictures));
        }
        if (!job.place.empty()) s.buildPlace();
        s.prepareTurn();
        s.letGo();
        s.moved = s.changed = false;
        s.loaded = true;
        s.placeCamera();
        s.poseBody();
        std::vector<float> zero(s.shapeCount, 0.0f);
        setWeights(zero.data(), zero.size());
        if (job.meshView > 0 && job.meshView <= 3 && !s.showMesh((MeshView) job.meshView)) throw std::runtime_error("the mesh cannot be drawn: mesh.filamat is missing");
        return true;
    } catch (...) {
        const avc::Caught e;
        error = e.what();
        return false;
    }
}

void Renderer::setWeights(const float* weights, size_t count) {
    Impl& s = *impl;
    if (!s.loaded) return;
    std::vector<float> w(s.shapeCount, 0.0f);
    for (size_t i = 0; i < count && i < w.size(); i++) w[i] = weights[i];
    if (s.closeIndex >= 0) w[(size_t) s.closeIndex] += s.lipDose;      // the lips at rest are shut (see lipSeal)
    for (const auto& held : s.restDoses) w[held.first] = held.second + (1.0f - held.second) * w[held.first];
    if (w != s.lastWeights || !s.moved) s.changed = true;
    s.lastWeights = w;
    // The mouth's inside. How dark it is depends on how far the inner lips are apart in this pose (so that teeth
    // bared by a smile are lit like teeth bared by the jaw; by the jaw alone where the lips were not measured: a
    // jaw opens them 33 mm per unit) and on how deep in the mouth a point is (mouthDepth):
    //   the back of the mouth is dark while the lips are nearly shut and brightens slowly, to `inside` at about 10 mm;
    //   the front teeth are lit as soon as the lips part (full at 4 mm): a mouth opened a little shows white
    //   teeth before a dark mouth, not grey teeth; the gums and the tongue's tip follow more slowly (to `inside` at 12 mm).
    float jaw = s.job.jawIndex >= 0 && (size_t) s.job.jawIndex < w.size() ? w[(size_t) s.job.jawIndex] : 0.0f;
    float apart = 33.0f * std::fmax(jaw, 0.0f);
    if (!s.lipPerShape.empty()) {
        apart = s.lipGapMM;
        for (size_t k = 0; k < w.size(); k++) apart += w[k] * s.lipPerShape[k];
        apart = std::fmax(apart, 0.0f);
    }
    auto rise = [](float x, float from, float to) {
        float t = std::fmin(std::fmax((x - from) / (to - from), 0.0f), 1.0f);
        return t * t * (3 - 2 * t);
    };
    // The gums and the inside of the mouth get at most `inside` (14 Dec 2026): lit as fully as the teeth, the gum
    // between the upper teeth showed as bright red points over a bared smile, and the tongue as a lit red floor with
    // the jaw a little open, where a person's mouth is in the lips' and the teeth's shade (in the user's own
    // pictures no gum shows and the mouth's inside is dark).
    const float dark = 0.22f, lit = 0.85f, inside = 0.55f;
    float deep = std::fmin(inside, dark + 0.0335f * apart);
    float teeth = std::fmax(deep, dark + (lit - dark) * rise(apart, 0.5f, 4.0f));
    float gums = std::fmax(deep, dark + (inside - dark) * rise(apart, 2.0f, 12.0f));
    for (size_t i = 0; i < s.mouthInstances.size(); i++) {
        const bool tooth = i < s.mouthIsTeeth.size() && s.mouthIsTeeth[i];
        s.mouthInstances[i]->setParameter("shade", tooth ? 0.14f * deep : deep);        // the back teeth: in the cheek's shade (mouthDepth)
        s.mouthInstances[i]->setParameter("front", tooth ? teeth : gums);
    }
}

void Renderer::setOrbit(float pitch, float towardsFace, bool orbits) {
    impl->lookDown = pitch;
    impl->towardsFace = std::clamp(towardsFace, 0.0f, 1.0f);
    impl->orbits = orbits;
    if (impl->loaded) impl->placeCamera();
}

void Renderer::setYaw(float degrees) {
    impl->yaw = degrees;
    if (impl->loaded) impl->placeCamera();
}

void Renderer::setHeadPose(float yaw, float pitch, float roll) {
    Impl& s = *impl;
    if (s.pose[0] == yaw && s.pose[1] == pitch && s.pose[2] == roll) return;
    s.pose[0] = yaw; s.pose[1] = pitch; s.pose[2] = roll;
    s.posed();
    if (s.loaded && s.moved) s.changed = true;
}

void Renderer::setBodyWeights(const float* weights, size_t count) {
    Impl& s = *impl;
    if (!s.loaded || !s.body) return;
    std::vector<float> w(s.bodyWeights.size(), 0.0f);
    for (size_t i = 0; i < count && i < w.size(); i++) w[i] = weights[i];
    if (w == s.bodyWeights) return;
    s.bodyWeights = w;
    s.poseBody();
}

void Renderer::moveBody(const BodyMotion& wanted, const float* weights, size_t count, float seconds, float head[3]) {
    Impl& s = *impl;
    for (int k = 0; k < 3; k++) head[k] = 0;
    if (!s.loaded || !s.body) return;
    // The way he is led is the picture's: right, and into it.
    BodyMotion here = wanted;
    const float y = s.yaw * (float) M_PI / 180.0f, c = std::cos(y), n = std::sin(y);
    here.steer[0] = wanted.steer[0] * c - wanted.steer[1] * n;
    here.steer[1] = -wanted.steer[0] * n - wanted.steer[1] * c;
    const std::vector<float> now = s.mover->advance(here, std::vector<float>(weights, weights + count), seconds);
    setBodyWeights(now.data(), now.size());
    for (int k = 0; k < 3; k++) head[k] = s.mover->head[k];
    const float follow[4] = {s.mover->focus[0], s.mover->focus[1], s.mover->room, s.mover->led};
    if (!std::equal(follow, follow + 4, s.followed)) {
        std::copy(follow, follow + 4, s.followed);
        s.placeCamera();
    }
}

void Renderer::setDistance(float metres, float shotTimes) {
    impl->job.distance = metres;
    impl->job.shotTimes = shotTimes;
    if (impl->loaded) impl->placeCamera();
}

void Renderer::bodyPlace(float place[3]) const {
    const BodyMover* m = impl->mover.get();
    place[0] = m ? m->x() : 0; place[1] = m ? m->z() : 0; place[2] = m ? m->heading() : 0;
}

void Renderer::setBodyPlace(const float place[3]) { if (impl->mover) impl->mover->place(place[0], place[1], place[2]); }

bool Renderer::hasBody() const { return impl->loaded && impl->body != nullptr; }

Lighting Renderer::lighting() const {
    const Job& job = impl->job;
    Lighting l;
    if (!job.lights.empty()) {
        const Light& key = job.lights[0];
        float3 to = -normalize(float3{key.dir[0], key.dir[1], key.dir[2]});      // towards the light
        l.azimuth = std::atan2(to.x, to.z) * 180.0f / (float) M_PI;
        l.elevation = std::asin(std::clamp(to.y, -1.0f, 1.0f)) * 180.0f / (float) M_PI;
        l.lux = key.intensity;
        for (int k = 0; k < 3; k++) l.color[k] = key.color[k];
        l.shadows = key.shadows;
    }
    l.softness = job.shadowSoftness;
    l.room = job.iblIntensity;
    return l;
}

void Renderer::setLighting(const Lighting& l) {
    Impl& s = *impl;
    Job& job = s.job;
    const float a = l.azimuth * (float) M_PI / 180.0f, e = l.elevation * (float) M_PI / 180.0f;
    const float3 dir = -float3{std::sin(a) * std::cos(e), std::sin(e), std::cos(a) * std::cos(e)};
    if (!job.lights.empty()) {
        Light& key = job.lights[0];
        key.dir[0] = dir.x; key.dir[1] = dir.y; key.dir[2] = dir.z;
        key.intensity = l.lux;
        for (int k = 0; k < 3; k++) key.color[k] = l.color[k];
        key.shadows = l.shadows;
    }
    job.shadowSoftness = l.softness;
    job.iblIntensity = l.room;
    if (!s.loaded) return;
    if (!s.lightEntities.empty()) {
        auto& lm = s.engine->getLightManager();
        auto i = lm.getInstance(s.lightEntities[0]);
        lm.setDirection(i, dir);
        lm.setIntensity(i, l.lux);
        lm.setColor(i, Color::toLinear<ACCURATE>(sRGBColor(l.color[0], l.color[1], l.color[2])));
        lm.setShadowCaster(i, l.shadows);
    }
    if (job.shadowType != "pcf") s.view->setSoftShadowOptions({.penumbraScale = l.softness, .penumbraRatioScale = 1.0f});
    if (s.indirect) s.indirect->setIntensity(l.room);
    s.lightPlace();
    s.lightHim(true);
    if (s.body) s.poseBody();                   // the shadow on or off
}

void Renderer::lipSeal(float& gapMM, float& dose) const {
    gapMM = impl->lipGapMM;
    dose = impl->lipDose;
}

size_t Renderer::lipOpening(float* out, size_t shapes) const {
    const Impl& s = *impl;
    if (!out) return 0;
    const size_t n = std::min(shapes, s.lipPerShape.size());
    for (size_t k = 0; k < n; k++) out[k] = s.lipPerShape[k];
    return n;
}

float Renderer::resolution() const { const auto s = impl->view->getLastDynamicResolutionScale(); return std::min(s.x, s.y); }

size_t Renderer::upperTeeth(float* out, size_t shapes, float& restMM) const {
    const Impl& s = *impl;
    restMM = s.upperRestMM;
    if (!out) return 0;
    const size_t n = std::min(shapes, s.upperPerShape.size());
    for (size_t k = 0; k < n; k++) out[k] = s.upperPerShape[k];
    return n;
}

size_t Renderer::anchors(float* out, size_t shapes) const {
    const Impl& s = *impl;
    if (!s.loaded || !out) return 0;
    const size_t count = std::min(shapes, s.shapeCount);
    const float* rest = (const float*) s.positions.data();
    const math::mat4 clip = s.camera->getProjectionMatrix() * s.camera->getViewMatrix();
    const math::double3 eye = s.camera->getPosition();
    for (size_t k = 0; k < count; k++) {
        int v = k < s.anchorVertex.size() ? s.anchorVertex[k] : -1;
        out[3 * k] = out[3 * k + 1] = out[3 * k + 2] = 0;
        if (v < 0) continue;
        math::double3 p{rest[3 * v], rest[3 * v + 1], rest[3 * v + 2]};
        for (size_t j = 0; j < s.shapeCount; j++) {           // the face as it is posed now
            float w = s.lastWeights[j];
            if (w == 0) continue;
            const float* d = s.anchorDeltas.data() + (k * s.shapeCount + j) * 3;
            p += math::double3{d[0], d[1], d[2]} * (double) w;
        }
        float3 facing{s.anchorNormal[3 * k], s.anchorNormal[3 * k + 1], s.anchorNormal[3 * k + 2]};
        if (s.body) { p = math::double3{s.chest.turn * float3{p} + s.chest.move}; facing = s.chest.turn * facing; }
        math::double4 c = clip * math::double4{p.x, p.y, p.z, 1.0};
        if (c.w <= 1e-9) continue;
        out[3 * k] = (float) (c.x / c.w * 0.5 + 0.5);
        out[3 * k + 1] = (float) (0.5 - c.y / c.w * 0.5);
        math::double3 towards = eye - p;
        out[3 * k + 2] = facing.x * towards.x + facing.y * towards.y + facing.z * towards.z > 0 ? 1.0f : 0.0f;
    }
    return count;
}

void Renderer::setFramesAhead(int frames) {
    Impl& s = *impl;
    s.framesAhead = std::max(frames, 0);
    if (s.framesAhead == 0) {
        for (Fence* fence : s.onTheirWay) s.engine->destroy(fence);
        s.onTheirWay.clear();
    }
}

void Renderer::lateness(double& started, double& sent, double& finished, double& shown) const {
    started = sent = finished = shown = -1;
    for (const auto& frame : impl->renderer->getFrameInfoHistory(8)) {      // latest first
        if (frame.beginFrame <= 0 || frame.backendEndFrame <= 0) continue;  // not through yet
        auto since = [&](int64_t t) { return t > 0 ? double(t - frame.beginFrame) * 1e-9 : -1.0; };
        started = since(frame.backendBeginFrame);
        sent = since(frame.backendEndFrame);
        finished = since(frame.gpuFrameComplete);
        shown = since(frame.displayPresent);
        return;
    }
}

bool Renderer::draw(bool force) {
    Impl& s = *impl;
    if (!s.loaded) return false;
    s.handOver();
    // No more than framesAhead frames on their way: wait for the older ones to have been handed to the GPU
    // (a quarter of a second at most each, so that a stalled surface cannot hold the caller for ever).
    while (s.framesAhead > 0 && s.onTheirWay.size() >= size_t(s.framesAhead)) {
        Fence* fence = s.onTheirWay.front();
        s.onTheirWay.pop_front();
        fence->wait(Fence::Mode::FLUSH, 250'000'000ull);
        s.engine->destroy(fence);
    }
    if (!s.renderer->beginFrame(s.swapChain) && !force) return false;
    s.renderer->render(s.view);
    s.renderer->endFrame();
    if (s.framesAhead > 0) s.onTheirWay.push_back(s.engine->createFence());
    s.framesDrawn++;
    return true;
}

void Renderer::drawAndWait() {
    Impl& s = *impl;
    if (!s.loaded) return;
    s.handOver();
    s.renderer->beginFrame(s.swapChain);             // "false" only advises skipping for pacing; draw regardless
    s.renderer->render(s.view);
    s.renderer->endFrame();
    s.engine->flushAndWait();
    s.framesDrawn++;
}

bool Renderer::drawAndRead(std::vector<uint8_t>& rgba) {
    Impl& s = *impl;
    if (!s.loaded) return false;
    s.handOver();
    const size_t bytes = (size_t) s.width * s.height * 4;
    rgba.resize(bytes);
    int passes = s.framesDrawn == 0 ? 4 : 1;         // the first frames let shadow maps and uploads settle
    for (int pass = 0; pass < passes; pass++) {
        bool last = pass == passes - 1;
        volatile bool done = false;
        if (s.renderer->beginFrame(s.swapChain)) {
            s.renderer->render(s.view);
            if (last) {
                s.renderer->readPixels(0, 0, (uint32_t) s.width, (uint32_t) s.height,
                        backend::PixelBufferDescriptor(rgba.data(), bytes, backend::PixelDataFormat::RGBA,
                                backend::PixelDataType::UBYTE,
                                [](void*, size_t, void* user) { *(volatile bool*) user = true; }, (void*) &done));
            }
            s.renderer->endFrame();
        } else if (last) { pass--; usleep(1000); continue; }
        s.engine->flushAndWait();
        if (last) {
            for (int spin = 0; !done && spin < 20000; spin++) { s.engine->pumpMessageQueues(); usleep(200); }
            if (!done) return false;
        }
    }
    s.framesDrawn++;
    // Filament hands the picture back top row first on Metal and on OpenGL ES alike (checked on both).
    return true;
}

static std::string readText(const std::string& path) {
    auto bytes = readFile(path);
    return std::string(bytes.begin(), bytes.end());
}

std::string composeJob(const std::string& avatarFolder, const std::string& resources, const std::string& scene,
                       int width, int height, std::string& error, const std::string& extra) {
    try {
        std::ostringstream job;
        job << "materials " << resources << "\n" << "size " << width << " " << height << "\n" << "msaa 4\n";
        std::string sceneText = readText(resources + "/" + scene + ".scene");
        for (size_t at; (at = sceneText.find("{res}")) != std::string::npos;) sceneText.replace(at, 5, resources);
        job << sceneText << "\n";
        // The scenes frame the head for a picture about as wide as it is tall. In a tall, narrow view the
        // same lens would cut the ears off, so the camera steps back (up to 1.6 times) to keep the head's
        // width. (The iPhone app does the same in AvatarScene.jobText.) `framing <times>` among the extra lines
        // moves it further back or nearer, in the scene's own distances.
        double aspect = height > 0 ? double(width) / height : 1.0;
        double back = aspect < 0.72 ? std::min(0.72 / aspect, 1.6) : 1.0;
        std::string added;
        {
            std::istringstream lines(extra);
            for (std::string extraLine; std::getline(lines, extraLine);) {
                std::istringstream in(extraLine);
                std::string key;
                double times = 0;
                if (in >> key && key == "framing") { if (in >> times && times > 0) back *= times; }
                else added += extraLine + "\n";
            }
        }
        if (back != 1) {
            std::istringstream lines(sceneText);
            for (std::string sceneLine; std::getline(lines, sceneLine);) {
                std::istringstream in(sceneLine);
                std::string key;
                double focal = 0, distance = 0, pitch = 0;
                if (in >> key && key == "lens" && in >> focal >> distance >> pitch) {
                    job << "lens " << focal << " " << distance * back << " " << pitch << "\n";
                    break;
                }
            }
        }
        std::istringstream avatar(readText(avatarFolder + "/avatar.job"));
        std::string line;
        while (std::getline(avatar, line)) {
            std::istringstream in(line);
            std::vector<std::string> f;
            for (std::string word; in >> word;) f.push_back(word);
            if (f.empty()) continue;
            if (f[0] == "lens") {
                continue;                               // the view sets the camera
            } else if (f[0] == "dir") {
                job << "dir " << avatarFolder << "\n";
            } else if (f[0] == "static") {
                job << "static " << resources << "\n";
            } else if (f[0] == "part" && f.size() > 9 && f[9] != "-") {
                size_t slash = f[9].find_last_of('/');
                f[9] = avatarFolder + "/" + (slash == std::string::npos ? f[9] : f[9].substr(slash + 1));
                for (size_t i = 0; i < f.size(); i++) job << (i ? " " : "") << f[i];
                job << "\n";
            } else {
                job << line << "\n";
            }
        }
        job << added;
        return job.str();
    } catch (...) {
        const avc::Caught e;
        error = e.what();
        return "";
    }
}

std::vector<std::string> blendshapeNames(const std::string& resources) {
    std::vector<std::string> names;
    std::ifstream f(resources + "/blendshapes.txt");
    for (std::string name; f >> name;) names.push_back(name);
    return names;
}

std::vector<std::string> bodyControlNames(const std::string& folder) { return Body::controlNames(folder); }

std::vector<std::string> bodyGestureNames(const std::string& folder) {
    try {
        BodyMoves moves;
        moves.read(folder, Body::controlNames(folder));
        return moves.gestures;
    } catch (const std::exception&) { return {}; }
}

bool renderTestSheet(const std::string& avatarFolder, const std::string& resources, const std::string& scene, int side,
                     std::vector<uint8_t>& rgba, std::string& error) {
    try {
        Job job;
        std::string text = composeJob(avatarFolder, resources, scene, side, side, error);
        if (text.empty() || !job.parse(text, error)) return false;
        const auto names = blendshapeNames(resources);
        auto weights = [&](std::initializer_list<std::pair<const char*, float>> named) {
            std::vector<float> w(names.size(), 0.0f);
            for (auto& [name, value] : named)
                for (size_t i = 0; i < names.size(); i++)
                    if (names[i] == name) w[i] = value;
            return w;
        };
        const std::vector<std::pair<float, std::vector<float>>> frames = {
            {0.0f, weights({})},
            {28.0f, weights({{"jawOpen", 0.5f}, {"mouthSmileLeft", 0.6f}, {"mouthSmileRight", 0.6f}})},
            {-25.0f, weights({{"eyeBlinkLeft", 1.0f}, {"eyeBlinkRight", 1.0f}})},
        };
        Renderer renderer(nullptr, side, side);
        if (!renderer.load(job, error)) return false;
        rgba.assign((size_t) side * frames.size() * side * 4, 255);
        std::vector<uint8_t> frame;
        for (size_t k = 0; k < frames.size(); k++) {
            renderer.setWeights(frames[k].second.data(), frames[k].second.size());
            renderer.setYaw(frames[k].first);
            if (!renderer.drawAndRead(frame)) { error = "the picture could not be read back"; return false; }
            for (int y = 0; y < side; y++)
                std::memcpy(rgba.data() + ((size_t) y * side * frames.size() + k * side) * 4, frame.data() + (size_t) y * side * 4, (size_t) side * 4);
        }
        return true;
    } catch (...) {
        const avc::Caught e;
        error = e.what();
        return false;
    }
}

double drawingSpeed(const std::string& avatarFolder, const std::string& resources, const std::string& scene,
                    int width, int height, int frames, std::string& error, const std::string& extra) {
    try {
        Job job;
        std::string text = composeJob(avatarFolder, resources, scene, width, height, error, extra);
        if (text.empty() || !job.parse(text, error)) return -1;
        const auto names = blendshapeNames(resources);
        auto index = [&](const char* name) {
            for (size_t i = 0; i < names.size(); i++) if (names[i] == name) return (int) i;
            return -1;
        };
        const int jaw = index("jawOpen"), blinkL = index("eyeBlinkLeft"), blinkR = index("eyeBlinkRight");
        Renderer renderer(nullptr, width, height);
        if (!renderer.load(job, error)) return -1;
        std::vector<uint8_t> pixels;
        renderer.drawAndRead(pixels);                    // uploads and shadow maps settle before timing
        std::vector<float> w(names.size(), 0.0f);
        timespec t0, t1;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        for (int i = 0; i < frames; i++) {
            float t = i / 30.0f;
            if (jaw >= 0) w[jaw] = std::fmax(0.0f, std::sin(t * 3.1f)) * 0.35f;
            if (blinkL >= 0) w[blinkL] = i % 90 < 4 ? 1.0f : 0.0f;
            if (blinkR >= 0) w[blinkR] = i % 90 < 4 ? 1.0f : 0.0f;
            renderer.setWeights(w.data(), w.size());
            renderer.setYaw(18.0f * std::sin(t * 0.5f));
            renderer.drawAndWait();
        }
        clock_gettime(CLOCK_MONOTONIC, &t1);
        return (t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) * 1e-9;
    } catch (...) {
        const avc::Caught e;
        error = e.what();
        return -1;
    }
}

} // namespace avatar
