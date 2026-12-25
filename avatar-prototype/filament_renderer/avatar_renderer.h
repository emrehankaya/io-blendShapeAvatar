// Draws an avatar stored as plain arrays with Filament. Shared by the Mac test program
// (main.cpp), the iOS app and, later, Android: the same class, a different surface.
//
// A "job" is the small text description written by avatarproto/filament_scene.py (and by
// the phone app): where the avatar's arrays are, the materials, the lighting preset, the
// camera, and optionally a list of frames. See Job::parse for the lines it understands.
#pragma once

#include <cstdint>
#include <string>
#include <utility>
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
// scanned: a piece from the avatar's `scan` line, not `hair`: a model of the hair built from a video round the head.
// Same files; drawn with hairscan.mat (its texture shown as photographed, its edge laid over what is behind it).
struct Hair {
    std::string mesh, texture;
    int vertexCount = 0, indexCount = 0, texW = 0, texH = 0;
    bool scanned = false;
};

// What the body is asked to do of itself (Renderer::moveBody).
struct BodyMotion {
    bool walk = false;                       // he walks about the room; false: he stops and turns to us
    float speed = 1.1f;                      // metres a second
    float step = 1;                          // the length of a step beside the usual one at that speed
    int jumps = 0;                           // counted up: he jumps once (standing still for it)
    float jumpHeight = 0.25f;                // metres
    int home = 0;                            // counted up: he walks back to the middle (unless walk is on)
    bool alive = true;                       // standing he breathes, shifts his weight, looks about; false: stands still
    float talk = 0;                          // 0 to 1: he talks with his hands
    int gesture = -1;                        // which of bodyGestureNames ...
    int gestures = 0;                        // ... counted up: he makes it once
    float steer[2] = {0, 0};                 // led by the user: to the picture's right and into it, together 0 to 1. He goes that
                                             // way at `speed`, round what stands there, and jumps on the move; `walk` waits
};

struct Frame {
    float yaw = 0;                           // camera angle around the head, degrees
    float head[3] = {0, 0, 0};               // the head turned on the neck (Renderer::setHeadPose): from the job's last
                                             // `turn <yaw> <pitch> <roll>` line before this frame
    std::vector<float> weights;              // blendshape weights, in the avatar's order
    std::vector<std::pair<std::string, float>> body;    // the body's controls that are not at rest (Renderer::setBodyWeights):
                                             // from the job's last `pose <control> <weight> ...` line before this frame
    float seconds = 0;                       // above 0: the body moves by itself (Renderer::moveBody), so long after the frame
    BodyMotion motion;                       // before, as the job's last `move <walk 0|1> <speed> <step> <jumps> <height>
                                             // <home> <seconds> [<alive 0|1> <talk> <gesture|-> <gestures> [<right> <ahead>]]` line says
    std::string gesture;                     // (its name in the job)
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
    // How much of the teeth the gums leave bare, at the midline, from the biting edge to the gum line, in mm (upper,
    // lower): the job's `teeth <upper> <lower>` line, measured on the person (tools/teeth_from_video.py), else a
    // typical adult's. The template's gums cover far more (5.8 and 4.4 mm); Impl::retractGums pulls them back when the
    // avatar is loaded. `teeth 0 0` leaves the gums as the template has them, for comparing.
    float teethMM[2] = {9.0f, 7.5f};
    // `meshview 1`, `2` or `3` in a job: drawn as Renderer::MeshView Over, Edges or Points from the start, for the tools.
    int meshView = 0;
    // `clay 1` in a job: the skin without the photographs, in one plain colour, so that the head's shape is seen on its own.
    bool clay = false;
    // The person's hair, where the avatar has it (its `hair` lines); `showhair 0` in a job leaves it out, for comparing.
    std::vector<Hair> hair;
    bool showHair = true;
    // `export <folder>` in a job: when the avatar is loaded, write its mesh as this renderer draws it there (the
    // positions, normals and every shape's moves after the gums, teeth and nostrils were fitted to it, and the doses it
    // adds to every pose), for tools/export_avatar_glb.py. Nothing is drawn differently.
    std::string exportDir;
    // `body <folder>`: the default body under the head (body.h), from the folder that holds its files (body.txt); empty: the
    // head alone, as before. Left out too when the folder has none, or the materials no body.filamat.
    std::string bodyDir;
    // `shot face|half|whole [times]`: how much of the person is in the picture. face: the job's own camera. half and whole
    // (only with a body): down to the hips, or to the ground; the camera's height and distance are worked out from this
    // person and the picture's shape, and stand `times` as far as it takes.
    std::string shot = "face";
    float shotTimes = 1;
    // `bodylens <mm>`: the lens for the shots of the body, where the scene wants another than for the face (a room is seen
    // from inside, so from near). 0: the same.
    float bodyFocal = 0;
    // `place <path without ending>`: a real place round him instead of a picture behind (tools/make_places.py; its files are
    // <path>.place, <path>_mesh.bin and <path>_*.ktx2). He stands on its floor, and throws his shadow on it.
    std::string place;
    // `probes 0`: the light on him as it is in the place's middle, wherever he stands (for looking at the difference).
    bool shine = true;                 // the places' shine worked out from their surface maps
    float relief = 1;                  // how much of the skin's normal and roughness map shows (skin_surface.h); 0: neither
    bool probes = true;
    std::string shadowType = "pcss";   // "pcss": soft, contact-hardening (costly); "pcf": plain filtered shadows
    std::string farShadows;            // `farshadows pcf`: plain ones while his head is small in the picture (empty: as shadowType says)
    // "rest <shape> <dose>": a shape the avatar holds at rest. The shapes are the template's, the same for every
    // person, and so is how far open they leave the eyes; a person whose lids rest lower than the template's is given
    // some of eyeBlinkLeft and eyeBlinkRight for good. A weight w that comes in for such a shape is drawn as
    // dose + (1 - dose) * w, so that 1 is still the shape in full (the eye shut, not the lid through the cheek).
    std::vector<std::pair<std::string, float>> rest;
    float shadowFar = 5.0f;            // how far from the camera the light's shadow map reaches, metres ("shadowfar"):
                                       // the map's 2048 texels are spread over that depth, so the nearer, the finer
    int width = 1024, height = 1024, msaa = 4, vertexCount = 0, shapeCount = 0, jawIndex = -1;
    float adapt = 0;                   // `adapt <share>`: down to this share of the width is drawn while the graphics chip does not keep up (0: always all)
    int shadowMap = 0;                 // `shadowmap <texels>`: the key light's shadow map, so many on a side (0: as the view needs)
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
// lighter quality tier on slower phones). `framing <times>` among them: how far the camera stands from the head, in the
// scene's own distances (1: its close view of the face).
std::string composeJob(const std::string& avatarFolder, const std::string& resources, const std::string& scene,
                       int width, int height, std::string& error, const std::string& extra = "");

// Blendshape names in the order of the avatar's morph targets (resources/blendshapes.txt).
std::vector<std::string> blendshapeNames(const std::string& resources);

// The names of the body's controls, in the order of Renderer::setBodyWeights (body.txt in the folder of the body's files).
std::vector<std::string> bodyControlNames(const std::string& folder);
// The names of the gestures he can make (moves.txt in the same folder), in the order of BodyMotion::gesture.
std::vector<std::string> bodyGestureNames(const std::string& folder);

// Three test frames side by side (neutral; talking smile from the left; blink from the right) as
// RGBA8, top row first, 3*side wide and side high. The same picture on every platform.
bool renderTestSheet(const std::string& avatarFolder, const std::string& resources, const std::string& scene, int side,
                     std::vector<uint8_t>& rgba, std::string& error);

// How fast the animated avatar is drawn off screen: `frames` frames with changing blendshapes and
// camera, each waited for until the GPU has finished it (so the real, overlapping rate is at
// least this). Returns the seconds taken, or a negative number with `error` set.
double drawingSpeed(const std::string& avatarFolder, const std::string& resources, const std::string& scene,
                    int width, int height, int frames, std::string& error, const std::string& extra = "");

// The scene's light as it can be changed while the avatar is shown (Renderer::setLighting; the Mac app's lighting
// panel). The key light is the scene's first `light`; the room's light is its `ibl`. The backdrop is as bright as
// the room's light (Filament draws a skybox at the indirect light's intensity when there is one).
struct Lighting {
    float azimuth = 0;          // where the key light stands round the head, degrees: 0 in front (where the camera
                                // stands at yaw 0), +90 at the picture's right (the avatar's left), -90 at its left
    float elevation = 30;       // how high it stands, degrees above level (negative: from below)
    float lux = 30000;          // its intensity
    float color[3] = {1, 1, 1}; // its colour, sRGB
    bool shadows = true;
    float softness = 1;         // how soft the shadows' edges are (the scene's `look` shadow softness, PCSS)
    float room = 30000;         // the room's light (the HDRI's intensity), and so the backdrop's brightness
};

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
    // The camera led round him by hand: how many degrees it looks down on top of the scene's own (up to 80, and -30 from below; it stays
    // over the floor), and how far from his middle to his face it looks (0 to 1, for coming nearer in the body's views).
    // orbits: it keeps off a room's walls smoothly.
    void setOrbit(float pitch, float towardsFace, bool orbits);
    // The head turned on the neck, as a person turns it, the shoulders staying where they are; degrees.
    //   yaw: the face turned towards the avatar's left (its +x side; seen from the front, to the picture's right);
    //   pitch: the face lowered (looking down; negative: up);
    //   roll: the head tilted towards the avatar's right shoulder.
    // The turn is shared out over the neck: part of it at the top of the neck (the head on the spine, about level
    // with the ear lobes), the rest spread down the neck to its base, so that the neck bends and twists along its
    // length instead of at one fold. The hair, the eyes, the teeth and the lashes go with the head. Works on any
    // avatar of the shared topology; the joints are placed from the eyes (see Impl::prepareTurn).
    void setHeadPose(float yaw, float pitch, float roll);

    // The body's joints, moved as the face is: a weight for each of its controls (bodyControlNames), 0 at rest (standing at
    // ease, the arms hanging), 1 as far as the control goes one way ("elbowBendLeft": the elbow bent; "armOutLeft": the arm
    // raised to its side), -1 the other way, where it has one. Any pose is a set of weights, and any movement (a walk, a
    // jump) weights that change over time. The body stands on the ground whatever its legs do; "moveUp" lifts it off, in
    // metres. The head goes with the chest, and turns on it by setHeadPose. Nothing happens without a body.
    void setBodyWeights(const float* weights, size_t count);
    bool hasBody() const;
    // The body walking about and jumping (body_motion.h), instead of setBodyWeights: `seconds` on from the last call, with
    // the weights set by hand added to the movement's own. head: what the head should be turned by, degrees, on top of what
    // it does itself (setHeadPose). The camera follows him.
    void moveBody(const BodyMotion& wanted, const float* weights, size_t count, float seconds, float head[3]);
    // Where he stands: metres to his left and forward from the middle, and his heading in radians. To go on from there when
    // the avatar is loaded again.
    void bodyPlace(float place[3]) const;
    // The camera's distance, without loading anything again: from the face, metres (the job's `lens`), and for the shots of
    // the body (`shot`'s times).
    void setDistance(float metres, float shotTimes);
    void setBodyPlace(const float place[3]);

    // The light, changed while the avatar is shown: the key light's place, intensity, colour and shadows, the
    // room's light (and with it the backdrop). lighting() gives it as the job set it, or as last changed. Nothing is rebuilt;
    // the skin's own scattering follows the new light (skin.mat reads the room's light from the scene).
    Lighting lighting() const;
    void setLighting(const Lighting& light);

    // The lips at rest. A fitted head can leave the template's lips slightly apart although the photographs
    // show a shut mouth; the renderer then adds a constant dose of the rig's own mouthClose shape to every
    // pose, enough to bring the inner lips together (0.2 mm of overlap), as the Mac pipeline does when it
    // makes an avatar (avatarproto/lips.py, close_neutral_lips). gapMM: the opening it found between the
    // inner lips at the midline (negative when they already overlap); dose: what it adds (0 when nothing
    // is needed, or when the avatar's shapes are not named: no blendshapes.txt next to the shared data).
    void lipSeal(float& gapMM, float& dose) const;

    // How far each blendshape parts the inner lips at the midline, in mm per unit of its weight (negative: it shuts
    // them), measured on this avatar between the same two lip vertices as lipSeal. out receives one number per shape,
    // in the avatar's order. Returns the number written: 0 when the lips could not be measured.
    size_t lipOpening(float* out, size_t shapes) const;

    // How much of the upper incisors each blendshape uncovers at the midline, in mm per unit (from the upper lip's inner
    // edge to the teeth's biting edge), and restMM, how much the resting lip leaves above that edge (behind the shut lower
    // lip none of it is seen). Written and returned as lipOpening.
    size_t upperTeeth(float* out, size_t shapes, float& restMM) const;
    // Which share of the picture's width was drawn last (`adapt` in the job; 1: all of it).
    float resolution() const;

    // Where each blendshape acts, in the picture as it is drawn now: for every shape, the point of the
    // skin it moves most (its "anchor", found once when the avatar is loaded), carried along by the
    // weights last set and seen through the camera as it stands. out receives 3 numbers per shape:
    // x and y as fractions of the picture's width and height (0, 0 = top left) and 1 when the point
    // faces the camera, 0 when it is turned away or the shape moves nothing. Returns the number of shapes written.
    size_t anchors(float* out, size_t shapes) const;

    // The avatar's mesh instead of, or over, its picture: for looking at how it is built. It is drawn from the avatar's own
    // vertices as they are posed, so it moves with every shape and turn of the head. False (and nothing changes) without
    // the mesh's material (mesh.filamat) or before an avatar is loaded.
    enum class MeshView { Off, Over, Edges, Points };   // Over: the edges over the avatar; Edges, Points: without it
    bool setMeshView(MeshView view);
    // What the mesh is made of, part by part: "face", "body" (the back of the head, the neck, the shoulders), "eyes",
    // "teeth", "gums" (and the tongue), "lashes", "lidshade" (the lids' shadow and the tears), "hair", "crown" (a second
    // piece of hair). vertices: as they are drawn; points: the places they stand at (where the texture has a seam, or a
    // part ends, two vertices share one). moved: how many of them at least one blendshape moves. Empty without the files.
    struct MeshPart { std::string name; size_t vertices = 0, points = 0, triangles = 0, moved = 0; float color[3] = {0, 0, 0}; };
    std::vector<MeshPart> meshParts();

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
