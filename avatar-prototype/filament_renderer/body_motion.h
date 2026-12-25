// The default body standing, walking about, jumping, talking with its hands (README, "Hareketler"). He walks in the steps of a
// real person (walk.h), and stands and talks as one did (standing.h); the gestures and the jump are keyed by hand in Blender
// (body_moves.h). Here it is put together at every moment, and
// comes out as weights of the body's own controls, the same ones the "Beden" card's sliders set, so that a weight set by hand is
// added to them. Only the arithmetic; Renderer::moveBody uses it.
//
// The legs are solved: a foot that stands is held to its place on the ground while the body goes on over it, a foot in the air
// goes as the recorded one went beside the hips (turning on the spot, from where it left the ground to where the body will need
// it next), and legs, knees and ankles are found so that heel and ball are where they should be. So nothing slides, whichever
// way and however fast he goes.
#pragma once

#include "arm_room.h"
#include "avatar_renderer.h"
#include "body.h"
#include "body_moves.h"
#include "ground.h"
#include "standing.h"
#include "walk.h"

namespace avatar {

class BodyMover {
    using float3 = Body::float3;
    using quatf = Body::quatf;
    static constexpr float PI = 3.14159265f, RAD = PI / 180.0f, G = 9.81f;
    static constexpr float PASSES = 0.295f;                              // the share of two steps until the body is over the foot

public:
    // Nobody takes the same step twice, stands without shifting, or keeps his arms still when he sets off (alive only).
    float head[3] = {0, 0, 0};                                           // for the head, degrees: it looks where he goes and is held still
    float focus[2] = {0, 0};                                             // what the camera follows: his place on the ground, eased

    Ground ground;                                                       // where he can go when he is led
    float led = 0;                                                       // 0 to 1, eased: he is led about by the user, and the camera goes with him
    float room = 0;                                                      // and the air over him it needs for a jump, metres, eased

    // What the last moment was made of, for the checks (motion_cli.cpp).
    struct Foot { float3 heel{0}, ball{0}; bool stands = true; float pitch = 0; };
    Foot shown[2];
    float x() const { return px; }
    float z() const { return pz; }
    float heading() const { return psi; }
    float speed() const { return v; }
    int hips() const { return pelvis; }
    bool still() const { return !running && jumpAt < 0 && !pending; }

    BodyMover(const Body& b, const std::string& dir) : body(b), arms(b), gait(dir, b.controls, degreesOf(b)), stands_(dir, b.controls, degreesOf(b)) {
        moves.read(dir, b.controls);
        leap = &moves.clip("jump"); hands = &moves.clip("walkHands");
        for (const BodyMoves::Clip& c : moves.clips) if (c.kind == BodyMoves::Kind::Aside) asides.push_back(&c);
        chestTurn = control("backTurn"); chestLean = control("backLean");
        for (int i = 0; i < 2; i++) for (const Body::Turn& t : b.turns) if (t.control == control(i ? "armForwardRight" : "armForwardLeft") && t.minus != 0) armSwing[i] = t;
        auto bone = [&](const std::string& name) {
            for (size_t i = 0; i < b.bones.size(); i++) if (b.bones[i].name == name) return (int) i;
            throw std::runtime_error("the body has no bone " + name);
        };
        pelvis = bone("Pelvis");
        const float3 hip = b.bones[(size_t) pelvis].joint;
        centre = float3{hip.x, 0, hip.z};
        for (int i = 0; i < 2; i++) {
            Leg& l = legs[i];
            const std::string s = i ? "R" : "L", side = i ? "Right" : "Left";
            l.bones = {bone(s + "Thigh"), bone(s + "Calf"), bone(s + "Foot")};
            l.hip = b.bones[(size_t) l.bones[0]].joint;
            l.ankle = b.bones[(size_t) l.bones[2]].joint;
            l.ball = b.bones[(size_t) bone(s + "Toe0")].joint;
            l.heel = l.ankle;
            float back = 1e9f;
            for (const auto& [bone_, vertex] : b.soles)
                if (bone_ == l.bones[2] && b.points[vertex].z < back) { back = b.points[vertex].z; l.heel = b.points[vertex]; }
            l.reach = length(l.ankle - l.hip);
            const char* names[JOINTS] = {"legForward", "legOut", "legTurn", "kneeBend", "footUp", "footRoll"};
            for (int k = 0; k < JOINTS; k++) {
                const int c = control(names[k] + side);
                for (const Body::Turn& t : b.turns) if (t.control == c) l.turns[k] = t;
            }
            const float3 along = l.ball - l.heel;
            l.points = std::atan2(along.x, along.z);
            const float out = i ? -1.0f : 1.0f;
            l.rest = local(l.ankle);
            l.lane = float3{out * 0.055f * b.size, 0, 0.0f};             // walking, the feet come close to one line
            l.turned = out * 6 * RAD - l.points;                         // and point nearly ahead
        }
        tall = (legs[0].reach + legs[1].reach) / 2 / 0.79f;              // beside the default body's legs
        place(0, 0, 0);
    }

    static constexpr float WIDE = 0.30f;                                 // what he needs to each side, metres

    // Standing at a place on the ground (metres from the middle), turned `to` radians to his left.
    void place(float x, float z, float to) {
        px = x; pz = z; psi = to; v = w = 0;
        put = true;
        running = false; jumpAt = -1; pending = false; active = 0;
        swayed[0] = swayed[1] = 0;
        for (Leg& l : legs) { l.own = {}; l.at = resting(l); l.swings = false; for (float& d : l.solved) d = 0; }
        focus[0] = held[0] = x; focus[1] = held[1] = z;
        hasGoal = homing = byUser = false;
    }

    // `seconds` on from the last call (wanted.steer here in the room's own x and z): the body's weights, those set by hand among them.
    std::vector<float> advance(const BodyMotion& wanted, const std::vector<float>& byHand, float seconds) {
        if (seen < 0) { seen = wanted.jumps; homes = wanted.home; }
        if (wanted.jumps != seen) { seen = wanted.jumps; pending = true; }
        if (asked < 0) asked = wanted.gestures;
        if (wanted.gestures != asked) {
            asked = wanted.gestures;
            const int n = (int) moves.gestures.size();
            gesture = wanted.gesture >= 0 && wanted.gesture < n ? &moves.clip(moves.gestures[(size_t) wanted.gesture]) : nullptr;
            gestureAt = 0;
            left = last;                                                 // from wherever the hands are now
            leftAt = 0; leaves = true;
        }
        if (wanted.home != homes) { homes = wanted.home; homing = true; }
        if (wanted.walk) homing = false;
        seconds = std::min(std::max(seconds, 0.0f), 0.25f);
        since = seconds;
        const int pieces = std::max(1, (int) std::ceil(seconds * 90));
        for (int i = 0; i < pieces; i++) step(wanted, seconds / (float) pieces);
        std::vector<float> now = weights(byHand);
        arms.hold(now, seconds, put);
        put = false;
        return now;
    }

private:
    struct Stand { float x = 0, z = 0, yaw = 0; };                       // a flat foot: the ankle over the ground, the foot turned
    static constexpr int JOINTS = 6;                                     // of a leg: the hip's three, the knee, the ankle's two
    struct Leg {
        std::array<int, 3> bones{};
        Body::Turn turns[JOINTS];
        float3 hip{0}, ankle{0}, heel{0}, ball{0}, rest{0}, lane{0};
        float reach = 0, points = 0, turned = 0;
        Stand at, from, own;                                             // own: how he happens to stand, beside the usual
        Stand gap;                                                       // how far from the recorded place it left the ground
        bool swings = false;
        float solved[JOINTS] = {};                                      // degrees
        float lift = 0;                                                  // of the whole foot, now
    };
    struct Key { float at, value; };

    const Body& body;
    ArmRoom arms;                        // what keeps the hands out of the clothes
    bool put = true;                     // he was put somewhere: nothing to ease from
    int pelvis = 0;
    float sag = 0;                       // how much lower than they would be the legs hold the hips, metres
    float tip = 0, since = 0;            // how far the hips tip to help a leg at its limit, degrees; seconds since the last picture
    float3 centre{0};
    Leg legs[2];
    float tall = 1;
    float px = 0, pz = 0, psi = 0, v = 0, w = 0;                         // the body's place, heading and speeds
    float phase = 0, cycle = 1.1f, active = 0;                           // two steps: from 0 the left heel is down, from 0.5 the right one; how long they take
    bool running = false, hasGoal = false, homing = false, pending = false;
    float goal[2] = {0, 0}, bearing = 0, looks = 0;
    int visited = 0, seen = -1, homes = 0;
    float held[2] = {0, 0}, roomHeld = 0;
    // The movements: how much of each there is, and where in them he is.
    BodyMoves moves;
    const BodyMoves::Clip *leap = nullptr, *gesture = nullptr;
    const BodyMoves::Clip* hands = nullptr;                              // the fingers while he walks
    Walk gait;
    Standing stands_;
    const BodyMoves::Frame* stood = nullptr;                             // as he stands or talks now
    const BodyMoves::Frame* stepping = nullptr;                          // the pose of the step he is in
    float swayed[2] = {0, 0};                                            // the hips beside the recorded ones, metres (the room's x and z): they go with the feet that stand
    float hurry = 0, bends = 0;                                          // 0 to 1; how much more he turns on his way than in the recording, radians a metre
    float larger = 1, chosenFor[2] = {0, 0}, chosenAt = 0;               // his strides beside the recorded one's; how fast and turning how much it was looked for, seconds ago
    float idles = 0, talks = 0, gestureAt = 0, leftAt = 1e9f, surge = 0;
    int asked = -1;
    float via[2] = {0, 0}, lookedAt = 0;                                 // where he heads for on a way round something; seconds until he looks again
    bool detour = false;
    bool byUser = false;                                                 // led since he last walked by himself: he stays as he was left
    float carry = 0;                                                     // how fast a jump takes him along, metres a second
    bool leaves = false;
    BodyMoves::Frame last, left;
    // What makes him somebody and not a clockwork.
    std::vector<const BodyMoves::Clip*> asides;
    const BodyMoves::Clip* aside = nullptr;                              // what he does by himself while he stands
    float asideAt = 0, stoodFor = 0, nextAside = 7, asideOther = 0;      // seconds; mirrored or not
    size_t asideWas = 0;
    uint32_t chance = 20261225;                                          // where the dice are (the same every time he is started: the tests are to repeat)
    float lived = 0, alive = 0;                                          // seconds; eased 0 to 1
    int chestTurn = 0, chestLean = 0;
    Body::Turn armSwing[2];
    float hang[2] = {0, 0}, hangs[2] = {0, 0}, spun = 0;                 // the arms as they swing by their own weight: degrees ahead, how fast; how fast he turned
    float glance[3] = {0, 0, 0}, glances[3] = {0, 0, 0}, nextGlance = 3; // where he looks beside his way, degrees, eased (and once more)
    float glanced[3] = {0, 0, 0};
    float nextStep = 10;
    float dice() { chance = chance * 1664525u + 1013904223u; return (float) (chance >> 8) / 16777216.0f; }
    float dice(float a, float b) { return a + (b - a) * dice(); }
    // Slow wandering, never the same twice: about -1 to 1.
    static float wander(float t, float k) { return 0.5f * std::sin(0.83f * t + 1.7f * k) + 0.3f * std::sin(1.37f * t + 2.9f * k * k) + 0.2f * std::sin(2.21f * t + 4.1f * k); }
    // The jump: seconds into it (-1: none), its height and the lengths of its parts.
    float jumpAt = -1, high = 0.25f, parts[5] = {0, 0, 0, 0, 0};

    static std::vector<float> degreesOf(const Body& b) {
        std::vector<float> out(b.controls.size(), 0.0f);
        for (const Body::Turn& t : b.turns) if (t.bone >= 0 && t.plus != 0 && !b.bones[(size_t) t.bone].name.ends_with("Clavicle")) out[(size_t) t.control] = b.controls[(size_t) t.control].rfind("back", 0) == 0 ? out[(size_t) t.control] + t.plus : t.plus;
        return out;
    }
    int control(const std::string& name) const {
        for (size_t i = 0; i < body.controls.size(); i++) if (body.controls[i] == name) return (int) i;
        throw std::runtime_error("the body has no control " + name);
    }
    static float wrap(float a) { return std::remainder(a, 2 * PI); }
    static float clamp(float x, float lo, float hi) { return std::min(std::max(x, lo), hi); }
    static float mix(float a, float b, float t) { return a + (b - a) * t; }
    static float smooth(float t) { t = clamp(t, 0, 1); return t * t * (3 - 2 * t); }
    static float3 round(const float3& p, float yaw) {                    // turned to the left about the vertical
        const float c = std::cos(yaw), s = std::sin(yaw);
        return {c * p.x + s * p.z, p.y, c * p.z - s * p.x};
    }
    float3 local(const float3& p) const { return {p.x - centre.x, 0, p.z - centre.z}; }
    Stand resting(const Leg& l) const { const float3 o = round(l.rest + float3{l.own.x, 0, l.own.z}, psi); return {centre.x + px + o.x, centre.z + pz + o.z, psi + l.own.yaw}; }

    // A curve through keys, without overshooting them (Fritsch and Carlson); round: the last key is the first again.
    template <size_t N> static float curve(const Key (&k)[N], float at, bool closed = false) {
        auto slope = [&](int i) {
            const int n = (int) N;
            auto rise = [&](int j) {                                     // from key j to the next
                if (closed) j = (j + n - 1) % (n - 1);
                else if (j < 0 || j > n - 2) return 0.0f;
                return (k[j + 1].value - k[j].value) / (k[j + 1].at - k[j].at);
            };
            const float a = rise(i - 1), b = rise(i);
            return a * b <= 0 ? 0.0f : 2 * a * b / (a + b);
        };
        if (at <= k[0].at) return k[0].value;
        for (size_t i = 0; i + 1 < N; i++) {
            if (at > k[i + 1].at) continue;
            const float d = k[i + 1].at - k[i].at, t = (at - k[i].at) / d, u = 1 - t;
            return k[i].value * u * u * (1 + 2 * t) + k[i + 1].value * t * t * (1 + 2 * u) + d * (slope((int) i) * t * u * u - slope((int) i + 1) * t * t * u);
        }
        return k[N - 1].value;
    }

    // ---- where he goes ----------------------------------------------------------------------------------------------
    // The part of the room he walks about in, metres from where he starts: behind it rather than towards the camera.
    void nextGoal() {
        for (int tries = 0; tries < 24; tries++) {
            visited++;
            if (visited % 4 == 0) { goal[0] = 0.25f * ((visited / 4) % 2 ? 1.0f : -1.0f); goal[1] = -0.1f; }       // now and then up to us
            else {
                const float a = 2 * PI * std::fmod(0.31f + 0.618034f * (float) visited, 1.0f), r = std::sqrt(0.35f + 0.65f * std::fmod(0.754878f * (float) visited, 1.0f));
                goal[0] = 1.35f * r * std::cos(a);
                goal[1] = -1.25f + 1.1f * r * std::sin(a);
            }
            const float dx = goal[0] - px, dz = goal[1] - pz;
            if (std::hypot(dx, dz) > 1.1f && std::fabs(wrap(std::atan2(dx, dz) - psi)) < 2.4f) break;
        }
        hasGoal = true;
    }

    void step(const BodyMotion& wanted, float dt) {
        if (dt <= 0) return;
        if (jumpAt >= 0) {
            jumpAt += dt;
            if (jumpAt >= parts[0] + parts[1] + parts[2] + parts[3] + parts[4]) jumpAt = -1;
        }
        const bool jumping = jumpAt >= 0;
        float fast = 0, turning = 0;
        bearing = 0;
        float way[2] = {wanted.steer[0], wanted.steer[1]};
        const bool steered = std::hypot(way[0], way[1]) > 0.05f;
        if (steered) { byUser = true; homing = hasGoal = detour = false; lookedAt = 0; }
        else if (wanted.walk || homing) byUser = false;
        led += ((byUser ? 1.0f : 0.0f) - led) * std::min(dt / 0.7f, 1.0f);
        if (steered) {
            // What stands in the way takes from the way he is led what goes into it: he goes along it, or stops before it.
            for (float far : {0.12f, 0.30f}) {
                const float l = std::max(std::hypot(way[0], way[1]), 1e-4f), x = px + way[0] / l * far, z = pz + way[1] / l * far;
                if (ground.at(x, z) >= WIDE) continue;
                float ax, az;
                ground.away(x, z, ax, az);
                if (const float into = way[0] * ax + way[1] * az; into < 0) { way[0] -= into * ax; way[1] -= into * az; }
            }
        }
        const float much = std::min(std::hypot(way[0], way[1]), 1.0f);
        if (steered && !jumping && !pending) {
            if (much > 0.12f) {
                bearing = wrap(std::atan2(way[0], way[1]) - psi);
                fast = clamp(wanted.speed, 0.3f, 2.0f) * much * (0.25f + 0.75f * std::pow(std::max(std::cos(clamp(bearing, -1.5f, 1.5f)), 0.0f), 1.2f));
                turning = clamp(4.5f * bearing, -3.0f, 3.0f);
            }
        } else if (!jumping && !pending) {
            float far = 0;
            bool goes = false;
            if (wanted.walk) {
                if (!hasGoal || std::hypot(goal[0] - px, goal[1] - pz) < 0.45f) nextGoal();
                goes = true;
            } else hasGoal = false;
            if (homing && !wanted.walk) { goal[0] = goal[1] = 0; goes = true; }
            if (!goes) { detour = false; lookedAt = 0; }
            if (goes) {
                far = std::hypot(goal[0] - px, goal[1] - pz);
                if (homing && far < 0.05f) homing = goes = false;
            }
            const float pace = clamp(wanted.speed, 0.3f, 2.0f);
            if (goes) {
                // Straight there, or round what stands between (he may have been led behind it).
                if ((lookedAt -= dt) <= 0) {
                    lookedAt = 0.2f;
                    via[0] = goal[0]; via[1] = goal[1];
                    detour = !ground.clear(px, pz, goal[0], goal[1], std::min(WIDE - 0.05f, ground.at(px, pz) - 0.005f)) && ground.round(px, pz, via[0], via[1], WIDE);
                }
                const float* to = detour ? via : goal;
                bearing = wrap(std::atan2(to[0] - px, to[1] - pz) - psi);
                fast = pace * ((detour ? 0.12f : 0.34f) + (detour ? 0.88f : 0.66f) * std::pow(std::max(std::cos(clamp(bearing, -1.5f, 1.5f)), 0.0f), 1.5f));
                if (homing) fast = std::min(fast * (std::fabs(bearing) > 1.2f ? 0.0f : 1.0f), std::sqrt(2 * 0.45f * far) + 0.02f);
                turning = clamp(2.2f * bearing, -1.15f, 1.15f);
                if (homing && far < 0.25f) turning *= far / 0.25f;
            } else if (!byUser && std::fabs(psi) > (running ? 0.02f : 0.2f)) {      // standing: he turns to us
                turning = v > 0.25f ? 0.0f : clamp(2.6f * -psi, -1.7f, 1.7f);
            }
        }
        // Nobody goes round a sharp bend at full speed: he would have to be held by more than his feet.
        fast = std::min(fast, std::max(1.4f / std::max(std::fabs(w), 0.1f), 0.3f));
        const float was = v;
        v += byUser ? clamp(fast - v, -2.8f * dt, 2.2f * dt) : clamp(fast - v, -1.6f * dt, 1.1f * dt);
        if (jumping) v = travels();
        surge += ((v - was) / dt - surge) * std::min(dt / 0.18f, 1.0f);
        const float round_ = std::fabs(turning);                         // how much he wants to turn: his steps come the quicker
        // Nobody turns on over a leg that is already across the other: the next step comes first.
        if (!jumping) for (int i = 0; i < 2; i++) {
            if (legs[i].swings) continue;
            const float3 to = round({legs[i].at.x - centre.x - px, 0, legs[i].at.z - centre.z - pz}, -psi);
            turning *= 1 - 0.9f * smooth(((i ? to.x : -to.x) / tall - 0.08f) / 0.12f);
        }
        const float turns = byUser ? 14.0f : 5.0f;
        w += clamp(turning - w, -turns * dt, turns * dt);
        const bool goesOn = fast > 0 || std::fabs(turning) > 0.03f || v > 0.01f || std::fabs(w) > 0.03f;
        if (!goesOn) v = w = 0;
        const float from[2] = {px, pz};

        // The feet, one after the other.
        if (goesOn && !running && !jumping) {
            running = true;
            if (wanted.alive && std::fabs(turning) < 0.6f) stands();
            else for (Leg& l : legs) l.own = {};
            setsOff(turning >= 0 ? 0 : 1, fast, turning);                // the foot on the side he turns to goes first
        }
        // His steps beside the recorded one: a faster walk is made of quicker and of longer ones, rather of quicker ones.
        const float walks = smooth(v / 0.45f), step = clamp(wanted.step, 0.5f, 1.5f);
        if (running) {
            const float over_ = std::max(v, 0.02f) / gait.speed() / tall;
            const float quicker = clamp(std::pow(over_, over_ > 1 ? 0.62f : 0.45f) / std::pow(step, 0.8f), 0.70f, 1.45f);
            const float slowest = mix(mix(1.25f, 0.80f, smooth((std::max(round_, std::fabs(w)) - 0.9f) / 1.2f)), 1.5f, smooth((v - 0.6f) / 0.4f));
            cycle += (clamp(2 * gait.seconds() / quicker, 0.70f, slowest) - cycle) * std::min(dt / 0.12f, 1.0f);
            strides(dt);
        }
        psi = wrap(psi + w * dt / 2);
        if (jumping && byUser && jumpAt < parts[0]) gathers();
        else { px += v * std::sin(psi) * dt; pz += v * std::cos(psi) * dt; }
        psi = wrap(psi + w * dt / 2);
        if (byUser || detour) {                                          // never into a thing
            for (int k = 0; k < 2; k++) {
                const float in = WIDE - 0.02f - ground.at(px, pz);
                if (in <= 0) break;
                float ax, az;
                ground.away(px, pz, ax, az);
                px += ax * in; pz += az * in;
            }
            if (ground.at(px, pz) < std::min(WIDE - 0.05f, ground.at(from[0], from[1]))) { px = from[0]; pz = from[1]; }
            // (held up by one he goes no faster than he gets on, and his feet with him)
            const float gets = std::max(((px - from[0]) * std::sin(psi) + (pz - from[1]) * std::cos(psi)) / dt, 0.0f) + 0.05f;
            if (!jumping && v > gets) v += (gets - v) * std::min(dt / 0.12f, 1.0f);
        }
        if (jumping) flies();
        else if (running) for (int i = 0; i < 2; i++) if (aloft(i) < 0) pivots(legs[i]);
        if (running) {
            // A heel touches down: the next step is looked for. Within one, only when he is wanted to go quite another way.
            const int was_ = phase < 0.5f ? 0 : 1;
            // (a foot left behind further than the recorded one, by a sudden turn or start, is not waited for)
            float late = 0;
            if (stepping) for (int i = 0; i < 2; i++) if (!legs[i].swings) {
                const Stand r = recorded(i);
                late = std::max(late, (r.x - legs[i].at.x) * std::sin(psi) + (r.z - legs[i].at.z) * std::cos(psi));
            }
            hurry += (walks * smooth((late / tall - 0.08f) / 0.20f) - hurry) * std::min(dt / 0.10f, 1.0f);
            phase += dt / cycle * (1 + 1.2f * hurry);
            phase -= std::floor(phase);
            const int side_ = phase < 0.5f ? 0 : 1;
            const float soon = v + clamp(fast - v, -0.4f, 0.4f), turn = (w + turning) / 2;
            chosenAt += dt;
            if (side_ != was_ || (chosenAt > 0.15f && share() < 0.8f && (std::fabs(soon - chosenFor[0]) > 0.35f || std::fabs(turn - chosenFor[1]) > 0.7f))) {
                const float at_ = gait.next(side_, soon / tall, turn, side_ != was_ ? 0 : share());
                if (side_ == was_) phase = (side_ + at_) / 2;
                chosenFor[0] = soon; chosenFor[1] = turn; chosenAt = 0;
                larger = clamp(v * cycle / (2 * gait.seconds() * gait.speed() * tall), 0, 1.6f);
            }
            stepping = &gait.pose(share(), larger, dt);
            const float calm = 1 - smooth((std::fabs(w) - 0.15f) / 0.5f);     // (turning on the spot he stands as usual)
            bool settled = !goesOn;
            for (int i = 0; i < 2; i++) {
                Leg& l = legs[i];
                if (const float s = aloft(i); s >= 0) {
                    const Stand real = recorded(i);
                    if (!l.swings) { l.swings = true; l.from = l.at; l.gap = {l.at.x - real.x, l.at.z - real.z, wrap(l.at.yaw - real.yaw)}; }
                    const float t = (1 - s) * (1 - gait.lifts()) * cycle / 2, there = psi + w * t, over = psi + w * t / 2;
                    // (round a bend further apart, or one leg comes across the other)
                    const float3 spot = (l.rest + float3{l.own.x, 0, l.own.z} * calm) * (1 - walks) + l.lane * (walks * (1 + 1.1f * std::min(std::fabs(w), 1.4f)));
                    const float yaw = there + clamp(w * cycle * 0.3f, -0.40f, 0.40f);          // half of what he turns while he stands on it
                    const float3 o = round(spot + float3{0, 0, v * cycle * PASSES}, yaw);
                    const Stand to{centre.x + px + v * t * std::sin(over) + o.x, centre.z + pz + v * t * std::cos(over) + o.z, yaw + l.turned * walks + l.own.yaw * calm * (1 - walks)};
                    // (it is late in leaving and early in arriving, as a leg swung from the hip is)
                    static constexpr Key SWING[] = {{0, 0}, {0.26f, 0.205f}, {0.45f, 0.425f}, {0.605f, 0.635f}, {0.80f, 0.875f}, {0.90f, 0.965f}, {1, 1}};
                    const float far = curve(SWING, s), left = 1 - smooth(s / 0.75f);
                    // Walking it goes the recorded way, from where it stood; turning on the spot from the one place to the other.
                    const float x = mix(l.from.x, to.x, far), z = mix(l.from.z, to.z, far), turns_ = wrap(l.from.yaw + wrap(to.yaw - l.from.yaw) * far - psi);
                    l.at = {mix(x, real.x + l.gap.x * left, walks), mix(z, real.z + l.gap.z * left, walks), psi + clamp(mix(turns_, clamp(wrap(real.yaw + l.gap.yaw * left - psi), -0.38f, 0.38f), walks), -TWISTS, TWISTS)};
                } else l.swings = false;
                const Stand r = resting(l);
                if (l.swings || std::hypot(l.at.x - r.x, l.at.z - r.z) > (wanted.alive ? 0.012f : 0.005f) || std::fabs(wrap(l.at.yaw - r.yaw)) > 0.05f) settled = false;
            }
            if (settled) {
                running = false;
                if (wanted.alive) for (Leg& l : legs) {                   // he stays as he has come to stand: nothing is shuffled into place
                    const float3 o = round({l.at.x - centre.x - px, 0, l.at.z - centre.z - pz}, -psi);
                    l.own = {o.x - l.rest.x, o.z - l.rest.z, wrap(l.at.yaw - psi)};
                }
            }
        } else if (!jumping) {
            for (Leg& l : legs) {                                        // the last few millimetres
                const Stand r = resting(l);
                const float near = std::min(dt / 0.15f, 1.0f);
                l.at.x += (r.x - l.at.x) * near; l.at.z += (r.z - l.at.z) * near; l.at.yaw += wrap(r.yaw - l.at.yaw) * near;
            }
        }
        // Where the feet stand elsewhere than the recorded ones do (a turn begun or ended in the middle of a step), the hips go
        // some of the way with them: the weight stays over the legs.
        float drawn[2] = {0, 0};
        if (running && stepping) for (int i = 0; i < 2; i++) if (!legs[i].swings) {
            const Stand r = recorded(i);
            const float much = 0.6f * walks * (legs[1 - i].swings ? 1.0f : 0.5f);
            drawn[0] += much * clamp(legs[i].at.x - r.x, -0.25f, 0.25f); drawn[1] += much * clamp(legs[i].at.z - r.z, -0.25f, 0.25f);
        }
        for (int k = 0; k < 2; k++) swayed[k] += (drawn[k] - swayed[k]) * std::min(dt / 0.14f, 1.0f);
        lives(wanted, dt, was, steered);
        active += ((running ? 1.0f : 0.0f) - active) * std::min(dt / 0.16f, 1.0f);
        if (!running && active < 0.002f) active = 0;
        // Led, he gathers himself for it from the step he is in, as soon as both feet are down; else he comes to stand first.
        if (pending && !jumping && (byUser ? !legs[0].swings && !legs[1].swings : !running && active < 0.05f)) {
            pending = false;
            carry = 0;
            startJump(wanted.jumpHeight);
            if (byUser) startGathering();
            if (steered && much > 0.12f) {
                const float over = parts[1] / 2 + parts[2] + parts[3] / 2, s = std::sin(psi), c = std::cos(psi);
                for (carry = std::min(clamp(wanted.speed, 0.3f, 2.0f) * 1.15f, 1.9f); carry > 0.05f; carry *= 0.85f) {
                    bool clear = true;                                   // no further than there is room for
                    for (float t = 0.2f; t <= 1; t += 0.2f) clear = clear && ground.at(over0[0] + s * carry * over * t, over0[1] + c * carry * over * t) >= WIDE;
                    if (clear) break;
                }
                if (carry <= 0.05f) carry = 0;
            }
            running = false;
        }
        // Standing about, talking with the hands, a gesture: each comes and goes softly.
        const bool busy = jumping || pending;
        idles += ((wanted.alive && !busy ? 1.0f : 0.0f) - idles) * std::min(dt / (busy ? 0.12f : 0.40f), 1.0f);
        if (idles < 0.001f && !wanted.alive) idles = 0;
        const float speaks = busy ? 0.0f : clamp(wanted.talk, 0, 1);
        talks += clamp(speaks - talks, -dt / 0.9f, dt / 0.6f);
        if (idles > 0 || speaks > 0 || talks > 0) stood = &stands_.pose(speaks > 0, dt, [&] { return dice(); });
        if (gesture) {
            gestureAt += dt;
            if (gestureAt >= gesture->seconds || jumping) { gesture = nullptr; left = last; leftAt = 0; leaves = true; }
        }
        leftAt += dt;
        looks += (clamp(0.45f * bearing, -0.5f, 0.5f) - looks) * std::min(dt / 0.35f, 1.0f);
        const bool aloft = jumpAt >= 0 && jumpAt < parts[0] + parts[1] + parts[2];
        roomHeld += ((aloft ? high + 0.12f : 0.0f) - roomHeld) * std::min(dt / 0.16f, 1.0f);
        room += (roomHeld - room) * std::min(dt / 0.16f, 1.0f);
        if (room < 1e-4f && !aloft) room = 0;
        // (ahead of him by as much as the easing would leave it behind)
        const float at[2] = {px + 0.5f * v * std::sin(psi), pz + 0.5f * v * std::cos(psi)};
        for (int k = 0; k < 2; k++) {
            held[k] += (at[k] - held[k]) * std::min(dt / 0.28f, 1.0f);
            focus[k] += (held[k] - focus[k]) * std::min(dt / 0.28f, 1.0f);
        }
    }

    // Another way to stand, for when he comes to stand next: a foot a little ahead, turned out more or less.
    void stands() {
        const float ahead = dice(-0.040f, 0.040f), out = dice(-0.004f, 0.016f);
        for (int i = 0; i < 2; i++) legs[i].own = {(i ? -out : out) * tall, (i ? -ahead : ahead) * tall, (i ? -1.0f : 1.0f) * dice(-0.02f, 0.11f)};
    }

    // What nobody asks him for: the arms' weight, looks aside, and what he does while he waits.
    void lives(const BodyMotion& wanted, float dt, float was, bool steered) {
        alive += ((wanted.alive ? 1.0f : 0.0f) - alive) * std::min(dt / 0.5f, 1.0f);
        if (!wanted.alive && alive < 0.002f) alive = 0;
        lived += dt;

        // The arms hang from the shoulders: they stay behind as he sets off, swing on as he stops, fly out as he turns.
        const bool free = jumpAt < 0 && !pending && wanted.alive;
        const float ahead = free ? clamp((v - was) / dt, -4, 4) : 0.0f, spin = free ? clamp((w - spun) / dt, -9, 9) : 0.0f;
        spun = w;
        for (int i = 0; i < 2; i++) {
            const float pushed = ahead - (i ? -0.18f : 0.18f) * spin;
            hangs[i] += (-30 * hang[i] - 4.2f * hangs[i] - 1.25f * pushed / RAD) * dt;
            hang[i] = clamp(hang[i] + hangs[i] * dt, -16, 16);
        }

        // Looks aside, and back.
        const bool busy = gesture || aside || talks > 0.01f || jumpAt >= 0;
        if (busy || !wanted.alive) { for (float& g : glance) g = 0; nextGlance = std::max(nextGlance, 1.5f); }
        else if ((nextGlance -= dt) <= 0) {
            const bool away = glance[0] != 0;
            if (away) { for (float& g : glance) g = 0; nextGlance = dice(2.2f, 6.0f); }
            else {
                const float far = (running ? steered ? 8.0f : 13.0f : 9.0f) * dice(0.45f, 1.0f);
                glance[0] = dice() < 0.5f ? -far : far; glance[1] = dice(-3, 3.5f); glance[2] = 0.16f * glance[0];
                nextGlance = dice(0.8f, 2.4f);
            }
        }
        for (int k = 0; k < 3; k++) {
            glances[k] += (glance[k] - glances[k]) * std::min(dt / 0.11f, 1.0f);
            glanced[k] += (glances[k] - glanced[k]) * std::min(dt / 0.11f, 1.0f);
        }

        // Standing about for a while he does something of his own, or moves his feet.
        const bool waits = wanted.alive && !running && jumpAt < 0 && !pending && talks < 0.01f && !gesture;
        if (!waits) {
            if (aside && !(running && v == 0 && !gesture && talks < 0.01f && !pending)) { aside = nullptr; left = last; leftAt = 0; leaves = true; }
            if (v > 0.01f || !wanted.alive) stoodFor = 0;
        } else stoodFor += dt;
        if (!wanted.alive && !running) for (Leg& l : legs) l.own = {};
        if (stoodFor == 0) { nextAside = dice(4.0f, 8.0f); nextStep = dice(8.0f, 13.0f); }
        if (aside) {
            asideAt += dt;
            if (asideAt >= aside->seconds) { aside = nullptr; nextAside = stoodFor + dice(5.0f, 11.0f); }
        } else if (waits && !asides.empty() && stoodFor > nextAside) {
            size_t k = std::min((size_t) (dice() * (float) asides.size()), asides.size() - 1);
            if (k == asideWas) k = (k + 1) % asides.size();
            aside = asides[asideWas = k];
            asideAt = 0; asideOther = dice();
        } else if (waits && !aside && stoodFor > nextStep) {
            stands();
            running = true;
            setsOff(dice() < 0.5f ? 0 : 1, 0, 0);
            nextStep = stoodFor + dice(9.0f, 16.0f);
        }
    }

    // In a sharp turn a leg cannot twist as far as the body goes round: the foot it stands on turns with it, on its ball.
    static constexpr float TWISTS = 0.5f;
    void pivots(Leg& l) const {
        const float twisted = wrap(psi - l.at.yaw), over = std::fabs(twisted) - TWISTS;
        if (over <= 0) return;
        const float to = l.at.yaw + (twisted > 0 ? over : -over);
        const float3 arm = (shown[&l == &legs[1]].pitch > 0 ? l.heel : l.ball) - l.ankle, a = round(arm, l.at.yaw), b = round(arm, to);
        l.at = {l.at.x + a.x - b.x, l.at.z + a.z - b.z, to};
    }

    // ---- the steps --------------------------------------------------------------------------------------------------
    float share() const { return clamp(2 * phase - (phase < 0.5f ? 0.0f : 1.0f), 0, 1); }                                // of the step he is in
    // How far a foot in the air is on its way, 0 to 1; below 0: it is on the ground.
    float aloft(int leg) const { return leg == gait.side() ? -1 : (share() - gait.lifts()) / (1 - gait.lifts()); }
    void strides(float dt) {
        bends += (clamp(w / std::max(v, 0.35f) - gait.turning() / gait.speed(), -1.3f, 1.3f) - bends) * std::min(dt / 0.12f, 1.0f);
        larger += (clamp(v * cycle / (2 * gait.seconds() * gait.speed() * tall), 0, 1.6f) - larger) * std::min(dt / 0.07f, 1.0f);
    }
    // From standing: the step in which this foot is the one to leave the ground, just before it does.
    void setsOff(int lifting, float speed, float turning) {
        if (active < 0.05f) gait.forget();
        gait.next(1 - lifting, speed / tall, turning);
        chosenFor[0] = speed; chosenFor[1] = turning; chosenAt = 0;
        phase = (1 - lifting) * 0.5f + std::max(gait.lifts() - 0.06f, 0.0f) / 2;
        cycle = clamp(2 * gait.seconds(), 0.9f, 1.2f);
        stepping = nullptr;
        hurry = 0;
        strides(1);
    }
    // Where the recorded foot is now, on the ground here. (Going round another bend than the recorded one the way ahead of him and
    // behind him bends differently, and his feet with it.)
    Stand recorded(int i) const {
        const float* free = stepping->data() + body.controls.size();
        const float ahead = free[BodyMoves::FootAheadLeft + i] * tall;
        const float side = free[BodyMoves::FootSideLeft + i] * tall + bends * ahead * ahead / 2, most = 0.26f * tall;
        const float3 o = round({most * std::tanh(side / most), 0, ahead}, psi);         // (never a lunge to the side)
        return {centre.x + px + o.x, centre.z + pz + o.z, psi + bends * ahead + free[BodyMoves::FootTurnLeft + i] * RAD};
    }

    // ---- the jump ---------------------------------------------------------------------------------------------------
    // Down, off, through the air as a thrown thing goes, caught by the knees, up again. Heights are the hips', metres.
    // (the poses are keyed; how high he is follows from the height of the jump)
    static constexpr float LEAVES = 0.046f, LANDS = 0.024f;              // the hips over their height at rest as the toes leave and meet the ground
    float deep() const { return (0.17f + 0.22f * high) * tall; }
    float caught() const { return (0.11f + 0.28f * high) * tall; }
    void startJump(float height) {
        high = clamp(height, 0.05f, 0.6f);
        const float up = std::sqrt(2 * G * high), down = std::sqrt(2 * G * (high + LEAVES - LANDS));
        parts[0] = leap->marks[0];
        parts[1] = 1.9f * (deep() + LEAVES) / up;
        parts[2] = (up + down) / G;
        parts[3] = 2.1f * (caught() + LANDS) / down;
        parts[4] = leap->seconds - leap->marks[3];
        if (byUser) { parts[0] *= 0.55f; parts[4] *= 0.6f; }              // at a key's press there is no time to lose
        jumpAt = 0;
    }
    // On the move: how fast the body goes along now, and where its feet are, left behind as they leave the ground and set
    // down ahead, where the body comes to rest over them.
    float came[2] = {0, 0}, over0[2] = {0, 0}, cameBy = 0, hipsWere = 0, gap = 0;   // where he was, where he leaves from, how fast and how high he was; how far apart his feet were
    int closes = -1;                                                     // the foot he brings up beside the other
    // Before a jump out of a step the foot behind comes up beside the one ahead, and he crouches over both.
    void startGathering() {
        for (Leg& l : legs) l.own = {};
        came[0] = over0[0] = px; came[1] = over0[1] = pz; cameBy = v;
        float ahead[2];
        for (int i = 0; i < 2; i++) { const Stand r = resting(legs[i]); ahead[i] = (legs[i].at.x - r.x) * std::sin(psi) + (legs[i].at.z - r.z) * std::cos(psi); }
        const int first = ahead[1] > ahead[0];
        closes = -1;
        for (int k : {first, 1 - first}) {                               // no room ahead: the one ahead goes back
            const Stand r = resting(legs[k]);
            const float x = px + legs[k].at.x - r.x, z = pz + legs[k].at.z - r.z;
            if (ground.at(x, z) < WIDE - 0.02f && k == first) continue;
            over0[0] = x; over0[1] = z; closes = 1 - k;
            break;
        }
        if (closes < 0) {                                                // no room at either: he stays, and the foot further off comes to him
            float off[2];
            for (int i = 0; i < 2; i++) { const Stand r = resting(legs[i]); off[i] = std::hypot(legs[i].at.x - r.x, legs[i].at.z - r.z); }
            closes = off[1] > off[0];
        }
        for (Leg& l : legs) l.from = l.at;
        gap = std::fabs(ahead[0] - ahead[1]);
        parts[0] = std::max(parts[0], 0.20f + 0.32f * gap);
    }
    void gathers() {
        const float u = clamp(jumpAt / parts[0], 0, 1);
        px = hermite(came[0], cameBy * std::sin(psi), over0[0], 0, parts[0], u);
        pz = hermite(came[1], cameBy * std::cos(psi), over0[1], 0, parts[0], u);
        if (closes < 0) return;
        Leg& l = legs[closes];
        const float o[2] = {px, pz};
        px = over0[0]; pz = over0[1];
        const Stand to = resting(l);
        px = o[0]; pz = o[1];
        const float t = clamp(u / 0.85f, 0, 1), s = mix(smooth(t), t * (2 - t), std::min(cameBy / 1.2f, 1.0f));     // (at a run it is off at once)
        l.at = {mix(l.from.x, to.x, s), mix(l.from.z, to.z, s), l.from.yaw + wrap(to.yaw - l.from.yaw) * s};
    }
    int partAt(float& u) const {
        float t = jumpAt;
        int part = 0;
        while (part < 4 && t > parts[part]) t -= parts[part++];
        u = clamp(t / parts[part], 0, 1);
        return part;
    }
    float travels() const {
        float u;
        const int part = partAt(u);
        return part == 0 ? cameBy * (1 - u) : part == 1 ? carry * u : part == 2 ? carry : part == 3 ? carry * (1 - u) : 0.0f;
    }
    void flies() {
        float u;
        const int part = partAt(u);
        for (Leg& l : legs) {
            if (part == 0) l.swings = byUser && closes == (&l == &legs[1]) && u < 0.85f && std::hypot(l.from.x - l.at.x, l.from.z - l.at.z) > 0.002f;
            if (part == 1) { l.from = l.at; l.swings = false; }
            if (part != 2) continue;
            const float further = carry * ((1 - u) * parts[2] + parts[3] / 2);
            const Stand r = resting(l), to{r.x + further * std::sin(psi), r.z + further * std::cos(psi), r.yaw};
            const float s = smooth(u);
            l.at = {mix(l.from.x, to.x, s), mix(l.from.z, to.z, s), l.from.yaw + wrap(to.yaw - l.from.yaw) * s};
        }
    }
    static float hermite(float a, float va, float b, float vb, float d, float t) {
        const float u = 1 - t;
        return a * u * u * (1 + 2 * t) + b * t * t * (1 + 2 * u) + d * (va * t * u * u - vb * t * t * u);
    }

    // ---- the pose ---------------------------------------------------------------------------------------------------
    // Heel, ball and ankle of a foot that stands at `at`, its toes `pitch` radians up (on its heel) or down (on its ball).
    void footed(const Leg& l, const Stand& at, float pitch, float lift, float3& heel, float3& ball, float3& ankle) const {
        auto flat = [&](const float3& p) { const float3 o = round(p - l.ankle, at.yaw); return float3{at.x + o.x, p.y, at.z + o.z}; };
        heel = flat(l.heel); ball = flat(l.ball); ankle = flat(l.ankle);
        const float3 pivot = pitch > 0 ? heel : ball;
        const float dir = at.yaw + l.points, c = std::cos(pitch), s = std::sin(pitch);
        const float3 ahead{std::sin(dir), 0, std::cos(dir)};
        for (float3* p : {&heel, &ball, &ankle}) {
            const float3 d = *p - pivot;
            const float a = dot(d, ahead);
            *p = pivot + (d - ahead * a - float3{0, d.y, 0}) + ahead * (a * c - d.y * s) + float3{0, a * s + d.y * c + lift, 0};
        }
    }

    static float weightFor(const Body::Turn& t, float degrees) {
        if (degrees > 0) return t.plus != 0 ? std::min(degrees / t.plus, 1.0f) : 0.0f;
        return t.minus != 0 ? std::max(-degrees / t.minus, -1.0f) : 0.0f;
    }

    // The leg's angles that bring its heel and ball to where they should be, from those of the moment before; level: how much the
    // sole is to be level from side to side; loose: how free the heel is to go to its side (gives back how far it went). further:
    // how many degrees more than it can the leg may go back at the hip and the foot up (to see how much is missing).
    float3 solve(Leg& l, const Body::Placed& hips, const float3& heel, const float3& ball, float level, float loose, float further = 0) const {
        const float3 aside_ = normalize(float3{ball.z - heel.z, 0, heel.x - ball.x});
        float by = 0;                                                    // how far the heel went to its side
        static constexpr int ALL = 7 + JOINTS;
        const float3 across = normalize(float3{l.ball.z - l.heel.z, 0, l.heel.x - l.ball.x});
        auto residual = [&](const float* x, float* r) {
            Body::Placed up = hips;
            int k = 0;
            for (int b = 0; b < 3; b++) {
                quatf own{1, 0, 0, 0};
                for (; k < JOINTS && l.turns[k].bone == l.bones[(size_t) b]; k++) own = own * quatf::fromAxisAngle(l.turns[k].axis, x[k] * RAD);
                const float3 j = body.bones[(size_t) l.bones[(size_t) b]].joint;
                Body::Placed now;
                now.turn = normalize(up.turn * own);
                now.move = up.turn * j + up.move - now.turn * j;
                up = now;
            }
            float3 a = up.turn * l.heel + up.move - heel;
            const float3 c = up.turn * l.ball + up.move - ball;
            by = dot(a, aside_);
            a -= aside_ * (by * loose);
            for (int i = 0; i < 3; i++) { r[i] = a[i]; r[3 + i] = c[i]; }
            r[6] = 0.08f * level * (up.turn * across).y;
            for (int i = 0; i < JOINTS; i++) r[7 + i] = x[i] * (i == JOINTS - 1 ? 2e-5f + 4e-4f * std::max(1 - level, loose) : 2e-5f);
        };
        float x[JOINTS], r[ALL], damp = 1e-6f;
        for (int i = 0; i < JOINTS; i++) x[i] = l.solved[i];
        residual(x, r);
        auto size = [](const float* q) { double s = 0; for (int i = 0; i < ALL; i++) s += (double) q[i] * q[i]; return s; };
        double cost = size(r);
        for (int round = 0; round < 25 && cost > 1e-9; round++) {
            double A[JOINTS][JOINTS + 1] = {};
            float J[JOINTS][ALL];
            for (int k = 0; k < JOINTS; k++) {
                float y[JOINTS];
                for (int i = 0; i < JOINTS; i++) y[i] = x[i];
                y[k] += 0.2f;
                residual(y, J[k]);
                for (int i = 0; i < ALL; i++) J[k][i] = (J[k][i] - r[i]) / 0.2f;
            }
            for (int a = 0; a < JOINTS; a++) {
                for (int b = 0; b < JOINTS; b++) for (int i = 0; i < ALL; i++) A[a][b] += (double) J[a][i] * J[b][i];
                for (int i = 0; i < ALL; i++) A[a][JOINTS] -= (double) J[a][i] * r[i];
                A[a][a] += damp;
            }
            for (int c = 0; c < JOINTS; c++)                                  // (positive definite: no pivoting needed)
                for (int a = 0; a < JOINTS; a++) {
                    if (a == c) continue;
                    const double f = A[a][c] / A[c][c];
                    for (int b = c; b <= JOINTS; b++) A[a][b] -= f * A[c][b];
                }
            float y[JOINTS], q[ALL];
            for (int i = 0; i < JOINTS; i++) y[i] = clamp(x[i] + clamp((float) (A[i][JOINTS] / A[i][i]), -25, 25), l.turns[i].minus - (i == 0 ? further : 0), l.turns[i].plus + (i == 4 ? further : 0));
            residual(y, q);
            const double now = size(q);
            if (now < cost) {
                const bool done = cost - now < 1e-11;
                for (int i = 0; i < JOINTS; i++) x[i] = y[i];
                for (int i = 0; i < ALL; i++) r[i] = q[i];
                cost = now;
                damp = std::max(damp * 0.3f, 1e-8f);
                if (done) break;
            } else damp *= 8;
        }
        residual(x, r);
        for (int i = 0; i < JOINTS; i++) l.solved[i] = x[i];
        return aside_ * (by * loose);
    }

    // Everything the movements ask for now, one over the other.
    BodyMoves::Frame shapes(const std::vector<float>& byHand) {
        using M = BodyMoves;
        const size_t n = body.controls.size();
        M::Frame f(n + M::FREE, 0.0f);
        if (const float much = smooth(std::max(idles, talks)); stood && much > 0) for (size_t i = 0; i < f.size(); i++) f[i] = (*stood)[i] * much;
        if (active > 0) {
            // The whole of him is as in the recorded step, but for his fingers.
            if (stepping) for (size_t i = 0; i < f.size(); i++) if (gait.has(i)) f[i] = mix(f[i], (*stepping)[i], active);
            for (size_t i = 0; i < n; i++) if (moves.digits[i]) f[i] *= 1 - active;
            moves.lay(*hands, phase, active * (0.7f + 0.4f * smooth((v - 0.7f) / 1.1f)), false, f);
            for (int i = 0; i < 2; i++) {                                // stepping round on the spot he lifts his feet, too
                const float s = clamp(aloft(i), 0, 1);
                float& lift = f[n + M::FootLiftLeft + (size_t) i];
                lift = running && legs[i].swings ? std::max(lift, (1 - smooth(v / 0.45f)) * 0.034f * std::pow(std::sin(PI * std::pow(s, 0.8f)), 1.3f)) : 0;
            }
        }
        // Walking, too, he talks with his hands: the arms are the talking one's then, and some of the head.
        if (stood && talks > 0 && active > 0) {
            for (size_t i = 0; i < n; i++) if (moves.arms[i]) f[i] = mix(f[i], (*stood)[i], smooth(talks));
            for (size_t i : {M::HeadTurn, M::HeadNod, M::HeadTilt}) f[n + i] = mix(f[n + i], (*stood)[n + i], 0.6f * smooth(talks));
        }
        if (aside) moves.lay(*aside, asideAt, smooth(asideAt / 0.3f) * smooth((aside->seconds - asideAt) / 0.4f), true, f, asideOther > 0.5f);
        if (gesture) moves.lay(*gesture, gestureAt, smooth(gestureAt / 0.25f) * smooth((gesture->seconds - gestureAt) / 0.35f), true, f);
        if (jumpAt >= 0) {
            // The jump's parts are longer or shorter than the keyed ones: its time runs on evenly from one mark to the next.
            const float* m = leap->marks.data();
            float at = 0;
            Key map[6] = {{0, 0}, {0, m[0]}, {0, m[1]}, {0, m[2]}, {0, m[3]}, {0, leap->seconds}};
            for (int i = 0; i < 5; i++) map[i + 1].at = at += parts[i];
            moves.lay(*leap, curve(map, jumpAt), 1, false, f);
        }
        // From one thing to the next without a start: what the hands, the chest, the hips and the head were off by dies away. (Of the
        // hands alone, the head jumped by up to 5 degrees in one picture as another part of the talking began: 25 Dec 2026.) Not the
        // feet: they stay where they stand.
        if (left.size() == f.size() && leftAt < 0.4f) {
            const float much = 1 - smooth(leftAt / 0.4f);
            if (leaves) for (size_t i = 0; i < f.size(); i++) left[i] = i <= n + M::HeadTilt ? left[i] - f[i] : 0;
            leaves = false;
            for (size_t i = 0; i < f.size(); i++) f[i] += left[i] * much;
        }
        last = f;
        // The arms' own weight, and his slow wandering about.
        for (int i = 0; i < 2; i++) f[(size_t) armSwing[i].control] += weightFor(armSwing[i], hang[i]);
        if (alive > 0) {
            f[(size_t) chestTurn] += alive * wander(lived, 1) * 1.6f / 45;
            f[(size_t) chestLean] += alive * wander(lived, 2) * 1.1f / 35;
            f[n + M::HeadTurn] += alive * (glanced[0] + 1.2f * wander(1.4f * lived, 3));
            f[n + M::HeadNod] += alive * (glanced[1] + 0.8f * wander(1.6f * lived, 4));
            f[n + M::HeadTilt] += alive * (glanced[2] + 0.9f * wander(1.2f * lived, 5));
        }
        // A hand or an arm that is held some way by hand is left alone.
        float arm[2] = {0, 0}, digits[2] = {0, 0};
        for (size_t i = 0; i < n && i < byHand.size(); i++)
            if (moves.arms[i]) { float& b = (moves.digits[i] ? digits : arm)[moves.sides[i]]; b = std::max(b, std::fabs(byHand[i])); }
        for (size_t i = 0; i < n; i++)
            if (moves.arms[i]) f[i] *= 1 - 0.9f * std::min((moves.digits[i] ? digits : arm)[moves.sides[i]] * 2.5f, 1.0f);
        return f;
    }

    std::vector<float> weights(const std::vector<float>& byHand) {
        using M = BodyMoves;
        const size_t n = body.controls.size();
        std::vector<float> out(n, 0.0f);
        for (size_t i = 0; i < n && i < byHand.size(); i++) out[i] = byHand[i];
        for (float& h : head) h = 0;
        const bool jumping = jumpAt >= 0;
        for (int i = 0; i < 2; i++) { footed(legs[i], legs[i].at, 0, 0, shown[i].heel, shown[i].ball, spare); shown[i].stands = true; shown[i].pitch = 0; }
        const M::Frame f = shapes(byHand);
        const bool rests = !jumping && active == 0 && !running && px == 0 && pz == 0 && psi == 0;
        if (rests && idles == 0 && talks == 0 && !gesture && leftAt >= 0.4f) return out;       // at rest where he began
        const float* free = f.data() + n;

        auto add = [&](const std::string& name, float weight) { float& to = out[(size_t) control(name)]; to = clamp(to + weight, -1, 1); };
        const float yaw = free[M::PelvisTurn], lean = free[M::PelvisLean];
        float bend = free[M::PelvisBend] + clamp(1.6f * surge, -3, 2.5f) * active;
        const float side = free[M::PelvisSide], along = free[M::PelvisAhead];
        float height = free[M::PelvisUp] * tall - 0.004f * active * tall, pitch[2], lift[2], toes[2];
        for (int i = 0; i < 2; i++) {
            const float s = active > 0 && gait.begun() ? aloft(i) : -1;
            pitch[i] = free[M::FootPitchLeft + i];
            lift[i] = std::max(free[M::FootLiftLeft + i], 0.0f);
            toes[i] = jumping || s < 0 ? 1.0f : 1 - smooth(s * 1.7f);
            // The tips of the toes clear the ground as they straighten.
            if (!jumping && pitch[i] < 0) lift[i] = std::max(lift[i], 0.09f * body.size * std::sin(-pitch[i] * (1 - toes[i]) * RAD));
        }
        if (!jumping) hipsWere = height;
        else {
            float t = jumpAt;
            int part = 0;
            while (part < 4 && t > parts[part]) t -= parts[part++];
            const float u = clamp(t / parts[part], 0, 1), up = std::sqrt(2 * G * high), down = std::sqrt(2 * G * (high + LEAVES - LANDS));
            float off = 0;
            switch (part) {
                case 0:
                    // (out of a step he goes down as the foot comes up beside the other, that one on its toes until then)
                    height = mix(hipsWere, -deep(), byUser && closes >= 0 ? smooth((u - 0.3f) / 0.7f) : smooth(u));
                    for (int i = 0; i < 2; i++) if (byUser && closes == i) pitch[i] = mix(pitch[i], -38 * std::min(gap / 0.4f, 1.0f) * (1 - smooth((u - 0.5f) / 0.45f)), smooth(u / 0.3f));
                    break;
                case 1:
                    height = hermite(-deep(), 0, LEAVES, up, parts[1], u);
                    for (float& p : pitch) p = std::min(p, 0.0f);        // (he goes off over his toes)
                    break;
                case 2:
                    height = LEAVES + up * t - G * t * t / 2;
                    off = height - mix(LEAVES, LANDS, u) + 0.045f * std::pow(std::sin(PI * u), 2.0f);    // the knees drawn up a little
                    break;
                case 3: height = hermite(LANDS, -down, -caught(), 0, parts[3], u); break;
                default: height = -caught() * (1 - smooth(u / 0.86f)); break;
            }
            for (int i = 0; i < 2; i++) { lift[i] = part == 0 && legs[i].swings ? 0.05f * std::sin(PI * clamp(u / 0.85f, 0, 1)) : std::max(off, 0.0f); toes[i] = part == 2 ? 1 - smooth(u * 4) + smooth(u * 4 - 3) : 1; }
        }

        // Where the feet are, and how high that lets the hips be: no leg is longer than it is.
        const float3 hip = body.bones[(size_t) pelvis].joint;
        const float3 beside = round({side, 0, along}, psi) + float3{swayed[0], 0, swayed[1]};
        float3 at{0};
        // Twice where a leg would have to go further back than a hip lets it (long steps, sharp turns): then the hips tip
        // forward by what is missing, as people's do, and the back stays as upright as it was.
        float tipped = 0;
        const float sagged = jumping ? 0 : sag * std::exp(-since / 0.09f);
        float3 went[2];
        for (int pass = 0; pass < 2; pass++) {
            at = {centre.x + px + beside.x, hip.y + height, centre.z + pz + beside.z};
            const quatf turned = quatf::fromAxisAngle(float3{0, 1, 0}, psi + yaw * RAD) * quatf::fromAxisAngle(float3{1, 0, 0}, bend * RAD) *
                                 quatf::fromAxisAngle(float3{0, 0, -1}, lean * RAD);
            float3 ankles[2], joints[2];
            float longest[2];
            for (int i = 0; i < 2; i++) {
                footed(legs[i], legs[i].at, pitch[i] * RAD, lift[i], shown[i].heel, shown[i].ball, ankles[i]);
                shown[i].stands = !legs[i].swings && lift[i] == 0;
                shown[i].pitch = pitch[i];
                const float3 h = turned * (legs[i].hip - hip) + at;
                joints[i] = h - float3{0, at.y, 0};
                // A leg in the air has no say in it but for its first and last moments: it is the foot that comes short.
                const float s = legs[i].swings && !jumping ? clamp(aloft(i), 0, 1) : 0;
                const float says = !jumping && legs[i].swings ? std::max(smooth((s - 0.5f) / 0.5f), 1 - smooth(s / 0.4f)) : 1;
                const float dx = ankles[i].x - h.x, dz = ankles[i].z - h.z, r = legs[i].reach * (1 - 0.0010f * active);
                const float most = ankles[i].y + std::sqrt(std::max(r * r - dx * dx - dz * dz, 0.01f)) - (h.y - at.y);
                // (a leg 3 mm short of its length has its knee bent by 12 degrees: a heel would never come down on a straight leg)
                const float soft = 0.0065f * active + 1e-4f, over = at.y - most;
                longest[i] = r;
                at.y -= says * (over > soft ? over : over > -soft ? (over + soft) * (over + soft) / (4 * soft) : 0);
            }
            // What a leg at its full length takes from their height is given back gently, not as soon as it lets go.
            const float whole = hip.y + height;
            sag = std::max(whole - at.y, 0.0f);
            if (sagged > sag) { sag = sagged; at.y = whole - sag; }
            for (int i = 0; i < 2; i++) {
                if (jumping || !legs[i].swings) continue;
                const float3 way = joints[i] + float3{0, at.y, 0} - ankles[i];
                const float far = length(way), soft = 0.006f, over = far - longest[i];
                const float back = over > soft ? over : over > -soft ? (over + soft) * (over + soft) / (4 * soft) : 0;
                shown[i].heel += way * (back / far); shown[i].ball += way * (back / far);
            }
            const Body::Placed hips{turned, at - turned * hip};
            for (int i = 0; i < 2; i++) {
                // In the air the ankle hangs loose; it levels the sole as it comes to the ground. On its toes a foot turns a
                // little on its ball as the leg above it asks, the heel to one side.
                const float s = !jumping && legs[i].swings ? clamp(aloft(i), 0, 1) : 0;
                const float level = 1 - smooth(s / 0.35f) * (1 - smooth((s - 0.6f) / 0.4f));
                went[i] = solve(legs[i], hips, shown[i].heel, shown[i].ball, level, jumping ? 0.0f : 0.97f * smooth((-pitch[i] - 6) / 26), pass == 0 ? 15 : 0);
            }
            if (pass == 0) {
                for (const Leg& l : legs) tipped = std::max(tipped, l.turns[0].minus + 2 - l.solved[0]);
                // As much as is missing at once, given up slowly.
                tip = tipped = std::max(tipped, tip - 30 * std::max(since, 0.0f));
                bool heels = false;                                      // deep down with the foot behind him the heel comes off
                for (int i = 0; i < 2; i++)
                    if (const float more = legs[i].solved[4] - legs[i].turns[4].plus + 1; more > 0 && pitch[i] < 8) { pitch[i] -= 2.2f * more; heels = true; }
                if (tipped <= 0 && !heels) break;
                bend += std::max(tipped, 0.0f);
            }
        }
        for (int i = 0; i < 2; i++) shown[i].heel += went[i];

        // Into weights.
        const auto part = [&](const std::string& name) {                 // the first line of a control
            const int c = control(name);
            for (const Body::Turn& t : body.turns) if (t.control == c) return t;
            return Body::Turn{};
        };
        for (size_t i = 0; i < n; i++) if (f[i] != 0) out[i] = clamp(out[i] + f[i], -1, 1);
        float& heading = out[(size_t) control("hipsTurn")];              // (goes round: 1 and -1 are the same way)
        heading = wrap((psi + yaw * RAD) + heading * PI) / PI;
        add("hipsBend", weightFor(part("hipsBend"), bend));
        if (tipped > 0) add("backBend", weightFor(part("backBend"), -tipped));
        add("hipsLean", weightFor(part("hipsLean"), lean));
        // Into a turn the chest goes before the hips. (He does not lean into it: a person walking
        // about a room stays upright. What single steps still have of it is held to a few degrees.)
        if (active > 0 && !jumping) {
            const float roll = lean + 35 * f[(size_t) chestLean], most = 4.0f;
            add("backLean", active * (most * std::tanh(roll / most) - roll) / 35);
        }
        add("backTurn", 0.30f * looks / RAD / 45);
        for (int i = 0; i < 2; i++) {
            const std::string s = i ? "Right" : "Left";
            const char* names[JOINTS] = {"legForward", "legOut", "legTurn", "kneeBend", "footUp", "footRoll"};
            for (int k = 0; k < JOINTS; k++) add(names[k] + s, weightFor(legs[i].turns[k], legs[i].solved[k]));
            add("toesUp" + s, weightFor(part("toesUp" + s), clamp(-pitch[i], 0, 58) * toes[i]));
        }
        const float toSide = (at.x - centre.x) / part("moveLeft").plus, toFront = (at.z - centre.z) / part("moveForward").plus;
        add("moveLeft", toSide);
        add("moveForward", toFront);
        // The body stands by itself on its lowest sole (Body::pose); what is left to its height is a lift.
        {
            std::vector<float> legsOnly = out;
            legsOnly[(size_t) control("moveUp")] = 0;
            const auto placed = body.pose(legsOnly);
            const float stands = (placed[(size_t) pelvis].turn * hip + placed[(size_t) pelvis].move).y;
            bool own = true;                                             // (a leg moved by hand: it finds its own ground)
            for (const char* n : {"legForward", "legOut", "legTurn", "kneeBend", "footUp", "footRoll"})
                for (const char* s : {"Left", "Right"}) { const size_t c = (size_t) control(std::string(n) + s); if (c < byHand.size() && byHand[c] != 0) own = false; }
            if (own || jumping) add("moveUp", own ? at.y - stands : std::max(at.y - stands, 0.0f));
        }

        // The head: as keyed, and looking where he is about to go.
        head[0] = free[M::HeadTurn] + 0.7f * looks / RAD;
        head[1] = free[M::HeadNod];
        head[2] = free[M::HeadTilt];
        return out;
    }
    float3 spare{0};
};

} // namespace avatar
