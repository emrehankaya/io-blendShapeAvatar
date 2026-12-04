#include "avatar_renderer.h"

#include <filament/Camera.h>
#include <filament/ColorGrading.h>
#include <filament/Engine.h>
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
#include <map>
#include <sstream>
#include <stdexcept>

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
    while (std::getline(job, line)) {
        std::istringstream in(line);
        std::string key;
        in >> key;
        if (key == "dir") in >> dir;
        else if (key == "static") in >> staticDir;
        else if (key == "shadowtype") in >> shadowType;
        else if (key == "target") in >> target[0] >> target[1] >> target[2];
        else if (key == "lens") in >> focal >> distance >> pitch;
        else if (key == "materials") in >> materials;
        else if (key == "size") in >> width >> height;
        else if (key == "msaa") in >> msaa;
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
        else if (key == "part") {
            Part p;
            in >> p.name >> p.material >> p.offset >> p.count >> p.color[0] >> p.color[1] >> p.color[2] >> p.roughness >> p.texture >> p.texW >> p.texH;
            parts.push_back(p);
        }
        else if (key == "frame") {
            Frame f; float w;
            in >> f.yaw;
            while (in >> w) f.weights.push_back(w);
            frames.push_back(f);
        }
    }
    if (!vertexCount || parts.empty()) {
        error = "job is missing mesh or parts";
        return false;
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
    size_t shapeCount = 0;
    utils::Entity avatarEntity;
    std::vector<MaterialInstance*> mouthInstances, instances;
    std::vector<Material*> materialList;
    // Everything the GPU objects point into must outlive them.
    std::vector<uint8_t> positions, normals, uvs, indices, deltas, colors, iblData, skyData;
    std::vector<quatf> quats;
    std::vector<std::vector<uint8_t>> pixels;
    std::map<std::string, std::vector<uint8_t>> packages;
    PBRNeutralToneMapper neutral; AgxToneMapper agx; ACESToneMapper aces; FilmicToneMapper filmic; LinearToneMapper linear;
    int framesDrawn = 0;
    std::vector<int> anchorVertex;          // per blendshape: the skin vertex it stands for, or -1
    std::vector<float> lastWeights;
    int closeIndex = -1;                    // the mouthClose shape, when the shapes' names are known
    float lipGapMM = 0, lipDose = 0;
    std::vector<float> lipPerShape;         // mm each blendshape opens the inner lips per unit (empty when not measured)

    // How far the inner lips are apart at rest, and how much mouthClose shuts them (see lipSeal in the header).
    // The two vertices are found as avatarproto/lips.py finds them: on the midline at the front of the
    // face, the lower one where jawOpen moves the skin most, the upper one where it hardly moves it,
    // and of those the pair that is closest together.
    void measureLips(const std::string& shared) {
        closeIndex = -1;
        lipGapMM = lipDose = 0;
        lipPerShape.clear();
        std::vector<std::string> names = blendshapeNames(shared);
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

    void placeCamera() {
        float y = yaw * (float) M_PI / 180.0f, pit = job.pitch * (float) M_PI / 180.0f;
        double3 eye{job.target[0] + job.distance * std::sin(y) * std::cos(pit), job.target[1] + job.distance * std::sin(pit),
                    job.target[2] + job.distance * std::cos(y) * std::cos(pit)};
        camera->lookAt(eye, double3{job.target[0], job.target[1], job.target[2]}, double3{0, 1, 0});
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
        // the materials; the engine releases everything else.
        if (s.loaded) {
            s.scene->remove(s.avatarEntity);
            s.engine->destroy(s.avatarEntity);
        }
        for (auto* mi : s.instances) s.engine->destroy(mi);
        for (auto* m : s.materialList) s.engine->destroy(m);
        Engine::destroy(&s.engine);
    }
    delete impl;
}

void Renderer::resize(int width, int height) {
    impl->width = width;
    impl->height = height;
    impl->view->setViewport({0, 0, (uint32_t) width, (uint32_t) height});
    if (impl->loaded) impl->camera->setLensProjection(impl->job.focal, (double) width / height, 0.05, 50.0);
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
            s.scene->setIndirectLight(b.build(*engine));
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
            LightManager::ShadowOptions so; so.mapSize = 2048; so.stable = true; so.shadowFar = 5.0f;
            LightManager::Builder(LightManager::Type::DIRECTIONAL)
                    .color(Color::toLinear<ACCURATE>(sRGBColor(l.color[0], l.color[1], l.color[2])))
                    .intensity(l.intensity).direction(normalize(float3{l.dir[0], l.dir[1], l.dir[2]})).castShadows(l.shadows).shadowOptions(so)
                    .build(*engine, e);
            s.scene->addEntity(e);
        }

        // ---- mesh -----------------------------------------------------------------------------
        const std::string& dir = job.dir;
        s.positions = readFile(dir + "/positions.f32");
        s.normals = readFile(dir + "/normals.f32");
        const std::string& shared = job.staticDir.empty() ? dir : job.staticDir;
        s.uvs = readFile(shared + "/uvs.f32");
        s.indices = readFile(shared + "/indices.u32");
        s.deltas = readFile(shared + "/deltas.f32");
        std::vector<uint8_t> ao;
        { std::ifstream f(shared + "/ao.u8", std::ios::binary); if (f) ao = readFile(shared + "/ao.u8"); }
        const size_t n = (size_t) job.vertexCount;
        s.shapeCount = (size_t) job.shapeCount;
        if (s.positions.size() != n * 12 || s.normals.size() != n * 12 || s.uvs.size() != n * 8 || s.deltas.size() != s.shapeCount * n * 12)
            throw std::runtime_error("array sizes do not match the job");
        // Filament wants the tangent frame as a quaternion per vertex.
        s.quats.resize(n);
        auto* orientation = geometry::SurfaceOrientation::Builder().vertexCount(n)
                .normals((const float3*) s.normals.data()).build();
        orientation->getQuats(s.quats.data(), n);
        delete orientation;
        s.findAnchors();
        s.measureLips(shared);
        s.lastWeights.assign(s.shapeCount, 0.0f);
        s.colors.assign(n * 4, 255);
        if (ao.size() == n) for (size_t i = 0; i < n; i++) s.colors[i * 4] = s.colors[i * 4 + 1] = s.colors[i * 4 + 2] = ao[i];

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

        // Blendshapes: one morph target per shape, stored as position offsets.
        MorphTargetBuffer* morph = MorphTargetBuffer::Builder().vertexCount(n).count(s.shapeCount)
                .withPositions(true).withTangents(false).build(*engine);
        for (size_t k = 0; k < s.shapeCount; k++)
            morph->setPositionsAt(*engine, k, (const float3*) (s.deltas.data() + k * n * 12), n);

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
        for (auto const& p : job.parts) {
            if (!mats.count(p.material)) throw std::runtime_error("unknown material " + p.material);
            MaterialInstance* mi = mats[p.material]->createInstance(p.name.c_str());
            float3 color{p.color[0], p.color[1], p.color[2]};
            if (p.material == "skin") {
                Texture* tex;
                if (p.texture != "-") {
                    s.pixels.push_back(readFile(p.texture));
                    if (s.pixels.back().size() != (size_t) p.texW * p.texH * 4) throw std::runtime_error("texture size does not match the job: " + p.texture);
                    tex = Texture::Builder().width((uint32_t) p.texW).height((uint32_t) p.texH).levels(0xff)
                            .sampler(Texture::Sampler::SAMPLER_2D).format(Texture::InternalFormat::SRGB8_A8)
                            .usage(Texture::Usage::DEFAULT | Texture::Usage::GEN_MIPMAPPABLE).build(*engine);
                    tex->setImage(*engine, 0, Texture::PixelBufferDescriptor(s.pixels.back().data(), s.pixels.back().size(),
                            Texture::Format::RGBA, Texture::Type::UBYTE));
                    tex->generateMipmaps(*engine);
                } else {            // a part of the skin without a photo texture: one flat texel
                    s.pixels.push_back({(uint8_t) (p.color[0] * 255), (uint8_t) (p.color[1] * 255), (uint8_t) (p.color[2] * 255), 255});
                    tex = Texture::Builder().width(1).height(1).levels(1).sampler(Texture::Sampler::SAMPLER_2D)
                            .format(Texture::InternalFormat::SRGB8_A8).build(*engine);
                    tex->setImage(*engine, 0, Texture::PixelBufferDescriptor(s.pixels.back().data(), 4, Texture::Format::RGBA, Texture::Type::UBYTE));
                }
                mi->setParameter("albedo", tex, sampler);
                mi->setParameter("roughness", job.skinRoughness);
                mi->setParameter("thickness", job.thickness);
                mi->setParameter("subsurfaceColor", RgbType::sRGB, sssColor);
                mi->setParameter("subsurfacePower", job.sssPower);
                mi->setParameter("aoStrength", job.aoStrength);
            } else if (p.material == "eye") {
                mi->setParameter("baseColor", RgbType::sRGB, color);
                mi->setParameter("roughness", p.roughness);
                mi->setParameter("aoStrength", job.aoStrength);
            } else {
                mi->setParameter("baseColor", RgbType::sRGB, color);
                mi->setParameter("roughness", p.roughness);
                mi->setParameter("shade", 1.0f);
                s.mouthInstances.push_back(mi);
            }
            instances.push_back(mi);
        }

        s.avatarEntity = em.create();
        RenderableManager::Builder rb(job.parts.size());
        rb.boundingBox({{0, 0, 0}, {1, 1, 1}}).culling(false).castShadows(true).receiveShadows(true).morphing(morph);
        for (size_t i = 0; i < job.parts.size(); i++) {
            rb.geometry(i, RenderableManager::PrimitiveType::TRIANGLES, vb, ib, job.parts[i].offset, job.parts[i].count)
              .material(i, instances[i]).morphing(0, i, 0);
        }
        rb.build(*engine, s.avatarEntity);
        s.scene->addEntity(s.avatarEntity);
        s.loaded = true;
        s.placeCamera();
        std::vector<float> zero(s.shapeCount, 0.0f);
        setWeights(zero.data(), zero.size());
        return true;
    } catch (const std::exception& e) {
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
    auto& rm = s.engine->getRenderableManager();
    rm.setMorphWeights(rm.getInstance(s.avatarEntity), w.data(), w.size());
    s.lastWeights = w;
    // The mouth interior is dark while the lips are nearly shut and brightens as they part: by how far the
    // inner lips are apart in this pose where that is known (so that teeth bared by a smile are lit like teeth
    // bared by the jaw), otherwise by the jaw alone. The two agree for a jaw that opens the lips 33 mm per unit.
    float jaw = s.job.jawIndex >= 0 && (size_t) s.job.jawIndex < w.size() ? w[(size_t) s.job.jawIndex] : 0.0f;
    float shade = std::fmin(0.85f, 0.22f + 1.1f * std::fmax(jaw, 0.0f));
    if (!s.lipPerShape.empty()) {
        float apart = s.lipGapMM;
        for (size_t k = 0; k < w.size(); k++) apart += w[k] * s.lipPerShape[k];
        shade = std::fmin(0.85f, 0.22f + 0.0335f * std::fmax(apart, 0.0f));
    }
    for (auto* mi : s.mouthInstances) mi->setParameter("shade", shade);
}

void Renderer::setYaw(float degrees) {
    impl->yaw = degrees;
    if (impl->loaded) impl->placeCamera();
}

void Renderer::lipSeal(float& gapMM, float& dose) const {
    gapMM = impl->lipGapMM;
    dose = impl->lipDose;
}

size_t Renderer::anchors(float* out, size_t shapes) const {
    const Impl& s = *impl;
    if (!s.loaded || !out) return 0;
    const size_t n = (size_t) s.job.vertexCount, count = std::min(shapes, s.shapeCount);
    const float* rest = (const float*) s.positions.data();
    const float* normal = (const float*) s.normals.data();
    const float* delta = (const float*) s.deltas.data();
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
            const float* d = delta + (j * n + (size_t) v) * 3;
            p += math::double3{d[0], d[1], d[2]} * (double) w;
        }
        math::double4 c = clip * math::double4{p.x, p.y, p.z, 1.0};
        if (c.w <= 1e-9) continue;
        out[3 * k] = (float) (c.x / c.w * 0.5 + 0.5);
        out[3 * k + 1] = (float) (0.5 - c.y / c.w * 0.5);
        math::double3 towards = eye - p;
        out[3 * k + 2] = normal[3 * v] * towards.x + normal[3 * v + 1] * towards.y + normal[3 * v + 2] * towards.z > 0 ? 1.0f : 0.0f;
    }
    return count;
}

bool Renderer::draw(bool force) {
    Impl& s = *impl;
    if (!s.loaded) return false;
    if (!s.renderer->beginFrame(s.swapChain) && !force) return false;
    s.renderer->render(s.view);
    s.renderer->endFrame();
    s.framesDrawn++;
    return true;
}

void Renderer::drawAndWait() {
    Impl& s = *impl;
    if (!s.loaded) return;
    s.renderer->beginFrame(s.swapChain);             // "false" only advises skipping for pacing; draw regardless
    s.renderer->render(s.view);
    s.renderer->endFrame();
    s.engine->flushAndWait();
    s.framesDrawn++;
}

bool Renderer::drawAndRead(std::vector<uint8_t>& rgba) {
    Impl& s = *impl;
    if (!s.loaded) return false;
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
        // same lens would cut the ears off, so the camera steps back (up to a quarter) to keep the head's
        // width. (The iPhone app does the same in AvatarScene.jobText.)
        double aspect = height > 0 ? double(width) / height : 1.0;
        if (aspect < 0.72) {
            std::istringstream lines(sceneText);
            for (std::string sceneLine; std::getline(lines, sceneLine);) {
                std::istringstream in(sceneLine);
                std::string key;
                double focal = 0, distance = 0, pitch = 0;
                if (in >> key && key == "lens" && in >> focal >> distance >> pitch) {
                    job << "lens " << focal << " " << distance * std::min(0.72 / aspect, 1.25) << " " << pitch << "\n";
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
            if (f[0] == "dir") {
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
        job << extra << "\n";
        return job.str();
    } catch (const std::exception& e) {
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
    } catch (const std::exception& e) {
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
    } catch (const std::exception& e) {
        error = e.what();
        return -1;
    }
}

} // namespace avatar
