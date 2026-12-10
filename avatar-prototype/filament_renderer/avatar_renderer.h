// Draws an avatar stored as plain arrays with Filament. Shared by the Mac test program
// (main.cpp), the iOS app and, later, Android: the same class, a different surface.
//
// A "job" is the small text description written by avatarproto/filament_scene.py (and by
// the phone app): where the avatar's arrays are, the materials, the lighting preset, the
// camera, and optionally a list of frames. See Job::parse for the lines it understands.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace avatar {

struct Part {
    std::string name, material, texture;    // texture: raw RGBA8 file, or "-" for a flat colour
    size_t offset = 0, count = 0;
    float color[3] = {1, 1, 1};
    float roughness = 0.5f;
    int texW = 0, texH = 0;
};

struct Light {
    float dir[3] = {0, -1, 0};
    float color[3] = {1, 1, 1};
    float intensity = 0;
    bool shadows = false;
};

// A piece of the person's hair (core/src/hair.cpp, avc_add_hair): a mesh file (positions, normals, texture
// coordinates, the avatar's vertex each of its vertices moves with, triangles) and its RGBA8 texture, both in the
// avatar's folder.
struct Hair {
    std::string mesh, texture;
    int vertexCount = 0, indexCount = 0, texW = 0, texH = 0;
};

struct Frame {
    float yaw = 0;                           // camera angle around the head, degrees
    std::vector<float> weights;              // blendshape weights, in the avatar's order
};

struct Job {
    std::string dir, materials, ibl, skybox, toneName = "pbrNeutral";
    std::string staticDir;      // where uvs, indices, deltas and ao live when they are shared by all avatars
    // The iris as a picture (square RGBA8, the iris filling 1 / 1.3 of its half width, centred) and the colour
    // of the white of the eye, both taken from the person's photographs when the avatar was made. Without
    // them (avatars made before this existed) an iris is painted from the iris part's colour.
    std::string irisTexture;
    int irisSide = 0;
    float irisRadius = 0;           // the iris' radius in metres; 0: where the parts' own iris band ends
    float sclera[3] = {-1, -1, -1};
    // Draw the eyelashes and the lids' shadow, where the drawing data has them (lashes.txt); `lashes 0` in a job
    // leaves them out, for comparing.
    bool lashes = true;
    // `clay 1` in a job: the skin without the photographs, in one plain colour, so that the head's shape is seen on its own.
    bool clay = false;
    // The person's hair, where the avatar has it (its `hair` lines); `showhair 0` in a job leaves it out, for comparing.
    std::vector<Hair> hair;
    bool showHair = true;
    std::string shadowType = "pcss";   // "pcss": soft, contact-hardening (costly); "pcf": plain filtered shadows
    int width = 1024, height = 1024, msaa = 4, vertexCount = 0, shapeCount = 0, jawIndex = -1;
    float iblIntensity = 30000, iblRotation = 0, skyIntensity = 30000, focal = 85, distance = 1.5f, pitch = 0;
    float aperture = 16, shutter = 1.0f / 125, iso = 100, bloom = 0, vignette = 0, shadowSoftness = 1;
    float skinRoughness = 0.5f, thickness = 0.5f, sssPower = 12, aoStrength = 1, contrast = 1, saturation = 1;
    float target[3] = {0, 0, 0}, sssColor[3] = {0.8f, 0.2f, 0.1f}, background[3] = {0.2f, 0.2f, 0.2f};
    std::vector<Part> parts;
    std::vector<Light> lights;
    std::vector<Frame> frames;

    // Reads the job text; returns false and sets `error` when mesh or parts are missing.
    bool parse(const std::string& text, std::string& error);
};

// The job for an avatar folder written by the core (avc_write_avatar), lit by one of the scene
// presets in `resources` (<scene>.scene and its images; also the shared drawing data and the
// compiled materials). Paths inside the avatar's own lines are pointed at where the files are now.
// Returns an empty string and sets `error` on failure.
// `extra`: job lines added at the end; they override the scene's (e.g. "msaa 1\nshadowtype pcf" for a
// lighter quality tier on slower phones).
std::string composeJob(const std::string& avatarFolder, const std::string& resources, const std::string& scene,
                       int width, int height, std::string& error, const std::string& extra = "");

// Blendshape names in the order of the avatar's morph targets (resources/blendshapes.txt).
std::vector<std::string> blendshapeNames(const std::string& resources);

// Three test frames side by side (neutral; talking smile from the left; blink from the right) as
// RGBA8, top row first, 3*side wide and side high. The same picture on every platform.
bool renderTestSheet(const std::string& avatarFolder, const std::string& resources, const std::string& scene, int side,
                     std::vector<uint8_t>& rgba, std::string& error);

// How fast the animated avatar is drawn off screen: `frames` frames with changing blendshapes and
// camera, each waited for until the GPU has finished it (so the real, overlapping rate is at
// least this). Returns the seconds taken, or a negative number with `error` set.
double drawingSpeed(const std::string& avatarFolder, const std::string& resources, const std::string& scene,
                    int width, int height, int frames, std::string& error, const std::string& extra = "");

class Renderer {
public:
    // nativeLayer: the surface to draw on (a CAMetalLayer* on Apple systems, an ANativeWindow* on
    // Android), or nullptr to draw off screen at
    // width x height (read the picture back with drawAndRead).
    Renderer(void* nativeLayer, int width, int height);
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    // Builds the scene: lights, mesh, blendshapes, materials. Size and frames of the job are ignored.
    bool load(const Job& job, std::string& error);
    void resize(int width, int height);
    void setWeights(const float* weights, size_t count);
    void setYaw(float degrees);

    // The lips at rest. A fitted head can leave the template's lips slightly apart although the photographs
    // show a shut mouth; the renderer then adds a constant dose of the rig's own mouthClose shape to every
    // pose, enough to bring the inner lips together (0.2 mm of overlap), as the Mac pipeline does when it
    // makes an avatar (avatarproto/lips.py, close_neutral_lips). gapMM: the opening it found between the
    // inner lips at the midline (negative when they already overlap); dose: what it adds (0 when nothing
    // is needed, or when the avatar's shapes are not named: no blendshapes.txt next to the shared data).
    void lipSeal(float& gapMM, float& dose) const;

    // Where each blendshape acts, in the picture as it is drawn now: for every shape, the point of the
    // skin it moves most (its "anchor", found once when the avatar is loaded), carried along by the
    // weights last set and seen through the camera as it stands. out receives 3 numbers per shape:
    // x and y as fractions of the picture's width and height (0, 0 = top left) and 1 when the point
    // faces the camera, 0 when it is turned away or the shape moves nothing. Returns the number of shapes written.
    size_t anchors(float* out, size_t shapes) const;

    // How many frames may be on their way to the screen at once; 0 (as it starts): no limit. Frames asked for
    // faster than the GPU finishes them queue up, and a long queue shows every frame late (measured on a
    // Galaxy A56: 0.4 s). With a limit, draw() first waits until all but `frames` of the earlier ones have
    // been handed to the GPU, so the picture stays that close behind the weights it was given.
    void setFramesAhead(int frames);

    // How late the picture is, for the latest frame for which it is known, in seconds counted from the draw()
    // that asked for it: until the renderer's own thread took it up (started), had sent it (sent), the GPU
    // had finished it (finished) and the display showed it (shown). Negative where the system does not say.
    void lateness(double& started, double& sent, double& finished, double& shown) const;

    // One frame to the surface. Filament may advise skipping a frame when the GPU is behind; with
    // force = false the frame is then skipped (returns false), with force = true it is drawn anyway
    // and the display's own pace holds the caller back.
    bool draw(bool force = false);
    void drawAndWait();                            // one frame, never skipped, returns when the GPU is done (for timing)
    bool drawAndRead(std::vector<uint8_t>& rgba);  // off screen: one frame as RGBA8, top row first

private:
    struct Impl;
    Impl* impl;
};

} // namespace avatar
