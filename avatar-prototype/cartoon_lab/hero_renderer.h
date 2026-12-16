// Draws a baked hero (bake.py: <avatar folder>/hero) live with Filament. A trial for the Mac app only; its calls are those of
// the shared renderer (filament_renderer/avatar_renderer.h) that the app uses, with the same meaning.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace hero {

struct Lighting { float azimuth = 0, elevation = 30, lux = 80000, color[3] = {1, 1, 1}; bool shadows = true; float softness = 1, room = 25000; };

class Renderer {
public:
    Renderer(void* nativeLayer, int width, int height);
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    // job: lines. `hero <folder>`, `materials <folder>`, then a scene file's own (ibl, skybox, light, exposure, lens) and `spot`
    // and `backdrop` (the hero's studio).
    bool load(const std::string& job, std::string& error);
    void resize(int width, int height);
    void setWeights(const float* weights, size_t count);
    void setYaw(float degrees);
    void setHeadPose(float yaw, float pitch, float roll);
    Lighting lighting() const;
    void setLighting(const Lighting& light);
    size_t lipOpening(float* out, size_t shapes) const;
    size_t upperTeeth(float* out, size_t shapes, float& restMM) const;
    void lateness(double& started, double& sent, double& finished, double& shown) const;
    bool draw();
    bool drawAndRead(std::vector<uint8_t>& rgba);      // off screen, top row first

private:
    struct Impl;
    Impl* impl;
};

} // namespace hero
