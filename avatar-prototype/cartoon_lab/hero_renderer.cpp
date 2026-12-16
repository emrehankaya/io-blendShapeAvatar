#include "hero_renderer.h"

#include <filament/Camera.h>
#include <filament/ColorGrading.h>
#include <filament/Engine.h>
#include <filament/IndexBuffer.h>
#include <filament/IndirectLight.h>
#include <filament/LightManager.h>
#include <filament/Material.h>
#include <filament/MaterialInstance.h>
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
#include <image/Ktx1Bundle.h>
#include <ktxreader/Ktx1Reader.h>
#include <math/mat3.h>
#include <math/mat4.h>
#include <math/quat.h>
#include <math/vec4.h>
#include <utils/EntityManager.h>

#include <dispatch/dispatch.h>
#include <unistd.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>

using namespace filament;
using namespace filament::math;

namespace hero {
namespace {

std::vector<uint8_t> slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) throw std::runtime_error("cannot read " + path);
    std::vector<uint8_t> d((size_t) f.tellg());
    f.seekg(0); f.read((char*) d.data(), (std::streamsize) d.size());
    return d;
}
template <typename T> std::vector<T> array(const std::string& path, size_t count) {
    const auto d = slurp(path);
    if (d.size() != count * sizeof(T)) throw std::runtime_error("the size of " + path + " does not match hero.txt");
    std::vector<T> out(count); std::memcpy(out.data(), d.data(), d.size()); return out;
}
float ease(float a, float b, float x) { const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f); return t * t * (3 - 2 * t); }
float3 unit(float3 v) { const float l = length(v); return l > 1e-12f ? v / l : float3{0, 0, 1}; }

// The work over a large mesh, shared out over the processor's cores.
template <typename F> void each(size_t n, F&& f) {
    const size_t parts = n > 8000 ? 8 : 1;
    auto* g = &f;
    dispatch_apply(parts, dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), ^(size_t k) { (*g)(n * k / parts, n * (k + 1) / parts); });
}

struct Moves {                                              // per shape: the points it moves and by how much
    std::vector<std::vector<uint32_t>> at; std::vector<std::vector<float3>> by;
    void read(const std::string& path, size_t shapes) {
        const auto d = slurp(path); const uint8_t* p = d.data(); at.resize(shapes); by.resize(shapes);
        for (size_t k = 0; k < shapes; k++) {
            uint32_t n; std::memcpy(&n, p, 4); p += 4;
            at[k].resize(n); std::memcpy(at[k].data(), p, n * 4ull); p += n * 4ull;
            by[k].resize(n); std::memcpy(by[k].data(), p, n * 12ull); p += n * 12ull;
        }
    }
    void apply(std::vector<float3>& p, const std::vector<float>& w) const {
        for (size_t k = 0; k < at.size() && k < w.size(); k++) if (w[k] != 0) for (size_t i = 0; i < at[k].size(); i++) p[at[k][i]] += by[k][i] * w[k];
    }
};

enum class Kind { Part, Caster, Tied, Plate, Eye0, Eye1, Rigid, Still };
struct Tie { uint32_t t[3]; float w[3]; float3 off; };

struct Mesh {
    std::string name; Kind kind = Kind::Still; size_t n = 0;
    std::vector<float3> pos, nrm, tan, now, nowN;
    std::vector<uint32_t> src; std::vector<Tie> tie; Moves moves;
    VertexBuffer* vb = nullptr; utils::Entity entity; bool turns = true;
};

} // namespace

struct Renderer::Impl {
    Engine* engine = nullptr; SwapChain* swap = nullptr; filament::Renderer* renderer = nullptr; Scene* scene = nullptr; View* view = nullptr; Camera* camera = nullptr;
    int width = 0, height = 0; bool loaded = false, dirty = true;
    std::vector<std::unique_ptr<Mesh>> meshes; std::vector<Material*> materials; std::vector<MaterialInstance*> instances; std::vector<std::vector<uint8_t>> kept;
    std::vector<std::string> names; std::vector<float> weights, lips, teeth; float teethRest = 0;
    std::vector<float3> skin, skinNow, skinN, spare; std::vector<float> body; std::vector<uint32_t> tri; Moves skinMoves;
    std::vector<uint32_t> cornerStart, corners;             // per skin vertex the triangles round it
    struct Eye { float3 c, axis; float table[41]; std::vector<uint32_t> lid; quatf turn{1, 0, 0, 0}; int look[4] = {-1, -1, -1, -1}, blink = -1; } eyes[2];
    float yaw = 0, pose[3] = {0, 0, 0}, focal = 85, distance = 1.3f, pitch = 2;
    Lighting light; utils::Entity sun; IndirectLight* indirect = nullptr;
    VertexBuffer* wall = nullptr; bool hasWall = false;
    float exposure[3] = {16, 0.008f, 100};

    static constexpr float PIVOT[3] = {0, -0.085f, -0.012f};
    static float share(float y) { return ease(-.125f, -.070f, y) * .65f + ease(-.150f, -.115f, y) * .35f; }

    void normalsOf(const std::vector<float3>& p, std::vector<float3>& n) {
        spare.resize(tri.size() / 3);
        each(spare.size(), [&](size_t a, size_t b) { for (size_t t = a; t < b; t++) { const uint32_t* c = &tri[3 * t]; spare[t] = cross(p[c[1]] - p[c[0]], p[c[2]] - p[c[0]]); } });
        each(p.size(), [&](size_t a, size_t b) { for (size_t v = a; v < b; v++) { float3 s{0, 0, 0}; for (uint32_t k = cornerStart[v]; k < cornerStart[v + 1]; k++) s += spare[corners[k]]; n[v] = unit(s); } });
    }

    // The template's own weight turned into what this head is moved by: the lids rest a little down (bake.py's pose).
    void gaze() {
        for (int e = 0; e < 2; e++) {
            auto at = [&](int k) { return k >= 0 && (size_t) k < weights.size() ? std::clamp(weights[(size_t) k], 0.0f, 1.0f) : 0.0f; };
            const float open = 1 - ease(.35f, .85f, .13f + .87f * at(eyes[e].blink)), rad = (float) M_PI / 180;
            const float side = open * 30 * (at(eyes[e].look[0]) - at(eyes[e].look[1])) * (e == 0 ? 1 : -1), up = open * (25 * at(eyes[e].look[2]) - 30 * at(eyes[e].look[3]));
            eyes[e].turn = quatf::fromAxisAngle(float3{0, 1, 0}, side * rad) * quatf::fromAxisAngle(float3{1, 0, 0}, -up * rad);
        }
    }

    void work() {
        gaze();
        skinNow = skin; skinMoves.apply(skinNow, weights);
        for (const Eye& e : eyes) {                        // the lids slide over the ball and never go into it
            const float3 axis = e.turn * e.axis;
            for (uint32_t v : e.lid) {
                const float3 d = skinNow[v] - e.c; const float r = length(d); if (r > .034f || d.z <= 0) continue;
                const float a = std::acos(std::clamp(dot(d, axis) / r, -1.0f, 1.0f)) * 180 / (float) M_PI / 2.5f; const int k = std::min((int) a, 39); const float f = std::min(a - k, 1.0f);
                const float need = e.table[k] * (1 - f) + e.table[k + 1] * f + .00045f; if (need > r) skinNow[v] += d / r * ((need - r) * ease(.1f, .3f, d.z / r));
            }
        }
        skinN.resize(skin.size()); normalsOf(skinNow, skinN);
        each(skin.size(), [&](size_t a, size_t b) { for (size_t v = a; v < b; v++) skinNow[v] += skinN[v] * body[v]; });
        normalsOf(skinNow, skinN);

        // The head's turn on the neck (the shared renderer's meaning of yaw, pitch and roll): its share by height.
        const float rad = (float) M_PI / 180; const quatf full = quatf::fromAxisAngle(float3{0, 1, 0}, pose[0] * rad) * quatf::fromAxisAngle(float3{1, 0, 0}, pose[1] * rad) * quatf::fromAxisAngle(float3{0, 0, 1}, pose[2] * rad);
        const float angle = 2 * std::acos(std::clamp(full.w, -1.0f, 1.0f)); const float len = length(full.xyz); const float3 axis = len > 1e-7f ? full.xyz / len : float3{0, 1, 0}; const float3 pivot{PIVOT[0], PIVOT[1], PIVOT[2]};
        mat3f steps[65]; for (int k = 0; k <= 64; k++) steps[k] = mat3f(quatf::fromAxisAngle(axis, angle * k / 64));
        const bool turned = std::fabs(angle) > 1e-5f;
        auto& tm = engine->getTransformManager(); const mat4f whole = mat4f::translation(pivot) * mat4f(steps[64]) * mat4f::translation(-pivot);

        for (auto& mp : meshes) {
            Mesh& m = *mp;
            if (m.kind == Kind::Still) continue;
            if (m.kind == Kind::Rigid) { tm.setTransform(tm.getInstance(m.entity), whole); continue; }
            m.now.resize(m.n); m.nowN.resize(m.n); std::vector<float3> T;
            if (m.kind == Kind::Part) each(m.n, [&](size_t a, size_t b) { for (size_t i = a; i < b; i++) { m.now[i] = skinNow[m.src[i]]; m.nowN[i] = skinN[m.src[i]]; } });
            else if (m.kind == Kind::Caster) each(m.n, [&](size_t a, size_t b) { for (size_t i = a; i < b; i++) { m.now[i] = skinNow[i] - skinN[i] * .0022f; m.nowN[i] = skinN[i]; } });
            else if (m.kind == Kind::Tied) {
                for (size_t i = 0; i < m.n; i++) {
                    const Tie& t = m.tie[i]; const float3 n = unit(skinN[t.t[0]] * t.w[0] + skinN[t.t[1]] * t.w[1] + skinN[t.t[2]] * t.w[2]); float3 e = skinNow[t.t[1]] - skinNow[t.t[0]]; const float3 x = unit(e - n * dot(e, n)), y = cross(n, x);
                    m.now[i] = skinNow[t.t[0]] * t.w[0] + skinNow[t.t[1]] * t.w[1] + skinNow[t.t[2]] * t.w[2] + x * t.off.x + y * t.off.y + n * t.off.z;
                }
                m.nowN.assign(m.n, float3{0, 0, 0});
                for (size_t k = 0; k + 2 < m.src.size(); k += 3) { const uint32_t* c = &m.src[k]; const float3 f = cross(m.now[c[1]] - m.now[c[0]], m.now[c[2]] - m.now[c[0]]); for (int j = 0; j < 3; j++) m.nowN[c[j]] += f; }
                for (float3& v : m.nowN) v = unit(v);
            } else if (m.kind == Kind::Plate) { m.now = m.pos; m.moves.apply(m.now, weights); m.nowN = m.nrm; }
            else { const Eye& e = eyes[m.kind == Kind::Eye0 ? 0 : 1]; const mat3f R(e.turn); for (size_t i = 0; i < m.n; i++) { m.now[i] = R * (m.pos[i] - e.c) + e.c; m.nowN[i] = R * m.nrm[i]; } }
            T = m.tan;
            if (turned) each(m.n, [&](size_t a, size_t b) { for (size_t i = a; i < b; i++) { const mat3f& R = steps[(int) std::lround(share(m.now[i].y) * 64)]; m.now[i] = R * (m.now[i] - pivot) + pivot; m.nowN[i] = R * m.nowN[i]; if (!T.empty()) T[i] = R * T[i]; } });
            send(m, m.now, m.nowN, T);
        }
    }

    // Positions and tangent frames to the graphics chip; with tangents (strands) the frame's x runs along them.
    void send(Mesh& m, const std::vector<float3>& p, const std::vector<float3>& n, const std::vector<float3>& t) {
        auto* P = new std::vector<float3>(p); auto* Q = new std::vector<quatf>(m.n);
        each(m.n, [&](size_t a, size_t b) { for (size_t i = a; i < b; i++) {
            const float3 z = unit(n[i]); float3 x = t.empty() ? (std::fabs(z.y) < .9f ? float3{0, 1, 0} : float3{1, 0, 0}) : t[i]; x = unit(x - z * dot(x, z)); quatf q = normalize(mat3f(x, cross(z, x), z).toQuaternion());
            if (q.w < 0) q = -q; if (q.w < 1e-4f) q.w = 1e-4f; (*Q)[i] = q; } });
        m.vb->setBufferAt(*engine, 0, VertexBuffer::BufferDescriptor(P->data(), P->size() * 12, [](void*, size_t, void* u) { delete (std::vector<float3>*) u; }, P));
        m.vb->setBufferAt(*engine, 1, VertexBuffer::BufferDescriptor(Q->data(), Q->size() * 16, [](void*, size_t, void* u) { delete (std::vector<quatf>*) u; }, Q));
    }

    void look() {
        const float y = yaw * (float) M_PI / 180, p = pitch * (float) M_PI / 180; const float3 at{0, .005f, .02f}, eye = at + float3{std::sin(y) * std::cos(p), std::sin(p), std::cos(y) * std::cos(p)} * distance;
        camera->setLensProjection(focal, (double) width / std::max(height, 1), .05, 30); camera->lookAt(double3(eye), double3(at), double3{0, 1, 0});
        if (!hasWall) return;
        const float3 f = unit(at - eye), r = unit(cross(f, float3{0, 1, 0})), u = cross(r, f), c = eye + f * 3.2f; const float h = 3.2f * 12 / focal * 1.06f, w = h * std::max((float) width / std::max(height, 1), 1.0f);
        auto* P = new std::vector<float3>{c - r * w - u * h, c + r * w - u * h, c + r * w + u * h, c - r * w + u * h};
        wall->setBufferAt(*engine, 0, VertexBuffer::BufferDescriptor(P->data(), 48, [](void*, size_t, void* d) { delete (std::vector<float3>*) d; }, P));
    }

    Material* material(const std::string& folder, const std::string& name, std::map<std::string, Material*>& made) {
        if (auto it = made.find(name); it != made.end()) return it->second;
        kept.push_back(slurp(folder + "/" + name + ".filamat")); Material* m = Material::Builder().package(kept.back().data(), kept.back().size()).build(*engine);
        if (!m) throw std::runtime_error("material " + name + " was not built for this Mac");
        materials.push_back(m); return made[name] = m;
    }
    void picture(MaterialInstance* mi, std::vector<uint8_t> rgba, uint32_t w, uint32_t h) {
        kept.push_back(std::move(rgba)); Texture* t = Texture::Builder().width(w).height(h).levels(0xff).format(Texture::InternalFormat::SRGB8_A8).usage(Texture::Usage::DEFAULT | Texture::Usage::GEN_MIPMAPPABLE).build(*engine);
        t->setImage(*engine, 0, Texture::PixelBufferDescriptor(kept.back().data(), kept.back().size(), Texture::Format::RGBA, Texture::Type::UBYTE)); t->generateMipmaps(*engine);
        TextureSampler s(TextureSampler::MinFilter::LINEAR_MIPMAP_LINEAR, TextureSampler::MagFilter::LINEAR, TextureSampler::WrapMode::REPEAT); s.setAnisotropy(8); mi->setParameter("albedo", t, s);
    }
};

Renderer::Renderer(void* layer, int width, int height) : impl(new Impl) {
    Impl& s = *impl; s.width = width; s.height = height; s.engine = Engine::create(Engine::Backend::METAL);
    if (!s.engine) throw std::runtime_error("the graphics engine could not be started");
    s.swap = layer ? s.engine->createSwapChain(layer) : s.engine->createSwapChain((uint32_t) width, (uint32_t) height, 0); s.renderer = s.engine->createRenderer(); s.scene = s.engine->createScene(); s.view = s.engine->createView();
    s.camera = s.engine->createCamera(utils::EntityManager::get().create()); s.view->setScene(s.scene); s.view->setCamera(s.camera); s.view->setViewport({0, 0, (uint32_t) width, (uint32_t) height});
}

Renderer::~Renderer() {
    Impl& s = *impl;
    if (s.engine) {
        for (auto& m : s.meshes) { s.scene->remove(m->entity); s.engine->destroy(m->entity); }
        for (auto* i : s.instances) s.engine->destroy(i);
        for (auto* m : s.materials) s.engine->destroy(m);
        // Not left to the engine: see the shared renderer's destructor (avatar_renderer.cpp).
        s.engine->destroy(s.renderer); s.engine->destroy(s.view); s.engine->destroy(s.scene); s.engine->destroy(s.swap); s.engine->flushAndWait();
        Engine::destroy(&s.engine);
    }
    delete impl;
}

bool Renderer::load(const std::string& job, std::string& error) {
    try {
        Impl& s = *impl; Engine& e = *s.engine; auto& em = utils::EntityManager::get(); std::string folder, mats, line; std::istringstream in(job); std::vector<std::vector<float>> spots; bool sky = false, wall = false;
        float3 dir{.5f, -.55f, -.75f};
        while (std::getline(in, line)) {
            std::istringstream l(line); std::string k; l >> k;
            if (k == "hero") l >> folder; else if (k == "materials") l >> mats;
            else if (k == "lens") l >> s.focal >> s.distance >> s.pitch; else if (k == "exposure") l >> s.exposure[0] >> s.exposure[1] >> s.exposure[2];
            else if (k == "light") { int on = 1; l >> dir.x >> dir.y >> dir.z >> s.light.color[0] >> s.light.color[1] >> s.light.color[2] >> s.light.lux >> on; s.light.shadows = on != 0; }
            else if (k == "spot") { std::vector<float> v; float x; while (l >> x) v.push_back(x); if (v.size() == 10) spots.push_back(v); }
            else if (k == "backdrop") wall = true;
            else if (k == "ibl") {
                std::string f; l >> f >> s.light.room; s.kept.push_back(slurp(f)); auto* b = new image::Ktx1Bundle(s.kept.back().data(), (uint32_t) s.kept.back().size()); float3 sh[9]; const bool has = b->getSphericalHarmonics(sh);
                IndirectLight::Builder ib; ib.reflections(ktxreader::Ktx1Reader::createTexture(&e, b, false)).intensity(s.light.room); if (has) ib.irradiance(3, sh); s.indirect = ib.build(e); s.scene->setIndirectLight(s.indirect);
            } else if (k == "skybox") {
                std::string f; float lux; l >> f >> lux; s.kept.push_back(slurp(f)); auto* b = new image::Ktx1Bundle(s.kept.back().data(), (uint32_t) s.kept.back().size()); s.scene->setSkybox(Skybox::Builder().environment(ktxreader::Ktx1Reader::createTexture(&e, b, false)).intensity(lux).build(e)); sky = true;
            }
        }
        if (folder.empty() || mats.empty()) throw std::runtime_error("the job names no hero or no materials");
        if (!sky) s.scene->setSkybox(Skybox::Builder().color({.004f, .007f, .014f, 1}).build(e));
        const float3 to = -normalize(dir); s.light.azimuth = std::atan2(to.x, to.z) * 180 / (float) M_PI; s.light.elevation = std::asin(std::clamp(to.y, -1.0f, 1.0f)) * 180 / (float) M_PI;
        s.view->setMultiSampleAntiAliasingOptions({.enabled = true, .sampleCount = 4}); s.view->setShadowType(ShadowType::VSM); s.view->setVsmShadowOptions({.anisotropy = 2, .mipmapping = false, .msaaSamples = 4, .highPrecision = true, .minVarianceScale = .6f, .lightBleedReduction = .25f});
        s.view->setBloomOptions({.strength = .05f, .enabled = true}); s.view->setAmbientOcclusionOptions({.radius = .02f, .power = 1.2f, .intensity = .9f, .quality = QualityLevel::HIGH, .enabled = true});
        ACESLegacyToneMapper aces; s.view->setColorGrading(ColorGrading::Builder().toneMapper(&aces).saturation(.98f).build(e)); s.camera->setExposure(s.exposure[0], s.exposure[1], s.exposure[2]);
        s.sun = em.create(); LightManager::ShadowOptions so; so.mapSize = 2048; so.stable = false; so.shadowFar = 4; so.normalBias = 2.2f; so.constantBias = .0015f; so.vsm.blurWidth = 12;
        LightManager::Builder(LightManager::Type::DIRECTIONAL).color(Color::toLinear<ACCURATE>(sRGBColor(s.light.color[0], s.light.color[1], s.light.color[2]))).intensity(s.light.lux).direction(normalize(dir)).castShadows(s.light.shadows).shadowOptions(so).build(e, s.sun); s.scene->addEntity(s.sun);
        for (const auto& v : spots) { auto l = em.create(); LightManager::Builder(LightManager::Type::FOCUSED_SPOT).position({v[0], v[1], v[2]}).direction(normalize(float3{v[3], v[4], v[5]})).color(Color::toLinear<ACCURATE>(sRGBColor(v[6], v[7], v[8]))).intensityCandela(v[9]).falloff(6).spotLightCone(.5f, .9f).build(e, l); s.scene->addEntity(l); }

        std::ifstream text(folder + "/hero.txt"); if (!text) throw std::runtime_error("no hero has been made for this avatar"); size_t shapes = 0; std::map<std::string, Material*> made; const std::string d = folder + "/";
        while (std::getline(text, line)) {
            std::istringstream l(line); std::string k; l >> k;
            if (k == "shapes") l >> shapes;
            else if (k == "names") for (std::string n; l >> n;) s.names.push_back(n);
            else if (k == "skin") {
                size_t n, ni; l >> n >> ni; s.skin = array<float3>(d + "skin.pos", n); s.body = array<float>(d + "skin.body", n); s.tri = array<uint32_t>(d + "skin.tri", ni); s.skinMoves.read(d + "skin.mov", shapes);
                s.cornerStart.assign(n + 1, 0); for (uint32_t v : s.tri) s.cornerStart[v + 1]++; for (size_t v = 0; v < n; v++) s.cornerStart[v + 1] += s.cornerStart[v]; s.corners.resize(ni); auto fill = s.cornerStart; for (size_t i = 0; i < ni; i++) s.corners[fill[s.tri[i]]++] = (uint32_t) (i / 3);
            } else if (k == "eye") {
                int i; l >> i; auto& y = s.eyes[i]; l >> y.c.x >> y.c.y >> y.c.z >> y.axis.x >> y.axis.y >> y.axis.z; for (float& t : y.table) l >> t;
                for (size_t v = 0; v < s.skin.size(); v++) if (length(s.skin[v] - y.c) < .042f && s.skin[v].z > y.c.z - .004f) y.lid.push_back((uint32_t) v);
                const std::string sd = i == 0 ? "Left" : "Right", kinds[4] = {"eyeLookOut", "eyeLookIn", "eyeLookUp", "eyeLookDown"};
                for (size_t q = 0; q < s.names.size(); q++) { if (s.names[q] == "eyeBlink" + sd) y.blink = (int) q; for (int j = 0; j < 4; j++) if (s.names[q] == kinds[j] + sd) y.look[j] = (int) q; }
            } else if (k == "lips") { float v; while (l >> v) s.lips.push_back(v); } else if (k == "teeth") { l >> s.teethRest; float v; while (l >> v) s.teeth.push_back(v); }
            else if (k == "mesh") {
                static const std::map<std::string, Kind> kinds{{"part", Kind::Part}, {"caster", Kind::Caster}, {"tied", Kind::Tied}, {"plate", Kind::Plate}, {"eye0", Kind::Eye0}, {"eye1", Kind::Eye1}, {"rigid", Kind::Rigid}, {"still", Kind::Still}};
                auto m = std::make_unique<Mesh>(); std::string mat, kind, kv; size_t ni; uint32_t tw, th; int cast = 1, receive = 1; l >> m->name >> mat >> kind >> m->n >> ni >> tw >> th; m->kind = kinds.at(kind); const std::string b = d + m->name;
                m->pos = array<float3>(b + ".pos", m->n); m->nrm = array<float3>(b + ".nrm", m->n); { std::ifstream t(b + ".tan"); if (t) m->tan = array<float3>(b + ".tan", m->n); }
                if (m->kind == Kind::Part) m->src = array<uint32_t>(b + ".src", m->n);
                if (m->kind == Kind::Plate) m->moves.read(b + ".mov", shapes);
                if (m->kind == Kind::Tied) { m->tie = array<Tie>(b + ".tie", m->n); m->src = array<uint32_t>(b + ".idx", ni); }
                MaterialInstance* mi = s.material(mats, mat, made)->createInstance(); s.instances.push_back(mi); s.picture(mi, slurp(b + ".tex"), tw, th);
                while (l >> kv) {
                    const size_t q = kv.find('='); const std::string a = kv.substr(0, q), v = kv.substr(q + 1);
                    if (a == "cast") cast = std::stoi(v); else if (a == "receive") receive = std::stoi(v); else if (a == "unseen") { mi->setColorWrite(false); mi->setDepthWrite(false); }
                    else if (v.find(',') != std::string::npos) { float3 c; std::sscanf(v.c_str(), "%f,%f,%f", &c.x, &c.y, &c.z); mi->setParameter(a.c_str(), c); } else mi->setParameter(a.c_str(), std::stof(v));
                }
                m->vb = VertexBuffer::Builder().vertexCount((uint32_t) m->n).bufferCount(4).attribute(VertexAttribute::POSITION, 0, VertexBuffer::AttributeType::FLOAT3).attribute(VertexAttribute::TANGENTS, 1, VertexBuffer::AttributeType::FLOAT4)
                    .attribute(VertexAttribute::UV0, 2, VertexBuffer::AttributeType::FLOAT2).attribute(VertexAttribute::COLOR, 3, VertexBuffer::AttributeType::UBYTE4).normalized(VertexAttribute::COLOR).build(e);
                auto hand = [&](const std::string& ext) -> std::vector<uint8_t>& { s.kept.push_back(slurp(b + ext)); return s.kept.back(); };
                { auto& a = hand(".uv"); m->vb->setBufferAt(e, 2, VertexBuffer::BufferDescriptor(a.data(), a.size())); } { auto& a = hand(".col"); m->vb->setBufferAt(e, 3, VertexBuffer::BufferDescriptor(a.data(), a.size())); }
                IndexBuffer* ib = IndexBuffer::Builder().indexCount((uint32_t) ni).bufferType(IndexBuffer::IndexType::UINT).build(e); { auto& a = hand(".idx"); ib->setBuffer(e, IndexBuffer::BufferDescriptor(a.data(), a.size())); }
                s.send(*m, m->pos, m->nrm, m->tan); m->entity = em.create();
                RenderableManager::Builder(1).boundingBox({{0, -.05f, 0}, {.35f, .35f, .25f}}).culling(false).castShadows(cast != 0).receiveShadows(receive != 0).geometry(0, RenderableManager::PrimitiveType::TRIANGLES, m->vb, ib, 0, ni).material(0, mi).build(e, m->entity);
                e.getTransformManager().create(m->entity); s.scene->addEntity(m->entity); s.meshes.push_back(std::move(m));
            }
        }
        if (s.names.size() != shapes || s.skin.empty()) throw std::runtime_error("hero.txt is not complete");
        if (wall) {                                          // the studio's dark wall with a glow behind him; always faces the camera
            const uint32_t n = 256; std::vector<uint8_t> px(n * n * 4, 255); uint32_t seed = 7;
            for (uint32_t y = 0; y < n; y++) for (uint32_t x = 0; x < n; x++) {
                const float a = 2.0f * x / (n - 1) - 1, b = 1 - 2.0f * y / (n - 1), r = std::hypot(a * .95f, (b + .12f) * .85f), g = std::exp(-(r / .62f) * (r / .62f)); const float lo[3] = {.055f, .075f, .115f}, hi[3] = {.28f, .40f, .50f}; seed = seed * 1664525u + 1013904223u;
                for (int c = 0; c < 3; c++) px[(y * n + x) * 4 + c] = (uint8_t) std::clamp((lo[c] + (hi[c] - lo[c]) * g) * 255 + (seed >> 24) / 255.0f, 0.0f, 255.0f);
            }
            MaterialInstance* mi = s.material(mats, "hero_flat", made)->createInstance(); s.instances.push_back(mi); s.picture(mi, std::move(px), n, n); mi->setParameter("light", 1.0f);
            static const float2 uv[4] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}}; static const uint32_t idx[6] = {0, 1, 2, 0, 2, 3};
            s.wall = VertexBuffer::Builder().vertexCount(4).bufferCount(2).attribute(VertexAttribute::POSITION, 0, VertexBuffer::AttributeType::FLOAT3).attribute(VertexAttribute::UV0, 1, VertexBuffer::AttributeType::FLOAT2).build(e); s.wall->setBufferAt(e, 1, VertexBuffer::BufferDescriptor(uv, sizeof uv));
            IndexBuffer* ib = IndexBuffer::Builder().indexCount(6).bufferType(IndexBuffer::IndexType::UINT).build(e); ib->setBuffer(e, IndexBuffer::BufferDescriptor(idx, sizeof idx)); auto m = std::make_unique<Mesh>(); m->name = "wall"; m->entity = em.create();
            RenderableManager::Builder(1).boundingBox({{0, 0, 0}, {.1f, .1f, .1f}}).culling(false).castShadows(false).receiveShadows(false).priority(0).geometry(0, RenderableManager::PrimitiveType::TRIANGLES, s.wall, ib, 0, 6).material(0, mi).build(e, m->entity); s.scene->addEntity(m->entity); s.meshes.push_back(std::move(m)); s.hasWall = true;
        }
        s.weights.assign(shapes, 0); s.loaded = s.dirty = true; s.work(); s.look(); s.dirty = false; e.flushAndWait(); s.kept.clear(); return true;
    } catch (const std::exception& x) { error = x.what(); return false; }
}

void Renderer::resize(int w, int h) { impl->width = w; impl->height = h; impl->view->setViewport({0, 0, (uint32_t) w, (uint32_t) h}); if (impl->loaded) impl->look(); }
void Renderer::setWeights(const float* w, size_t n) { Impl& s = *impl; for (size_t i = 0; i < s.weights.size(); i++) { const float v = i < n ? w[i] : 0; if (v != s.weights[i]) { s.weights[i] = v; s.dirty = true; } } }
void Renderer::setYaw(float d) { if (impl->yaw != d) { impl->yaw = d; if (impl->loaded) impl->look(); } }
void Renderer::setHeadPose(float y, float p, float r) { Impl& s = *impl; if (s.pose[0] != y || s.pose[1] != p || s.pose[2] != r) { s.pose[0] = y; s.pose[1] = p; s.pose[2] = r; s.dirty = true; } }
Lighting Renderer::lighting() const { return impl->light; }
void Renderer::setLighting(const Lighting& l) {
    Impl& s = *impl; s.light = l; if (!s.loaded) return; const float a = l.azimuth * (float) M_PI / 180, e = l.elevation * (float) M_PI / 180; auto& lm = s.engine->getLightManager(); auto i = lm.getInstance(s.sun);
    lm.setDirection(i, -float3{std::sin(a) * std::cos(e), std::sin(e), std::cos(a) * std::cos(e)}); lm.setIntensity(i, l.lux); lm.setColor(i, Color::toLinear<ACCURATE>(sRGBColor(l.color[0], l.color[1], l.color[2]))); lm.setShadowCaster(i, l.shadows);
    LightManager::ShadowOptions so = lm.getShadowOptions(i); so.vsm.blurWidth = std::clamp(12 * l.softness, 1.0f, 60.0f); lm.setShadowOptions(i, so); if (s.indirect) s.indirect->setIntensity(l.room);
}
size_t Renderer::lipOpening(float* out, size_t n) const { if (impl->lips.size() != n) return 0; std::copy(impl->lips.begin(), impl->lips.end(), out); return n; }
size_t Renderer::upperTeeth(float* out, size_t n, float& rest) const { rest = impl->teethRest; if (impl->teeth.size() != n) return 0; std::copy(impl->teeth.begin(), impl->teeth.end(), out); return n; }
void Renderer::lateness(double& started, double& sent, double& finished, double& shown) const {
    started = sent = finished = shown = -1;
    for (const auto& f : impl->renderer->getFrameInfoHistory(8)) {
        if (f.beginFrame <= 0 || f.backendEndFrame <= 0) continue;
        auto since = [&](int64_t t) { return t > 0 ? double(t - f.beginFrame) * 1e-9 : -1.0; }; started = since(f.backendBeginFrame); sent = since(f.backendEndFrame); finished = since(f.gpuFrameComplete); shown = since(f.displayPresent); return;
    }
}
bool Renderer::draw() {
    Impl& s = *impl; if (!s.loaded) return false;
    if (s.dirty) { s.work(); s.dirty = false; }
    if (!s.renderer->beginFrame(s.swap)) return false;
    s.renderer->render(s.view); s.renderer->endFrame(); return true;
}
bool Renderer::drawAndRead(std::vector<uint8_t>& px) {
    Impl& s = *impl; if (!s.loaded) return false; if (s.dirty) { s.work(); s.dirty = false; } px.resize((size_t) s.width * s.height * 4);
    for (int pass = 0; pass < 3; pass++) {
        volatile bool done = false; if (!s.renderer->beginFrame(s.swap)) { pass--; usleep(1000); s.engine->flushAndWait(); continue; } s.renderer->render(s.view);
        if (pass == 2) s.renderer->readPixels(0, 0, (uint32_t) s.width, (uint32_t) s.height, backend::PixelBufferDescriptor(px.data(), px.size(), backend::PixelDataFormat::RGBA, backend::PixelDataType::UBYTE, [](void*, size_t, void* u) { *(volatile bool*) u = true; }, (void*) &done));
        s.renderer->endFrame(); s.engine->flushAndWait(); if (pass == 2) while (!done) { s.engine->pumpMessageQueues(); usleep(200); }
    }
    return true;
}

} // namespace hero
