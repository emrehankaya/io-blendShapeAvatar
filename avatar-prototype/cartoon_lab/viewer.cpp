// Draws the cartoon lab's character with Filament, the engine of the phone apps: viewer <scene.txt> <out.rgba>
// The scene names meshes (plain arrays in one folder), lights and cameras; see build lines in lab.py (write_scene).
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
#include <filament/VertexBuffer.h>
#include <filament/View.h>
#include <filament/Viewport.h>
#include <geometry/SurfaceOrientation.h>
#include <image/Ktx1Bundle.h>
#include <ktxreader/Ktx1Reader.h>
#include <math/mat3.h>
#include <math/vec4.h>
#include <utils/EntityManager.h>
#include <unistd.h>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
using namespace filament; using namespace filament::math;
static std::vector<uint8_t> slurp(const std::string& p) {
    std::ifstream f(p, std::ios::binary | std::ios::ate);
    if (!f) { std::cerr << "cannot read " << p << "\n"; exit(1); }
    std::vector<uint8_t> d((size_t) f.tellg()); f.seekg(0); f.read((char*) d.data(), (std::streamsize) d.size()); return d;
}
struct Mesh {
    std::string name; size_t n = 0, frames = 1; std::vector<uint8_t> pos, nrm, tan; VertexBuffer* vb = nullptr; std::vector<quatf> q;
    std::vector<uint8_t> uv, col, idx, pix;
};
int main(int argc, char** argv) {
    if (argc < 3) return 1;
    std::ifstream in(argv[1]); std::string line, dir, mats;
    int W = 900, H = 900, msaa = 4; float exposure[3] = {16, 1 / 125.f, 100}; float contrast = 1, saturation = 1, vibrance = 1, bloom = 0, ssao = 0;
    Engine* e = Engine::create(Engine::Backend::METAL); auto& em = utils::EntityManager::get();
    Scene* scene = e->createScene(); View* view = e->createView(); Camera* cam = e->createCamera(em.create());
    std::vector<std::unique_ptr<Mesh>> meshes; std::map<std::string, Material*> made; std::vector<std::vector<uint8_t>> keep; std::vector<std::vector<float>> shots;
    std::string tone = "pbrNeutral";
    while (std::getline(in, line)) {
        std::istringstream s(line); std::string k; s >> k;
        if (k == "dir") s >> dir; else if (k == "materials") s >> mats; else if (k == "size") s >> W >> H >> msaa;
        else if (k == "exposure") s >> exposure[0] >> exposure[1] >> exposure[2];
        else if (k == "look") s >> tone >> contrast >> saturation >> vibrance >> bloom >> ssao;
        else if (k == "ibl") {
            std::string f; float lux, rot; s >> f >> lux >> rot; keep.push_back(slurp(f));
            auto* b = new image::Ktx1Bundle(keep.back().data(), (uint32_t) keep.back().size()); float3 sh[9]; bool has = b->getSphericalHarmonics(sh);
            Texture* t = ktxreader::Ktx1Reader::createTexture(e, b, false);
            IndirectLight::Builder ib; ib.reflections(t).intensity(lux).rotation(mat3f::rotation(rot * (float) M_PI / 180, float3{0, 1, 0}));
            if (has) ib.irradiance(3, sh); scene->setIndirectLight(ib.build(*e));
        } else if (k == "sky") { float r, g, b; s >> r >> g >> b; scene->setSkybox(Skybox::Builder().color({r, g, b, 1}).build(*e)); }
        else if (k == "sun") {
            float3 d, c; float lux; s >> d.x >> d.y >> d.z >> c.r >> c.g >> c.b >> lux; auto l = em.create();
            LightManager::ShadowOptions so; so.mapSize = 4096; so.stable = false; so.shadowFar = 4; so.normalBias = 2.2f; so.constantBias = 0.0015f; so.vsm.blurWidth = 22;
            LightManager::Builder(LightManager::Type::DIRECTIONAL).color(Color::toLinear<ACCURATE>(sRGBColor(c.r, c.g, c.b))).intensity(lux).direction(normalize(d)).castShadows(true).shadowOptions(so).build(*e, l);
            scene->addEntity(l);
        } else if (k == "spot") {
            float3 p, d, c; float cd; s >> p.x >> p.y >> p.z >> d.x >> d.y >> d.z >> c.r >> c.g >> c.b >> cd; auto l = em.create();
            LightManager::Builder(LightManager::Type::FOCUSED_SPOT).color(Color::toLinear<ACCURATE>(sRGBColor(c.r, c.g, c.b))).intensityCandela(cd).position(p).direction(normalize(d)).falloff(6).spotLightCone(0.5, 0.9).build(*e, l);
            scene->addEntity(l);
        } else if (k == "mesh") {
            std::string mat, kv; size_t nv, ni; int tw, th, prio = 4, cast = 1, receive = 1; auto m = std::make_unique<Mesh>(); s >> m->name >> mat >> nv >> ni >> m->frames >> tw >> th; m->n = nv;
            const std::string b = dir + "/" + m->name; m->pos = slurp(b + ".pos"); m->nrm = slurp(b + ".nrm"); m->uv = slurp(b + ".uv"); m->col = slurp(b + ".col"); m->idx = slurp(b + ".idx"); m->pix = slurp(b + ".tex");
            { std::ifstream t(b + ".tan", std::ios::binary); if (t) m->tan = slurp(b + ".tan"); }
            if (m->pos.size() != nv * 12 * m->frames || m->nrm.size() != m->pos.size() || m->uv.size() != nv * 8 || m->col.size() != nv * 4 || m->idx.size() != ni * 4 || m->pix.size() != (size_t) tw * th * 4) { std::cerr << "sizes of " << m->name << "\n"; return 1; }
            if (!made.count(mat)) { keep.push_back(slurp(mats + "/" + mat + ".filamat")); made[mat] = Material::Builder().package(keep.back().data(), keep.back().size()).build(*e); }
            MaterialInstance* mi = made[mat]->createInstance();
            Texture* t = Texture::Builder().width((uint32_t) tw).height((uint32_t) th).levels(0xff).format(Texture::InternalFormat::SRGB8_A8).usage(Texture::Usage::DEFAULT | Texture::Usage::GEN_MIPMAPPABLE).build(*e);
            t->setImage(*e, 0, Texture::PixelBufferDescriptor(m->pix.data(), m->pix.size(), Texture::Format::RGBA, Texture::Type::UBYTE)); t->generateMipmaps(*e);
            TextureSampler sm(TextureSampler::MinFilter::LINEAR_MIPMAP_LINEAR, TextureSampler::MagFilter::LINEAR, TextureSampler::WrapMode::REPEAT); sm.setAnisotropy(8); mi->setParameter("albedo", t, sm);
            while (s >> kv) {
                size_t q = kv.find('='); std::string a = kv.substr(0, q), v = kv.substr(q + 1);
                if (a == "priority") prio = std::stoi(v); else if (a == "cast") cast = std::stoi(v); else if (a == "receive") receive = std::stoi(v); else if (a == "unseen") { mi->setColorWrite(false); mi->setDepthWrite(false); }
                else if (v.find(',') != std::string::npos) { float3 c; sscanf(v.c_str(), "%f,%f,%f", &c.x, &c.y, &c.z); mi->setParameter(a.c_str(), c); }
                else mi->setParameter(a.c_str(), std::stof(v));
            }
            m->vb = VertexBuffer::Builder().vertexCount((uint32_t) nv).bufferCount(4).attribute(VertexAttribute::POSITION, 0, VertexBuffer::AttributeType::FLOAT3)
                .attribute(VertexAttribute::TANGENTS, 1, VertexBuffer::AttributeType::FLOAT4).attribute(VertexAttribute::UV0, 2, VertexBuffer::AttributeType::FLOAT2)
                .attribute(VertexAttribute::COLOR, 3, VertexBuffer::AttributeType::UBYTE4).normalized(VertexAttribute::COLOR).build(*e);
            m->vb->setBufferAt(*e, 2, VertexBuffer::BufferDescriptor(m->uv.data(), m->uv.size())); m->vb->setBufferAt(*e, 3, VertexBuffer::BufferDescriptor(m->col.data(), m->col.size()));
            IndexBuffer* ib = IndexBuffer::Builder().indexCount((uint32_t) ni).bufferType(IndexBuffer::IndexType::UINT).build(*e); ib->setBuffer(*e, IndexBuffer::BufferDescriptor(m->idx.data(), m->idx.size()));
            auto ent = em.create(); RenderableManager::Builder(1).boundingBox({{0, 0, 0}, {.45, .45, .45}}).culling(false).castShadows(cast).receiveShadows(receive).priority((uint8_t) prio)
                .geometry(0, RenderableManager::PrimitiveType::TRIANGLES, m->vb, ib, 0, ni).material(0, mi).build(*e, ent); scene->addEntity(ent); meshes.push_back(std::move(m));
        } else if (k == "shot") { std::vector<float> v; float x; while (s >> x) v.push_back(x); shots.push_back(v); }
    }
    SwapChain* sc = e->createSwapChain((uint32_t) W, (uint32_t) H, 0); Renderer* r = e->createRenderer();
    view->setScene(scene); view->setCamera(cam); view->setViewport({0, 0, (uint32_t) W, (uint32_t) H}); view->setShadowType(ShadowType::VSM); view->setVsmShadowOptions({.anisotropy = 2, .mipmapping = false, .msaaSamples = 4, .highPrecision = true, .minVarianceScale = 0.6f, .lightBleedReduction = 0.25f});
    view->setMultiSampleAntiAliasingOptions({.enabled = msaa > 1, .sampleCount = (uint8_t) msaa});
    if (bloom > 0) view->setBloomOptions({.strength = bloom, .enabled = true});
    if (ssao > 0) view->setAmbientOcclusionOptions({.radius = 0.02f, .power = 1.2f, .intensity = ssao, .quality = QualityLevel::HIGH, .enabled = true});
    PBRNeutralToneMapper neutral; ACESLegacyToneMapper aces; FilmicToneMapper filmic; AgxToneMapper agx;
    const ToneMapper* tm = tone == "aces" ? (const ToneMapper*) &aces : tone == "filmic" ? (const ToneMapper*) &filmic : tone == "agx" ? (const ToneMapper*) &agx : &neutral;
    view->setColorGrading(ColorGrading::Builder().toneMapper(tm).contrast(contrast).saturation(saturation).vibrance(vibrance).build(*e));
    cam->setExposure(exposure[0], exposure[1], exposure[2]);
    FILE* out = fopen(argv[2], "wb"); std::vector<uint8_t> px((size_t) W * H * 4);
    for (size_t f = 0; f < shots.size(); f++) {
        for (auto& m : meshes) {
            if (f > 0 && m->frames == 1) continue; const size_t k = m->frames == 1 ? 0 : f % m->frames, at = k * m->n * 12; m->q.resize(m->n);
            const float3* N = (const float3*) (m->nrm.data() + at);
            if (!m->tan.empty()) {              // strands: the frame's x axis runs along them
                const float3* T = (const float3*) (m->tan.data() + (m->tan.size() == m->pos.size() ? at : 0));
                for (size_t i = 0; i < m->n; i++) { float3 n = normalize(N[i]), t = normalize(T[i] - n * dot(n, T[i])), b = cross(n, t); quatf q = mat3f(t, b, n).toQuaternion(); q = normalize(q); if (q.w < 0) q = -q; if (q.w < 1e-4f) q.w = 1e-4f; m->q[i] = q; }
            } else { auto* o = geometry::SurfaceOrientation::Builder().vertexCount(m->n).normals(N).build(); o->getQuats(m->q.data(), m->n); delete o; }
            m->vb->setBufferAt(*e, 0, VertexBuffer::BufferDescriptor(m->pos.data() + at, m->n * 12)); m->vb->setBufferAt(*e, 1, VertexBuffer::BufferDescriptor(m->q.data(), m->n * 16));
        }
        const auto& v = shots[f]; cam->setLensProjection(v[6], (double) W / H, 0.05, 30); cam->lookAt(double3{v[0], v[1], v[2]}, double3{v[3], v[4], v[5]}, double3{0, 1, 0});
        int passes = f ? 1 : 4;
        for (int p = 0; p < passes; p++) {
            volatile bool done = false;
            if (r->beginFrame(sc)) { r->render(view); if (p == passes - 1) r->readPixels(0, 0, (uint32_t) W, (uint32_t) H, backend::PixelBufferDescriptor(px.data(), px.size(), backend::PixelDataFormat::RGBA, backend::PixelDataType::UBYTE, [](void*, size_t, void* u) { *(volatile bool*) u = true; }, (void*) &done)); r->endFrame(); }
            else { p--; usleep(1000); continue; }
            e->flushAndWait(); if (p == passes - 1) while (!done) { e->pumpMessageQueues(); usleep(200); }
        }
        fwrite(px.data(), 1, px.size(), out);
    }
    fclose(out); return 0;
}
